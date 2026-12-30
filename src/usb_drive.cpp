#include "usb_drive.h"

#if defined(ENABLE_OTG_READER)
#include "display.h"
#include "idf/launcher_platform.h"
#include "massStorage.h"
#include "mykeyboard.h"
#include "sd_functions.h"
#include <diskio_impl.h>
#include <esp_intr_alloc.h>
#include <esp_vfs_fat.h>
#include <soc/usb_dwc_struct.h>
#include <usb/usb_helpers.h>
#include <usb/usb_host.h>
#include <vfs_api.h>
#if CONFIG_IDF_TARGET_ESP32S2 || CONFIG_IDF_TARGET_ESP32S3
#define USB_DRIVE_SHARED_PHY 1
#include <esp_private/gpio.h>
#include <soc/usb_pins.h>
#endif

// Debug: -DUSB_DRIVE_LOG=1 appends every step to /Launcher_usb.log on the SD card.
#ifndef USB_DRIVE_LOG
#define USB_DRIVE_LOG 0
#endif

#if CONFIG_IDF_TARGET_ESP32P4
#define USB_HOST_REGS USB_DWC_HS
#else
#define USB_HOST_REGS USB_DWC
#endif

// The S3 has a single internal PHY, so the USB console gives it up while the host runs. The P4 hosts
// on its high-speed port, which has its own.
#define USB_DRIVE_TAKES_SERIAL (!CONFIG_IDF_TARGET_ESP32P4 && ARDUINO_USB_CDC_ON_BOOT)

// Mass Storage (Bulk-Only Transport, SCSI) straight on top of the USB host library that ships with
// the framework. There are no tasks: everything runs in the caller, which pumps the host's events
// while it waits for a transfer.

namespace {
constexpr const char *kMount = "/usb";
constexpr size_t kXferSize = 4096;
constexpr uint32_t kXferTimeoutMs = 5000;

struct UsbDriveFS : public fs::FS {
    UsbDriveFS() : fs::FS(fs::FSImplPtr(new VFSImpl())) {}
    void setMounted(bool mounted) { _impl->mountpoint(mounted ? kMount : nullptr); }
} driveFs;

#if USB_DRIVE_LOG
constexpr const char *kLogPath = "/Launcher_usb.log";
char logText[3072];
size_t logLen = 0;
size_t logSaved = 0; // how much of it is already on the SD card

#define USB_LOG(fmt, ...)                                                                                    \
    do {                                                                                                     \
        int n = snprintf(                                                                                    \
            logText + logLen, sizeof(logText) - logLen, "%lu " fmt "\n", launcherMillis(), ##__VA_ARGS__     \
        );                                                                                                   \
        logLen = min(logLen + n, sizeof(logText) - 1);                                                       \
    } while (0)

// Called between steps rather than only at the end, so a crash still leaves the previous ones.
void flushLog() {
    if (!sdcardMounted || logSaved == logLen) return;
    File f = SDM.open(kLogPath, FILE_APPEND, true);
    if (f) logSaved += f.write((const uint8_t *)logText + logSaved, logLen - logSaved);
}

// Port register: bit 0 connected, bit 2 enabled, bits 10-11 D+/D- level, bit 12 powered, bits 17-18
// speed. A drive that keeps dropping changes it forever, so only the first changes are written.
uint32_t lastPort;
int portChanges;

void logPort() {
    const uint32_t port = USB_HOST_REGS.hprt_reg.val;
    if (port == lastPort) return;
    lastPort = port;
    if (++portChanges <= 8) USB_LOG("port=%08lx conn=%lu ena=%lu", port, port & 1, port >> 2 & 1);
}

// Why the drive got no address. `frame` moves while the bus runs. In a channel's `int`, bit 4 is NAK
// (the drive answers, but is busy), bit 5 ACK and bit 7 no valid answer at all.
void logBus() {
    const uint32_t frame = USB_HOST_REGS.hfnum_reg.val & 0xFFFF;
    launcherDelayMs(5);
    USB_LOG(
        "port=%08lx changes=%d frame=%lu>%lu",
        USB_HOST_REGS.hprt_reg.val,
        portChanges,
        frame,
        USB_HOST_REGS.hfnum_reg.val & 0xFFFF
    );
    for (int i = 0; i < 8; i++) {
        volatile usb_dwc_host_chan_regs_t &chan = USB_HOST_REGS.host_chans[i];
        if (!chan.hcchar_reg.val) continue;
        USB_LOG(
            "ch%d char=%08lx int=%08lx siz=%08lx",
            i,
            chan.hcchar_reg.val,
            chan.hcint_reg.val,
            chan.hctsiz_reg.val
        );
    }
}
#else
#define USB_LOG(...)
#define flushLog()
#define logPort()
#define logBus()
#endif

// Logs the steps that fail; the result goes on to the caller.
bool step(const char *name, int err) {
    if (err) USB_LOG("%s failed: 0x%x", name, err);
    return err == 0;
}

usb_host_client_handle_t client = nullptr;
usb_device_handle_t device = nullptr;
usb_transfer_t *xfer = nullptr;
bool installed = false;
bool claimed = false;
volatile bool xferDone = false;
uint8_t newAddress = 0; // USB addresses start at 1
uint8_t iface, epIn, epOut;
uint16_t mpsIn;
uint32_t blockCount, blockSize;
int linkErrors; // transfers the drive did not answer properly, since the host started
BYTE pdrv = FF_DRV_NOT_USED;

void onClientEvent(const usb_host_client_event_msg_t *msg, void *) {
    if (msg->event == USB_HOST_CLIENT_EVENT_NEW_DEV && !newAddress) newAddress = msg->new_dev.address;
}

void onTransferDone(usb_transfer_t *) { xferDone = true; }

// The prebuilt libs enable CONFIG_USB_HOST_ENABLE_ENUM_FILTER_CALLBACK, and with it a null filter
// rejects every device.
bool acceptDevice(const usb_device_desc_t *desc, uint8_t *) {
    USB_LOG("device %04x:%04x class=%u", desc->idVendor, desc->idProduct, desc->bDeviceClass);
    return true;
}

void pump(uint32_t ms) {
    uint32_t flags;
    usb_host_lib_handle_events(0, &flags);
    usb_host_client_handle_events(client, pdMS_TO_TICKS(ms));
}

#if USB_DRIVE_SHARED_PHY
// The host library gives up on a drive whose first answers fail, and leaves its port enabled with no
// address. Powering the port off and on drops that drive and starts over.
void retryStuckPort() {
    static uint32_t enabledAt;
    if (!(USB_HOST_REGS.hprt_reg.val & 4)) {
        enabledAt = 0;
        return;
    }
    if (!enabledAt) enabledAt = launcherMillis();
    if (launcherMillis() - enabledAt < 1500) return;
    enabledAt = 0;
    logBus();
    int err = usb_host_lib_set_root_port_power(false);
    usbHostPower(false);
    // The port only takes power again once the failed drive was cleaned up.
    for (int i = 0; i < 10 && !err; i++) {
        for (int j = 0; j < 10; j++) pump(20);
        usbHostPower(true);
        if (usb_host_lib_set_root_port_power(true) == ESP_OK) break;
        if (i == 9) err = ESP_ERR_TIMEOUT;
    }
    USB_LOG("retry: 0x%x", err);
    flushLog();
}
#endif

void flushEndpoint(uint8_t ep) {
    usb_host_endpoint_halt(device, ep);
    usb_host_endpoint_flush(device, ep);
}

bool runTransfer(uint8_t ep, int size) {
    xfer->device_handle = device;
    xfer->bEndpointAddress = ep;
    xfer->num_bytes = size;
    xfer->callback = onTransferDone;
    xferDone = false;
    if ((ep ? usb_host_transfer_submit(xfer) : usb_host_transfer_submit_control(client, xfer)) != ESP_OK)
        return false;
    const uint32_t start = launcherMillis();
    bool timedOut = false;
    while (!xferDone) {
        pump(10);
        if (ep && !timedOut && launcherMillis() - start > kXferTimeoutMs) {
            timedOut = true;
            flushEndpoint(ep); // hands the transfer back as canceled
        }
    }
    return !timedOut && xfer->status == USB_TRANSFER_STATUS_COMPLETED;
}

bool bulk(uint8_t ep, void *data, size_t size) {
    if (!(ep & 0x80)) {
        memcpy(xfer->data_buffer, data, size);
        return runTransfer(ep, size);
    }
    if (!runTransfer(ep, usb_round_up_to_mps(size, mpsIn)) || xfer->actual_num_bytes < (int)size)
        return false;
    memcpy(data, xfer->data_buffer, size);
    return true;
}

bool control(uint8_t type, uint8_t request, uint8_t index) {
    const uint8_t setup[USB_SETUP_PACKET_SIZE] = {type, request, 0, 0, index, 0, 0, 0};
    memcpy(xfer->data_buffer, setup, sizeof(setup));
    return runTransfer(0, sizeof(setup));
}

// Bulk-Only Transport "reset recovery": brings both sides back to waiting for a command.
void resetRecovery() {
    if (!control(0x21, 0xFF, iface) && linkErrors <= 4) USB_LOG("reset: status=%d", xfer->status);
    for (uint8_t ep : {epIn, epOut}) {
        flushEndpoint(ep);
        usb_host_endpoint_reset_data_toggle(device, ep);
        usb_host_endpoint_clear(device, ep);
        control(0x02, USB_B_REQUEST_CLEAR_FEATURE, ep);
    }
}

// One SCSI command. `arg` goes big-endian to bytes 2-5 and `count` to bytes 7-8 of the 10-byte CDB.
bool scsi(uint8_t opcode, uint32_t arg, uint16_t count, void *data, uint32_t size, bool in = true) {
    struct __attribute__((packed)) {
        uint32_t signature, tag, length;
        uint8_t flags, lun, cdbLength, cdb[16];
    } cbw = {0x43425355, 0, size, uint8_t(in ? 0x80 : 0), 0, 10, {opcode}};
    struct __attribute__((packed)) {
        uint32_t signature, tag, residue;
        uint8_t status;
    } csw;
    static uint32_t tag = 0;
    cbw.tag = ++tag;
    arg = __builtin_bswap32(arg);
    count = __builtin_bswap16(count);
    memcpy(cbw.cdb + 2, &arg, sizeof(arg));
    memcpy(cbw.cdb + 7, &count, sizeof(count));
    if (opcode < 0x20) cbw.cdbLength = 6; // command group 0

    if (!bulk(epOut, &cbw, sizeof(cbw)) || (size && !bulk(in ? epIn : epOut, data, size)) ||
        !bulk(epIn, &csw, sizeof(csw)) || csw.signature != 0x53425355 || csw.tag != tag || csw.status > 1) {
        const bool lost =
            xfer->status != USB_TRANSFER_STATUS_COMPLETED && xfer->status != USB_TRANSFER_STATUS_STALL;
        if (lost && ++linkErrors <= 4) {
            USB_LOG(
                "scsi 0x%02x: ep=%02x status=%d bytes=%d port=%08lx",
                opcode,
                xfer->bEndpointAddress,
                xfer->status,
                xfer->actual_num_bytes,
                USB_HOST_REGS.hprt_reg.val
            );
        }
        resetRecovery();
        return false;
    }
    return csw.status == 0 && csw.residue == 0;
}

// Reading the sense data is what clears a pending "unit attention", so a failed command can be retried.
void requestSense() {
    uint8_t sense[18];
    scsi(0x03, sizeof(sense) << 8, 0, sense, sizeof(sense)); // the length lives in byte 4
}

DRESULT transferSectors(uint8_t opcode, uint8_t *buff, uint32_t sector, UINT count) {
    while (count) {
        const uint32_t chunk = min<uint32_t>(count, kXferSize / blockSize);
        int tries = 3;
        while (!scsi(opcode, sector, chunk, buff, chunk * blockSize, opcode == 0x28)) {
            if (--tries == 0) return RES_ERROR;
            requestSense();
        }
        buff += chunk * blockSize;
        sector += chunk;
        count -= chunk;
    }
    return RES_OK;
}

DSTATUS diskStatus(BYTE) { return 0; }
DRESULT diskRead(BYTE, BYTE *buff, uint32_t sector, UINT count) {
    return transferSectors(0x28, buff, sector, count);
}
DRESULT diskWrite(BYTE, const BYTE *buff, uint32_t sector, UINT count) {
    return transferSectors(0x2A, const_cast<BYTE *>(buff), sector, count);
}
DRESULT diskIoctl(BYTE, BYTE cmd, void *buff) {
    if (cmd == GET_SECTOR_COUNT) *(DWORD *)buff = blockCount;
    else if (cmd == GET_SECTOR_SIZE) *(WORD *)buff = blockSize;
    else if (cmd == GET_BLOCK_SIZE) *(DWORD *)buff = 1;
    return RES_OK;
}

// First SCSI/Bulk-Only interface that has both bulk endpoints.
bool findMscInterface() {
    const usb_config_desc_t *config;
    if (usb_host_get_active_config_descriptor(device, &config) != ESP_OK) return false;
    const uint8_t *p = (const uint8_t *)config;
    const uint8_t *end = p + config->wTotalLength;
    bool msc = false;
    epIn = epOut = mpsIn = 0;
    for (; end - p >= 9 || (end - p >= 7 && p[1] == USB_B_DESCRIPTOR_TYPE_ENDPOINT); p += p[0]) {
        if (p[0] < 2) break;
        if (p[1] == USB_B_DESCRIPTOR_TYPE_INTERFACE) {
            if (epIn && epOut) break;
            msc = p[3] == 0 && p[5] == USB_CLASS_MASS_STORAGE && p[6] == 0x06 && p[7] == 0x50;
            iface = p[2];
            epIn = epOut = 0;
        } else if (msc && p[1] == USB_B_DESCRIPTOR_TYPE_ENDPOINT && (p[3] & 3) == 2) {
            if (p[2] & 0x80) {
                epIn = p[2];
                mpsIn = (p[4] | p[5] << 8) & 0x7FF;
            } else {
                epOut = p[2];
            }
        }
    }
    return epIn && epOut && mpsIn;
}

bool mountDrive() {
    if (!step("open", usb_host_device_open(client, newAddress, &device)) ||
        !step("find mass storage interface", !findMscInterface()) ||
        !step("transfer alloc", usb_host_transfer_alloc(kXferSize, 0, &xfer)))
        return false;
    claimed = step("claim", usb_host_interface_claim(client, device, iface, 0));
    if (!claimed) return false;

    uint8_t inquiry[36];
    scsi(0x12, sizeof(inquiry) << 8, 0, inquiry, sizeof(inquiry)); // some drives stay busy without it
    int tries = 50;
    while (!scsi(0x00, 0, 0, nullptr, 0)) { // test unit ready
        if (--tries == 0 || linkErrors > 3) return step("unit ready", 1);
        requestSense();
        launcherDelayMs(100);
    }
    uint32_t capacity[2]; // last block, block size
    if (!step("read capacity", !scsi(0x25, 0, 0, capacity, sizeof(capacity)))) return false;
    blockCount = __builtin_bswap32(capacity[0]) + 1; // wraps to 0 above 2 TB
    blockSize = __builtin_bswap32(capacity[1]);
    USB_LOG("blocks=%lu size=%lu", blockCount, blockSize);
    if (!blockCount || blockSize < 512 || blockSize > kXferSize) return false;

    if (!step("diskio", ff_diskio_get_drive(&pdrv))) return false;
    static const ff_diskio_impl_t diskio = {diskStatus, diskStatus, diskRead, diskWrite, diskIoctl};
    ff_diskio_register(pdrv, &diskio);
    const char drive[] = {char('0' + pdrv), ':', 0};
    const esp_vfs_fat_conf_t conf = {.base_path = kMount, .fat_drive = drive, .max_files = 5};
    FATFS *fatfs = nullptr;
    if (!step("vfs", esp_vfs_fat_register(&conf, &fatfs)) || !step("f_mount", f_mount(fatfs, drive, 1)))
        return false;
    driveFs.setMounted(true);
    return true;
}

void stopHost() {
    driveFs.setMounted(false);
    if (pdrv != FF_DRV_NOT_USED) {
        const char drive[] = {char('0' + pdrv), ':', 0};
        f_mount(nullptr, drive, 0);
        ff_diskio_unregister(pdrv);
        esp_vfs_fat_unregister_path(kMount);
        pdrv = FF_DRV_NOT_USED;
    }
    if (claimed) usb_host_interface_release(client, device, iface);
    claimed = false;
    if (xfer) usb_host_transfer_free(xfer);
    xfer = nullptr;
    if (device) usb_host_device_close(client, device);
    device = nullptr;
    if (client) {
        pump(0);
        usb_host_client_deregister(client);
        client = nullptr;
    }
    // The library only uninstalls once every device is freed and its event flags were collected.
    if (installed && usb_host_device_free_all() == ESP_ERR_NOT_FINISHED) {
        uint32_t flags = 0;
        for (int i = 0; i < 20 && !(flags & USB_HOST_LIB_EVENT_FLAGS_ALL_FREE); i++)
            usb_host_lib_handle_events(pdMS_TO_TICKS(50), &flags);
    }
    for (int i = 0; installed && i < 20 && usb_host_uninstall() == ESP_ERR_INVALID_STATE; i++) {
        uint32_t flags;
        usb_host_lib_handle_events(pdMS_TO_TICKS(10), &flags);
    }
    installed = false;
}

bool startHost() {
    usb_host_config_t host = {};
    host.intr_flags = ESP_INTR_FLAG_LEVEL1; // peripheral_map 0 is the default port (high-speed on the P4)
    host.enum_filter_cb = acceptDevice;
    usb_host_client_config_t config = {};
    config.max_num_event_msg = 5;
    config.async.client_event_callback = onClientEvent;
    newAddress = 0;
    linkErrors = 0;
    bool mounted = false;
    installed = step("host install", usb_host_install(&host));
    if (installed && step("client register", usb_host_client_register(&config, &client))) {
        flushLog();
        const uint32_t start = launcherMillis();
        while (!newAddress && launcherMillis() - start < 15000 && !check(EscPress)) {
            pump(20);
            logPort();
#if USB_DRIVE_SHARED_PHY
            if (!newAddress) retryStuckPort();
#endif
        }
        USB_LOG("address=%u", newAddress);
        if (!newAddress) logBus();
        flushLog();
        mounted = newAddress && mountDrive();
    }
    USB_LOG("mounted=%d", mounted);
    flushLog();
    return mounted;
}
} // namespace

fs::FS &usbDrive = driveFs;

void __attribute__((weak)) usbHostPower(bool) {}

bool usbDriveBegin() {
#if USB_DRIVE_LOG
    if (!sdcardMounted) setupSdCard();
    if (logLen > sizeof(logText) / 2) logLen = logSaved = 0;
#endif
    displayRedStripe("Insert USB drive");
#if USB_DRIVE_TAKES_SERIAL
    Serial.flush();
    Serial.end();
#endif
#if USB_DRIVE_SHARED_PHY
    // Serial.end() leaves D+ and D- as open-drain outputs at 0, which is not for a host to find there.
    gpio_config_as_analog((gpio_num_t)USB_INT_PHY0_DM_GPIO_NUM);
    gpio_config_as_analog((gpio_num_t)USB_INT_PHY0_DP_GPIO_NUM);
#endif
#if USB_DRIVE_LOG
    lastPort = portChanges = 0;
    USB_LOG(
        "--- " LAUNCHER " heap=%u dma=%u",
        (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
        (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DMA)
    );
#endif
    usbHostPower(true);
    // A drive that stops answering is only brought back by starting over.
    bool mounted = false;
    for (int i = 0; i < 4 && !(mounted = startHost()) && linkErrors; i++) {
        stopHost();
        usbHostPower(false);
        launcherDelayMs(300);
        usbHostPower(true);
    }
    if (!mounted) {
        usbDriveEnd();
        displayError("No FAT32 USB drive");
    }
    return mounted;
}

void usbDriveEnd() {
    stopHost();
    usbHostPower(false); // before the port can go back to a PC, which powers it itself
#if USB_DRIVE_TAKES_SERIAL
    restoreUsbSerial();
#endif
}
#endif

#include "usb_drive.h"

#if defined(SOC_USB_OTG_SUPPORTED) && !defined(DISABLE_MASS_STORAGE)
#include "display.h"
#include "idf/launcher_platform.h"
#include "massStorage.h"
#include "mykeyboard.h"
#include <diskio_impl.h>
#include <esp_intr_alloc.h>
#include <esp_vfs_fat.h>
#include <usb/usb_helpers.h>
#include <usb/usb_host.h>
#include <vfs_api.h>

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
BYTE pdrv = FF_DRV_NOT_USED;

void onClientEvent(const usb_host_client_event_msg_t *msg, void *) {
    if (msg->event == USB_HOST_CLIENT_EVENT_NEW_DEV && !newAddress) newAddress = msg->new_dev.address;
}

void onTransferDone(usb_transfer_t *) { xferDone = true; }

// The prebuilt libs enable CONFIG_USB_HOST_ENABLE_ENUM_FILTER_CALLBACK, and with it a null filter
// rejects every device.
bool acceptDevice(const usb_device_desc_t *, uint8_t *) { return true; }

void pump(uint32_t ms) {
    uint32_t flags;
    usb_host_lib_handle_events(0, &flags);
    usb_host_client_handle_events(client, pdMS_TO_TICKS(ms));
}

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
    control(0x21, 0xFF, iface);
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
    if (usb_host_device_open(client, newAddress, &device) != ESP_OK || !findMscInterface()) return false;
    if (usb_host_transfer_alloc(kXferSize, 0, &xfer) != ESP_OK) return false;
    claimed = usb_host_interface_claim(client, device, iface, 0) == ESP_OK;
    if (!claimed) return false;

    uint8_t inquiry[36];
    scsi(0x12, sizeof(inquiry) << 8, 0, inquiry, sizeof(inquiry)); // some drives stay busy without it
    int tries = 50;
    while (!scsi(0x00, 0, 0, nullptr, 0)) { // test unit ready
        if (--tries == 0) return false;
        requestSense();
        launcherDelayMs(100);
    }
    uint32_t capacity[2]; // last block, block size
    if (!scsi(0x25, 0, 0, capacity, sizeof(capacity))) return false;
    blockCount = __builtin_bswap32(capacity[0]) + 1; // wraps to 0 above 2 TB
    blockSize = __builtin_bswap32(capacity[1]);
    if (!blockCount || blockSize < 512 || blockSize > kXferSize) return false;

    if (ff_diskio_get_drive(&pdrv) != ESP_OK) return false;
    static const ff_diskio_impl_t diskio = {diskStatus, diskStatus, diskRead, diskWrite, diskIoctl};
    ff_diskio_register(pdrv, &diskio);
    const char drive[] = {char('0' + pdrv), ':', 0};
    const esp_vfs_fat_conf_t conf = {.base_path = kMount, .fat_drive = drive, .max_files = 5};
    FATFS *fatfs = nullptr;
    if (esp_vfs_fat_register(&conf, &fatfs) != ESP_OK || f_mount(fatfs, drive, 1) != FR_OK) return false;
    driveFs.setMounted(true);
    return true;
}
} // namespace

fs::FS &usbDrive = driveFs;

bool usbDriveBegin() {
    displayRedStripe("Insert USB drive");
#if USB_DRIVE_TAKES_SERIAL
    Serial.flush();
    Serial.end();
#endif
    usb_host_config_t host = {};
    host.intr_flags = ESP_INTR_FLAG_LEVEL1; // peripheral_map 0 is the default port (high-speed on the P4)
    host.enum_filter_cb = acceptDevice;
    usb_host_client_config_t config = {};
    config.max_num_event_msg = 5;
    config.async.client_event_callback = onClientEvent;
    newAddress = 0;
    bool mounted = false;
    installed = usb_host_install(&host) == ESP_OK;
    if (installed && usb_host_client_register(&config, &client) == ESP_OK) {
        const uint32_t start = launcherMillis();
        while (!newAddress && launcherMillis() - start < 15000 && !check(EscPress)) pump(20);
        mounted = newAddress && mountDrive();
    }
    if (!mounted) {
        usbDriveEnd();
        displayError("No FAT32 USB drive");
    }
    return mounted;
}

void usbDriveEnd() {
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
#if USB_DRIVE_TAKES_SERIAL
    restoreUsbSerial();
#endif
}
#endif

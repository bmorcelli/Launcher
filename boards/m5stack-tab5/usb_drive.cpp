#include "usb_drive.h"
#include "idf/launcher_platform.h"
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <usb/msc_host_vfs.h>
#include <usb/usb_host.h>
#include <vfs_api.h>

static constexpr const char *USB_DRIVE_MOUNT = "/usb";
static constexpr uint32_t USB_DRIVE_GONE = 0; // USB addresses start at 1

namespace {
struct UsbDriveFS : public fs::FS {
    UsbDriveFS() : fs::FS(fs::FSImplPtr(new VFSImpl())) {}
    void setMounted(bool mounted) { _impl->mountpoint(mounted ? USB_DRIVE_MOUNT : nullptr); }
};
UsbDriveFS driveFs;
TaskHandle_t mountTask = nullptr;
SemaphoreHandle_t driveLock = nullptr; // held while mounting, unmounting or browsing
msc_host_device_handle_t device = nullptr;
msc_host_vfs_handle_t vfs = nullptr;
} // namespace

fs::FS &usbDrive = driveFs;
volatile bool usbDriveMounted = false;

static void unmountDrive() {
    driveFs.setMounted(false);
    if (vfs) msc_host_vfs_unregister(vfs);
    vfs = nullptr;
    if (device) msc_host_uninstall_device(device);
    device = nullptr;
}

static void mountDrive(uint8_t address) {
    esp_err_t err = msc_host_install_device(address, &device);
    if (err != ESP_OK) {
        device = nullptr;
        launcherConsolePrintf("USB drive: device install failed 0x%X\n", err);
        return;
    }
    esp_vfs_fat_mount_config_t config = {};
    config.max_files = 5;
    err = msc_host_vfs_register(device, USB_DRIVE_MOUNT, &config, &vfs);
    if (err != ESP_OK) {
        vfs = nullptr;
        launcherConsolePrintf("USB drive: mount failed 0x%X (not FAT32?)\n", err);
        unmountDrive();
        return;
    }
    driveFs.setMounted(true);
    usbDriveMounted = true;

    msc_host_device_info_t info = {};
    msc_host_get_device_info(device, &info);
    launcherConsolePrintf(
        "USB drive: mounted, %u MB\n",
        (unsigned)((uint64_t)info.sector_count * info.sector_size / (1024 * 1024))
    );
}

// Runs in the MSC driver's task, which has to stay free to complete the mount's transfers.
static void onMscEvent(const msc_host_event_t *event, void *) {
    if (event->event == msc_host_event_t::MSC_DEVICE_CONNECTED)
        xTaskNotify(mountTask, event->device.address, eSetValueWithOverwrite);
    else if (event->event == msc_host_event_t::MSC_DEVICE_DISCONNECTED)
        xTaskNotify(mountTask, USB_DRIVE_GONE, eSetValueWithOverwrite);
}

static void mountTaskLoop(void *) {
    uint32_t address;
    while (true) {
        xTaskNotifyWait(0, 0, &address, portMAX_DELAY);
        usbDriveMounted = false;
        if (address == USB_DRIVE_GONE) launcherConsolePrintf("USB drive: removed\n");
        xSemaphoreTake(driveLock, portMAX_DELAY);
        unmountDrive();
        if (address != USB_DRIVE_GONE) mountDrive(address);
        xSemaphoreGive(driveLock);
    }
}

static void hostTaskLoop(void *) {
    uint32_t flags;
    while (true) usb_host_lib_handle_events(portMAX_DELAY, &flags);
}

// The prebuilt libs enable CONFIG_USB_HOST_ENABLE_ENUM_FILTER_CALLBACK, and with that option a
// null filter silently rejects every device instead of accepting it.
static bool acceptDevice(const usb_device_desc_t *, uint8_t *) { return true; }

bool usbDriveAcquire() {
    if (!usbDriveMounted) return false;
    xSemaphoreTake(driveLock, portMAX_DELAY);
    if (usbDriveMounted) return true;
    xSemaphoreGive(driveLock);
    return false;
}

void usbDriveRelease() { xSemaphoreGive(driveLock); }

bool usbDriveBegin() {
    // The port's 5V is already on: _setup_gpio() calls M5.Power.setExtOutput(true).
    usb_host_config_t host = {};
    host.intr_flags = ESP_INTR_FLAG_LEVEL1; // peripheral_map 0 selects the high-speed controller
    host.enum_filter_cb = acceptDevice;
    esp_err_t err = usb_host_install(&host);
    if (err != ESP_OK) {
        launcherConsolePrintf("USB drive: host install failed 0x%X\n", err);
        return false;
    }
    driveLock = xSemaphoreCreateMutex();
    xTaskCreate(hostTaskLoop, "usb_host", 4096, nullptr, 5, nullptr);
    xTaskCreate(mountTaskLoop, "usb_mount", 6144, nullptr, 4, &mountTask);

    msc_host_driver_config_t msc = {};
    msc.create_backround_task = true;
    msc.task_priority = 5;
    msc.stack_size = 4096;
    msc.core_id = tskNO_AFFINITY;
    msc.callback = onMscEvent;
    err = msc_host_install(&msc);
    if (err != ESP_OK) launcherConsolePrintf("USB drive: MSC driver failed 0x%X\n", err);
    return err == ESP_OK;
}

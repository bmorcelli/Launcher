#include "p4x_network.h"
#include "display.h"
#include "idf/idf_wifi.h"
#include "idf/launcher_platform.h"
#include "onlineLauncher.h"
#include "webInterface.h"
#include <atomic>
#include <driver/sdmmc_host.h>
#include <sd_protocol_defs.h>

namespace {
std::atomic_flag probing = ATOMIC_FLAG_INIT;

// A172 has no dedicated presence switch. Verify an SDIO function answers
// CMD5 before handing the slot to ESP-Hosted, which can panic on an empty
// socket. A valid R4 says nothing about the slave firmware, so keep the
// guarded ESP-Hosted handshake as well. The TF slot is on a separate SPI bus.
bool c6Responds() {
    constexpr int slot = SDMMC_HOST_SLOT_1;
    gpio_config_t reset = {};
    reset.pin_bit_mask = 1ULL << SDIO2_RST;
    reset.mode = GPIO_MODE_OUTPUT;
    if (gpio_config(&reset) != ESP_OK) return false;
    launcherGpioWrite(SDIO2_RST, 0);
    launcherDelayMs(100);
    launcherGpioWrite(SDIO2_RST, 1);
    launcherDelayMs(1200);

    sdmmc_slot_config_t pins = SDMMC_SLOT_CONFIG_DEFAULT();
    pins.width = 4;
    pins.clk = static_cast<gpio_num_t>(SDIO2_CLK);
    pins.cmd = static_cast<gpio_num_t>(SDIO2_CMD);
    pins.d0 = static_cast<gpio_num_t>(SDIO2_D0);
    pins.d1 = static_cast<gpio_num_t>(SDIO2_D1);
    pins.d2 = static_cast<gpio_num_t>(SDIO2_D2);
    pins.d3 = static_cast<gpio_num_t>(SDIO2_D3);
    pins.d4 = pins.d5 = pins.d6 = pins.d7 = GPIO_NUM_NC;
    if (sdmmc_host_init() != ESP_OK) return false;
    if (sdmmc_host_init_slot(slot, &pins) != ESP_OK) {
        sdmmc_host_deinit();
        return false;
    }
    bool present = false;
    // IDF 6.1 initializes the slot at 400 kHz on its first transaction.
    // Setting the rate early marks the clock ready before it has a source.
    // Check the negotiated divider without skipping that initialization.
    int probeKhz = 0;
    if (sdmmc_host_get_real_freq(slot, &probeKhz) == ESP_OK && probeKhz > 0 && probeKhz <= 400) {
        for (int attempt = 0; attempt < 4 && !present; ++attempt) {
            if (attempt) launcherDelayMs(250);
            sdmmc_command_t idle = {};
            idle.opcode = MMC_GO_IDLE_STATE;
            idle.flags = SCF_CMD_BC | SCF_RSP_R0;
            idle.timeout_ms = 100;
            if (sdmmc_host_do_transaction(slot, &idle) != ESP_OK) continue;
            launcherDelayMs(10);
            sdmmc_command_t cmd = {};
            cmd.opcode = SD_IO_SEND_OP_COND;
            cmd.flags = SCF_CMD_BCR | SCF_RSP_R4;
            cmd.timeout_ms = 100;
            present = sdmmc_host_do_transaction(slot, &cmd) == ESP_OK && cmd.error == ESP_OK &&
                      SD_IO_OCR_NUM_FUNCTIONS(cmd.response[0]) != 0 && cmd.response[0] != UINT32_MAX;
        }
    }
    return sdmmc_host_deinit_slot(slot) == ESP_OK && present;
}

bool waitEthernet() {
    if (p4xEthernetReady()) return true;
    if (!p4xEthernetStart()) {
        displayError("Ethernet init failed");
        return false;
    }
    displayRedStripe("Ethernet DHCP...");
    const auto start = launcherMillis();
    while (launcherMillis() - start < 12000) {
        if (p4xEthernetReady()) return true;
        if (check(EscPress)) return false;
        launcherDelayMs(50);
    }
    displayError("Check cable and DHCP");
    return false;
}
} // namespace

void p4xNetworkSetup() {
    // The base C157 has no radio. Never probe SDIO during power-up.
    hostedWifiAvailable = false;
    if (!p4xEthernetStart()) launcherConsolePrintln("Ethernet could not start");
}

bool p4xEnableWifi() {
    if (probing.test_and_set()) return false;
    if (!hostedWifiAvailable && c6Responds()) {
        launcherConsolePrintln("Starting optional A172 C6");
        launcherWifiInitHostedSdioGuarded(
            SDIO2_CLK, SDIO2_CMD, SDIO2_D0, SDIO2_D1, SDIO2_D2, SDIO2_D3, SDIO2_RST
        );
    }
    const bool ready = hostedWifiAvailable;
    probing.clear();
    return ready;
}

P4xLink p4xChooseNetwork(bool webUi) {
    if (!webUi) {
        if (p4xEthernetReady()) return P4xLink::Ethernet;
        if (launcherWifiIsConnected()) return P4xLink::Station;
    }

    // Keep this list local. connectWifi uses Launcher's global options vector.
    P4xLink choice = P4xLink::Offline;
    std::vector<Option> links = {
        {p4xEthernetReady() ? "Ethernet (ready)" : "Ethernet", [&]() { choice = P4xLink::Ethernet; }},
        {"Wi-Fi (A172 C6)",                                    [&]() { choice = P4xLink::Station; } },
    };
    if (webUi) links.push_back({"AP mode (A172 C6)", [&]() { choice = P4xLink::AccessPoint; }});
    links.push_back({"Main Menu", []() { returnToMenu = true; }});
    loopOptions(links);
    if (choice == P4xLink::Offline) return choice;
    if (choice == P4xLink::Ethernet) return waitEthernet() ? choice : P4xLink::Offline;

    if (!hostedWifiAvailable) {
        displayRedStripe("Starting A172 C6...");
        if (!p4xEnableWifi()) {
            displayError("C6 unavailable");
            return P4xLink::Offline;
        }
    }
    if (choice == P4xLink::Station && !launcherWifiIsConnected() && !connectWifi()) return P4xLink::Offline;
    return choice;
}

void p4xWebUi() {
    const auto link = p4xChooseNetwork(true);
    if (link == P4xLink::Offline) return;
    startWebUi("", 0, link == P4xLink::AccessPoint);
}

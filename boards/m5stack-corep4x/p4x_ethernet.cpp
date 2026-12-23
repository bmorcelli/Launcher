#include "p4x_ethernet.h"
#include "idf/launcher_platform.h"

#include "esp_eth.h"
#include "esp_event.h"
#include "esp_netif.h"
#include <atomic>
#include <cstdio>

namespace {
constexpr int phyReset = 52;
std::atomic_flag started = ATOMIC_FLAG_INIT;
std::atomic<esp_netif_t *> lan{nullptr};

esp_netif_t *startEmac() {
    // M5IOE1 has enabled L3B. IP101GRI holds its 50 MHz reference clock
    // off during reset. Use the M5Stack factory demo's cold-start delays.
    launcherDelayMs(200);
    gpio_config_t reset = {};
    reset.pin_bit_mask = 1ULL << phyReset;
    reset.mode = GPIO_MODE_OUTPUT;
    if (gpio_config(&reset) != ESP_OK) return nullptr;
    launcherGpioWrite(phyReset, 0);
    launcherDelayMs(50);
    launcherGpioWrite(phyReset, 1);
    launcherDelayMs(100);

    eth_esp32_emac_config_t emac = ETH_ESP32_EMAC_DEFAULT_CONFIG();
    emac.smi_gpio.mdc_num = 31;
    emac.smi_gpio.mdio_num = 36;
    emac.clock_config.rmii.clock_mode = EMAC_CLK_EXT_IN;
    emac.clock_config.rmii.clock_gpio = 32;
    auto &rmii = emac.emac_dataif_gpio.rmii;
    rmii.tx_en_num = 33;
    rmii.txd0_num = 41;
    rmii.txd1_num = 35;
    rmii.crs_dv_num = 28;
    rmii.rxd0_num = 29;
    rmii.rxd1_num = 30;

    eth_mac_config_t macCfg = ETH_MAC_DEFAULT_CONFIG();
    eth_phy_config_t phyCfg = ETH_PHY_DEFAULT_CONFIG();
    phyCfg.phy_addr = 1;
    phyCfg.reset_gpio_num = -1; // already reset before starting the MAC
    auto *mac = esp_eth_mac_new_esp32(&emac, &macCfg);
    auto *phy = esp_eth_phy_new_generic(&phyCfg); // IDF 6 Arduino IP101 backend
    esp_eth_config_t driverCfg = ETH_DEFAULT_CONFIG(mac, phy);
    esp_eth_handle_t driver = nullptr;
    esp_eth_netif_glue_handle_t glue = nullptr;
    esp_netif_config_t netCfg = ESP_NETIF_DEFAULT_ETH();
    esp_netif_t *net = nullptr;

    if (!mac || !phy || esp_eth_driver_install(&driverCfg, &driver) != ESP_OK) goto fail;
    net = esp_netif_new(&netCfg);
    if (!net) goto fail;
    // Keep the default DHCP client and link event handlers. Prefer a leased
    // wired interface over STA (100) without pinning the route on disconnect.
    esp_netif_set_route_prio(net, 110);
    glue = esp_eth_new_netif_glue(driver);
    if (!glue || esp_netif_attach(net, glue) != ESP_OK) goto fail;
    if (esp_eth_start(driver) == ESP_OK) return net;
    esp_eth_stop(driver);

fail:
    if (glue) esp_eth_del_netif_glue(glue);
    if (net) esp_netif_destroy(net);
    if (driver && esp_eth_driver_uninstall(driver) != ESP_OK) return nullptr;
    if (phy) phy->del(phy);
    if (mac) mac->del(mac);
    launcherGpioWrite(phyReset, 0);
    return nullptr;
}

void startTask(void *) {
    auto *net = startEmac();
    if (net) {
        lan.store(net);
    } else {
        launcherConsolePrintln("CoreP4X Ethernet initialization failed");
        started.clear();
    }
    vTaskDelete(nullptr);
}

bool initialized(esp_err_t result) { return result == ESP_OK || result == ESP_ERR_INVALID_STATE; }

bool readIp(esp_netif_ip_info_t &ip) {
    auto *net = lan.load();
    return net && esp_netif_is_netif_up(net) && esp_netif_get_ip_info(net, &ip) == ESP_OK && ip.ip.addr;
}
} // namespace

bool p4xEthernetStart() {
    if (started.test_and_set()) return true;
    // Auto-negotiation can take seconds without a cable. Never block the UI.
    if (initialized(esp_netif_init()) && initialized(esp_event_loop_create_default()) &&
        xTaskCreate(startTask, "p4x_eth", 4096, nullptr, 4, nullptr) == pdPASS)
        return true;
    started.clear();
    return false;
}

bool p4xEthernetReady() {
    esp_netif_ip_info_t ip = {};
    return readIp(ip);
}

std::string p4xEthernetIp() {
    esp_netif_ip_info_t ip = {};
    if (!readIp(ip)) return "";
    char out[16];
    snprintf(out, sizeof(out), IPSTR, IP2STR(&ip.ip));
    return out;
}

std::string p4xEthernetMac() {
    auto *net = lan.load();
    uint8_t mac[6];
    if (!net || esp_netif_get_mac(net, mac) != ESP_OK) return "";
    char out[18];
    snprintf(
        out, sizeof(out), "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]
    );
    return out;
}

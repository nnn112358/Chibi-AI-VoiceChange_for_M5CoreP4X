// Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
// Author: @nnn112358 (https://github.com/nnn112358)
// SPDX-License-Identifier: Apache-2.0
#include "ethernet.h"

#include "app_state.h"

#include <M5Unified.h>
#include <driver/gpio.h>
#include <esp_eth.h>
#include <esp_event.h>
#include <esp_log.h>
#include <esp_netif.h>
#include <utility/M5IOE1_Class.hpp>

#include <cstdio>

namespace corep4x {

namespace {

const char *TAG = "ethernet";

// CoreP4X wiring (docs.m5stack.com/en/arduino/corep4x/ethernet): IP101GRI, the PHY drives the 50 MHz RMII clock
constexpr int PIN_MDC = 31, PIN_MDIO = 36, PIN_REF_CLK = 32;
constexpr int PIN_CRS_DV = 28, PIN_RXD0 = 29, PIN_RXD1 = 30;
constexpr int PIN_TX_EN = 33, PIN_TXD0 = 41, PIN_TXD1 = 35;
constexpr int PIN_PHY_RST = 52;

std::mutex g_ip_mtx;
std::string g_ip = "-";

void set_ip(const std::string &ip) {
    {
        std::lock_guard<std::mutex> lk(g_ip_mtx);
        g_ip = ip;
    }
    app_state().ui_dirty = true;
}

void on_got_ip(void *, esp_event_base_t, int32_t, void *data) {
    const auto *ev = static_cast<ip_event_got_ip_t *>(data);
    char buf[32];
    std::snprintf(buf, sizeof(buf), IPSTR, IP2STR(&ev->ip_info.ip));
    ESP_LOGI(TAG, "http://%s/", buf);
    set_ip(buf);
}

void on_eth_event(void *, esp_event_base_t, int32_t id, void *) {
    if (id == ETHERNET_EVENT_DISCONNECTED) {
        ESP_LOGW(TAG, "link down");
        set_ip("-");
    }
}

}  // namespace

std::string net_ip() {
    std::lock_guard<std::mutex> lk(g_ip_mtx);
    return g_ip;
}

bool ethernet_begin() {
    // M5IOE1 PYG12 enables the L3B rail that feeds the Ethernet PHY (and IR, microSD); M5Unified leaves it alone
    auto &ioe = M5.getIOExpander(0);
    ioe.setHighImpedance(m5::M5IOE1_Class::gpio12, false);
    ioe.setDirection(m5::M5IOE1_Class::gpio12, true);
    ioe.digitalWrite(m5::M5IOE1_Class::gpio12, true);

    // RESET_N is pulled down on the board; the PHY outputs the RMII clock only after it is released
    gpio_config_t io = {};
    io.pin_bit_mask = 1ULL << PIN_PHY_RST;
    io.mode = GPIO_MODE_OUTPUT;
    ESP_ERROR_CHECK(gpio_config(&io));
    gpio_set_level((gpio_num_t)PIN_PHY_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level((gpio_num_t)PIN_PHY_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(50));

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_config_t ncfg = ESP_NETIF_DEFAULT_ETH();
    esp_netif_t *netif = esp_netif_new(&ncfg);

    eth_mac_config_t mac_cfg = ETH_MAC_DEFAULT_CONFIG();
    eth_esp32_emac_config_t emac = ETH_ESP32_EMAC_DEFAULT_CONFIG();
    emac.smi_gpio.mdc_num = PIN_MDC;
    emac.smi_gpio.mdio_num = PIN_MDIO;
    emac.clock_config.rmii.clock_mode = EMAC_CLK_EXT_IN;
    emac.clock_config.rmii.clock_gpio = (emac_rmii_clock_gpio_t)PIN_REF_CLK;
    emac.emac_dataif_gpio.rmii.tx_en_num = PIN_TX_EN;
    emac.emac_dataif_gpio.rmii.txd0_num = PIN_TXD0;
    emac.emac_dataif_gpio.rmii.txd1_num = PIN_TXD1;
    emac.emac_dataif_gpio.rmii.crs_dv_num = PIN_CRS_DV;
    emac.emac_dataif_gpio.rmii.rxd0_num = PIN_RXD0;
    emac.emac_dataif_gpio.rmii.rxd1_num = PIN_RXD1;
    esp_eth_mac_t *mac = esp_eth_mac_new_esp32(&emac, &mac_cfg);

    eth_phy_config_t phy_cfg = ETH_PHY_DEFAULT_CONFIG();
    phy_cfg.phy_addr = ESP_ETH_PHY_ADDR_AUTO;
    phy_cfg.reset_gpio_num = -1;  // released above
    esp_eth_phy_t *phy = esp_eth_phy_new_ip101(&phy_cfg);

    esp_eth_config_t cfg = ETH_DEFAULT_CONFIG(mac, phy);
    esp_eth_handle_t eth = nullptr;
    if (!mac || !phy || esp_eth_driver_install(&cfg, &eth) != ESP_OK) {
        ESP_LOGE(TAG, "Ethernet driver install failed");
        return false;
    }
    ESP_ERROR_CHECK(esp_netif_attach(netif, esp_eth_new_netif_glue(eth)));
    ESP_ERROR_CHECK(esp_event_handler_register(ETH_EVENT, ESP_EVENT_ANY_ID, on_eth_event, nullptr));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, on_got_ip, nullptr));
    ESP_ERROR_CHECK(esp_eth_start(eth));
    return true;
}

}  // namespace corep4x

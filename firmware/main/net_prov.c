#include "net_prov.h"
#include "identity.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "network_provisioning/manager.h"
#include "network_provisioning/scheme_ble.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "net";

#define PROV_QR_VERSION   "v1"
#define PROV_TRANSPORT    "ble"

static net_status_t s_status = NET_ST_WAIT_PHONE;
static char s_ip[16];
static char s_ble_name[16];
static char s_qr[192];
static bool s_show_qr = true;

static void set_status(net_status_t st)
{
    s_status = st;
    if (st == NET_ST_ONLINE) {
        s_show_qr = false;
    }
}

static void event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    if (base == NETWORK_PROV_EVENT) {
        switch (id) {
        case NETWORK_PROV_START:
            ESP_LOGI(TAG, "BLE provisioning started as %s", s_ble_name);
            break;
        case NETWORK_PROV_WIFI_CRED_RECV: {
            const wifi_sta_config_t *cfg = (const wifi_sta_config_t *)data;
            ESP_LOGI(TAG, "got SSID %s", (const char *)cfg->ssid);
            set_status(NET_ST_CONNECTING);
            break;
        }
        case NETWORK_PROV_WIFI_CRED_FAIL:
            ESP_LOGE(TAG, "Wi-Fi credentials failed");
            network_prov_mgr_reset_wifi_sm_state_on_failure();
            set_status(NET_ST_FAIL);
            break;
        case NETWORK_PROV_WIFI_CRED_SUCCESS:
            ESP_LOGI(TAG, "Wi-Fi credentials accepted");
            break;
        case NETWORK_PROV_END:
            network_prov_mgr_deinit();
            break;
        default:
            break;
        }
        return;
    }

    if (base == PROTOCOMM_TRANSPORT_BLE_EVENT) {
        if (id == PROTOCOMM_TRANSPORT_BLE_CONNECTED) {
            ESP_LOGI(TAG, "phone BLE connected");
            set_status(NET_ST_PHONE_ON);
        }
        return;
    }

    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        if (!s_show_qr) {
            esp_wifi_connect();
        }
        return;
    }
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        if (!s_show_qr) {
            ESP_LOGW(TAG, "Wi-Fi dropped, retry");
            if (s_status == NET_ST_ONLINE) {
                s_status = NET_ST_CONNECTING;
                s_ip[0] = '\0';
            }
            esp_wifi_connect();
        }
        return;
    }
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *event = (const ip_event_got_ip_t *)data;
        snprintf(s_ip, sizeof(s_ip), IPSTR, IP2STR(&event->ip_info.ip));
        ESP_LOGI(TAG, "got IP %s", s_ip);
        set_status(NET_ST_ONLINE);
    }
}

static void make_ble_name(void)
{
    uint8_t mac[6] = {0};
    esp_wifi_get_mac(WIFI_IF_STA, mac);
    snprintf(s_ble_name, sizeof(s_ble_name), "PROV_%02X%02X%02X", mac[3], mac[4], mac[5]);
}

static void make_qr_payload(void)
{
    snprintf(s_qr, sizeof(s_qr),
             "{\"ver\":\"%s\",\"name\":\"%s\",\"pop\":\"%s\",\"transport\":\"%s\",\"security\":1}",
             PROV_QR_VERSION, s_ble_name, identity_pop(), PROV_TRANSPORT);
    ESP_LOGI(TAG, "prov QR ready for %s", s_ble_name);
}

void net_prov_init(void)
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    ESP_ERROR_CHECK(esp_event_handler_register(NETWORK_PROV_EVENT, ESP_EVENT_ANY_ID, &event_handler, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(PROTOCOMM_TRANSPORT_BLE_EVENT, ESP_EVENT_ANY_ID, &event_handler, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &event_handler, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &event_handler, NULL));

    esp_netif_create_default_wifi_sta();
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    make_ble_name();
    make_qr_payload();

    network_prov_mgr_config_t prov_cfg = {
        .scheme = network_prov_scheme_ble,
        .scheme_event_handler = NETWORK_PROV_SCHEME_BLE_EVENT_HANDLER_FREE_BTDM,
        .network_prov_wifi_conn_cfg = {
            .wifi_conn_attempts = 5,
        },
    };
    ESP_ERROR_CHECK(network_prov_mgr_init(prov_cfg));

    bool provisioned = false;
    ESP_ERROR_CHECK(network_prov_mgr_is_wifi_provisioned(&provisioned));
    if (provisioned) {
        ESP_LOGI(TAG, "already provisioned, start STA");
        s_show_qr = false;
        s_status = NET_ST_CONNECTING;
        ESP_ERROR_CHECK(network_prov_mgr_deinit());
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
        ESP_ERROR_CHECK(esp_wifi_start());
        return;
    }

    s_show_qr = true;
    s_status = NET_ST_WAIT_PHONE;

    uint8_t custom_service_uuid[] = {
        0xb4, 0xdf, 0x5a, 0x1c, 0x3f, 0x6b, 0xf4, 0xbf,
        0xea, 0x4a, 0x82, 0x03, 0x04, 0x90, 0x1a, 0x02,
    };
    network_prov_scheme_ble_set_service_uuid(custom_service_uuid);

    const char *pop = identity_pop();
    network_prov_security_t security = NETWORK_PROV_SECURITY_1;
    ESP_ERROR_CHECK(network_prov_mgr_start_provisioning(
        security, (const void *)pop, s_ble_name, NULL));
}

net_status_t net_prov_status(void)
{
    return s_status;
}

const char *net_prov_ip(void)
{
    return s_ip;
}

const char *net_prov_qr_payload(void)
{
    return s_qr;
}

const char *net_prov_ble_name(void)
{
    return s_ble_name;
}

bool net_prov_show_qr(void)
{
    return s_show_qr;
}

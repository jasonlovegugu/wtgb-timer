#include "table_http.h"
#include "table_snap.h"
#include "identity.h"
#include "net_prov.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "mdns.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <stdlib.h>

static const char *TAG = "lan";
#define TABLE_HTTP_PORT  8080
#define TABLE_BODY_MAX   4096

static httpd_handle_t s_httpd;
static bool s_mdns;

static void add_cors(httpd_req_t *req)
{
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Methods", "GET,POST,OPTIONS");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Headers", "Content-Type");
}

static esp_err_t send_json(httpd_req_t *req, const char *body)
{
    add_cors(req);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, body);
}

static esp_err_t health_get(httpd_req_t *req)
{
    char body[192];
    snprintf(body, sizeof(body),
             "{\"ok\":true,\"ble\":\"%s\",\"mark\":\"%s\",\"ip\":\"%s\"}",
             net_prov_ble_name(), identity_mark(), net_prov_ip());
    return send_json(req, body);
}

static esp_err_t table_get(httpd_req_t *req)
{
    const table_snap_t *snap = table_snap_get();
    char body[96];
    snprintf(body, sizeof(body),
             "{\"ok\":true,\"valid\":%s,\"table\":%d,\"player_count\":%d}",
             snap->valid ? "true" : "false", snap->table, snap->player_count);
    return send_json(req, body);
}

static esp_err_t table_post(httpd_req_t *req)
{
    if (req->content_len <= 0 || req->content_len > TABLE_BODY_MAX) {
        httpd_resp_set_status(req, "413 Payload Too Large");
        return send_json(req, "{\"ok\":false}");
    }
    char *buf = malloc((size_t)req->content_len + 1);
    if (buf == NULL) {
        return ESP_ERR_NO_MEM;
    }
    int recvd = 0;
    while (recvd < req->content_len) {
        const int n = httpd_req_recv(req, buf + recvd, req->content_len - recvd);
        if (n <= 0) {
            free(buf);
            return ESP_FAIL;
        }
        recvd += n;
    }
    buf[req->content_len] = '\0';
    const bool ok = table_snap_apply_json(buf, (size_t)req->content_len);
    free(buf);
    if (!ok) {
        httpd_resp_set_status(req, "400 Bad Request");
        return send_json(req, "{\"ok\":false}");
    }
    return send_json(req, "{\"ok\":true}");
}

static esp_err_t options_ok(httpd_req_t *req)
{
    add_cors(req);
    httpd_resp_set_status(req, "204 No Content");
    return httpd_resp_send(req, NULL, 0);
}

static void make_hostname(char *out, size_t out_sz)
{
    const char *ble = net_prov_ble_name();
    const char *suffix = ble;
    if (strncmp(ble, "PROV_", 5) == 0) {
        suffix = ble + 5;
    }
    snprintf(out, out_sz, "wtgb-%s", suffix);
    for (char *p = out; *p; p++) {
        *p = (char)tolower((unsigned char)*p);
        if (!((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '-')) {
            *p = '-';
        }
    }
}

static void start_mdns(void)
{
    if (s_mdns) {
        return;
    }
    if (mdns_init() != ESP_OK) {
        ESP_LOGW(TAG, "mdns init failed");
        return;
    }
    char host[24];
    make_hostname(host, sizeof(host));
    mdns_hostname_set(host);
    mdns_instance_name_set(net_prov_ble_name());

    mdns_txt_item_t txt[] = {
        {"ble", (char *)net_prov_ble_name()},
        {"mark", (char *)identity_mark()},
        {"ip", (char *)net_prov_ip()},
    };
    if (mdns_service_add(NULL, "_wtgb-timer", "_tcp", TABLE_HTTP_PORT, txt, 3) != ESP_OK) {
        ESP_LOGW(TAG, "mdns service add failed");
        return;
    }
    s_mdns = true;
    ESP_LOGI(TAG, "mDNS %s.local _wtgb-timer._tcp ip %s", host, net_prov_ip());
}

static void start_httpd(void)
{
    if (s_httpd) {
        return;
    }
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port = TABLE_HTTP_PORT;
    cfg.lru_purge_enable = true;
    cfg.stack_size = 8192;
    if (httpd_start(&s_httpd, &cfg) != ESP_OK) {
        ESP_LOGE(TAG, "httpd start failed");
        s_httpd = NULL;
        return;
    }

    const httpd_uri_t health = {
        .uri = "/health",
        .method = HTTP_GET,
        .handler = health_get,
    };
    const httpd_uri_t get_table = {
        .uri = "/v1/table",
        .method = HTTP_GET,
        .handler = table_get,
    };
    const httpd_uri_t post_table = {
        .uri = "/v1/table",
        .method = HTTP_POST,
        .handler = table_post,
    };
    const httpd_uri_t opt_table = {
        .uri = "/v1/table",
        .method = HTTP_OPTIONS,
        .handler = options_ok,
    };
    httpd_register_uri_handler(s_httpd, &health);
    httpd_register_uri_handler(s_httpd, &get_table);
    httpd_register_uri_handler(s_httpd, &post_table);
    httpd_register_uri_handler(s_httpd, &opt_table);
    ESP_LOGI(TAG, "table HTTP on :%d", TABLE_HTTP_PORT);
}

void table_lan_init(void)
{
    table_snap_init();
}

void table_lan_poll(void)
{
    if (net_prov_status() != NET_ST_ONLINE || net_prov_ip()[0] == '\0') {
        return;
    }
    start_httpd();
    start_mdns();
}

#pragma once

#include <stdbool.h>

typedef enum {
    NET_ST_WAIT_PHONE = 0,
    NET_ST_PHONE_ON,
    NET_ST_CONNECTING,
    NET_ST_ONLINE,
    NET_ST_FAIL,
} net_status_t;

void net_prov_init(void);
net_status_t net_prov_status(void);
const char *net_prov_ip(void);
const char *net_prov_qr_payload(void);
const char *net_prov_ble_name(void);
bool net_prov_show_qr(void);

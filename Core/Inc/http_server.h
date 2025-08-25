#ifndef __HTTP_SERVER_H
#define __HTTP_SERVER_H

#include "lwip/opt.h"
#include "lwip/tcp.h"


typedef struct {
    char device_name[32];
    char ip_addr[16];
    char subnet[16];
    char gateway[16];
    uint8_t dhcp_enabled;
    uint8_t comm_mode;
} DeviceConfig;

void http_server_init(void);
uint8_t http_server_get_led_state(void);
DeviceConfig* http_server_get_config(void);

#endif /* __HTTP_SERVER_H */


// uWebSockets/uSockets/src/armcc_port.h
#pragma once

#ifdef __ARMCC_VERSION
// 1. 基本类型重定义
#include <stdint.h>
typedef int socklen_t;

// 2. BSD函数兼容声明
#define bsd_create_udp_packet_buffer bsd_create_udp_packet_buffer
void *bsd_create_udp_packet_buffer(void);
int bsd_would_block(void);

// 3. 禁用不支持的模块
#define LIBUS_NO_SSL 1
#define LIBUS_NO_ZLIB 1
#endif


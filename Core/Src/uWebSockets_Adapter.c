// uWebSockets_Adapter.c
#include "cmsis_os2.h"

// 1. 内存管理重定向
#define uWS_MALLOC(size) pvPortMalloc(size)
#define uWS_FREE(ptr) vPortFree(ptr)

// 2. 时间函数实现 (替换Linux时间函数)
uint64_t us_internal_epoch(void) {
    return (uint64_t)(osKernelGetTickCount() * 1000); // 微秒时间戳
}

// 3. 网络函数重定向
#include "lwip/sockets.h"
#define us_socket_t int  // 匹配LWIP类型
	

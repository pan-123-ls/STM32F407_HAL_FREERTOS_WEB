#include "http_server.h"
#include "lwip/tcp.h"
#include "lwip/pbuf.h"
#include "lwip/apps/fs.h"
#include <string.h>
#include <stdio.h>
#include "cmsis_os.h"
#include "stm32f4xx_hal.h"
#include "main.h"
#include "fsdata.h"
#include "usart.h"

// 全局TCP控制块指针
static struct tcp_pcb* http_pcb = NULL;

// 客户端连接结构（新增发送状态跟踪）
typedef struct {
    struct tcp_pcb* pcb;
    char request[1024];
    int request_len;
    uint8_t headers_sent;
    uint8_t close_after_sent;
    const char* send_buf;    // 待发送数据缓冲区
    size_t send_len;         // 总发送长度
    size_t send_pos;         // 当前发送位置
} HTTP_Connection;

// 设备状态
static uint8_t led_state = 0;
static DeviceConfig device_config;

// 函数声明
static err_t http_accept(void *arg, struct tcp_pcb *newpcb, err_t err);
static err_t http_recv(void *arg, struct tcp_pcb *tpcb, struct pbuf *p, err_t err);
static err_t http_send_data(HTTP_Connection *conn, const char *data, size_t len);
static err_t http_continue_send(HTTP_Connection *conn);  // 新增：续发函数
static err_t http_send_headers(struct tcp_pcb *tpcb, const char *content_type, size_t content_length);
static void http_process_request(HTTP_Connection *conn);
static void handle_post_config(HTTP_Connection *conn);
static void handle_get_api(const char *uri, HTTP_Connection *conn);
static void parse_form_data(const char *data, size_t len);
static void save_config(void);
static void load_config(void);

/**
  * @brief  HTTP服务器初始化
  * @retval None
  */
void http_server_init(void)
{
    printf("Initializing HTTP server...\n");
    
    if(http_pcb) {
        tcp_close(http_pcb);
        http_pcb = NULL;
        printf("Closed existing HTTP instance\n");
    }
    
    // 加载设备配置
    load_config();
    
    // 创建TCP控制块
    http_pcb = tcp_new();
    if (!http_pcb) {
        printf("Failed to create HTTP PCB\n");
        return;
    }
    
    // 绑定到80端口
    err_t err = tcp_bind(http_pcb, IP_ADDR_ANY, 80);
    if (err != ERR_OK) {
        printf("Failed to bind HTTP PCB (error %d)\n", err);
        tcp_close(http_pcb);
        return;
    }
    
    // 开始监听
    http_pcb = tcp_listen(http_pcb);
    if (!http_pcb) {
        printf("Failed to listen on HTTP port\n");
        return;
    }
    
    // 设置接受连接回调
    tcp_accept(http_pcb, http_accept);
    
    printf("HTTP Server started on port 80\n");
    
    if (http_pcb) {
        printf("HTTP server listening on port 80\n");
    } else {
        printf("HTTP server failed to start\n");
    }
}

// 发送回调函数（实现续发逻辑）
static err_t http_sent(void *arg, struct tcp_pcb *tpcb, u16_t len)
{
    HTTP_Connection *conn = (HTTP_Connection *)arg;
    if (!conn) return ERR_OK;
    
    // 继续发送剩余数据
    return http_continue_send(conn);
}

/**
  * @brief  接受新连接
  * @param  arg: 用户参数
  * @param  newpcb: 新的PCB
  * @param  err: 错误码
  * @retval 错误码
  */
static err_t http_accept(void *arg, struct tcp_pcb *newpcb, err_t err)
{
    LWIP_UNUSED_ARG(arg);
    LWIP_UNUSED_ARG(err);
    
    printf("[ACCEPT] New connection from %s:%d\n", 
           ipaddr_ntoa(&newpcb->remote_ip), newpcb->remote_port);
    
    // 分配连接结构
    HTTP_Connection *conn = (HTTP_Connection *)mem_malloc(sizeof(HTTP_Connection));
    if (!conn) {
        printf("Failed to allocate connection\n");
        tcp_abort(newpcb);
        return ERR_MEM;
    }
    
    // 初始化连接结构
    memset(conn, 0, sizeof(HTTP_Connection));
    conn->pcb = newpcb;
    conn->request_len = 0;
    conn->headers_sent = 0;
    conn->close_after_sent = 0;
    conn->send_buf = NULL;
    conn->send_len = 0;
    conn->send_pos = 0;
    
    // 设置回调和用户参数
    tcp_arg(newpcb, conn);  // 设置用户参数
    tcp_recv(newpcb, http_recv);
    tcp_sent(newpcb, http_sent);
    
    // 优化TCP参数
    tcp_backlog_delayed(newpcb);
    tcp_nagle_disable(newpcb);
    newpcb->prio = TCP_PRIO_NORMAL;
    tcp_sndbuf(newpcb) = 2 * TCP_MSS;
    
    printf("[ACCEPT] Connection accepted (PCB: %p)\n", newpcb);

    return ERR_OK;
}

/**
  * @brief  接收数据
  * @param  arg: 用户参数
  * @param  tpcb: TCP PCB
  * @param  p: 接收到的数据缓冲区
  * @param  err: 错误码
  * @retval 错误码
  */
static err_t http_recv(void *arg, struct tcp_pcb *tpcb, struct pbuf *p, err_t err)
{
    HTTP_Connection *conn = (HTTP_Connection *)arg;
    
    if (!p || err != ERR_OK) {
        // 客户端断开连接，释放资源
        if (conn) {
            tcp_arg(tpcb, NULL);
            tcp_close(tpcb);
            mem_free(conn);
            printf("[RECV] Connection closed by client\n");
        }
        return ERR_OK;
    }
    
    // 处理接收到的数据
    if (p->tot_len > 0) {
        // 复制数据到请求缓冲区
        int to_copy = p->tot_len;
        if (conn->request_len + to_copy > sizeof(conn->request) - 1) {
            to_copy = sizeof(conn->request) - 1 - conn->request_len;
        }
        
        pbuf_copy_partial(p, conn->request + conn->request_len, to_copy, 0);
        conn->request_len += to_copy;
        conn->request[conn->request_len] = '\0';
        
        // 检查是否接收到完整请求
        if (strstr(conn->request, "\r\n\r\n") || strstr(conn->request, "\n\n")) {
            // 处理请求
            http_process_request(conn);
            
            // 重置缓冲区
            conn->request_len = 0;
            memset(conn->request, 0, sizeof(conn->request));
        }
    }
    
    pbuf_free(p);
    return ERR_OK;
}

// API处理函数：传感器数据
static void handle_api_sensors(HTTP_Connection *conn)
{
    printf("[API] Handling /api/sensors request\n");
    // 创建模拟传感器数据
    const char *json = "{\"temperature\":25.4,\"humidity\":45.2}";
    
    // 发送响应
    char headers[128];
    int hdr_len = snprintf(headers, sizeof(headers),
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: application/json\r\n"
        "Content-Length: %d\r\n\r\n",
        (int)strlen(json));
    
    http_send_data(conn, headers, hdr_len);
    http_send_data(conn, json, strlen(json));
    
    // 标记发送完成后关闭连接
    conn->close_after_sent = 1;
}

// API处理函数：LED控制
static void handle_api_control(HTTP_Connection *conn)
{
    // 解析 cmd 参数
    char *cmd_start = strstr(conn->request, "cmd=");
    if (cmd_start) {
        cmd_start += 4; // 跳过 "cmd="
        char *cmd_end = strchr(cmd_start, ' ');
        if (cmd_end) *cmd_end = '\0';
        
        // 处理控制命令
        if (strcmp(cmd_start, "LED_ON") == 0) {
            HAL_GPIO_WritePin(LED_GPIO_Port, LED_Pin, GPIO_PIN_SET);
        }
        else if (strcmp(cmd_start, "LED_OFF") == 0) {
            HAL_GPIO_WritePin(LED_GPIO_Port, LED_Pin, GPIO_PIN_RESET);
        }
    }
    
    // 发送响应
    const char *response = "{\"status\":\"OK\"}";
    char headers[128];
    int hdr_len = snprintf(headers, sizeof(headers),
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: application/json\r\n"
        "Content-Length: %d\r\n\r\n",
        (int)strlen(response));
    
    http_send_data(conn, headers, hdr_len);
    http_send_data(conn, response, strlen(response));
    
    // 标记发送完成后关闭连接
    conn->close_after_sent = 1;
}

/**
  * @brief  处理HTTP请求
  * @param  conn: HTTP连接
  * @retval None
  */
static void http_process_request(HTTP_Connection *conn)
{
    char *request = conn->request;
    printf("[PROCESS] Handling request: %.*s...\n", 100, request);
    
    // 解析请求方法
    if (strncmp(request, "GET ", 4) == 0) {
        char *uri = request + 4;
        char *end = strstr(uri, " ");
        if (end) *end = '\0';
        
        if (strcmp(uri, "/") == 0) {
            uri = "/index.html";  // 重定向到默认页面
        }
        
        if (strstr(uri, "/api/sensors") == uri) {
            handle_api_sensors(conn);
            return;
        }
        else if (strstr(uri, "/api/control") == uri) {
            handle_api_control(conn);
            return;
        }
        
        // 处理静态资源请求
        struct fs_file file;
        if (fs_open(&file, uri) == 0) {
            printf("[FILE] Serving: %s (size: %d bytes)\n", uri, file.len);
            // 设置正确的Content-Type
            const char *content_type = "text/plain";
            if (strstr(uri, ".html")) content_type = "text/html";
            else if (strstr(uri, ".css")) content_type = "text/css";
            else if (strstr(uri, ".js")) content_type = "application/javascript";
            else if (strstr(uri, ".png")) content_type = "image/png";
            else if (strstr(uri, ".jpg") || strstr(uri, ".jpeg")) content_type = "image/jpeg";
            else if (strstr(uri, ".gif")) content_type = "image/gif";
            else if (strstr(uri, ".ico")) content_type = "image/x-icon";
                
            // 发送HTTP头
            char headers[512];
            int len = snprintf(headers, sizeof(headers),
                "HTTP/1.1 200 OK\r\n"
                "Content-Type: %s\r\n"
                "Content-Length: %d\r\n\r\n",
                content_type, file.len);
            http_send_data(conn, headers, len);
            
            // 发送资源数据
            http_send_data(conn, (const char*)file.data, file.len);
            
            // 关闭文件
            fs_close(&file);
            // 标记发送完成后关闭连接
            conn->close_after_sent = 1;
        } else {
            // 404 Not Found
            const char *not_found = 
                "HTTP/1.1 404 Not Found\r\n"
                "Content-Type: text/plain\r\n"
                "Connection: close\r\n"
                "Content-Length: 13\r\n\r\n"
                "404 Not Found";
            http_send_data(conn, not_found, strlen(not_found));
            conn->close_after_sent = 1;
            printf("[404] File not found: %s\n", uri);
        }
    }
    else if (strncmp(request, "POST ", 5) == 0) {
        char *uri = request + 5;
        char *end = strstr(uri, " ");
        if (end) *end = '\0';
        
        if (strcmp(uri, "/config") == 0) {
            handle_post_config(conn);
        }
        else {
            // 404 Not Found
            const char *not_found = 
                "HTTP/1.1 404 Not Found\r\n"
                "Content-Type: text/plain\r\n"
                "Connection: close\r\n"
                "Content-Length: 13\r\n\r\n"
                "404 Not Found";
            http_send_data(conn, not_found, strlen(not_found));
            conn->close_after_sent = 1;
        }
    }
    else {
        // 不支持的方法
        const char *not_allowed = "HTTP/1.1 405 Method Not Allowed\r\nContent-Type: text/plain\r\nConnection: close\r\nContent-Length: 23\r\n\r\n405 Method Not Allowed";
        http_send_data(conn, not_allowed, strlen(not_allowed));
        conn->close_after_sent = 1;
    }
}

/**
  * @brief  处理POST /config请求
  * @param  conn: HTTP连接
  * @retval None
  */
static void handle_post_config(HTTP_Connection *conn)
{
    // 查找表单数据开始位置
    char *form_data = strstr(conn->request, "\r\n\r\n");
    if (!form_data) form_data = strstr(conn->request, "\n\n");
    
    if (form_data) {
        form_data += 4; // 跳过空行
        size_t form_len = conn->request_len - (form_data - conn->request);
        
        // 解析表单数据
        parse_form_data(form_data, form_len);
        
        // 保存配置
        save_config();
        
        // 重定向回配置页面
        const char *redirect = "HTTP/1.1 302 Found\r\nLocation: /config.html\r\nConnection: close\r\n\r\n";
        http_send_data(conn, redirect, strlen(redirect));
        conn->close_after_sent = 1;
    }
    else {
        // 错误的请求
        const char *bad_request = "HTTP/1.1 400 Bad Request\r\nContent-Type: text/plain\r\nConnection: close\r\nContent-Length: 15\r\n\r\n400 Bad Request";
        http_send_data(conn, bad_request, strlen(bad_request));
        conn->close_after_sent = 1;
    }
}

/**
  * @brief  处理API请求
  * @param  uri: 请求URI
  * @param  conn: HTTP连接
  * @retval None
  * @note 此函数当前未使用，保留作为备用实现
  */
static void handle_get_api(const char *uri, HTTP_Connection *conn)
{
    if (strcmp(uri, "/api/sensors") == 0) {
        // 模拟传感器数据
        float temp = 25.4f;
        float humid = 45.2f;
        
        // 创建JSON响应
        char json[128];
        snprintf(json, sizeof(json), 
                 "{\"temperature\":%.1f,\"humidity\":%.1f}", 
                 temp, humid);
        
        // 发送响应
        http_send_headers(conn->pcb, "application/json", strlen(json));
        http_send_data(conn, json, strlen(json));
        conn->close_after_sent = 1;
    }
    else if (strcmp(uri, "/api/led") == 0) {
        // 切换LED状态
        led_state = !led_state;
        GPIO_PinState pinState = led_state ? GPIO_PIN_SET : GPIO_PIN_RESET;
        HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin, pinState);
        
        // 响应
        const char *response = led_state ? 
            "{\"status\":\"OK\",\"led_state\":\"on\"}" : 
            "{\"status\":\"OK\",\"led_state\":\"off\"}";
        
        http_send_headers(conn->pcb, "application/json", strlen(response));
        http_send_data(conn, response, strlen(response));
        conn->close_after_sent = 1;
    }
    else {
        // 未知API
        const char *not_found = "HTTP/1.1 404 Not Found\r\nContent-Type: text/plain\r\nConnection: close\r\nContent-Length: 13\r\n\r\n404 Not Found";
        http_send_data(conn, not_found, strlen(not_found));
        conn->close_after_sent = 1;
    }
}

/**
  * @brief  解析表单数据
  * @param  data: 表单数据
  * @param  len: 数据长度
  * @retval None
  */
static void parse_form_data(const char *data, size_t len)
{
    char buffer[256];
    size_t to_copy = (len < sizeof(buffer) - 1) ? len : (sizeof(buffer) - 1);
    memcpy(buffer, data, to_copy);
    buffer[to_copy] = '\0';
    
    // 解析键值对
    char *token = strtok(buffer, "&");
    while (token) {
        char *eq = strchr(token, '=');
        if (eq) {
            *eq = '\0';
            char *key = token;
            char *value = eq + 1;
            
            // URL解码（简化版）
            char decoded_value[64];
            int j = 0;
            for (int i = 0; value[i] && j < sizeof(decoded_value) - 1; i++) {
                if (value[i] == '+') {
                    decoded_value[j++] = ' ';
                } else if (value[i] == '%' && i + 2 < strlen(value)) {
                    char hex[3] = {value[i+1], value[i+2], '\0'};
                    decoded_value[j++] = (char)strtol(hex, NULL, 16);
                    i += 2;
                } else {
                    decoded_value[j++] = value[i];
                }
            }
            decoded_value[j] = '\0';
            
            // 更新配置
            if (strcmp(key, "Name") == 0) {
                strncpy(device_config.device_name, decoded_value, sizeof(device_config.device_name) - 1);
            }
            else if (strcmp(key, "ip") == 0) {
                strncpy(device_config.ip_addr, decoded_value, sizeof(device_config.ip_addr) - 1);
            }
            else if (strcmp(key, "sub") == 0) {
                strncpy(device_config.subnet, decoded_value, sizeof(device_config.subnet) - 1);
            }
            else if (strcmp(key, "gw") == 0) {
                strncpy(device_config.gateway, decoded_value, sizeof(device_config.gateway) - 1);
            }
            else if (strcmp(key, "dhcp") == 0) {
                device_config.dhcp_enabled = (strcmp(decoded_value, "on") == 0) ? 1 : 0;
            }
            else if (strcmp(key, "cast") == 0) {
                device_config.comm_mode = (strcmp(decoded_value, "MulticastRadio") == 0) ? 1 : 0;
            }
        }
        
        token = strtok(NULL, "&");
    }
}

/**
  * @brief  保存配置
  * @retval None
  */
static void save_config(void)
{
    printf("Saving config...\n");
    printf("Device: %s\n", device_config.device_name);
    printf("IP: %s\n", device_config.ip_addr);
    printf("Subnet: %s\n", device_config.subnet);
    printf("Gateway: %s\n", device_config.gateway);
    printf("DHCP: %s\n", device_config.dhcp_enabled ? "Enabled" : "Disabled");
    printf("Comm Mode: %s\n", device_config.comm_mode ? "Multicast" : "Unicast");
}

/**
  * @brief  加载配置
  * @retval None
  */
static void load_config(void)
{
    // 默认配置
    strcpy(device_config.device_name, "STM32_Device");
    strcpy(device_config.ip_addr, "192.168.1.100");
    strcpy(device_config.subnet, "255.255.255.0");
    strcpy(device_config.gateway, "192.168.1.1");
    device_config.dhcp_enabled = 0;
    device_config.comm_mode = 0;
    
    printf("Loaded default config\n");
}

/**
  * @brief  发送HTTP头
  * @param  tpcb: TCP控制块
  * @param  content_type: 内容类型
  * @param  content_length: 内容长度
  * @retval 错误码
  */
static err_t http_send_headers(struct tcp_pcb *tpcb, const char *content_type, size_t content_length)
{
    char headers[256];
    int len = snprintf(headers, sizeof(headers),
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %d\r\n\r\n",
        content_type, (int)content_length);
    
    // 修复：使用tcp_get_arg获取用户参数（适用于某些LWIP版本）
    HTTP_Connection *conn;
    tcp_arg(tpcb, &conn);  // 获取用户参数到conn变量
    return http_send_data(conn, headers, len);
}

/**
  * @brief  初始化非阻塞发送（入口函数）
  * @param  conn: 连接结构
  * @param  data: 要发送的数据
  * @param  len: 数据长度
  * @retval 错误码
  */
static err_t http_send_data(HTTP_Connection *conn, const char *data, size_t len)
{
    if (!conn || !conn->pcb || !data || len == 0) {
        return ERR_ARG;
    }
    
    // 如果当前有未完成的发送，等待其完成
    if (conn->send_pos < conn->send_len) {
        printf("[SEND] Previous send not completed, queuing\n");
        return ERR_MEM;  // 使用LWIP定义的错误码
    }
    
    // 初始化发送状态
    conn->send_buf = data;
    conn->send_len = len;
    conn->send_pos = 0;
    
    // 触发第一次发送
    return http_continue_send(conn);
}

/**
  * @brief  继续发送数据（核心非阻塞逻辑）
  * @param  conn: 连接结构
  * @retval 错误码
  */
static err_t http_continue_send(HTTP_Connection *conn)
{
    if (!conn || !conn->pcb || conn->send_pos >= conn->send_len) {
        // 发送完成检查
        if (conn && conn->close_after_sent) {
            tcp_arg(conn->pcb, NULL);
            tcp_close(conn->pcb);
            mem_free(conn);
            printf("[SEND] All data sent, connection closed\n");
        }
        return ERR_OK;
    }
    
    struct tcp_pcb *tpcb = conn->pcb;
    // 检查连接状态
    if (tpcb->state != ESTABLISHED && tpcb->state != CLOSE_WAIT) {
        printf("[SEND] Connection not active (state: %d), aborting\n", tpcb->state);
        mem_free(conn);
        return ERR_CONN;
    }
    
    // 检查发送缓冲区
    u16_t snd_buf = tcp_sndbuf(tpcb);
    if (snd_buf == 0) {
        printf("[SEND] Buffer full, waiting for sent callback\n");
        return ERR_OK; // 等待tcp_sent回调再继续
    }
    
    // 计算本次发送大小
    u16_t chunk_size = conn->send_len - conn->send_pos;
    if (chunk_size > snd_buf) {
        chunk_size = snd_buf;
    }
    
    // 发送数据
    err_t err = tcp_write(tpcb, conn->send_buf + conn->send_pos, chunk_size, TCP_WRITE_FLAG_COPY);
    if (err == ERR_OK) {
        conn->send_pos += chunk_size;
        tcp_output(tpcb); // 触发发送
        printf("[SEND] Sent chunk: %d/%d bytes\n", (int)conn->send_pos, (int)conn->send_len);
    } else {
        printf("[SEND] Failed to write: %d (sent %d/%d)\n", err, (int)conn->send_pos, (int)conn->send_len);
    }
    
    return err;
}

/**
  * @brief  获取LED状态
  * @retval LED状态 (0: off, 1: on)
  */
uint8_t http_server_get_led_state(void)
{
    return led_state;
}

/**
  * @brief  获取设备配置
  * @retval 设备配置指针
  */
DeviceConfig* http_server_get_config(void)
{
    return &device_config;
}
    


#include "http_cgi.h"
#include <string.h>
#include <stdio.h>

/* 全局传感器数据定义 */
float current_temperature = 25.0f;
float current_humidity = 50.0f;

// 添加全局变量定义
const tCGI *httpd_cgis = NULL;
int httpd_num_cgis = 0;

// 在 http_cgi.c 中添加 OPTIONS 处理函数
const char* cgi_options_handler(int index, int numParams, char* param[], char* value[])
{
    static char http_response[256];
    
    int total_len = snprintf(http_response, sizeof(http_response),
        "HTTP/1.1 200 OK\r\n"
        "Access-Control-Allow-Origin: *\r\n"
        "Access-Control-Allow-Methods: GET, OPTIONS\r\n"
        "Access-Control-Allow-Headers: Content-Type\r\n"
        "Content-Length: 0\r\n"
        "Connection: close\r\n"
        "\r\n");
    
    printf("Sending OPTIONS response\n");
    return http_response;
}

const char* cgi_sensors_handler(int index, int numParams, char* param[], char* value[])
{
    // 增加缓冲区大小
    static char http_response[512];
    
    // 生成JSON数据体
    char json_body[128];
    int json_len = snprintf(json_body, sizeof(json_body),
        "{\"temperature\":%.1f,\"humidity\":%.1f}",
        current_temperature, current_humidity);
    
    // 确保JSON字符串以NULL结尾
    if (json_len >= sizeof(json_body)) {
        json_len = sizeof(json_body) - 1;
        json_body[json_len] = '\0';
    }
    
    // 生成完整的HTTP响应（确保格式正确）
    int total_len = snprintf(http_response, sizeof(http_response),
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: application/json\r\n"
        "Content-Length: %d\r\n"
        "Connection: close\r\n"
        "Access-Control-Allow-Origin: *\r\n"
        "Access-Control-Allow-Methods: GET, OPTIONS\r\n"
        "Access-Control-Allow-Headers: Content-Type\r\n"
        "\r\n"  // 必须的空行分隔头部和正文
        "%s",   // JSON数据
        json_len, json_body);
    
    // 确保响应以NULL结尾
    if (total_len >= sizeof(http_response)) {
        total_len = sizeof(http_response) - 1;
        http_response[total_len] = '\0';
    }
    
    // 调试输出完整响应
    printf("Sending response (%d bytes):\r\n%s\r\n", total_len, http_response);
    
    return http_response;
}

/* CGI URL映射表 */
const tCGI cgi_handlers[] = {
    { "/api/sensors", cgi_sensors_handler },
    { "/api/sensors", cgi_options_handler }  // 处理 OPTIONS 请求
};

/* 初始化CGI处理器 */
void http_cgi_init(void)
{
    // 设置全局变量
    httpd_cgis = cgi_handlers;
    httpd_num_cgis = sizeof(cgi_handlers)/sizeof(tCGI);
    
    // 注册CGI处理函数
    http_set_cgi_handlers(cgi_handlers, 
                         sizeof(cgi_handlers)/sizeof(tCGI));
}


#ifndef __HTTP_CGI_H__
#define __HTTP_CGI_H__

#ifdef __cplusplus
extern "C" {
#endif
#include "httpd.h"
#include "cmsis_os.h"
#include <string.h>
#include "lwip/altcp.h"

void http_cgi_init(void);
void send_http_response(struct altcp_pcb *pcb, const char *content, const char *content_type);
const char* cgi_sensors_handler(int index, int numParams, char* param[], char* value[]);

#ifdef __cplusplus
}
#endif

#endif /* __HTTP_CGI_H__ */


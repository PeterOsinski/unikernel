#include "http.h"

static const char HTTP_RESPONSE[] =
    "HTTP/1.0 200 OK\r\n"
    "Content-Type: text/plain\r\n"
    "Content-Length: 21\r\n"
    "Connection: close\r\n"
    "\r\n"
    "Hello from unikernel!";

void http_handle_request(const u8 *req, u32 req_len, u8 *resp, u32 *resp_len)
{
    (void)req_len;

    if (req[0] != 'G' || req[1] != 'E' || req[2] != 'T' || req[3] != ' ') {
        return;
    }

    u32 len = sizeof(HTTP_RESPONSE) - 1;
    for (u32 i = 0; i < len; i++) {
        resp[i] = HTTP_RESPONSE[i];
    }
    *resp_len = len;
}

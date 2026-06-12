#pragma once
#include "types.h"

void http_handle_request(const u8 *req, u32 req_len,
                         u8 *resp, u32 *resp_len);

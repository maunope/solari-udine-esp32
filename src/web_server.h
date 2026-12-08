#pragma once

#include <stdint.h>
#include "esp_err.h"

esp_err_t web_server_start(void);
int64_t web_server_get_last_activity_us(void);

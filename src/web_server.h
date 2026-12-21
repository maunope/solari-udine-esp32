#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

esp_err_t web_server_start(void);
int64_t web_server_get_last_activity_us(void);
bool web_server_is_ota_in_progress(void);

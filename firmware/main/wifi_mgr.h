#ifndef WIFI_MGR_H
#define WIFI_MGR_H

#include <stdbool.h>
#include "esp_err.h"

void wifi_init_sta(void);
bool wifi_is_connected(void);
esp_err_t wifi_wait_connected(int timeout_ms);

#endif

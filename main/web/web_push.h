#pragma once
#include "esp_err.h"
#include "esp_http_server.h"
#include <stdbool.h>

esp_err_t web_push_init(void);
const char *web_push_vapid_public_key(void); /* base64url, 65-byte point */
esp_err_t web_push_subscribe(const char *endpoint, const char *p256dh, const char *auth);
esp_err_t web_push_unsubscribe(const char *endpoint);
void web_push_send(const char *title, const char *body, bool critical);
void web_push_register(httpd_handle_t srv);
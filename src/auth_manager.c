/**
 * @file auth_manager.c
 * @brief External Client Pairing, Network Broadcast Discovery, Token Auth, and HMAC-SHA256
 * @details Zero-allocation cryptographic helpers, GPIO 0 (BOOT button) 3s hold monitor,
 *          and UDP (:53540) + MQTT pairing discovery broadcaster.
 */

#include "auth_manager.h"
#include <string.h>
#include <stdio.h>
#include <ctype.h>

#ifdef ESP_PLATFORM
#include <errno.h>
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_netif.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "lwip/sockets.h"
#include "lwip/inet.h"
#include "config.h"
#include "wifi_manager.h"
#include "mqtt_manager.h"
#include "led_manager.h"
static const char *TAG = "AUTH_MGR";
#else
static uint32_t s_mock_time_ms = 1000;
static uint32_t s_mock_rand_seed = 0x12345678;
#endif

static char     s_active_pin[AUTH_PAIRING_PIN_LEN + 1] = {0};
static uint32_t s_pin_expires_at_ms = 0;
static bool     s_window_open = false;
static uint32_t s_ota_unlock_expires_at_ms = 0;
static bool     s_ota_unlocked = false;
static volatile bool s_boot_btn_held = false;

// Safe ESP32 button input GPIOs (excludes 1/3 UART0, 6-11 internal SPI flash, 37/38 unbonded)
static const int8_t s_safe_button_gpios[] = {
    0, 2, 4, 5, 12, 13, 14, 15, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27, 32, 33, 34, 35, 36, 39
};

static button_config_t s_active_btn_cfg = {
    .pin = 0,
    .active_low = true,
    .internal_pull = true
};
static button_config_t s_pending_btn_cfg = {
    .pin = 0,
    .active_low = true,
    .internal_pull = true
};
static bool s_btn_reconfig_pending = false;

static char     s_test_api_token[CONFIG_STORE_TOKEN_MAX_LEN] = {0};
static char     s_test_topic_key[CONFIG_STORE_TOPIC_KEY_MAX_LEN] = {0};
static char     s_test_client_name[CONFIG_STORE_CLIENT_NAME_MAX_LEN] = {0};
static bool     s_test_paired = false;
static paired_client_t s_test_clients[CONFIG_STORE_MAX_PAIRED_CLIENTS];

#ifdef ESP_PLATFORM
static SemaphoreHandle_t s_auth_mutex = NULL;
static TaskHandle_t      s_boot_btn_task = NULL;
static int               s_udp_sock = -1;
#endif

static uint32_t get_now_ms(void) {
#ifdef ESP_PLATFORM
    return (uint32_t)(esp_timer_get_time() / 1000ULL);
#else
    return s_mock_time_ms;
#endif
}

static uint32_t get_random_u32(void) {
#ifdef ESP_PLATFORM
    return esp_random();
#else
    s_mock_rand_seed = s_mock_rand_seed * 1664525UL + 1013904223UL;
    return s_mock_rand_seed;
#endif
}

static void generate_hex_bytes(char *out_hex, size_t num_bytes) {
    static const char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < num_bytes; i++) {
        uint8_t b = (uint8_t)(get_random_u32() & 0xFF);
        out_hex[i * 2]     = hex[(b >> 4) & 0x0F];
        out_hex[i * 2 + 1] = hex[b & 0x0F];
    }
    out_hex[num_bytes * 2] = '\0';
}

// =============================================================================
// Zero-Allocation FIPS 180-4 SHA-256 & RFC 2104 HMAC-SHA256
// =============================================================================
typedef struct {
    uint32_t state[8];
    uint64_t bitcount;
    uint8_t  buffer[64];
} sha256_ctx_t;

static const uint32_t k_sha256[64] = {
    0x428a2f98UL, 0x71374491UL, 0xb5c0fbcfUL, 0xe9b5dba5UL,
    0x3956c25bUL, 0x59f111f1UL, 0x923f82a4UL, 0xab1c5ed5UL,
    0xd807aa98UL, 0x12835b01UL, 0x243185beUL, 0x550c7dc3UL,
    0x72be5d74UL, 0x80deb1feUL, 0x9bdc06a7UL, 0xc19bf174UL,
    0xe49b69c1UL, 0xefbe4786UL, 0x0fc19dc6UL, 0x240ca1ccUL,
    0x2de92c6fUL, 0x4a7484aaUL, 0x5cb0a9dcUL, 0x76f988daUL,
    0x983e5152UL, 0xa831c66dUL, 0xb00327c8UL, 0xbf597fc7UL,
    0xc6e00bf3UL, 0xd5a79147UL, 0x06ca6351UL, 0x14292967UL,
    0x27b70a85UL, 0x2e1b2138UL, 0x4d2c6dfcUL, 0x53380d13UL,
    0x650a7354UL, 0x766a0abbUL, 0x81c2c92eUL, 0x92722c85UL,
    0xa2bfe8a1UL, 0xa81a664bUL, 0xc24b8b70UL, 0xc76c51a3UL,
    0xd192e819UL, 0xd6990624UL, 0xf40e3585UL, 0x106aa070UL,
    0x19a4c116UL, 0x1e376c08UL, 0x2748774cUL, 0x34b0bcb5UL,
    0x391c0cb3UL, 0x4ed8aa4aUL, 0x5b9cca4fUL, 0x682e6ff3UL,
    0x748f82eeUL, 0x78a5636fUL, 0x84c87814UL, 0x8cc70208UL,
    0x90befffaUL, 0xa4506cebUL, 0xbef9a3f7UL, 0xc67178f2UL
};

#define ROR32(x, n) (((x) >> (n)) | ((x) << (32 - (n))))
#define CH(x, y, z) (((x) & (y)) ^ (~(x) & (z)))
#define MAJ(x, y, z) (((x) & (y)) ^ ((x) & (z)) ^ ((y) & (z)))
#define EP0(x) (ROR32(x, 2) ^ ROR32(x, 13) ^ ROR32(x, 22))
#define EP1(x) (ROR32(x, 6) ^ ROR32(x, 11) ^ ROR32(x, 25))
#define SIG0(x) (ROR32(x, 7) ^ ROR32(x, 18) ^ ((x) >> 3))
#define SIG1(x) (ROR32(x, 17) ^ ROR32(x, 19) ^ ((x) >> 10))

static void sha256_transform(sha256_ctx_t *ctx, const uint8_t data[64]) {
    uint32_t a, b, c, d, e, f, g, h, t1, t2, m[64];
    int i;

    for (i = 0; i < 16; ++i) {
        m[i] = ((uint32_t)data[i * 4] << 24) |
               ((uint32_t)data[i * 4 + 1] << 16) |
               ((uint32_t)data[i * 4 + 2] << 8) |
               ((uint32_t)data[i * 4 + 3]);
    }
    for (; i < 64; ++i) {
        m[i] = SIG1(m[i - 2]) + m[i - 7] + SIG0(m[i - 15]) + m[i - 16];
    }

    a = ctx->state[0];
    b = ctx->state[1];
    c = ctx->state[2];
    d = ctx->state[3];
    e = ctx->state[4];
    f = ctx->state[5];
    g = ctx->state[6];
    h = ctx->state[7];

    for (i = 0; i < 64; ++i) {
        t1 = h + EP1(e) + CH(e, f, g) + k_sha256[i] + m[i];
        t2 = EP0(a) + MAJ(a, b, c);
        h = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }

    ctx->state[0] += a;
    ctx->state[1] += b;
    ctx->state[2] += c;
    ctx->state[3] += d;
    ctx->state[4] += e;
    ctx->state[5] += f;
    ctx->state[6] += g;
    ctx->state[7] += h;
}

static void sha256_init(sha256_ctx_t *ctx) {
    ctx->state[0] = 0x6a09e667UL;
    ctx->state[1] = 0xbb67ae85UL;
    ctx->state[2] = 0x3c6ef372UL;
    ctx->state[3] = 0xa54ff53aUL;
    ctx->state[4] = 0x510e527fUL;
    ctx->state[5] = 0x9b05688cUL;
    ctx->state[6] = 0x1f83d9abUL;
    ctx->state[7] = 0x5be0cd19UL;
    ctx->bitcount = 0;
    memset(ctx->buffer, 0, sizeof(ctx->buffer));
}

static void sha256_update(sha256_ctx_t *ctx, const uint8_t *data, size_t len) {
    for (size_t i = 0; i < len; ++i) {
        uint32_t idx = (uint32_t)((ctx->bitcount >> 3) & 0x3F);
        ctx->buffer[idx] = data[i];
        ctx->bitcount += 8;
        if (idx == 63) {
            sha256_transform(ctx, ctx->buffer);
        }
    }
}

static void sha256_final(sha256_ctx_t *ctx, uint8_t hash[32]) {
    uint32_t idx = (uint32_t)((ctx->bitcount >> 3) & 0x3F);
    ctx->buffer[idx++] = 0x80;

    if (idx > 56) {
        while (idx < 64) {
            ctx->buffer[idx++] = 0x00;
        }
        sha256_transform(ctx, ctx->buffer);
        idx = 0;
    }
    while (idx < 56) {
        ctx->buffer[idx++] = 0x00;
    }

    for (int i = 0; i < 8; ++i) {
        ctx->buffer[63 - i] = (uint8_t)((ctx->bitcount >> (i * 8)) & 0xFF);
    }
    sha256_transform(ctx, ctx->buffer);

    for (int i = 0; i < 8; ++i) {
        hash[i * 4]     = (uint8_t)((ctx->state[i] >> 24) & 0xFF);
        hash[i * 4 + 1] = (uint8_t)((ctx->state[i] >> 16) & 0xFF);
        hash[i * 4 + 2] = (uint8_t)((ctx->state[i] >> 8) & 0xFF);
        hash[i * 4 + 3] = (uint8_t)(ctx->state[i] & 0xFF);
    }
}

esp_err_t auth_manager_compute_hmac_sha256_hex(const char *key,
                                               const char *message,
                                               char out_hex[AUTH_HMAC_HEX_LEN + 1]) {
    if (key == NULL || message == NULL || out_hex == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    uint8_t k_ipad[64];
    uint8_t k_opad[64];
    uint8_t tk[32];
    size_t key_len = strlen(key);
    const uint8_t *k_ptr = (const uint8_t *)key;

    if (key_len > 64) {
        sha256_ctx_t tctx;
        sha256_init(&tctx);
        sha256_update(&tctx, k_ptr, key_len);
        sha256_final(&tctx, tk);
        k_ptr = tk;
        key_len = 32;
    }

    memset(k_ipad, 0x36, sizeof(k_ipad));
    memset(k_opad, 0x5c, sizeof(k_opad));
    for (size_t i = 0; i < key_len; ++i) {
        k_ipad[i] ^= k_ptr[i];
        k_opad[i] ^= k_ptr[i];
    }

    uint8_t inner_digest[32];
    sha256_ctx_t ctx;
    sha256_init(&ctx);
    sha256_update(&ctx, k_ipad, 64);
    sha256_update(&ctx, (const uint8_t *)message, strlen(message));
    sha256_final(&ctx, inner_digest);

    uint8_t outer_digest[32];
    sha256_init(&ctx);
    sha256_update(&ctx, k_opad, 64);
    sha256_update(&ctx, inner_digest, 32);
    sha256_final(&ctx, outer_digest);

    static const char hex_chars[] = "0123456789abcdef";
    for (int i = 0; i < 32; ++i) {
        out_hex[i * 2]     = hex_chars[(outer_digest[i] >> 4) & 0x0F];
        out_hex[i * 2 + 1] = hex_chars[outer_digest[i] & 0x0F];
    }
    out_hex[64] = '\0';
    return ESP_OK;
}

// Constant-time string comparison (case-sensitive or case-insensitive)
static bool constant_time_equals(const char *a, const char *b, bool ignore_case) {
    if (a == NULL || b == NULL) {
        return false;
    }
    size_t len_a = strlen(a);
    size_t len_b = strlen(b);
    if (len_a == 0 || len_a != len_b) {
        return false;
    }
    uint8_t diff = 0;
    for (size_t i = 0; i < len_a; ++i) {
        unsigned char ca = (unsigned char)a[i];
        unsigned char cb = (unsigned char)b[i];
        if (ignore_case) {
            ca = (unsigned char)tolower(ca);
            cb = (unsigned char)tolower(cb);
        }
        diff |= (ca ^ cb);
    }
    return (diff == 0);
}

static void get_active_credentials(char out_token[CONFIG_STORE_TOKEN_MAX_LEN],
                                   char out_topic_key[CONFIG_STORE_TOPIC_KEY_MAX_LEN],
                                   char out_client_name[CONFIG_STORE_CLIENT_NAME_MAX_LEN],
                                   bool *out_paired) {
#ifdef ESP_PLATFORM
    if (s_test_api_token[0] != '\0') {
        if (out_token) strncpy(out_token, s_test_api_token, CONFIG_STORE_TOKEN_MAX_LEN - 1);
        if (out_topic_key) strncpy(out_topic_key, s_test_topic_key, CONFIG_STORE_TOPIC_KEY_MAX_LEN - 1);
        if (out_client_name) strncpy(out_client_name, s_test_client_name, CONFIG_STORE_CLIENT_NAME_MAX_LEN - 1);
        if (out_paired) *out_paired = s_test_paired;
        return;
    }
    brewlink_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    if (config_store_get(&cfg) == ESP_OK) {
        if (out_token) {
            strncpy(out_token, cfg.api_token, CONFIG_STORE_TOKEN_MAX_LEN - 1);
            out_token[CONFIG_STORE_TOKEN_MAX_LEN - 1] = '\0';
        }
        if (out_topic_key) {
            strncpy(out_topic_key, cfg.mqtt_topic_key, CONFIG_STORE_TOPIC_KEY_MAX_LEN - 1);
            out_topic_key[CONFIG_STORE_TOPIC_KEY_MAX_LEN - 1] = '\0';
        }
        if (out_client_name) {
            strncpy(out_client_name, cfg.paired_client_name, CONFIG_STORE_CLIENT_NAME_MAX_LEN - 1);
            out_client_name[CONFIG_STORE_CLIENT_NAME_MAX_LEN - 1] = '\0';
        }
        if (out_paired) {
            *out_paired = cfg.client_paired;
        }
    }
#else
    if (out_token) {
        strncpy(out_token, s_test_api_token, CONFIG_STORE_TOKEN_MAX_LEN - 1);
        out_token[CONFIG_STORE_TOKEN_MAX_LEN - 1] = '\0';
    }
    if (out_topic_key) {
        strncpy(out_topic_key, s_test_topic_key, CONFIG_STORE_TOPIC_KEY_MAX_LEN - 1);
        out_topic_key[CONFIG_STORE_TOPIC_KEY_MAX_LEN - 1] = '\0';
    }
    if (out_client_name) {
        strncpy(out_client_name, s_test_client_name, CONFIG_STORE_CLIENT_NAME_MAX_LEN - 1);
        out_client_name[CONFIG_STORE_CLIENT_NAME_MAX_LEN - 1] = '\0';
    }
    if (out_paired) {
        *out_paired = s_test_paired;
    }
#endif
}

void auth_manager_set_test_credentials(const char *api_token, const char *topic_key, bool paired) {
    memset(s_test_api_token, 0, sizeof(s_test_api_token));
    memset(s_test_topic_key, 0, sizeof(s_test_topic_key));
    memset(s_test_clients, 0, sizeof(s_test_clients));
    if (api_token != NULL) {
        strncpy(s_test_api_token, api_token, sizeof(s_test_api_token) - 1);
    }
    if (topic_key != NULL) {
        strncpy(s_test_topic_key, topic_key, sizeof(s_test_topic_key) - 1);
    }
    s_test_paired = paired;
    if (paired && api_token != NULL && api_token[0] != '\0') {
        s_test_clients[0].active = true;
        strncpy(s_test_clients[0].client_name, "Test-Client-0001", sizeof(s_test_clients[0].client_name) - 1);
        strncpy(s_test_clients[0].api_token, api_token, sizeof(s_test_clients[0].api_token) - 1);
        if (topic_key != NULL) {
            strncpy(s_test_clients[0].mqtt_topic_key, topic_key, sizeof(s_test_clients[0].mqtt_topic_key) - 1);
        }
    }
}

esp_err_t auth_manager_get_paired_clients(paired_client_t out_clients[CONFIG_STORE_MAX_PAIRED_CLIENTS],
                                          uint8_t *out_count) {
    if (out_clients == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    memset(out_clients, 0, sizeof(paired_client_t) * CONFIG_STORE_MAX_PAIRED_CLIENTS);
#ifdef ESP_PLATFORM
    if (s_test_api_token[0] != '\0') {
        memcpy(out_clients, s_test_clients, sizeof(s_test_clients));
    } else {
        config_store_get_paired_clients(out_clients);
    }
#else
    memcpy(out_clients, s_test_clients, sizeof(s_test_clients));
#endif
    uint8_t count = 0;
    for (int i = 0; i < CONFIG_STORE_MAX_PAIRED_CLIENTS; i++) {
        if (out_clients[i].active) {
            count++;
        }
    }
    if (out_count != NULL) {
        *out_count = count;
    }
    return ESP_OK;
}

esp_err_t auth_manager_delete_paired_client(const char *client_name) {
#ifdef ESP_PLATFORM
    if (s_auth_mutex != NULL) {
        xSemaphoreTake(s_auth_mutex, pdMS_TO_TICKS(200));
    }
    esp_err_t err = config_store_delete_paired_client(client_name);
    if (s_auth_mutex != NULL) {
        xSemaphoreGive(s_auth_mutex);
    }
    return err;
#else
    bool found = false;
    if (client_name == NULL || client_name[0] == '\0') {
        memset(s_test_clients, 0, sizeof(s_test_clients));
        memset(s_test_api_token, 0, sizeof(s_test_api_token));
        memset(s_test_topic_key, 0, sizeof(s_test_topic_key));
        memset(s_test_client_name, 0, sizeof(s_test_client_name));
        s_test_paired = false;
        return ESP_OK;
    }
    for (int i = 0; i < CONFIG_STORE_MAX_PAIRED_CLIENTS; i++) {
        if (s_test_clients[i].active && strcmp(s_test_clients[i].client_name, client_name) == 0) {
            memset(&s_test_clients[i], 0, sizeof(paired_client_t));
            found = true;
        }
    }
    if (!found) {
        return ESP_ERR_NOT_FOUND;
    }
    // Re-sync legacy test fields to first remaining active client
    s_test_paired = false;
    memset(s_test_api_token, 0, sizeof(s_test_api_token));
    memset(s_test_topic_key, 0, sizeof(s_test_topic_key));
    memset(s_test_client_name, 0, sizeof(s_test_client_name));
    for (int i = 0; i < CONFIG_STORE_MAX_PAIRED_CLIENTS; i++) {
        if (s_test_clients[i].active) {
            s_test_paired = true;
            strncpy(s_test_client_name, s_test_clients[i].client_name, sizeof(s_test_client_name) - 1);
            strncpy(s_test_api_token, s_test_clients[i].api_token, sizeof(s_test_api_token) - 1);
            strncpy(s_test_topic_key, s_test_clients[i].mqtt_topic_key, sizeof(s_test_topic_key) - 1);
            break;
        }
    }
    return ESP_OK;
#endif
}

// Helper: build a guaranteed unique "<presented_name>-<4_hex_suffix>" client name
static void format_unique_client_name(const char *presented_name,
                                      char out_name[CONFIG_STORE_CLIENT_NAME_MAX_LEN]) {
    const char *base = (presented_name != NULL && presented_name[0] != '\0')
                       ? presented_name
                       : "External-Client";

    paired_client_t existing[CONFIG_STORE_MAX_PAIRED_CLIENTS];
    auth_manager_get_paired_clients(existing, NULL);

    for (int attempt = 0; attempt < 32; attempt++) {
        uint16_t suffix = (uint16_t)(get_random_u32() & 0xFFFFU);
        snprintf(out_name, CONFIG_STORE_CLIENT_NAME_MAX_LEN, "%.25s-%04X", base, (unsigned int)suffix);

        bool collision = false;
        for (int i = 0; i < CONFIG_STORE_MAX_PAIRED_CLIENTS; i++) {
            if (existing[i].active && strcmp(existing[i].client_name, out_name) == 0) {
                collision = true;
                break;
            }
        }
        if (!collision) {
            return;
        }
    }
}

esp_err_t auth_manager_format_discovery_beacon(const char *gateway_id,
                                               const char *ip_str,
                                               uint16_t http_port,
                                               char *out_json,
                                               size_t max_len) {
    if (out_json == NULL || max_len == 0) {
        return ESP_ERR_INVALID_ARG;
    }

#ifdef ESP_PLATFORM
    if (s_auth_mutex != NULL) {
        xSemaphoreTake(s_auth_mutex, pdMS_TO_TICKS(100));
    }
#endif

    uint32_t now = get_now_ms();
    if (!s_window_open || (int32_t)(s_pin_expires_at_ms - now) <= 0) {
        s_window_open = false;
#ifdef ESP_PLATFORM
        if (s_auth_mutex != NULL) xSemaphoreGive(s_auth_mutex);
#endif
        return ESP_ERR_INVALID_STATE;
    }

    uint32_t rem_sec = (uint32_t)((s_pin_expires_at_ms - now) / 1000UL);
    const char *gw = (gateway_id && gateway_id[0]) ? gateway_id : "BREWLINK0000";
    const char *ip = (ip_str && ip_str[0]) ? ip_str : "192.168.4.1";
    uint16_t port = (http_port > 0) ? http_port : 80;

    if (port == 80) {
        snprintf(out_json, max_len,
                 "{\"event\":\"brewlink_pairing\",\"gateway_id\":\"%s\","
                 "\"name\":\"BrewLink Gateway\",\"ip\":\"%s\",\"http_port\":%u,"
                 "\"claim_url\":\"http://%s/api/pair/claim\","
                 "\"ws_url\":\"ws://%s/ws\",\"remaining_sec\":%lu}",
                 gw, ip, (unsigned int)port, ip, ip, (unsigned long)rem_sec);
    } else {
        snprintf(out_json, max_len,
                 "{\"event\":\"brewlink_pairing\",\"gateway_id\":\"%s\","
                 "\"name\":\"BrewLink Gateway\",\"ip\":\"%s\",\"http_port\":%u,"
                 "\"claim_url\":\"http://%s:%u/api/pair/claim\","
                 "\"ws_url\":\"ws://%s:%u/ws\",\"remaining_sec\":%lu}",
                 gw, ip, (unsigned int)port, ip, (unsigned int)port, ip, (unsigned int)port, (unsigned long)rem_sec);
    }

#ifdef ESP_PLATFORM
    if (s_auth_mutex != NULL) {
        xSemaphoreGive(s_auth_mutex);
    }
#endif
    return ESP_OK;
}

#ifdef ESP_PLATFORM
// Note: s_udp_sock is owned exclusively by boot_button_monitor_task on Core 1 (no cross-core socket sharing).
static void close_udp_sock_if_open(void) {
    if (s_udp_sock >= 0) {
        close(s_udp_sock);
        s_udp_sock = -1;
    }
}

static bool compute_netif_broadcast_ip(const char *ifkey, uint32_t *out_bcast_nbo) {
    if (ifkey == NULL || out_bcast_nbo == NULL) {
        return false;
    }
    esp_netif_t *netif = esp_netif_get_handle_from_ifkey(ifkey);
    if (netif == NULL) {
        return false;
    }
    esp_netif_ip_info_t ip_info;
    memset(&ip_info, 0, sizeof(ip_info));
    if (esp_netif_get_ip_info(netif, &ip_info) != ESP_OK || ip_info.ip.addr == 0) {
        return false;
    }
    *out_bcast_nbo = (ip_info.ip.addr & ip_info.netmask.addr) | (~ip_info.netmask.addr);
    return true;
}

static void send_udp_beacon_to_addr(uint32_t dest_ip_nbo, const char *beacon_json, const char *label) {
    if (s_udp_sock < 0) {
        s_udp_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (s_udp_sock < 0) {
            ESP_LOGW(TAG, "Failed to create UDP broadcast socket (errno=%d)", errno);
            return;
        }
        int broadcast_enable = 1;
        if (setsockopt(s_udp_sock, SOL_SOCKET, SO_BROADCAST, &broadcast_enable, sizeof(broadcast_enable)) < 0) {
            ESP_LOGW(TAG, "Failed to enable SO_BROADCAST on UDP socket (errno=%d)", errno);
            close_udp_sock_if_open();
            return;
        }
    }

    struct sockaddr_in dest_addr;
    memset(&dest_addr, 0, sizeof(dest_addr));
    dest_addr.sin_family = AF_INET;
    dest_addr.sin_port = htons(AUTH_DISCOVERY_UDP_PORT);
    dest_addr.sin_addr.s_addr = dest_ip_nbo;

    int sent = sendto(s_udp_sock, beacon_json, strlen(beacon_json), 0,
                      (struct sockaddr *)&dest_addr, sizeof(dest_addr));
    if (sent < 0) {
        int err_no = errno;
        ESP_LOGW(TAG, "UDP pairing broadcast (%s) sendto failed (errno=%d)", label ? label : "udp", err_no);
        if (err_no == EBADF || err_no == EINVAL || err_no == ENOTCONN || err_no == EPIPE) {
            close_udp_sock_if_open();
        }
    }
}

static bool is_pairing_window_open_safe(void) {
    if (s_auth_mutex != NULL) {
        xSemaphoreTake(s_auth_mutex, pdMS_TO_TICKS(100));
    }
    uint32_t now = get_now_ms();
    if (s_window_open && (int32_t)(s_pin_expires_at_ms - now) <= 0) {
        s_window_open = false;
        memset(s_active_pin, 0, sizeof(s_active_pin));
    }
    bool open = s_window_open;
    if (s_auth_mutex != NULL) {
        xSemaphoreGive(s_auth_mutex);
    }
    return open;
}

static void broadcast_pairing_beacon_once(void) {
    wifi_mgr_status_t wifi_stat;
    memset(&wifi_stat, 0, sizeof(wifi_stat));
    if (wifi_manager_get_status(&wifi_stat) != ESP_OK) {
        ESP_LOGW(TAG, "Unable to read Wi-Fi status for pairing broadcast");
        return;
    }

    const char *gw_id = mqtt_manager_get_gateway_id();
    char beacon_json[320];

    // 1. STA LAN broadcast (directed subnet broadcast + 255.255.255.255) & MQTT discovery
    if (wifi_stat.sta_connected && wifi_stat.sta_ip[0] != '\0') {
        if (auth_manager_format_discovery_beacon(gw_id, wifi_stat.sta_ip, WEB_SERVER_PORT,
                                                 beacon_json, sizeof(beacon_json)) != ESP_OK) {
            close_udp_sock_if_open();
            return;
        }

        uint32_t sta_bcast_nbo = 0;
        if (compute_netif_broadcast_ip("WIFI_STA_DEF", &sta_bcast_nbo) &&
            sta_bcast_nbo != htonl(INADDR_BROADCAST)) {
            send_udp_beacon_to_addr(sta_bcast_nbo, beacon_json, "sta-subnet");
        }
        send_udp_beacon_to_addr(htonl(INADDR_BROADCAST), beacon_json, "sta-global");

        if (mqtt_manager_is_connected()) {
            char disc_topic[96];
            snprintf(disc_topic, sizeof(disc_topic), "brewlink/discovery/%s", gw_id);
            esp_err_t pub_err = mqtt_manager_publish(disc_topic, beacon_json, 0, 0, 0);
            if (pub_err != ESP_OK) {
                ESP_LOGW(TAG, "MQTT pairing discovery publish failed (err=0x%x)", pub_err);
            }
        }
    }

    // 2. SoftAP broadcast (192.168.4.1 payload) when AP has clients or STA is disconnected
    if (wifi_stat.ap_active && (wifi_stat.ap_clients_count > 0 || !wifi_stat.sta_connected)) {
        const char *ap_ip = (wifi_stat.ap_ip[0] != '\0') ? wifi_stat.ap_ip : "192.168.4.1";
        if (auth_manager_format_discovery_beacon(gw_id, ap_ip, WEB_SERVER_PORT,
                                                 beacon_json, sizeof(beacon_json)) != ESP_OK) {
            close_udp_sock_if_open();
            return;
        }

        uint32_t ap_bcast_nbo = 0;
        if (compute_netif_broadcast_ip("WIFI_AP_DEF", &ap_bcast_nbo)) {
            send_udp_beacon_to_addr(ap_bcast_nbo, beacon_json, "ap-subnet");
        } else {
            send_udp_beacon_to_addr(inet_addr("192.168.4.255"), beacon_json, "ap-subnet-fallback");
        }
        if (!wifi_stat.sta_connected) {
            send_udp_beacon_to_addr(htonl(INADDR_BROADCAST), beacon_json, "ap-global");
        }
    }
}
#endif

esp_err_t auth_manager_start_pairing(char out_pin[AUTH_PAIRING_PIN_LEN + 1], uint32_t *out_ttl_sec) {
#ifdef ESP_PLATFORM
    if (s_auth_mutex != NULL) {
        xSemaphoreTake(s_auth_mutex, pdMS_TO_TICKS(200));
    }
#endif

    uint32_t pin_val = 100000UL + (get_random_u32() % 900000UL);
    snprintf(s_active_pin, sizeof(s_active_pin), "%06lu", (unsigned long)pin_val);
    s_pin_expires_at_ms = get_now_ms() + (AUTH_PAIRING_WINDOW_SEC * 1000UL);
    s_window_open = true;

    if (out_pin != NULL) {
        memcpy(out_pin, s_active_pin, AUTH_PAIRING_PIN_LEN + 1);
    }
    if (out_ttl_sec != NULL) {
        *out_ttl_sec = AUTH_PAIRING_WINDOW_SEC;
    }

#ifdef ESP_PLATFORM
    ESP_LOGI(TAG, "======================================================");
    ESP_LOGI(TAG, "PAIRING MODE ACTIVE (%ds) - Broadcasting on UDP :%d",
             AUTH_PAIRING_WINDOW_SEC, AUTH_DISCOVERY_UDP_PORT);
    ESP_LOGI(TAG, "======================================================");
    if (s_auth_mutex != NULL) {
        xSemaphoreGive(s_auth_mutex);
    }
    // Wake the Core 1 monitor task to emit the first beacon immediately (single socket owner)
    if (s_boot_btn_task != NULL) {
        xTaskNotifyGive(s_boot_btn_task);
    }
#endif
    return ESP_OK;
}

esp_err_t auth_manager_claim_pin_ex(const char *pin,
                                    const char *client_name,
                                    char out_token[CONFIG_STORE_TOKEN_MAX_LEN],
                                    char out_topic_key[CONFIG_STORE_TOPIC_KEY_MAX_LEN],
                                    char out_client_name[CONFIG_STORE_CLIENT_NAME_MAX_LEN]) {
    if (out_token == NULL || out_topic_key == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

#ifdef ESP_PLATFORM
    if (s_auth_mutex != NULL) {
        xSemaphoreTake(s_auth_mutex, pdMS_TO_TICKS(200));
    }
#endif

    uint32_t now = get_now_ms();
    if (!s_window_open || (int32_t)(s_pin_expires_at_ms - now) <= 0) {
        s_window_open = false;
        memset(s_active_pin, 0, sizeof(s_active_pin));
#ifdef ESP_PLATFORM
        if (s_auth_mutex != NULL) xSemaphoreGive(s_auth_mutex);
#endif
        return ESP_ERR_INVALID_STATE;
    }

    // If caller supplied a non-empty PIN, verify it; if NULL or empty string, allow
    // code-free push-button claim while the 60s pairing window is open.
    if (pin != NULL && pin[0] != '\0') {
        if (!constant_time_equals(pin, s_active_pin, false)) {
#ifdef ESP_PLATFORM
            ESP_LOGW(TAG, "Rejected pairing claim with invalid PIN");
            if (s_auth_mutex != NULL) xSemaphoreGive(s_auth_mutex);
#endif
            return ESP_ERR_INVALID_ARG;
        }
    }

    char rand_token_hex[65];
    generate_hex_bytes(rand_token_hex, 32);
    snprintf(out_token, CONFIG_STORE_TOKEN_MAX_LEN, "bl_%s", rand_token_hex);

    // Share one gateway-level mqtt_topic_key across active paired clients so adding a 2nd client
    // does not break MQTT topics for already-paired clients; rotate when pairing from unpaired state.
    paired_client_t existing[CONFIG_STORE_MAX_PAIRED_CLIENTS];
    uint8_t existing_count = 0;
    auth_manager_get_paired_clients(existing, &existing_count);

    char shared_tk[CONFIG_STORE_TOPIC_KEY_MAX_LEN] = {0};
    if (existing_count > 0) {
        for (int i = 0; i < CONFIG_STORE_MAX_PAIRED_CLIENTS; i++) {
            if (existing[i].active && existing[i].mqtt_topic_key[0] != '\0') {
                strncpy(shared_tk, existing[i].mqtt_topic_key, sizeof(shared_tk) - 1);
                break;
            }
        }
    }

    if (shared_tk[0] != '\0') {
        snprintf(out_topic_key, CONFIG_STORE_TOPIC_KEY_MAX_LEN, "%s", shared_tk);
    } else {
        char rand_tk_hex[17];
        generate_hex_bytes(rand_tk_hex, 8);
        snprintf(out_topic_key, CONFIG_STORE_TOPIC_KEY_MAX_LEN, "tk_%s", rand_tk_hex);
    }

    char unique_cname[CONFIG_STORE_CLIENT_NAME_MAX_LEN] = {0};
    format_unique_client_name(client_name, unique_cname);

#ifdef ESP_PLATFORM
    esp_err_t save_err = config_store_save_pairing(out_token, out_topic_key, unique_cname);
    if (save_err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to persist pairing credentials for '%s' (err=0x%x)", unique_cname, save_err);
        if (s_auth_mutex != NULL) {
            xSemaphoreGive(s_auth_mutex);
        }
        return save_err;
    }

    // Single-claim lockout: close pairing window immediately once client is persisted
    s_window_open = false;
    memset(s_active_pin, 0, sizeof(s_active_pin));

    if (out_client_name != NULL) {
        strncpy(out_client_name, unique_cname, CONFIG_STORE_CLIENT_NAME_MAX_LEN - 1);
        out_client_name[CONFIG_STORE_CLIENT_NAME_MAX_LEN - 1] = '\0';
    }

    if (s_auth_mutex != NULL) {
        xSemaphoreGive(s_auth_mutex);
    }

    // Dynamically subscribe MQTT client to the paired topic namespace without waiting for reconnect
    mqtt_manager_refresh_pairing_subscriptions();
    led_manager_trigger_overlay(LED_OVERLAY_PAIR_SUCCESS);
#else
    // Single-claim lockout: close pairing window immediately
    s_window_open = false;
    memset(s_active_pin, 0, sizeof(s_active_pin));

    if (out_client_name != NULL) {
        strncpy(out_client_name, unique_cname, CONFIG_STORE_CLIENT_NAME_MAX_LEN - 1);
        out_client_name[CONFIG_STORE_CLIENT_NAME_MAX_LEN - 1] = '\0';
    }

    strncpy(s_test_api_token, out_token, sizeof(s_test_api_token) - 1);
    strncpy(s_test_topic_key, out_topic_key, sizeof(s_test_topic_key) - 1);
    strncpy(s_test_client_name, unique_cname, sizeof(s_test_client_name) - 1);
    s_test_paired = true;

    int free_idx = -1;
    for (int i = 0; i < CONFIG_STORE_MAX_PAIRED_CLIENTS; i++) {
        if (!s_test_clients[i].active) {
            free_idx = i;
            break;
        }
    }
    if (free_idx < 0) {
        for (int i = 0; i < CONFIG_STORE_MAX_PAIRED_CLIENTS - 1; i++) {
            s_test_clients[i] = s_test_clients[i + 1];
        }
        free_idx = CONFIG_STORE_MAX_PAIRED_CLIENTS - 1;
    }
    memset(&s_test_clients[free_idx], 0, sizeof(paired_client_t));
    s_test_clients[free_idx].active = true;
    strncpy(s_test_clients[free_idx].client_name, unique_cname, sizeof(s_test_clients[free_idx].client_name) - 1);
    strncpy(s_test_clients[free_idx].api_token, out_token, sizeof(s_test_clients[free_idx].api_token) - 1);
    strncpy(s_test_clients[free_idx].mqtt_topic_key, out_topic_key, sizeof(s_test_clients[free_idx].mqtt_topic_key) - 1);
#endif

    return ESP_OK;
}

esp_err_t auth_manager_claim_pin(const char *pin,
                                 const char *client_name,
                                 char out_token[CONFIG_STORE_TOKEN_MAX_LEN],
                                 char out_topic_key[CONFIG_STORE_TOPIC_KEY_MAX_LEN]) {
    return auth_manager_claim_pin_ex(pin, client_name, out_token, out_topic_key, NULL);
}

esp_err_t auth_manager_get_status(bool *out_window_open,
                                  char out_pin[AUTH_PAIRING_PIN_LEN + 1],
                                  uint32_t *out_remaining_sec,
                                  bool *out_client_paired,
                                  char out_client_name[CONFIG_STORE_CLIENT_NAME_MAX_LEN]) {
#ifdef ESP_PLATFORM
    if (s_auth_mutex != NULL) {
        xSemaphoreTake(s_auth_mutex, pdMS_TO_TICKS(200));
    }
#endif

    uint32_t now = get_now_ms();
    if (s_window_open && (int32_t)(s_pin_expires_at_ms - now) <= 0) {
        s_window_open = false;
        memset(s_active_pin, 0, sizeof(s_active_pin));
    }

    if (out_window_open != NULL) {
        *out_window_open = s_window_open;
    }
    if (out_pin != NULL) {
        if (s_window_open) {
            memcpy(out_pin, s_active_pin, AUTH_PAIRING_PIN_LEN + 1);
        } else {
            out_pin[0] = '\0';
        }
    }
    if (out_remaining_sec != NULL) {
        *out_remaining_sec = s_window_open ? (uint32_t)((s_pin_expires_at_ms - now) / 1000UL) : 0;
    }

#ifdef ESP_PLATFORM
    if (s_auth_mutex != NULL) {
        xSemaphoreGive(s_auth_mutex);
    }
#endif

    get_active_credentials(NULL, NULL, out_client_name, out_client_paired);
    return ESP_OK;
}

bool auth_manager_verify_token(const char *candidate_token) {
    if (candidate_token == NULL || candidate_token[0] == '\0') {
        return false;
    }

    // Strip optional "Bearer " prefix
    if (strncmp(candidate_token, "Bearer ", 7) == 0 || strncmp(candidate_token, "bearer ", 7) == 0) {
        candidate_token += 7;
        while (*candidate_token == ' ') {
            candidate_token++;
        }
    }

    paired_client_t clients[CONFIG_STORE_MAX_PAIRED_CLIENTS];
    uint8_t count = 0;
    auth_manager_get_paired_clients(clients, &count);
    for (int i = 0; i < CONFIG_STORE_MAX_PAIRED_CLIENTS; i++) {
        if (clients[i].active && clients[i].api_token[0] != '\0') {
            if (constant_time_equals(candidate_token, clients[i].api_token, false)) {
                return true;
            }
        }
    }

    char active_token[CONFIG_STORE_TOKEN_MAX_LEN] = {0};
    get_active_credentials(active_token, NULL, NULL, NULL);
    if (active_token[0] == '\0') {
        return false;
    }

    return constant_time_equals(candidate_token, active_token, false);
}

bool auth_manager_verify_mqtt_command(const char *req_id,
                                      const char *action,
                                      uint32_t timestamp,
                                      const char *signature_hex,
                                      const char *plain_token) {
    char active_token[CONFIG_STORE_TOKEN_MAX_LEN] = {0};
    bool is_paired = false;
    get_active_credentials(active_token, NULL, NULL, &is_paired);

    paired_client_t clients[CONFIG_STORE_MAX_PAIRED_CLIENTS];
    uint8_t count = 0;
    auth_manager_get_paired_clients(clients, &count);
    if (count > 0) {
        is_paired = true;
    }

    // 1. Check HMAC-SHA256 signature if provided
    if (signature_hex != NULL && signature_hex[0] != '\0') {
        char msg[128];
        snprintf(msg, sizeof(msg), "%s:%s:%lu",
                 req_id ? req_id : "",
                 action ? action : "",
                 (unsigned long)timestamp);

        for (int i = 0; i < CONFIG_STORE_MAX_PAIRED_CLIENTS; i++) {
            if (clients[i].active && clients[i].api_token[0] != '\0') {
                char expected_hex[AUTH_HMAC_HEX_LEN + 1];
                if (auth_manager_compute_hmac_sha256_hex(clients[i].api_token, msg, expected_hex) == ESP_OK) {
                    if (constant_time_equals(signature_hex, expected_hex, true)) {
                        return true;
                    }
                }
            }
        }

        if (active_token[0] != '\0') {
            char expected_hex[AUTH_HMAC_HEX_LEN + 1];
            if (auth_manager_compute_hmac_sha256_hex(active_token, msg, expected_hex) == ESP_OK) {
                if (constant_time_equals(signature_hex, expected_hex, true)) {
                    return true;
                }
            }
        }
        return false;
    }

    // 2. Check fallback plain token if provided
    if (plain_token != NULL && plain_token[0] != '\0') {
        return auth_manager_verify_token(plain_token);
    }

    // 3. If an external client has explicitly paired, require authentication on MQTT commands
    if (is_paired) {
        return false;
    }

    // Before first external pairing, allow local broker commands for backward compatibility
    return true;
}

esp_err_t auth_manager_unlock_ota(uint32_t *out_ttl_sec) {
#ifdef ESP_PLATFORM
    if (s_auth_mutex != NULL) {
        xSemaphoreTake(s_auth_mutex, pdMS_TO_TICKS(200));
    }
#endif

    s_ota_unlocked = true;
    s_ota_unlock_expires_at_ms = get_now_ms() + (AUTH_OTA_UNLOCK_WINDOW_SEC * 1000UL);

#ifdef ESP_PLATFORM
    if (s_auth_mutex != NULL) {
        xSemaphoreGive(s_auth_mutex);
    }
    ESP_LOGI(TAG, "Physical presence confirmed -> OTA flashing unlocked for %d seconds",
             AUTH_OTA_UNLOCK_WINDOW_SEC);
#endif

    if (out_ttl_sec != NULL) {
        *out_ttl_sec = AUTH_OTA_UNLOCK_WINDOW_SEC;
    }
    return ESP_OK;
}

esp_err_t auth_manager_get_ota_unlock_status(bool *out_unlocked, uint32_t *out_remaining_sec) {
#ifdef ESP_PLATFORM
    if (s_auth_mutex != NULL) {
        xSemaphoreTake(s_auth_mutex, pdMS_TO_TICKS(200));
    }
#endif

    uint32_t now = get_now_ms();
    if (s_ota_unlocked && (int32_t)(s_ota_unlock_expires_at_ms - now) <= 0) {
        s_ota_unlocked = false;
        s_ota_unlock_expires_at_ms = 0;
    }

    if (out_unlocked != NULL) {
        *out_unlocked = s_ota_unlocked;
    }
    if (out_remaining_sec != NULL) {
        *out_remaining_sec = s_ota_unlocked
                             ? (uint32_t)((s_ota_unlock_expires_at_ms - now) / 1000UL)
                             : 0;
    }

#ifdef ESP_PLATFORM
    if (s_auth_mutex != NULL) {
        xSemaphoreGive(s_auth_mutex);
    }
#endif
    return ESP_OK;
}

bool auth_manager_is_ota_unlocked(void) {
    bool unlocked = false;
    auth_manager_get_ota_unlock_status(&unlocked, NULL);
    return unlocked;
}

#ifdef ESP_PLATFORM
// Background task on Core 1 polling the configured physical button for 3-second hold and broadcasting UDP/MQTT pairing beacons
static void configure_button_gpio_hw(const button_config_t *cfg, int8_t prev_pin) {
    if (prev_pin > 0 && prev_pin != cfg->pin) {
        gpio_reset_pin((gpio_num_t)prev_pin);
    }
    if (cfg->pin < 0) {
        ESP_LOGI(TAG, "Physical pairing/setup button disabled");
        return;
    }

    bool can_pull = auth_button_gpio_has_internal_pull(cfg->pin);
    bool use_pull = cfg->internal_pull && can_pull;
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << (uint32_t)cfg->pin),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = (use_pull && cfg->active_low) ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE,
        .pull_down_en = (use_pull && !cfg->active_low) ? GPIO_PULLDOWN_ENABLE : GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };
    gpio_config(&io_conf);
    ESP_LOGI(TAG, "Physical button configured on GPIO %d (active_%s, pull=%s%s)",
             (int)cfg->pin,
             cfg->active_low ? "low" : "high",
             use_pull ? (cfg->active_low ? "internal-up" : "internal-down") : "external",
             (!can_pull && cfg->internal_pull) ? " [input-only pin]" : "");
}

static void boot_button_monitor_task(void *pvParameters) {
    (void)pvParameters;
    button_config_t local_btn;
    if (s_auth_mutex != NULL && xSemaphoreTake(s_auth_mutex, pdMS_TO_TICKS(200)) == pdTRUE) {
        local_btn = s_active_btn_cfg;
        xSemaphoreGive(s_auth_mutex);
    } else {
        config_store_button_defaults(&local_btn);
    }

    configure_button_gpio_hw(&local_btn, BUTTON_GPIO_DISABLED);

    uint32_t hold_start_ms = 0;
    bool holding = false;
    bool triggered = false;
    uint32_t last_beacon_ms = 0;

    while (1) {
        uint32_t notified = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(100));
        uint32_t now_ms = get_now_ms();

        // Apply live button GPIO reconfiguration if requested
        bool need_reconfig = false;
        int8_t prev_pin = local_btn.pin;
        if (s_auth_mutex != NULL && xSemaphoreTake(s_auth_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
            if (s_btn_reconfig_pending) {
                local_btn = s_pending_btn_cfg;
                s_active_btn_cfg = s_pending_btn_cfg;
                s_btn_reconfig_pending = false;
                need_reconfig = true;
            }
            xSemaphoreGive(s_auth_mutex);
        }
        if (need_reconfig) {
            if (s_boot_btn_held) {
                s_boot_btn_held = false;
                led_manager_notify_state_change();
            }
            holding = false;
            triggered = false;
            configure_button_gpio_hw(&local_btn, prev_pin);
        }

        bool pressed = false;
        if (local_btn.pin >= 0) {
            int lvl = gpio_get_level((gpio_num_t)local_btn.pin);
            pressed = local_btn.active_low ? (lvl == 0) : (lvl != 0);
        }

        if (pressed) {
            if (!holding) {
                holding = true;
                hold_start_ms = now_ms;
                s_boot_btn_held = true;
                led_manager_notify_state_change();
            } else if (!triggered && (uint32_t)(now_ms - hold_start_ms) >= AUTH_BOOT_BTN_HOLD_MS) {
                triggered = true;
                s_boot_btn_held = false;
                ESP_LOGI(TAG, "Physical button (GPIO %d) held for 3s -> activating 60s Pairing Broadcast & 120s OTA Unlock!",
                         (int)local_btn.pin);
                auth_manager_start_pairing(NULL, NULL);
                auth_manager_unlock_ota(NULL);
                wifi_mgr_status_t wstat;
                memset(&wstat, 0, sizeof(wstat));
                if (wifi_manager_get_status(&wstat) == ESP_OK && !wstat.ap_active) {
                    wifi_manager_enable_setup_ap();
                }
                led_manager_notify_state_change();
            }
        } else {
            if (s_boot_btn_held) {
                s_boot_btn_held = false;
                led_manager_notify_state_change();
            }
            holding = false;
            triggered = false;
        }

        if (is_pairing_window_open_safe()) {
            if (notified > 0 || last_beacon_ms == 0 ||
                (uint32_t)(now_ms - last_beacon_ms) >= AUTH_DISCOVERY_INTERVAL_MS) {
                broadcast_pairing_beacon_once();
                last_beacon_ms = now_ms;
            }
        } else {
            last_beacon_ms = 0;
            close_udp_sock_if_open();
        }
    }
}
#endif

const int8_t *auth_get_safe_button_gpios(size_t *out_count) {
    if (out_count != NULL) {
        *out_count = sizeof(s_safe_button_gpios) / sizeof(s_safe_button_gpios[0]);
    }
    return s_safe_button_gpios;
}

bool auth_validate_button_gpio(int8_t gpio) {
    if (gpio == -1) {
        return true; // Disabled
    }
    for (size_t i = 0; i < sizeof(s_safe_button_gpios) / sizeof(s_safe_button_gpios[0]); i++) {
        if (s_safe_button_gpios[i] == gpio) {
            return true;
        }
    }
    return false;
}

bool auth_button_gpio_has_internal_pull(int8_t gpio) {
    return (gpio >= 0 && gpio <= 33 && auth_validate_button_gpio(gpio));
}

esp_err_t auth_validate_button_config(const button_config_t *cfg, char *err_msg, size_t err_len) {
    if (cfg == NULL) {
        if (err_msg && err_len > 0) snprintf(err_msg, err_len, "Button configuration is NULL");
        return ESP_ERR_INVALID_ARG;
    }
    if (!auth_validate_button_gpio(cfg->pin)) {
        if (err_msg && err_len > 0) {
            snprintf(err_msg, err_len, "Unsafe or invalid button GPIO %d", (int)cfg->pin);
        }
        return ESP_ERR_INVALID_ARG;
    }
    if (err_msg && err_len > 0) {
        err_msg[0] = '\0';
    }
    return ESP_OK;
}

esp_err_t auth_manager_apply_button_config(const button_config_t *cfg) {
    char err_buf[96] = {0};
    esp_err_t v = auth_validate_button_config(cfg, err_buf, sizeof(err_buf));
    if (v != ESP_OK) {
#ifdef ESP_PLATFORM
        ESP_LOGW(TAG, "Rejected button config: %s", err_buf);
#endif
        return v;
    }
#ifdef ESP_PLATFORM
    if (s_auth_mutex != NULL && xSemaphoreTake(s_auth_mutex, pdMS_TO_TICKS(500)) == pdTRUE) {
        s_pending_btn_cfg = *cfg;
        s_btn_reconfig_pending = true;
        xSemaphoreGive(s_auth_mutex);
    } else {
        s_pending_btn_cfg = *cfg;
        s_btn_reconfig_pending = true;
    }
    if (s_boot_btn_task != NULL) {
        xTaskNotifyGive(s_boot_btn_task);
    }
#else
    s_active_btn_cfg = *cfg;
#endif
    return ESP_OK;
}

esp_err_t auth_manager_get_button_config(button_config_t *out_cfg) {
    if (out_cfg == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
#ifdef ESP_PLATFORM
    if (s_auth_mutex != NULL && xSemaphoreTake(s_auth_mutex, pdMS_TO_TICKS(200)) == pdTRUE) {
        *out_cfg = s_btn_reconfig_pending ? s_pending_btn_cfg : s_active_btn_cfg;
        xSemaphoreGive(s_auth_mutex);
        return ESP_OK;
    }
#endif
    *out_cfg = s_active_btn_cfg;
    return ESP_OK;
}

esp_err_t auth_manager_init(void) {
#ifdef ESP_PLATFORM
    if (s_auth_mutex == NULL) {
        s_auth_mutex = xSemaphoreCreateMutex();
        if (s_auth_mutex == NULL) {
            return ESP_ERR_NO_MEM;
        }
    }

    config_store_button_defaults(&s_active_btn_cfg);
    button_config_t stored_btn;
    if (config_store_get_button(&stored_btn) == ESP_OK &&
        auth_validate_button_config(&stored_btn, NULL, 0) == ESP_OK) {
        s_active_btn_cfg = stored_btn;
    }
    s_pending_btn_cfg = s_active_btn_cfg;
    s_btn_reconfig_pending = false;

    if (s_boot_btn_task == NULL) {
        BaseType_t ok = xTaskCreatePinnedToCore(
            boot_button_monitor_task,
            "boot_btn_pair",
            4096,
            NULL,
            4,
            &s_boot_btn_task,
            APP_PROCESSING_TASK_CORE
        );
        if (ok != pdPASS) {
            ESP_LOGE(TAG, "Failed to create boot_btn_pair task");
            return ESP_ERR_NO_MEM;
        }
    }
#endif
    return ESP_OK;
}

bool auth_manager_is_boot_button_held(void) {
    return s_boot_btn_held;
}

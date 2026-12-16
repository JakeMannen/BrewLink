/**
 * @file config_store.h
 * @brief Persistent Configuration Store (NVS) for BrewLink Gateway
 * @details Thread-safe management of Wi-Fi credentials, MQTT broker parameters,
 *          and external client pairing secrets.
 */

#ifndef BREWLINK_CONFIG_STORE_H
#define BREWLINK_CONFIG_STORE_H

#include <stdint.h>
#include <stdbool.h>
#ifdef ESP_PLATFORM
#include "esp_err.h"
#else
#ifndef ESP_OK
typedef int esp_err_t;
#define ESP_OK          0
#define ESP_FAIL        -1
#endif
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define CONFIG_STORE_SSID_MAX_LEN        33
#define CONFIG_STORE_PASS_MAX_LEN        65
#define CONFIG_STORE_URI_MAX_LEN         128
#define CONFIG_STORE_USER_MAX_LEN        64
#define CONFIG_STORE_TOPIC_MAX_LEN       64
#define CONFIG_STORE_TOKEN_MAX_LEN       68
#define CONFIG_STORE_TOPIC_KEY_MAX_LEN   24
#define CONFIG_STORE_CLIENT_NAME_MAX_LEN 32
#define CONFIG_STORE_MAX_PAIRED_CLIENTS  8
#define CONFIG_STORE_MAX_PAIRED_BLE      3
#define CONFIG_STORE_BLE_NAME_MAX_LEN    32

/**
 * @brief Persistent record for a paired external client
 */
typedef struct {
    bool active;
    char client_name[CONFIG_STORE_CLIENT_NAME_MAX_LEN];
    char api_token[CONFIG_STORE_TOKEN_MAX_LEN];
    char mqtt_topic_key[CONFIG_STORE_TOPIC_KEY_MAX_LEN];
} paired_client_t;

/**
 * @brief Persistent record for a paired BLE peripheral device
 */
typedef struct {
    bool    active;
    uint8_t addr[6];
    uint8_t addr_type;
    uint8_t equipment_type;
    char    name[CONFIG_STORE_BLE_NAME_MAX_LEN];
    char    model[CONFIG_STORE_BLE_NAME_MAX_LEN];
} paired_ble_device_t;

/**
 * @brief Persistent record for status LED hardware mode & pin mapping
 */
typedef struct {
    uint8_t mode;            /**< 0=disabled, 1=onboard, 2=rgb_pwm, 3=ws2812 */
    int8_t  pin_onboard;     /**< GPIO for single-color onboard LED (default 13) */
    int8_t  pin_r;           /**< GPIO for discrete RGB Red channel (default 25) */
    int8_t  pin_g;           /**< GPIO for discrete RGB Green channel (default 26) */
    int8_t  pin_b;           /**< GPIO for discrete RGB Blue channel (default 27) */
    int8_t  pin_ws2812;      /**< GPIO for WS2812/NeoPixel data pin (default 14) */
    bool    active_low;      /**< false=active-high/common-cathode, true=active-low/common-anode */
    uint8_t color_order;     /**< WS2812 byte order: 0=GRB, 1=RGB */
    uint8_t brightness_pct;  /**< Global brightness 0..100% */
} led_config_t;

/**
 * @brief Persistent record for physical pairing/setup button GPIO configuration
 */
typedef struct {
    int8_t  pin;             /**< GPIO number (-1=disabled, 0=BOOT, or safe input GPIO e.g. 32/33) */
    bool    active_low;      /**< true=pressed reads LOW (switch to GND), false=pressed reads HIGH */
    bool    internal_pull;   /**< Enable internal pull-up/pull-down (ignored on input-only GPIO 34-39) */
} button_config_t;

/**
 * @brief In-memory cached configuration snapshot
 */
typedef struct {
    char wifi_ssid[CONFIG_STORE_SSID_MAX_LEN];
    char wifi_password[CONFIG_STORE_PASS_MAX_LEN];
    bool wifi_configured;

    char mqtt_broker_uri[CONFIG_STORE_URI_MAX_LEN];
    char mqtt_username[CONFIG_STORE_USER_MAX_LEN];
    char mqtt_password[CONFIG_STORE_PASS_MAX_LEN];
    char mqtt_topic_prefix[CONFIG_STORE_TOPIC_MAX_LEN];

    char api_token[CONFIG_STORE_TOKEN_MAX_LEN];
    char mqtt_topic_key[CONFIG_STORE_TOPIC_KEY_MAX_LEN];
    char paired_client_name[CONFIG_STORE_CLIENT_NAME_MAX_LEN];
    bool client_paired;

    paired_client_t     paired_clients[CONFIG_STORE_MAX_PAIRED_CLIENTS];
    paired_ble_device_t paired_ble[CONFIG_STORE_MAX_PAIRED_BLE];
    led_config_t        led;
    button_config_t     button;
} brewlink_config_t;

/**
 * @brief Initialize the configuration storage subsystem
 * @details Reads settings from NVS, falls back to secrets.h if NVS is empty.
 * @return ESP_OK on success, or ESP error code.
 */
esp_err_t config_store_init(void);

/**
 * @brief Get a thread-safe copy of the active configuration
 * @param[out] out_cfg Pointer to destination struct
 * @return ESP_OK on success, ESP_ERR_INVALID_ARG if out_cfg is NULL.
 */
esp_err_t config_store_get(brewlink_config_t *out_cfg);

/**
 * @brief Persist Wi-Fi credentials to NVS and update cache
 * @param[in] ssid Wi-Fi network SSID (null-terminated)
 * @param[in] password Wi-Fi network password (null-terminated, can be empty for open networks)
 * @return ESP_OK on success, or ESP error code.
 */
esp_err_t config_store_save_wifi(const char *ssid, const char *password);

/**
 * @brief Persist MQTT broker configuration to NVS and update cache
 * @param[in] broker_uri Broker URI (e.g., "mqtt://192.168.1.100:1883")
 * @param[in] username Broker username (optional, NULL or empty if unauthenticated)
 * @param[in] password Broker password (optional, NULL or empty)
 * @param[in] topic_prefix Custom topic prefix (optional, NULL defaults to "brewlink/")
 * @return ESP_OK on success, or ESP error code.
 */
esp_err_t config_store_save_mqtt(const char *broker_uri, const char *username,
                                 const char *password, const char *topic_prefix);

/**
 * @brief Persist external client pairing credentials to NVS and update cache
 * @param[in] api_token Generated 64-char hex API token (e.g. "bl_...")
 * @param[in] mqtt_topic_key Generated secret topic key (e.g. "tk_...")
 * @param[in] client_name Name of the paired external system
 * @return ESP_OK on success, or ESP error code.
 */
esp_err_t config_store_save_pairing(const char *api_token,
                                    const char *mqtt_topic_key,
                                    const char *client_name);

/**
 * @brief Delete a paired external client by its unique client_name (or pass NULL / "" to delete all)
 * @param[in] client_name Unique name of the paired external client to remove, or NULL to clear all
 * @return ESP_OK if deleted, ESP_ERR_NOT_FOUND if client_name was not found
 */
esp_err_t config_store_delete_paired_client(const char *client_name);

/**
 * @brief Retrieve all persisted paired external clients (up to CONFIG_STORE_MAX_PAIRED_CLIENTS)
 * @param[out] out_clients Array of CONFIG_STORE_MAX_PAIRED_CLIENTS entries
 * @return ESP_OK on success
 */
esp_err_t config_store_get_paired_clients(paired_client_t out_clients[CONFIG_STORE_MAX_PAIRED_CLIENTS]);

/**
 * @brief Clear Wi-Fi credentials from NVS
 * @return ESP_OK on success, or ESP error code.
 */
esp_err_t config_store_clear_wifi(void);

/**
 * @brief Save or update a paired BLE equipment device in NVS for automatic reconnection
 * @param addr 6-byte BLE MAC address
 * @param addr_type Address type (0 = Public, 1 = Random)
 * @param equipment_type Equipment type classification
 * @param name Unique device name
 * @param model Device model string
 * @return ESP_OK on success
 */
esp_err_t config_store_save_paired_ble(const uint8_t addr[6],
                                       uint8_t addr_type,
                                       uint8_t equipment_type,
                                       const char *name,
                                       const char *model);

/**
 * @brief Remove a paired BLE equipment device from NVS (e.g. when user explicitly disconnects/forgets)
 * @param addr 6-byte BLE MAC address
 * @return ESP_OK on success
 */
esp_err_t config_store_remove_paired_ble(const uint8_t addr[6]);

/**
 * @brief Retrieve all persisted paired BLE equipment devices (up to CONFIG_STORE_MAX_PAIRED_BLE)
 * @param[out] out_devices Array of CONFIG_STORE_MAX_PAIRED_BLE entries
 * @return ESP_OK on success
 */
esp_err_t config_store_get_paired_ble(paired_ble_device_t out_devices[CONFIG_STORE_MAX_PAIRED_BLE]);

/**
 * @brief Populate a led_config_t struct with BrewLink compile-time defaults
 * @param[out] out_led Destination LED config struct
 */
void config_store_led_defaults(led_config_t *out_led);

/**
 * @brief Persist status LED configuration to NVS and update in-memory cache
 * @param[in] led_cfg Validated LED configuration to store
 * @return ESP_OK on success, or ESP error code.
 */
esp_err_t config_store_save_led(const led_config_t *led_cfg);

/**
 * @brief Retrieve thread-safe copy of the persisted status LED configuration
 * @param[out] out_led Destination LED config struct
 * @return ESP_OK on success, or ESP error code.
 */
esp_err_t config_store_get_led(led_config_t *out_led);

/**
 * @brief Lightweight lock-safe check whether Wi-Fi STA SSID is configured
 */
bool config_store_is_wifi_configured(void);

/**
 * @brief Lightweight lock-safe check whether an MQTT broker URI is configured
 */
bool config_store_is_mqtt_configured(void);

/**
 * @brief Populate a button_config_t struct with BrewLink compile-time defaults
 * @param[out] out_btn Destination button config struct
 */
void config_store_button_defaults(button_config_t *out_btn);

/**
 * @brief Persist physical button configuration to NVS and update in-memory cache
 * @param[in] btn_cfg Validated button configuration to store
 * @return ESP_OK on success, or ESP error code.
 */
esp_err_t config_store_save_button(const button_config_t *btn_cfg);

/**
 * @brief Retrieve thread-safe copy of the persisted physical button configuration
 * @param[out] out_btn Destination button config struct
 * @return ESP_OK on success, or ESP error code.
 */
esp_err_t config_store_get_button(button_config_t *out_btn);

#ifdef __cplusplus
}
#endif

#endif // BREWLINK_CONFIG_STORE_H

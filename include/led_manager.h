/**
 * @file led_manager.h
 * @brief Configurable Onboard & External RGB Status LED Subsystem for BrewLink Gateway
 * @details Supports four runtime-selectable modes persisted in NVS:
 *            - LED_MODE_DISABLED:   LED off, pins released
 *            - LED_MODE_ONBOARD:    Single-color onboard LED via LEDC PWM (default GPIO 13)
 *            - LED_MODE_RGB_PWM:    Discrete 4-pin RGB LED via 3-ch LEDC PWM (CC or CA)
 *            - LED_MODE_RGB_WS2812: Addressable WS2812/NeoPixel RGB LED via RMT TX
 *          Runs on Core 1 with zero heap allocation in the animation loop.
 */

#ifndef BREWLINK_LED_MANAGER_H
#define BREWLINK_LED_MANAGER_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef ESP_PLATFORM
#include "esp_err.h"
#else
#ifndef ESP_OK
typedef int esp_err_t;
#define ESP_OK                  0
#define ESP_FAIL                -1
#endif
#ifndef ESP_ERR_NO_MEM
#define ESP_ERR_NO_MEM          0x101
#endif
#ifndef ESP_ERR_INVALID_ARG
#define ESP_ERR_INVALID_ARG     0x102
#endif
#ifndef ESP_ERR_INVALID_STATE
#define ESP_ERR_INVALID_STATE   0x103
#endif
#ifndef ESP_ERR_TIMEOUT
#define ESP_ERR_TIMEOUT         0x107
#endif
#endif

#include "config_store.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Hardware output mode for the status LED
 */
typedef enum {
    LED_MODE_DISABLED   = 0,  /**< Status LED disabled; GPIOs released */
    LED_MODE_ONBOARD    = 1,  /**< Single-color onboard LED via 1-ch LEDC PWM */
    LED_MODE_RGB_PWM    = 2,  /**< External discrete 4-pin RGB LED via 3-ch LEDC PWM */
    LED_MODE_RGB_WS2812 = 3   /**< External addressable WS2812/NeoPixel via RMT TX */
} led_mode_t;

/**
 * @brief Byte order for addressable WS2812/SK6812/PL9823 LEDs
 */
typedef enum {
    LED_COLOR_ORDER_GRB = 0,  /**< Standard WS2812B / SK6812 order */
    LED_COLOR_ORDER_RGB = 1   /**< RGB order (e.g. PL9823 / APA106 / some clones) */
} led_color_order_t;

/**
 * @brief Resolved gateway visual state (ordered from highest to lowest priority)
 */
typedef enum {
    LED_STATE_ERROR = 0,          /**< Critical error (OTA error or boiler hardware error) */
    LED_STATE_OTA_UPDATING,       /**< Firmware download / upload / verify / reboot */
    LED_STATE_BOOT_HOLD,          /**< Physical BOOT button held during 3s countdown */
    LED_STATE_PAIRING,            /**< External client pairing broadcast or OTA unlock open */
    LED_STATE_BLE_PAIRING,        /**< BLE scanning or connecting to equipment */
    LED_STATE_INTERACTION_REQ,    /**< Equipment awaiting brewer action/prompt */
    LED_STATE_WIFI_SETUP_AP,      /**< SoftAP onboarding active, STA disconnected */
    LED_STATE_WIFI_CONNECTING,    /**< Wi-Fi STA configured & connecting/reconnecting */
    LED_STATE_MQTT_DEGRADED,      /**< Wi-Fi connected, MQTT configured but broker offline */
    LED_STATE_CONNECTED_ACTIVE,   /**< Wi-Fi connected + >=1 BLE equipment connected */
    LED_STATE_CONNECTED_IDLE,     /**< Wi-Fi connected, waiting for BLE equipment */
    LED_STATE_BOOTING             /**< Initial startup before subsystems ready */
} led_state_t;

/**
 * @brief Short-lived transient overlay animations
 */
typedef enum {
    LED_OVERLAY_NONE = 0,
    LED_OVERLAY_IDENTIFY,         /**< 4s R->G->B->W test sequence (or onboard pulse) */
    LED_OVERLAY_PAIR_SUCCESS,     /**< 1.5s bright green double confirmation flash */
    LED_OVERLAY_ERROR_FLASH,      /**< 1.2s bright red triple error flash */
    LED_OVERLAY_PREVIEW           /**< Manual solid color preview from Web UI */
} led_overlay_t;

/**
 * @brief Linear 8-bit RGB color triplet
 */
typedef struct {
    uint8_t r;
    uint8_t g;
    uint8_t b;
} led_rgb_t;

/**
 * @brief Aggregated subsystem inputs fed into the pure state resolver
 */
typedef struct {
    bool    boot_complete;
    bool    ota_error;
    bool    ota_active;
    bool    ota_rebooting;
    bool    boot_btn_held;
    bool    pairing_window_open;
    bool    ota_unlocked;
    bool    ble_scanning;
    bool    ble_connecting;
    uint8_t ble_connected_count;
    bool    equipment_error;
    bool    equipment_interaction_req;
    bool    equipment_heating;
    bool    wifi_configured;
    bool    wifi_sta_connected;
    bool    wifi_ap_active;
    bool    mqtt_configured;
    bool    mqtt_connected;
} led_system_inputs_t;

/**
 * @brief Thread-safe status snapshot exposed via REST API and Web UI
 */
typedef struct {
    led_config_t  config;
    led_state_t   state;
    led_overlay_t active_overlay;
    led_rgb_t     logical_rgb;    /**< Pre-gamma logical RGB currently displayed (for UI swatch) */
    bool          initialized;
} led_status_snapshot_t;

// =============================================================================
// Pure / Host-Testable Validation, State Resolution & Render Helpers
// =============================================================================

/**
 * @brief Check whether a GPIO number is safe for LED output on ESP32 (ESP-WROOM-32)
 * @details Rejects GPIO 0 (BOOT button), 1/3 (UART0), 6-11 (internal SPI flash),
 *          34-39 (input-only), and out-of-range pins.
 */
bool led_validate_gpio(int8_t gpio);

/**
 * @brief Validate a full led_config_t structure (mode, active pins, distinct RGB pins, brightness)
 * @param[in]  cfg     Candidate configuration
 * @param[out] err_msg Optional human-readable error message buffer
 * @param[in]  err_len Size of err_msg buffer
 * @return ESP_OK if valid, ESP_ERR_INVALID_ARG otherwise
 */
esp_err_t led_validate_config(const led_config_t *cfg, char *err_msg, size_t err_len);

/**
 * @brief Return the list of safe ESP32 output GPIOs for LED usage
 * @param[out] out_count Number of entries in the returned array
 * @return Pointer to static array of safe GPIO numbers
 */
const int8_t *led_get_safe_gpios(size_t *out_count);

/**
 * @brief Check whether a given GPIO is actively used by the provided LED configuration
 */
bool led_config_uses_gpio(const led_config_t *cfg, int8_t gpio);

/**
 * @brief Resolve the highest-priority led_state_t from aggregated subsystem inputs
 */
led_state_t led_resolve_state(const led_system_inputs_t *in);

/**
 * @brief Compute gamma-corrected LED output frame (0..255 per channel) and logical preview color
 * @param[in]  state           Active resolved gateway state
 * @param[in]  overlay         Active transient overlay (or LED_OVERLAY_NONE)
 * @param[in]  preview_rgb     Color used when overlay == LED_OVERLAY_PREVIEW
 * @param[in]  ota_rebooting   True when OTA is in REBOOTING phase (solid bright magenta)
 * @param[in]  heating_active  True when boiler is actively heating/mashing in CONNECTED_ACTIVE
 * @param[in]  mode            Active hardware mode (RGB vs onboard single-color)
 * @param[in]  brightness_pct  Global brightness 0..100%
 * @param[in]  now_ms          Monotonic millisecond timestamp
 * @param[in]  overlay_elapsed_ms Milliseconds elapsed since overlay started
 * @param[out] out_hw_rgb      Gamma-corrected hardware output (onboard uses .r as mono duty)
 * @param[out] out_logical_rgb Optional pre-gamma RGB for UI color swatch preview
 */
void led_compute_frame(led_state_t state,
                       led_overlay_t overlay,
                       led_rgb_t preview_rgb,
                       bool ota_rebooting,
                       bool heating_active,
                       led_mode_t mode,
                       uint8_t brightness_pct,
                       uint32_t now_ms,
                       uint32_t overlay_elapsed_ms,
                       led_rgb_t *out_hw_rgb,
                       led_rgb_t *out_logical_rgb);

/**
 * @brief Pack an RGB pixel into 3 WS2812 wire bytes respecting GRB vs RGB color order
 */
void led_pack_ws2812_bytes(led_rgb_t rgb, led_color_order_t order, uint8_t out_bytes[3]);

/**
 * @brief Convert an 8-bit brightness value to PWM duty respecting active_low polarity
 */
uint8_t led_apply_polarity(uint8_t duty, bool active_low);

/**
 * @brief Map an 8-bit brightness value (0..255) to full ESP32 8-bit LEDC duty (0..256)
 * @details 0 maps to 0 (true 0% duty) and 255 maps to 256 (true 100% duty on 2^8 timer).
 */
uint32_t led_pwm_duty_8bit(uint8_t val);

/**
 * @brief Convert led_mode_t to lowercase string identifier
 */
const char *led_mode_to_str(led_mode_t mode);

/**
 * @brief Parse led_mode_t from string identifier ("disabled", "onboard", "rgb_pwm", "ws2812")
 * @return true if recognized, false otherwise
 */
bool led_mode_from_str(const char *str, led_mode_t *out_mode);

/**
 * @brief Convert led_state_t to lowercase string identifier
 */
const char *led_state_to_str(led_state_t state);

/**
 * @brief Convert led_color_order_t to string ("grb" / "rgb")
 */
const char *led_color_order_to_str(led_color_order_t order);

// =============================================================================
// Runtime ESP32 LED Manager API
// =============================================================================

/**
 * @brief Initialize LED subsystem from persisted config_store settings and start Core 1 task
 */
esp_err_t led_manager_init(void);

/**
 * @brief Mark gateway boot complete so LED transitions from LED_STATE_BOOTING to normal states
 */
void led_manager_set_boot_complete(bool complete);

/**
 * @brief Validate and hot-apply a new LED configuration without rebooting
 * @details Tears down prior LEDC/RMT driver, releases unused GPIOs, and starts the new backend.
 *          Caller should also call config_store_save_led() to persist across reboots.
 */
esp_err_t led_manager_apply_config(const led_config_t *new_cfg);

/**
 * @brief Wake the Core 1 LED task immediately after a subsystem state change
 */
void led_manager_notify_state_change(void);

/**
 * @brief Trigger a non-blocking transient overlay (identify, pair success, error flash)
 */
esp_err_t led_manager_trigger_overlay(led_overlay_t overlay);

/**
 * @brief Start a temporary manual RGB preview overlay (e.g. from Web UI test controls)
 * @param rgb         Target RGB color
 * @param duration_ms Duration in milliseconds (clamped to 500..10000 ms)
 */
esp_err_t led_manager_start_preview(led_rgb_t rgb, uint32_t duration_ms);

/**
 * @brief Copy a thread-safe snapshot of the current LED configuration, state, and preview color
 */
esp_err_t led_manager_get_status(led_status_snapshot_t *out_status);

#ifdef __cplusplus
}
#endif

#endif // BREWLINK_LED_MANAGER_H

/**
 * @file led_manager.c
 * @brief Configurable Onboard & External RGB Status LED Subsystem Implementation
 */

#include "led_manager.h"
#include "config.h"
#include <string.h>
#include <stdio.h>

#ifdef ESP_PLATFORM
#include "esp_log.h"
#include "esp_timer.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "driver/rmt_tx.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

#include "auth_manager.h"
#include "ble_manager.h"
#include "equipment_manager.h"
#include "mqtt_manager.h"
#include "ota_manager.h"
#include "wifi_manager.h"

static const char *TAG = "LED_MGR";
#endif

// Safe ESP32 (ESP-WROOM-32) output GPIOs (excludes 0 BOOT, 1/3 UART0, 6-11 SPI flash, 34-39 input-only)
static const int8_t s_safe_gpios[] = {
    2, 4, 5, 12, 13, 14, 15, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27, 32, 33
};

// 8-bit perceptual gamma correction table (gamma ~= 2.2) stored in Flash
static const uint8_t s_gamma_lut[256] = {
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   1,   1,   1,   1,
      1,   1,   1,   1,   1,   1,   1,   1,   1,   2,   2,   2,   2,   2,   2,   2,
      2,   3,   3,   3,   3,   3,   3,   3,   4,   4,   4,   4,   4,   5,   5,   5,
      5,   6,   6,   6,   6,   7,   7,   7,   7,   8,   8,   8,   9,   9,   9,  10,
     10,  10,  11,  11,  11,  12,  12,  13,  13,  13,  14,  14,  15,  15,  16,  16,
     17,  17,  18,  18,  19,  19,  20,  20,  21,  21,  22,  22,  23,  24,  24,  25,
     25,  26,  27,  27,  28,  29,  29,  30,  31,  32,  32,  33,  34,  35,  35,  36,
     37,  38,  39,  39,  40,  41,  42,  43,  44,  45,  46,  47,  48,  49,  50,  50,
     51,  52,  54,  55,  56,  57,  58,  59,  60,  61,  62,  63,  64,  66,  67,  68,
     69,  70,  72,  73,  74,  75,  77,  78,  79,  81,  82,  83,  85,  86,  87,  89,
     90,  92,  93,  95,  96,  98,  99, 101, 102, 104, 105, 107, 109, 110, 112, 114,
    115, 117, 119, 120, 122, 124, 126, 127, 129, 131, 133, 135, 137, 138, 140, 142,
    144, 146, 148, 150, 152, 154, 156, 158, 160, 162, 164, 167, 169, 171, 173, 175,
    177, 180, 182, 184, 186, 189, 191, 193, 196, 198, 200, 203, 205, 208, 210, 213,
    215, 218, 220, 223, 225, 228, 231, 233, 236, 239, 241, 244, 247, 249, 252, 255
};

// =============================================================================
// Pure / Host-Testable Helpers
// =============================================================================

const int8_t *led_get_safe_gpios(size_t *out_count) {
    if (out_count != NULL) {
        *out_count = sizeof(s_safe_gpios) / sizeof(s_safe_gpios[0]);
    }
    return s_safe_gpios;
}

bool led_validate_gpio(int8_t gpio) {
    for (size_t i = 0; i < sizeof(s_safe_gpios) / sizeof(s_safe_gpios[0]); i++) {
        if (s_safe_gpios[i] == gpio) {
            return true;
        }
    }
    return false;
}

bool led_config_uses_gpio(const led_config_t *cfg, int8_t gpio) {
    if (cfg == NULL || gpio < 0) {
        return false;
    }
    switch ((led_mode_t)cfg->mode) {
        case LED_MODE_ONBOARD:
            return cfg->pin_onboard == gpio;
        case LED_MODE_RGB_PWM:
            return cfg->pin_r == gpio || cfg->pin_g == gpio || cfg->pin_b == gpio;
        case LED_MODE_RGB_WS2812:
            return cfg->pin_ws2812 == gpio;
        case LED_MODE_DISABLED:
        default:
            return false;
    }
}

esp_err_t led_validate_config(const led_config_t *cfg, char *err_msg, size_t err_len) {
    if (cfg == NULL) {
        if (err_msg && err_len > 0) snprintf(err_msg, err_len, "LED configuration is NULL");
        return ESP_ERR_INVALID_ARG;
    }

    if (cfg->mode > LED_MODE_RGB_WS2812) {
        if (err_msg && err_len > 0) snprintf(err_msg, err_len, "Invalid LED mode (%u)", (unsigned)cfg->mode);
        return ESP_ERR_INVALID_ARG;
    }

    if (cfg->brightness_pct > 100U) {
        if (err_msg && err_len > 0) snprintf(err_msg, err_len, "Brightness must be between 0 and 100");
        return ESP_ERR_INVALID_ARG;
    }

    if (cfg->color_order > LED_COLOR_ORDER_RGB) {
        if (err_msg && err_len > 0) snprintf(err_msg, err_len, "Invalid WS2812 color order");
        return ESP_ERR_INVALID_ARG;
    }

    switch ((led_mode_t)cfg->mode) {
        case LED_MODE_DISABLED:
            break;

        case LED_MODE_ONBOARD:
            if (!led_validate_gpio(cfg->pin_onboard)) {
                if (err_msg && err_len > 0) {
                    snprintf(err_msg, err_len, "Unsafe or invalid onboard LED GPIO %d", (int)cfg->pin_onboard);
                }
                return ESP_ERR_INVALID_ARG;
            }
            break;

        case LED_MODE_RGB_PWM:
            if (!led_validate_gpio(cfg->pin_r)) {
                if (err_msg && err_len > 0) snprintf(err_msg, err_len, "Unsafe or invalid Red GPIO %d", (int)cfg->pin_r);
                return ESP_ERR_INVALID_ARG;
            }
            if (!led_validate_gpio(cfg->pin_g)) {
                if (err_msg && err_len > 0) snprintf(err_msg, err_len, "Unsafe or invalid Green GPIO %d", (int)cfg->pin_g);
                return ESP_ERR_INVALID_ARG;
            }
            if (!led_validate_gpio(cfg->pin_b)) {
                if (err_msg && err_len > 0) snprintf(err_msg, err_len, "Unsafe or invalid Blue GPIO %d", (int)cfg->pin_b);
                return ESP_ERR_INVALID_ARG;
            }
            if (cfg->pin_r == cfg->pin_g || cfg->pin_r == cfg->pin_b || cfg->pin_g == cfg->pin_b) {
                if (err_msg && err_len > 0) {
                    snprintf(err_msg, err_len, "RGB Red, Green, and Blue GPIOs must be distinct");
                }
                return ESP_ERR_INVALID_ARG;
            }
            break;

        case LED_MODE_RGB_WS2812:
            if (!led_validate_gpio(cfg->pin_ws2812)) {
                if (err_msg && err_len > 0) {
                    snprintf(err_msg, err_len, "Unsafe or invalid WS2812 data GPIO %d", (int)cfg->pin_ws2812);
                }
                return ESP_ERR_INVALID_ARG;
            }
            break;
    }

    if (err_msg && err_len > 0) {
        err_msg[0] = '\0';
    }
    return ESP_OK;
}

led_state_t led_resolve_state(const led_system_inputs_t *in) {
    if (in == NULL) {
        return LED_STATE_BOOTING;
    }

    // Priority 1: Critical Errors (OTA error or equipment hardware error)
    if (in->ota_error || in->equipment_error) {
        return LED_STATE_ERROR;
    }

    // Priority 2: Firmware OTA transfer / verification / reboot
    if (in->ota_active || in->ota_rebooting) {
        return LED_STATE_OTA_UPDATING;
    }

    // Priority 3: Physical BOOT button being held (<3s feedback)
    if (in->boot_btn_held) {
        return LED_STATE_BOOT_HOLD;
    }

    // Priority 4: External client pairing broadcast window or OTA physical unlock window
    if (in->pairing_window_open || in->ota_unlocked) {
        return LED_STATE_PAIRING;
    }

    // Priority 5: BLE scanning or connecting to a peripheral
    if (in->ble_scanning || in->ble_connecting) {
        return LED_STATE_BLE_PAIRING;
    }

    // Priority 6: Equipment interaction required (mash-in, sparge, hop addition prompt)
    if (in->equipment_interaction_req) {
        return LED_STATE_INTERACTION_REQ;
    }

    // Before networking/BLE boot finishes, remain in BOOTING
    if (!in->boot_complete) {
        return LED_STATE_BOOTING;
    }

    // Priority 7: Setup SoftAP onboarding active while STA is offline
    if (in->wifi_ap_active && !in->wifi_sta_connected) {
        return LED_STATE_WIFI_SETUP_AP;
    }

    // Priority 8: Wi-Fi STA configured and connecting / reconnecting
    if (in->wifi_configured && !in->wifi_sta_connected) {
        return LED_STATE_WIFI_CONNECTING;
    }

    // Priority 9: Wi-Fi connected, MQTT broker configured, but broker disconnected
    if (in->wifi_sta_connected && in->mqtt_configured && !in->mqtt_connected) {
        return LED_STATE_MQTT_DEGRADED;
    }

    // Priority 10: Fully operational with >= 1 BLE equipment connected
    if (in->ble_connected_count > 0) {
        return LED_STATE_CONNECTED_ACTIVE;
    }

    // Priority 11: Wi-Fi connected and healthy, awaiting BLE equipment
    if (in->wifi_sta_connected) {
        return LED_STATE_CONNECTED_IDLE;
    }

    return LED_STATE_BOOTING;
}

// Smooth triangle wave (0..255) with period_ms
static uint8_t wave_triangle(uint32_t now_ms, uint32_t period_ms) {
    if (period_ms == 0) return 255;
    uint32_t half = period_ms / 2U;
    if (half == 0) return 255;
    uint32_t pos = now_ms % period_ms;
    if (pos < half) {
        return (uint8_t)((pos * 255U) / half);
    }
    return (uint8_t)(((period_ms - pos) * 255U) / half);
}

// Scaled triangle breathe between min_val and max_val
static uint8_t wave_breathe(uint32_t now_ms, uint32_t period_ms, uint8_t min_val, uint8_t max_val) {
    uint8_t tri = wave_triangle(now_ms, period_ms);
    return (uint8_t)(min_val + (((uint32_t)(max_val - min_val) * tri) / 255U));
}

static uint8_t scale_u8(uint8_t val, uint8_t factor_255) {
    return (uint8_t)(((uint32_t)val * (uint32_t)factor_255) / 255U);
}

static uint8_t apply_brightness_and_gamma(uint8_t val, uint8_t brightness_pct) {
    if (val == 0 || brightness_pct == 0) {
        return 0;
    }
    if (brightness_pct > 100U) {
        brightness_pct = 100U;
    }
    uint32_t scaled = ((uint32_t)val * (uint32_t)brightness_pct) / 100U;
    if (scaled > 255U) scaled = 255U;
    uint8_t g = s_gamma_lut[scaled];
    // Ensure a non-zero dim level stays visibly lit (>0) when brightness > 0
    if (g == 0 && scaled > 0) {
        g = 1;
    }
    return g;
}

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
                       led_rgb_t *out_logical_rgb) {
    led_rgb_t logical = {0, 0, 0};
    uint8_t mono_level = 0;

    if (mode == LED_MODE_DISABLED || brightness_pct == 0) {
        if (out_hw_rgb) {
            out_hw_rgb->r = 0;
            out_hw_rgb->g = 0;
            out_hw_rgb->b = 0;
        }
        if (out_logical_rgb) {
            *out_logical_rgb = logical;
        }
        return;
    }

    // 1. Transient overlays take precedence when active
    if (overlay == LED_OVERLAY_IDENTIFY) {
        if (overlay_elapsed_ms < 1000U) {
            logical = (led_rgb_t){255, 0, 0};     // Red
        } else if (overlay_elapsed_ms < 2000U) {
            logical = (led_rgb_t){0, 255, 0};     // Green
        } else if (overlay_elapsed_ms < 3000U) {
            logical = (led_rgb_t){0, 0, 255};     // Blue
        } else {
            logical = (led_rgb_t){255, 255, 255}; // White
        }
        // Onboard single-color: 5 rapid pulses across the 4s window
        mono_level = ((overlay_elapsed_ms % 400U) < 200U) ? 255 : 0;
    } else if (overlay == LED_OVERLAY_PAIR_SUCCESS) {
        // 2x bright green confirmation flashes over 1500 ms
        bool on = (overlay_elapsed_ms < 250U) ||
                  (overlay_elapsed_ms >= 450U && overlay_elapsed_ms < 700U) ||
                  (overlay_elapsed_ms >= 900U && overlay_elapsed_ms < 1300U);
        if (on) {
            logical = (led_rgb_t){0, 255, 64};
            mono_level = 255;
        }
    } else if (overlay == LED_OVERLAY_ERROR_FLASH) {
        // 3x bright red flashes over 1200 ms
        uint32_t slot = overlay_elapsed_ms % 360U;
        if (slot < 180U) {
            logical = (led_rgb_t){255, 0, 0};
            mono_level = 255;
        }
    } else if (overlay == LED_OVERLAY_PREVIEW) {
        logical = preview_rgb;
        uint16_t max_c = preview_rgb.r;
        if (preview_rgb.g > max_c) max_c = preview_rgb.g;
        if (preview_rgb.b > max_c) max_c = preview_rgb.b;
        mono_level = (uint8_t)max_c;
    } else {
        // 2. Normal state machine rendering
        switch (state) {
            case LED_STATE_ERROR: {
                // Fast triple-blink: 3x (120 ms on / 120 ms off) + 600 ms pause = 1320 ms cycle
                uint32_t t = now_ms % 1320U;
                bool on = (t < 120U) || (t >= 240U && t < 360U) || (t >= 480U && t < 600U);
                if (on) {
                    logical = (led_rgb_t){255, 0, 0};
                    mono_level = 255;
                }
                break;
            }

            case LED_STATE_OTA_UPDATING: {
                if (ota_rebooting) {
                    logical = (led_rgb_t){220, 0, 255};
                    mono_level = 255;
                } else {
                    bool on = ((now_ms % 200U) < 100U);
                    if (on) {
                        logical = (led_rgb_t){200, 0, 255};
                        mono_level = 255;
                    }
                }
                break;
            }

            case LED_STATE_BOOT_HOLD: {
                // Rapidly brightening sawtooth pulse (300 ms period)
                uint8_t lvl = (uint8_t)(40U + (((now_ms % 300U) * 215U) / 300U));
                logical = (led_rgb_t){lvl, lvl, lvl};
                mono_level = lvl;
                break;
            }

            case LED_STATE_PAIRING: {
                // RGB: Cyan rhythmic pulse (600 ms); Onboard: double-blink every 1000 ms
                bool rgb_on = ((now_ms % 600U) < 300U);
                if (rgb_on) {
                    logical = (led_rgb_t){0, 220, 255};
                }
                uint32_t m = now_ms % 1000U;
                mono_level = ((m < 150U) || (m >= 300U && m < 450U)) ? 255 : 0;
                break;
            }

            case LED_STATE_BLE_PAIRING: {
                // Fast blink (250 ms on / 250 ms off) in vivid blue
                bool on = ((now_ms % 500U) < 250U);
                if (on) {
                    logical = (led_rgb_t){0, 90, 255};
                    mono_level = 255;
                }
                break;
            }

            case LED_STATE_INTERACTION_REQ: {
                // Attention amber pulse (500 ms on / 500 ms off)
                uint8_t lvl = wave_breathe(now_ms, 1000U, 20, 255);
                logical = (led_rgb_t){lvl, scale_u8(120, lvl), 0};
                mono_level = ((now_ms % 1000U) < 500U) ? 255 : 0;
                break;
            }

            case LED_STATE_WIFI_SETUP_AP: {
                // RGB: Yellow slow breathe (2000 ms); Onboard: slow blink (1s on / 1s off)
                uint8_t lvl = wave_breathe(now_ms, 2000U, 25, 255);
                logical = (led_rgb_t){lvl, scale_u8(200, lvl), 0};
                mono_level = ((now_ms % 2000U) < 1000U) ? 255 : 0;
                break;
            }

            case LED_STATE_WIFI_CONNECTING: {
                // Medium warm-yellow blink (400 ms on / 400 ms off)
                bool on = ((now_ms % 800U) < 400U);
                if (on) {
                    logical = (led_rgb_t){255, 165, 0};
                    mono_level = 255;
                }
                break;
            }

            case LED_STATE_MQTT_DEGRADED: {
                // Slow orange blip (200 ms on / 1800 ms off)
                bool on = ((now_ms % 2000U) < 200U);
                if (on) {
                    logical = (led_rgb_t){255, 85, 0};
                    mono_level = 255;
                }
                break;
            }

            case LED_STATE_CONNECTED_ACTIVE: {
                // Green solid, or gentle slow breathe when actively heating/mashing
                if (heating_active) {
                    uint8_t lvl = wave_breathe(now_ms, 2400U, 95, 255);
                    logical = (led_rgb_t){0, lvl, scale_u8(20, lvl)};
                    mono_level = lvl;
                } else {
                    logical = (led_rgb_t){0, 220, 35};
                    mono_level = 220;
                }
                break;
            }

            case LED_STATE_CONNECTED_IDLE: {
                // RGB: Calm teal/soft-blue breathe (3000 ms); Onboard: 120 ms heartbeat blip every 3s
                uint8_t lvl = wave_breathe(now_ms, 3000U, 20, 180);
                logical = (led_rgb_t){0, scale_u8(150, lvl), lvl};
                mono_level = ((now_ms % 3000U) < 120U) ? 220 : 0;
                break;
            }

            case LED_STATE_BOOTING:
            default: {
                uint8_t lvl = wave_breathe(now_ms, 1600U, 25, 200);
                logical = (led_rgb_t){lvl, lvl, lvl};
                mono_level = lvl;
                break;
            }
        }
    }

    if (out_logical_rgb != NULL) {
        if (mode == LED_MODE_ONBOARD) {
            // Reflect actual onboard luminance in UI swatch while preserving state tint
            if (mono_level == 0) {
                out_logical_rgb->r = 0;
                out_logical_rgb->g = 0;
                out_logical_rgb->b = 0;
            } else {
                out_logical_rgb->r = logical.r;
                out_logical_rgb->g = logical.g;
                out_logical_rgb->b = logical.b;
            }
        } else {
            *out_logical_rgb = logical;
        }
    }

    if (out_hw_rgb != NULL) {
        if (mode == LED_MODE_ONBOARD) {
            uint8_t duty = apply_brightness_and_gamma(mono_level, brightness_pct);
            out_hw_rgb->r = duty;
            out_hw_rgb->g = duty;
            out_hw_rgb->b = duty;
        } else {
            out_hw_rgb->r = apply_brightness_and_gamma(logical.r, brightness_pct);
            out_hw_rgb->g = apply_brightness_and_gamma(logical.g, brightness_pct);
            out_hw_rgb->b = apply_brightness_and_gamma(logical.b, brightness_pct);
        }
    }
}

void led_pack_ws2812_bytes(led_rgb_t rgb, led_color_order_t order, uint8_t out_bytes[3]) {
    if (out_bytes == NULL) return;
    if (order == LED_COLOR_ORDER_RGB) {
        out_bytes[0] = rgb.r;
        out_bytes[1] = rgb.g;
        out_bytes[2] = rgb.b;
    } else {
        // Default GRB (WS2812B / SK6812)
        out_bytes[0] = rgb.g;
        out_bytes[1] = rgb.r;
        out_bytes[2] = rgb.b;
    }
}

uint8_t led_apply_polarity(uint8_t duty, bool active_low) {
    return active_low ? (uint8_t)(255U - duty) : duty;
}

uint32_t led_pwm_duty_8bit(uint8_t val) {
    return (val >= 255U) ? 256U : (uint32_t)val;
}

const char *led_mode_to_str(led_mode_t mode) {
    switch (mode) {
        case LED_MODE_DISABLED:   return "disabled";
        case LED_MODE_ONBOARD:    return "onboard";
        case LED_MODE_RGB_PWM:    return "rgb_pwm";
        case LED_MODE_RGB_WS2812: return "ws2812";
        default:                  return "unknown";
    }
}

bool led_mode_from_str(const char *str, led_mode_t *out_mode) {
    if (str == NULL || out_mode == NULL) return false;
    if (strcmp(str, "disabled") == 0) {
        *out_mode = LED_MODE_DISABLED;
        return true;
    }
    if (strcmp(str, "onboard") == 0) {
        *out_mode = LED_MODE_ONBOARD;
        return true;
    }
    if (strcmp(str, "rgb_pwm") == 0) {
        *out_mode = LED_MODE_RGB_PWM;
        return true;
    }
    if (strcmp(str, "ws2812") == 0) {
        *out_mode = LED_MODE_RGB_WS2812;
        return true;
    }
    return false;
}

const char *led_state_to_str(led_state_t state) {
    switch (state) {
        case LED_STATE_ERROR:            return "error";
        case LED_STATE_OTA_UPDATING:     return "ota_updating";
        case LED_STATE_BOOT_HOLD:        return "boot_hold";
        case LED_STATE_PAIRING:          return "pairing";
        case LED_STATE_BLE_PAIRING:      return "ble_pairing";
        case LED_STATE_INTERACTION_REQ:  return "interaction_required";
        case LED_STATE_WIFI_SETUP_AP:    return "wifi_setup_ap";
        case LED_STATE_WIFI_CONNECTING:  return "wifi_connecting";
        case LED_STATE_MQTT_DEGRADED:    return "mqtt_degraded";
        case LED_STATE_CONNECTED_ACTIVE: return "connected_active";
        case LED_STATE_CONNECTED_IDLE:   return "connected_idle";
        case LED_STATE_BOOTING:          return "booting";
        default:                         return "unknown";
    }
}

const char *led_color_order_to_str(led_color_order_t order) {
    return (order == LED_COLOR_ORDER_RGB) ? "rgb" : "grb";
}

// =============================================================================
// ESP32 Runtime Hardware Backends & Core 1 Animation Task
// =============================================================================
#ifdef ESP_PLATFORM

#define LED_LEDC_SPEED_MODE      LEDC_LOW_SPEED_MODE
#define LED_LEDC_TIMER           LEDC_TIMER_0
#define LED_LEDC_CH_R            LEDC_CHANNEL_0
#define LED_LEDC_CH_G            LEDC_CHANNEL_1
#define LED_LEDC_CH_B            LEDC_CHANNEL_2
#define LED_LEDC_FREQ_HZ         5000
#define LED_LEDC_DUTY_RES        LEDC_TIMER_8_BIT

#define LED_WS2812_RMT_RES_HZ    10000000U  // 10 MHz -> 100 ns per tick

#define LED_OVERLAY_IDENTIFY_MS  4000U
#define LED_OVERLAY_PAIR_OK_MS   1500U
#define LED_OVERLAY_ERR_FLASH_MS 1200U

static SemaphoreHandle_t    s_led_mutex = NULL;
static TaskHandle_t         s_led_task = NULL;
static bool                 s_initialized = false;
static bool                 s_boot_complete = false;

static led_config_t         s_active_cfg;
static led_config_t         s_pending_cfg;
static bool                 s_reconfig_pending = false;

static led_state_t          s_current_state = LED_STATE_BOOTING;
static led_rgb_t            s_current_logical_rgb = {0, 0, 0};

static led_overlay_t        s_overlay = LED_OVERLAY_NONE;
static uint32_t             s_overlay_start_ms = 0;
static uint32_t             s_overlay_duration_ms = 0;
static led_rgb_t            s_preview_rgb = {0, 0, 0};

// Active hardware driver handles (owned exclusively by led_status_task)
static led_mode_t           s_hw_mode = LED_MODE_DISABLED;
static int8_t               s_hw_pins[3] = {-1, -1, -1};
static bool                 s_hw_active_low = false;
static led_color_order_t    s_hw_color_order = LED_COLOR_ORDER_GRB;
static rmt_channel_handle_t s_rmt_chan = NULL;
static rmt_encoder_handle_t s_rmt_encoder = NULL;
static uint8_t              s_ws2812_buf[3] = {0, 0, 0};
static bool                 s_last_hw_valid = false;
static led_rgb_t            s_last_hw_rgb = {0, 0, 0};
static uint32_t             s_last_rmt_refresh_ms = 0;

static uint32_t led_now_ms(void) {
    return (uint32_t)(esp_timer_get_time() / 1000LL);
}

static void hw_deconfig_ledc_channel(ledc_channel_t ch, int8_t pin) {
    ledc_stop(LED_LEDC_SPEED_MODE, ch, 0);
    ledc_channel_config_t deconf = {0};
    deconf.speed_mode  = LED_LEDC_SPEED_MODE;
    deconf.channel     = ch;
    deconf.deconfigure = true;
    ledc_channel_config(&deconf);
    if (pin >= 0) {
        gpio_reset_pin((gpio_num_t)pin);
    }
}

static void hw_teardown(void) {
    if (s_hw_mode == LED_MODE_ONBOARD) {
        hw_deconfig_ledc_channel(LED_LEDC_CH_R, s_hw_pins[0]);
    } else if (s_hw_mode == LED_MODE_RGB_PWM) {
        hw_deconfig_ledc_channel(LED_LEDC_CH_R, s_hw_pins[0]);
        hw_deconfig_ledc_channel(LED_LEDC_CH_G, s_hw_pins[1]);
        hw_deconfig_ledc_channel(LED_LEDC_CH_B, s_hw_pins[2]);
    } else if (s_hw_mode == LED_MODE_RGB_WS2812) {
        // Send black pixel before disabling so WS2812 turns off cleanly
        if (s_rmt_chan != NULL && s_rmt_encoder != NULL) {
            s_ws2812_buf[0] = 0;
            s_ws2812_buf[1] = 0;
            s_ws2812_buf[2] = 0;
            rmt_transmit_config_t tx_cfg = {
                .loop_count = 0,
                .flags.eot_level = 0,
            };
            if (rmt_transmit(s_rmt_chan, s_rmt_encoder, s_ws2812_buf, sizeof(s_ws2812_buf), &tx_cfg) == ESP_OK) {
                rmt_tx_wait_all_done(s_rmt_chan, pdMS_TO_TICKS(20));
            }
            rmt_disable(s_rmt_chan);
        }
        if (s_rmt_encoder != NULL) {
            rmt_del_encoder(s_rmt_encoder);
            s_rmt_encoder = NULL;
        }
        if (s_rmt_chan != NULL) {
            rmt_del_channel(s_rmt_chan);
            s_rmt_chan = NULL;
        }
        if (s_hw_pins[0] >= 0) {
            gpio_reset_pin((gpio_num_t)s_hw_pins[0]);
        }
    }

    s_hw_mode = LED_MODE_DISABLED;
    s_hw_pins[0] = -1;
    s_hw_pins[1] = -1;
    s_hw_pins[2] = -1;
    s_last_hw_valid = false;
}

static esp_err_t hw_init_ledc_timer(void) {
    ledc_timer_config_t timer_cfg = {
        .speed_mode      = LED_LEDC_SPEED_MODE,
        .duty_resolution = LED_LEDC_DUTY_RES,
        .timer_num       = LED_LEDC_TIMER,
        .freq_hz         = LED_LEDC_FREQ_HZ,
        .clk_cfg         = LEDC_AUTO_CLK,
    };
    return ledc_timer_config(&timer_cfg);
}

static esp_err_t hw_init_ledc_channel(ledc_channel_t ch, int8_t pin, bool active_low) {
    ledc_channel_config_t ch_cfg = {0};
    ch_cfg.gpio_num            = (int)pin;
    ch_cfg.speed_mode          = LED_LEDC_SPEED_MODE;
    ch_cfg.channel             = ch;
    ch_cfg.timer_sel           = LED_LEDC_TIMER;
    ch_cfg.duty                = 0;
    ch_cfg.hpoint              = 0;
    ch_cfg.flags.output_invert = active_low ? 1U : 0U;
    return ledc_channel_config(&ch_cfg);
}

static esp_err_t hw_setup(const led_config_t *cfg) {
    hw_teardown();

    if (cfg == NULL || cfg->mode == LED_MODE_DISABLED) {
        ESP_LOGI(TAG, "Status LED hardware disabled");
        return ESP_OK;
    }

    esp_err_t err = ESP_OK;
    s_hw_active_low = cfg->active_low;
    s_hw_color_order = (led_color_order_t)cfg->color_order;

    if (cfg->mode == LED_MODE_ONBOARD) {
        err = hw_init_ledc_timer();
        if (err == ESP_OK) {
            err = hw_init_ledc_channel(LED_LEDC_CH_R, cfg->pin_onboard, cfg->active_low);
        }
        if (err == ESP_OK) {
            s_hw_mode = LED_MODE_ONBOARD;
            s_hw_pins[0] = cfg->pin_onboard;
            ESP_LOGI(TAG, "Status LED configured: ONBOARD (GPIO %d, active_%s, bright=%u%%)",
                     (int)cfg->pin_onboard, cfg->active_low ? "low" : "high",
                     (unsigned)cfg->brightness_pct);
        } else {
            ESP_LOGE(TAG, "Failed to initialize onboard LEDC on GPIO %d: %s",
                     (int)cfg->pin_onboard, esp_err_to_name(err));
        }
    } else if (cfg->mode == LED_MODE_RGB_PWM) {
        err = hw_init_ledc_timer();
        if (err == ESP_OK) err = hw_init_ledc_channel(LED_LEDC_CH_R, cfg->pin_r, cfg->active_low);
        if (err == ESP_OK) err = hw_init_ledc_channel(LED_LEDC_CH_G, cfg->pin_g, cfg->active_low);
        if (err == ESP_OK) err = hw_init_ledc_channel(LED_LEDC_CH_B, cfg->pin_b, cfg->active_low);
        if (err == ESP_OK) {
            s_hw_mode = LED_MODE_RGB_PWM;
            s_hw_pins[0] = cfg->pin_r;
            s_hw_pins[1] = cfg->pin_g;
            s_hw_pins[2] = cfg->pin_b;
            ESP_LOGI(TAG, "Status LED configured: RGB_PWM (R=%d, G=%d, B=%d, %s, bright=%u%%)",
                     (int)cfg->pin_r, (int)cfg->pin_g, (int)cfg->pin_b,
                     cfg->active_low ? "common-anode" : "common-cathode",
                     (unsigned)cfg->brightness_pct);
        } else {
            ESP_LOGE(TAG, "Failed to initialize RGB LEDC channels: %s", esp_err_to_name(err));
            hw_teardown();
        }
    } else if (cfg->mode == LED_MODE_RGB_WS2812) {
        rmt_tx_channel_config_t tx_chan_cfg = {
            .gpio_num          = (gpio_num_t)cfg->pin_ws2812,
            .clk_src           = RMT_CLK_SRC_DEFAULT,
            .resolution_hz     = LED_WS2812_RMT_RES_HZ,
            .mem_block_symbols = 64,
            .trans_queue_depth = 2,
        };
        err = rmt_new_tx_channel(&tx_chan_cfg, &s_rmt_chan);
        if (err == ESP_OK) {
            // WS2812B timing @ 10 MHz (100 ns/tick): T0H=0.4us, T0L=0.9us, T1H=0.8us, T1L=0.5us
            rmt_bytes_encoder_config_t enc_cfg = {
                .bit0 = {
                    .level0    = 1,
                    .duration0 = 4,
                    .level1    = 0,
                    .duration1 = 9,
                },
                .bit1 = {
                    .level0    = 1,
                    .duration0 = 8,
                    .level1    = 0,
                    .duration1 = 5,
                },
                .flags.msb_first = 1,
            };
            err = rmt_new_bytes_encoder(&enc_cfg, &s_rmt_encoder);
        }
        if (err == ESP_OK) {
            err = rmt_enable(s_rmt_chan);
        }
        if (err == ESP_OK) {
            s_hw_mode = LED_MODE_RGB_WS2812;
            s_hw_pins[0] = cfg->pin_ws2812;
            s_last_rmt_refresh_ms = 0;
            ESP_LOGI(TAG, "Status LED configured: WS2812 (GPIO %d, order=%s, bright=%u%%)",
                     (int)cfg->pin_ws2812, led_color_order_to_str(s_hw_color_order),
                     (unsigned)cfg->brightness_pct);
        } else {
            ESP_LOGE(TAG, "Failed to initialize WS2812 RMT on GPIO %d: %s",
                     (int)cfg->pin_ws2812, esp_err_to_name(err));
            if (s_rmt_encoder) {
                rmt_del_encoder(s_rmt_encoder);
                s_rmt_encoder = NULL;
            }
            if (s_rmt_chan) {
                rmt_del_channel(s_rmt_chan);
                s_rmt_chan = NULL;
            }
        }
    }

    return err;
}

static void hw_write_rgb(led_rgb_t rgb, uint32_t now_ms) {
    if (s_hw_mode == LED_MODE_DISABLED) {
        return;
    }

    bool changed = !s_last_hw_valid ||
                   rgb.r != s_last_hw_rgb.r ||
                   rgb.g != s_last_hw_rgb.g ||
                   rgb.b != s_last_hw_rgb.b;

    if (s_hw_mode == LED_MODE_ONBOARD) {
        if (!changed) return;
        ledc_set_duty(LED_LEDC_SPEED_MODE, LED_LEDC_CH_R, led_pwm_duty_8bit(rgb.r));
        ledc_update_duty(LED_LEDC_SPEED_MODE, LED_LEDC_CH_R);
    } else if (s_hw_mode == LED_MODE_RGB_PWM) {
        if (!changed) return;
        ledc_set_duty(LED_LEDC_SPEED_MODE, LED_LEDC_CH_R, led_pwm_duty_8bit(rgb.r));
        ledc_set_duty(LED_LEDC_SPEED_MODE, LED_LEDC_CH_G, led_pwm_duty_8bit(rgb.g));
        ledc_set_duty(LED_LEDC_SPEED_MODE, LED_LEDC_CH_B, led_pwm_duty_8bit(rgb.b));
        ledc_update_duty(LED_LEDC_SPEED_MODE, LED_LEDC_CH_R);
        ledc_update_duty(LED_LEDC_SPEED_MODE, LED_LEDC_CH_G);
        ledc_update_duty(LED_LEDC_SPEED_MODE, LED_LEDC_CH_B);
    } else if (s_hw_mode == LED_MODE_RGB_WS2812) {
        // Transmit on change or periodic 1s refresh for EMI/hot-plug resilience
        bool refresh_due = (s_last_rmt_refresh_ms == 0) ||
                           ((uint32_t)(now_ms - s_last_rmt_refresh_ms) >= 1000U);
        if (!changed && !refresh_due) return;
        if (s_rmt_chan != NULL && s_rmt_encoder != NULL) {
            led_pack_ws2812_bytes(rgb, s_hw_color_order, s_ws2812_buf);
            rmt_transmit_config_t tx_cfg = {
                .loop_count = 0,
                .flags.eot_level = 0,
            };
            if (rmt_transmit(s_rmt_chan, s_rmt_encoder, s_ws2812_buf, sizeof(s_ws2812_buf), &tx_cfg) == ESP_OK) {
                rmt_tx_wait_all_done(s_rmt_chan, pdMS_TO_TICKS(20));
                s_last_rmt_refresh_ms = now_ms;
            }
        }
    }

    s_last_hw_rgb = rgb;
    s_last_hw_valid = true;
}

static void collect_system_inputs(led_system_inputs_t *in) {
    memset(in, 0, sizeof(*in));
    in->boot_complete = s_boot_complete;

    // 1. OTA state (lightweight enum read — never allocates large ota_status_t on stack)
    ota_state_t ota_st = ota_manager_get_state();
    in->ota_error     = (ota_st == OTA_STATE_ERROR);
    in->ota_rebooting = (ota_st == OTA_STATE_REBOOTING);
    in->ota_active    = (ota_st == OTA_STATE_DOWNLOADING ||
                         ota_st == OTA_STATE_UPLOADING ||
                         ota_st == OTA_STATE_VERIFYING);

    // 2. Auth / physical BOOT button / pairing window
    in->boot_btn_held = auth_manager_is_boot_button_held();
    bool pair_open = false;
    if (auth_manager_get_status(&pair_open, NULL, NULL, NULL, NULL) == ESP_OK) {
        in->pairing_window_open = pair_open;
    }
    in->ota_unlocked = auth_manager_is_ota_unlocked();

    // 3. BLE scanning / connecting / connected peers
    in->ble_scanning        = ble_manager_is_scanning();
    in->ble_connecting      = ble_manager_is_connecting();
    in->ble_connected_count = ble_manager_get_connected_count();

    // 4. Equipment state (G30 errors, brewer prompts, active heating)
    static equipment_slot_t s_tmp_slot;
    for (uint8_t i = 0; i < BLE_MAX_SIMULTANEOUS_CONNECTIONS; i++) {
        if (equipment_manager_get_slot(i, &s_tmp_slot) == ESP_OK && s_tmp_slot.connected) {
            if (s_tmp_slot.equipment_type == EQUIPMENT_TYPE_BOILER) {
                if (s_tmp_slot.state.boiler.error_code != 0) {
                    in->equipment_error = true;
                }
                if (s_tmp_slot.state.boiler.interaction.required) {
                    in->equipment_interaction_req = true;
                }
                if (s_tmp_slot.state.boiler.heat_active || s_tmp_slot.state.boiler.auto_mode) {
                    in->equipment_heating = true;
                }
            }
        }
    }

    // 5. Wi-Fi & MQTT status (only query once boot is complete or initialized)
    if (s_boot_complete) {
        wifi_mgr_status_t wstat;
        if (wifi_manager_get_status(&wstat) == ESP_OK) {
            in->wifi_sta_connected = wstat.sta_connected;
            in->wifi_ap_active     = wstat.ap_active;
            in->wifi_configured    = (wstat.sta_ssid[0] != '\0');
        }

        if (config_store_is_wifi_configured()) {
            in->wifi_configured = true;
        }
        in->mqtt_configured = config_store_is_mqtt_configured();
        in->mqtt_connected  = mqtt_manager_is_connected();
    }
}

static void led_status_task(void *pvParameters) {
    (void)pvParameters;
    uint32_t last_poll_ms = 0;
    led_system_inputs_t inputs;
    memset(&inputs, 0, sizeof(inputs));
    led_state_t resolved = LED_STATE_BOOTING;

    // Initial hardware setup from s_active_cfg
    led_config_t local_cfg;
    if (xSemaphoreTake(s_led_mutex, pdMS_TO_TICKS(200)) == pdTRUE) {
        local_cfg = s_active_cfg;
        xSemaphoreGive(s_led_mutex);
    } else {
        config_store_led_defaults(&local_cfg);
    }
    hw_setup(&local_cfg);

    while (1) {
        uint32_t notified = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(LED_TASK_TICK_MS));
        uint32_t now_ms = led_now_ms();

        // Check for pending live reconfiguration and snapshot overlay state
        bool need_reconfig = false;
        led_overlay_t active_overlay = LED_OVERLAY_NONE;
        uint32_t overlay_elapsed_ms = 0;
        led_rgb_t preview_rgb = {0, 0, 0};

        if (xSemaphoreTake(s_led_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
            if (s_reconfig_pending) {
                local_cfg = s_pending_cfg;
                s_active_cfg = s_pending_cfg;
                s_reconfig_pending = false;
                need_reconfig = true;
            }
            if (s_overlay != LED_OVERLAY_NONE) {
                uint32_t elapsed = (uint32_t)(now_ms - s_overlay_start_ms);
                if (elapsed >= s_overlay_duration_ms) {
                    s_overlay = LED_OVERLAY_NONE;
                } else {
                    active_overlay = s_overlay;
                    overlay_elapsed_ms = elapsed;
                    preview_rgb = s_preview_rgb;
                }
            }
            xSemaphoreGive(s_led_mutex);
        }

        if (need_reconfig) {
            hw_setup(&local_cfg);
        }

        // Poll subsystem inputs every 150 ms or immediately upon notification
        if (notified > 0 || last_poll_ms == 0 || (uint32_t)(now_ms - last_poll_ms) >= 150U) {
            collect_system_inputs(&inputs);
            resolved = led_resolve_state(&inputs);
            last_poll_ms = now_ms;
        }

        led_rgb_t hw_rgb = {0, 0, 0};
        led_rgb_t logical_rgb = {0, 0, 0};
        led_compute_frame(resolved,
                          active_overlay,
                          preview_rgb,
                          inputs.ota_rebooting,
                          inputs.equipment_heating,
                          (led_mode_t)local_cfg.mode,
                          local_cfg.brightness_pct,
                          now_ms,
                          overlay_elapsed_ms,
                          &hw_rgb,
                          &logical_rgb);

        hw_write_rgb(hw_rgb, now_ms);

        if (xSemaphoreTake(s_led_mutex, pdMS_TO_TICKS(20)) == pdTRUE) {
            s_current_state = resolved;
            s_current_logical_rgb = logical_rgb;
            xSemaphoreGive(s_led_mutex);
        }
    }
}

esp_err_t led_manager_init(void) {
    if (s_initialized) {
        return ESP_OK;
    }

    s_led_mutex = xSemaphoreCreateMutex();
    if (s_led_mutex == NULL) {
        ESP_LOGE(TAG, "Failed to create LED mutex");
        return ESP_ERR_NO_MEM;
    }

    config_store_led_defaults(&s_active_cfg);
    led_config_t stored;
    if (config_store_get_led(&stored) == ESP_OK &&
        led_validate_config(&stored, NULL, 0) == ESP_OK) {
        s_active_cfg = stored;
    }
    s_pending_cfg = s_active_cfg;
    s_reconfig_pending = false;
    s_current_state = LED_STATE_BOOTING;

    BaseType_t ok = xTaskCreatePinnedToCore(
        led_status_task,
        "led_status",
        LED_TASK_STACK_SIZE,
        NULL,
        LED_TASK_PRIORITY,
        &s_led_task,
        APP_PROCESSING_TASK_CORE
    );
    if (ok != pdPASS) {
        ESP_LOGE(TAG, "Failed to create led_status task");
        return ESP_ERR_NO_MEM;
    }

    s_initialized = true;
    ESP_LOGI(TAG, "LED Manager initialized on Core %d (mode=%s, bright=%u%%)",
             APP_PROCESSING_TASK_CORE,
             led_mode_to_str((led_mode_t)s_active_cfg.mode),
             (unsigned)s_active_cfg.brightness_pct);
    return ESP_OK;
}

void led_manager_set_boot_complete(bool complete) {
    s_boot_complete = complete;
    led_manager_notify_state_change();
}

esp_err_t led_manager_apply_config(const led_config_t *new_cfg) {
    if (new_cfg == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    char err_buf[96] = {0};
    esp_err_t v = led_validate_config(new_cfg, err_buf, sizeof(err_buf));
    if (v != ESP_OK) {
        ESP_LOGW(TAG, "Rejected LED config: %s", err_buf);
        return v;
    }
    if (!s_initialized || s_led_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    if (xSemaphoreTake(s_led_mutex, pdMS_TO_TICKS(500)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }
    s_pending_cfg = *new_cfg;
    s_reconfig_pending = true;
    xSemaphoreGive(s_led_mutex);

    led_manager_notify_state_change();
    return ESP_OK;
}

void led_manager_notify_state_change(void) {
    if (s_led_task != NULL) {
        xTaskNotifyGive(s_led_task);
    }
}

esp_err_t led_manager_trigger_overlay(led_overlay_t overlay) {
    if (!s_initialized || s_led_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    uint32_t dur = 0;
    switch (overlay) {
        case LED_OVERLAY_IDENTIFY:     dur = LED_OVERLAY_IDENTIFY_MS; break;
        case LED_OVERLAY_PAIR_SUCCESS: dur = LED_OVERLAY_PAIR_OK_MS; break;
        case LED_OVERLAY_ERROR_FLASH:  dur = LED_OVERLAY_ERR_FLASH_MS; break;
        case LED_OVERLAY_NONE:         dur = 0; break;
        default:                       return ESP_ERR_INVALID_ARG;
    }

    if (xSemaphoreTake(s_led_mutex, pdMS_TO_TICKS(200)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }
    s_overlay = overlay;
    s_overlay_start_ms = led_now_ms();
    s_overlay_duration_ms = dur;
    xSemaphoreGive(s_led_mutex);

    led_manager_notify_state_change();
    return ESP_OK;
}

esp_err_t led_manager_start_preview(led_rgb_t rgb, uint32_t duration_ms) {
    if (!s_initialized || s_led_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (duration_ms < 500U) duration_ms = 500U;
    if (duration_ms > 10000U) duration_ms = 10000U;

    if (xSemaphoreTake(s_led_mutex, pdMS_TO_TICKS(200)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }
    s_overlay = LED_OVERLAY_PREVIEW;
    s_preview_rgb = rgb;
    s_overlay_start_ms = led_now_ms();
    s_overlay_duration_ms = duration_ms;
    xSemaphoreGive(s_led_mutex);

    led_manager_notify_state_change();
    return ESP_OK;
}

esp_err_t led_manager_get_status(led_status_snapshot_t *out_status) {
    if (out_status == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    memset(out_status, 0, sizeof(*out_status));
    if (!s_initialized || s_led_mutex == NULL) {
        config_store_led_defaults(&out_status->config);
        out_status->state = LED_STATE_BOOTING;
        out_status->initialized = false;
        return ESP_OK;
    }

    if (xSemaphoreTake(s_led_mutex, pdMS_TO_TICKS(200)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }
    out_status->config         = s_reconfig_pending ? s_pending_cfg : s_active_cfg;
    out_status->state          = s_current_state;
    out_status->active_overlay = s_overlay;
    out_status->logical_rgb    = s_current_logical_rgb;
    out_status->initialized    = s_initialized;
    xSemaphoreGive(s_led_mutex);
    return ESP_OK;
}

#endif // ESP_PLATFORM

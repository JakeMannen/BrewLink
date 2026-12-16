#ifndef BREWLINK_CONFIG_H
#define BREWLINK_CONFIG_H

#include <stdint.h>
#include <stdbool.h>
#include "g30_schema.h"

#ifdef __cplusplus
extern "C" {
#endif

// =============================================================================
// Firmware Version & OTA Release Metadata
// =============================================================================
#define BREWLINK_FIRMWARE_VERSION           "0.2.0"
#define BREWLINK_GITHUB_REPO                "JakeMannen/BrewLink"
#define BREWLINK_GITHUB_RELEASES_API_URL    "https://api.github.com/repos/" BREWLINK_GITHUB_REPO "/releases/latest"

// =============================================================================
// ESP-IDF Framework Version Constraint (v6.1)
// =============================================================================
#define BREWLINK_REQUIRED_IDF_MAJOR         6
#define BREWLINK_REQUIRED_IDF_MINOR         1

#if defined(ESP_PLATFORM)
#include "esp_idf_version.h"
#if ESP_IDF_VERSION < ESP_IDF_VERSION_VAL(BREWLINK_REQUIRED_IDF_MAJOR, BREWLINK_REQUIRED_IDF_MINOR, 0)
#warning "BrewLink requires ESP-IDF v6.1 or newer. Running on an older ESP-IDF version may cause compatibility issues."
#endif
#endif

// =============================================================================
// BLE Central Multi-Device Configuration
// =============================================================================
#define BLE_MAX_SIMULTANEOUS_CONNECTIONS    3
#define BLE_SCAN_INTERVAL_MS                100
#define BLE_SCAN_WINDOW_MS                  50
#define BLE_SCAN_DURATION_SEC               0    // Continuous active scanning

// Maximum telemetry payload size per notification packet
#define BLE_MAX_PAYLOAD_SIZE                128

// Structure tracking each connected BLE peripheral peer
typedef struct {
    uint16_t         conn_handle;
    uint8_t          addr[6];
    uint8_t          addr_type;
    int8_t           rssi;
    bool             connected;
    bool             services_discovered;
    uint16_t         notify_val_handle;
    uint16_t         write_val_handle;
    equipment_type_t equipment_type;
    char             device_name[32];
    char             model[32];
} ble_peer_device_t;

// Structure for advertising BLE peripherals discovered during scanning
typedef struct {
    uint8_t          addr[6];
    uint8_t          addr_type;
    int8_t           rssi;
    char             name[32];
    bool             is_grainfather;
    bool             is_compatible;      // Verified compatible equipment defined in sourcecode
    char             model[32];          // Model name from sourcecode definition
    equipment_type_t equipment_type;
    bool             is_connected;
} ble_scan_entry_t;

// Structure for telemetry data queued from BLE to WiFi/MQTT relay
typedef struct {
    uint8_t  device_index;
    uint8_t  mac[6];
    int8_t   rssi;
    uint16_t handle;
    size_t   len;
    uint8_t  data[BLE_MAX_PAYLOAD_SIZE];
    uint32_t timestamp_ms;
} ble_telemetry_packet_t;

// =============================================================================
// FreeRTOS Queues & Core Pinning
// =============================================================================
#define TELEMETRY_QUEUE_LENGTH              32
#define BLE_CMD_QUEUE_LENGTH                32
#define NETWORKING_TASK_CORE                0    // Core 0: BLE, WiFi, MQTT, LwIP
#define APP_PROCESSING_TASK_CORE            1    // Core 1: Parsing, state machine, dispatch
#define RELAY_TASK_STACK_SIZE               4096
#define RELAY_TASK_PRIORITY                 5

#define CMD_DISPATCH_TASK_STACK_SIZE        4096
#define CMD_DISPATCH_TASK_PRIORITY          5

// =============================================================================
// Status LED Defaults & Task Allocation (Core 1)
// =============================================================================
// Modes: 0 = Disabled, 1 = Onboard Single-Color (LEDC), 2 = External RGB (3-ch LEDC),
//        3 = External Addressable WS2812/NeoPixel (RMT)
#define LED_DEFAULT_MODE                    1     // Onboard LED enabled out of the box
#define LED_DEFAULT_ONBOARD_GPIO            13    // Adafruit HUZZAH32 Feather onboard LED
#define LED_DEFAULT_RGB_R_GPIO              25    // Safe ESP32 GPIO for discrete RGB Red
#define LED_DEFAULT_RGB_G_GPIO              26    // Safe ESP32 GPIO for discrete RGB Green
#define LED_DEFAULT_RGB_B_GPIO              27    // Safe ESP32 GPIO for discrete RGB Blue
#define LED_DEFAULT_WS2812_GPIO             14    // Safe ESP32 GPIO for WS2812/NeoPixel Data
#define LED_DEFAULT_ACTIVE_LOW              false // false = Active-High / Common Cathode
#define LED_DEFAULT_COLOR_ORDER             0     // 0 = GRB (WS2812B standard), 1 = RGB
#define LED_DEFAULT_BRIGHTNESS_PCT          60    // 0..100%

#define LED_TASK_STACK_SIZE                 4096
#define LED_TASK_PRIORITY                   3
#define LED_TASK_TICK_MS                    30    // ~33 Hz smooth animation tick

// =============================================================================
// Physical Pairing / Setup Button Defaults (Core 1)
// =============================================================================
#define BUTTON_GPIO_DISABLED                (-1)
#define BUTTON_DEFAULT_GPIO                 0     // Onboard BOOT button (DevKitC); use GPIO 32/33 for external button
#define BUTTON_DEFAULT_ACTIVE_LOW           true  // true = momentary switch to GND
#define BUTTON_DEFAULT_INTERNAL_PULL        true  // Enable internal pull-up/down where supported (GPIO 0..33)

// =============================================================================
// Wi-Fi Setup SoftAP & Web Server Configuration
// =============================================================================
#define WIFI_AP_SSID_PREFIX                 "BrewLink-Setup"
#define WIFI_AP_CHANNEL                     1
#define WIFI_AP_MAX_CONN                    4
#define WIFI_STA_MAX_RETRIES                5
#define WEB_SERVER_PORT                     80
#define WEB_SERVER_STACK_SIZE               8192

// =============================================================================
// MQTT Topics, Hierarchy & QoS
// =============================================================================
#define GATEWAY_ID_MAX_LEN                  16

#define MQTT_TOPIC_GATEWAY_PREFIX           "brewlink/"
#define MQTT_TOPIC_STATUS_SUFFIX            "/status"
#define MQTT_TOPIC_EQUIPMENT_SUBDIR         "/equipment/"
#define MQTT_TOPIC_ANNOUNCE_SUFFIX          "/announce"
#define MQTT_TOPIC_TELEMETRY_SUFFIX         "/telemetry"
#define MQTT_TOPIC_SNAPSHOT_SUFFIX          "/snapshot"
#define MQTT_TOPIC_CMD_SUFFIX               "/cmd"
#define MQTT_TOPIC_CMD_ACK_SUFFIX           "/cmd_ack"

// Legacy/Compatibility topic definitions
#define MQTT_TOPIC_STATUS                   "brewlink/gateway/status"
#define MQTT_TOPIC_GATEWAY_CMD              "brewlink/gateway/cmd"
#define MQTT_TOPIC_DEVICE_PREFIX            "brewlink/device/"
#define MQTT_TOPIC_CMD_WILDCARD             "brewlink/device/+/cmd"

#define MQTT_QOS_TELEMETRY                  0
#define MQTT_QOS_STATUS                     1
#define MQTT_QOS_COMMAND                    1
#define MQTT_QOS_SNAPSHOT                   1
#define MQTT_QOS_ANNOUNCE                   1

// =============================================================================
// Telemetry Streaming Cadence & Hysteresis Filtering
// =============================================================================
#define TELEMETRY_CADENCE_THROTTLE_MS       1000   // 1 Hz rate limit for continuous metrics
#define TELEMETRY_TEMP_DELTA_MIN_C          0.2f   // Minimum temperature change to trigger immediate update

#ifdef __cplusplus
}
#endif

#endif // BREWLINK_CONFIG_H

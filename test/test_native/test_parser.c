#include <unity.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include "config.h"
#include "g30_schema.h"
#include "grainfather_g30.h"
#include "ble_compatibility.h"
#include "auth_manager.h"
#include "equipment_manager.h"

// Include source directly for host testing harness
#include "../../src/grainfather_g30.c"
#include "../../src/ble_compatibility.c"
#include "../../src/auth_manager.c"
#include "../../src/equipment_manager.c"
#include "wifi_manager.h"
#include "../../src/wifi_manager.c"
#include "ota_manager.h"
#include "../../src/ota_manager.c"
#include "led_manager.h"
#include "../../src/led_manager.c"

void setUp(void) {
    // Set up before each test
}

void tearDown(void) {
    // Clean up after each test
}

// =============================================================================
// Existing Baseline Tests
// =============================================================================
void test_telemetry_packet_structure(void) {
    ble_telemetry_packet_t packet;
    memset(&packet, 0, sizeof(packet));

    packet.device_index = 1;
    packet.rssi = -65;
    packet.len = 4;
    packet.data[0] = 0xAA;
    packet.data[1] = 0xBB;
    packet.data[2] = 0xCC;
    packet.data[3] = 0xDD;

    TEST_ASSERT_EQUAL_UINT8(1, packet.device_index);
    TEST_ASSERT_EQUAL_INT8(-65, packet.rssi);
    TEST_ASSERT_EQUAL_UINT32(4, packet.len);
    TEST_ASSERT_EQUAL_HEX8(0xAA, packet.data[0]);
}

void test_max_simultaneous_connections_limit(void) {
    TEST_ASSERT_GREATER_OR_EQUAL_INT(3, BLE_MAX_SIMULTANEOUS_CONNECTIONS);
}

void test_esp_idf_version_constraint(void) {
    TEST_ASSERT_EQUAL_INT(6, BREWLINK_REQUIRED_IDF_MAJOR);
    TEST_ASSERT_EQUAL_INT(1, BREWLINK_REQUIRED_IDF_MINOR);
}

void test_ble_peer_and_scan_structures(void) {
    ble_peer_device_t peer;
    memset(&peer, 0, sizeof(peer));
    peer.conn_handle = 1;
    peer.addr_type = 0;
    peer.rssi = -70;
    peer.connected = true;
    peer.equipment_type = EQUIPMENT_TYPE_BOILER;
    strncpy(peer.device_name, "Grainfather G30", sizeof(peer.device_name) - 1);

    TEST_ASSERT_EQUAL_UINT16(1, peer.conn_handle);
    TEST_ASSERT_EQUAL_INT8(-70, peer.rssi);
    TEST_ASSERT_TRUE(peer.connected);
    TEST_ASSERT_EQUAL_STRING("Grainfather G30", peer.device_name);

    ble_scan_entry_t scan;
    memset(&scan, 0, sizeof(scan));
    scan.is_grainfather = true;
    scan.is_compatible = true;
    scan.equipment_type = EQUIPMENT_TYPE_BOILER;
    strncpy(scan.name, "Grainfather", sizeof(scan.name) - 1);
    strncpy(scan.model, "Grainfather G30", sizeof(scan.model) - 1);
    TEST_ASSERT_TRUE(scan.is_grainfather);
    TEST_ASSERT_TRUE(scan.is_compatible);
    TEST_ASSERT_EQUAL_STRING("Grainfather", scan.name);
    TEST_ASSERT_EQUAL_STRING("Grainfather G30", scan.model);
}

void test_wifi_ap_configuration_defines(void) {
    TEST_ASSERT_EQUAL_STRING("BrewLink-Setup", WIFI_AP_SSID_PREFIX);
    TEST_ASSERT_EQUAL_INT(1, WIFI_AP_CHANNEL);
    TEST_ASSERT_GREATER_OR_EQUAL_INT(1, WIFI_AP_MAX_CONN);
    TEST_ASSERT_EQUAL_INT(80, WEB_SERVER_PORT);
}

void test_wifi_scan_deduplicate_keeps_strongest_rssi(void) {
    wifi_mgr_ap_record_t in_aps[5] = {
        {"MyMeshHome", -75, 3},
        {"NeighborWiFi", -80, 2},
        {"MyMeshHome", -42, 4},
        {"MyMeshHome", -60, 3},
        {"NeighborWiFi", -65, 2}
    };
    wifi_mgr_ap_record_t out_aps[10];
    memset(out_aps, 0, sizeof(out_aps));

    uint16_t count = wifi_manager_deduplicate_ap_records(in_aps, 5, out_aps, 10);
    TEST_ASSERT_EQUAL_UINT16(2, count);

    // Sorted descending by RSSI: -42 dBm ("MyMeshHome") before -65 dBm ("NeighborWiFi")
    TEST_ASSERT_EQUAL_STRING("MyMeshHome", out_aps[0].ssid);
    TEST_ASSERT_EQUAL_INT8(-42, out_aps[0].rssi);
    TEST_ASSERT_EQUAL_UINT8(4, out_aps[0].authmode);

    TEST_ASSERT_EQUAL_STRING("NeighborWiFi", out_aps[1].ssid);
    TEST_ASSERT_EQUAL_INT8(-65, out_aps[1].rssi);
    TEST_ASSERT_EQUAL_UINT8(2, out_aps[1].authmode);
}

void test_wifi_scan_deduplicate_filters_empty_hidden_ssids(void) {
    wifi_mgr_ap_record_t in_aps[4] = {
        {"", -30, 3},
        {"ValidNetwork", -70, 3},
        {"", -50, 3},
        {"\0", -40, 0}
    };
    wifi_mgr_ap_record_t out_aps[5];
    memset(out_aps, 0, sizeof(out_aps));

    uint16_t count = wifi_manager_deduplicate_ap_records(in_aps, 4, out_aps, 5);
    TEST_ASSERT_EQUAL_UINT16(1, count);
    TEST_ASSERT_EQUAL_STRING("ValidNetwork", out_aps[0].ssid);
    TEST_ASSERT_EQUAL_INT8(-70, out_aps[0].rssi);
}

void test_wifi_scan_deduplicate_sorts_descending_by_rssi(void) {
    wifi_mgr_ap_record_t in_aps[4] = {
        {"Weakest", -90, 1},
        {"Strongest", -35, 3},
        {"Medium", -65, 2},
        {"SecondStrongest", -45, 3}
    };
    wifi_mgr_ap_record_t out_aps[10];
    memset(out_aps, 0, sizeof(out_aps));

    uint16_t count = wifi_manager_deduplicate_ap_records(in_aps, 4, out_aps, 10);
    TEST_ASSERT_EQUAL_UINT16(4, count);

    TEST_ASSERT_EQUAL_STRING("Strongest", out_aps[0].ssid);
    TEST_ASSERT_EQUAL_INT8(-35, out_aps[0].rssi);

    TEST_ASSERT_EQUAL_STRING("SecondStrongest", out_aps[1].ssid);
    TEST_ASSERT_EQUAL_INT8(-45, out_aps[1].rssi);

    TEST_ASSERT_EQUAL_STRING("Medium", out_aps[2].ssid);
    TEST_ASSERT_EQUAL_INT8(-65, out_aps[2].rssi);

    TEST_ASSERT_EQUAL_STRING("Weakest", out_aps[3].ssid);
    TEST_ASSERT_EQUAL_INT8(-90, out_aps[3].rssi);
}

void test_wifi_scan_deduplicate_handles_null_and_zero_inputs(void) {
    wifi_mgr_ap_record_t aps[2] = {{"Net", -50, 1}, {"Net2", -60, 1}};
    wifi_mgr_ap_record_t out[2];

    TEST_ASSERT_EQUAL_UINT16(0, wifi_manager_deduplicate_ap_records(NULL, 2, out, 2));
    TEST_ASSERT_EQUAL_UINT16(0, wifi_manager_deduplicate_ap_records(aps, 2, NULL, 2));
    TEST_ASSERT_EQUAL_UINT16(0, wifi_manager_deduplicate_ap_records(aps, 0, out, 2));
    TEST_ASSERT_EQUAL_UINT16(0, wifi_manager_deduplicate_ap_records(aps, 2, out, 0));
}

void test_wifi_scan_deduplicate_respects_max_output_limit(void) {
    wifi_mgr_ap_record_t in_aps[5] = {
        {"Net1", -85, 1},
        {"Net2", -40, 2},
        {"Net3", -90, 1},
        {"Net4", -50, 3},
        {"Net5", -30, 2}
    };
    wifi_mgr_ap_record_t out_aps[3];
    memset(out_aps, 0, sizeof(out_aps));

    uint16_t count = wifi_manager_deduplicate_ap_records(in_aps, 5, out_aps, 3);
    TEST_ASSERT_EQUAL_UINT16(3, count);

    // The top 3 strongest unique networks must be retained and sorted
    TEST_ASSERT_EQUAL_STRING("Net5", out_aps[0].ssid);
    TEST_ASSERT_EQUAL_INT8(-30, out_aps[0].rssi);

    TEST_ASSERT_EQUAL_STRING("Net2", out_aps[1].ssid);
    TEST_ASSERT_EQUAL_INT8(-40, out_aps[1].rssi);

    TEST_ASSERT_EQUAL_STRING("Net4", out_aps[2].ssid);
    TEST_ASSERT_EQUAL_INT8(-50, out_aps[2].rssi);
}

// =============================================================================
// Grainfather G30 Notification Parsing Tests (BLE -> Gateway / WiFi)
// =============================================================================
void test_g30_parse_temperature_notification(void) {
    g30_state_t state;
    memset(&state, 0, sizeof(state));

    const uint8_t notif_data[] = "X65.0,64.8";
    g30_notification_type_t type = G30_NOTIF_UNKNOWN;

    esp_err_t err = g30_parse_notification(notif_data, strlen((char*)notif_data), &state, &type);
    TEST_ASSERT_EQUAL_INT(ESP_OK, err);
    TEST_ASSERT_EQUAL_INT(G30_NOTIF_TEMPERATURE, type);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 65.0f, state.target_temp_c);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 64.8f, state.current_temp_c);
}

void test_g30_parse_system_state_notification(void) {
    g30_state_t state;
    memset(&state, 0, sizeof(state));

    // Y{Heat},{Pump},{Auto},{Ramp},{InterMode},{InterCode},{Stage},{Delayed}
    const uint8_t notif_data[] = "Y1,1,1,0,1,3,3,0";
    g30_notification_type_t type = G30_NOTIF_UNKNOWN;

    esp_err_t err = g30_parse_notification(notif_data, strlen((char*)notif_data), &state, &type);
    TEST_ASSERT_EQUAL_INT(ESP_OK, err);
    TEST_ASSERT_EQUAL_INT(G30_NOTIF_SYSTEM_STATE, type);
    TEST_ASSERT_TRUE(state.heat_active);
    TEST_ASSERT_TRUE(state.pump_active);
    TEST_ASSERT_TRUE(state.auto_mode);
    TEST_ASSERT_FALSE(state.ramp_active);
    TEST_ASSERT_TRUE(state.interaction.required);
    TEST_ASSERT_EQUAL_UINT8(3, state.interaction.code);
    TEST_ASSERT_EQUAL_STRING("Mash step finished: Sparge alert", state.interaction.message);
    TEST_ASSERT_EQUAL_UINT8(3, state.stage.step_index);
}

void test_g30_parse_timer_notification(void) {
    g30_state_t state;
    memset(&state, 0, sizeof(state));

    // T{Active},{LeftMin},{TotalMin},{LeftSec}
    const uint8_t notif_data[] = "T1,45,60,2700";
    g30_notification_type_t type = G30_NOTIF_UNKNOWN;

    esp_err_t err = g30_parse_notification(notif_data, strlen((char*)notif_data), &state, &type);
    TEST_ASSERT_EQUAL_INT(ESP_OK, err);
    TEST_ASSERT_EQUAL_INT(G30_NOTIF_TIMER, type);
    TEST_ASSERT_TRUE(state.timer.active);
    TEST_ASSERT_EQUAL_UINT32(2700, state.timer.remaining_seconds);
    TEST_ASSERT_EQUAL_UINT32(3600, state.timer.total_seconds);
}

void test_g30_parse_power_notification(void) {
    g30_state_t state;
    memset(&state, 0, sizeof(state));

    // W{PwrPct},{Paused},{StepMash},{Interrupted},{ManualPwr},{SpargeAlert}
    const uint8_t notif_data[] = "W85,1,1,0,0,0";
    g30_notification_type_t type = G30_NOTIF_UNKNOWN;

    esp_err_t err = g30_parse_notification(notif_data, strlen((char*)notif_data), &state, &type);
    TEST_ASSERT_EQUAL_INT(ESP_OK, err);
    TEST_ASSERT_EQUAL_INT(G30_NOTIF_POWER_FLAGS, type);
    TEST_ASSERT_EQUAL_UINT8(85, state.heat_power_pct);
    TEST_ASSERT_TRUE(state.timer.paused);
}

void test_g30_parse_interaction_notification(void) {
    g30_state_t state;
    memset(&state, 0, sizeof(state));

    // I1 is ALWAYS "Add mash water & Press SET to start heating", even when current temp (25C) is within 1C of target (26C)
    state.target_temp_c = 26.0f;
    state.current_temp_c = 25.0f;
    const uint8_t notif_water[] = "I1";
    g30_notification_type_t type = G30_NOTIF_UNKNOWN;

    esp_err_t err = g30_parse_notification(notif_water, strlen((char*)notif_water), &state, &type);
    TEST_ASSERT_EQUAL_INT(ESP_OK, err);
    TEST_ASSERT_EQUAL_INT(G30_NOTIF_INTERACTION, type);
    TEST_ASSERT_TRUE(state.interaction.required);
    TEST_ASSERT_EQUAL_UINT8(1, state.interaction.code);
    TEST_ASSERT_EQUAL_STRING("Add mash water & Press SET to start heating", state.interaction.message);
    TEST_ASSERT_EQUAL_STRING("Add Strike Water", state.stage.step_name);

    // I2 is "Strike temperature reached: Add grain" with "Add Grain" badge
    state.current_temp_c = 26.0f;
    const uint8_t notif_grain[] = "I2";
    err = g30_parse_notification(notif_grain, strlen((char*)notif_grain), &state, &type);
    TEST_ASSERT_EQUAL_INT(ESP_OK, err);
    TEST_ASSERT_EQUAL_UINT8(2, state.interaction.code);
    TEST_ASSERT_EQUAL_STRING("Strike temperature reached: Add grain", state.interaction.message);
    TEST_ASSERT_EQUAL_STRING("Add Grain", state.stage.step_name);

    // I3 is "Mash step finished: Sparge alert" with "Sparge" badge
    const uint8_t notif_sparge[] = "I3";
    err = g30_parse_notification(notif_sparge, strlen((char*)notif_sparge), &state, &type);
    TEST_ASSERT_EQUAL_INT(ESP_OK, err);
    TEST_ASSERT_EQUAL_UINT8(3, state.interaction.code);
    TEST_ASSERT_EQUAL_STRING("Mash step finished: Sparge alert", state.interaction.message);
    TEST_ASSERT_EQUAL_STRING("Sparge", state.stage.step_name);
}

void test_g30_parse_boil_temp_notification(void) {
    g30_state_t state;
    memset(&state, 0, sizeof(state));

    const uint8_t notif_data[] = "C99.5";
    g30_notification_type_t type = G30_NOTIF_UNKNOWN;

    esp_err_t err = g30_parse_notification(notif_data, strlen((char*)notif_data), &state, &type);
    TEST_ASSERT_EQUAL_INT(ESP_OK, err);
    TEST_ASSERT_EQUAL_INT(G30_NOTIF_BOIL_TEMP, type);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 99.5f, state.boil_temp_c);
}

// =============================================================================
// Grainfather G30 Command Encoding Tests (WiFi / Gateway -> BLE)
// =============================================================================
void test_g30_format_padded_cmd_exact_19_bytes(void) {
    char buf[G30_COMMAND_LEN + 1];
    esp_err_t err = g30_format_padded_cmd("P", buf);

    TEST_ASSERT_EQUAL_INT(ESP_OK, err);
    TEST_ASSERT_EQUAL_UINT32(19, strlen(buf));
    TEST_ASSERT_EQUAL_CHAR('P', buf[0]);
    for (int i = 1; i < 19; i++) {
        TEST_ASSERT_EQUAL_CHAR(' ', buf[i]);
    }
}

void test_g30_encode_pump_command(void) {
    char buf[G30_COMMAND_LEN + 1];
    g30_command_t cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.action = G30_CMD_ACTION_SET_PUMP;

    // Pump ON -> "L1" + 17 spaces
    cmd.params.pump_state = true;
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_command(&cmd, buf));
    TEST_ASSERT_EQUAL_UINT32(19, strlen(buf));
    TEST_ASSERT_EQUAL_STRING("L1                 ", buf);

    // Pump OFF -> "L0" + 17 spaces
    cmd.params.pump_state = false;
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_command(&cmd, buf));
    TEST_ASSERT_EQUAL_UINT32(19, strlen(buf));
    TEST_ASSERT_EQUAL_STRING("L0                 ", buf);
}

void test_g30_encode_heat_command(void) {
    char buf[G30_COMMAND_LEN + 1];
    g30_command_t cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.action = G30_CMD_ACTION_SET_HEAT;

    // Heat ON -> "K1" + 17 spaces
    cmd.params.heat.heat_state = true;
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_command(&cmd, buf));
    TEST_ASSERT_EQUAL_UINT32(19, strlen(buf));
    TEST_ASSERT_EQUAL_STRING("K1                 ", buf);

    // Heat OFF -> "K0" + 17 spaces
    cmd.params.heat.heat_state = false;
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_command(&cmd, buf));
    TEST_ASSERT_EQUAL_UINT32(19, strlen(buf));
    TEST_ASSERT_EQUAL_STRING("K0                 ", buf);
}

void test_g30_encode_target_temperature(void) {
    char buf[G30_COMMAND_LEN + 1];
    g30_command_t cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.action = G30_CMD_ACTION_SET_TARGET_TEMP;

    // Integer temp 65 -> "$65," + 15 spaces
    cmd.params.target_temp_c = 65.0f;
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_command(&cmd, buf));
    TEST_ASSERT_EQUAL_UINT32(19, strlen(buf));
    TEST_ASSERT_EQUAL_STRING("$65,               ", buf);

    // Decimal temp 67.5 -> "$67.5," + 13 spaces
    cmd.params.target_temp_c = 67.5f;
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_command(&cmd, buf));
    TEST_ASSERT_EQUAL_UINT32(19, strlen(buf));
    TEST_ASSERT_EQUAL_STRING("$67.5,             ", buf);
}

void test_g30_encode_timer_commands(void) {
    char buf[G30_COMMAND_LEN + 1];
    g30_command_t cmd;
    memset(&cmd, 0, sizeof(cmd));

    // Set timer 60 min -> "S60" + 16 spaces
    cmd.action = G30_CMD_ACTION_SET_TIMER;
    cmd.params.timer_duration_min = 60;
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_command(&cmd, buf));
    TEST_ASSERT_EQUAL_UINT32(19, strlen(buf));
    TEST_ASSERT_EQUAL_STRING("S60                ", buf);

    // Pause / Resume -> "G" + 18 spaces
    cmd.action = G30_CMD_ACTION_PAUSE_TIMER;
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_command(&cmd, buf));
    TEST_ASSERT_EQUAL_STRING("G                  ", buf);

    // Cancel timer -> "C" + 18 spaces
    cmd.action = G30_CMD_ACTION_CANCEL_TIMER;
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_command(&cmd, buf));
    TEST_ASSERT_EQUAL_STRING("C                  ", buf);
}

void test_g30_encode_extended_commands(void) {
    char buf[G30_COMMAND_LEN + 1];
    g30_command_t cmd;
    memset(&cmd, 0, sizeof(cmd));

    cmd.action = G30_CMD_ACTION_TEMP_UP;
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_command(&cmd, buf));
    TEST_ASSERT_EQUAL_STRING("U                  ", buf);

    cmd.action = G30_CMD_ACTION_TEMP_DOWN;
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_command(&cmd, buf));
    TEST_ASSERT_EQUAL_STRING("D                  ", buf);

    cmd.action = G30_CMD_ACTION_DELAYED_HEAT;
    cmd.params.delayed_heat.minutes = 30;
    cmd.params.delayed_heat.seconds = 15;
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_command(&cmd, buf));
    TEST_ASSERT_EQUAL_STRING("B30,15,            ", buf);

    cmd.action = G30_CMD_ACTION_DISCONNECT_MANUAL;
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_command(&cmd, buf));
    TEST_ASSERT_EQUAL_STRING("Q0                 ", buf);

    cmd.action = G30_CMD_ACTION_DISCONNECT_AUTO;
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_command(&cmd, buf));
    TEST_ASSERT_EQUAL_STRING("Q2                 ", buf);

    cmd.action = G30_CMD_ACTION_TOGGLE_TIMER;
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_command(&cmd, buf));
    TEST_ASSERT_EQUAL_STRING("G                  ", buf);
}

void test_g30_parse_extended_state_flags(void) {
    g30_state_t state;
    g30_notification_type_t type;
    memset(&state, 0, sizeof(state));

    const char *y = "Y0,0,0,0,0,0,1,1";
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t *)y, strlen(y), &state, &type));
    TEST_ASSERT_TRUE(state.delayed_heat);

    const char *w = "W50,0,1,1,1,1";
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t *)w, strlen(w), &state, &type));
    TEST_ASSERT_EQUAL_UINT8(50, state.heat_power_pct);
    TEST_ASSERT_TRUE(state.interrupted);
    TEST_ASSERT_TRUE(state.manual_power);
    TEST_ASSERT_TRUE(state.sparge_alert);

    const char *e = "E7";
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t *)e, strlen(e), &state, &type));
    TEST_ASSERT_EQUAL_UINT8(7, state.error_code);
}
void test_g30_encode_recipe_commands(void) {
    char buf[G30_COMMAND_LEN + 1];
    g30_recipe_t recipe;
    memset(&recipe, 0, sizeof(recipe));
    recipe.boil_time_min = 75;
    recipe.mash_step_count = 2;
    recipe.mash_water_l = 16.5f;
    recipe.sparge_water_l = 14.0f;

    // Line 1: Header -> "R75,2,16.5,14.0,   " (19 bytes)
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_recipe_header(&recipe, buf));
    TEST_ASSERT_EQUAL_UINT32(19, strlen(buf));
    TEST_ASSERT_EQUAL_STRING("R75,2,16.5,14.0,   ", buf);

    // Line 2: Recipe Flags -> "0,1,1,0,0,         "
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_recipe_flags(buf));
    TEST_ASSERT_EQUAL_UINT32(19, strlen(buf));
    TEST_ASSERT_EQUAL_STRING("0,1,1,0,0,         ", buf);

    // Line 3: Recipe Name -> "SAISON             "
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_recipe_name("Saison", buf));
    TEST_ASSERT_EQUAL_UINT32(19, strlen(buf));
    TEST_ASSERT_EQUAL_STRING("SAISON             ", buf);

    // Line 4: Boil Params -> "0,2,0,0,           "
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_recipe_boil_params(0, 2, buf));
    TEST_ASSERT_EQUAL_UINT32(19, strlen(buf));
    TEST_ASSERT_EQUAL_STRING("0,2,0,0,           ", buf);

    // Line 5: Boil stop at 15 min remaining -> "15,                "
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_recipe_boil_stop(15, buf));
    TEST_ASSERT_EQUAL_UINT32(19, strlen(buf));
    TEST_ASSERT_EQUAL_STRING("15,                ", buf);

    // Mash Step 1: 65C for 60 min -> "65:60              "
    g30_mash_step_t step1 = {.temp_c = 65.0f, .duration_min = 60};
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_recipe_mash_step(&step1, buf));
    TEST_ASSERT_EQUAL_UINT32(19, strlen(buf));
    TEST_ASSERT_EQUAL_STRING("65:60              ", buf);
}

// =============================================================================
// Digital Twin Integration & Topic Hierarchy Tests
// =============================================================================
void test_mqtt_topic_hierarchy_definitions(void) {
    TEST_ASSERT_EQUAL_STRING("brewlink/", MQTT_TOPIC_GATEWAY_PREFIX);
    TEST_ASSERT_EQUAL_STRING("/status", MQTT_TOPIC_STATUS_SUFFIX);
    TEST_ASSERT_EQUAL_STRING("/equipment/", MQTT_TOPIC_EQUIPMENT_SUBDIR);
    TEST_ASSERT_EQUAL_STRING("/announce", MQTT_TOPIC_ANNOUNCE_SUFFIX);
    TEST_ASSERT_EQUAL_STRING("/telemetry", MQTT_TOPIC_TELEMETRY_SUFFIX);
    TEST_ASSERT_EQUAL_STRING("/snapshot", MQTT_TOPIC_SNAPSHOT_SUFFIX);
    TEST_ASSERT_EQUAL_STRING("/cmd", MQTT_TOPIC_CMD_SUFFIX);
    TEST_ASSERT_EQUAL_STRING("/cmd_ack", MQTT_TOPIC_CMD_ACK_SUFFIX);

    TEST_ASSERT_EQUAL_INT(0, MQTT_QOS_TELEMETRY);
    TEST_ASSERT_EQUAL_INT(1, MQTT_QOS_STATUS);
    TEST_ASSERT_EQUAL_INT(1, MQTT_QOS_COMMAND);
    TEST_ASSERT_EQUAL_INT(1, MQTT_QOS_SNAPSHOT);
    TEST_ASSERT_EQUAL_INT(1, MQTT_QOS_ANNOUNCE);
}

void test_telemetry_cadence_definitions(void) {
    TEST_ASSERT_EQUAL_UINT32(1000, TELEMETRY_CADENCE_THROTTLE_MS);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.2f, TELEMETRY_TEMP_DELTA_MIN_C);
}

// =============================================================================
// BLE Compatible Devices Sourcecode Validation Tests
// =============================================================================
void test_compatible_devices_registry_defined(void) {
    size_t count = 0;
    const ble_compatible_device_t *list = ble_compatibility_get_definitions(&count);

    TEST_ASSERT_NOT_NULL(list);
    // G30 is the sole compatible equipment in focus
    TEST_ASSERT_EQUAL_UINT(1, count);

    // Verify sole device is Grainfather G30
    TEST_ASSERT_EQUAL_STRING("Grainfather G30", list[0].model_name);
    TEST_ASSERT_EQUAL_INT(EQUIPMENT_TYPE_BOILER, list[0].equipment_type);
    TEST_ASSERT_EQUAL_STRING("Grain", list[0].name_prefix);
    TEST_ASSERT_EQUAL_HEX16(0xCDD0, list[0].svc_uuid16);
    TEST_ASSERT_TRUE(list[0].requires_pacing);
    TEST_ASSERT_EQUAL_UINT16(150, list[0].pacing_delay_ms);
}

void test_compatibility_match_grainfather_names(void) {
    const ble_compatible_device_t *match = NULL;

    TEST_ASSERT_TRUE(ble_compatibility_match_by_name("Grain", &match));
    TEST_ASSERT_NOT_NULL(match);
    TEST_ASSERT_EQUAL_STRING("Grainfather G30", match->model_name);

    match = NULL;
    TEST_ASSERT_TRUE(ble_compatibility_match_by_name("Grainfather", &match));
    TEST_ASSERT_NOT_NULL(match);
    TEST_ASSERT_EQUAL_STRING("Grainfather G30", match->model_name);

    match = NULL;
    TEST_ASSERT_TRUE(ble_compatibility_match_by_name("grain_cdd0", &match));
    TEST_ASSERT_NOT_NULL(match);
    TEST_ASSERT_EQUAL_STRING("Grainfather G30", match->model_name);

    match = NULL;
    TEST_ASSERT_TRUE(ble_compatibility_match_by_name("GRAINFATHER_G30", &match));
    TEST_ASSERT_NOT_NULL(match);
    TEST_ASSERT_EQUAL_STRING("Grainfather G30", match->model_name);
}

void test_compatibility_match_by_service_uuids(void) {
    const ble_compatible_device_t *match = NULL;

    // 16-bit 0xCDD0
    TEST_ASSERT_TRUE(ble_compatibility_match_by_uuid16(0xCDD0, &match));
    TEST_ASSERT_NOT_NULL(match);
    TEST_ASSERT_EQUAL_STRING("Grainfather G30", match->model_name);

    // 128-bit little endian 0000cdd0-0000-1000-8000-00805f9b34fb
    const uint8_t g30_u128[16] = {
        0xfb, 0x34, 0x9b, 0x5f, 0x80, 0x00, 0x00, 0x80,
        0x00, 0x10, 0x00, 0x00, 0xd0, 0xcd, 0x00, 0x00
    };
    match = NULL;
    TEST_ASSERT_TRUE(ble_compatibility_match_by_uuid128(g30_u128, &match));
    TEST_ASSERT_NOT_NULL(match);
    TEST_ASSERT_EQUAL_STRING("Grainfather G30", match->model_name);
}

void test_compatibility_rejects_non_g30_equipment(void) {
    const ble_compatible_device_t *match = NULL;

    // G30 is the sole compatible equipment in focus; all other brands are rejected
    TEST_ASSERT_FALSE(ble_compatibility_match_by_name("BrewZilla 35L", &match));
    TEST_ASSERT_FALSE(ble_compatibility_match_by_name("Tilt Red", &match));
    TEST_ASSERT_FALSE(ble_compatibility_match_by_name("Plaato_01", &match));
    TEST_ASSERT_FALSE(ble_compatibility_match_by_name("GF_GC_Chiller", &match));
    TEST_ASSERT_FALSE(ble_compatibility_match_by_name("RAPT_Chamber", &match));
}

void test_compatibility_rejects_incompatible_devices(void) {
    const ble_compatible_device_t *match = (const ble_compatible_device_t *)0x1234;

    // Random non-brewing devices must NOT match
    TEST_ASSERT_FALSE(ble_compatibility_match_by_name("iPhone (Alex)", &match));
    TEST_ASSERT_FALSE(ble_compatibility_match_by_name("Apple Watch", &match));
    TEST_ASSERT_FALSE(ble_compatibility_match_by_name("Samsung Smart TV", &match));
    TEST_ASSERT_FALSE(ble_compatibility_match_by_name("Fitbit Charge 5", &match));
    TEST_ASSERT_FALSE(ble_compatibility_match_by_name("JBL Flip 6", &match));
    TEST_ASSERT_FALSE(ble_compatibility_match_by_name("BLE-1234", &match));
    TEST_ASSERT_FALSE(ble_compatibility_match_by_name("", &match));
    TEST_ASSERT_FALSE(ble_compatibility_match_by_name(NULL, &match));

    // Incompatible 16-bit UUIDs
    TEST_ASSERT_FALSE(ble_compatibility_match_by_uuid16(0x180D, &match)); // Heart Rate Service
    TEST_ASSERT_FALSE(ble_compatibility_match_by_uuid16(0x180F, &match)); // Battery Service
    TEST_ASSERT_FALSE(ble_compatibility_match_by_uuid16(0, &match));

    // Incompatible 128-bit UUID
    const uint8_t random_u128[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    TEST_ASSERT_FALSE(ble_compatibility_match_by_uuid128(random_u128, &match));
    TEST_ASSERT_FALSE(ble_compatibility_match_by_uuid128(NULL, &match));
}

void test_compatibility_full_advertisement_check(void) {
    const ble_compatible_device_t *match = NULL;
    uint16_t u16_list[] = {0x180F, 0xCDD0};

    // Device with non-matching name but advertising G30 service UUID (0xCDD0) is recognized
    TEST_ASSERT_TRUE(ble_compatibility_is_device_compatible(
        "Generic BLE",
        u16_list, 2,
        NULL, 0,
        &match
    ));
    TEST_ASSERT_NOT_NULL(match);
    TEST_ASSERT_EQUAL_STRING("Grainfather G30", match->model_name);

    // Device with neither compatible name nor compatible UUID is rejected
    uint16_t non_brewing_u16[] = {0x180D, 0x180A};
    match = NULL;
    TEST_ASSERT_FALSE(ble_compatibility_is_device_compatible(
        "Smart Band",
        non_brewing_u16, 2,
        NULL, 0,
        &match
    ));
    TEST_ASSERT_NULL(match);
}

// =============================================================================
// G30 Web Controller & Recipe Conversion Validation Tests
// =============================================================================
void test_g30_web_recipe_conversion_and_encoding(void) {
    g30_recipe_t recipe;
    memset(&recipe, 0, sizeof(recipe));
    strncpy(recipe.name, "Newcastle Brown Ale", sizeof(recipe.name) - 1);
    recipe.boil_time_min = 60;
    recipe.mash_water_l = 14.4f;
    recipe.sparge_water_l = 9.8f;
    recipe.mash_step_count = 2;
    recipe.mash_steps[0].temp_c = 67.0f;
    recipe.mash_steps[0].duration_min = 60;
    recipe.mash_steps[1].temp_c = 76.0f;
    recipe.mash_steps[1].duration_min = 15;
    recipe.boil_addition_count = 2;
    recipe.boil_additions_min[0] = 60;
    recipe.boil_additions_min[1] = 20;

    char header[G30_COMMAND_LEN + 1];
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_recipe_header(&recipe, header));
    TEST_ASSERT_EQUAL_UINT32(19, strlen(header));
    TEST_ASSERT_EQUAL_STRING("R60,2,14.4,9.8,    ", header);

    char flags[G30_COMMAND_LEN + 1];
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_recipe_flags(flags));
    TEST_ASSERT_EQUAL_STRING("0,1,1,0,0,         ", flags);

    char name[G30_COMMAND_LEN + 1];
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_recipe_name(recipe.name, name));
    TEST_ASSERT_EQUAL_STRING("NEWCASTLE BROWN ALE", name);

    char boil_params[G30_COMMAND_LEN + 1];
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_recipe_boil_params(0, recipe.boil_addition_count, boil_params));
    TEST_ASSERT_EQUAL_STRING("0,2,0,0,           ", boil_params);

    char boil1[G30_COMMAND_LEN + 1];
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_recipe_boil_stop(recipe.boil_additions_min[0], boil1));
    TEST_ASSERT_EQUAL_STRING("60,                ", boil1);

    char boil2[G30_COMMAND_LEN + 1];
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_recipe_boil_stop(recipe.boil_additions_min[1], boil2));
    TEST_ASSERT_EQUAL_STRING("20,                ", boil2);

    char step1[G30_COMMAND_LEN + 1];
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_recipe_mash_step(&recipe.mash_steps[0], step1));
    TEST_ASSERT_EQUAL_STRING("67:60              ", step1);

    char step2[G30_COMMAND_LEN + 1];
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_recipe_mash_step(&recipe.mash_steps[1], step2));
    TEST_ASSERT_EQUAL_STRING("76:15              ", step2);
}

void test_g30_web_control_actions_mapping(void) {
    char buf[G30_COMMAND_LEN + 1];
    g30_command_t cmd;

    // Pump control
    memset(&cmd, 0, sizeof(cmd));
    cmd.action = G30_CMD_ACTION_SET_PUMP;
    cmd.params.pump_state = true;
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_command(&cmd, buf));
    TEST_ASSERT_EQUAL_STRING("L1                 ", buf);

    cmd.params.pump_state = false;
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_command(&cmd, buf));
    TEST_ASSERT_EQUAL_STRING("L0                 ", buf);

    // Heat control
    memset(&cmd, 0, sizeof(cmd));
    cmd.action = G30_CMD_ACTION_SET_HEAT;
    cmd.params.heat.heat_state = true;
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_command(&cmd, buf));
    TEST_ASSERT_EQUAL_STRING("K1                 ", buf);

    cmd.params.heat.heat_state = false;
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_command(&cmd, buf));
    TEST_ASSERT_EQUAL_STRING("K0                 ", buf);

    // Set target temp decimal & integer
    memset(&cmd, 0, sizeof(cmd));
    cmd.action = G30_CMD_ACTION_SET_TARGET_TEMP;
    cmd.params.target_temp_c = 65.5f;
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_command(&cmd, buf));
    TEST_ASSERT_EQUAL_STRING("$65.5,             ", buf);

    cmd.params.target_temp_c = 100.0f;
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_command(&cmd, buf));
    TEST_ASSERT_EQUAL_STRING("$100,              ", buf);

    // Acknowledge interaction prompt
    memset(&cmd, 0, sizeof(cmd));
    cmd.action = G30_CMD_ACTION_ACK_INTERACTION;
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_command(&cmd, buf));
    TEST_ASSERT_EQUAL_STRING("I                  ", buf);

    // Press SET command
    memset(&cmd, 0, sizeof(cmd));
    cmd.action = G30_CMD_ACTION_PRESS_SET;
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_command(&cmd, buf));
    TEST_ASSERT_EQUAL_STRING("T                  ", buf);

    // Pause/Resume timer command
    memset(&cmd, 0, sizeof(cmd));
    cmd.action = G30_CMD_ACTION_PAUSE_TIMER;
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_command(&cmd, buf));
    TEST_ASSERT_EQUAL_STRING("G                  ", buf);

    // Cancel timer command
    memset(&cmd, 0, sizeof(cmd));
    cmd.action = G30_CMD_ACTION_CANCEL_TIMER;
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_command(&cmd, buf));
    TEST_ASSERT_EQUAL_STRING("C                  ", buf);
}

void test_g30_parse_initial_strike_water_prompt(void) {
    g30_state_t state;
    memset(&state, 0, sizeof(state));
    // Reproduces Augustiner Lagerbier Hell Clone scenario: Current temp = 25C, Step 1 = 26C
    state.target_temp_c = 26.0f;
    state.current_temp_c = 25.0f;
    state.heat_active = false;
    state.stage.step_index = 1;

    // Y notification received at session start with inter_m=1, inter_c=1 (or inter_m=0, inter_c=0):
    const uint8_t notif_data[] = "Y0,0,1,0,1,1,1,0";
    g30_notification_type_t type = G30_NOTIF_UNKNOWN;

    esp_err_t err = g30_parse_notification(notif_data, strlen((char*)notif_data), &state, &type);
    TEST_ASSERT_EQUAL_INT(ESP_OK, err);
    TEST_ASSERT_TRUE(state.interaction.required);
    TEST_ASSERT_EQUAL_UINT8(1, state.interaction.code);
    TEST_ASSERT_EQUAL_STRING("Add mash water & Press SET to start heating", state.interaction.message);
    TEST_ASSERT_EQUAL_STRING("Add Strike Water", state.stage.step_name);

    // User presses Acknowledge -> G30 displays "Mash 1" and heats to 26C (Stage 1, Ramp 1):
    const uint8_t ramp_notif[] = "Y1,0,1,1,0,0,1,0";
    err = g30_parse_notification(ramp_notif, strlen((char*)ramp_notif), &state, &type);
    TEST_ASSERT_EQUAL_INT(ESP_OK, err);
    TEST_ASSERT_FALSE(state.interaction.required);
    TEST_ASSERT_EQUAL_STRING("Heating Strike Water", state.stage.step_name);

    // When temperature reaches 26C, G30 alarms to add grain with InterMode=1, InterCode=2, Stage=1:
    const uint8_t temp_notif[] = "X26.0,26.0";
    err = g30_parse_notification(temp_notif, strlen((char*)temp_notif), &state, &type);
    TEST_ASSERT_EQUAL_INT(ESP_OK, err);

    const uint8_t strike_alert[] = "Y1,0,1,0,1,2,1,0";
    err = g30_parse_notification(strike_alert, strlen((char*)strike_alert), &state, &type);
    TEST_ASSERT_EQUAL_INT(ESP_OK, err);
    TEST_ASSERT_TRUE(state.interaction.required);
    TEST_ASSERT_EQUAL_UINT8(2, state.interaction.code);
    TEST_ASSERT_EQUAL_STRING("Strike temperature reached: Add grain", state.interaction.message);
    TEST_ASSERT_EQUAL_STRING("Add Grain", state.stage.step_name);
}

void test_g30_stage_name_mapping(void) {
    g30_state_t state;
    memset(&state, 0, sizeof(state));
    g30_notification_type_t type = G30_NOTIF_UNKNOWN;

    // Stage 0 -> Idle
    const uint8_t idle_notif[] = "Y0,0,1,0,0,0,0,0";
    esp_err_t err = g30_parse_notification(idle_notif, strlen((char*)idle_notif), &state, &type);
    TEST_ASSERT_EQUAL_INT(ESP_OK, err);
    TEST_ASSERT_EQUAL_STRING("Idle", state.stage.step_name);

    // Stage 1 with no heat/ramp/timer -> Add Strike Water
    state.target_temp_c = 26.0f;
    state.current_temp_c = 25.0f;
    const uint8_t strike_water_notif[] = "Y0,0,1,0,0,0,1,0";
    err = g30_parse_notification(strike_water_notif, strlen((char*)strike_water_notif), &state, &type);
    TEST_ASSERT_EQUAL_INT(ESP_OK, err);
    TEST_ASSERT_EQUAL_STRING("Add Strike Water", state.stage.step_name);

    // Stage 1 with ramp active -> Heating Strike Water
    const uint8_t heat_strike_notif[] = "Y1,0,1,1,0,0,1,0";
    err = g30_parse_notification(heat_strike_notif, strlen((char*)heat_strike_notif), &state, &type);
    TEST_ASSERT_EQUAL_INT(ESP_OK, err);
    TEST_ASSERT_EQUAL_STRING("Heating Strike Water", state.stage.step_name);

    // Stage 1 with InterCode = 2 -> Add Grain
    const uint8_t add_grain_notif[] = "Y1,0,1,0,1,2,1,0";
    err = g30_parse_notification(add_grain_notif, strlen((char*)add_grain_notif), &state, &type);
    TEST_ASSERT_EQUAL_INT(ESP_OK, err);
    TEST_ASSERT_EQUAL_STRING("Add Grain", state.stage.step_name);
    TEST_ASSERT_EQUAL_STRING("Strike temperature reached: Add grain", state.interaction.message);

    // Stage 1 after Add Grain acknowledged (ramp=0, timer running) -> Mash Step 1
    state.target_temp_c = 26.0f;
    state.current_temp_c = 26.0f;
    const uint8_t mash1_notif[] = "Y1,1,1,0,0,0,1,0";
    err = g30_parse_notification(mash1_notif, strlen((char*)mash1_notif), &state, &type);
    TEST_ASSERT_EQUAL_INT(ESP_OK, err);
    TEST_ASSERT_EQUAL_STRING("Mash Step 1", state.stage.step_name);

    // Stage 2 -> Mash Step 2
    state.target_temp_c = 28.0f;
    state.current_temp_c = 28.0f;
    const uint8_t mash2_notif[] = "Y1,1,1,0,0,0,2,0";
    err = g30_parse_notification(mash2_notif, strlen((char*)mash2_notif), &state, &type);
    TEST_ASSERT_EQUAL_INT(ESP_OK, err);
    TEST_ASSERT_EQUAL_STRING("Mash Step 2", state.stage.step_name);

    // Stage 3 -> Mash Step 3
    state.target_temp_c = 30.0f;
    state.current_temp_c = 30.0f;
    const uint8_t mash3_notif[] = "Y1,1,1,0,0,0,3,0";
    err = g30_parse_notification(mash3_notif, strlen((char*)mash3_notif), &state, &type);
    TEST_ASSERT_EQUAL_INT(ESP_OK, err);
    TEST_ASSERT_EQUAL_STRING("Mash Step 3", state.stage.step_name);

    // Sparge Alert (inter_c = 3) -> Sparge
    const uint8_t sparge_notif[] = "Y0,0,1,0,1,3,4,0";
    err = g30_parse_notification(sparge_notif, strlen((char*)sparge_notif), &state, &type);
    TEST_ASSERT_EQUAL_INT(ESP_OK, err);
    TEST_ASSERT_EQUAL_STRING("Sparge", state.stage.step_name);
    TEST_ASSERT_EQUAL_STRING("Mash step finished: Sparge alert", state.interaction.message);

    // Boil heating / ramp (target 100C, ramp active) -> Heating to Boil
    state.target_temp_c = 100.0f;
    state.current_temp_c = 85.0f;
    state.boil_temp_c = 100.0f;
    const uint8_t boil_ramp_notif[] = "Y1,0,1,1,0,0,4,0";
    err = g30_parse_notification(boil_ramp_notif, strlen((char*)boil_ramp_notif), &state, &type);
    TEST_ASSERT_EQUAL_INT(ESP_OK, err);
    TEST_ASSERT_EQUAL_STRING("Heating to Boil", state.stage.step_name);

    // Boil active (target 100C, ramp inactive) -> Boiling
    state.current_temp_c = 100.0f;
    const uint8_t boil_active_notif[] = "Y1,0,1,0,0,0,4,0";
    err = g30_parse_notification(boil_active_notif, strlen((char*)boil_active_notif), &state, &type);
    TEST_ASSERT_EQUAL_INT(ESP_OK, err);
    TEST_ASSERT_EQUAL_STRING("Boiling", state.stage.step_name);

    // Cooling alert (inter_c = 6) -> Cooling
    const uint8_t cooling_notif[] = "Y0,0,1,0,1,6,5,0";
    err = g30_parse_notification(cooling_notif, strlen((char*)cooling_notif), &state, &type);
    TEST_ASSERT_EQUAL_INT(ESP_OK, err);
    TEST_ASSERT_EQUAL_STRING("Cooling", state.stage.step_name);
    TEST_ASSERT_EQUAL_STRING("Boil finished: Start cooling", state.interaction.message);

    // Manual mode -> Manual Mode
    const uint8_t manual_notif[] = "Y1,1,0,0,0,0,0,0";
    err = g30_parse_notification(manual_notif, strlen((char*)manual_notif), &state, &type);
    TEST_ASSERT_EQUAL_INT(ESP_OK, err);
    TEST_ASSERT_EQUAL_STRING("Manual Mode", state.stage.step_name);
}

void test_g30_parse_timer_real_protocol_minutes_and_seconds(void) {
    g30_state_t state;
    memset(&state, 0, sizeof(state));
    g30_notification_type_t type = G30_NOTIF_UNKNOWN;

    // 1. Timer start on G30: T1,60,60,59 -> 59m 59s (3599s) remaining out of 60m (3600s)
    const uint8_t t_start[] = "T1,60,60,59";
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification(t_start, strlen((char*)t_start), &state, &type));
    TEST_ASSERT_TRUE(state.timer.active);
    TEST_ASSERT_EQUAL_UINT32(3600, state.timer.total_seconds);
    TEST_ASSERT_EQUAL_UINT32(3599, state.timer.remaining_seconds);

    // 2. Mid-timer on G30: T1,15,60,30 -> 14m 30s (870s) remaining out of 60m (3600s)
    const uint8_t t_mid[] = "T1,15,60,30";
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification(t_mid, strlen((char*)t_mid), &state, &type));
    TEST_ASSERT_TRUE(state.timer.active);
    TEST_ASSERT_EQUAL_UINT32(3600, state.timer.total_seconds);
    TEST_ASSERT_EQUAL_UINT32(870, state.timer.remaining_seconds);

    // 3. Final minute on G30: T1,1,60,45 -> 0m 45s (45s) remaining
    const uint8_t t_final[] = "T1,1,60,45";
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification(t_final, strlen((char*)t_final), &state, &type));
    TEST_ASSERT_TRUE(state.timer.active);
    TEST_ASSERT_EQUAL_UINT32(3600, state.timer.total_seconds);
    TEST_ASSERT_EQUAL_UINT32(45, state.timer.remaining_seconds);

    // 4. Timer inactive: T0,0,0,0 -> 0s remaining, 0s total
    const uint8_t t_off[] = "T0,0,0,0";
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification(t_off, strlen((char*)t_off), &state, &type));
    TEST_ASSERT_FALSE(state.timer.active);
    TEST_ASSERT_EQUAL_UINT32(0, state.timer.total_seconds);
    TEST_ASSERT_EQUAL_UINT32(0, state.timer.remaining_seconds);
}

void test_g30_master_recipe_full_lifecycle(void) {
    g30_state_t state;
    memset(&state, 0, sizeof(state));
    state.boil_temp_c = 100.0f;
    g30_notification_type_t type = G30_NOTIF_UNKNOWN;

    // Step 1: Augustiner Lagerbier Hell Clone uploaded -> Current temp 25.0C, Step 1 target 26.0C
    // G30 displays "Add 15.9l water, press set to continue" (Stage 1, InterCode 1)
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t*)"X26.0,25.0", 10, &state, &type));
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t*)"Y0,0,1,0,1,1,1,0", 16, &state, &type));
    TEST_ASSERT_TRUE(state.auto_mode);
    TEST_ASSERT_TRUE(state.interaction.required);
    TEST_ASSERT_EQUAL_UINT8(1, state.interaction.code);
    TEST_ASSERT_EQUAL_STRING("Add Strike Water", state.stage.step_name);
    TEST_ASSERT_EQUAL_STRING("Add mash water & Press SET to start heating", state.interaction.message);

    // Step 2: User presses Acknowledge ('I') -> G30 displays "Mash 1" and heats to 26.0C (Y1,0,1,1,0,0,1,0)
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t*)"Y1,0,1,1,0,0,1,0", 16, &state, &type));
    TEST_ASSERT_FALSE(state.interaction.required);
    TEST_ASSERT_EQUAL_UINT8(0, state.interaction.code);
    TEST_ASSERT_EQUAL_STRING("Heating Strike Water", state.stage.step_name);
    TEST_ASSERT_EQUAL_STRING("Normal operation", state.interaction.message);

    // Step 3: Water heats through 25.8C while still ramping on G30:
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t*)"X26.0,25.8", 10, &state, &type));
    TEST_ASSERT_FALSE(state.interaction.required);
    TEST_ASSERT_EQUAL_UINT8(0, state.interaction.code);
    TEST_ASSERT_EQUAL_STRING("Heating Strike Water", state.stage.step_name);

    // Step 4: G30 reaches 26.0C and displays "Add Grain" (Stage 1, InterMode 1, InterCode 2)
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t*)"X26.0,26.0", 10, &state, &type));
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t*)"Y1,0,1,0,1,2,1,0", 16, &state, &type));
    TEST_ASSERT_TRUE(state.interaction.required);
    TEST_ASSERT_EQUAL_UINT8(2, state.interaction.code);
    TEST_ASSERT_EQUAL_STRING("Add Grain", state.stage.step_name);
    TEST_ASSERT_EQUAL_STRING("Strike temperature reached: Add grain", state.interaction.message);

    // Step 5: User acknowledges ('I') -> G30 runs Mash Step 1 timer (2 min at 26C, Stage 1)
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t*)"Y1,1,1,0,0,0,1,0", 16, &state, &type));
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t*)"T1,2,2,59", 9, &state, &type));
    TEST_ASSERT_FALSE(state.interaction.required);
    TEST_ASSERT_EQUAL_UINT8(0, state.interaction.code);
    TEST_ASSERT_EQUAL_STRING("Mash Step 1", state.stage.step_name);
    TEST_ASSERT_TRUE(state.timer.active);
    TEST_ASSERT_EQUAL_UINT32(119, state.timer.remaining_seconds);

    // Step 5b: Mash Step 1 timer crosses 1:00 -> 0:59 without restarting
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t*)"T1,2,2,0", 8, &state, &type));
    TEST_ASSERT_EQUAL_UINT32(60, state.timer.remaining_seconds);
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t*)"T1,1,2,59", 9, &state, &type));
    TEST_ASSERT_EQUAL_UINT32(59, state.timer.remaining_seconds);
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t*)"T1,1,2,1", 8, &state, &type));
    TEST_ASSERT_EQUAL_UINT32(1, state.timer.remaining_seconds);

    // Step 6: Mash Step 1 completes -> G30 ramps to Mash Step 2 (28.0C for 1 min, Stage 2)
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t*)"X28.0,26.2", 10, &state, &type));
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t*)"Y1,1,1,1,0,0,2,0", 16, &state, &type));
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t*)"T0,1,1,0", 8, &state, &type));
    TEST_ASSERT_FALSE(state.interaction.required);
    TEST_ASSERT_TRUE(state.ramp_active);
    TEST_ASSERT_FALSE(state.timer.active);
    TEST_ASSERT_EQUAL_STRING("Mash Step 2", state.stage.step_name);

    // Step 7: Mash Step 2 reaches 28.0C and G30 starts 1-min timer (Stage 2)
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t*)"X28.0,28.0", 10, &state, &type));
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t*)"Y1,1,1,0,0,0,2,0", 16, &state, &type));
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t*)"T1,1,1,59", 9, &state, &type));
    TEST_ASSERT_FALSE(state.ramp_active);
    TEST_ASSERT_TRUE(state.timer.active);
    TEST_ASSERT_EQUAL_STRING("Mash Step 2", state.stage.step_name);
    TEST_ASSERT_EQUAL_UINT32(59, state.timer.remaining_seconds);

    // Step 7b: Mash Step 2 completes -> G30 ramps to Mash Step 3 (30.0C for 1 min, Stage 3)
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t*)"X30.0,28.1", 10, &state, &type));
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t*)"Y1,1,1,1,0,0,3,0", 16, &state, &type));
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t*)"T0,1,1,0", 8, &state, &type));
    TEST_ASSERT_EQUAL_STRING("Mash Step 3", state.stage.step_name);

    // Step 7c: Mash Step 3 reaches 30.0C and runs 1-min timer (Stage 3)
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t*)"X30.0,30.0", 10, &state, &type));
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t*)"Y1,1,1,0,0,0,3,0", 16, &state, &type));
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t*)"T1,1,1,59", 9, &state, &type));
    TEST_ASSERT_EQUAL_STRING("Mash Step 3", state.stage.step_name);

    // Step 8: Mash Step 3 (Mash Out) finishes -> G30 displays SPARGE with sparge counter & "Set to skip to boil" (InterCode 4)
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t*)"Y0,0,1,0,1,4,4,0", 16, &state, &type));
    TEST_ASSERT_TRUE(state.interaction.required);
    TEST_ASSERT_EQUAL_UINT8(4, state.interaction.code);
    TEST_ASSERT_EQUAL_STRING("Sparge", state.stage.step_name);
    TEST_ASSERT_EQUAL_STRING("Sparge: Add sparge water & Press SET to skip to boil", state.interaction.message);

    // Step 9: User presses SET to skip to boil -> G30 ramps to Boil (100.0C)
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t*)"X100.0,82.0", 11, &state, &type));
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t*)"Y1,0,1,1,0,0,4,0", 16, &state, &type));
    TEST_ASSERT_FALSE(state.interaction.required);
    TEST_ASSERT_EQUAL_STRING("Heating to Boil", state.stage.step_name);

    // Step 10: Boil timer running & timed hop addition alert (InterCode 5)
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t*)"X100.0,100.0", 12, &state, &type));
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t*)"Y1,0,1,0,0,0,4,0", 16, &state, &type));
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t*)"T1,16,75,0", 10, &state, &type));
    TEST_ASSERT_FALSE(state.interaction.required);
    TEST_ASSERT_EQUAL_STRING("Boiling", state.stage.step_name);
    TEST_ASSERT_EQUAL_UINT32(900, state.timer.remaining_seconds);

    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t*)"I5", 2, &state, &type));
    TEST_ASSERT_TRUE(state.interaction.required);
    TEST_ASSERT_EQUAL_UINT8(5, state.interaction.code);
    TEST_ASSERT_EQUAL_STRING("Boil addition alert: Add timed hops/adjuncts", state.interaction.message);

    // Verify dismiss_alert ('A') and dismiss_sparge_alert ('V') command encodings
    char cmd_buf[G30_COMMAND_LEN + 1];
    g30_command_t cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.action = G30_CMD_ACTION_DISMISS_ALERT;
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_command(&cmd, cmd_buf));
    TEST_ASSERT_EQUAL_STRING("A                  ", cmd_buf);

    cmd.action = G30_CMD_ACTION_DISMISS_SPARGE_ALERT;
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_command(&cmd, cmd_buf));
    TEST_ASSERT_EQUAL_STRING("V                  ", cmd_buf);

    // Step 12: Boil finished -> G30 triggers Cooling prompt (InterCode 6)
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_parse_notification((const uint8_t*)"Y0,0,1,0,1,6,5,0", 16, &state, &type));
    TEST_ASSERT_TRUE(state.interaction.required);
    TEST_ASSERT_EQUAL_UINT8(6, state.interaction.code);
    TEST_ASSERT_EQUAL_STRING("Cooling", state.stage.step_name);
    TEST_ASSERT_EQUAL_STRING("Boil finished: Start cooling", state.interaction.message);
}

// =============================================================================
// Pairing, Token Auth, and MQTT HMAC-SHA256 Tests
// =============================================================================
void test_auth_pin_pairing_and_token_verification(void) {
    TEST_ASSERT_EQUAL_INT(ESP_OK, auth_manager_init());

    char pin[AUTH_PAIRING_PIN_LEN + 1] = {0};
    uint32_t ttl_sec = 0;
    TEST_ASSERT_EQUAL_INT(ESP_OK, auth_manager_start_pairing(pin, &ttl_sec));
    TEST_ASSERT_EQUAL_UINT32(6, strlen(pin));
    TEST_ASSERT_EQUAL_UINT32(AUTH_PAIRING_WINDOW_SEC, ttl_sec);

    // Reject wrong PIN
    char token[CONFIG_STORE_TOKEN_MAX_LEN] = {0};
    char topic_key[CONFIG_STORE_TOPIC_KEY_MAX_LEN] = {0};
    TEST_ASSERT_EQUAL_INT(ESP_ERR_INVALID_ARG, auth_manager_claim_pin("000000", "TestClient", token, topic_key));

    // Claim valid PIN
    TEST_ASSERT_EQUAL_INT(ESP_OK, auth_manager_claim_pin(pin, "BrewFather Bridge", token, topic_key));
    TEST_ASSERT_TRUE(strncmp(token, "bl_", 3) == 0);
    TEST_ASSERT_TRUE(strncmp(topic_key, "tk_", 3) == 0);

    // Verify Bearer token and raw token
    char bearer_hdr[128];
    snprintf(bearer_hdr, sizeof(bearer_hdr), "Bearer %s", token);
    TEST_ASSERT_TRUE(auth_manager_verify_token(bearer_hdr));
    TEST_ASSERT_TRUE(auth_manager_verify_token(token));
    TEST_ASSERT_FALSE(auth_manager_verify_token("bl_invalid_token_12345"));
}

void test_auth_code_free_push_button_pairing_and_discovery_beacon(void) {
    TEST_ASSERT_EQUAL_INT(ESP_OK, auth_manager_init());

    // Before pairing window opens, discovery beacon fails with ESP_ERR_INVALID_STATE
    char beacon[384] = {0};
    TEST_ASSERT_EQUAL_INT(ESP_ERR_INVALID_STATE, auth_manager_format_discovery_beacon("C44F331A8B20", "192.168.1.50", 80, beacon, sizeof(beacon)));

    // Open 60-second push-button pairing window
    char pin[AUTH_PAIRING_PIN_LEN + 1] = {0};
    uint32_t ttl_sec = 0;
    TEST_ASSERT_EQUAL_INT(ESP_OK, auth_manager_start_pairing(pin, &ttl_sec));
    TEST_ASSERT_EQUAL_UINT32(AUTH_PAIRING_WINDOW_SEC, ttl_sec);

    // Format discovery broadcast beacon (UDP :53540 / MQTT brewlink/discovery/<gw_id>)
    TEST_ASSERT_EQUAL_INT(ESP_OK, auth_manager_format_discovery_beacon("C44F331A8B20", "192.168.1.50", 80, beacon, sizeof(beacon)));
    TEST_ASSERT_NOT_NULL(strstr(beacon, "\"event\":\"brewlink_pairing\""));
    TEST_ASSERT_NOT_NULL(strstr(beacon, "\"gateway_id\":\"C44F331A8B20\""));
    TEST_ASSERT_NOT_NULL(strstr(beacon, "\"claim_url\":\"http://192.168.1.50/api/pair/claim\""));
    TEST_ASSERT_NOT_NULL(strstr(beacon, "\"ws_url\":\"ws://192.168.1.50/ws\""));

    // Claim pairing WITHOUT a PIN (code-free physical push-button claim: pin == NULL)
    char token[CONFIG_STORE_TOKEN_MAX_LEN] = {0};
    char topic_key[CONFIG_STORE_TOPIC_KEY_MAX_LEN] = {0};
    TEST_ASSERT_EQUAL_INT(ESP_OK, auth_manager_claim_pin(NULL, "Headless External Client", token, topic_key));
    TEST_ASSERT_TRUE(strncmp(token, "bl_", 3) == 0);
    TEST_ASSERT_TRUE(strncmp(topic_key, "tk_", 3) == 0);
    TEST_ASSERT_TRUE(auth_manager_verify_token(token));

    // Single-claim lockout: second claim attempt immediately fails because window closed on first claim
    char token2[CONFIG_STORE_TOKEN_MAX_LEN] = {0};
    char topic_key2[CONFIG_STORE_TOPIC_KEY_MAX_LEN] = {0};
    TEST_ASSERT_EQUAL_INT(ESP_ERR_INVALID_STATE, auth_manager_claim_pin(NULL, "Attacker Client", token2, topic_key2));
    TEST_ASSERT_EQUAL_INT(ESP_ERR_INVALID_STATE, auth_manager_format_discovery_beacon("C44F331A8B20", "192.168.1.50", 80, beacon, sizeof(beacon)));
}

void test_auth_hmac_sha256_and_mqtt_command_signing(void) {
    // RFC 4231 Test Case 2: Key = "Jefe", Data = "what do ya want for nothing?"
    const char *key = "Jefe";
    const char *msg = "what do ya want for nothing?";
    char hex_out[AUTH_HMAC_HEX_LEN + 1] = {0};

    esp_err_t err = auth_manager_compute_hmac_sha256_hex(key, msg, hex_out);
    TEST_ASSERT_EQUAL_INT(ESP_OK, err);
    TEST_ASSERT_EQUAL_STRING("5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843", hex_out);

    // Pair a client and test MQTT HMAC command verification
    auth_manager_init();
    char pin[AUTH_PAIRING_PIN_LEN + 1] = {0};
    char token[CONFIG_STORE_TOKEN_MAX_LEN] = {0};
    char topic_key[CONFIG_STORE_TOPIC_KEY_MAX_LEN] = {0};
    auth_manager_start_pairing(pin, NULL);
    auth_manager_claim_pin(pin, "MQTT Recipe Uploader", token, topic_key);

    const char *req_id = "req-4821";
    const char *action = "load_recipe";
    uint32_t ts = 1712678000;
    char signing_input[128];
    snprintf(signing_input, sizeof(signing_input), "%s:%s:%lu", req_id, action, (unsigned long)ts);
    char valid_sig[AUTH_HMAC_HEX_LEN + 1] = {0};
    auth_manager_compute_hmac_sha256_hex(token, signing_input, valid_sig);

    TEST_ASSERT_TRUE(auth_manager_verify_mqtt_command(req_id, action, ts, valid_sig, NULL));
    TEST_ASSERT_FALSE(auth_manager_verify_mqtt_command(req_id, "set_pump", ts, valid_sig, NULL));
    TEST_ASSERT_FALSE(auth_manager_verify_mqtt_command(req_id, action, ts + 1, valid_sig, NULL));
}

void test_auth_unique_client_names_and_deletion(void) {
    auth_manager_set_test_credentials(NULL, NULL, false);

    // Pair Client 1 presenting "Brewfather"
    char token1[CONFIG_STORE_TOKEN_MAX_LEN] = {0};
    char tk1[CONFIG_STORE_TOPIC_KEY_MAX_LEN] = {0};
    TEST_ASSERT_EQUAL_INT(ESP_OK, auth_manager_start_pairing(NULL, NULL));
    TEST_ASSERT_EQUAL_INT(ESP_OK, auth_manager_claim_pin(NULL, "Brewfather", token1, tk1));

    // Pair Client 2 also presenting "Brewfather"
    char token2[CONFIG_STORE_TOKEN_MAX_LEN] = {0};
    char tk2[CONFIG_STORE_TOPIC_KEY_MAX_LEN] = {0};
    TEST_ASSERT_EQUAL_INT(ESP_OK, auth_manager_start_pairing(NULL, NULL));
    TEST_ASSERT_EQUAL_INT(ESP_OK, auth_manager_claim_pin(NULL, "Brewfather", token2, tk2));

    paired_client_t clients[CONFIG_STORE_MAX_PAIRED_CLIENTS];
    uint8_t count = 0;
    TEST_ASSERT_EQUAL_INT(ESP_OK, auth_manager_get_paired_clients(clients, &count));
    TEST_ASSERT_EQUAL_UINT8(2, count);
    TEST_ASSERT_TRUE(clients[0].active);
    TEST_ASSERT_TRUE(clients[1].active);

    // Both names start with "Brewfather-" followed by 4 hex chars and are guaranteed unique
    TEST_ASSERT_EQUAL_INT(0, strncmp(clients[0].client_name, "Brewfather-", 11));
    TEST_ASSERT_EQUAL_INT(0, strncmp(clients[1].client_name, "Brewfather-", 11));
    TEST_ASSERT_EQUAL_UINT32(15, strlen(clients[0].client_name));
    TEST_ASSERT_EQUAL_UINT32(15, strlen(clients[1].client_name));
    TEST_ASSERT_FALSE(strcmp(clients[0].client_name, clients[1].client_name) == 0);

    // Both clients' API tokens are valid simultaneously
    TEST_ASSERT_TRUE(auth_manager_verify_token(token1));
    TEST_ASSERT_TRUE(auth_manager_verify_token(token2));

    // Delete Client 1 by its unique name -> token1 is immediately revoked, token2 stays valid
    char deleted_name[CONFIG_STORE_CLIENT_NAME_MAX_LEN];
    strncpy(deleted_name, clients[0].client_name, sizeof(deleted_name) - 1);
    TEST_ASSERT_EQUAL_INT(ESP_OK, auth_manager_delete_paired_client(deleted_name));

    TEST_ASSERT_FALSE(auth_manager_verify_token(token1));
    TEST_ASSERT_TRUE(auth_manager_verify_token(token2));

    TEST_ASSERT_EQUAL_INT(ESP_OK, auth_manager_get_paired_clients(clients, &count));
    TEST_ASSERT_EQUAL_UINT8(1, count);

    // Deleting a non-existent client returns ESP_ERR_NOT_FOUND
    TEST_ASSERT_EQUAL_INT(ESP_ERR_NOT_FOUND, auth_manager_delete_paired_client(deleted_name));

    // Delete remaining client
    TEST_ASSERT_EQUAL_INT(ESP_OK, auth_manager_delete_paired_client(clients[1].client_name));
    TEST_ASSERT_FALSE(auth_manager_verify_token(token2));
    TEST_ASSERT_EQUAL_INT(ESP_OK, auth_manager_get_paired_clients(clients, &count));
    TEST_ASSERT_EQUAL_UINT8(0, count);
}

void test_auth_shared_mqtt_topic_key_rotation_and_claim_ex(void) {
    auth_manager_set_test_credentials(NULL, NULL, false);
    s_mock_time_ms = 10000;

    // 1. Pair Client 1 via auth_manager_claim_pin_ex -> gets unique name, 67-char bl_ token, and tk_ key
    char token1[CONFIG_STORE_TOKEN_MAX_LEN] = {0};
    char tk1[CONFIG_STORE_TOPIC_KEY_MAX_LEN] = {0};
    char assigned1[CONFIG_STORE_CLIENT_NAME_MAX_LEN] = {0};
    TEST_ASSERT_EQUAL_INT(ESP_OK, auth_manager_start_pairing(NULL, NULL));
    TEST_ASSERT_EQUAL_INT(ESP_OK, auth_manager_claim_pin_ex(NULL, "HomeAssistant", token1, tk1, assigned1));
    TEST_ASSERT_EQUAL_INT(0, strncmp(assigned1, "HomeAssistant-", 14));
    TEST_ASSERT_EQUAL_UINT32(67, strlen(token1)); // "bl_" + 64 hex chars
    TEST_ASSERT_EQUAL_INT(0, strncmp(tk1, "tk_", 3));

    // Verify single-claim lockout immediately closed window in status
    bool win_open = true;
    TEST_ASSERT_EQUAL_INT(ESP_OK, auth_manager_get_status(&win_open, NULL, NULL, NULL, NULL));
    TEST_ASSERT_FALSE(win_open);

    // 2. Pair Client 2 in a new window -> shares gateway mqtt_topic_key so Client 1 MQTT stays intact
    char token2[CONFIG_STORE_TOKEN_MAX_LEN] = {0};
    char tk2[CONFIG_STORE_TOPIC_KEY_MAX_LEN] = {0};
    char assigned2[CONFIG_STORE_CLIENT_NAME_MAX_LEN] = {0};
    TEST_ASSERT_EQUAL_INT(ESP_OK, auth_manager_start_pairing(NULL, NULL));
    TEST_ASSERT_EQUAL_INT(ESP_OK, auth_manager_claim_pin_ex(NULL, "Brewfather", token2, tk2, assigned2));
    TEST_ASSERT_EQUAL_INT(0, strncmp(assigned2, "Brewfather-", 11));
    TEST_ASSERT_EQUAL_STRING(tk1, tk2);
    TEST_ASSERT_FALSE(strcmp(token1, token2) == 0);

    // 3. Delete all clients -> next pairing rotates mqtt_topic_key
    TEST_ASSERT_EQUAL_INT(ESP_OK, auth_manager_delete_paired_client(NULL));
    char token3[CONFIG_STORE_TOKEN_MAX_LEN] = {0};
    char tk3[CONFIG_STORE_TOPIC_KEY_MAX_LEN] = {0};
    char assigned3[CONFIG_STORE_CLIENT_NAME_MAX_LEN] = {0};
    TEST_ASSERT_EQUAL_INT(ESP_OK, auth_manager_start_pairing(NULL, NULL));
    TEST_ASSERT_EQUAL_INT(ESP_OK, auth_manager_claim_pin_ex(NULL, "FreshClient", token3, tk3, assigned3));
    TEST_ASSERT_FALSE(strcmp(tk1, tk3) == 0);

    // 4. Discovery beacon supports non-default port and rejects after 60s expiry
    char beacon[384] = {0};
    TEST_ASSERT_EQUAL_INT(ESP_OK, auth_manager_start_pairing(NULL, NULL));
    TEST_ASSERT_EQUAL_INT(ESP_OK, auth_manager_format_discovery_beacon("C44F331A8B20", "192.168.1.50", 8080, beacon, sizeof(beacon)));
    TEST_ASSERT_NOT_NULL(strstr(beacon, "\"claim_url\":\"http://192.168.1.50:8080/api/pair/claim\""));
    TEST_ASSERT_NOT_NULL(strstr(beacon, "\"ws_url\":\"ws://192.168.1.50:8080/ws\""));

    // Advance mock clock past 60s window -> beacon and claim must fail
    s_mock_time_ms += (AUTH_PAIRING_WINDOW_SEC * 1000UL) + 500UL;
    TEST_ASSERT_EQUAL_INT(ESP_ERR_INVALID_STATE, auth_manager_format_discovery_beacon("C44F331A8B20", "192.168.1.50", 80, beacon, sizeof(beacon)));
    TEST_ASSERT_EQUAL_INT(ESP_ERR_INVALID_STATE, auth_manager_claim_pin_ex(NULL, "LateClient", token3, tk3, assigned3));
}

// =============================================================================
// Multi-Equipment Manager & Fail-Fast Recipe Upload Tests
// =============================================================================
static ble_outbound_cmd_packet_t s_captured_pkts[32];
static uint16_t s_captured_pkt_count = 0;

static esp_err_t mock_enqueue_ble_pkt(const ble_outbound_cmd_packet_t *pkt) {
    if (s_captured_pkt_count >= 32) {
        return ESP_ERR_NO_MEM;
    }
    s_captured_pkts[s_captured_pkt_count++] = *pkt;
    return ESP_OK;
}

void test_equipment_manager_fail_fast_when_disconnected(void) {
    TEST_ASSERT_EQUAL_INT(ESP_OK, equipment_manager_init(NULL));
    equipment_manager_set_enqueue_override(mock_enqueue_ble_pkt);
    s_captured_pkt_count = 0;

    g30_recipe_t recipe;
    memset(&recipe, 0, sizeof(recipe));
    strncpy(recipe.name, "Offline IPA", sizeof(recipe.name) - 1);
    recipe.boil_time_min = 60;
    recipe.mash_step_count = 1;
    recipe.mash_steps[0].temp_c = 65.0f;
    recipe.mash_steps[0].duration_min = 60;

    uint8_t resolved_mac[6] = {0};
    // No BLE device connected -> must fail fast with ESP_ERR_NOT_FOUND and queue 0 packets
    esp_err_t err = equipment_manager_dispatch_recipe(NULL, EQUIPMENT_TYPE_BOILER, "req-offline", &recipe, resolved_mac);
    TEST_ASSERT_EQUAL_INT(ESP_ERR_NOT_FOUND, err);
    TEST_ASSERT_EQUAL_UINT16(0, s_captured_pkt_count);
}

void test_equipment_manager_multi_device_recipe_dispatch(void) {
    TEST_ASSERT_EQUAL_INT(ESP_OK, equipment_manager_init(NULL));
    equipment_manager_set_enqueue_override(mock_enqueue_ble_pkt);

    // Connect 1 Boiler (Grainfather G30) and 1 Fermenter simultaneously
    uint8_t g30_mac[6] = {0xC4, 0x4F, 0x33, 0x1A, 0x8B, 0x22};
    TEST_ASSERT_EQUAL_INT(ESP_OK, equipment_manager_on_peer_event(
        g30_mac, true, EQUIPMENT_TYPE_BOILER, "Grainfather G30", 1, -58));

    uint8_t ferm_mac[6] = {0xAA, 0xBB, 0xCC, 0x11, 0x22, 0x33};
    TEST_ASSERT_EQUAL_INT(ESP_OK, equipment_manager_on_peer_event(
        ferm_mac, true, EQUIPMENT_TYPE_FERMENTER, "Generic BLE Fermenter", 2, -64));

    // 1. Dispatch Boiler Recipe (2 mash steps, 2 boil additions -> 4 + 2 + 2 = 8 BLE packets)
    s_captured_pkt_count = 0;
    g30_recipe_t recipe;
    memset(&recipe, 0, sizeof(recipe));
    strncpy(recipe.name, "West Coast IPA", sizeof(recipe.name) - 1);
    recipe.boil_time_min = 60;
    recipe.mash_water_l = 16.5f;
    recipe.sparge_water_l = 13.5f;
    recipe.mash_step_count = 2;
    recipe.mash_steps[0].temp_c = 65.0f;
    recipe.mash_steps[0].duration_min = 60;
    recipe.mash_steps[1].temp_c = 75.0f;
    recipe.mash_steps[1].duration_min = 10;
    recipe.boil_addition_count = 2;
    recipe.boil_additions_min[0] = 60;
    recipe.boil_additions_min[1] = 15;
    recipe.fermentation_step_count = 1;
    recipe.fermentation_steps[0].temp_c = 19.5f;
    recipe.fermentation_steps[0].duration_hours = 240;
    recipe.target_og_sg = 1.062f;

    uint8_t resolved_mac[6] = {0};
    TEST_ASSERT_EQUAL_INT(ESP_OK, equipment_manager_dispatch_recipe(g30_mac, EQUIPMENT_TYPE_BOILER, "req-g30-1", &recipe, resolved_mac));
    TEST_ASSERT_EQUAL_UINT16(8, s_captured_pkt_count);
    TEST_ASSERT_EQUAL_UINT16(1, s_captured_pkts[0].seq_idx);
    TEST_ASSERT_EQUAL_UINT16(8, s_captured_pkts[0].seq_total);
    TEST_ASSERT_EQUAL_UINT16(8, s_captured_pkts[7].seq_idx);
    TEST_ASSERT_EQUAL_UINT16(8, s_captured_pkts[7].seq_total);
    TEST_ASSERT_EQUAL_STRING("req-g30-1", s_captured_pkts[7].req_id);

    // 2. Dispatch Fermenter Profile to the connected Fermenter
    s_captured_pkt_count = 0;
    TEST_ASSERT_EQUAL_INT(ESP_OK, equipment_manager_dispatch_recipe(ferm_mac, EQUIPMENT_TYPE_FERMENTER, "req-ferm-1", &recipe, resolved_mac));
    TEST_ASSERT_EQUAL_UINT16(1, s_captured_pkt_count);
    TEST_ASSERT_EQUAL_STRING("F1:19.5:240", s_captured_pkts[0].cmd_bytes);

    // 3. List paired/connected Bluetooth devices as JSON without needing MACs
    char eq_list_json[1024] = {0};
    TEST_ASSERT_EQUAL_INT(ESP_OK, equipment_manager_format_equipment_list_json("C44F331A8B20", "req-list-1", eq_list_json, sizeof(eq_list_json)));
    TEST_ASSERT_NOT_NULL(strstr(eq_list_json, "\"event\":\"equipment_list\""));
    TEST_ASSERT_NOT_NULL(strstr(eq_list_json, "\"req_id\":\"req-list-1\""));
    TEST_ASSERT_NOT_NULL(strstr(eq_list_json, "\"count\":2"));
    TEST_ASSERT_NOT_NULL(strstr(eq_list_json, "\"slot\":1"));
    TEST_ASSERT_NOT_NULL(strstr(eq_list_json, "\"name\":\"Grainfather G30\""));
    TEST_ASSERT_NOT_NULL(strstr(eq_list_json, "\"slot\":2"));
    TEST_ASSERT_NOT_NULL(strstr(eq_list_json, "\"name\":\"Generic BLE Fermenter\""));

    // 4. Target equipment by 1-based slot index (slot 2 -> Fermenter) without knowing MAC address
    s_captured_pkt_count = 0;
    memset(resolved_mac, 0, sizeof(resolved_mac));
    TEST_ASSERT_EQUAL_INT(ESP_OK, equipment_manager_dispatch_recipe_to_slot(2, NULL, EQUIPMENT_TYPE_UNKNOWN, "req-slot-2", &recipe, resolved_mac));
    TEST_ASSERT_EQUAL_UINT16(1, s_captured_pkt_count);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(ferm_mac, resolved_mac, 6);

    // 5. Disconnect G30 and verify subsequent upload fails fast with ESP_ERR_NOT_FOUND
    TEST_ASSERT_EQUAL_INT(ESP_OK, equipment_manager_on_peer_event(
        g30_mac, false, EQUIPMENT_TYPE_BOILER, "Grainfather G30", 1, -58));
    TEST_ASSERT_EQUAL_INT(ESP_ERR_NOT_FOUND, equipment_manager_dispatch_recipe(g30_mac, EQUIPMENT_TYPE_BOILER, "req-g30-2", &recipe, resolved_mac));
    TEST_ASSERT_EQUAL_INT(ESP_ERR_NOT_FOUND, equipment_manager_dispatch_recipe_to_slot(1, NULL, EQUIPMENT_TYPE_BOILER, "req-slot-1-offline", &recipe, resolved_mac));
}

void test_equipment_manager_unique_names_and_power_cycle_persistence(void) {
    TEST_ASSERT_EQUAL_INT(ESP_OK, equipment_manager_init(NULL));
    equipment_manager_set_enqueue_override(mock_enqueue_ble_pkt);

    // Pair three identical "Grainfather G30" boilers with different MAC addresses
    uint8_t g30_mac_1[6] = {0xC4, 0x4F, 0x33, 0x1A, 0x8B, 0x22};
    uint8_t g30_mac_2[6] = {0xC4, 0x4F, 0x33, 0x1A, 0x8B, 0x23};
    uint8_t g30_mac_3[6] = {0xC4, 0x4F, 0x33, 0x1A, 0x8B, 0x24};

    TEST_ASSERT_EQUAL_INT(ESP_OK, equipment_manager_on_peer_event(
        g30_mac_1, true, EQUIPMENT_TYPE_BOILER, "Grainfather G30", 1, -55));
    TEST_ASSERT_EQUAL_INT(ESP_OK, equipment_manager_on_peer_event(
        g30_mac_2, true, EQUIPMENT_TYPE_BOILER, "Grainfather G30", 2, -62));
    TEST_ASSERT_EQUAL_INT(ESP_OK, equipment_manager_on_peer_event(
        g30_mac_3, true, EQUIPMENT_TYPE_BOILER, "Grainfather G30", 3, -65));

    equipment_slot_t slot1, slot2, slot3;
    TEST_ASSERT_EQUAL_INT(ESP_OK, equipment_manager_get_slot(0, &slot1));
    TEST_ASSERT_EQUAL_INT(ESP_OK, equipment_manager_get_slot(1, &slot2));
    TEST_ASSERT_EQUAL_INT(ESP_OK, equipment_manager_get_slot(2, &slot3));

    // Verify names are guaranteed unique across all paired slots with incrementing numbers
    TEST_ASSERT_EQUAL_STRING("Grainfather G30", slot1.name);
    TEST_ASSERT_EQUAL_STRING("Grainfather G30 2", slot2.name);
    TEST_ASSERT_EQUAL_STRING("Grainfather G30 3", slot3.name);
    TEST_ASSERT_TRUE(slot1.paired);
    TEST_ASSERT_TRUE(slot2.paired);
    TEST_ASSERT_TRUE(slot3.paired);

    // Verify targeting the second boiler specifically by its unique target_name
    s_captured_pkt_count = 0;
    g30_command_t cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.action = G30_CMD_ACTION_SET_PUMP;
    cmd.params.pump_state = true;
    strncpy(cmd.target_name, "Grainfather G30 2", sizeof(cmd.target_name) - 1);

    uint8_t resolved_mac[6] = {0};
    TEST_ASSERT_EQUAL_INT(ESP_OK, equipment_manager_dispatch_command(&cmd, resolved_mac));
    TEST_ASSERT_EQUAL_UINT16(1, s_captured_pkt_count);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(g30_mac_2, resolved_mac, 6);

    // Simulate power-cycling Boiler 2 (disconnect -> stays in paired list with connected: false, then reconnects to same slot & unique name)
    TEST_ASSERT_EQUAL_INT(ESP_OK, equipment_manager_on_peer_event(
        g30_mac_2, false, EQUIPMENT_TYPE_BOILER, "Grainfather G30", 2, -62));

    char eq_list_json[1024] = {0};
    TEST_ASSERT_EQUAL_INT(ESP_OK, equipment_manager_format_equipment_list_json("C44F331A8B20", NULL, eq_list_json, sizeof(eq_list_json)));
    TEST_ASSERT_NOT_NULL(strstr(eq_list_json, "\"count\":3"));
    TEST_ASSERT_NOT_NULL(strstr(eq_list_json, "\"slot\":2,\"paired\":true,\"connected\":false,\"name\":\"Grainfather G30 2\""));

    // Power Boiler 2 back on -> reconnects into slot 2 and retains its unique name
    TEST_ASSERT_EQUAL_INT(ESP_OK, equipment_manager_on_peer_event(
        g30_mac_2, true, EQUIPMENT_TYPE_BOILER, "Grainfather G30", 5, -59));
    TEST_ASSERT_EQUAL_INT(ESP_OK, equipment_manager_get_slot(1, &slot2));
    TEST_ASSERT_TRUE(slot2.connected);
    TEST_ASSERT_TRUE(slot2.paired);
    TEST_ASSERT_EQUAL_STRING("Grainfather G30 2", slot2.name);

    // Explicit unpair removes it from the slot
    TEST_ASSERT_EQUAL_INT(ESP_OK, equipment_manager_unpair_device(g30_mac_2));
    TEST_ASSERT_EQUAL_INT(ESP_OK, equipment_manager_get_slot(1, &slot2));
    TEST_ASSERT_FALSE(slot2.paired);
    TEST_ASSERT_FALSE(slot2.connected);
}

// =============================================================================
// Firmware OTA Verification, SemVer & Release JSON Tests
// =============================================================================

static size_t build_synthetic_esp32_image(uint8_t *buf, size_t buf_cap,
                                          const char *version, const char *project_name,
                                          uint16_t chip_id, bool append_hash) {
    const size_t seg_len = 256U;
    const size_t raw_end = 24U + 8U + seg_len; // 288
    const size_t checksum_idx = ((raw_end + 16U) & ~(size_t)15U) - 1U; // 303
    const size_t img_end = checksum_idx + 1U; // 304
    const size_t total_len = img_end + (append_hash ? 32U : 0U);
    if (buf_cap < total_len) {
        return 0;
    }

    memset(buf, 0, total_len);
    buf[0] = OTA_ESP_IMAGE_MAGIC;
    buf[1] = 1U; // 1 segment
    buf[12] = (uint8_t)(chip_id & 0xFFU);
    buf[13] = (uint8_t)((chip_id >> 8) & 0xFFU);
    buf[23] = append_hash ? 1U : 0U;

    // Segment 0 header (load_addr = 0x3F400020, data_len = 256)
    buf[24] = 0x20U; buf[25] = 0x00U; buf[26] = 0x40U; buf[27] = 0x3FU;
    buf[28] = (uint8_t)(seg_len & 0xFFU);
    buf[29] = (uint8_t)((seg_len >> 8) & 0xFFU);

    // esp_app_desc_t at offset 32 (magic 0xABCD5432 LE)
    buf[32] = 0x32U; buf[33] = 0x54U; buf[34] = 0xCDU; buf[35] = 0xABU;
    if (version) {
        strncpy((char *)(buf + 48), version, 31);
    }
    if (project_name) {
        strncpy((char *)(buf + 80), project_name, 31);
    }
    strncpy((char *)(buf + 112), "12:34:56", 15);
    strncpy((char *)(buf + 128), "Nov 14 2026", 15);
    strncpy((char *)(buf + 144), "6.1.0", 31);

    uint8_t xor_sum = 0xEFU;
    for (size_t i = 32; i < 32 + seg_len; i++) {
        xor_sum ^= buf[i];
    }
    buf[checksum_idx] = xor_sum;

    if (append_hash) {
        ota_compute_sha256(buf, img_end, buf + img_end);
    }
    return total_len;
}

void test_ota_semver_comparison_and_prereleases(void) {
    char norm[OTA_VERSION_MAX_LEN] = {0};
    TEST_ASSERT_EQUAL_INT(ESP_OK, ota_normalize_version(" v0.2.0 \n", norm, sizeof(norm)));
    TEST_ASSERT_EQUAL_STRING("0.2.0", norm);
    TEST_ASSERT_NOT_EQUAL(ESP_OK, ota_normalize_version("invalid", norm, sizeof(norm)));

    TEST_ASSERT_EQUAL_INT(0, ota_compare_versions("v0.2.0", "0.2.0"));
    TEST_ASSERT_EQUAL_INT(0, ota_compare_versions("0.2.0+build99", "0.2.0"));
    TEST_ASSERT_EQUAL_INT(-1, ota_compare_versions("0.2.0", "0.2.1"));
    TEST_ASSERT_EQUAL_INT(1, ota_compare_versions("0.2.10", "0.2.2"));
    TEST_ASSERT_EQUAL_INT(-1, ota_compare_versions("0.3.0-alpha.1", "0.3.0-beta.2"));
    TEST_ASSERT_EQUAL_INT(-1, ota_compare_versions("0.3.0-rc.2", "0.3.0-rc.10"));
    TEST_ASSERT_EQUAL_INT(-1, ota_compare_versions("0.3.0-rc.1", "0.3.0"));
    TEST_ASSERT_TRUE(ota_is_newer_version("v0.3.0", "0.2.0"));
    TEST_ASSERT_FALSE(ota_is_newer_version("v0.2.0", "0.2.0"));
    TEST_ASSERT_FALSE(ota_is_newer_version("0.3.0-rc.1", "0.3.0"));
}

void test_ota_verify_valid_firmware_bin_header_and_integrity(void) {
    uint8_t img[512];
    size_t img_len = build_synthetic_esp32_image(img, sizeof(img), "0.2.5", "BrewLink",
                                                 OTA_CHIP_ID_ESP32, true);
    TEST_ASSERT_GREATER_OR_EQUAL(OTA_MIN_IMAGE_HEADER_SIZE + 32U, img_len);

    ota_image_info_t info;
    TEST_ASSERT_EQUAL_INT(ESP_OK, ota_verify_full_image_integrity(img, img_len, &info));
    TEST_ASSERT_TRUE(info.valid);
    TEST_ASSERT_EQUAL_INT(OTA_FORMAT_FIRMWARE_BIN, info.format);
    TEST_ASSERT_EQUAL_UINT32(0U, (uint32_t)info.app_offset);
    TEST_ASSERT_EQUAL_UINT32((uint32_t)img_len, (uint32_t)info.app_size);
    TEST_ASSERT_EQUAL_STRING("0.2.5", info.version);
    TEST_ASSERT_EQUAL_STRING("BrewLink", info.project_name);
    TEST_ASSERT_EQUAL_STRING("6.1.0", info.idf_ver);

    // Corrupt a payload byte inside esp_app_desc_t time field -> XOR checksum mismatch
    img[115] ^= 0x01U;
    TEST_ASSERT_EQUAL_INT(ESP_ERR_INVALID_RESPONSE, ota_verify_full_image_integrity(img, img_len, &info));
    TEST_ASSERT_FALSE(info.valid);

    // Fix XOR checksum while leaving SHA-256 stale -> trailing SHA-256 mismatch
    img[303] ^= 0x01U;
    TEST_ASSERT_EQUAL_INT(ESP_ERR_INVALID_RESPONSE, ota_verify_full_image_integrity(img, img_len, &info));
    TEST_ASSERT_FALSE(info.valid);
}

void test_ota_verify_merged_factory_bin_extraction(void) {
    const size_t cap = OTA_FACTORY_APP_OFFSET + 512U;
    uint8_t *factory_img = (uint8_t *)malloc(cap);
    TEST_ASSERT_NOT_NULL(factory_img);
    memset(factory_img, 0xFF, cap);

    // Stamp realistic factory markers (bootloader @ 0x1000, partitions @ 0x8000)
    factory_img[OTA_FACTORY_BOOTLOADER_OFF] = OTA_ESP_IMAGE_MAGIC;
    factory_img[OTA_FACTORY_PARTITIONS_OFF] = 0xAAU;
    factory_img[OTA_FACTORY_PARTITIONS_OFF + 1] = 0x50U;

    size_t app_len = build_synthetic_esp32_image(factory_img + OTA_FACTORY_APP_OFFSET, 512U,
                                                 "0.3.0", "BrewLink", OTA_CHIP_ID_ESP32, true);
    TEST_ASSERT_GREATER_THAN(OTA_MIN_IMAGE_HEADER_SIZE, app_len);

    ota_image_info_t info;
    TEST_ASSERT_EQUAL_INT(ESP_OK, ota_verify_full_image_integrity(
        factory_img, OTA_FACTORY_APP_OFFSET + app_len, &info));
    TEST_ASSERT_TRUE(info.valid);
    TEST_ASSERT_EQUAL_INT(OTA_FORMAT_FACTORY_BIN, info.format);
    TEST_ASSERT_EQUAL_UINT32(OTA_FACTORY_APP_OFFSET, (uint32_t)info.app_offset);
    TEST_ASSERT_EQUAL_UINT32((uint32_t)app_len, (uint32_t)info.app_size);
    TEST_ASSERT_EQUAL_STRING("0.3.0", info.version);

    free(factory_img);
}

void test_ota_rejects_invalid_and_wrong_release_files(void) {
    ota_image_info_t info;

    // 1. ELF executable (-firmware.elf)
    const uint8_t elf_buf[64] = {0x7F, 'E', 'L', 'F', 0x01, 0x01};
    TEST_ASSERT_EQUAL_INT(ESP_ERR_NOT_SUPPORTED, ota_verify_firmware_header(elf_buf, sizeof(elf_buf), &info));
    TEST_ASSERT_EQUAL_INT(OTA_FORMAT_ELF, info.format);
    TEST_ASSERT_FALSE(info.valid);

    // 2. ZIP release bundle (.zip)
    const uint8_t zip_buf[64] = {'P', 'K', 0x03, 0x04, 0x14, 0x00};
    TEST_ASSERT_EQUAL_INT(ESP_ERR_NOT_SUPPORTED, ota_verify_firmware_header(zip_buf, sizeof(zip_buf), &info));
    TEST_ASSERT_EQUAL_INT(OTA_FORMAT_ZIP, info.format);

    // 3. Partition table binary (-partitions.bin)
    uint8_t part_buf[64];
    memset(part_buf, 0, sizeof(part_buf));
    part_buf[0] = 0xAAU;
    part_buf[1] = 0x50U;
    TEST_ASSERT_EQUAL_INT(ESP_ERR_NOT_SUPPORTED, ota_verify_firmware_header(part_buf, sizeof(part_buf), &info));
    TEST_ASSERT_EQUAL_INT(OTA_FORMAT_PARTITIONS_BIN, info.format);

    // 4. Bootloader binary (-bootloader.bin: 0xE9 magic at 0, no esp_app_desc magic at offset 32)
    uint8_t boot_buf[OTA_MIN_IMAGE_HEADER_SIZE];
    memset(boot_buf, 0, sizeof(boot_buf));
    boot_buf[0] = OTA_ESP_IMAGE_MAGIC;
    boot_buf[1] = 2U;
    TEST_ASSERT_EQUAL_INT(ESP_ERR_NOT_SUPPORTED, ota_verify_firmware_header(boot_buf, sizeof(boot_buf), &info));
    TEST_ASSERT_EQUAL_INT(OTA_FORMAT_BOOTLOADER_BIN, info.format);

    // 5. Foreign ESP32 application binary (wrong project_name)
    uint8_t foreign_img[512];
    size_t flen = build_synthetic_esp32_image(foreign_img, sizeof(foreign_img), "1.0.0", "OtherApp",
                                              OTA_CHIP_ID_ESP32, true);
    TEST_ASSERT_EQUAL_INT(ESP_ERR_NOT_SUPPORTED, ota_verify_firmware_header(foreign_img, flen, &info));
    TEST_ASSERT_EQUAL_INT(OTA_FORMAT_OTHER_ESP_IMAGE, info.format);

    // 6. Wrong chip target (ESP32-S3 chip_id = 0x0009)
    flen = build_synthetic_esp32_image(foreign_img, sizeof(foreign_img), "0.3.0", "BrewLink", 0x0009U, true);
    TEST_ASSERT_EQUAL_INT(ESP_ERR_NOT_SUPPORTED, ota_verify_firmware_header(foreign_img, flen, &info));
    TEST_ASSERT_EQUAL_INT(OTA_FORMAT_OTHER_ESP_IMAGE, info.format);

    // 7. Random / unknown binary
    const uint8_t garbage[64] = {0x12, 0x34, 0x56, 0x78};
    TEST_ASSERT_EQUAL_INT(ESP_ERR_INVALID_ARG, ota_verify_firmware_header(garbage, sizeof(garbage), &info));
    TEST_ASSERT_EQUAL_INT(OTA_FORMAT_UNKNOWN, info.format);
}

void test_ota_parse_github_release_json(void) {
    const char *release_json =
        "{"
        "\"url\":\"https://api.github.com/repos/JakeMannen/BrewLink/releases/1\","
        "\"author\":{\"login\":\"JakeMannen\",\"name\":\"Should Not Override Release Name\"},"
        "\"tag_name\":\"v0.3.0\","
        "\"name\":\"BrewLink v0.3.0 Release\","
        "\"prerelease\":false,"
        "\"published_at\":\"2026-11-14T18:00:00Z\","
        "\"html_url\":\"https://github.com/JakeMannen/BrewLink/releases/tag/v0.3.0\","
        "\"body\":\"## Highlights\\nAdded Web UI OTA updates\","
        "\"assets\":["
        "  {\"name\":\"brewlink-esp32dev-v0.3.0-bootloader.bin\",\"size\":26000,\"browser_download_url\":\"https://github.com/JakeMannen/BrewLink/releases/download/v0.3.0/bootloader.bin\"},"
        "  {\"name\":\"brewlink-esp32dev-v0.3.0-factory.bin\",\"size\":1380000,\"browser_download_url\":\"https://github.com/JakeMannen/BrewLink/releases/download/v0.3.0/factory.bin\"},"
        "  {\"name\":\"brewlink-esp32dev-v0.3.0-firmware.bin\",\"size\":1310720,\"browser_download_url\":\"https://github.com/JakeMannen/BrewLink/releases/download/v0.3.0/firmware.bin\"},"
        "  {\"name\":\"brewlink-esp32dev-v0.3.0-firmware.bin.sig\",\"size\":72,\"browser_download_url\":\"https://github.com/JakeMannen/BrewLink/releases/download/v0.3.0/firmware.bin.sig\"},"
        "  {\"name\":\"SHA256SUMS.txt\",\"size\":512,\"browser_download_url\":\"https://github.com/JakeMannen/BrewLink/releases/download/v0.3.0/SHA256SUMS.txt\"},"
        "  {\"name\":\"brewlink-esp32dev-v0.3.0-firmware.elf\",\"size\":8900000,\"browser_download_url\":\"https://github.com/JakeMannen/BrewLink/releases/download/v0.3.0/firmware.elf\"},"
        "  {\"name\":\"brewlink-esp32dev-v0.3.0.zip\",\"size\":2400000,\"browser_download_url\":\"https://github.com/JakeMannen/BrewLink/releases/download/v0.3.0/bundle.zip\"}"
        "]"
        "}";

    ota_release_info_t rel;
    TEST_ASSERT_EQUAL_INT(ESP_OK, ota_parse_github_release_json(release_json, "0.2.0", &rel));
    TEST_ASSERT_TRUE(rel.available);
    TEST_ASSERT_TRUE(rel.update_available);
    TEST_ASSERT_FALSE(rel.prerelease);
    TEST_ASSERT_EQUAL_STRING("v0.3.0", rel.tag_name);
    TEST_ASSERT_EQUAL_STRING("0.3.0", rel.version);
    TEST_ASSERT_EQUAL_STRING("BrewLink v0.3.0 Release", rel.release_name);
    TEST_ASSERT_EQUAL_STRING("brewlink-esp32dev-v0.3.0-firmware.bin", rel.asset_name);
    TEST_ASSERT_EQUAL_STRING("https://github.com/JakeMannen/BrewLink/releases/download/v0.3.0/firmware.bin", rel.download_url);
    TEST_ASSERT_EQUAL_STRING("https://github.com/JakeMannen/BrewLink/releases/download/v0.3.0/firmware.bin.sig", rel.sig_download_url);
    TEST_ASSERT_EQUAL_STRING("https://github.com/JakeMannen/BrewLink/releases/download/v0.3.0/SHA256SUMS.txt", rel.sha256sums_url);
    TEST_ASSERT_EQUAL_UINT32(1310720U, (uint32_t)rel.asset_size);

    // Same running version -> update_available is false
    TEST_ASSERT_EQUAL_INT(ESP_OK, ota_parse_github_release_json(release_json, "0.3.0", &rel));
    TEST_ASSERT_TRUE(rel.available);
    TEST_ASSERT_FALSE(rel.update_available);

    // Fallback to -factory.bin if -firmware.bin is omitted
    const char *factory_only_json =
        "{\"tag_name\":\"v0.4.0\",\"assets\":["
        "{\"name\":\"brewlink-esp32dev-v0.4.0.zip\",\"size\":100,\"browser_download_url\":\"https://github.com/JakeMannen/BrewLink/releases/download/v0.4.0/b.zip\"},"
        "{\"name\":\"brewlink-esp32dev-v0.4.0-factory.bin\",\"size\":1400000,\"browser_download_url\":\"https://github.com/JakeMannen/BrewLink/releases/download/v0.4.0/factory.bin\"}"
        "]}";
    TEST_ASSERT_EQUAL_INT(ESP_OK, ota_parse_github_release_json(factory_only_json, "0.3.0", &rel));
    TEST_ASSERT_EQUAL_STRING("brewlink-esp32dev-v0.4.0-factory.bin", rel.asset_name);
    TEST_ASSERT_TRUE(rel.update_available);
}

void test_ota_status_fields_and_async_check_api(void) {
    ota_status_t st;
    TEST_ASSERT_EQUAL_INT(ESP_OK, ota_manager_get_status(&st));
    TEST_ASSERT_EQUAL_INT(OTA_STATE_IDLE, st.state);
    TEST_ASSERT_FALSE(st.gateway_reachable);
    TEST_ASSERT_EQUAL_UINT32(0U, st.check_seq);
    TEST_ASSERT_EQUAL_STRING(BREWLINK_FIRMWARE_VERSION, st.current_version);
    TEST_ASSERT_EQUAL_INT(ESP_ERR_NOT_SUPPORTED, ota_manager_start_release_check(NULL));
}

void test_ota_url_allowlist_and_ssrf_blocking(void) {
    // Valid official API and download CDN URLs
    TEST_ASSERT_TRUE(ota_validate_github_url(BREWLINK_GITHUB_RELEASES_API_URL, true));
    TEST_ASSERT_TRUE(ota_validate_github_url("https://github.com/JakeMannen/BrewLink/releases/download/v0.3.0/fw.bin", false));
    TEST_ASSERT_TRUE(ota_validate_github_url("https://objects.githubusercontent.com/github-production-release-asset-2e65be/123?sig=abc", false));
    TEST_ASSERT_TRUE(ota_validate_github_url("https://release-assets.githubusercontent.com/asset/123", false));

    // Signed GitHub CDN redirect URLs routinely exceed 512 bytes (OTA_URL_MAX_LEN)
    char long_cdn_url[800];
    snprintf(long_cdn_url, sizeof(long_cdn_url),
             "https://release-assets.githubusercontent.com/github-production-release-asset-2e65be/123456?"
             "X-Amz-Algorithm=AWS4-HMAC-SHA256&X-Amz-Credential=AKIAI777777777777777%%2F20261211%%2Fus-east-1%%2Fs3%%2Faws4_request&"
             "X-Amz-Date=20261211T150000Z&X-Amz-Expires=300&X-Amz-Signature=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef&"
             "X-Amz-SignedHeaders=host&actor_id=0&key_id=0&repo_id=123456789&"
             "response-content-disposition=attachment%%3B%%20filename%%3Dbrewlink-esp32dev-v0.6.1-firmware.bin&"
             "response-content-type=application%%2Foctet-stream&extra_padding_param=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");
    TEST_ASSERT_GREATER_THAN_UINT32(OTA_URL_MAX_LEN, strlen(long_cdn_url));
    TEST_ASSERT_TRUE(ota_validate_github_url(long_cdn_url, false));

    // Reject URLs exceeding OTA_REDIRECT_URL_MAX_LEN
    char too_long_url[OTA_REDIRECT_URL_MAX_LEN + 16];
    const char *prefix = "https://release-assets.githubusercontent.com/asset/";
    size_t plen = strlen(prefix);
    memcpy(too_long_url, prefix, plen);
    memset(too_long_url + plen, 'a', sizeof(too_long_url) - plen - 1U);
    too_long_url[sizeof(too_long_url) - 1U] = '\0';
    TEST_ASSERT_FALSE(ota_validate_github_url(too_long_url, false));

    // Reject HTTP cleartext downgrade, SSRF, arbitrary hosts, userinfo, ports, traversal, javascript:
    TEST_ASSERT_FALSE(ota_validate_github_url("http://github.com/JakeMannen/BrewLink/releases/download/v0.3.0/fw.bin", false));
    TEST_ASSERT_FALSE(ota_validate_github_url("http://api.github.com/repos/JakeMannen/BrewLink/releases/latest", true));
    TEST_ASSERT_FALSE(ota_validate_github_url("https://192.168.1.1/evil.bin", false));
    TEST_ASSERT_FALSE(ota_validate_github_url("http://192.168.4.2/evil.bin", false));
    TEST_ASSERT_FALSE(ota_validate_github_url("https://attacker.example.com/fw.bin", false));
    TEST_ASSERT_FALSE(ota_validate_github_url("https://github.com/OtherUser/BrewLink/releases/download/v1.0.0/fw.bin", false));
    TEST_ASSERT_FALSE(ota_validate_github_url("https://api.github.com/repos/OtherUser/BrewLink/releases/latest", true));
    TEST_ASSERT_FALSE(ota_validate_github_url("https://github.com@attacker.com/JakeMannen/BrewLink/fw.bin", false));
    TEST_ASSERT_FALSE(ota_validate_github_url("https://github.com:8443/JakeMannen/BrewLink/fw.bin", false));
    TEST_ASSERT_FALSE(ota_validate_github_url("https://github.com/JakeMannen/BrewLink/../Other/fw.bin", false));
    TEST_ASSERT_FALSE(ota_validate_github_url("javascript:alert(1)", false));
}

void test_ota_parse_rejects_truncated_json_and_malicious_urls(void) {
    ota_release_info_t rel;
    // Truncated JSON without closing '}' must be rejected
    const char *trunc = "{\"tag_name\":\"v0.5.0\",\"name\":\"Truncated\"";
    TEST_ASSERT_EQUAL_INT(ESP_ERR_INVALID_RESPONSE, ota_parse_github_release_json(trunc, "0.2.0", &rel));

    // Malformed \u escape followed by quote must be rejected
    const char *bad_u = "{\"tag_name\":\"v0.5\\u\"0\"}";
    TEST_ASSERT_EQUAL_INT(ESP_ERR_INVALID_RESPONSE, ota_parse_github_release_json(bad_u, "0.2.0", &rel));

    // Malicious javascript: html_url and off-origin download URL must be stripped
    const char *poison =
        "{\"tag_name\":\"v0.5.0\",\"html_url\":\"javascript:alert(1)\","
        "\"assets\":[{\"name\":\"brewlink-esp32dev-v0.5.0-firmware.bin\",\"size\":1000,"
        "\"browser_download_url\":\"http://192.168.4.2/evil.bin\"}]}";
    TEST_ASSERT_EQUAL_INT(ESP_OK, ota_parse_github_release_json(poison, "0.2.0", &rel));
    TEST_ASSERT_EQUAL_STRING("", rel.html_url);
    TEST_ASSERT_EQUAL_STRING("", rel.download_url);
    TEST_ASSERT_FALSE(rel.available);
}

void test_ota_rejects_missing_sha256_hash_and_parses_sha256sums(void) {
    uint8_t img[512];
    size_t img_len = build_synthetic_esp32_image(img, sizeof(img), "0.3.0", "BrewLink",
                                                 OTA_CHIP_ID_ESP32, false);
    TEST_ASSERT_GREATER_THAN(OTA_MIN_IMAGE_HEADER_SIZE, img_len);
    ota_image_info_t info;
    TEST_ASSERT_EQUAL_INT(ESP_ERR_NOT_SUPPORTED, ota_verify_firmware_header(img, img_len, &info));

    const char *sums =
        "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef  brewlink-esp32dev-v0.3.0-factory.bin\n"
        "ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789 *brewlink-esp32dev-v0.3.0-firmware.bin\n";
    char hex_out[OTA_SHA256_HEX_LEN + 1] = {0};
    TEST_ASSERT_EQUAL_INT(ESP_OK, ota_parse_sha256sums(sums, "brewlink-esp32dev-v0.3.0-firmware.bin", hex_out));
    TEST_ASSERT_EQUAL_STRING("abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789", hex_out);
    TEST_ASSERT_EQUAL_INT(ESP_ERR_NOT_FOUND, ota_parse_sha256sums(sums, "nonexistent.bin", hex_out));
}

void test_auth_ota_unlock_window_lifecycle(void) {
    s_mock_time_ms = 5000;
    s_ota_unlocked = false;
    s_ota_unlock_expires_at_ms = 0;

    TEST_ASSERT_FALSE(auth_manager_is_ota_unlocked());

    uint32_t ttl = 0;
    TEST_ASSERT_EQUAL_INT(ESP_OK, auth_manager_unlock_ota(&ttl));
    TEST_ASSERT_EQUAL_UINT32(AUTH_OTA_UNLOCK_WINDOW_SEC, ttl);
    TEST_ASSERT_TRUE(auth_manager_is_ota_unlocked());

    bool unlocked = false;
    uint32_t rem = 0;
    s_mock_time_ms += 20000;
    TEST_ASSERT_EQUAL_INT(ESP_OK, auth_manager_get_ota_unlock_status(&unlocked, &rem));
    TEST_ASSERT_TRUE(unlocked);
    TEST_ASSERT_EQUAL_UINT32(AUTH_OTA_UNLOCK_WINDOW_SEC - 20, rem);

    // Advance past 120s window -> auto-locks
    s_mock_time_ms += (AUTH_OTA_UNLOCK_WINDOW_SEC * 1000UL);
    TEST_ASSERT_FALSE(auth_manager_is_ota_unlocked());
}

void test_g30_encode_boil_temp_commands(void) {
    char out[G30_COMMAND_LEN + 1];
    g30_command_t cmd;
    memset(&cmd, 0, sizeof(cmd));

    // Whole-degree boil temp (99.0C -> "E99                ")
    cmd.action = G30_CMD_ACTION_SET_BOIL_TEMP;
    cmd.params.boil_temp_c = 99.0f;
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_command(&cmd, out));
    TEST_ASSERT_EQUAL_UINT32(G30_COMMAND_LEN, strlen(out));
    TEST_ASSERT_EQUAL_STRING("E99                ", out);

    // Fractional boil temp (98.5C -> "E98.5              ")
    cmd.params.boil_temp_c = 98.5f;
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_command(&cmd, out));
    TEST_ASSERT_EQUAL_UINT32(G30_COMMAND_LEN, strlen(out));
    TEST_ASSERT_EQUAL_STRING("E98.5              ", out);

    // Out-of-range boil temps rejected
    cmd.params.boil_temp_c = 75.0f;
    TEST_ASSERT_EQUAL_INT(ESP_ERR_INVALID_ARG, g30_encode_command(&cmd, out));
    cmd.params.boil_temp_c = 110.0f;
    TEST_ASSERT_EQUAL_INT(ESP_ERR_INVALID_ARG, g30_encode_command(&cmd, out));

    // Query boil temp ("M                  ")
    cmd.action = G30_CMD_ACTION_QUERY_BOIL_TEMP;
    TEST_ASSERT_EQUAL_INT(ESP_OK, g30_encode_command(&cmd, out));
    TEST_ASSERT_EQUAL_UINT32(G30_COMMAND_LEN, strlen(out));
    TEST_ASSERT_EQUAL_STRING("M                  ", out);
}

void test_equipment_manager_boil_temp_dispatch_and_telemetry(void) {
    TEST_ASSERT_EQUAL_INT(ESP_OK, equipment_manager_init(NULL));
    equipment_manager_set_enqueue_override(mock_enqueue_ble_pkt);
    s_captured_pkt_count = 0;

    uint8_t g30_mac[6] = {0xAA, 0xBB, 0xCC, 0x11, 0x22, 0x33};
    TEST_ASSERT_EQUAL_INT(ESP_OK, equipment_manager_on_peer_event(
        g30_mac, true, EQUIPMENT_TYPE_BOILER, "Grainfather G30 Connect", 1, -60));

    // Put G30 into auto_mode (active recipe) via Y notification
    const char *auto_y = "Y1,0,1,1,0,0,2,0";
    bool should_pub = false;
    char json_buf[512] = {0};
    TEST_ASSERT_EQUAL_INT(ESP_OK, equipment_manager_process_notification(
        g30_mac, -60, (const uint8_t *)auto_y, strlen(auto_y), 1000,
        &should_pub, json_buf, sizeof(json_buf)));
    TEST_ASSERT_TRUE(should_pub);

    // Setting boil temp during auto_mode MUST be allowed and enqueue E99 + follow-up M
    g30_command_t cmd;
    memset(&cmd, 0, sizeof(cmd));
    memcpy(cmd.target_mac, g30_mac, 6);
    cmd.action = G30_CMD_ACTION_SET_BOIL_TEMP;
    cmd.params.boil_temp_c = 99.0f;
    strncpy(cmd.req_id, "boil-99", sizeof(cmd.req_id) - 1);

    TEST_ASSERT_EQUAL_INT(ESP_OK, equipment_manager_dispatch_command(&cmd, NULL));
    TEST_ASSERT_EQUAL_UINT16(2, s_captured_pkt_count);
    TEST_ASSERT_EQUAL_STRING("E99                ", s_captured_pkts[0].cmd_bytes);
    TEST_ASSERT_EQUAL_UINT8(1, s_captured_pkts[0].seq_idx);
    TEST_ASSERT_EQUAL_UINT8(2, s_captured_pkts[0].seq_total);
    TEST_ASSERT_EQUAL_STRING("M                  ", s_captured_pkts[1].cmd_bytes);
    TEST_ASSERT_EQUAL_UINT8(2, s_captured_pkts[1].seq_idx);
    TEST_ASSERT_EQUAL_UINT8(2, s_captured_pkts[1].seq_total);

    // Receiving C99.0 notification immediately triggers telemetry publish even within throttle window
    const char *boil_c = "C99.0";
    should_pub = false;
    memset(json_buf, 0, sizeof(json_buf));
    TEST_ASSERT_EQUAL_INT(ESP_OK, equipment_manager_process_notification(
        g30_mac, -60, (const uint8_t *)boil_c, strlen(boil_c), 1100,
        &should_pub, json_buf, sizeof(json_buf)));
    TEST_ASSERT_TRUE(should_pub);
    TEST_ASSERT_NOT_NULL(strstr(json_buf, "\"boil_c\":99.0"));
}

// =============================================================================
// Test Runner Entrypoint
// =============================================================================
// Status LED Configuration, GPIO Safety, State Priority & Render Tests
// =============================================================================
void test_led_defaults_and_mode_string_conversion(void) {
    TEST_ASSERT_EQUAL_UINT8(LED_MODE_ONBOARD, LED_DEFAULT_MODE);
    TEST_ASSERT_EQUAL_INT8(13, LED_DEFAULT_ONBOARD_GPIO);
    TEST_ASSERT_EQUAL_UINT8(60, LED_DEFAULT_BRIGHTNESS_PCT);

    led_mode_t m = LED_MODE_DISABLED;
    TEST_ASSERT_TRUE(led_mode_from_str("disabled", &m));
    TEST_ASSERT_EQUAL_INT(LED_MODE_DISABLED, m);
    TEST_ASSERT_TRUE(led_mode_from_str("onboard", &m));
    TEST_ASSERT_EQUAL_INT(LED_MODE_ONBOARD, m);
    TEST_ASSERT_TRUE(led_mode_from_str("rgb_pwm", &m));
    TEST_ASSERT_EQUAL_INT(LED_MODE_RGB_PWM, m);
    TEST_ASSERT_TRUE(led_mode_from_str("ws2812", &m));
    TEST_ASSERT_EQUAL_INT(LED_MODE_RGB_WS2812, m);
    TEST_ASSERT_FALSE(led_mode_from_str("invalid_mode", &m));

    TEST_ASSERT_EQUAL_STRING("onboard", led_mode_to_str(LED_MODE_ONBOARD));
    TEST_ASSERT_EQUAL_STRING("rgb_pwm", led_mode_to_str(LED_MODE_RGB_PWM));
    TEST_ASSERT_EQUAL_STRING("ws2812", led_mode_to_str(LED_MODE_RGB_WS2812));
    TEST_ASSERT_EQUAL_STRING("grb", led_color_order_to_str(LED_COLOR_ORDER_GRB));
    TEST_ASSERT_EQUAL_STRING("rgb", led_color_order_to_str(LED_COLOR_ORDER_RGB));
}

void test_led_gpio_safety_and_config_validation(void) {
    // Safe ESP32 output pins must pass
    TEST_ASSERT_TRUE(led_validate_gpio(2));
    TEST_ASSERT_TRUE(led_validate_gpio(13));
    TEST_ASSERT_TRUE(led_validate_gpio(14));
    TEST_ASSERT_TRUE(led_validate_gpio(25));
    TEST_ASSERT_TRUE(led_validate_gpio(26));
    TEST_ASSERT_TRUE(led_validate_gpio(27));
    TEST_ASSERT_TRUE(led_validate_gpio(33));

    // Unsafe / reserved pins must be rejected
    TEST_ASSERT_FALSE(led_validate_gpio(-1));
    TEST_ASSERT_FALSE(led_validate_gpio(0));   // BOOT button
    TEST_ASSERT_FALSE(led_validate_gpio(1));   // UART0 TX
    TEST_ASSERT_FALSE(led_validate_gpio(3));   // UART0 RX
    for (int8_t flash_pin = 6; flash_pin <= 11; flash_pin++) {
        TEST_ASSERT_FALSE(led_validate_gpio(flash_pin));
    }
    for (int8_t in_only = 34; in_only <= 39; in_only++) {
        TEST_ASSERT_FALSE(led_validate_gpio(in_only));
    }
    TEST_ASSERT_FALSE(led_validate_gpio(40));

    char err[96] = {0};
    led_config_t cfg = {
        .mode = LED_MODE_ONBOARD,
        .pin_onboard = 13,
        .pin_r = 25,
        .pin_g = 26,
        .pin_b = 27,
        .pin_ws2812 = 14,
        .active_low = false,
        .color_order = LED_COLOR_ORDER_GRB,
        .brightness_pct = 60
    };
    TEST_ASSERT_EQUAL_INT(ESP_OK, led_validate_config(&cfg, err, sizeof(err)));

    // Reject unsafe onboard pin
    cfg.pin_onboard = 6;
    TEST_ASSERT_EQUAL_INT(ESP_ERR_INVALID_ARG, led_validate_config(&cfg, err, sizeof(err)));
    cfg.pin_onboard = 13;

    // Reject duplicate pins in RGB PWM mode
    cfg.mode = LED_MODE_RGB_PWM;
    TEST_ASSERT_EQUAL_INT(ESP_OK, led_validate_config(&cfg, err, sizeof(err)));
    cfg.pin_g = 25;
    TEST_ASSERT_EQUAL_INT(ESP_ERR_INVALID_ARG, led_validate_config(&cfg, err, sizeof(err)));
    cfg.pin_g = 26;

    // Reject brightness > 100
    cfg.brightness_pct = 101;
    TEST_ASSERT_EQUAL_INT(ESP_ERR_INVALID_ARG, led_validate_config(&cfg, err, sizeof(err)));
    cfg.brightness_pct = 60;

    // WS2812 validation
    cfg.mode = LED_MODE_RGB_WS2812;
    TEST_ASSERT_EQUAL_INT(ESP_OK, led_validate_config(&cfg, err, sizeof(err)));
    cfg.pin_ws2812 = 34;
    TEST_ASSERT_EQUAL_INT(ESP_ERR_INVALID_ARG, led_validate_config(&cfg, err, sizeof(err)));
}

void test_led_state_priority_resolution(void) {
    led_system_inputs_t in;
    memset(&in, 0, sizeof(in));

    // Booting before boot_complete
    TEST_ASSERT_EQUAL_INT(LED_STATE_BOOTING, led_resolve_state(&in));

    // Connected idle (Wi-Fi STA connected, 0 BLE peers, MQTT not configured)
    in.boot_complete = true;
    in.wifi_configured = true;
    in.wifi_sta_connected = true;
    TEST_ASSERT_EQUAL_INT(LED_STATE_CONNECTED_IDLE, led_resolve_state(&in));

    // Connected active (BLE peer connected)
    in.ble_connected_count = 1;
    TEST_ASSERT_EQUAL_INT(LED_STATE_CONNECTED_ACTIVE, led_resolve_state(&in));

    // MQTT configured but disconnected overrides connected_active
    in.mqtt_configured = true;
    in.mqtt_connected = false;
    TEST_ASSERT_EQUAL_INT(LED_STATE_MQTT_DEGRADED, led_resolve_state(&in));
    in.mqtt_connected = true;
    TEST_ASSERT_EQUAL_INT(LED_STATE_CONNECTED_ACTIVE, led_resolve_state(&in));

    // Wi-Fi connecting overrides MQTT/connected
    in.wifi_sta_connected = false;
    TEST_ASSERT_EQUAL_INT(LED_STATE_WIFI_CONNECTING, led_resolve_state(&in));

    // SoftAP onboarding overrides Wi-Fi connecting
    in.wifi_ap_active = true;
    TEST_ASSERT_EQUAL_INT(LED_STATE_WIFI_SETUP_AP, led_resolve_state(&in));

    // Equipment interaction prompt overrides Wi-Fi setup
    in.equipment_interaction_req = true;
    TEST_ASSERT_EQUAL_INT(LED_STATE_INTERACTION_REQ, led_resolve_state(&in));

    // BLE scanning / connecting overrides interaction prompt
    in.ble_scanning = true;
    TEST_ASSERT_EQUAL_INT(LED_STATE_BLE_PAIRING, led_resolve_state(&in));

    // Client pairing window overrides BLE scanning
    in.pairing_window_open = true;
    TEST_ASSERT_EQUAL_INT(LED_STATE_PAIRING, led_resolve_state(&in));

    // BOOT button hold overrides pairing
    in.boot_btn_held = true;
    TEST_ASSERT_EQUAL_INT(LED_STATE_BOOT_HOLD, led_resolve_state(&in));

    // OTA updating overrides BOOT button hold
    in.ota_active = true;
    TEST_ASSERT_EQUAL_INT(LED_STATE_OTA_UPDATING, led_resolve_state(&in));

    // Critical error overrides everything
    in.ota_error = true;
    TEST_ASSERT_EQUAL_INT(LED_STATE_ERROR, led_resolve_state(&in));
    in.ota_error = false;
    in.equipment_error = true;
    TEST_ASSERT_EQUAL_INT(LED_STATE_ERROR, led_resolve_state(&in));
}

void test_led_render_polarity_ws2812_and_identify_overlay(void) {
    // Polarity helper and full 8-bit LEDC duty scaling (0..256)
    TEST_ASSERT_EQUAL_UINT8(0, led_apply_polarity(0, false));
    TEST_ASSERT_EQUAL_UINT8(255, led_apply_polarity(255, false));
    TEST_ASSERT_EQUAL_UINT8(255, led_apply_polarity(0, true));
    TEST_ASSERT_EQUAL_UINT8(0, led_apply_polarity(255, true));
    TEST_ASSERT_EQUAL_UINT8(155, led_apply_polarity(100, true));
    TEST_ASSERT_EQUAL_UINT32(0, led_pwm_duty_8bit(0));
    TEST_ASSERT_EQUAL_UINT32(128, led_pwm_duty_8bit(128));
    TEST_ASSERT_EQUAL_UINT32(254, led_pwm_duty_8bit(254));
    TEST_ASSERT_EQUAL_UINT32(256, led_pwm_duty_8bit(255));

    // WS2812 byte packing (GRB vs RGB)
    uint8_t bytes[3] = {0};
    led_rgb_t sample = {10, 20, 30};
    led_pack_ws2812_bytes(sample, LED_COLOR_ORDER_GRB, bytes);
    TEST_ASSERT_EQUAL_UINT8(20, bytes[0]);
    TEST_ASSERT_EQUAL_UINT8(10, bytes[1]);
    TEST_ASSERT_EQUAL_UINT8(30, bytes[2]);

    led_pack_ws2812_bytes(sample, LED_COLOR_ORDER_RGB, bytes);
    TEST_ASSERT_EQUAL_UINT8(10, bytes[0]);
    TEST_ASSERT_EQUAL_UINT8(20, bytes[1]);
    TEST_ASSERT_EQUAL_UINT8(30, bytes[2]);

    // Identify overlay steps through R -> G -> B -> W
    led_rgb_t hw = {0}, logical = {0};
    led_compute_frame(LED_STATE_CONNECTED_IDLE, LED_OVERLAY_IDENTIFY, (led_rgb_t){0, 0, 0},
                      false, false, LED_MODE_RGB_PWM, 100, 500, 100, &hw, &logical);
    TEST_ASSERT_EQUAL_UINT8(255, logical.r);
    TEST_ASSERT_EQUAL_UINT8(0, logical.g);
    TEST_ASSERT_EQUAL_UINT8(0, logical.b);
    TEST_ASSERT_EQUAL_UINT8(255, hw.r);

    led_compute_frame(LED_STATE_CONNECTED_IDLE, LED_OVERLAY_IDENTIFY, (led_rgb_t){0, 0, 0},
                      false, false, LED_MODE_RGB_PWM, 100, 1500, 1500, &hw, &logical);
    TEST_ASSERT_EQUAL_UINT8(0, logical.r);
    TEST_ASSERT_EQUAL_UINT8(255, logical.g);
    TEST_ASSERT_EQUAL_UINT8(0, logical.b);

    led_compute_frame(LED_STATE_CONNECTED_IDLE, LED_OVERLAY_IDENTIFY, (led_rgb_t){0, 0, 0},
                      false, false, LED_MODE_RGB_PWM, 100, 2500, 2500, &hw, &logical);
    TEST_ASSERT_EQUAL_UINT8(0, logical.r);
    TEST_ASSERT_EQUAL_UINT8(0, logical.g);
    TEST_ASSERT_EQUAL_UINT8(255, logical.b);

    led_compute_frame(LED_STATE_CONNECTED_IDLE, LED_OVERLAY_IDENTIFY, (led_rgb_t){0, 0, 0},
                      false, false, LED_MODE_RGB_PWM, 100, 3500, 3500, &hw, &logical);
    TEST_ASSERT_EQUAL_UINT8(255, logical.r);
    TEST_ASSERT_EQUAL_UINT8(255, logical.g);
    TEST_ASSERT_EQUAL_UINT8(255, logical.b);

    // Disabled mode or 0% brightness produces dark output
    led_compute_frame(LED_STATE_ERROR, LED_OVERLAY_NONE, (led_rgb_t){0, 0, 0},
                      false, false, LED_MODE_DISABLED, 100, 50, 0, &hw, &logical);
    TEST_ASSERT_EQUAL_UINT8(0, hw.r);
    TEST_ASSERT_EQUAL_UINT8(0, hw.g);
    TEST_ASSERT_EQUAL_UINT8(0, hw.b);

    led_compute_frame(LED_STATE_ERROR, LED_OVERLAY_NONE, (led_rgb_t){0, 0, 0},
                      false, false, LED_MODE_ONBOARD, 0, 50, 0, &hw, &logical);
    TEST_ASSERT_EQUAL_UINT8(0, hw.r);
}

void test_button_gpio_validation_and_led_conflict_check(void) {
    // Valid button pins: disabled (-1), onboard BOOT (0), safe GPIOs (32/33), input-only (34-36, 39)
    TEST_ASSERT_TRUE(auth_validate_button_gpio(BUTTON_GPIO_DISABLED));
    TEST_ASSERT_TRUE(auth_validate_button_gpio(0));
    TEST_ASSERT_TRUE(auth_validate_button_gpio(32));
    TEST_ASSERT_TRUE(auth_validate_button_gpio(33));
    TEST_ASSERT_TRUE(auth_validate_button_gpio(34));
    TEST_ASSERT_TRUE(auth_validate_button_gpio(35));
    TEST_ASSERT_TRUE(auth_validate_button_gpio(36));
    TEST_ASSERT_TRUE(auth_validate_button_gpio(39));

    // Internal pull-up/pull-down support: only GPIO 0..33 (not -1 or 34..39)
    TEST_ASSERT_FALSE(auth_button_gpio_has_internal_pull(-1));
    TEST_ASSERT_TRUE(auth_button_gpio_has_internal_pull(0));
    TEST_ASSERT_TRUE(auth_button_gpio_has_internal_pull(32));
    TEST_ASSERT_TRUE(auth_button_gpio_has_internal_pull(33));
    TEST_ASSERT_FALSE(auth_button_gpio_has_internal_pull(34));
    TEST_ASSERT_FALSE(auth_button_gpio_has_internal_pull(39));

    // Unsafe / reserved / unbonded pins rejected
    TEST_ASSERT_FALSE(auth_validate_button_gpio(-2));
    TEST_ASSERT_FALSE(auth_validate_button_gpio(1));   // UART0 TX
    TEST_ASSERT_FALSE(auth_validate_button_gpio(3));   // UART0 RX
    for (int8_t p = 6; p <= 11; p++) {
        TEST_ASSERT_FALSE(auth_validate_button_gpio(p)); // SPI Flash
    }
    TEST_ASSERT_FALSE(auth_validate_button_gpio(37));  // Unbonded
    TEST_ASSERT_FALSE(auth_validate_button_gpio(38));  // Unbonded
    TEST_ASSERT_FALSE(auth_validate_button_gpio(40));

    // Apply/get button config in native mode
    button_config_t bcfg = {.pin = 32, .active_low = true, .internal_pull = true};
    TEST_ASSERT_EQUAL_INT(ESP_OK, auth_manager_apply_button_config(&bcfg));
    button_config_t readback;
    TEST_ASSERT_EQUAL_INT(ESP_OK, auth_manager_get_button_config(&readback));
    TEST_ASSERT_EQUAL_INT8(32, readback.pin);
    TEST_ASSERT_TRUE(readback.active_low);

    // Reject invalid button config
    bcfg.pin = 7;
    TEST_ASSERT_EQUAL_INT(ESP_ERR_INVALID_ARG, auth_manager_apply_button_config(&bcfg));

    // Cross-pin conflict check with LED config
    led_config_t lcfg = {
        .mode = LED_MODE_ONBOARD,
        .pin_onboard = 13,
        .pin_r = 25,
        .pin_g = 26,
        .pin_b = 27,
        .pin_ws2812 = 14,
        .active_low = false,
        .color_order = LED_COLOR_ORDER_GRB,
        .brightness_pct = 60
    };
    TEST_ASSERT_TRUE(led_config_uses_gpio(&lcfg, 13));
    TEST_ASSERT_FALSE(led_config_uses_gpio(&lcfg, 25)); // inactive in onboard mode
    TEST_ASSERT_FALSE(led_config_uses_gpio(&lcfg, 32));

    lcfg.mode = LED_MODE_RGB_PWM;
    TEST_ASSERT_FALSE(led_config_uses_gpio(&lcfg, 13));
    TEST_ASSERT_TRUE(led_config_uses_gpio(&lcfg, 25));
    TEST_ASSERT_TRUE(led_config_uses_gpio(&lcfg, 26));
    TEST_ASSERT_TRUE(led_config_uses_gpio(&lcfg, 27));

    lcfg.mode = LED_MODE_RGB_WS2812;
    TEST_ASSERT_TRUE(led_config_uses_gpio(&lcfg, 14));
    TEST_ASSERT_FALSE(led_config_uses_gpio(&lcfg, 25));

    lcfg.mode = LED_MODE_DISABLED;
    TEST_ASSERT_FALSE(led_config_uses_gpio(&lcfg, 13));
    TEST_ASSERT_FALSE(led_config_uses_gpio(&lcfg, 14));
}

// =============================================================================
int main(int argc, char **argv) {
    UNITY_BEGIN();
    
    // Baseline tests
    RUN_TEST(test_telemetry_packet_structure);
    RUN_TEST(test_max_simultaneous_connections_limit);
    RUN_TEST(test_esp_idf_version_constraint);
    RUN_TEST(test_ble_peer_and_scan_structures);
    RUN_TEST(test_wifi_ap_configuration_defines);
    RUN_TEST(test_wifi_scan_deduplicate_keeps_strongest_rssi);
    RUN_TEST(test_wifi_scan_deduplicate_filters_empty_hidden_ssids);
    RUN_TEST(test_wifi_scan_deduplicate_sorts_descending_by_rssi);
    RUN_TEST(test_wifi_scan_deduplicate_handles_null_and_zero_inputs);
    RUN_TEST(test_wifi_scan_deduplicate_respects_max_output_limit);

    // G30 Notification Parsing tests
    RUN_TEST(test_g30_parse_temperature_notification);
    RUN_TEST(test_g30_parse_system_state_notification);
    RUN_TEST(test_g30_parse_timer_notification);
    RUN_TEST(test_g30_parse_power_notification);
    RUN_TEST(test_g30_parse_interaction_notification);
    RUN_TEST(test_g30_parse_boil_temp_notification);

    // G30 Command Encoding tests
    RUN_TEST(test_g30_format_padded_cmd_exact_19_bytes);
    RUN_TEST(test_g30_encode_pump_command);
    RUN_TEST(test_g30_encode_heat_command);
    RUN_TEST(test_g30_encode_target_temperature);
    RUN_TEST(test_g30_encode_timer_commands);
    RUN_TEST(test_g30_encode_extended_commands);
    RUN_TEST(test_g30_parse_extended_state_flags);
    RUN_TEST(test_g30_encode_recipe_commands);

    // Topic Hierarchy & Cadence tests
    RUN_TEST(test_mqtt_topic_hierarchy_definitions);
    RUN_TEST(test_telemetry_cadence_definitions);

    // BLE Compatible Devices Sourcecode Validation tests
    RUN_TEST(test_compatible_devices_registry_defined);
    RUN_TEST(test_compatibility_match_grainfather_names);
    RUN_TEST(test_compatibility_match_by_service_uuids);
    RUN_TEST(test_compatibility_rejects_non_g30_equipment);
    RUN_TEST(test_compatibility_rejects_incompatible_devices);
    RUN_TEST(test_compatibility_full_advertisement_check);

    // G30 Web Controller & Recipe tests
    RUN_TEST(test_g30_web_recipe_conversion_and_encoding);
    RUN_TEST(test_g30_web_control_actions_mapping);
    RUN_TEST(test_g30_parse_initial_strike_water_prompt);
    RUN_TEST(test_g30_stage_name_mapping);
    RUN_TEST(test_g30_parse_timer_real_protocol_minutes_and_seconds);
    RUN_TEST(test_g30_master_recipe_full_lifecycle);

    // Pairing, Token Auth, MQTT HMAC-SHA256 & Multi-Equipment Manager tests
    RUN_TEST(test_auth_pin_pairing_and_token_verification);
    RUN_TEST(test_auth_code_free_push_button_pairing_and_discovery_beacon);
    RUN_TEST(test_auth_hmac_sha256_and_mqtt_command_signing);
    RUN_TEST(test_auth_unique_client_names_and_deletion);
    RUN_TEST(test_auth_shared_mqtt_topic_key_rotation_and_claim_ex);
    RUN_TEST(test_equipment_manager_fail_fast_when_disconnected);
    RUN_TEST(test_equipment_manager_multi_device_recipe_dispatch);
    RUN_TEST(test_equipment_manager_unique_names_and_power_cycle_persistence);

    // Firmware OTA Verification, SemVer & Release JSON Tests
    RUN_TEST(test_ota_semver_comparison_and_prereleases);
    RUN_TEST(test_ota_verify_valid_firmware_bin_header_and_integrity);
    RUN_TEST(test_ota_verify_merged_factory_bin_extraction);
    RUN_TEST(test_ota_rejects_invalid_and_wrong_release_files);
    RUN_TEST(test_ota_parse_github_release_json);
    RUN_TEST(test_ota_status_fields_and_async_check_api);
    RUN_TEST(test_ota_url_allowlist_and_ssrf_blocking);
    RUN_TEST(test_ota_parse_rejects_truncated_json_and_malicious_urls);
    RUN_TEST(test_ota_rejects_missing_sha256_hash_and_parses_sha256sums);
    RUN_TEST(test_auth_ota_unlock_window_lifecycle);
    RUN_TEST(test_g30_encode_boil_temp_commands);
    RUN_TEST(test_equipment_manager_boil_temp_dispatch_and_telemetry);

    // Status LED Subsystem Tests
    RUN_TEST(test_led_defaults_and_mode_string_conversion);
    RUN_TEST(test_led_gpio_safety_and_config_validation);
    RUN_TEST(test_led_state_priority_resolution);
    RUN_TEST(test_led_render_polarity_ws2812_and_identify_overlay);
    RUN_TEST(test_button_gpio_validation_and_led_conflict_check);

    return UNITY_END();
}
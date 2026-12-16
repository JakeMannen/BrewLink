# BrewLink

BrewLink is an open-source embedded IoT gateway for homebrewing systems running on an ESP32. It bridges Bluetooth Low Energy (BLE) brewing controllers and sensors to your local Wi-Fi network, home automation platforms (like Home Assistant), and brewing software.

---

## Architecture Overview

```mermaid
flowchart LR
    subgraph BLE["External Equipment (BLE)"]
        G30["Grainfather G30 Connect"]
        FERM["Fermenter / Hydrometer*"]
        CHILL["Glycol Chiller*"]
    end

    subgraph ESP32["BrewLink Gateway (ESP32)"]
        subgraph Core0["Core 0 (Protocols)"]
            NimBLE["NimBLE Central<br/>(Up to 3 Peripherals)"]
            WiFiStack["Wi-Fi / LwIP / MQTT"]
        end
        subgraph Core1["Core 1 (Application)"]
            EquipMgr["Equipment Manager<br/>& Model Schemas"]
            WebSrv["Web Dashboard<br/>& REST / WS API"]
        end
    end

    subgraph Clients["Network & Clients"]
        MQTT["MQTT Broker / Home Assistant"]
        WS["Live WebSockets"]
        REST["HTTP REST / Recipe Tools"]
    end

    BLE <-->|Raw GATT / Notifications| NimBLE
    NimBLE <--> Core1
    WiFiStack <--> Core1
    WiFiStack <--> MQTT
    WebSrv <--> WS
    WebSrv <--> REST

    classDef note fill:#f9f9f9,stroke:#999,stroke-dasharray: 2 2;
```
*\*Fermenter and chiller profiles architected for multi-equipment expansion.*

---

## Core Features

* **Multi-Device BLE Central**: Maintains simultaneous BLE Central connections to up to 3 brewing peripherals with background scanning, automatic service discovery, and automatic reconnection.
* **Grainfather G30 Connect Integration**: Full bidirectional control including target temperature, heating power percentage, recirculation pump toggling, mash/boil timers, prompt acknowledgments, and automated multi-step recipe transfer.
* **Per-Equipment Schemas**: Strict model-specific schemas (such as `include/g30_schema.h`) ensure full fidelity for hardware features, state machines, and commands without lossy generic abstractions.
* **Flexible Protocol Relay**:
  * **MQTT**: Publishes real-time telemetry and listens for commands with configurable QoS and Last Will and Testament (LWT) gateway status reporting.
  * **WebSockets**: Streams live, low-latency equipment telemetry directly to web browsers and external dashboards (`/ws`).
  * **REST API**: Provides HTTP endpoints (`/api/equipment/*`) to query status, pair clients, control hardware, and upload recipes.
* **Zero-Friction Setup & Pairing**:
  * **Captive Portal**: Boots into a Wi-Fi setup Access Point (`BrewLink-Setup`) to configure local Wi-Fi and MQTT credentials without external tools.
  * **Embedded Web Dashboard**: Self-contained web interface to monitor sessions, view live RSSI and connection statuses, and control equipment.
  * **Push-Button Pairing**: Simple 3-second hold of the configured physical button (default `BOOT` / GPIO 0; configurable to external pins like GPIO 32/33 in the Web UI) activates pairing mode with automatic UDP (`255.255.255.255:53540`) and MQTT discovery beacons.
  * **Secure Authentication**: HMAC-SHA256 and token-based API authentication for external clients.
* **Configurable Status LED & Button GPIO**: Visualizes gateway, network, Bluetooth, pairing, brewing prompt, OTA, and error states via the onboard single-color LED (default GPIO 13 on HUZZAH32), an external 4-pin RGB LED (LEDC PWM, common cathode/anode), or a single-wire WS2812/NeoPixel LED (RMT), alongside a configurable pairing/setup button GPIO — all editable live in the Web UI (`07 LED & Button`) and persisted in NVS.

---

## Dual-Core Workload Partitioning

BrewLink leverages the ESP32 dual-core Xtensa processor via FreeRTOS:
* **Core 0 (Protocol Stacks)**: NimBLE Central host, BLE command pacing worker (150 ms inter-command delay enforcer), Wi-Fi driver, LwIP, and MQTT client network tasks.
* **Core 1 (Application & Relay)**: Non-blocking telemetry queue consumer, per-equipment state parsing, command dispatching, status LED driver, and client authentication.

---

## Status LED Indicators

BrewLink supports four runtime-selectable LED output modes configured in the Web UI (**07 LED & Button**) or via `POST /api/led` and persisted in NVS:

* **Onboard Single-Color LED (Default)**: 1-channel LEDC PWM on **GPIO 13** (Adafruit HUZZAH32 Feather; preset available for ESP32-DevKitC **GPIO 2**), configurable polarity (`active-high` / `active-low`) and brightness (`0–100%`).
* **External Discrete 4-Pin RGB LED**: 3-channel LEDC PWM (default **R=25, G=26, B=27**), supporting both Common Cathode and Common Anode wiring.
* **External Addressable WS2812 / NeoPixel**: Single-wire RMT TX (default **GPIO 14**), supporting `GRB` and `RGB` byte orders.
* **Disabled**: LED off with all LED GPIOs released.

States are evaluated strictly in priority order (highest active condition takes precedence):

| Priority | Device State | Trigger Condition | RGB LED Color & Pattern | Onboard Single-Color Pattern |
|---:|---|---|---|---|
| 1 | **Critical Error** | OTA error or connected boiler hardware fault (`error_code != 0`) | **Red** — fast triple-blink (120 ms × 3, 600 ms pause) | Fast triple-blink + 600 ms pause |
| 2 | **Firmware OTA Update** | Downloading, uploading, verifying, or rebooting into new firmware | **Magenta** — rapid flash (100 ms on/off); solid bright on reboot | Rapid flicker (100 ms on/off); solid on reboot |
| 3 | **BOOT Button Held** | Physical `BOOT` button (GPIO 0) held during 3 s activation countdown | **White** — fast brightening ramp | Fast brightening ramp pulse |
| 4 | **Client Pairing / OTA Unlock** | 60 s external client pairing broadcast or 120 s OTA unlock window open | **Cyan** — rhythmic pulse (300 ms on / 300 ms off) | Double-blink every 1.0 s |
| 5 | **Bluetooth Scanning / Connecting** | Active BLE discovery scan or connecting to a peripheral | **Blue** — fast blink (250 ms on / 250 ms off) | Fast blink (250 ms on / 250 ms off) |
| 6 | **Equipment Prompt Required** | Connected equipment awaiting brewer confirmation (e.g., mash-in, sparge, hop addition) | **Amber** — attention pulse (1.0 s cycle) | Medium pulse (500 ms on / 500 ms off) |
| 7 | **Wi-Fi Setup SoftAP** | `BrewLink-Setup` SoftAP active while Wi-Fi STA is disconnected | **Yellow** — slow breathe (2.0 s cycle) | Slow blink (1.0 s on / 1.0 s off) |
| 8 | **Wi-Fi Connecting** | Wi-Fi STA configured and connecting or reconnecting | **Warm Yellow** — medium blink (400 ms on / 400 ms off) | Medium blink (400 ms on / 400 ms off) |
| 9 | **MQTT Broker Offline** | Wi-Fi connected and MQTT URI configured, but broker disconnected | **Orange** — slow single-blip (200 ms on / 1.8 s off) | Slow blip every 2.0 s |
| 10 | **Connected (BLE Active)** | Wi-Fi connected and ≥ 1 BLE equipment connected | **Green** — solid (gentle slow breathe while actively heating/mashing) | Solid ON (gentle breathe while heating) |
| 11 | **Connected Wi-Fi (Idle)** | Wi-Fi connected and healthy, awaiting BLE equipment | **Teal / Soft Blue** — calm slow breathe (3.0 s cycle) | Heartbeat blip (120 ms ON every 3.0 s) |
| 12 | **Booting** | Gateway initializing during startup | **White** — gentle breathe (1.6 s cycle) | Gentle breathe |

**Transient Event Overlays** (temporary override over normal states):
* **Identify / Wiring Test** (`POST /api/led/test`): Cycles **Red → Green → Blue → White** over 4 s (or 5 rapid pulses on onboard LED).
* **Pairing / BLE Connect Success**: Bright **Green** confirmation flashes (1.5 s) when an external client pairs or BLE equipment connects.
* **Command / Auth Error Flash**: Bright **Red** triple flash (1.2 s) when an outbound command sequence fails.

### Configurable Physical Button (`GET/POST /api/button`)
The 3-second hold pairing/OTA-unlock/SoftAP button defaults to **GPIO 0** (`BOOT` on DevKitC) and can be remapped live in **07 LED & Button** (or `POST /api/button`) without rebooting. For external enclosure buttons, **GPIO 32** or **GPIO 33** wired to GND (Active-Low with internal pull-up) is recommended to avoid boot-strapping or USB auto-flash conflicts. Input-only pins (**GPIO 34, 35, 36, 39**) are also supported with an external 10 kΩ pull resistor. Pin collisions between the button and active LED channels are automatically rejected.

---

## Getting Started

### Hardware Requirements
* **Microcontroller**: ESP32 development board (ESP-WROOM-32, ESP32-DevKitC, Adafruit HUZZAH32, or compatible).
* **Peripherals**: Grainfather G30 Connect controller (or supported BLE brewing hardware).

### Development Environment
BrewLink is developed using **PlatformIO** and **Native ESP-IDF v6.1**. The recommended workflow is using the pre-configured VS Code Dev Container.

1. **Clone the repository**:
   ```bash
   git clone https://github.com/JakeMannen/BrewLink.git
   cd BrewLink
   ```

2. **Open in VS Code Dev Container**:
   * Open the project folder in VS Code.
   * Click **Reopen in Container** when prompted (or open the Command Palette and run `Dev Containers: Reopen in Container`).

3. **Configure Secrets**:
   Copy the example secrets file and adjust credentials if needed:
   ```bash
   cp include/secrets.example.h include/secrets.h
   ```

4. **Build the Firmware**:
   ```bash
   pio run -e esp32dev
   ```

5. **Run Host Unit Tests**:
   ```bash
   pio test -e native
   ```

6. **Flash & Monitor**:
   ```bash
   pio run -e esp32dev -t upload
   pio device monitor -b 115200
   ```

---

## Repository Structure

```text
├── .agents/             # Agent rules and operational skills (BLE, schemas, external clients)
├── .devcontainer/       # Dev container configuration with ESP-IDF & PlatformIO
├── include/             # Public C/C++ header files & per-equipment schemas
│   ├── g30_schema.h     # Grainfather G30 schema & command definitions
│   ├── equipment_*.h    # Equipment manager & slot tracking definitions
│   └── secrets.example.h# Template for Wi-Fi and MQTT credentials
├── src/                 # ESP-IDF firmware source code (C)
├── test/                # Unity host unit tests (native target)
├── platformio.ini       # PlatformIO build configurations
└── partitions.csv       # ESP32 flash partition table
```

---

## Documentation & Skills

For deep-dive documentation on specific subsystems, refer to the runbooks in `.agents/skills/`:
* [BLE Multi-Central Subsystem](.agents/skills/ble-multi-central/SKILL.md)
* [Grainfather G30 Protocol & Schema](.agents/skills/grainfather-g30-ble/SKILL.md)
* [External Client Integration Guide](.agents/skills/brewlink-external-client/SKILL.md)
* [Outbound Network Relay (MQTT/HTTP)](.agents/skills/outbound-relay/SKILL.md)
* [Brewing Recipe Schemas & Crosswalk](.agents/skills/brewing-recipe-schemas/SKILL.md)

---

## License

This project is licensed under the [MIT License](LICENSE).

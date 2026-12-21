# BCA152 BLE Mesh Smart Home

A smart home built on ESP32 and Bluetooth Low Energy (BLE) mesh, based on the smart home project in the book *Internet of Things with ESP32* (chapter 9). Three nodes talk to each other in one BLE mesh network. The switch can be controlled from a web page and from a light sensor.

**Group Members:** Bert Alde Arias and Princess Dianne Estores

| Node | Board | Role | Folder | Purpose |
|------|-------|------|--------|---------|
| Gateway | ESP32 Dev Module | Generic OnOff Client | [`gateway/`](gateway/) | Connects to Wi-Fi, hosts a web page, and sends ON/OFF commands to the switch over BLE mesh |
| Light Sensor | ESP32-S3-DevKitC-1 | Generic OnOff Server | [`sensor/`](sensor/) | Reads an LDR module and publishes dark/light to the mesh |
| Switch | ESP32-S3-DevKitC-1 | Generic OnOff Server and Client | [`switch/`](switch/) | Drives a relay and a status LED from the web page (through the gateway) or from the light sensor |

Each folder is its own PlatformIO project. Always run `cd gateway`, `cd sensor`, or `cd switch` before `pio run`, not from the root. Shared code is in [`common/`](common/).

## Table of Contents
1. [How the System Works](#how-the-system-works)
2. [MCU: How It Works](#1-mcu-how-it-works)
3. [FreeRTOS](#2-freertos)
4. [Firmware CI/CD](#3-firmware-cicd)
5. [Design and Development of ES/IoT](#4-design-and-development-of-esiot)
6. [Problems Solved](#problems-solved)
7. [Repository Structure](#repository-structure)
8. [Results](#results)

---

## How the System Works

    User (browser) --Wi-Fi--> Gateway --BLE mesh--> Switch <--BLE mesh-- Light Sensor
                              (OnOff Client)      (OnOff Server        (OnOff Server)
                                                   and Client)

### Pin Summary
| Node | Component | Pin |
|------|-----------|-----|
| Gateway (ESP32) | Attention LED | GPIO 19 |
| Sensor (ESP32-S3) | LDR module DO | GPIO 1 |
| Sensor (ESP32-S3) | Attention LED | GPIO 4 |
| Switch (ESP32-S3) | Relay IN1 | GPIO 4 |
| Switch (ESP32-S3) | Attention LED | GPIO 5 |
| Switch (ESP32-S3) | Status LED (mirrors the relay) | GPIO 6 |

The attention LED turns on only while a node is being provisioned, so the user can see which board the nRF Mesh app is connected to. Its pin is set by `ATTN_LED_PIN` in `common/led/app_ledattn.h`, and the sensor and switch override it with `-DATTN_LED_PIN=...` in their `platformio.ini`. The LDR module runs on 3.3V and the relay module on 5V.

### BLE mesh models
| Node | Models |
|------|--------|
| Gateway | Configuration Server, Health Server, Generic OnOff Client |
| Light Sensor | Configuration Server, Health Server, Generic OnOff Server |
| Switch | Configuration Server, Health Server, Generic OnOff Server, Generic OnOff Client |

### Scenario A: web page controls the switch
1. The user opens the gateway IP in a browser and moves the slider.
2. The gateway web server reads `switch_state=ON` or `OFF`.
3. `appble_set_switch()` publishes a Generic OnOff Set (unacknowledged) message to the switch address that was set as the publication in nRF Mesh.
4. The switch receives it in `generic_server_cb()`, reads the ON/OFF value from the message, and calls `switch_set()`.
5. `switch_set()` sets the relay (GPIO 4) and the status LED (GPIO 6).

### Scenario B: light sensor controls the switch
1. The sensor reads the LDR digital output (GPIO 1) every second.
2. When the state changes (dark or light), it calls `appble_update_state()`.
3. The sensor's Generic OnOff Server publishes the new state to All Nodes.
4. The switch receives it through its Generic OnOff Client (`generic_client_cb()`) and calls `switch_set()`. Dark = ON, light = OFF.

### Why the switch has both a server and a client
- The **server** receives commands from the gateway.
- The **client** receives the status published by the sensor.

### Provisioning and configuration (nRF Mesh)
1. Power up the three nodes and open the **nRF Mesh** app.
2. Create one **App Key** (Settings, Application Keys).
3. Network tab, tap **+**. The nodes appear as `ESP-BLE-MESH`.
4. Select a node (its attention LED turns on), rename it (`gateway`, `sensor`, `switch`) and tap **Provision**.
5. Bind **App Key 1** to the models:
   - Gateway: Generic OnOff Client.
   - Sensor: Generic OnOff Server.
   - Switch: Generic OnOff Server and Generic OnOff Client.
6. Set the publication:
   - Gateway Generic OnOff Client: publish to the **switch** address.
   - Sensor Generic OnOff Server: publish to **All Nodes**.

### Build and flash
The gateway needs the Wi-Fi name and password as environment variables (use a 2.4 GHz network). Do not add extra quotes, because `platformio.ini` already adds them.

Windows PowerShell:

    cd gateway
    $env:WIFI_SSID = "MyWifiName"
    $env:WIFI_PASS = "MyWifiPassword"
    pio run -t upload --upload-port COMx
    pio device monitor --port COMx --baud 115200

The sensor and the switch are flashed the same way from their own folders (no Wi-Fi variables needed). Replace `COMx` with the port from `pio device list`.

All three nodes use `platform = espressif32@6.5.0` (ESP-IDF 5.1.2) and a `sdkconfig.defaults` or `sdkconfig.<env>` file with the Bluetooth and BLE mesh settings.

### Test scenarios
| # | Test | Expected result |
|---|------|-----------------|
| 1 | Open the gateway IP in a browser and turn the slider ON | Gateway log: "sent OnOff ON". Switch log: "Received Generic OnOff command: ON". Relay and status LED turn ON |
| 2 | Turn the slider OFF | Relay and status LED turn OFF |
| 3 | Cover the LDR (dark) | Switch log: "Light sensor notification: ON". Relay and status LED turn ON |
| 4 | Shine light on the LDR | Switch log: "Light sensor notification: OFF". Relay and status LED turn OFF |

---

## 1. MCU: How It Works
A microcontroller (MCU) is a small computer on one chip: CPU, flash memory, RAM, and peripherals (GPIO, I2C, UART, Wi-Fi, Bluetooth).

| Node | MCU / Board | Notes |
|------|-------------|-------|
| Gateway | ESP32 (`esp32dev`) | Wi-Fi and Bluetooth used at the same time, console at 115200 baud |
| Light Sensor | ESP32-S3 (`esp32-s3-devkitc-1`, 16 MB flash) | BLE mesh node, LDR read every second |
| Switch | ESP32-S3 (`esp32-s3-devkitc-1`, 16 MB flash) | BLE mesh node, drives the relay and status LED |

### Boot sequence (all nodes)
1. The ROM bootloader loads the second-stage bootloader from flash.
2. The bootloader starts the application.
3. ESP-IDF initializes the system, starts FreeRTOS, and calls `app_main()`.

### Gateway: `app_main()` flow
| Step | Code | What it does |
|------|------|--------------|
| 1 | `appled_init()` | Sets up the attention LED GPIO |
| 2 | `appweb_init(appble_set_switch)` | Gives the web server the function to call when the user changes the switch |
| 3 | `appip_connect_wifi(p)` | Initializes NVS, the network stack, and Wi-Fi in station mode, then connects using `WIFI_SSID` and `WIFI_PASS` |
| 4 | `init_ble(cbs)` | Initializes Bluetooth, registers the BLE mesh handlers, and enables provisioning (PB-ADV and PB-GATT) |

When Wi-Fi gets an IP address, `wifi_connected()` starts the web server. If Wi-Fi fails 5 times in a row, `wifi_failed()` logs an error.

### Light Sensor: `app_main()` flow
| Step | Code | What it does |
|------|------|--------------|
| 1 | `init_hw(appble_update_state)` | Sets GPIO 1 as input for the LDR and starts `sensor_task` |
| 2 | `appled_init()` | Sets up the attention LED |
| 3 | `init_ble(cbs)` | Starts BLE mesh with the Generic OnOff Server |

LDR reading: GPIO 1 is read with `gpio_get_level()`. `DARK_LEVEL` is 1, so HIGH = dark and LOW = light (tested on the real module).

### Switch: `app_main()` flow
| Step | Code | What it does |
|------|------|--------------|
| 1 | `init_hw()` | Sets the relay pin (GPIO 4) and the status LED pin (GPIO 6) as outputs, both OFF |
| 2 | `appled_init()` | Sets up the attention LED |
| 3 | `init_ble(cbs)` | Starts BLE mesh with the Generic OnOff Server and Client, and passes `switch_set` as the callback |

### BLE mesh configuration
| Setting | Value |
|---------|-------|
| Company ID | `0x02E5` (Espressif) |
| Provisioning | PB-ADV and PB-GATT, node role |
| Relay | Disabled |
| GATT proxy | Enabled |
| Default TTL | 7 |
| Message sent by gateway | `GEN_ONOFF_SET_UNACK` (ON/OFF value + transaction ID) |
| Provisioning data | Saved in flash (`CONFIG_BLE_MESH_SETTINGS=y`), so it survives a reboot |

If no publish address is set for the gateway's OnOff client, the gateway logs "no publish address set" and sends nothing.

### Gateway web server
| Item | Value |
|------|-------|
| Library | `esp_http_server` |
| `GET /` | Returns the Smart Switch page |
| `POST /` | Reads the new state and sends it to the mesh |
| Wi-Fi credentials | Passed at build time from the environment variables `WIFI_SSID` and `WIFI_PASS` (not stored in the repository) |

### Partition table (gateway)
| Name | Type | Offset | Size |
|------|------|--------|------|
| nvs | data/nvs | 0x9000 | 16 KB |
| otadata | data/ota | 0xD000 | 8 KB |
| phy_init | data/phy | 0xF000 | 4 KB |
| factory | app/factory | 0x10000 | 2 MB |

The firmware is larger than the 1 MB default app size because of Wi-Fi, Bluetooth, and BLE mesh, so the app partition is set to 2 MB.

### Peripherals used
| Peripheral | Gateway | Sensor | Switch |
|------------|---------|--------|--------|
| GPIO output | Attention LED | Attention LED | Relay, status LED, attention LED |
| GPIO input | None | LDR module (DO) | None |
| Wi-Fi | Home network, web server | None | None |
| Bluetooth (BLE mesh) | Yes | Yes | Yes |
| NVS (flash) | Yes (provisioning data) | Yes | Yes |

---

## 2. FreeRTOS
FreeRTOS is the real-time operating system built into ESP-IDF. It lets the MCU run several tasks "at the same time" through a scheduler.

Where it appears in this project:
- ESP-IDF starts `app_main()` as a FreeRTOS task on every node.
- **Sensor:** `sensor_task` is created with `xTaskCreate()` (3072-byte stack, priority 5). It waits 5 seconds for the BLE mesh to start, then loops: read the LDR, publish if the state changed, and sleep with `vTaskDelay(pdMS_TO_TICKS(1000))`.
- **Gateway:** `esp_http_server` runs its own task, so the web page keeps working while the BLE mesh runs. Wi-Fi events reach `event_handler()` through the ESP-IDF event loop, not by polling.
- **All nodes:** the Bluetooth and BLE mesh stacks run in their own internal tasks and call our callbacks (provisioning, configuration, generic server and client) when an event happens.

Core concepts:
| Concept | Meaning |
|---------|---------|
| Task | An independent function with its own stack and priority |
| Scheduler | Decides which task runs, based on priority |
| Event loop | Delivers system events (Wi-Fi, IP) to handler functions |
| Queue | Safely passes data between tasks |
| Mutex / semaphore | Protects shared resources |

---

## 3. Firmware CI/CD
CI/CD automatically checks every change pushed to GitHub.

### Unit Testing
- Each PlatformIO project can have a `test/` folder.
- Run tests with:

      pio test

- Logic that does not need hardware can be tested on its own, without the board. Examples from this project:
  - the LDR decision: level 1 = dark (ON), level 0 = light (OFF)
  - the switch state logic: `switch_set(true)` then `switch_get()` returns true

### Static Code Analysis
- Static analysis finds bugs without running the code (unused variables, null pointers, buffer problems, wrong types).
- Run with PlatformIO's built-in checker, inside each node folder:

      pio check

- Static analysis results (Google Drive):

| Node | Result |
|------|--------|
| Gateway | [Static analysis output](https://drive.google.com/file/d/1A0MnOyZEqek-9hr4ZDMSx70MNRawK7vF/view?usp=drive_link) |
| Light Sensor | [Static analysis output](https://drive.google.com/file/d/1mEbayYKoPf-KIfR0PnttmJ-WovT-YsH3/view?usp=drive_link) |
| Switch | [Static analysis output](https://drive.google.com/file/d/1O6CCLGX1a9umY3Q4KkgCmhk7---iJX7b/view?usp=drive_link) |

### Build Check (CI)
- A GitHub Actions workflow can run the build, test, and check on every push, so broken firmware is caught before it reaches the board.
- Basic pipeline: **push -> `pio run` (build) -> `pio test` -> `pio check`**.

---

## 4. Design and Development of ES/IoT
An embedded/IoT system has four layers. This is how the project maps to them:

| Layer | In this project |
|-------|-----------------|
| Device (sensing and acting) | Light sensor (LDR), switch (relay and status LED) |
| Connectivity | BLE mesh between the nodes, Wi-Fi from the gateway to the home network |
| Gateway | ESP32 that connects the IP network (Wi-Fi) to the BLE mesh network |
| Application | Gateway web page (control) and nRF Mesh app (provisioning and configuration) |

Why BLE mesh: the sensor and the switch can be in different rooms and still talk to each other without a router. The gateway only translates web requests into mesh messages.

Development flow used:
1. Define requirements (control the switch from a web page and from a light sensor).
2. Pick hardware (ESP32 and ESP32-S3) and wire the components.
3. Write the firmware (ESP-IDF through PlatformIO), with shared code in `common/`.
4. Provision and configure the nodes with nRF Mesh.
5. Test the four scenarios in "How the System Works".
6. Run static analysis (`pio check`) on each node.
7. Document (this README).

---

## Problems Solved
| Problem | Cause | Fix |
|---------|-------|-----|
| Sensor could not be provisioned (`starting scan failed`) | Missing Bluetooth and BLE mesh settings for the ESP32-S3 | Added `sdkconfig.defaults` with Bluedroid, BLE mesh node, PB-ADV, PB-GATT, and BLE 4.2 features |
| Gateway build lost its Bluetooth settings | The generated `sdkconfig` was regenerated without them | Restored the old `sdkconfig.esp32dev`, enabled `BLE_MESH_SETTINGS`, and pinned the platform to `espressif32@6.5.0` |
| Switch used the wrong board | `platformio.ini` was set to `esp32dev` | Changed to `esp32-s3-devkitc-1` and added `sdkconfig.defaults` |
| Build error: `esp_driver_gpio` not found | ESP-IDF 5.1.2 has no `esp_driver_gpio` component | Changed `common/led/CMakeLists.txt` to require `driver` |
| Switch showed only 3 models in nRF Mesh | The Generic OnOff Client was missing | Added the client model and `generic_client_cb()` in `switch/main/app_ble.c` |
| Switch always received OFF | The callback read the server state before it was updated | Read the value from the message (`param->value.set.onoff.onoff`) |
| Attention LED pin ignored the build flag | `#define ATTN_LED_PIN 19` overrode `-DATTN_LED_PIN` (GPIO 19 is also a USB pin on the ESP32-S3) | Wrapped the define in `#ifndef ATTN_LED_PIN` |
| Garbage characters in the serial monitor | Wrong baud rate | Used `--baud 115200` |
| Provisioning lost after reset | `BLE_MESH_SETTINGS` was off | Enabled `CONFIG_BLE_MESH_SETTINGS=y` |
| Relay module did not work from the 3.3V pin | The relay module needs 5V | Powered the relay module from 5V (the green signal LED on the module confirms the GPIO signal) |
| Hard to see the effect of the web page and LDR | The relay is hard to observe | Added a status LED (GPIO 6) that mirrors the relay |
| Red errors in VS Code (`cannot open source file esp_ble_mesh_defs.h`) | The IntelliSense editor does not know the ESP-IDF include paths when the root folder is opened. This is not a build error | Build with `pio run` inside each node folder, and generate `compile_commands.json` with `pio run -t compiledb` |

---

## Repository Structure
    bca152-esp32-ble-smarthome/
    |-- common/
    |   |-- ble/       app_blecommon.c/.h (BLE handlers shared by all nodes)
    |   `-- led/       app_ledattn.c/.h (attention LED)
    |-- gateway/       Wi-Fi, web server, BLE mesh OnOff client
    |-- sensor/        Light sensor node (LDR, OnOff server)
    |-- switch/        Relay and status LED node (OnOff server and client)
    |-- .gitignore
    `-- README.md      This file

## Results
- The gateway connects to Wi-Fi and serves the web page.
- Web page ON/OFF reaches the switch over BLE mesh, and the relay and status LED follow.
- The light sensor controls the switch: dark turns the relay and status LED ON, light turns them OFF.
- Static analysis (`pio check`) was run on the gateway, sensor, and switch. The outputs are linked in the "Static Code Analysis" section.
- The behavior is explained step by step in the "How the System Works" section.

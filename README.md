# BCA152 BLE Mesh Smart Home

A smart home built on ESP32 and Bluetooth Low Energy (BLE) mesh, based on the
smart home project in the book *Internet of Things with ESP32* (chapter 9).
Three nodes talk to each other in one BLE mesh network:

| Node | Role | Folder | Purpose |
|------|------|--------|---------|
| Gateway | Generic OnOff Client | [`gateway/`](gateway/) | Connects to Wi-Fi, hosts a web page, and sends ON/OFF commands to the switch over BLE mesh |
| Light Sensor | Generic OnOff Server | [`sensor/`](sensor/) | Measures light (LDR module) and broadcasts a bright/dark status to the mesh |
| Switch | Generic OnOff Server and Client | [`switch/`](switch/) | Controls a relay/LED from the web page (through the gateway) or from the light sensor |

Each node folder is its own PlatformIO project. Run `cd gateway`, `cd sensor`,
or `cd switch` before `pio run`, not from the root. Shared code is in
[`common/`](common/).

## Group Members
| Member | Node / Work |
|--------|-------------|
| Bert | Gateway (Wi-Fi, web server, BLE mesh client) |
| TODO: Member 2 | TODO (for example, Sensor node) |
| TODO: Member 3 | TODO (for example, Switch node) |

## Table of Contents
1. [Demo Videos and Pictures](#demo-videos-and-pictures)
2. [Pin Summary](#pin-summary)
3. [System Overview](#system-overview)
4. [MCU: How It Works](#1-mcu-how-it-works)
5. [FreeRTOS](#2-freertos)
6. [Firmware CI/CD](#3-firmware-cicd)
7. [Design and Development of ES/IoT](#4-design-and-development-of-esiot)
8. [BLE Mesh Setup and Testing](#ble-mesh-setup-and-testing)
9. [Repository Structure](#repository-structure)
10. [Results](#results)

---

## Demo Videos and Pictures

All media is stored on Google Drive.

### Videos
| Demo | Link |
|------|------|
| Provisioning the three nodes in nRF Mesh | [Watch](PASTE_DRIVE_LINK_HERE) |
| Web page ON/OFF turns the switch ON/OFF | [Watch](PASTE_DRIVE_LINK_HERE) |
| Light sensor in the dark turns the switch ON | [Watch](PASTE_DRIVE_LINK_HERE) |
| Light sensor in the light turns the switch OFF | [Watch](PASTE_DRIVE_LINK_HERE) |

### Pictures
| Picture | Link |
|---------|------|
| Gateway circuit | [View](PASTE_DRIVE_LINK_HERE) |
| Sensor circuit | [View](PASTE_DRIVE_LINK_HERE) |
| Switch circuit | [View](PASTE_DRIVE_LINK_HERE) |
| nRF Mesh: all nodes configured | [View](PASTE_DRIVE_LINK_HERE) |
| Gateway web page in the browser | [View](PASTE_DRIVE_LINK_HERE) |
| Gateway serial log (Wi-Fi connected, OnOff sent) | [View](PASTE_DRIVE_LINK_HERE) |

Full Drive folder: [Open folder](PASTE_DRIVE_LINK_HERE)

---

## Pin Summary
| Node | Component | Pin |
|------|-----------|-----|
| Gateway | Attention LED (provisioning indicator) | GPIO 19 (TODO: confirm in `common/led/app_ledattn.h`) |
| Sensor | LDR module (digital output) | TODO |
| Sensor | Attention LED | TODO |
| Switch | Relay input | TODO |
| Switch | Attention LED | TODO |

---

## System Overview
The three nodes are linked as follows:

    User (browser) --Wi-Fi--> Gateway --BLE mesh--> Switch <--BLE mesh-- Light Sensor
                              (OnOff Client)      (OnOff Server        (OnOff Server)
                                                   and Client)

- **User commands:** the user opens the gateway web page and toggles the
  switch. The gateway sends a Generic OnOff Set message to the mesh.
- **Light notifications:** the light sensor publishes a bright/dark status
  as a Generic OnOff message when the light level changes.
- **Switch:** receives both kinds of messages and turns the relay ON or OFF.

BLE mesh models used:
| Node | Models |
|------|--------|
| Gateway | Configuration Server, Health Server, Generic OnOff Client |
| Light Sensor | Configuration Server, Health Server, Generic OnOff Server |
| Switch | Configuration Server, Health Server, Generic OnOff Server, Generic OnOff Client |

---

## 1. MCU: How It Works
A microcontroller (MCU) is a small computer on one chip: CPU, flash memory,
RAM, and peripherals (GPIO, I2C, UART, Wi-Fi, Bluetooth).

| Node | MCU / Board | Notes |
|------|-------------|-------|
| Gateway | ESP32 (`esp32dev`, ESP32 DevKitC) | Wi-Fi and Bluetooth used at the same time, console at 115200 baud |
| Light Sensor | TODO | TODO |
| Switch | TODO | TODO |

### Boot sequence (all nodes)
1. The ROM bootloader loads the second-stage bootloader from flash.
2. The bootloader starts the application from the `factory` partition.
3. ESP-IDF initializes the system, starts FreeRTOS, and calls `app_main()`.

### Gateway: `app_main()` flow
| Step | Code | What it does |
|------|------|--------------|
| 1 | `appled_init()` | Sets up the attention LED GPIO |
| 2 | `appweb_init(appble_set_switch)` | Gives the web server the function to call when the user toggles the switch |
| 3 | `appip_connect_wifi(p)` | Initializes NVS, the network stack, and Wi-Fi in station mode, then connects using `WIFI_SSID` and `WIFI_PASS` |
| 4 | `init_ble(cbs)` | Initializes Bluetooth, registers the BLE mesh handlers, creates the node, and enables provisioning over advertising (PB-ADV) and GATT (PB-GATT) |

When Wi-Fi gets an IP address, `wifi_connected()` runs and starts the web
server. If Wi-Fi fails 5 times in a row, `wifi_failed()` logs an error.

### Gateway: BLE mesh configuration
| Setting | Value |
|---------|-------|
| Company ID | `0x02E5` (Espressif) |
| Provisioning | PB-ADV and PB-GATT, node role (not a provisioner) |
| Relay | Disabled |
| GATT proxy | Enabled |
| Default TTL | 7 |
| Elements | 1 element with 3 models (Configuration Server, Generic OnOff Client, Health Server) |
| Device UUID | Read from the chip by `appble_get_dev_uuid()` |

### Gateway: sending a command
1. The user submits the web form (HTTP POST to `/`).
2. The handler reads `switch_state=ON` or `switch_state=OFF` from the body.
3. It calls `appble_set_switch(bool)`.
4. If the OnOff client has no publish address yet, the gateway logs a warning
   and sends nothing. The publish address is set in the nRF Mesh app.
5. Otherwise it publishes a `GEN_ONOFF_SET_UNACK` message with 2 bytes: the
   ON/OFF value and a transaction ID (TID) that increases on every message.

### Gateway: web server
| Item | Value |
|------|-------|
| Library | `esp_http_server` |
| `GET /` | Returns the Smart Switch page with a toggle slider |
| `POST /` | Reads the new state and sends it to the mesh |
| Page | One HTML page with inline CSS, shows the current state (ON green, OFF gray) |
| Wi-Fi credentials | Passed at build time from the environment variables `WIFI_SSID` and `WIFI_PASS` (not stored in the repository) |

### Partition table (gateway)
| Name | Type | Offset | Size | Purpose |
|------|------|--------|------|---------|
| nvs | data/nvs | 0x9000 | 16 KB | Settings and mesh data |
| otadata | data/ota | 0xD000 | 8 KB | OTA slot info |
| phy_init | data/phy | 0xF000 | 4 KB | RF calibration data |
| factory | app/factory | 0x10000 | 2 MB | Firmware |

The firmware is larger than the 1 MB default app size because of Wi-Fi,
Bluetooth, and BLE mesh, so the app partition is set to 2 MB.

### Light Sensor and Switch
TODO: add the `app_main()` flow, pins, and how the LDR is read and how the
relay is driven, after the code of both nodes is final.

### Peripherals used
| Peripheral | Gateway | Sensor | Switch |
|------------|---------|--------|--------|
| GPIO output | Attention LED | TODO | Relay, attention LED |
| GPIO input | None | LDR module (DO) | None |
| Wi-Fi | Connects to the home router, runs the web server | None | None |
| Bluetooth (BLE mesh) | Yes | Yes | Yes |
| NVS (flash) | Yes | Yes | Yes |

---

## 2. FreeRTOS
FreeRTOS is the real-time operating system built into ESP-IDF. It lets the MCU
run several tasks "at the same time" through a scheduler.

Where it appears in the gateway:
- ESP-IDF starts `app_main()` as a FreeRTOS task.
- Wi-Fi, the Bluetooth stack, and the BLE mesh stack each run in their own
  internal tasks.
- `esp_http_server` runs its own task, so the web page keeps working while
  the BLE mesh runs.
- Events (Wi-Fi connected, Wi-Fi disconnected, got IP) reach the code through
  the ESP-IDF event loop, not by polling. This is the `event_handler()`
  function in `app_ip.c`.
- BLE mesh callbacks (provisioning, configuration, health, generic client) are
  called by the mesh stack when an event happens.

Core concepts:
| Concept | Meaning |
|---------|---------|
| Task | An independent function with its own stack and priority |
| Scheduler | Decides which task runs, based on priority |
| Event loop | Delivers system events (Wi-Fi, IP) to handler functions |
| Queue | Safely passes data between tasks |
| Mutex / semaphore | Protects shared resources |

Light Sensor and Switch: TODO (for example, the task that reads the LDR
every second).

---

## 3. Firmware CI/CD
CI/CD automatically checks every change pushed to GitHub.

### Unit Testing
- Run tests with:

      pio test

- Logic that does not need hardware can be tested on its own.
- TODO: state which test file(s) were added (the `gateway/test/` folder
  exists).

### Static Code Analysis
- Static analysis finds bugs without running the code.
- Run with PlatformIO's built-in checker, inside each node folder:

      pio check

### Build Check (CI)
- A GitHub Actions workflow can run the build and the check on every push.
- Basic pipeline: **push -> `pio run` (build) -> `pio test` -> `pio check`**.
- TODO: confirm that `.github/workflows/build.yml` is in the repository.

---

## 4. Design and Development of ES/IoT
An embedded/IoT system has four layers. This is how the project maps to them:

| Layer | In this project |
|-------|-----------------|
| Device (sensing and acting) | Light sensor (LDR), switch (relay) |
| Connectivity | BLE mesh between the nodes, Wi-Fi from the gateway to the home router |
| Gateway | ESP32 gateway that connects the IP network (Wi-Fi) to the BLE mesh network |
| Application | Gateway web page (control) and nRF Mesh app (provisioning and configuration) |

Why BLE mesh: the sensor and the switch can be in different rooms and still
talk to each other without a router, and the gateway only translates web
requests into mesh messages.

Development flow used:
1. Define requirements (control the switch from a web page and from a light
   sensor).
2. Split the work: one node per member, shared code in `common/`.
3. Write the firmware (ESP-IDF through PlatformIO).
4. Provision and configure the nodes with nRF Mesh.
5. Test the four scenarios below.
6. Document (this README).

---

## BLE Mesh Setup and Testing

### Build and flash
Run from inside the node folder. The gateway needs the Wi-Fi name and
password as environment variables (use a 2.4 GHz network):

    cd gateway
    export WIFI_SSID='"<your_ssid>"'
    export WIFI_PASS='"<your_password>"'
    pio run -t upload
    pio device monitor

On Windows PowerShell:

    $env:WIFI_SSID='"<your_ssid>"'
    $env:WIFI_PASS='"<your_password>"'

The sensor and the switch are flashed the same way from their own folders.

### Provisioning with nRF Mesh
1. Power up the three nodes and open the **nRF Mesh** app.
2. Go to the Network tab and tap **+**. The nodes appear as `ESP-BLE-MESH`.
3. Select a node. Its attention LED turns on, so you know which one it is.
4. Rename it (`gateway`, `sensor`, `switch`) and tap **Provision**.
5. Add an application key and mark the node as **Configured**.
6. Bind the application key to the models:
   - **Gateway:** Generic OnOff Client.
   - **Switch:** Generic OnOff Server and Generic OnOff Client.
   - **Light Sensor:** Generic OnOff Server.
7. Set the publication:
   - **Gateway** Generic OnOff Client publishes to the switch (without this,
     the gateway logs "no publish address set").
   - **Light Sensor** Generic OnOff Server publishes to All Nodes.

### Test scenarios
| # | Test | Expected result |
|---|------|-----------------|
| 1 | Open the gateway IP in a browser and turn the slider ON | Serial log shows "user requested switch ON" and "sent OnOff ON"; the switch turns the relay ON |
| 2 | Turn the slider OFF | The switch turns the relay OFF |
| 3 | Put the light sensor in the dark | The switch turns the relay ON |
| 4 | Put the light sensor in the light | The switch turns the relay OFF |

---

## Repository Structure
    bca152-esp32-ble-smarthome/
    |-- common/
    |   |-- ble/       app_blecommon.c/.h (BLE handlers shared by all nodes)
    |   `-- led/       app_ledattn.c/.h (attention LED)
    |-- gateway/       Wi-Fi, web server, BLE mesh OnOff client
    |   |-- include/   app_ble.h, app_ip.h, app_web.h
    |   |-- src/       main.c, app_ble.c, app_ip.c, app_web.c
    |   |-- test/
    |   |-- partitions.csv
    |   `-- platformio.ini
    |-- sensor/        Light sensor node
    |-- switch/        Relay switch node
    |-- .gitignore
    `-- README.md      This file

## Results
- The gateway firmware builds, runs, and logs "gateway starting".
- TODO (update after testing): Wi-Fi connection of the gateway.
- TODO (update after testing): web page ON/OFF reaches the switch over BLE
  mesh.
- TODO (update after testing): light sensor controls the switch.
- See the [Demo Videos and Pictures](#demo-videos-and-pictures) section for
  proof.
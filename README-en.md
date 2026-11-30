# Codex USB Dashboard

[中文](README.md) | English

This project uses an ESP32-S3-Touch-AMOLED-2.16 display and a USB bridge running on a Mac to show Codex usage and session status.

When Codex Monitor provides data, the display shows the remaining percentages for the primary and secondary usage windows, the number of active sessions, and the elapsed time of the earliest active turn. It shows `CHECK CODEX` when a hook observes a permission request; otherwise, it shows `Unknown`.

## Communication architecture

```mermaid
flowchart LR
    Codex[Codex client] -->|Local session records| Monitor[Codex Monitor]
    Monitor -->|Account usage via App Server| Server[Codex App Server]
    Codex -->|Permission and turn lifecycle hooks| Hook[Hook probe]
    Hook -->|Event metadata| Events[Local event log]
    Monitor -->|Local HTTP snapshot| Bridge[Mac USB bridge]
    Events -->|Approval signal| Bridge
    Bridge -->|USB serial: JSON lines| ESP[ESP32-S3 firmware]
    ESP -->|LVGL and Waveshare BSP| Display[AMOLED display]
```

Codex Monitor is a separate third-party application. It infers active sessions from local records and obtains available account usage snapshots through App Server. The bridge reads its local HTTP endpoint and the hook event log, then sends a compact JSON message over USB. The ESP32 parses the message and updates the display. The hook and monitor cannot guarantee coverage of every approval or session; see the limitations below.

## File structure

```text
.
├── main/
│   ├── main.c                         # ESP32 display, USB input and JSON parsing
│   ├── CMakeLists.txt                 # Firmware component configuration
│   └── idf_component.yml              # ESP-IDF component dependencies
├── host/
│   ├── bridge.py                      # Mac snapshot and event bridge
│   ├── hook-probe.sh                  # Records hook event metadata
│   ├── test_approval.py               # Approval event tests
│   └── (local hook and launchd configurations are not uploaded)
├── CMakeLists.txt                     # ESP-IDF project entry point
├── sdkconfig.defaults                 # ESP32-S3 and display defaults
├── dependencies.lock                  # Locked ESP-IDF component dependencies
├── README.md                          # Chinese documentation
└── README-en.md                       # English documentation
```

The local workspace may also contain downloaded or generated material such as `build/`, `managed_components/`, `sdkconfig`, logs, hook event records, `vendor-codex-monitor/`, and `vendor-desktop-observer/`. These are not part of the core source tree above. `.gitignore` excludes them and machine-specific hook and launchd configurations; other users must configure those for their own installation.

## Components and technologies

| Component | Purpose |
| --- | --- |
| ESP32-S3-Touch-AMOLED-2.16 | ESP32-S3 board with a 480 × 480 AMOLED display |
| ESP-IDF, FreeRTOS, CMake | Firmware builds, task scheduling, and device drivers |
| Waveshare BSP, LVGL 9 | Display initialization and dashboard rendering |
| USB Serial/JTAG, cJSON | USB serial input and JSON parsing |
| Python 3, pyserial | Reads snapshots and hook records on the Mac and sends data to the device |
| Codex Monitor, Codex App Server | Supplies active session and account usage information |
| Codex Hooks, shell, jq | Records minimal metadata for permission and turn lifecycle events |
| macOS launchd | Optionally starts and keeps the background services running after login |

## Build and flash

Open this directory as an ESP-IDF project in VS Code, select ESP32-S3 and the board's USB serial port, then build and flash using ESP-IDF. The project uses the official Waveshare BSP and LVGL components, which ESP-IDF downloads on the first build.

## Run the bridge on a Mac

Start the local Codex Monitor first (default address: `http://127.0.0.1:4201`), install `pyserial` in the Python environment used by the bridge, and run:

```sh
python3 host/bridge.py --port /dev/cu.usbmodem1101
```

The serial port name can change when the board is reconnected; select the current `/dev/cu.*` device. The bridge waits one second after each read and transmission, so the actual interval also includes processing time. The display shows the active session count and the elapsed time of the earliest active turn. Codex Monitor applies a time limit to its activity filter and does not provide a reliable approval count.

On the configured Mac, the `com.codex-monitor.server` and `com.codex-monitor.bridge` user login services start automatically at login. Stop the bridge service before flashing or opening a serial monitor, then start it again afterward. Service configuration files are in `host/`; if the serial port name changes, update the installed bridge service configuration. Data sent over USB includes percentages, window lengths, the active count, elapsed time, and the approval signal; credentials remain on the Mac. If the device receives no updates for 30 seconds, it displays `HOST DISCONNECTED`.

```sh
launchctl bootout gui/$(id -u)/com.codex-monitor.bridge
launchctl bootstrap gui/$(id -u) ~/Library/LaunchAgents/com.codex-monitor.bridge.plist
```

## Data coverage

Codex Monitor infers activity from local session records. Sessions without local records may not be detected, and long-running tasks may be omitted after the activity window expires. A trusted user-level hook can observe some permission requests, but it does not cover every approval type. To avoid clearing an alert when another concurrent tool finishes, `CHECK CODEX` remains visible until the corresponding turn ends or is interrupted. It may therefore remain visible after an approval is handled or after an abnormal exit. `Unknown` does not mean that there are no pending approvals. Usage availability depends on the account and authentication method.

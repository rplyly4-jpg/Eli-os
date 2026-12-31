# ELI OS — Eli Dark Signal Technology

![ELI OS running on the Waveshare ESP32-S3-Touch-AMOLED-1.64](docs/media/eli-os-board.jpg)

![ELI OS menu on a clean black background](docs/images/eli-os-menu-black.webp)

**There was no operating system for this board — so we built one for you.**

**ELI OS v2.6** is a cyberpunk touch operating-system-style firmware for the
**Waveshare ESP32-S3-Touch-AMOLED-1.64**. It turns the board into a pocket
wireless-awareness, connectivity, off-grid messaging and phone-terminal
companion device — with a live radar home screen, a phone-like status bar and
notification shade, and **6 categories with 10 tools each**.

> **This is my first public project.** It was built and flashed on real
> hardware, and it is still growing. If you find a problem, have an idea, or
> want support for another board, you are warmly invited to open an issue or
> send a message. More projects are coming soon — hope you enjoy!

Created by **Eli — Eli Dark Signal Technology**.

---

## Highlights

- **Live radar home screen** — real asynchronous Wi-Fi scans about every
  4 seconds. Blips are the strongest access points found: distance from the
  center follows signal strength (RSSI), size follows strength, red means an
  open network. Tap the radar to open the full live Antenna Radar list.
  There is no compass on this board, so ELI OS does not fake a direction —
  blip angle is a stable spread derived from each BSSID, and distance is an
  estimate from RSSI.
- **Phone-like interface** — status bar on every screen (battery, clock,
  Wi-Fi/Bluetooth/AP indicators, settings gear), swipe down from the top for
  the notification / quick-settings shade (brightness, shortcuts, bridge
  state), swipe up to close.
- **6 categories × 10 tools** — SCAN, DEFEND, CONNECT, MESSAGES, EXTRAS,
  SYSTEM. Clean tool names, no numbering, scrollable touch lists.
- **Off-grid messaging** — ESP-NOW broadcast messages (HELLO, OK, SOS, MEET,
  HELP, YES, NO) with an inbox, no router or internet needed. Range grows
  with a better antenna or a repeater board.
- **Phone-terminal bridge (EXTRAS)** — connect **Termux**, **NetHunter** or
  **StrykerOSS** on your phone to the board over its own access point and
  control it with a fixed, safe command set (see below).
- **6 languages** — English, Russian, Arabic, Spanish, French and German
  category labels, saved in settings. Arabic/Russian are currently Latin
  transliteration because the built-in font has no glyphs for those scripts
  yet; native-script fonts are on the roadmap.
- **ELI DARK SIGNAL boot logo**, battery percentage/voltage/bar with
  USB/charging detection, persistent brightness, TF/microSD storage info,
  IMU sensors with pitch/roll, and an About screen.

## The 6 categories — where everything lives

### SCAN — see the air around you
Wi-Fi Analyzer (networks with BSSID, channel, encryption and the quietest
channel) · BLE Scanner (Bluetooth LE devices with estimated distance) ·
Antenna Radar (live list: name, dBm, channel, encryption, estimated
distance) · Air Monitor (listen-only frame counts per channel 1–13 and the
busiest channel) · Channel Map · Signal Meter · Hidden Nets (hidden SSIDs
listed by BSSID) · Sensors (QMI8658 accelerometer/gyroscope) · Tilt / IMU
(pitch and roll in degrees) · Open-Net Audit (open networks listed by name).

### DEFEND — watch your own environment
Air Monitor · Probe Watch · Rogue AP Watch (duplicate network names listed
with their BSSIDs, so a look-alike access point stands out) · Open-Net Audit
· BLE Privacy · Battery Guard · Integrity (firmware size, free OTA space,
chip temperature, reset reason) · Hotspot · Channel Map · Battery.

### CONNECT — link up
Hotspot (`ELI-DARK-SIGNAL` access point) · AP Clients (connected stations
with MAC and RSSI) · Wi-Fi Analyzer · BLE Scanner · Net Info (radio channel,
TX power) · ESP-NOW Ping · Link Test (strongest AP, quietest channel,
ESP-NOW counters) · Power / USB (voltage, chip temperature, uptime) ·
Antenna Radar · Inbox.

### MESSAGES — off-grid, no router
Inbox · Send HELLO · Send OK · Send SOS · Send MEET · Send HELP · Send YES ·
Send NO · Clear Inbox · Msg Channel (ESP-NOW peers, sent/received counters,
MAC). Messages travel board-to-board over ESP-NOW; a second board, a better
antenna or a repeater extends the range.

### EXTRAS — Termux / NetHunter / StrykerOSS bridge
Start Bridge · NetHunter · StrykerOSS · Connect Guide · Commands ·
Script eli.sh · Bridge Status · Security · Stop Bridge · AP Clients.

Honest technical limit: the ESP32-S3 cannot run Termux, NetHunter or
StrykerOSS itself (it has no Android/Linux). Instead, ELI OS **bridges** to
them: tapping Start Bridge, NetHunter or StrykerOSS starts the board's access
point `ELI-DARK-SIGNAL` (default password `elios1234` — change it in the
source before relying on it) plus a TCP command server at
`192.168.4.1:8023`. Join that Wi-Fi from the phone, open the terminal of
Termux / NetHunter / StrykerOSS, run:

```sh
pkg install netcat-openbsd   # Termux only, once
nc 192.168.4.1 8023
help
```

Fixed safe commands only — there is **no shell and no arbitrary code
execution on the board**: `help`, `status`, `batt`, `wifi` (last live scan),
`sensors`, `storage`, `clients`, `brightness N`, `msg TEXT` (posts to the
board inbox), `echo`, `ping`, `version`, `stop`, `reboot`. One client at a
time; trusted devices only, because anyone on the access point who knows the
password can send these commands. A helper script for Termux is included at
[`termux/eli.sh`](termux/eli.sh) (`sh eli.sh status`, `sh eli.sh msg "hello"`,
or interactive with no arguments). The live radar pauses while the access
point is up (same radio) and resumes after `stop`.

### SYSTEM — the device itself
Battery · Sensors · Storage TF (card info and root file listing) · System ·
Settings · Brightness · Language · Touch Test (live touch coordinates) ·
Reboot · About (Eli Dark Signal Technology, version, supported hardware).

## Supported boards

| Board | Status |
|---|---|
| **Waveshare ESP32-S3-Touch-AMOLED-1.64** — ESP32-S3R8, 16 MB flash, 8 MB PSRAM, 1.64" 280×456 CO5300 QSPI AMOLED, FT3168 touch, QMI8658 IMU, TF slot, 3.7 V battery | ✅ **Supported — built, flashed and verified on real hardware** |
| Waveshare ESP32-S3-Touch-AMOLED-1.75 — 466×466 CO5300, CST9217 touch, 16 MB / 8 MB | 🛠️ Same chip family — adaptation + testing needed |
| Waveshare ESP32-S3-Touch-AMOLED-1.8 — 368×448 SH8601/CO5300, FT3168/CST820 touch, 16 MB / 8 MB | 🛠️ Same chip family — needs display/pin adaptation and on-device testing before it can be called supported |
| Waveshare ESP32-S3-Touch-AMOLED-1.91 — 240×536 RM67162, FT3168 touch, 16 MB / 8 MB | 🛠️ Same chip family — adaptation + testing needed |
| Waveshare ESP32-S3-Touch-AMOLED-2.06 — 410×502 CO5300, FT3168 touch, 32 MB / 8 MB | 🛠️ Same chip family — adaptation + testing needed |
| Waveshare ESP32-S3-Touch-AMOLED-2.16 — 480×480 CO5300, CST9220 touch, 16 MB / 8 MB | 🛠️ Same chip family — adaptation + testing needed |
| Waveshare ESP32-S3-Touch-AMOLED-2.41 — 600×450 RM690B0, FT6336 touch, 16 MB / 8 MB | 🛠️ Same chip family — adaptation + testing needed |
| LilyGO T-Display-S3 AMOLED — 240×536 RM67162, CST816S touch, 16 MB / 8 MB | 🛠️ Same chip family — adaptation + testing needed |
| LilyGO T4 S3 — 2.41" 600×450 QSPI AMOLED touch, 16 MB / 8 MB | 🛠️ Same chip family — adaptation + testing needed |
| Other ESP32-S3 boards with 16 MB flash, PSRAM and a QSPI AMOLED display | 🛠️ Portable in principle — display driver, resolution, touch controller and pin map must be adapted |
| ESP32-S3 boards with a different display/touch (SPI TFT, different touch chip) | 🔭 Future port — driver and layout work required |

ELI OS was created for boards matching the first row. Ports to the other
boards above are planned; they are **not** promised as working until each one
is adapted and tested on the real board. If you own one of them and want to
help test a port, open an issue — that is exactly the kind of message this
first project welcomes.

### Hardware notes (verified board)
ESP32-S3R8 · 16 MB flash · 8 MB PSRAM · 280×456 CO5300 QSPI AMOLED ·
FT3168 capacitive touch (I2C SDA 47 / SCL 48) · QMI8658 IMU · TF/microSD
slot · 3.7 V battery connector · USB-C (native USB serial) · BOOT and RST
buttons · external antenna connector · exposed GPIO.

## Build and flash

Requirements: VS Code with the PlatformIO extension (or PlatformIO Core).

```sh
pio run                 # build
pio run -t upload       # flash over USB-C
pio device monitor      # serial log, 115200 baud
```

Or in VS Code: open this folder, then use PlatformIO **Upload and Monitor**.
If the board does not enter download mode, hold **BOOT**, press and release
**RST**, then release **BOOT**, and upload again. Erase the flash first
(PlatformIO task "Erase Flash") only if you want a full format.

A successful boot logs the touch and IMU detection and an
`ELI OS ready` line with flash/PSRAM sizes, followed by live
`RADAR scan` lines as the home radar finds access points.

## Project layout

- `src/main.cpp` — the whole firmware (LVGL interface, radar, tools, bridge)
- `src/logo.h` — ELI DARK SIGNAL boot logo image
- `src/lv_conf.h` — LVGL configuration
- `boards/waveshare-amoled-164.json` — PlatformIO board definition
- `platformio.ini` — build configuration (16 MB flash, PSRAM, libraries)
- `termux/eli.sh` — Termux helper script for the bridge
- `docs/images/` — project photos
- `CHANGELOG.md` — version history from v1.0 to v2.6

## Safety and lawful use

ELI OS is a defensive awareness and connectivity tool. Scanning, monitoring
and auditing features are for **your own networks and devices, or networks
you are authorized to test**. It does not attack, deauthenticate, intercept
or capture credentials from other people's networks. Distances are RSSI
estimates, not measurements. Change the default access-point password in the
source, and only let trusted devices join the bridge.

## Support and donations

This is a first project, built with love and a lot of late nights. A
donation / sponsorship link will be connected to this repository through
GitHub Sponsors once the payout account is linked by the owner — bank or
payment-account details are never published in this repository. Until then,
the best support is a star, a test report from your board, or a message with
an idea.

## Feedback

Found a bug? Want a board supported, a language improved, or a tool added?
Open an issue or send a message — every report helps the next version.

**More projects soon — hope you enjoy!**
— Eli, Eli Dark Signal Technology

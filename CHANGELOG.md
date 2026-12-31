# ELI OS — Waveshare ESP32-S3-Touch-AMOLED-1.64

Firmware v1.0, built successfully (1,150,573 bytes flash, 44.1% RAM).

Features: LVGL touch home screen, uptime clock, battery voltage/percent/bar
(ADC GPIO4 x3 divider, USB/charging detection), menu: Battery, Sensors
(QMI8658), Wi-Fi scan, TF/SD storage, System info, About, brightness slider
persisted in NVS.

Hardware: ESP32-S3R8, 16MB flash, 8MB PSRAM, 280x456 CO5300 QSPI AMOLED,
FT3168 touch I2C SDA47/SCL48.

Files: eli-os-merged-16mb.bin (flash at 0x0), src/main.cpp, platformio.ini,
boards/waveshare-amoled-164.json.

Flash: VS Code + PlatformIO > Open folder > Upload arrow. Erase first via
PlatformIO task "Erase Flash" if formatting is required.
Recovery: hold BOOT, press RESET, release RESET, release BOOT.

## v1.1 (2026-12-31)
Pink-screen fix: Dev Device Pins header used outdated Arduino_CO5300
signature (missing IPS arg) so 280/456 landed in ips/width. Now constructed
directly: CO5300(bus,21,0,false,280,456,20,0,180,24), LVGL rounder callback
(even alignment), internal-RAM draw buffers.
Added: Wi-Fi analyzer (BSSID/channel/encryption/quietest channel), BLE
scanner with distance estimate, Antenna radar (Wi-Fi + distance), Air
Monitor (listen-only promiscuous frame counts ch1-13), Hotspot AP
ELI-DARK-SIGNAL, About Eli Dark Signal Technology, brightness on home.
Flashed on Eli PC via PlatformIO: SUCCESS, 1,734,336 bytes, hash verified.

## v1.2
- Status bar on every screen: Wi-Fi, battery %/charging, clock, settings gear
- Swipe down from top: notifications shade with brightness, Settings, Close; swipe up closes
- Menu in 4 categories: SCAN / DEFEND / CONNECT / SYSTEM
- Settings screen: brightness, language note, About
- Off-grid Messages via ESP-NOW broadcast ch1 (HELLO/OK/SOS, inbox), no router needed; range grows with antenna/repeater

## v1.3 (2026-12-31)
- 5 categories: SCAN / DEFEND / CONNECT / MESSAGES (separate, envelope icon) / SYSTEM
- Splash logo ELI DARK SIGNAL TECHNOLOGY (procedural red signal rings), tap/auto to home
- Settings: brightness, language cycle EN/HE/RU/AR/ES persisted in NVS
  (category labels transliterated - built-in font lacks HE/AR/RU glyphs), About
- About: Created by Eli, ELI OS v1.3, support list, more projects soon
- Touch: I2C 100kHz, FT3168 active-mode wake, event-flag check, on-screen touch coords diag, I2C scan to serial
- Build: SUCCESS, flash 1,745,249 bytes, RAM 57.4%

## v1.4 (2026-12-31)
- Real ELI DARK SIGNAL logo image (248x248 RGB565, src/logo.h) on splash, tap/auto to home
- Menu as agreed: status bar top, swipe-down shade, 5 categories, each with 10 tools (scrollable list)
  - SCAN: Wi-Fi Analyzer, BLE Scanner, Antenna Radar, Air Monitor, Channel Map, Signal Meter, Hidden Nets, Tilt/IMU, Open-Net Audit (+Sensors via Tilt)
  - DEFEND: Air Monitor, Probe Watch, Rogue AP Watch, Open-Net Audit, BLE Privacy, Battery Guard, Integrity, Hotspot, Channel Map, Battery
  - CONNECT: Hotspot, AP Clients, Wi-Fi, BLE, Net Info, ESP-NOW Ping, Repeater Guide, USB Info, Antenna Radar, Inbox
  - MESSAGES: Inbox, HELLO/OK/SOS/MEET/HELP/YES/NO, Clear Inbox, Msg Channel (off-grid ESP-NOW)
  - SYSTEM: Battery, Sensors, Storage TF, System, Settings, Brightness, Language, Touch Test, Reboot, About
- Touch: FT3168 event filter (down/contact only), threshold/active-period/ctrl regs, live touch:x,y diag on home
- Build: SUCCESS, flash 1,875,857 bytes, RAM 57.4%

## v1.5 (2026-12-31) — touch/menu fix
Root cause: LV_TICK_CUSTOM was 0 and loop() never called lv_tick_inc(),
so LVGL time was frozen: timers, animations and indev (touch) polling
never ran; splash logo never auto-advanced, clock stuck 00:00:00.
Fix: LV_TICK_CUSTOM=1 (millis), splash fallback in loop(), splash/logo
clickable, I2C 400kHz (per Dev Device Pins header), FT3168 factory
defaults except active power mode, no-touch count sentinel rejected,
last touch point retained on release, status-bar gear tappable -> Settings.
Build: SUCCESS, flash 1,875,981 bytes, RAM 57.4%.

## v1.6 (2026-12-31) — touch/menu verification
- I2C back to 100kHz (Waveshare FT3168/QMI8658 examples)
- Touch diag line on top layer (visible on every screen), shows
  "touch: FT3168 OK" / "NOT FOUND" from I2C scan, live touch:x,y,
  serial TOUCH log
- BOOT button fallback navigation (splash>home>menu>home, else menu)
- Category list explicitly scrollable vertical
- Visible v1.6 on splash/home/About so change is obvious
- Build: SUCCESS, flash 1,876,461 bytes, RAM 57.4%

## v1.7 (2026-12-31) — touch I2C fix, verified on board
Serial monitor on Eli PC showed Wire requestFrom Error -1 every ~13s
in v1.6: FT3168 NACKs repeated-start reads. Fix: STOP between register
write and read (touch + IMU), Wire.setTimeOut(50).
Flashed via Upload and Monitor: boot scan "I2C device 0x38 / 0x6B / 0x7E",
"TOUCH FT3168 FOUND IMU FOUND", "ELI OS ready flash=16777216
psram=8386231 batt=4.81", no Wire errors after. Monitor left running:
physical tap logs "TOUCH x,y" to serial.

## v1.8 (2026-12-31) — menu redesign (touch already working, untouched)
Eli: menus unchanged, only touch works. Redesign, touch code untouched:
- Home is now a cyberpunk dashboard: clock, battery, and the 5 category
  tiles right on home (SCAN/DEFEND, CONNECT/SYSTEM, MESSAGES wide).
- Menu screen: big color tiles per category (cyan/red/green/amber/violet),
  "5 CATEGORIES - 10 TOOLS EACH", MESSAGES wide and separate with envelope.
- Category screen: colored title, "10 TOOLS - scroll down", numbered
  01-10 tool list with category-color borders.
- Shade: quick Menu + Messages buttons added.
- Messages screen: HELLO/OK/SOS + MEET/HELP/YES buttons.
- Touch diag line hidden (touch verified). Version v1.8 visible.
- Build: SUCCESS, flash 1,877,485 bytes, RAM 57.4%.

## v1.9 (2026-12-31) — category tools fix (only Battery opened)
Root cause: category buttons were created with event user_data=0, and
openCat() later called lv_obj_set_user_data() — which does NOT change the
user_data stored with the LV_EVENT_CLICKED callback. lv_event_get_user_data()
therefore always returned 0 = Battery, so every tool in every category
opened the Battery page.
Fix: openCat() records the real tool id per button (catBtnIds[10]);
catBtnCb() identifies the pressed button via lv_event_get_current_target()
and opens that id (openPageId). Serial logs "TOOL open id=N".
Also: slow scans (Wi-Fi/BLE/radar/monitor/channel/signal/hidden/tilt/
open-audit/rogue/probe/BLE-privacy) now show a "Working... Scanning"
page and refresh before blocking, so the screen does not look dead;
tool result page body is scrollable; inbox height capped; BLE init once;
ESP-NOW clean re-init on send; stale hotspot flag cleared on STA scans;
Language tool cycles language; Touch Test unhides touch:x,y diag;
button labels no longer clickable. Version v1.9 visible.
Build: SUCCESS, flash 1,878,729 bytes, RAM 57.4%.
Flashed on Eli PC via PlatformIO Upload and Monitor (COM4):
Wrote 1,879,248 bytes, Hash of data verified, Hard Reset,
serial "ELI OS ready flash=16777216 psram=8386231 batt=4.81".
Monitor left open: each tool tap logs "TOOL open id=N".

## v2.0 (2026-12-31) — menu as agreed concept + full check
Eli: menu must look like agreed at the start, full check everything works.
Home rebuilt to the cyberpunk concept image: status bar top (battery left,
clock center, Wi-Fi/Bluetooth right, settings gear, magenta divider;
swipe down = notifications shade), big radar (concentric cyan/magenta
rings, crosshair, blips, rotating magenta sweep, Wi-Fi center), info
strip (battery %/V, clock, USB/BATT, battery bar), 4 big angular neon
icon tiles SCAN/DEFEND/CONNECT/SYSTEM, MESSAGES wide separate off-grid
tile below. Angular tiles (radius 8) + neon glow shadows everywhere.
Full audit: 5 categories x 10 tools = 50 entries, all ids 0-39 mapped
(9=About via default), no out-of-range; screens home/menu/category/
page/settings/messages/shade/splash all wired; touch code untouched
(verified working). Version v2.0 visible splash/home/About/Integrity.
Build: SUCCESS, flash 1,826,385 bytes, RAM 57.4%.
Flashed on Eli PC via PlatformIO Upload and Monitor: writing completed,
monitor boot serial "I2C device 0x38 / 0x6B / 0x7E",
"TOUCH FT3168 FOUND IMU FOUND",
"ELI OS ready flash=16777216 psram=8386231 batt=4.80".
Monitor left open: taps log "TOUCH x,y", tools log "TOOL open id=N".
Not verified visually by agent: Eli photo of radar home + tile taps.

## v2.1 (2026-12-31) — numbers removed from tool lists
Eli: remove the numbers from each item. Category tool buttons now show
plain names (no 01-10 prefix); menu/category subtitles no longer show
tool counts; About lists categories without counts. Version v2.1 visible
splash/home/About/Integrity. Full audit re-run: 5 categories x 10 tools,
all ids 0-39 mapped (9=About via default), no out-of-range.
Local build: SUCCESS, flash 1,826,305 bytes, RAM 57.4%.
Flash on Eli PC started via PlatformIO Upload and Monitor; writing
observed in progress, final serial verification pending computer-control
approval timeout.

## v2.2 (2026-12-31) — live radar + serious tools
Home radar is now real: async Wi-Fi scan every ~4s while home (or a live
tool page) is open; blips are the strongest APs — ring = RSSI distance,
size = strength, red = open network, angle = stable BSSID spread (no
compass on this board, so no fake direction). "LIVE n AP" label on home;
tapping the radar opens the live Antenna Radar page, which auto-refreshes
each scan. Wi-Fi Analyzer / Channel Map / Signal Meter / Hidden Nets /
Open-Net Audit / Rogue AP Watch share the same live cache and refresh in
place (no more blocking rescans / fake lists: open and hidden networks and
duplicate-name BSSIDs are listed by name). Air Monitor reports per-channel
frame counts + busiest channel. Static filler replaced with real data:
Link Test (strongest AP, quietest channel, ESP-NOW TX/RX), Power/USB
(voltage, chip temp, uptime), Msg Channel (ESP-NOW peers, TX/RX, MAC),
Integrity (sketch/OTA space, temp, reset reason), AP Clients (station
MAC+RSSI list), Net Info (channel, TX power), Sensors pitch/roll degrees,
TF card root file listing, BLE svc/mfr flags.

## v2.3 (2026-12-31) — Termux bridge
The board cannot run Termux itself (ESP32-S3, no Android/Linux), so ELI OS
now bridges to Termux on the phone: CONNECT -> Termux Bridge starts the
ELI-DARK-SIGNAL AP (pass elios1234) plus a TCP command server on
192.168.4.1:8023. In Termux: `pkg install netcat-openbsd`, join the AP,
then `nc 192.168.4.1 8023` and type `help`. Fixed safe command set only
(no shell / arbitrary exec on the board): help, status, batt, wifi (last
live scan cache), sensors, storage, clients, brightness N, msg TEXT
(posts to board inbox), echo, ping, version, stop, reboot. One client at
a time; page on the board shows AP IP, client IP, RX/TX and last command,
refreshing every 2s. Radar live scan pauses while the AP is up (same
radio); `stop` from Termux (or toggling Hotspot off) closes bridge + AP.
Helper script for Termux: `termux/eli.sh` (interactive with no args, or
`sh eli.sh status`). Trusted devices only — anyone on the AP who knows
the password can send these commands.

## v2.4 (2026-12-31) — separate TERMUX category
Eli asked where the Termux bridge was added and wanted its own category.
TERMUX is now a 6th separate category with its own tile on home and menu
(keyboard icon, lime), alongside SCAN / DEFEND / CONNECT / MESSAGES /
SYSTEM — 6 categories x 10 tools. Home/menu tiles are now 2x3
(SCAN DEFEND / CONNECT MESSAGES / TERMUX SYSTEM); MESSAGES keeps its own
separate tile. The bridge moved out of CONNECT (ESP-NOW Ping is back
there). TERMUX tools: Start Bridge (AP + TCP 192.168.4.1:8023, live page),
Bridge Status (on/off, AP, clients, RX/TX, last cmd, auto-refresh),
Connect Guide (phone Wi-Fi, pkg install netcat-openbsd, nc, USB serial),
Commands (fixed safe command list), Script eli.sh (usage examples),
Stop Bridge (closes bridge + hotspot, radio free for radar/ESP-NOW),
Security (fixed commands, no shell, trusted devices, how to close),
AP Clients, Net Info, Hotspot. Notifications shade now also shows
Termux bridge state. Version v2.4 visible splash/home/About/Integrity.
Audit: 6x10 entries, ids 0-46 all mapped (9=About via default).
Local build: SUCCESS, flash 1,867,417 bytes, RAM 58.4%.

## v2.5 (2026-12-31) — EXTRAS (misc) category: Termux + NetHunter + StrykerOSS
Eli: Termux belongs under a miscellaneous category, and the two phone
tools he uses (NetHunter, StrykerOSS - blue lightning) must connect too.
Still 6 categories total: SCAN / DEFEND / CONNECT / MESSAGES / EXTRAS /
SYSTEM. The old TERMUX category is now EXTRAS (HE transliteration SHONOT,
RU RAZNOE, AR MUTANAWI, ES VARIOS; plus icon). EXTRAS tools: Start Bridge,
NetHunter, StrykerOSS, Connect Guide, Commands, Script eli.sh,
Bridge Status, Security, Stop Bridge, AP Clients.
Honest limit: the board cannot run Termux/NetHunter/StrykerOSS itself
(ESP32-S3, no Android/Linux). Tapping NetHunter or StrykerOSS starts the
same bridge (AP ELI-DARK-SIGNAL pass elios1234, TCP 192.168.4.1:8023)
and shows connect steps for that app's terminal: join the AP, open
NetHunter Terminal / Stryker Terminal, `nc 192.168.4.1 8023`, type `help`.
Same fixed safe command set for all three (no shell on the board);
pages auto-refresh clients/RX/TX. Version v2.5 visible splash/home/About.
Audit: 6x10 entries, ids 0-48 all mapped (9=About via default).
Local build: SUCCESS, flash 1,869,313 bytes, RAM 58.4%.

# Changelog

All notable changes to **ePaper Hub** are documented here.

## [Unreleased]

- Built a read-only X4 USB tool for firmware status, filtered logs and framebuffer capture.
- Hardened the Waveshare RP2350-ePaper-1.54 firmware: auto-fitted wide UI text, bounded low-battery latch recovery with charger-only detection, grace-window and self-stopping alarms persisted across deep sleep, generation-checked atomic settings with scratch registers moved out of the bootcode range, and display retry backoff.
- Fixed RP2350 log cadence across deep-sleep reboots, powered down audio after use, shortened no-card SD probes, enabled UTF-8 long file names, and switched battery percentage to a Li-ion curve.
- Split RP2350 settings, alarm, I2C bus and lunar helpers into modules, removed dead vocabulary/photo code and duplicate vendor files, gated debug commands, and moved the RP2350 firmware version onto the shared ledger (v0.9.23) with host unit tests.

## [v0.9.22] - 2026-12-15

- Keep the Waveshare clock footer readable during weather sync and when the gateway reports an alert.
- Move up the bookshelf with a double tap, open a book with a hold, and defer full refreshes while browsing the list.
- Recognize a held second tap as a long press and widen the window for two short taps.

## [v0.9.21] - 2026-12-15

- Hold the lower button on the Waveshare 1.54 to return to the clock. Hold both buttons to show the lock cover and power off.
- Configure the gateway address when building the Waveshare firmware or iOS companion. Devices with a saved custom address continue to use it.

## [v0.9.20] - 2026-12-14

- Choose a local lock screen on the X4. Keep a verified portrait copy of a selected frame photo, show book covers while reading, use a blank screen or follow gateway and native preferences.
- Issue, rotate and revoke individual X4 credentials. Existing readers retain their previous identity and authorization until a new credential is activated.

## [v0.9.19] - 2026-12-13

- Open the shared wireless library from X4 system settings and download books for offline reading.
- Preserve new EPUB uploads and convert existing text into paginated EPUB chapters on demand. Decode UTF-8 before trying legacy encoding detection.
- Search titles and distinguish original EPUBs from text editions in the gateway.

## [v0.9.18] - 2026-12-13

- Hold Next on the X4 menu to open system settings, install Chinese reading fonts over the LAN, or disconnect and reconnect the gateway.
- Generate a persistent random ID for new configurations. Existing readers keep their current identity until explicitly changed.
- Search and edit device profiles, remove and restore individual X4 readers, and cache three Chinese font families on the gateway.

## [v0.9.17] - 2026-12-13

- Configure X4 menu order, visibility, and initial selection per reader. The reader stores the menu with its offline snapshot.
- Resume the most recent book from the menu, with the SD browser as fallback and a long press to open CrossPoint Home.

## [v0.9.16] - 2026-12-13

- Fixed Waveshare 1.54 lock-screen wallpaper cutoff before sleep: raised `CONFIG_FREERTOS_HZ` to `1000`, rewrote `epd_wait_busy()` with `esp_timer` deadlines and non-zero tick waits (fixing `pdMS_TO_TICKS(5)==0` at 100Hz), and added `bsp_epd_shutdown()` (`0x10 0x01` SSD1681 deep sleep before cutting `PIN_EPD_PWR`).
- Fixed Waveshare 1.54 long-press being misread as short-press: captured true press-start timestamps in a GPIO edge ISR (including holds across wake/refresh), swallowed post-long-press release to prevent phantom short taps, lowered `PWR` long-press threshold from `1.2s` to `0.8s`, and fixed `led_confirm_blink()` state tracking.
- Eliminated Waveshare 1.54 UI freezes and lag: cached `.epf` CJK fonts in PSRAM, cached dashboard JSON (60s TTL, long-press `BOOT` to force refresh) and bookshelf metadata in RAM, switched text-mode transitions to partial refresh (full refresh every 12 partials or across photo mode), deferred NimBLE startup until after first frame, disabled BLE fallback on silent timer wakes, added backoff for failed diagnostic uploads, and enlarged NimBLE host task stack to `6 KB`.

## [v0.9.15] - 2026-12-13

- Show the six-item Hub menu after waking from a non-reader screen and resume the book after sleeping from a reader.
- Move the daily briefing to the first menu item and make the menu available without a cached snapshot.

## [v0.9.14] - 2026-12-12

- Published X4 OTA serial 12 on both channels. The photo frame supports full-screen portrait and landscape views, offline slideshows, and an optional sleep wallpaper.
- Added gateway settings for X4 slideshow timing, fit, and wallpaper. Readers apply the saved settings when they sync the photo frame.
- Added battery limits for slideshow playback and local verification of sleep wallpapers.

## [v0.9.13] - 2026-12-12

- Published X4 OTA serial 11 on both Pi channels. Readers can save vocabulary grades offline and sync them when fetching the next lesson.
- Shared the review schedule with the admin vocabulary page. The gateway handles repeated submissions once and prioritizes overdue words.
- Added daily X4 progress for the active deck to the web admin.

## [v0.9.12] - 2026-12-12

- Published X4 OTA serial 10 on both Pi channels. The six-item menu adds Mi Home status, offline vocabulary cards and a photo viewer.
- Added separate X4 switch permissions, short-lived single-use tickets and an on-device confirmation step. Control is off by default.
- Limited the lifetime of unacknowledged TCP data on Linux dashboard streams.

## [v0.9.11] - 2026-12-12

- Published X4 OTA serial 9 on both Pi channels. The new menu opens a full-screen calendar and daily briefing in portrait or landscape, with offline month navigation.
- Added optional lunar date, weather range, recent indoor readings and filtered host totals to compact snapshots. Corrected repeated leap months in the gateway lunar calendar.

## [v0.9.10] - 2026-12-12

- Published X4 OTA serial 8 on both Pi channels. Connected dashboards receive compact snapshots on demand, on settings changes and every five minutes. Exit and sleep close the stream.
- Added per-reader receipt status, a 32-character monochrome note and a power-saving opt-out. The Pi received a real v0.9.9 refresh before publication.

## [v0.9.9] - 2026-12-12

- Published X4 OTA serial 7 with host details, cached navigation and optional refresh on dashboard entry. The Pi received a v0.9.8 request before publication.
- Added reader-specific dashboard settings in Go and React. The compact snapshot includes optional disk, temperature and Docker metrics and filters hidden hosts before generating alerts.

## [v0.9.8] - 2026-12-12

- Published X4 OTA serial 6 on both Pi channels. The dashboard shows seven hosts in portrait and four in landscape, with larger Chinese text, two alert lines, snapshot and cache labels, and mapped front-button paging.
- Added checked host previews using the same monochrome drawing code as the X4.

## [v0.9.7] - 2026-12-12

- Published X4 OTA serial 5 on both channels. The update screen distinguishes missing releases, older offers, current versions and authentication errors. The Pi received a v0.9.7 refresh after the X4 upgraded from v0.9.5.
- Deployed the Go gateway and React UI on the Pi with the existing Python integrations and database.

- Reserved v0.9.5 for Xteink X4 (OTA serial 4) and v0.9.6 for Waveshare 1.54. The gateway received a real v0.9.5 refresh. Waveshare device testing is pending.
- Added an alert-first X4 dashboard with paging and a compact snapshot, configurable reader IDs, grouped Waveshare settings and BLE execution receipts.
- Added separate device views in the iOS app and mobile layouts in the React admin. The kiosk supports a read-only display mode.

- Added a Go HTTP gateway, SQLite device registry and telemetry, per-device OTA and signed X4 beta releases. Python integrations run over a private Unix socket.
- Built the React admin shell, device and release views and kiosk. Filtered calendar metadata out of photo listings.
- Built X4 r3 with version and battery reporting on snapshot refresh. Release builds now use versioned filenames.

- Reorganized the repository as `epaper-hub` with separate Waveshare, Xteink X4, and iPhone clients, shared API contracts, and a [documentation index](docs/README.md).
- Added a CrossPoint 2.0.0-based X4 dashboard with gateway refresh and offline microSD cache. r1 flashed on hardware. Dashboard and r1 to r2 OTA acceptance pending.
- Added signed X4 firmware releases served by the Pi gateway and grouped user documentation by product.

## [v0.9.2] - 2026-12-11

### Firmware
- **Typeface switching fixed** (Settings → 字体样式): the cycler now only walks families that ship a file for the current 16/20/24px size (previously a missing size silently snapped back to the first family alphabetically, so it looked stuck); every candidate is load-tested before being accepted; "同步资源" no longer overwrites the typeface picked on the device with the Web-Admin default; added an instant full-screen **font preview** after each switch (the EPF family only restyles CJK text in books / bookshelf / voice replies, system UI keeps the built-in font) and RTC blackbox breadcrumbs (`FONT n/m ok|bad|none|dir empty`).

---

## [v0.9.1] - 2026-12-11

### Firmware (`firmware/`, ESP-IDF v5.4.2)
- **Watchdog Hardening (4 Traps Eliminated)**: Lowered `gw_http_download_file()` socket timeout from `35s` (exceeding 30s TWDT!) to `12s`, lowered `gw_http_post_wav()` to `18s`, and added `esp_task_wdt_reset()` across Wi-Fi PCM audio streaming playback, `fetch_headers()`, and HTTP GET/POST entry points.
- **RTC Crash & Diagnostic Blackbox (`diag_log.c`)**: Added ~1 KB `RTC_NOINIT_ATTR` ring buffer (last 20 events) + live stage breadcrumb (`last_stage` / `crash_stage`) that survives Task/Interrupt WDT resets, software panics, and Deep Sleep; automatically uploads crash/WDT/voice/OTA diagnostics to `POST /api/v1/diag/report` on next connection (zero overhead during normal sleep).
- **Deep Sleep & Auto-Lock Fix**: Bulletproof `GPIO17` (`PIN_VBAT_HOLD`) RTC output latch + `ESP_PD_DOMAIN_RTC_PERIPH` kept ON + unconditional `AutoLock` honoring so 1-min clock refresh and 15-min screensaver work reliably on both battery and USB.

### Raspberry Pi Docker Gateway (`gateway/`)
- Added `device_diag_logs` SQLite table (auto-trimmed to latest 100 entries), `POST /api/v1/diag/report`, `GET/DELETE /api/admin/diag/logs`, and a live **"设备诊断黑匣子"** panel in Web Admin (`:8080` → OTA tab).

---

## [v0.9] - 2026-12-11 (v1.0 Release Candidate)

### Firmware (`firmware/`, ESP-IDF v5.4.2)
- **Deep Sleep & Auto-Lock Reliability Fix**: Explicitly keep `ESP_PD_DOMAIN_RTC_PERIPH` powered and route `PIN_VBAT_HOLD` (`GPIO17`) cleanly via RTC IO output HIGH + `rtc_gpio_hold_en` + `gpio_deep_sleep_hold_en` (plus RTC pull-ups on `BOOT`/`PWR`/`RTC_INT`), fixing battery cutoff during deep sleep so **1-minute clock refresh** and **15-minute auto lock-screen cover** fire reliably on both battery and USB.
- **Dual-Mode Networking & Multi-Wi-Fi**: 5-slot Wi-Fi NVS storage, `0.6s` RTC BSSID fast connect, RSSI-ranked auto-failover, and seamless NimBLE 5.0 transparent fallback via iPhone ZeroTier.
- **Brick-Proof Dual-Slot A/B OTA**: 15s direct Wi-Fi OTA and ~60s packet-verified BLE + ZeroTier offline OTA (`/sdcard/ota.bin` + SHA-256 verification + automatic bootloader rollback).
- **Audio & Voice AI**: Full ES8311 analog bias/VMID initialization, 1.2s energy VAD auto-stop, diagnostic peak/error codes, and 2-tone speaker volume feedback.
- **UX & Stability**: 30s hardware watchdog, 45ms hardware release debounce + LED blink confirmation, SSD1681 first-frame partial refresh fix, USB charging ⚡ icon + `-1.2°C` heat compensation, `2A AI Usage / 2B Host / 2C Mi Home / 2D LAN` subpages, direct Bookshelf open with `%` progress bar, and mastered-word skipping.

### Raspberry Pi Docker Gateway (`gateway/`, FastAPI + SQLite WAL)
- Mi Home anti-flap stabilization (2x retry + 3-consecutive-miss offline threshold + online-first alphabetical sorting).
- 4-turn 10-minute multi-turn AI context memory, OpenAI / DeepSeek / custom aggregator (`8317`) support, and 7-day per-day/per-model usage analytics.
- Daily 00:05 lunar tear-off calendar & 08:00 morning brief 1-bit rendering, 30-day telemetry auto-pruning, SQLite WAL, atomic file writes, and synced 1:1 `200×200` live web preview (Wi-Fi/BLE/⚡ toggles).

### Native iPhone App & WidgetKit (`ios/ePaperHubApp/`, SwiftUI)
- Upgraded to **4 Tabs (`Bridge / Remote / AI / Settings`)** with dedicated AI chat/voice/model-switcher/7-day-chart/push-to-screen tab.
- 0.5s 1-bit photo & Wi-Fi QR push, TXT/EPUB upload, 5-slot BLE Multi-Wi-Fi manager, reliable `.withResponse` BLE OTA streaming, 24h/7d telemetry charts, iOS push alerts for LAN host issues, iOS 17+ interactive Home Screen widget buttons, and 4 Chinese Siri AppIntents.

### Documentation & Design System (`docs/`)
- Redesigned 4-page print-ready A4 bilingual industrial SVG manual ([Waveshare user manual](docs/products/waveshare-154/manual.html)) with full EN/ZH SVG label switching and exact V1 hardware positions.
- Consolidated three-tier system architecture into [docs/architecture.md](docs/architecture.md) and organized per-platform interactive HTML mockups in [docs/mockups/](docs/mockups/index.html).

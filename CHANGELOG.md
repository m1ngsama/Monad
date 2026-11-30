# Changelog

Notable changes to Monad are listed here. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/). Monad has no tagged releases yet, so everything is under *Unreleased*. It builds on upstream CABadge firmware 7.9.23-timetiles-fix.

## [Unreleased]

### Added

- Control center rim: the battery level on the left arc, and a brightness dial on the right arc.
- Member card redrawn as a medallion with rim inscriptions.
- Wallpaper gallery as a round viewfinder, with a position arc on the bottom rim.
- Notifications in a band along the bottom rim.
- Functions panel as a dial: the wallpaper in a round window, with connection, apps and settings on an arc over the lower rim.
- Iris animation for sleep and wake.
- A rim progress ring that fills clockwise from 12 o'clock while a wallpaper uploads, hidden when the transfer ends, fails or is cancelled.
- Swipe from the left edge to go back on every detail page.
- Double tap the case while awake to return home.
- Dragging past the first or last home page, or past a drawer's end, meets growing resistance and springs back on release.
- Buttons shrink slightly while pressed and spring back on release.
- Pair with an iPhone from Settings > Bluetooth: the badge shows the six-digit code to confirm, remembers up to three phones, and sets its clock and time zone from the phone.
- iPhone notifications on the bottom rim: the app name only, or the caller for incoming calls, which stays until the call ends. Common Chinese characters (GB2312 level 1) are included at 18 px for app and contact names.
- Now Playing app: the paired iPhone's track, artist and player, progress on the rim, and previous, play/pause and next on the lower arc.
- Remote app: a Bluetooth camera shutter and media keys, as a standard HID consumer control that iPhone and Android accept without an app.
- Android notifications, calls, now playing and time through [Gadgetbridge](https://codeberg.org/Freeyourgadget/Gadgetbridge), which sees the badge as a Bangle.js. The badge is now named *Espruino CABadge* so Gadgetbridge recognises it.
- Battery voltage, uptime and abnormal resets on the device page.
- Bounded battery, temperature and reset log in NVS, with crashes kept separately.
- `tools/badge_monitor.py` to watch the badge over USB and read the on-board log.
- Charge state in the control center, inferred from voltage probes, with *USB power* shown while the board cannot charge.
- English README as the default, with the Chinese README in `README.zh-CN.md`.
- Contributing guide, security policy, code of conduct, issue and pull request templates.

### Changed

- Transitions are sent in 24-row bands from a worker pinned to core 0, raising drawer and card transitions from about 46 to 51 fps at the same 40 MHz panel clock.
- While the screen is off, the accelerometer is read every 40 ms and wallpaper and app services every 100 ms, halving LVGL load on core 1.
- After two minutes asleep, Wi-Fi and BLE advertising pause and resume on wake.
- `dependencies.lock` records the component versions the firmware actually builds with, so warm-cache builds no longer contact the registry.
- Font regeneration reuses committed glyphs byte for byte.
- The TLS root bundle uses the ESP-IDF common set, 38 major authorities including ISRG for BlueMap, instead of all 145; the bundle shrinks from about 68 KB to 17 KB.
- The 36 and 56 px display fonts carry only printable ASCII, since they only draw member names and the product name. The firmware image shrinks by 0.4 to 1.2 MB depending on the member name length.
- Repository layout: `firmware-v7/` is now `firmware/`, and `docs/` is split into `guide/`, `design/`, `records/` and `releases/` with English file names.

### Fixed

- Back buttons could be covered by page content, leaving the wallpaper page with no way back.
- The brightness dial captured every touch in the control center, so the drawer could not close.
- The device page health line was clipped by the settings viewport.
- Opening the serial port with DTR and RTS low reset the chip.

[Unreleased]: https://github.com/m1ngsama/Monad/compare/2700ace...main

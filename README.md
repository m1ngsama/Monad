<div align="center">

<img src="docs/images/monad/member-card.webp" width="240" alt="A member card from card.nbtca.space on the badge: NBTCA · SINCE 2018 curved along the top rim, the association logo in a teal ring, and the member's name and department below" />

# Monad

**Firmware for a round 360 × 360 ESP32-S3 badge, designed for the circle.**

[![Checks](https://github.com/m1ngsama/Monad/actions/workflows/repository.yml/badge.svg)](https://github.com/m1ngsama/Monad/actions/workflows/repository.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
[![ESP-IDF 6.1](https://img.shields.io/badge/ESP--IDF-6.1-e7352c.svg)](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/)
[![LVGL 9.4](https://img.shields.io/badge/LVGL-9.4-2b7bb9.svg)](https://lvgl.io)

English · [简体中文](README.zh-CN.md)

</div>

Monad is a personal firmware variant of [CABadge](https://github.com/nbtca/CABadge), the open-source badge of the NBT Computer Association. It runs on the same sealed V2.1 hardware and keeps upstream's PCB and enclosure. All the work here is in software: an interface redrawn around the round screen, smoother transitions, a lighter idle load, and tools that show what a badge you can no longer open is doing.

The name comes from Leibniz's *monad*, a simple, self-contained unit that mirrors the whole. A small round badge running on its own is one.

<p align="center">
  <img src="docs/images/monad/control-center.webp" width="240" alt="Control center: battery on the left rim, a brightness dial on the right rim" />
  <img src="docs/images/monad/gallery.webp" width="240" alt="Wallpaper gallery: the selection in a round viewfinder, neighbours at the sides, position on the bottom rim" />
  <br />
  <sub>Control center and wallpaper gallery, rendered offline with the firmware's own LVGL build and fonts.</sub>
</p>

## Contents

- [Highlights](#highlights)
- [Hardware](#hardware)
- [Getting started](#getting-started)
- [Repository layout](#repository-layout)
- [Relationship to upstream](#relationship-to-upstream)
- [Documentation](#documentation)
- [Contributing](#contributing)
- [Acknowledgements](#acknowledgements)
- [License](#license)

## Highlights

**Designed for the circle.** The rim carries state and controls, and the centre is left for content.

- The battery level fills the left rim from the bottom up. Brightness is a dial on the right rim: drag the knob along the edge.
- Until a member card is bound, the member page shows a default card in the same style as card.nbtca.space: the association logo in a glowing teal disc, NBTCA · MEMBER along the top rim, and NBTCA or the build's member name below.
- The wallpaper gallery is a round viewfinder. The neighbouring wallpapers show at the sides and the position is marked on the bottom rim.
- Notifications sit in a band along the bottom rim. Sleep and wake close and open like a camera iris.

**Easier to navigate.** Every detail page goes back with a swipe from the left edge, and back buttons always stay on top. While the screen is on, a double tap on the case returns home.

**Faster and lighter.** Measured on the board, with the panel kept at its rated 40 MHz:

| | Upstream | Monad |
| --- | ---: | ---: |
| Drawer and card transitions | ~46 fps | ~51 fps |
| LVGL load on core 1, screen off | ~39% | ~18% |
| Radios after 2 min asleep | on | paused, restored on wake |

**Connected to your phone.**

- Pair an iPhone from Settings > Bluetooth. The badge confirms a six-digit code, remembers up to three phones, and takes its clock and time zone from the phone.
- iPhone notifications arrive through ANCS as a disc that rises from the bottom rim with the app's colour, title and message.
- The member page shows your card from [card.nbtca.space](https://card.nbtca.space). Long-press to bind it by scanning a QR code, and it syncs over Wi-Fi every 30 minutes. Without Wi-Fi, Chrome on Android can send the card over Bluetooth. The card layers shift as you tilt the badge, and a tap flips it over.

**Safer on shared networks.** The wallpaper hotspot uses WPA2 with a fresh random password each time it opens. The badge's HTTP server rejects requests whose `Host` is not the badge itself, so a web page cannot reach it through DNS rebinding.

**Observable when sealed.** The device page shows battery voltage, uptime and abnormal resets. A fixed-size log in NVS keeps voltage, temperature and resets, and stores crashes separately so routine samples never push them out. [`tools/badge_monitor.py`](tools/badge_monitor.py) watches the badge live and reads that log.

**Honest about charging.** This board cannot charge while it is on (see [#10](https://github.com/m1ngsama/Monad/issues/10)), so the control center shows *USB power* instead of a false *charging*. It charges while powered off.

Each change is backed by board measurements, including the attempts that failed, in the [board test record](docs/records/board-test-record.md) (Chinese).

## Hardware

| | |
| --- | --- |
| SoC | ESP32-S3R8, 8 MB octal PSRAM, 16 MB flash |
| Display | 360 × 360 round ST77916 over QSPI, capacitive touch |
| Sensors | SC7A20 accelerometer, battery ADC, die temperature |
| Power | SGM62117 buck-boost, TP4056 charger, single-cell Li-ion |
| Board | [V2.1 GEK100](hardware/pcb/current/README.md), 50 mm round, 4 layers |
| Enclosure | [V11 cup and button](hardware/enclosure/releases/V11_V2_1_20261020/README.md) |

Monad runs only on this board. Other round ESP32-S3 boards, such as the Waveshare ESP32-S3-Touch-AMOLED-1.75 (466 × 466 CO5300 AMOLED), use different screens, resolutions and pins. The firmware may start on them, but the picture is offset or cropped and some features do not work. Support for the Waveshare board is tracked in [#26](https://github.com/m1ngsama/Monad/issues/26).

Building a badge from scratch is covered in the [reproduction guide](docs/guide/reproduce.md) (Chinese).

## Getting started

Monad ships as source; there are no release binaries yet.

1. Install the toolchain. PowerShell 7 and Python 3.10 or later are needed, on Windows, macOS or Linux.

   ```sh
   pwsh -NoProfile -File tools/bootstrap.ps1
   ```

2. Build the firmware. The shared build shows the association medallion until a member card is bound. For a personal build with your name on the medallion, add a variant and a name:

   ```sh
   pwsh -NoProfile -File firmware/usb_screen/build.ps1
   pwsh -NoProfile -File firmware/usb_screen/build.ps1 -BuildVariant <id> -MemberName <name>
   ```

3. Flash the application partition only. NVS settings and the wallpaper library stay untouched.

   ```sh
   python -m esptool --chip esp32s3 -p <port> write-flash 0x10000 outputs/builds/<build>/firmware.bin
   ```

   A badge flashed before the member card partition was added needs the partition table once as well. The application partition shrinks from 7 MB to 5 MB and the wallpaper partition does not move:

   ```sh
   python -m esptool --chip esp32s3 -p <port> write-flash 0x8000 outputs/builds/<build>/partitions.bin 0x10000 outputs/builds/<build>/firmware.bin
   ```

4. Read the on-board log.

   ```sh
   python tools/badge_monitor.py log
   ```

Build flags and host tests are described in the [build guide](docs/guide/build.md) (Chinese).

## Repository layout

| Path | Contents |
| --- | --- |
| [`firmware/`](firmware/README.md) | Firmware, UI, USB protocol and host tests |
| [`apps/`](apps/README.md) | Self-contained badge apps |
| [`hardware/`](hardware/README.md) | PCB projects, BOM, fabrication packages and enclosure, from upstream |
| `tools/` | Toolchain setup, flashing, monitoring, repository checks and release tools |
| [`docs/`](docs/INDEX.md) | Guides, design notes, board records and release notes |

## Relationship to upstream

Monad tracks [nbtca/CABadge](https://github.com/nbtca/CABadge) `main` and was last synced on 2026-12-11. Fixes and general improvements go back upstream as separate pull requests, and personal design choices such as the rim controls, medallion and iris stay here. Open upstream pull requests:

| Pull request | Change |
| --- | --- |
| [#4](https://github.com/nbtca/CABadge/pull/4) | Reject HTTP requests not addressed to the badge |
| [#18](https://github.com/nbtca/CABadge/pull/18) | Charge state, battery and reset log |
| [#19](https://github.com/nbtca/CABadge/pull/19) | Faster transitions, lower idle load |
| [#20](https://github.com/nbtca/CABadge/pull/20) | Reproducible fonts, locked components, smaller TLS bundle |
| [#21](https://github.com/nbtca/CABadge/pull/21) | Edge swipe back, double tap home, rubber-band edges |
| [#22](https://github.com/nbtca/CABadge/pull/22) | iPhone pairing, clock and notifications |
| [#23](https://github.com/nbtca/CABadge/pull/23) | Member card from card.nbtca.space (stacked on #22) |
 Hardware suggestions for the next board revision are collected in [#10](https://github.com/m1ngsama/Monad/issues/10).

## Documentation

Most of the project documentation is written in Chinese for its original readers.

- [Documentation index](docs/INDEX.md)
- [UI architecture](docs/design/ui-architecture.md)
- [Known issues](docs/known-issues.md)
- [Third-party sources and licenses](docs/third-party.md)

## Contributing

Issues and pull requests are welcome. Read [CONTRIBUTING.md](CONTRIBUTING.md) first, and report security problems as described in [SECURITY.md](SECURITY.md). Notable changes are listed in the [changelog](CHANGELOG.md).

## Acknowledgements

CABadge was designed by members of the NBT Computer Association; its original author is [Egger0](https://github.com/Egger0). Upstream board fabrication was supported by [JLC](https://www.jlc.com/) and [HQPCB](https://www.hqpcb.com/).

## License

[MIT](LICENSE), as upstream. Third-party fonts, libraries, models and assets keep their own licenses; see [third-party sources](docs/third-party.md) and [FONT-LICENSE.txt](firmware/ui/FONT-LICENSE.txt).

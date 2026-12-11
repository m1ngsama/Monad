# Security policy

## Supported versions

Only the latest commit on `main` receives fixes. Monad has no tagged releases yet.

## Reporting a vulnerability

Please report security problems privately through [GitHub security advisories](https://github.com/m1ngsama/Monad/security/advisories/new), not in a public issue. Include the firmware version, the steps to reproduce and what an attacker could achieve.

You can expect an acknowledgement within a week. Problems that also affect upstream CABadge will be coordinated with [nbtca/CABadge](https://github.com/nbtca/CABadge).

## Known limits

These are design properties of the current firmware, not undisclosed bugs:

- The phone management hotspot uses WPA2 with a new 12-character password each time it is turned on, shown only on the badge screen. The local web page has no further access code and is served over plain HTTP. Turn the hotspot off after use; it does not time out.
- BLE management does not require pairing or encryption, so a connection does not prove who is on the other end. Turn BLE off when you do not need it.
- The USB serial protocol trusts the connected host. Anyone with physical USB access can read status, change settings and flash firmware.
- Wi-Fi passwords are stored in NVS without flash encryption.

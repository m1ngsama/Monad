# Contributing to Monad

Thanks for your interest. Monad is a personal firmware variant of [CABadge](https://github.com/nbtca/CABadge), so changes that would help every badge are best sent upstream; this repository takes the round-screen design work and anything specific to it.

## Reporting a problem

Open an [issue](https://github.com/m1ngsama/Monad/issues/new/choose) and pick the template that fits. Describe what happens, under what conditions, what it affects and what you expected. Include the firmware version from the device page and, if you can, the output of `python tools/badge_monitor.py log`.

## Making a change

1. Fork the repository and create a branch from `main`, one branch per change.
2. Set up the toolchain with `tools/bootstrap.ps1`, as described in the [build guide](docs/guide/build.md).
3. Make the change in the style of the code around it. The firmware keeps functions compact and comments rare: only explain a pitfall a later maintainer would otherwise hit again. Several statements may share a line, but break a function into lines that each do one thing, as in `badge_ui_sleep_now`; a pure reformat must produce the same image, which you can confirm by comparing `firmware.bin` sizes or disassembly.
4. Run the checks below and make sure they pass.
5. If the change affects the board, test it on real hardware and record what you measured, including what did not work, in the [board test record](docs/records/board-test-record.md).
6. Open a pull request.

## Checks

These run in CI on every push and pull request and work offline, without a board:

```sh
python tools/repository/check_repository.py
python tools/repository/test_repository.py
python tools/release/test_prepare.py
```

Each host test is a standalone script, for example:

```sh
python firmware/tests/host/test_charge.py
```

Set `CABADGE_BUILD_ROOT` to your tool directory first. CI runs every `firmware/tests/host/test_*.py` and `apps/*/tests/host/test_*.py`.

## Commits and pull requests

- Follow [Conventional Commits](https://www.conventionalcommits.org/) with a short imperative subject, for example `fix(ui): keep back buttons reachable`.
- Write code, comments, commit messages and pull requests in English. User-facing text on the badge stays in Chinese.
- Start a pull request with one sentence on why the change is needed, then describe the resulting behaviour. Put numbers from the board where they exist.
- Images are WebP. Keep an eye on firmware size; the application partition is 7 MiB.

## Hardware

The PCB, BOM and enclosure under `hardware/` come from upstream, and the fabrication package is a frozen, hashed set. Propose hardware changes upstream or in an issue here rather than editing those files.

## License

By contributing you agree that your work is released under the [MIT License](LICENSE).

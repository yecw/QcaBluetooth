# QcaBluetooth

Qualcomm Bluetooth over GENI UART for Apple's native stack.

This tree is the iOS 16.7.16 (`20H392`) 16 KiB snapshot used by the OnePlus 8T (`kebab`, SM8250 / QCA6390) port. The sources were reconstructed from [`yecw/kebab-ios16-gpu`](https://github.com/yecw/kebab-ios16-gpu) `orig-display-migration` at `ac19788000534d6ae8686fbc83a27172eaa452cb`, patches `patches/xnu-8796-kebab/0292` through `0313`. The same patch bytes are present in [`yecw/UniXNU-kebab`](https://github.com/yecw/UniXNU-kebab) and `unixnu-kebab-ios16`. The 4K tree has no Bluetooth implementation.

Official [UniXNU/QcaBluetooth](https://github.com/UniXNU/QcaBluetooth) is a later WCN7850 / iPadOS 27 tree. It uses `include/qbt.h`, `include/qbt_geni.h`, `include/qbt_transport.h`, `src/qbt_*.c`, UART.SK and BlueTool. Those official-only files were not mixed in. Landed sources keep the 16K snapshot filenames: `kebab_bluetooth.c`, `kebab_bluetooth.h`, `kebab_bt_uart.c`, the `kebab_bt_*_impl.h` headers, and `kebab_bluetooth_power.c`.

The 16K snapshot currently covers:

- read-only `bluetooth_b` VFAT firmware lookup (`htbtfw20.tlv`, `htnv20.bin` and XM variants)
- SE6 / NORTH GPIO / GCC read-only hardware snapshot
- bounded SE6 clock-vote prepare
- SE6 internal UART loopback
- read-only Command-DB discovery of `smpa5`, `smpa6` and `smpc8`

Firmware blobs, controller download, HCI, RF, scanning and pairing are not in this repository. Bluetooth on kebab remains deferred until SpringBoard is physically usable. Host tests use explicit stand-ins and are not device qualification.

The 16K device tree still compiles these units as in-tree XNU sources (`bsd/dev/kebab_*.c`) from the patch series. `kebab_bt_firmware_impl.h` is included from `kebab_ufs.c`. The power-report backend currently lives at the end of `kebab_rpmh.c`; this repository carries that backend as `kebab_bluetooth_power.c`. USB diagnostic dispatch stays in the device tree. Catalog `QcaBluetooth` has an empty `build` list (`build_stage = "embedded"`).

Host checks: `tests/run-bt-firmware.py`, `tests/run-bt-hardware.py`, `tests/run-bt-uart.py`, `tests/run-bt-power.py` and `tests/run-bt-board.py`. Several runners compare fixture hashes against device-repository qualification receipts.

Build and interface details: [documentation](https://unixnu.com/porting/bluetooth). Component sources and dependencies: [catalog](https://unixnu.com/reference/components).

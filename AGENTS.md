# Agent instructions

## Responsibility

Maintain Qualcomm Bluetooth over GENI UART for Apple's native stack.

## Required reading

1. Read this repository's README and [component documentation](https://unixnu.com/porting/bluetooth).
2. Read the [component catalog](https://unixnu.com/reference/components) and selected SoC and OS profiles in UniXNU.
3. Read the relevant implementation and its build entry point before editing.
4. For ports, read the [porting overview](https://unixnu.com/porting/), [repository specification](https://unixnu.com/porting/device-repository), and [device-tree specification](https://unixnu.com/porting/device-tree).
5. For kernel work, read XNU sources, the selected patch series, and [patch reference](https://unixnu.com/xnu/patch-reference).
6. For image assembly, read [prelink](https://unixnu.com/concepts/prelink), [payload](https://unixnu.com/concepts/payload), and [UEFI firmware](https://unixnu.com/porting/uefi-firmware) pages on the UniXNU site.
7. For migration, read the [migration guide](https://unixnu.com/porting/migration).

## Component selection

Search the catalog and existing implementations before adding a capability.
Select dependencies by interface, hardware scope, OS ABI, and board inputs.
Keep shared controller operations in their component or SoC repository.
Keep device configuration in the device repository.

Use `QcaBluetooth` for the repository, catalog ID, checkout, and build references.
Preserve source filenames, runtime classes, bundle names, exported symbols, and
protocol identifiers recorded in the catalog.

This 16K snapshot currently exports `kebab_bluetooth_hardware_report`,
`kebab_bluetooth_power_report`, `kebab_bluetooth_clock_prepare`,
`kebab_bluetooth_uart_loopback`, `kebab_bluetooth_firmware_read` and
`kebab_bluetooth_firmware_report`. Official catalog identifiers
`qbt_transport`, `com.apple.uart.sk.bluetooth`, `kern.qbt_boot`,
`kern.qbt_power_on` and `kern.qbt_firmware` belong to the later official tree
and are not implemented here.

## Build and verification

Run the build command of the consuming component in the resolved build tree.
The catalog entry for `QcaBluetooth` currently records an empty `build` list.
The 16K kebab device tree still compiles the snapshot as in-tree XNU sources.

Read [building](https://unixnu.com/building) and [bring-up](https://unixnu.com/porting/bring-up).
Run applicable existing checks and report the commands, results, source
revisions, and required inputs. Report hardware observations separately from
build results, with the device and OS profile.

Do not treat firmware reads, SE6 loopback, Command-DB discovery or host
stand-in tests as Bluetooth controller, HCI or RF qualification. Bluetooth on
kebab stays deferred until SpringBoard is physically usable.

## Documentation

Maintain this README and the relevant English and Chinese pages in UniXNU.
Use concise language describing current interfaces and behavior.

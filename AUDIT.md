# liquidctl compatibility audit

The reference is [liquidctl 292dc56](https://github.com/liquidctl/liquidctl/tree/292dc561361cfbc0cdee155c26662131fe160989). The Blood port uses the CLI and packet behavior of the prior liquidrs implementation. Matching inventory and simulated transfers do not establish physical compatibility with every firmware revision.

## API map

The package uses the `liquidrs` namespace. [Discovery and dispatch](blood/dispatch.blood) provide `discover`, `Filter.discover`, `Device.execute` and `Device.execute_with`. The last accepts queued reports, records writes and commits the caller's state only when the operation succeeds. The [CLI](blood/main.blood) shows how to provide the system services. Tests in the same package show how to use a replay transport.

| Family | Blood entry points |
| --- | --- |
| [MSI Coreliquid](blood/lighting_session.blood) | `Device.with_coreliquid` and `Coreliquid.replay` provide firmware and checksum queries, hardware monitor reports, global and PE0 LED state, OLED controls, profiles and fan tables. Use `set_profiles` to change paired speed and temperature tables. |
| [MSI lighting](blood/lighting_board.blood) | `CoreliquidBoard.new` restores defaults locally. `get_all_board` reads a snapshot. `get_current_led_setting` applies the Corsair count adjustment. Edit the board and send it with `set_send_led_setting`. `CoreliquidFrame` supports indexed updates. |
| [Kraken and NZXT controllers](blood/nzxt_live.blood) | `nzxt_diagnose`, `Kraken2Info.read`, `Kraken3Info.read`, `nzxt_parse_firm_info`, `nzxt_parse_led_info`, `nzxt_parse_lcd_info`, `nzxt_accessory_name` and `Device.set_kraken2_instantaneous_speed`. |
| [Corsair controllers and coolers](blood/corsair_live.blood) | `Device.corsair_diagnose` reads firmware, bootloader, RPM, maximum RPM or temperatures depending on model. Commander Core may briefly flash its lights on wake. |
| [Asetek, Hydro Pro and ASUS](blood/coolers_live.blood) | `coolers_diagnose` and `Device.downgrade_to_legacy`. A legacy status request reapplies stored duties, so it is excluded from independent probes. |
| [Aura](blood/coolers_aura.blood), [Fusion and UNI](blood/lighting_session.blood) | `aura_color_commands`, `Device.reset_aura_channels_live`, `disable_aura_channel_live`, `end_aura_color_sequence_live`, `reset_fusion_channels`, `uni_fan_rpm` and `set_uni_mode`. |
| [Aquacomputer and PSUs](blood/power_live.blood) | `Device.aquacomputer_info`, `aquacomputer_control_report`, `corsair_diagnostics`, `nzxt_psu_firmware` and `read_pmbus`. [PMBus helpers](blood/power_pmbus.blood) expose command codes, LINEAR11, ULINEAR16 and packet error checking. |
| [DDR4](blood/smbus_spd.blood) | `Ddr4Spd.new` accepts EEPROM bytes. Getters cover SPD size, revision, DRAM type, module type, sensor presence, manufacturers and part number. |
| [Linux hardware monitors](blood/hwmon.blood) | `HwmonDevice.from_hidraw`, `name`, `driver`, `has_attribute`, `get_string`, `read_int` and `write_int`. Values use kernel units. |
| [Linux I²C](blood/smbus_diagnostics.blood) | `smbus_adapters`, PCI metadata, `SmbusAdapter.find_devices`, `load_eeprom`, `open` and eight [SMBus operations](blood/smbus_io.blood). Use `defer SmbusConnection.close(move io)` for an open connection. |
| [USB](blood/usb.blood), [storage](blood/storage.blood) and [utilities](blood/core.blood) | `Device.with_usb_transport`, `RuntimeStorage.new`, `get`, `store`, `load_store`, `transaction`, endian reads, percentage conversion, color parsing, profile math and fan-mode parsing. |

## Operational details

- HID discovery retains backend order and sorts by path on macOS. SMBus enumeration precedes USB on Linux. A filtered pick is local to the selection. A device index is global. The alternate 690LC protocol requires `--legacy-690lc`.
- Prefer typed diagnostics. Some probes require `direct_access` when hwmon is present. Raw USB callbacks require `usb_raw`. They bypass driver-specific validation. The two suspected MSI devices also require `experimental_coreliquid_cooler`.
- Raw I²C requires `smbus` and `smbus_raw`. Writes also require `smbus_write`. Reserved addresses, SPD EEPROMs and page controls are blocked. Use `load_eeprom` for kernel-managed SPD. Even reads can change device state.
- Variable MSI curves use temperature then duty and require an external stream of CPU temperatures. The controller starts with a value of 100 °C. See the [command notes](README.md#coverage-and-limits).
- The port uses its own locked JSON storage. It does not import settings from previous versions. ImageMagick scaling and GIF encoding can differ from the previous image library. The NZXT E-series bridge waits 3 ms for a nominal 2.5 ms delay.
- The `unwired_export` lint is disabled because public diagnostic and raw transport APIs are intentionally available to library users outside the CLI.

## Verification

Run from the workspace root with the reference checkout at `.upstream`. The optional Python script uses the standard library to read upstream source, inspect Blood declarations and run the built CLI's help command. It accepts an alternate checkout and binary as arguments.

```sh
blood check
blood lint
blood test
mkdir -p target/release
blood build liquidrs.main --release -o target/release/liquidctl
python3 extra/audit_upstream.py .upstream target/release/liquidctl
```

| Inventory | Result |
| --- | --- |
| USB IDs, descriptions and driver classes | 100 matched, including both 690LC protocols |
| NVIDIA PCI pairs and descriptions | 45 matched |
| PMBus register codes | 43 matched, including upstream's `READ_PMBUS_REVISON` spelling |
| Long command-line options | 31 matched |
| Specialized methods and properties | 119 mapped to public Blood declarations, including explicit I²C close |

A local comparison against the earlier Rust executable matched stdout, stderr and exit codes in 24 cases covering help, version, filters, empty results and commands with no matching device. The source audit checks names and numeric constants. The Blood tests exercise report decoding, outgoing packets, invalid commands, selection, JSON and human output, state rollback, mock I²C and sysfs, all 65,536 LINEAR11 bit patterns, and LCD transfers. The GIF round trip requires ImageMagick 7. Linux x86-64 was tested locally. No supported controller was attached.

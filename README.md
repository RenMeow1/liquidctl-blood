# liquidctl-blood

A native Blood library and a `liquidctl` executable for monitoring and controlling PC cooling, power and lighting hardware. The command syntax and JSON fields follow [liquidctl at 292dc56](https://github.com/liquidctl/liquidctl/tree/292dc561361cfbc0cdee155c26662131fe160989). The CLI, discovery policy, device protocols, diagnostics and storage are written in [Blood](https://github.com/anomalyco/blood). Two C files bind HIDAPI, libusb, platform timers and Linux i2c-dev. No Rust or Python toolchain is needed to build or run the application.

## Quick start

The [workspace](workspace.blood) pins Blood 0.0.28. Use Clang 16 or newer, HIDAPI 0.10 or newer and libusb 1.0. On Ubuntu, install the headers and the [official Blood toolchain](https://github.com/anomalyco/blood/tree/v0.0.28#get-started) with the following commands. The prebuilt Linux x86-64 compiler requires an x86-64-v3 CPU.

```sh
sudo apt-get install clang libhidapi-dev libusb-1.0-0-dev libudev-dev
curl -fsSL https://blood-lang.org/install.sh -o /tmp/install-blood.sh
sh /tmp/install-blood.sh --version 0.0.28
export PATH="$HOME/.blood/bin:$PATH"
```

Build from the repository root. The executable can coexist with an installed Python liquidctl.

```sh
mkdir -p target/release
blood build liquidrs.main --release -o target/release/liquidctl
./target/release/liquidctl list -v
./target/release/liquidctl status --json
```

For development, run `blood run liquidrs.main -- list -v`. For LCD image uploads, install ImageMagick 7 with the `magick` executable on PATH. No other commands require it.

The following example uses a simulated Kraken X report from the test suite.

```text
NZXT Kraken X
  Temperature
    Liquid temperature    30.9 °C
  Cooling
    Fan speed             1499 rpm
    Pump speed            2702 rpm
```

In a terminal, mixed reports group readings by type. Yellow marks temperature, cyan marks cooling, and magenta marks power. These colors identify categories and do not indicate alarm thresholds. A duty reading such as `60 %  ██████░░░░` shows the controller's reported duty, independent of measured fan speed.

Set `NO_COLOR` to keep the layout without colors. Redirected output and `TERM=dumb` use a plain list in driver order. For scripts, use `--json`. Lists include device metadata, and each status or initialization result includes the bus, address, description and an array of readings with `key`, `value` and `unit`. Errors go to stderr. A failed device operation exits with code 1 and suppresses partial JSON.

## Commands

```text
liquidctl [options] list
liquidctl [options] initialize [all]
liquidctl [options] status
liquidctl [options] set CHANNEL speed DUTY
liquidctl [options] set CHANNEL speed TEMP DUTY [TEMP DUTY ...]
liquidctl [options] set CHANNEL color MODE [COLOR ...]
liquidctl [options] set CHANNEL screen MODE [VALUE]
```

Use `liquidctl --help` for all options. Selection filters combine. For instance, `--match kraken --pick 0` selects the first result containing “kraken”. The older `--device 0` selects the first device in the unfiltered list. Device order can change after reconnecting hardware. Prefer serial numbers in persistent scripts.

Status reads every match. Settings require a single match. Initialization also requires one match unless you specify `initialize all`. Some devices require initialization after boot or resume. **Initialization can change fan curves, pump modes and PSU settings.** Check the [upstream device guides](https://github.com/liquidctl/liquidctl/tree/292dc561361cfbc0cdee155c26662131fe160989/docs) for your model before making changes. Legacy 690LC status also re-applies the stored fan and pump duties.

Example commands for devices with the corresponding channels and modes follow. Choose speeds and profiles appropriate to your system.

```sh
liquidctl --match X62 initialize
liquidctl --match X62 set pump speed 70
liquidctl --match X62 set fan speed 20 30 30 50 40 90 50 100
liquidctl --match X62 set sync color fixed 0080ff
liquidctl --match X62 set ring color breathing 'hsv(30,98,100)' --speed slower
liquidctl --match Z63 set lcd screen brightness 75
```

Colors accept six hexadecimal digits, optional `#` or `0x` prefixes, and RGB, HSV and HSL triples. A fixed speed is a percentage. Curves accept temperature in °C followed by duty in percent, except Commander Pro curves use RPM. The port rejects percentages outside 0–100. Firmware-specific minimums can raise the actual duty. Hydro Pro accepts seven curve points. Commander Core uses two to seven points.

## Coverage and limits

The [USB catalog](blood/catalog.blood) contains all 100 upstream entries across 99 vendor/product pairs. Asetek 690LC has two protocols selected by `--legacy-690lc`. Linux also has [DDR4 and Vengeance RGB](blood/smbus_ddr4.blood) and [45 GPU board matches](blood/smbus_nvidia.blood). Device IDs establish which protocol is selected. Individual hardware and firmware revisions still need physical validation.

| Family | Implemented operations, depending on model |
| --- | --- |
| NZXT Kraken X, M, Z, 2023 and 2024 | Monitoring, pump and fan control, curves, lighting, LCD settings and image upload |
| NZXT Smart Device, Grid+, HUE 2, H1 V2, RGB controllers and Control Hub | Fan and accessory detection, monitoring, fixed speeds and lighting |
| Corsair Commander, Lighting Node, Obsidian, Hydro, CoolIT and iCUE | Monitoring, pump modes, fan control, curves and lighting |
| Asetek 690LC and Hydro Pro | USB initialization, sensors, speeds, profiles and lighting |
| Aquacomputer D5 Next, Farbwerk, Octo and Quadro | Sensors and fixed PWM on devices with controllable outputs |
| Corsair HXi/RMi and NZXT E series | Power and temperature telemetry, plus Corsair fan and rail options |
| ASUS Ryujin, Ryuo and Aura, Gigabyte RGB Fusion | Cooler monitoring, speed control and lighting |
| MSI Coreliquid, Lian Li UNI and GA II LCD | Cooling, lighting, MSI displays and UNI control modes |
| DDR4, Vengeance RGB, EVGA and ASUS NVIDIA boards | DIMM temperature or lighting control through Linux SMBus |

- Upstream marks Commander Core, Core XT, ST and Kraken 2023 Elite as broken. The same labels remain here. The GA II LCD driver has no screen streaming. Kraken 2023 firmware v2 uses static images. GIFs and resized images can differ from Pillow output. Supported input formats are BMP, GIF, JPEG and PNG.
- MSI radiator channels follow the Python driver's zero-based `fan0` through `fan2`. The Blood port uses the documented temperature-then-duty order, correcting the Python MSI implementation's reversed interpretation. **Variable MSI curves require ongoing external CPU temperature updates.** The driver starts at 100 °C and accepts `set lcd screen hardware-update 'cpu_temp;cpu_mhz;gpu_mhz;gpu_usage'` with integer values. No background service is started.
- The two suspected MSI devices require `--unsafe=experimental_coreliquid_cooler`. Linux SMBus operations require explicit opt-in, e.g. `--unsafe=smbus,ddr4_temperature` or `--unsafe=smbus,vengeance_rgb`. GPU product IDs use the PCI subsystem device ID consistently. The Blood library exposes typed [diagnostic APIs](AUDIT.md). Python import aliases and auxiliary Python applications remain separate.
- For commands that rewrite multiple settings together, use the same user and runtime directory. State files are locked and replaced atomically under `$XDG_RUNTIME_DIR/liquidrs`, falling back to `~/.cache/liquidrs`, `~/Library/Caches/liquidrs` on macOS or the user temporary directory on Windows. The Blood port keeps its state separate from the earlier Rust and Python versions. Reapply any settings needed by stateful controllers after switching versions. Avoid running two controllers for the same device concurrently.

## Platform notes

| Platform | Access and build |
| --- | --- |
| Linux | HIDAPI hidraw backend and libusb. Uses hwmon when available. Use `--direct-access` to bypass it. The optional [upstream udev rules](extra/linux/71-liquidctl.rules) grant local device access and can load i2c-dev. Review them before installing. |
| macOS | Blood supports Apple Silicon. Install Xcode command line tools, HIDAPI and libusb. For Homebrew paths, see the `BLOOD_CC` wrapper in [CI](.github/workflows/ci.yml). |
| Windows | Blood's x86-64 support is experimental. Use Clang and the MSVC build environment. With vcpkg on PATH and `VCPKG_INSTALLATION_ROOT` set, run `./extra/windows/prepare.ps1` in PowerShell. It installs static HIDAPI and libusb libraries compatible with the Blood linker. Build in `target/windows`. This omits Linux SMBus because Blood 0.0.28 rejects its service wiring on Windows. Bulk USB requires a compatible driver such as WinUSB. |

Linux x86-64 was exercised locally with simulated transfers and device enumeration. A Windows x64 build with the Linux SMBus service omitted passed CLI and empty-device enumeration checks under Wine. Native Windows, macOS and physical device control remain unverified. Blood 0.0.28 has no native FreeBSD or DragonFly BSD toolchain configured here.

## Library

The public names live in the `liquidrs` namespace. This example reads a Kraken firmware report without initialization. In a program in this package, provide the hardware services at the entry point.

```blood
namespace liquidrs

pub fn kraken_versions() -> Vec<str> needs { Native, I2c, std.sys.Fs } fails { Error } {
    let versions: Vec<str> = []
    for d in discover(Options {})? {
        if d.driver == "Kraken2" {
            let info = Kraken2Info.read(d)?
            versions.push(info.display_version())
        }
    }
    move versions
}
```

See [main.blood](blood/main.blood) for the live service providers. `Filter.discover` combines filters. `Device.execute` opens a connection after checking its identity and commits settings after success. `Device.execute_with` accepts a [replay transport](blood/io.blood), as shown by the [CLI tests](blood/cli_tests.blood). The [API map](AUDIT.md) covers diagnostics, raw USB, Linux adapters, storage and SPD decoding.

## Verification

```sh
blood check
blood lint
blood test
```

Tests use simulated USB transactions, recorded reports, temporary sysfs trees, mock I²C registers and CLI output assertions. No controller is required. The optional inventory check uses Python and a local upstream checkout as described in [AUDIT.md](AUDIT.md).

## License

GPL-3.0-or-later. See [LICENSE.txt](LICENSE.txt) and [upstream credits](NOTICE.md).

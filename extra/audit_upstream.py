"""Optional maintainer check. Parse a local liquidctl checkout without importing it.

Run after building liquidctl with Blood. Pass an optional checkout and executable path.
See AUDIT.md for scope and behavioral checks.
"""
import ast
from collections import Counter
from pathlib import Path
import re
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]
UPSTREAM = (Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / ".upstream") / "liquidctl"
BINARY = Path(sys.argv[2]).resolve() if len(sys.argv) > 2 else ROOT / "target/release/liquidctl"


def compare(label, expected, actual):
    expected, actual = Counter(expected), Counter(actual)
    if expected != actual:
        raise SystemExit(f"{label}: missing {expected - actual}, extra {actual - expected}")
    print(f"{label}: {sum(expected.values())} matched")


def constants(node):
    return {
        item.targets[0].id: item.value.value
        for item in node.body
        if isinstance(item, ast.Assign) and isinstance(item.targets[0], ast.Name)
        and isinstance(item.value, ast.Constant)
    }


def source(path):
    return ast.parse(path.read_text(encoding="utf-8"), filename=str(path))


def catalog():
    usb, pci = [], []
    for path in (UPSTREAM / "driver").glob("*.py"):
        tree = source(path)
        ids = constants(tree)
        for cls in tree.body:
            if not isinstance(cls, ast.ClassDef):
                continue
            for stmt in cls.body:
                if not isinstance(stmt, ast.Assign) or ast.unparse(stmt.targets[0]) != "_MATCHES":
                    continue
                for entry in stmt.value.elts:
                    a, b, desc = entry.elts[:3]
                    if path.stem == "nvidia":
                        pci.append((ids[a.id], ids[b.id], desc.value))
                    else:
                        usb.append((a.value, b.value, desc.value, cls.name))

    def tuples(path, pattern):
        return map(ast.literal_eval, re.findall(pattern, (ROOT / path).read_text()))

    compare("USB models", usb, tuples("blood/catalog.blood", r"usb_model(\(0x.*?\)),\n"))
    entries = re.findall(r'\(SMBUS_\w+, (0x.*?")\),', (ROOT / "blood/smbus_nvidia.blood").read_text())
    compare("GPU models", pci, map(ast.literal_eval, entries))


def commands():
    tree = source(UPSTREAM / "pmbus.py")
    codes = constants(next(c for c in tree.body if isinstance(c, ast.ClassDef) and c.name == "CommandCode"))
    codes["READ_PMBUS_REVISION"] = codes.pop("READ_PMBUS_REVISON")
    source_text = (ROOT / "blood/power_pmbus.blood").read_text()
    entries = re.findall(r"^        \.(\w+) => (0x[\da-f]+)", source_text, re.M)
    expected = ((name.replace("_", ""), value) for name, value in codes.items())
    compare("PMBus codes", expected, ((k.upper(), int(v, 16)) for k, v in entries))
    usage = ast.get_docstring(source(UPSTREAM / "cli.py"))
    help_text = subprocess.check_output([BINARY, "--help"], text=True)
    flags = r"--[a-zA-Z0-9-]+"
    compare("CLI long options", set(re.findall(flags, usage)), set(re.findall(flags, help_text)))


# Compare public Blood declarations with specialized operations in the reference.
# This checks the surface. Blood replay tests exercise actual packets.
COMMON = set("connect disconnect initialize get_status set_color set_screen set_fixed_speed "
             "set_speed_profile probe find_supported_devices".split())
OWNERS = {
    "MpgCooler": ["Coreliquid", "CoreliquidBoard", "CoreliquidFrame", "CoreliquidFanConfig"],
    "Ddr4Spd": ["Ddr4Spd"],
    "Aquacomputer": ["AquacomputerInfo"],
    "Kraken2": ["Kraken2Info", "Device"],
    "HwmonDevice": ["HwmonDevice"],
    "LinuxI2cBus": ["SmbusAdapter", "SmbusConnection"],
    "RuntimeStorage": ["RuntimeStorage"],
}
MOVED = {
    ("AuraLed", "reset_all_channels"): "reset_aura_channels",
    ("AuraLed", "channel_off"): "disable_aura_channel",
    ("AuraLed", "end_color_sequence"): "end_aura_color_sequence",
    ("RgbFusion2", "reset_all_channels"): "reset_fusion_channels",
    ("Kraken2", "set_instantaneous_speed"): "set_kraken2_instantaneous_speed",
    ("MpgCooler", "set_time"): "set_oled_clock",
    **{("MpgCooler", key): "control" for key in ("set_led_global", "set_volume", "set_buzzer")},
    **{("MpgCooler", f"switch_to_{mode}_mode"): "switch_to_mode"
       for mode in ("balance", "game", "silent", "smart", "default")},
    ("RuntimeStorage", "load"): "get",
    **{("MpgCooler", old): new for old, new in {
        "set_return_to_default": "new",
        "get_device_settings": "device_settings",
        "get_board_sync_settings": "sync_settings",
        "get_style_settings": "style",
        "get_color_settings": "colors",
        "set_cycle_number_by_led_area": "set_cycle_by_area",
        "set_board_sync_setting": "set_sync_setting",
        "set_style_setting": "set_style",
        "set_color_setting": "set_colors",
        "set_direction_setting_b931_only": "set_direction_b931_only",
        "set_switch_to_per_led_mode": "set_per_led_mode",
    }.items()},
    **{("MpgCooler", "set_all_" + mode): "set_all"
       for mode in ("disable", "static", "flashing", "breathing", "rainbow_wave")},
}
FUNCTIONS = {
    ("AuraLed", "construct_color_commands"): "aura_color_commands",
    ("LianLiUni", "set_fan_control_mode"): "Device.set_uni_mode",
    ("KrakenX3", "parse_led_info"): "nzxt_parse_led_info",
    ("KrakenX3", "parse_firm_info"): "nzxt_parse_firm_info",
    ("KrakenZ3", "parse_lcd_info"): "nzxt_parse_lcd_info",
    ("MpgCooler", "parse_channel"): "coreliquid_channels",
}


def api():
    checked = 0
    text = "\n".join(f.read_text() for f in (ROOT / "blood").glob("*.blood"))
    declarations = set(re.findall(r"^pub fn ([\w.]+)", text, re.M))
    for owner, fields in re.findall(r"pub (?:linear )?struct (\w+) \{([^}]*)\}", text):
        declarations.update(f"{owner}.{field}" for field in re.findall(r"pub (\w+):", fields))
    for path in [*(UPSTREAM / "driver").glob("*.py"), UPSTREAM / "keyval.py"]:
        if path.stem in ("base", "usb"):
            continue
        for cls in ast.walk(source(path)):
            if not isinstance(cls, ast.ClassDef) or cls.name.startswith("_"):
                continue
            if path.stem in ("smbus", "keyval") and cls.name not in OWNERS:
                continue
            for method in cls.body:
                if not isinstance(method, ast.FunctionDef) or method.name.startswith("_"):
                    continue
                if method.name in COMMON:
                    continue
                key = cls.name, method.name
                name = MOVED.get(key, method.name)
                owners = OWNERS.get(cls.name, ["Device"])
                targets = [FUNCTIONS[key]] if key in FUNCTIONS else [f"{owner}.{name}" for owner in owners]
                if declarations.isdisjoint(targets):
                    raise SystemExit(f"Missing Blood mapping for {cls.name}.{method.name}: {targets}")
                checked += 1
    print(f"Specialized API names: {checked} mapped")


if __name__ == "__main__":
    catalog()
    commands()
    api()

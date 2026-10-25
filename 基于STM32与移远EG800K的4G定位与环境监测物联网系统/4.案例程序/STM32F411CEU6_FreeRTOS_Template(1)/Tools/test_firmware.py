"""Build actual firmware C with AC5, run it on a Cortex-M emulator and render LCD output."""
from pathlib import Path
import argparse
import json
import os
import struct
from decimal import Decimal
import subprocess
import sys
from datetime import datetime, timezone
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Tools/.deps"))
from elftools.elf.elffile import ELFFile
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_MODE_MCLASS
from unicorn.arm_const import UC_ARM_REG_SP, UC_ARM_REG_LR, UC_ARM_REG_PC
from PIL import Image, ImageDraw

BIN = Path(r"D:\Program Files (x86)\KEIL\MDK\ARM\ARMCC\bin")
OUT = ROOT / "Output/Tests"
SOURCES = ["Tools/tests/harness.c", "Tools/tests/bsp_uart.c", "Drivers/Hardware/EG800K/eg800k.c", "Drivers/Hardware/EG800K/gnss.c",
           "Middlewares/iot_support/iot_util.c", "Services/onenet/onenet.c", "Services/config/config_store.c", "Application/ui/key_input.c",
           "Services/location/location.c", "Services/location/location_modem.c", "Services/iot/iot_state.c", "Services/modem/modem_service.c", "Drivers/Hardware/SHT31/sht31.c",
           "Drivers/Hardware/SHT31/sht3x_i2c.c", "Drivers/Hardware/SHT31/sensirion_common.c", "Drivers/Hardware/SHT31/sensirion_i2c.c",
           "Application/ui/ui_renderer.c", "Drivers/Hardware/ST7735/TFT_ST7735.c", "Drivers/Hardware/ST7735/TFT_Data.c", "Drivers/Hardware/ST7735/TFT_Chinese.c"]
NAMES = ["fixed_point_crc_utc", "gnss", "onenet_json", "at_fragmentation_urc", "flash_journal", "four_keys", "sht31_and_snapshot", "modem_integration", "lcd_rendering", "uart_dma_bsp", "location_selection_parsers", "location_modem_deadlines", "scan_disconnect_reconnect_1hz"]


def execute(args):
    result = subprocess.run(list(map(str, args)), cwd=ROOT, capture_output=True, timeout=90)
    output = (result.stdout + result.stderr).decode("utf-8", errors="replace")
    if result.returncode or "warning:" in output:
        print(output)
        raise SystemExit("Harness compilation/linking failed or warned")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--rotation", choices=("90", "270"), default="90")
    args = parser.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    includes = [ROOT / p for p in ("Tools/tests/stubs", ".", "Config", "Drivers", "Application", "Services", "Middlewares", "Drivers/Hardware/SHT31", "Middlewares/jsmn", "Drivers/STM32F4xx_HAL_Driver/Inc", "Drivers/CMSIS/Include", "Drivers/CMSIS/Device/ST/STM32F4xx/Include")]
    objects = []
    for source in SOURCES:
        obj = OUT / (Path(source).stem + ".o")
        execute([BIN / "armcc.exe", "--cpu=Cortex-M4", "--thumb", "--c99", "--no-multibyte-chars", "--split_sections", "-O1",
                 "-D__MICROLIB", "-DUSE_HAL_DRIVER", "-DSTM32F411xE", f"-DST7735_ROTATION=ST7735_ROTATION_{args.rotation}", *[f"-I{p}" for p in includes], "-c", ROOT / source, "-o", obj])
        objects.append(obj)
    elf = OUT / "harness.axf"
    execute([BIN / "armlink.exe", "--cpu=Cortex-M4", "--library_type=microlib", "--entry=test_entry", "--ro_base=0x08000000",
             "--rw_base=0x20000000", "--datacompressor", "off", *objects, "-o", elf])
    machine = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
    machine.mem_map(0x08000000, 0x100000)
    machine.mem_map(0x20000000, 0x200000)
    machine.mem_map(0x40000000, 0x30000)
    with elf.open("rb") as f:
        image = ELFFile(f)
        # AC5 combines load regions into segments; copy allocated sections to
        # their execution addresses so initialized RW variables start correctly.
        for section in image.iter_sections():
            if section["sh_flags"] & 2 and section["sh_type"] != "SHT_NOBITS" and section["sh_size"]:
                machine.mem_write(section["sh_addr"], section.data())
        symbols = {s.name: s["st_value"] for s in image.get_section_by_name(".symtab").iter_symbols()}
    machine.reg_write(UC_ARM_REG_SP, 0x201FF000)
    machine.reg_write(UC_ARM_REG_LR, symbols["test_done"] | 1)
    try:
        machine.emu_start(symbols["test_entry"] | 1, symbols["test_done"] & ~1, timeout=90_000_000, count=800_000_000)
    except Exception:
        print(f"Emulation stopped at PC={machine.reg_read(UC_ARM_REG_PC):#x}")
        raise
    if machine.reg_read(UC_ARM_REG_PC) != symbols["test_done"] & ~1:
        raise SystemExit(f"Harness did not finish; PC={machine.reg_read(UC_ARM_REG_PC):#x}, active suite={struct.unpack('<I', machine.mem_read(symbols['test_suite'],4))[0]}")
    counts = struct.unpack(f"<{len(NAMES)}I", machine.mem_read(symbols["test_counts"], len(NAMES)*4))
    failed = struct.unpack("<I", machine.mem_read(symbols["test_failed"], 4))[0]
    failures = [struct.unpack("<II", machine.mem_read(symbols["test_failures"] + 8 * i, 8)) for i in range(min(failed, 128))]
    print("Checks by suite: " + ", ".join(f"{name}={count}" for name, count in zip(NAMES, counts)))
    if failed:
        print('Integration observations: '+str(struct.unpack('<8I',machine.mem_read(symbols['integration_observations'],32))))
        for suite, line in failures:
            print(f"FAILED {NAMES[suite]} at C line {line}")
        raise SystemExit(f"{failed} firmware assertions failed")
    # Framebuffers are generated by the production ST7735 SPI command stream.
    preview_dir = ROOT / "Output/Validation"
    if args.rotation == "270":
        preview_dir /= "rotation_270"
    preview_dir.mkdir(parents=True, exist_ok=True)
    labels = ("Environment", "GNSS details / UTC+8", "Network", "Settings", "Saving 3600s", "Invalid / offline", "Coordinate / speed limits", "Failed save retains edit",
              "GNSS waiting", "Unconfigured / counter limits", "-45.00 C / 100.00 %RH", "Editing / confirm and cancel",
              "Wi-Fi fallback / unknown accuracy", "Last location expired", "Satellite diagnostics", "Cell fallback / 700 m")
    width, height, scale = 160, 128, 3
    tile_width, tile_height = width * scale, height * scale + 40
    sheet = Image.new("RGB", (4 * tile_width, 4 * tile_height), "#252b34")
    for i, label in enumerate(labels):
        pixels = struct.unpack("<20480H", machine.mem_read(symbols["framebuffers"] + i * 40960, 40960))
        img = Image.new("RGB", (width, height))
        img.putdata([(((v >> 11) & 31) * 255 // 31, ((v >> 5) & 63) * 255 // 63, (v & 31) * 255 // 31) for v in pixels])
        img.save(preview_dir / f"screen_{i}.png")
        x, y = (i % 4) * tile_width, (i // 4) * tile_height
        sheet.paste(img.resize((width * scale, height * scale), Image.Resampling.NEAREST), (x, y + 40))
        ImageDraw.Draw(sheet).text((x + 8, y + 12), label, fill="white")
    sheet.save(preview_dir / "screens.png")
    sheet.crop((0, 0, 4 * tile_width, tile_height)).save(preview_dir / "lcd_landscape.png")
    post = bytes(machine.mem_read(symbols["serialized_post"], 2048)).split(b"\0")[0].decode()
    properties = json.loads(post)["params"]
    for identifier in ("sensor_valid", "gnss_valid", "network_registered", "mqtt_connected"):
        value = properties[identifier]["value"]
        assert type(value) is bool, "OneNET bool values must be JSON booleans"
    precise_properties = json.loads(post, parse_float=Decimal)["params"]
    for identifier in ("temperature", "humidity"):
        assert precise_properties[identifier]["value"] % Decimal("0.01") == 0, "Measurement must conform to the model step"
    (preview_dir / "post.example.json").write_text(post, encoding="utf-8")
    result = {"utc": datetime.now(timezone.utc).isoformat(), "method": "AC5 production C in Unicorn Cortex-M with mocked hardware/RTOS",
              "checks": dict(zip(NAMES, counts)), "failed": 0, "total_checks": sum(counts), "hardware_verified": False,
              "lcd": {"width": width, "height": height, "rotation": int(args.rotation), "preview_states": len(labels)}}
    (preview_dir / "firmware_tests.json").write_text(json.dumps(result, indent=2), encoding="utf-8")
    print(f"PASS: {sum(counts)} assertions; actual LCD SPI output rendered to {(preview_dir / 'screens.png').relative_to(ROOT).as_posix()}")


if __name__ == "__main__":
    main()

"""Capture the live 128 x 64 OLED framebuffer through ST-Link (no firmware writes)."""
import argparse
import pathlib
import re
import subprocess
import time

from PIL import Image


def run(arguments):
    result = subprocess.run(arguments, capture_output=True, timeout=20, creationflags=subprocess.CREATE_NO_WINDOW)
    if result.returncode:
        raise RuntimeError(result.stdout[:1200].decode(errors="replace") + result.stderr[:1200].decode(errors="replace"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("name")
    parser.add_argument("--probe", default="52FF6D064985565331090387")
    parser.add_argument("--stlink", default=r"D:\Program Files (x86)\STMicroelectronics\STM32 ST-LINK Utility\ST-LINK Utility\ST-LINK_CLI.exe")
    parser.add_argument("--fromelf", default=r"D:\Program Files (x86)\KEIL\MDK\ARM\ARMCC\bin\fromelf.exe")
    args = parser.parse_args()
    if not re.fullmatch(r"[\w-]+", args.name):
        parser.error("name must be a filename without directory components")
    root = pathlib.Path(__file__).resolve().parents[1]
    output = root / "Output/Release"
    symbols = output / "symbols.txt"
    run([args.fromelf, "--text", "-s", "--output", str(symbols), str(output / "Objects/Project.axf")])
    match = re.search(r"\bOLED_DisplayBuf\s+(0x[0-9a-fA-F]+)", symbols.read_text(errors="replace"))
    if not match:
        raise RuntimeError("OLED framebuffer symbol is missing")
    evidence = root.parent / "交付文档/验收证据/OLED"
    evidence.mkdir(parents=True, exist_ok=True)
    # Unique dump names prevent the legacy CLI's interactive overwrite prompt.
    # HOTPLUG leaves the MCU running; -Run would restart the application.
    raw = evidence / f"{args.name}-{time.time_ns()}.bin"
    run([args.stlink, "-c", "SN=" + args.probe, "SWD", "HOTPLUG", "-Dump", match[1], "0x400", str(raw)])
    data = raw.read_bytes()
    if len(data) != 1024:
        raise RuntimeError(f"Unexpected framebuffer size: {len(data)}")
    image = Image.new("RGB", (128, 64), (12, 22, 30))
    for y in range(64):
        for x in range(128):
            if data[(y // 8) * 128 + x] & (1 << (y % 8)):
                image.putpixel((x, y), (235, 248, 255))
    path = evidence / (args.name + ".png")
    image.resize((768, 384), Image.Resampling.NEAREST).save(path)
    print(path)


if __name__ == "__main__":
    main()

"""Rebuild the Keil AC5 project and verify the application/config memory boundary."""
import argparse
import configparser
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
from datetime import datetime, timezone
from configure_cloud import load_config, write_header

ROOT = Path(__file__).resolve().parents[1]
UV4 = Path(r"D:\Program Files (x86)\KEIL\MDK\UV4\UV4.exe")


def hex_bounds(path):
    upper = 0
    addresses = []
    for line in path.read_text(encoding="ascii").splitlines():
        record = bytes.fromhex(line[1:])
        if not line.startswith(":") or sum(record) & 255 or len(record) != record[0] + 5:
            raise ValueError("Invalid Intel HEX record")
        count, address, kind = record[0], int.from_bytes(record[1:3], "big"), record[3]
        if kind == 4:
            upper = int.from_bytes(record[4:6], "big") << 16
        elif kind == 2:
            upper = int.from_bytes(record[4:6], "big") << 4
        elif kind == 0 and count:
            start, end = upper + address, upper + address + count
            if start < 0x08000000 or end > 0x08040000:
                raise ValueError("Firmware crosses the reserved configuration sectors")
            addresses.append((start, end))
    if not addresses:
        raise ValueError("Empty HEX")
    return min(a for a, _ in addresses), max(b for _, b in addresses)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--uv4", type=Path, default=UV4)
    args = parser.parse_args()
    try:
        cloud = load_config()
        write_header(cloud, ROOT / "Config/cloud_credentials.h")
    except (OSError, configparser.Error, ValueError, TypeError, KeyError):
        raise SystemExit("Device 2 cloud configuration rejected; no private data was printed.") from None
    log = ROOT / "Output/Listings/build.log"
    log.parent.mkdir(parents=True, exist_ok=True)
    if log.exists():
        log.unlink()
    start = subprocess.STARTUPINFO() if os.name == "nt" else None
    if start:
        start.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        start.wShowWindow = 0
    result = subprocess.run([str(args.uv4), "-r", str(ROOT / "Projects/MDK_ARM/Project.uvprojx"),
                             "-t", "Template", "-o", str(log)], cwd=ROOT, startupinfo=start, timeout=120)
    text = log.read_bytes().decode("utf-8", errors="replace") if log.exists() else ""
    totals = re.search(r"- (\d+) Error\(s\), (\d+) Warning\(s\)", text)
    if result.returncode or not totals or totals.groups() != ("0", "0"):
        print(text)
        raise SystemExit("Build failed or contained warnings")
    sizes = re.search(r"Code=(\d+) RO-data=(\d+) RW-data=(\d+) ZI-data=(\d+)", text)
    memory = dict(zip(("code", "ro", "rw", "zi"), map(int, sizes.groups())))
    memory["ram_total"] = memory["rw"] + memory["zi"]
    memory["ram_margin"] = 128 * 1024 - memory["ram_total"]
    mapping = (ROOT / "Output/Listings/Project.map").read_text(errors="replace")
    if not re.search(r"Load Region LR_IROM1 .*Max: 0x00040000", mapping):
        raise SystemExit("The linker does not enforce the 256 KiB application boundary")
    if memory["ram_margin"] < 16 * 1024:
        raise SystemExit("Insufficient static RAM margin")
    firmware = ROOT / "Output/Objects/Project.hex"
    low, high = hex_bounds(firmware)
    binary = ROOT / "Output/Objects/Project.bin"
    fromelf = args.uv4.parent.parent / "ARM/ARMCC/bin/fromelf.exe"
    subprocess.run([str(fromelf), "--bin", f"--output={binary}", str(ROOT / "Output/Objects/Project.axf")], check=True, timeout=30)
    data = {"utc": datetime.now(timezone.utc).isoformat(), "compiler": "AC5 5.06 update 7 build 960",
            "product_id": cloud["product_id"], "device_name": cloud["device_name"],
            "mqtt_host": cloud["mqtt_host"], "mqtt_port": cloud["mqtt_port"],
            "token_expiry_utc": datetime.fromtimestamp(cloud["expiry"], timezone.utc).isoformat(),
            "errors": 0, "warnings": 0, "memory_bytes": memory, "hex_start": hex(low),
            "hex_end_exclusive": hex(high), "hex_sha256": hashlib.sha256(firmware.read_bytes()).hexdigest(),
            "bin_sha256": hashlib.sha256(binary.read_bytes()).hexdigest()}
    out = ROOT / "Output/Validation"
    out.mkdir(parents=True, exist_ok=True)
    (out / "build.json").write_text(json.dumps(data, indent=2), encoding="utf-8")
    print(f"AC5 rebuild: 0 errors, 0 warnings. RAM {memory['ram_total']} / 131072 bytes; HEX ends at {high:#010x}.")


if __name__ == "__main__":
    main()

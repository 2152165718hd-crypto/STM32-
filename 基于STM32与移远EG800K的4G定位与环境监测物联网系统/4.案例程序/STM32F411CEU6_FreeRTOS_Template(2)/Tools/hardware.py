"""Detect hardware, verify STM32F411CE identity, program sectors 0..5 and capture USB diagnostics."""
import argparse
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Tools/.deps"))
from serial import Serial, SerialException
from serial.tools import list_ports
from build import hex_bounds

STLINK = Path(r"D:\Program Files (x86)\STMicroelectronics\STM32 ST-LINK Utility\ST-LINK Utility\ST-LINK_CLI.exe")
JLINK = Path(r"C:\Program Files\SEGGER\JLink_V924a\JLink.exe")
OUT = ROOT / "Output/Validation"


def run(args, timeout=45):
    startup = subprocess.STARTUPINFO() if os.name == "nt" else None
    if startup:
        startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        startup.wShowWindow = 0
    result = subprocess.run(list(map(str, args)), input=b"", capture_output=True, timeout=timeout, startupinfo=startup)
    return result.returncode, (result.stdout + result.stderr).decode("utf-8", errors="replace")


def pnp_devices():
    code, text = run(["powershell.exe", "-NoProfile", "-Command",
        "Get-CimInstance Win32_PnPEntity | Where-Object { $_.Status -eq 'OK' -and ($_.Name -match 'ST-LINK|J-Link|SEGGER|STM32' -or $_.PNPDeviceID -match 'VID_1366|VID_0483') } | Select-Object Name,PNPDeviceID | ConvertTo-Json -Compress"])
    if code:
        raise RuntimeError("Windows hardware inventory failed")
    items = json.loads(text) if text.strip() else []
    return items if isinstance(items, list) else [items]


def detect():
    devices = pnp_devices()
    ports = [{"port": p.device, "vid": p.vid, "pid": p.pid, "description": p.description, "serial": p.serial_number}
             for p in list_ports.comports() if p.vid == 0x0483 and p.pid == 0x5740]
    link_output = "ST-LINK CLI unavailable"
    if STLINK.exists():
        _, link_output = run([STLINK, "-List"])
    stlinks = re.findall(r"^\s*(?:ST-LINK SN|Serial Number|SN)\s*[:=]\s*(\S+)", link_output, flags=re.I | re.M)
    has_stlink = "No ST-LINK detected" not in link_output and bool(stlinks or any(re.search(r"ST-?LINK", x.get("Name", ""), re.I) for x in devices))
    jlinks = [d for d in devices if "VID_1366" in d.get("PNPDeviceID", "") or re.search(r"J-Link|SEGGER", d.get("Name", ""), re.I)]
    return {"utc": datetime.now(timezone.utc).isoformat(), "devices": devices, "cdc_ports": ports,
            "stlink_present": has_stlink, "jlink_present": bool(jlinks), "stlink_tools": STLINK.exists(), "jlink_tools": JLINK.exists(),
            "stlink_inventory": link_output.strip()}


def target_identity(text):
    chip = re.search(r"(?:0x)?E0042000\s*[:=]\s*(?:0x)?([A-Fa-f0-9]{4,8})", text, re.I)
    size = re.search(r"(?:0x)?1FFF7A22\s*[:=]\s*(?:0x)?([A-Fa-f0-9]{4,8})", text, re.I)
    voltage = re.search(r"(?:Target\s+voltage|Voltage|VTref)(?:\s+detected|\s+is)?\s*[:=]\s*([0-9.]+)\s*V", text, re.I)
    if not chip or not size or not voltage:
        raise RuntimeError("Target chip ID, Flash size or supply voltage could not be read; see preflight.log")
    data = {"device_id": int(chip[1], 16) & 0xFFF, "flash_kib": int(size[1], 16) & 0xFFFF, "voltage": float(voltage[1])}
    if data["device_id"] != 0x431 or data["flash_kib"] != 512 or not 2.7 <= data["voltage"] <= 3.6:
        raise RuntimeError("Target is not a powered STM32F411 with 512 KiB Flash and a 2.7..3.6 V supply")
    return data


def jlink_script(commands, directory):
    script = directory / "commands.jlink"
    script.write_text("\n".join(commands + ["exit", ""]), encoding="utf-8")
    return run([JLINK, "-NoGui", "1", "-ExitOnError", "1", "-device", "STM32F411CE", "-if", "SWD", "-speed", "1000",
                "-autoconnect", "1", "-CommanderScript", script], timeout=60)


def program(inventory):
    firmware = ROOT / "Output/Objects/Project.hex"
    hex_bounds(firmware)
    if inventory["stlink_present"] and STLINK.exists():
        method = "ST-Link"
        code, preflight = run([STLINK, "-c", "SWD", "HOTPLUG", "-TVolt", "-r32", "0xE0042000", "1", "-r16", "0x1FFF7A22", "1"])
    elif inventory["jlink_present"] and JLINK.exists():
        method = "J-Link"
        with tempfile.TemporaryDirectory(prefix="stm32-preflight-") as folder:
            code, preflight = jlink_script(["h", "mem32 0xE0042000 1", "mem16 0x1FFF7A22 1"], Path(folder))
    else:
        print("No supported programmer is connected; software verification is available.")
        return {"status": "waiting_for_programmer"}
    (OUT / "preflight.log").write_text(preflight, encoding="utf-8")
    if code:
        raise RuntimeError("Target connection failed; see preflight.log")
    identity = target_identity(preflight)
    with tempfile.TemporaryDirectory(prefix="stm32-program-") as folder:
        folder = Path(folder)
        before, after = folder / "config-before.bin", folder / "config-after.bin"
        # Older programmer tools handle ASCII paths more consistently.
        payload = folder / "firmware.hex"
        payload.write_bytes(firmware.read_bytes())
        if method == "ST-Link":
            code, log = run([STLINK, "-c", "SWD", "-Dump", "0x08040000", "0x40000", before])
            if code or not before.exists() or before.stat().st_size != 0x40000:
                raise RuntimeError("Configuration backup failed; no programming was started")
            code, log = run([STLINK, "-c", "SWD", "-SE", "0", "5", "-P", payload, "ske", "-V", "after_programming"], timeout=60)
            (OUT / "programming.log").write_text(log, encoding="utf-8")
            if code or not re.search(r"verification.*(?:successful|OK)|verified successfully", log, re.I):
                raise RuntimeError("Programming/verification failed; see programming.log")
            code, log = run([STLINK, "-c", "SWD", "-Dump", "0x08040000", "0x40000", after])
        else:
            binary = folder / "firmware.bin"
            original_binary = ROOT / "Output/Objects/Project.bin"
            metadata = json.loads((OUT / "build.json").read_text())
            if hashlib.sha256(original_binary.read_bytes()).hexdigest() != metadata["bin_sha256"] or hashlib.sha256(firmware.read_bytes()).hexdigest() != metadata["hex_sha256"]:
                raise RuntimeError("Firmware artifacts do not match the last verified build")
            binary.write_bytes(original_binary.read_bytes())
            code, log = jlink_script(["h", f'savebin "{before}", 0x08040000, 0x40000'], folder)
            if code or not before.exists() or before.stat().st_size != 0x40000:
                raise RuntimeError("Configuration backup failed; no programming was started")
            code, log = jlink_script(["h", "erase 0x08000000 0x0803FFFF", f'loadfile "{payload}"', f'verifybin "{binary}", 0x08000000'], folder)
            (OUT / "programming.log").write_text(log, encoding="utf-8")
            if code or not re.search(r"verify successful|verification.*successful", log, re.I):
                raise RuntimeError("J-Link programming/verification failed; see programming.log")
            code, log = jlink_script(["h", f'savebin "{after}", 0x08040000, 0x40000'], folder)
        if code or not after.exists() or after.read_bytes() != before.read_bytes():
            raise RuntimeError("Configuration-sector preservation check failed; target remains halted")
        if method == "ST-Link":
            code, log = run([STLINK, "-c", "SWD", "-Rst", "-Run"])
        else:
            code, log = jlink_script(["r", "g"], folder)
        if code:
            raise RuntimeError("Firmware verified but reset/run failed")
    print(f"{method}: verified STM32F411, programmed and verified application; configuration sectors preserved.")
    return {"status": "programmed_verified", "programmer": method, "target": identity, "config_preserved": True,
            "hex_sha256": hashlib.sha256(firmware.read_bytes()).hexdigest()}


def diagnostics(seconds, explicit_port=None):
    deadline = time.monotonic() + seconds
    next_sample = 0
    connection = None
    sessions = 0
    commands = ["info", "status", "tasks", "free", "usb", "key", "at ATI", "at AT+CPIN?",
                "at AT+CEREG?", "at AT+CSQ", "at AT+CFUN?", "at AT+COPS?", "at AT+CGATT?", "at AT+QGPS?"]
    filename = OUT / ("usb-" + datetime.now().strftime("%Y%m%d-%H%M%S") + ".log")
    with filename.open("w", encoding="utf-8") as log:
        while time.monotonic() < deadline:
            if connection is None:
                candidates = [p.device for p in list_ports.comports() if p.vid == 0x0483 and p.pid == 0x5740]
                port = explicit_port or (candidates[0] if len(candidates) == 1 else None)
                if not port:
                    if sessions == 0 and not candidates:
                        print("STM32 USB CDC is not connected; serial validation is pending.")
                        return {"status": "waiting_for_usb"}
                    if len(candidates) > 1:
                        raise RuntimeError("Multiple STM32 CDC ports are present; specify --port for this board")
                    time.sleep(0.25)
                    continue
                try:
                    connection = Serial(port, baudrate=115200, timeout=0.2, write_timeout=1)
                    connection.dtr = True
                    sessions += 1
                    log.write(f"\n[HOST] USB session={sessions} port={port}\n")
                    # The CLI discards stale input when a new DTR session starts.
                    # Let it activate and send its welcome prompt before issuing commands.
                    next_sample = time.monotonic() + 1
                except SerialException:
                    time.sleep(0.25)
                    continue
            try:
                chunk = connection.read(max(1, connection.in_waiting)).decode("utf-8", errors="replace")
                if chunk:
                    log.write(chunk)
                    log.flush()
                if time.monotonic() >= next_sample:
                    for command in commands:
                        connection.write((command + "\r\n").encode("ascii"))
                        time.sleep(0.15)
                        log.write(connection.read(max(1, connection.in_waiting)).decode("utf-8", errors="replace"))
                    log.flush()
                    next_sample = time.monotonic() + 10
            except (SerialException, OSError):
                connection.close()
                connection = None
    if connection:
        connection.close()
    print(f"USB diagnostics captured for {seconds} seconds: {filename.name}")
    return {"status": "captured_requires_review", "seconds": seconds, "sessions": sessions, "log": str(filename)}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--program", action="store_true")
    parser.add_argument("--seconds", type=int, default=60)
    parser.add_argument("--port")
    parser.add_argument("--detect-only", action="store_true")
    args = parser.parse_args()
    if not 1 <= args.seconds <= 86400:
        parser.error("--seconds must be 1..86400")
    OUT.mkdir(parents=True, exist_ok=True)
    inventory = detect()
    (OUT / "hardware.json").write_text(json.dumps(inventory, indent=2, ensure_ascii=False), encoding="utf-8")
    print(f"Hardware: ST-Link={inventory['stlink_present']}, J-Link={inventory['jlink_present']}, STM32 CDC ports={len(inventory['cdc_ports'])}.")
    if args.detect_only:
        return
    result = {"utc": datetime.now(timezone.utc).isoformat()}
    try:
        if args.program:
            result["programming"] = program(inventory)
            time.sleep(2)
        result["usb"] = diagnostics(args.seconds, args.port)
    except (RuntimeError, subprocess.TimeoutExpired, OSError) as exc:
        result["failure"] = str(exc)
        print(str(exc))
    (OUT / "hardware_validation.json").write_text(json.dumps(result, indent=2, ensure_ascii=False), encoding="utf-8")
    if "failure" in result:
        raise SystemExit(1)


if __name__ == "__main__":
    main()

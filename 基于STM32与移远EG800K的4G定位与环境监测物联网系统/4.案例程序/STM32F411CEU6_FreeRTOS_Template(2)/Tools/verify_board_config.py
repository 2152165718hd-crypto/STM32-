"""Verify period boundaries, Flash persistence and USB recovery on the attached board."""
from datetime import datetime, timezone
import json
from pathlib import Path
import re
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Tools/.deps"))
from serial import Serial, SerialException
from serial.tools import list_ports


def main():
    ports = [p for p in list_ports.comports() if p.vid == 0x0483 and p.pid == 0x5740]
    if len(ports) != 1:
        raise SystemExit("A unique STM32 USB CDC device is required.")
    serial_number = ports[0].serial_number
    connection = None
    original = None
    restored = False
    checks = []
    output = ROOT / "Output/Validation"
    output.mkdir(parents=True, exist_ok=True)
    result = {"utc": datetime.now(timezone.utc).isoformat(), "method": "actual STM32 USB CLI and Flash", "checks": checks}
    log = (output / "usb-config-verification.log").open("w", encoding="utf-8")

    def read(seconds, disconnect_ok=False):
        text = ""
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            try:
                text += connection.read(max(1, connection.in_waiting)).decode("utf-8", errors="replace")
            except (SerialException, OSError):
                if not disconnect_ok:
                    raise
                break
        log.write(text)
        log.flush()
        return text

    def connect():
        nonlocal connection
        deadline = time.monotonic() + 15
        while time.monotonic() < deadline:
            matches = [p for p in list_ports.comports() if p.vid == 0x0483 and p.pid == 0x5740 and p.serial_number == serial_number]
            if len(matches) == 1:
                try:
                    connection = Serial(matches[0].device, 115200, timeout=0.2, write_timeout=1)
                    connection.dtr = True
                    log.write("\n[HOST] connected " + matches[0].device + "\n")
                    read(1.5)
                    return
                except (SerialException, OSError):
                    if connection is not None:
                        connection.close()
                        connection = None
            time.sleep(0.2)
        raise RuntimeError("USB CDC did not recover within 15 seconds")

    def command(text, seconds=1.5, disconnect_ok=False):
        log.write("\n[HOST] " + text + "\n")
        connection.write((text + "\r\n").encode("ascii"))
        return read(seconds, disconnect_ok)

    def status():
        match = re.search(r"interval=(\d+) s sequence=(\d+) saved=(\d+)", command("status"))
        if not match:
            raise RuntimeError("CLI status response is missing")
        return tuple(map(int, match.groups()))

    def period(value):
        response = command("period " + str(value), 3)
        actual, sequence, saved = status()
        if actual != value or saved != 1 or "[CONFIG] saved" not in response:
            raise RuntimeError("Period was not committed to Flash")
        return sequence

    def reboot():
        nonlocal connection
        command("reboot", 0.5, True)
        connection.close()
        connection = None
        time.sleep(1)
        connect()

    try:
        connect()
        original = status()[0]
        if not 1 <= original <= 3600:
            raise RuntimeError("Original period is outside the valid range")
        result["original_interval"] = original
        sequence = period(1)
        checks.append("1-second minimum saved")
        for value in (0, 3601):
            response = command("period " + str(value))
            if "Usage: period <1..3600>" not in response or status() != (1, sequence, 1):
                raise RuntimeError("Invalid period changed the saved configuration")
            checks.append(str(value) + " rejected without a Flash update")
        sequence = period(3600)
        checks.append("3600-second maximum saved")
        if period(3600) != sequence:
            raise RuntimeError("Unchanged period created a new Flash record")
        checks.append("unchanged value preserves Flash sequence")
        reboot()
        if status() != (3600, sequence, 1):
            raise RuntimeError("Saved maximum was not restored after reboot")
        checks.append("3600 restored after reboot; USB console recovered")
        sequence = period(original)
        reboot()
        if status() != (original, sequence, 1):
            raise RuntimeError("Original period was not restored after reboot")
        restored = True
        checks.append("original period restored and retained after reboot; USB console recovered")
        command("info")
        command("free")
        command("tasks")
        result["status"] = "passed"
    except (RuntimeError, SerialException, OSError) as exc:
        result["status"] = "failed"
        result["failure_type"] = type(exc).__name__
    finally:
        if original is not None and not restored:
            try:
                if connection is None:
                    connect()
                period(original)
                restored = True
            except (RuntimeError, SerialException, OSError):
                pass
        result["original_interval_restored"] = restored
        if connection is not None:
            connection.close()
        log.close()
        (output / "board_config_tests.json").write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    print("Board configuration: " + result["status"] + "; " + str(len(checks)) + " checks; original interval restored=" + str(restored) + ".")
    if result["status"] != "passed" or not restored:
        raise SystemExit(1)


if __name__ == "__main__":
    main()

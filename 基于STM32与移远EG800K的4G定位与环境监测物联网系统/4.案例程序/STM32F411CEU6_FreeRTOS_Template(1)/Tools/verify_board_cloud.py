"""Exercise the real board through USB and OneNET HTTPS; never publish PC sensor data."""
import argparse
from datetime import datetime, timezone, timedelta
from decimal import Decimal
from email.utils import parsedate_to_datetime
import json
import math
from pathlib import Path
import re
import sys
import time
from urllib.parse import urlencode
from urllib.request import Request, urlopen

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Tools/.deps"))
from serial import Serial, SerialException
from serial.tools import list_ports


def stamp():
    return datetime.now(timezone(timedelta(hours=8))).isoformat(timespec="seconds")


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def write_json(path, value):
    path.write_text(json.dumps(value, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


class Board:
    def __init__(self, folder):
        ports = [p for p in list_ports.comports() if (p.vid, p.pid) == (0x0483, 0x5740)]
        require(len(ports) == 1, "A unique STM32 USB CDC device is required")
        self.serial_number = ports[0].serial_number
        self.connection = None
        self.log = (folder / "usb-cloud-and-stability.log").open("a", encoding="utf-8")
        self.replies = []
        self.scan_events = []
        self.partial = ""
        self.connect()

    def connect(self):
        deadline = time.monotonic() + 20
        while time.monotonic() < deadline:
            for p in list_ports.comports():
                if (p.vid, p.pid, p.serial_number) != (0x0483, 0x5740, self.serial_number):
                    continue
                try:
                    self.connection = Serial(p.device, 115200, timeout=0.15, write_timeout=1)
                    self.connection.dtr = True
                    self.log.write(f"\n[HOST {stamp()}] connected {p.device}\n")
                    self.read(1.2)
                    return
                except (SerialException, OSError):
                    if self.connection:
                        self.connection.close()
                        self.connection = None
            time.sleep(0.2)
        raise RuntimeError("USB CDC did not recover within 20 seconds")

    def read(self, seconds, disconnect_ok=False):
        deadline = time.monotonic() + seconds
        chunks = []
        while time.monotonic() < deadline:
            try:
                data = self.connection.read(max(1, self.connection.in_waiting)).decode("utf-8", errors="replace")
            except (SerialException, OSError):
                if disconnect_ok:
                    break
                raise
            if data:
                chunks.append(data)
                self.log.write(data)
                self.log.flush()
                self.partial += data
                while "\n" in self.partial:
                    line, self.partial = self.partial.split("\n", 1)
                    match = re.search(r"OneNET post id=(\d+) code=(\d+)", line)
                    if match:
                        self.replies.append({"time": stamp(), "epoch": time.time(), "monotonic": time.monotonic(),
                                             "id": int(match[1]), "code": int(match[2])})
                    scan = re.search(r"\[SCAN\] (begin|end) tick=(\d+)(?: result=(\d+))?", line)
                    if scan:
                        self.scan_events.append({"kind": scan[1], "tick_ms": int(scan[2]),
                                                 "result": int(scan[3]) if scan[3] else None,
                                                 "time": stamp()})
        return "".join(chunks)

    def command(self, text, seconds=0.65, disconnect_ok=False):
        self.log.write(f"\n[HOST {stamp()}] {text}\n")
        self.connection.write((text + "\r\n").encode("ascii"))
        return self.read(seconds, disconnect_ok)

    def status(self):
        text = self.command("status")
        patterns = {
            "sensor": (r"Sensor: valid=(\d+) T=(-?[\d.]+) C RH=([\d.]+) % age=(\d+) ms",
                       ("valid", "temperature_c", "humidity_percent", "age_ms")),
            "gnss": (r"GNSS: valid=(\d+)", ("valid",)),
            "modem": (r"SIM=(\d+) registered=(\d+) CSQ=(\d+) MQTT=(\d+) cloud=(\d+)",
                      ("sim_ready", "registered", "csq", "mqtt_connected", "cloud_configured")),
            "config": (r"interval=(\d+) s sequence=(\d+) saved=(\d+) reports OK=(\d+) fail=(\d+) last=(\d+) ms",
                       ("interval", "sequence", "saved", "reports_ok", "reports_failed", "last_report_ms")),
            "errors": (r"AT errors=(\d+) reconnects=(\d+) RX loss=(\d+) LCD errors=(\d+)",
                       ("at_errors", "reconnects", "rx_losses", "lcd_errors")),
            "location": (r"Location: valid=(\d+) source=(\d+) lat=(-?[\d.]+) lon=(-?[\d.]+) accuracy=(-?\d+) m estimated=(\d+) age=(\d+) s sequence=(\d+)",
                         ("valid", "source", "latitude", "longitude", "accuracy_m", "accuracy_estimated", "age_seconds", "sequence")),
            "capabilities": (r"Location capabilities: NMEA=(\d+) AGNSS=(\d+) WiFi=(\d+) Cell=(\d+) HTTPS=(\d+) WiFi wait=(\d+) s",
                             ("nmea", "agnss", "wifi", "cell", "https", "wifi_wait_seconds")),
            "clock": (r"clockUTC=(\d+) HostCheck=(\d+)", ("utc_epoch", "hostname_check")),
        }
        result = {"time": stamp(), "epoch": time.time()}
        version = re.search(r"Firmware: (\S+)", text)
        require(version is not None, "CLI firmware version is missing")
        result["firmware_version"] = version[1]
        for name, (pattern, keys) in patterns.items():
            match = re.search(pattern, text)
            require(match is not None, f"CLI {name} status is missing")
            result[name] = {key: (float(value) if "." in value else int(value))
                            for key, value in zip(keys, match.groups())}
        fix = re.search(r"GNSS: valid=\d+ lat=(-?[\d.]+) lon=(-?[\d.]+) UTC=(\S*) age=(\d+) ms", text)
        motion = re.search(r"altitude=(-?[\d.]+) m speed=([\d.]+) m/s", text)
        diag = re.search(r"GNSS diag: phase=(\d+) used=(-?\d+) visible=(-?\d+) HDOP=(-?\d+)/100 CN0=(-?\d+) constellations=(\d+) search=(\d+) s", text)
        require(fix is not None and motion is not None and diag is not None, "CLI GNSS details are missing")
        result["gnss"].update(latitude=float(fix[1]), longitude=float(fix[2]), utc=fix[3], age_ms=int(fix[4]),
                             altitude_m=float(motion[1]), speed_mps=float(motion[2]))
        result["gnss_diag"] = dict(zip(("phase", "used", "visible", "hdop_centi", "cn0", "constellations", "search_s"),
                                       map(int, diag.groups())))
        return result

    def ready(self, interval=None, timeout=75):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            s = self.status()
            if all(s["modem"][k] == 1 for k in ("sim_ready", "registered", "mqtt_connected")):
                if interval is None or s["config"]["interval"] == interval:
                    return s
            self.read(1)
        raise RuntimeError("The board did not regain its expected MQTT/configuration state")

    def report(self):
        start = len(self.replies)
        self.command("report")
        deadline = time.monotonic() + 20
        while time.monotonic() < deadline:
            if any(r["code"] == 200 for r in self.replies[start:]):
                return
            self.read(0.5)
        raise RuntimeError("No real board property post received a successful OneNET reply")

    def reboot(self, interval, sequence):
        self.command("reboot", 0.3, True)
        self.connection.close()
        self.connection = None
        time.sleep(1)
        self.connect()
        s = self.ready(interval)
        require(s["config"]["saved"] == 1 and s["config"]["sequence"] == sequence,
                "Saved configuration did not survive reboot")
        self.report()
        s = self.status()
        require(all(v == 0 for v in s["errors"].values()) and s["config"]["reports_failed"] == 0,
                "Reboot recovered with unintended AT/reconnect/RX/LCD/post faults")
        return s

    def resources(self):
        text = self.command("free")
        match = re.search(r"Heap: configured=(\d+) free=(\d+) minimum=(\d+) bytes", text)
        require(match is not None, "Heap diagnostics are missing")
        heap = dict(zip(("configured", "free", "minimum"), map(int, match.groups())))
        text = self.command("tasks")
        stacks = {m[0].strip(): int(m[1]) for m in re.findall(
            r"^\s*([A-Za-z0-9_ ]+?)\s+[XRBSDE]\s+\d+\s+(\d+)\s+\d+\s+\d+", text, re.M)}
        require("modem" in stacks and "sensor" in stacks, "Task stack diagnostics are missing")
        text = self.command("usb")
        tx = re.search(r"TX: accepted=(\d+) completed=(\d+) dropped=(\d+) bytes=(\d+) timeout=(\d+) cancelled=(\d+) IO=(\d+) ISRdrop=(\d+)", text)
        require(tx is not None, "USB diagnostics are missing")
        usb = dict(zip(("accepted", "completed", "dropped", "dropped_bytes", "timeout", "cancelled", "io_errors", "isr_drops"), map(int, tx.groups())))
        return {"time": stamp(), "heap": heap, "stack_unused_words": stacks, "usb_tx": usb}

    def close(self):
        if self.connection:
            self.connection.close()
        self.log.close()


class Cloud:
    def __init__(self, folder):
        self.config = json.loads((ROOT.parent / "云平台参数/cloud_config.json").read_text(encoding="utf-8-sig"))
        self.folder = folder
        self.host_clock_offset = None
        evidence = folder / "onenet-api-evidence.json"
        self.calls = json.loads(evidence.read_text(encoding="utf-8")) if evidence.exists() else []

    def request(self, route, params, post=False):
        url = "https://iot-api.heclouds.com/" + route
        headers = {"authorization": self.config["token"]}
        if post:
            headers["Content-Type"] = "application/json"
            req = Request(url, data=json.dumps(params).encode(), headers=headers, method="POST")
        else:
            req = Request(url + "?" + urlencode(params), headers=headers)
        started = time.time()
        with urlopen(req, timeout=15) as response:
            server_date = response.headers.get("Date")
            data = json.load(response)
        finished = time.time()
        if server_date:
            # HTTP Date has one-second precision; the midpoint avoids assuming the PC clock is correct.
            self.host_clock_offset = parsedate_to_datetime(server_date).timestamp() + 0.5 - (started + finished) / 2
        # These three endpoints return only models, property data and command replies.
        self.calls.append({"time": stamp(), "route": route, "request": params, "response": data,
                           "server_date": server_date, "host_clock_offset_seconds": self.host_clock_offset})
        write_json(self.folder / "onenet-api-evidence.json", self.calls)
        return data

    def now(self):
        require(self.host_clock_offset is not None, "OneNET server time reference is unavailable")
        return time.time() + self.host_clock_offset

    def identity(self):
        return {"product_id": self.config["product_id"], "device_name": self.config["device_name"]}

    def properties(self, interval=None):
        data = self.request("thingmodel/query-device-property", self.identity())
        require(data.get("code") == 0, "OneNET property query failed")
        props = {p["identifier"]: p for p in data["data"]}
        for key in ("temperature", "humidity", "sensor_valid", "gnss_valid", "csq",
                    "network_registered", "mqtt_connected", "report_interval"):
            require("value" in props.get(key, {}), f"Real cloud value is missing: {key}")
            require(abs(self.now() - int(props[key]["time"]) / 1000) < 45, f"Cloud value is stale: {key}")
        for key in ("sensor_valid", "network_registered", "mqtt_connected"):
            require(props[key]["value"] == "true", f"Cloud validity flag is false: {key}")
        if interval is not None:
            require(int(props["report_interval"]["value"]) == interval, "Cloud interval does not match the board")
        for key in ("temperature", "humidity"):
            require(Decimal(props[key]["value"]) % Decimal("0.01") == 0, "Cloud measurement violates the 0.01 step")
        return {p["identifier"]: {k: p[k] for k in ("value", "time", "data_type") if k in p}
                for p in data["data"]}

    def model(self):
        data = self.request("thingmodel/query-thing-model", {"product_id": self.config["product_id"]})
        require(data.get("code") == 0, "OneNET model query failed")
        actual = {p["identifier"]: p for p in data["data"]["properties"]}
        local = json.loads((ROOT.parent / "thingmodel-stm32-eg800k.json").read_text(encoding="utf-8-sig"))
        require(set(actual) == {p["identifier"] for p in local["properties"]}, "Platform property identifiers differ from the firmware model")
        for p in local["properties"]:
            a = actual[p["identifier"]]
            require(a["dataType"]["type"] == p["dataType"]["type"] and a["accessMode"] == p["accessMode"], "Platform type/access mismatch")
            for key in ("min", "max", "step"):
                if key in p["dataType"]["specs"]:
                    require(Decimal(a["dataType"]["specs"][key]) == Decimal(p["dataType"]["specs"][key]), "Platform range/step mismatch")
        return len(actual)

    def set_interval(self, interval):
        return self.request("thingmodel/set-device-property", self.identity() | {"params": {"report_interval": interval}}, True)


def functional(board, cloud, result, save):
    checks = result["checks"]
    s = board.ready()
    original = s["config"]["interval"]
    result["original_interval"] = original
    result["original_interval_restored"] = False
    result["platform_property_count"] = cloud.model()
    checks.append(f"actual platform model: {result['platform_property_count']} identifiers, types, access modes, ranges and steps")
    board.report()
    result["initial_cloud_values"] = cloud.properties(original)
    checks.append("real SHT31 data and current GNSS validity flags stored by OneNET")
    for interval in (1, 2, 15, 3600):
        response = cloud.set_interval(interval)
        require(response.get("code") == 0 and response.get("data", {}).get("code") == 200,
                f"Cloud set {interval} did not receive device code=200")
        s = board.ready(interval)
        require(s["config"]["saved"] == 1, "Cloud interval was not committed")
        board.report()
        cloud.properties(interval)
        checks.append(f"cloud set {interval}: device code=200, Flash saved, real post reflects new interval")
        save()
    sequence = s["config"]["sequence"]
    response = cloud.set_interval(3600)
    require(response.get("code") == 0 and response.get("data", {}).get("code") == 200, "Repeated cloud set failed")
    require(board.status()["config"]["sequence"] == sequence, "Repeated cloud value wrote another Flash record")
    checks.append("unchanged cloud interval does not append a Flash record")
    for interval in (0, 3601):
        response = cloud.set_interval(interval)
        require(response.get("code") != 0 or response.get("data", {}).get("code") != 200, "Invalid cloud interval was accepted")
        s = board.status()
        require(s["config"]["interval"] == 3600 and s["config"]["sequence"] == sequence, "Invalid cloud interval modified Flash")
        checks.append(f"cloud/API rejects {interval}; board interval and Flash sequence unchanged")
    result.setdefault("reboots", []).append(board.reboot(3600, sequence))
    checks.append("cloud-saved 3600 survives reboot; USB/MQTT recover with no AT/reconnect/RX/LCD/post faults")
    response = cloud.set_interval(original)
    require(response.get("code") == 0 and response.get("data", {}).get("code") == 200, "Restoring the original interval through cloud failed")
    s = board.ready(original)
    result["reboots"].append(board.reboot(original, s["config"]["sequence"]))
    result["original_interval_restored"] = True
    checks.append("original interval restored through cloud and retained after reboot")
    before_status = board.status()
    before = before_status["errors"]["reconnects"]
    board.command("reconnect")
    board.ready(original)
    board.report()
    s = board.status()
    require(s["errors"]["reconnects"] == before + 1, "Forced reconnect caused additional unintended retries")
    require(all(s["errors"][k] == before_status["errors"][k] for k in ("at_errors", "rx_losses", "lcd_errors"))
            and s["config"]["reports_failed"] == before_status["config"]["reports_failed"],
            "Requested reconnect caused AT/RX/LCD/post faults")
    result["final_cloud_values"] = cloud.properties(original)
    checks.append("requested MQTT reconnect recovers subscriptions and successful real posts")
    result["functional_status"] = "passed"
    save()
    print(f"Cloud/board functional checks passed: {len(checks)}; interval restored={original}s.", flush=True)


def minimum_periodic_posts(seconds, interval, scans):
    pause_seconds = sum(s["duration_ms"] / 1000 + 2 for s in scans)
    # At the 1 Hz platform ceiling, every payload still requires a fresh AT
    # publish prompt after the 1000 ms gate. The 115200-baud command plus the
    # modem task's 5 ms polling transitions have a 20 ms scheduling budget.
    # Longer report periods already contain that headroom. Count only measured
    # scans and their specified quiet time; never exempt a failed transaction.
    prompt_budget = 0.020 if interval == 1 else 0
    minimum = max(1, math.floor(max(0, seconds - pause_seconds) / (interval + prompt_budget)) - len(scans) - 2)
    return minimum, pause_seconds, prompt_budget


def monitor(board, cloud, result, seconds, folder, save):
    if not seconds:
        return
    warmup_start = time.monotonic()
    warmup = []
    while time.monotonic() - warmup_start < 90:
        s = board.status()
        warmup.append(s)
        write_json(folder / "stability-warmup.json", warmup)
        if (s["location"]["valid"] == 1 and s["capabilities"]["https"] == 4 and
                s["modem"]["mqtt_connected"] == 1 and
                (cloud.host_clock_offset is None or abs(s["epoch"] + cloud.host_clock_offset - s["clock"]["utc_epoch"]) <= 5)):
            break
        board.read(2)
    else:
        raise RuntimeError("No fresh real fallback location and UTC within the 90-second warm-up bound")
    result["stability_warmup_seconds"] = round(time.monotonic() - warmup_start, 2)
    save()
    baseline = board.status()
    interval = baseline["config"]["interval"]
    start = time.monotonic()
    next_status = start
    next_resources = start
    samples, resources, cloud_samples = [], [], []
    reply_start = len(board.replies)
    scan_start = len(board.scan_events)
    while time.monotonic() - start < seconds:
        now = time.monotonic()
        if now >= next_status:
            samples.append(board.status())
            next_status += 10
        if now >= next_resources:
            resources.append(board.resources())
            values = cloud.properties(interval)
            cloud_samples.append({"time": stamp(), "values": values})
            elapsed = round(time.monotonic() - start, 1)
            progress = {"stage": "stability", "elapsed_seconds": elapsed, "target_seconds": seconds,
                        "latest": samples[-1], "resources": resources[-1], "samples": len(samples)}
            write_json(folder / "progress.json", progress)
            write_json(folder / "stability-samples.json", {"status": samples, "resources": resources,
                                                          "cloud": cloud_samples, "replies": board.replies[reply_start:]})
            print(f"Stability {elapsed:.0f}/{seconds}s: OK={samples[-1]['config']['reports_ok']} fail={samples[-1]['config']['reports_failed']} MQTT={samples[-1]['modem']['mqtt_connected']} heap_min={resources[-1]['heap']['minimum']}.", flush=True)
            next_resources += 60
        board.read(min(0.5, max(0.05, start + seconds - time.monotonic())))
    # Finish a scan already in progress before assessing its bounded duration.
    scan_deadline = time.monotonic() + 18
    while board.scan_events[scan_start:] and board.scan_events[-1]["kind"] == "begin" and time.monotonic() < scan_deadline:
        board.read(0.25)
    final = board.status()
    samples.append(final)
    resources.append(board.resources())
    cloud_samples.append({"time": stamp(), "values": cloud.properties(interval)})
    replies = board.replies[reply_start:]
    duration = time.monotonic() - start
    scan_events = board.scan_events[scan_start:]
    scans, pending_scan = [], None
    for event in scan_events:
        if event["kind"] == "begin":
            require(pending_scan is None, "Overlapping scan transactions")
            pending_scan = event
        elif pending_scan is not None:
            scans.append({"begin": pending_scan, "end": event,
                          "duration_ms": (event["tick_ms"] - pending_scan["tick_ms"]) & 0xFFFFFFFF})
            pending_scan = None
    pause_seconds = sum(s["duration_ms"] / 1000 + 2 for s in scans)
    allowed_scan_report_loss = math.ceil(pause_seconds / interval) + len(scans)
    minimum_posts, _, prompt_budget = minimum_periodic_posts(seconds, interval, scans)
    gaps = [b["monotonic"] - a["monotonic"] for a, b in zip(replies, replies[1:])]
    stable = {
        "duration_seconds": round(duration, 2), "gps_acceptance": "unverified indoors; excluded from pass/fail",
        "report_interval_seconds": interval,
        "status_samples": len(samples), "successful_reply_count": sum(r["code"] == 200 for r in replies),
        "rejected_reply_count": sum(r["code"] != 200 for r in replies),
        "report_ok_delta": final["config"]["reports_ok"] - baseline["config"]["reports_ok"],
        "report_failed_delta": final["config"]["reports_failed"] - baseline["config"]["reports_failed"],
        "maximum_observed_reply_gap_seconds": round(max(gaps, default=0), 3),
        "heap_minimum_bytes": min(r["heap"]["minimum"] for r in resources),
        "stack_minimum_unused_words": {name: min(r["stack_unused_words"].get(name, 0) for r in resources)
                                       for name in resources[0]["stack_unused_words"]},
        "baseline": baseline, "final": final,
        "scans": scans, "planned_scan_pause_seconds": round(pause_seconds, 3),
        "allowed_scan_report_loss": allowed_scan_report_loss,
        "requested_duration_seconds": seconds,
        "minimum_expected_periodic_posts": minimum_posts,
        "publish_prompt_budget_seconds": prompt_budget,
    }
    conditions = {
        "continuous_sensor_network_mqtt": all(s["sensor"]["valid"] == 1 and s["sensor"]["age_ms"] <= 3000 and s["modem"]["registered"] == 1 and s["modem"]["mqtt_connected"] == 1 for s in samples),
        "no_failed_posts": stable["report_failed_delta"] == 0 and stable["rejected_reply_count"] == 0,
        "periodic_posts": all(s["config"]["interval"] == interval for s in samples) and stable["report_ok_delta"] >= minimum_posts and max(gaps, default=0) <= max(30, interval * 2),
        "no_new_at_rx_lcd_faults": all(final["errors"][k] == baseline["errors"][k] for k in ("at_errors", "reconnects", "rx_losses", "lcd_errors")),
        "no_usb_transfer_faults": all(resources[-1]["usb_tx"][k] == resources[0]["usb_tx"][k] for k in ("dropped", "timeout", "cancelled", "io_errors", "isr_drops")),
        "heap_and_stacks_have_margin": stable["heap_minimum_bytes"] >= 16384 and min(stable["stack_minimum_unused_words"].values()) >= 64,
        "scans_bounded_and_successful": pending_scan is None and all(s["duration_ms"] <= 15250 and s["end"]["result"] == 2 for s in scans),
        "location_and_utc": all(s["location"]["valid"] == 1 and s["location"]["source"] in (1, 2, 3, 4) and s["capabilities"]["https"] == 4 and abs(s["epoch"] + cloud.host_clock_offset - s["clock"]["utc_epoch"]) <= 5 for s in samples),
    }
    stable["conditions"] = conditions
    stable["status"] = "passed" if all(conditions.values()) else "failed"
    write_json(folder / "stability-samples.json", {"status": samples, "resources": resources, "cloud": cloud_samples, "replies": replies, "scans": scan_events})
    result["stability"] = stable
    save()
    require(stable["status"] == "passed", "Stability acceptance condition failed; see the recorded conditions")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--seconds", type=int, default=1800)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--monitor-only", action="store_true", help="Resume monitoring after previously passed functional checks")
    args = parser.parse_args()
    require(0 <= args.seconds <= 86400, "seconds must be 0..86400")
    folder = args.output or ROOT / "Output/Validation" / ("cloud-board-" + datetime.now().strftime("%Y%m%d-%H%M%S"))
    folder.mkdir(parents=True, exist_ok=True)
    result = {"started_at": stamp(), "method": "actual STM32 USB CLI + EG800K MQTT + OneNET HTTPS API",
              "checks": [], "gps_acceptance": "unverified indoors; excluded from pass/fail", "status": "running"}
    if args.monitor_only:
        result = json.loads((folder / "cloud-board-tests.json").read_text(encoding="utf-8"))
        require(result.get("functional_status") == "passed", "Monitor-only requires completed functional checks")
        result["status"] = "running"
        result.pop("failure", None)
        result.pop("finished_at", None)
        result["monitor_restarted_at"] = stamp()
    def save():
        write_json(folder / "cloud-board-tests.json", result)
    board = None
    try:
        board, cloud = Board(folder), Cloud(folder)
        if not args.monitor_only:
            functional(board, cloud, result, save)
        else:
            result["original_interval_restored"] = board.ready()["config"]["interval"] == result["original_interval"]
            save()
        monitor(board, cloud, result, args.seconds, folder, save)
        if board.status()["config"]["interval"] != result["original_interval"]:
            response = cloud.set_interval(result["original_interval"])
            require(response.get("code") == 0 and response.get("data", {}).get("code") == 200, "Final original-period restoration failed")
            require(board.ready(result["original_interval"])["config"]["saved"] == 1, "Final period was not saved")
            board.report()
            result["final_cloud_values"] = cloud.properties(result["original_interval"])
            result["original_interval_restored"] = True
        result["status"] = "passed"
    except Exception as exc:
        result["status"] = "failed"
        result["failure"] = str(exc) if isinstance(exc, RuntimeError) else type(exc).__name__
        if board and "original_interval" in result and not result.get("original_interval_restored"):
            try:
                board.command("period " + str(result["original_interval"]), 3)
                result["original_interval_restored"] = board.status()["config"]["interval"] == result["original_interval"]
                result["restoration_method"] = "USB fallback"
            except Exception:
                result["original_interval_restored"] = False
    finally:
        if board:
            board.close()
        result["finished_at"] = stamp()
        save()
    print("Real board/cloud acceptance: " + result["status"] + "; " + str(folder), flush=True)
    if result["status"] != "passed":
        print(result["failure"], flush=True)
        raise SystemExit(1)


if __name__ == "__main__":
    main()

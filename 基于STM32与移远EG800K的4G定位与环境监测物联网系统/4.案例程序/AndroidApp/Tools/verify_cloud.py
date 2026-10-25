"""Read-only OneNET checks for selected device folders; reports exclude credentials."""
import argparse
import base64
from concurrent.futures import ThreadPoolExecutor
import configparser
from datetime import datetime, timezone
import hashlib
import hmac
import json
from pathlib import Path
import re
import time
import urllib.error
import urllib.parse
import urllib.request

ROOT = Path(__file__).resolve().parents[1]
HOST = "https://iot-api.heclouds.com"


def read_text(path):
    raw = path.read_bytes()
    try:
        return raw.decode("utf-8-sig")
    except UnicodeDecodeError:
        return raw.decode("gb18030")


def load_device(folder):
    """Verify INI/log agreement and the token locally without exposing its values."""
    parser = configparser.ConfigParser(interpolation=None)
    parser.read_string(read_text(folder / "config.ini"))
    if not parser.has_section("info"):
        raise ValueError("Missing device configuration section")
    info = {key: value.strip() for key, value in parser["info"].items()}
    fields = {}
    for line in read_text(folder / "Token.log").splitlines():
        match = re.match(r"^\s*([^=:：]+?)\s*[=:：]\s*(.*?)\s*$", line)
        if match:
            fields[match[1].strip().lower()] = match[2]
    token = fields.get("token", "")
    if not token:
        raise ValueError("Missing device token")
    parsed = urllib.parse.parse_qs(token, strict_parsing=True)
    if set(parsed) != {"version", "res", "et", "method", "sign"} or any(len(v) != 1 for v in parsed.values()):
        raise ValueError("Malformed device token")
    decoded = {key: value[0] for key, value in parsed.items()}
    for key in ("version", "res", "et", "method"):
        if decoded[key] != info.get(key) or (key in fields and fields[key] != info[key]):
            raise ValueError("Device token does not match its configuration")
    if fields.get("key", info.get("key")) != info.get("key"):
        raise ValueError("Device key does not match its configuration")
    resource = re.fullmatch(r"products/([^/]+)/devices/([^/]+)", decoded["res"])
    if not resource:
        raise ValueError("Expected a device-scoped resource")
    if int(decoded["et"]) <= time.time():
        raise ValueError("Device token has expired")
    algorithms = {"md5": hashlib.md5, "sha1": hashlib.sha1, "sha256": hashlib.sha256}
    if decoded["method"] not in algorithms:
        raise ValueError("Unsupported token signature method")
    key_bytes = base64.b64decode(info["key"], validate=True)
    message = "\n".join(decoded[key] for key in ("et", "method", "res", "version")).encode("utf-8")
    expected = base64.b64encode(hmac.new(key_bytes, message, algorithms[decoded["method"]]).digest()).decode("ascii")
    if not hmac.compare_digest(expected, decoded["sign"]):
        raise ValueError("Device token signature is invalid")
    return {"product_id": resource[1], "device_name": resource[2], "token": token}


def check_query(config, query):
    endpoint, extra = query
    record = {"endpoint": endpoint, "identifier": extra.get("identifier")}
    try:
        params = {"product_id": config["product_id"], "device_name": config["device_name"], **extra}
        request = urllib.request.Request(HOST + endpoint + "?" + urllib.parse.urlencode(params),
                                         headers={"authorization": config["token"]})
        with urllib.request.urlopen(request, timeout=20) as response:
            result = json.load(response)
        data = result.get("data")
        code = result.get("code")
        record.update({"code": code, "passed": code == 0})
        if endpoint.endswith("query-device-property"):
            properties = data if isinstance(data, list) else []
            record["property_count"] = len(properties)
            record["properties_with_data"] = sum(isinstance(p, dict) and p.get("value") is not None for p in properties)
        elif endpoint.endswith("/detail"):
            record["platform_status"] = data.get("status") if isinstance(data, dict) else None
            if isinstance(data, dict) and isinstance(data.get("product_name"), str):
                record["product_name"] = data["product_name"]
        else:
            record["record_count"] = len(data.get("list", [])) if isinstance(data, dict) else None
    except urllib.error.HTTPError as error:
        record.update({"passed": False, "request_failed": True, "http_status": error.code})
    except Exception as error:
        # Exception messages and response bodies may contain authorization data.
        record.update({"passed": False, "request_failed": True, "error_type": type(error).__name__})
    return record


def check_device(folder):
    report = {"device_folder": folder.name, "read_only": True}
    try:
        config = load_device(folder)
    except Exception as error:
        report.update({"passed": False, "configuration_valid": False, "error_type": type(error).__name__})
        return report
    report.update({"product_id": config["product_id"], "device_name": config["device_name"],
                   "configuration_valid": True, "local_token_signature_valid": True})
    end = int(datetime.now(timezone.utc).timestamp() * 1000)
    queries = [("/thingmodel/query-device-property", {}), ("/device/detail", {})]
    queries += [("/thingmodel/query-device-property-history", {
        "identifier": key, "start_time": end - 86400000, "end_time": end, "limit": 1000, "sort": 1,
    }) for key in ("temperature", "humidity", "altitude", "speed")]
    with ThreadPoolExecutor(max_workers=3) as executor:
        checks = list(executor.map(lambda query: check_query(config, query), queries))
    report["checks"] = checks
    report["product_name"] = next((check["product_name"] for check in checks if "product_name" in check), None)
    report["passed"] = all(check["passed"] for check in checks)
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--device-dir", action="append", type=Path,
                        help="Device folder with config.ini and Token.log; may be repeated. Defaults to every 云平台参数/设备* folder.")
    parser.add_argument("--output", type=Path, default=ROOT / "output/verification/cloud_readonly.json")
    args = parser.parse_args()
    folders = args.device_dir or sorted(path for path in (ROOT.parent / "云平台参数").glob("设备*") if path.is_dir())
    if not folders:
        parser.error("No device folders found")
    report = {"checked_at": datetime.now(timezone.utc).isoformat(), "read_only": True,
              "history_window_hours": 24, "devices": [check_device(folder.resolve()) for folder in folders]}
    report["passed"] = all(device["passed"] for device in report["devices"])
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report, ensure_ascii=False, indent=2))
    return 0 if report["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())

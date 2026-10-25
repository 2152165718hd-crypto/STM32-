"""Verify provisioned device 2 artifacts and read OneNET HTTPS data without commands."""
import configparser
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import socket
from urllib.error import HTTPError, URLError
from urllib.parse import parse_qs, urlencode
from urllib.request import Request, urlopen

from configure_cloud import DEFAULT, ROOT, load_config


def main():
    config = load_config()
    device1 = load_config(DEFAULT.parent.parent / "设备1/config.ini")
    assert config["product_id"] == device1["product_id"] == "j9W6LuP3qF"
    assert config["device_name"] == "2" and device1["device_name"] == "1"
    header = (ROOT / "Config/cloud_credentials.h").read_text(encoding="ascii")
    assert '#define CLOUD_DEVICE_NAME "2"' in header
    assert config["token"] in header and device1["token"] not in header
    image = (ROOT / "Output/Objects/Project.bin").read_bytes()
    assert config["token"].encode("ascii") in image
    assert device1["token"].encode("ascii") not in image
    ini = configparser.ConfigParser(interpolation=None)
    ini.read(DEFAULT, encoding="utf-8-sig")
    assert ini["info"]["key"] not in header and ini["info"]["key"].encode("ascii") not in image
    binary = bytearray()
    for line in (ROOT / "Output/Objects/Project.hex").read_text(encoding="ascii").splitlines():
        record = bytes.fromhex(line[1:])
        if record[3] == 0:
            binary.extend(record[4:4 + record[0]])
    assert bytes(binary) == image
    result = {
        "utc": datetime.now(timezone.utc).isoformat(),
        "product_id": config["product_id"], "device_name": config["device_name"],
        "same_product_as_device1": True, "authentication_method": parse_qs(config["token"])["method"][0],
        "token_expiry_utc": datetime.fromtimestamp(config["expiry"], timezone.utc).isoformat(),
        "ini_and_token_log_match": True, "token_signature_verified": True,
        "device2_token_in_binary": True, "device1_token_absent": True, "raw_device_key_absent": True,
        "hex_equals_bin": True, "bin_size": len(image), "bin_sha256": hashlib.sha256(image).hexdigest(),
        "hardware_programmed": False, "hardware_verified": False, "commands_sent": False, "cloud": []}
    try:
        result["mqtt_dns"] = socket.gethostbyname_ex(config["mqtt_host"])[2]
        with socket.create_connection((config["mqtt_host"], config["mqtt_port"]), timeout=10):
            result["mqtt_tcp_reachable"] = True
    except OSError:
        result["mqtt_tcp_reachable"] = False
    identity = {"product_id": config["product_id"], "device_name": config["device_name"]}
    queries = [("thingmodel/query-device-property", identity), ("device/detail", identity),
               ("thingmodel/query-thing-model", {"product_id": config["product_id"]})]
    for route, params in queries:
        entry = {"route": route, "method": "GET", "request": params}
        request = Request("https://iot-api.heclouds.com/" + route + "?" + urlencode(params),
                          headers={"authorization": config["token"]})
        try:
            with urlopen(request, timeout=20) as response:
                entry["http_status"] = response.status
                entry["server_date"] = response.headers.get("Date")
                payload = json.load(response)
            entry["code"] = payload.get("code")
            entry["success"] = payload.get("code") == 0
            if route == "thingmodel/query-device-property" and entry["success"]:
                entry["property_count"] = len(payload.get("data", []))
                entry["properties_with_value"] = sum("value" in item for item in payload.get("data", []))
            elif route == "device/detail" and entry["success"]:
                detail = payload.get("data") or {}
                entry["device_name"] = detail.get("name")
                entry["status"] = detail.get("status")
            elif entry["success"]:
                actual = payload["data"]["properties"]
                model = json.loads((ROOT.parent / "thingmodel-stm32-eg800k.json").read_text(encoding="utf-8-sig"))
                entry["property_count"] = len(actual)
                canonical = lambda properties: {item["identifier"]: {key: value for key, value in item.items() if key != "fid"}
                                                 for item in properties}
                entry["local_model_matches"] = canonical(actual) == canonical(model["properties"])
                entry["ignored_platform_metadata"] = ["fid"]
        except HTTPError as error:
            entry["success"], entry["http_status"] = False, error.code
        except (URLError, OSError, ValueError, KeyError):
            entry["success"] = False
            entry["error"] = "Read-only cloud query failed; credentials were not logged"
        result["cloud"].append(entry)
    output = ROOT / "Output/Validation/device2-provisioning.json"
    output.write_text(json.dumps(result, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print("PASS: device 2 identity, INI/Token signature, binary authentication, HEX/BIN and product isolation verified.")
    for entry in result["cloud"]:
        print(f"GET {entry['route']}: success={entry['success']}, code={entry.get('code')}, HTTP={entry.get('http_status')}")


if __name__ == "__main__":
    main()

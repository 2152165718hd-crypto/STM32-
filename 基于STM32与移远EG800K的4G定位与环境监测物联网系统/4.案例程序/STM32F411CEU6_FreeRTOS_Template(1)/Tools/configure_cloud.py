"""Convert a private OneNET device config into a private C header. Never print secrets."""
import argparse
import base64
from datetime import datetime, timezone, timedelta
import hashlib
import hmac
import json
from pathlib import Path
import re
import time
from urllib.parse import quote, parse_qs

ROOT = Path(__file__).resolve().parents[1]
DEFAULT = ROOT.parent / "云平台参数/cloud_config.json"


def valid_config(config, now=None):
    if now is None:
        now = int(time.time())
    if not isinstance(config, dict):
        raise ValueError("Configuration must be a JSON object")
    allowed = {"product_id", "device_name", "device_key", "token", "mqtt_host", "mqtt_port", "apn", "token_expires_at", "tls"}
    if set(config) - allowed:
        raise ValueError("Unknown configuration fields")
    product, device = config.get("product_id", ""), config.get("device_name", "")
    for name, value in (("product_id", product), ("device_name", device)):
        if not isinstance(value, str) or not re.fullmatch(r"[A-Za-z0-9_-]{1,64}", value):
            raise ValueError(f"Invalid {name}: expected 1..64 letters, digits, underscore or hyphen")
    if len(product) + len(device) > 128:
        raise ValueError("Identifiers exceed the MQTT topic limit")
    host = config.get("mqtt_host", "mqtts.heclouds.com")
    port = config.get("mqtt_port", 1883)
    if not isinstance(host, str) or not re.fullmatch(r"[A-Za-z0-9.-]{1,127}", host):
        raise ValueError("Invalid MQTT host")
    if config.get("tls", False) is not False or type(port) is not int or port != 1883:
        raise ValueError("This firmware supports TCP MQTT on port 1883; TLS requires an additional adapter")
    apn = config.get("apn", "")
    if not isinstance(apn, str) or not re.fullmatch(r"[A-Za-z0-9._-]{0,63}", apn):
        raise ValueError("Invalid APN")
    resource = f"products/{product}/devices/{device}"
    token = config.get("token", "")
    if token:
        if not isinstance(token, str) or not re.fullmatch(r"[A-Za-z0-9%=&._~+-]{1,350}", token):
            raise ValueError("Invalid or oversized token")
        fields = parse_qs(token, strict_parsing=True)
        if set(fields) != {"version", "res", "et", "method", "sign"} or any(len(v) != 1 for v in fields.values()):
            raise ValueError("Token has missing, duplicate or unknown fields")
        if fields["version"][0] != "2018-10-31" or fields["res"][0] != resource or fields["method"][0] not in ("sha1", "sha256", "md5"):
            raise ValueError("Token does not match this device or the OneNET device authentication format")
        expiry = int(fields["et"][0])
        signature = base64.b64decode(fields["sign"][0], validate=True)
        if len(signature) != {"md5": 16, "sha1": 20, "sha256": 32}[fields["method"][0]]:
            raise ValueError("Token signature length does not match its method")
    else:
        key = config.get("device_key", "")
        if not isinstance(key, str) or len(key) > 512:
            raise ValueError("Invalid device key")
        try:
            secret = base64.b64decode(key, validate=True)
        except (ValueError, TypeError):
            raise ValueError("device_key must be the Base64 device-level key") from None
        if not secret:
            raise ValueError("Provide a device-level key or a valid token")
        expiration = config.get("token_expires_at", "")
        if expiration:
            if not isinstance(expiration, str):
                raise ValueError("token_expires_at must be an ISO 8601 UTC string")
            when = datetime.fromisoformat(expiration.replace("Z", "+00:00"))
            if when.utcoffset() != timedelta(0):
                raise ValueError("token_expires_at must specify UTC, with Z or +00:00")
            expiry = int(when.timestamp())
        else:
            expiry = now + 365 * 24 * 3600
        method, version = "sha256", "2018-10-31"
        message = f"{expiry}\n{method}\n{resource}\n{version}".encode("utf-8")
        signature = base64.b64encode(hmac.new(secret, message, hashlib.sha256).digest()).decode("ascii")
        token = f"version={version}&res={quote(resource, safe='')}&et={expiry}&method={method}&sign={quote(signature, safe='')}"
    if expiry <= now + 3600:
        raise ValueError("Token has expired or expires within one hour")
    connect = f'AT+QMTCONN=0,"{device}","{product}","{token}"\r\n'
    if len(connect.encode("ascii")) >= 512:
        raise ValueError("MQTT authentication exceeds the modem command buffer")
    return {"product_id": product, "device_name": device, "mqtt_host": host, "mqtt_port": port,
            "apn": apn, "token": token, "expiry": expiry}


def write_header(config, output):
    names = {"product_id": "CLOUD_PRODUCT_ID", "device_name": "CLOUD_DEVICE_NAME", "mqtt_host": "CLOUD_MQTT_HOST",
             "mqtt_port": "CLOUD_MQTT_PORT", "apn": "CLOUD_APN", "token": "CLOUD_TOKEN"}
    lines = ["/* Private generated configuration. Do not distribute this file or provisioned firmware. */",
             "#ifndef CLOUD_CREDENTIALS_H", "#define CLOUD_CREDENTIALS_H", "#define CLOUD_CONFIGURED 1"]
    for field, macro in names.items():
        value = str(config[field]) if field == "mqtt_port" else json.dumps(config[field], ensure_ascii=True)
        lines.append(f"#define {macro} {value}")
    lines.extend((f"/* Token expiry UTC: {datetime.fromtimestamp(config['expiry'], timezone.utc).isoformat()} */", "#endif", ""))
    output.parent.mkdir(parents=True, exist_ok=True)
    temporary = output.with_suffix(".tmp")
    temporary.write_text("\n".join(lines), encoding="ascii")
    temporary.replace(output)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--config", type=Path, default=DEFAULT)
    parser.add_argument("--output", type=Path, default=ROOT / "Config/cloud_credentials.h")
    args = parser.parse_args()
    if not args.config.exists():
        print("cloud_config.json is not present. The existing local-operation build remains available.")
        return
    try:
        config = valid_config(json.loads(args.config.read_text(encoding="utf-8-sig")))
        write_header(config, args.output)
    except (ValueError, TypeError, KeyError):
        # Do not echo parser exceptions: they can include private input strings.
        raise SystemExit("Cloud configuration rejected. Check identifiers, TCP 1883, device-level key/token and UTC expiry; no private data was printed.") from None
    print("Private OneNET header generated; token and key were not printed. Rebuild before programming.")


if __name__ == "__main__":
    main()

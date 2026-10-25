"""Check the import material, cloud provisioning and hardware identity parser using synthetic inputs."""
from datetime import datetime, timezone
import base64
import json
from pathlib import Path
import tempfile
from configure_cloud import load_config, valid_config, write_header
from hardware import target_identity
from generate_location_model import additions

ROOT = Path(__file__).resolve().parents[1]


def main():
    checks = 0
    model = json.loads((ROOT.parent / "thingmodel-stm32-eg800k.json").read_text(encoding="utf-8-sig"))
    assert set(model) == {"properties", "events", "services"}
    assert model["events"] == [] and model["services"] == []
    expected = {"temperature": "float", "humidity": "float", "latitude": "double", "longitude": "double",
                "altitude": "float", "speed": "float", "utc_time": "string", "sensor_valid": "bool", "gnss_valid": "bool",
                "csq": "int32", "network_registered": "bool", "mqtt_connected": "bool", "report_interval": "int32"}
    assert len(model["properties"]) == len(expected) + 4
    upgraded = {"location": "struct", "gnss_status": "struct", "$OneNET_LBS": "array", "$OneNET_LBS_WIFI": "struct"}
    for item in model["properties"]:
        identifier = item["identifier"]
        assert identifier in expected or identifier in upgraded
        assert item["dataType"]["type"] == (expected.pop(identifier) if identifier in expected else upgraded.pop(identifier))
        assert item["accessMode"] == ("rw" if identifier == "report_interval" else "r")
        if identifier == "report_interval":
            assert item["dataType"]["specs"]["min"] == "1" and item["dataType"]["specs"]["max"] == "3600"
        checks += 1
    assert not expected and not upgraded
    twin = ROOT.parent / "OneNET物模型导入/thingmodel-stm32-eg800k.json"
    assert json.loads(twin.read_text(encoding="utf-8-sig")) == model
    definitions = {p["identifier"]: p for p in model["properties"]}
    for expected_struct in additions():
        actual = definitions[expected_struct["identifier"]]["dataType"]["specs"]
        wanted = expected_struct["dataType"]["specs"]
        assert [f["identifier"] for f in actual] == [f["identifier"] for f in wanted]
        for real, spec in zip(actual, wanted):
            assert real["dataType"]["type"] == spec["dataType"]["type"]
            for key, value in spec["dataType"]["specs"].items():
                if key != "unit":
                    assert str(real["dataType"]["specs"][key]) == str(value)
            checks += 1
    export = ROOT.parent / "OneNET物模型导入/cloud-model-current.json"
    cloud_saved = export.exists()
    if cloud_saved:
        cloud = json.loads(export.read_text(encoding="utf-8-sig"))
        assert cloud["properties"] == model["properties"]
        checks += len(cloud["properties"])
    example = json.loads((ROOT / "Output/Validation/post.example.json").read_text(encoding="utf-8"))
    def check_value(value, datatype):
        kind, specs = datatype["type"], datatype["specs"]
        if kind == "struct":
            assert isinstance(value, dict)
            assert set(value) == {f["identifier"] for f in specs}
            for field in specs:
                check_value(value[field["identifier"]], field["dataType"])
        elif kind == "bool":
            assert type(value) is bool
        elif kind == "enum":
            assert type(value) is int and str(value) in specs
        elif kind == "string":
            assert isinstance(value, str) and len(value) <= int(specs["length"])
        else:
            assert type(value) in (float, int)
            assert float(specs["min"]) <= value <= float(specs["max"])
    for identifier, property in example["params"].items():
        check_value(property["value"], definitions[identifier]["dataType"])
        checks += 1
    configuration = {"product_id": "testproduct", "device_name": "testdevice", "device_key": base64.b64encode(b"test-device-secret").decode(),
                     "token_expires_at": "2030-01-01T00:00:00Z"}
    parsed = valid_config(configuration, now=1700000000)
    expected_token = "version=2018-10-31&res=products%2Ftestproduct%2Fdevices%2Ftestdevice&et=1893456000&method=sha256&sign=f0xhF7PgiPeeBv1EPzHexMhRx5SMt8PObetYPQMHJIk%3D"
    assert parsed["token"] == expected_token
    assert valid_config({"product_id": "testproduct", "device_name": "testdevice", "token": expected_token}, now=1700000000)["token"] == expected_token
    checks += 2
    invalid = [{"product_id": 'bad"id'}, {"device_name": "bad/name"}, {"device_key": "not-base64!"}, {"device_key": ""},
               {"mqtt_host": 'host"\r\nAT'}, {"mqtt_port": 8883}, {"tls": True}, {"mqtt_port": True}, {"apn": "bad apn"},
               {"unknown": "field"}, {"token_expires_at": "2020-01-01T00:00:00Z"}, {"token_expires_at": "2030-01-01T00:00:00"},
               {"token": expected_token.replace("testdevice", "otherdevice")}, {"token": expected_token + "&et=1893456000"},
               {"token": expected_token, "device_key": base64.b64encode(b"wrong-device-secret").decode()}]
    for changes in invalid:
        try:
            valid_config(configuration | changes, now=1700000000)
        except (ValueError, TypeError):
            checks += 1
        else:
            raise AssertionError("Unsafe or unsupported cloud configuration was accepted")
    with tempfile.TemporaryDirectory(prefix="cloud-config-test-") as folder:
        header = Path(folder) / "cloud_credentials.h"
        write_header(parsed, header)
        text = header.read_text()
        assert "CLOUD_CONFIGURED 1" in text and expected_token in text and configuration["device_key"] not in text
        assert not header.with_suffix(".tmp").exists()
        checks += 1
        ini = Path(folder) / "config.ini"
        ini.write_text("[info]\nres=products/testproduct/devices/testdevice\net=1893456000\nkey=" +
                       configuration["device_key"] + "\nmethod=sha256\nversion=2018-10-31\n", encoding="utf-8")
        loaded = load_config(ini, now=1700000000)
        assert loaded["token"] == expected_token
        assert loaded["device_name"] == "testdevice"
        assert loaded["mqtt_host"] == "testproduct.mqtts.acc.cmcconenet.cn"
        token_log = Path(folder) / "Token.log"
        token_log.write_text("Token: " + expected_token, encoding="utf-8")
        assert load_config(ini, now=1700000000)["token"] == expected_token
        token_log.write_text("Token: " + expected_token.replace("testdevice", "otherdevice"), encoding="utf-8")
        try:
            load_config(ini, now=1700000000)
        except ValueError:
            pass
        else:
            raise AssertionError("INI and Token.log mismatch was accepted")
        checks += 5
    identity = target_identity("Target voltage: 3.30 V\n0xE0042000 : 20006431\n0x1FFF7A22 : 0200\n")
    assert identity["device_id"] == 0x431 and identity["flash_kib"] == 512
    checks += 1
    for output in ("VTref=3.3V\nE0042000 = 10006413\n1FFF7A22 = 0200", "VTref=3.3V\nE0042000 = 10006431\n1FFF7A22 = 0100", "VTref=1.2V\nE0042000 = 10006431\n1FFF7A22 = 0200"):
        try:
            target_identity(output)
        except RuntimeError:
            checks += 1
        else:
            raise AssertionError("Incorrect or underpowered target accepted")
    result = {"utc": datetime.now(timezone.utc).isoformat(), "checks": checks, "failed": 0,
              "actual_onenet_import": "saved_and_exported" if cloud_saved else "unverified",
              "legacy_properties": 13, "properties": 17}
    directory = ROOT / "Output/Validation"
    directory.mkdir(parents=True, exist_ok=True)
    (directory / "materials_tests.json").write_text(json.dumps(result, indent=2), encoding="utf-8")
    print(f"PASS: {checks} material/provisioning checks; 17 model properties; current cloud export matched={cloud_saved}.")


if __name__ == "__main__":
    main()

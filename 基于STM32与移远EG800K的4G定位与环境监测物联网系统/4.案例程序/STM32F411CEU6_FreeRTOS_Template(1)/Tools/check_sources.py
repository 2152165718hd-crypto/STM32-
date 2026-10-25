"""Verify Keil registration, portable driver boundaries and preserved upstream snapshots."""
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import re
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]


def main():
    project = ROOT / "Projects/MDK_ARM/Project.uvprojx"
    xml = ET.parse(project)
    registered = []
    for entry in xml.findall("Targets/Target/Groups/Group/Files/File"):
        path = (project.parent / entry.findtext("FilePath").replace("\\", "/")).resolve()
        assert path.exists(), f"Missing Keil file: {path.name}"
        if entry.findtext("FileType") == "1":
            registered.append(path)
    assert len(registered) == len(set(registered)), "Duplicate compiled C source"
    assert not any("ThirdParty" in p.parts or "Tools" in p.parts for p in registered)
    assert xml.findtext("Targets/Target/TargetOption/TargetArmAds/ArmAdsMisc/OnChipMemories/IROM/Size") == "0x40000"
    checks = len(registered) + 2
    forbidden = re.compile(r'#\s*include\s*["<](?:FreeRTOS\.h|task\.h|queue\.h|semphr\.h|event_groups\.h|iot/|console/|onenet/|modem/|stm32)')
    for path in (ROOT / "Drivers/Hardware").rglob("*"):
        if path.suffix in (".c", ".h"):
            text = path.read_text(encoding="utf-8-sig")
            assert not forbidden.search(text), f"Hardware depends on upper layer or MCU HAL: {path.name}"
            checks += 1
    for directory in ("I2C", "KEY", "LCD", "Modem", "Storage"):
        for path in (ROOT / "Drivers/BSP" / directory).glob("*.c"):
            text = path.read_text(encoding="utf-8-sig")
            assert not re.search(r'#\s*include\s*["<](?:Application/|Services/|FreeRTOS\.h|task\.h|iot/|console/)', text)
            checks += 1
    locations = {"Sensirion/embedded-i2c-sht3x": ROOT / "ThirdParty/Sensirion_embedded-i2c-sht3x",
                 "hamsadev/ril": ROOT / "ThirdParty/hamsadev_ril",
                 "Shynspin/EG800K_MQTT": ROOT / "ThirdParty/Shynspin_EG800K_MQTT",
                 "zserge/jsmn": ROOT / "Middlewares/jsmn",
                 "user/TFT_ST7735": ROOT / "ThirdParty/TFT_ST7735_user_reference"}
    records = json.loads((ROOT / "ThirdParty/manifest.json").read_text(encoding="utf-8-sig"))
    for item in records:
        path = locations[item["repository"]] / item["path"]
        assert hashlib.sha256(path.read_bytes()).hexdigest() == item["sha256"], f"Upstream snapshot changed: {path.name}"
        checks += 1
    result = {"utc": datetime.now(timezone.utc).isoformat(), "checks": checks, "failed": 0,
              "compiled_c_sources": len(registered), "upstream_snapshots": len(records)}
    output = ROOT / "Output/Validation"
    output.mkdir(parents=True, exist_ok=True)
    (output / "sources_tests.json").write_text(json.dumps(result, indent=2), encoding="utf-8")
    print(f"PASS: {checks} source checks; {len(registered)} compiled C files; {len(records)} preserved upstream files.")


if __name__ == "__main__":
    main()

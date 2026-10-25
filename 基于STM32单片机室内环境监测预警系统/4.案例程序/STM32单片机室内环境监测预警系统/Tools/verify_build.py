"""Export the final Release BIN and verify architecture, resources and linkage."""
import argparse
import hashlib
import json
import re
import subprocess
from pathlib import Path
import xml.etree.ElementTree as ET
from verify_architecture import verify as verify_architecture

ROOT = Path(__file__).resolve().parents[1]


def feature_config(text):
    features = {}
    for name in ("APP_CLOUD_ENABLE", "MF_CUSTOM_ONLY"):
        definitions = re.findall(r"^\s*#define\s+" + name + r"\s+([01])\b", text, re.M)
        if len(definitions) != 1:
            raise RuntimeError(f"Expected one literal 0/1 definition of {name} in project_config.h")
        features[name] = int(definitions[0])
    return features


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--fromelf", default=r"D:\Program Files (x86)\KEIL\MDK\ARM\ARMCC\bin\fromelf.exe")
    args = parser.parse_args()
    verify_architecture()
    project = ET.parse(ROOT / "Projects/MDK_ARM/Project.uvprojx")
    targets = project.findall("Targets/Target")
    if [t.findtext("TargetName") for t in targets] != ["Release"]:
        raise RuntimeError("Expected exactly one Release target")
    for target in targets:
        defines = target.findtext("TargetOption/TargetArmAds/Cads/VariousControls/Define")
        if defines != "USE_HAL_DRIVER,STM32F103xB":
            raise RuntimeError("Feature switches must be defined only in project_config.h")
    config_bytes = (ROOT / "Core/project_config.h").read_bytes()
    features = feature_config(config_bytes.decode("utf-8-sig"))
    reports = []
    for target in ("Release",):
        output = ROOT / "Output" / target
        snapshot = output / "project_config.h"
        if not snapshot.exists() or snapshot.read_bytes() != config_bytes:
            raise RuntimeError(f"{target}: configuration changed or unrecorded; run Tools/build.ps1")
        log = (output / "build.log").read_text(errors="replace")
        if "0 Error(s), 0 Warning(s)" not in log:
            raise RuntimeError(f"{target}: missing clean build result")
        map_text = (output / "Listings/Project.map").read_text(errors="replace")
        rom = int(re.search(r"Total ROM Size.*?\s(\d+)\s*\(", map_text)[1])
        ram = int(re.search(r"Total RW\s+Size.*?\s(\d+)\s*\(", map_text)[1])
        if not re.search(r"STACK\s+0x[0-9a-fA-F]+\s+Section\s+2048\b", map_text):
            raise RuntimeError(f"{target}: expected 2048-byte linked stack")
        rom_limit, ram_limit = 61440, 18432
        if rom > rom_limit or ram > ram_limit:
            raise RuntimeError(f"{target}: resource limit exceeded ({rom}/{ram})")
        axf = output / "Objects/Project.axf"
        binary = output / "Objects/Project.bin"
        symbols = output / "symbols.txt"
        for command in ([args.fromelf, "--bin", "--output", str(binary), str(axf)],
                        [args.fromelf, "--text", "-s", "--output", str(symbols), str(axf)]):
            result = subprocess.run(command, capture_output=True, timeout=30,
                                    creationflags=subprocess.CREATE_NO_WINDOW)
            if result.returncode:
                raise RuntimeError(result.stderr[:1000].decode(errors="replace"))
        payload = binary.read_bytes()
        report = {"target": target, "features": features, "rom_bytes": rom, "ram_bytes": ram,
                  "rom_limit": rom_limit, "ram_limit": ram_limit, "stack_bytes": 2048,
                  "rom_free_bytes": 65536 - rom, "ram_free_bytes": 20480 - ram,
                  "config_sha256": hashlib.sha256(config_bytes).hexdigest(),
                  "heap_linked": "Removing startup_stm32f103xb.o(HEAP)" not in map_text,
                  "bin_bytes": len(payload), "sha256": hashlib.sha256(payload).hexdigest()}
        symbol_text = symbols.read_text(errors="replace")
        linked_names = re.findall(r"^\s*\d+\s+(\S+)\s+0x[0-9a-fA-F]+\s+\S+\s+\d+\s+(?:Data|Code)\s+",
                                  symbol_text, re.M)
        obsolete = [name for name in linked_names if name.startswith("DriverDebug_")
                    or name in ("Board_TestPulse", "Board_TestActive")]
        if obsolete or b"ERR DriverDebug only" in payload or b"region=944..1023" in payload:
            raise RuntimeError(f"{target}: obsolete peripheral test mode still linked: {obsolete}")
        report["driver_test_mode_removed"] = True
        report["architecture_checked"] = True
        # The chip's USB/CAN vector slots must retain the startup default handler.
        vector_aliases = {name: (address, binding) for name, address, binding in re.findall(
            r"^\s*\d+\s+((?:USB_HP_CAN1_TX|USB_LP_CAN1_RX0|WWDG)_IRQHandler)\s+"
            r"(0x[0-9a-fA-F]+)\s+(\S+)\s+\d+\s+Code\b", symbol_text, re.M)}
        startup_vectors = {"USB_HP_CAN1_TX_IRQHandler", "USB_LP_CAN1_RX0_IRQHandler"}
        default_vector = vector_aliases.get("WWDG_IRQHandler")
        if default_vector is None or default_vector[1] != "Wk" or any(
                vector_aliases.get(name) != default_vector for name in startup_vectors):
            raise RuntimeError(f"{target}: USB/CAN vectors must use the weak startup default handler")
        forbidden = ("USB_Debug_", "USB_", "Console_", "USBD_", "HAL_PCD_", "HAL_HCD_", "PCD_", "Debug_Commands")
        leaked_symbols = [name for name in linked_names if name.startswith(forbidden) and name not in startup_vectors]
        leaked_strings = [s.decode() for s in (b"ERR unknown command", b"stack_free_min=", b"KEY=%u")
                          if s in payload]
        if leaked_symbols or leaked_strings:
            raise RuntimeError(f"{target}: USB diagnostics still linked: {leaked_symbols}, {leaked_strings}")
        report["usb_console_removed"] = True
        if features["APP_CLOUD_ENABLE"]:
            missing = sorted({"OneNet_Init", "OneNet_Process", "ESP_Init", "ESP_Process"} - set(linked_names))
            if missing:
                raise RuntimeError(f"{target}: cloud enabled but symbols missing: {missing}")
            report["cloud_linked"] = True
        else:
            leaked = [name for name in linked_names if name.startswith(("OneNet_", "OneNetPort_", "ESP_", "s_onenet_"))]
            if leaked or b"AT+CWJAP" in payload or b"AT+CIPSTART" in payload:
                raise RuntimeError(f"{target}: disabled cloud transport still linked: {leaked}")
            report["cloud_removed"] = True
        reports.append(report)
        print(f"{target}: cloud={features['APP_CLOUD_ENABLE']} ROM={rom} B RAM={ram} B stack=2048 B; clean build and linkage PASS")
    path = ROOT / "Output/build-verification.json"
    path.write_text(json.dumps(reports, indent=2) + "\n", encoding="utf-8")
    print("PASS final Release configuration and linkage; BIN exported")


if __name__ == "__main__":
    main()

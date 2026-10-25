"""Verify the current APK package, version and signing certificate without installing it."""
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
from datetime import datetime, timezone

ROOT = Path(__file__).resolve().parents[1]
TOOLS = Path(r"D:\Android_APP_DevTools")
if not TOOLS.is_dir():
    TOOLS = Path(r"D:\Android_APP_Development Tools")
SDK_TOOLS = TOOLS / "Android/Sdk/build-tools/36.1.0"
EXPECTED_PACKAGE = "com.stm32.field_link"
EXPECTED_CERTIFICATE_SHA256 = "9a7581233fe40102894ad0ac75c18e51c9e11418307bfb9aff80ad2f68564a98"


def inspect(apk, destination):
    shutil.copy2(apk, destination)  # aapt on Windows requires an ASCII filename.
    env = os.environ.copy()
    env["JAVA_HOME"] = str(TOOLS / "Java/jdk-17")
    signer = subprocess.run([str(SDK_TOOLS / "apksigner.bat"), "verify", "--print-certs", str(destination)],
                            env=env, capture_output=True, check=True, timeout=60).stdout.decode("utf-8", errors="replace")
    manifest = subprocess.run([str(SDK_TOOLS / "aapt.exe"), "dump", "badging", str(destination)],
                              capture_output=True, check=True, timeout=30).stdout.decode("utf-8", errors="replace")
    package = re.search(r"package: name='([^']+)' versionCode='([^']+)' versionName='([^']+)'", manifest)
    assert package, "Missing APK package identity"
    certificate = re.search(r"certificate SHA-256 digest: ([0-9a-f]+)", signer)
    assert certificate, "Missing verified signing certificate"
    return {"file": apk.name, "package": package[1], "version_code": int(package[2]),
            "version_name": package[3], "certificate_sha256": certificate[1],
            "sha256": hashlib.sha256(apk.read_bytes()).hexdigest(), "bytes": apk.stat().st_size}


def main():
    version = re.search(r"^version:\s*([^+\s]+)\+(\d+)\s*$",
                        (ROOT / "pubspec.yaml").read_text(encoding="utf-8"), re.M)
    assert version, "Missing application version/build number"
    version_name, version_code = version[1], int(version[2])
    apk = ROOT / "交付" / f"FieldLink-{version_name}-release.apk"
    with tempfile.TemporaryDirectory(prefix="fieldlink-apk-") as folder:
        new = inspect(apk, Path(folder) / "current.apk")
    assert new["package"] == EXPECTED_PACKAGE
    assert new["certificate_sha256"] == EXPECTED_CERTIFICATE_SHA256
    assert new["version_name"] == version_name and new["version_code"] == version_code
    report = {"utc": datetime.now(timezone.utc).isoformat(), "after": new,
              "expected_certificate_sha256": EXPECTED_CERTIFICATE_SHA256,
              "compatible_for_in_place_upgrade": True, "installation_tested": False,
              "verification_method": "APK signature, maintained signing certificate, package and source version"}
    out = ROOT / "output/verification" / version_name
    out.mkdir(parents=True, exist_ok=True)
    (out / "apk-release.json").write_text(json.dumps(report, indent=2)+"\n", encoding="utf-8")
    apk.with_name(apk.name + ".sha256").write_text(f"{new['sha256']}  {new['file']}\n", encoding="ascii")
    print(f"PASS: {new['package']} {new['version_name']}+{new['version_code']}; release signature verified")


if __name__ == "__main__":
    main()

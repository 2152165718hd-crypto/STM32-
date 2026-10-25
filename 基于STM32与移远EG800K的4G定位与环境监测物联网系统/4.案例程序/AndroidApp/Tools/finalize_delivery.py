"""Check a generic release for project credentials and summarize actual evidence."""
import argparse
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import re
from urllib.parse import quote, unquote
import zipfile

ROOT = Path(__file__).resolve().parents[1]


def is_private_field(key):
    normalized = re.sub(r"[\s-]+", "_", str(key).strip().lower())
    return (normalized in {"key", "token", "secret", "password", "access_key",
                           "device_key", "api_key", "authorization", "密钥", "令牌"}
            or normalized.endswith(("_token", "_key", "_secret", "_password")))


def private_values(value):
    found = set()
    if isinstance(value, dict):
        for key, child in value.items():
            if is_private_field(key) and isinstance(child, str) and len(child.strip()) > 12:
                found.add(child.strip())
            found.update(private_values(child))
    elif isinstance(value, list):
        for child in value:
            found.update(private_values(child))
    return found


def collect_credentials():
    """Read every device folder, including INI keys and Token.log credentials."""
    cloud_root = ROOT.parent / "云平台参数"
    if not cloud_root.is_dir():
        raise RuntimeError("Project cloud-parameter directory is missing")
    files = {path for path in cloud_root.rglob("*") if path.is_file()}
    # Also cover provisioning files left by an earlier single-device release.
    files.update(ROOT.rglob("*.private.json"))
    credentials = set()
    credential_files = []
    for path in sorted(files):
        if path.suffix.lower() not in {".json", ".ini", ".log", ".txt"}:
            continue
        raw = path.read_bytes()
        try:
            content = raw.decode("utf-8-sig")
        except UnicodeDecodeError:
            content = raw.decode("gb18030")
        values = set()
        if path.suffix.lower() == ".json":
            values.update(private_values(json.loads(content)))
        for line in content.splitlines():
            field = re.match(r"^\s*([^=:：]+?)\s*[=:：]\s*(.*?)\s*$", line)
            if field and is_private_field(field[1]) and len(field[2]) > 12:
                values.add(field[2])
        # Token logs can contain a raw authorization string without a label.
        for token in re.findall(r"version=[^\s\"'<>]+", content):
            if "&res=" in token and "&sign=" in token:
                values.add(token)
        if values:
            credentials.update(values)
            credential_files.append(str(path.relative_to(ROOT.parent)))
    if not credentials:
        raise RuntimeError("No project credentials found for the APK literal check")
    return credentials, credential_files


def credential_patterns(credentials):
    patterns = set()
    for value in credentials:
        decoded = unquote(value)
        for variant in {value, decoded, quote(decoded, safe=""), quote(decoded, safe="=&/")}:
            patterns.add(variant.encode("utf-8"))
            patterns.add(variant.encode("utf-16le"))
    return patterns


def compose_preview(folder, delivery, version):
    """Compose optional supplied captures without claiming they verify this APK."""
    from PIL import Image, ImageDraw, ImageFont, ImageOps

    captures = sorted(folder.glob("*.png"))[:3]
    if not captures:
        raise RuntimeError("No PNG screenshots found in the supplied directory")
    canvas = Image.new("RGB", (40 + 432 * len(captures), 1190), "#f1f4ed")
    draw = ImageDraw.Draw(canvas)
    title = ImageFont.truetype("C:/Windows/Fonts/msyhbd.ttc", 32)
    body = ImageFont.truetype("C:/Windows/Fonts/msyh.ttc", 19)
    draw.text((30, 25), f"观测 · FieldLink {version}", font=title, fill="#194e3d")
    draw.text((30, 80), "多设备通用版 · 以下为所提供的截图，截图来源需参照测试记录", font=body, fill="#647c70")
    sources = []
    for index, path in enumerate(captures):
        x = 30 + index * 432
        draw.text((x, 135), path.stem[:28], font=body, fill="#194e3d")
        with Image.open(path) as screenshot:
            rendered = ImageOps.contain(screenshot.convert("RGB"), (390, 940))
            canvas.paste(rendered, (x + (390 - rendered.width) // 2, 180))
        sources.append({"file": path.name, "sha256": hashlib.sha256(path.read_bytes()).hexdigest()})
    draw.text((30, 1140), "产品 ID 固定；首次绑定填写设备参数；支持历史设备快捷切换。", font=body, fill="#194e3d")
    preview = delivery / "界面预览.png"
    canvas.save(preview, optimize=True)
    return {"file": preview.name, "captures": sources, "source_verified_by_this_script": False}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--screenshots", type=Path,
                        help="Optional directory of supplied PNG captures for a preview")
    args = parser.parse_args()
    version_match = re.search(r"^version:\s*([^+\s]+)\+(\d+)\s*$",
                              (ROOT / "pubspec.yaml").read_text(encoding="utf-8"), re.M)
    if not version_match:
        raise RuntimeError("Application version/build number is missing")
    version = version_match[1]
    delivery = ROOT / "交付"
    verification = ROOT / "output/verification" / version
    apk = delivery / f"FieldLink-{version}-release.apk"
    apk_hash = hashlib.sha256(apk.read_bytes()).hexdigest()
    identity = json.loads((verification / "apk-release.json").read_text(encoding="utf-8"))
    if (apk_hash != identity["after"]["sha256"]
            or identity["after"]["version_name"] != version
            or identity["after"]["version_code"] != int(version_match[2])):
        raise RuntimeError("Release does not match its current identity verification record")

    validation_path = verification / "app-validation.json"
    validation_record = None
    if validation_path.exists():
        checks = json.loads(validation_path.read_text(encoding="utf-8"))
        if apk_hash != checks.get("apk_sha256"):
            raise RuntimeError("Release does not match its current application validation record")
        validation_record = validation_path.name

    credentials, credential_files = collect_credentials()
    patterns = credential_patterns(credentials)
    entries_checked = 0
    with zipfile.ZipFile(apk) as archive:
        for entry in archive.infolist():
            if entry.is_dir():
                continue
            content = archive.read(entry)
            if any(pattern in content for pattern in patterns):
                raise RuntimeError("Project credential literal found in APK; no secret values printed")
            entries_checked += 1

    preview = compose_preview(args.screenshots, delivery, version) if args.screenshots else None
    report = {
        "checked_at": datetime.now(timezone.utc).isoformat(),
        "apk": apk.name, "apk_bytes": apk.stat().st_size, "sha256": apk_hash,
        "release_identity": identity["after"], "validation_record": validation_record,
        "credential_files_checked": credential_files,
        "credential_values_checked": len(credentials), "encoded_patterns_checked": len(patterns),
        "apk_entries_checked": entries_checked,
        "project_credential_literals_absent_from_apk": True,
        "credential_check_method": "All uncompressed APK entries scanned for project token/key values and URL variants as UTF-8 and UTF-16LE literals",
        "credential_check_scope": "Literal matching only; runtime binding and installation are verified separately",
        "preview": preview,
        "checks_performed": ["APK hash matches identity record", "APK version matches source", "Project credential literal scan"],
        "checks_not_performed_by_this_script": ["Flutter analysis/tests", "UI interaction", "Android installation", "Physical device/GNSS verification"],
    }
    (verification / "summary.json").write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    (delivery / (apk.name + ".sha256")).write_text(apk_hash + "  " + apk.name + "\n", encoding="ascii")
    print(f"PASS: Release identity record matched; {len(credentials)} credential values checked across {entries_checked} APK entries")


if __name__ == "__main__":
    main()

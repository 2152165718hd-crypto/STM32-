"""Package the final Release firmware, sources, original cloud profile and documents."""
import hashlib
import json
import shutil
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PARENT = ROOT.parent
DEST = PARENT / "固件交付-最终版-v2.2"


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def copy_file(source, destination):
    destination.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(source, destination)


def main():
    archive = DEST.with_name(DEST.name + ".zip")
    if DEST.exists() or archive.exists():
        raise RuntimeError("Delivery already exists; preserve it and choose a new delivery name in the script")
    reports = json.loads((ROOT / "Output/build-verification.json").read_text(encoding="utf-8"))
    if [report["target"] for report in reports] != ["Release"]:
        raise RuntimeError("Verify the final Release before packaging")
    config_hash = sha(ROOT / "Core/project_config.h")
    for report in reports:
        if report["config_sha256"] != config_hash:
            raise RuntimeError("Configuration changed after build verification")
        source = ROOT / "Output" / report["target"] / "Objects/Project.bin"
        if sha(source) != report["sha256"]:
            raise RuntimeError("BIN changed after build verification")
    DEST.mkdir()
    excluded = {"Output", ".git", "__pycache__"}
    for source in ROOT.rglob("*"):
        relative = source.relative_to(ROOT)
        if not source.is_file() or any(part in excluded for part in relative.parts):
            continue
        if source.suffix.lower() in (".pyc", ".bak") or ".uvguix" in source.name:
            continue
        copy_file(source, DEST / "源码工程" / relative)

    checksum_lines = []
    for target in ("Release",):
        output = ROOT / "Output" / target
        for suffix in ("hex", "bin", "axf"):
            source = output / "Objects" / ("Project." + suffix)
            copy_file(source, DEST / "源码工程/Output" / target / "Objects" / source.name)
            if suffix != "axf":
                firmware = DEST / "固件" / (target + "." + suffix)
                copy_file(source, firmware)
                checksum_lines.append(f"{sha(firmware)}  {firmware.name}")
        for source in (output / "build.log", output / "Listings/Project.map", output / "project_config.h"):
            copy_file(source, DEST / "源码工程" / source.relative_to(ROOT))
            copy_file(source, DEST / "验证日志" / target / source.name)
        for source in output.glob("*.txt"):
            if source.name != "symbols.txt":
                copy_file(source, DEST / "验证日志" / target / source.name)
    for source in (ROOT / "Output/Tests").glob("*"):
        if source.suffix in (".txt", ".json"):
            copy_file(source, DEST / "验证日志/Tests" / source.name)
    copy_file(ROOT / "Output/build-verification.json", DEST / "验证日志/build-verification.json")
    copy_file(ROOT / "Output/build-verification.json", DEST / "源码工程/Output/build-verification.json")
    (DEST / "固件/SHA256SUMS.txt").write_text("\n".join(checksum_lines) + "\n", encoding="utf-8")
    for name in ("config.ini", "Token.log", "wifi.ini"):
        copy_file(PARENT / "云平台参数" / name, DEST / "云平台参数" / name)

    documents = PARENT / "交付文档"
    for source in documents.rglob("*"):
        relative = source.relative_to(documents)
        if not source.is_file() or "核对" in relative.parts or source.suffix in (".zip", ".bin"):
            continue
        if source.name in ("和物版产品.png", "历史时间.png", "历史上一条.png"):
            continue
        copy_file(source, DEST / "文档" / relative)
    copy_file(documents / "交付说明.md", DEST / "交付说明.md")
    entries = [{"path": str(source.relative_to(DEST)).replace("\\", "/"),
                "bytes": source.stat().st_size, "sha256": sha(source)}
               for source in sorted(DEST.rglob("*")) if source.is_file()]
    (DEST / "文件清单.json").write_text(json.dumps(entries, ensure_ascii=False, indent=2), encoding="utf-8")
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as bundle:
        for source in sorted(DEST.rglob("*")):
            if source.is_file():
                bundle.write(source, str(source.relative_to(PARENT)))
    with zipfile.ZipFile(archive) as bundle:
        bad = bundle.testzip()
        if bad:
            raise RuntimeError(f"ZIP CRC verification failed: {bad}")
        for report in reports:
            name = f"{DEST.name}/固件/{report['target']}.bin"
            if hashlib.sha256(bundle.read(name)).hexdigest() != report["sha256"]:
                raise RuntimeError("Packaged firmware checksum mismatch")
    summary = {"files": len(entries) + 1, "archive_bytes": archive.stat().st_size,
               "archive_sha256": sha(archive), "zip_crc": "PASS", "firmware_hashes": "PASS"}
    (PARENT / (DEST.name + "-校验.json")).write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(summary, indent=2))


if __name__ == "__main__":
    main()

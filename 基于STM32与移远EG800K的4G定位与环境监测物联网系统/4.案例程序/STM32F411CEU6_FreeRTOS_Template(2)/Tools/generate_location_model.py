"""Produce additive OneNET structs; reuse official system definitions from cloud export."""
import argparse
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

def field(identifier, name, kind, specs):
    return {"identifier": identifier, "name": name, "dataType": {"type": kind, "specs": specs}}

def numeric(identifier, name, lo, hi, kind="int32", step="1", unit=""):
    return field(identifier, name, kind, {"min": str(lo), "max": str(hi), "step": step, "unit": unit})

def flag(identifier, name):
    return field(identifier, name, "bool", {"true": "是", "false": "否"})

def text(identifier, name, length):
    return field(identifier, name, "string", {"length": str(length)})

def struct(identifier, name, desc, members):
    return {"identifier": identifier, "name": name, "functionType": "u", "accessMode": "r",
            "desc": desc, "dataType": {"type": "struct", "specs": members}}

def additions():
    capability = {"0": "未知", "1": "不支持", "2": "就绪", "3": "执行中", "4": "已确认", "5": "失败或无覆盖"}
    location = struct("location", "融合定位结果", "WGS84；valid结合位置年龄和max_age_s判断；精度-1表示未知；不改变旧GNSS属性语义", [
        numeric("latitude", "纬度", -90, 90, "double", "0.0000001", "°"),
        numeric("longitude", "经度", -180, 180, "double", "0.0000001", "°"),
        flag("valid", "位置有效"),
        field("source", "位置来源", "enum", {"0":"无", "1":"GNSS", "2":"WiFi", "3":"Cell", "4":"GNSS与WiFi融合"}),
        numeric("accuracy_m", "精度米或未知-1", -1, 1000000), flag("accuracy_estimated", "精度为估计"),
        text("sampled_at", "UTC采样时间", 32), numeric("age_s", "位置年龄秒", 0, 4294967),
        numeric("max_age_s", "有效期秒", 0, 120), numeric("sequence", "采样序号", 0, 2147483647),
        text("coordinate_system", "坐标系WGS84", 16),
    ])
    status = struct("gnss_status", "定位能力与搜星状态", "诊断-1表示未知；星座位1为GPS、位2为北斗，来自实际NMEA观测；辅助已确认仅表示命令启用成功", [
        field("phase", "搜星阶段", "enum", {"0":"准备", "1":"搜星", "2":"卫星位置可用"}),
        numeric("satellites_used", "已用卫星或未知-1", -1, 99), numeric("satellites_visible", "可见卫星或未知-1", -1, 300),
        numeric("hdop", "HDOP或未知-1", -1, 327.67, "float", "0.01"), numeric("cn0", "最高CN0或未知-1", -1, 99),
        numeric("search_s", "距优质定位秒数", 0, 4294967), numeric("wifi_wait_s", "WiFi冷却剩余秒数", 0, 1800),
        field("nmea", "卫星诊断能力", "enum", capability), numeric("constellations", "实际观测星座位图", 0, 3),
        *[field(key, name, "enum", capability) for key, name in [("agnss","网络辅助能力"),("wifi","WiFi定位状态"),("cell","基站定位状态"),("https","HTTPS查询能力")]],
    ])
    return [location, status]

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cloud-export", type=Path)
    args = parser.parse_args()
    folder = ROOT / "OneNET物模型导入"
    folder.mkdir(exist_ok=True)
    incremental = {"properties": additions(), "events": [], "services": []}
    (folder / "location-upgrade-additive.json").write_text(json.dumps(incremental, ensure_ascii=False, indent=2)+"\n", encoding="utf-8")
    if args.cloud_export:
        model = json.loads(args.cloud_export.read_text(encoding="utf-8-sig"))
        ids = {p["identifier"] for p in model["properties"]}
        assert {"location", "gnss_status", "$OneNET_LBS", "$OneNET_LBS_WIFI"} <= ids
        assert len(ids) == 17
        formal = {key: model.get(key, []) for key in ("properties", "events", "services")}
        output = json.dumps(formal, ensure_ascii=False, indent=2)+"\n"
        for destination in (ROOT / "thingmodel-stm32-eg800k.json", folder / "thingmodel-stm32-eg800k.json"):
            destination.write_text(output, encoding="utf-8")
    print("Prepared additive location model" + ("; both official 17-property models synchronized" if args.cloud_export else ""))

if __name__ == "__main__":
    main()

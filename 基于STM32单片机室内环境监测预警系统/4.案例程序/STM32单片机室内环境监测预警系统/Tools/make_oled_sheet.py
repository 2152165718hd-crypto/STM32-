"""Collect captured OLED pages into a readable review sheet."""
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT.parent / "交付文档/验收证据/OLED"
names = ["总览", "温湿度", "气压", "颗粒物", "气体", "主菜单", "主菜单末页",
         "阈值草稿", "报警抢占草稿", "五项下限消音", "存储状态", "最早记录",
         "最新记录", "历史读取中", "历史温湿颗粒", "历史气压气体", "历史换页读取中",
         "清空二次确认", "当前时间", "手动校时", "WiFi状态", "执行器状态"]
sheet = Image.new("RGB", (1236, ((len(names) + 2) // 3) * 238), "#edf2f5")
draw = ImageDraw.Draw(sheet)
font = ImageFont.truetype("C:/Windows/Fonts/msyh.ttc", 20)
for index, name in enumerate(names):
    image = Image.open(OUT / (name + ".png")).resize((384, 192), Image.Resampling.NEAREST)
    x, y = (index % 3) * 412 + 14, (index // 3) * 238
    draw.text((x, y + 8), name, font=font, fill="#182b3b")
    sheet.paste(image, (x, y + 37))
path = OUT / "OLED页面检查.png"
sheet.save(path)
print("OLED review sheet ready")

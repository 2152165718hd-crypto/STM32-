"""Generate the firmware menu tree as editable SVG and a standalone PNG."""
from pathlib import Path
from html import escape
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT.parent / '交付文档/菜单结构'
OUT.mkdir(parents=True, exist_ok=True)
W, H = 1920, 1090
image = Image.new('RGB', (W, H), 'white')
draw = ImageDraw.Draw(image)
font = ImageFont.truetype('C:/Windows/Fonts/msyh.ttc', 22)
small = ImageFont.truetype('C:/Windows/Fonts/msyh.ttc', 18)
svg = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}">',
       '<rect width="100%" height="100%" fill="white"/>',
       '<g font-family="Microsoft YaHei,SimSun,sans-serif" fill="#182b3b">']


def node(x, y, text, width=200, fill='#ffffff', size=22):
    height = 48
    x0, y0 = x - width / 2, y - height / 2
    draw.rectangle((x0, y0, x0 + width, y0 + height), fill=fill, outline='#385a70', width=2)
    draw.text((x, y), text, font=small if size < 22 else font, anchor='mm', fill='#182b3b')
    svg.append(f'<rect x="{x0}" y="{y0}" width="{width}" height="{height}" fill="{fill}" stroke="#385a70" stroke-width="2"/>')
    svg.append(f'<text x="{x}" y="{y + size * 0.34}" text-anchor="middle" font-size="{size}">{escape(text)}</text>')


def link(points):
    draw.line(points, fill='#7893a4', width=2)
    svg.append('<polyline points="' + ' '.join(f'{x},{y}' for x, y in points) + '" fill="none" stroke="#7893a4" stroke-width="2"/>')


groups = [
    ('数据界面', ['总览', '温湿度', '空气颗粒物', '数字气压', '气体相对值', '采集周期', '显示模式']),
    ('阈值调控', ['温度', '湿度', '颗粒物', '气压', '气体']),
    ('执行器开关', ['实际状态', '风扇模式', '手动风扇', '手动蜂鸣', 'LED顺序测试']),
    ('WiFi状态', ['连接状态', '上报周期']),
    ('存储信息', ['存储状态', '历史浏览', '记录周期', '清空历史']),
    ('时间', ['当前时间', '手动校时']),
    ('警告', ['活动异常']),
]
centres = [145, 420, 695, 970, 1245, 1520, 1795]
node(W / 2, 52, 'STM32 室内环境监测预警系统', 430, '#dceef8')
node(W / 2, 122, '主菜单', 200, '#dceef8')
link([(W / 2, 76), (W / 2, 98)])
link([(centres[0], 183), (centres[-1], 183)])
link([(W / 2, 146), (W / 2, 183)])
for i, ((title, children), x) in enumerate(zip(groups, centres)):
    link([(x, 183), (x, 206)])
    node(x, 230, title, 230, '#e9f3f9')
    spine = x - 115
    link([(x, 254), (x, 270), (spine, 270), (spine, 300 + (len(children) - 1) * (140 if i == 1 else 75))])
    for j, title in enumerate(children):
        y = 300 + j * (140 if i == 1 else 75)
        link([(spine, y), (x - 95, y)])
        node(x + 5, y, title, 200)
        if i == 1:
            link([(x + 5, y + 24), (x + 5, y + 42), (x - 57, y + 42), (x - 57, y + 56)])
            link([(x + 5, y + 42), (x + 67, y + 42), (x + 67, y + 56)])
            node(x - 57, y + 80, '下限', 100, size=18)
            node(x + 67, y + 80, '上限', 100, size=18)

notes = [
    '上 / 下：翻页或选择     确认：进入 / 保存     返回：退一级 / 取消     长按返回：总览',
    '自动轮播：总览 → 温湿度 → 气压 → 颗粒物 → 气体；每 5 秒换页，30 秒无操作恢复轮播。',
    '报警首次出现、新增异常或升级：取消草稿并弹出警告。警告页确认切换消音，其他页长按确认消音。',
]
for i, note in enumerate(notes):
    y = 1004 + i * 30
    draw.text((W / 2, y), note, font=small, anchor='mm', fill='#385a70')
    svg.append(f'<text x="{W/2}" y="{y + 6}" text-anchor="middle" font-size="18">{escape(note)}</text>')
svg.append('</g></svg>')
(OUT / '菜单结构树.svg').write_text('\n'.join(svg), encoding='utf-8')
image.save(OUT / '菜单结构树.png')
print('Menu tree ready:', OUT)

"""Prepare branding and instructions for the unbound, multi-device application."""
from pathlib import Path
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]

def icon(size):
    scale = 4
    image = Image.new('RGB', (size * scale, size * scale), '#194d3c')
    draw = ImageDraw.Draw(image)
    unit = size * scale / 108
    for radius in (16, 28):
        bounds = tuple(round(x * unit) for x in (54-radius, 54-radius, 54+radius, 54+radius))
        draw.arc(bounds, 138, 222, fill='#bce7cd', width=round(4 * unit))
        draw.arc(bounds, -42, 42, fill='#bce7cd', width=round(4 * unit))
    draw.ellipse(tuple(round(x * unit) for x in (48, 48, 60, 60)), fill='white')
    return image.resize((size, size), Image.Resampling.LANCZOS)

res = ROOT / 'android/app/src/main/res'
for density, size in {'mdpi':48, 'hdpi':72, 'xhdpi':96, 'xxhdpi':144, 'xxxhdpi':192}.items():
    icon(size).save(res / f'mipmap-{density}/ic_launcher.png')
for size in (192,512):
    for name in (f'Icon-{size}.png', f'Icon-maskable-{size}.png'):
        icon(size).save(ROOT / 'web/icons' / name)
icon(48).save(ROOT / 'web/favicon.png')
(res / 'mipmap-anydpi-v26').mkdir(exist_ok=True)
(res / 'mipmap-anydpi-v26/ic_launcher.xml').write_text('''<adaptive-icon xmlns:android="http://schemas.android.com/apk/res/android">
  <background android:drawable="@color/icon_background" />
  <foreground android:drawable="@drawable/icon_foreground" />
</adaptive-icon>''', encoding='utf-8')
(res / 'values/colors.xml').write_text('<resources><color name="icon_background">#194D3C</color></resources>', encoding='utf-8')
(res / 'drawable/icon_foreground.xml').write_text('''<vector xmlns:android="http://schemas.android.com/apk/res/android" android:width="108dp" android:height="108dp" android:viewportWidth="108" android:viewportHeight="108">
 <path android:fillColor="#FFFFFF" android:pathData="M54,48 A6,6 0,1 1,54,60 A6,6 0,1 1,54,48" />
 <path android:fillColor="@android:color/transparent" android:strokeColor="#BCE7CD" android:strokeWidth="4" android:strokeLineCap="round" android:pathData="M42.1,43.3 A16,16 0,0 0,42.1,64.7 M65.9,43.3 A16,16 0,0 1,65.9,64.7 M33.2,35.3 A28,28 0,0 0,33.2,72.7 M74.8,35.3 A28,28 0,0 1,74.8,72.7" />
</vector>''', encoding='utf-8')
for dirname in ('drawable', 'drawable-v21'):
    (res / dirname / 'launch_background.xml').write_text('''<layer-list xmlns:android="http://schemas.android.com/apk/res/android">
 <item android:drawable="@color/icon_background" />
 <item android:drawable="@drawable/icon_foreground" android:gravity="center" android:width="108dp" android:height="108dp" />
</layer-list>''', encoding='utf-8')
delivery = ROOT / '交付'
delivery.mkdir(exist_ok=True)
(delivery / '设备绑定说明.txt').write_text(
    'FieldLink 通用多设备版\n\n'
    '首次安装时没有已绑定设备。请在应用内填写设备名称与设备 Token。\n'
    '产品 ID 已固定在应用中，无需填写。Token 应对应同一产品下的设备。\n'
    '可在设备设置中新增、更改或删除设备，并从已保存的设备列表快捷切换。\n'
    '设备连接参数保存在本机；应用安装包不包含项目设备的 Token 或密钥。\n',
    encoding='utf-8')
print('Prepared branding and blank-device binding instructions; no cloud parameters read or generated.')

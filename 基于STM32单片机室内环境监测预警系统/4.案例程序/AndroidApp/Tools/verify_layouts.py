"""Capture small-screen and enlarged-font QA fixtures, then restore device settings."""
import argparse
from pathlib import Path
import re
import subprocess
import time

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--serial', required=True, help='Use a dedicated test emulator')
parser.add_argument('--tools-root', type=Path, default=Path(r'D:\Android_APP_Development Tools'))
args = parser.parse_args()
root = Path(__file__).resolve().parents[1]
adb = args.tools_root / 'Android/Sdk/platform-tools/adb.exe'
shots = root / 'delivery/screenshots'
shots.mkdir(parents=True, exist_ok=True)
package = 'com.don1ng.environmentmonitor.debug'

def run(*parts):
    result = subprocess.run([str(adb), '-s', args.serial, *map(str, parts)], capture_output=True, timeout=60)
    if result.returncode:
        raise RuntimeError(result.stderr.decode('utf-8', errors='replace')[:1000])
    return result.stdout

def previous_override(command, pattern):
    text = run('shell', 'wm', command).decode('utf-8')
    match = re.search(pattern, text)
    return match.group(1) if match else 'reset'

old_size = previous_override('size', r'Override size: (\d+x\d+)')
old_density = previous_override('density', r'Override density: (\d+)')
old_font = run('shell', 'settings', 'get', 'system', 'font_scale').decode('utf-8').strip()

def capture(name, scenario='normal', tab=0, scroll=False):
    run('shell', 'am', 'start', '-S', '-W', '-n', package + '/com.don1ng.environmentmonitor.MainActivity',
        '--es', 'test_scenario', scenario, '--ei', 'test_tab', tab)
    time.sleep(1)
    if scroll:
        for _ in range(4):
            run('shell', 'input', 'swipe', 360, 1000, 360, 250, 500)
        time.sleep(.7)
    (shots / name).write_bytes(run('exec-out', 'screencap', '-p'))

try:
    run('shell', 'wm', 'size', '720x1280')
    run('shell', 'wm', 'density', 320)
    run('shell', 'settings', 'put', 'system', 'font_scale', '1.0')
    for name, scenario, tab, scroll in [
        ('15-小屏总览.png', 'normal', 0, False),
        ('16-小屏总览下半屏.png', 'normal', 0, True),
        ('17-小屏趋势.png', 'normal', 1, False),
        ('18-小屏报警.png', 'alarm', 2, False),
        ('19-小屏设备.png', 'normal', 3, False),
    ]:
        capture(name, scenario, tab, scroll)
    run('shell', 'settings', 'put', 'system', 'font_scale', '1.3')
    for name, scenario, tab in [
        ('20-放大字体总览.png', 'normal', 0),
        ('21-放大字体趋势.png', 'normal', 1),
        ('22-放大字体报警.png', 'alarm', 2),
        ('23-放大字体设备.png', 'normal', 3),
    ]:
        capture(name, scenario, tab)
    capture('24-放大字体总览下半屏.png', tab=0, scroll=True)
    capture('25-放大字体趋势统计.png', tab=1, scroll=True)
finally:
    run('shell', 'wm', 'size', old_size)
    run('shell', 'wm', 'density', old_density)
    if old_font in ('', 'null'):
        run('shell', 'settings', 'delete', 'system', 'font_scale')
    else:
        run('shell', 'settings', 'put', 'system', 'font_scale', old_font)
    run('shell', 'am', 'force-stop', package)

report = 'QA emulator: 360x640 dp (720x1280 px, 320 dpi)\nCaptured 4 pages at fontScale 1.0 and 1.3, plus scrolled overview and enlarged-font statistics.\nOriginal size, density and fontScale restored.\nScreenshots use explicitly marked simulated data; visual review is required.\n'
(root / 'delivery/test-results/layout-capture.txt').write_text(report, encoding='utf-8')
print('Small-screen and enlarged-font screenshots captured; original settings restored.')

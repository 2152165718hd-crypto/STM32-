"""Small ADB helper for this project's local Android emulator verification."""
from pathlib import Path
import subprocess
import sys
import json
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
TOOLS = Path('D:/Android_APP_DevTools')
ADB = TOOLS / 'Android/Sdk/platform-tools/adb.exe'
OUT = ROOT / 'output/verification/android'
OUT.mkdir(parents=True, exist_ok=True)

def adb(*args):
    result = subprocess.run([str(ADB), '-s', 'emulator-5554', *args], capture_output=True)
    if result.returncode:
        raise RuntimeError('ADB operation failed')
    return result.stdout

command = sys.argv[1]
if command == 'install':
    apk = TOOLS / 'build-workspaces/stm32-eg800k-fieldlink/build/app/outputs/flutter-apk/app-release.apk'
    print(adb('install', '-r', str(apk)).decode('utf-8',errors='replace'))
    print(adb('shell', 'am', 'start', '-n', 'com.stm32.field_link/.MainActivity').decode('utf-8',errors='replace'))
elif command == 'capture':
    name = sys.argv[2]
    if not name.replace('_','').isalnum(): raise ValueError('Invalid capture name')
    # Continuous live rendering can prevent UIAutomator from reaching idle.
    # Remove the helper's old dump so a failed dump cannot masquerade as current UI.
    adb('shell','rm','-f','/sdcard/FieldLink.xml')
    dump = adb('shell','uiautomator','dump','/sdcard/FieldLink.xml')
    (OUT / (name+'.png')).write_bytes(adb('exec-out','screencap','-p'))
    if b'/sdcard/FieldLink.xml' not in dump:
        (OUT / (name+'.xml')).unlink(missing_ok=True)
        print('Screenshot saved; live rendering prevented a fresh accessibility dump.')
        raise SystemExit(0)
    xml = adb('exec-out','cat','/sdcard/FieldLink.xml')
    (OUT / (name+'.xml')).write_bytes(xml)
    rows = []
    for node in ET.fromstring(xml).iter('node'):
        if node.get('password') == 'true': continue
        label = node.get('text') or node.get('content-desc')
        if label: rows.append({'label': label, 'bounds':node.get('bounds'), 'clickable':node.get('clickable')})
    print(json.dumps(rows,ensure_ascii=True,indent=2))
elif command == 'tap':
    adb('shell','input','tap',sys.argv[2],sys.argv[3])
elif command == 'key':
    adb('shell','input','keyevent',sys.argv[2])
elif command == 'push_config':
    # Use an ASCII temporary path for Windows adb. Never print the content.
    private = TOOLS / 'build-workspaces/stm32-eg800k-fieldlink/phone-import.private.json'
    private.write_bytes((ROOT/'交付/设备连接参数.private.json').read_bytes())
    adb('push',str(private),'/sdcard/Download/FieldLink.private.json')
    print('Private import file copied to emulator Downloads.')
else:
    raise ValueError('Unknown operation')

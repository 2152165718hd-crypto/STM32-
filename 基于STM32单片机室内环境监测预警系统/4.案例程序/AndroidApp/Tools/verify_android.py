"""Run native Android checks and optionally capture clearly marked UI fixtures."""
import argparse
from pathlib import Path
import subprocess
import time

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--tools-root', type=Path, default=Path(r'D:\Android_APP_Development Tools'))
parser.add_argument('--serial', required=True, help='An already booted test emulator/device serial')
parser.add_argument('--cloud', action='store_true', help='Run the opt-in OneNET GET-only check')
parser.add_argument('--screenshots', action='store_true')
parser.add_argument('--skip-tests', action='store_true')
args = parser.parse_args()
adb = args.tools_root / 'Android/Sdk/platform-tools/adb.exe'
build = args.tools_root / 'build-workspaces/environment-monitor/app/build/outputs/apk'
output = root / 'delivery/test-results'
output.mkdir(parents=True, exist_ok=True)
package = 'com.don1ng.environmentmonitor.debug'
runner = package + '.test/androidx.test.runner.AndroidJUnitRunner'


def run(*parts, data=None, timeout=120):
    result = subprocess.run([str(adb), '-s', args.serial, *parts], input=data, capture_output=True, timeout=timeout)
    if result.returncode:
        raise RuntimeError(result.stderr.decode('utf-8', errors='replace')[:1000])
    return result.stdout


def instrument(name, *options):
    result = run('shell', 'am', 'instrument', '-w', '-r', *options, runner, timeout=300)
    (output / name).write_bytes(result)
    text = result.decode('utf-8', errors='replace')
    if 'FAILURES!!!' in text or 'INSTRUMENTATION_FAILED' in text or 'OK (' not in text:
        raise RuntimeError('Android 检查未通过，请查看 ' + str(output / name))
    print(text[text.rfind('Time:'):].strip())


run('wait-for-device')
boot_deadline = time.monotonic() + 180
while time.monotonic() < boot_deadline:
    try:
        if run('shell', 'getprop', 'sys.boot_completed', timeout=10).strip() == b'1':
            break
    except (subprocess.TimeoutExpired, RuntimeError):
        # adbd may briefly accept a connection before Android's shell is ready.
        pass
    time.sleep(2)
else:
    raise RuntimeError('Android 未完成启动，未开始安装及原生测试')
run('install', '-r', str(build / 'debug/app-debug.apk'))
run('install', '-r', str(build / 'androidTest/debug/app-debug-androidTest.apk'))
if not args.skip_tests:
    instrument('android-native-tests.txt', '-e', 'class',
               'com.don1ng.environmentmonitor.InterfaceTest,com.don1ng.environmentmonitor.StorageAndServiceTest')
if args.cloud:
    profile = root / 'delivery/private/OneNET连接配置.json'
    run('shell', 'run-as', package, 'sh', '-c', "'mkdir -p files/qa && cat > files/qa/profile.json'", data=profile.read_bytes())
    instrument('cloud-readonly-test.txt', '-e', 'class', 'com.don1ng.environmentmonitor.CloudReadOnlyTest',
               '-e', 'cloudProfile', 'qa/profile.json')

if args.screenshots:
    shots = root / 'delivery/screenshots'
    shots.mkdir(parents=True, exist_ok=True)

    def capture(name, scenario='normal', tab=0, scroll=False):
        run('shell', 'am', 'start', '-S', '-W', '-n', package + '/com.don1ng.environmentmonitor.MainActivity',
            '--es', 'test_scenario', scenario, '--ei', 'test_tab', str(tab))
        time.sleep(1)
        if scroll:
            run('shell', 'input', 'swipe', '520', '1600', '520', '600', '450')
            time.sleep(.6)
        (shots / name).write_bytes(run('exec-out', 'screencap', '-p'))

    for name, scenario, tab in [
        ('01-总览.png', 'normal', 0), ('02-趋势.png', 'normal', 1),
        ('03-报警记录.png', 'alarm', 2), ('04-设备.png', 'normal', 3),
        ('05-二级报警.png', 'alarm', 0), ('06-传感器故障.png', 'fault', 0),
        ('07-离线.png', 'offline', 0), ('08-加载.png', 'loading', 0),
        ('09-首次连接.png', 'welcome', 0), ('10-过期.png', 'stale', 0),
    ]:
        capture(name, scenario, tab)
    capture('11-风扇报警接管.png', 'alarm', 0, scroll=True)
    print('界面验证截图：', shots)

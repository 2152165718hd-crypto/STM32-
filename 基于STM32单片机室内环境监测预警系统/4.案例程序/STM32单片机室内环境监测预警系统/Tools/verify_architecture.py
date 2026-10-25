"""Check source ownership, include direction and the shared Keil manifest."""
import argparse
import hashlib
import re

from setup_project import INCLUDES, MODULES, PROJECT, ROOT, sync_project

FORBIDDEN = {
    'App': set(),
    'Core': set(),
    'BSP': {'App', 'Services', 'Middlewares'},
    'Common': {'App', 'Services', 'BSP', 'Core', 'Middlewares', 'Drivers'},
    'Services': {'App'},
    'Middlewares/OneNet_MQTT': {'App', 'Services', 'BSP'},
}


def verify_dependencies():
    include_roots = [ROOT / path for path in INCLUDES]
    for directory, forbidden in FORBIDDEN.items():
        for source in (ROOT / directory).rglob('*'):
            if source.suffix not in ('.c', '.h'):
                continue
            content = source.read_text(encoding='utf-8-sig')
            # Ignore commented examples, but check every conditional include.
            content = re.sub(r'/\*.*?\*/', '', content, flags=re.S)
            content = re.sub(r'//[^\n]*', '', content)
            for name in re.findall(r'^\s*#\s*include\s*"([^"]+)"', content, re.M):
                name = name.replace('\\', '/')
                candidates = [source.parent / name] + [base / name for base in include_roots]
                resolved = next((path.resolve() for path in candidates if path.is_file()), None)
                if resolved is None:
                    raise RuntimeError(f'{source.relative_to(ROOT)}: missing include {name}')
                if resolved.relative_to(ROOT).parts[0] in forbidden:
                    raise RuntimeError(f'{source.relative_to(ROOT)}: forbidden dependency {name}')
    bsp_files = list((ROOT / 'BSP').iterdir())
    if any(path.is_dir() or path.name != path.name.lower() for path in bsp_files):
        raise RuntimeError('BSP must be flat and use lowercase filenames')
    if any(path.suffix not in ('.c', '.h') or not path.with_suffix(
            '.h' if path.suffix == '.c' else '.c').is_file() for path in bsp_files):
        raise RuntimeError('Every BSP module must have one .c/.h pair')
    if any(path.stem.endswith('_math') or path.stem in ('bsp', 'board_config') for path in bsp_files):
        raise RuntimeError('Device math and pin configuration must stay in each driver pair')
    initializers = ('Fan_Init', 'Buzzer_Init', 'Led_Init', 'OLED_Init', 'Key_Init',
                    'PCF8563_Init', 'AHT30_Init', 'BMP280_Init', 'DC01_Init',
                    'MQ135_Init', 'AT24C256_Init', 'ESP_Init')
    callers = list((ROOT / 'App').glob('*.c')) + list((ROOT / 'Services').rglob('*.c'))
    for initializer in initializers:
        calls = [path for path in callers for _ in re.finditer(
            r'\b' + initializer + r'\s*\(', path.read_text(encoding='utf-8-sig'))]
        if calls != [ROOT / 'App/app.c']:
            raise RuntimeError(f'{initializer} must be called once by App/app.c: {calls}')
    # Shared bus/device state advances from one owner; IRQ dispatch is centralized.
    users = [path for directory in ('App', 'Services') for path in (ROOT / directory).rglob('*.c')
             if re.search(r'\bAT24C256_Process\s*\(', path.read_text(encoding='utf-8-sig'))]
    if users != [ROOT / 'Services/Storage/storage_service.c']:
        raise RuntimeError(f'AT24C256_Process must be owned by Storage: {users}')
    for directory in ('BSP', 'Services', 'App'):
        for source in (ROOT / directory).rglob('*.c'):
            if re.search(r'\bvoid\s+\w+_IRQHandler\s*\(', source.read_text(encoding='utf-8-sig')):
                # Drivers expose module callbacks (ESP_IRQHandler etc.); only
                # actual peripheral vector names must stay in Core.
                if re.search(r'\bvoid\s+(?:USART[13]|TIM2|USB_LP_CAN1_RX0|KEY_SCAN_TIM|DC01_UART|ESP_UART)_IRQHandler\s*\(',
                             source.read_text(encoding='utf-8-sig')):
                    raise RuntimeError(f'{source.relative_to(ROOT)}: misplaced vector entry')


def verify(check_idempotence=False):
    sync_project(check=True)
    verify_dependencies()
    for relative in ('Services/Debug', 'App/debug_commands.c', 'App/debug_commands.h',
                     'Middlewares/ST', 'Tools/host', 'Output/Debug', 'Output/DriverDebug',
                     'Output/ArchitectureBackup', 'Output/UpgradeBackup'):
        if (ROOT / relative).exists():
            raise RuntimeError(f'Obsolete debug/library/backup path still present: {relative}')
    for directory in ('App', 'Services', 'BSP', 'Common', 'Core'):
        for source in (ROOT / directory).rglob('*'):
            if source.suffix in ('.c', '.h') and re.search(
                    r'\b(?:board_config|BSP_Init|BSP_OutputInit|Env_I2C|Rtc_I2C)\b',
                    source.read_text(encoding='utf-8-sig')):
                raise RuntimeError(f'{source.relative_to(ROOT)}: obsolete centralized BSP configuration')
            if source.suffix in ('.c', '.h') and re.search(
                    r'\b(?:SYS_DEBUG_USB_ENABLE|USB_Debug_\w*|Console_\w*|Debug_Commands\w*|DBG_PRINTF)\b',
                    source.read_text(encoding='utf-8-sig')):
                raise RuntimeError(f'{source.relative_to(ROOT)}: obsolete USB diagnostics')
    if check_idempotence:
        paths = (PROJECT, PROJECT.with_suffix('.uvoptx'))
        sync_project()
        first = [path.read_bytes() for path in paths]
        sync_project()
        if first != [path.read_bytes() for path in paths]:
            raise RuntimeError('Repeated setup changed the project/option bytes')
        sync_project(check=True)
        print('PASS setup repeatability: ' + ', '.join(
            path.suffix + '=' + hashlib.sha256(data).hexdigest()[:12]
            for path, data in zip(paths, first)))
    print('PASS architecture: source ownership, layer dependencies, driver pairs, App initialization and Keil groups')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check-idempotence', action='store_true',
                        help='Run setup twice and compare the exact project/option bytes')
    verify(parser.parse_args().check_idempotence)

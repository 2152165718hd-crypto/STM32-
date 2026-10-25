"""Synchronize the final Release target and uVision groups with the manifest."""
import argparse
from pathlib import Path
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
PROJECT = ROOT / 'Projects/MDK_ARM/Project.uvprojx'


def pairs(*stems):
    return [stem + extension for stem in stems for extension in ('.c', '.h')]


MODULES = {
    'App': pairs('App/main', 'App/app', 'App/app_logic', 'App/Menu'),
    'Services': (
        pairs('Services/Sensor/sensor_service', 'Services/Time/time_service',
              'Services/Storage/storage_service', 'Services/Storage/storage_format',
              'Services/Actuator/actuator_service', 'Services/Cloud/cloud_service',
              'Services/Cloud/cloud_codec') + ['Services/Cloud/onenet_port.c'] +
        pairs('Services/Menu/MenuFramework')),
    'BSP': pairs('BSP/soft_i2c', 'BSP/aht30', 'BSP/bmp280', 'BSP/dc01', 'BSP/mq135',
              'BSP/at24c256', 'BSP/pcf8563', 'BSP/fan', 'BSP/buzzer', 'BSP/led',
              'BSP/oled', 'BSP/oled_data', 'BSP/key', 'BSP/esp_01s'),
    'Common': ['Common/monitor_types.h'] + pairs(
        'Common/config_model', 'Common/config_codec', 'Common/date_time',
        'Common/crc16', 'Common/sensor_format', 'Common/text_format'),
    'Core': pairs('Core/sys', 'Core/delay', 'Core/stm32f1xx_it', 'Core/runtime_stats') + [
        'Core/project_config.h', 'Core/network_credentials.h', 'Core/stm32f1xx_hal_conf.h',
        'Drivers/CMSIS/Device/ST/STM32F1xx/Source/Templates/system_stm32f1xx.c'],
    'Middlewares': ['Middlewares/OneNet_MQTT/Common.h'] + pairs(
        'Middlewares/OneNet_MQTT/MqttKit', 'Middlewares/OneNet_MQTT/onenet') + [
        'Middlewares/OneNet_MQTT/onenet_config.h', 'Middlewares/OneNet_MQTT/onenet_port.h'
    ],
    'HAL': [f'Drivers/STM32F1xx_HAL_Driver/Src/{stem}.c' for stem in (
        'stm32f1xx_hal', 'stm32f1xx_hal_cortex', 'stm32f1xx_hal_dma',
        'stm32f1xx_hal_gpio', 'stm32f1xx_hal_gpio_ex',
        'stm32f1xx_hal_rcc', 'stm32f1xx_hal_rcc_ex', 'stm32f1xx_hal_tim',
        'stm32f1xx_hal_tim_ex', 'stm32f1xx_hal_uart',
        'stm32f1xx_hal_adc', 'stm32f1xx_hal_adc_ex', 'stm32f1xx_hal_i2c')],
    'Startup': ['Drivers/CMSIS/Device/ST/STM32F1xx/Source/Templates/arm/startup_stm32f103xb.s'],
}
INCLUDES = [
    'Drivers/CMSIS/Device/ST/STM32F1xx/Include', 'Drivers/STM32F1xx_HAL_Driver/Inc',
    'Drivers/CMSIS/Include', '', 'App', 'Core', 'Middlewares/OneNet_MQTT',
]


def keil_path(relative):
    return chr(92).join(['..', '..'] + (relative.split('/') if relative else []))


def file_type(path):
    return {'.c': '1', '.s': '2', '.h': '5'}[Path(path).suffix]


def verify_manifest():
    files = [path for group in MODULES.values() for path in group]
    if len(files) != len(set(files)):
        raise RuntimeError('Duplicate module in architecture manifest')
    missing = [path for path in files if not (ROOT / path).is_file()]
    if missing:
        raise RuntimeError(f'Missing architecture modules: {missing}')
    owned = {path.relative_to(ROOT).as_posix()
             for directory in ('App', 'Services', 'BSP', 'Common', 'Core')
             for path in (ROOT / directory).rglob('*')
             if path.suffix in ('.c', '.h')}
    unlisted = sorted(owned - set(files))
    if unlisted:
        raise RuntimeError(f'Owned source files missing from the manifest: {unlisted}')


def sync_project(check=False):
    verify_manifest()
    tree = ET.parse(PROJECT)
    target_root = tree.find('Targets')
    if not check:
        if not any(target.findtext('TargetName') == 'Release' for target in target_root):
            raise RuntimeError('Missing final Release target')
        for target in list(target_root):
            if target.findtext('TargetName') != 'Release':
                target_root.remove(target)
    targets = target_root.findall('Target')
    if [target.findtext('TargetName') for target in targets] != ['Release']:
        raise RuntimeError('Expected exactly one Release target')
    for target in targets:
        name = target.findtext('TargetName')
        groups = target.find('Groups')
        if check:
            actual = [(group.findtext('GroupName'), [
                (source.findtext('FileName'), source.findtext('FileType'), source.findtext('FilePath'))
                for source in group.findall('Files/File')]) for group in groups]
            expected = [(group_name, [(Path(path).name, file_type(path), keil_path(path)) for path in paths])
                        for group_name, paths in MODULES.items()]
            if actual != expected:
                raise RuntimeError(f'{name}: groups do not match the architecture manifest')
            required = {
                'TargetOption/TargetArmAds/Cads/VariousControls/Define': 'USE_HAL_DRIVER,STM32F103xB',
                'TargetOption/TargetArmAds/Cads/VariousControls/IncludePath': ';'.join(map(keil_path, INCLUDES)),
                'TargetOption/TargetArmAds/ArmAdsMisc/useUlib': '1',
                'TargetOption/TargetArmAds/Cads/Optim': '4',
                'TargetOption/TargetArmAds/ArmAdsMisc/uLtcg': '0',
                'TargetOption/TargetArmAds/Cads/VariousControls/MiscControls': '--no-multibyte-chars',
                'TargetOption/TargetCommonOption/OutputDirectory': keil_path(f'Output/{name}/Objects') + chr(92),
                'TargetOption/TargetCommonOption/ListingPath': keil_path(f'Output/{name}/Listings') + chr(92),
                'TargetOption/TargetCommonOption/DebugInformation': '1',
                'uAC6': '0',
            }
            for path, value in required.items():
                if target.findtext(path) != value:
                    raise RuntimeError(f'{name}: unexpected build setting {path}')
            if 'ARMCC' not in target.findtext('pCCUsed', ''):
                raise RuntimeError(f'{name}: ARMCC 5 is required')
            continue
        for group in list(groups):
            groups.remove(group)
        for group_name, paths in MODULES.items():
            group = ET.SubElement(groups, 'Group')
            ET.SubElement(group, 'GroupName').text = group_name
            sources = ET.SubElement(group, 'Files')
            for path in paths:
                source = ET.SubElement(sources, 'File')
                for key, value in [('FileName', Path(path).name), ('FileType', file_type(path)), ('FilePath', keil_path(path))]:
                    ET.SubElement(source, key).text = value
        target.find('TargetOption/TargetArmAds/Cads/VariousControls/Define').text = 'USE_HAL_DRIVER,STM32F103xB'
        target.find('TargetOption/TargetArmAds/Cads/VariousControls/IncludePath').text = ';'.join(map(keil_path, INCLUDES))
        target.find('TargetOption/TargetArmAds/ArmAdsMisc/useUlib').text = '1'
        target.find('TargetOption/TargetArmAds/Cads/Optim').text = '4'
        target.find('TargetOption/TargetArmAds/ArmAdsMisc/uLtcg').text = '0'
        target.find('TargetOption/TargetArmAds/Cads/VariousControls/MiscControls').text = '--no-multibyte-chars'
        common = target.find('TargetOption/TargetCommonOption')
        common.find('OutputDirectory').text = keil_path(f'Output/{name}/Objects') + chr(92)
        common.find('ListingPath').text = keil_path(f'Output/{name}/Listings') + chr(92)
    if not check:
        ET.indent(tree, space='  ')
        tree.write(PROJECT, encoding='utf-8', xml_declaration=True)
    options_path = PROJECT.with_suffix('.uvoptx')
    options = ET.parse(options_path)
    option_root = options.getroot()
    if not check:
        for target in list(option_root.findall('Target')):
            if target.findtext('TargetName') != 'Release':
                option_root.remove(target)
        release = option_root.find('Target')
        if release is not None:
            release.find('TargetOption/OPTFL/IsCurrentTarget').text = '1'
    option_targets = option_root.findall('Target')
    if [target.findtext('TargetName') for target in option_targets] != ['Release']:
        raise RuntimeError('Expected exactly one Release target in uVision options')
    if option_targets[0].findtext('TargetOption/OPTFL/IsCurrentTarget') != '1':
        raise RuntimeError('Release must be the active uVision target')
    if check:
        groups = option_root.findall('Group')
        expected = [(name, [(Path(path).name, file_type(path), keil_path(path)) for path in paths])
                    for name, paths in MODULES.items()]
        actual = [(group.findtext('GroupName'), [
            (source.findtext('FilenameWithoutPath'), source.findtext('FileType'), source.findtext('PathWithFileName'))
            for source in group.findall('File')]) for group in groups]
        if actual != expected:
            raise RuntimeError('uVision UI groups do not match the architecture manifest')
    else:
        previous = option_root.findall('Group')
        insert_at = list(option_root).index(previous[0]) if previous else len(option_root)
        for group in previous:
            option_root.remove(group)
        number = 0
        for index, (name, paths) in enumerate(MODULES.items(), 1):
            group = ET.Element('Group')
            for key, value in [('GroupName', name), ('tvExp', str(int(index <= 3))), ('tvExpOptDlg', '0'), ('cbSel', '0'), ('RteFlg', '0')]:
                ET.SubElement(group, key).text = value
            for path in paths:
                number += 1
                source = ET.SubElement(group, 'File')
                for key, value in [('GroupNumber', str(index)), ('FileNumber', str(number)),
                                   ('FileType', file_type(path)), ('tvExp', '0'), ('tvExpOptDlg', '0'),
                                   ('bDave2', '0'), ('PathWithFileName', keil_path(path)),
                                   ('FilenameWithoutPath', Path(path).name), ('RteFlg', '0'), ('bShared', '0')]:
                    ET.SubElement(source, key).text = value
            option_root.insert(insert_at + index - 1, group)
        ET.indent(options, space='  ')
        options.write(options_path, encoding='utf-8', xml_declaration=True)
    print(('Checked' if check else 'Registered') + ': Release; ' + ', '.join(MODULES))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true', help='Check without modifying the project')
    sync_project(parser.parse_args().check)

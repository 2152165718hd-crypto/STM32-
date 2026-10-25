"""Read service-owned state through SWD using the AXF matching the flashed firmware."""
import argparse
import json
import re
import struct
import subprocess
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SRAM_START, SRAM_SIZE = 0x20000000, 20480
# ARMCC 5 layouts. --check-layout checks these against the linked AXF without
# connecting to hardware; Tests/test_board_state.py tests the binary decoder.
LAYOUT = {
    'App_RuntimeStats': 12, 'sensor_snapshot': 56,
    'aht30_diag': 8, 'bmp280_diag': 8, 'dc01_diag': 16, 'mq135_errors': 4,
    'at24c256_diag': 8, 'pcf8563_diag': 8,
    'time_status': 8, 'time_date': 8, 'actuator_state': 3,
    'storage_status': 32, 'cloud_status': 32, 'alarm': 23, 'config': 52,
}


def run(arguments):
    result = subprocess.run(arguments, capture_output=True, timeout=20,
                            creationflags=subprocess.CREATE_NO_WINDOW)
    if result.returncode:
        raise RuntimeError((result.stdout + result.stderr)[:1200].decode(errors='replace'))


def parse_symbols(text):
    symbols = {}
    pattern = r'^\s*\d+\s+(\S+)\s+(0x[0-9a-fA-F]+)\s+\S+\s+\d+\s+Data\s+\S+\s+(0x[0-9a-fA-F]+)'
    for match in re.finditer(pattern, text, re.M):
        symbols.setdefault(match[1], []).append((int(match[2], 16), int(match[3], 16)))
    return symbols


def locate(symbols, name, size):
    matches = [(address, length) for address, length in symbols.get(name, []) if size == length]
    if len(matches) != 1:
        raise RuntimeError(f'Missing/ambiguous symbol: {name}, size={size}')
    address, length = matches[0]
    offset = address - SRAM_START
    if offset < 0 or offset + length > SRAM_SIZE:
        raise RuntimeError(f'Symbol outside SRAM: {name}')
    return offset, length


def check_layout(symbols):
    for name, size in LAYOUT.items():
        locate(symbols, name, size)


def decode_state(symbols, memory, target):
    if len(memory) != SRAM_SIZE:
        raise RuntimeError('Incomplete SRAM snapshot')
    check_layout(symbols)

    def data(name):
        offset, length = locate(symbols, name, LAYOUT[name])
        return memory[offset:offset + length]

    result = {'target': target, 'captured_unix': int(time.time())}
    numeric = ('uwTick', 'esp_initialized', 'conn_state', 'at_waiting', 'send_state',
               'wifi_connected', 'tcp_connected', 'last_reconnect_tick', 'uart_tx_done',
               'dashboard', 'data_page', 'carousel', 'last_operation', 'last_flip', 'revision')
    result['variables'] = {}
    for name in numeric:
        matches = symbols.get(name, [])
        if len(matches) == 1 and matches[0][1] in (1, 2, 4):
            offset, length = locate(symbols, name, matches[0][1])
            result['variables'][name] = int.from_bytes(memory[offset:offset + length], 'little')
    loops, max_loop, stack_free = struct.unpack_from('<IIH', data('App_RuntimeStats'))
    result['runtime'] = {'loops': loops, 'max_loop_ms': max_loop,
                         'stack_free_min': stack_free, 'stack_size': 2048}
    sample = data('sensor_snapshot')
    result['sensors'] = dict(zip(('temperature_centi', 'humidity_centi', 'particle_ugm3',
                                  'pressure_pa', 'gas_index_centi'), struct.unpack_from('<5i', sample)))
    result['sensors'].update(updated_ms=list(struct.unpack_from('<5I', sample, 20)),
                             sequence=struct.unpack_from('<I', sample, 40)[0],
                             utc_seconds=struct.unpack_from('<I', sample, 44)[0],
                             adc_raw=struct.unpack_from('<H', sample, 48)[0],
                             gas_ao_mv=struct.unpack_from('<H', sample, 50)[0],
                             valid_mask=sample[52], rtc_valid=sample[53])
    aht, bmp, dc = data('aht30_diag'), data('bmp280_diag'), data('dc01_diag')
    rtc, ee = data('pcf8563_diag'), data('at24c256_diag')
    result['diagnostics'] = {
        'aht_errors': struct.unpack_from('<I', aht)[0], 'aht_status': aht[4],
        'bmp_errors': struct.unpack_from('<I', bmp)[0], 'bmp_address': bmp[4],
        'dc_frames': struct.unpack_from('<I', dc)[0], 'dc_errors': struct.unpack_from('<I', dc, 4)[0],
        'dc_overruns': struct.unpack_from('<I', dc, 8)[0], 'dc_last_frame': dc[12:16].hex(),
        'adc_errors': struct.unpack_from('<I', data('mq135_errors'))[0],
        'rtc_errors': struct.unpack_from('<I', rtc)[0], 'rtc_present': rtc[4],
        'rtc_low_voltage': rtc[5], 'rtc_stopped': rtc[6],
        'ee_errors': struct.unpack_from('<I', ee)[0], 'ee_present': ee[4],
    }
    clock, date = data('time_status'), data('time_date')
    result['time'] = {'utc_seconds': struct.unpack_from('<I', clock)[0], 'valid': clock[4],
                      'year': struct.unpack_from('<H', date)[0]}
    result['time'].update(zip(('month', 'day', 'hour', 'minute', 'second', 'weekday'), date[2:8]))
    result['actuators'] = dict(zip(('fan', 'buzzer', 'leds'), data('actuator_state')))
    cloud = data('cloud_status')
    result['cloud'] = dict(zip(('sent', 'accepted', 'failed', 'dropped', 'reply_code'),
                                struct.unpack_from('<5I', cloud)))
    result['cloud'].update(zip(('configured', 'wifi_connected', 'mqtt_connected', 'state',
                               'error', 'credentials_ready'), cloud[20:26]))
    result['cloud']['esp_diagnostic'] = struct.unpack_from('<I', cloud, 28)[0]
    storage = data('storage_status')
    result['storage'] = {'count': struct.unpack_from('<H', storage)[0]}
    result['storage'].update(zip(('ready', 'online', 'pending', 'clearing', 'history_ready'), storage[2:7]))
    result['storage'].update(zip(('errors', 'dropped', 'first_utc', 'last_utc',
                                  'config_sequence', 'history_sequence'),
                                 struct.unpack_from('<6I', storage, 8)))
    result['alarm'] = dict(zip(('mask', 'high_mask', 'max_level', 'muted', 'notify',
                                'fan_forced', 'changed', 'event'), data('alarm')[15:23]))
    config = data('config')
    result['config'] = {'limits_fixed': list(struct.unpack_from('<10i', config)),
                        'sample_seconds': struct.unpack_from('<H', config, 40)[0],
                        'record_seconds': struct.unpack_from('<H', config, 42)[0],
                        'report_seconds': struct.unpack_from('<H', config, 44)[0],
                        'display_manual': config[46], 'fan_manual': config[47],
                        'fan_on': config[48], 'buzzer_on': config[49]}
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--name', default='board-state')
    parser.add_argument('--check-layout', action='store_true', help='Validate AXF symbols without accessing the board')
    parser.add_argument('--probe', default='52FF6D064985565331090387')
    parser.add_argument('--stlink', default=r'D:\Program Files (x86)\STMicroelectronics\STM32 ST-LINK Utility\ST-LINK Utility\ST-LINK_CLI.exe')
    parser.add_argument('--fromelf', default=r'D:\Program Files (x86)\KEIL\MDK\ARM\ARMCC\bin\fromelf.exe')
    args = parser.parse_args()
    if not re.fullmatch(r'[\w-]+', args.name):
        parser.error('name must be a filename without directory components')
    output = ROOT / 'Output/Release'
    symbols_path = output / 'symbols.txt'
    run([args.fromelf, '--text', '-s', '--output', str(symbols_path), str(output / 'Objects/Project.axf')])
    symbols = parse_symbols(symbols_path.read_text(errors='replace'))
    check_layout(symbols)
    if args.check_layout:
        print(f'PASS Release: {len(LAYOUT)} service/runtime symbol layouts; no hardware access')
        return
    raw = output / f'sram-{time.time_ns()}.bin'
    try:
        run([args.stlink, '-c', 'SN=' + args.probe, 'SWD', 'HOTPLUG', '-Dump',
             hex(SRAM_START), hex(SRAM_SIZE), str(raw)])
        memory = raw.read_bytes()
    finally:
        # Network buffers can contain credentials; retain only decoded business values.
        raw.unlink(missing_ok=True)
    result = decode_state(symbols, memory, 'Release')
    text = json.dumps(result, ensure_ascii=False, indent=2)
    (output / (args.name + '.json')).write_text(text + '\n', encoding='utf-8')
    print(text)


if __name__ == '__main__':
    main()

"""Decode a synthetic SRAM snapshot; never connect to ST-Link."""
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'Tools'))
from read_board_state import LAYOUT, SRAM_SIZE, SRAM_START, check_layout, decode_state, parse_symbols


class BoardStateTests(unittest.TestCase):
    def setUp(self):
        self.memory = bytearray(SRAM_SIZE)
        self.symbols, self.offsets = {}, {}
        offset = 0
        for name, size in LAYOUT.items():
            offset = (offset + 3) & ~3
            self.offsets[name] = offset
            self.symbols[name] = [(SRAM_START + offset, size)]
            offset += size

    def pack(self, name, fmt, *values):
        struct.pack_into(fmt, self.memory, self.offsets[name], *values)

    def test_service_snapshot(self):
        self.pack('App_RuntimeStats', '<IIH', 100, 3, 1100)
        self.pack('sensor_snapshot', '<5i5IIIHHBB', -123, 5010, 23, 101325, 6000,
                  1, 2, 3, 4, 5, 99, 1791510000, 2234, 2700, 31, 1)
        self.pack('aht30_diag', '<IB', 11, 0x18)
        self.pack('bmp280_diag', '<IB', 22, 0x77)
        self.pack('dc01_diag', '<III4B', 33, 44, 55, 0xA5, 0, 23, 0xBC)
        self.pack('mq135_errors', '<I', 66)
        self.pack('pcf8563_diag', '<I3B', 77, 1, 1, 0)
        self.pack('at24c256_diag', '<IB', 88, 1)
        self.pack('time_status', '<IB', 1791510000, 1)
        self.pack('time_date', '<H6B', 2026, 10, 9, 12, 0, 1, 5)
        self.pack('actuator_state', '<3B', 1, 0, 8)
        self.pack('storage_status', '<H5Bx6I', 992, 1, 1, 0, 0, 1, 2, 3, 4, 5, 6, 7)
        self.pack('cloud_status', '<5I6B2xI', 10, 9, 1, 0, 200, 1, 1, 1, 5, 0, 1, 0x12345678)
        self.pack('config', '<10i3H4B', *range(10), 2, 60, 5, 0, 1, 1, 0)
        alarm_offset = self.offsets['alarm']
        self.memory[alarm_offset + 15:alarm_offset + 23] = bytes((4, 4, 2, 1, 0, 1, 1, 2))
        result = decode_state(self.symbols, self.memory, 'Release')
        self.assertEqual(result['runtime']['stack_free_min'], 1100)
        self.assertEqual(result['sensors']['temperature_centi'], -123)
        self.assertEqual(result['sensors']['updated_ms'], [1, 2, 3, 4, 5])
        self.assertEqual(result['sensors']['sequence'], 99)
        self.assertEqual(result['sensors']['gas_ao_mv'], 2700)
        self.assertEqual(result['diagnostics']['dc_overruns'], 55)
        self.assertEqual(result['diagnostics']['adc_errors'], 66)
        self.assertEqual(result['diagnostics']['ee_errors'], 88)
        self.assertEqual(result['diagnostics']['bmp_address'], 0x77)
        self.assertEqual(result['diagnostics']['rtc_low_voltage'], 1)
        self.assertEqual(result['time']['year'], 2026)
        self.assertEqual(result['actuators'], {'fan': 1, 'buzzer': 0, 'leds': 8})
        self.assertEqual(result['cloud']['esp_diagnostic'], 0x12345678)
        self.assertEqual(result['cloud']['credentials_ready'], 1)
        self.assertEqual(result['storage']['history_sequence'], 7)
        self.assertEqual(result['alarm']['fan_forced'], 1)
        self.assertEqual(result['config']['limits_fixed'], list(range(10)))
        self.assertEqual(result['config']['fan_on'], 1)

    def test_reject_stale_or_ambiguous_symbols(self):
        self.symbols['snapshot'] = self.symbols.pop('sensor_snapshot')
        with self.assertRaisesRegex(RuntimeError, 'sensor_snapshot'):
            check_layout(self.symbols)
        self.symbols['sensor_snapshot'] = self.symbols['snapshot'] * 2
        with self.assertRaisesRegex(RuntimeError, 'ambiguous'):
            check_layout(self.symbols)

    def test_reject_invalid_memory(self):
        with self.assertRaisesRegex(RuntimeError, 'Incomplete'):
            decode_state(self.symbols, bytes(100), 'Release')
        self.symbols['config'] = [(SRAM_START + SRAM_SIZE - 4, 52)]
        with self.assertRaisesRegex(RuntimeError, 'outside SRAM'):
            check_layout(self.symbols)

    def test_fromelf_parser(self):
        symbols = parse_symbols('  123 sensor_snapshot 0x20000100 Lc 0 Data RW 0x38\n'
                                '  124 config 0x20000200 Lc 0 Data RW 0x34\n')
        self.assertEqual(symbols['sensor_snapshot'], [(SRAM_START + 256, 56)])
        self.assertEqual(symbols['config'], [(SRAM_START + 512, 52)])


if __name__ == '__main__':
    unittest.main()

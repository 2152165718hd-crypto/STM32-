"""Export or embed a phone connection profile; never print authorization values."""
from pathlib import Path
from urllib.parse import parse_qs
import argparse
import configparser
import json
import re
import time

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--parameters', type=Path, default=root.parent / '云平台参数')
parser.add_argument('--output', type=Path)
parser.add_argument('--embed', action='store_true', help='Generate the private asset included in the APK')
args = parser.parse_args()
if args.output is None:
    args.output = (root / '.private' / 'embedded' / 'onenet-connection.json' if args.embed
                   else root / 'delivery' / 'private' / 'OneNET连接配置.json')
log = (args.parameters / 'Token.log').read_text(encoding='utf-8-sig')
match = re.search(r'version=(?:2018-10-31|2022-05-01)&res=[^\s]+', log)
if not match:
    raise SystemExit('未找到有效 Token')
token = match.group(0)
parts = parse_qs(token)
resource = parts.get('res', [''])[0]
device = re.fullmatch(r'products/([^/]+)/devices/([^/]+)', resource)
if not device:
    raise SystemExit('参数不是设备级连接配置，请在 App 内手动填写')
if int(parts.get('et', ['0'])[0]) <= time.time():
    raise SystemExit('Token 已过期，请先更新云平台参数')
if parts.get('method', [''])[0] not in {'md5', 'sha1', 'sha256'} or not parts.get('sign', [''])[0]:
    raise SystemExit('Token 签名信息不完整')
config = configparser.ConfigParser(interpolation=None)
config.read(args.parameters / 'config.ini', encoding='utf-8-sig')
if config.has_section('info') and config['info']['res'].strip() != resource:
    raise SystemExit('config.ini 与 Token.log 的产品/设备不一致')
profile = dict(version=1, product_id=device[1], device_name=device[2], authorization=token)
args.output.parent.mkdir(parents=True, exist_ok=True)
args.output.write_text(json.dumps(profile, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
print(f'{"APK 内置参数" if args.embed else "私有连接配置"}已生成：{args.output}（凭据未显示）')

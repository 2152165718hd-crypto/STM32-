"""Package public sources without local credentials, signing keys or build caches."""
from pathlib import Path
import hashlib
import json
import re
import zipfile

root = Path(__file__).resolve().parents[1]
delivery = root / 'delivery'
delivery.mkdir(parents=True, exist_ok=True)
version = re.search(r'versionName\s*=\s*"([^"]+)"', (root / 'app/build.gradle.kts').read_text(encoding='utf-8'))[1]
archive = delivery / f'environment-monitor-{version}-source.zip'
top_files = {'.gitignore', 'README.md', 'build.gradle.kts', 'settings.gradle.kts',
             'gradle.properties', 'gradlew', 'gradlew.bat'}
top_dirs = {'app', 'docs', 'Tools', 'gradle'}
excluded = {'.private', '.gradle', '.kotlin', 'build', '__pycache__'}
def allowed(path):
    relative = path.relative_to(root)
    parts = relative.parts
    public_evidence = (len(parts) >= 3 and parts[:2] in {('delivery', 'screenshots'), ('delivery', 'test-results')})
    return parts[0] in top_dirs or relative.as_posix() in top_files or public_evidence or relative.as_posix() == 'delivery/apk-signature.txt'

files = [p for p in root.rglob('*') if p.is_file()
         and allowed(p)
         and not (set(p.relative_to(root).parts) & excluded)
         and p.name != 'local.properties'
         and p.suffix.lower() not in {'.log', '.jks', '.keystore', '.pyc'}]

# Validate the export in memory; never print secret values.
secrets = []
for profile in (delivery / 'private/OneNET连接配置.json', root / '.private/embedded/onenet-connection.json'):
    if profile.exists():
        token = json.loads(profile.read_text(encoding='utf-8-sig')).get('authorization', '')
        if token:
            secrets.append(token.encode('utf-8'))
signing = root / '.private/signing.properties'
if signing.exists():
    for line in signing.read_text(encoding='ascii').splitlines():
        if line.startswith(('storePassword=', 'keyPassword=')):
            secrets.append(line.partition('=')[2].encode('utf-8'))
for path in files:
    data = path.read_bytes()
    if any(secret and secret in data for secret in secrets):
        raise RuntimeError('Public source contains private material: ' + str(path.relative_to(root)))

with zipfile.ZipFile(archive, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as output:
    for path in sorted(files):
        output.write(path, 'AndroidApp/' + path.relative_to(root).as_posix())
with zipfile.ZipFile(archive) as check:
    if check.testzip():
        raise RuntimeError('Source ZIP integrity check failed')

checksums = []
for path in [delivery / f'environment-monitor-{version}.apk', archive]:
    checksums.append(hashlib.sha256(path.read_bytes()).hexdigest() + '  ' + path.name)
(delivery / 'SHA256SUMS.txt').write_text('\n'.join(checksums) + '\n', encoding='ascii')
print('Public source ZIP:', archive)
print('Source files:', len(files))
print('Private material excluded; archive integrity checked.')

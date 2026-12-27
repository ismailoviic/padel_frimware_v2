"""Run after Arduino compilation with the ota branch checked out at channel/."""
from pathlib import Path
import hashlib
import re

def publish():
    build = int(re.search(r'^#define RJ2_BUILD (\d+)$', Path('Padel_RJ2/Version.h').read_text(), re.M)[1])
    manifest = Path('channel/manifest.txt')
    if not 1 <= build <= 2147483647:
        raise ValueError('Invalid version')
    if manifest.exists() and int(manifest.read_text().split()[1]) >= build:
        print("No version increase. Keeping existing OTA channel.")
        return
    app = Path('build/Padel_RJ2.ino.bin').read_bytes()
    if len(app) < 100000 or len(app) > 0x1e0000 or app[0] != 0xe9 or app[12:14] != bytes(2):
        raise ValueError('Expected classic ESP32 application image fitting an OTA slot')
    digest = hashlib.sha256(app).hexdigest()
    manifest.parent.mkdir(exist_ok=True)
    (manifest.parent / (digest + '.bin')).write_bytes(app)
    manifest.write_text(f'RJ2 {build} {len(app)} {digest}\n')
    print(manifest.read_text())

if __name__ == '__main__':
    publish()

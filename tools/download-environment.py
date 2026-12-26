"""Fetch the fixed Windows CMake and OpenCV source into project-private .local."""
import hashlib
import json
from pathlib import Path
import urllib.request
import zipfile

project = Path(__file__).resolve().parent.parent
lock = json.loads((project / 'tools/environment-windows-lock.json').read_text(encoding='utf-8'))
local = project / '.local'
downloads = local / 'downloads'
downloads.mkdir(parents=True, exist_ok=True)
for entry in lock['downloads']:
    path = downloads / entry['name']
    if not path.exists():
        partial = path.with_suffix(path.suffix + '.part')
        urllib.request.urlretrieve(entry['url'], partial)
        if hashlib.sha256(partial.read_bytes()).hexdigest() != entry['sha256']:
            raise RuntimeError('Download checksum mismatch: ' + entry['name'])
        partial.replace(path)
    if hashlib.sha256(path.read_bytes()).hexdigest() != entry['sha256']:
        raise RuntimeError('Cached archive checksum mismatch: ' + entry['name'])
    destination = local / ('opencv-4.10.0' if entry['name'].startswith('opencv') else 'cmake-3.28.6-windows-x86_64')
    if destination.exists():
        print('Already extracted: ' + destination.name)
        continue
    with zipfile.ZipFile(path) as archive:
        for member in archive.infolist():
            target = (local / member.filename).resolve()
            if not target.is_relative_to(local.resolve()):
                raise RuntimeError('Unsafe archive entry')
        archive.extractall(local)
    print('Extracted: ' + destination.name)

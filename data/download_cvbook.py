"""Acquire exactly the photographs pinned in cvbook/manifest.json (stdlib only)."""
import concurrent.futures
import hashlib
import json
from pathlib import Path
import urllib.request


def main():
    root = Path(__file__).resolve().parent / 'cvbook'
    manifest = json.loads((root / 'manifest.json').read_text(encoding='utf-8'))

    def acquire(entry):
        path = (root / entry['file']).resolve()
        if not path.is_relative_to(root.resolve()):
            raise ValueError('Manifest path escapes data directory')
        if path.exists():
            if hashlib.sha256(path.read_bytes()).hexdigest() != entry['sha256']:
                raise ValueError('Existing image differs; refusing to overwrite: ' + entry['file'])
            return
        path.parent.mkdir(parents=True, exist_ok=True)
        partial = path.with_suffix(path.suffix + '.part')
        try:
            with urllib.request.urlopen(entry['source_url'], timeout=45) as response:
                content = response.read()
            if len(content) != entry['bytes'] or hashlib.sha256(content).hexdigest() != entry['sha256']:
                raise ValueError('Upstream image changed: ' + entry['file'])
            partial.write_bytes(content)
            partial.replace(path)
        finally:
            if partial.exists():
                partial.unlink()

    with concurrent.futures.ThreadPoolExecutor(max_workers=6) as executor:
        list(executor.map(acquire, manifest['files']))
    print(f"Verified/downloaded {len(manifest['files'])} original images")


if __name__ == '__main__':
    main()

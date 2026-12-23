"""Read-only pre-upload audit of the files Git would include; standard library only."""
from pathlib import Path
import json
import re
import subprocess
import sys


def main():
    root = Path(__file__).resolve().parent.parent
    command = ['git', '-c', 'safe.directory=' + root.as_posix(), '-C', str(root)]
    result = subprocess.run(command + ['ls-files', '-z', '--cached', '--others', '--exclude-standard'],
                            check=True, capture_output=True)
    files = sorted(set(result.stdout.decode('utf-8').split('\0')) - {''})
    # Unstaged deletions are absent from the working tree and will not be uploaded
    # once staged. Report them separately rather than treating a rename as corruption.
    deleted = [name for name in files if not (root / name).is_file()]
    files = [name for name in files if (root / name).is_file()]
    issues = []
    total = 0
    for name in files:
        path = root / name
        if not path.is_file():
            issues.append('Tracked/missing file: ' + name)
            continue
        total += path.stat().st_size
        if (any(part in {'.git', '.local', 'build', '.vs', '__pycache__'} for part in path.relative_to(root).parts)
                or path.suffix.lower() in {'.exe', '.dll', '.lib', '.obj', '.pdb', '.zip', '.7z', '.log', '.part'}
                or path.stat().st_size > 1_000_000):
            issues.append('Generated/binary/large file in upload: ' + name)
        if name.startswith('data/cvbook/') and path.suffix.lower() in {'.png', '.jpg'}:
            issues.append('Upstream image in upload: ' + name)
        if path.suffix == '.md':
            for target in re.findall(r'\[[^\]]*\]\(([^)]+)\)', path.read_text(encoding='utf-8')):
                if target.startswith(('https:', 'http:', '#')):
                    continue
                if not (path.parent / target.split('#')[0]).exists():
                    issues.append('Broken Markdown link: ' + name + ' -> ' + target)
    # Validate the current dependency lock and experiment manifest.
    for name in ['docs/environment-windows-lock.json', 'data/normal-validation-v1.json']:
        json.loads((root / name).read_text(encoding='utf-8'))
    subprocess.run(command + ['diff', '--check'], check=True)
    print(f'Git upload candidates: {len(files)} files, {total} bytes')
    if deleted:
        print(f'Pending deletions to review/stage: {len(deleted)}')
    for issue in issues:
        print('FAIL: ' + issue)
    print('PASS' if not issues else 'FAIL')
    return 1 if issues else 0


if __name__ == '__main__':
    sys.exit(main())

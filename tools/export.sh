#!/usr/bin/env bash
# export.sh <built-world-dir> <static-destination> — stage compiled browser files, not the source tree.
set -euo pipefail
if [[ $# != 2 ]]; then echo 'usage: export.sh <built-world-dir> <static-destination>' >&2; exit 2; fi
python3 - "$1" "$2" <<'PY'
import hashlib
import json
from pathlib import Path
import shutil
import sys
import tempfile

world, dest = (Path(arg).resolve() for arg in sys.argv[1:])
source = world / '.build/web'
try:
    html = (source / 'index.html').read_text(encoding='utf-8')
    start = html.index('window.DessendreBundle = ') + len('window.DessendreBundle = ')
    bundle, _ = json.JSONDecoder().raw_decode(html[start:])
    dest.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=dest) as stage_path:
        stage = Path(stage_path)
        for path, version in bundle['versions'].items():
            output = stage / path
            output.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source / path, output)
            with output.open('rb') as data:
                if hashlib.file_digest(data, 'sha256').hexdigest()[:16] != version:
                    sys.exit(f'{path}: different build than index.html; rebuild before exporting')
        (stage / 'index.html').write_text(html, encoding='utf-8')
        for path in [*bundle['versions'], 'index.html']:
            output = dest / path
            output.parent.mkdir(parents=True, exist_ok=True)
            (stage / path).replace(output)
except (OSError, KeyError, ValueError) as error:
    sys.exit(f'export: {error}')
print(f'exported {source} → {dest}')
PY

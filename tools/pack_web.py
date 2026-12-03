#!/usr/bin/env python3
"""Stage the boot filesystem, optional house furniture pack, and public web assets."""
import argparse
import errno
import fnmatch
import hashlib
import json
import os
from pathlib import Path
import shutil

import yaml


def stage(world, out):
    cfg = yaml.safe_load((world / 'world.yaml').read_text(encoding='utf-8'))
    loading = cfg.get('loading', {})
    entry = loading.get('entry', False)
    camp = loading.get('campModels')
    direct_rules = loading.get('direct', [])
    if (not isinstance(entry, bool) or (camp is not None and
            (not isinstance(camp, list) or any(not isinstance(p, str) for p in camp))) or
            not isinstance(direct_rules, list) or any(not isinstance(p, str) for p in direct_rules)):
        raise ValueError('loading expects entry (boolean), campModels (list), and direct (list of globs)')
    preload = out.parent / 'preload'
    for tree in (preload, out):
        if tree.exists():
            shutil.rmtree(tree)
        tree.mkdir(parents=True)
    interior, direct, found_camp = [], [], set()
    roots = ((world / 'assets', 'assets'), (world / 'content', 'content'))
    with (out / 'interior.data').open('wb') as pack:
        for root, prefix in roots:
            for file in sorted(root.rglob('*')):
                rel = Path(prefix) / file.relative_to(root)
                if not file.is_file() or any(part.startswith('.') for part in rel.parts):
                    continue
                name = rel.as_posix()
                deliver_direct = any(fnmatch.fnmatchcase(name, rule) for rule in direct_rules)
                model = rel.parts[2] if len(rel.parts) > 3 and rel.parts[:2] == ('assets', 'models') else None
                if model and camp is not None and model not in camp:
                    length = file.stat().st_size
                    with file.open('rb') as src:
                        shutil.copyfileobj(src, pack)
                    interior.append(['/' + name, length])
                else:
                    if model:
                        found_camp.add(model)
                    dest = (out / 'world-assets' if deliver_direct else preload) / rel
                    dest.parent.mkdir(parents=True, exist_ok=True)
                    try:
                        os.link(file, dest)
                    except OSError as error:
                        if error.errno != errno.EXDEV:
                            raise
                        shutil.copyfile(file, dest)
                    if deliver_direct:
                        direct.append('/' + name)
    if camp is not None and set(camp) - found_camp:
        raise ValueError('missing camp models: ' + ', '.join(sorted(set(camp) - found_camp)))
    if interior:
        (preload / 'assets/interior.pending').touch()
    else:
        (out / 'interior.data').unlink()
    (out.parent / 'bundle.json').write_text(json.dumps({'entry': entry, 'interior': interior, 'direct': direct}), encoding='utf-8')


def finish(world, out):
    manifest = json.loads((out.parent / 'bundle.json').read_text(encoding='utf-8'))
    files = {}
    for file in sorted(out.rglob('*')):
        if file.is_file():
            with file.open('rb') as src:
                files[file.relative_to(out).as_posix()] = hashlib.file_digest(src, 'sha256').hexdigest()[:16]
    manifest['versions'] = files
    html = (world / '.build/shell.html').read_text(encoding='utf-8')
    key = '__DESSENDRE_BUNDLE__'
    if html.count(key) != 1 or html.count('{{{ SCRIPT }}}') != 1:
        raise ValueError('shell must include CONFIG and SCRIPT once')
    html = html.replace(key, json.dumps(manifest, ensure_ascii=False, separators=(',', ':')).replace('<', r'\u003c'))
    script = '' if manifest['entry'] else (
        f'<script defer src="index.js?v={files["index.js"]}" onerror="JBridge.worldUnavailable()"></script>')
    (out / 'index.html').write_text(html.replace('{{{ SCRIPT }}}', script), encoding='utf-8')
    print(f'Camp boot: {(out / "index.data").stat().st_size / 2**20:.1f} MiB; '
          f'interior: {sum(n for _, n in manifest["interior"]) / 2**20:.1f} MiB; '
          f'{len(manifest["direct"])} individually loaded assets')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('phase', choices=('stage', 'finish'))
    parser.add_argument('world', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    if args.phase == 'stage':
        stage(args.world, args.output)
    else:
        finish(args.world, args.output)


if __name__ == '__main__':
    main()

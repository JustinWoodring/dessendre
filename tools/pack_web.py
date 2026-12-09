#!/usr/bin/env python3
"""Stage the boot filesystem, optional deferred asset pack, and public web assets."""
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
    boot_models = loading.get('bootModels')
    direct_rules = loading.get('direct', [])
    deferred_rules = loading.get('deferred', [])
    if (not isinstance(entry, bool) or (boot_models is not None and
            (not isinstance(boot_models, list) or any(not isinstance(p, str) for p in boot_models))) or
            not isinstance(direct_rules, list) or any(not isinstance(p, str) for p in direct_rules) or
            not isinstance(deferred_rules, list) or any(not isinstance(p, str) for p in deferred_rules)):
        raise ValueError('loading expects entry (boolean), bootModels (list), direct (list of globs), '
                         'and deferred (list of globs)')
    preload = out.parent / 'preload'
    for tree in (preload, out):
        if tree.exists():
            shutil.rmtree(tree)
        tree.mkdir(parents=True)
    deferred, direct, found_boot = [], [], set()
    matched_deferred = set()
    roots = ((world / 'assets', 'assets'), (world / 'content', 'content'))
    with (out / 'deferred.data').open('wb') as pack:
        for root, prefix in roots:
            for file in sorted(root.rglob('*')):
                rel = Path(prefix) / file.relative_to(root)
                if not file.is_file() or any(part.startswith('.') for part in rel.parts):
                    continue
                name = rel.as_posix()
                deliver_direct = any(fnmatch.fnmatchcase(name, rule) for rule in direct_rules)
                deferred_rule = next((rule for rule in deferred_rules if fnmatch.fnmatchcase(name, rule)), None)
                model = rel.parts[2] if len(rel.parts) > 3 and rel.parts[:2] == ('assets', 'models') else None
                # a listed boot model always boots, even when a deferred glob matches it
                deferred_model = bool(model) and boot_models is not None and model not in boot_models
                boot_model = bool(model) and boot_models is not None
                if deferred_model or (deferred_rule and not boot_model):
                    length = file.stat().st_size
                    with file.open('rb') as src:
                        shutil.copyfileobj(src, pack)
                    deferred.append(['/' + name, length])
                    if deferred_rule:
                        matched_deferred.add(deferred_rule)
                else:
                    if model:
                        found_boot.add(model)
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
    if boot_models is not None and set(boot_models) - found_boot:
        raise ValueError('missing boot models: ' + ', '.join(sorted(set(boot_models) - found_boot)))
    unmatched_deferred = sorted(rule for rule in deferred_rules if rule not in matched_deferred)
    if unmatched_deferred:
        raise ValueError('deferred globs matched nothing: ' + ', '.join(unmatched_deferred))
    if deferred:
        (preload / 'assets/deferred.pending').touch()
    else:
        (out / 'deferred.data').unlink()
    (out.parent / 'bundle.json').write_text(json.dumps({'entry': entry, 'deferred': deferred,
        'direct': direct, 'deferredAssets': bool(deferred_rules)}), encoding='utf-8')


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
    print(f'Boot: {(out / "index.data").stat().st_size / 2**20:.1f} MiB; '
          f'deferred: {sum(n for _, n in manifest["deferred"]) / 2**20:.1f} MiB; '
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

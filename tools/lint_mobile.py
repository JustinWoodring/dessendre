#!/usr/bin/env python3
"""Mobile profile lint: does a Dessendre world's boot fit inside a phone's per-process budget?

iOS jetsams a page's renderer process when its footprint crosses a fixed per-process cap — the page
then reloads, dies again, and the visitor sees a crash loop. This check estimates that footprint
before a phone ever loads the world, and (with --live) boots it in a phone-sized browser.

Static mode (always): walks the world exactly like tools/pack_web.py stage — direct globs win, then
the deferred pack (deferred globs and non-boot models), and everything else is the boot pack — reads each
boot image's pixel dimensions (PNG IHDR, JPEG SOF, GIF, HDR) and projects the renderer's memory with
the mobile texture cap. Fails when the projection exceeds the budget or a deferred glob matched nothing.

Live mode (--live, needs aiohttp + playwright and DESSENDRE_CHROMIUM or a system Chrome/Chromium):
serves the built site (--url instead tests a deployed page), loads it with iPhone-class emulation,
taps Enter, and reports what the engine says about itself. A dead renderer under emulation fails the
check; SwiftShader renders on the CPU, so this verifies the boot path, not the phone's GPU budget.

  lint_mobile.py <world-dir> [--build DIR] [--budget-mb N] [--mobile-cap PX] [--live] [--url U] [--json]
"""
import argparse
import fnmatch
import json
import re
import struct
import sys
from pathlib import Path

import yaml


# ---------------------------------------------------------------- the pack routing, mirroring pack_web.py
def route(world, direct_rules, deferred_rules, boot_models):
    boot, deferred, direct, unmatched = [], [], [], list(deferred_rules)
    roots = ((world / 'assets', 'assets'), (world / 'content', 'content'))
    for root, prefix in roots:
        if not root.is_dir():
            continue
        for file in sorted(root.rglob('*')):
            if not file.is_file() or any(part.startswith('.') for part in file.relative_to(root).parts):
                continue
            rel = Path(prefix) / file.relative_to(root)
            name = rel.as_posix()
            size = file.stat().st_size
            if any(fnmatch.fnmatchcase(name, rule) for rule in direct_rules):
                direct.append((name, size))
                continue
            rel_parts = rel.parts
            model = rel_parts[2] if len(rel_parts) > 3 and rel_parts[:2] == ('assets', 'models') else None
            deferred_model = bool(model) and boot_models is not None and model not in boot_models
            boot_model = bool(model) and boot_models is not None
            rule = next((rule for rule in deferred_rules if fnmatch.fnmatchcase(name, rule)), None)
            if deferred_model or (rule and not boot_model):
                deferred.append((name, size))
                if rule in unmatched:
                    unmatched.remove(rule)
            else:
                boot.append((name, size))
    return boot, deferred, direct, unmatched


# ---------------------------------------------------------------- image dimensions, without decoding
def png_dims(data):
    if len(data) < 24 or data[:8] != b'\x89PNG\r\n\x1a\n' or data[12:16] != b'IHDR':
        return None
    return struct.unpack('>II', data[16:24])[::-1]


def jpeg_dims(data):
    if len(data) < 4 or data[:2] != b'\xff\xd8':
        return None
    at = 2
    while at + 9 < len(data):
        if data[at] != 0xff:
            at += 1
            continue
        marker = data[at + 1]
        if marker in (0xd8, 0x01) or 0xd0 <= marker <= 0xd7:
            at += 2
            continue
        length = struct.unpack('>H', data[at + 2:at + 4])[0]
        if 0xc0 <= marker <= 0xcf and marker not in (0xc4, 0xc8, 0xcc):
            if at + 9 > len(data):
                return None
            height, width = struct.unpack('>HH', data[at + 5:at + 9])
            return width, height
        at += 2 + length
    return None


def gif_dims(data):
    if data[:6] not in (b'GIF87a', b'GIF89a') or len(data) < 10:
        return None
    return struct.unpack('<HH', data[6:10])


def hdr_dims(data):
    found = re.search(rb'-Y (\d+) \+X (\d+)', data[:2048]) or re.search(rb'\+X (\d+) -Y (\d+)', data[:2048])
    if not found:
        return None
    a, b = int(found.group(1)), int(found.group(2))
    return (b, a) if b'-Y' in found.group(0) else (a, b)


def image_dims(path):
    try:
        data = path.open('rb').read(64 * 1024) if path.suffix.lower() != '.hdr' else path.open('rb').read(4 * 1024)
    except OSError:
        return None
    for probe in (jpeg_dims, png_dims, gif_dims, hdr_dims):
        dims = probe(data)
        if dims:
            return dims
    return None


def capped_decoded(width, height, cap, bytes_per_px=4):
    """Decoded bytes after the mobile profile's halving (they survive the heap's high-water mark)."""
    full = width * height * bytes_per_px
    longest = max(width, height)
    if cap > 0 and longest > cap:
        full = int(full * (cap / longest) ** 2)
    return full


# ---------------------------------------------------------------- the audit
def audit(world, args):
    cfg = yaml.safe_load((world / 'world.yaml').read_text(encoding='utf-8'))
    loading = cfg.get('loading', {}) if isinstance(cfg, dict) else {}
    boot_models = loading.get('bootModels')
    boot, deferred, direct, unmatched = route(world, loading.get('direct', []), loading.get('deferred', []), boot_models)

    boot_bytes = sum(size for _, size in boot)
    deferred_bytes = sum(size for _, size in deferred)
    images, decoded_sum, largest_full = [], 0, 0
    for name, size in boot:
        boot_path = world / name.lstrip('/')
        dims = image_dims(boot_path)
        if not dims:
            continue
        width, height = dims
        bytes_per_px = 12 if boot_path.suffix.lower() == '.hdr' else 4      # the HDR decodes to RGB floats
        decoded = capped_decoded(width, height, args.mobile_cap, bytes_per_px)
        decoded_sum += decoded
        largest_full = max(largest_full, width * height * bytes_per_px)
        images.append((name, width, height, decoded))

    wasm = args.wasm_initial_mb * 1024 * 1024
    loader_transient = 2 * boot_bytes                    # the chunk list plus the package buffer
    decode_transient = 2 * largest_full                  # stb's buffer plus the map copy
    total = wasm + loader_transient + decoded_sum + decode_transient
    total_with_margin = int(total * 1.15)
    budget = args.budget_mb * 1024 * 1024

    result = {
        'world': world.name,
        'boot_pack_mb': round(boot_bytes / 2**20, 1),
        'deferred_pack_mb': round(deferred_bytes / 2**20, 1),
        'direct_mb': round(sum(s for _, s in direct) / 2**20, 1),
        'decoded_after_cap_mb': round(decoded_sum / 2**20, 1),
        'projection_mb': round(total_with_margin / 2**20, 1),
        'budget_mb': args.budget_mb,
        'mobile_cap_px': args.mobile_cap,
        'largest_decoded_full_mb': round(largest_full / 2**20, 1),
        'boot_images': sorted(
            ({'file': n, 'px': f'{w}x{h}', 'decoded_kb': round(d / 1024)} for n, w, h, d in images),
            key=lambda item: -item['decoded_kb'])[:16],
        'unmatched_deferred_globs': unmatched,
        'verdict': None,
        'reasons': [],
        'warnings': [],
    }
    if unmatched:
        result['reasons'].append('deferred globs matched nothing: ' + ', '.join(unmatched))
    if boot_bytes > args.warn_pack_mb * 2**20:
        result['warnings'].append(f'boot pack is {boot_bytes / 2**20:.1f} MiB — a phone download '
                                  f'(and the loader\'s {boot_bytes / 2**20:.1f} MiB working copy) may not finish '
                                  f'(enforce with --max-pack-mb)')
    if args.max_pack_mb > 0 and boot_bytes > args.max_pack_mb * 2**20:
        result['reasons'].append(f'boot pack is {boot_bytes / 2**20:.1f} MiB, over the '
                                 f'{args.max_pack_mb:.0f} MiB limit')
    if total_with_margin > budget:
        result['reasons'].append(f'projected renderer footprint {total_with_margin / 2**20:.0f} MiB exceeds '
                                 f'the {args.budget_mb} MiB per-process budget (wasm {wasm / 2**20:.0f} + '
                                 f'loader {loader_transient / 2**20:.0f} + decoded {decoded_sum / 2**20:.0f} + '
                                 f'decode transient {decode_transient / 2**20:.0f}, ×1.15 margin)')
    result['verdict'] = 'fail' if result['reasons'] else 'pass'
    return result


def report(result):
    print(f"mobile profile — {result['world']}: {result['verdict'].upper()}")
    print(f"  boot pack {result['boot_pack_mb']} MiB · deferred pack {result['deferred_pack_mb']} MiB · "
          f"direct {result['direct_mb']} MiB")
    print(f"  decoded after the {result['mobile_cap_px']}px cap: {result['decoded_after_cap_mb']} MiB; "
          f"largest full decode {result['largest_decoded_full_mb']} MiB")
    print(f"  projected renderer footprint {result['projection_mb']} MiB against a "
          f"{result['budget_mb']} MiB per-process budget")
    for image in result['boot_images'][:8]:
        print(f"    {image['decoded_kb']:>8} KB  {image['px']:>10}  {image['file']}")
    if len(result['boot_images']) > 8:
        print(f'    … and {len(result["boot_images"]) - 8} more boot images')
    for reason in result['reasons']:
        print(f'  {reason}')
    for warning in result['warnings']:
        print(f'  warning: {warning}')


# ---------------------------------------------------------------- the live boot
def live_boot(args):
    try:
        from playwright.sync_api import sync_playwright, Error
    except ImportError:
        print('lint_mobile: --live needs the playwright package (pip install playwright aiohttp)', file=sys.stderr)
        return 2
    import http.server
    import mimetypes
    import os
    import shutil
    import socket
    import threading

    mimetypes.add_type('application/wasm', '.wasm')
    mimetypes.add_type('application/json', '.json')
    target = args.url
    server = None
    if not target:
        if not args.build.exists():
            print(f'lint_mobile: {args.build} is not built yet — run the world\'s build.sh first', file=sys.stderr)
            return 2
        handler = lambda *positional: http.server.SimpleHTTPRequestHandler(  # noqa: E731
            *positional, directory=str(args.build))
        with socket.socket() as probe:
            probe.bind(('127.0.0.1', 0))
            port = probe.getsockname()[1]
        server = http.server.ThreadingHTTPServer(('127.0.0.1', port), handler)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        target = f'http://127.0.0.1:{port}/'

    chromium = os.environ.get('DESSENDRE_CHROMIUM')
    if not chromium:
        if sys.platform == 'darwin':
            for app in ('Google Chrome', 'Chromium'):
                candidate = Path('/Applications') / f'{app}.app' / 'Contents/MacOS' / app
                if candidate.exists():
                    chromium = str(candidate)
                    break
        chromium = chromium or shutil.which('chromium') or shutil.which('chromium-browser') or shutil.which('google-chrome')

    errors, console_errors = [], []
    verdict, detail = 'fail', 'the boot did not finish'
    try:
        with sync_playwright() as playwright:
            browser = playwright.chromium.launch(executable_path=chromium, headless=True)
            context = browser.new_context(
                user_agent='Mozilla/5.0 (iPhone; CPU iPhone OS 17_5 like Mac OS X) AppleWebKit/605.1.15 '
                           '(KHTML, like Gecko) Version/17.5 Mobile/15E148 Safari/604.1',
                viewport={'width': 393, 'height': 659}, device_scale_factor=3, is_mobile=True, has_touch=True)
            page = context.new_page()
            page.on('pageerror', lambda error: errors.append(str(error)))
            page.on('console', lambda message: console_errors.append(message.text) if message.type == 'error' else None)
            page.goto(target, timeout=60_000, wait_until='load')
            try:
                page.wait_for_function('() => window.Dessendre && window.Dessendre.state.ready === true',
                                       timeout=args.timeout * 1000)
            except Error:
                boot_error = page.evaluate('() => (document.getElementById("bootError") || {}).textContent || null')
                verdict, detail = 'fail', f'the world never became ready: {boot_error or "no boot error was shown"}'
            else:
                enter = page.wait_for_selector('#enterBtn:not([disabled])', timeout=15_000)
                enter.tap()
                page.wait_for_timeout(12_000)
                state = page.evaluate('''() => ({
                    started: !!(window.Dessendre && window.Dessendre.state.started),
                    info: (window.__dessendre && window.__dessendre.info) ? window.__dessendre.info() : null,
                    jsHeap: (performance.memory && performance.memory.usedJSHeapSize) || 0,
                    bootError: (document.getElementById('bootError') || {}).textContent || null })''')
                if state['bootError']:
                    verdict, detail = 'fail', f'the world reported: {state["bootError"]}'
                elif not state['started']:
                    verdict, detail = 'fail', 'Enter was tapped but the visit never started'
                else:
                    verdict = 'pass'
                    detail = state['info'] or 'the world is running'
                    if state['jsHeap']:
                        detail += f' · JS heap {state["jsHeap"] / 2**20:.0f} MiB'
            browser.close()
    except Error as error:
        verdict, detail = 'fail', f'the renderer died under emulation (on a phone this is the jetsam class): {error}'
    finally:
        if server:
            server.shutdown()
    print(f'mobile profile — live boot of {target}: {verdict.upper()}')
    print(f'  {detail}')
    for line in (errors + console_errors)[:6]:
        print(f'  console: {line}')
    return 0 if verdict == 'pass' else 1


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('world', type=Path, help='the world directory')
    parser.add_argument('--build', type=Path, default=None, help='the built site (default: <world>/.build/web)')
    parser.add_argument('--budget-mb', type=int, default=1024, help='the per-process footprint budget in MiB')
    parser.add_argument('--mobile-cap', type=int, default=1024, help='the mobile texture cap in px (matches runtime)')
    parser.add_argument('--wasm-initial-mb', type=int, default=256, help='the wasm initial memory in MiB')
    parser.add_argument('--warn-pack-mb', type=float, default=24.0, help='boot pack size that warns about phone downloads')
    parser.add_argument('--max-pack-mb', type=float, default=0, help='boot pack size that fails the check (0 = never)')
    parser.add_argument('--live', action='store_true', help='also boot the world in a phone-sized browser')
    parser.add_argument('--url', help='boot a deployed page instead of serving --build')
    parser.add_argument('--timeout', type=int, default=90, help='seconds to wait for the world to become ready')
    parser.add_argument('--json', action='store_true', help='print the static audit as JSON')
    args = parser.parse_args()

    args.build = args.build or (args.world / '.build/web')
    result = audit(args.world, args)
    if args.json:
        print(json.dumps(result, indent=2))
    else:
        report(result)
    if result['verdict'] == 'fail':
        return 1
    if args.live or args.url:
        return live_boot(args)
    return 0


if __name__ == '__main__':
    sys.exit(main())

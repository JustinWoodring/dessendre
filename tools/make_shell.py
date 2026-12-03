#!/usr/bin/env python3
"""Inline a world's interface and configuration; pack_web.py inserts the release manifest.

  make_shell.py <world-dir> <engine-dir>        writes <world-dir>/.build/shell.html

The template is <world-dir>/src/shell.html (the hud, the menu, the boot veil, the fonts). Three placeholders are filled here:
  {{{ CONFIG }}}  a script setting window.DessendreWorld from <world-dir>/world.yaml: the id, the guide's names,
                  the voice, the rooms' ambient beds (docs/WORLD_CONTRACT.md)
  {{{ CSS }}}     engine ui/*.css then world ui/*.css, by name within each directory
  {{{ JS }}}      engine ui/*.js then world ui/*.js, by name within each directory. No extra requests.
The fourth is left for pack_web.py:
  {{{ SCRIPT }}}  the engine loader, unless entry is explicitly deferred
"""
import json, pathlib, re, sys
try:
    import yaml
except ModuleNotFoundError:
    sys.exit("Install Dessendre’s build dependencies: python3 -m pip install -r " +
             str(pathlib.Path(__file__).with_name("requirements.txt")))

def read_config(path):
    try:
        config = yaml.safe_load(path.read_text(encoding="utf-8"))
        if not isinstance(config, dict):
            raise ValueError("expected a mapping")
        if not isinstance(config.get("id"), str) or not re.fullmatch(r"[a-z0-9][a-z0-9-]*", config["id"]):
            raise ValueError("id must contain lowercase letters, digits, or dashes, and start with a letter or digit")
        for key in ("guide", "voice", "audio"):
            if key in config and not isinstance(config[key], dict):
                raise ValueError(f"{key} must be a mapping")
        # Escape HTML's script terminator even when it appears in quoted YAML.
        return json.dumps(config, ensure_ascii=False, allow_nan=False).replace("<", r"\u003c"), len(config)
    except (OSError, TypeError, ValueError, yaml.YAMLError) as error:
        sys.exit(f"{path}: {error}")

def main():
    if len(sys.argv) != 3: sys.exit(__doc__)
    world, engine = pathlib.Path(sys.argv[1]).resolve(), pathlib.Path(sys.argv[2]).resolve()
    def ui_files(extension):
        return [p for root in (engine, world) for p in sorted((root / "ui").glob(extension))]
    css, js = ui_files("*.css"), ui_files("*.js")
    shell = (world / "src" / "shell.html").read_text(encoding="utf-8")
    config, config_keys = read_config(world / "world.yaml")
    def block(paths, open_tag, close_tag):
        out = []
        for p in paths:
            body = p.read_text()
            if close_tag == "</script>" and "</script" in body.lower():
                sys.exit(f"{p}: a literal script end tag cannot be inlined")
            out.append(f"\n{open_tag}\n/* ---- {p.name} ---- */\n{body}{close_tag}\n")
        return "".join(out)
    inserts = {
        "CONFIG": f"<script>window.DessendreWorld = {config}; window.DessendreBundle = __DESSENDRE_BUNDLE__;</script>",
        "CSS": block(css, "", ""),
        "JS": block(js, "<script>", "</script>"),
        "SCRIPT": "{{{ SCRIPT }}}",
    }
    def insert(match):
        key = match[1]
        if key not in inserts:
            sys.exit(f"shell.html: unknown placeholder {match[0]}")
        return inserts[key]
    html = re.sub(r"\{\{\{ (\w+) \}\}\}", insert, shell)
    (world / ".build").mkdir(exist_ok=True)
    (world / ".build" / "shell.html").write_text(html, encoding="utf-8")
    print(f"shell: {len(css)} css, {len(js)} js, config {config_keys} keys → .build/shell.html ({len(html)//1024} KiB)")

if __name__ == "__main__": main()

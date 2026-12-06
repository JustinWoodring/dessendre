#!/usr/bin/env bash
# new_world.sh <dir> [id] — starts a world from template/. Copies the template into <dir>, renames the world
# to <id> (default: the directory's name; letters, digits and dashes), then builds it.
set -euo pipefail
HERE=$(cd "$(dirname "$0")/.." && pwd)
if [ $# -lt 1 ]; then echo "usage: new_world.sh <dir> [id]" >&2; exit 2; fi
DIR=$1; ID=${2:-$(basename "$DIR")}
if ! [[ "$ID" =~ ^[a-z0-9][a-z0-9-]*$ ]]; then echo "an id starts with a letter or digit and uses lowercase letters, digits and dashes: $ID" >&2; exit 2; fi
if [ -e "$DIR" ]; then echo "$DIR already exists" >&2; exit 1; fi
TITLE=$(python3 -c "import sys; print(sys.argv[1].replace('-', ' ').title())" "$ID")
mkdir -p "$DIR"
cp -R "$HERE/template/." "$DIR/"
rm -rf "$DIR/.build" "$DIR/index.html" "$DIR/index.data"            # the parlour's build has no place in a new world
python3 - "$DIR" "$ID" "$TITLE" <<'PY'
import pathlib, sys
root, id_, title = pathlib.Path(sys.argv[1]), sys.argv[2], sys.argv[3]
(root / "assets" / "art" / "social-preview.jpg").unlink(missing_ok=True)
for p in root.rglob("*"):
    if not p.is_file() or p.suffix not in {".cpp", ".h", ".md", ".yaml", ".html", ".sh"}:
        continue
    s = p.read_text()
    if p == root / "src" / "shell.html":
        before, marker, after = s.partition("<!-- Parlour publication metadata -->\n")
        if marker:
            s = before + after.split("<!-- End Parlour publication metadata -->\n", 1)[1]
    elif p == root / "world.yaml":
        s = "".join(line for line in s.splitlines(keepends=True) if " # Parlour publication asset;" not in line)
    s = s.replace("parlour", id_).replace("Parlour", title).replace("PARLOUR", title.upper())
    p.write_text(s)
PY
echo "started $DIR as '$ID' ($TITLE). Building, with a first bake of its own:"
DESSENDRE="$HERE" "$DIR/build.sh" --bake

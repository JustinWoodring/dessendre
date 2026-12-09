#!/usr/bin/env python3
"""Regression tests for Dessendre packaging, UI shell, and terminal inspect tool."""

from __future__ import annotations

import json
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]


class TestToolingRegressions(unittest.TestCase):
    def test_no_legacy_camp_or_interior_names_in_pack_or_ui(self) -> None:
        targets = [
            ROOT / "tools" / "pack_web.py",
            ROOT / "tools" / "lint_mobile.py",
            ROOT / "ui" / "00_core.js",
            ROOT / "ui" / "50_access.js",
            ROOT / "template" / "world.yaml",
        ]
        for path in targets:
            text = path.read_text(encoding="utf-8")
            self.assertNotIn("campModels", text, f"legacy campModels in {path}")
            self.assertNotIn("loadInterior", text, f"legacy loadInterior in {path}")
            self.assertNotIn("interior.data", text, f"legacy interior.data in {path}")
            self.assertNotIn("atelier:entered", text, f"legacy atelier:entered in {path}")

        page_js = (ROOT / "ui" / "90_page.js").read_text(encoding="utf-8")
        self.assertIn("profile:", page_js)
        self.assertIn("debug_profile", page_js)

    def test_pack_web_splits_boot_deferred_and_direct(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            base = pathlib.Path(tmp)
            world_dir = base / "world"
            (world_dir / "assets" / "models" / "boot_prop").mkdir(parents=True)
            (world_dir / "assets" / "models" / "late_prop").mkdir(parents=True)
            (world_dir / "assets" / "journal").mkdir(parents=True)
            (world_dir / "content" / "journal").mkdir(parents=True)
            build_dir = world_dir / ".build"
            out_dir = build_dir / "web"
            out_dir.mkdir(parents=True)

            (world_dir / "assets" / "models" / "boot_prop" / "boot_prop.gltf").write_text(
                "{}", encoding="utf-8"
            )
            (world_dir / "assets" / "models" / "late_prop" / "late_prop.gltf").write_text(
                "deferred-payload", encoding="utf-8"
            )
            (world_dir / "assets" / "journal" / "note.txt").write_text("hi", encoding="utf-8")
            (world_dir / "content" / "journal" / "a.md").write_text("# A\n", encoding="utf-8")
            (world_dir / "world.yaml").write_text(
                "id: testworld\n"
                "loading:\n"
                "  entry: true\n"
                "  bootModels:\n"
                "    - boot_prop\n"
                "  direct:\n"
                "    - assets/journal/*\n",
                encoding="utf-8",
            )

            subprocess.run(
                [
                    sys.executable,
                    str(ROOT / "tools" / "pack_web.py"),
                    "stage",
                    str(world_dir),
                    str(out_dir),
                ],
                check=True,
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                text=True,
            )

            preload_dir = build_dir / "preload"
            self.assertTrue((preload_dir / "assets" / "models" / "boot_prop" / "boot_prop.gltf").exists())
            self.assertTrue((preload_dir / "assets" / "deferred.pending").exists())
            self.assertTrue((out_dir / "deferred.data").exists())
            self.assertEqual((out_dir / "deferred.data").read_bytes(), b"deferred-payload")
            self.assertFalse((out_dir / "interior.data").exists())
            self.assertTrue((out_dir / "world-assets" / "assets" / "journal" / "note.txt").exists())

            bundle = json.loads((build_dir / "bundle.json").read_text(encoding="utf-8"))
            self.assertIn("deferred", bundle)
            self.assertNotIn("interior", bundle)
            self.assertEqual(bundle["direct"], ["/assets/journal/note.txt"])
            deferred_names = [name for name, _ in bundle["deferred"]]
            self.assertIn("/assets/models/late_prop/late_prop.gltf", deferred_names)

    def test_make_shell_emits_profile_and_core_hooks(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            world_dir = pathlib.Path(tmp) / "world"
            (world_dir / "src").mkdir(parents=True)
            shutil.copy2(ROOT / "template" / "world.yaml", world_dir / "world.yaml")
            shutil.copy2(ROOT / "template" / "src" / "shell.html", world_dir / "src" / "shell.html")
            if (ROOT / "template" / "ui").exists():
                shutil.copytree(ROOT / "template" / "ui", world_dir / "ui")

            subprocess.run(
                [sys.executable, str(ROOT / "tools" / "make_shell.py"), str(world_dir), str(ROOT)],
                check=True,
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                text=True,
            )
            html = (world_dir / ".build" / "shell.html").read_text(encoding="utf-8")
            self.assertIn("window.__dessendre", html)
            self.assertIn("debug_profile", html)
            self.assertIn("loadDeferred", html)
            self.assertIn("dessendre:entered", html)

    def test_inspect_json_and_cli_on_parlour(self) -> None:
        proc = subprocess.run(
            [str(ROOT / "tools" / "inspect.sh"), str(ROOT / "template"), "--json"],
            check=True,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )
        data = json.loads(proc.stdout)
        for key in ("world", "assets", "startup_ms", "profile", "zones", "models", "diagnostics"):
            self.assertIn(key, data)
        self.assertEqual(data["world"]["id"], "parlour")
        self.assertEqual(data["profile"]["cast_mutations"], 0)
        self.assertGreater(data["world"]["static_tris"], 0)

        bad = subprocess.run(
            [str(ROOT / "tools" / "inspect.sh"), str(ROOT / "template"), "--no-such-flag"],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )
        self.assertNotEqual(bad.returncode, 0)


if __name__ == "__main__":
    unittest.main()

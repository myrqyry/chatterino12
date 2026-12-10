#!/usr/bin/env python3
"""Offline tests for the Linux native package's notice evidence."""
import importlib.util
import json
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("obs_notices", ROOT / "scripts/obs-notices.py")
notices = importlib.util.module_from_spec(spec)
spec.loader.exec_module(notices)

class Notices(unittest.TestCase):
    def test_real_pinned_dependency_notices(self):
        with tempfile.TemporaryDirectory() as tmp:
            output = Path(tmp) / "notices"
            notices.stage(ROOT, output)
            report = json.loads((output / "inventory.json").read_text())
            self.assertEqual(report["source_revision"], subprocess.check_output(
                ["git", "-C", str(ROOT), "rev-parse", "HEAD"], text=True).strip())
            self.assertEqual(len(report["dependencies"]), 11)
            self.assertFalse(report["redistribution_cleared"])
            self.assertIn("project/resources/mingcute/NOTICE.txt",
                          {row["file"] for row in report["files"]})
            for dep in report["dependencies"]:
                actual = subprocess.check_output(["git", "-C", str(ROOT / dep["path"]),
                                                 "rev-parse", "HEAD"], text=True).strip()
                self.assertEqual(actual, dep["revision"])
            notices.verify(ROOT, output)
            (output / report["files"][0]["file"]).write_bytes(b"altered")
            with self.assertRaises(ValueError):
                notices.verify(ROOT, output)

    def test_gitlink_mismatch_is_rejected(self):
        def git(path, *args):
            return subprocess.check_output(["git", "-C", str(path), *args], text=True).strip()
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            sub = root / "lib"
            sub.mkdir()
            for repo in (root, sub):
                git(repo, "init", "-q")
                git(repo, "config", "user.name", "Fixture")
                git(repo, "config", "user.email", "fixture@example.invalid")
            (sub / "LICENSE").write_text("Fixture license\n")
            git(sub, "add", "LICENSE")
            git(sub, "commit", "-qm", "license")
            git(root, "add", "lib")
            git(root, "commit", "-qm", "pin")
            self.assertEqual(notices.pinned_revision(root, "lib"), git(sub, "rev-parse", "HEAD"))
            git(sub, "commit", "--allow-empty", "-qm", "different commit")
            with self.assertRaises(ValueError):
                notices.pinned_revision(root, "lib")

if __name__ == "__main__":
    unittest.main()

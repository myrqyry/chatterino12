#!/usr/bin/env python3
"""Linux OBS source candidate regressions using actual initialized gitlinks."""
import importlib.util
from pathlib import Path
import tarfile
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("obs_source", ROOT / "scripts/obs-source.py")
source = importlib.util.module_from_spec(spec)
spec.loader.exec_module(source)


class SourceCandidate(unittest.TestCase):
    def test_actual_source_candidate(self):
        with tempfile.TemporaryDirectory() as tmp:
            archive = Path(tmp) / "source.tar.gz"
            source.create(ROOT, archive)
            report = source.verify(ROOT, archive)
            self.assertFalse(report["redistribution_cleared"])
            self.assertEqual(len(report["included_submodules"]), 11)
            with tarfile.open(archive) as bundle:
                files = {item.name for item in bundle}
                self.assertIn("chatterino12/CMakeLists.txt", files)
                self.assertIn("chatterino12/lib/miniaudio/miniaudio.h", files)
                self.assertIn("chatterino12/lib/libcommuni/LICENSE", files)
                self.assertIn("chatterino12/lib/settings/CMakeLists.txt", files)
                self.assertNotIn("chatterino12/ACTIVE_WORK.md", files)
                self.assertFalse(any(".meristem" in p.split("/") for p in files))
                self.assertTrue(all(m.isfile() for m in bundle))
            self.assertTrue(any(x["path"] == "lib/googletest" for x in report["omitted_gitlinks"]))
            broken = Path(tmp) / "altered.tar.gz"
            with tarfile.open(archive) as original, tarfile.open(broken, "w:gz") as altered:
                for member in original:
                    if member.name == "chatterino12/LICENSE":
                        import io
                        member.size = 7
                        altered.addfile(member, io.BytesIO(b"changed"))
                    else:
                        altered.addfile(member, original.extractfile(member))
            with self.assertRaises(ValueError):
                source.verify(ROOT, broken)

    def test_reject_unexpected_paths_and_duplicate_members(self):
        for name in ("../escape", "/absolute", "a/../b", "a//b", ".git/config"):
            with self.subTest(name=name), self.assertRaises(ValueError):
                source.safe_path(name)
        with tempfile.TemporaryDirectory() as tmp:
            archive = Path(tmp) / "bad.tar.gz"
            with tarfile.open(archive, "w:gz") as bundle:
                for _ in range(2):
                    member = tarfile.TarInfo("chatterino12/LICENSE")
                    bundle.addfile(member)
            with self.assertRaises(ValueError):
                source.verify(ROOT, archive)


if __name__ == "__main__":
    unittest.main()

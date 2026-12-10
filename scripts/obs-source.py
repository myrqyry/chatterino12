#!/usr/bin/env python3
"""Exact committed Linux OBS source candidate, not a redistribution clearance.

Includes the eleven initialized dependencies used by the Linux OBS profile.
Optional upstream modes and excluded test-only gitlinks are recorded, not
silently populated from arbitrary local directories. No fetch/build is done.
"""
import argparse
import gzip
import hashlib
import io
import json
from pathlib import Path
import runpy
import tarfile

_notice = runpy.run_path(str(Path(__file__).with_name("obs-notices.py")))
git = _notice["git"]
pinned_revision = _notice["pinned_revision"]
DEPENDENCIES = _notice["DEPENDENCIES"]
PREFIX = "chatterino12/"
MANIFEST = "SOURCE-CANDIDATE.json"
GUIDANCE = {".meristem", ".agents", "AGENTS.md", "ACTIVE_WORK.md"}
OPTIONAL = {
    "cmake/sanitizers-cmake", "lib/WinToast", "lib/googletest",
    "lib/kimageformats", "lib/lua/src", "lib/sol2", "tools/crash-handler",
    "lib/settings/external/googletest", "lib/signals/external/googletest",
    "lib/serialize/external/googletest", "lib/rapidjson/thirdparty/gtest",
}
ALIASES = {
    "lib/settings/external/rapidjson": "lib/rapidjson",
    "lib/settings/external/serialize": "lib/serialize",
    "lib/settings/external/signals": "lib/signals",
    "lib/serialize/external/rapidjson": "lib/rapidjson",
}


def safe_path(name):
    parts = name.split("/")
    if any(p in ("", ".", "..") or p.lower() == ".git" for p in parts) or "\\" in name:
        raise ValueError(f"Unexpected source path: {name}")
    return name


def tree(root, revision):
    for item in git(root, "ls-tree", "-rz", revision).split(b"\0"):
        if not item:
            continue
        meta, path = item.split(b"\t", 1)
        mode, kind, oid = meta.decode().split()
        yield safe_path(path.decode()), mode, kind, oid


def collect(root):
    revision = git(root, "rev-parse", "HEAD").decode().strip()
    pins = {path: pinned_revision(root, path) for path in DEPENDENCIES}
    files = {}
    omitted = []
    excluded = []
    links_seen = set()
    # Read from the object store, not working copy files or Git archive attributes.
    for folder, pin in [("", revision), *sorted(pins.items())]:
        repo = root / folder
        for path, mode, kind, oid in tree(repo, pin):
            name = safe_path(f"{folder}/{path}" if folder else path)
            if set(name.split("/")) & GUIDANCE:
                excluded.append({"path": name, "reason": "development guidance", "object": oid})
                continue
            if mode == "160000" and kind == "commit":
                if name in pins:
                    if oid != pins[name]:
                        raise ValueError(f"Dependency pin mismatch: {name}")
                    links_seen.add(name)
                    continue
                if name in ALIASES and oid == pins[ALIASES[name]]:
                    reason = "same pinned dependency available at " + ALIASES[name]
                elif name in OPTIONAL:
                    reason = "outside the configured Linux OBS profile"
                else:
                    raise ValueError(f"Unreviewed source gitlink: {name}")
                omitted.append({"path": name, "revision": oid, "reason": reason})
                continue
            if mode == "120000" and name.startswith("lib/settings/tests/files/"):
                excluded.append({"path": name, "reason": "upstream settings test symlink fixture", "object": oid})
                continue
            if mode not in ("100644", "100755") or kind != "blob" or name in files or name == MANIFEST:
                raise ValueError(f"Unsupported or duplicate source entry: {name}")
            data = git(repo, "cat-file", "blob", oid)
            files[name] = (0o755 if mode == "100755" else 0o644, data)
    if links_seen != set(pins):
        raise ValueError("Missing required source gitlink")
    report = {
        "schema": 1,
        "scope": "Linux OBS 32.2 native source candidate only",
        "revision": revision,
        "redistribution_cleared": False,
        "complete_corresponding_source_certified": False,
        "included_submodules": [{"path": p, "revision": v} for p, v in sorted(pins.items())],
        "omitted_gitlinks": sorted(omitted, key=lambda e: e["path"]),
        "excluded_entries": sorted(excluded, key=lambda e: e["path"]),
        "files": [{"path": p, "mode": m, "sha256": hashlib.sha256(d).hexdigest()}
                  for p, (m, d) in sorted(files.items())],
        "limitations": ["No SDK or system dependency source included",
                        "No standalone app, upstream dependency tests or other target qualification",
                        "No final binary-to-source or redistribution certification"],
    }
    files[MANIFEST] = (0o644, (json.dumps(report, indent=2) + "\n").encode())
    return files, report


def create(root, output):
    files, _ = collect(root)
    output.parent.mkdir(parents=True, exist_ok=True)
    with output.open("xb") as raw, gzip.GzipFile(fileobj=raw, filename="", mode="wb", mtime=0) as gz, tarfile.open(fileobj=gz, mode="w|") as tar:
        for name, (mode, data) in sorted(files.items()):
            member = tarfile.TarInfo(PREFIX + name)
            member.mode = mode
            member.size = len(data)
            tar.addfile(member, io.BytesIO(data))


def verify(root, archive):
    files, report = collect(root)
    seen = set()
    with tarfile.open(archive, "r:gz") as tar:
        for member in tar:
            if not member.name.startswith(PREFIX) or not member.isfile():
                raise ValueError(f"Unexpected source member: {member.name}")
            name = safe_path(member.name.removeprefix(PREFIX))
            if name in seen or name not in files:
                raise ValueError(f"Unexpected or duplicate source member: {name}")
            mode, data = files[name]
            if member.mode != mode or member.size != len(data) or tar.extractfile(member).read() != data:
                raise ValueError(f"Source member mismatch: {name}")
            seen.add(name)
    if seen != set(files):
        raise ValueError("Incomplete source archive")
    return report


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("archive", type=Path)
    p.add_argument("--verify", action="store_true")
    args = p.parse_args()
    root = Path(__file__).resolve().parents[1]
    if not args.verify:
        create(root, args.archive)
    report = verify(root, args.archive)
    print(f"Verified {len(report['files'])} exact source files, {len(report['included_submodules'])} pinned dependencies; not cleared for redistribution")


if __name__ == "__main__":
    main()

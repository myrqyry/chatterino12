#!/usr/bin/env python3
"""Stage exact license evidence for the existing Linux OBS build.

This is not a redistribution clearance or complete dependency inventory.
No dependencies are fetched, built or executed by this script.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

DEPENDENCIES = {
    "lib/libcommuni": "LICENSE",
    "lib/settings": "LICENSE",
    "lib/signals": "LICENSE",
    "lib/serialize": "LICENSE",
    "lib/rapidjson": "license.txt",
    "lib/magic_enum": "LICENSE",
    "lib/miniaudio": "LICENSE",
    "lib/expected-lite": "LICENSE.txt",
    "lib/certify": "LICENSE_1_0.txt",
    "lib/twitch-eventsub-ws/lib/date": "LICENSE.txt",
    "lib/twitch-eventsub-ws/lib/fmt": "LICENSE",
}


def git(root, *args):
    return subprocess.check_output(["git", "-C", str(root), *args])


def pinned_revision(root, path):
    entry = git(root, "ls-tree", "-z", "HEAD", "--", path).rstrip(b"\0")
    meta, name = entry.split(b"\t", 1)
    mode, kind, revision = meta.decode().split()
    sub = root / path
    if (mode, kind, name.decode()) != ("160000", "commit", path):
        raise ValueError(f"Not a pinned dependency: {path}")
    if Path(git(sub, "rev-parse", "--show-toplevel").decode().strip()).resolve() != sub.resolve():
        raise ValueError(f"Missing initialized dependency: {path}")
    if git(sub, "rev-parse", "HEAD").decode().strip() != revision:
        raise ValueError(f"Dependency revision mismatch: {path}")
    if git(sub, "status", "--porcelain", "--untracked-files=no", "--ignore-submodules=all"):
        raise ValueError(f"Tracked dependency changes: {path}")
    return revision


def blob(root, revision, path):
    data = git(root, "show", f"{revision}:{path}")
    file = root / path
    if not file.is_file() or file.is_symlink() or file.read_bytes() != data:
        raise ValueError(f"Notice differs from committed bytes: {path}")
    return data


def inventory(root):
    revision = git(root, "rev-parse", "HEAD").decode().strip()
    files = {}
    dependencies = []
    for path, license_path in sorted(DEPENDENCIES.items()):
        pin = pinned_revision(root, path)
        name = f"submodules/{path}/{license_path}"
        files[name] = blob(root / path, pin, license_path)
        dependencies.append({"path": path, "revision": pin, "notice": name})
    paths = git(root, "ls-tree", "-rz", "--name-only", revision, "--",
                "LICENSE", "LICENSES", "resources/licenses", "resources/mingcute/NOTICE.txt",
                "resources/sounds/REUSE.toml", "lib/lrucache/LICENSE").decode().split("\0")
    for path in filter(None, paths):
        if path.startswith("resources/licenses/") and not path.endswith(".txt"):
            raise ValueError(f"Unexpected notice file: {path}")
        files["project/" + path] = blob(root, revision, path)
    report = {
        "schema": 1,
        "scope": "Linux native OBS build notice evidence only",
        "source_revision": revision,
        "redistribution_cleared": False,
        "dependencies": dependencies,
        "remaining": ["Exact corresponding source including required submodules",
                      "Actual linked system library licensing per target",
                      "Complete embedded resource attribution and compatibility review",
                      "Cross-platform runtime and ABI qualification"],
        "files": [{"file": path, "sha256": hashlib.sha256(data).hexdigest()}
                  for path, data in sorted(files.items())],
    }
    files["inventory.json"] = (json.dumps(report, indent=2) + "\n").encode()
    return files


def stage(root, output):
    files = inventory(root)
    output.mkdir(parents=True, exist_ok=False)
    for name, data in files.items():
        path = output / name
        path.parent.mkdir(parents=True, exist_ok=True)
        with path.open("xb") as dest:
            dest.write(data)


def verify(root, output):
    files = inventory(root)
    paths = list(output.rglob("*"))
    if any(p.is_symlink() for p in paths):
        raise ValueError("Unexpected notice symlink")
    actual = {p.relative_to(output).as_posix(): p for p in paths if p.is_file()}
    if set(actual) != set(files) or any(actual[n].read_bytes() != data for n, data in files.items()):
        raise ValueError("Notice inventory mismatch")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--verify", action="store_true")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    (verify if args.verify else stage)(root, args.output)


if __name__ == "__main__":
    main()

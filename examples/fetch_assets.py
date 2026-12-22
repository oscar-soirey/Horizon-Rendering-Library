#!/usr/bin/env python3
"""Downloads the 3D models, textures and skies of the Vulkan examples.

    python examples/fetch_assets.py

They come from Poly Haven (https://polyhaven.com), under the CC0 licence, and
are written to examples/assets, which is not versioned. Every file is checked
against the checksum of examples/assets.json; files already there are kept.
"""
import concurrent.futures
import hashlib
import json
import pathlib
import sys
import time
import urllib.request

ROOT = pathlib.Path(__file__).resolve().parent
ASSETS = ROOT / "assets"


def valid(path, md5):
    return path.is_file() and hashlib.md5(path.read_bytes()).hexdigest() == md5


def fetch(item):
    path = (ASSETS / item["path"]).resolve()
    if ASSETS.resolve() not in path.parents or not item["url"].startswith("https://dl.polyhaven.org/"):
        return f"{item['path']}: refused"
    if valid(path, item["md5"]):
        return None
    error = "wrong checksum"
    for attempt in range(4):
        try:
            request = urllib.request.Request(item["url"], headers={"User-Agent": "HRL-examples"})
            data = urllib.request.urlopen(request, timeout=120).read()
            if hashlib.md5(data).hexdigest() == item["md5"]:
                path.parent.mkdir(parents=True, exist_ok=True)
                temporary = path.with_name(path.name + ".part")
                temporary.write_bytes(data)
                temporary.replace(path)
                return None
        except OSError as e:
            error = str(e)
        time.sleep(1 + attempt)
    return f"{item['path']}: {error}"


def main():
    files = json.loads((ROOT / "assets.json").read_text())["files"]
    print(f"HRL examples: {len(files)} files, {sum(f['size'] for f in files) / 1e6:.0f} MB (Poly Haven, CC0)", flush=True)
    with concurrent.futures.ThreadPoolExecutor(8) as pool:
        errors = [e for e in pool.map(fetch, files) if e]
    for e in errors:
        print("  " + e, file=sys.stderr)
    print("done" if not errors else f"{len(errors)} files are missing: run this script again")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())

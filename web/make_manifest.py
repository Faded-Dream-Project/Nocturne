#!/usr/bin/env python3
"""Generate the playground manifest from the built web pages.

make web builds every example into build/web/<NN_name>.html; this script
lists them (in file order) as JSON for web/playground.html to fetch:

    python3 web/make_manifest.py build/web > build/web/manifest.json
"""

import json
import re
import sys
from pathlib import Path


def title_for(filename: str) -> str:
    """'01_hello_window.html' -> 'Hello window'."""
    stem = Path(filename).stem
    stem = re.sub(r"^\d+_", "", stem)
    stem = stem.replace("_", " ")
    return stem[:1].upper() + stem[1:]


def main() -> None:
    if len(sys.argv) != 2:
        print(__doc__, file=sys.stderr)
        raise SystemExit(2)

    web_dir = Path(sys.argv[1])
    pages = sorted(
        p.name for p in web_dir.glob("*.html")
        if p.name != "index.html" and p.name != "shell.html"
    )
    manifest = {
        "examples": [
            {"file": name, "title": title_for(name)} for name in pages
        ]
    }
    json.dump(manifest, sys.stdout, indent=2)
    print()


if __name__ == "__main__":
    main()

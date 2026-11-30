#!/usr/bin/env python3
"""Prints the C flags a module's manifest gives the given source for the given arch.

Usage: module_flags.py <module dir> <source file> <arch>

The verify scripts (run_wp_all.sh, check_acsl.py) preprocess each module as build.sh compiles it, so the -D
flags of src/bflat/modules/<name>/bflat-manifest.json select the same code. Prints nothing when the manifest
builds the source for the arch without extra flags, and exits 1 when it does not build it for the arch.
"""

import json
import sys
from pathlib import Path


def flags(module_dir, source, arch):
    manifest = json.loads((Path(module_dir) / "bflat-manifest.json").read_text())
    for entry in manifest.get("sources", []):
        if entry.get("file") != source:
            continue
        when = entry.get("when", {})
        if when.get("arch", arch) != arch:
            continue
        return entry.get("cflags", [])
    return None


if __name__ == "__main__":
    result = flags(*sys.argv[1:4])
    if result is None:
        sys.exit(1)
    print(" ".join(result))

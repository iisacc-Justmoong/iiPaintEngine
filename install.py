#!/usr/bin/env python3
"""Install the already-built iiPaintEngine package from its fixed build directory."""

import argparse
from pathlib import Path
import subprocess
import sys


def main():
    """Forward an optional prefix and configuration to CMake's install step."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--prefix", help="installation prefix; defaults to the configured CMake prefix")
    parser.add_argument("--config", help="configuration for a multi-configuration generator")
    args = parser.parse_args()
    build = Path(__file__).resolve().parent / "build"
    if not (build / "CMakeCache.txt").is_file():
        parser.error("configure and build iiPaintEngine in build/ before installation")
    command = ["cmake", "--install", str(build)]
    if args.prefix is not None:
        command.extend(("--prefix", args.prefix))
    if args.config is not None:
        command.extend(("--config", args.config))
    return subprocess.run(command, check=False).returncode


if __name__ == "__main__":
    sys.exit(main())

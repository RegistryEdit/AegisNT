#!/usr/bin/env python3
"""Verify a static release with no libc or shared libraries in its runtime root."""
import argparse
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("release", type=Path)
    args = parser.parse_args()
    binary = args.release.resolve() / "bin" / "LicenseServer"
    if os.name != "posix" or os.geteuid() != 0:
        parser.error("Run this Linux chroot verification as root.")
    chroot = shutil.which("chroot")
    if not chroot:
        parser.error("chroot is required.")
    for option, forbidden in (("-l", "INTERP"), ("-d", "NEEDED"),
                              ("--version-info", "GLIBC_")):
        result = subprocess.run(["readelf", option, str(binary)], check=True,
                                stdout=subprocess.PIPE, text=True)
        assert forbidden not in result.stdout, f"Runtime dependency found: {forbidden}"
    print("PASS Static ELF: no loader, shared-library dependency or GLIBC symbol", flush=True)

    with tempfile.TemporaryDirectory(prefix="aegisnt-static-runtime-") as directory:
        base = Path(directory)
        root = base / "root"
        (root / "bin").mkdir(parents=True)
        shutil.copy2(binary, root / "bin" / "LicenseServer")
        (root / "bin" / "LicenseServer").chmod(0o755)
        # The host shell enters the empty root and execs the static binary directly.
        # No shell, loader, libc, /dev or /proc is installed inside that root.
        wrapper_dir = base / "runner" / "bin"
        wrapper_dir.mkdir(parents=True)
        wrapper = wrapper_dir / "LicenseServer"
        wrapper.write_text("#!/bin/sh\nexec " + shlex.quote(chroot) + " " +
                           shlex.quote(str(root)) + " /bin/LicenseServer\n")
        wrapper.chmod(0o755)
        subprocess.run([sys.executable, str(Path(__file__).with_name("smoke.py")),
                        str(wrapper_dir.parent)], check=True)
        assert not list(root.rglob("*.so*")), "Unexpected shared library in runtime root"
        print("PASS Registration, login, chat and shutdown without any system shared library")
    print("PASS Isolated runtime and its test database cleaned up")


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Verify toolchain, immutable gamedata manifest, and build Fast Five HD natively."""
import argparse
import hashlib
import shutil
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import prereq  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent


def find_gcc() -> str | None:
    if shutil.which("gcc"):
        return shutil.which("gcc")
    fetched = prereq.find_fetched("mingw")
    if fetched:
        cand = fetched / "bin" / ("gcc.exe" if sys.platform == "win32" else "gcc")
        if cand.exists():
            return str(cand)
    return None


def verify_gamedata() -> tuple[int, int]:
    manifest = ROOT / "analysis" / "data-manifest.sha256"
    if not manifest.exists():
        print("WARN: analysis/data-manifest.sha256 missing; skipping data check")
        return 0, 0
    ok = 0
    bad = 0
    with manifest.open("r", encoding="utf-8-sig") as f:
        for line in f:
            line = line.strip()
            if not line:
                continue
            expected, rel = line.split(None, 1)
            target = ROOT / rel
            if not target.exists():
                print(f"MISSING: {rel}")
                bad += 1
                continue
            actual = hashlib.sha256(target.read_bytes()).hexdigest()
            if actual != expected:
                print(f"MISMATCH: {rel}")
                bad += 1
            else:
                ok += 1
    return ok, bad


def check_angle() -> str | None:
    candidates = [
        ROOT / "build" / "libEGL.dll",
        ROOT / "libEGL.dll",
        ROOT / "third_party" / "angle" / "libEGL.dll",
    ]
    for c in candidates:
        if c.exists():
            return str(c.parent)
    return None


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--no-build", action="store_true", help="verify prerequisites only")
    ap.add_argument("--jobs", type=int, default=8, help="parallel build jobs")
    ap.add_argument("--console", action="store_true", help="link debug console binary")
    args = ap.parse_args()

    gcc = find_gcc()
    if not gcc:
        print("FAIL: MinGW gcc not found in PATH or fetched prereqs")
        return 1
    print(f"gcc: {gcc}")

    ok, bad = verify_gamedata()
    print(f"gamedata manifest: ok={ok} bad={bad}")
    if bad:
        print("ERROR: immutable APK or GloftF5HP/ files failed SHA-256 verification")
        return 1

    angle_dir = check_angle()
    if not angle_dir:
        print("WARN: ANGLE DLLs (libEGL.dll, libGLESv2.dll, d3dcompiler_47.dll) not staged in build/")
    else:
        print(f"ANGLE: {angle_dir}")

    if args.no_build:
        return 0

    if not (ROOT / "build" / "guest.bin").exists():
        rc = subprocess.run([sys.executable, str(ROOT / "tools" / "patch_guest.py")], cwd=ROOT).returncode
        if rc != 0:
            return rc

    if not (ROOT / "build" / "link" / "table.c").exists():
        rc = subprocess.run([sys.executable, str(ROOT / "recomp" / "link_all.py"), "--jobs", str(args.jobs)], cwd=ROOT).returncode
        if rc != 0:
            return rc

    build_cmd = [sys.executable, str(ROOT / "tools" / "build_win.py"), "--jobs", str(args.jobs)]
    if args.console:
        build_cmd.append("--console")
    return subprocess.run(build_cmd, cwd=ROOT).returncode


if __name__ == "__main__":
    raise SystemExit(main())

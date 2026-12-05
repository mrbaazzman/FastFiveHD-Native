#!/usr/bin/env python3
"""Builds the hardened x64 .NET 4 WinForms installer via Microsoft csc.exe."""
import argparse
import os
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_win  # noqa: E402
from icon_util import apply_pe_checksum, build_clean_icon  # noqa: E402
from pyrun import NO_WINDOW  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent


def find_csc() -> Path:
    if os.environ.get("CSC"):
        return Path(os.environ["CSC"])
    for pat in (
        r"C:\Windows\Microsoft.NET\Framework64\v4.0.30319\csc.exe",
        r"C:\Windows\Microsoft.NET\Framework\v4.0.30319\csc.exe",
    ):
        p = Path(pat)
        if p.exists():
            return p
    found = shutil.which("csc.exe")
    if found:
        return Path(found)
    raise FileNotFoundError("Could not locate Microsoft .NET csc.exe")


def write_payload_zip(zip_path: Path, payload_items, compressed: bool) -> None:
    comp = zipfile.ZIP_DEFLATED if compressed else zipfile.ZIP_STORED
    kwargs = {"compresslevel": 6} if compressed else {}
    with zipfile.ZipFile(zip_path, "w", compression=comp, **kwargs) as zf:
        for name, src in payload_items:
            zf.write(src, name)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=str(ROOT / "build" / "installer"),
                    help="Output directory for FastFive_Installer.exe")
    ap.add_argument("--package", choices=("rsrc-stored", "rsrc-zip", "zip", "raw", "split"),
                    default="rsrc-stored",
                    help="Packaging mode (default rsrc-stored keeps .text tiny & entropy natural)")
    ap.add_argument("--rebuild-game", action="store_true",
                    help="Rebuild build/fastfive_win.exe before packaging")
    args = ap.parse_args()

    if args.rebuild_game or not (ROOT / "build" / "fastfive_win.exe").exists():
        rc = subprocess.run([sys.executable, str(ROOT / "tools" / "build_win.py")], cwd=ROOT).returncode
        if rc != 0:
            return rc

    payload_items = [
        ("FastFive.exe",       ROOT / "build" / "fastfive_win.exe"),
        ("guest.bin",          ROOT / "build" / "guest.bin"),
        ("libEGL.dll",         ROOT / "build" / "libEGL.dll"),
        ("libGLESv2.dll",      ROOT / "build" / "libGLESv2.dll"),
        ("d3dcompiler_47.dll", ROOT / "build" / "d3dcompiler_47.dll"),
    ]
    for name, src in payload_items:
        if not src.exists():
            print(f"ERROR missing runtime file for {name}: {src}")
            return 1

    out_dir = Path(args.out).resolve()
    out_dir.mkdir(parents=True, exist_ok=True)
    payload_dir = out_dir / "payload"

    icon_path = ROOT / "build" / "installer_icon.ico"
    build_clean_icon(icon_path)

    csc = find_csc()
    fx_dir = csc.parent
    setup_exe = out_dir / "FastFive_Installer.exe"
    src_cs = ROOT / "installer" / "Program.cs"
    manifest = ROOT / "installer" / "setup.manifest"
    rc_file = ROOT / "installer" / "setup.rc"
    res_file = ROOT / "build" / "setup.res"
    zip_stage = ROOT / "build" / "installer_payload.zip"

    res_flags = []
    win32_flags = []
    if args.package in ("rsrc-stored", "rsrc-zip"):
        if payload_dir.exists():
            shutil.rmtree(payload_dir)
        write_payload_zip(zip_stage, payload_items, compressed=(args.package == "rsrc-zip"))
        wr = subprocess.run(
            [build_win.windres(), "-I", "installer", "-I", "build", "-DINCLUDE_RCDATA",
             str(rc_file), "-O", "res", "-o", str(res_file)],
            cwd=ROOT, capture_output=True, text=True, creationflags=NO_WINDOW,
        )
        if wr.returncode != 0:
            print(f"FAIL windres\n{wr.stdout}\n{wr.stderr}")
            return 1
        win32_flags = [f"/win32res:{res_file}"]
    elif args.package == "zip":
        if payload_dir.exists():
            shutil.rmtree(payload_dir)
        write_payload_zip(zip_stage, payload_items, compressed=True)
        res_flags = [f"/resource:{zip_stage},FastFive.Payload.zip"]
        win32_flags = [f"/win32icon:{icon_path}", f"/win32manifest:{manifest}"]
    elif args.package == "raw":
        if payload_dir.exists():
            shutil.rmtree(payload_dir)
        res_flags = [f"/resource:{src},FastFive.Payload.{name}" for name, src in payload_items]
        win32_flags = [f"/win32icon:{icon_path}", f"/win32manifest:{manifest}"]
    else:
        payload_dir.mkdir(parents=True, exist_ok=True)
        for name, src in payload_items:
            dst = payload_dir / name
            if not dst.exists() or src.stat().st_size != dst.stat().st_size or src.stat().st_mtime > dst.stat().st_mtime:
                shutil.copy2(src, dst)
        win32_flags = [f"/win32icon:{icon_path}", f"/win32manifest:{manifest}"]

    cmd = [
        str(csc),
        "/nologo",
        "/target:winexe",
        "/platform:x64",
        "/subsystemversion:6.00",
        "/highentropyva+",
        "/optimize+",
        "/debug-",
        *win32_flags,
        f"/out:{setup_exe}",
        f"/lib:{fx_dir}",
        "/r:System.dll",
        "/r:System.Drawing.dll",
        "/r:System.Windows.Forms.dll",
        "/r:System.IO.Compression.dll",
        "/r:System.IO.Compression.FileSystem.dll",
        *res_flags,
        str(src_cs),
    ]
    r = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True, creationflags=NO_WINDOW)
    if r.returncode != 0:
        print(f"FAIL csc\n{r.stdout}\n{r.stderr}")
        return 1

    apply_pe_checksum(setup_exe, os_major=6)

    print(f"built {args.package} {setup_exe} ({setup_exe.stat().st_size:,} B via {csc})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

#!/usr/bin/env python3
"""Incremental Windows x86-64 build for Fast Five: The Movie HD native runtime."""
import argparse
import os
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import hostinfo  # noqa: E402
from icon_util import apply_pe_checksum, build_clean_icon  # noqa: E402
import prereq    # noqa: E402
from pyrun import NO_WINDOW  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
CHUNKS = sorted((ROOT / "build" / "link").glob("chunk_*.c"))
TABLE = ROOT / "build" / "link" / "table.c"

RUNTIME = [
    ROOT / "runtime" / "main_win32.c",
    ROOT / "runtime" / "dispatch.c",
    ROOT / "runtime" / "imports.c",
    ROOT / "runtime" / "vfs.c",
    ROOT / "runtime" / "guest_data.c",
    ROOT / "runtime" / "java_bridge.c",
    ROOT / "runtime" / "platform_win32.c",
    ROOT / "runtime" / "controls.c",
    ROOT / "runtime" / "pc_ui.c",
    ROOT / "runtime" / "gl_win32.c",
    ROOT / "runtime" / "audio_win32.c",
    ROOT / "runtime" / "movie.c",
    ROOT / "runtime" / "overrides.c",
    ROOT / "runtime" / "thread_win32.c",
    ROOT / "runtime" / "resolution.c",
    ROOT / "runtime" / "video.c",
]

HEADERS = [
    ROOT / "runtime" / "cpu.h",
    ROOT / "runtime" / "mem.h",
    ROOT / "runtime" / "imports_table.h",
    ROOT / "runtime" / "resolution.h",
    ROOT / "runtime" / "platform.h",
    ROOT / "runtime" / "controls.h",
    ROOT / "runtime" / "pc_ui.h",
    ROOT / "runtime" / "thread_win32.h",
    ROOT / "runtime" / "audio_win32.h",
    ROOT / "runtime" / "movie.h",
    ROOT / "runtime" / "video.h",
]

ANGLE_DLLS = ("libEGL.dll", "libGLESv2.dll", "d3dcompiler_47.dll")


def compiler() -> str:
    if os.environ.get("CC"):
        return os.environ["CC"]
    found = shutil.which("gcc")
    if found:
        return found
    fetched = prereq.find_fetched("mingw")
    if fetched:
        for name in ("gcc.exe", "gcc"):
            cand = fetched / "bin" / name
            if cand.exists():
                return str(cand)
    return "gcc"


def windres() -> str:
    if os.environ.get("WINDRES"):
        return os.environ["WINDRES"]
    cc_path = Path(compiler())
    if cc_path.is_absolute():
        cand = cc_path.parent / "windres.exe"
        if cand.exists():
            return str(cand)
    return shutil.which("windres") or "windres"


def compile_resource(rc: Path, obj: Path) -> int:
    rel_rc = os.path.relpath(rc, ROOT).replace("\\", "/")
    rel_inc = os.path.relpath(rc.parent, ROOT).replace("\\", "/")
    rel_obj = os.path.relpath(obj, ROOT).replace("\\", "/")
    cmd = [windres(), "-I", rel_inc, "-I", "build", rel_rc, "-O", "coff", "-o", rel_obj]
    p = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True, creationflags=NO_WINDOW)
    if p.returncode != 0:
        print(f"FAIL {rc}\n{p.stderr}\n{p.stdout}")
    return p.returncode


def compile_source(src: Path, obj: Path, debug: bool):
    if src.name == "table.c":
        cmd = [compiler(), "-std=c11", "-O0", "-Wall", "-Wextra",
               "-I", str(ROOT / "runtime"), "-c", str(src), "-o", str(obj)]
    else:
        hot = src.name in ("dispatch.c", "imports.c", "gl_win32.c",
                           "main_win32.c", "overrides.c", "thread_win32.c")
        opt = "-O3" if hot else "-O2"
        arch = ["-march=x86-64", "-mtune=generic"]
        is_rt = (src.parent.name == "runtime")
        warn = ["-Wall", "-Wextra", "-Werror"] if is_rt else ["-Wall", "-Wextra", "-Wno-unused-variable", "-Wno-unused-but-set-variable"]
        cmd = [compiler(), "-std=c11", opt, *arch, *warn,
               "-I", str(ROOT / "runtime"), "-c", str(src), "-o", str(obj)]
    if debug:
        cmd.insert(4, "-g")
    p = subprocess.run(cmd, capture_output=True, text=True, creationflags=NO_WINDOW)
    return src, p.returncode, p.stderr, p.stdout


def stale(src: Path, obj: Path, check_headers: bool) -> bool:
    if not obj.exists():
        return True
    try:
        ot = obj.stat().st_mtime
        if src.stat().st_mtime > ot:
            return True
        if check_headers:
            for h in HEADERS:
                if h.exists() and h.stat().st_mtime > ot:
                    return True
    except OSError:
        return True
    return False


def stage_angle_dlls(dst_dir: Path) -> None:
    search_dirs = [ROOT / "build"]
    if os.environ.get("FASTFIVE_ANGLE_DIR"):
        search_dirs.insert(0, Path(os.environ["FASTFIVE_ANGLE_DIR"]))
    for name in ANGLE_DLLS:
        dst = dst_dir / name
        for src_dir in search_dirs:
            src = src_dir / name
            if src.exists() and src.resolve() != dst.resolve():
                if not dst.exists() or src.stat().st_size != dst.stat().st_size:
                    shutil.copy2(src, dst)
                    print(f"staged {name} -> {dst}")
                break


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--force", action="store_true")
    ap.add_argument("--rebuild-chunks", action="store_true")
    ap.add_argument("--jobs", type=int, default=0)
    ap.add_argument("--debug", action="store_true")
    ap.add_argument("--portable", action="store_true")
    ap.add_argument("--console", action="store_true")
    args = ap.parse_args()

    out_dir = ROOT / "build" / ("win_portable" if args.portable else "win")
    exe = (ROOT / "build" / "release" / "fastfive_win.exe") if args.portable else (ROOT / "build" / "fastfive_win.exe")
    out_dir.mkdir(parents=True, exist_ok=True)
    exe.parent.mkdir(parents=True, exist_ok=True)

    jobs = args.jobs or hostinfo.jobs()
    if not args.jobs:
        print(f"host: {hostinfo.describe()}")

    if not CHUNKS or not TABLE.exists():
        print("Missing build/link/chunk_*.c or table.c; run recomp/link_all.py first.")
        return 1

    tasks = []
    objects = []

    use_link_objs = not args.portable and not args.rebuild_chunks and not args.force
    for src in [*CHUNKS, TABLE]:
        link_obj = src.with_suffix(".o")
        win_obj = out_dir / (src.stem + ".o")
        if use_link_objs and link_obj.exists() and not win_obj.exists():
            objects.append(link_obj)
        else:
            objects.append(win_obj)
            if args.force or stale(src, win_obj, check_headers=False):
                tasks.append((src, win_obj))

    for src in RUNTIME:
        obj = out_dir / (src.stem + ".o")
        objects.append(obj)
        if args.force or stale(src, obj, check_headers=True):
            tasks.append((src, obj))

    if tasks:
        print(f"compiling {len(tasks)} source(s) with {jobs} worker(s)")
        failures = []
        with ThreadPoolExecutor(max_workers=max(1, min(jobs, len(tasks)))) as pool:
            futs = [pool.submit(compile_source, s, o, args.debug) for s, o in tasks]
            for fut in futs:
                src, rc, err, out = fut.result()
                if rc != 0:
                    failures.append((src, err, out))
        if failures:
            for src, err, out in failures[:5]:
                print(f"FAIL {src}\n{err[:3000]}\n{out[:1000]}")
            return 1
        print(f"compiled {len(tasks)} source(s)")
    else:
        print("all objects up to date")

    res_rc = ROOT / "runtime" / "fastfive.rc"
    icon_path = ROOT / "build" / "fastfive_icon.ico"
    build_clean_icon(icon_path)
    res_manifest = ROOT / "runtime" / "fastfive.manifest"
    res_obj = out_dir / "fastfive_res.o"
    if res_rc.exists() and icon_path.exists():
        rc_stale = (
            args.force
            or not res_obj.exists()
            or res_rc.stat().st_mtime > res_obj.stat().st_mtime
            or icon_path.stat().st_mtime > res_obj.stat().st_mtime
        )
        if not rc_stale and res_manifest.exists():
            rc_stale = res_manifest.stat().st_mtime > res_obj.stat().st_mtime
        if rc_stale:
            if compile_resource(res_rc, res_obj) != 0:
                return 1
        objects.append(res_obj)

    exe_time = exe.stat().st_mtime if exe.exists() else -1.0
    need_link = args.force or not exe.exists() or any(o.stat().st_mtime > exe_time for o in objects)
    if need_link:
        print(f"linking {exe.name}")
        link_cmd = [
            compiler(), *(str(o) for o in objects),
            "-o", str(exe),
            "-static",
            "-Wl,--major-os-version,6,--minor-os-version,0",
            "-Wl,--major-subsystem-version,6,--minor-subsystem-version,0",
            "-Wl,--dynamicbase,--high-entropy-va,--nxcompat,--tsaware",
            "-lm", "-lgdi32", "-luser32", "-lwinmm",
            "-lmfplat", "-lmfreadwrite", "-lmfuuid", "-lole32",
        ]
        if not args.console:
            link_cmd.append("-mwindows")
        if args.debug:
            link_cmd.insert(1, "-g")
        else:
            link_cmd.append("-s")
        res = subprocess.run(link_cmd, capture_output=True, text=True, creationflags=NO_WINDOW)
        if res.returncode != 0:
            print("LINK FAILED")
            print(res.stderr[:5000])
            return 1
        print(f"linked {exe}")
    else:
        print(f"up to date: {exe}")

    apply_pe_checksum(exe, os_major=6)
    stage_angle_dlls(exe.parent)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

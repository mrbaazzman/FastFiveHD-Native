#!/usr/bin/env python3
"""Official APK icon extractor/converter and PE checksum helper for Windows build scripts."""
import io
import sys
import zipfile
from pathlib import Path

from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parent.parent
APK_ICON_REL_PATHS = (
    "res/drawable-xhdpi/icon.png",
    "res/drawable-hdpi/icon.png",
    "res/drawable/icon.png",
)


def _load_apk_icon_image() -> Image.Image | None:
    """Load the official game icon from extracted APK or local APK archive."""
    for rel in APK_ICON_REL_PATHS:
        cand = ROOT / "analysis" / "apk_extract" / rel
        if cand.is_file():
            return Image.open(cand).convert("RGBA")
    for apk in sorted(ROOT.glob("*.apk")):
        try:
            with zipfile.ZipFile(apk, "r") as zf:
                names = set(zf.namelist())
                for rel in APK_ICON_REL_PATHS:
                    if rel in names:
                        return Image.open(io.BytesIO(zf.read(rel))).convert("RGBA")
        except Exception:
            continue
    return None


def build_clean_icon(ico_path: Path) -> None:
    """Build a multi-size Windows .ico from the official APK game icon (with geometric fallback)."""
    ico_path.parent.mkdir(parents=True, exist_ok=True)
    size = 256
    img = _load_apk_icon_image()
    if img is not None:
        if img.size != (size, size):
            resample = getattr(getattr(Image, "Resampling", Image), "LANCZOS", Image.BICUBIC)
            img = img.resize((size, size), resample)
    else:
        img = Image.new("RGBA", (size, size), (0, 0, 0, 0))
        draw = ImageDraw.Draw(img)
        draw.rounded_rectangle(
            [16, 16, 240, 240], radius=44,
            fill=(18, 28, 44, 255), outline=(232, 136, 48, 255), width=8,
        )
        draw.rounded_rectangle([32, 32, 224, 224], radius=32, fill=(24, 38, 60, 255))
        draw.polygon(
            [(90, 64), (176, 64), (176, 94), (122, 94), (122, 118), (166, 118), (166, 146), (122, 146), (122, 196), (90, 196)],
            fill=(242, 194, 48, 255),
        )
    img.save(ico_path, format="ICO", sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])


def apply_pe_checksum(exe_path: Path, os_major: int = 0) -> None:
    """Write an accurate PE optional header checksum (and optional OS version) in place."""
    import pefile

    pe = pefile.PE(str(exe_path))
    if os_major > 0:
        pe.OPTIONAL_HEADER.MajorOperatingSystemVersion = os_major
        pe.OPTIONAL_HEADER.MinorOperatingSystemVersion = 0
    pe.OPTIONAL_HEADER.CheckSum = pe.generate_checksum()
    data = pe.write()
    pe.close()
    exe_path.write_bytes(data)


def main() -> int:
    dst = ROOT / "runtime" / "fastfive_icon.ico"
    build_clean_icon(dst)
    print(f"wrote {dst} ({dst.stat().st_size} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

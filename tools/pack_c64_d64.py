#!/usr/bin/env python3
"""Pack DarkCurlyNights64.prg + all 30 scene bitmaps (01..30) into a 1541 D64.

A standard single-sided Commodore 1541 floppy disk (35 tracks) holds 664 free
254-byte data blocks after formatting:
  - `dark64` PRG   : ~176 blocks (executable game + action engine + sprites)
  - `01` .. `30`   : 30 x 16 = 480 blocks (each is a 2-byte $E000 load header
                     plus the top 4,000 bytes of a 320x200 C64 hires bitmap)
  - Remaining free : ~8 blocks

Run via: `make -f Makefile_c64 d64`
"""
import shutil
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
BUILD = REPO / "build"
PRG = BUILD / "DarkCurlyNights64.prg"
D64 = BUILD / "DarkCurlyNights64.d64"
SCENES_TMP = BUILD / ".d64_scenes_tmp"


def find_c1541():
    exe = shutil.which("c1541")
    if exe:
        return [exe]
    if shutil.which("flatpak"):
        return ["flatpak", "run", "--command=c1541", "net.sf.VICE"]
    raise SystemExit("ERROR: c1541 not found (install VICE or net.sf.VICE Flatpak)")


def main():
    if not PRG.is_file():
        raise SystemExit(f"ERROR: {PRG} not found. Build PRG first.")

    bmp_files = sorted((REPO / "gfx" / "bmp").glob("SCENE[0-9][0-9].BMP"))
    if len(bmp_files) != 30:
        raise SystemExit(f"ERROR: expected 30 SCENE??.BMP files, found {len(bmp_files)}")

    SCENES_TMP.mkdir(parents=True, exist_ok=True)
    try:
        scene_args = []
        for bmp in bmp_files:
            sid = bmp.stem.replace("SCENE", "")
            raw = bmp.read_bytes()
            if len(raw) < 4002:
                raise SystemExit(f"ERROR: {bmp} too small ({len(raw)} bytes)")
            out = SCENES_TMP / sid
            out.write_bytes(raw[:4002])
            scene_args += ["-write", str(out), sid]

        if D64.exists():
            D64.unlink()

        cmd = find_c1541() + [
            "-format", "dark curly 64,64", "d64", str(D64),
            "-attach", str(D64),
            "-write", str(PRG), "dark64",
        ] + scene_args

        res = subprocess.run(cmd, capture_output=True)
        if res.returncode != 0:
            sys.stderr.write(res.stdout.decode("latin1", errors="replace"))
            sys.stderr.write(res.stderr.decode("latin1", errors="replace"))
            raise SystemExit(res.returncode)

        lst = subprocess.run(
            find_c1541() + ["-attach", str(D64), "-list"],
            capture_output=True,
            check=True,
        )
        listing = lst.stdout.decode("latin1", errors="replace")
        print(listing.strip())
        if "blocks free" not in listing:
            raise SystemExit("ERROR: failed to verify D64 directory listing")
    finally:
        shutil.rmtree(SCENES_TMP, ignore_errors=True)


if __name__ == "__main__":
    main()

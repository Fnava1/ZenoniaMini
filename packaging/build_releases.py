#!/usr/bin/env python3
"""Build OnionOS BYOD and FULL release ZIPs for Zenonia 1 and Zenonia 3."""

import os
import time
import zipfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
DIST = os.path.join(ROOT, "dist")


def add_file(zf: zipfile.ZipFile, src_path: str, arc_name: str, executable: bool = False) -> None:
    with open(src_path, "rb") as f:
        data = f.read()
    if arc_name.endswith((".sh", ".port")):
        data = data.replace(b"\r\n", b"\n")
    zi = zipfile.ZipInfo(arc_name, time.localtime()[:6])
    zi.compress_type = zipfile.ZIP_DEFLATED
    zi.create_system = 3  # Unix
    zi.external_attr = (0o100755 if executable else 0o100644) << 16
    zf.writestr(zi, data)


def build_game_zips(
    game_label: str,
    pkg_dir: str,
    game_dir_name: str,
    wrapper_src: str,
    wrapper_name: str,
    extra_full_files: list[str],
) -> None:
    os.makedirs(DIST, exist_ok=True)
    for mode in ("BYOD", "FULL"):
        out_zip = os.path.join(DIST, f"{game_label}-MiyooMiniPlus-Port-{mode}.zip")
        with zipfile.ZipFile(out_zip, "w", compression=zipfile.ZIP_DEFLATED) as zf:
            for dirpath, _, filenames in os.walk(pkg_dir):
                for fn in sorted(filenames):
                    full = os.path.join(dirpath, fn)
                    rel = os.path.relpath(full, pkg_dir).replace("\\", "/")
                    is_exec = rel.endswith((".sh", ".port"))
                    add_file(zf, full, rel, executable=is_exec)
            add_file(
                zf,
                wrapper_src,
                f"Games/{game_dir_name}/{wrapper_name}",
                executable=True,
            )
            if mode == "FULL":
                for data_file in extra_full_files:
                    src = os.path.join(ROOT, data_file)
                    if os.path.isfile(src):
                        add_file(zf, src, f"Games/{game_dir_name}/{os.path.basename(data_file)}")
                    else:
                        print(f"[WARN] Missing FULL data file: {src}")
        sz_mb = os.path.getsize(out_zip) / (1024 * 1024)
        print(f"Created {os.path.relpath(out_zip, ROOT)} ({sz_mb:.2f} MB)")


def main() -> None:
    build_game_zips(
        game_label="Zenonia1",
        pkg_dir=os.path.join(ROOT, "packaging", "z1", "PORTS"),
        game_dir_name="Zenonia1",
        wrapper_src=os.path.join(ROOT, "build", "zenonia1_wrapper.stripped"),
        wrapper_name="zenonia1_wrapper",
        extra_full_files=["Zenonia1.apk"],
    )
    build_game_zips(
        game_label="Zenonia2",
        pkg_dir=os.path.join(ROOT, "packaging", "z2", "PORTS"),
        game_dir_name="Zenonia2",
        wrapper_src=os.path.join(ROOT, "build", "zenonia2_wrapper.stripped"),
        wrapper_name="zenonia2_wrapper",
        extra_full_files=["Zenonia 2.apk"],
    )
    build_game_zips(
        game_label="Zenonia3",
        pkg_dir=os.path.join(ROOT, "packaging", "z3", "PORTS"),
        game_dir_name="Zenonia3",
        wrapper_src=os.path.join(ROOT, "build", "zenonia3_wrapper.stripped"),
        wrapper_name="zenonia3_wrapper",
        extra_full_files=["Zenonia 3.apk", "ZENONIA 3 v1.2.1.ipa"],
    )


if __name__ == "__main__":
    main()

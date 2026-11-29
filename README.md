# ZenoniaMini

Native ARMv7-A compatibility wrapper and OnionOS Port for **Zenonia 3: The Midgard Story** (`Zenonia 3.apk`) on the **Miyoo Mini Plus** (SigmaStar SSD202D, Cortex-A7, 128 MB RAM).

> **BYOD (Bring Your Own Data):** This repository contains only the clean-room loader, hardware shims, and OnionOS packaging scripts. No proprietary `.apk`, `.ipa`, `.so`, or game assets are included.

---

## Features
- **Bionic / JNI / GLES1 Shim**: Loads `libzenonia3.so` directly from `Zenonia 3.apk` with custom Bionic symbol bridging, `FalsoJNI`, and software RGB565 GLES1 texture presentation.
- **NEON Triple-Buffered Display**: Dedicated async presenter thread with ARM NEON 180° flip/blit and tear-free `FBIOPAN_DISPLAY` page flipping.
- **Display Modes (`SIZE`)**:
  - `NATIVE` (`400×300 → 640×480`, default)
  - `STRETCHED` (`400×240 → 640×480`)
  - `ORIGINAL` (`400×240` letterboxed)
- **Full Physical Controls & HUD Badges**: Last-Input Priority 4-way D-Pad, direct quick-slot mapping (`B / Y / X / L1 / R1 / R2` + `SELECT` bar rotation) with `15×15` on-screen button badges.
- **Controller-First Menu UX**: Native D-Pad navigation and visual selection highlights across `STATUS`, `EQUIP`, `INVEN` (including item action bar `EQUIP ON / MOVE / DESTROY / REPAIR`), `SKILL`, and `SYS`, plus a custom `640×480` `OPTION` menu.
- **Hardware Rumble & Audio**: Non-blocking `gpio48` (active-low) vibration on `M_ONVIBRATE`, and SDL 1.2 audio via OnionOS `KillAudioserver=1`.
- **Optional HD Title/Menus**: Supports `ZENONIA 3 v1.2.1.ipa` alongside `Zenonia 3.apk` for `640×480` title and options assets.

---

## Installation (OnionOS Ports)

1. Download the `Zenonia3-MiyooMiniPlus-Port-BYOD.zip` release (or build `zenonia3_wrapper` and combine with `packaging/PORTS/`).
2. Extract its contents into `/mnt/SDCARD/Roms/PORTS/` on your microSD card (keeping `Games/`, `Shortcuts/`, and `Imgs/`).
3. Copy your own **`Zenonia 3.apk`** into `/mnt/SDCARD/Roms/PORTS/Games/Zenonia3/`.
4. *(Optional)* Copy **`ZENONIA 3 v1.2.1.ipa`** into `/mnt/SDCARD/Roms/PORTS/Games/Zenonia3/` for HD title/menu graphics.
5. On your Miyoo Mini Plus, open **Games → Ports**, press **SELECT → Refresh all roms**, and launch **Action RPG → Zenonia 3**.

---

## Building from Source

Requires Docker with the Miyoo Mini toolchain (`aemiii91/miyoomini-toolchain:latest`):

```sh
docker run --rm -v "${PWD}:/workspace" -w /workspace aemiii91/miyoomini-toolchain:latest \
  cmake -B build -DCMAKE_TOOLCHAIN_FILE=cmake/miyoo-toolchain.cmake
docker run --rm -v "${PWD}:/workspace" -w /workspace aemiii91/miyoomini-toolchain:latest \
  cmake --build build -j 4
```

The compiled binary is output to `build/zenonia3_wrapper`.

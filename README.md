# ZenoniaMini

Native ARMv7-A compatibility wrapper and OnionOS Port for **Zenonia 3: The Midgard Story "Remastered"** (`Zenonia 3.apk`) on the **Miyoo Mini Plus**.

---

## Notes
- **Display Modes (`SIZE`)**:
  - `NATIVE` (`400×300 → 640×480`, default)
  - `STRETCHED` (`400×240 → 640×480`)
  - `ORIGINAL` (`400×240` letterboxed)
- **Optional HD Title/Menus**: Supports `ZENONIA 3 v1.2.1.ipa` alongside `Zenonia 3.apk` for `640×480` title and options assets.

---

## Controls (Miyoo Mini Plus)

| Button | In-Game | Menus |
| :--- | :--- | :--- |
| **D-Pad** | Move | Navigate |
| **A** | Attack / Interact | Confirm / Select |
| **B** | Quick-Slot 1 | Cancel / Back |
| **Y / X / L1 / R1 / R2** | Quick-Slots 2–6 | — |
| **SELECT** | Rotate Quick-Slot bar | — |
| **START** | Open In-Game Menu / Pause | Close / Resume |

---

## Installation

1. Download the last release (or build `zenonia3_wrapper` and combine with `packaging/PORTS/`).
2. Extract its contents into `/mnt/SDCARD/Roms/PORTS/` on your microSD card.
3. *(Optional)* Copy your own **`Zenonia 3.apk`** into `/mnt/SDCARD/Roms/PORTS/Games/Zenonia3/`.
4. *(Optional)* Copy **`ZENONIA 3 v1.2.1.ipa`** into `/mnt/SDCARD/Roms/PORTS/Games/Zenonia3/` for HD title/menu graphics.
5. On your Miyoo, open **Games → Ports**, press **Import Ports**, and launch **Action RPG → Zenonia 3**.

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

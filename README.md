# ZenoniaMini

ARMv7-A wrappers for **Zenonia 1 "Remastered"**, **Zenonia 2 "Remastered"** and **Zenonia 3: The Midgard Story "Remastered"** on the **Miyoo Mini Plus** (OnionOS).

---

## Notes
Be careful! The bug testing period wasn't long enough to confirm that the three games play seamlessly. Report any bugs you encounter.

### Zenonia 1 
- **Display**: Native `320×240` scaled **2× integer (`640×480`)**

### Zenonia 2 
- **Display**: Native `400×300 → 640×480` 

### Zenonia 3 
- **Display Modes (`SIZE`)**:
  - `NATIVE` (`400×300 → 640×480`, default)
  - `STRETCHED` (`400×240 → 640×480`)
  - `ORIGINAL` (`400×240` letterboxed)
- **Optional HD Title/Menus**: Supports `ZENONIA 3 v1.2.1.ipa` alongside `Zenonia 3.apk` for `640×480` title and options assets.

---

## Controls 

### Zenonia 1
| Button | In-Game | Menus |
| :--- | :--- | :--- |
| **D-Pad** | Move | Navigate |
| **A** | Attack / Interact | Confirm / Select |
| **B / Y / X / R1** | Quick-Slots 1–4 | **B**: Cancel / Back |
| **L1 / R1** | — | Previous / Next Tab |
| **R2** | Toggle Map | — |
| **SELECT** | Rotate Quick-Slot bar | — |
| **START** | Open In-Game Menu / Pause | Close / Resume |
| **MENU** | Clean Exit | Clean Exit |

### Zenonia 2
| Button | In-Game | Menus |
| :--- | :--- | :--- |
| **D-Pad** | Move | Navigate |
| **A** | Attack / Interact | Confirm / Select |
| **B / Y / X / R1** | Quick-Slots 1–4 | **B**: Cancel / Back |
| **L1 / R1** | — | Previous / Next Tab |
| **L1** | Fairy ability | — |
| **SELECT** | Rotate Quick-Slot bar | — |
| **START** | Open In-Game Menu / Pause | Close / Resume |
| **MENU** | Clean Exit | Clean Exit |

### Zenonia 3
| Button | In-Game | Menus |
| :--- | :--- | :--- |
| **D-Pad** | Move | Navigate |
| **A** | Attack / Interact | Confirm / Select |
| **B** | Quick-Slot 1 | Cancel / Back |
| **Y / X / L1 / R1 / R2** | Quick-Slots 2–6 | — |
| **SELECT** | Rotate Quick-Slot bar | — |
| **START** | Open In-Game Menu / Pause | Close / Resume |
| **MENU** | Clean Exit | Clean Exit |

---

## Installation (BYOD)

1. Download the release ZIP for your game (`ZenoniaX-MiyooMiniPlus-Port-BYOD.zip`) or build from source.
2. Extract its contents into `/mnt/SDCARD/Roms/PORTS/` on your microSD card.
3. Copy your own APK/IPA data files:
   - **Zenonia 1:** copy **`Zenonia1.apk`** into `/mnt/SDCARD/Roms/PORTS/Games/Zenonia1/`.
   - **Zenonia 2:** copy **`Zenonia2.apk`** into `/mnt/SDCARD/Roms/PORTS/Games/Zenonia2/`.
   - **Zenonia 3:** copy **`Zenonia 3.apk`** (and optionally **`ZENONIA 3 v1.2.1.ipa`** for HD title/menu graphics) into `/mnt/SDCARD/Roms/PORTS/Games/Zenonia3/`.
4. On your Miyoo, open **Games → Ports**, press **SELECT → Refresh all roms** (or **Import Ports**), and launch **Action RPG → Zenonia x**.

## Installation (FULL)

1. Download the release ZIP for your game (`ZenoniaX-MiyooMiniPlus-Port-FULL.zip` or `ZenoniaMini-FULL.zip`).
2. Extract its contents into `/mnt/SDCARD/Roms/PORTS/` on your microSD card.
3. On your Miyoo, open **Games → Ports**, press **SELECT → Refresh all roms** (or **Import Ports**), and launch **Action RPG → Zenonia x**.

---

## Building from Source

Requires Docker with the Miyoo Mini toolchain (`aemiii91/miyoomini-toolchain:latest`):

```sh
docker run --rm -v "${PWD}:/workspace" -w /workspace aemiii91/miyoomini-toolchain:latest \
  cmake -B build -DCMAKE_TOOLCHAIN_FILE=cmake/miyoo-toolchain.cmake
docker run --rm -v "${PWD}:/workspace" -w /workspace aemiii91/miyoomini-toolchain:latest \
  cmake --build build -j 4
```

Compiled binaries are output to `build/zenonia1_wrapper` and `build/zenonia3_wrapper`.

To strip release binaries and generate OnionOS release ZIPs in `dist/`:

```sh
docker run --rm -v "${PWD}:/workspace" -w /workspace aemiii91/miyoomini-toolchain:latest \
  bash -c "cp build/zenonia1_wrapper build/zenonia1_wrapper.stripped && cp build/zenonia3_wrapper build/zenonia3_wrapper.stripped && /opt/miyoomini-toolchain/bin/arm-linux-gnueabihf-strip --strip-all build/zenonia1_wrapper.stripped build/zenonia3_wrapper.stripped"
python packaging/build_releases.py
```

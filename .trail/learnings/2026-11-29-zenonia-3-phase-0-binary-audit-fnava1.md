---
title: "Zenonia 3 Phase 0 Binary Audit & Project Direction"
author: Fnava1
date: 2026-11-29
touches:
  - AGENTS.md
  - Zenonia 3.apk
---

## Decided
- Zenonia 3.apk Phase 0 binary audit:
  - lib/armeabi-v7a/libgameDSO.so (1.96 MB) is ELF32 ARM, UNSTRIPPED (8,872 exported symbols), e_flags=0x05000200 (soft-float ABI). All bridged float-taking functions from hard-float wrapper MUST use __attribute__((pcs("aapcs"))).
  - Single-threaded engine (0 pthread_* imports). Internal renderer works in 16-bit RGB565 (GxGetScreenBPP, Screen_FADEOUT16_16, Screen_RGBBLEND16_16).
  - Only 82 external imports total: 23 GLES 1.1 symbols (glOrthof, glTexImage2D, glTexSubImage2D, glDrawArrays, glVertexPointer, glTexCoordPointer, glColorPointer, glNormalPointer, glBindTexture, glGenTextures, glActiveTexture, glEnable/Disable, glEnableClientState/DisableClientState, glMatrixMode, glLoadIdentity, glClear, glClearColorx, glTexParameterx, glTexEnvf, glHint, glViewport) and 59 standard C/Bionic symbols.
  - JNI contract is exclusively against Java class com/gamevil/nexus2/Natives (13 native exports; callbacks include OnSoundPlay(I,I,Z), OnStopSound(), GWSwapBuffers(), readAssete(String), loadFile/saveFile, isAssetExist/isFileExist, getAbsolueFilePath, handleCletEvent(I,I,I,I)).
  - UIControllerView already has physical key handling (onKeyDown/onKeyUp -> getHalKeyCode -> handleCletEvent).
- User project direction confirmed:
  - Docker toolchain (aemiii91/miyoomini-toolchain) + real Miyoo Mini Plus hardware available for testing.
  - Target native 4:3 (640x480) rendering without stretching.
  - On-console installer/BYOD from Zenonia 3.apk is priority #1 (PC tool secondary).
  - 100% physical button controls priority; virtual cursor only as last resort.

## Watch out
- Note typo in Gamevil's JNI method name: `readAssete` (with trailing 'e') and `getAbsolueFilePath` (missing 't') and `NativeHandleInAppBiiling` (double 'i') — FalsoJNI lookup table must match exact spelling.

---
title: "Phase 1 Complete: isAssetExist Size & Single-Quad GLES1 Pipeline"
author: Fnava1
date: 2026-11-29
touches:
  - AGENTS.md
  - CMakeLists.txt
  - cmake/miyoo-toolchain.cmake
  - src/apk/apk_reader.c
  - src/apk/apk_reader.h
  - src/gles/gles1_shim.c
  - src/gles/gles1_shim.h
  - src/jni/falso_jni.c
  - src/jni/falso_jni.h
  - src/loader/bionic_bridge.c
---

## Decided
- Phase 1 bootstrap completed cleanly on real Miyoo Mini Plus (exit 0, 5 frames rendered).
- Critical FalsoJNI discovery: `Natives.isAssetExist(String)` and `Natives.isFileExist(String)` MUST return the **file size in bytes** (0 if missing), NOT boolean `1`! Returning `1` caused `libgameDSO.so` to allocate/copy only 1 byte via `readAssets`, crashing in `CGxZeroPZDParser::DecodeHeader`.
- Rendering architecture discovery from Phase 1 output: `libgameDSO.so` renders internally to a 16-bit RGB565 software framebuffer (`CGsGraphics::FlushLCD`), then issues ONLY `1 glClear + 1 glTexSubImage2D + 1 glDrawArrays` per frame!
- Automated deploy-and-test loop works via PowerShell `SSH_ASKPASS` (`$env:TEMP\empty_askpass.bat`) + `ssh -m hmac-sha1 -o HostKeyAlgorithms=+ssh-rsa -o PubkeyAcceptedAlgorithms=+ssh-rsa` piping `build/zenonia3_wrapper` over stdin (since Dropbear on OnionOS lacks `scp`).

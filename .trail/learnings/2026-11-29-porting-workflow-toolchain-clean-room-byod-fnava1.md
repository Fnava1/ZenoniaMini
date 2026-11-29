---
title: "Porting Workflow, Toolchain, Clean-Room BYOD & Prior Projects"
author: Fnava1
date: 2026-11-29
touches:
  - AGENTS.md
  - Zenonia 3.apk
---

## Decided
- Cross-compilation toolchain: Docker image aemiii91/miyoomini-toolchain:latest with arm-linux-gnueabihf-gcc/g++, flags: -march=armv7-a -mtune=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=hard -O3 -fomit-frame-pointer (add -ffast-math / -fno-rtti -fno-exceptions only when codebase permits). Strip release binaries with arm-linux-gnueabihf-strip --strip-all.
- Clean-Room BYOD (Bring Your Own Data) policy: NEVER commit proprietary game assets (.apk, .pak, .dat, .win, .ogg, ROMs) or Windows .exe packers (like PEtite-packed tools that trigger SmartScreen/AV false positives) to Git.
- Packaging & onboarding: provide zero-dependency Python/Tkinter PC packager (non-destructive staging in temp dir, POSIX 0755 permissions stamped in ZIP) and/or an on-device C/SDL2/fb0 setup wizard (setup_miyoo) for first-boot extraction/conversion.
- Repo hygiene: keep AI review/planning artifacts (AGENTS.md, GEMINI.md, *_report.md, etc.) out of public release commits if publishing, and keep wiki/research docs organized.
- Prior ported projects in C:\DEV\WIKI for reference: miyoo64 (12 N64 decomps: SM64, MK64, DKR, OoT, 007, F-Zero X, SF64, Paper Mario, SSB, Perfect Dark, MM, HM64), mk64-miyoomini (Dreamcast C base + MI_GFX + savestate.ld), Yabadabadoo (Sega Saturn Yabause fork), Zuma Deluxe (PopCap SexyAppFramework), Plants vs. Zombies GOTY (PvZ-Portable C++17), Risk of Rain 2013 (butterscotch GMS 1.4 C runtime).
- Current workspace C:\DEV\zenonia contains Zenonia 3.apk — target is porting Zenonia 3 to Miyoo Mini / OnionOS.

## Tried and ruled out
- Including unsigned PEtite-packed .exe tools in Git: triggers Microsoft SmartScreen and Trojan false positives; fetch on-demand or convert natively on-device in C.
- Git submodules for heavily customized engine forks: causes detached HEAD and desynced CI; prefer autonomous monorepo when modifying engine internals for Miyoo hardware.

## Watch out
- Always verify .gitignore leading slashes (e.g. /BinaryName vs BinaryName) so tracked prebuilt ARM binaries in bin/ are not accidentally ignored.
- On-device C++ decomp/runtime ports must guard against NULL pointer dereferences, integer/float division by zero (SIGFPE on ARM), stack/heap buffer overruns in software blitters, and reentrant widget/modal destruction (use deferred state transitions instead of synchronous teardown inside event callbacks).

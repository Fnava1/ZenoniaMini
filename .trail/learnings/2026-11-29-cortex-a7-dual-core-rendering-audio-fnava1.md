---
title: "Cortex-A7 Dual-Core, Rendering, Audio & RAM Architecture"
author: Fnava1
date: 2026-11-29
touches:
  - AGENTS.md
  - Zenonia 3.apk
---

## Decided
- Dual-core Cortex-A7 optimization: pin main game/simulation loop to Core 0 and offload presentation/scaling/180°-rotation/audio or secondary workers to Core 1 (pthread_setaffinity_np / sched_setaffinity) using ping-pong double buffers and pthread_cond or spin-yield + private futex (<0.5 us handoff).
- Memory budget (<80-85 MB RSS): use 16-bit textures (RGB565 for opaque/framebuffer, ARGB4444 for alpha sprites/atlases), stream audio (Vorbis Tremor or 22.05 kHz mono) instead of decoding full WAVs into RAM, and pack loose assets into single archives (.pak/.bin) to avoid FAT32 MicroSD random-I/O stalls.
- Zero disk I/O in the hot game loop: log to an in-RAM ring buffer (e.g. 32 KB) and only flush to SD on fatal crash signals; silence stdout/stderr in launch.sh.
- ARMv7 in-order & NEON best practices: keep VFP/NEON ops inside vector registers (avoid vmov rX, sX stalls), align buffers strictly (4/8/16 bytes), preload next iteration data to avoid load-use stalls, avoid over-inlining hot functions past the 32 KB L1 I-cache (use noinline for specialized scanline plotters), and prefer register arithmetic/small LUTs over large memory tables.
- Audio subsystem: kill/isolate OnionOS audioserver (or use KillAudioserver=1 in launch_standalone.sh), let Linux CFS schedule SDL audio dynamically (do NOT pin audio to Core 1 alongside the video scaler), and use lock-free SPSC queues or PI-loop resampling (Miyoo LCD actual refresh is ~59.68 Hz, not 60.00 Hz).

## Tried and ruled out
- Depth prepass (Z-prepass) in software rendering: doubles DDR3 bandwidth; use front-to-back sorting + Early-Z span rejection instead.
- Two-pass full-screen bilinear downscaling in RAM: saturates DDR3 (~4 MB/frame); use 1-pass fused NEON downscaling (e.g. vrhaddq_u8 in L1 cache) or Sharp Bilinear LUTs with w1==0 fast-path.
- Pre-downscaling logical 2D assets on disk when the engine uses a fixed logical coordinate space: causes double-downscaling; keep assets 1:1 and scale only at presentation.

## Watch out
- SigmaStar MMA contiguous DMA memory is NOT automatically freed by Linux on process exit; always free all MI_GFX/MMA allocations on exit/signal handlers.
- MI_GFX 2D blitter hangs the OS on negative/clipped screen coordinates and has high ioctl overhead for small glyphs: draw small text/edge-clipped rects on CPU, large panels on MI_GFX.

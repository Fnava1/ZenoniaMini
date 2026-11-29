---
title: "Miyoo Mini Hardware, Kernel & Multi-Model Profile"
author: Fnava1
date: 2026-11-29
touches:
  - AGENTS.md
  - Zenonia 3.apk
---

## Decided
- Target hardware family is Miyoo Mini (v1-v3, v4, Plus, Mini Flip) on SoC SigmaStar SSD202D: Dual-core ARMv7-A Cortex-A7 (in-order, 32KB L1D/L1I), NEON + VFPv4 (32-bit hard float), 128 MB DDR3 SiP (~80-95 MB usable userland), NO 3D GPU (only 2D blitter MI_GFX), Linux 4.9.84 (OnionOS) with CONFIG_HZ=100 (10 ms scheduler tick) and no CONFIG_ADVISE_SYSCALLS.
- Display panels are physically mounted inverted 180°: 640x480 IPS on Mini v1-v3 and Mini Plus; 752x560 IPS on Mini v4 and Mini Flip (requires dynamic centering offsets ((xres-640)/2, (yres-480)/2) -> (56, 40) or FullResolution=1 + dimmed backdrop).
- Safe CPU overclocking differs by model (never hardcode one clock): Miyoo Mini Plus (MY354) supports 1500-1800 MHz (AXP223 PMIC); Miyoo Mini v1-v4 (MY282/MY283) and Mini Flip (MY284/MY285) must be capped at 1200-1400 MHz via OnionOS cpuclock.
- Detect Plus vs Classic using 4-tier fallback (do NOT rely only on /sys/class/net/wlan0 since axp_test wifioff cuts Wi-Fi power): 1) /tmp/deviceModel == 354, 2) /customer/app/axp_test exists, 3) /mnt/SDCARD/.tmp_update/bin/axp 0 succeeds, 4) /proc/cmdline "plus" or wlan0.

## Tried and ruled out
- Swap files/partitions on MicroSD: strictly prohibited (causes flash wear and kernel locks).
- Relying on madvise(MADV_WILLNEED): returns ENOSYS (-38) on Miyoo Linux 4.9; use direct ARM EABI syscall __NR_readahead (225) instead.
- Relying on usleep/nanosleep for <10 ms frame pacing: CONFIG_HZ=100 rounds sleeps to ~10 ms; use hybrid wait (usleep only if >12 ms remaining, then clock_gettime(CLOCK_MONOTONIC) + sched_yield()).

## Watch out
- OnionOS keymon drops CPU to 400 MHz (powersave) on SIGSTOP/POWER sleep and often fails to restore PLL on wake; run a 250-500 ms watchdog thread detecting monotonic jumps >1000-1200 ms to restore governor/clock/cpu1 via POSIX sysfs writes (never system()/fork()).
- Never use FBIO_WAITFORVSYNC blindly on Mini Plus/Flip without validating 3 consecutive 14-20 ms intervals (some SigmaStar drivers block ~40 ms causing 50% slow-motion).

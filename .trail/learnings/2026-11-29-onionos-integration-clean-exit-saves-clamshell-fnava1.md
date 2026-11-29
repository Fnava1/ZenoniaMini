---
title: "OnionOS Integration, Clean Exit, Saves & Clamshell"
author: Fnava1
date: 2026-11-29
touches:
  - AGENTS.md
  - Zenonia 3.apk
---

## Decided
- OnionOS Ports integration: use the Pure Ports Collection layout (/Roms/PORTS/Games/<Name>/, /Roms/PORTS/Shortcuts/<Genre>/<Name>.port, /Roms/PORTS/Imgs/<Name>.png).
- Static .port parsing rule: OnionOS import.sh / launch_standalone.sh uses naive grep on .port files. GameDataFile= MUST appear on a single static line (no if/else); use GameDataFile="launch.sh" for self-installing ports or wildcards like "main*.pak".
- Black-screen-on-exit prevention (especially Classic MM v1-v4): 1) Set ONION_PORT=1 and touch /tmp/disable_menu_button in .port (remove on exit) to prevent keymon race; 2) Never call exit(0) or _exit(0) in loops/signal handlers—use a volatile sig_atomic_t flag so SDL_Quit(), ALSA close, and FBIOPAN_DISPLAY (xoffset=0, yoffset=0) run cleanly; 3) Never dd /dev/zero to /dev/fb0 on exit; 4) Never start audioserver & unconditionally in launch.sh if launch_standalone.sh (ONION_PORT=1) already manages it (causes MI_AO kernel deadlock).
- Atomic save durability: write saves/states to .tmp, fflush() + fsync(fileno()), then POSIX rename(). For auto-resume save states, include magic/version/CRC32 and delete the state file immediately after successful restore to prevent death loops.
- Power/Battery/Clamshell resiliency: trap cleanup EXIT INT TERM HUP in launch.sh (restore 1200 MHz ondemand, sync FS); optionally monitor /dev/input/event* for KEY_POWER down (save in ~50 ms before OnionOS 1.4s SIGTERM) and EV_SW / SW_LID on Miyoo Mini Flip (save + pause + mute audio on lid close; keep paused on lid open).

## Tried and ruled out
- Direct fopen("w+b") for saves: truncates save to 0 bytes if battery is pulled or power drops.
- Unconditional exit(0) on SELECT+START or SIGTERM: leaves /dev/fb0 panned (yoffset != 0) and MI_DISP/ALSA locked, causing permanent black screen returning to MainUI.

## Watch out
- Physical MENU button sends SDLK_HOME (scancode 102) or SDLK_RALT (scancode 100), not SDLK_ESCAPE—map both to Escape/Menu.
- Double-buffer batmon flicker: OnionOS batmon draws directly to one fb page; create /tmp/hasBatteryDisplay if drawing your own battery indicator in both buffers.

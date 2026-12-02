Majistic NX — Majin and the Forsaken Kingdom (PAL 0.0.0.3, Title ID 4E4D0816)
=============================================================================

Native Nintendo Switch static recompilation built on ReXGlue v0.10.0 + reNut + plume (deko3d).
No game assets or shaders are redistributed; supply your own PAL (Media ID 67BD87EF) files.

SD Card Layout
--------------
sdmc:/switch/majistic-nx/
  majistic-nx.nro        Switch executable (everyday deko3d build)
  majin.toml             Player & diagnostic overrides (built-in Switch defaults are compiled into the NRO)
  deko3d_glsl.bin        Pre-translated GLSL package (required for release NRO; optional for everyday NRO)
  deko3d_shaders.bin     Precompiled DKSH variant cache (avoids runtime uam stalls on Switch)
  game_root/             Extracted Xbox 360 PAL 0.0.0.3 disc files:
                           default.xex
                           finalizedXBox360/ (or KB/, system/, etc. directly under game_root/)
  configs/               Alternative profiles (copy over majin.toml to use):
                           majin_play.toml     clean gameplay (FPS overlay off, log_level = "warn")
                           majin_profile.toml  stock-clock CPU sampling profiler + 10 s reNut telemetry

Recommended Launch (39-bit Sphaira Forwarder — 4 Cores & Full RAM)
------------------------------------------------------------------
Launch majistic-nx.nro through a 39-bit Address Space forwarder created in Sphaira (Title Takeover /
full RAM ~3.2 GB, 4 CPU cores). Do NOT launch in Applet Mode.

In-Game Menu & Logs
-------------------
- Open in-game menu: L + R + MINUS (configurable via input_menu_combo in majin.toml)
- Logs written to: sdmc:/switch/majistic-nx/logs/rex/ (reNut 10 s FPS/CPU/GPU/heap telemetry)
  and sdmc:/switch/majistic-nx/deko3d.log

# Majistic NX Web Installer (`gh-pages` branch)

Clean-room browser-based Nintendo Switch package installer for **[Majistic NX](https://github.com/kelvynzucco/majistic-nx)** (*Majin and the Forsaken Kingdom*, Xbox 360 **European / PAL `0.0.0.3`**, Media ID `67BD87EF`).

Built on [`ChanseyIsTheBest/renut_nx_ultimate_installer`](https://github.com/ChanseyIsTheBest/renut_nx_ultimate_installer) (GPL-3.0).

## How to Use

1. Open the hosted installer page in **Chrome, Edge, or Firefox**:
   `https://kelvynzucco.github.io/majistic-nx/`
2. Select your own Xbox 360 **`.iso`** disc image of *Majin and the Forsaken Kingdom* (**European / PAL `0.0.0.3`**) — or the extracted folder containing `default.xex` and `finalizedXBox360/`.
3. Keep **"Compile the shaders for the Switch here"** checked (recommended) and click **`Create majistic-nx.zip`**.
   - Everything runs 100% locally inside your browser (nothing is uploaded).
   - All 711 disc shader containers are extracted from your copy (`default.xex`, `HexaEngineXbox.knl`, `start.pak`, `eff.pak`, `static.pak`), translated to `deko3d_glsl.bin`, and precompiled with `uam` into `deko3d_shaders.bin` alongside the 25 runtime shaders carried by the NRO.
   - Packs all 11,309 game assets into a single contiguous `game_root/game_root.vfs` (`RXVFS001`) container beside `game_root/default.xex` — only **6 files total** in `switch/majistic-nx/` for fast ~1-minute USB/SD copying and instant boot (no loose-file directory scan).
4. Extract `majistic-nx.zip` to the root of your Nintendo Switch microSD card (`sdmc:/switch/majistic-nx/`).
   - **Save backup note:** Your saves and achievements are stored inside `sdmc:/switch/majistic-nx/renut/` (and your settings in `majin.toml`). When updating or doing a clean reinstall, back up `renut/` (or keep it in place — the generated zip does not overwrite `renut/` or `majin.toml`).
5. In **Sphaira**, select `majistic-nx`, press **X** → **Install Forwarder**, ensure **Address Space** is set to **39-bit**, create the forwarder, and launch from the Switch Home Screen.
6. Hold **`L + R + (-)`** in-game to open the Quick Menu (`Settings | Achievements | Controls | Credits`).

## Zero-Asset Policy

This repository contains **no copyrighted game assets**: no `default.xex`, no `.pak`/`.knl`/`.gtd`/`.wmv` files, no game shader microcode, and no translated game shader packages (`deko3d_glsl.bin` / `deko3d_shaders.bin`). All game data is read strictly from the player's own copy in their browser.

## Local Testing & Rebuilding a Release

```bash
# 1. Sync shader passes from the port repository
python tools/sync_from_base.py --base ../majistic-nx

# 2. Populate release/ from a BANJO_RENUT_RELEASE_SHADERS=ON Switch NRO
python tools/make_release.py \
  --port ../majistic-nx \
  --nro ../majistic-nx/app/out/switch-pgo-use/renut.nro \
  --game "<path-to-clean-PAL-disc-folder>" \
  --records "<path-to-majin_records.json>" \
  --pipeline-list "<path-to-pipeline_list.bin>" \
  --edition "European / PAL 0.0.0.3" \
  --version 1.0.0

# 3. Verify byte-for-byte shader parity and reference hashes
node test/full_node.mjs "<path-to-clean-PAL-disc-folder>" out.zip --reference \
  --native-glsl=../majistic-nx/out/deko3d_shaders/glsl_opt
python test/check_zip.py out.zip "<path-to-clean-PAL-disc-folder>"
python test/check_release.py

# 4. Serve locally for browser testing
python serve.py 8193 .
```

## License

GPL-3.0 (see [LICENSE](LICENSE) and [NOTICES.md](NOTICES.md)).

*Majin and the Forsaken Kingdom* is a trademark of Bandai Namco Entertainment / Game Republic. Nintendo Switch is a trademark of Nintendo. Xbox 360 is a trademark of Microsoft. This project is not affiliated with or endorsed by any of them.

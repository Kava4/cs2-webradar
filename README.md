# BadSync CS2 WebRadar

Live Counter-Strike 2 web radar with a matching in-game overlay.

Reads game memory on your PC and streams match data (players, bomb, grenades, round info) to a browser-based radar you can open locally or share on your LAN.

## Project layout

| Folder | Role |
|--------|------|
| [`client/`](client/) | C++ desktop app — memory reader, launcher GUI, in-game overlay |
| [`radar/`](radar/) | React radar UI + Node.js WebSocket relay server |
| [`dump/`](dump/) | Latest cs2-dumper output (reference for offsets) |

```
cs2.exe
  └─ ReadProcessMemory ─► AImSync WebRadar client
                              └─ WebSocket :22006
                                    └─ radar UI (browser :5173)
```

## Requirements

- [Node.js](https://nodejs.org/) 18+
- [Visual Studio 2022](https://visualstudio.microsoft.com/vs/community/) (or VS 2026) with **Desktop development with C++**
- [vcpkg](https://vcpkg.io/) (manifest mode — dependencies install on first build)
- Python 3 + Pillow (`py -3 -m pip install pillow`) — only for `generate-brand-assets.py` / `build-aio.ps1`

## Quick start (development)

### 1. Radar UI

```bash
cd radar
npm install
npm run dev
```

Open `http://localhost:5173` — the UI runs without CS2 and shows a waiting screen until a match starts.

### 2. Client

Open `client/cs2_webradar.sln` in Visual Studio, build **Release | x64**, run `client/release/BadSync_WebRadarCS2.exe`.

Launcher flow: **Start radar** → wait for CS2 → **Open in browser**.

## All-in-one build

Bundles the web server into the single `.exe`:

```powershell
cd client
.\build-aio.ps1   # or run the steps manually (see below)
# Rebuild Release|x64 in Visual Studio
```

Note: `build-aio.ps1` calls `python` — if Python is only on the `py` launcher, run `py -3 client/generate-brand-assets.py` first, then `cd radar && npm run build:all`, copy `radar/ws/release/aimsync_webradar_server.exe` to `client/`, and build the solution.

Output: `client/release/BadSync_WebRadarCS2.exe`

## Updating offsets after a CS2 game update

Schema field offsets resolve at runtime, but module-level offsets (`dwEntityList`, `dwGlobalVars`, `dwLocalPlayerController`, `dwGameTypes`, `dwNetworkGameClient`, interface offsets) come from a [cs2-dumper](https://github.com/a2x/cs2-dumper) dump and must be refreshed each major game build.

```bash
git clone https://github.com/a2x/cs2-dumper.git
cd cs2-dumper && cargo build --release
# launch CS2 to the main menu, then:
./target/release/cs2-dumper.exe -o output
```

Then copy:

- `output/offsets.hpp` → `client/src/sdk/dump_offsets.hpp`
- `output/interfaces.hpp` → `client/src/sdk/dump_interfaces.hpp`
- all of `output/` → `dump/` (reference)

Verify with `output/info.json` → `build_number` should match your game build (in-game `version` or steam.inf `ClientVersion`).

## Map assets

All map files live in **`client/data/<map>/`** (`data.json`, `radar.png`, `background.png`).

- **Build** copies `client/data` → `client/release/data/` (next to the exe)
- **Radar dev** runs `npm run sync:maps` to mirror into `radar/public/data/`
- **AIO build** (`client/build-aio.ps1`) syncs maps into the web bundle before packaging

Runtime copies from bundled `data/` into `%APPDATA%\AimSync\data\` when needed.

## Configuration

Stored in `%APPDATA%\AimSync\`:

| File | Purpose |
|------|---------|
| `config.json` | WebSocket IP, offsets, settings |
| `overlay.json` | Overlay layout + opacity/transparency settings |
| `data/<map>/` | Cached map assets (synced from `client/data`) |

## In-game overlay

Toggle with the **In-game overlay** button in the launcher.

| Key | Action |
|-----|--------|
| F8 | Show / hide overlay |
| DEL / F9 | Settings mode — drag radar/list, toggles, sliders |
| M | Toggle full-map box (settings mode) |

Overlay settings (persisted in `overlay.json`):

- **Window opacity** — whole-overlay alpha
- **Panel opacity** — radar background + enemy list
- **Map opacity** — map image alpha
- **True transparency** — per-pixel alpha (correct see-through). Turn off for the legacy color-key mode if you hit rendering issues.

## Sharing with friends

- **Share with friends** in the launcher copies `your_public_ip:5173`
- Forward **5173/tcp** (HTTP) and **22006/tcp** (WebSocket) on your router

## License

Copyright © AimSync. All rights reserved.

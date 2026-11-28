# Nebula Raiders

An original formation-shooter for ESP-Mosaico built on Raylib Lite Engine. A
swaying swarm of 26 aliens hovers above your ship; members peel off in looping
dives, firing as they come. Shoot them in formation for points, or catch them
mid-dive for double. Clear the swarm to advance; each wave dives sooner, more
often, faster and with tighter aim.

## How to play

- **Touch** the title screen to start.
- **Drag** anywhere to steer the ship horizontally.
- **Hold** your finger down to fire. Only one shot can be on screen at a time,
  so every miss counts.
- You start with 3 ships; bonus ships at 7,000 and every 15,000 after (max 6).
- After a death the next ship launches once the divers have cleared.

| Alien | Row | Hits | In formation | Diving |
| --- | --- | --- | --- | --- |
| Orb | top (4) | 2 (shield, then core) | 80 | 200 |
| Mantis | 2nd (6) | 1 | 50 | 100 |
| Wasp | lower (16) | 1 | 30 | 60 |

Orbs sometimes lead a raid with up to two Mantis escorts; if the Orb is shot
down, its escorts break off into their own attack runs. When five or fewer
aliens remain, the whole swarm dives continuously.

All art is procedural pixel art drawn in C with the engine's accelerated
rectangle and text primitives. There are no image or audio assets.

## Develop

From the workspace root:

```sh
python mosaico.py game sim --project projects/nebula_raiders
python mosaico.py game sim --project projects/nebula_raiders --headless --frames 120
python mosaico.py game build --project projects/nebula_raiders
python mosaico.py iris system-update --project projects/nebula_raiders
```

The Host simulator needs a C compiler (`gcc`/`clang` on `PATH`) and Pillow.
Run the model behaviour test (bot player, invariants, determinism) from this
directory:

```sh
gcc -std=c11 -Wall -Wextra -Werror -O2 -o build-host/test_app_game \
    components/app_game/test/test_app_game.c components/app_game/app_game.c -lm
build-host/test_app_game
```

Run `python mosaico.py recover` before first installation on a blank or
unverified device. New applications, changed layouts or external resources use
`iris system-update`. USB High-Speed remains owned by Iris.

## Layout

- `components/app_game`: pure C gameplay model (formation, dives, scoring, lives,
  phases). No graphics or hardware dependency; see its README for contracts.
- `components/app_game/test`: Host-only behaviour test, not part of firmware.
- `components/app_game_runtime`: Engine lifecycle/input adapter, state JSON and
  `game_view.c` renderer (sprites, starfield, HUD, screens).
- `components/app_game_runtime/private/game_config.h`: identity, viewport, tick rate.
- `main/game_entry.c`: selects the adapter for the Engine module ABI.
- `game.sim.json`: the sources shared by the Host simulator and firmware.

Dependencies flow `main -> app_game_runtime -> app_game`. The display has ~60 px
rounded corners, so the corner HUD stays inside a safe inset.

Host state JSON exposes `phase` (`title`/`playing`/`game_over`/`paused`), `tick`,
pointer fields, `score`, `hi_score`, `wave`, `lives`, `aliens_left`,
`player_alive` and `state_hash` for replay automation.

## Store release

`mosaico-ideas.json` describes the Mosaico Ideas listing (category Games).
`tools/gen_store.py` regenerates `store/icon.png`, `preview.png` and the
prebuilt bilingual device presentations in `store/device/`. To release, build the
bundle, then package and validate:

```sh
python mosaico.py project package --project projects/nebula_raiders --output dist/nebula_raiders-X.Y.Z.zip
python mosaico.py project validate dist/nebula_raiders-X.Y.Z.zip --json
```

Bump the version in both `CMakeLists.txt` (`project(... VERSION ...)`) and
`CONFIG_APP_PROJECT_VER` in `sdkconfig.defaults`, and add a `CHANGELOG.md` entry.

## License

Copyright 2026 Madhavan Kulukkallur. Licensed under the [Apache License 2.0](LICENSE).
The store presentation text is rendered from Noto Sans SC glyph subsets
(SIL Open Font License 1.1, see `store/OFL-NotoSansSC.txt`).

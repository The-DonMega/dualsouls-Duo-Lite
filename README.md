# Hollow Knight for the Retroid Pocket Duo Lite

Thank you to **Team Cherry** for Hollow Knight, if not for their craft you would not be here on this github page wanting to play this.

A version of [igawa6's dualsouls](https://github.com/igawa6/dualsouls), the dual-screen Android port of
Hollow Knight for the AYN Thor, changed to run on the Retroid Pocket Duo Lite (4 GB). It uses the same game data (Hollow Knight 1.5.12620, GOG or Steam).

You need your own copy of Hollow Knight on GOG or Steam.

This has only been tested on a Retroid Pocket Duo Lite (4 GB) running GammaOS Next Lite (Android 14).
Other devices and firmware are untested but can be assumed to function on similar devices, single screen mode is also an option for better performance but it was not the point of this port.

## Changes for The Duo lite Edition

Performance
- Multithreaded rendering is on.
- The top screen renders at 854x480, 1280x720 or 1920x1080. Default 1280x720.
- The frame rate cap is 30, 45 or 60. Default 45.
- The bottom screen renders at 800x600, 960x720 or 1280x960. Default 960x720.
- The dimmed copy of the game behind the bottom screen is replaced with black.
- Fewer helper threads: 2 by default, 1 or 4 can be chosen. The original uses 4, 1 was the fastest in tests.

The resolutions and the cap are set in the game's own **Options → Video** menu, apply immediately and are
remembered. The bottom screen setting replaces the Full Screen row. Helper Threads
is under **Advanced**.

Bottom screen
- Laid out for the 4:3 panel, with even margins on the Map, Inventory and Charms tabs.
- Text and icons are about 10% larger than the original layout on most of the screen.
- Long item descriptions shrink to fit their column.
- Quick save/load is easier to access

Fixes
- Saving works on devices whose storage does not support hard links. On these, the original could not
  update a save slot after it was first written.

The app installs as "Hollow Knight DSL" (`duolite.dualsouls`), next to the original if you have it.

### Measured frame rates

Done all across the Forgotten Crossroads, moving, fighting and lots of dying.

| Top screen | Cap | Result |
|---|---|---|
| 1920x1080 | 30 | 28-30 fps average |
| 1280x720 | 45 | holds 45 (in-game counter) |
| 854x480 | 60 | 57-60 fps average with 1 helper thread |

The original v1.0.3 ran at 23 to 27 fps in
early areas on the same device.

## Bottom screen

- **HUD**: masks, soul vessel and geo.
- **Map**: map of the current area with pinch zoom, drag and a reset button. Shows your shade and an active
  dream gate.
- **Inventory**: tap an item for its name, description and control prompt.
- **Charms**: tap a charm for its details. Equipped charms and notches are shown at the top.
- Tutorials, lore tablets, NPC dialogue and item popups.
- Screen fades follow the top screen.
- Frame rate, battery level and area name.

## Other features

- Built-in controls and external Xbox, PS4, PS5 and Switch controllers, each with its own button icons.
- Touch controls when no controller is present (**Options → Controller**).
- Video cutscenes, save slots and all rooms.

## Skins

The hub's **Skins** page imports [CustomKnight](https://www.nexusmods.com/hollowknight/mods/12)-format
skin packs (folders of PNGs) straight from your device storage — no mod loader, no PC. Skins apply
live in-game, cover the bottom screen too, and persist across updates.

Roughly 110 of CustomKnight's ~160 sheet names are wired: the Knight (including the separate sprint
page), HUD, soul orb and liquid, spells and their particle effects, charm minions, all charm icons
including the glass and royal variants, and the inventory item sheets. Sheets a pack ships that this
port does not implement are simply ignored — nothing breaks. Not implemented: the nine preload
sheets (they need scene preloading at boot), `AreaBackgrounds/`, free-form `Swap/`, and
`Cinematics/` video replacement.

Skin packs are often authored against an older build of the game, so some sheets have gaps or art in
the wrong frame. The port repairs those at load time: empty sprite regions fall back to the pack's
own art for the same object where one exists, otherwise to the original game art, and a frame that
has clearly drifted from the rest of its animation is replaced with the pack's consistent art. That
is why a pack can look correct here even when parts of it were never finished.

## Mod menu (quality-of-life / cheats)

Off by default. Use it from the game (**Options → Mods**), or tick **Mod menu** in the hub and tap the gear icon
next to the bottom-screen fps readout. Everything can be switched during gameplay. **MASTER** turns all of it on
or off, and **RESET** returns every value to vanilla.

Traversal and utility: always-run, auto-map, innate compass, innate geo magnet, fast room
transitions, bench teleport (tap a bench pin on the map). Combat: nail damage ×N, damage cap,
one-hit kills, damage received (vanilla / no mask loss / invincible), enemy HP bars, floating damage
numbers, boss retry, secret radar. Charms: costs, unlimited notches, equip anywhere. Economy and
journal: geo ×N, keep geo on death, journal one-kill, unlimited soul.

State lives in `tweaks.json`; per-save snapshots make reverts exact.

## Save states

Tap the disk icon next to the battery. There are four slots, each with save, load and delete; every button asks for a
second tap. The icon only shows when the mod menu is on. Loading a slot replaces your current progress.

## Installing

You need two files:

- The latest `dualsouls-duolite` APK from this repository's
  [Releases page](https://github.com/The-DonMega/dualsouls-Duo-Lite/releases/latest).
- `hk-android-gog.xdelta` from the
  [dualsouls v1.0.3 release](https://github.com/igawa6/dualsouls/releases/tag/1.0.3). It works for both GOG and
  Steam copies.

1. Install the APK. It opens to its hub screen.
2. Copy your whole **Hollow Knight folder** to the device: the folder that contains `Hollow Knight_Data`
   (GOG) or `hollow_knight_Data` (Steam).
3. Copy `hk-android-gog.xdelta` to the device.
4. In the app: **Import Game**, choose *Your Hollow Knight folder* and *Patch file*, then **Build game data**
   (a few minutes), then **START GAME**. The first start after a build relaunches the app once.
5. This needs about 1 GB free for the built data, plus room for the copied game folder, which you can delete
   afterwards.

### Building the game data on a computer

    python3 tools/manifest-from-source.py manifest-gog.json
    tools/hkapply.sh "<Hollow Knight folder>" hk-android-gog.xdelta manifest-gog.json

Use xdelta3 3.1 or newer; older versions produce a wrong file, which the script rejects with `VERIFY FAILED`.
Copy the resulting `main.1.duolite.dualsouls.obb` to the device and choose *Install a prebuilt .obb* on the hub.

## Updating

- Install the new APK over the old one. Saves and game data are kept.
- Do not uninstall first. Uninstalling deletes the game data and your saves. Android's **Clear storage** does
  the same.
- An APK signed with a different key will not install over an existing one.

## Save files

Saves are in `Android/data/duolite.dualsouls/files/`. The hub's **Save Files** page exports a slot to a folder
and imports one back; the previous contents are kept as `.bak`. To move a save from the original dualsouls app,
export it there and import it here. PC saves are not directly compatible.

## Settings files

Both are in `Android/data/duolite.dualsouls/files/`.

- `duolite.cfg`: the Video menu settings. Delete it to return to the defaults.
- `hkds_layout.json`: the bottom-screen layout, written on first start. An existing file is not replaced by an
  update; delete it to get the current layout. Changes apply while the game is running.

The hub checks this repository's releases for updates when it opens. It only offers the page; nothing is
downloaded.

## Known issues

- 45 fps on a 60 Hz screen is not perfectly even: some frames stay up for one refresh and others for two.
- After dying, the shade is drawn on the map as two white dots, because its black head does not show on the black
  background.
- A few shaders are approximations and do not match the PC version exactly.
- Not tested on this device: building the game data in the app, rumble, external controllers, and the bottom
  screen with charms collected.

## Troubleshooting

- **Black screen after copying an .obb by hand**: use *Install a prebuilt .obb* on the hub. With adb, push both
  the .obb and a `hk_data_stamp.txt` containing `nohash:<obb size in bytes>` into
  `Android/data/duolite.dualsouls/files/`. Push the stamp as a file; one created with `echo` in the adb shell
  cannot be read by the app.
- **"The installed game data belongs to a different version of this app"**: run *Build game data* again with the
  patch from dualsouls v1.0.3.
- **The game data is installed but the game does not start**: allow file access under Settings → Apps → Hollow
  Knight DSL → Permissions.
- **The first launch takes about a minute**: Android is optimizing the app. Later launches are faster.
- **"x of 1761 files are wrong"**: your copy is incomplete or modded. Verify it on GOG or Steam and copy it
  again.
- **The bottom screen only shows the logo at the title menu**: this is normal. Content appears in gameplay.

## Source

- `native/duolite.c`, `native/duolite.h` and `native/hkgpu.c`: the Duo Lite changes.
- `Assets/`: igawa6's scripts. Only the update address in `HKUpdate.cs` is changed.
- [docs/BUILDING.md](docs/BUILDING.md): how to build the APK.
- Release notes: [2.1.2](docs/RELEASE-NOTES-v2.1.2.md), [2.1.1](docs/RELEASE-NOTES-v2.1.1.md), [2.1](docs/RELEASE-NOTES-v2.1.md), [2.0](docs/RELEASE-NOTES-v2.0.md).
- [docs/archive/dualsouls-1.x](docs/archive/dualsouls-1.x): README, release notes and documents from the original
  project.

This repository contains no game data, game artwork or audio. The app icon was drawn for this project. See
[REDISTRIBUTION-AUDIT.md](REDISTRIBUTION-AUDIT.md), written by igawa6 for the original release.

## Credits

- **Team Cherry** for Hollow Knight.
- **igawa6** for [dualsouls](https://github.com/igawa6/dualsouls), the original dual-screen port. The port itself,
  the bottom-screen features, the skin support and the mod menu are their work.
- **PatnosDD** for the [PS Vita port](https://github.com/PatnosDD/Hollow-Knight-PsVita), which dualsouls follows.
- **rosbean** for balatro-dualscreen, the dual-screen design dualsouls drew on.
- **PrashantMohta / CustomKnight** for the skin format.
- **AssetRipper**, **xdelta3** (Josh MacDonald), **Apktool** and **Unity**.

## Disclaimer

This requires a legally purchased copy of Hollow Knight. The APK contains the game's compiled code, and the
patch reconstructs the game's data from your copy. This is an unofficial fan project, not affiliated with or
endorsed by Team Cherry. If Team Cherry objects to it, it will be taken down.

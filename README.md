# ACToolkit for Wii

An Animal Crossing save editor that runs on the Wii itself. It is a C port of
[ACToolkit (Linux)](https://github.com/imcynic/actoolkit-linux), with save reading from
[GodModeWii](https://github.com/quatric/GodModeWii).

| Game | Where the save comes from |
| --- | --- |
| Animal Crossing: City Folk (and Deluxe) | the Wii NAND, an SD / USB `RVFOREST.DAT`, or a Wii `data.bin` backup |
| Animal Crossing (GameCube), AC Deluxe | a memory card in slot A / B (original Wii), or an SD / USB `.gci`, `.gcs` or 2 MB card image (`.bin` / `.raw` / `.sav`) |
| Doubutsu no Mori e+ | the same GameCube sources |

## Installing

Download `actoolkit-wii.zip` from the [latest release](https://github.com/quatric/actoolkit-wii/releases/latest),
extract it to the root of your SD card or USB drive and start **ACToolkit Wii** from the Homebrew Channel. At start-up
the app checks for a newer release: **A** installs it, **B** skips.

## What it edits

| Area | What you can change |
| --- | --- |
| **Players** | name, town name (every copy in the save), wallet, bank, debt, Nook points (on hand, lifetime, best), last HRA score, birthday, face, hair, skin tone, shoe color, emotions, the four banks of player flags, pockets, drawers, catalog (and K.K. songs on GC), encyclopedia; a mail viewer |
| **Patterns** | every slot PattView 3 knows on City Folk (each player's 8, the villagers', the town's and each player's 64 in house storage) and the players' own on GC: a viewer, a 32x32 pixel editor, the 16 palettes, title / creator / town, `.pat` import and export, import from a picture (BMP, PNG, JPEG, GIF, TGA, WebP), copy to another slot |
| **Official designs** | the 10 designs Wendell sent over WiiConnect24, in every language they came out in, into any City Folk pattern slot |
| **Town** | a painted map with item, grass-wear and buried layers; acres, 35 buildings, 100 signs, Nook's level, grass and gate style, donations, the 64 town flags, perfect-town days, public works vote days, villager house look, the game clock offset, money tree chance reset, Bug-Off and fishing tourney leaders, the weekly visitor schedule, native fruit, and on GC the weather and train station. ACToolkit 1.3's town tasks (clear items, trees, flowers, rocks, patterns or weeds; revive flowers; replenish fruit) and its town / acre layout files |
| **Islands** (GC) | name, the island's items with their buried layer, its acres, the cabana and the islander; on e+ (one island a player) whether it's bought and its flag |
| **Villagers** | 10 slots on City Folk, 15 plus the islanders on GC; any of 454 City Folk and 344 GC villagers, catchphrase, personality, outfit, room. On City Folk also friendship with each player, whether they are moving out, and the item they carry. On City Folk also the name, birthday, current wallpaper and flooring, the four gifted furniture slots and the move-in state |
| **Houses, shops, storage** | every room of every house; Nook's stock, lost & found, recycle bin |
| **Stalk market, museum** | prices and trend; museum donations |
| **DLC** (City Folk) | the 256 DLC slots: import, create, clone, clear, or add any of the 94 official items (91 sent over WiiConnect24, plus 3 never sent). **-** also downloads the latest DLC from the RiiConnect24 server (nwcs.wii.rc24.xyz) and puts it in the game's `wc24dl.vff` as `game_data.bin` (the game installs it itself), or straight into the DLC slots; needs the Wii online and its clock set right. Can give the save's DLC items to a player, and warns about DLC items that have no slot behind them, which crash the game |
| **Tools** | checksum check, slot analyzer, e+ <-> Animal Crossing conversion, and a **save inspector**: the whole save in hex, with the bytes you changed in red (**+** / **-** jump between them), the part of the save under the cursor named, its value as u8 / u16 / u32 and as an item, and byte editing that still gets the checksums redone on save |

Checksums are recalculated on every save (CRC32 regions on City Folk, the 16-bit sum on GC), and GC saves are written
twice, as the game writes them.

## Saving

* **SD / USB files** are saved in place, or with **Save as...** into `ACToolkit/`.
* **Memory card** saves are written back over the save on the card.
* **Wii NAND** (City Folk): the old save is copied to `ACToolkit/RVFOREST-<date>.bak`, then written. City Folk's save
  lives under another title, so a stock IOS refuses to read it (error -102) no matter what. ACToolkit handles this the
  same way GodModeWii does: `meta.xml` carries `<ahb_access/>` so the Homebrew Channel leaves `HW_AHBPROT` off (if some
  other loader didn't, it is cleared through `/dev/sha`), and the ISFS permission check in the running IOS is patched in
  memory so every title's save opens. No cIOS is needed — just launch from the Homebrew Channel. Error -106 instead
  means no City Folk save is installed on that NAND.
* **`data.bin`** backups are read, but a Wii only accepts a `data.bin` signed by its own console, so an edited copy is
  saved as a plain file.
* **Backups**: the first save of an SD / USB file or a memory-card save copies the original to
  `ACToolkit/backup-<date>.<ext>`; **Back up the original save** in the menu does it at any time. **Restore a backup**
  writes one back to the NAND or a memory card (backing up what it replaces first).

## Controls

Point the Wii Remote at the screen (or move a USB mouse) and press **A** to click. The bar along the bottom shows a
screen's other buttons (**1**, **2**, **+**, **-**) as chips you can click. The pixel editors paint while **A** is held.
Without a pointer, use the D-pad with **A** / **B** on a Wii Remote, Classic Controller, GameCube pad or USB keyboard.
Text fields open a Wii-style keyboard.

**Search**: any long list has a **HOME: Search** chip. Type part of a row to filter it (villager rows match species and
personality too); **B** clears the search. On the town and island maps, **HOME** finds an item by name or hex code and
**-** jumps to the next one.

## Limitations

* The font is the Wii's Latin system font: Japanese (e+) text shows as `?` and only ASCII can be typed. Kana names are
  kept intact when saving.
* DLC names are not edited per language: a new name is written to all ten.
* The e+ <-> Animal Crossing converter writes a new `.gci` to the SD card, not to a memory card.

## Building

```sh
export DEVKITPRO=/opt/devkitpro
export DEVKITPPC=$DEVKITPRO/devkitPPC
make              # actoolkit-wii.dol (apps/actoolkit-wii/boot.dol on the SD card)
make host-test    # the save handler's tests, on your computer
```

Needs devkitPPC and libogc2. The three libraries in `libs/` are built by `make`. Pushing a `v*` tag builds a release
in CI.

Bundled data and the scripts that rebuild it:

* `source/data_*.c`: item and villager names, from the Linux version's databases (`tools/gen_data.py`).
* `data/pack.bin.z`: City Folk's villager table (`Npc/Normal/Setup/pack.bin`, `tools/gen_pack.py`); a `pack.bin` in
  `ACToolkit/` on the SD card or USB drive replaces it.
* `data/models.bin.z`: each villager's model, used when one is replaced (`tools/gen_models.py`; Deluxe models via
  `tools/fix_deluxe_models.py`).
* `data/designs.bin.z`, `data/dlc_items.bin.z`: the official designs and DLC items (`tools/gen_designs.py`,
  `tools/gen_dlc_items.py`).

## License

ACToolkit for Wii is released under the **GNU General Public License v3.0** (see `LICENSE`), because it uses code from
GodModeWii, which is GPL-3.0.

Bundled libraries in `libs/`:

* libwiiinput (controllers, keyboard, mouse): AGPL-3.0
* libwiiosk (on-screen keyboard): zlib
* libwiiupdate (GitHub update check and installer, with mbedTLS and miniz): AGPL-3.0
* [Dear ImGui](https://github.com/ocornut/imgui) with the GX backend from
  [imgui_gx_backend](https://github.com/theDtubeTeam/imgui_gx_backend) (the save inspector): MIT

## Credits

* [ACToolkit (Linux)](https://github.com/imcynic/actoolkit-linux) by imcynic (MIT): the editor this is a port of
* [ACToolkit 1.3](https://github.com/mattgj/actoolkit) (Delphi source): town tasks, town and acre layout files, the
  town map layout
* [ACSE](https://github.com/Cuyler36/ACSE) by Cuyler36 (MIT): pattern palettes, native fruit, weather, train station,
  islands, e+ offsets
* [Animal Crossing decompilation](https://github.com/ACreTeam/ac-decomp): GameCube save layout
* PattView 3 by Vash: where City Folk keeps its patterns
* NPC_Tool 0.4b and EZ_DLC_Install 2 by DsPet: City Folk villager fields; DLC slots, pockets and the DLC check
* [ACCF-DLC-Preservation](https://github.com/SunakazeKun/ACCF-DLC-Preservation) by SunakazeKun and its contributors:
  the official designs and DLC items
* Nika: GameCube items and villagers
* FinalHaunt: Deluxe mod references
* [GodModeWii](https://github.com/quatric/GodModeWii): `source/aes.*`, `sha1.*`, `md5.*`, the data.bin layout and the
  memory-card code

## Contact

* Email: [quatricsoftware@gmail.com](mailto:quatricsoftware@gmail.com)
* Discord: [discord.gg/GDsUqK498S](https://discord.gg/GDsUqK498S)

---

More open-source projects from [quatric software](https://quatricsoftware.com/).

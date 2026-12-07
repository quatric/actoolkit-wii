# ACToolkit for Wii

An Animal Crossing save editor that runs on the Wii: a port of [ACToolkit (Linux)](https://github.com/imcynic/actoolkit-linux)
to C and the Wii's controllers, with save reading from [GodModeWii](https://github.com/quatric/GodModeWii).

| Game | Where the save comes from |
| --- | --- |
| Animal Crossing: City Folk (and Deluxe) | the Wii NAND (`/title/00010000/525555xx/data/rvforest.dat`), an SD / USB `RVFOREST.DAT`, or a Wii `data.bin` backup |
| Animal Crossing (GameCube), AC Deluxe | a GameCube memory card in slot A / B (original Wii), or an SD / USB `.gci`, `.gcs`, 2 MB raw `.bin` / `.sav` |
| Doubutsu no Mori e+ | the same GameCube sources |

## What it edits

Everything the Linux version edits, on a controller:

* **Player**: name, town name (every copy in the save), wallet, bank, debt / HRA points, face, hair, skin, hat, emotions,
  pockets, drawers, catalog (and K.K. songs on GC), mail viewer, encyclopedia
* **Patterns**: every pattern PattView 3 edits on City Folk (each player's 8, the villagers', the town's 8 and each player's
  64 in house storage; the players' own on GC): viewer, 32x32 pixel editor, palette (the games' 16 fixed palettes, from
  ACSE), title / creator / creator's town, `.pat` import and export (PattView's file), a pattern from a 24/32-bit `.bmp`,
  copy to another slot
* **Town**: town map (colour map of the 80x80 ACCF grid or the GC's 5x6 acres, with item, grass-wear and buried layers and a
  paint brush), acres, 35 buildings and 100 signs, Nook's style / shop level, grass and gate style, donations,
  native fruit (and the GC weather and train station, from ACSE); ACToolkit 1.3's town tasks (remove items / trees /
  flowers / rocks / patterns / weeds, revive flowers, replenish fruit) and its town and acre layout files
* **Islands** (GameCube, from ACSE; one on Animal Crossing, one a player on e+): name, the two acres of items with a
  buried layer, the island acres, the cabana, the islander, and on e+ whether it's been bought and its flag pattern
* **Shops and storage**: lost & found, recycle bin, Nook's store
* **Houses**: every room of every house
* **Official designs**: the 10 designs Wendell gave out over WiiConnect24 (Mayor's flag, guard's uniform, flamenco and
  dirndl dresses, student uniform, red chanchanko, Kintaro apron, Victory Korea shirt, colorful hanbok, Hangul shirt) in
  every language they were released in, built in and put into any City Folk pattern slot from the pattern's menu
  ("Official design"). They are the authentic records dumped from real saves by SunakazeKun's
  [ACCF-DLC-Preservation](https://github.com/SunakazeKun/ACCF-DLC-Preservation) (`tools/designs/`, `tools/gen_designs.py`)
* **Villagers**: 10 slots (City Folk), 15 and the islander(s) (GC), 210 + 244 ACCF and 311 + 33 GC villagers, catchphrase, personality, outfit, room;
  on City Folk also the name (every language that matches), birthday, the wallpaper and flooring the house shows now,
  the three gift furniture slots and whether they just moved in or are frozen (from NPC_Tool 0.4b by DsPet); load `pack.bin` to copy a villager's full identity into a slot like the Linux version
* **Stalk market**, **museum**, **DLC** (256 BITM slots: import, create, clone, clear; **-** puts any of
  the 94 official DLC items, or all of them, into the slot Nintendo sent each to: the 91 WiiConnect24 items plus the never
  sent blue and yellow Pikmin and red headgear, from ACCF-DLC-Preservation, `tools/dlc_items/`, `tools/gen_dlc_items.py`).
  The same menu gives the save's DLC items to a player (empty pocket slots only, from EZ_DLC_Install 2 by DsPet) and
  checks for DLC items lying in pockets, hats, dressers, the town or houses with no DLC slot behind them,
  which crash the game; saving runs that check too.
  These items are named by their real codes everywhere (a DLC item's code is 0x9000 + 4 * its id, so the sporty wall is
  0xA130) and listed in the item picker under "special"
* **Tools**: checksum check, slot analyzer, e+ <-> Animal Crossing conversion

Checksums (CRC32 regions on ACCF, the 16-bit sum on GC) are recalculated on every save and GC saves are written twice, as the
game does. The C save handler is checked byte for byte against the Python original.

## Saving

* **SD / USB files**: saved in place, or "Save as..." into `ACToolkit/`.
* **Memory card**: written back over the save on the card.
* **Backups**: "Back up the original save" in the menu copies the save as it was opened to `ACToolkit/backup-<date>.<ext>`.
  The first Save of an SD / USB file or a memory-card save does that automatically.
* **Restore a backup** (on both menus): pick a file from `ACToolkit/` and write it back to the NAND or over a save on a
  memory card (the save it replaces is backed up first), or open it in the editor and use Save as....
* **Wii NAND (City Folk)**: the old save is copied to `ACToolkit/RVFOREST-<date>.bak` first, then written. This needs an IOS
  that lets the app write to the save folder (the same thing GodModeWii needs); when it doesn't, use "Save as..." and restore
  the file with GodModeWii or a save manager.
* **`data.bin`**: the save inside is read (decrypted with the SD key), but a Wii only accepts a `data.bin` signed with its own
  console keys, so an edited copy is saved as a plain file instead.

## Controls

A graphical interface: point the Wii Remote at the screen (or move a USB mouse) and press **A** to click. Lists have a
scroll bar, number entry has +/- buttons, and the pixel editors (town map, patterns) paint under the pointer while A is
held. The bar along the bottom shows the other buttons of a screen (**1**, **2**, **+**, **-**) as chips you can click too.
Without a pointer the D-pad and **A** / **B** work as before, with a Classic Controller, a GameCube pad or a USB keyboard;
a Wii Remote that is never pointed is treated as held sideways. Text fields open the Wii system-style keyboard.

**Search:** any list longer than one screen (villagers, files, acres, buildings, item slots, menus) has a **HOME: Search**
chip: type part of a row and the list shows only the matching rows (case doesn't matter); **B** clears the search, a
second **B** leaves. The villager picker shows each villager's species and personality, so "cat" or "snooty" works too.
The item picker keeps its own name search on **1** / **HOME**. On the town and island maps **HOME** finds an item by name
or 4-digit hex code and jumps to it; **-** goes to the next match.

At start-up it checks GitHub for a newer release (B skips); **A** installs it over the running copy.

## Villager data

The game's `pack.bin` (`Npc/Normal/Setup`, 454 villagers: vanilla and Deluxe) is built into the app, so replacing a City Folk
villager copies the name, species, catchphrase, outfit and personality by itself, along with that villager's model data (`data/models.bin.z`, from `Npc/Normal/Setup/<id>.bin`, rebuilt by
`tools/gen_models.py`; its checksum is redone on the way). The Deluxe models were rebuilt by `tools/fix_deluxe_models.py`
in the game's own layout (Palettes before Textures, version 3 sections) with their own textures and palettes. Deluxe
villager ids skip 12 unused numbers (280, 297, ...), so pack.bin entries are found by the id they hold, not by position. A `pack.bin` at `ACToolkit/pack.bin` on the
SD card or USB drive (or in its root) replaces the built-in one at start-up; `tools/gen_pack.py` rebuilds `data/pack.bin.z`. Both are
built in zlib-compressed and unpacked the first time they're needed.

## Installing

Download `actoolkit-wii.zip` from the [latest release](https://github.com/quatric/actoolkit-wii/releases/latest), extract it to the
root of your SD card or USB drive and start ACToolkit Wii from the Homebrew Channel. Later releases can be installed from
the app itself at start-up.

## Building

```sh
export DEVKITPRO=/opt/devkitpro
export DEVKITPPC=$DEVKITPRO/devkitPPC
make                # actoolkit-wii.dol, copy it to apps/actoolkit-wii/boot.dol on the SD card
make host-test      # the save handler's checks, on your computer
```

Needs devkitPPC and libogc2 (`libfat`, `libwiiuse`, `libbte`, `libogc`). The three libraries in `libs/` are built by `make`. `tools/gen_data.py` regenerates `source/data_*.c`
from a checkout of the Linux version's Python databases (English names, ASCII only).

## Not ported

* The Qt look: this is a GX interface of its own, using the Wii system font (Latin letters only, so Japanese (e+) text
  shows as `?`, and only ASCII can be typed; e+ names in kana are read, kept, and written back intact).
* Japanese / multi-language DLC names are not edited per language (a name is written to all ten).
* The e+ <-> GAFE converter writes a new `.gci` to the SD card; it doesn't write cards directly.

## License

ACToolkit for Wii is released under the **GNU General Public License v3.0** (see `LICENSE`), because it uses code from
GodModeWii, which is GPL-3.0.

Bundled libraries in `libs/`:

* libwiiinput (controllers, keyboard, mouse): AGPL-3.0
* libwiiosk (on-screen keyboard): zlib
* libwiiupdate (GitHub update check and installer, with mbedTLS and miniz): AGPL-3.0

## Credits

* [ACToolkit (Linux)](https://github.com/imcynic/actoolkit-linux) by imcynic (MIT): the editor this is a port of
* [ACToolkit 1.3](https://github.com/mattgj/actoolkit) (Delphi source): town tasks, town and acre layout files, the town
  map layout
* [ACSE](https://github.com/Cuyler36/ACSE) by Cuyler36 (MIT): pattern palettes, native fruit, weather, train station,
  islands
* PattView 3 by Vash: where City Folk keeps its patterns
* NPC_Tool 0.4b and EZ_DLC_Install 2 by DsPet: City Folk villager fields; DLC slots, pockets and the DLC check
* [ACCF-DLC-Preservation](https://github.com/SunakazeKun/ACCF-DLC-Preservation) by SunakazeKun and its contributors: the
  official designs and DLC items
* [Animal Crossing decompilation](https://github.com/practice-1/ac-decomp): GameCube data
* Nika: GameCube items and villagers
* FinalHaunt: Deluxe mod references
* [GodModeWii](https://github.com/quatric/GodModeWii): `source/aes.*`, `sha1.*`, `md5.*`, the data.bin layout and the
  memory-card code


---

## Contact

- Email: quatricsoftware@gmail.com
- Discord: https://discord.gg/GDsUqK498S

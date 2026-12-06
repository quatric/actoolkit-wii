# ACToolkit for Wii

An Animal Crossing save editor that runs on the Wii: a port of [ACToolkit (Linux)](https://github.com/imcynic/actoolkit-linux)
to C and the Wii's controllers, with save reading from [GodModeWii](https://github.com/quatric/GodModeWii).

| Game | Where the save comes from |
| --- | --- |
| Animal Crossing: City Folk (and Deluxe) | the Wii NAND, an SD / USB `RVFOREST.DAT`, or a Wii `data.bin` backup |
| Animal Crossing (GameCube), AC Deluxe | a GameCube memory card in slot A / B (original Wii), or an SD / USB `.gci`, `.gcs`, 2 MB raw `.bin` / `.sav` |
| Doubutsu no Mori e+ | the same GameCube sources |

## What it edits

Everything the Linux version edits, on a controller:

* **Player**: name, town name (every copy in the save), wallet, bank, debt / HRA points, face, hair, skin, hat, emotions,
  pockets, drawers, catalog (and K.K. songs on GC), 8 pattern slots with a 32x32 pixel editor, mail viewer, encyclopedia
* **Town**: town map (colour map of the 80x80 ACCF grid or the GC's 5x6 acres, with item, grass-wear and buried layers and a
  paint brush), acres, 35 buildings and 100 signs, Nook's style / shop level, grass and gate style, island name, donations
* **Shops and storage**: lost & found, recycle bin, Nook's store
* **Houses**: every room of every house
* **Villagers**: 10 / 15 / 16 slots, 210 + 244 ACCF and 311 + 33 GC villagers, catchphrase, personality, outfit, room;
  load `pack.bin` to copy a villager's full identity into a slot like the Linux version
* **Stalk market**, **museum**, **DLC** (256 BITM slots: import, create, clone, clear)
* **Tools**: checksum check, slot analyzer, e+ <-> Animal Crossing conversion

Checksums (CRC32 regions on ACCF, the 16-bit sum on GC) are recalculated on every save and GC saves are written twice, as the
game does. The C save handler is checked byte for byte against the Python original.

## Saving

* **SD / USB files**: saved in place, or "Save as..." into `ACToolkit/`.
* **Memory card**: written back over the save on the card.
* **Backups**: "Back up the original save" in the menu copies the save as it was opened to `ACToolkit/backup-<date>.<ext>`.
  The first Save of an SD / USB file or a memory-card save does that automatically.
* **Wii NAND (City Folk)**: the old save is copied to `ACToolkit/RVFOREST-<date>.bak` first, then written. This needs an IOS
  that lets the app write to the save folder (the same thing GodModeWii needs); when it doesn't, use "Save as..." and restore
  the file with GodModeWii or a save manager.
* **`data.bin`**: the save inside is read (decrypted with the SD key), but a Wii only accepts a `data.bin` signed with its own
  console keys, so an edited copy is saved as a plain file instead.

## Controls

D-pad moves, **A** selects, **B** goes back; the keys that do something else on a screen are listed in its bottom line (**+**,
**-**, **1**, **2**). A Wii Remote held sideways, a Classic Controller and a GameCube pad all work. In the pattern and town map
editors, hold **A** and move to paint. A USB keyboard works for navigation too, and text fields open the Wii-style on-screen
keyboard (type with the Wii Remote pointer, or a USB keyboard).

At start-up it checks GitHub for a newer release (B skips); **A** installs it over the running copy.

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

* The Qt look: this is a text-mode console UI, and the console font is ASCII, so Japanese (e+) text shows as `?`
  and only ASCII can be typed (e+ names in kana are read, kept, and written back intact).
* Japanese / multi-language DLC names are not edited per language (a name is written to all ten).
* The e+ <-> GAFE converter writes a new `.gci` to the SD card; it doesn't write cards directly.

## Credits and license

[ACToolkit (Linux)](https://github.com/imcynic/actoolkit-linux) by imcynic (MIT), itself from the original ACToolkit Delphi
source, with GC data from the [Animal Crossing decompilation](https://github.com/practice-1/ac-decomp), Nika (GC items and
NPCs) and FinalHaunt (Deluxe mod references). `source/aes.*`, `sha1.*`, `md5.*`, the data.bin layout and the memory-card
code come from [GodModeWii](https://github.com/quatric/GodModeWii), which is GPL-3.0, so this project is too.
`libs/` bundles libwiiinput (controllers, keyboard, mouse; AGPL-3.0), libwiiosk (on-screen keyboard; zlib) and libwiiupdate
(GitHub update check and installer, with mbedTLS and miniz; AGPL-3.0).

# Changelog

## v2.2.0

### Added
- **Download the latest DLC** (DLC editor, `-` More, "Download the latest DLC"): fetches the current City Folk DLC
  from the RiiConnect24 server (`nwcs.wii.rc24.xyz`, over HTTPS) for the United States, Europe, Japan or Korea. For a
  City Folk save on the NAND the region is taken from the save.
  - **Into the game's `wc24dl.vff`**: the downloaded file is decrypted (WiiConnect24, AES-128-OFB) and written into
    the root of the game's `wc24dl.vff` as `game_data.bin`, where the game looks for its WiiConnect24 DLC, and the game
    installs it into the save itself. Works on the NAND copy, or on a `wc24dl.vff` picked from the SD card / USB. The
    old VFF is backed up first and the new one is read back and checked after writing.
  - **Into the save's DLC slots**: the items go straight into the slots now (an item the save already has is left
    alone). The week's design is a pattern, not an item, so this way skips it.
- A VFF volume writer (FAT12 and FAT16, long file names, both FAT copies) with host tests.

### Changed
- libwiiupdate trusts the Google Trust Services roots (GTS Root R1 and R4), which `rc24.xyz` chains to.
- The network is brought up the way GodModeWii does it (asynchronously, B cancels, gives up after 45 seconds), so a
  start-up the update check already began can't hang the download.

### Notes
- The game also checks its own WiiConnect24 download record before it reads `game_data.bin`, which this can't touch,
  so it takes the file once the game has registered its DLC task (the first time it goes online).
- Needs the Wii online and its clock set right (the server's certificate is checked).


# libwiiosk

On-screen software keyboard library for Wii homebrew, built on libogc / GX. It also builds for
the Wii U (wut), drawn through SDL2.

![QWERTY with word prediction, the More page, AZERTY and the cellphone keypad](docs/layouts.png)

- The look and feel of the Wii system keyboard: glass keys that grow under the pointer, a two-line
  text box with a pulsing caret, Quit / OK buttons and QWERTY / cellphone tabs in the toolbar
- The system keyboard's letter layouts: US, UK, Italian, Spanish and Dutch QWERTY, German QWERTZ,
  French AZERTY, with the system keyboard's button labels in the layout's language (`Abbruch` /
  `O.K.`, `Salir` / `Aceptar`, ...). `OSK_UseSystemLanguage()` picks the layout and dictionary
  from the console language
- The system keyboard's cellphone keypad: multi-tap letters in the layout's language, Abc / abc /
  ABC / 123 mode tags, sentence capitals, and a symbol window with ten pages of punctuation,
  arrows, Greek and other symbols
- A "More" page on every letter layout with accented Latin-1 letters, `€` and extra symbols
- Predictive text in nine languages from the Wii keyboard's eZiText dictionaries, with a
  candidate bar like the system keyboard's; only the languages you reference are linked
- The system keyboard's sound effects (19 sounds, played off its sound archive, 176 KB), played through ASND or handed to your
  own mixer
- Shift (one-shot), Caps Lock, caret movement, auto-repeat, max length (up to 2048 characters), password mode, optional
  line breaks
- Input from the Wii Remote pointer and buttons, the Classic Controller, the GameCube controller and USB keyboards
- 4:3 and 16:9 (anamorphic) output, NTSC and PAL
- UTF-8 in and out
- No asset files: the system keyboard's own textures are compiled in (packed 4-bit, about 40 KB),
  and the anti-aliased proportional font (Rodin NTLG Pro DB, the Wii system font) is compiled in.
  All built-in data (font, textures, dictionaries, the sound archive) is stored compressed with a
  small context-modelling range coder and unpacked on first use
- Two ways to use it:
  - Inside your own GX render loop with `OSK_Update()` and `OSK_Draw()`.
  - As a blocking `OSK_Prompt()` for console/framebuffer apps.

## Building

Needs devkitPPC and libogc.

```sh
make                 # lib/libwiiosk.a
make install         # copies header + lib to $DEVKITPRO/portlibs/wii
make example         # example/gx/wiiosk_gx.dol, example/console/wiiosk_console.dol
make -C tests/selftest
```

Link with `-lwiiosk -lwiiuse -lbte -logc -lm`. Add `-lwiikeyboard` only if you call
`OSK_InitUSBKeyboard()`, and `-lasnd` only if you call `OSK_InitSound()`.

## Wii U

The same keyboard builds for the Wii U (wut), drawn through SDL2 instead of GX:

```sh
make -f Makefile.wiiu           # lib/libwiiuosk.a
make -f Makefile.wiiu install   # headers + lib to $DEVKITPRO/portlibs/wiiu
```

Link with `-lwiiuosk -lSDL2`. Give it the app's renderer once, then use `OSK_Create()`,
`OSK_Update()` and `OSK_Draw()` as on the Wii:

```c
#include <wiiosk_sdl.h>
#include <wiiosk_input_wiiu.h>   /* libwiiuinput adapter, header only */

OSK_SDL_SetRenderer(renderer);
OSK_UseSystemLanguage(&cfg);     /* the Wii U's language and region */
osk_keyboard *osk = OSK_Create(&cfg);
...
INPUT_Update();
OSK_ReadInputWiiU(&in);           /* GamePad touch presses keys */
osk_status st = OSK_Update(osk, &in);
draw_my_scene();
OSK_Draw(osk);
SDL_RenderPresent(renderer);
```

The keyboard covers the renderer's logical size, or its output size if none is set; on the Wii
U's 16:9 picture set `OSK_FLAG_WIDESCREEN`. `screen_width` x `screen_height` is the space of the
pointer coordinates (for example 854 x 480). SDL can only multiply a texture by the vertex colour, so the backend bakes each
texture recoloured for every black/white pair the keyboard uses (about 55, kept in a cache of
128). Call `OSK_SDL_Shutdown()` before destroying the renderer. `OSK_Prompt()`, `OSK_ReadInput()`,
`OSK_InitUSBKeyboard()` and `OSK_InitSound()` are Wii only; for sounds set `cfg.on_sound` and mix
`OSK_GetSound()`'s samples yourself.

## Usage in a GX app

```c
#include <wiiosk.h>

osk_config cfg;
OSK_DefaultConfig(&cfg);
cfg.title         = "Enter your name";   /* placeholder while the box is empty */
cfg.initial       = "Player";
cfg.max_chars     = 24;
cfg.layout        = OSK_LAYOUT_QWERTY;
cfg.screen_width  = rmode->fbWidth;
cfg.screen_height = rmode->efbHeight;
if (CONF_GetAspectRatio() == CONF_ASPECT_16_9)
    cfg.flags |= OSK_FLAG_WIDESCREEN;

/* pointer support */
WPAD_SetDataFormat(WPAD_CHAN_0, WPAD_FMT_BTNS_ACC_IR);
WPAD_SetVRes(WPAD_CHAN_0, rmode->fbWidth, rmode->efbHeight);

osk_keyboard *osk = OSK_Create(&cfg);

for (;;) {
    osk_input in;
    WPAD_ScanPads();
    PAD_ScanPads();
    OSK_ReadInput(&in, WPAD_CHAN_0, PAD_CHAN0);   /* -1 skips a controller type */

    osk_status st = OSK_Update(osk, &in);
    if (st == OSK_STATUS_DONE) { use(OSK_GetText(osk)); break; }
    if (st == OSK_STATUS_CANCELLED) break;

    draw_my_scene();
    OSK_Draw(osk);          /* covers the whole screen */
    /* GX_DrawDone / GX_CopyDisp / VIDEO_SetNextFramebuffer as usual */
}
OSK_Destroy(osk);
```

`OSK_Draw()` changes GX state: projection, position matrix 0, vertex format 0, TEV stages 0-1,
TEV registers 0-1, texmap 0, channels, blending, alpha compare and Z mode. Set them again before
your own drawing. The textures are built by the first `OSK_Create()` (about 0.4 MB, kept until exit).

## Usage from a console app

```c
char name[64];
osk_config cfg;
OSK_DefaultConfig(&cfg);
cfg.title = "What is your name?";
if (OSK_Prompt(&cfg, rmode, xfb, name, sizeof(name)) == OSK_STATUS_DONE)
    printf("Hello %s\n", name);
```

`OSK_Prompt()` picks 16:9 from the console's aspect setting by itself. It initialises GX on first use. Pass `OSK_FLAG_GX_READY` if your app has already
initialised GX. It takes over the display and restores your framebuffer contents when it returns.
It switches the Wii Remote on channel 0 to IR mode, so set your own data format again afterwards.

## Predictive text

```c
cfg.dictionary = &osk_dict_en_us;
```

This adds a prediction key with a book icon and the language name at the bottom left of the
letter pages. While prediction is on, a bar above the keys suggests words that start with the
letters before the caret. Choosing one replaces the word and adds a space. Suggestions follow the
typed capitalisation (`Th` → `The`, `HEL` → `HELLO`). A base letter also matches its accented
forms (`resume` → `résumé`), but an accented letter only matches itself. Point at a word and press
A, or press Up from the top key row and use the D-pad. The arrows at the right of the bar page
through up to 20 suggestions. Prediction never appears in password mode, in the
keypad's 123 mode or in the symbol window. On the cellphone keypad the prediction key shows the
dictionary's short name (`EN`, `Eng`, `DE`, ...) and switches between T9 word input and
multi-tap.

| Dictionary         | Language                | Size   |
|--------------------|-------------------------|--------|
| `osk_dict_en_us`   | English (US)            | 61 KB  |
| `osk_dict_en_gb`   | English (UK)            | 67 KB  |
| `osk_dict_de`      | German                  | 77 KB  |
| `osk_dict_fr`      | French                  | 58 KB  |
| `osk_dict_fr_ca`   | French (Canada)         | 56 KB  |
| `osk_dict_es`      | Spanish                 | 79 KB  |
| `osk_dict_es_la`   | Spanish (Latin America) | 78 KB  |
| `osk_dict_it`      | Italian                 | 75 KB  |
| `osk_dict_nl`      | Dutch                   | 78 KB  |

Sizes are as linked; each dictionary is stored compressed and unpacked the first time a keyboard
uses it, into 80–115 KB of heap that is kept until `OSK_FreeDictionaries()`.

To follow the console's language like the system keyboard does:

```c
OSK_UseSystemLanguage(&cfg);   /* sets cfg.layout and cfg.dictionary */
```

The console language selects the letter layout, the keypad's letters and the dictionary. The USA, Brazil and Latin America areas get the American dictionaries (`en_us`, `fr_ca`,
`es_la`) and every other area the European ones. Japanese, Chinese and Korean get US QWERTY
without prediction. This links all nine dictionaries (about 630 KB). To ship only some, switch on `OSK_SystemLanguage()`, which
links no dictionary data:

```c
switch (OSK_SystemLanguage()) {
case OSK_LANG_DE: cfg.dictionary = &osk_dict_de; break;
case OSK_LANG_FR: cfg.dictionary = &osk_dict_fr; break;
default:          cfg.dictionary = &osk_dict_en_us; break;
}
```

`OSK_SystemDictionary()` and `OSK_SystemLayout()` return just one of the two, and
`OSK_LanguageDictionary()` and `OSK_LanguageLayout()` map any `osk_language`.

| Language | Layout                                             | Dictionary         |
|----------|----------------------------------------------------|--------------------|
| English  | `OSK_LAYOUT_QWERTY` (US) or `OSK_LAYOUT_QWERTY_UK`  | `en_us` or `en_gb` |
| German   | `OSK_LAYOUT_QWERTZ`                                | `de`               |
| French   | `OSK_LAYOUT_AZERTY`                                | `fr` or `fr_ca`    |
| Spanish  | `OSK_LAYOUT_QWERTY_ES`                             | `es` or `es_la`    |
| Italian  | `OSK_LAYOUT_QWERTY_IT`                             | `it`               |
| Dutch    | `OSK_LAYOUT_QWERTY_NL`                             | `nl`               |

![UK, Italian, Spanish and Dutch with their dictionaries](docs/languages.png)

Each dictionary is a separate object in `libwiiosk.a`, so only the ones you reference are linked.
To use dictionary files instead, for example from SD, load an eZiText `.zsd` (and optionally a
`.znd` of extra words) into memory and wrap them:

```c
osk_dictionary dict;
if (OSK_DictionaryFromMemory(&dict, "English", zsd, zsd_size, znd, znd_size))
    cfg.dictionary = &dict;     /* the buffers must outlive the keyboard */
```

Damaged files cannot crash the keyboard: every read is bounds-checked and every search has a step
budget. `OSK_FLAG_PREDICT_OFF` starts with prediction switched off. `OSK_SetPrediction()`,
`OSK_GetCandidateCount()`, `OSK_CopyCandidate()` and `OSK_ChooseCandidate()` give programmatic
access.

The dictionaries store no word frequencies, but their word graph lists common words first. wiiosk
ranks the typed word itself first, then its accented forms, then the graph's order. Up to two of
the extra words (Wii, Nunchuk, …) are placed after the first three suggestions.
`tools/mkdict.py <eZiTextTools data dir> source/dict` regenerates `source/dict/`.

### Choosing the dictionary

This is on by default: `OSK_DefaultConfig()` fills in the console language's dictionary and the
language window's list for its region (so every dictionary gets linked). To drop them set
`cfg.dictionary`, `cfg.dictionaries` and `cfg.dictionary_count` to NULL / NULL / 0.

```c
static const osk_dictionary *const langs[] = { &osk_dict_en_us, &osk_dict_de, &osk_dict_fr };
cfg.dictionaries = langs;
cfg.dictionary_count = 3;       /* cfg.dictionary: the one to start with, else langs[0] */
```

With two or more dictionaries the prediction key opens the system keyboard's language
selection window: a button per dictionary (the full names for up to three, the short codes
beyond that; the one in use is blue). A button picks that dictionary and turns prediction on, the
button of the current one turns prediction off, B / Quit or a click outside close the window.
The array and the dictionaries must outlive the keyboard; only the dictionaries you list are
linked. A single `cfg.dictionary` keeps the plain on / off key.

## Sounds

```c
OSK_InitSound(true);    /* true: also call ASND_Init(); link -lasnd */
```

After this, every keyboard plays the system keyboard's sound effects: focus ticks, typing,
delete, refusals, caret moves, Shift, More, the tabs, prediction, opening, OK and Cancel. Typing,
delete and choosing a word vary their pitch slightly, like the original. `OSK_SetSoundVolume()`
sets the ASND voice volume.

The sounds are played off the keyboard's own sound archive, `wiiSoftwareKeyboardSound.brsar`, which
is built in (176 KB packed). On first use its sequence sounds run through a port of GodModeWii's
NW4R sequencer and synthesizer (`source/osk_seqsynth.c`: the RSEQ commands, the RBNK instruments with
their envelopes and the DSP-ADPCM waves) and its wave sounds are decoded from their RWSD. Everything
is rendered once, mono at ASND's 48 kHz mix rate, scaled together so the relative loudness stays,
and trimmed (about 510 KB for all of them). The synthesizer and the archive are their own objects,
so apps that use no sound do not link them.

Apps with their own mixer set `cfg.on_sound` instead (it replaces the ASND playback) and fetch
the samples with `OSK_GetSound()`: mono s16 at 48 kHz, with the pitch variation in cents.
`tools/mkbrsar.py` packs the archive into `source/osk_sound_data.c`; the samples of the two
instrument-bank waves that no sound uses are zeroed first.

## libinput-wii

Apps that read their controllers with [libinput-wii](https://github.com/quatric/libinput-wii) can
feed the keyboard from it instead of `OSK_ReadInput()`:

```c
#include <input_wii.h>
#include <wiiosk_input_wii.h>

INPUT_Init();
INPUT_SetScreenSize(cfg.screen_width, cfg.screen_height);
...
INPUT_Update();
OSK_ReadInputWii(&in);
OSK_Update(osk, &in);
```

`wiiosk_input_wii.h` is header-only, and libwiiosk.a does not contain or link libinput-wii, which is
AGPL-3.0 licensed. The adapter reads the controllers (every pad libinput-wii supports, folded onto
Wii Remote buttons, plus the Nunchuk's Z for More and C for Space). The pointer comes from
libinput-wii's cursor, so the Wii Remote and a USB mouse both work, and the left mouse button
presses keys. Keys come from its keyboard queue, and held Backspace, Delete and arrow keys repeat.
Do not also call `OSK_InitUSBKeyboard()`: libinput-wii already owns the keyboard. libinput-wii maps
GameCube Start to HOME, so on a GameCube pad Start cancels. `example/input_wii` shows the whole
loop; build it with `make -C example/input_wii LIBINPUT_WII=/path/to/libinput-wii` (it also needs
`-lwiikeyboard`).

## Controls

| Action        | Wii Remote | Classic | GameCube      | USB keyboard  |
|---------------|------------|---------|---------------|---------------|
| Press key     | A (point or D-pad) | A | A          | (type)        |
| Move focus    | D-pad      | D-pad   | D-pad / stick |               |
| Erase         | − (or the on-screen key) | − | Y        | Backspace / Delete |
| Keypad: previous letter | B (on a keypad key) | B | B |               |
| Move caret    | 1 / 2      | L / R   | L / R         | ← → Home End  |
| Shift / keypad mode | B    | B       | B             | (keyboard's own) |
| More / symbols |         | Y       | Z             |               |
| Space         |            | X       | X             | Space         |
| OK            | +          | +       | Start         | Enter (line break with `OSK_FLAG_MULTILINE`) |
| Cancel        | HOME       | HOME    | (Quit button) | Esc           |

To move the caret with the pointer, point into the text box and press A. The arrows that appear
at the right of the text box move the caret a line up or down.

## Cellphone keypad

The toolbar's second tab (or `OSK_LAYOUT_NUMPAD`) shows the keypad of the system keyboard. Press a
key repeatedly to step through its letters; the pending letter is drawn red and is confirmed by
another key, by moving away, or after 1.5 seconds (90 frames). B steps back to the previous letter
of the pending key instead of switching the letter mode (the input sends `OSK_BTN_SHIFT | OSK_BTN_REVERSE`).
The 0 key gives a space, then 0. The tags at the left switch between Abc (a capital at the start
of a sentence), abc, ABC and 123; Shift steps through the letter modes. The `More` / `€éα` key
opens the symbol window: ← / → turn its ten pages, choosing a symbol types it and leaves the window
open, and Close, HOME or the More page button (Classic Y, GameCube Z) close it.

With a dictionary and prediction on, the letter keys spell words instead (T9): each key adds
one letter, the text shows the dictionary's first word for the keys so far in red, and the bar
offers the others and longer words. The 1 key stands for punctuation and the apostrophe (`3 6 6 1
8` → `don't`). The space key (then labelled `␣` only) ends the word with a space, B or ← drops
the last key, and any other key ends the word as it is shown. Choosing a candidate replaces it
and adds a space.

### Numeric keypads

`OSK_LAYOUT_NUMERIC`, `OSK_LAYOUT_NUMERIC_DOT` and `OSK_LAYOUT_NUMERIC_SEPARATOR` are the system
keyboard's `configNumeric`, `configNumericWithDot` and `configNumericWithSeparator`: a keypad of 0-9
(plus `.`, plus `,`), without tabs, Enter, symbols or prediction. Anything else typed on a USB
keyboard is refused. `cfg.filter` can narrow it further.

`OSK_LAYOUT_NUMPAD` opens the keypad in 123 mode. With `OSK_FLAG_LOCK_LAYOUT` it is a keypad of
digits, `-`, `.` and `,` only, without tags or symbols.

## Options

- `filter`: a callback that refuses code points, for example digits only. Keys whose character is
  refused are drawn greyed out.
- `on_event`: a callback for focus changes, key presses, rejects, done and cancel. Use it for rumble;
  `example/gx` uses it for Wii-Menu-style rumble. For sounds, see `on_sound` above.
- `theme`: copy `*OSK_DefaultTheme()` and change the colours you want. Since 2.0 only some fields
  have an effect; `wiiosk.h` lists them.
- Flags:
  - `OSK_FLAG_PASSWORD`: show `*` for every character
  - `OSK_FLAG_WIDESCREEN`: 16:9 output. On the Wii it is set automatically when the console is
    set to widescreen
  - `OSK_FLAG_FORCE_4_3`: Wii only, ignore the console's widescreen setting
  - `OSK_FLAG_NO_CANCEL`: hide Quit
  - `OSK_FLAG_REQUIRE_TEXT`: OK is refused while the text is empty
  - `OSK_FLAG_NO_POINTER`
  - `OSK_FLAG_GX_READY`
  - `OSK_FLAG_MULTILINE`: Enter inserts `\n` instead of confirming
  - `OSK_FLAG_NO_ENTER`: hide the Enter key
  - `OSK_FLAG_LOCK_LAYOUT`: hide the QWERTY / cellphone tabs
  - `OSK_FLAG_PREDICT_OFF`: start with word prediction switched off
  - `OSK_FLAG_NO_HINTS`: no effect since 2.0

The keyboard accepts any character `OSK_CanDisplay()` reports. That covers printable ASCII,
Latin-1, `Œ œ Ÿ`, `€`, Greek, typographic quotes, `™`, arrows and the keypad's symbols
(`∞ □ △ ◇ ○ ◎ ☆ ♪ ♭`). It does not include CJK.

## Compression

The font atlas and the dictionaries are packed by `tools/rcpack.py`, an adaptive binary
range coder like LZMA's with a context model per kind of data. The font uses neighbouring pixels,
and the dictionaries the structure of the eZiText word graph
(node heads, character indexes and pointer bytes are modelled apart). `source/osk_unpack.c`
decodes them. Unpacking needs up to 380 KB of temporary memory (for a dictionary), freed right
after.

| Data                 | Raw    | LZSS                 | Packed |
|----------------------|--------|----------------------|--------|
| Font atlas           | 96 KB  | 35 KB                | 20 KB  |
| Dictionaries (all 9) | 889 KB | larger than raw      | 628 KB |

## Upgrading from 2.2

- The second toolbar tab is the cellphone keypad instead of the numpad, and `OSK_LAYOUT_NUMPAD`
  opens it in 123 mode. Use `OSK_FLAG_LOCK_LAYOUT` for the old digits-only pad.
- B is Shift now (as on the system keyboard) and − erases. Custom input code that wants B to step
  back through keypad letters should send `OSK_BTN_REVERSE` together with `OSK_BTN_SHIFT`.

## Upgrading from 1.x

- The keyboard now fills the screen and uses the Wii system keyboard layout. Pointer coordinates
  of keys changed, and the default focus is `q`.
- `title` is a placeholder inside the empty text box instead of a heading.
- The Alt key is the "More" button; the Cancel key is the Quit button in the toolbar. The ← / →
  caret keys are gone; use the 1 / 2 buttons or the pointer.
- The help line and the character counter are gone, so `OSK_FLAG_NO_HINTS` does nothing.
- On the German and French layouts, Caps and Shift follow the tables of the Wii keyboard (French
  Caps gives digits on the top row).

## Tests

`tests/selftest` drives `OSK_Update()` with scripted input and needs no controller. It covers
editing, max length, UTF-8, navigation and wrap, Shift and Caps, the More page, auto-repeat, 4:3 and
16:9 pointer mapping, the caret pointer, Enter and line breaks, the toolbar buttons and tabs, the
German and French tables, filters and flags, the sound triggers and decoder, and word prediction (ranking, capitalisation, accents,
the bar, scrolling, the length limit, damaged dictionaries and the console language mapping). On the Wii the verdict appears in the text box
(`SELFTEST PASS n/n`), then it cycles through every layout for a visual check. It runs in Dolphin.

The same cases also build for the desktop, together with a preview tool that draws the keyboard
with a software rasterizer that follows the GX path:

```sh
make -C tools/preview
tools/preview/wiiosk_selftest
tools/preview/wiiosk_preview out_dir 2     # one PNG per scene, at 2x
```

## Layout of this folder

```
include/wiiosk.h            public API
include/wiiosk_input_wii.h  libinput-wii adapter (header only)
include/wiiosk_sdl.h        SDL2 backend (Wii U)
include/wiiosk_input_wiiu.h libwiiuinput adapter (header only, Wii U)
source/osk_sdl.c            SDL2 drawing backend (Wii U)
source/osk_syswiiu.c        the Wii U's language and region
Makefile.wiiu               lib/libwiiuosk.a for the Wii U
source/                     library sources
source/dict/                generated dictionaries, one object per language
example/gx                  GX integration example
example/console             OSK_Prompt() example
example/input_wii           input through libinput-wii
tests/selftest              scripted self-test
tools/mkfont.py             generates source/osk_font_data.c from the font
tools/mkdict.py             generates source/dict/ from eZiText dictionaries
tools/mkbrsar.py            packs the keyboard's sound archive into source/osk_sound_data.c
tools/mktex.py              generates source/osk_tex_data.c from the keyboard's textures
tools/rcpack.py             the compressor for all built-in data (source/osk_unpack.c decodes)
nintendo_sdk_original/      original SDK package (local reference only, git-ignored)
```

## Provenance

This folder used to hold Nintendo's 2009 *Software Keyboard* SDK sample, which is NintendoWare/RVL
SDK code. That material is kept in `nintendo_sdk_original/` only for local reference and must not be
redistributed. wiiosk is a separate, original implementation that uses only libogc. The look is
modelled on the Wii system keyboard; no Nintendo code or layouts are included.

The dictionaries in `source/dict/` are not original work. They are the eZiText word lists by Zi
Corporation that ship with the Wii keyboard (`eZTSystem*.zsd`, `eZTNintendo*.znd`), as published
in [eZiTextTools](https://github.com/quatric/eZiTextTools). `tools/mkdict.py` keeps only the word
graph and the blocklist. They are not covered by the zlib license. If that matters for your project,
clear `cfg.dictionary`, `cfg.dictionaries` and `cfg.dictionary_count` after `OSK_DefaultConfig()` and
build your `osk_config` without it (`OSK_DefaultConfig()` references them, so they are linked); or load your own
dictionary.

The sound archive in `source/osk_sound_data.c` is not original work either. It is Nintendo's
`wiiSoftwareKeyboardSound.brsar` (packed, minus one unused wave) and is not covered by the zlib license.
It is linked only if you call `OSK_InitSound()` or `OSK_GetSound()`.

The textures in `source/osk_tex_data.c` are not original work. They are converted from the SDK's
`softKeyboard_external` TGA files by `tools/mktex.py` and are not covered by the zlib license.

The font is FOT-Rodin NTLG Pro DB by Fontworks, the typeface used by the Wii system menu. It is a
commercial font and is not included; `source/osk_font_data.c` holds glyph bitmaps rendered from it by
`tools/mkfont.py`. To build with a different font, pass its TTF/OTF to `tools/mkfont.py`; an
optional second font (`path[:index]`) supplies glyphs the first lacks. The shipped atlas was made
with `tools/mkfont.py FOT-RodinNTLGPro-DB.otf /System/Library/Fonts/Helvetica.ttc:1`.

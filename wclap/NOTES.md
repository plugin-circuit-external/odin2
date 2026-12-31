# Odin 2

A WCLAP port of [Odin 2](https://github.com/TheWaveWarden/odin2) by TheWaveWarden (GPL-3.0-or-later, tag v2.4.2 at 4723479). It
is not an official build.

Build: `scripts/build-port.sh ../odin2` in `circuit-forge`.

## What works

`check-port.sh` passes. Tried by script in the kit's test page, in Chromium:

- all oscillators, filters and effects, the order of the effects, drawing waves, chip waves and spectra
- modulation matrix, arpeggiator with its lights, unison, modulation wheel, reset
- preset browser: factory presets, new categories, saving, overwriting, deleting, importing and exporting presets and
  soundbanks, saved presets after the editor was reopened
- tuning: importing, exporting and resetting scales
- zoom, also after reopening, and loading a state while the editor is open

The sound is the original's: all 260 factory presets, rendered natively by the original engine and by this one with the same
random seeds, are identical to the bit. All 258 parameters have the same ids, names, ranges and defaults.

## What doesn't

- "Open Main Storage Path" opens nothing.
- Whether saved presets and settings survive a restart depends on the host giving the plugin a folder. In the test page they
  live in memory. Empty soundbanks and categories are not kept.
- The original allocates memory on the audio thread in places (arpeggiator, list of held notes, change of tempo). That is
  unchanged.

Not tested: keyboard mapping files, the page in a native host, long sessions.

The original's advertisement for another plugin of its author, shown after the editor was opened often, is still in.

## What was changed

Two modules: `module.wasm` plays, `ui.wasm` holds a second processor that is only edited and shown. `wclap/sync.h` lists what
they exchange beside parameters. In `Source/`:

- **Without an editor:** the processor compiles without the editor's code (`ODIN_HEADLESS`), and loading a patch also sets the
  order of the effects, which only the editor did.
- **Compile time:** the parameters are passed as one array, and the processor's constructor is `noexcept`. Without both, the
  first native load took minutes, with only the second 7.6 GB.
- **Dialogs** don't block (`Helpers::confirm`).
- **No threads:** images are scaled when they are first drawn (`ODIN_NO_THREADS`).
- A state without its "misc" part is ignored instead of crashing.
- Values in patches and tunings that are no numbers don't reach the sound: a parameter gets its default, a tuning is refused.
- Keyboard mappings (`.kbm`) whose reference note isn't in the first repetition of the mapping get the notes their file asks
  for. The original's tuning library read outside of the mapping then. A mapping with numbers above 10000 is refused. The
  library in `libs/` is unchanged, the build changes a copy.
- As in the original, so that sessions sound the same: with the reference note in the first repetition, the degree at which a
  mapping repeats is ignored. With 7 keys for a major scale and note 60 at 261.6 Hz, note 67 is 392 Hz instead of 523.3.
- What a patch holds beside parameters (voices of unison, steps of the arpeggiator, waves and so on) is kept within what the
  editor offers. A damaged number of voices crashed.
- Soundbanks with names that start with `~` in them are unpacked where they belong.
- Importing a file that is no patch says so and changes nothing. A name that exists already is refused, also in other case.

## Licences in the source tree

- The reverb and its equaliser come from zita-rev1 by Fons Adriaensen, GPL-2.0-or-later.
- The AKWF wavetables are by Adventure Kid, CC0. The source doesn't say where the `Leg` wavetables are from.
- The presets are by several authors, named in brackets, and have no licence of their own beside the repository's.
- The font Aldrich is OFL 1.1.

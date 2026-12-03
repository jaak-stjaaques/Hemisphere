# HEMISPHERE

<p align="center">
  <img src="docs/screenshots/boot.png" width="320" alt="HEMISPHERE boot screen: a dome, its left half a cyan grid, its right half pink folds, a gold seam between">
  <img src="docs/screenshots/brain.png" width="320" alt="BRAIN page: the brain from above, the left half a grid of steps, the right half folds with sparks, a gold bridge between">
</p>
<p align="center">
  <img src="docs/screenshots/callosum.png" width="320" alt="CALLOSUM page: L and R, and DUCK, SPARK, GLOW, LEARN crossing between them">
  <img src="docs/screenshots/dream.png" width="320" alt="DREAM page: the right mind's phrase, a slot a step">
</p>

> [!WARNING]
> **Not tested on a real FM‑1 yet.** HEMISPHERE has only been tested on a computer. Install it on your FM‑1 at your own
> risk, and keep the stock firmware or another firmware ready to flash back.

HEMISPHERE is **two minds that hear what you play**, for the **M‑VAVE FM‑1**. Use it for melodic techno, dub, electro
and ambient.

You press one key. Two hemispheres hear it, and each one makes something different of it:

- **The LEFT counts.** It has a mono voice for basslines and arps, with four engines: **LOGIC** (logic gates between
  two oscillators' bits), **FM**, **PULSE** and **SYNC**. Its generator, **LOGIC**, treats your notes as data. A rule
  turns them into a line on the grid: **SORT**, **BOUNCE**, **COUNT** (binary), **EUCLID**, **PRIMES**,
  **FIBONACCI**, **GRAY CODE**, **RULE 30**, **RULE 90** or **THUE‑MORSE**. A 16‑step **GRID** silences or accents
  steps, and **SLIDE** and **SWING** shape the line.
- **The RIGHT dreams.** It has four voices, with four engines: **WASH** (five saws), **GLASS** (an out‑of‑tune bell),
  **HAZE** (a sine that feeds on itself) and **BLOOM** (six partials, breathing). Its generator, **DREAM**,
  improvises on the same notes in one of four moods:
  - **DREAM** plays a melody of its own.
  - **CHORDS** plays the notes as changing voicings.
  - **ANSWER** speaks only when the left is silent.
  - **MIRROR** plays the left's line upside down.

  **MEMORY** decides how often it repeats a phrase and how often it forgets it. **RUBATO** sets how far it drifts
  off the beat.
- **The BRIDGE** (the corpus callosum) is what passes between the two minds:
  - The left **DUCKS** the right (a sidechain pump).
  - The left's accents **SPARK** a reply from the right.
  - The right's swells make the left **GLOW** (its filter opens).
  - The left **LEARNS** notes from the right.

  At **BRIDGE 0** you have a split brain. Give the right its own **CLOCK** (3 : 2, 4 : 3, or a slow Reich **PHASE**)
  and the two drift apart.
- **The DAY** is a cycle of 1 to 64 bars. By day the left leads. At night the left falls asleep, and the right dreams
  more, louder and deeper in the hall.
- **The BODY**: as a brain moves the opposite hand, each hemisphere plays on the opposite side of the stereo field
  (**LATERAL**).

**Complex inside, easy to play:**
- **One finger plays a chord** in the scale (**KEYS: CHORD**), so nothing sounds wrong.
- **SEL holds it.** With HOLD on, a new key replaces the held chord.
- **The music starts on the first key.**
- **Every preset has its own chord progression**, so **PLAY** plays something straight away. **REC** records your own
  progression.
- **The SELECT knob is a performance control.** Turn it from left‑brained to right‑brained.
- **Hold EDIT for a new sound.**

Every button has pages: press it again for the next page, and hold it for its switch. Settings are kept for **8 minds
and 8 USER slots**, and **SAVE** stores the sound and its progression together. HEMISPHERE also has an echo, a hall,
a chorus and drive. It sends MIDI out with **one channel per hemisphere**.

**Dinghy inside**: MIDI clock sync, MIDI in (notes snapped to the scale) and out, USB audio, FM‑1 Mirror and the
backup page. It also builds for the SMK‑37.

[Read the operator manual](docs/OPERATOR-MANUAL.md) · [Credits and licenses](LICENSING.md) · [Changelog](CHANGELOG.md)

**Version 0.1** builds as `hemisphere_0.1.fwsc` (on the `build` branch). The host tests pass. It has **not yet been
installed on a physical FM‑1**.

## Build

HEMISPHERE builds like [Dinghy](https://github.com/zvenson/dinghy), the platform it is written on. You need:
- Python 3 with Pillow;
- the JieLi toolchain (`tools/get_toolchain.sh`);
- three files of the JieLi AC79 SDK.

Then run `sh build.sh` (on macOS, through Docker). `sh tests/run_host.sh` runs HEMISPHERE on your computer: the
screens come out as PNG files and the sound as a WAV file. `tests/scripts/tour.txt` is a tour, and
`tests/scripts/play.txt` plays it. Every push to `main` builds the package on GitHub and leaves it on the `build`
branch.

## Credits

HEMISPHERE is written on [Dinghy](https://github.com/zvenson/dinghy) by zvenson: its platform, MIDI clock sync, MIDI,
mirror and backup kit. Dinghy carries the [Felucca](https://github.com/hugelton/Felucca) and
[SLOOP](https://github.com/isod89/sloop-fm1) platform work. The delay, the hall, the scales and the look of the pages
come from [LOOPHEADS](https://github.com/jaak-stjaaques/LOOPHEADS-public), [BUOY](https://github.com/jaak-stjaaques/BUOY),
[PLUMB](https://github.com/jaak-stjaaques/Plumb), [CLEPSYDRA](https://github.com/jaak-stjaaques/Clepsydra),
[NAUTILUS](https://github.com/jaak-stjaaques/Nautilus) and SWELL. The screen font is
[IBM Plex Mono](https://github.com/IBM/plex).

The firmware is distributed under [GPL-3.0-only](LICENSE). The [full credits](LICENSING.md) keep the upstream notices
and list the separately licensed assets.

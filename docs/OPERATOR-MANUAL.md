# HEMISPHERE operator manual

HEMISPHERE 0.1 for the M‑VAVE FM‑1. Two minds that hear what you play.

## The idea in one minute

<p align="center"><img src="screenshots/boot.png" width="320" alt="The boot screen: a brain as a dome, the left half a cyan grid, the right half rose waves; LEFT COUNTS, RIGHT DREAMS"></p>

You play one thing. Two hemispheres hear it, and each one makes something different of it.

**The LEFT counts.** It has one voice, made for basslines and arps. Its generator, **LOGIC**, treats the notes you hold
as data and uses a **rule** to turn them into a line on the grid. It is strict: always on time, always the same.

**The RIGHT dreams.** It has four voices, made for melodies, chords and pads. Its generator, **DREAM**, improvises on
the same notes. It remembers some phrases and forgets others, and it is never quite on time.

**The BRIDGE**, the corpus callosum, is what passes between them. When something crosses it, a gold pulse runs along
the fibres on the screen.

**The DAY** turns slowly. By day the left leads. At night the left falls asleep (it plays fewer notes) and the right
dreams more, louder and deeper in the hall.

**LATERAL**: a brain moves the opposite hand, so here each hemisphere plays on the opposite side. The left mind sounds
on the right, and the right mind on the left.

## Start here (one minute)

1. Switch it on and **press one key**. Each key plays a whole chord from the scale (A minor at first), and the music
   starts right away. The **left** brain plays a bassline on the grid. The **right** brain improvises a melody above
   it.
2. Press **SEL** to **hold** the chord, then take your hand away. Press another key and the new chord replaces the old
   one. Press SEL again to let go.
3. **Turn the SELECT knob** (the big one). Turn it left to hear only the logical left brain, and right to hear only
   the dreaming right brain.
4. Turn **PRESETS** to try another mind, and press **PLAY**. Every preset comes with its own chord progression.
5. **Hold EDIT** to get a new random sound for the hemisphere you are looking at.

You can't play a wrong note: every key, every MIDI note and everything the two minds play is in the scale.

The colours on the screen are the brain's: **cyan** is the left (logic), **rose** is the right (dream), and **gold** is
the bridge between them.

## The buttons

| | |
| --- | --- |
| **HOME, EDIT, ENV, LFO, ARP, SEQ, FX, GLO** | Each opens its pages. Press it again for the next page. The dots by the title show which page you are on. |
| **Hold** a page button | Its switch: see each page below. |
| **SEL** | **HOLD**: keeps the notes. With KEYS set to CHORD, a new key replaces the held chord. **Hold SEL** for silence. While recording chords, SEL adds a rest. |
| **PLAY** | Plays the chord progression, or stops it. |
| **REC** | Records a new progression: play chords one at a time (each is recorded when you let go of all its keys). REC again: done. |
| **SAVE** | Saves the mind (sound and progression) into a USER slot, and saves the settings. |
| **OCT+ / OCT−** | The keyboard's octave, ±2. |
| **SELECT** knob | **DOMINANCE**, on any page: from left‑brained, through equal, to right‑brained. |
| **ALGORITHM** knob | The engine of the hemisphere you are looking at. |
| **PRESETS** knob | Changes the mind: 8 factory minds, then USER 1 to 8. |
| **Knobs 1 to 4** | The four rows on the screen. |

You don't need to start or stop anything. When a generator has notes, the transport starts by itself, and it stops
again after a few seconds of silence. With a MIDI clock coming in, the master leads.

## HOME: the brain

**BRAIN.** <img src="screenshots/brain.png" width="240" align="right" alt="BRAIN page">The picture is the brain from
above. The left half is a grid of 16 steps: cells light up as the left plays them, and the gold frame shows where it
is. The right half is folds, and the dream's notes fly out of them as sparks. The bridge lies between them. The sun or
the moon is in the middle.

1. **DOMINANCE**: how loud each mind is (also on the SELECT knob).
2. **BRIDGE**: how much passes between them. At 0 you have a split brain.
3. **LATERAL**: how far each mind moves to the opposite side.
4. **DAY**: a day lasting 1 to 64 bars, or OFF.

Hold **HOME**: back to noon.

<br clear="right">

**CALLOSUM.** <img src="screenshots/callosum.png" width="240" align="right" alt="CALLOSUM page">These are the four
things that cross the bridge. Each one is scaled by BRIDGE.

1. **DUCK**: each left note ducks the right (a sidechain pump).
2. **SPARK**: a left accent can spark the right into answering at once.
3. **GLOW**: the right's swells open the left's filter.
4. **LEARN**: the left sometimes plays the right's note instead of its own.

<br clear="right">

**TIME.** <img src="screenshots/time.png" width="240" align="right" alt="TIME page">The sky is drawn as a dome, a
hemisphere, with the sun on it. Under it, the two minds' clocks run side by side.

1. **R CLOCK**: the right's clock against the left's. Choose SAME, TWICE, HALF, a polyrhythm (3 : 2, 2 : 3, 4 : 3,
   3 : 4, 5 : 4), or PHASE + / PHASE −. With PHASE, the right runs a little fast or slow and slides slowly away from
   the left and back (Steve Reich).
2. **SWING**: the left's off 16ths come late.
3. **NIGHT**: the sun by hand, from 0 (noon) to 100 (midnight). Turning it sets DAY to OFF.
4. **TEMPO**.

<br clear="right">

## EDIT: the sound

There are four pages: **LEFT**, **LEFT 2**, **RIGHT**, **RIGHT 2**. **ALGORITHM** changes the engine. **Hold EDIT** for a
new random sound for this hemisphere.

**LEFT** <img src="screenshots/left.png" width="240" align="right" alt="LEFT LOGIC page">and **RIGHT**: the engine's
wave (for BLOOM, its six partials).

1. **TIMBRE**
2. **MOD**
3. **CUTOFF**
4. **RESO**

Each engine names its own TIMBRE and MOD:

| Engine | TIMBRE | MOD |
| --- | --- | --- |
| **LOGIC** (left): two oscillators whose bits pass through a logic gate | RATIO between them (1/2 .. 4, whole and simple ratios) | GATE: XOR → AND → OR → SUM |
| **FM** (left): two sines | RATIO (1/2 .. 8) | INDEX (it falls with the filter envelope) |
| **PULSE** (left): a pulse and a square an octave down | WIDTH (50 % .. 94 %) | SUB |
| **SYNC** (left): a saw that restarts with a master | SYNC | SWEEP (the filter envelope sweeps it) |
| **WASH** (right): five saws, detuned, spread wide | DETUNE | SPREAD |
| **GLASS** (right): FM with an inharmonic ratio (a bell) | RATIO (1.41 .. 7.13, π) | INDEX (it rings and falls) |
| **HAZE** (right): a sine fed back into itself | WARMTH | AIR (breath, and a little wow) |
| **BLOOM** (right): six partials, each breathing on its own | BRIGHT | BLOOM (how far and how fast they breathe) |

**LEFT 2** and **RIGHT 2**: the filter curve.

1. **OCTAVE** (−3 .. +3)
2. **GLIDE**
3. **DRIVE**
4. **KEY TRACK**

<br clear="right">

<p align="center"><img src="screenshots/right.png" width="240" alt="RIGHT WASH: five saws, a chorus of them"> <img src="screenshots/left2.png" width="240" alt="LEFT 2: the left filter curve, OCTAVE, GLIDE, DRIVE and KEY TRACK"> <img src="screenshots/right2.png" width="240" alt="RIGHT 2: the right filter curve"></p>

## ENV

<p align="center"><img src="screenshots/env.png" width="240" alt="ENV LEFT: the left mind's envelope"> <img src="screenshots/env-right.png" width="240" alt="ENV RIGHT: the right mind's envelope"> <img src="screenshots/env-filter.png" width="240" alt="FILTER ENV: how each filter envelope opens and closes"></p>

There are three pages:
- **LEFT**: ATTACK, DECAY, SUSTAIN, RELEASE.
- **RIGHT**: ATTACK, DECAY, SUSTAIN, RELEASE.
- **FILTER**: how far each hemisphere's filter envelope opens the filter (L AMOUNT, R AMOUNT) and how fast it closes
  (L DECAY, R DECAY).

## LFO

<p align="center"><img src="screenshots/lfo.png" width="240" alt="LFO LEFT: the wave on CUTOFF"> <img src="screenshots/lfo-right.png" width="240" alt="LFO RIGHT: the right mind's wave"> <img src="screenshots/lfo-link.png" width="240" alt="LFO LINK: MIRROR, SYNC and the two LFOs on or off"></p>

There are three pages: **LEFT**, **RIGHT** and **LINK**. **Hold LFO** turns the LFO on or off (on LINK: MIRROR).

On LEFT and RIGHT, the knobs are:

1. **TARGET**: CUTOFF, PITCH, TIMBRE, MOD, PAN or LEVEL.
2. **RATE**: in tempo divisions (1/16 .. 16 bars) or in Hz.
3. **DEPTH**
4. **SHAPE**: SINE, TRIANGLE, RAMP UP, RAMP DOWN, SQUARE, S + H or DRIFT.

**LINK** has four switches:

1. **MIRROR**: the right's LFO becomes the left's, upside down. The two hemispheres move as mirror images.
2. **SYNC**: TEMPO or FREE.
3. **L LFO**: the left's LFO on or off.
4. **R LFO**: the right's LFO on or off.

## ARP: the two generators

There are four pages: **LOGIC**, **LOGIC 2**, **DREAM**, **DREAM 2**. **Hold ARP** turns LOGIC on or off (on the LOGIC
pages) or DREAM on or off (on the DREAM pages). With its generator off, a hemisphere plays your keys straight: the
left plays your newest note (it glides), and the right plays every note.

**LOGIC.** <img src="screenshots/logic.png" width="240" align="right" alt="LOGIC page">Its steps are shown in a row,
lit as they play.

1. **RULE**: how the left reads your notes.
   - **SORT**: low to high.
   - **DESCEND**: high to low.
   - **BOUNCE**: up, then back down.
   - **COUNT**: the step in binary; the note is the number of 1s in it.
   - **EUCLID**: HITS spread as evenly as possible over LENGTH.
   - **PRIMES**: plays only on prime steps.
   - **FIBONACCI**: 1 1 2 3 5 8.
   - **GRAY CODE**: binary counting where only one bit changes at a time.
   - **RULE 30**: a cellular automaton (chaos); a new row each cycle.
   - **RULE 90**: a cellular automaton (Sierpinski); a new row each cycle.
   - **THUE‑MORSE**: the fairest sequence.
2. **RATE**: 1/32 .. 1/4.
3. **LENGTH**: 1 .. 16 steps.
4. **RANGE**: how many octaves of your notes it uses (1 .. 4).

<br clear="right">

**LOGIC 2.**

1. **HITS**: turning it makes the rule EUCLID.
2. **ROTATE**
3. **GATE**: 100 % ties the notes.
4. **SLIDE**: OFF, ACCENTS, UPWARDS or LEGATO. A slide glides into the next note without starting the envelope again
   (acid).

**DREAM.** <img src="screenshots/dream.png" width="240" align="right" alt="DREAM page">Its phrase is shown one slot per
step, with a dot at each note's height.

1. **MOOD**:
   - **DREAM**: a melody of its own.
   - **CHORDS**: your notes as changing voicings.
   - **ANSWER**: speaks only when the left is silent.
   - **MIRROR**: the left's line upside down.
2. **DENSITY**: how often it plays.
3. **WANDER**: low stays on your chord's notes; high wanders through the scale and leaps.
4. **MEMORY**: 0 forgets everything. In between, it sometimes plays a remembered phrase again. **LOCKED** repeats its
   phrase like a loop.

<br clear="right">

**DREAM 2.**

1. **RATE**: 1/32 .. 1 bar.
2. **PHRASE**: 1 .. 16 steps; how long the phrase it remembers is.
3. **RUBATO**: STRICT, or up to ~100 ms late, with softer and louder notes.
4. **LENGTH**: how long its notes last.

## SEQ: chords and the grid

**CHORDS.** <img src="screenshots/chords.png" width="240" align="right" alt="CHORDS page">The progression is shown one
box per chord, named.

- Press **REC**, then play chords one at a time (SEL adds a rest). Press REC again when you are done.
- Press **PLAY** to play the progression. Both minds hear the chords as well as your keys.
- With a generator off, that hemisphere plays the chords straight: the left the lowest note, the right the chord.

1. **RATE**: 1/4 .. 4 bars a chord.
2. **CHORDS**: trims the progression.
3. **TRANSPOSE**: moves the whole progression by a step of the scale.
4. **ROTATE**

**Hold SEQ** clears the progression.

<br clear="right">

**GRID.** <img src="screenshots/grid.png" width="240" align="right" alt="GRID page">The left's 16 steps. On this page
**the first 16 keys are the steps**: tap a key to turn its step **on → accent → off**. The key lights show the grid.

1. **ACCENT**: how much louder accents are.
2. **FILL**: ALL, OFFBEATS (the kick's place left free), FOUR, 3 3 2, BROKEN, SPARSE or RANDOM.
3. **TURN**: rotates the grid.
4. **ACCENTS**: NONE, DOWNBEATS, OFFBEATS, 3 3 2 or RANDOM.

**Hold SEQ**: all steps on.

<br clear="right">

## FX

<p align="center"><img src="screenshots/fx.png" width="240" alt="FX MIX: ECHO, TIME, HALL and SIZE"> <img src="screenshots/fx-sends.png" width="240" alt="FX SENDS: how much each mind sends to the echo and the hall"> <img src="screenshots/fx-colour.png" width="240" alt="FX COLOUR: FEEDBACK, CHORUS, DRIVE and DAMP"></p>

There are three pages:
- **MIX**: ECHO, TIME (1/32 .. 1/4 dotted), HALL, SIZE.
- **SENDS**: how much each mind sends to each effect (L ECHO, R ECHO, L HALL, R HALL). At night the right sends more
  to the hall.
- **COLOUR**: FEEDBACK, CHORUS (the right's), DRIVE (warmth on everything), DAMP (the hall's).

## GLO

<p align="center"><img src="screenshots/glo.png" width="240" alt="GLOBAL: the key and scale on a keyboard, KEY, SCALE, KEYS and TEMPO"> <img src="screenshots/midi.png" width="240" alt="MIDI: CH IN, L OUT, R OUT and SYNC"></p>

There are two pages:
- **GLOBAL**: KEY, SCALE (48 of them), KEYS, TEMPO. On this page a key you press sets the KEY. KEYS is one of:
  - **CHORD** (one finger, a chord: the default);
  - **NOTES** (what you play);
  - **SPLIT** (below E4 the left hears, from E4 the right).
- **MIDI**: CH IN, L OUT, R OUT (each mind on its own channel, or OFF), SYNC (AUTO / INTERNAL).

## The minds (presets)

| | |
| --- | --- |
| **WAKING STATE** | Pulse bass in order, the right dreaming a melody over wide saws. |
| **DUB CORTEX** | An FM bass on a Euclid 5/16; glass chords echoing for ever. |
| **ACID LOGIC** | A sync line by RULE 30, sliding on its accents; the haze answers in the gaps; GLOW opens the left. |
| **LUCID TRANCE** | A rolling bass on the off 16ths; wide saw chords pumping with it (DUCK). |
| **REM SLEEP** | An 8‑bar day; FM bells on prime steps; at night the blooming dream. |
| **SPLIT BRAIN** | No bridge. The right on a locked phrase and a clock of its own that slowly slides away (PHASE +). |
| **GOLDEN RATIO** | Fibonacci electro, swung; the right mirrors it; the left learns from it. |
| **COUNTING SHEEP** | Counting in binary, falling asleep over 4 bars; the haze answers. |

## MIDI

- **In**: notes (snapped to the scale, as chords with KEYS on CHORD), the clock and transport, program changes (the
  minds), CC 7 (volume), the sustain pedal, pitch bend.
- **Out**: everything each mind plays, on its own channel (by default the left on 1 and the right on 2).

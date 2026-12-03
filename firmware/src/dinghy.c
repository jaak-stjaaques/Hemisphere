/* SPDX-License-Identifier: GPL-3.0-only */
/* HEMISPHERE: an FM-1 firmware on Dinghy. Two minds hear what you play.
 *
 * The LEFT counts: it turns your notes into a line on the grid by a rule (SORT .. EUCLID, PRIMES, FIBONACCI, RULE 30).
 * The RIGHT dreams: it improvises around the same notes (a melody, chords, answers, the left upside down). Between
 * them the BRIDGE (the corpus callosum): the left ducks the right, sparks it, the right makes the left glow, the left
 * learns from it. By day the left leads; at night it sleeps and the right dreams louder.
 *
 * Easy to play: one finger is a chord (KEYS: CHORD), every note is in the scale, SEL holds it, and the music starts on
 * the first key. Every button has pages: press it again for the next; hold it for its switch.
 *
 *   HOME  BRAIN (DOMINANCE, BRIDGE, LATERAL, DAY) . CALLOSUM (DUCK, SPARK, GLOW, LEARN) . TIME (R CLOCK, SWING, NIGHT, TEMPO)
 *   EDIT  LEFT . LEFT 2 . RIGHT . RIGHT 2      (ALGORITHM: the engine; hold EDIT: a new sound)
 *   ENV   LEFT . RIGHT . FILTER
 *   LFO   LEFT . RIGHT . LINK                  (hold LFO: that LFO on / off)
 *   ARP   LOGIC . LOGIC 2 . DREAM . DREAM 2    (hold ARP: LOGIC / DREAM on / off)
 *   SEQ   CHORDS . GRID                        (REC records chords, PLAY plays them; hold SEQ: clear)
 *   FX    MIX . SENDS . COLOUR
 *   GLO   KEY . MIDI
 *   SELECT the DOMINANCE, anywhere: left-brained .. right-brained.  SEL: HOLD (held: silence).  OCT+ / OCT-: octave
 *
 * The files: hemisphere.h (the voices, the engines, LOGIC, DREAM, the bridge; the audio interrupt), effects.h (echo,
 * hall, chorus, drive), scale.h (48 scales), this file (the keys, the chords, the presets, the pages). platform.c and
 * the kit_*.h are Dinghy's. */
#include <stdint.h>
#define APP_NAME "HEMISPHERE"
static void app_idle(void);
static void clock_rt(uint32_t st);
static void gen_tick(uint32_t tick);
static int32_t gen_ofs;
#define LCD_IDLE app_idle                       /* while the screen's DMA runs: MIDI in */
#define MIDI_RT_HOOK(st) clock_rt(st)           /* clock and transport as they arrive: kit_clock.h */
#define CLOCK_TICK(tick, ofs) (gen_ofs = (int32_t)(ofs), gen_tick(tick), gen_ofs = 0)
#define LCD_MIRROR 1                            /* FM-1 Mirror: kit_mirror.h */
#define CV_MAX (240u * 150u)
#define BACKUP_TAG0 'H'
#define BACKUP_TAG1 'E'
#include "platform.c"

#include "kit_clock.h"
#include "scale.h"
#include "hemisphere.h"
#include "effects.h"

static void live_note(uint32_t on, uint32_t note, uint32_t vel);
static void live_panic(void);
static void midi_program(uint32_t p);
#define MIDI_NOTE(on, note, vel) live_note(on, note, vel)
#define MIDI_PANIC() live_panic()
#define MIDI_PROGRAM(p) midi_program(p)
#include "kit_midi.h"

/* ------------------------------------------------------------------------------------------------ the sound */
static int32_t output_level(int32_t sample)
{
    int32_t m = sample < 0 ? -sample : sample;  /* a soft ceiling (as LOOPHEADS) */
    if (m > 20000) {
        int32_t excess = m - 20000;
        m = 20000 + 12000 * excess / (12000 + excess);
    }
    return sample < 0 ? -m : m;
}

static void app_audio(int32_t *out, uint32_t frames)
{
    clock_audio(frames);
    bend_q8 = bend_q12() >> 4;
    events_take();
    for (uint32_t b = 0; b < frames; b += SUB) {
        uint32_t n = frames - b < SUB ? frames - b : SUB;
        voices_block(b, n);
        effects_mix(out, b, n);
    }
    int32_t vol = midi_vol_q15();
    for (uint32_t i = 0; i < 2u * frames; i++) out[i] = (output_level(out[i] * 23 >> 4) * vol) >> 15;   /* (x 1.44) */
}

#include "kit_mirror.h"
#define BACKUP_STOP() (live_panic(), clock_stop())
#include "kit_backup.h"

/* ---------------------------------------------------------------------------------------------- settings
 * The key, the scale, how the keys play and MIDI are yours, not the sound's: they stay when a preset is loaded, and
 * SAVE keeps them. */
#define LONG_MS 600u
#define SET_VER 1u
enum { KM_CHORD, KM_NOTES, KM_SPLIT, KEYMODES };
static const char *const keymode_names[KEYMODES] = {"CHORD", "NOTES", "SPLIT"};
static const char *const keymode_blurb[KEYMODES] = {"ONE FINGER, A CHORD", "WHAT YOU PLAY", "LOW: LEFT  HIGH: RIGHT"};
static struct { uint8_t ver, ch, sync_int, tempo, key, scale, keys, out_l, out_r, pad[3]; } set = {SET_VER, 0, 0, 120, 9, 2, KM_CHORD, 1, 2, {0}};

static char *put_num(char *p, int32_t v, int sign)
{
    char tmp[12];
    uint32_t n = 0, u = (uint32_t)(v < 0 ? -v : v);
    if (v < 0) *p++ = '-';
    else if (sign && v > 0) *p++ = '+';
    do { tmp[n++] = (char)('0' + u % 10u); u /= 10u; } while (u);
    while (n) *p++ = tmp[--n];
    *p = 0;
    return p;
}
static char *put_str(char *p, const char *s) { while (*s) *p++ = *s++; *p = 0; return p; }

static const char *const pc_names[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static int32_t step_pc(int32_t step) { int32_t n = ((scale_step_pitch(step) + 128) >> 8) % 12; return n < 0 ? n + 12 : n; }

static uint32_t retune;
static void scale_apply(void)
{
    scale_select(set.scale);
    scale_now.transpose = (int8_t)(set.key > 6u ? (int32_t)set.key - 12 : (int32_t)set.key);   /* (the nearest C) */
    retune++;
}

/* ------------------------------------------------------------------------------------------------- the presets
 * A preset is a mind: the two voices, LOGIC and DREAM, the bridge, the day, the FX, and its chord progression.
 * 8 to start from and 8 USER slots that SAVE fills. */
#define FACTORY 8u
#define USERS 8u
static const char *const factory_names[FACTORY] = {
    "WAKING STATE", "DUB CORTEX", "ACID LOGIC", "LUCID TRANCE", "REM SLEEP", "SPLIT BRAIN", "GOLDEN RATIO", "COUNTING SHEEP"
};

static void side_default(side_t *s, int side)
{
    static const side_t zero;
    *s = zero;
    s->engine = 0; s->timbre = 30; s->mod = 40; s->cutoff = side ? 70 : 45;
    s->reso = side ? 15 : 35; s->drive = side ? 10 : 25; s->level = side ? 80 : 90; s->octave = side ? 1 : -1;
    s->attack = side ? 30 : 2; s->decay = side ? 55 : 40; s->sustain = side ? 70 : 30; s->release = side ? 60 : 30;
    s->fenv = side ? 25 : 50; s->fdecay = side ? 60 : 40; s->glide = side ? 15 : 10; s->keytrack = 50;
    s->lfo_target = LT_CUTOFF; s->lfo_rate = side ? 25 : 40; s->lfo_depth = side ? 25 : 15; s->lfo_shape = LS_SINE;
    s->lfo_on = 1; s->echo_send = side ? 45 : 20; s->hall_send = side ? 60 : 15;
}

static const int8_t prog_minor[4][3] = {{0, 2, 4}, {-2, 0, 2}, {2, 4, 6}, {-1, 1, 3}};      /* i  VI  III  VII */
static const int8_t prog_dub[2][3] = {{0, 2, 4}, {3, 5, 7}};                               /* i  iv */
static const int8_t prog_drone[2][3] = {{0, 4, 7}, {-2, 2, 4}};

static void prog_set(chords_t *c, const int8_t (*p)[3], uint32_t n, uint8_t rate)
{
    *c = (chords_t){{{0}}, {0}, 0, 0, {0}};
    for (uint32_t i = 0; i < n; i++) { for (uint32_t k = 0; k < 3u; k++) c->note[i][k] = p[i][k]; c->len[i] = 3; }
    c->n = (uint8_t)n;
    c->rate = rate;
}

static void factory_make(uint32_t i, patch_t *p, chords_t *c)
{
    static const patch_t zero;
    *p = zero;
    side_default(&p->s[HL], HL);
    side_default(&p->s[HR], HR);
    p->logic_on = 1; p->method = LM_SORT; p->l_rate = 2; p->l_length = 8; p->l_range = 1; p->l_hits = 5; p->l_gate = 55;
    p->l_accent = 60; p->l_slide = SL_OFF;
    p->dream_on = 1; p->dmode = DM_DREAM; p->density = 55; p->wander = 35; p->memory = 60; p->r_rate = 4; p->phrase = 8;
    p->rubato = 25; p->r_len = 70;
    p->dominance = 50; p->bridge = 60; p->lateral = 35; p->day = 0; p->duck = 40; p->spark = 40; p->glow = 30; p->learn = 0;
    p->lfo_sync = 1; p->night = 0;
    p->echo = 45; p->echo_time = 6; p->hall = 50; p->size = 60; p->feedback = 40; p->chorus = 35; p->drive = 10; p->damp = 40;
    p->grid_on = 0xFFFFu; p->grid_acc = 0;
    prog_set(c, prog_minor, 4, 2);
    switch (i) {
    case 1:   /* DUB CORTEX: a sparse FM bass on a Euclid, chords that echo for ever */
        p->s[HL].engine = EL_FM; p->s[HL].timbre = 15; p->s[HL].mod = 30; p->s[HL].cutoff = 35; p->s[HL].octave = -1;
        p->s[HL].decay = 50; p->s[HL].sustain = 50;
        p->s[HR].engine = ER_GLASS; p->s[HR].timbre = 10; p->s[HR].mod = 25; p->s[HR].attack = 8; p->s[HR].sustain = 20;
        p->s[HR].decay = 45; p->s[HR].release = 55; p->s[HR].cutoff = 55; p->s[HR].echo_send = 90; p->s[HR].octave = 0;
        p->method = LM_EUCLID; p->l_length = 16; p->l_hits = 5; p->dmode = DM_CHORDS; p->density = 45; p->r_rate = 3;
        p->r_len = 20; p->echo = 70; p->echo_time = 6; p->feedback = 70; p->chorus = 60; p->duck = 20; p->spark = 60;
        p->s[HL].level = 68; p->s[HR].level = 70;
        prog_set(c, prog_dub, 2, 3);
        break;
    case 2:   /* ACID LOGIC: a squelching line by RULE 30, sliding on its accents; the right answers in the gaps */
        p->s[HL].engine = EL_SYNC; p->s[HL].timbre = 20; p->s[HL].mod = 60; p->s[HL].cutoff = 30; p->s[HL].reso = 80;
        p->s[HL].fenv = 70; p->s[HL].fdecay = 35; p->s[HL].drive = 50; p->s[HL].octave = -1; p->s[HL].glide = 20;
        p->s[HR].engine = ER_HAZE; p->s[HR].timbre = 40; p->s[HR].mod = 30; p->s[HR].octave = 1;
        p->method = LM_RULE30; p->l_length = 16; p->l_range = 2; p->l_slide = SL_ACCENT; p->l_gate = 60;
        p->dmode = DM_ANSWER; p->density = 70; p->r_rate = 2; p->r_len = 40; p->glow = 60; p->drive = 12;
        p->grid_acc = 0x1111u; p->s[HL].level = 52; p->s[HR].level = 55;
        break;
    case 3:   /* LUCID TRANCE: a rolling bass, wide saws that pump with it */
        p->s[HL].engine = EL_PULSE; p->s[HL].timbre = 10; p->s[HL].mod = 60; p->s[HL].cutoff = 40; p->s[HL].octave = -1;
        p->s[HL].reso = 30; p->s[HL].fenv = 40;
        p->s[HR].engine = ER_WASH; p->s[HR].timbre = 55; p->s[HR].mod = 70; p->s[HR].attack = 5; p->s[HR].sustain = 85;
        p->s[HR].cutoff = 62; p->s[HR].octave = 0;
        p->method = LM_SORT; p->l_rate = 2; p->l_length = 4; p->grid_on = 0xEEEEu;   /* (the off-16ths: the kick's place left free) */
        p->dmode = DM_CHORDS; p->density = 90; p->r_rate = 4; p->r_len = 45; p->duck = 85; p->spark = 0;
        p->echo_time = 6; p->hall = 40; p->s[HL].level = 70; p->s[HR].level = 60;
        break;
    case 4:   /* REM SLEEP: an 8-bar day; bells on primes; at night the blooming dream */
        p->s[HL].engine = EL_FM; p->s[HL].timbre = 30; p->s[HL].mod = 45; p->s[HL].octave = 0; p->s[HL].decay = 60;
        p->s[HL].sustain = 0; p->s[HL].release = 60; p->s[HL].cutoff = 60;
        p->s[HR].engine = ER_BLOOM; p->s[HR].timbre = 45; p->s[HR].mod = 70; p->s[HR].attack = 60; p->s[HR].release = 75;
        p->method = LM_PRIME; p->l_length = 13; p->l_rate = 4; p->l_range = 2; p->dmode = DM_DREAM; p->density = 40;
        p->r_rate = 6; p->r_len = 90; p->rubato = 60; p->day = 4; p->hall = 80; p->size = 85; p->duck = 0;
        prog_set(c, prog_drone, 2, 4);
        break;
    case 5:   /* SPLIT BRAIN: no bridge; the right on a clock of its own that slides away (Reich) */
        p->s[HL].engine = EL_LOGIC; p->s[HL].timbre = 40; p->s[HL].mod = 20; p->s[HL].cutoff = 55; p->s[HL].octave = 0;
        p->s[HR].engine = ER_GLASS; p->s[HR].timbre = 30; p->s[HR].mod = 40; p->s[HR].octave = 1; p->s[HR].sustain = 10;
        p->method = LM_BOUNCE; p->l_length = 12; p->dmode = DM_DREAM; p->memory = 100; p->phrase = 12; p->r_rate = 2;
        p->density = 80; p->rubato = 0; p->r_clock = 8; p->bridge = 0; p->lateral = 80;
        break;
    case 6:   /* GOLDEN RATIO: Fibonacci electro; the right mirrors it */
        p->s[HL].engine = EL_LOGIC; p->s[HL].timbre = 0; p->s[HL].mod = 55; p->s[HL].cutoff = 50; p->s[HL].reso = 50;
        p->s[HR].engine = ER_WASH; p->s[HR].timbre = 20; p->s[HR].mod = 30; p->s[HR].octave = 1; p->s[HR].sustain = 40;
        p->method = LM_FIBO; p->l_length = 16; p->l_range = 2; p->dmode = DM_MIRROR; p->density = 50; p->r_rate = 2;
        p->swing = 30; p->learn = 30; p->s[HL].level = 100; p->s[HR].level = 100;
        break;
    case 7:   /* COUNTING SHEEP: binary counting, falling asleep; the haze answers */
        p->s[HL].engine = EL_PULSE; p->s[HL].timbre = 50; p->s[HL].mod = 0; p->s[HL].octave = 0; p->s[HL].cutoff = 55;
        p->s[HR].engine = ER_HAZE; p->s[HR].timbre = 20; p->s[HR].mod = 60; p->s[HR].octave = 1; p->s[HR].attack = 40;
        p->method = LM_COUNT; p->l_length = 16; p->l_range = 3; p->l_rate = 4; p->dmode = DM_ANSWER; p->r_rate = 4;
        p->day = 3; p->hall = 55; p->learn = 40; p->s[HL].level = 45; p->s[HR].level = 42;
        break;
    default: break;   /* WAKING STATE */
    }
}

static struct { uint32_t magic; patch_t user[USERS]; chords_t prog[USERS]; } store;
#define PRESET_MAGIC 0x48454D31u                /* "HEM1" */
#define PRESET_BLOB 0u
static uint8_t preset, last_user = FACTORY;

static void preset_name(uint8_t p, char *b)
{
    if (p < FACTORY) { put_str(b, factory_names[p]); return; }
    put_num(put_str(b, "USER "), p - (int32_t)FACTORY + 1, 0);
}

/* every byte of a patch in its range (a preset read from flash may be anything) */
static void patch_fix(patch_t *p)
{
#define LIM(f, hi) do { if (p->f > (hi)) p->f = (hi); } while (0)
    for (int s = 0; s < 2; s++) {
        side_t *d = &p->s[s];
        if (d->engine >= ENGINES) d->engine = 0;
        if (d->timbre > 100) d->timbre = 100;
        if (d->mod > 100) d->mod = 100;
        if (d->cutoff > 100) d->cutoff = 100;
        if (d->reso > 100) d->reso = 100;
        if (d->drive > 100) d->drive = 100;
        if (d->level > 100) d->level = 100;
        d->octave = (int8_t)clampi(d->octave, -3, 3);
        if (d->attack > 100) d->attack = 100;
        if (d->decay > 100) d->decay = 100;
        if (d->sustain > 100) d->sustain = 100;
        if (d->release > 100) d->release = 100;
        if (d->fenv > 100) d->fenv = 100;
        if (d->fdecay > 100) d->fdecay = 100;
        if (d->glide > 100) d->glide = 100;
        if (d->keytrack > 100) d->keytrack = 100;
        if (d->lfo_target >= LFO_TARGETS) d->lfo_target = 0;
        if (d->lfo_rate > 100) d->lfo_rate = 100;
        if (d->lfo_depth > 100) d->lfo_depth = 100;
        if (d->lfo_shape >= LFO_SHAPES) d->lfo_shape = 0;
        d->lfo_on &= 1u;
        if (d->echo_send > 100) d->echo_send = 100;
        if (d->hall_send > 100) d->hall_send = 100;
    }
    p->logic_on &= 1u; p->dream_on &= 1u; p->lfo_mirror &= 1u; p->lfo_sync &= 1u;
    if (p->method >= METHODS) p->method = 0;
    if (p->l_rate >= 7u) p->l_rate = 2;
    p->l_length = (uint8_t)clampi(p->l_length, 1, 16);
    p->l_range = (uint8_t)clampi(p->l_range, 1, 4);
    p->l_hits = (uint8_t)clampi(p->l_hits, 1, 16);
    LIM(l_rotate, 15); LIM(l_gate, 100); LIM(l_accent, 100); LIM(swing, 100);
    if (p->l_gate < 5u) p->l_gate = 5;
    if (p->l_slide >= SLIDES) p->l_slide = 0;
    if (p->dmode >= DMODES) p->dmode = 0;
    LIM(density, 100); LIM(wander, 100); LIM(memory, 100); LIM(rubato, 100); LIM(r_len, 100);
    if (p->r_rate >= RATES) p->r_rate = 4;
    p->phrase = (uint8_t)clampi(p->phrase, 1, PHRASE_MAX);
    if (p->r_clock >= RCLOCKS) p->r_clock = 0;
    LIM(dominance, 100); LIM(bridge, 100); LIM(lateral, 100); LIM(day, 7);
    LIM(duck, 100); LIM(spark, 100); LIM(glow, 100); LIM(learn, 100); LIM(night, 100);
    LIM(echo, 100); LIM(echo_time, 8); LIM(hall, 100); LIM(size, 100); LIM(feedback, 90); LIM(chorus, 100);
    LIM(drive, 100); LIM(damp, 100);
#undef LIM
}

static void chords_fix(chords_t *c)
{
    if (c->n > CHORDS_MAX) c->n = 0;
    if (c->rate >= CHORD_RATES) c->rate = 2;
    for (uint32_t i = 0; i < CHORDS_MAX; i++) {
        if (c->len[i] > CHORD_NOTES) c->len[i] = 0;
        for (uint32_t k = 0; k < CHORD_NOTES; k++)
            if (c->note[i][k] != CHORD_REST) c->note[i][k] = (int8_t)clampi(c->note[i][k], -40, 40);
    }
}

static void preset_load(uint8_t p)
{
    if (p >= FACTORY + USERS) p = 0;
    preset = p;
    patch_t next;
    chords_t prog;
    if (p < FACTORY) factory_make(p, &next, &prog);
    else { next = store.user[p - FACTORY]; prog = store.prog[p - FACTORY]; last_user = p; }
    patch_fix(&next);
    chords_fix(&prog);
    uint32_t was = chords_playing;
    chords_playing = 0;
    chords = prog;
    pat = next;
    phrase_forget();
    chords_playing = was && chords.n;
}

static void presets_init(void)
{
    if (blob_load(PRESET_BLOB, &store, sizeof store) < 0 || store.magic != PRESET_MAGIC) {
        store.magic = PRESET_MAGIC;
        for (uint32_t i = 0; i < USERS; i++) factory_make(i, &store.user[i], &store.prog[i]);
    }
}

static void midi_program(uint32_t p) { preset_load((uint8_t)(p % (FACTORY + USERS))); }

/* ------------------------------------------------------------------------------------- the derived settings */
#define ECHOS 9u
static const uint8_t echo_clocks[ECHOS] = {3, 4, 6, 8, 9, 12, 18, 24, 36};
static const char *const echo_names[ECHOS] = {"1/32", "1/16 T", "1/16", "1/8 T", "1/16 D", "1/8", "1/8 D", "1/4", "1/4 D"};
static const uint8_t day_bars[8] = {0, 1, 2, 4, 8, 16, 32, 64};

static uint32_t blocks_of(uint32_t ms) { uint32_t b = ms * 2756u / 1000u; return b ? b : 1u; }
static uint32_t lfo_mhz(uint8_t rate)            /* 0.02 .. 20 Hz, in thousandths */
{
    uint32_t e = rate * 10u * 768u / 100u, oct = e / 768u;
    return ((20u * (exp2_q30[e % 768u] >> 14)) >> 16) << oct;
}
static uint32_t bpm_now(void) { uint32_t b = (clock_bpm10() + 5u) / 10u; return b < 30u ? 30u : b > 300u ? 300u : b; }
static uint8_t lfo_sync_index(uint8_t rate) { uint32_t i = rate * LFO_SYNCS / 101u; return (uint8_t)(i < LFO_SYNCS ? i : LFO_SYNCS - 1u); }

static int32_t night_now;                       /* Q15: the main loop's own (the day's) */
static int32_t dominance_eff(void) { return clampi(pat.dominance + (night_now * 35 >> 15), 0, 100); }

static void sound_publish(void)
{
    uint32_t bpm = bpm_now();
    tick_frames = 110250u / bpm;
    for (int s = 0; s < 2; s++) {
        const side_t *d = &pat.s[s];
        volatile sidep_t *P = &sp[s];
        P->atk = ENV_ONE / (int32_t)blocks_of(time_ms[d->attack]);
        P->dec = (int32_t)fall_q24[d->decay > 99u ? 99u : d->decay];
        P->sus = ENV_ONE / 100 * d->sustain;
        P->rel = (int32_t)fall_q24[d->release > 99u ? 99u : d->release];
        P->fdec = (int32_t)fall_q24[clampi(d->fdecay / 2 + 30, 0, 99)];
        P->cutoff_q8 = (24 + d->cutoff * 108 / 100) * 256;
        P->fenv_q8 = d->fenv * 60 * 256 / 100;
        P->q14 = 32767 - d->reso * 30000 / 100;
        P->keytrack = d->keytrack * 256 / 100;
        P->timbre = d->timbre * 327;
        P->mod = d->mod * 327;
        P->level = d->level * 300;
        P->drive = 256 + d->drive * 6;
        P->octave_q8 = d->octave * 12 * 256;
        P->glide_blocks = d->glide ? (int32_t)blocks_of(d->glide * d->glide / 5u + 5u) : 0;
        P->lfo_inc = lfo_mhz(d->lfo_rate) * 97392u / 1000u;
        lfo_sync_frames[s] = pat.lfo_sync ? lfo_sync_ticks[lfo_sync_index(d->lfo_rate)] * tick_frames : 0u;
        P->lfo_depth = d->lfo_depth * 327;
        P->lfo_target = d->lfo_target;
        P->lfo_shape = d->lfo_shape;
        P->lfo_on = d->lfo_on;
        P->engine = d->engine;
        send_q15[s][0] = d->echo_send * 327;
        send_q15[s][1] = d->hall_send * 327;
    }
    /* the brain: DOMINANCE (and the night) as two gains; LATERAL; the bridge's four, scaled by BRIDGE */
    int32_t dm = dominance_eff();
    gain_q15[HL] = clampi((100 - dm) * 32767 / 50, 0, 32767);
    gain_q15[HR] = clampi(dm * 32767 / 50, 0, 32767);
    lateral_q15 = pat.lateral * 327;
    night_q15 = night_now;
    int32_t br = pat.bridge * 327;
    bridge_q15[0] = mul15(pat.duck * 262, br);            /* (DUCK: down to -14 dB) */
    bridge_q15[1] = mul15(pat.spark * 327, br);
    bridge_q15[2] = mul15(pat.glow * 327, br);
    bridge_q15[3] = mul15(pat.learn * 164, br);           /* (LEARN: at most every other note) */
    /* the FX */
    chorus_q15 = pat.chorus * 220;
    drive_q8 = 256 + pat.drive * 5;
    static uint32_t previous = ~0u, hall_prev = ~0u;
    uint32_t hs = (uint32_t)pat.hall | (uint32_t)pat.size << 8 | (uint32_t)pat.damp << 16;
    if (hs != hall_prev) { hall_prev = hs; hall_configure(pat.hall != 0, (uint8_t)(40u + pat.size * 70u / 100u), (uint8_t)(pat.damp * 90u / 100u), pat.hall); }
    uint32_t state = bpm | (uint32_t)pat.echo_time << 9 | (uint32_t)pat.feedback << 13 | (uint32_t)pat.echo << 20;
    if (state != previous) {
        previous = state;
        delay_configure(pat.echo != 0, delay_tempo_samples(bpm, echo_clocks[pat.echo_time % ECHOS]), pat.feedback, pat.echo);
    }
}

/* the day: a cycle of DAY bars (or the sun by hand: NIGHT). Noon at 0, midnight half way */
static uint32_t day_q16, day_last_ms, day_acc;   /* day_acc: how far into the day, in 1/5000 of a tick */
static void day_poll(uint32_t now)
{
    uint32_t dt = now - day_last_ms;
    day_last_ms = now;
    if (dt > 1000u) dt = 1000u;
    if (!pat.day) { night_now = pat.night * 327; return; }
    uint32_t len = day_bars[pat.day] * 96u * 5000u;   /* (64 bars: 30.7 M) */
    day_acc = (day_acc + dt * bpm_now() * 2u) % len;   /* (a tick is 60000 / (24 bpm) ms: 5000 / (2 bpm) a ms) */
    day_q16 = day_acc / ((len + 65535u) >> 16);
    if (day_q16 > 0xFFFFu) day_q16 = 0xFFFFu;
    night_now = (32767 - sinq((day_q16 << 16) + 0x40000000u)) / 2;
}

/* ---------------------------------------------------------------------------------------------- the notes
 * What each hemisphere hears is a set of steps of the scale: the keys held, the notes HOLD keeps, MIDI's. With its
 * generator on, a hemisphere gets the set as a list (in_list); off, it plays the set straight: the left the newest
 * note (a mono voice that glides), the right every note (as note on / off for the interrupt). */
#define STEP_LO (-64)
typedef struct { uint32_t w[4]; } stepset_t;
static void ss_add(stepset_t *s, int32_t st) { st -= STEP_LO; if (st >= 0 && st < 128) s->w[st >> 5] |= 1u << (st & 31); }
static void ss_del(stepset_t *s, int32_t st) { st -= STEP_LO; if (st >= 0 && st < 128) s->w[st >> 5] &= ~(1u << (st & 31)); }
static int ss_has(const stepset_t *s, int32_t st) { st -= STEP_LO; return st >= 0 && st < 128 && (s->w[st >> 5] >> (st & 31) & 1u); }
static int ss_empty(const stepset_t *s) { return !(s->w[0] | s->w[1] | s->w[2] | s->w[3]); }
static int ss_same(const stepset_t *a, const stepset_t *b) { for (int i = 0; i < 4; i++) if (a->w[i] != b->w[i]) return 0; return 1; }
static void ss_or(stepset_t *a, const stepset_t *b) { for (int i = 0; i < 4; i++) a->w[i] |= b->w[i]; }

static stepset_t keys_set[2], hold_set[2], midi_set[2], sounding[2], published[2];
static uint8_t hold_on;
static int8_t kbd_oct;                          /* OCT+ / OCT-: -2 .. +2 */
static int32_t newest[2] = {-999, -999};        /* the newest note in (the left's mono voice plays it) */
static int32_t left_playing = -999;
static uint8_t gen_was[2];

static void ev_push(uint8_t type, uint8_t side, uint8_t id, int32_t step, int32_t vel)
{
    if (ev_w - ev_r >= EV_N) return;
    note_ev_t *e = &ev_q[ev_w % EV_N];
    e->type = type; e->side = side; e->id = id; e->step = (int16_t)step; e->vel = (int16_t)vel;
    ev_w++;
}

/* MIDI out: a channel each (GLO 2); notes the ISR played go off by the clock here */
#define OFFS 32u
static struct { uint8_t ch, note; uint32_t at; } offs[OFFS];
static uint8_t sent_r[128], sent_l;
static uint32_t out_ch(int side) { uint32_t c = side ? set.out_r : set.out_l; return c ? c - 1u : 0xFFu; }
static void midi_on(int side, uint32_t note, uint32_t vel) { uint32_t c = out_ch(side); if (c < 16u) midi_send(0x90u | c, note & 127u, vel); }
static void midi_off(int side, uint32_t note) { uint32_t c = out_ch(side); if (c < 16u) midi_send(0x80u | c, note & 127u, 0); }
static uint8_t step_note(int side, int32_t step) { return (uint8_t)clampi((scale_step_pitch(step) + pat.s[side].octave * 12 * 256 + 128) >> 8, 0, 127); }

static void midi_gen_out(uint32_t now)
{
    static uint32_t mo_r;
    while (mo_r != mo_w) {
        mo_ev_t m = mo_q[mo_r % MO_N];
        mo_r++;
        uint32_t c = out_ch(m.side);
        if (c >= 16u) continue;
        midi_send(0x90u | c, m.note, m.vel);
        for (uint32_t i = 0; i < OFFS; i++) if (!offs[i].at) { offs[i].ch = (uint8_t)c; offs[i].note = m.note; offs[i].at = now + m.gate_ms; break; }
    }
    for (uint32_t i = 0; i < OFFS; i++)
        if (offs[i].at && (int32_t)(now - offs[i].at) >= 0) { midi_send(0x80u | offs[i].ch, offs[i].note, 0); offs[i].at = 0; }
}

static void midi_all_off(void)
{
    for (uint32_t i = 0; i < OFFS; i++) if (offs[i].at) { midi_send(0x80u | offs[i].ch, offs[i].note, 0); offs[i].at = 0; }
    for (uint32_t i = 0; i < 128u; i++) if (sent_r[i]) { midi_off(HR, sent_r[i]); sent_r[i] = 0; }
    if (sent_l) { midi_off(HL, sent_l); sent_l = 0; }
}

static void list_publish(int side, const stepset_t *want)
{
    if (ss_same(want, &published[side])) return;
    int16_t list[LIST_MAX];
    uint32_t n = 0;
    for (int32_t st = 0; st < 128 && n < LIST_MAX; st++) if (want->w[st >> 5] >> (st & 31) & 1u) list[n++] = (int16_t)(st + STEP_LO);
    in_n[side] = 0;
    for (uint32_t i = 0; i < n; i++) in_list[side][i] = list[i];
    in_n[side] = n;
    published[side] = *want;
}

static void notes_update(void)
{
    for (int s = 0; s < 2; s++) {
        stepset_t want = keys_set[s];
        ss_or(&want, &hold_set[s]);
        ss_or(&want, &midi_set[s]);
        uint8_t gen = s == HL ? pat.logic_on : pat.dream_on;
        list_publish(s, gen ? &want : &(stepset_t){{0}});
        if (gen != gen_was[s]) {                /* its generator came on (or went off): the straight notes off */
            gen_was[s] = gen;
            ev_push(EV_ALL_OFF, (uint8_t)s, 0, 0, 0);
            sounding[s] = (stepset_t){{0}};
            left_playing = -999;
            if (s == HL && sent_l) { midi_off(HL, sent_l); sent_l = 0; }
            if (s == HR) for (uint32_t i = 0; i < 128u; i++) if (sent_r[i]) { midi_off(HR, sent_r[i]); sent_r[i] = 0; }
        }
        if (gen) continue;
        if (s == HL) {                          /* the left, mono: the newest note held, else the highest */
            int32_t play = -999;
            if (!ss_empty(&want)) {
                if (ss_has(&want, newest[HL])) play = newest[HL];
                else for (int32_t st = 127; st >= 0; st--) if (want.w[st >> 5] >> (st & 31) & 1u) { play = st + STEP_LO; break; }
            }
            if (play != left_playing) {
                if (sent_l) { midi_off(HL, sent_l); sent_l = 0; }
                if (play == -999) ev_push(EV_OFF, HL, 1, 0, 0);
                else { ev_push(EV_ON, HL, 1, play, Q15); sent_l = step_note(HL, play); midi_on(HL, sent_l, 110); }
                left_playing = play;
            }
            continue;
        }
        for (int32_t st = 0; st < 128; st++) {
            uint32_t a = want.w[st >> 5] >> (st & 31) & 1u, b = sounding[s].w[st >> 5] >> (st & 31) & 1u;
            if (a == b) continue;
            if (b) { ev_push(EV_OFF, HR, (uint8_t)st, 0, 0); if (sent_r[st]) midi_off(HR, sent_r[st]); sent_r[st] = 0; }
            else { ev_push(EV_ON, HR, (uint8_t)st, st + STEP_LO, Q15 - 3000); sent_r[st] = step_note(HR, st + STEP_LO); midi_on(HR, sent_r[st], 100); }
        }
        sounding[s] = want;
    }
}

/* a key (or a MIDI note) -> the steps it adds: one, or (KEYS: CHORD) the chord of the scale on it */
static uint32_t key_steps(int32_t st, int32_t *out)
{
    out[0] = st;
    if (set.keys != KM_CHORD) return 1;
    out[1] = st + 2;
    out[2] = st + 4;
    return 3;
}
static int key_side_mask(int32_t note)          /* 1 left, 2 right, 3 both (SPLIT: below E4 the left, from E4 the right) */
{
    if (set.keys != KM_SPLIT) return 3;
    return note < 64 ? 1 : 2;
}

/* ---------------------------------------------------------------------------------------------- MIDI in */
static uint8_t midi_held[128 / 8];
static int32_t midi_step_of[128];
static void rebuild_midi_set(void)
{
    midi_set[0] = midi_set[1] = (stepset_t){{0}};
    for (uint32_t n = 0; n < 128u; n++) {
        if (!(midi_held[n / 8u] >> (n % 8u) & 1u)) continue;
        int32_t st[3];
        uint32_t k = key_steps(midi_step_of[n], st);
        int m = key_side_mask((int32_t)n);
        for (uint32_t i = 0; i < k; i++) { if (m & 1) ss_add(&midi_set[HL], st[i]); if (m & 2) ss_add(&midi_set[HR], st[i]); }
    }
}
static void live_note(uint32_t on, uint32_t note, uint32_t vel)
{
    (void)vel;
    note &= 127u;
    if (on) {
        midi_held[note / 8u] |= (uint8_t)(1u << (note % 8u));
        midi_step_of[note] = scale_note_step((int32_t)note);
        newest[HL] = newest[HR] = midi_step_of[note];
    } else midi_held[note / 8u] &= (uint8_t)~(1u << (note % 8u));
    rebuild_midi_set();
}
static void live_panic(void)
{
    for (uint32_t i = 0; i < sizeof midi_held; i++) midi_held[i] = 0;
    for (int s = 0; s < 2; s++) { midi_set[s] = hold_set[s] = keys_set[s] = sounding[s] = (stepset_t){{0}}; }
    hold_on = 0;
    left_playing = -999;
    midi_all_off();
    ev_push(EV_ALL_OFF, 2, 0, 0, 0);
    list_publish(HL, &(stepset_t){{0}});
    list_publish(HR, &(stepset_t){{0}});
}

/* -------------------------------------------------------------------------------------------- the screen
 * As LOOPHEADS, BUOY, PLUMB, CLEPSYDRA, NAUTILUS: IBM Plex Mono, the title and the battery on top, a line under it on
 * every page (here: what each mind plays, the bridge between them), a picture, the four knobs numbered, a hint at the
 * bottom. The colours are the brain's: cyan the left (logic), rose the right (dream), gold the bridge. */
#include "ui_font.h"
#include "hemisphere_boot_logo.h"

#define C_BG RGB(10, 12, 24)
#define C_LEFT RGB(92, 200, 244)
#define C_LEFT_DIM RGB(36, 78, 104)
#define C_RIGHT RGB(244, 122, 178)
#define C_RIGHT_DIM RGB(104, 48, 80)
#define C_GOLD RGB(240, 196, 104)
#define C_GOLD_DIM RGB(112, 88, 46)
#define C_KEY RGB(236, 234, 228)
#define C_OFF RGB(136, 142, 158)
#define C_RULE RGB(40, 46, 64)
#define C_GRAPH RGB(22, 26, 42)
#define C_NIGHT RGB(52, 50, 96)
#define UI_LEFT 15u
#define UI_WIDTH 210u
#define UI_FOOTER_Y 218u
#define UI_BATTERY_WIDTH 27u
#define LINE_Y 46u
#define PIC_Y 66u
#define PIC_H 64u
#define ROW_Y 136u
#define ROW_H 19u
#define BOOT_LOGO_MS 1800u
#define BOX_X 8u
#define BOX_W 224u

static const uint16_t side_colour[2] = {C_LEFT, C_RIGHT}, side_dim[2] = {C_LEFT_DIM, C_RIGHT_DIM};

enum { P_BRAIN, P_CALLOSUM, P_TIME, P_EDIT_L, P_EDIT_L2, P_EDIT_R, P_EDIT_R2, P_ENV_L, P_ENV_R, P_ENV_F, P_LFO_L, P_LFO_R,
       P_LFO_LINK, P_LOGIC, P_LOGIC2, P_DREAM, P_DREAM2, P_CHORDS, P_GRID, P_FX_MIX, P_FX_SENDS, P_FX_COLOUR, P_GLO,
       P_MIDI, PAGES };
static const char *const page_titles[PAGES] = {
    "BRAIN", "CALLOSUM", "TIME", "LEFT", "LEFT 2", "RIGHT", "RIGHT 2", "ENV LEFT", "ENV RIGHT", "FILTER ENV",
    "LFO LEFT", "LFO RIGHT", "LFO LINK", "LOGIC", "LOGIC 2", "DREAM", "DREAM 2", "CHORDS", "GRID", "FX MIX",
    "FX SENDS", "FX COLOUR", "GLOBAL", "MIDI"};
static const int8_t page_side[PAGES] = {-1, -1, -1, HL, HL, HR, HR, HL, HR, -1, HL, HR, -1, HL, HL, HR, HR, -1, HL, -1,
                                        -1, -1, -1, -1};
typedef struct { uint8_t button, first, count; } group_t;
static const group_t groups[8] = {
    {BTN_HOME, P_BRAIN, 3}, {BTN_EDIT, P_EDIT_L, 4}, {BTN_ENV, P_ENV_L, 3}, {BTN_LFO, P_LFO_L, 3},
    {BTN_ARP, P_LOGIC, 4}, {BTN_SEQ, P_CHORDS, 2}, {BTN_FX, P_FX_MIX, 3}, {BTN_GLO, P_GLO, 2}};
static int group_of(uint8_t page) { for (int g = 0; g < 8; g++) if (page >= groups[g].first && page < groups[g].first + groups[g].count) return g; return 0; }
static int group_of_button(uint32_t b) { for (int g = 0; g < 8; g++) if (groups[g].button == b) return g; return -1; }

static void ui_text(uint32_t x, uint32_t y, uint32_t width, const felucca_font_t *font, const char *text, uint16_t color, int align)
{
    draw_text_box_bg(x, y, width, font, text, color, align, C_BG);
}
static void ui_divider(uint32_t y, uint16_t color) { lcd_fill(UI_LEFT, y, UI_WIDTH, 1, color); }
static void ui_footer(const char *hint, uint16_t color) { ui_text(UI_LEFT, UI_FOOTER_Y, UI_WIDTH, &UI_SMALL, hint, color, 1); }

static void ui_row(uint32_t knob, const char *label, const char *value, uint16_t value_colour)
{
    char n[3] = {(char)('1' + knob), ' ', 0};
    cv_begin(UI_WIDTH, UI_BODY.h, C_BG);
    if (*label) {
        int32_t x = cv_text(0, 0, &UI_BODY, n, C_OFF, C_BG);
        cv_text(x, 0, &UI_BODY, label, C_KEY, C_BG);
        cv_text((int32_t)UI_WIDTH - text_w(&UI_BODY, value), 0, &UI_BODY, value, value_colour, C_BG);
    }
    cv_blit(UI_LEFT, ROW_Y + knob * ROW_H);
}

#if !BOARD_SMK37
static uint8_t read_battery_level(uint32_t now)
{
    static uint32_t last_read;
    static int32_t average;
    static uint8_t level = UINT8_MAX;
    if (now - last_read >= 250u) {
        last_read = now;
        int32_t raw = fm1_adc_read(FM1_ADC_BATT);
        if (raw > 0) {
            average = average ? average + (raw * 16 - average) / 4 : raw * 16;
            level = average >= 591 * 16 ? 3 : average >= 561 * 16 ? 2 : average >= 531 * 16 ? 1 : 0;
        }
    }
    return level;
}

static void draw_battery(uint8_t level)
{
    uint16_t outline = level == UINT8_MAX ? C_RULE : C_OFF;
    cv_begin(UI_BATTERY_WIDTH, 12, C_BG);
    cv_rect(0, 0, 24, 12, outline);
    cv_rect(1, 1, 22, 10, C_BG);
    cv_rect(24, 4, 3, 4, outline);
    if (level != UINT8_MAX)
        for (uint32_t i = 0; i < level; i++) cv_rect(3 + i * 6, 3, 5, 6, C_GOLD);
    cv_blit(UI_LEFT + UI_WIDTH - UI_BATTERY_WIDTH, 17);
}
#endif

static void draw_boot_logo(void)
{
    lcd_fill(0, 0, 240, 240, C_BG);
    uint32_t run = 0, remaining = 0;
    uint16_t color = 0;
    for (uint32_t y = 0; y < BOOT_LOGO_HEIGHT; y += cv_h) {
        cv_begin(BOOT_LOGO_WIDTH, BOOT_LOGO_HEIGHT - y, C_BG);
        uint16_t *pixel = cv_px;
        uint32_t pixels = cv_w * cv_h;
        while (pixels) {
            if (!remaining) { remaining = boot_logo_runs[run++]; color = swap16(boot_logo_runs[run++]); }
            uint32_t count = remaining < pixels ? remaining : pixels;
            remaining -= count;
            pixels -= count;
            while (count--) *pixel++ = color;
        }
        cv_blit(BOOT_LOGO_X, BOOT_LOGO_Y + y);
    }
    ui_text(UI_LEFT, 214, UI_WIDTH, &UI_SMALL, "v" APP_VER, C_OFF, 1);
}

static void fmt(char *b, int32_t v, const char *unit) { put_str(put_num(b, v, 0), unit); }
static void fmt_ms(char *b, uint32_t ms)
{
    if (ms < 1000u) { fmt(b, (int32_t)ms, " MS"); return; }
    char *p = put_num(b, (int32_t)(ms / 1000u), 0);
    if (ms < 10000u && ms % 1000u) { *p++ = '.'; *p++ = (char)('0' + ms % 1000u / 100u); }
    put_str(p, " S");
}
static void fmt_hz(char *b, uint32_t mhz)
{
    char *p;
    if (mhz < 1000u) { p = put_str(b, "0."); *p++ = (char)('0' + mhz / 100u); *p++ = (char)('0' + mhz / 10u % 10u); put_str(p, " HZ"); return; }
    p = put_num(b, (int32_t)(mhz / 1000u), 0);
    *p++ = '.'; *p++ = (char)('0' + mhz % 1000u / 100u);
    put_str(p, " HZ");
}

static void cv_disc(int32_t cx, int32_t cy, int32_t r, uint16_t c)
{
    for (int32_t dy = -r; dy <= r; dy++)
        for (int32_t dx = -r; dx <= r; dx++)
            if (dx * dx + dy * dy <= r * r + r / 2) cv_pset(cx + dx, cy + dy, c);
}
static void cv_frame(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c)
{
    cv_rect(x, y, w, 1, c); cv_rect(x, y + h - 1, w, 1, c); cv_rect(x, y, 1, h, c); cv_rect(x + w - 1, y, 1, h, c);
}
static uint16_t dim(uint16_t c, int32_t a)      /* a colour at a (Q15) of its brightness, over the background */
{
    int32_t r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31, br = 1, bg = 3, bb = 3;
    a = clampi(a, 0, 32767);
    r = br + (r - br) * a / 32767; g = bg + (g - bg) * a / 32767; b = bb + (b - bb) * a / 32767;
    return (uint16_t)(r << 11 | g << 5 | b);
}

/* a chord's name from its steps: the lowest note, and what the others make of it (m, 7, sus ..) */
static char *chord_name(char *b, const int8_t *notes, uint32_t n)
{
    if (!n) return put_str(b, "-");
    int32_t lo = 999;
    for (uint32_t i = 0; i < n; i++) if (notes[i] != CHORD_REST && notes[i] < lo) lo = notes[i];
    if (lo == 999) return put_str(b, "-");
    int32_t root = step_pc(lo);
    uint32_t has = 0;
    for (uint32_t i = 0; i < n; i++) if (notes[i] != CHORD_REST) has |= 1u << ((step_pc(notes[i]) - root + 12) % 12);
    char *p = put_str(b, pc_names[root]);
    if ((has >> 3 & 1u) && (has >> 6 & 1u) && !(has >> 7 & 1u)) p = put_str(p, "dim");
    else if ((has >> 4 & 1u) && (has >> 8 & 1u) && !(has >> 7 & 1u)) p = put_str(p, "+");
    else if (has >> 3 & 1u) p = put_str(p, "m");
    else if (!(has >> 4 & 1u) && (has >> 5 & 1u)) p = put_str(p, "sus4");
    else if (!(has >> 4 & 1u) && (has >> 2 & 1u)) p = put_str(p, "sus2");
    if (has >> 10 & 1u) p = put_str(p, "7");
    else if (has >> 11 & 1u) p = put_str(p, "maj7");
    return p;
}
static char *step_name(char *b, int32_t st) { return put_str(b, st == -999 ? "-" : pc_names[step_pc(st)]); }

/* --- the LINE under the title, on every page: the left's note, the bridge, the right's notes */
static void draw_line(void)
{
    char b[24];
    cv_begin(UI_WIDTH, 16, C_BG);
    int32_t lt = l_last_step, rt = r_last_step;
    uint8_t lon = lvc.level_now > 900, ron = 0;
    for (uint32_t k = 0; k < RV; k++) if (rvc[k].level_now > 900) ron = 1;
    char *p = put_str(b, "L ");
    step_name(p, lt);
    cv_text(0, 1, &UI_SMALL, b, lon ? C_LEFT : C_LEFT_DIM, C_BG);
    /* the right: every note it holds, by name */
    p = put_str(b, "");
    uint32_t seen = 0, cnt = 0;
    for (uint32_t k = 0; k < RV; k++) {
        if (rvc[k].level_now < 900) continue;
        int32_t pc = step_pc(rvc[k].step);
        if (seen >> pc & 1u || cnt >= 4u) continue;
        seen |= 1u << pc;
        if (cnt++) p = put_str(p, " ");
        p = put_str(p, pc_names[pc]);
    }
    if (!cnt) put_str(b, "-");
    cv_text((int32_t)UI_WIDTH - text_w(&UI_SMALL, b), 1, &UI_SMALL, b, ron ? C_RIGHT : C_RIGHT_DIM, C_BG);
    (void)rt;
    /* the bridge: fibres, a pulse running each way when a message crosses */
    static uint32_t seen_lr, seen_rl, at_lr, at_rl;
    uint32_t now = fm1_ms;
    if (fiber_lr != seen_lr) { seen_lr = fiber_lr; at_lr = now; }
    if (fiber_rl != seen_rl) { seen_rl = fiber_rl; at_rl = now; }
    int32_t x0 = 70, x1 = 140;
    for (int32_t y = 4; y <= 12; y += 4) cv_rect(x0, y, x1 - x0, 1, pat.bridge ? C_GOLD_DIM : C_RULE);
    if (now - at_lr < 300u) cv_disc(x0 + (int32_t)(now - at_lr) * (x1 - x0) / 300, 4, 2, C_GOLD);
    if (now - at_rl < 300u) cv_disc(x1 - (int32_t)(now - at_rl) * (x1 - x0) / 300, 12, 2, C_GOLD);
    cv_blit(UI_LEFT, LINE_Y);
}
static uint32_t line_state(void)
{
    uint32_t h = (uint32_t)l_last_step * 31u ^ (uint32_t)(lvc.level_now > 900) << 20 ^ fiber_lr * 7u ^ fiber_rl * 13u ^ pat.bridge;
    for (uint32_t k = 0; k < RV; k++) h = h * 33u ^ (uint32_t)rvc[k].step ^ (uint32_t)(rvc[k].level_now > 900) << 9;
    return h;
}

/* ------------------------------------------------------------------------------------------- the pictures */
/* --- BRAIN: the brain from above. The left half a grid of cells, its steps (lit as it plays, gold where it is);
 * the right half its folds, with the dream's notes as sparks drifting out; the bridge between; the sun or the moon */
static void draw_brain(void)
{
    cv_begin(BOX_W, PIC_H, C_BG);
    const int32_t cy = 32, ry = 30, rx = 98, cxl = 108, cxr = 116;
    int32_t nl = 32767 - night_now / 2, nr = 22000 + night_now / 3;
    uint32_t len = pat.l_length ? pat.l_length : 1u;
    /* the outlines: two half ellipses */
    for (int32_t a = 0; a < 64; a++) {
        int32_t s = sinq((uint32_t)a * 0x04000000u), c = sinq((uint32_t)a * 0x04000000u + 0x40000000u);
        int32_t y = cy + ry * s / 32767, xl = cxl - rx * (c < 0 ? -c : c) / 32767, xr = cxr + rx * (c < 0 ? -c : c) / 32767;
        cv_pset(xl, y, dim(C_LEFT, nl * 3 / 4)); cv_pset(xl + 1, y, dim(C_LEFT, nl / 3));
        cv_pset(xr, y, dim(C_RIGHT, nr * 3 / 4)); cv_pset(xr - 1, y, dim(C_RIGHT, nr / 3));
    }
    /* the left: 16 cells, 4 x 4 */
    for (uint32_t i = 0; i < 16u; i++) {
        int32_t col = (int32_t)(i % 4u), row = (int32_t)(i / 4u), x = 30 + col * 18, y = 8 + row * 12;
        uint16_t c;
        if (i >= len) c = C_GRAPH;
        else if (!(pat.grid_on >> i & 1u)) c = C_RULE;
        else if (l_hits_mask >> i & 1u) c = dim((l_acc_mask >> i & 1u) ? C_KEY : C_LEFT, nl);
        else c = dim(C_LEFT_DIM, nl);
        cv_rect(x, y, 15, 9, c);
        if ((int32_t)i == l_pos) cv_frame(x - 1, y - 1, 17, 11, C_GOLD);
    }
    /* the right: its folds (a few slow waves), and the sparks */
    for (int32_t k = 0; k < 4; k++)
        for (int32_t x = 0; x < 80; x++) {
            int32_t y = 12 + k * 12 + sinq((uint32_t)(x * 5 + k * 40) << 24) * 4 / 32767;
            int32_t dx = x + 2;                 /* (inside the half ellipse, roughly) */
            if (y > 3 && y < 61 && dx < 92 - (y - cy) * (y - cy) / 30) cv_pset(cxr + 4 + x, y, dim(C_RIGHT_DIM, nr));
        }
    uint32_t now_f = isr_frames;
    for (uint32_t i = 0; i < SPARKS; i++) {
        uint32_t age = (now_f - spark_at[i]) / 441u;   /* (1/100 s) */
        if (age > 200u || spark_w <= i) continue;
        int32_t st = spark_step[i], y = 52 - ((st % 14 + 14) % 14) * 3;
        int32_t x = cxr + 10 + (int32_t)age / 3;
        if (x > cxr + 88) continue;
        cv_disc(x, y, age < 30u ? 3 : age < 90u ? 2 : 1, dim(C_RIGHT, (int32_t)(200u - age) * 160));
    }
    /* the bridge */
    static uint32_t seen_lr, seen_rl, at_lr, at_rl;
    uint32_t now = fm1_ms;
    if (fiber_lr != seen_lr) { seen_lr = fiber_lr; at_lr = now; }
    if (fiber_rl != seen_rl) { seen_rl = fiber_rl; at_rl = now; }
    for (int32_t y = 24; y <= 40; y += 4) cv_rect(cxl - 8, y, cxr - cxl + 16, 1, pat.bridge ? C_GOLD_DIM : C_GRAPH);
    if (now - at_lr < 250u) cv_disc(cxl - 8 + (int32_t)(now - at_lr) * 24 / 250, 28, 2, C_GOLD);
    if (now - at_rl < 250u) cv_disc(cxr + 8 - (int32_t)(now - at_rl) * 24 / 250, 36, 2, C_GOLD);
    /* the sun (a disc) or the moon (a crescent), high in the middle */
    int32_t mx = (cxl + cxr) / 2;
    if (night_now < 16384) cv_disc(mx, 8, 4, dim(C_GOLD, 32767 - night_now));
    else { cv_disc(mx, 8, 4, C_NIGHT); cv_disc(mx + 2, 7, 3, C_BG); }
    cv_blit(BOX_X, PIC_Y);
}

/* --- CALLOSUM: the two minds and the four things that cross between them */
static void draw_callosum(void)
{
    cv_begin(BOX_W, PIC_H, C_BG);
    cv_rect(0, 12, 30, 40, C_LEFT_DIM);
    cv_text(10, 26, &UI_SMALL, "L", C_LEFT, C_LEFT_DIM);
    cv_rect(BOX_W - 30, 12, 30, 40, C_RIGHT_DIM);
    cv_text(BOX_W - 19, 26, &UI_SMALL, "R", C_RIGHT, C_RIGHT_DIM);
    static const char *const names[4] = {"DUCK >", "SPARK >", "< GLOW", "< LEARN"};
    uint8_t amt[4] = {pat.duck, pat.spark, pat.glow, pat.learn};
    for (int i = 0; i < 4; i++) {
        int32_t y = 6 + i * 15, a = amt[i] * pat.bridge;   /* 0 .. 10000 */
        uint16_t c = a ? dim(C_GOLD, 8000 + a * 24767 / 10000) : C_RULE;
        cv_rect(36, y + 6, BOX_W - 72, 1 + (a > 5000), c);
        int32_t w = text_w(&UI_SMALL, names[i]);
        cv_rect((BOX_W - w) / 2 - 3, y, w + 6, 13, C_BG);
        cv_text((BOX_W - w) / 2, y, &UI_SMALL, names[i], a ? C_GOLD : C_OFF, C_BG);
    }
    static uint32_t seen_lr, seen_rl, at_lr, at_rl;
    uint32_t now = fm1_ms;
    if (fiber_lr != seen_lr) { seen_lr = fiber_lr; at_lr = now; }
    if (fiber_rl != seen_rl) { seen_rl = fiber_rl; at_rl = now; }
    if (now - at_lr < 300u) { int32_t x = 36 + (int32_t)(now - at_lr) * (BOX_W - 72) / 300; cv_disc(x, 12, 3, C_GOLD); cv_disc(x, 27, 2, C_GOLD); }
    if (now - at_rl < 300u) { int32_t x = BOX_W - 36 - (int32_t)(now - at_rl) * (BOX_W - 72) / 300; cv_disc(x, 42, 3, C_GOLD); cv_disc(x, 57, 2, C_GOLD); }
    if (!pat.bridge) cv_text((BOX_W - text_w(&UI_SMALL, "SPLIT BRAIN")) / 2, 50, &UI_SMALL, "SPLIT BRAIN", C_RIGHT, C_BG);
    cv_blit(BOX_X, PIC_Y);
}

/* --- TIME: the sky as a dome (a hemisphere), the sun on it; under it the two clocks side by side */
static void draw_time(void)
{
    cv_begin(BOX_W, PIC_H, C_BG);
    int32_t cx = 56, cy = 40, r = 34;
    cv_rect(cx - r - 6, cy, 2 * r + 12, 1, C_OFF);   /* the horizon */
    for (int32_t a = 0; a < 64; a++) {
        uint32_t ph = (uint32_t)a << 25;            /* 0 .. half a turn */
        cv_pset(cx - r * sinq(ph + 0x40000000u) / 32767, cy - r * sinq(ph) / 32767, C_RULE);
    }
    /* the sun: noon at the top, midnight below the horizon */
    uint32_t ang = (day_q16 << 16) + 0x40000000u;   /* (noon: up) */
    int32_t sx = cx + r * sinq(ang - 0x40000000u) / 32767 * -1, sy = cy - r * sinq(ang) / 32767;
    if (!pat.day) { sx = cx; sy = cy - r + (night_now * (2 * r) >> 15); }
    if (sy <= cy) cv_disc(sx, sy, 5, C_GOLD);
    else { cv_disc(sx, sy < PIC_H - 6 ? sy : PIC_H - 6, 4, C_NIGHT); }
    const char *t = night_now > 22000 ? "NIGHT" : night_now > 9000 ? "DUSK" : "DAY";
    cv_text(cx - text_w(&UI_SMALL, t) / 2, cy + 6, &UI_SMALL, t, night_now > 16384 ? C_RIGHT : C_GOLD, C_BG);
    /* the clocks: the left's steps, the right's, over a bar */
    int32_t x0 = 118, w = BOX_W - x0 - 2;
    uint32_t ld = rate_ticks[pat.l_rate % RATES], rd = rate_ticks[pat.r_rate % RATES];
    uint32_t rq = rclock_q16[pat.r_clock % RCLOCKS];
    cv_text(x0, 8, &UI_SMALL, "L", C_LEFT, C_BG);
    cv_text(x0, 34, &UI_SMALL, "R", C_RIGHT, C_BG);
    for (uint32_t t = 0; t < 96u; t += ld) cv_rect(x0 + 12 + (int32_t)(t * (uint32_t)(w - 14) / 96u), 10, 2, 8, C_LEFT);
    for (uint32_t k = 0;; k++) {                /* the right's steps, on its own clock */
        uint32_t t = (k * rd << 8) / (rq >> 8);   /* (32-bit: the chip has no 64-bit divide) */
        if (t >= 96u) break;
        cv_rect(x0 + 12 + (int32_t)(t * (uint32_t)(w - 14) / 96u), 36, 2, 8, C_RIGHT);
    }
    if (clk_run) cv_rect(x0 + 12 + (int32_t)((clk_tick % 96u) * (uint32_t)(w - 14) / 96u), 4, 1, 46, C_GOLD);
    cv_blit(BOX_X, PIC_Y);
}

/* --- EDIT: the engine's wave (two cycles), as its knobs set it; BLOOM: its six partials */
static int32_t preview(int side, uint32_t ph, uint32_t engine, int32_t tim, int32_t mod, int32_t *state)
{
    if (side == HL) switch (engine) {
    case EL_FM: { uint32_t r = fm_ratio_q8[clampi(tim * (int32_t)FM_RATIOS >> 15, 0, FM_RATIOS - 1)];
        int32_t m = wsin((uint32_t)(((uint64_t)ph * r) >> 8)); return wsin(ph + (uint32_t)(m * (mod >> 1) >> 2) * 16u); }
    case EL_PULSE: { uint32_t off = 0x80000000u + (uint32_t)tim * 58000u;
        int32_t a = (ph < off ? 20000 : -20000), sq = ((ph >> 1) < 0x80000000u ? 1 : -1) * mul15(12000, mod); return a + sq; }
    case EL_SYNC: { uint32_t sr = 65536u + (uint32_t)tim * 6u; uint32_t s = (uint32_t)(((uint64_t)ph * sr) >> 16);
        return ((int32_t)(s >> 16) - 32768) * 3 / 4; }
    default: { uint32_t ri = (uint32_t)tim * L_RATIOS >> 15; uint32_t b = (uint32_t)(((uint64_t)ph * l_ratio_q8[ri < L_RATIOS ? ri : L_RATIOS - 1u]) >> 8);
        uint32_t x = ph >> 16, y = b >> 16, g = (uint32_t)mod * 3u >> 15;
        uint32_t o = g == 0u ? x ^ y : g == 1u ? x & y : x | y; return ((int32_t)o - 32768) * 3 / 4; }
    }
    switch (engine) {
    case ER_GLASS: { uint32_t gi = (uint32_t)tim * G_RATIOS >> 15;
        int32_t m = wsin((uint32_t)(((uint64_t)ph * g_ratio_q8[gi < G_RATIOS ? gi : G_RATIOS - 1u]) >> 8)); return wsin(ph + (uint32_t)(m * (mod >> 1) >> 2) * 12u); }
    case ER_HAZE: { int32_t y = (wsin(ph + (uint32_t)(*state * (tim >> 1) >> 1) * 4u) + *state) >> 1; *state = y; return y; }
    default: { int32_t s = 0, d = mul15(tim, 280) + 6; static const int8_t det[5] = {0, -2, 2, -1, 1};
        for (int k = 0; k < 5; k++) { uint32_t p = (uint32_t)(((uint64_t)ph * (uint32_t)(65536 + det[k] * d * 3)) >> 16); s += ((int32_t)(p >> 16) - 32768) / 4; }
        return s; }
    }
}

static void draw_edit(int side)
{
    cv_begin(BOX_W, PIC_H, C_BG);
    const side_t *d = &pat.s[side];
    uint16_t c = side_colour[side];
    cv_rect(0, PIC_H / 2, BOX_W, 1, C_GRAPH);
    if (side == HR && d->engine == ER_BLOOM) {
        for (int k = 0; k < 6; k++) {
            int32_t tilt = 32767 - k * (5200 - mul15(d->timbre * 327, 4600));
            int32_t a = mul15(clampi(tilt, 1500, 32767), rvc[0].amp[k] ? rvc[0].amp[k] : 32767);
            int32_t h = a * 50 / 32767, x = 20 + k * 34;
            cv_rect(x, PIC_H - 8 - h, 14, h, c);
        }
    } else {
        int32_t prev = PIC_H / 2, st = 0;
        for (uint32_t i = 0; i < BOX_W; i++) {
            uint32_t ph = i * (0xFFFFFFFFu / BOX_W) * 2u;
            int32_t s = preview(side, ph, d->engine, d->timbre * 327, d->mod * 327, &st);
            int32_t y = PIC_H / 2 - clampi(s, -32767, 32767) * (PIC_H / 2 - 4) / 32767;
            if (i) cv_line((int32_t)i - 1, prev, (int32_t)i, y, c);
            prev = y;
        }
    }
    const char *bl = engine_blurb[side][d->engine % ENGINES];
    cv_rect(0, PIC_H - 13, text_w(&UI_SMALL, bl) + 4, 13, C_BG);
    cv_text(0, PIC_H - 13, &UI_SMALL, bl, C_OFF, C_BG);
    cv_blit(BOX_X, PIC_Y);
}

/* --- EDIT 2: the filter's curve (CUTOFF, RESONANCE), the octave */
static void draw_filter(int side)
{
    cv_begin(BOX_W, PIC_H, C_BG);
    const side_t *d = &pat.s[side];
    uint16_t c = side_colour[side];
    int32_t base = PIC_H - 4, h = 40, prev = base, cut = d->cutoff * BOX_W / 100;
    for (int32_t x = 0; x < (int32_t)BOX_W; x++) {
        int32_t dd = x - cut, m = dd <= 0 ? 32767 : clampi(32767 - dd * 32767 / 50, 0, 32767);
        int32_t ad = dd < 0 ? -dd : dd, bump = ad < 14 ? d->reso * 220 * (14 - ad) / 14 : 0;
        int32_t y = base - (m + bump) * h / 32767;
        cv_rect(x, y, 1, base - y, side_dim[side]);
        if (x) cv_line(x - 1, prev, x, y, c);
        prev = y;
    }
    char b[16];
    put_num(put_str(b, "OCT "), d->octave, 1);
    cv_text(BOX_W - text_w(&UI_SMALL, b), 0, &UI_SMALL, b, c, C_BG);
    cv_blit(BOX_X, PIC_Y);
}

/* --- ENV: the shape, and the voices now */
static void draw_env(int side)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    const side_t *d = &pat.s[side];
    int32_t base = PIC_H - 6, top = 6, W = (int32_t)UI_WIDTH, h = base - top;
    cv_rect(0, base, W, 1, C_RULE);
    int32_t xa = 2 + d->attack * 60 / 100, xd = xa + 4 + d->decay * 50 / 100, xs = W - 70, xr = xs + 6 + d->release * 60 / 100;
    int32_t ys = base - h * d->sustain / 100, prev = base;
    for (int32_t x = 0; x < W - 34; x++) {
        int32_t y;
        if (x <= xa) y = base - h * x / (xa ? xa : 1);
        else if (x <= xd) y = top + (ys - top) * (x - xa) / (xd - xa ? xd - xa : 1);
        else if (x <= xs) y = ys;
        else if (x <= xr) y = ys + (base - ys) * (x - xs) / (xr - xs ? xr - xs : 1);
        else y = base;
        cv_rect(x, y, 1, base - y, C_GRAPH);
        if (x) cv_line(x - 1, prev, x, y, side_colour[side]);
        prev = y;
    }
    if (side == HL) { int32_t lv = lvc.level_now, y = base - h * lv / 32767; if (lv > 200) cv_rect(W - 20, y, 8, base - y, C_LEFT); }
    else for (uint32_t k = 0; k < RV; k++) {
        int32_t lv = rvc[k].level_now, y = base - h * lv / 32767;
        if (lv > 200) cv_rect(W - 30 + (int32_t)k * 7, y, 5, base - y, C_RIGHT);
    }
    cv_blit(UI_LEFT, PIC_Y);
}

static void draw_fenv(void)                     /* FILTER ENV: two sweeps, the left's and the right's */
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t base = PIC_H - 4;
    cv_rect(0, base, UI_WIDTH, 1, C_RULE);
    for (int s = 0; s < 2; s++) {
        int32_t amt = pat.s[s].fenv, dec = pat.s[s].fdecay, prev = base, x0 = s * 106;
        for (int32_t x = 0; x < 100; x++) {
            int32_t t = x * 100 / (dec + 8), y = base - amt * 50 / 100 * 32767 / (32767 + t * t * 40) ;
            if (x) cv_line(x0 + x - 1, prev, x0 + x, y, side_colour[s]);
            prev = y;
        }
        cv_text(x0, 0, &UI_SMALL, s ? "RIGHT" : "LEFT", side_colour[s], C_BG);
    }
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- LFO: the shape and where it is; LINK: both, the right's upside down when MIRROR */
static void lfo_curve(int s, uint16_t c, int32_t depth)
{
    static const int16_t rnd[8] = {12000, -20000, 26000, -6000, 18000, -28000, 4000, -14000};
    int32_t mid = PIC_H / 2, prev = mid;
    for (uint32_t x = 0; x < UI_WIDTH; x++) {
        uint32_t ph = x * (0xFFFFFFFFu / UI_WIDTH);
        uint32_t shape = pat.s[s == HR && pat.lfo_mirror ? HL : s].lfo_shape;
        int32_t v = shape == LS_SH || shape == LS_DRIFT ? rnd[x * 8u / UI_WIDTH] : lfo_shape_value(shape, ph, s);
        if (shape == LS_DRIFT) { int32_t i = (int32_t)(x * 8u / UI_WIDTH), f = (int32_t)(x * 8u % UI_WIDTH) * 32767 / (int32_t)UI_WIDTH; v = rnd[i] + mul15(rnd[(i + 1) % 8] - rnd[i], f); }
        if (s == HR && pat.lfo_mirror) v = -v;
        int32_t y = mid - v * (depth ? depth : 15) * 26 / (32768 * 100);
        if (x) cv_line((int32_t)x - 1, prev, (int32_t)x, y, c);
        prev = y;
    }
}
static void draw_lfo(int side)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    if (side < 0) {
        lfo_curve(HL, C_LEFT, pat.s[HL].lfo_depth);
        lfo_curve(HR, C_RIGHT, pat.s[HR].lfo_depth);
        if (pat.lfo_mirror) cv_text(0, 0, &UI_SMALL, "MIRRORED", C_GOLD, C_BG);
    } else {
        const side_t *d = &pat.s[side];
        lfo_curve(side, d->lfo_on ? side_colour[side] : side_dim[side], d->lfo_on ? d->lfo_depth : 0);
        int32_t x = (int32_t)((lfo_ph[side] >> 16) * UI_WIDTH >> 16);
        cv_rect(x, 0, 1, PIC_H, d->lfo_on ? C_GOLD : C_RULE);
        cv_text(0, 0, &UI_SMALL, d->lfo_on ? lfo_target_names[d->lfo_target % LFO_TARGETS] : "OFF", d->lfo_on ? C_GOLD : C_OFF, C_BG);
    }
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- LOGIC: its steps in a row, the notes it played, where it is; the rule in words */
static void draw_logic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    uint32_t len = pat.l_length ? pat.l_length : 1u;
    int32_t w = ((int32_t)UI_WIDTH - 15) / 16;
    for (uint32_t i = 0; i < 16u; i++) {
        int32_t x = (int32_t)i * (w + 1);
        uint16_t c = i >= len ? C_GRAPH : !(pat.grid_on >> i & 1u) ? C_RULE : (l_hits_mask >> i & 1u) ? ((l_acc_mask >> i & 1u) ? C_KEY : C_LEFT) : C_LEFT_DIM;
        int32_t hh = (l_acc_mask >> i & 1u) ? 26 : 18;
        cv_rect(x, 30 - hh, w, hh, c);
        if ((int32_t)i == l_pos) cv_rect(x, 32, w, 3, C_GOLD);
    }
    if (!pat.logic_on) cv_text(0, 38, &UI_SMALL, "LOGIC IS OFF. HOLD ARP", C_GOLD, C_BG);
    else if (!hrd_n[HL]) cv_text(0, 38, &UI_SMALL, "PLAY A KEY", C_OFF, C_BG);
    else cv_text(0, 38, &UI_SMALL, method_blurb[pat.method % METHODS], C_OFF, C_BG);
    if (pat.method == LM_EUCLID) {
        char b[16];
        put_str(put_num(put_str(put_num(put_str(b, "E("), pat.l_hits, 0), ","), (int32_t)len, 0), ")");
        cv_text(0, 51, &UI_SMALL, b, C_LEFT, C_BG);
    }
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- DREAM: its phrase, a slot a step: a dot at the note's height, remembered (bright) or not yet */
static void draw_dream(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    uint32_t len = pat.phrase ? pat.phrase : 1u;
    int32_t w = ((int32_t)UI_WIDTH - 15) / 16;
    for (uint32_t i = 0; i < 16u; i++) {
        int32_t x = (int32_t)i * (w + 1);
        cv_rect(x, 0, w, 34, i < len ? C_GRAPH : C_BG);
        if (i < len && phrase_ok[i])
            for (uint32_t k = 0; k < phrase_cnt[i]; k++) {
                int32_t st = phrase_mem[i][k], y = 30 - ((st % 10 + 10) % 10) * 3;
                cv_rect(x + 2, y, w - 4, 3, pat.memory ? C_RIGHT : C_RIGHT_DIM);
            }
        if ((int32_t)i == r_slot) cv_rect(x, 35, w, 3, C_GOLD);
    }
    if (!pat.dream_on) cv_text(0, 41, &UI_SMALL, "DREAM IS OFF. HOLD ARP", C_GOLD, C_BG);
    else cv_text(0, 41, &UI_SMALL, dmode_blurb[pat.dmode % DMODES], C_OFF, C_BG);
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- CHORDS: the progression, a box a chord */
static uint8_t rec_on;
static void draw_chords(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    if (!chords.n) {
        cv_text(0, 8, &UI_SMALL, rec_on ? "PLAY CHORDS, ONE BY ONE" : "NO CHORDS. REC, THEN PLAY", rec_on ? C_RIGHT : C_OFF, C_BG);
        cv_text(0, 26, &UI_SMALL, "SEL: A REST   PLAY: PLAY THEM", C_OFF, C_BG);
    }
    int32_t w = ((int32_t)UI_WIDTH - 9) / 4, h = 14;
    for (uint32_t i = 0; i < chords.n; i++) {
        int32_t x = (int32_t)(i % 4u) * (w + 3), y = (int32_t)(i / 4u) * (h + 2);
        uint8_t cur = (int32_t)i == chord_now && chords_playing;
        cv_rect(x, y, w, h, cur ? C_GOLD_DIM : C_GRAPH);
        char b[16];
        chord_name(b, chords.note[i], chords.len[i]);
        cv_text(x + 3, y + 1, &UI_SMALL, b, cur ? C_KEY : C_GOLD, cur ? C_GOLD_DIM : C_GRAPH);
    }
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- GRID: the left's 16 steps: on, accented, off. The keys are the steps here */
static void draw_grid(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t w = ((int32_t)UI_WIDTH - 7 * 3) / 8, h = 22;
    for (uint32_t i = 0; i < 16u; i++) {
        int32_t x = (int32_t)(i % 8u) * (w + 3), y = (int32_t)(i / 8u) * (h + 6);
        uint8_t on = pat.grid_on >> i & 1u, ac = pat.grid_acc >> i & 1u;
        cv_rect(x, y, w, h, on ? (ac ? C_KEY : C_LEFT) : C_GRAPH);
        if (i >= pat.l_length) cv_frame(x, y, w, h, C_RULE);
        if ((int32_t)i == l_pos) cv_rect(x, y + h + 1, w, 3, C_GOLD);
        char b[4];
        put_num(b, (int32_t)i + 1, 0);
        cv_text(x + 2, y + 5, &UI_SMALL, b, on ? C_BG : C_OFF, on ? (ac ? C_KEY : C_LEFT) : C_GRAPH);
    }
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- FX: the two minds flowing into the echo and the hall, and out */
static void draw_fx(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    cv_text(0, 6, &UI_SMALL, "L", C_LEFT, C_BG);
    cv_text(0, 44, &UI_SMALL, "R", C_RIGHT, C_BG);
    static const char *const names[2] = {"ECHO", "HALL"};
    uint8_t lvl[2] = {pat.echo, pat.hall};
    for (int f = 0; f < 2; f++) {
        int32_t y = 8 + f * 32, x0 = 70;
        for (int s = 0; s < 2; s++) {
            int32_t amt = s ? pat.s[HR].echo_send : pat.s[HL].echo_send;
            if (f) amt = s ? pat.s[HR].hall_send : pat.s[HL].hall_send;
            uint16_t c = amt && lvl[f] ? side_colour[s] : C_RULE;
            cv_line(10, s ? 50 : 12, x0, y + 4, c);
        }
        cv_rect(x0, y - 2, 70, 13, lvl[f] ? C_GRAPH : C_BG);
        cv_text(x0 + 4, y - 1, &UI_SMALL, names[f], lvl[f] ? C_GOLD : C_OFF, lvl[f] ? C_GRAPH : C_BG);
        cv_rect(x0 + 74, y + 2, 50 * lvl[f] / 100 + 1, 5, lvl[f] ? C_GOLD : C_RULE);
    }
    cv_text(UI_WIDTH - 24, 24, &UI_SMALL, "OUT", C_KEY, C_BG);
    if (pat.chorus) cv_text(0, 26, &UI_SMALL, "CHORUS", C_RIGHT_DIM, C_BG);
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- GLO: the key, its scale on a keyboard; MIDI: the channels */
static void draw_glo(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t x = cv_text(0, 0, &UI_LARGE, pc_names[set.key % 12u], C_GOLD, C_BG);
    cv_text(x + 8, 4, &UI_SMALL, scales[scale_now.scale].name, C_KEY, C_BG);
    static const uint8_t white[7] = {0, 2, 4, 5, 7, 9, 11}, black[5] = {1, 3, 6, 8, 10}, black_at[5] = {1, 2, 4, 5, 6};
    int32_t ww = 14, y = 24, kh = 26;
    for (uint32_t o = 0; o < 2u; o++)
        for (uint32_t i = 0; i < 7u; i++) {
            int32_t kx = (int32_t)(o * 7u + i) * (ww + 1);
            uint8_t in = scale_contains(white[i]), root = white[i] == set.key % 12u;
            cv_rect(kx, y, ww, kh, root ? C_GOLD : in ? (o ? C_RIGHT : C_LEFT) : C_GRAPH);
        }
    for (uint32_t o = 0; o < 2u; o++)
        for (uint32_t i = 0; i < 5u; i++) {
            int32_t kx = (int32_t)(o * 7u + black_at[i]) * (ww + 1) - 5;
            uint8_t in = scale_contains(black[i]), root = black[i] == set.key % 12u;
            cv_rect(kx, y, 9, 16, C_BG);
            cv_rect(kx + 1, y, 7, 15, root ? C_GOLD : in ? (o ? C_RIGHT_DIM : C_LEFT_DIM) : C_RULE);
        }
    const char *kb = keymode_blurb[set.keys % KEYMODES];
    cv_text(0, 52, &UI_SMALL, "KEYS: ", C_OFF, C_BG);
    cv_text(42, 52, &UI_SMALL, kb, C_GOLD, C_BG);
    cv_blit(UI_LEFT, PIC_Y);
}
static void draw_midi(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    cv_text(0, 4, &UI_SMALL, "IN: NOTES, CLOCK, PROGRAM", C_OFF, C_BG);
    cv_text(0, 22, &UI_SMALL, "OUT: EACH MIND ITS CHANNEL", C_OFF, C_BG);
    cv_rect(0, 44, 100, 12, C_LEFT_DIM);
    cv_text(4, 44, &UI_SMALL, "LEFT", C_LEFT, C_LEFT_DIM);
    cv_rect(110, 44, 100, 12, C_RIGHT_DIM);
    cv_text(114, 44, &UI_SMALL, "RIGHT", C_RIGHT, C_RIGHT_DIM);
    cv_blit(UI_LEFT, PIC_Y);
}

static void draw_picture(uint8_t page)
{
    switch (page) {
    case P_BRAIN: draw_brain(); break;
    case P_CALLOSUM: draw_callosum(); break;
    case P_TIME: draw_time(); break;
    case P_EDIT_L: draw_edit(HL); break;
    case P_EDIT_R: draw_edit(HR); break;
    case P_EDIT_L2: draw_filter(HL); break;
    case P_EDIT_R2: draw_filter(HR); break;
    case P_ENV_L: draw_env(HL); break;
    case P_ENV_R: draw_env(HR); break;
    case P_ENV_F: draw_fenv(); break;
    case P_LFO_L: draw_lfo(HL); break;
    case P_LFO_R: draw_lfo(HR); break;
    case P_LFO_LINK: draw_lfo(-1); break;
    case P_LOGIC: case P_LOGIC2: draw_logic(); break;
    case P_DREAM: case P_DREAM2: draw_dream(); break;
    case P_CHORDS: draw_chords(); break;
    case P_GRID: draw_grid(); break;
    case P_FX_MIX: case P_FX_SENDS: case P_FX_COLOUR: draw_fx(); break;
    case P_GLO: draw_glo(); break;
    default: draw_midi(); break;
    }
}
static int page_animated(uint8_t page)
{
    switch (page) {
    case P_BRAIN: case P_CALLOSUM: case P_TIME: case P_ENV_L: case P_ENV_R: case P_LFO_L: case P_LFO_R: case P_LOGIC:
    case P_LOGIC2: case P_DREAM: case P_DREAM2: case P_CHORDS: case P_GRID: return 1;
    case P_EDIT_R: return pat.s[HR].engine == ER_BLOOM;
    default: return 0;
    }
}

/* ------------------------------------------------------------------------------------------ the knob rows */
#define FILLS 7u
static const char *const fill_names[FILLS] = {"ALL", "OFFBEATS", "FOUR", "3 3 2", "BROKEN", "SPARSE", "RANDOM"};
static const uint16_t fill_masks[FILLS - 1u] = {0xFFFFu, 0xEEEEu, 0x1111u, 0x4949u, 0xB5ADu, 0x0911u};
#define ACCS 5u
static const char *const acc_names[ACCS] = {"NONE", "DOWNBEATS", "OFFBEATS", "3 3 2", "RANDOM"};
static const uint16_t acc_masks[ACCS - 1u] = {0, 0x1111u, 0x4444u, 0x4949u};
static uint8_t fill_i, acc_i;
static uint32_t ui_rnd = 0x5EED1234u;

typedef struct { const char *label; char value[16]; uint16_t colour; } row_t;
static void pct_s(char *b, int32_t v) { fmt(b, v, "%"); }
static void onoff(char *b, int v) { put_str(b, v ? "ON" : "OFF"); }

static void page_rows(uint8_t page, row_t r[4])
{
    for (int i = 0; i < 4; i++) { r[i].label = ""; r[i].value[0] = 0; r[i].colour = C_KEY; }
    int side = page_side[page];
    uint16_t sc = side >= 0 ? side_colour[side] : C_GOLD;
    const side_t *d = &pat.s[side >= 0 ? side : 0];
    switch (page) {
    case P_BRAIN: {
        r[0].label = "DOMINANCE";
        int32_t dm = pat.dominance;
        if (dm == 50) put_str(r[0].value, "EQUAL");
        else put_num(put_str(put_num(put_str(r[0].value, "L "), dm < 50 ? 100 - dm : 100 - dm, 0), " R "), dm, 0);
        r[0].colour = dm < 50 ? C_LEFT : dm > 50 ? C_RIGHT : C_KEY;
        r[1].label = "BRIDGE"; if (pat.bridge) pct_s(r[1].value, pat.bridge); else put_str(r[1].value, "SPLIT"); r[1].colour = C_GOLD;
        r[2].label = "LATERAL"; if (pat.lateral) pct_s(r[2].value, pat.lateral); else put_str(r[2].value, "CENTRE");
        r[3].label = "DAY"; if (pat.day) fmt(r[3].value, day_bars[pat.day], pat.day == 1 ? " BAR" : " BARS"); else put_str(r[3].value, "OFF");
        r[3].colour = C_GOLD;
        break;
    }
    case P_CALLOSUM:
        r[0].label = "DUCK"; pct_s(r[0].value, pat.duck);
        r[1].label = "SPARK"; pct_s(r[1].value, pat.spark);
        r[2].label = "GLOW"; pct_s(r[2].value, pat.glow);
        r[3].label = "LEARN"; pct_s(r[3].value, pat.learn);
        for (int i = 0; i < 4; i++) r[i].colour = pat.bridge ? C_GOLD : C_OFF;
        break;
    case P_TIME:
        r[0].label = "R CLOCK"; put_str(r[0].value, rclock_names[pat.r_clock % RCLOCKS]); r[0].colour = C_RIGHT;
        r[1].label = "SWING"; if (pat.swing) pct_s(r[1].value, pat.swing); else put_str(r[1].value, "STRAIGHT"); r[1].colour = C_LEFT;
        r[2].label = "NIGHT"; if (pat.day) put_str(r[2].value, "BY THE DAY"); else pct_s(r[2].value, pat.night); r[2].colour = C_GOLD;
        r[3].label = "TEMPO"; fmt(r[3].value, (int32_t)bpm_now(), clk_ext() ? " MIDI" : " BPM");
        break;
    case P_EDIT_L: case P_EDIT_R: {
        uint32_t e = d->engine % ENGINES;
        r[0].label = timbre_names[side][e];
        if (side == HL && e == EL_LOGIC) put_str(r[0].value, l_ratio_names[clampi(d->timbre * 327 * (int32_t)L_RATIOS >> 15, 0, L_RATIOS - 1)]);
        else if (side == HL && e == EL_FM) put_str(r[0].value, fm_ratio_names[clampi(d->timbre * 327 * (int32_t)FM_RATIOS >> 15, 0, FM_RATIOS - 1)]);
        else if (side == HR && e == ER_GLASS) put_str(r[0].value, g_ratio_names[clampi(d->timbre * 327 * (int32_t)G_RATIOS >> 15, 0, G_RATIOS - 1)]);
        else if (side == HL && e == EL_PULSE) fmt(r[0].value, 50 + d->timbre * 44 / 100, "%");
        else pct_s(r[0].value, d->timbre);
        r[1].label = mod_names[side][e];
        if (side == HL && e == EL_LOGIC) { static const char *const g[4] = {"XOR", "AND", "OR", "SUM"}; uint32_t m = d->mod * 3u; put_str(r[1].value, g[m / 100u]); if (m % 100u && m / 100u < 3u) { char *q = r[1].value; while (*q) q++; q = put_str(q, ">"); put_str(q, g[m / 100u + 1u]); } }
        else pct_s(r[1].value, d->mod);
        r[2].label = "CUTOFF"; pct_s(r[2].value, d->cutoff);
        r[3].label = "RESO"; pct_s(r[3].value, d->reso);
        for (int i = 0; i < 4; i++) r[i].colour = sc;
        break;
    }
    case P_EDIT_L2: case P_EDIT_R2:
        r[0].label = "OCTAVE"; if (d->octave) put_num(r[0].value, d->octave, 1); else put_str(r[0].value, "0");
        r[1].label = "GLIDE"; if (d->glide) fmt_ms(r[1].value, d->glide * d->glide / 5u + 5u); else put_str(r[1].value, "OFF");
        r[2].label = "DRIVE"; pct_s(r[2].value, d->drive);
        r[3].label = "KEY TRACK"; pct_s(r[3].value, d->keytrack);
        for (int i = 0; i < 4; i++) r[i].colour = sc;
        break;
    case P_ENV_L: case P_ENV_R:
        r[0].label = "ATTACK"; fmt_ms(r[0].value, time_ms[d->attack]);
        r[1].label = "DECAY"; fmt_ms(r[1].value, time_ms[d->decay]);
        r[2].label = "SUSTAIN"; pct_s(r[2].value, d->sustain);
        r[3].label = "RELEASE"; fmt_ms(r[3].value, time_ms[d->release]);
        for (int i = 0; i < 4; i++) r[i].colour = sc;
        break;
    case P_ENV_F:
        r[0].label = "L AMOUNT"; pct_s(r[0].value, pat.s[HL].fenv); r[0].colour = C_LEFT;
        r[1].label = "L DECAY"; pct_s(r[1].value, pat.s[HL].fdecay); r[1].colour = C_LEFT;
        r[2].label = "R AMOUNT"; pct_s(r[2].value, pat.s[HR].fenv); r[2].colour = C_RIGHT;
        r[3].label = "R DECAY"; pct_s(r[3].value, pat.s[HR].fdecay); r[3].colour = C_RIGHT;
        break;
    case P_LFO_L: case P_LFO_R:
        r[0].label = "TARGET"; put_str(r[0].value, lfo_target_names[d->lfo_target % LFO_TARGETS]);
        r[1].label = "RATE";
        if (pat.lfo_sync) put_str(r[1].value, lfo_sync_names[lfo_sync_index(d->lfo_rate)]); else fmt_hz(r[1].value, lfo_mhz(d->lfo_rate));
        r[2].label = "DEPTH"; pct_s(r[2].value, d->lfo_depth);
        r[3].label = "SHAPE"; put_str(r[3].value, side == HR && pat.lfo_mirror ? "MIRRORED" : lfo_shape_names[d->lfo_shape % LFO_SHAPES]);
        for (int i = 0; i < 4; i++) r[i].colour = d->lfo_on ? sc : C_OFF;
        break;
    case P_LFO_LINK:
        r[0].label = "MIRROR"; onoff(r[0].value, pat.lfo_mirror); r[0].colour = C_GOLD;
        r[1].label = "SYNC"; put_str(r[1].value, pat.lfo_sync ? "TEMPO" : "FREE"); r[1].colour = C_GOLD;
        r[2].label = "L LFO"; onoff(r[2].value, pat.s[HL].lfo_on); r[2].colour = C_LEFT;
        r[3].label = "R LFO"; onoff(r[3].value, pat.s[HR].lfo_on); r[3].colour = C_RIGHT;
        break;
    case P_LOGIC:
        r[0].label = "RULE"; put_str(r[0].value, method_names[pat.method % METHODS]);
        r[1].label = "RATE"; put_str(r[1].value, rate_names[pat.l_rate % RATES]);
        r[2].label = "LENGTH"; fmt(r[2].value, pat.l_length, pat.l_length == 1 ? " STEP" : " STEPS");
        r[3].label = "RANGE"; fmt(r[3].value, pat.l_range, " OCT");
        for (int i = 0; i < 4; i++) r[i].colour = pat.logic_on ? C_LEFT : C_OFF;
        break;
    case P_LOGIC2:
        r[0].label = "HITS"; if (pat.method == LM_EUCLID) fmt(r[0].value, pat.l_hits, ""); else put_str(r[0].value, "EUCLID");
        r[1].label = "ROTATE"; if (pat.l_rotate) put_num(r[1].value, pat.l_rotate, 1); else put_str(r[1].value, "0");
        r[2].label = "GATE"; if (pat.l_gate >= 100) put_str(r[2].value, "TIED"); else pct_s(r[2].value, pat.l_gate);
        r[3].label = "SLIDE"; put_str(r[3].value, slide_names[pat.l_slide % SLIDES]);
        for (int i = 0; i < 4; i++) r[i].colour = pat.logic_on ? C_LEFT : C_OFF;
        if (pat.method != LM_EUCLID) r[0].colour = C_OFF;
        break;
    case P_DREAM:
        r[0].label = "MOOD"; put_str(r[0].value, dmode_names[pat.dmode % DMODES]);
        r[1].label = "DENSITY"; pct_s(r[1].value, pat.density);
        r[2].label = "WANDER"; pct_s(r[2].value, pat.wander);
        r[3].label = "MEMORY"; if (!pat.memory) put_str(r[3].value, "FORGETS"); else if (pat.memory >= 100) put_str(r[3].value, "LOCKED"); else pct_s(r[3].value, pat.memory);
        for (int i = 0; i < 4; i++) r[i].colour = pat.dream_on ? C_RIGHT : C_OFF;
        break;
    case P_DREAM2:
        r[0].label = "RATE"; put_str(r[0].value, rate_names[pat.r_rate % RATES]);
        r[1].label = "PHRASE"; fmt(r[1].value, pat.phrase, pat.phrase == 1 ? " STEP" : " STEPS");
        r[2].label = "RUBATO"; if (pat.rubato) pct_s(r[2].value, pat.rubato); else put_str(r[2].value, "STRICT");
        r[3].label = "LENGTH"; pct_s(r[3].value, pat.r_len * 2);
        for (int i = 0; i < 4; i++) r[i].colour = pat.dream_on ? C_RIGHT : C_OFF;
        break;
    case P_CHORDS:
        r[0].label = "RATE"; put_str(r[0].value, chord_rate_names[chords.rate % CHORD_RATES]);
        r[1].label = "CHORDS"; if (chords.n) fmt(r[1].value, chords.n, ""); else put_str(r[1].value, "NONE");
        r[2].label = "TRANSPOSE"; put_str(r[2].value, "< >");
        r[3].label = "ROTATE"; put_str(r[3].value, "< >");
        for (int i = 0; i < 4; i++) r[i].colour = C_GOLD;
        break;
    case P_GRID:
        r[0].label = "ACCENT"; pct_s(r[0].value, pat.l_accent);
        r[1].label = "FILL"; put_str(r[1].value, fill_names[fill_i % FILLS]);
        r[2].label = "TURN"; put_str(r[2].value, "< >");
        r[3].label = "ACCENTS"; put_str(r[3].value, acc_names[acc_i % ACCS]);
        for (int i = 0; i < 4; i++) r[i].colour = C_LEFT;
        break;
    case P_FX_MIX:
        r[0].label = "ECHO"; pct_s(r[0].value, pat.echo);
        r[1].label = "TIME"; put_str(r[1].value, echo_names[pat.echo_time % ECHOS]);
        r[2].label = "HALL"; pct_s(r[2].value, pat.hall);
        r[3].label = "SIZE"; pct_s(r[3].value, pat.size);
        for (int i = 0; i < 4; i++) r[i].colour = C_GOLD;
        break;
    case P_FX_SENDS:
        r[0].label = "L ECHO"; pct_s(r[0].value, pat.s[HL].echo_send); r[0].colour = C_LEFT;
        r[1].label = "R ECHO"; pct_s(r[1].value, pat.s[HR].echo_send); r[1].colour = C_RIGHT;
        r[2].label = "L HALL"; pct_s(r[2].value, pat.s[HL].hall_send); r[2].colour = C_LEFT;
        r[3].label = "R HALL"; pct_s(r[3].value, pat.s[HR].hall_send); r[3].colour = C_RIGHT;
        break;
    case P_FX_COLOUR:
        r[0].label = "FEEDBACK"; pct_s(r[0].value, pat.feedback);
        r[1].label = "CHORUS"; pct_s(r[1].value, pat.chorus); r[1].colour = C_RIGHT;
        r[2].label = "DRIVE"; pct_s(r[2].value, pat.drive);
        r[3].label = "DAMP"; pct_s(r[3].value, pat.damp);
        r[0].colour = r[2].colour = r[3].colour = C_GOLD;
        break;
    case P_GLO:
        r[0].label = "KEY"; put_str(r[0].value, pc_names[set.key % 12u]); r[0].colour = C_GOLD;
        r[1].label = "SCALE"; put_str(r[1].value, scales[scale_now.scale].name);
        r[2].label = "KEYS"; put_str(r[2].value, keymode_names[set.keys % KEYMODES]); r[2].colour = C_GOLD;
        r[3].label = "TEMPO"; fmt(r[3].value, (int32_t)bpm_now(), clk_ext() ? " MIDI" : " BPM");
        break;
    default:
        r[0].label = "CH IN"; if (set.ch) fmt(r[0].value, set.ch, ""); else put_str(r[0].value, "OMNI");
        r[1].label = "L OUT"; if (set.out_l) fmt(r[1].value, set.out_l, ""); else put_str(r[1].value, "OFF"); r[1].colour = C_LEFT;
        r[2].label = "R OUT"; if (set.out_r) fmt(r[2].value, set.out_r, ""); else put_str(r[2].value, "OFF"); r[2].colour = C_RIGHT;
        r[3].label = "SYNC"; put_str(r[3].value, set.sync_int ? "INTERNAL" : "AUTO");
        break;
    }
}

/* ------------------------------------------------------------------------------------- knobs and keys */
static int32_t step_clamp(int32_t v, int32_t d, int32_t lo, int32_t hi) { v += d; return v < lo ? lo : v > hi ? hi : v; }
static uint8_t pct(uint8_t v, int32_t d) { return (uint8_t)step_clamp(v, d * 2, 0, 100); }
static uint8_t knob(uint8_t v, int32_t d, int32_t hi) { return (uint8_t)step_clamp(v, d, 0, hi); }
static uint16_t rot16(uint16_t m, int32_t d) { d = ((d % 16) + 16) % 16; return (uint16_t)((m << d | m >> (16 - d)) & 0xFFFFu); }

static void edit_page(uint8_t page, const int32_t s[4])
{
    int side = page_side[page];
    side_t *d = &pat.s[side >= 0 ? side : 0];
    switch (page) {
    case P_BRAIN:
        pat.dominance = (uint8_t)step_clamp(pat.dominance, s[0] * 5, 0, 100);
        pat.bridge = pct(pat.bridge, s[1]);
        pat.lateral = pct(pat.lateral, s[2]);
        pat.day = knob(pat.day, s[3], 7);
        break;
    case P_CALLOSUM:
        pat.duck = pct(pat.duck, s[0]); pat.spark = pct(pat.spark, s[1]); pat.glow = pct(pat.glow, s[2]); pat.learn = pct(pat.learn, s[3]);
        if ((s[0] | s[1] | s[2] | s[3]) && !pat.bridge) pat.bridge = 50;   /* (turning one: the bridge is there) */
        break;
    case P_TIME:
        pat.r_clock = knob(pat.r_clock, s[0], RCLOCKS - 1);
        pat.swing = (uint8_t)step_clamp(pat.swing, s[1] * 5, 0, 75);
        if (s[2]) { pat.night = pct(pat.night, s[2]); pat.day = 0; }
        if (s[3]) { set.tempo = (uint8_t)step_clamp(set.tempo, s[3], 40, 240); clk_tempo = set.tempo; }
        break;
    case P_EDIT_L: case P_EDIT_R:
        d->timbre = pct(d->timbre, s[0]); d->mod = pct(d->mod, s[1]); d->cutoff = pct(d->cutoff, s[2]); d->reso = pct(d->reso, s[3]);
        break;
    case P_EDIT_L2: case P_EDIT_R2:
        d->octave = (int8_t)step_clamp(d->octave, s[0], -3, 3);
        d->glide = pct(d->glide, s[1]); d->drive = pct(d->drive, s[2]); d->keytrack = pct(d->keytrack, s[3]);
        if (s[0]) retune++;
        break;
    case P_ENV_L: case P_ENV_R:
        d->attack = pct(d->attack, s[0]); d->decay = pct(d->decay, s[1]); d->sustain = pct(d->sustain, s[2]); d->release = pct(d->release, s[3]);
        break;
    case P_ENV_F:
        pat.s[HL].fenv = pct(pat.s[HL].fenv, s[0]); pat.s[HL].fdecay = pct(pat.s[HL].fdecay, s[1]);
        pat.s[HR].fenv = pct(pat.s[HR].fenv, s[2]); pat.s[HR].fdecay = pct(pat.s[HR].fdecay, s[3]);
        break;
    case P_LFO_L: case P_LFO_R:
        d->lfo_target = knob(d->lfo_target, s[0], LFO_TARGETS - 1);
        d->lfo_rate = pct(d->lfo_rate, s[1]);
        d->lfo_depth = pct(d->lfo_depth, s[2]);
        d->lfo_shape = knob(d->lfo_shape, s[3], LFO_SHAPES - 1);
        if (s[2] > 0 || s[0]) d->lfo_on = 1;
        break;
    case P_LFO_LINK:
        if (s[0]) pat.lfo_mirror = s[0] > 0;
        if (s[1]) pat.lfo_sync = s[1] > 0;
        if (s[2]) pat.s[HL].lfo_on = s[2] > 0;
        if (s[3]) pat.s[HR].lfo_on = s[3] > 0;
        break;
    case P_LOGIC:
        pat.method = knob(pat.method, s[0], METHODS - 1);
        pat.l_rate = knob(pat.l_rate, s[1], 6);
        pat.l_length = (uint8_t)step_clamp(pat.l_length, s[2], 1, 16);
        pat.l_range = (uint8_t)step_clamp(pat.l_range, s[3], 1, 4);
        if (pat.l_hits > pat.l_length) pat.l_hits = pat.l_length;
        if (s[0]) pat.logic_on = 1;
        break;
    case P_LOGIC2:
        pat.l_hits = (uint8_t)step_clamp(pat.l_hits, s[0], 1, pat.l_length);
        if (s[0]) pat.method = LM_EUCLID;       /* (turning HITS makes it a Euclid) */
        pat.l_rotate = (uint8_t)((pat.l_rotate + 16 + s[1]) % 16);
        pat.l_gate = (uint8_t)step_clamp(pat.l_gate, s[2] * 5, 5, 100);
        pat.l_slide = knob(pat.l_slide, s[3], SLIDES - 1);
        break;
    case P_DREAM:
        pat.dmode = knob(pat.dmode, s[0], DMODES - 1);
        pat.density = pct(pat.density, s[1]); pat.wander = pct(pat.wander, s[2]);
        pat.memory = (uint8_t)step_clamp(pat.memory, s[3] * 5, 0, 100);
        if (s[0]) { pat.dream_on = 1; phrase_forget(); }
        break;
    case P_DREAM2:
        pat.r_rate = knob(pat.r_rate, s[0], RATES - 1);
        pat.phrase = (uint8_t)step_clamp(pat.phrase, s[1], 1, PHRASE_MAX);
        pat.rubato = pct(pat.rubato, s[2]); pat.r_len = pct(pat.r_len, s[3]);
        break;
    case P_CHORDS:
        chords.rate = knob(chords.rate, s[0], CHORD_RATES - 1);
        if (s[1] && chords.n) chords.n = (uint8_t)step_clamp(chords.n, s[1], 1, chords.n);   /* (it only trims) */
        if (s[2]) for (uint32_t i = 0; i < chords.n; i++) for (uint32_t k = 0; k < chords.len[i]; k++)
            if (chords.note[i][k] != CHORD_REST) chords.note[i][k] = (int8_t)clampi(chords.note[i][k] + (s[2] > 0 ? 1 : -1), -40, 40);
        if (s[3] && chords.n > 1u) {
            chords_t c = chords;
            for (uint32_t i = 0; i < chords.n; i++) {
                uint32_t j = (i + chords.n + (s[3] > 0 ? 1u : chords.n - 1u)) % chords.n;
                for (uint32_t k = 0; k < CHORD_NOTES; k++) chords.note[i][k] = c.note[j][k];
                chords.len[i] = c.len[j];
            }
        }
        break;
    case P_GRID:
        pat.l_accent = pct(pat.l_accent, s[0]);
        if (s[1]) {
            fill_i = knob(fill_i, s[1], FILLS - 1);
            pat.grid_on = fill_i < FILLS - 1u ? fill_masks[fill_i] : (uint16_t)(rnd_next(&ui_rnd) | 1u);
        }
        if (s[2]) { pat.grid_on = rot16(pat.grid_on, s[2]); pat.grid_acc = rot16(pat.grid_acc, s[2]); }
        if (s[3]) {
            acc_i = knob(acc_i, s[3], ACCS - 1);
            pat.grid_acc = acc_i < ACCS - 1u ? acc_masks[acc_i] : (uint16_t)(rnd_next(&ui_rnd) & rnd_next(&ui_rnd));
        }
        break;
    case P_FX_MIX:
        pat.echo = pct(pat.echo, s[0]); pat.echo_time = knob(pat.echo_time, s[1], ECHOS - 1);
        pat.hall = pct(pat.hall, s[2]); pat.size = pct(pat.size, s[3]);
        break;
    case P_FX_SENDS:
        pat.s[HL].echo_send = pct(pat.s[HL].echo_send, s[0]); pat.s[HR].echo_send = pct(pat.s[HR].echo_send, s[1]);
        pat.s[HL].hall_send = pct(pat.s[HL].hall_send, s[2]); pat.s[HR].hall_send = pct(pat.s[HR].hall_send, s[3]);
        break;
    case P_FX_COLOUR:
        pat.feedback = (uint8_t)step_clamp(pat.feedback, s[0] * 2, 0, 90);
        pat.chorus = pct(pat.chorus, s[1]); pat.drive = pct(pat.drive, s[2]); pat.damp = pct(pat.damp, s[3]);
        break;
    case P_GLO:
        if (s[0]) { set.key = (uint8_t)((set.key + 120 + s[0]) % 12); scale_apply(); }
        if (s[1]) {
            int32_t sc = set.scale, dd = s[1] > 0 ? 1 : -1;
            for (int32_t k = s[1] > 0 ? s[1] : -s[1]; k > 0; k--)
                do { sc = (sc + dd + (int32_t)SCALE_COUNT) % (int32_t)SCALE_COUNT; } while (scales[sc].steps == 0x001u);
            set.scale = (uint8_t)sc;
            scale_apply();
        }
        if (s[2]) { set.keys = knob(set.keys, s[2], KEYMODES - 1); live_panic(); }
        if (s[3]) { set.tempo = (uint8_t)step_clamp(set.tempo, s[3], 40, 240); clk_tempo = set.tempo; }
        break;
    default:
        if (s[0]) { set.ch = (uint8_t)step_clamp(set.ch, s[0], 0, 16); midi_ch = set.ch; }
        if (s[1]) { midi_all_off(); set.out_l = (uint8_t)step_clamp(set.out_l, s[1], 0, 16); }
        if (s[2]) { midi_all_off(); set.out_r = (uint8_t)step_clamp(set.out_r, s[2], 0, 16); }
        if (s[3]) { set.sync_int = s[3] > 0; clock_set_sync(set.sync_int); }
        break;
    }
}

static void randomise(int side)                 /* hold EDIT: a new voice for this hemisphere */
{
    side_t *d = &pat.s[side];
    ui_rnd ^= fm1_ms * 2654435761u;
#define R(n) (rnd_next(&ui_rnd) % (n))
    d->engine = (uint8_t)R(ENGINES);
    d->timbre = (uint8_t)R(101u); d->mod = (uint8_t)R(101u);
    d->cutoff = (uint8_t)(side ? 40u + R(50u) : 25u + R(50u));
    d->reso = (uint8_t)R(side ? 40u : 75u);
    d->drive = (uint8_t)R(50u);
    d->attack = (uint8_t)(side ? 5u + R(60u) : R(15u));
    d->decay = (uint8_t)(25u + R(50u)); d->sustain = (uint8_t)R(90u); d->release = (uint8_t)(side ? 40u + R(45u) : 15u + R(40u));
    d->fenv = (uint8_t)R(80u); d->fdecay = (uint8_t)(15u + R(70u));
    d->lfo_target = (uint8_t)R(LFO_TARGETS); d->lfo_rate = (uint8_t)(10u + R(60u)); d->lfo_depth = (uint8_t)R(50u);
    d->lfo_shape = (uint8_t)R(LFO_SHAPES);
#undef R
}

static const char *message;
static uint32_t message_at;
static void say(const char *text) { message = text; message_at = fm1_ms; }

static void footer_text(uint8_t page, const char **t, uint16_t *c)
{
    *c = C_OFF;
    switch (page) {
    case P_BRAIN: *t = hold_on ? "HOLDING   SEL: LET GO" : "PLAY A KEY   SEL: HOLD"; if (hold_on) *c = C_GOLD; break;
    case P_CALLOSUM: *t = pat.bridge ? "WHAT CROSSES THE BRIDGE" : "BRIDGE 0: A SPLIT BRAIN"; break;
    case P_TIME: *t = "HOLD HOME: BACK TO NOON"; break;
    case P_EDIT_L: case P_EDIT_R: *t = "ALGORITHM: ENGINE  HOLD: NEW"; break;
    case P_EDIT_L2: case P_EDIT_R2: *t = "EDIT: NEXT   HOLD: NEW SOUND"; break;
    case P_ENV_L: case P_ENV_R: case P_ENV_F: *t = "ENV: NEXT PAGE"; break;
    case P_LFO_L: case P_LFO_R: *t = "HOLD LFO: ON / OFF"; break;
    case P_LFO_LINK: *t = "HOLD LFO: MIRROR ON / OFF"; break;
    case P_LOGIC: case P_LOGIC2: *t = pat.logic_on ? "HOLD ARP: LOGIC OFF" : "HOLD ARP: LOGIC ON"; if (!pat.logic_on) *c = C_GOLD; break;
    case P_DREAM: case P_DREAM2: *t = pat.dream_on ? "HOLD ARP: DREAM OFF" : "HOLD ARP: DREAM ON"; if (!pat.dream_on) *c = C_GOLD; break;
    case P_CHORDS: *t = rec_on ? "REC: DONE   SEL: A REST" : chords.n ? (chords_playing ? "PLAY: STOP  HOLD SEQ: CLEAR" : "PLAY: PLAY  HOLD SEQ: CLEAR") : "REC: RECORD CHORDS"; if (rec_on) *c = C_RIGHT; break;
    case P_GRID: *t = "KEYS: ON > ACCENT > OFF"; break;
    case P_FX_MIX: case P_FX_SENDS: case P_FX_COLOUR: *t = "FX: NEXT PAGE"; break;
    case P_GLO: *t = "A KEY SETS THE KEY"; break;
    default: *t = "GLO: NEXT PAGE"; break;
    }
}

static const char *page_title(uint8_t page, char *b)
{
    switch (page) {
    case P_EDIT_L: put_str(put_str(b, "LEFT "), engine_names[HL][pat.s[HL].engine % ENGINES]); return b;
    case P_EDIT_R: put_str(put_str(b, "RIGHT "), engine_names[HR][pat.s[HR].engine % ENGINES]); return b;
    case P_LOGIC: case P_LOGIC2: put_str(put_str(b, page_titles[page]), pat.logic_on ? "" : " OFF"); return b;
    case P_DREAM: case P_DREAM2: put_str(put_str(b, page_titles[page]), pat.dream_on ? "" : " OFF"); return b;
    case P_CHORDS: return rec_on ? "CHORDS REC" : chords_playing ? "CHORDS >" : "CHORDS";
    default: return page_titles[page];
    }
}
static uint16_t title_colour(uint8_t page)
{
    int s = page_side[page];
    if (s >= 0) return side_colour[s];
    if (page == P_BRAIN || page == P_GLO || page == P_MIDI) return C_KEY;
    return C_GOLD;
}

static uint32_t idle_ok;
static void app_idle(void) { if (idle_ok) midi_poll(1); }
static int32_t lowest_note(void) { return 53; }   /* F3, the lowest key */

/* ----------------------------------------------------------------------------------------------- the loop */
static void app_main(void)
{
    uint32_t held_since[14] = {0};
    uint16_t long_done = 0, from_group = 0;
    uint8_t page = P_BRAIN, drawn_page = 0xFF, last_page[8];
    uint32_t prev_keys = 0, drawn_pic = 0, drawn_pic_at = 0, drawn_footer = ~0u, title_state = ~0u, drawn_line = ~0u;
    uint32_t key_n[27] = {0}, quiet_since = 0;
    int32_t key_steps_of[27][3];
    uint8_t key_count[27] = {0}, key_mask[27] = {0}, auto_run = 0, focus = HL;
    stepset_t rec_acc = {{0}};
    row_t drawn_rows[4];
    static char msg[40];
#if !BOARD_SMK37
    uint8_t battery_drawn = UINT8_MAX;
#endif
    for (int g = 0; g < 8; g++) last_page[g] = groups[g].first;
    for (int i = 0; i < 4; i++) { drawn_rows[i].label = 0; drawn_rows[i].value[0] = 0; }
    (void)key_n;

    if (settings_load(&set, sizeof set) || set.ver != SET_VER) {
        set.ver = SET_VER; set.ch = 0; set.sync_int = 0; set.tempo = 120; set.key = 9; set.scale = 2; set.keys = KM_CHORD;
        set.out_l = 1; set.out_r = 2;
    }
    if (set.ch > 16u) set.ch = 0;
    if (set.out_l > 16u) set.out_l = 1;
    if (set.out_r > 16u) set.out_r = 2;
    if (set.tempo < 40u || set.tempo > 240u) set.tempo = 120;
    if (set.key > 11u) set.key = 9;
    if (set.scale >= SCALE_COUNT) set.scale = 2;
    if (set.keys >= KEYMODES) set.keys = KM_CHORD;
    set.sync_int &= 1u;
    midi_ch = set.ch;
    clk_tempo = set.tempo;
    clock_set_sync(set.sync_int);
    scale_apply();
    presets_init();
    preset_load(0);
    voices_init();
    sound_publish();

    draw_boot_logo();
    uint32_t boot_started = fm1_ms;
    day_last_ms = fm1_ms;
    for (;;) {
        if (mirror_poll()) drawn_page = 0xFF;
        if (backup_poll()) { platform_poll(); continue; }
        platform_poll();
        clock_poll();
        uint32_t now = fm1_ms, rel;
        uint32_t b = fm1_input_edges(&rel);
        uint32_t held_b = fm1_in.buttons;

        /* ---- buttons: a page button goes to its pages (again: the next); held, its switch. Taps on release */
        for (uint32_t i = 0; i < 14; i++) {
            uint32_t bit = 1u << i;
            int g = group_of_button(i);
            if (b & bit) {
                held_since[i] = now;
                long_done &= (uint16_t)~bit;
                if (g >= 0) {
                    if (group_of(page) == g) from_group |= (uint16_t)bit;
                    else { from_group &= (uint16_t)~bit; page = last_page[g]; }
                }
            }
            if ((held_b & bit) && !(long_done & bit) && now - held_since[i] >= LONG_MS && !(b & bit)) {
                long_done |= (uint16_t)bit;
                switch (i) {
                case BTN_SEL: live_panic(); say("SILENCE"); break;
                case BTN_HOME: day_q16 = day_acc = 0; say("BACK TO NOON"); break;
                case BTN_EDIT: randomise(focus); say(focus == HL ? "A NEW LEFT MIND" : "A NEW RIGHT MIND"); break;
                case BTN_LFO:
                    if (page == P_LFO_LINK) { pat.lfo_mirror ^= 1u; say(pat.lfo_mirror ? "LFOS MIRRORED" : "LFOS APART"); }
                    else { pat.s[focus].lfo_on ^= 1u; say(pat.s[focus].lfo_on ? "LFO ON" : "LFO OFF"); }
                    break;
                case BTN_ARP:
                    if (page == P_DREAM || page == P_DREAM2) { pat.dream_on ^= 1u; phrase_forget(); say(pat.dream_on ? "THE RIGHT DREAMS" : "THE RIGHT WAKES (DREAM OFF)"); }
                    else { pat.logic_on ^= 1u; say(pat.logic_on ? "THE LEFT COUNTS" : "THE LEFT RESTS (LOGIC OFF)"); }
                    break;
                case BTN_SEQ:
                    if (page == P_GRID) { pat.grid_on = 0xFFFFu; pat.grid_acc = 0; fill_i = acc_i = 0; say("GRID: ALL STEPS"); }
                    else { chords_playing = 0; chords.n = 0; say("CHORDS CLEARED"); }
                    break;
                default: long_done &= (uint16_t)~bit; break;   /* (no switch: let it tap) */
                }
            }
            if ((rel & bit) && !(long_done & bit)) {
                if (g >= 0 && (from_group & bit)) {   /* again: the next page of the button */
                    uint8_t first = groups[g].first, cnt = groups[g].count;
                    page = (uint8_t)(first + (page - first + 1u) % cnt);
                }
                if (i == BTN_PLAY) {
                    if (chords.n) {
                        chords_playing = !chords_playing;
                        if (chords_playing) { if (!clk_ext()) clock_start(); gen_restart = 1; auto_run = 0; say("THE CHORDS PLAY"); }
                        else { if (!clk_ext()) clock_stop(); say("STOPPED"); }
                    } else { clock_toggle(); auto_run = 0; say("NO CHORDS: REC THEM (SEQ)"); }
                }
                if (i == BTN_REC) {
                    rec_on = !rec_on;
                    if (rec_on) { page = P_CHORDS; chords_playing = 0; chords.n = 0; rec_acc = (stepset_t){{0}}; }
                    say(rec_on ? "REC: PLAY CHORDS" : "RECORDED. PLAY PLAYS THEM");
                }
                if (i == BTN_SEL) {
                    if (rec_on) {
                        if (chords.n < CHORDS_MAX) { chords.len[chords.n] = 0; chords.n++; }
                        say("A REST");
                    } else {
                        hold_on = !hold_on;
                        if (hold_on) { hold_set[HL] = keys_set[HL]; hold_set[HR] = keys_set[HR]; }
                        else hold_set[HL] = hold_set[HR] = (stepset_t){{0}};
                        say(hold_on ? "HOLD: THE NOTES STAY" : "LET GO");
                    }
                }
                if (i == BTN_OCT_UP || i == BTN_OCT_DOWN) {
                    kbd_oct = (int8_t)step_clamp(kbd_oct, i == BTN_OCT_UP ? 1 : -1, -2, 2);
                    put_num(put_str(msg, "OCTAVE "), kbd_oct, 1);
                    say(kbd_oct ? msg : "OCTAVE 0");
                }
            }
        }
        if (group_of(page) >= 0) last_page[group_of(page)] = page;
        if (page_side[page] >= 0) focus = (uint8_t)page_side[page];
        if (b & (1u << BTN_SAVE)) {             /* SAVE: the mind into a USER slot (and the settings) */
            uint8_t slot = preset >= FACTORY ? preset : last_user;
            store.user[slot - FACTORY] = pat;
            store.prog[slot - FACTORY] = chords;
            store.magic = PRESET_MAGIC;
            int ok = blob_save(PRESET_BLOB, &store, sizeof store) >= 0;
            settings_save(&set, sizeof set);
            preset = last_user = slot;
            char *p = put_str(msg, ok ? "SAVED TO " : "COULD NOT SAVE ");
            preset_name(slot, p);
            say(msg);
        }

        /* ---- encoders: SELECT the dominance; ALGORITHM the engine; PRESETS a mind */
        int32_t e = fm1_enc_take(ENC_SELECT);
        if (e) {
            pat.dominance = (uint8_t)step_clamp(pat.dominance, e * 5, 0, 100);
            char *p = msg;
            if (pat.dominance == 50) put_str(p, "BOTH MINDS EQUAL");
            else if (pat.dominance < 50) put_num(put_str(p, "LEFT-BRAINED "), 100 - pat.dominance, 0);
            else put_num(put_str(p, "RIGHT-BRAINED "), pat.dominance, 0);
            say(msg);
        }
        e = fm1_enc_take(ENC_ALGORITHM);
        if (e) {
            side_t *d = &pat.s[focus];
            d->engine = (uint8_t)((d->engine + ENGINES * 8u + (uint32_t)e) % ENGINES);
            put_str(put_str(msg, focus == HL ? "LEFT: " : "RIGHT: "), engine_names[focus][d->engine]);
            say(msg);
        }
        e = fm1_enc_take(ENC_PRESETS);
        if (e) {
            preset_load((uint8_t)step_clamp(preset, e, 0, FACTORY + USERS - 1));
            preset_name(preset, msg);
            say(msg);
        }
        int32_t steps[4];
        for (uint32_t k = 0; k < 4; k++) steps[k] = fm1_enc_take(ENC_KNOB1 + k);
        if (steps[0] || steps[1] || steps[2] || steps[3]) edit_page(page, steps);

        /* ---- the keys */
        uint32_t keys = fm1_in.notes, kdown = keys & ~prev_keys;
        prev_keys = keys;
        uint8_t keys_play = page != P_GRID && !(page == P_GLO);
        for (uint32_t k = 0; k < 27u; k++) {
            if (!(kdown >> k & 1u)) continue;
            if (page == P_GRID) {                /* the keys are the steps: on > accent > off */
                if (k < 16u) {
                    uint16_t bit = (uint16_t)(1u << k);
                    if (!(pat.grid_on & bit)) { pat.grid_on |= bit; pat.grid_acc &= (uint16_t)~bit; }
                    else if (!(pat.grid_acc & bit)) pat.grid_acc |= bit;
                    else { pat.grid_on &= (uint16_t)~bit; pat.grid_acc &= (uint16_t)~bit; }
                }
                continue;
            }
            if (page == P_GLO) {
                set.key = (uint8_t)((lowest_note() + (int32_t)k) % 12);
                scale_apply();
                put_str(put_str(msg, "KEY: "), pc_names[set.key]);
                say(msg);
                continue;
            }
            int32_t note = lowest_note() + (int32_t)k + kbd_oct * 12;
            key_count[k] = (uint8_t)key_steps(scale_note_step(note), key_steps_of[k]);
            key_mask[k] = (uint8_t)key_side_mask(note);
            newest[HL] = newest[HR] = key_steps_of[k][0];
            if (rec_on) for (uint32_t j = 0; j < key_count[k]; j++) ss_add(&rec_acc, key_steps_of[k][j]);
            if (hold_on && !rec_on) {            /* HOLD: a key changes what is held */
                for (int s = 0; s < 2; s++) {
                    if (!(key_mask[k] >> s & 1u)) continue;
                    int had = ss_has(&hold_set[s], key_steps_of[k][0]);
                    if (set.keys == KM_CHORD) hold_set[s] = (stepset_t){{0}};   /* (CHORD: a new chord replaces the old) */
                    if (had && set.keys != KM_CHORD) for (uint32_t j = 0; j < key_count[k]; j++) ss_del(&hold_set[s], key_steps_of[k][j]);
                    else if (!had) for (uint32_t j = 0; j < key_count[k]; j++) ss_add(&hold_set[s], key_steps_of[k][j]);
                }
            }
        }
        keys_set[HL] = keys_set[HR] = (stepset_t){{0}};
        if (keys_play && !hold_on)
            for (uint32_t k = 0; k < 27u; k++) if (keys >> k & 1u)
                for (int s = 0; s < 2; s++) if (key_mask[k] >> s & 1u)
                    for (uint32_t j = 0; j < key_count[k]; j++) ss_add(&keys_set[s], key_steps_of[k][j]);
        if (rec_on && !keys && !ss_empty(&rec_acc) && chords.n < CHORDS_MAX) {   /* a chord: all its keys let go */
            uint32_t n = 0;
            for (int32_t st = 0; st < 128 && n < CHORD_NOTES; st++)
                if (rec_acc.w[st >> 5] >> (st & 31) & 1u) chords.note[chords.n][n++] = (int8_t)clampi(st + STEP_LO, -40, 40);
            chords.len[chords.n] = (uint8_t)n;
            chords.n++;
            rec_acc = (stepset_t){{0}};
            char *p = put_str(msg, "CHORD ");
            p = put_num(p, chords.n, 0);
            p = put_str(p, ": ");
            chord_name(p, chords.note[chords.n - 1u], chords.len[chords.n - 1u]);
            say(msg);
            if (chords.n == CHORDS_MAX) { rec_on = 0; say("16 CHORDS: RECORDED"); }
        }

        midi_poll(0);
        day_poll(now);
        sound_publish();
        notes_update();
        midi_gen_out(now);

        /* ---- the transport runs itself: a key with a generator on starts it, silence stops it again */
        int input = !ss_empty(&published[HL]) || !ss_empty(&published[HR]) || in_n[HL] || in_n[HR];
        if (input || chords_playing) quiet_since = now;
        if (input && !clk_run && !clk_ext() && !chords_playing) { clock_start(); auto_run = 1; }
        if (auto_run && clk_run && now - quiet_since > 2500u) { clock_stop(); auto_run = 0; }
        if (message && now - message_at > 1500u) message = 0;

        /* ---- LEDs: the keys held; the scale's notes glow. On GRID the keys are its steps */
        for (uint32_t k = 0; k < 27u; k++) {
            if (page == P_GRID) {
                uint8_t on = k < 16u && (pat.grid_on >> k & 1u), ac = k < 16u && (pat.grid_acc >> k & 1u);
                fm1_led_key(KEY_LED(k), ac || (int32_t)k == l_pos);
                fm1_led_key_glow(KEY_LED(k), on);
                continue;
            }
            int32_t n = lowest_note() + (int32_t)k, pc = n % 12;
            fm1_led_key(KEY_LED(k), keys >> k & 1u);
            fm1_led_key_glow(KEY_LED(k), scale_contains((uint8_t)pc) && (page != P_GLO || pc == (int32_t)set.key));
        }
        static uint32_t beat_seen, beat_t;
        if (clk_ui_beat != beat_seen) { beat_seen = clk_ui_beat; beat_t = now; }
        int grp = group_of(page);
        fm1_led_key(BTN_PLAY, clk_run && now - beat_t > 90u);
        fm1_led_key_glow(BTN_PLAY, chords.n != 0);
        fm1_led_key(BTN_REC, rec_on && (now / 300u) % 2u == 0);
        fm1_led_key(BTN_SEL, hold_on);
        fm1_led_key(BTN_OCT_UP, kbd_oct > 0);
        fm1_led_key(BTN_OCT_DOWN, kbd_oct < 0);
        for (int g2 = 0; g2 < 8; g2++) fm1_led_key(groups[g2].button, grp == g2);
        fm1_led_key_glow(BTN_ARP, pat.logic_on || pat.dream_on);
        fm1_led_key_glow(BTN_LFO, pat.s[HL].lfo_on || pat.s[HR].lfo_on);
        fm1_led_key_glow(BTN_SEQ, chords.n != 0);
        fm1_led_key_glow(BTN_HOME, pat.day != 0);
        fm1_led_key(BTN_SAVE, message && message == msg && now - message_at < 1500u && preset >= FACTORY);

        /* ---- the screen: only what changed */
        if (drawn_page == 0xFF && now - boot_started < BOOT_LOGO_MS && !b && !keys) continue;
        idle_ok = 1;
        uint8_t whole = page != drawn_page;
        if (whole) {
            lcd_fill(0, 0, 240, 240, C_BG);
            ui_divider(40, C_RULE);
            ui_divider(211, C_RULE);
            drawn_page = page;
            drawn_footer = drawn_line = title_state = ~0u;
            for (int i = 0; i < 4; i++) drawn_rows[i].label = 0;
#if !BOARD_SMK37
            battery_drawn = UINT8_MAX - 1u;
#endif
        }
        char tb[40];
        const char *title = page_title(page, tb);
        uint32_t ts = 2166136261u;
        for (const char *c = title; *c; c++) ts = (ts ^ (uint8_t)*c) * 16777619u;
        ts ^= (uint32_t)page << 24 ^ (uint32_t)title_colour(page) << 8;
        if (ts != title_state) {
            lcd_fill(UI_LEFT, 10, UI_WIDTH - UI_BATTERY_WIDTH - 4u, 26, C_BG);
            ui_text(UI_LEFT, 13, UI_WIDTH - UI_BATTERY_WIDTH - 30u, &UI_LARGE, title, title_colour(page), 0);
            cv_begin(24, 6, C_BG);                /* which page of the button: a dot each */
            const group_t *gp = &groups[grp];
            for (uint32_t i = 0; i < gp->count; i++) {
                int32_t x = 24 - (int32_t)(gp->count - i) * 6;
                cv_rect(x, 1, 4, 4, page == gp->first + i ? title_colour(page) : C_RULE);
            }
            cv_blit(UI_LEFT + UI_WIDTH - UI_BATTERY_WIDTH - 28u, 20);
            title_state = ts;
        }
        uint32_t ls = line_state() ^ (now / 60u);
        if (ls != drawn_line) { draw_line(); drawn_line = ls; }
        uint32_t ps = (uint32_t)page;
        {   /* the picture: on a change of what it shows, and (moving pictures) at most 20 times a second */
            const uint8_t *pb = (const uint8_t *)&pat;
            for (uint32_t i = 0; i < sizeof pat; i++) ps = (ps ^ pb[i]) * 16777619u;
            ps ^= set.key * 7919u ^ set.scale * 104729u ^ (uint32_t)chords.n * 31u ^ (uint32_t)rec_on << 30;
            for (uint32_t i = 0; i < chords.n; i++) ps = (ps ^ (uint32_t)chords.note[i][0] ^ (uint32_t)chords.len[i] << 8) * 16777619u;
        }
        if (whole || ps != drawn_pic || (page_animated(page) && now - drawn_pic_at >= 50u)) {
            draw_picture(page);
            drawn_pic = ps;
            drawn_pic_at = now;
        }
        row_t rows[4];
        page_rows(page, rows);
        for (int i = 0; i < 4; i++) {
            const char *dl = drawn_rows[i].label;
            int same = dl && rows[i].colour == drawn_rows[i].colour;
            if (same) { const char *x = dl, *y = rows[i].label; while (*x && *x == *y) { x++; y++; } same = *x == *y; }
            if (same) { const char *x = drawn_rows[i].value, *y = rows[i].value; while (*x && *x == *y) { x++; y++; } same = *x == *y; }
            if (same) continue;
            ui_row((uint32_t)i, rows[i].label, rows[i].value, rows[i].colour);
            drawn_rows[i] = rows[i];
        }
        const char *ft;
        uint16_t fc;
        footer_text(page, &ft, &fc);
        uint32_t fs = (uint32_t)(uintptr_t)message ^ message_at * 31u ^ (uint32_t)(uintptr_t)ft ^ fc;
        if (fs != drawn_footer) {
            if (message) ui_footer(message, C_KEY); else ui_footer(ft, fc);
            drawn_footer = fs;
        }
#if !BOARD_SMK37
        uint8_t battery_level = read_battery_level(now);
        if (battery_drawn != battery_level) { draw_battery(battery_level); battery_drawn = battery_level; }
#endif
        idle_ok = 0;
    }
}

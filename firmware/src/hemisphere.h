/* SPDX-License-Identifier: GPL-3.0-only */
/* HEMISPHERE's two minds: everything here runs in the audio interrupt (or is set up for it by the main loop).
 *
 * You play one thing. Two hemispheres hear it, and each makes of it what it is:
 *
 *   LEFT   the one that counts. A mono voice (LOGIC, FM, PULSE, SYNC: precise, digital, made for a bassline) and
 *          LOGIC, its generator: the notes you hold become data, and a rule turns them into a line on the grid
 *          (SORT, BOUNCE, COUNT in binary, EUCLID, PRIMES, FIBONACCI, GRAY code, RULE 30, RULE 90, THUE-MORSE).
 *   RIGHT  the one that dreams. Four voices (WASH, GLASS, HAZE, BLOOM: soft, wide, alive) and DREAM, its generator:
 *          it improvises around the same notes (DREAM a melody, CHORDS, ANSWER the left in its silences, MIRROR the
 *          left upside down), it forgets or remembers (MEMORY), it is never quite on time (RUBATO).
 *   THE BRIDGE (the corpus callosum) is what passes between them: the left's notes DUCK the right; the left's accents
 *          SPARK the right into an answer; the right's swells make the left GLOW (its filter opens); the left LEARNS
 *          the right's notes. BRIDGE 0 is a split brain: two minds that no longer hear each other.
 *   THE DAY  a slow cycle in bars: by day the left leads, at night the left sleeps (it thins out) and the right
 *          dreams more, louder, deeper in the hall.
 *   THE BODY each hemisphere sounds on the other side (as a brain moves the opposite hand): LATERAL.
 *
 * Every number is an integer (no FPU): pitches in 1/256 semitone (Q8), levels in Q15, envelopes in Q24. The control
 * rate is a block of 16 frames. */
#include "hemisphere_tables.h"

#define SUB 16u
#define Q15 32767
#define ENV_ONE (1 << 24)
#define RV 4u                                   /* the right's voices */
#define HL 0
#define HR 1

static inline int32_t mul15(int32_t a, int32_t b) { return (int32_t)(((int64_t)a * b) >> 15); }
static inline int32_t clampi(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }
static uint32_t rnd_next(uint32_t *s) { *s ^= *s << 13; *s ^= *s >> 17; *s ^= *s << 5; return *s; }
static inline int32_t sinq(uint32_t ph)         /* 2^32 a cycle -> -32767..32767 */
{
    uint32_t i = ph >> 22, f = (ph >> 6) & 0xFFFFu;
    int32_t a = sine1k[i], b = sine1k[i + 1u];
    return a + (((b - a) * (int32_t)f) >> 16);
}
static inline int32_t wsin(uint32_t ph) { return wt_sine[ph >> 21]; }

static uint32_t pitch_inc(int32_t p)            /* a pitch (Q8 semitones, MIDI) -> the phase step a frame */
{
    p = clampi(p, 0, 132 * 256);
    uint32_t oct = (uint32_t)p / 3072u, r = (uint32_t)p - oct * 3072u, i = r >> 2, f = r & 3u;
    uint32_t a = exp2_q30[i], ratio = a + (((exp2_q30[i + 1u] - a) * f) >> 2);
    return (uint32_t)(((uint64_t)INC_NOTE0 * ratio) >> 30) << oct;
}

/* ------------------------------------------------------------------------------------------------ the names */
enum { EL_LOGIC, EL_FM, EL_PULSE, EL_SYNC, ENG_L };
enum { ER_WASH, ER_GLASS, ER_HAZE, ER_BLOOM, ENG_R };
#define ENGINES 4u
static const char *const engine_names[2][ENGINES] = {{"LOGIC", "FM", "PULSE", "SYNC"}, {"WASH", "GLASS", "HAZE", "BLOOM"}};
static const char *const timbre_names[2][ENGINES] = {{"RATIO", "RATIO", "WIDTH", "SYNC"}, {"DETUNE", "RATIO", "WARMTH", "BRIGHT"}};
static const char *const mod_names[2][ENGINES] = {{"GATE", "INDEX", "SUB", "SWEEP"}, {"SPREAD", "INDEX", "AIR", "BLOOM"}};
static const char *const engine_blurb[2][ENGINES] = {
    {"TWO PHASES, ONE LOGIC GATE", "TWO SINES, WHOLE RATIOS", "A SQUARE AND ITS SHADOW", "A SAW THAT RESTARTS"},
    {"FIVE SAWS, A CHORUS OF THEM", "A BELL THAT IS NOT IN TUNE", "A SINE THAT FEEDS ON ITSELF", "SIX PARTIALS, BREATHING"}};
/* LOGIC's and FM's ratios (whole numbers and simple fractions: the left counts); GLASS's are not (the right is not) */
#define L_RATIOS 10u
static const uint16_t l_ratio_q8[L_RATIOS] = {128, 256, 384, 512, 341, 320, 427, 448, 768, 1024};
static const char *const l_ratio_names[L_RATIOS] = {"1/2", "1", "3/2", "2", "4/3", "5/4", "5/3", "7/4", "3", "4"};
#define FM_RATIOS 9u
static const uint16_t fm_ratio_q8[FM_RATIOS] = {128, 256, 512, 768, 1024, 1280, 1536, 1792, 2048};
static const char *const fm_ratio_names[FM_RATIOS] = {"1/2", "1", "2", "3", "4", "5", "6", "7", "8"};
#define G_RATIOS 8u
static const uint16_t g_ratio_q8[G_RATIOS] = {362, 512, 707, 896, 1075, 1382, 1825, 804};
static const char *const g_ratio_names[G_RATIOS] = {"1.41", "2.00", "2.76", "3.50", "4.20", "5.40", "7.13", "PI"};

/* LOGIC's rules (the left's generator) */
enum { LM_SORT, LM_DOWN, LM_BOUNCE, LM_COUNT, LM_EUCLID, LM_PRIME, LM_FIBO, LM_GRAY, LM_RULE30, LM_RULE90, LM_THUE, METHODS };
static const char *const method_names[METHODS] = {"SORT", "DESCEND", "BOUNCE", "COUNT", "EUCLID", "PRIMES", "FIBONACCI",
                                                  "GRAY CODE", "RULE 30", "RULE 90", "THUE-MORSE"};
static const char *const method_blurb[METHODS] = {
    "LOW TO HIGH, IN ORDER", "HIGH TO LOW", "UP, THEN BACK DOWN", "THE STEP IN BINARY: ITS ONES",
    "HITS SPREAD AS EVENLY AS CAN BE", "ONLY ON PRIME STEPS", "1 1 2 3 5 8 13 ...", "BINARY WHERE ONE BIT TURNS",
    "A CELL AUTOMATON: CHAOS", "A CELL AUTOMATON: SIERPINSKI", "THE FAIREST SEQUENCE"};
/* DREAM's moods (the right's generator) */
enum { DM_DREAM, DM_CHORDS, DM_ANSWER, DM_MIRROR, DMODES };
static const char *const dmode_names[DMODES] = {"DREAM", "CHORDS", "ANSWER", "MIRROR"};
static const char *const dmode_blurb[DMODES] = {"A MELODY OF ITS OWN", "THE NOTES AS CHANGING CHORDS",
                                                "SPEAKS WHEN THE LEFT IS SILENT", "THE LEFT, UPSIDE DOWN"};
/* a step's length in ticks (24 a quarter) */
#define RATES 10u
static const uint8_t rate_ticks[RATES] = {3, 4, 6, 8, 12, 16, 24, 32, 48, 96};
static const char *const rate_names[RATES] = {"1/32", "1/16 T", "1/16", "1/8 T", "1/8", "1/4 T", "1/4", "1/2 T", "1/2", "1 BAR"};
/* the right's clock against the left's: the same, faster, slower, a polyrhythm, or a phase that slides (Reich) */
#define RCLOCKS 10u
static const uint32_t rclock_q16[RCLOCKS] = {65536, 131072, 32768, 98304, 43691, 87381, 49152, 81920, 66191, 64881};
static const char *const rclock_names[RCLOCKS] = {"SAME", "TWICE", "HALF", "3 : 2", "2 : 3", "4 : 3", "3 : 4", "5 : 4",
                                                  "PHASE +", "PHASE -"};
enum { SL_OFF, SL_ACCENT, SL_UP, SL_ALL, SLIDES };
static const char *const slide_names[SLIDES] = {"OFF", "ACCENTS", "UPWARDS", "LEGATO"};
enum { LT_CUTOFF, LT_PITCH, LT_TIMBRE, LT_MOD, LT_PAN, LT_LEVEL, LFO_TARGETS };
static const char *const lfo_target_names[LFO_TARGETS] = {"CUTOFF", "PITCH", "TIMBRE", "MOD", "PAN", "LEVEL"};
enum { LS_SINE, LS_TRI, LS_RAMP, LS_SAW, LS_SQUARE, LS_SH, LS_DRIFT, LFO_SHAPES };
static const char *const lfo_shape_names[LFO_SHAPES] = {"SINE", "TRIANGLE", "RAMP UP", "RAMP DOWN", "SQUARE", "S + H", "DRIFT"};
#define LFO_SYNCS 9u                            /* tempo-synced LFO: a cycle in ticks */
static const uint16_t lfo_sync_ticks[LFO_SYNCS] = {6, 12, 24, 48, 96, 192, 384, 768, 1536};
static const char *const lfo_sync_names[LFO_SYNCS] = {"1/16", "1/8", "1/4", "1/2", "1 BAR", "2 BARS", "4 BARS", "8 BARS", "16 BARS"};

/* ------------------------------------------------------------------------------------------- the sound patch
 * All of it is a byte (int8 or uint8): presets are small, and a check of every byte keeps a bad one out. */
typedef struct {                                /* one hemisphere's voice */
    uint8_t engine, timbre, mod, cutoff;        /* EDIT */
    uint8_t reso, drive, level;                 /* EDIT 2 */
    int8_t octave;                              /* EDIT 2: -3 .. +3 */
    uint8_t attack, decay, sustain, release;    /* ENV */
    uint8_t fenv, fdecay, glide, keytrack;      /* ENV 3 (filter), glide (EDIT 2), key tracking */
    uint8_t lfo_target, lfo_rate, lfo_depth, lfo_shape;   /* LFO */
    uint8_t lfo_on, echo_send, hall_send, pad;  /* LFO on; FX 2 */
} side_t;

typedef struct {
    side_t s[2];
    /* LOGIC (ARP 1, 2) */
    uint8_t logic_on, method, l_rate, l_length;
    uint8_t l_range, l_hits, l_rotate, l_gate;
    uint8_t l_accent, l_slide, swing, pad1;
    /* DREAM (ARP 3, 4) */
    uint8_t dream_on, dmode, density, wander;
    uint8_t memory, r_rate, phrase, rubato;
    uint8_t r_len, r_clock, pad2, pad3;
    /* HOME: the brain, the bridge, the day */
    uint8_t dominance, bridge, lateral, day;
    uint8_t duck, spark, glow, learn;
    /* LFO 3: the two LFOs together */
    uint8_t lfo_mirror, lfo_sync, night, pad5;   /* (night: the sun by hand, when DAY is OFF) */
    /* FX */
    uint8_t echo, echo_time, hall, size;
    uint8_t feedback, chorus, drive, damp;
    /* SEQ 2: the left's grid */
    uint16_t grid_on, grid_acc;
} patch_t;
static patch_t pat;

/* ------------------------------------------------------------------------- what the main loop publishes */
typedef struct {                                /* one hemisphere, worked out from the patch (dinghy.c: sound_publish) */
    int32_t atk, dec, sus, rel, fdec;           /* envelope steps and falls (Q24 per block) */
    int32_t cutoff_q8, fenv_q8, q14, keytrack;  /* the filter: base (Q8 note), env sweep (Q8), damping (Q14), Q8 */
    int32_t timbre, mod, level, drive;          /* Q15, Q15, Q15, Q8 */
    int32_t octave_q8, glide_blocks;
    uint32_t lfo_inc;                           /* a frame */
    int32_t lfo_depth;                          /* Q15 */
    uint32_t lfo_target, lfo_shape, lfo_on, engine;
} sidep_t;
static volatile sidep_t sp[2];
static volatile int32_t gain_q15[2] = {Q15, Q15};   /* DOMINANCE and the day */
static volatile int32_t lateral_q15;
static volatile int32_t night_q15;              /* 0 day .. 32767 deep night */
static volatile int32_t bridge_q15[4];          /* DUCK, SPARK, GLOW, LEARN, each x BRIDGE */
static volatile int32_t bend_q8;
static volatile uint32_t lfo_sync_frames[2];    /* 0: free; else a cycle's frames (tempo-synced) */
static volatile uint32_t tick_frames = 919;     /* frames a tick at the tempo now */

/* the notes each hemisphere hears (steps of the scale, low to high): written by the main loop as Nautilus does:
 * the count to 0, the list, the count */
#define LIST_MAX 16u
static int16_t in_list[2][LIST_MAX];
static volatile uint32_t in_n[2];

/* the chord sequence (SEQ 1): the ISR walks it on the transport */
#define CHORDS_MAX 16u
#define CHORD_NOTES 6u
#define CHORD_REST 0x7F
typedef struct { int8_t note[CHORDS_MAX][CHORD_NOTES]; uint8_t len[CHORDS_MAX]; uint8_t n, rate, pad[2]; } chords_t;
static chords_t chords;
static volatile uint32_t chords_playing;        /* PLAY: the sequence feeds both minds */
static const uint16_t chord_ticks[] = {24, 48, 96, 192, 384};
static const char *const chord_rate_names[] = {"1/4", "1/2", "1 BAR", "2 BARS", "4 BARS"};
#define CHORD_RATES (sizeof chord_ticks / sizeof chord_ticks[0])
static volatile int32_t chord_now = -1;          /* the chord sounding (the screen) */

/* note events from the main loop (the keys played straight, when a hemisphere's generator is off) */
enum { EV_ON, EV_OFF, EV_ALL_OFF };
typedef struct { uint8_t type, side, id, pad; int16_t step; int16_t vel; } note_ev_t;
#define EV_N 64u
static note_ev_t ev_q[EV_N];
static volatile uint32_t ev_w, ev_r;

/* the ISR tells the main loop (MIDI out, the screen) */
#define MO_N 32u
typedef struct { uint8_t side, note, vel, pad; uint16_t gate_ms; } mo_ev_t;
static mo_ev_t mo_q[MO_N];
static volatile uint32_t mo_w;
static volatile uint32_t fiber_lr, fiber_rl;     /* messages that crossed the bridge, each way */
static volatile int32_t l_pos = -1;              /* the left's step in its cycle (-1: not playing) */
static volatile uint32_t l_hits_mask, l_acc_mask, l_cycle_hits;   /* this cycle's hits so far, accents */
static volatile int32_t l_last_step = -999, r_last_step = -999;
static volatile uint32_t l_hit_count, r_hit_count;
#define SPARKS 8u
static volatile int16_t spark_step[SPARKS];      /* the right's last notes (the screen's sparks) */
static volatile uint32_t spark_at[SPARKS], spark_w;
static volatile uint32_t isr_frames;
static volatile int32_t r_slot = -1;             /* the dream's place in its phrase */

/* ------------------------------------------------------------------------------------------------ a voice */
enum { ST_OFF, ST_ATTACK, ST_DECAY, ST_RELEASE };
typedef struct {
    int32_t pitch, target, gstep;               /* Q8 (MIDI note): where it is, where it goes, how far a block */
    uint32_t ph[6], aux[6];                     /* oscillators' phases; a second set (sync, chorus, drift) */
    int32_t env, env_prev, fenv, menv;          /* Q24; filter env Q15; GLASS's index env Q15 */
    int32_t lp, bp;                             /* the filter's state */
    int32_t vel, gate;                          /* Q15; frames until it lets go (0: held) */
    int32_t fb, wob;                            /* HAZE: feedback memory; wow */
    int32_t amp[6];                             /* BLOOM: each partial's level, wandering */
    uint32_t seed, age;
    int32_t step;                               /* the note (a step of the scale) */
    uint8_t stage, id, side, slot;
    int32_t level_now;                          /* (the screen) Q15 */
} voice_t;
static voice_t lvc;                             /* the left: one voice */
static voice_t rvc[RV];                         /* the right: four */
static uint32_t age_now;

static int32_t step_pitch(int side, int32_t step)   /* a step -> the pitch, the hemisphere's octave in it (Q8) */
{
    return scale_step_pitch(step) + sp[side].octave_q8;
}

static void voice_start(voice_t *v, int side, uint8_t id, int32_t step, int32_t vel, int32_t glide_blocks, int legato)
{
    int sounding = v->stage != ST_OFF && v->env > ENV_ONE / 64;
    v->id = id;
    v->side = (uint8_t)side;
    v->step = step;
    v->vel = vel;
    v->gate = 0;
    v->age = ++age_now;
    v->target = step_pitch(side, step);
    if (sounding && glide_blocks > 1) {
        v->gstep = (v->target - v->pitch) / glide_blocks;
        if (!v->gstep) v->gstep = v->target > v->pitch ? 1 : -1;
    } else { v->pitch = v->target; v->gstep = 0; }
    if (legato && sounding) return;             /* (a slide: the envelope goes on) */
    v->stage = ST_ATTACK;                       /* from where it is: a voice still sounding is never cut */
    v->fenv = Q15;
    v->menv = Q15;
    if (!sounding) { v->lp = v->bp = 0; v->fb = 0; }
}

static voice_t *rvoice_pick(void)               /* a free one; or the oldest let go; or the oldest */
{
    voice_t *best = &rvc[0];
    uint32_t oldest = ~0u;
    for (uint32_t i = 0; i < RV; i++) if (rvc[i].stage == ST_OFF) return &rvc[i];
    for (uint32_t i = 0; i < RV; i++) if (rvc[i].stage == ST_RELEASE && rvc[i].age < oldest) { oldest = rvc[i].age; best = &rvc[i]; }
    if (oldest != ~0u) return best;
    for (uint32_t i = 0; i < RV; i++) if (rvc[i].age < oldest) { oldest = rvc[i].age; best = &rvc[i]; }
    return best;
}

/* ---------------------------------------------------------------------- the bridge's reflexes */
static int32_t duck_env;                        /* Q15: how far the right is ducked now */
static uint32_t bridge_rnd = 0x9E3779B9u;
static int chance(int32_t q15) { return q15 > 0 && (int32_t)(rnd_next(&bridge_rnd) & 0x7FFFu) < q15; }

static void mo_push(int side, int32_t step, int32_t vel, uint32_t gate_frames)
{
    uint32_t w = mo_w;
    mo_ev_t *m = &mo_q[w % MO_N];
    m->side = (uint8_t)side;
    m->note = (uint8_t)clampi((step_pitch(side, step) + 128) >> 8, 0, 127);
    m->vel = (uint8_t)clampi(vel >> 8, 1, 127);
    m->gate_ms = (uint16_t)clampi((int32_t)(gate_frames * 10u / 441u), 10, 8000);
    mo_w = w + 1u;
}

static void dream_step(int forced);
static void play_left(int32_t step, int32_t vel, uint32_t gate_frames, int slide, int accent, uint8_t id)
{
    voice_start(&lvc, HL, id, step, vel, slide ? sp[HL].glide_blocks + 6 : sp[HL].glide_blocks, slide);
    lvc.gate = (int32_t)gate_frames;
    l_last_step = step;
    l_hit_count++;
    if (gate_frames) mo_push(HL, step, vel, gate_frames);
    if (bridge_q15[0]) { int32_t d = bridge_q15[0]; if (d > duck_env) duck_env = d; fiber_lr++; }   /* DUCK */
    if (accent && chance(bridge_q15[1])) { dream_step(1); fiber_lr++; }                            /* SPARK */
}

static void play_right(int32_t step, int32_t vel, uint32_t gate_frames, uint8_t id)
{
    voice_t *v = rvoice_pick();
    voice_start(v, HR, id, step, vel, sp[HR].glide_blocks, 0);
    v->gate = (int32_t)gate_frames;
    r_last_step = step;
    r_hit_count++;
    uint32_t w = spark_w;
    spark_step[w % SPARKS] = (int16_t)step;
    spark_at[w % SPARKS] = isr_frames;
    spark_w = w + 1u;
    if (gate_frames) mo_push(HR, step, vel, gate_frames);
}

/* -------------------------------------------------------------------------- the scheduler (swing, rubato)
 * A note can wait a little before it sounds: the left's swung 16ths, the right's rubato. */
#define PEND_N 24u
typedef struct { int32_t wait; int16_t step; int16_t vel; uint32_t gate; uint8_t side, flags, used, pad; } pend_t;
static pend_t pend[PEND_N];
#define PF_SLIDE 1u
#define PF_ACCENT 2u

static int32_t gen_ofs;                         /* the frame in this audio block where the tick falls (0 elsewhere) */
static void schedule(int side, int32_t wait, int32_t step, int32_t vel, uint32_t gate, uint8_t flags)
{
    wait += gen_ofs;
    if (wait <= 0) {
        if (side == HL) play_left(step, vel, gate, flags & PF_SLIDE, flags & PF_ACCENT, 0xFF);
        else play_right(step, vel, gate, 0xFF);
        return;
    }
    for (uint32_t i = 0; i < PEND_N; i++)
        if (!pend[i].used) {
            pend[i] = (pend_t){wait, (int16_t)step, (int16_t)vel, gate, (uint8_t)side, flags, 1, 0};
            return;
        }
}

static void pend_block(uint32_t n)
{
    for (uint32_t i = 0; i < PEND_N; i++) {
        if (!pend[i].used) continue;
        pend[i].wait -= (int32_t)n;
        if (pend[i].wait > 0) continue;
        pend[i].used = 0;
        gen_ofs = 0;
        schedule(pend[i].side, 0, pend[i].step, pend[i].vel, pend[i].gate, pend[i].flags);
    }
}

/* ---------------------------------------------------------------------- the notes each one hears now
 * The keys (the main loop's list) and the chord the sequence is on, merged, low to high. */
static int32_t hrd[2][LIST_MAX + CHORD_NOTES];
static uint32_t hrd_n[2];
static int32_t scale_size(void) { return scale_now.size ? scale_now.size : 1; }

static void hear(void)
{
    for (int s = 0; s < 2; s++) {
        uint32_t n = 0, kn = in_n[s];
        if (kn > LIST_MAX) kn = LIST_MAX;
        for (uint32_t i = 0; i < kn; i++) hrd[s][n++] = in_list[s][i];
        int32_t c = chord_now;
        if (chords_playing && c >= 0 && c < (int32_t)chords.n)
            for (uint32_t i = 0; i < chords.len[c] && i < CHORD_NOTES; i++) {
                int32_t st = chords.note[c][i], dup = 0;
                if (st == CHORD_REST) continue;
                for (uint32_t j = 0; j < n; j++) if (hrd[s][j] == st) dup = 1;
                if (!dup) hrd[s][n++] = st;
            }
        for (uint32_t i = 1; i < n; i++) {      /* (a handful: an insertion sort) */
            int32_t x = hrd[s][i];
            uint32_t j = i;
            while (j && hrd[s][j - 1u] > x) { hrd[s][j] = hrd[s][j - 1u]; j--; }
            hrd[s][j] = x;
        }
        hrd_n[s] = n;
    }
}

/* ------------------------------------------------------------------------------ LOGIC: the left counts */
static uint32_t l_step;                         /* steps since the left began */
static uint16_t ca_row = 1u << 7;               /* RULE 30 / 90: the row of cells */

static int is_prime(uint32_t n) { if (n < 2u) return 0; for (uint32_t d = 2; d * d <= n; d++) if (n % d == 0u) return 0; return 1; }
static uint32_t popcount(uint32_t x) { uint32_t c = 0; while (x) { c += x & 1u; x >>= 1; } return c; }
static uint32_t fib_mod(uint32_t i, uint32_t m) { uint32_t a = 0, b = 1; i %= 120u; while (i--) { uint32_t t = (a + b) % m; a = b; b = t; } return a; }

static void ca_evolve(uint32_t len, uint32_t rule)
{
    uint32_t row = ca_row, next = 0;
    for (uint32_t i = 0; i < len; i++) {
        uint32_t l = row >> ((i + len - 1u) % len) & 1u, c = row >> i & 1u, r = row >> ((i + 1u) % len) & 1u;
        next |= (rule >> (l << 2 | c << 1 | r) & 1u) << i;
    }
    if (!next) next = 1u << (len / 2u);         /* (a row that died: a new seed) */
    ca_row = (uint16_t)next;
}

/* LOGIC's step: a hit or a rest, the note's index in the list (octaves above it: RANGE), an accent */
static int logic_rule(uint32_t pos, uint32_t len, uint32_t N, uint32_t *idx, int *acc)
{
    uint32_t hits = pat.l_hits ? pat.l_hits : 1u;
    *acc = pos == 0u;
    switch (pat.method) {
    case LM_DOWN: *idx = N - 1u - pos % N; return 1;
    case LM_BOUNCE: { uint32_t p = N > 1u ? 2u * N - 2u : 1u, k = pos % p; *idx = k < N ? k : p - k; return 1; }
    case LM_COUNT: *idx = popcount(l_step) % N; *acc = (l_step & (l_step - 1u)) == 0u; return 1;
    case LM_EUCLID: {
        if (hits > len) hits = len;
        uint32_t hit = (pos * hits) % len < hits;
        uint32_t k = (pos * hits) / len;        /* (the hits so far) */
        *idx = k % N;
        *acc = pos == 0u;
        return (int)hit;
    }
    case LM_PRIME: *idx = pos % N; *acc = pos == 0u || pos == 2u; return pos == 0u || is_prime(pos);
    case LM_FIBO: { uint32_t f = fib_mod(pos, N); *idx = f; *acc = f == 0u; return 1; }
    case LM_GRAY: *idx = (pos ^ pos >> 1) % N; *acc = pos == 0u; return 1;
    case LM_RULE30: case LM_RULE90: {
        if (pos == 0u) ca_evolve(len, pat.method == LM_RULE30 ? 30u : 90u);
        uint32_t c = ca_row >> pos & 1u, nb = (ca_row >> ((pos + 1u) % len) & 1u) + (ca_row >> ((pos + len - 1u) % len) & 1u);
        *idx = (pos + nb * 2u) % N;
        *acc = nb == 2u;
        return (int)c;
    }
    case LM_THUE: { uint32_t t = popcount(l_step) & 1u; *idx = popcount(l_step >> 1) % N; *acc = !t && (l_step & 1u) == 0u; return !t || (l_step & 3u) == 1u; }
    default: *idx = pos % N; return 1;
    }
}

static void logic_step(uint32_t tick_in_step0)
{
    uint32_t n = hrd_n[HL];
    (void)tick_in_step0;
    if (!n) { l_pos = -1; return; }
    uint32_t len = clampi(pat.l_length, 1, 16), N = n * (uint32_t)clampi(pat.l_range, 1, 4);
    uint32_t pos = (l_step + pat.l_rotate) % len;
    if (pos == 0u) { l_hits_mask = 0; l_acc_mask = 0; l_cycle_hits = 0; }
    uint32_t idx = 0;
    int acc = 0, hit = logic_rule(pos, len, N, &idx, &acc);
    uint32_t g = pos % 16u;
    if (!(pat.grid_on >> g & 1u)) hit = 0;      /* the grid (SEQ 2) can silence a step, or */
    if (pat.grid_acc >> g & 1u) acc = 1;        /* accent it */
    if (hit && !acc && night_q15 && chance(night_q15 * 2 / 5)) hit = 0;   /* at night the left falls asleep */
    l_pos = (int32_t)pos;
    uint32_t div = rate_ticks[pat.l_rate % RATES];
    uint32_t step_frames = div * tick_frames;
    if (hit) {
        int32_t st = hrd[HL][idx % n] + (int32_t)(idx / n) * scale_size();
        if (r_last_step != -999 && chance(bridge_q15[3])) { st = r_last_step - scale_size(); fiber_rl++; }   /* LEARN */
        int32_t vel = acc ? Q15 : Q15 - (int32_t)pat.l_accent * 220;
        int slide = 0;
        switch (pat.l_slide) {
        case SL_ACCENT: slide = acc; break;
        case SL_UP: slide = l_last_step != -999 && st > l_last_step; break;
        case SL_ALL: slide = 1; break;
        default: break;
        }
        uint32_t gate = step_frames * pat.l_gate / 100u;
        if (slide || pat.l_gate >= 100u) gate = step_frames + 64u;   /* (a slide's note lasts into the next) */
        if (gate < 200u) gate = 200u;
        int32_t wait = 0;
        if ((l_step & 1u) && div <= 6u) wait = (int32_t)(step_frames * pat.swing / 200u);   /* SWING: the off 16ths late */
        schedule(HL, wait, st, vel, gate, (uint8_t)((slide ? PF_SLIDE : 0u) | (acc ? PF_ACCENT : 0u)));
        l_hits_mask |= 1u << pos;
        if (acc) l_acc_mask |= 1u << pos;
        l_cycle_hits++;
    }
    l_step++;
}

/* --------------------------------------------------------------------------- DREAM: the right dreams */
#define PHRASE_MAX 16u
#define D_REST (-999)
static int32_t phrase_mem[PHRASE_MAX][4];        /* what the dream played on each step of its phrase (up to 4: CHORDS) */
static uint8_t phrase_cnt[PHRASE_MAX], phrase_ok[PHRASE_MAX];
static uint32_t r_step, dream_rnd = 0xC0FFEEu;
static int32_t r_prev = -999;
static uint32_t l_hit_at_step;                  /* the left's count of hits when this dream step began (ANSWER) */

static int32_t dream_melody(int32_t from)
{
    uint32_t n = hrd_n[HR];
    int32_t sz = scale_size(), lo = hrd[HR][0], hi = hrd[HR][n - 1u], c = (lo + hi) / 2;
    if (from == -999) from = c;
    uint32_t r = rnd_next(&dream_rnd);
    int32_t note;
    if ((int32_t)(r % 100u) >= pat.wander) {    /* a chord tone near the last note */
        int32_t best[3] = {c, c, c}, bd[3] = {999, 999, 999};
        for (uint32_t i = 0; i < n; i++)
            for (int32_t o = -1; o <= 2; o++) {
                int32_t t = hrd[HR][i] + o * sz, d = t - from;
                d = d < 0 ? -d : d;
                if (t == from) d += 3;          /* (rather move) */
                for (int k = 0; k < 3; k++) if (d < bd[k]) {
                    for (int m = 2; m > k; m--) { bd[m] = bd[m - 1]; best[m] = best[m - 1]; }
                    bd[k] = d; best[k] = t;
                    break;
                }
            }
        note = best[(r >> 8) % 3u];
    } else {                                    /* the scale: a step, or a leap the more it WANDERs */
        int32_t leap = 1 + (int32_t)((r >> 8) % (uint32_t)(1 + pat.wander / 25));
        int32_t dir = from > c + sz ? -1 : from < c - sz ? 1 : (r >> 16 & 1u) ? 1 : -1;
        note = from + dir * leap;
    }
    return clampi(note, c - sz, c + 2 * sz);
}

static void dream_play(int32_t *notes, uint32_t k, uint32_t gate, int32_t vel)
{
    int32_t wait = 0;
    uint32_t rmax = (uint32_t)pat.rubato * 44u;   /* RUBATO: up to ~100 ms late */
    for (uint32_t i = 0; i < k; i++) {
        if (rmax) wait = (int32_t)(rnd_next(&dream_rnd) % rmax);
        int32_t v = vel - (int32_t)(rnd_next(&dream_rnd) % (uint32_t)(1 + pat.rubato * 60));
        schedule(HR, wait, notes[i], clampi(v, 4000, Q15), gate, 0);
    }
}

static void dream_step(int forced)
{
    uint32_t n = hrd_n[HR];
    if (!n || !pat.dream_on) { r_slot = -1; return; }
    uint32_t len = clampi(pat.phrase, 1, PHRASE_MAX), slot = r_step % len;
    r_slot = (int32_t)slot;
    uint32_t div = rate_ticks[pat.r_rate % RATES];
    uint32_t gate = div * tick_frames * pat.r_len / 50u;   /* R LENGTH: 0 .. 4 steps (50: one) */
    if (gate < 400u) gate = 400u;
    int32_t notes[4];
    uint32_t k = 0;
    int listen_only = 0;
    if (pat.dmode == DM_ANSWER && !forced && l_hit_count != l_hit_at_step) listen_only = 1;   /* the left spoke: listen */
    l_hit_at_step = l_hit_count;
    int32_t keep = pat.memory >= 100u ? 32768 : (int32_t)pat.memory * 328;
    if (!forced && phrase_ok[slot] && chance(keep)) {   /* MEMORY: deja vu, the phrase again */
        k = phrase_cnt[slot];
        for (uint32_t i = 0; i < k; i++) notes[i] = phrase_mem[slot][i];
    } else {
        int32_t dens = (int32_t)pat.density * 328 + mul15(night_q15, 9800);   /* (at night it dreams more) */
        if (forced || (!listen_only && chance(dens))) {
            switch (pat.dmode) {
            case DM_CHORDS: {
                uint32_t rot = rnd_next(&dream_rnd) % n, m = n < 4u ? n : 4u;
                int32_t sz = scale_size();
                for (uint32_t i = 0; i < m; i++) {
                    uint32_t j = (i + rot) % n;
                    notes[k++] = hrd[HR][j] + ((i + rot) >= n ? sz : 0) + (chance((int32_t)pat.wander * 200) ? sz : 0);
                }
                break;
            }
            case DM_MIRROR:
                if (l_last_step != -999) { notes[k++] = hrd[HR][0] + hrd[HR][n - 1u] - l_last_step + scale_size(); fiber_lr++; }
                else notes[k++] = dream_melody(r_prev);
                break;
            case DM_ANSWER:
                notes[k++] = dream_melody(r_prev == -999 && l_last_step != -999 ? l_last_step + scale_size() : r_prev);
                break;
            default: notes[k++] = dream_melody(r_prev); break;
            }
        }
        if (!forced && pat.memory) {            /* (remembered, rests too: the rhythm is the phrase's) */
            phrase_cnt[slot] = (uint8_t)k;
            for (uint32_t i = 0; i < k; i++) phrase_mem[slot][i] = notes[i];
            phrase_ok[slot] = 1;
        }
    }
    if (!forced) r_step++;
    if (!k) return;
    if (pat.dmode != DM_CHORDS) r_prev = notes[k - 1u];
    if (pat.dmode == DM_CHORDS) gate = div * tick_frames * (pat.r_len + 50u) / 50u;   /* (chords: longer) */
    dream_play(notes, k, gate, Q15 - 2000);
}

static void phrase_forget(void) { for (uint32_t i = 0; i < PHRASE_MAX; i++) phrase_ok[i] = 0; }

/* --------------------------------------------------------------------------------- the transport's ticks */
static uint32_t r_acc, r_tick, chord_tick;
static volatile uint32_t gen_restart;
static int32_t chord_was = -2;

static void chord_direct(void)                  /* a generator that is off: the chord plays straight (a bass, a pad) */
{
    int32_t c = chords_playing && clk_run ? chord_now : -1;   /* (stopped: the chord lets go) */
    if (c == chord_was) return;
    chord_was = c;
    for (uint32_t i = 0; i < RV; i++) if (rvc[i].id == 0xFE && rvc[i].stage != ST_OFF) rvc[i].stage = ST_RELEASE;
    if (lvc.id == 0xFE && lvc.stage != ST_OFF) lvc.stage = ST_RELEASE;
    if (c < 0 || !chords_playing || chords.len[c] == 0u) return;
    int32_t lo = 999;
    for (uint32_t i = 0; i < chords.len[c]; i++) if (chords.note[c][i] != CHORD_REST && chords.note[c][i] < lo) lo = chords.note[c][i];
    if (lo == 999) return;
    if (!pat.logic_on) play_left(lo, Q15, 0, 0, 1, 0xFE);
    if (!pat.dream_on)
        for (uint32_t i = 0; i < chords.len[c] && i < RV; i++)
            if (chords.note[c][i] != CHORD_REST) play_right(chords.note[c][i], Q15 - 3000, 0, 0xFE);
}

static void gen_tick(uint32_t tick)
{
    if (gen_restart) {
        gen_restart = 0;
        l_step = 0; r_step = 0; r_acc = 0; r_tick = 0; chord_tick = 0; ca_row = 1u << 7;
    }
    if (tick == 0u) { l_step = 0; r_step = 0; r_acc = 0; r_tick = 0; chord_tick = 0; }
    /* the chord sequence: a chord every RATE */
    if (chords_playing && chords.n) {
        uint32_t per = chord_ticks[chords.rate % CHORD_RATES];
        chord_now = (int32_t)((chord_tick / per) % chords.n);
        chord_tick++;
    } else chord_now = -1;
    hear();
    if (pat.logic_on && tick % rate_ticks[pat.l_rate % RATES] == 0u) logic_step(0);
    if (!pat.logic_on || !hrd_n[HL]) l_pos = -1;
    /* the right's clock: the left's ticks x its ratio */
    r_acc += rclock_q16[pat.r_clock % RCLOCKS];
    while (r_acc >= 65536u) {
        r_acc -= 65536u;
        if (pat.dream_on && r_tick % rate_ticks[pat.r_rate % RATES] == 0u) dream_step(0);
        r_tick++;
    }
}

/* ------------------------------------------------------------------------------------------------- the LFOs */
static uint32_t lfo_ph[2], lfo_rnd = 0xBADC0DEu;
static int32_t lfo_sh[2], lfo_dr[2], lfo_dr_to[2];
static int32_t lfo_out[2];                      /* -32767 .. 32767 (the screen reads it too) */

static int32_t lfo_shape_value(uint32_t shape, uint32_t ph, int s)
{
    switch (shape) {
    case LS_TRI: { int32_t t = (int32_t)(ph >> 16); return t < 32768 ? t * 2 - 32767 : (65535 - t) * 2 - 32767; }
    case LS_RAMP: return (int32_t)(ph >> 16) - 32768;
    case LS_SAW: return 32767 - (int32_t)(ph >> 16);
    case LS_SQUARE: return ph < 0x80000000u ? 32767 : -32767;
    case LS_SH: return lfo_sh[s];
    case LS_DRIFT: return lfo_dr[s] + mul15(lfo_dr_to[s] - lfo_dr[s], (int32_t)(ph >> 17));
    default: return sinq(ph);
    }
}

static void lfo_block(uint32_t n)
{
    for (int s = 0; s < 2; s++) {
        uint32_t inc = sp[s].lfo_inc, sf = lfo_sync_frames[s];
        if (sf) inc = 0xFFFFFFFFu / sf;
        if (s == HR && pat.lfo_mirror) { lfo_ph[HR] = lfo_ph[HL]; }
        else {
            uint32_t prev = lfo_ph[s];
            lfo_ph[s] += inc * n;
            if (lfo_ph[s] < prev) {
                lfo_sh[s] = (int32_t)(rnd_next(&lfo_rnd) & 0xFFFFu) - 32768;
                lfo_dr[s] = lfo_dr_to[s];
                lfo_dr_to[s] = (int32_t)(rnd_next(&lfo_rnd) & 0xFFFFu) - 32768;
            }
        }
        int32_t v = lfo_shape_value(sp[s].lfo_shape, lfo_ph[s], s);
        if (s == HR && pat.lfo_mirror) v = -lfo_out[HL];   /* MIRROR: the left's, upside down */
        lfo_out[s] = v;
    }
}

static int32_t lfo_amt(int s, uint32_t target)  /* the LFO's push on a target, Q15 (-1 .. 1 x depth) */
{
    if (!sp[s].lfo_on || sp[s].lfo_target != target) return 0;
    return mul15(lfo_out[s], sp[s].lfo_depth);
}

/* ---------------------------------------------------------------------------------------------- the render */
static inline int32_t soft(int32_t u)           /* a soft ceiling: Q15 in (to +-2.0) -> out to +-1.33, smooth */
{
    if ((uint32_t)(u + 12000) < 24000u) return u;   /* (near zero it is a straight line: no work) */
    u = clampi(u, -65534, 65534);
    int32_t u3 = (((u * (u >> 2)) >> 13) * (u >> 2)) >> 13;   /* u^3 / 2^30 (in Q15 units) */
    return u - u3 / 12;
}

/* a saw with its corners smoothed (PolyBLEP): no aliasing whistle up high. inv: 2^32 / (inc >> 16), per block */
static inline int32_t blep_saw(uint32_t ph, uint32_t inc, uint32_t inv)
{
    int32_t s = (int32_t)(ph >> 16) - 32768;
    if (ph < inc) {                             /* just after the wrap */
        int32_t x = (int32_t)(((ph >> 16) * inv) >> 16);   /* Q16 0..1 */
        x = clampi(x, 0, 65535) >> 1;           /* Q15 */
        s -= (x + x - mul15(x, x) - 32767);
    } else if (ph > ~inc) {                     /* just before it */
        int32_t x = -(int32_t)((((~ph) >> 16) * inv) >> 16);
        x = clampi(x, -65535, 0) >> 1;
        s -= (mul15(x, x) + x + x + 32767);
    }
    return s;
}
static inline uint32_t blep_inv(uint32_t inc) { uint32_t d = inc >> 16; return d ? 0xFFFFFFFFu / d : 0xFFFFFFFFu; }

static uint32_t noise_seed = 0x6E6F6973u;
static inline int32_t noise(void) { noise_seed = noise_seed * 1664525u + 1013904223u; return (int32_t)(noise_seed >> 16) - 32768; }

static int32_t vb[SUB], vbr[SUB];               /* one voice's block: mono (vb), or stereo (vb, vbr) */

/* the engines: one voice, n frames, into vb (and vbr: returns 1 when stereo) */
static int engine_left(voice_t *v, uint32_t inc, int32_t timbre, int32_t mod, uint32_t n)
{
    switch (sp[HL].engine) {
    case EL_FM: {                               /* the carrier, and a modulator at a whole ratio */
        uint32_t r = fm_ratio_q8[(uint32_t)timbre * FM_RATIOS >> 15 < FM_RATIOS ? (uint32_t)timbre * FM_RATIOS >> 15 : FM_RATIOS - 1u];
        uint32_t minc = (uint32_t)(((uint64_t)inc * r) >> 8);
        int32_t idx = mul15(mod, 8192 + mul15(v->fenv, 24575));   /* the index falls with the filter's envelope */
        uint32_t pc = v->ph[0], pm = v->ph[1];
        for (uint32_t f = 0; f < n; f++) {
            pc += inc; pm += minc;
            int32_t m = wsin(pm);
            vb[f] = wsin(pc + (uint32_t)(m * idx >> 2) * 16u);   /* (up to ~5 radians) */
        }
        v->ph[0] = pc; v->ph[1] = pm;
        return 0;
    }
    case EL_PULSE: {                            /* a pulse (two saws) and a square an octave down */
        uint32_t inv = blep_inv(inc), inv2 = blep_inv(inc >> 1);
        uint32_t off = 0x80000000u + (uint32_t)timbre * 58000u;   /* WIDTH 50 % .. 94 % */
        int32_t sub = mod;
        uint32_t p = v->ph[0], q = v->ph[1];
        for (uint32_t f = 0; f < n; f++) {
            p += inc; q += inc >> 1;
            int32_t a = blep_saw(p, inc, inv) - blep_saw(p + off, inc, inv);
            int32_t sq = blep_saw(q, inc >> 1, inv2) - blep_saw(q + 0x80000000u, inc >> 1, inv2);
            vb[f] = (a >> 1) + mul15(sq >> 1, sub);
        }
        v->ph[0] = p; v->ph[1] = q;
        return 0;
    }
    case EL_SYNC: {                             /* a saw that restarts with a master: SYNC, swept by the envelope */
        int32_t amt = timbre + mul15(mod, v->fenv);
        uint32_t sinc = inc + (uint32_t)(((uint64_t)inc * (uint32_t)amt * 6u) >> 15);
        uint32_t pm = v->ph[0], ps = v->ph[1];
        for (uint32_t f = 0; f < n; f++) {
            uint32_t was = pm;
            pm += inc;
            ps += sinc;
            if (pm < was) ps = (uint32_t)(((uint64_t)sinc * (pm / (inc >> 8 ? inc >> 8 : 1u))) >> 8);   /* (the restart, in time) */
            vb[f] = ((int32_t)(ps >> 16) - 32768) * 3 / 4;
        }
        v->ph[0] = pm; v->ph[1] = ps;
        return 0;
    }
    default: {                                  /* LOGIC: two phases, and a gate between their bits */
        uint32_t ri = (uint32_t)timbre * L_RATIOS >> 15;
        uint32_t inc2 = (uint32_t)(((uint64_t)inc * l_ratio_q8[ri < L_RATIOS ? ri : L_RATIOS - 1u]) >> 8);
        int32_t g = clampi(mod, 0, 32767) * 3, op = g >> 15, fr = g & 32767;
        uint32_t a = v->ph[0], b = v->ph[1];
        for (uint32_t f = 0; f < n; f++) {
            a += inc; b += inc2;
            uint32_t x = a >> 16, y = b >> 16, o1, o2;
            switch (op) {
            case 0: o1 = x ^ y; o2 = x & y; break;       /* XOR -> AND */
            case 1: o1 = x & y; o2 = x | y; break;       /* AND -> OR */
            default: o1 = x | y; o2 = (x + y) & 0xFFFFu; break;   /* OR -> SUM */
            }
            int32_t s1 = (int32_t)o1 - 32768, s2 = (int32_t)o2 - 32768;
            vb[f] = (s1 + mul15(s2 - s1, fr)) * 3 / 4;
        }
        v->ph[0] = a; v->ph[1] = b;
        return 0;
    }
    }
}

static int engine_right(voice_t *v, uint32_t inc, int32_t timbre, int32_t mod, uint32_t n)
{
    switch (sp[HR].engine) {
    case ER_GLASS: {                            /* FM with a ratio that is no harmonic: a bell, a glass */
        uint32_t gi = (uint32_t)timbre * G_RATIOS >> 15;
        uint32_t minc = (uint32_t)(((uint64_t)inc * g_ratio_q8[gi < G_RATIOS ? gi : G_RATIOS - 1u]) >> 8);
        int32_t idx = mul15(mod, 6000 + mul15(v->menv, 26767));
        uint32_t pc = v->ph[0], pm = v->ph[1], p2 = v->ph[2];
        for (uint32_t f = 0; f < n; f++) {
            pc += inc; pm += minc; p2 += inc + (inc >> 9);   /* (a second carrier, a beat apart) */
            int32_t m = wsin(pm);
            uint32_t o = (uint32_t)(m * idx >> 2) * 12u;
            vb[f] = (wsin(pc + o) * 5 + wsin(p2 + o) * 3) >> 3;
        }
        v->ph[0] = pc; v->ph[1] = pm; v->ph[2] = p2;
        return 0;
    }
    case ER_HAZE: {                             /* a sine fed back into itself (WARMTH), with wow and breath (AIR) */
        int32_t fbk = timbre >> 1, air = mod;
        uint32_t p = v->ph[0];
        int32_t y = v->fb;
        uint32_t winc = inc + (uint32_t)((int64_t)(int32_t)inc * v->wob >> 19);
        for (uint32_t f = 0; f < n; f++) {
            p += winc;
            y = (wsin(p + (uint32_t)(y * fbk >> 1) * 4u) + y) >> 1;
            int32_t br = mul15(noise(), air >> 2);
            vb[f] = mul15(y, 32767 - (air >> 3)) + mul15(br, 32767 - (y > 0 ? y : -y) / 2);
        }
        v->ph[0] = p; v->fb = y;
        return 0;
    }
    case ER_BLOOM: {                            /* six partials whose levels breathe, each on its own */
        uint32_t p[6];
        int32_t a[6], live = 0;
        for (uint32_t k = 0; k < 6u; k++) {
            uint32_t ik = inc * (k + 1u);
            if (ik / (k + 1u) != inc || ik > 0x60000000u) { a[k] = 0; continue; }   /* (above ~16 kHz: none) */
            int32_t tilt = 32767 - (int32_t)k * (5200 - mul15(timbre, 4600));   /* BRIGHT: the upper ones louder */
            a[k] = mul15(clampi(tilt, 1500, 32767), v->amp[k]) / 3;
            p[k] = v->ph[k];
            live = (int32_t)k + 1;
        }
        for (uint32_t f = 0; f < n; f++) {
            int32_t s = 0;
            for (int32_t k = 0; k < live; k++) { p[k] += inc * (uint32_t)(k + 1); s += mul15(wsin(p[k]), a[k]); }
            vb[f] = s;
        }
        for (int32_t k = 0; k < live; k++) v->ph[k] = p[k];
        for (uint32_t k = 0; k < 6u; k++) {     /* each partial wanders toward a new level (BLOOM: how far, how fast) */
            v->seed = v->seed * 1664525u + 1013904223u;
            int32_t want = 32767 - mul15((int32_t)(v->seed >> 17), mod);
            v->amp[k] += (want - v->amp[k]) >> (6 - (mod >> 13));
        }
        return 0;
    }
    default: {                                  /* WASH: five saws, detuned around the note, spread across */
        static const int8_t det[5] = {0, -2, 2, -1, 1};
        uint32_t inv = blep_inv(inc);
        int32_t d = mul15(timbre, 280) + 6;     /* DETUNE: a few cents .. ~ +-1 semitone at the edges */
        int32_t side = 12000 + mul15(mod, 20767), centre = 32767 - mul15(mod, 14000);
        int32_t gc = centre >> 5, gs = side >> 5, gq = side >> 7;   /* (Q10: 32-bit products) */
        uint32_t p0 = v->ph[0];
        for (uint32_t f = 0; f < n; f++) {      /* the centre saw, smoothed; it is the loudest */
            p0 += inc;
            int32_t s = (blep_saw(p0, inc, inv) >> 2) * gc >> 10;
            vb[f] = vbr[f] = s;
        }
        v->ph[0] = p0;
        for (uint32_t k = 1; k < 5u; k++) {     /* the four around it: plain saws (their buzz is the chorus anyway) */
            uint32_t ik = (uint32_t)((int64_t)inc + (((int64_t)inc * det[k] * d) >> 15));
            uint32_t p = v->ph[k];
            int32_t *near = (k & 1u) ? vb : vbr, *farb = (k & 1u) ? vbr : vb;
            for (uint32_t f = 0; f < n; f++) {
                p += ik;
                int32_t s = ((int32_t)(p >> 16) - 32768) >> 2;
                near[f] += s * gs >> 10;
                farb[f] += s * gq >> 10;
            }
            v->ph[k] = p;
        }
        return 1;
    }
    }
}

static int32_t glow_now;                        /* the right's swell, Q15 (GLOW opens the left with it) */

static void voice_render(voice_t *v, int s, int32_t *outl, int32_t *outr, uint32_t n)
{
    volatile sidep_t *P = &sp[s];
    /* ---- the envelopes (a block; drawn as a line across it) */
    v->env_prev = v->env;
    if (v->gate) {
        v->gate -= (int32_t)n;
        if (v->gate <= 0) { v->gate = 0; if (v->stage == ST_ATTACK || v->stage == ST_DECAY) v->stage = ST_RELEASE; }
    }
    switch (v->stage) {
    case ST_ATTACK:
        v->env += P->atk;
        if (v->env >= ENV_ONE) { v->env = ENV_ONE; v->stage = ST_DECAY; }
        break;
    case ST_DECAY: { int32_t su = P->sus; v->env = su + (int32_t)(((int64_t)(v->env - su) * P->dec) >> 24); break; }
    case ST_RELEASE:
        v->env = (int32_t)(((uint64_t)(uint32_t)v->env * (uint32_t)P->rel) >> 24);
        if (v->env < 300) { v->env = 0; v->stage = ST_OFF; }
        break;
    default: v->env = 0; break;
    }
    if (!v->env && !v->env_prev) { v->level_now = 0; return; }
    v->fenv = (int32_t)(((int64_t)v->fenv * P->fdec) >> 24);
    v->menv = (int32_t)(((int64_t)v->menv * P->fdec) >> 24);
    v->level_now = v->env >> 9;

    /* ---- the pitch: the glide, the bend, the LFO; HAZE's wow */
    if (v->gstep) {
        v->pitch += v->gstep;
        if ((v->gstep > 0 && v->pitch >= v->target) || (v->gstep < 0 && v->pitch <= v->target)) { v->pitch = v->target; v->gstep = 0; }
    }
    int32_t p = v->pitch + bend_q8 + (lfo_amt(s, LT_PITCH) * 2 * 256 >> 15);   /* (up to 2 semitones) */
    if (s == HR && P->engine == ER_HAZE) {
        v->seed = v->seed * 1664525u + 1013904223u;
        v->wob += (((int32_t)(v->seed >> 16) - 32768) - v->wob) >> 7;
        v->wob = mul15(v->wob, P->mod >> 1);
    }
    uint32_t inc = pitch_inc(p);
    int32_t timbre = clampi(P->timbre + lfo_amt(s, LT_TIMBRE), 0, 32767);
    int32_t mod = clampi(P->mod + lfo_amt(s, LT_MOD), 0, 32767);
    int stereo = s == HL ? engine_left(v, inc, timbre, mod, n) : engine_right(v, inc, timbre, mod, n);

    /* ---- the filter: a state-variable low-pass, twice a frame. CUTOFF + KEY + ENV + LFO (+ the bridge's GLOW) */
    int32_t cut = P->cutoff_q8 + ((p - 60 * 256) * P->keytrack >> 8) + mul15(v->fenv, P->fenv_q8) +
                  (lfo_amt(s, LT_CUTOFF) * 48 >> 7) * 2;   /* (the LFO: up to 3 octaves) */
    if (s == HL) cut += mul15(glow_now, bridge_q15[2]) * 48 >> 8;   /* GLOW: up to ~6 octaves brighter */
    cut = clampi(cut, 12 * 256, 135 * 256);
    uint32_t ci = (uint32_t)cut >> 8, cf = (uint32_t)cut & 255u;
    int32_t fq = svf_f[ci] + (((int32_t)svf_f[ci + 1u] - svf_f[ci]) * (int32_t)cf >> 8), q = P->q14;
    int32_t lp = v->lp, bp = v->bp, drv = P->drive, f4 = fq >> 2, q2 = q >> 1, passes = 2;
    if (fq <= 12000) { f4 = fq >> 1; passes = 1; }   /* (below ~3 kHz once a frame is as good: half the work) */
    if (!stereo) {
        for (uint32_t f = 0; f < n; f++) {
            int32_t in = soft(vb[f] * drv >> 8);
            for (int k = 0; k < passes; k++) {  /* (32-bit products: every term kept under 2^31) */
                int32_t hp = clampi(in - lp - (bp * q2 >> 13), -262143, 262143);
                bp = clampi(bp + (hp * f4 >> 13), -131071, 131071);
                lp = clampi(lp + (bp * f4 >> 13), -131071, 131071);
            }
            vb[f] = lp;
        }
    } else {                                    /* (WASH: the sum filtered, the difference kept as it was: cheap width) */
        for (uint32_t f = 0; f < n; f++) {
            int32_t m = (vb[f] + vbr[f]) >> 1, d = (vb[f] - vbr[f]) >> 1;
            int32_t in = soft(m * drv >> 8);
            for (int k = 0; k < passes; k++) {
                int32_t hp = clampi(in - lp - (bp * q2 >> 13), -262143, 262143);
                bp = clampi(bp + (hp * f4 >> 13), -131071, 131071);
                lp = clampi(lp + (bp * f4 >> 13), -131071, 131071);
            }
            int32_t dd = mul15(d, fq > 16000 ? 32767 : fq * 2);   /* (the sides darken with the cutoff too) */
            vb[f] = lp + dd;
            vbr[f] = lp - dd;
        }
    }
    v->lp = lp; v->bp = bp;

    /* ---- the level: the envelope, the velocity, LEVEL, the LFO's tremolo; the pan */
    int32_t trem = 32767 - ((mul15(lfo_amt(s, LT_LEVEL), 32767) + (sp[s].lfo_target == LT_LEVEL && sp[s].lfo_on ? sp[s].lfo_depth : 0)) >> 1);
    int32_t amp = mul15(mul15(v->vel, P->level), trem);
    int32_t e0 = v->env_prev >> 9, de = ((v->env >> 9) - e0) / (int32_t)n;
    int32_t e = mul15(amp, e0), dee = mul15(amp, de);
    int32_t pan = lfo_amt(s, LT_PAN);
    if (!stereo) {
        int32_t gl = clampi(23170 - pan * 2 / 3, 0, 32767), gr = clampi(23170 + pan * 2 / 3, 0, 32767);
        for (uint32_t f = 0; f < n; f++) {
            int32_t y = mul15(vb[f], e);
            outl[f] += mul15(y, gl);
            outr[f] += mul15(y, gr);
            e += dee;
        }
    } else {
        int32_t gl = clampi(26000 - pan * 2 / 3, 0, 32767), gr = clampi(26000 + pan * 2 / 3, 0, 32767);
        for (uint32_t f = 0; f < n; f++) {
            outl[f] += mul15(mul15(vb[f], e), gl);
            outr[f] += mul15(mul15(vbr[f], e), gr);
            e += dee;
        }
    }
}

/* --------------------------------------------------------------------------------- the main loop's events */
static void events_take(void)
{
    while (ev_r != ev_w) {
        note_ev_t e = ev_q[ev_r % EV_N];
        ev_r++;
        if (e.type == EV_ALL_OFF) {
            if (e.side != HR && lvc.stage != ST_OFF) lvc.stage = ST_RELEASE;
            if (e.side != HL) for (uint32_t i = 0; i < RV; i++) if (rvc[i].stage != ST_OFF) rvc[i].stage = ST_RELEASE;
            if (e.side == 2u) for (uint32_t i = 0; i < PEND_N; i++) pend[i].used = 0;
        } else if (e.type == EV_OFF) {
            if (e.side == HL) { if (lvc.id == e.id && (lvc.stage == ST_ATTACK || lvc.stage == ST_DECAY)) lvc.stage = ST_RELEASE; }
            else for (uint32_t i = 0; i < RV; i++)
                if (rvc[i].id == e.id && (rvc[i].stage == ST_ATTACK || rvc[i].stage == ST_DECAY)) rvc[i].stage = ST_RELEASE;
        } else if (e.side == HL) play_left(e.step, e.vel, 0, lvc.stage == ST_ATTACK || lvc.stage == ST_DECAY, 1, e.id);
        else play_right(e.step, e.vel, 0, e.id);
    }
}

/* ------------------------------------------------------------------------------------------- the block */
static int32_t hemi_l[2][SUB], hemi_r[2][SUB];  /* each hemisphere's stereo, before the mix (the FX send from it) */

static void voices_block(uint32_t b, uint32_t n)
{
    (void)b;
    pend_block(n);
    lfo_block(n);
    chord_direct();
    for (uint32_t i = 0; i < n; i++) hemi_l[0][i] = hemi_r[0][i] = hemi_l[1][i] = hemi_r[1][i] = 0;
    voice_render(&lvc, HL, hemi_l[HL], hemi_r[HL], n);
    int32_t sw = 0;
    for (uint32_t k = 0; k < RV; k++) { voice_render(&rvc[k], HR, hemi_l[HR], hemi_r[HR], n); sw += rvc[k].level_now; }
    glow_now += (clampi(sw, 0, 32767) - glow_now) >> 3;
    duck_env = (int32_t)(((int64_t)duck_env * 31500) >> 15);   /* (the duck comes back in ~150 ms) */
    isr_frames += n;
}

static void voices_init(void)
{
    lvc.seed = 0x13579BDFu;
    for (uint32_t k = 0; k < RV; k++) {
        rvc[k].seed = 0x2468ACE0u + k * 7919u;
        for (uint32_t i = 0; i < 6u; i++) { rvc[k].amp[i] = 32767; rvc[k].ph[i] = (k * 6u + i) * 0x2F1A3B4Cu; }
    }
}

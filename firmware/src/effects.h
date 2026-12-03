/* SPDX-License-Identifier: GPL-3.0-only */
/* HEMISPHERE's effects. Each hemisphere sends to the ECHO and to the HALL as much as its FX 2 says (at night the right
 * sends more to the hall); the right has a CHORUS of its own; DRIVE warms the whole at the end.
 *   out = drive( left + right(chorus) + echo + hall )
 * The echo and the hall are LOOPHEADS' (12-bit, as the old samplers: fx12.h, delay.h, hall.h); the chorus is new. */
#include "delay.h"
#include "hall.h"

#define CHO_N 1024u                             /* ~23 ms */
#ifdef DINGHY_HOST
static int16_t cho_ring[CHO_N];
#else
static int16_t cho_ring[CHO_N] __attribute__((section(".pool")));
#endif
static uint32_t cho_w, cho_ph;
static volatile int32_t chorus_q15, drive_q8 = 256;
static volatile int32_t send_q15[2][2];         /* [hemisphere][0 echo, 1 hall] */

static inline int32_t cho_tap(uint32_t d_q8)    /* a tap d (Q8 frames) back, between two samples */
{
    uint32_t d = d_q8 >> 8, fr = d_q8 & 255u, i = (cho_w - d) % CHO_N, j = (i + CHO_N - 1u) % CHO_N;
    int32_t a = cho_ring[i], b = cho_ring[j];
    return (a + ((b - a) * (int32_t)fr >> 8)) * 4;
}

/* the right's chorus, in place: two taps, 6 .. 14 ms, swaying in opposite directions */
static void chorus_block(int32_t *l, int32_t *r, uint32_t n)
{
    int32_t amt = chorus_q15;
    if (!amt) return;
    cho_ph += 30000u * n;                       /* ~0.3 Hz: the sway, once a block */
    int32_t m = sinq(cho_ph);
    uint32_t da = 440u * 256u + (uint32_t)((m * 176) >> 7);   /* 10 ms +- 4 ms (Q8 frames) */
    uint32_t db = 440u * 256u - (uint32_t)((m * 176) >> 7);
    for (uint32_t f = 0; f < n; f++) {
        cho_ring[cho_w % CHO_N] = (int16_t)clampi((l[f] + r[f]) >> 3, -32767, 32767);
        cho_w++;
        l[f] += (cho_tap(da) * amt) >> 15;
        r[f] += (cho_tap(db) * amt) >> 15;
    }
}

static void effects_mix(int32_t *out, uint32_t b, uint32_t n)
{
    static uint8_t delay_active, hall_active;
    if (b == 0u) { delay_active = delay_begin_block(); hall_active = hall_begin_block(); }
    chorus_block(hemi_l[HR], hemi_r[HR], n);
    int32_t gl = gain_q15[HL], gr = mul15(gain_q15[HR], 32767 - duck_env), lat = lateral_q15;
    int32_t far = 32767 - mul15(lat, 27000);     /* LATERAL: each one fades from its own side */
    int32_t se[2] = {send_q15[HL][0], send_q15[HR][0]}, sh[2] = {send_q15[HL][1], send_q15[HR][1]};
    sh[HR] = clampi(sh[HR] + mul15(night_q15, 12000), 0, 32767);   /* (night: the dream further into the hall) */
    int32_t drv = drive_q8, glf = mul15(gl, far), grf = mul15(gr, far);
    gl >>= 3; gr >>= 3; glf >>= 3; grf >>= 3;   /* (Q12: a 32-bit product is enough for the voices' range) */
    for (uint32_t f = 0; f < n; f++) {
        int32_t ll = (hemi_l[HL][f] * glf) >> 12, lr = (hemi_r[HL][f] * gl) >> 12;   /* the left: on the right */
        int32_t rl = (hemi_l[HR][f] * gr) >> 12, rr = (hemi_r[HR][f] * grf) >> 12;   /* the right: on the left */
        int32_t lm = (ll + lr) >> 1, rm = (rl + rr) >> 1;
        int32_t L = ll + rl, R = lr + rr;
        if (delay_active) {
            int32_t e = delay_render(((lm >> 2) * (se[HL] >> 3) + (rm >> 2) * (se[HR] >> 3)) >> 10) * delay_state.mix / FX12_GAIN_ONE;
            L += e; R += e;
        }
        if (hall_active) {
            int32_t hl = 0, hr = 0;
            hall_render(((lm >> 2) * (sh[HL] >> 3) + (rm >> 2) * (sh[HR] >> 3)) >> 10, &hl, &hr);
            L += hl * hall.mix / FX12_GAIN_ONE;
            R += hr * hall.mix / FX12_GAIN_ONE;
        }
        if (drv > 256) { L = soft(L * drv >> 8) * 3 / 4; R = soft(R * drv >> 8) * 3 / 4; }   /* DRIVE: warm, then level */
        out[2u * (b + f)] += L;
        out[2u * (b + f) + 1u] += R;
    }
}

/* pmpag10.c: stream version 10's Layer III granule (included by pmpal3c.c).

   A granule's values come first, then what the side information says about
   them, most of it then a small choice:

   1. the extent: nz1 (the values up to the last one above 1) and nz (up to
      the last one not 0), each a 10-bit tree;
   2. the values below nz, each line from its neighbours, the other channel
      and the granule before scaled by the change of the quantization step
      (the previous line's magnitude to the 4/3, times 2 to the step's
      change over 4, back to the 3/4): zero or not, the bit length as "at
      least 2^l", the bits below the top one, the sign;
   3. big_values (at least half of nz1, rounded up), the count1 quadruples
      (at least what reaches nz), region0 and region1, each region's table
      knowing the table that codes its values in the fewest bits, the count1
      table knowing the shorter one.

   Everything is integer arithmetic and the same on every platform. The C
   takes no memory: pmpacodec allocates the model (pmpac_g10_size bytes) and
   pmpac_g10_init fills it. */

#ifdef G10_COSTS
/* a tool's build: what each part costs, in bits, printed at exit */
#include <stdio.h>
#include <math.h>
static double G10C[16];
static double G10K[16];
static int G10P;
static const char *G10N[16] = {"extent", "zero", "zero count1", "length", "mantissa", "signs",
    "big values", "quads", "regions", "tables", "count1 table"};
__attribute__((destructor)) static void g10_report(void)
{
    double t = 0; int i;
    for (i = 0; i < 11; i++) t += G10C[i];
    for (i = 0; i < 11; i++) fprintf(stderr, "%-14s %12.0f B  %5.2f%%  %11.0f decisions\n", G10N[i], G10C[i] / 8, 100 * G10C[i] / (t > 0 ? t : 1), G10K[i]);
    fprintf(stderr, "%-14s %12.0f B\n", "granules", t / 8);
}
#define G10_PART(n) (G10P = (n))
#else
#define G10_PART(n) ((void)0)
#endif

/* the Huffman tables, from pmpahuff (pmpac_huff) */
static const uint8_t *HLEN;
static int32_t HOFF[32], HSIZE[32], HLIN[32];
static int32_t HC1[2];          /* count1 tables A and B: their offsets */

void pmpac_huff(const uint8_t *len, const int32_t *off, const int32_t *size, const int32_t *lin,
                int32_t c1a, int32_t c1b)
{
    int i;
    HLEN = len;
    for (i = 0; i < 32; i++) { HOFF[i] = off[i]; HSIZE[i] = size[i]; HLIN[i] = lin[i]; }
    HC1[0] = c1a; HC1[1] = c1b;
}

/* ---------- the prediction ---------- */

static uint32_t P43[4096];      /* x^(4/3) * 16, rounded down */

/* log2 in 256ths: LT[i] = round(256 log2(1 + i/256)), ET[i] = round(256
   (2^(i/256) - 1)) */
static const uint8_t LT[256] = {
    0, 1, 3, 4, 6, 7, 9, 10, 11, 13, 14, 16, 17, 18, 20, 21,
    22, 24, 25, 26, 28, 29, 30, 32, 33, 34, 36, 37, 38, 40, 41, 42,
    44, 45, 46, 47, 49, 50, 51, 52, 54, 55, 56, 57, 59, 60, 61, 62,
    63, 65, 66, 67, 68, 69, 71, 72, 73, 74, 75, 77, 78, 79, 80, 81,
    82, 84, 85, 86, 87, 88, 89, 90, 92, 93, 94, 95, 96, 97, 98, 99,
    100, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 116, 117,
    118, 119, 120, 121, 122, 123, 124, 125, 126, 127, 128, 129, 130, 131, 132, 133,
    134, 135, 136, 137, 138, 139, 140, 141, 142, 143, 144, 145, 146, 147, 148, 149,
    150, 151, 152, 153, 154, 155, 155, 156, 157, 158, 159, 160, 161, 162, 163, 164,
    165, 166, 167, 168, 169, 169, 170, 171, 172, 173, 174, 175, 176, 177, 178, 178,
    179, 180, 181, 182, 183, 184, 185, 185, 186, 187, 188, 189, 190, 191, 192, 192,
    193, 194, 195, 196, 197, 198, 198, 199, 200, 201, 202, 203, 203, 204, 205, 206,
    207, 208, 208, 209, 210, 211, 212, 212, 213, 214, 215, 216, 216, 217, 218, 219,
    220, 220, 221, 222, 223, 224, 224, 225, 226, 227, 228, 228, 229, 230, 231, 231,
    232, 233, 234, 234, 235, 236, 237, 238, 238, 239, 240, 241, 241, 242, 243, 244,
    244, 245, 246, 247, 247, 248, 249, 249, 250, 251, 252, 252, 253, 254, 255, 255
};
static const uint8_t ET[256] = {
    0, 1, 1, 2, 3, 3, 4, 5, 6, 6, 7, 8, 8, 9, 10, 11,
    11, 12, 13, 14, 14, 15, 16, 16, 17, 18, 19, 19, 20, 21, 22, 22,
    23, 24, 25, 25, 26, 27, 28, 29, 29, 30, 31, 32, 32, 33, 34, 35,
    36, 36, 37, 38, 39, 40, 40, 41, 42, 43, 44, 44, 45, 46, 47, 48,
    48, 49, 50, 51, 52, 53, 53, 54, 55, 56, 57, 58, 58, 59, 60, 61,
    62, 63, 64, 65, 65, 66, 67, 68, 69, 70, 71, 72, 72, 73, 74, 75,
    76, 77, 78, 79, 80, 81, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90,
    91, 92, 93, 94, 94, 95, 96, 97, 98, 99, 100, 101, 102, 103, 104, 105,
    106, 107, 108, 109, 110, 111, 112, 113, 114, 115, 116, 117, 118, 119, 120, 121,
    122, 123, 124, 125, 126, 127, 128, 129, 130, 131, 132, 133, 135, 136, 137, 138,
    139, 140, 141, 142, 143, 144, 145, 146, 147, 149, 150, 151, 152, 153, 154, 155,
    156, 157, 159, 160, 161, 162, 163, 164, 165, 166, 168, 169, 170, 171, 172, 173,
    175, 176, 177, 178, 179, 180, 182, 183, 184, 185, 186, 188, 189, 190, 191, 192,
    194, 195, 196, 197, 198, 200, 201, 202, 203, 205, 206, 207, 208, 210, 211, 212,
    214, 215, 216, 217, 219, 220, 221, 222, 224, 225, 226, 228, 229, 230, 232, 233,
    234, 236, 237, 238, 240, 241, 242, 244, 245, 246, 248, 249, 250, 252, 253, 255
};
static int32_t LGP43[4096];     /* lg256(P43[x]), 0 for x = 0 */

/* 256 log2(x), x >= 1 */
static int32_t lg256(uint64_t x)
{
    int32_t b = 63 - __builtin_clzll(x) - 7;      /* the top bit at 7 */
    uint64_t y = b >= 0 ? x >> b : x << -b;
    /* x = y 2^b, y in 128..255: log2 x = b + 7 + log2(y / 128) */
    return 256 * (b + 7) + LT[(y - 128) * 2];
}

/* the prediction's log: 256 log2(16 times the value) of a magnitude whose
   (4/3)-power times 16 has log l (256ths), d quarter steps smaller:
   log2(2 (m 2^(d/4))^(3/4)) */
static int32_t pred_lg(int32_t l, int32_t d)
{
    int32_t s;
    if (d < -40) d = -40; else if (d > 40) d = 40;
    s = 3 * (l + 64 * d) + 4 * 65536;
    return 256 + (s >> 2) - 65536;
}

/* two steps an octave, from such a log (m 0: 0) */
static int32_t pq_of(int32_t L, int32_t top)
{
    int32_t q = ((2 * L + 65536) >> 8) - 256;
    return q < 1 ? 1 : q > top ? top : q;
}

/* 16 times the value, from its log */
static uint32_t pr_of(int32_t L)
{
    uint32_t v;
    if (L < 0) return 0;
    if ((L >> 8) > 16) return 65535;
    v = ((256u + ET[L & 255]) << (L >> 8)) >> 8;
    return v > 65535 ? 65535 : v;
}

static void g10_tables(void)
{
    uint32_t x;
    for (x = 0; x < 4096; x++) {
        /* the cube root of x^4 * 4096 (below 2^60), by bisection */
        uint64_t t = (uint64_t)x * x * x * x * 4096, lo = 0, hi = (uint64_t)1 << 20;
        while (lo < hi) {
            uint64_t mid = (lo + hi + 1) >> 1;
            if (mid * mid * mid <= t) lo = mid; else hi = mid - 1;
        }
        P43[x] = (uint32_t)lo;
        LGP43[x] = x ? lg256(lo) : 0;
    }
}

/* ---------- the model ---------- */

#define G_CLS 6         /* long or short blocks; channel 0 or mono, channel 1, side */
#define G_PQ 24         /* the prediction: 2 log2 of 16 times it */
#define G_ND 29         /* the decisions of a value */
enum { D_Z, D_ZC, D_U1, D_M2 = D_U1 + 13, D_M3A, D_M3B0, D_M3B1, D_M4A, D_M4B0, D_M4B1, D_M4C, D_M5A, D_M5B0, D_M5B1, D_M5C0, D_M5C1, D_MR };
#define G_LIM 127
#define G_SLIM 255
#define G_RATE 6
#define G_INIT_W16 2800       /* 16384 is 1 */
#ifdef __SSE2__
#include <emmintrin.h>
#endif

typedef struct {
    counter_t c0[G_CLS][G_PQ][8][G_ND];
    counter_t c1[G_PQ][6][4][G_ND];
    counter_t c2[G_CLS][144][3][G_ND];
    counter_t c3[12][4][8][G_ND];
    counter_t c4[5][G_PQ][4][G_ND];
    counter_t c5[5][4][4][G_CLS][G_ND];
    counter_t c6[G_PQ][16][3][G_ND];
    counter_t c7[G_CLS][576][G_ND];
    counter_t c8[G_PQ][G_PQ][G_ND];
    counter_t c9[G_PQ][G_PQ][G_ND];
    counter_t c10[8][8][3][G_ND];
    counter_t c11[11][G_PQ][G_ND];       /* how far the end of the region is, the prediction */
    counter_t c12[16][18][G_ND];         /* the step above the granule's smallest, the line's 32 */
    counter_t s0[G_CLS][3][3][3][4];
    counter_t s1[576][3][3];
    counter_t s2[G_PQ][3][3][4];
    counter_t s3[G_CLS][9][3];
    counter_t s4[2][576][3][3];
    counter_t s5[G_PQ][3][3][3];
    counter_t s6[G_CLS][3][9][4];        /* the other channel's sign, whether the last two signs both had agreed with it */
    counter_t s7[3][9][4];               /* the granule before's sign, whether the last two agreed with theirs */
    counter_t e0[2][G_CLS][19][1024];
    counter_t e1[2][2][19][1024];
    counter_t e2[2][1 << 18];
    counter_t bvEq[G_CLS][2], bvT[512], qEq[G_CLS][2], qT[256];
    counter_t r0[23][16][16], r1[16][23][8];
    counter_t tEq[3][33][2], tT[33][32];
    counter_t c1Eq[3][2];
} g10c_t;

typedef struct {
    g10c_t c;
    int16_t w[G_PQ][G_ND][16];
    int16_t w2[G_CLS][8][G_ND][16];
    int16_t w3[36][4][G_ND][16];
    int32_t sw[G_CLS][4][10];
    int32_t sw2[72][3][10];
    int32_t ew[2][10][4];
    int32_t apm[G_CLS][8][G_ND][33];
    int32_t apm2[G_PQ][4][G_ND][33];     /* by the prediction and the line's 144 */
    /* by channel: the granule before's */
    int32_t ppv[2][576];
    int32_t st0[576];
    int32_t ppst[2][576];         /* and its steps */             /* channel 0's steps, this granule */          /* the granule before the one before */
    int32_t prevNz[2], prevNz1[2], prevR0[2], bvPrev[2], qPrev[2], tEqPrev[2], c1Prev[2];
} g10_t;

int32_t pmpac_g10_size(void) { return (int32_t)sizeof(g10_t); }

void pmpac_g10_init(g10_t *m)
{
    counter_t *c = (counter_t *)&m->c;
    size_t i, n = sizeof(m->c) / sizeof(counter_t);
    int32_t *w, j;
    /* everything to zero first (pmpacodec's memory is not) */
    {
        uint8_t *z = (uint8_t *)m;
        for (i = 0; i < sizeof(g10_t); i++) z[i] = 0;
    }
    for (i = 0; i < n; i++) { c[i].p = 32768; c[i].n = 0; c[i].pad = 0; }
    {
        int16_t *h = &m->w[0][0][0];
        for (i = 0; i < sizeof(m->w) / 2; i++) h[i] = G_INIT_W16;
        h = &m->w2[0][0][0][0];
        for (i = 0; i < sizeof(m->w2) / 2; i++) h[i] = G_INIT_W16;
        h = &m->w3[0][0][0][0];
        for (i = 0; i < sizeof(m->w3) / 2; i++) h[i] = G_INIT_W16;
    }
    w = &m->sw[0][0][0];
    for (i = 0; i < sizeof(m->sw) / 4; i++) w[i] = 16000;
    w = &m->sw2[0][0][0];
    for (i = 0; i < sizeof(m->sw2) / 4; i++) w[i] = 16000;
    w = &m->ew[0][0][0];
    for (i = 0; i < sizeof(m->ew) / 4; i++) w[i] = 22000;
    w = &m->apm[0][0][0][0];
    for (i = 0; i < sizeof(m->apm) / 4; i += 33)
        for (j = 0; j < 33; j++) w[i + j] = squash((j - 16) * 128) * 16;
    w = &m->apm2[0][0][0][0];
    for (i = 0; i < sizeof(m->apm2) / 4; i += 33)
        for (j = 0; j < 33; j++) w[i + j] = squash((j - 16) * 128) * 16;
    for (j = 0; j < 2; j++) {
        for (i = 0; i < 576; i++) m->ppv[j][i] = m->ppst[j][i] = 0;
        m->prevNz[j] = m->prevNz1[j] = m->prevR0[j] = 0;
        m->bvPrev[j] = m->qPrev[j] = m->tEqPrev[j] = m->c1Prev[j] = 0;
    }
}

/* what pmpacodec gives for a granule and channel; the fields from bigValues
   to count1Table are the encoder's input and the decoder's output */
typedef struct {
    int32_t *v;                     /* the 576 values */
    const int32_t *pv;              /* this channel's granule before */
    const int32_t *ov;              /* channel 0's values of this granule (channel 1), or NULL */
    const int32_t *steps, *prevStep;
    const int32_t *bounds;          /* 23: where each long band starts, and 576 */
    g10_t *m;
    int32_t ch, cls, winSwitch, r1fixed;
    int32_t bigValues, quads, table[3], region0, region1, count1Table;
    int32_t decoding;
    int32_t lite;                   /* version 11: the lighter model (g_dec11) */
    enc_t *enc;
    dec_t *dec;
} gran_t;

static int g_bit(gran_t *g, int bit, int32_t p)
{
#ifdef G10_COSTS
    if (!g->decoding) { int32_t q = p < 1 ? 1 : p > 65535 ? 65535 : p; G10C[G10P] -= log2(bit ? q / 65536.0 : 1 - q / 65536.0); G10K[G10P] += 1; }
#endif
    if (g->decoding) return dec_bit(g->dec, p);
    enc_bit(g->enc, bit, p);
    return bit;
}

/* one counter */
static int g_one(gran_t *g, int bit, counter_t *c, int lim)
{
    int r = g_bit(g, bit, c->p);
    counter_update(c, r, lim);
    return r;
}

/* n counters mixed by w (n + 1 weights) and, if not NULL, w2 (the two
   averaged), then the APM apm (33) if not NULL */
/* inlined into each caller, so that each n is a constant and its loops
   unroll (the signs: 8) */
#if defined(__GNUC__) || defined(__clang__)
__attribute__((always_inline)) inline
#endif
static int g_mix3(gran_t *g, int bit, counter_t **c, int n, int32_t *w, int32_t *w2, int32_t *w3, int32_t *apm)
{
    int32_t x[12], pr, pr1 = 0, pr2 = 0, pr3 = 0, d1, d2, d3 = 0, st, wt, idx = 0, pa, p, r, i;
    for (i = 0; i < n; i++) x[i] = T.stretch[c[i]->p >> 4];
    x[n] = 256;
    d1 = dot(x, w, n + 1);
    if (w3) {
        d2 = dot(x, w2, n + 1); d3 = dot(x, w3, n + 1);
        pr1 = squash(d1); pr2 = squash(d2); pr3 = squash(d3);
        pr = squash(((d1 + d2 + d3) * 21845) >> 16);
    } else if (w2) {
        d2 = dot(x, w2, n + 1);
        pr1 = squash(d1); pr2 = squash(d2);
        pr = squash((d1 + d2) >> 1);
    } else pr = squash(d1);
    if (apm) {
        st = T.stretch[pr] + 2048;
        wt = st & 127;
        idx = st >> 7;
        pa = (apm[idx] * (128 - wt) + apm[idx + 1] * wt) >> 11;
        if (wt >= 64) idx++;
        if (pa < 1) pa = 1; else if (pa > 4095) pa = 4095;
        p = (pr + 3 * pa) * 4;
    } else p = pr * 16;
    if (p < 1) p = 1; else if (p > 65535) p = 65535;
    r = g_bit(g, bit, p);
    if (w2) {
        train(x, w, n + 1, ((r << 12) - pr1) * G_RATE);
        train(x, w2, n + 1, ((r << 12) - pr2) * G_RATE);
        if (w3) train(x, w3, n + 1, ((r << 12) - pr3) * G_RATE);
    } else train(x, w, n + 1, ((r << 12) - pr) * G_RATE);
    if (apm) apm[idx] += ((r ? 65535 : 0) - apm[idx]) >> 7;
    for (i = 0; i < n; i++) counter_update(c[i], r, G_LIM);
    return r;
}

/* a value's decisions: 16 lanes of 16-bit inputs and weights (16384 is 1),
   three weight sets averaged, then the APM */
static int32_t dot16(const int16_t *x, const int16_t *w)
{
#ifdef __SSE2__
    /* pmaddwd: the same sum, as int32 addition wraps the same in any order */
    __m128i m = _mm_add_epi32(
        _mm_madd_epi16(_mm_loadu_si128((const __m128i *)x), _mm_loadu_si128((const __m128i *)w)),
        _mm_madd_epi16(_mm_loadu_si128((const __m128i *)(x + 8)), _mm_loadu_si128((const __m128i *)(w + 8))));
    m = _mm_add_epi32(m, _mm_shuffle_epi32(m, 0x4E));
    m = _mm_add_epi32(m, _mm_shuffle_epi32(m, 0xB1));
    return _mm_cvtsi128_si32(m) >> 14;
#else
    int32_t r = 0;
    int i;
    for (i = 0; i < 16; i++) r += x[i] * w[i];
    return r >> 14;
#endif
}

/* err fits 16 bits (4095 times G_RATE): each weight moves by x times err
   over 65536, rounded half up, saturated to 16 bits. With SSE2 the very
   same numbers: the product's high half plus the top bit of its low half. */
static void train16(const int16_t *x, int16_t *w, int32_t err)
{
#ifdef __SSE2__
    __m128i e = _mm_set1_epi16((int16_t)err), a, d;
    a = _mm_loadu_si128((const __m128i *)x);
    d = _mm_add_epi16(_mm_mulhi_epi16(a, e), _mm_srli_epi16(_mm_mullo_epi16(a, e), 15));
    _mm_storeu_si128((__m128i *)w, _mm_adds_epi16(_mm_loadu_si128((const __m128i *)w), d));
    a = _mm_loadu_si128((const __m128i *)(x + 8));
    d = _mm_add_epi16(_mm_mulhi_epi16(a, e), _mm_srli_epi16(_mm_mullo_epi16(a, e), 15));
    _mm_storeu_si128((__m128i *)(w + 8), _mm_adds_epi16(_mm_loadu_si128((const __m128i *)(w + 8)), d));
#else
    int i;
    for (i = 0; i < 16; i++) {
        int32_t v = w[i] + ((x[i] * err + 32768) >> 16);
        w[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
#endif
}

#if defined(__GNUC__) || defined(__clang__)
__attribute__((always_inline)) inline
#endif
static int g_mixv(gran_t *g, int bit, counter_t **c, int n, int16_t *w, int16_t *w2, int16_t *w3, int32_t *apm, int32_t *apm2)
{
    int16_t x[16];
    int32_t pr, pr1, pr2, pr3, d1, d2, d3, st, wt, idx, idx2, pa, pb, p, r, i;
    for (i = 0; i < n; i++) x[i] = T.stretch[c[i]->p >> 4];
    x[n] = 256;
    for (i = n + 1; i < 16; i++) x[i] = 0;
    d1 = dot16(x, w); d2 = dot16(x, w2); d3 = dot16(x, w3);
    pr1 = squash(d1); pr2 = squash(d2); pr3 = squash(d3);
    pr = squash(((d1 + d2 + d3) * 21845) >> 16);
    st = T.stretch[pr] + 2048;
    wt = st & 127;
    idx = st >> 7;
    pa = (apm[idx] * (128 - wt) + apm[idx + 1] * wt) >> 11;
    pb = (apm2[idx] * (128 - wt) + apm2[idx + 1] * wt) >> 11;
    if (wt >= 64) idx++;
    idx2 = idx;
    if (pa < 1) pa = 1; else if (pa > 4095) pa = 4095;
    if (pb < 1) pb = 1; else if (pb > 4095) pb = 4095;
    p = (2 * pr + 3 * pa + 3 * pb) * 2;
    if (p < 1) p = 1; else if (p > 65535) p = 65535;
    r = g_bit(g, bit, p);
    apm2[idx2] += ((r ? 65535 : 0) - apm2[idx2]) >> 7;
    train16(x, w, ((r << 12) - pr1) * G_RATE);
    train16(x, w2, ((r << 12) - pr2) * G_RATE);
    train16(x, w3, ((r << 12) - pr3) * G_RATE);
    apm[idx] += ((r ? 65535 : 0) - apm[idx]) >> 7;
    for (i = 0; i < n; i++) counter_update(c[i], r, G_LIM);
    return r;
}

static int g_mix(gran_t *g, int bit, counter_t **c, int n, int32_t *w, int32_t *apm)
{
    return g_mix3(g, bit, c, n, w, NULL, NULL, apm);
}

/* a number of nbits bits, most significant first, each by its node */
static int32_t g_tree(gran_t *g, counter_t *nodes, int nbits, int32_t v, int lim)
{
    int32_t node = 1;
    int b;
    for (b = nbits - 1; b >= 0; b--) node = node * 2 + g_one(g, (v >> b) & 1, &nodes[node], lim);
    return node - (1 << nbits);
}

/* the same with three trees mixed, w by bit; t2 hashed by `exact` */
static int32_t g_tree2(gran_t *g, counter_t *t0, counter_t *t1, counter_t *t2, int32_t exact,
                       int32_t (*w)[4], int nbits, int32_t v)
{
    int32_t node = 1;
    int b;
    counter_t *c[3];
    for (b = nbits - 1; b >= 0; b--) {
        c[0] = &t0[node]; c[1] = &t1[node]; c[2] = &t2[(exact * 1024 + node) & ((1 << 18) - 1)];
        node = node * 2 + g_mix(g, (v >> b) & 1, c, 3, w[b], NULL);
    }
    return node - (1 << nbits);
}

/* a line's contexts */
typedef struct {
    int32_t cls, pq, nq, oq, n1c, kpos, n1t, g1, ah, ratio, zr, dq, n2c, n1, k, po, p2, wb, wp, de, rs;
} lctx_t;

/* a line's counters, weights and APM, at decision 0: decision id is id
   places further on (the tables have the decision last, so that a line's
   decisions share cache lines) */
typedef struct {
    counter_t *c[13];
    int16_t *w1, *w2, *w3;
    int32_t *apm, *apm2;
} lbase_t;

/* lite (version 11): only the counters g_dec11 reads; the contexts of the
   others (g1, ah, oq, kpos, n1, de) are not even worked out */
static void g_base(g10_t *m, const lctx_t *x, lbase_t *b, int lite)
{
    b->c[0] = m->c.c0[x->cls][x->pq][x->nq];
    if (!lite) {
        b->c[1] = m->c.c1[x->pq][x->oq][x->n1c];
        b->c[2] = m->c.c2[x->cls][x->kpos][x->n1t];
        b->c[3] = m->c.c3[x->g1][x->ah][x->nq];
        b->c[6] = m->c.c6[x->pq][x->n1][x->oq > 2 ? 2 : x->oq];
        b->c[11] = m->c.c11[x->de][x->pq];
    }
    b->c[4] = m->c.c4[x->ratio][x->pq][x->zr];
    b->c[5] = m->c.c5[x->dq][x->n1c][x->n2c][x->cls];
    b->c[7] = m->c.c7[x->cls][x->k];
    b->c[8] = m->c.c8[x->po][x->pq];
    b->c[9] = m->c.c9[x->p2][x->pq];
    b->c[10] = m->c.c10[x->wb][x->wp][x->n1t];
    b->c[12] = m->c.c12[x->rs][x->k >> 5];
    b->w1 = m->w[x->pq][0];
    b->w2 = m->w2[x->cls][x->wb][0];
    b->w3 = m->w3[x->k >> 4][x->wp > 3 ? 3 : x->wp][0];
    b->apm = m->apm[x->cls][x->nq][0];
    b->apm2 = m->apm2[x->pq][x->k / 144][0];
}

static int g_dec10(gran_t *g, const lbase_t *b, int id, int bit)
{
    counter_t *c[13];
    int i;
    for (i = 0; i < 13; i++) c[i] = b->c[i] + id;
    return g_mixv(g, bit, c, 13, b->w1 + 16 * id, b->w2 + 16 * id, b->w3 + 16 * id, b->apm + 33 * id, b->apm2 + 33 * id);
}

/* version 11: seven of the thirteen counters (4, 5, 7, 8, 9, 10, 12; the
   other six were worth 0.11% of the Layer III set together), and the
   mantissa of a value of 16 and more (the decisions from D_M5A on) by
   counter 0 alone (its table's own places for those decisions) */
static int g_dec11(gran_t *g, const lbase_t *b, int id, int bit)
{
    counter_t *c[7];
    if (id >= D_M5A) {
        counter_t *q = b->c[0] + id;
        bit = g_bit(g, bit, q->p ? q->p : 1);
        counter_update(q, bit, G_LIM);
        return bit;
    }
    c[0] = b->c[4] + id; c[1] = b->c[5] + id; c[2] = b->c[7] + id; c[3] = b->c[8] + id;
    c[4] = b->c[9] + id; c[5] = b->c[10] + id; c[6] = b->c[12] + id;
    return g_mixv(g, bit, c, 7, b->w1 + 16 * id, b->w2 + 16 * id, b->w3 + 16 * id, b->apm + 33 * id, b->apm2 + 33 * id);
}

static int g_dec(gran_t *g, const lbase_t *b, int id, int bit)
{
    return g->lite ? g_dec11(g, b, id, bit) : g_dec10(g, b, id, bit);
}

/* the table that codes lines lo..hi-1 in the fewest bits (the lowest of
   equals), 32 for none, signs left out. The pairs are counted once, by
   their values capped at 15 (a pair's place in a table with linbits); a
   table that cannot code the largest value is skipped. */
static int best_table(const int32_t *v, int32_t lo, int32_t hi)
{
    uint16_t h[256];
    uint8_t cell[288];
    int32_t ncell = 0, esc = 0, maxv = 0, k, i, c, bc = 0, ax, ay;
    int t, best = 32;
    if (hi <= lo) return 32;
    for (i = 0; i < 256; i++) h[i] = 0;
    for (k = lo; k < hi; k += 2) {
        int e;
        ax = iabs(v[k]); ay = iabs(v[k + 1]);
        if (ax > maxv) maxv = ax;
        if (ay > maxv) maxv = ay;
        esc += (ax >= 15) + (ay >= 15);
        e = (ax > 15 ? 15 : ax) * 16 + (ay > 15 ? 15 : ay);
        if (!h[e]) cell[ncell++] = (uint8_t)e;
        h[e]++;
    }
    for (t = 0; t < 32; t++) {
        int32_t size = HSIZE[t], lin = HLIN[t], off = HOFF[t];
        if (off == -2) continue;
        if (off == -1) { if (maxv) continue; c = 0; }
        else if (lin > 0) {
            if (maxv - 15 >= (1 << lin)) continue;
            c = esc * lin;
            for (i = 0; i < ncell; i++) c += h[cell[i]] * HLEN[off + (cell[i] >> 4) * size + (cell[i] & 15)];
        } else {
            if (maxv >= size) continue;
            c = 0;
            for (i = 0; i < ncell; i++) c += h[cell[i]] * HLEN[off + (cell[i] >> 4) * size + (cell[i] & 15)];
        }
        if (best == 32 || c < bc) { best = t; bc = c; }
    }
    return best;
}

/* the count1 table that codes the quads from lo in the fewest bits */
static int best_count1(const int32_t *v, int32_t lo, int32_t quads)
{
    int32_t q, a, e, c[2] = {0, 0}, t;
    for (q = 0; q < quads; q++) {
        e = 0;
        for (a = 0; a < 4; a++) {
            int32_t k = lo + 4 * q + a, x = k < 576 ? iabs(v[k]) : 0;
            e = e * 2 + (x > 0);
        }
        for (t = 0; t < 2; t++) c[t] += HLEN[HC1[t] + e];
    }
    return c[1] < c[0];
}

static int32_t min32(int32_t a, int32_t b) { return a < b ? a : b; }

/* 1 if the granule was coded, 0 if a decoded one cannot be (a damaged
   stream) */
int32_t pmpac_granule10(gran_t *g)
{
    g10_t *m = g->m;
    int32_t *v = g->v;
    const int32_t *pv = g->pv, *ov = g->ov;
    int32_t ch = g->ch, cls = g->cls, nz = 0, nz1 = 0, dn, k, est, qe, bv, q, b, r1, r2, j, nreg;
    int32_t starts[3], ends[3], best, t, ref;
    uint32_t sumx = 0, sump = 0;
    int32_t wsb = 0, wsp = 0;
    lctx_t x;
    int32_t smin, ago = 0, agp = 0;

    if (!g->decoding) {
        for (nz = 576; nz > 0 && v[nz - 1] == 0; nz--) ;
        for (nz1 = nz; nz1 > 0 && iabs(v[nz1 - 1]) <= 1; nz1--) ;
    }

    /* 1. the extent */
    G10_PART(0);
    ref = ch == 1 ? m->prevNz1[0] : m->prevNz[ch];
    nz1 = g_tree2(g, m->c.e0[0][cls][min32(m->prevNz1[ch], 576) >> 5], m->c.e1[0][ch][min32(ref, 576) >> 5],
                  m->c.e2[0], m->prevNz1[ch] * 2 + ch, m->ew[0], 10, nz1);
    if (nz1 > 576) return 0;
    dn = nz - nz1;
    t = m->prevNz[ch] - m->prevNz1[ch];
    if (t < 0) t = 0;
    dn = g_tree2(g, m->c.e0[1][cls][min32(t, 576) >> 5], m->c.e1[1][ch][nz1 >> 5],
                 m->c.e2[1], min32(t, 576) * 2 + ch, m->ew[1], 10, dn);
    nz = nz1 + dn;
    if (nz > 576) return 0;

    /* 2. the values */
    smin = g->steps[0];
    for (k = 1; k < 576; k++) if (g->steps[k] < smin) smin = g->steps[k];
    x.cls = cls;
    for (k = 0; k < 4; k++) wsp += cap15(iabs(pv[k]));
    for (k = 0; k < 576; k++) {
        int32_t n1, n2, a0, am, a1, a, L, l, mag, sp, so, sb, neg;
        lbase_t lb;
        uint32_t pr16;
        uint64_t mm;
        if (k >= nz) { v[k] = 0; continue; }
        n1 = k > 0 ? cap15(iabs(v[k - 1])) : 0;
        n2 = k > 1 ? cap15(iabs(v[k - 2])) : 0;
        a0 = iabs(pv[k]); am = k > 0 ? iabs(pv[k - 1]) : 0; a1 = k < 575 ? iabs(pv[k + 1]) : 0;
        if (a0 > 4095) a0 = 4095;
        if (am > 4095) am = 4095;
        if (a1 > 4095) a1 = 4095;
        t = g->prevStep[k] - g->steps[k];
        mm = ((uint64_t)P43[am] + 2 * (uint64_t)P43[a0] + P43[a1] + 2) >> 2;
        if (mm == 0) { pr16 = 0; x.pq = 0; }
        else {
            int32_t L0 = pred_lg(lg256(mm), t);
            pr16 = pr_of(L0);
            x.pq = pq_of(L0, G_PQ - 1);
        }
        if (!g->lite) {
            x.g1 = a0 ? (pq_of(pred_lg(LGP43[a0], t), 63) + 1) >> 1 : 0;
            if (x.g1 > 11) x.g1 = 11;
            x.oq = ov ? min32(iabs(ov[k]), 4) : 5;
            x.kpos = k >> 2;
            x.de = bitlen(k < nz1 ? nz1 - k : nz - k);
            x.n1 = n1;
        }
        x.dq = t == 0 ? 0 : t > 0 ? (t > 4 ? 2 : 1) : (t < -4 ? 4 : 3);
        x.nq = nb_bucket(2 * n1 + n2);
        x.n1c = min3(n1);
        x.n2c = min3(n2);
        x.n1t = n1 > 2 ? 2 : n1;
        x.rs = (g->steps[k] - smin) >> 1;
        if (x.rs > 15) x.rs = 15;
        x.k = k;
        /* the sums of the 6 lines before and of the granule before's 9 around */
        if (k > 0) wsb += cap15(iabs(v[k - 1]));
        if (k > 6) wsb -= cap15(iabs(v[k - 7]));
        if (k + 4 < 576) wsp += cap15(iabs(pv[k + 4]));
        if (k - 5 >= 0) wsp -= cap15(iabs(pv[k - 5]));
        x.wb = nb_bucket(wsb); x.wp = nb_bucket(wsp);
        /* channel 0's value at this line, at this channel's step */
        if (ov) {
            int32_t ao = iabs(ov[k]);
            if (ao > 4095) ao = 4095;
            x.po = ao ? pq_of(pred_lg(LGP43[ao], m->st0[k] - g->steps[k]), G_PQ - 2) : 0;
        } else x.po = G_PQ - 1;
        {
            int32_t a2 = iabs(m->ppv[ch][k]);
            if (a2 > 4095) a2 = 4095;
            x.p2 = a2 ? pq_of(pred_lg(LGP43[a2], m->ppst[ch][k] - g->steps[k]), G_PQ - 1) : 0;
        }

        if (!g->lite) {
            a = k < 575 ? iabs(pv[k + 1]) : 0;
            if (k < 574 && iabs(pv[k + 2]) > a) a = iabs(pv[k + 2]);
            x.ah = min3(a);
        }
        x.ratio = sump == 0 ? (sumx ? 1 : 0)
                : 2 + (16 * (uint64_t)sumx >= 12 * (uint64_t)sump) + (16 * (uint64_t)sumx >= 20 * (uint64_t)sump);
        x.zr = n1 ? 0 : n2 ? 1 : (k > 2 && v[k - 3]) ? 2 : 3;
        g_base(m, &x, &lb, g->lite);
        mag = g->decoding ? 0 : iabs(v[k]);
        L = bitlen(mag);
        if (k >= nz1) {
            /* the count1 part: 0 or 1; the last one is not 0 */
            G10_PART(2);
            if (k == nz - 1) L = 1;
            else L = g_dec(g, &lb, D_ZC, mag != 0);
            mag = L;
        } else {
            G10_PART(1);
            if (k == nz1 - 1) l = 2;                      /* the last one above 1 */
            else if (g_dec(g, &lb, D_Z, mag != 0) == 0) l = 0;
            else l = 1;
            G10_PART(3);
            if (l) {
                if (l == 1 && g_dec(g, &lb, D_U1, L > 1)) l = 2;
                if (l >= 2)
                    while (l < 14 && g_dec(g, &lb, D_U1 + l - 1, L > l)) l++;
            }
            L = l;
            if (L == 0) mag = 0;
            else {
                int32_t bit, m1 = 1;
                G10_PART(4);
                for (bit = L - 2; bit >= 0; bit--) {
                    int id, bv1 = (mag >> bit) & 1;
                    if (L == 2) id = D_M2;
                    else if (L == 3) id = bit == 1 ? D_M3A : (m1 & 1) ? D_M3B1 : D_M3B0;
                    else if (L == 4) id = bit == 2 ? D_M4A : bit == 1 ? ((m1 & 1) ? D_M4B1 : D_M4B0) : D_M4C;
                    else if (bit == L - 2) id = D_M5A;
                    else if (bit == L - 3) id = (m1 & 1) ? D_M5B1 : D_M5B0;
                    else if (bit == L - 4) id = (m1 & 1) ? D_M5C1 : D_M5C0;
                    else id = D_MR;
                    m1 = m1 * 2 + g_dec(g, &lb, id, bv1);
                }
                mag = m1;
            }
        }
        if (mag == 0) v[k] = 0;
        else {
            counter_t *c[8];
            int32_t spp = sgn3(m->ppv[ch][k]);
            int32_t ma = min3(mag);
            G10_PART(5);
            sp = sgn3(pv[k]);
            so = ov ? sgn3(ov[k]) : 0;
            sb = k > 0 ? sgn3(v[k - 1]) : 0;
            c[0] = &m->c.s0[cls][so][sb][sp][ma];
            c[1] = &m->c.s1[k][sp][so];
            c[2] = &m->c.s2[x.pq][sp][sb][ma];
            c[3] = &m->c.s3[cls][(k > 0 ? sgn3(pv[k - 1]) : 0) * 3 + (k < 575 ? sgn3(pv[k + 1]) : 0)][sp];
            c[4] = &m->c.s4[ch][k][sp][spp];
            c[5] = &m->c.s5[x.pq][sp][spp][so];
            c[6] = &m->c.s6[cls][so][ago][ma];
            c[7] = &m->c.s7[sp][agp][ma];
            neg = g_mix3(g, !g->decoding && v[k] < 0, c, 8, m->sw[cls][ma], m->sw2[k >> 3][sp], NULL, NULL);
            v[k] = neg ? -mag : mag;
            /* the agreements: 1 the same sign, 2 the other */
            if (so) ago = (ago % 3) * 3 + (sgn3(v[k]) == so ? 1 : 2);
            if (sp) agp = (agp % 3) * 3 + (sgn3(v[k]) == sp ? 1 : 2);
        }
        sumx += (uint32_t)min32(mag, 4095) * 16;
        sump += pr16;
    }

    /* 3. big_values, quads, regions, tables */
    G10_PART(6);
    est = (nz1 + 1) / 2;
    bv = g->bigValues;
    if (g_one(g, bv == est, &m->c.bvEq[cls][m->bvPrev[ch]], LIMIT_STRUCT)) bv = est;
    else bv = est + 1 + g_tree(g, m->c.bvT, 9, bv - est - 1, LIMIT_STRUCT);
    m->bvPrev[ch] = bv == est;
    if (2 * bv > 576) return 0;
    G10_PART(7);
    qe = nz > 2 * bv ? (nz - 2 * bv + 3) / 4 : 0;
    q = g->quads;
    if (g_one(g, q == qe, &m->c.qEq[cls][m->qPrev[ch]], LIMIT_STRUCT)) q = qe;
    else q = qe + 1 + g_tree(g, m->c.qT, 8, q - qe - 1, LIMIT_STRUCT);
    m->qPrev[ch] = q == qe;
    if (2 * bv + 4 * q > 576) return 0;
    g->bigValues = bv; g->quads = q;
    if (g->winSwitch) { r1 = g->r1fixed; r2 = 576; nreg = 2; }
    else {
        G10_PART(8);
        b = 0;
        while (b < 22 && g->bounds[b + 1] <= 2 * bv) b++;
        g->region0 = g_tree(g, m->c.r0[b][m->prevR0[ch]], 4, g->region0, LIMIT_STRUCT);
        g->region1 = g_tree(g, m->c.r1[g->region0][b], 3, g->region1, LIMIT_STRUCT);
        m->prevR0[ch] = g->region0;
        r1 = g->bounds[g->region0 + 1];
        r2 = g->region0 + g->region1 + 2 <= 22 ? g->bounds[g->region0 + g->region1 + 2] : 576;
        nreg = 3;
    }
    if (r1 > 576) r1 = 576;
    if (r2 > 576) r2 = 576;
    starts[0] = 0; starts[1] = r1; starts[2] = r2;
    ends[0] = r1; ends[1] = r2; ends[2] = 576;
    G10_PART(9);
    for (j = 0; j < nreg; j++) {
        int32_t lo = min32(starts[j], 2 * bv), hi = min32(ends[j], 2 * bv);
        best = best_table(v, lo, hi);
        t = g->table[j];
        if (g_one(g, t == best, &m->c.tEq[j][best][m->tEqPrev[ch]], LIMIT_STRUCT)) t = best;
        else t = g_tree(g, m->c.tT[best], 5, t, LIMIT_STRUCT);
        /* best is 32 when no table fits: the encoder's table never equals
           it, so only a damaged stream decodes it (there are 32 tables) */
        if (t > 31) return 0;
        m->tEqPrev[ch] = t == best;
        g->table[j] = t;
    }
    G10_PART(10);
    best = q > 0 ? best_count1(v, 2 * bv, q) : 2;
    t = g->count1Table;
    if (best == 2) t = g_one(g, t, &m->c.c1Eq[2][m->c1Prev[ch]], LIMIT_STRUCT);
    else if (g_one(g, t == best, &m->c.c1Eq[best][m->c1Prev[ch]], LIMIT_STRUCT)) t = best;
    else t = 1 - best;
    m->c1Prev[ch] = t;
    g->count1Table = t;

    m->prevNz[ch] = nz; m->prevNz1[ch] = nz1;
    for (k = 0; k < 576; k++) { m->ppv[ch][k] = pv[k]; m->ppst[ch][k] = g->prevStep[k]; }
    if (ch == 0) for (k = 0; k < 576; k++) m->st0[k] = g->steps[k];
    return 1;
}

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
static int G10P;
static const char *G10N[16] = {"extent", "zero", "zero count1", "length", "mantissa", "signs",
    "big values", "quads", "regions", "tables", "count1 table"};
__attribute__((destructor)) static void g10_report(void)
{
    double t = 0; int i;
    for (i = 0; i < 11; i++) t += G10C[i];
    for (i = 0; i < 11; i++) fprintf(stderr, "%-14s %12.0f B  %5.2f%%\n", G10N[i], G10C[i] / 8, 100 * G10C[i] / (t > 0 ? t : 1));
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
/* 2^(k/4) * 65536 */
static const uint32_t Q4[4] = { 65536, 77936, 92682, 110218 };

static uint64_t isqrt64(uint64_t x)
{
    uint64_t r = 0, b = (uint64_t)1 << 62;
    while (b > x) b >>= 2;
    while (b) {
        if (x >= r + b) { x -= r + b; r = (r >> 1) + b; } else r >>= 1;
        b >>= 2;
    }
    return r;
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
    }
}

/* m (a magnitude to the 4/3, times 16) at a step d quarters smaller, back to
   a magnitude: times 16, at most 65535 */
static uint32_t pred16(uint64_t m, int32_t d)
{
    uint64_t v;
    int32_t r, q;
    if (m == 0) return 0;
    if (d < -40) d = -40; else if (d > 40) d = 40;
    r = d & 3;
    q = (d - r) / 4;
    v = m * Q4[r];
    v = q >= 0 ? v << q : v >> -q;
    v >>= 16;
    v = isqrt64(v * isqrt64(v)) * 2;
    return v > 65535 ? 65535 : (uint32_t)v;
}

/* a log scale, two steps an octave */
static int32_t qlog(uint32_t v)
{
    int32_t b, r;
    if (v < 4) return (int32_t)v;
    b = bitlen((int32_t)v);
    r = 2 * b - 2 + (int32_t)((v >> (b - 2)) & 1);
    return r;
}

/* ---------- the model ---------- */

#define G_CLS 6         /* long or short blocks; channel 0 or mono, channel 1, side */
#define G_PQ 24         /* the prediction, qlog of 16 times it */
#define G_ND 25         /* the decisions of a value */
enum { D_Z, D_ZC, D_U1, D_M2 = D_U1 + 13, D_M3A, D_M3B0, D_M3B1, D_M4A, D_M4B0, D_M4B1, D_M4C, D_M5A, D_MR };
#define G_LIM 127
#define G_SLIM 255
#define G_RATE 6
#define G_INIT_W 11000

typedef struct {
    counter_t c0[G_ND][G_CLS][G_PQ][8];
    counter_t c1[G_ND][G_PQ][6][4];
    counter_t c2[G_ND][G_CLS][144][3];
    counter_t c3[G_ND][12][4][8];
    counter_t c4[G_ND][5][G_PQ][4];
    counter_t c5[G_ND][5][4][4][G_CLS];
    counter_t c6[G_ND][G_PQ][16][3];
    counter_t c7[G_ND][G_CLS][576];
    counter_t c8[G_ND][G_PQ][G_PQ];
    counter_t c9[G_ND][G_PQ][G_PQ];
    counter_t c10[G_ND][8][8][3];
    counter_t s0[G_CLS][3][3][3][4];
    counter_t s1[576][3][3];
    counter_t s2[G_PQ][3][3][4];
    counter_t s3[G_CLS][9][3];
    counter_t s4[2][576][3][3];
    counter_t s5[G_PQ][3][3][3];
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
    int32_t w[G_ND][G_PQ][12];
    int32_t w2[G_ND][G_CLS][8][12];
    int32_t w3[G_ND][36][4][12];
    int32_t sw[G_CLS][4][8];
    int32_t sw2[72][3][8];
    int32_t ew[2][10][4];
    int32_t apm[G_ND][G_CLS][8][33];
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
    for (i = 0; i < n; i++) { c[i].p = 32768; c[i].n = 0; c[i].pad = 0; }
    w = &m->w[0][0][0];
    for (i = 0; i < sizeof(m->w) / 4; i++) w[i] = G_INIT_W;
    w = &m->w2[0][0][0][0];
    for (i = 0; i < sizeof(m->w2) / 4; i++) w[i] = G_INIT_W;
    w = &m->w3[0][0][0][0];
    for (i = 0; i < sizeof(m->w3) / 4; i++) w[i] = G_INIT_W;
    w = &m->sw[0][0][0];
    for (i = 0; i < sizeof(m->sw) / 4; i++) w[i] = 16000;
    w = &m->sw2[0][0][0];
    for (i = 0; i < sizeof(m->sw2) / 4; i++) w[i] = 16000;
    w = &m->ew[0][0][0];
    for (i = 0; i < sizeof(m->ew) / 4; i++) w[i] = 22000;
    w = &m->apm[0][0][0][0];
    for (i = 0; i < sizeof(m->apm) / 4; i += 33)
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
    int32_t decoding, pad;
    enc_t *enc;
    dec_t *dec;
} gran_t;

static int g_bit(gran_t *g, int bit, int32_t p)
{
#ifdef G10_COSTS
    if (!g->decoding) { int32_t q = p < 1 ? 1 : p > 65535 ? 65535 : p; G10C[G10P] -= log2(bit ? q / 65536.0 : 1 - q / 65536.0); }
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
    int32_t cls, pq, nq, oq, n1c, kpos, n1t, g1, ah, ratio, zr, dq, n2c, n1, k, po, p2, wb, wp;
} lctx_t;

static int g_dec(gran_t *g, const lctx_t *x, int id, int bit)
{
    g10_t *m = g->m;
    counter_t *c[11];
    c[0] = &m->c.c0[id][x->cls][x->pq][x->nq];
    c[1] = &m->c.c1[id][x->pq][x->oq][x->n1c];
    c[2] = &m->c.c2[id][x->cls][x->kpos][x->n1t];
    c[3] = &m->c.c3[id][x->g1][x->ah][x->nq];
    c[4] = &m->c.c4[id][x->ratio][x->pq][x->zr];
    c[5] = &m->c.c5[id][x->dq][x->n1c][x->n2c][x->cls];
    c[6] = &m->c.c6[id][x->pq][x->n1][x->oq > 2 ? 2 : x->oq];
    c[7] = &m->c.c7[id][x->cls][x->k];
    c[8] = &m->c.c8[id][x->po][x->pq];
    c[9] = &m->c.c9[id][x->p2][x->pq];
    c[10] = &m->c.c10[id][x->wb][x->wp][x->n1t];
    return g_mix3(g, bit, c, 11, m->w[id][x->pq], m->w2[id][x->cls][x->wb], m->w3[id][x->k >> 4][x->wp > 3 ? 3 : x->wp], m->apm[id][x->cls][x->nq]);
}

/* the cost in bits of lines lo..hi-1 (pairs) with table t, signs left out;
   -1 if t cannot code them */
static int32_t pairs_cost(const int32_t *v, int32_t lo, int32_t hi, int t)
{
    int32_t k, cost = 0, size = HSIZE[t], lin = HLIN[t], ax, ay, e;
    if (HOFF[t] == -2) return -1;
    for (k = lo; k < hi; k += 2) {
        ax = iabs(v[k]); ay = iabs(v[k + 1]);
        if (HOFF[t] == -1) { if (ax || ay) return -1; continue; }
        if (lin > 0) {
            if (ax - 15 >= (1 << lin) || ay - 15 >= (1 << lin)) return -1;
            if (ax >= 15) cost += lin;
            if (ay >= 15) cost += lin;
            e = (ax > 15 ? 15 : ax) * size + (ay > 15 ? 15 : ay);
        } else {
            if (ax >= size || ay >= size) return -1;
            e = ax * size + ay;
        }
        cost += HLEN[HOFF[t] + e];
    }
    return cost;
}

/* the table that codes lines lo..hi-1 in the fewest bits (the lowest of
   equals), 32 for none */
static int best_table(const int32_t *v, int32_t lo, int32_t hi)
{
    int t, best = 32;
    int32_t c, bc = 0;
    if (hi <= lo) return 32;
    for (t = 0; t < 32; t++) {
        c = pairs_cost(v, lo, hi, t);
        if (c >= 0 && (best == 32 || c < bc)) { best = t; bc = c; }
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
    lctx_t x;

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
    x.cls = cls;
    for (k = 0; k < 576; k++) {
        int32_t n1, n2, a0, am, a1, a, L, l, mag, sp, so, sb, neg;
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
        pr16 = pred16(mm, t);
        x.pq = qlog(pr16); if (x.pq > G_PQ - 1) x.pq = G_PQ - 1;
        x.g1 = (qlog(pred16(P43[a0], t)) + 1) >> 1; if (x.g1 > 11) x.g1 = 11;
        x.dq = t == 0 ? 0 : t > 0 ? (t > 4 ? 2 : 1) : (t < -4 ? 4 : 3);
        x.nq = nb_bucket(2 * n1 + n2);
        x.oq = ov ? min32(iabs(ov[k]), 4) : 5;
        x.n1c = min3(n1);
        x.n2c = min3(n2);
        x.n1t = n1 > 2 ? 2 : n1;
        x.kpos = k >> 2;
        x.n1 = n1; x.k = k;
        {
            int32_t sb2 = 0, sp2 = 0, j2;
            for (j2 = 1; j2 <= 6 && j2 <= k; j2++) sb2 += cap15(iabs(v[k - j2]));
            for (j2 = k - 4; j2 <= k + 4; j2++) if (j2 >= 0 && j2 < 576) sp2 += cap15(iabs(pv[j2]));
            x.wb = nb_bucket(sb2); x.wp = nb_bucket(sp2);
        }
        /* channel 0's value at this line, at this channel's step */
        if (ov) {
            int32_t ao = iabs(ov[k]);
            if (ao > 4095) ao = 4095;
            x.po = qlog(pred16(P43[ao], m->st0[k] - g->steps[k]));
            if (x.po > G_PQ - 2) x.po = G_PQ - 2;
        } else x.po = G_PQ - 1;
        {
            int32_t a2 = iabs(m->ppv[ch][k]);
            if (a2 > 4095) a2 = 4095;
            x.p2 = qlog(pred16(P43[a2], m->ppst[ch][k] - g->steps[k]));
            if (x.p2 > G_PQ - 1) x.p2 = G_PQ - 1;
        }

        a = k < 575 ? iabs(pv[k + 1]) : 0;
        if (k < 574 && iabs(pv[k + 2]) > a) a = iabs(pv[k + 2]);
        x.ah = min3(a);
        x.ratio = sump == 0 ? (sumx ? 1 : 0)
                : 2 + (16 * (uint64_t)sumx >= 12 * (uint64_t)sump) + (16 * (uint64_t)sumx >= 20 * (uint64_t)sump);
        x.zr = n1 ? 0 : n2 ? 1 : (k > 2 && v[k - 3]) ? 2 : 3;
        mag = g->decoding ? 0 : iabs(v[k]);
        L = bitlen(mag);
        if (k >= nz1) {
            /* the count1 part: 0 or 1; the last one is not 0 */
            G10_PART(2);
            if (k == nz - 1) L = 1;
            else L = g_dec(g, &x, D_ZC, mag != 0);
            mag = L;
        } else {
            G10_PART(1);
            if (k == nz1 - 1) l = 2;                      /* the last one above 1 */
            else if (g_dec(g, &x, D_Z, mag != 0) == 0) l = 0;
            else l = 1;
            G10_PART(3);
            if (l) {
                if (l == 1 && g_dec(g, &x, D_U1, L > 1)) l = 2;
                if (l >= 2)
                    while (l < 14 && g_dec(g, &x, D_U1 + l - 1, L > l)) l++;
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
                    else id = bit == L - 2 ? D_M5A : D_MR;
                    m1 = m1 * 2 + g_dec(g, &x, id, bv1);
                }
                mag = m1;
            }
        }
        if (mag == 0) v[k] = 0;
        else {
            counter_t *c[6];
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
            neg = g_mix3(g, !g->decoding && v[k] < 0, c, 6, m->sw[cls][ma], m->sw2[k >> 3][sp], NULL, NULL);
            v[k] = neg ? -mag : mag;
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

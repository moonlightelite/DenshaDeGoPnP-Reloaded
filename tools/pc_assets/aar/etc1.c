/* ETC1 / EC1A codec of the aar library (module A, EA): decoder and encoders.
 *
 * Qualities (what they are, and what they are NOT):
 *   fast   (0) average colours only: per half the rounded average (5 bit in differential mode when the halves' rounded averages differ by
 *              -4..3 per channel, else 4 bit), the best of the 8 tables per half, normal / flip by total error (flip only if strictly
 *              better), perceptual weights 0.299 / 0.587 / 0.114.  On exact-source blocks (Effect.aar: raw BGRA .aig next to the ETC1
 *              .atx made from it) it reproduces 75.7 % of the ARM bytes (the best of the variants tried, see local/research/
 *              aar_etc1_encoder_2026-11-14.md); this is the build default.
 *   medium (1) the search of the ETCPACK "medium perceptual" routine as read from the original binary's control flow (+-3 cube around the
 *              5 bit average per half, 15 x 15 x 15 .. 16 x 16 x 16 exhaustive 444 search): 65 % of the ARM bytes on exact sources.
 *              NOTE: the compressors in the shipped binary are degenerate (compressBlockWithTable* ignore their table argument: every block comes
 *              out with table 0 and all pixel indices 3, checked by calling them natively, tools/lane/etc1_oracle.c), so this is the algorithm
 *              of that routine as it would run with a working modifier table, not the output of the shipped function.
 *   exact  (2) the closest model of the ARM tool found: `fast`, except that a block for which the `medium` search finds a zero-error encoding
 *              gets that encoding (the ARM tool's tie order on exactly representable blocks: 100 % of those blocks bit-identical).  76.0 % of the
 *              ARM bytes on exact sources.  NOT bit-exact: the ARM tool's base colour search is not identified.
 *
 * ETCPACK is (c) Ericsson AB; the algorithm and the constants are used here as measured in the shipped binary and on the ARM data, no
 * ETCPACK source text is reproduced.
 *
 * Medium search: exact (same result as the plain exhaustive loops) but pruned: per channel lower bounds of the half block error
 * skip candidates that cannot win (bounds carry a relative safety margin of 1e-5, the float arithmetic of the original is kept).
 *
 * Build: cc -O2 -ffp-contract=off [-fopenmp] -shared -fPIC.  Input pixels are RGBA, 4 bytes per pixel, w and h multiples of 4;
 * output is the ETC1 stream (8 bytes per 4x4 block, row-major block order, each block = two big-endian u32 words).
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint32_t u32;

static const int CP[8][4] = {{-8, -2, 2, 8},      {-17, -5, 5, 17},   {-29, -9, 9, 29},    {-42, -13, 13, 42},
                             {-60, -18, 18, 60},  {-80, -24, 24, 80}, {-106, -33, 33, 106}, {-183, -47, 47, 183}};
static const int SCR[4] = {3, 2, 0, 1};

static inline int clamp255(int v) { return v < 0 ? 0 : (v > 255 ? 255 : v); }
static inline int ext5(int v) { return (v << 3) | (v >> 2); }
static inline int ext4(int v) { return (v << 4) | v; }
static inline int sat5(int v) { return v < 0 ? 0 : (v > 31 ? 31 : v); }

/* development switches: loop direction mask of the pair search (0 = ascending everywhere, the default) and the differential-mode
 * eligibility test on the 5-bit average colours (1 = differences in -4..3, the default; 0 = -7..6) */
static int g_pair_desc = 0, g_pre = 1, g_ord = 2, g_ordi = 1;
/* cube visiting orders of the pair search (position 3 = the cube centre = the quantised average) */
static const int ORD[4][7] = {{0, 1, 2, 3, 4, 5, 6}, {3, 0, 1, 2, 4, 5, 6}, {3, 2, 4, 1, 5, 0, 6}, {3, 4, 2, 5, 1, 6, 0}};
void etc1_set_variant(int ord, int tie_table, int tie_q, int ordi, int pair_desc, int pre) {
    (void)tie_table; (void)tie_q;
    g_ordi = ordi;
    g_ord = ord & 3;
    g_pair_desc = pair_desc;
    g_pre = pre;
}

/* ------------------------------------------------------------------------------------------------ decoder */

static void decode_block(const u8 *b, u8 out[16][3]) {
    u32 w1 = ((u32)b[0] << 24) | ((u32)b[1] << 16) | ((u32)b[2] << 8) | b[3];
    u32 w2 = ((u32)b[4] << 24) | ((u32)b[5] << 16) | ((u32)b[6] << 8) | b[7];
    int diff = (w1 >> 1) & 1, flip = w1 & 1, t1 = (w1 >> 5) & 7, t2 = (w1 >> 2) & 7;
    int c1[3], c2[3];
    if (diff) {
        int r1 = w1 >> 27, g1 = (w1 >> 19) & 31, b1 = (w1 >> 11) & 31;
        int dr = (w1 >> 24) & 7, dg = (w1 >> 16) & 7, db = (w1 >> 8) & 7;
        if (dr > 3) dr -= 8;
        if (dg > 3) dg -= 8;
        if (db > 3) db -= 8;
        c1[0] = ext5(r1); c1[1] = ext5(g1); c1[2] = ext5(b1);
        c2[0] = ext5(sat5(r1 + dr)); c2[1] = ext5(sat5(g1 + dg)); c2[2] = ext5(sat5(b1 + db));
    } else {
        c1[0] = ext4(w1 >> 28); c1[1] = ext4((w1 >> 20) & 15); c1[2] = ext4((w1 >> 12) & 15);
        c2[0] = ext4((w1 >> 24) & 15); c2[1] = ext4((w1 >> 16) & 15); c2[2] = ext4((w1 >> 8) & 15);
    }
    for (int x = 0; x < 4; x++)
        for (int y = 0; y < 4; y++) {
            int bit = x * 4 + y;
            int idx = (((w2 >> (16 + bit)) & 1) << 1) | ((w2 >> bit) & 1);
            int sub = flip ? (y >= 2) : (x >= 2);
            const int *c = sub ? c2 : c1;
            int t = sub ? t2 : t1;
            int m = CP[t][idx == 0 ? 2 : idx == 1 ? 3 : idx == 2 ? 1 : 0];
            for (int k = 0; k < 3; k++) out[y * 4 + x][k] = (u8)clamp255(c[k] + m);
        }
}

/* stride: bytes per output pixel (3 = RGB, 4 = RGBA with alpha 255, 1 = red only) */
int etc1_decode(const u8 *src, int w, int h, u8 *dst, int stride) {
    if (w <= 0 || h <= 0 || (w & 3) || (h & 3)) return -1;
    int bw = w / 4, bh = h / 4;
#pragma omp parallel for schedule(static)
    for (int by = 0; by < bh; by++)
        for (int bx = 0; bx < bw; bx++) {
            u8 px[16][3];
            decode_block(src + 8 * ((size_t)by * bw + bx), px);
            for (int y = 0; y < 4; y++)
                for (int x = 0; x < 4; x++) {
                    u8 *d = dst + ((size_t)(by * 4 + y) * w + bx * 4 + x) * stride;
                    if (stride == 1) d[0] = px[y * 4 + x][0];
                    else {
                        d[0] = px[y * 4 + x][0]; d[1] = px[y * 4 + x][1]; d[2] = px[y * 4 + x][2];
                        if (stride == 4) d[3] = 255;
                    }
                }
        }
    return 0;
}

/* ------------------------------------------------------------------------------------------------ encoder */

#define BIG 3145728.0f
#define INF_ERR 0x3fffffff

/* a half block: its eight pixels in the order the original's error routines visit them */
typedef struct {
    int orient;             /* 0 = two 2x4 halves side by side, 1 = two 4x2 halves stacked */
    int p[8][3];            /* r g b per visited pixel */
    int percep;
    int has_lb5, has_lb4;
    double lb5[8][3][32];   /* per table, channel, 5-bit value: sum over pixels of the best single-channel weighted error */
    double lb4[8][3][16];
} half_t;

typedef struct {
    int rgb[16][3];         /* pixel (x, y) at [y * 4 + x] */
    half_t h[2][2];         /* [orient][half] */
} blk_t;

static void half_init(half_t *H, const blk_t *B, int orient, int half, int percep) {
    H->orient = orient;
    H->percep = percep;
    H->has_lb5 = H->has_lb4 = 0;
    int n = 0;
    if (orient == 0) {
        for (int dx = 0; dx < 2; dx++)
            for (int y = 0; y < 4; y++, n++)
                memcpy(H->p[n], B->rgb[y * 4 + 2 * half + dx], sizeof(int) * 3);
    } else {
        for (int x = 0; x < 4; x++)
            for (int dy = 0; dy < 2; dy++, n++)
                memcpy(H->p[n], B->rgb[(2 * half + dy) * 4 + x], sizeof(int) * 3);
    }
}

static const double WT[3] = {0.299, 0.587, 0.114};

static void half_lb(half_t *H, int five) {
    int nv = five ? 32 : 16;
    for (int t = 0; t < 8; t++)
        for (int k = 0; k < 3; k++)
            for (int i = 0; i < nv; i++) {
                int base = five ? ext5(i) : ext4(i);
                int bs = base > 254 ? 255 : base;
                double s = 0.0;
                for (int pix = 0; pix < 8; pix++) {
                    int best = 1 << 30;
                    for (int q = 0; q < 4; q++) {
                        int d = H->p[pix][k] - clamp255(bs + CP[t][q]);
                        if (d * d < best) best = d * d;
                    }
                    s += (double)best;
                }
                s *= H->percep ? WT[k] : 1.0;
                if (five) H->lb5[t][k][i] = s; else H->lb4[t][k][i] = s;
            }
    if (five) H->has_lb5 = 1; else H->has_lb4 = 1;
}

/* the per pixel error of the original's routines: 2x4 = (g + b) in float terms then r in double, rounded to float once; 4x2 = float */
static inline float pix_err0(int dr, int dg, int db) {
    float gt = (float)(dg * dg) * 0.587f, bt = (float)(db * db) * 0.114f;
    return (float)((double)gt + (double)bt + (double)(dr * dr) * 0.299);
}
static inline float pix_err1a(int dr, int dg, int db) { return ((float)(db * db) * 0.114f + (float)(dg * dg) * 0.587f) + (float)(dr * dr) * 0.299f; }
static inline float pix_err1b(int dr, int dg, int db) { return ((float)(dr * dr) * 0.299f + (float)(dg * dg) * 0.587f) + (float)(db * db) * 0.114f; }

/* error of one half block for base colour `base` (extended 8-bit) and table t, bailing out once the partial sum reaches `bound`
 * (then the returned value is >= bound and the bit patterns are not valid) */
static float half_err(const half_t *H, const int base[3], int t, u32 *msb, u32 *lsb, float bound) {
    float sum = 0.0f;
    u32 m = 0, l = 0;
    int c[4][3];
    for (int k = 0; k < 3; k++) {
        int bs = base[k] > 254 ? 255 : base[k];
        for (int q = 0; q < 4; q++) c[q][k] = clamp255(bs + CP[t][q]);
    }
    if (H->percep == 0) {
        for (int i = 0; i < 8; i++) {
            float best = BIG;
            int bq = 0;
            for (int q = 0; q < 4; q++) {
                int dr = H->p[i][0] - c[q][0], dg = H->p[i][1] - c[q][1], db = H->p[i][2] - c[q][2];
                float e = (float)(dr * dr + dg * dg + db * db);
                if (e < best) { best = e; bq = q; }
            }
            sum += best;
            int bit = H->orient == 0 ? i : (4 * (i >> 1) + (i & 1));
            m |= (u32)(SCR[bq] >> 1) << bit;
            l |= (u32)(SCR[bq] & 1) << bit;
            if (sum >= bound) return sum;
        }
    } else if (H->orient == 0) {
        for (int i = 0; i < 8; i++) {
            float best = BIG;
            int bq = 0;
            for (int q = 0; q < 4; q++) {
                float e = pix_err0(H->p[i][0] - c[q][0], H->p[i][1] - c[q][1], H->p[i][2] - c[q][2]);
                if (e < best) { best = e; bq = q; }
            }
            sum += best;
            m |= (u32)(SCR[bq] >> 1) << i;
            l |= (u32)(SCR[bq] & 1) << i;
            if (sum >= bound) return sum;
        }
    } else {
        for (int x = 0; x < 4; x++) {
            float e2[2];
            int bq2[2];
            for (int dy = 0; dy < 2; dy++) {
                const int *p = H->p[2 * x + dy];
                float best = BIG;
                int bq = 0;
                for (int q = 0; q < 4; q++) {
                    float e = dy ? pix_err1b(p[0] - c[q][0], p[1] - c[q][1], p[2] - c[q][2])
                                 : pix_err1a(p[0] - c[q][0], p[1] - c[q][1], p[2] - c[q][2]);
                    if (e < best) { best = e; bq = q; }
                }
                e2[dy] = best;
                bq2[dy] = bq;
            }
            sum = (sum + e2[1]) + e2[0];
            for (int dy = 0; dy < 2; dy++) {
                m |= (u32)(SCR[bq2[dy]] >> 1) << (4 * x + dy);
                l |= (u32)(SCR[bq2[dy]] & 1) << (4 * x + dy);
            }
            if (sum >= bound) return sum;
        }
    }
    *msb = m;
    *lsb = l;
    return sum;
}

/* best table (first minimum) for a base colour given as channel values of the 5-bit (five=1) or 4-bit set; `bound`: results >= bound
 * are reported as >= bound without valid bits.  Uses the separable lower bound to skip tables. */
static float best_table(half_t *H, int five, const int idx[3], int *table, u32 *msb, u32 *lsb, float bound) {
    if (five ? !H->has_lb5 : !H->has_lb4) half_lb(H, five);
    int base[3];
    for (int k = 0; k < 3; k++) base[k] = five ? ext5(idx[k]) : ext4(idx[k]);
    float best = bound;
    int bt = 0;
    u32 bm = 0, bl = 0;
    for (int t = 0; t < 8; t++) {
        double lb = five ? H->lb5[t][0][idx[0]] + H->lb5[t][1][idx[1]] + H->lb5[t][2][idx[2]]
                         : H->lb4[t][0][idx[0]] + H->lb4[t][1][idx[1]] + H->lb4[t][2][idx[2]];
        if (lb * (1.0 - 1e-5) - 1e-3 >= (double)best) continue;
        u32 m = 0, l = 0;
        float e = half_err(H, base, t, &m, &l, best);
        if (e < best) { best = e; bt = t; bm = m; bl = l; }
    }
    *table = bt; *msb = bm; *lsb = bl;
    return best;
}

static void half_avg(const half_t *H, double avg[3]) {
    int s[3] = {0, 0, 0};
    for (int i = 0; i < 8; i++)
        for (int k = 0; k < 3; k++) s[k] += H->p[i][k];
    for (int k = 0; k < 3; k++) avg[k] = (double)(float)((double)(float)s[k] * 0.125);
}

static inline int q5_of(double avg) {
    double v = avg * 0.12156862745098039;   /* 31 / 255 */
    return (int)(long long)(v + 0.5);
}

static u32 merge_bits(int orient, u32 b0, u32 b1) {
    return orient == 0 ? ((b0 & 0xff) | ((b1 & 0xff) << 8)) : ((b0 | (b1 << 2)) & 0xffff);
}

/* one orientation of one block; returns the total error (int) and the two code words (flip bit included) */
static int encode_orient(blk_t *B, int orient, int percep, u32 *c1, u32 *c2) {
    half_t *H0 = &B->h[orient][0], *H1 = &B->h[orient][1];
    half_init(H0, B, orient, 0, percep);
    half_init(H1, B, orient, 1, percep);
    half_t *H[2] = {H0, H1};
    double avg[2][3];
    int q[2][3];
    half_avg(H0, avg[0]);
    half_avg(H1, avg[1]);
    for (int h = 0; h < 2; h++)
        for (int k = 0; k < 3; k++) q[h][k] = q5_of(avg[h][k]);
    int diff_ok = 1;
    for (int k = 0; k < 3; k++)
        if (g_pre ? (unsigned)(q[1][k] - q[0][k] + 4) >= 8u : (unsigned)(q[1][k] - q[0][k] + 7) >= 14u) diff_ok = 0;
    u32 msb[2], lsb[2];
    int tab[2];
    if (diff_ok) {
        int errs[2][7][7][7];
        int cand[2][3][7];
        for (int h = 0; h < 2; h++)
            for (int k = 0; k < 3; k++)
                for (int i = 0; i < 7; i++) cand[h][k][i] = sat5(q[h][k] - 3 + i);
        /* upper bound of the optimum: the pair of the average colours (valid under the -4..3 test); without it no pruning */
        int T0 = INF_ERR;
        if (g_pre) {
            int e0[2];
            for (int h = 0; h < 2; h++) {
                int t;
                u32 m, l;
                float e = best_table(H[h], 1, q[h], &t, &m, &l, BIG);
                e0[h] = (int)e;
            }
            T0 = e0[0] + e0[1];
        }
        float bound = T0 >= INF_ERR ? BIG : (float)(T0 + 1);
        for (int h = 0; h < 2; h++) {
            half_t *Hh = H[h];
            for (int ir = 0; ir < 7; ir++)
                for (int ig = 0; ig < 7; ig++)
                    for (int ib = 0; ib < 7; ib++) {
                        int ci[3] = {cand[h][0][ir], cand[h][1][ig], cand[h][2][ib]};
                        int t;
                        u32 m, l;
                        float e = best_table(Hh, 1, ci, &t, &m, &l, bound);
                        errs[h][ir][ig][ib] = e >= bound ? INF_ERR : (int)e;
                    }
        }
        int best = 0x2fa030;
        int bl[3] = {q[0][0], q[0][1], q[0][2]}, br[3] = {q[1][0], q[1][1], q[1][2]};
        for (int a0 = 0; a0 < 7; a0++) {
            int ir = ORD[g_ord][(g_pair_desc & 1) ? 6 - a0 : a0];
            for (int a1 = 0; a1 < 7; a1++) {
                int ig = ORD[g_ord][(g_pair_desc & 2) ? 6 - a1 : a1];
                for (int a2 = 0; a2 < 7; a2++) {
                    int ib = ORD[g_ord][(g_pair_desc & 4) ? 6 - a2 : a2];
                    int eL = errs[0][ir][ig][ib];
                    if (eL >= INF_ERR) continue;
                    for (int a3 = 0; a3 < 7; a3++) {
                        int jr = ORD[g_ord][(g_pair_desc & 8) ? 6 - a3 : a3];
                        for (int a4 = 0; a4 < 7; a4++) {
                            int jg = ORD[g_ord][(g_pair_desc & 16) ? 6 - a4 : a4];
                            for (int a5 = 0; a5 < 7; a5++) {
                                int jb = ORD[g_ord][(g_pair_desc & 32) ? 6 - a5 : a5];
                                int eR = errs[1][jr][jg][jb];
                                if (eR >= INF_ERR) continue;
                                int dr = cand[1][0][jr] - cand[0][0][ir], dg = cand[1][1][jg] - cand[0][1][ig], db = cand[1][2][jb] - cand[0][2][ib];
                                if ((unsigned)(dr + 4) >= 8u || (unsigned)(dg + 4) >= 8u || (unsigned)(db + 4) >= 8u) continue;
                                int e = eL + eR;
                                if (e < best) {
                                    best = e;
                                    bl[0] = cand[0][0][ir]; bl[1] = cand[0][1][ig]; bl[2] = cand[0][2][ib];
                                    br[0] = cand[1][0][jr]; br[1] = cand[1][1][jg]; br[2] = cand[1][2][jb];
                                }
                            }
                        }
                    }
                }
            }
        }
        best_table(H0, 1, bl, &tab[0], &msb[0], &lsb[0], BIG);
        best_table(H1, 1, br, &tab[1], &msb[1], &lsb[1], BIG);
        *c1 = (u32)((tab[0] & 7) << 5) | (u32)((tab[1] & 7) << 2) | 2u | ((u32)bl[0] << 27) | ((u32)(bl[1] & 31) << 19) | ((u32)(bl[2] & 31) << 11) |
              ((u32)((br[0] - bl[0]) & 7) << 24) | ((u32)((br[1] - bl[1]) & 7) << 16) | ((u32)((br[2] - bl[2]) & 7) << 8);
        if (orient) *c1 |= 1u;
        *c2 = merge_bits(orient, lsb[0], lsb[1]) | (merge_bits(orient, msb[0], msb[1]) << 16);
        return best;
    }
    /* individual 444 mode: exhaustive over 16 x 16 x 16 per half (the ARM data uses 15 too); ties: first in the visiting order (ascending, or
     * outward from the quantised average colour when g_ordi is set) */
    int cb[2][3];
    int errsum = 0;
    for (int h = 0; h < 2; h++) {
        half_t *Hh = H[h];
        int besth = 0x2fa030;
        cb[h][0] = cb[h][1] = cb[h][2] = 0;
        double av[3];
        half_avg(Hh, av);
        int c4[3];
        for (int k = 0; k < 3; k++) {
            int v = (int)(av[k] * (15.0 / 255.0) + 0.5);
            c4[k] = v > 15 ? 15 : v;
        }
        int seq[3][16];
        for (int k = 0; k < 3; k++) {
            if (!g_ordi) {
                for (int i = 0; i < 16; i++) seq[k][i] = i;
            } else {
                int n = 0;
                seq[k][n++] = c4[k];
                for (int d = 1; d < 16; d++) {
                    if (c4[k] - d >= 0) seq[k][n++] = c4[k] - d;
                    if (c4[k] + d <= 15) seq[k][n++] = c4[k] + d;
                }
            }
        }
        for (int a0 = 0; a0 < 16; a0++)
            for (int a1 = 0; a1 < 16; a1++)
                for (int a2 = 0; a2 < 16; a2++) {
                    int ci[3] = {seq[0][a0], seq[1][a1], seq[2][a2]};
                    int t;
                    u32 m, l;
                    float e = best_table(Hh, 0, ci, &t, &m, &l, (float)besth);
                    if (e < (float)besth) { besth = (int)e; cb[h][0] = ci[0]; cb[h][1] = ci[1]; cb[h][2] = ci[2]; }
                }
        errsum += besth;
    }
    for (int h = 0; h < 2; h++) best_table(H[h], 0, cb[h], &tab[h], &msb[h], &lsb[h], BIG);
    *c1 = ((u32)(cb[0][2] & 15) << 12) | ((u32)(tab[0] & 7) << 5) | ((u32)(tab[1] & 7) << 2) | ((u32)cb[0][0] << 28) | ((u32)(cb[0][1] & 15) << 20) |
          ((u32)(cb[1][0] & 15) << 24) | ((u32)(cb[1][1] & 15) << 16) | ((u32)(cb[1][2] & 15) << 8);
    if (orient) *c1 |= 1u;
    *c2 = merge_bits(orient, lsb[0], lsb[1]) | (merge_bits(orient, msb[0], msb[1]) << 16);
    return errsum;
}

static void put_be32(u8 *d, u32 v) { d[0] = v >> 24; d[1] = v >> 16; d[2] = v >> 8; d[3] = v; }

static void load_block(blk_t *B, const u8 *rgba16) {
    for (int i = 0; i < 16; i++)
        for (int k = 0; k < 3; k++) B->rgb[i][k] = rgba16[i * 4 + k];
}

/* the medium encoder: normal and flipped orientation, flip only when strictly better (like compressBlockDiffFlipMedium) */
void etc1_encode_block_medium(const u8 *rgba16, int percep, int mix, u8 *out8) {
    (void)mix;
    blk_t B;
    load_block(&B, rgba16);
    u32 n1, n2, f1, f2;
    int en = encode_orient(&B, 0, percep, &n1, &n2);
    int ef = encode_orient(&B, 1, percep, &f1, &f2);
    if (ef < en) { put_be32(out8, f1 | 1u); put_be32(out8 + 4, f2); }
    else { put_be32(out8, n1); put_be32(out8 + 4, n2); }
}

/* fast mode: average colours only, best table per half, flip chosen by error.  NOT the ARM quality. */
static int fast_orient(blk_t *B, int orient, int percep, u32 *c1, u32 *c2) {
    half_t *H[2] = {&B->h[orient][0], &B->h[orient][1]};
    half_init(H[0], B, orient, 0, percep);
    half_init(H[1], B, orient, 1, percep);
    double avg[2][3];
    int q[2][3];
    for (int h = 0; h < 2; h++) {
        half_avg(H[h], avg[h]);
        for (int k = 0; k < 3; k++) q[h][k] = q5_of(avg[h][k]);
    }
    int diff_ok = 1;
    for (int k = 0; k < 3; k++)
        if ((unsigned)(q[1][k] - q[0][k] + 4) >= 8u) diff_ok = 0;
    u32 msb[2], lsb[2];
    int tab[2];
    float e[2];
    if (diff_ok) {
        for (int h = 0; h < 2; h++) e[h] = best_table(H[h], 1, q[h], &tab[h], &msb[h], &lsb[h], BIG);
        *c1 = (u32)((tab[0] & 7) << 5) | (u32)((tab[1] & 7) << 2) | 2u | ((u32)q[0][0] << 27) | ((u32)q[0][1] << 19) | ((u32)q[0][2] << 11) |
              ((u32)((q[1][0] - q[0][0]) & 7) << 24) | ((u32)((q[1][1] - q[0][1]) & 7) << 16) | ((u32)((q[1][2] - q[0][2]) & 7) << 8);
    } else {
        int c[2][3];
        for (int h = 0; h < 2; h++)
            for (int k = 0; k < 3; k++) {
                int v = (int)(avg[h][k] * (15.0 / 255.0) + 0.5);
                c[h][k] = v > 15 ? 15 : v;
            }
        for (int h = 0; h < 2; h++) e[h] = best_table(H[h], 0, c[h], &tab[h], &msb[h], &lsb[h], BIG);
        *c1 = ((u32)c[0][0] << 28) | ((u32)c[1][0] << 24) | ((u32)c[0][1] << 20) | ((u32)c[1][1] << 16) | ((u32)c[0][2] << 12) | ((u32)c[1][2] << 8) |
              ((u32)(tab[0] & 7) << 5) | ((u32)(tab[1] & 7) << 2);
    }
    if (orient) *c1 |= 1u;
    *c2 = merge_bits(orient, lsb[0], lsb[1]) | (merge_bits(orient, msb[0], msb[1]) << 16);
    return (int)(e[0] + e[1]);
}

void etc1_encode_block_fast(const u8 *rgba16, int percep, u8 *out8) {
    blk_t B;
    load_block(&B, rgba16);
    u32 n1, n2, f1, f2;
    int en = fast_orient(&B, 0, percep, &n1, &n2);
    int ef = fast_orient(&B, 1, percep, &f1, &f2);
    if (ef < en) { put_be32(out8, f1); put_be32(out8 + 4, f2); }
    else { put_be32(out8, n1); put_be32(out8 + 4, n2); }
}

/* squared error (plain, RGB) of an encoded block against the source pixels */
static long block_err(const u8 *rgba16, const u8 *enc8) {
    u8 px[16][3];
    decode_block(enc8, px);
    long e = 0;
    for (int i = 0; i < 16; i++)
        for (int k = 0; k < 3; k++) {
            int d = px[i][k] - rgba16[i * 4 + k];
            e += (long)d * d;
        }
    return e;
}

/* exact (the closest model of the ARM tool): fast, but an exactly representable block takes the medium search's zero-error encoding */
void etc1_encode_block_exact(const u8 *rgba16, int percep, u8 *out8) {
    etc1_encode_block_fast(rgba16, percep, out8);
    if (block_err(rgba16, out8) == 0) return;
    u8 m[8];
    etc1_encode_block_medium(rgba16, percep, 0, m);
    if (block_err(rgba16, m) == 0) memcpy(out8, m, 8);
}

/* a direct-mapped cache of encoded blocks keyed by the 48 colour bytes of the block (textures repeat blocks a lot: tile lattices, flat
 * regions, the whole alpha plane of an opaque atlas); the encoders are pure functions, the cache changes only the speed */
#define CACHE_BITS 16
typedef struct { u8 key[48]; u8 val[8]; u8 used; } cache_ent_t;

static uint64_t hash48(const u8 *k) {
    uint64_t h = 1469598103934665603ULL;
    for (int i = 0; i < 48; i++) { h ^= k[i]; h *= 1099511628211ULL; }
    return h ^ (h >> 29);
}

/* whole image; quality 0 = fast (average colours), 1 = medium (the ETCPACK search of the engine's routine), 2 = exact (see the header) */
int etc1_encode(const u8 *rgba, int w, int h, int quality, int percep, int mix, u8 *dst) {
    if (w <= 0 || h <= 0 || (w & 3) || (h & 3)) return -1;
    int bw = w / 4, bh = h / 4;
#pragma omp parallel
    {
        cache_ent_t *cache = (cache_ent_t *)calloc((size_t)1 << CACHE_BITS, sizeof(cache_ent_t));
#pragma omp for schedule(dynamic, 4)
        for (int by = 0; by < bh; by++)
            for (int bx = 0; bx < bw; bx++) {
                u8 blk[64], key[48];
                for (int y = 0; y < 4; y++) memcpy(blk + y * 16, rgba + ((size_t)(by * 4 + y) * w + bx * 4) * 4, 16);
                for (int i = 0; i < 16; i++) memcpy(key + 3 * i, blk + 4 * i, 3);
                u8 *d = dst + 8 * ((size_t)by * bw + bx);
                cache_ent_t *ce = cache ? &cache[hash48(key) & (((size_t)1 << CACHE_BITS) - 1)] : NULL;
                if (ce && ce->used && memcmp(ce->key, key, 48) == 0) { memcpy(d, ce->val, 8); continue; }
                if (quality == 0) etc1_encode_block_fast(blk, percep, d);
                else if (quality == 2) etc1_encode_block_exact(blk, percep, d);
                else etc1_encode_block_medium(blk, percep, mix, d);
                if (ce) { memcpy(ce->key, key, 48); memcpy(ce->val, d, 8); ce->used = 1; }
            }
        free(cache);
    }
    return 0;
}

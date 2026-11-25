/* Tidecourt engine: alpha-beta search with exact root scores for every move. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <math.h>

enum { EMPTY = 0, P = 1, N = 2, B = 3, R = 4, Q = 5, K = 6 };
#define COL(pc) ((pc) >> 3)
#define TYP(pc) ((pc) & 7)
#define MATE 32000
#define INF 32500
#define MAXPLY 128

typedef struct {
    int8_t b[64];
    int side, castle, ep, half;
    uint64_t key;
    int ksq[2];
} Pos;

/* move: from | to<<6 | promo<<12 | flag<<15 */
#define FROM(m) ((m) & 63)
#define TO(m) (((m) >> 6) & 63)
#define PROMO(m) (((m) >> 12) & 7)
#define FLAG(m) ((m) >> 15)
#define F_EP 1
#define F_CASTLE 2
#define F_DOUBLE 4
#define MK(f, t, p, fl) ((f) | ((t) << 6) | ((p) << 12) | ((fl) << 15))

typedef struct { int m; int s; } Move;

static int ray[64][8][8], raylen[64][8];
static int ntg[64][8], nn[64], ktg[64][8], nk[64];
static uint64_t zpc[16][64], zside, zcastle[16], zep[8];
static int cmask[64];
static int kzone[64][64];

static uint64_t rng = 0x9E3779B97F4A7C15ULL;
static uint64_t rnd64(void) {
    rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return rng;
}

static void init(void) {
    int dr[8] = {1, -1, 0, 0, 1, 1, -1, -1}, df[8] = {0, 0, 1, -1, 1, -1, 1, -1};
    int nr[8] = {2, 2, -2, -2, 1, 1, -1, -1}, nf[8] = {1, -1, 1, -1, 2, -2, 2, -2};
    for (int s = 0; s < 64; s++) {
        int r = s >> 3, f = s & 7;
        for (int d = 0; d < 8; d++) {
            int rr = r + dr[d], ff = f + df[d], n = 0;
            while (rr >= 0 && rr < 8 && ff >= 0 && ff < 8) {
                ray[s][d][n++] = rr * 8 + ff; rr += dr[d]; ff += df[d];
            }
            raylen[s][d] = n;
            rr = r + dr[d]; ff = f + df[d];
            if (rr >= 0 && rr < 8 && ff >= 0 && ff < 8) ktg[s][nk[s]++] = rr * 8 + ff;
            rr = r + nr[d]; ff = f + nf[d];
            if (rr >= 0 && rr < 8 && ff >= 0 && ff < 8) ntg[s][nn[s]++] = rr * 8 + ff;
        }
        cmask[s] = 15;
        for (int t = 0; t < 64; t++) kzone[s][t] = abs((t >> 3) - r) <= 1 && abs((t & 7) - f) <= 1 && t != s;
    }
    cmask[0] = 15 & ~1; cmask[7] = 15 & ~2; cmask[4] = 15 & ~3;
    cmask[56] = 15 & ~4; cmask[63] = 15 & ~8; cmask[60] = 15 & ~12;
    for (int i = 0; i < 16; i++) for (int s = 0; s < 64; s++) zpc[i][s] = rnd64();
    zside = rnd64();
    for (int i = 0; i < 16; i++) zcastle[i] = rnd64();
    for (int i = 0; i < 8; i++) zep[i] = rnd64();
}

static int attacked(const Pos *p, int s, int c) {
    int r = s >> 3, f = s & 7;
    /* pawns of color c attacking s */
    if (c == 0) {
        if (r > 0) {
            if (f > 0 && p->b[s - 9] == P) return 1;
            if (f < 7 && p->b[s - 7] == P) return 1;
        }
    } else {
        if (r < 7) {
            if (f > 0 && p->b[s + 7] == (P | 8)) return 1;
            if (f < 7 && p->b[s + 9] == (P | 8)) return 1;
        }
    }
    int cb = c << 3;
    for (int i = 0; i < nn[s]; i++) if (p->b[ntg[s][i]] == (N | cb)) return 1;
    for (int i = 0; i < nk[s]; i++) if (p->b[ktg[s][i]] == (K | cb)) return 1;
    for (int d = 0; d < 8; d++) {
        int a = d < 4 ? R : B;
        for (int i = 0; i < raylen[s][d]; i++) {
            int pc = p->b[ray[s][d][i]];
            if (!pc) continue;
            if (COL(pc) == c && (TYP(pc) == a || TYP(pc) == Q)) return 1;
            break;
        }
    }
    return 0;
}

static inline int incheck(const Pos *p) { return attacked(p, p->ksq[p->side], p->side ^ 1); }

static uint64_t fullkey(const Pos *p) {
    uint64_t k = 0;
    for (int s = 0; s < 64; s++) if (p->b[s]) k ^= zpc[p->b[s]][s];
    if (p->side) k ^= zside;
    k ^= zcastle[p->castle];
    if (p->ep >= 0) k ^= zep[p->ep & 7];
    return k;
}

static int gen(const Pos *p, Move *l, int caps) {
    int n = 0, c = p->side, cb = c << 3;
    for (int s = 0; s < 64; s++) {
        int pc = p->b[s];
        if (!pc || COL(pc) != c) continue;
        int t = TYP(pc);
        if (t == P) {
            int dir = c ? -8 : 8, r = s >> 3, f = s & 7;
            int pr = c ? 0 : 7, st = c ? 6 : 1;
            int to = s + dir;
            if (!p->b[to]) {
                if ((to >> 3) == pr) {
                    l[n++].m = MK(s, to, Q, 0);
                    if (!caps) { l[n++].m = MK(s, to, R, 0); l[n++].m = MK(s, to, B, 0); l[n++].m = MK(s, to, N, 0); }
                } else if (!caps) {
                    l[n++].m = MK(s, to, 0, 0);
                    if (r == st && !p->b[to + dir]) l[n++].m = MK(s, to + dir, 0, F_DOUBLE);
                }
            }
            for (int k = -1; k <= 1; k += 2) {
                if (f + k < 0 || f + k > 7) continue;
                int t2 = to + k;
                int q = p->b[t2];
                if (q && COL(q) != c) {
                    if ((t2 >> 3) == pr) {
                        l[n++].m = MK(s, t2, Q, 0);
                        if (!caps) { l[n++].m = MK(s, t2, R, 0); l[n++].m = MK(s, t2, B, 0); l[n++].m = MK(s, t2, N, 0); }
                    } else l[n++].m = MK(s, t2, 0, 0);
                } else if (!q && t2 == p->ep) {
                    l[n++].m = MK(s, t2, 0, F_EP);
                }
            }
        } else if (t == N || t == K) {
            int *tg = t == N ? ntg[s] : ktg[s], cnt = t == N ? nn[s] : nk[s];
            for (int i = 0; i < cnt; i++) {
                int q = p->b[tg[i]];
                if (q ? COL(q) != c : !caps) l[n++].m = MK(s, tg[i], 0, 0);
            }
            if (t == K && !caps) {
                int base = c ? 56 : 0;
                if (s == base + 4 && (p->castle & (c ? 8 : 2)) && p->b[base + 7] == (R | cb) &&
                    !p->b[base + 5] && !p->b[base + 6] && !attacked(p, base + 4, c ^ 1) &&
                    !attacked(p, base + 5, c ^ 1) && !attacked(p, base + 6, c ^ 1))
                    l[n++].m = MK(s, base + 6, 0, F_CASTLE);
                if (s == base + 4 && (p->castle & (c ? 4 : 1)) && p->b[base] == (R | cb) &&
                    !p->b[base + 1] && !p->b[base + 2] && !p->b[base + 3] && !attacked(p, base + 4, c ^ 1) &&
                    !attacked(p, base + 3, c ^ 1) && !attacked(p, base + 2, c ^ 1))
                    l[n++].m = MK(s, base + 2, 0, F_CASTLE);
            }
        } else {
            int d0 = t == B ? 4 : 0, d1 = t == R ? 4 : 8;
            for (int d = d0; d < d1; d++) {
                for (int i = 0; i < raylen[s][d]; i++) {
                    int to = ray[s][d][i], q = p->b[to];
                    if (!q) { if (!caps) l[n++].m = MK(s, to, 0, 0); continue; }
                    if (COL(q) != c) l[n++].m = MK(s, to, 0, 0);
                    break;
                }
            }
        }
    }
    return n;
}

/* returns 0 if move leaves own king in check */
static int make(const Pos *p, int m, Pos *o) {
    *o = *p;
    int f = FROM(m), t = TO(m), pc = o->b[f], c = p->side;
    uint64_t k = o->key;
    if (o->ep >= 0) k ^= zep[o->ep & 7];
    o->ep = -1;
    int cap = o->b[t];
    o->half++;
    if (cap) { k ^= zpc[cap][t]; o->half = 0; }
    k ^= zpc[pc][f];
    o->b[f] = 0;
    if (TYP(pc) == P) {
        o->half = 0;
        if (FLAG(m) & F_EP) {
            int cs = t + (c ? 8 : -8);
            k ^= zpc[o->b[cs]][cs];
            o->b[cs] = 0;
        }
        if (FLAG(m) & F_DOUBLE) { o->ep = (f + t) / 2; k ^= zep[o->ep & 7]; }
        if (PROMO(m)) pc = PROMO(m) | (c << 3);
    }
    o->b[t] = pc;
    k ^= zpc[pc][t];
    if (TYP(pc) == K) {
        o->ksq[c] = t;
        if (FLAG(m) & F_CASTLE) {
            int rf, rt;
            if (t > f) { rf = f + 3; rt = f + 1; } else { rf = f - 4; rt = f - 1; }
            int rp = o->b[rf];
            o->b[rf] = 0; o->b[rt] = rp;
            k ^= zpc[rp][rf] ^ zpc[rp][rt];
        }
    }
    k ^= zcastle[o->castle];
    o->castle &= cmask[f] & cmask[t];
    k ^= zcastle[o->castle];
    o->side ^= 1;
    k ^= zside;
    o->key = k;
    return !attacked(o, o->ksq[c], c ^ 1);
}

/* ---------------- evaluation ---------------- */
static const int VMG[7] = {0, 100, 320, 330, 480, 950, 0};
static const int VEG[7] = {0, 110, 300, 310, 520, 950, 0};
static const int PH[7] = {0, 0, 1, 1, 2, 4, 0};

static const int pstP[64] = {
    0, 0, 0, 0, 0, 0, 0, 0, 50, 50, 50, 50, 50, 50, 50, 50, 10, 10, 20, 30, 30, 20, 10, 10,
    5, 5, 10, 25, 25, 10, 5, 5, 0, 0, 0, 20, 20, 0, 0, 0, 5, -5, -10, 0, 0, -10, -5, 5,
    5, 10, 10, -20, -20, 10, 10, 5, 0, 0, 0, 0, 0, 0, 0, 0};
static const int pstN[64] = {
    -50, -40, -30, -30, -30, -30, -40, -50, -40, -20, 0, 0, 0, 0, -20, -40,
    -30, 0, 10, 15, 15, 10, 0, -30, -30, 5, 15, 20, 20, 15, 5, -30,
    -30, 0, 15, 20, 20, 15, 0, -30, -30, 5, 10, 15, 15, 10, 5, -30,
    -40, -20, 0, 5, 5, 0, -20, -40, -50, -40, -30, -30, -30, -30, -40, -50};
static const int pstB[64] = {
    -20, -10, -10, -10, -10, -10, -10, -20, -10, 0, 0, 0, 0, 0, 0, -10,
    -10, 0, 5, 10, 10, 5, 0, -10, -10, 5, 5, 10, 10, 5, 5, -10,
    -10, 0, 10, 10, 10, 10, 0, -10, -10, 10, 10, 10, 10, 10, 10, -10,
    -10, 5, 0, 0, 0, 0, 5, -10, -20, -10, -10, -10, -10, -10, -10, -20};
static const int pstR[64] = {
    0, 0, 0, 0, 0, 0, 0, 0, 5, 10, 10, 10, 10, 10, 10, 5, -5, 0, 0, 0, 0, 0, 0, -5,
    -5, 0, 0, 0, 0, 0, 0, -5, -5, 0, 0, 0, 0, 0, 0, -5, -5, 0, 0, 0, 0, 0, 0, -5,
    -5, 0, 0, 0, 0, 0, 0, -5, 0, 0, 0, 5, 5, 0, 0, 0};
static const int pstQ[64] = {
    -20, -10, -10, -5, -5, -10, -10, -20, -10, 0, 0, 0, 0, 0, 0, -10,
    -10, 0, 5, 5, 5, 5, 0, -10, -5, 0, 5, 5, 5, 5, 0, -5,
    0, 0, 5, 5, 5, 5, 0, -5, -10, 5, 5, 5, 5, 5, 0, -10,
    -10, 0, 5, 0, 0, 0, 0, -10, -20, -10, -10, -5, -5, -10, -10, -20};
static const int pstKm[64] = {
    -30, -40, -40, -50, -50, -40, -40, -30, -30, -40, -40, -50, -50, -40, -40, -30,
    -30, -40, -40, -50, -50, -40, -40, -30, -30, -40, -40, -50, -50, -40, -40, -30,
    -20, -30, -30, -40, -40, -30, -30, -20, -10, -20, -20, -20, -20, -20, -20, -10,
    20, 20, 0, 0, 0, 0, 20, 20, 20, 30, 10, 0, 0, 10, 30, 20};
static const int pstKe[64] = {
    -50, -40, -30, -20, -20, -30, -40, -50, -30, -20, -10, 0, 0, -10, -20, -30,
    -30, -10, 20, 30, 30, 20, -10, -30, -30, -10, 30, 40, 40, 30, -10, -30,
    -30, -10, 30, 40, 40, 30, -10, -30, -30, -10, 20, 30, 30, 20, -10, -30,
    -30, -30, 0, 0, 0, 0, -30, -30, -50, -30, -30, -30, -30, -30, -30, -50};
static const int *PSTM[7] = {0, pstP, pstN, pstB, pstR, pstQ, pstKm};
static const int passMg[8] = {0, 5, 10, 15, 25, 40, 60, 0};
static const int passEg[8] = {0, 10, 15, 25, 45, 75, 120, 0};

static int eval_raw(const Pos *p) {
    int katt[2] = {0, 0}, kcnt[2] = {0, 0};
    const int *ez[2] = {kzone[p->ksq[1]], kzone[p->ksq[0]]}; /* ez[c]: zone of c's enemy king */
    int mg[2] = {0, 0}, eg[2] = {0, 0}, phase = 0;
    int pcnt[2][8] = {{0}}, wmin[8], bmax[8];
    int nP[2] = {0, 0}, nMinor[2] = {0, 0}, nMajor[2] = {0, 0}, nB[2] = {0, 0};
    for (int f = 0; f < 8; f++) { wmin[f] = 8; bmax[f] = -1; }
    for (int s = 0; s < 64; s++) {
        int pc = p->b[s];
        if (TYP(pc) != P) continue;
        int c = COL(pc), f = s & 7, r = s >> 3;
        pcnt[c][f]++;
        if (c == 0) { if (r < wmin[f]) wmin[f] = r; }
        else { if (r > bmax[f]) bmax[f] = r; }
    }
    /* need: for white passed: no black pawn ahead: black pawn rank > r on adj files.
       for black passed: no white pawn rank < r on adj files. Track white max & black min too. */
    for (int s = 0; s < 64; s++) {
        int pc = p->b[s];
        if (!pc) continue;
        int c = COL(pc), t = TYP(pc), r = s >> 3, f = s & 7;
        int idx = c ? s : ((7 - r) * 8 + f);
        int rr = c ? 7 - r : r; /* relative rank */
        mg[c] += VMG[t]; eg[c] += VEG[t]; phase += PH[t];
        if (t == K) {
            mg[c] += pstKm[idx]; eg[c] += pstKe[idx];
            if (rr <= 1) {
                int sh = 0, dir = c ? -8 : 8;
                for (int ff = f - 1; ff <= f + 1; ff++) {
                    if (ff < 0 || ff > 7) continue;
                    int s1 = s + dir + (ff - f), s2 = s1 + dir;
                    if (p->b[s1] == (P | (c << 3))) sh += 12;
                    else if (s2 >= 0 && s2 < 64 && p->b[s2] == (P | (c << 3))) sh += 6;
                    else sh -= 10;
                    if (!pcnt[c][ff]) sh -= 8;
                }
                mg[c] += sh;
            }
            continue;
        }
        if (t == P) {
            nP[c]++;
            mg[c] += pstP[idx];
            int passed = 1;
            for (int ff = f - 1; ff <= f + 1; ff++) {
                if (ff < 0 || ff > 7) continue;
                if (c == 0 && bmax[ff] > r) passed = 0;
                if (c == 1 && wmin[ff] < r) passed = 0;
            }
            if (passed) {
                mg[c] += passMg[rr]; eg[c] += passEg[rr];
                int dir = c ? -8 : 8, front = s + dir;
                if (front >= 0 && front < 64 && p->b[front] && COL(p->b[front]) != c) eg[c] -= passEg[rr] / 3;
                /* king distance in endgame */
                int ek = p->ksq[c ^ 1], ok = p->ksq[c];
                int dE = abs((ek >> 3) - (r)) > abs((ek & 7) - f) ? abs((ek >> 3) - r) : abs((ek & 7) - f);
                int dO = abs((ok >> 3) - (r)) > abs((ok & 7) - f) ? abs((ok >> 3) - r) : abs((ok & 7) - f);
                eg[c] += (dE - dO) * rr;
            }
            if (pcnt[c][f] > 1) { mg[c] -= 6; eg[c] -= 12; }
            int iso = (f == 0 || !pcnt[c][f - 1]) && (f == 7 || !pcnt[c][f + 1]);
            if (iso) { mg[c] -= 10; eg[c] -= 10; }
            continue;
        }
        mg[c] += PSTM[t][idx];
        eg[c] += PSTM[t][idx] / 2;
        if (t == N || t == B) nMinor[c]++; else nMajor[c]++;
        if (t == B) nB[c]++;
        /* mobility */
        int mob = 0;
        int za = 0;
        if (t == N) {
            for (int i = 0; i < nn[s]; i++) { int q = p->b[ntg[s][i]]; za += ez[c][ntg[s][i]]; if (!q || COL(q) != c) mob++; }
            mg[c] += 4 * (mob - 4); eg[c] += 4 * (mob - 4);
        } else {
            int d0 = t == B ? 4 : 0, d1 = t == R ? 4 : 8;
            for (int d = d0; d < d1; d++)
                for (int i = 0; i < raylen[s][d]; i++) {
                    int q = p->b[ray[s][d][i]];
                    za += ez[c][ray[s][d][i]];
                    if (!q) { mob++; continue; }
                    if (COL(q) != c) mob++;
                    break;
                }
            if (t == B) { mg[c] += 5 * (mob - 6); eg[c] += 5 * (mob - 6); }
            else if (t == R) {
                mg[c] += 2 * (mob - 7); eg[c] += 4 * (mob - 7);
                if (!pcnt[c][f]) { if (!pcnt[c ^ 1][f]) { mg[c] += 20; eg[c] += 8; } else { mg[c] += 10; eg[c] += 4; } }
                if (rr == 6) { mg[c] += 10; eg[c] += 15; }
            } else { mg[c] += 1 * (mob - 13); eg[c] += 2 * (mob - 13); }
        }
        if (za) { static const int W[7] = {0, 0, 2, 2, 3, 5, 0}; katt[c] += za * W[t]; kcnt[c]++; }
    }
    for (int c = 0; c < 2; c++) if (nB[c] >= 2) { mg[c] += 30; eg[c] += 45; }
    for (int c = 0; c < 2; c++) if (kcnt[c] >= 2) { int u = katt[c] * katt[c] / 4; mg[c] += u > 450 ? 450 : u; }
    if (phase > 24) phase = 24;
    int sc = ((mg[0] - mg[1]) * phase + (eg[0] - eg[1]) * (24 - phase)) / 24;
    /* insufficient material / drawish */
    if (!nP[0] && !nP[1] && !nMajor[0] && !nMajor[1] && nMinor[0] <= 1 && nMinor[1] <= 1) return 0;
    int strong = sc > 0 ? 0 : 1;
    if (!nP[strong] && !nMajor[strong] && nMinor[strong] <= 1) sc /= 8;
    else if (!nP[strong] && !nMajor[strong] && nMinor[strong] == 2 && nB[strong] < 2) sc /= 4;
    /* mop-up */
    if (phase <= 8 && !nP[strong ^ 1] && abs(sc) > 250) {
        int wk = p->ksq[strong ^ 1], sk = p->ksq[strong];
        int wr = wk >> 3, wf = wk & 7;
        int cd = (wr < 4 ? 3 - wr : wr - 4) + (wf < 4 ? 3 - wf : wf - 4);
        int kd = abs(wr - (sk >> 3)) + abs(wf - (sk & 7));
        int bonus = cd * 12 + (14 - kd) * 5;
        sc += strong == 0 ? bonus : -bonus;
    }
    return sc;
}
static uint64_t ekeys[1 << 18];
static int evals[1 << 18];
static int eval(const Pos *p) {
    uint64_t k = p->key & ~(uint64_t)0 ;
    int i = (int)(k & ((1 << 18) - 1)), sc;
    if (ekeys[i] == k) sc = evals[i];
    else { sc = eval_raw(p); ekeys[i] = k; evals[i] = sc; }
    { int h = p->half > 100 ? 100 : p->half; sc = sc * (220 - h) / 220; }
    sc += p->side == 0 ? 10 : -10;
    return p->side == 0 ? sc : -sc;
}

/* ---------------- search ---------------- */
typedef struct { uint64_t key; int32_t move; int16_t score; int8_t depth; uint8_t flag; } TTE;
#define TTBITS 22
static TTE *tt;
static uint64_t keys[MAXPLY + 8];
static int killers[MAXPLY][2];
static int hist[16][64];
static long long nodes;
static int stopflag, canstop;
static double tstart, hardlim;

static double now(void) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static void checktime(void) {
    if ((nodes & 1023) == 0 && canstop && now() - tstart > hardlim) stopflag = 1;
}

static int isrep(const Pos *p, int ply) {
    for (int i = ply - 2; i >= 0 && i >= ply - p->half; i -= 2)
        if (keys[i] == p->key) return 1;
    return 0;
}

static const int SV[7] = {0, 100, 320, 330, 500, 950, 20000};
static int lva(const int8_t *b, int s, int c) {
    int r = s >> 3, f = s & 7, best = -1, bv = 99;
    if (c == 0 && r > 0) {
        if (f > 0 && b[s - 9] == P) return s - 9;
        if (f < 7 && b[s - 7] == P) return s - 7;
    }
    if (c == 1 && r < 7) {
        if (f > 0 && b[s + 7] == (P | 8)) return s + 7;
        if (f < 7 && b[s + 9] == (P | 8)) return s + 9;
    }
    int cb = c << 3;
    for (int i = 0; i < nn[s]; i++) if (b[ntg[s][i]] == (N | cb)) return ntg[s][i];
    for (int d = 0; d < 8; d++) {
        int a = d < 4 ? R : B;
        for (int i = 0; i < raylen[s][d]; i++) {
            int q = b[ray[s][d][i]];
            if (!q) continue;
            if (COL(q) == c && (TYP(q) == a || TYP(q) == Q) && TYP(q) < bv) { bv = TYP(q); best = ray[s][d][i]; }
            break;
        }
    }
    if (best >= 0) return best;
    for (int i = 0; i < nk[s]; i++) if (b[ktg[s][i]] == (K | cb)) return ktg[s][i];
    return -1;
}
static int see(const Pos *p, int m) {
    int8_t b[64];
    memcpy(b, p->b, 64);
    int to = TO(m), from = FROM(m), gain[40], d = 0;
    gain[0] = SV[TYP(b[to])];
    if (FLAG(m) & F_EP) gain[0] = 100;
    int av = SV[TYP(b[from])], c = p->side ^ 1;
    b[from] = 0;
    for (;;) {
        int sq = lva(b, to, c);
        if (sq < 0 || d >= 38) break;
        d++;
        gain[d] = av - gain[d - 1];
        av = SV[TYP(b[sq])];
        b[sq] = 0;
        c ^= 1;
    }
    while (d > 0) { if (-gain[d] < gain[d - 1]) gain[d - 1] = -gain[d]; d--; }
    return gain[0];
}

static void scoremoves(const Pos *p, Move *l, int n, int ttm, int ply) {
    for (int i = 0; i < n; i++) {
        int m = l[i].m;
        int cap = p->b[TO(m)];
        if (m == ttm) l[i].s = 1 << 30;
        else if (cap || (FLAG(m) & F_EP)) {
            l[i].s = (1 << 24) + VMG[TYP(cap) ? TYP(cap) : P] * 16 - TYP(p->b[FROM(m)]);
            if (SV[TYP(p->b[FROM(m)])] > SV[TYP(cap)] && see(p, m) < 0) l[i].s -= (1 << 25);
        }
        else if (PROMO(m)) l[i].s = (1 << 24) + (PROMO(m) == Q ? 900 * 16 : -1000);
        else if (ply < MAXPLY && m == killers[ply][0]) l[i].s = (1 << 23);
        else if (ply < MAXPLY && m == killers[ply][1]) l[i].s = (1 << 23) - 1;
        else l[i].s = hist[p->b[FROM(m)]][TO(m)];
    }
}

static int pick(Move *l, int n, int i) {
    int b = i;
    for (int j = i + 1; j < n; j++) if (l[j].s > l[b].s) b = j;
    Move t = l[i]; l[i] = l[b]; l[b] = t;
    return l[i].m;
}

static int qsearch(const Pos *p, int alpha, int beta, int ply) {
    nodes++; checktime();
    if (stopflag) return 0;
    if (ply >= MAXPLY - 1) return eval(p);
    int inC = incheck(p), best, stand = 0;
    if (!inC) {
        stand = eval(p);
        if (stand >= beta) return stand;
        if (stand > alpha) alpha = stand;
        best = stand;
    } else best = -MATE + ply;
    Move l[256];
    int n = gen(p, l, !inC), legal = 0;
    scoremoves(p, l, n, 0, MAXPLY);
    for (int i = 0; i < n; i++) {
        int m = pick(l, n, i);
        if (!inC && !PROMO(m)) {
            int cap = TYP(p->b[TO(m)]);
            if (stand + VEG[cap ? cap : P] + 200 < alpha) continue;
            if (l[i].s < 0) continue;
        }
        Pos c;
        if (!make(p, m, &c)) continue;
        legal++;
        int s = -qsearch(&c, -beta, -alpha, ply + 1);
        if (stopflag) return 0;
        if (s > best) {
            best = s;
            if (s > alpha) { alpha = s; if (s >= beta) break; }
        }
    }
    if (inC && !legal) return -MATE + ply;
    return best;
}

static int nonpawn(const Pos *p, int c) {
    for (int s = 0; s < 64; s++) {
        int pc = p->b[s];
        if (pc && COL(pc) == c && TYP(pc) != P && TYP(pc) != K) return 1;
    }
    return 0;
}

static int lmrt[64][64];
static int search(const Pos *p, int depth, int alpha, int beta, int ply, int donull) {
    keys[ply] = p->key;
    if (ply && (p->half >= 100 || isrep(p, ply))) return 0;
    if (ply >= MAXPLY - 2) return eval(p);
    int inC = incheck(p);
    if (inC) depth++;
    if (depth <= 0) return qsearch(p, alpha, beta, ply);
    nodes++; checktime();
    if (stopflag) return 0;
    int pv = beta - alpha > 1;
    /* mate distance pruning */
    int ma = -MATE + ply, mb = MATE - ply - 1;
    if (ma > alpha) alpha = ma;
    if (mb < beta) beta = mb;
    if (alpha >= beta) return alpha;

    TTE *e = &tt[p->key & ((1u << TTBITS) - 1)];
    int ttm = 0;
    if (e->key == p->key) {
        ttm = e->move;
        int s = e->score;
        if (s > MATE - 300) s -= ply; else if (s < -MATE + 300) s += ply;
        if (!pv && e->depth >= depth) {
            if (e->flag == 0 || (e->flag == 1 && s >= beta) || (e->flag == 2 && s <= alpha)) return s;
        }
    }
    int ev = 0;
    if (!inC) ev = eval(p);
    if (!pv && !inC) {
        if (depth <= 3 && ev - 110 * depth >= beta && abs(beta) < MATE - 300) return ev - 110 * depth;
        if (donull && depth >= 3 && ev >= beta && nonpawn(p, p->side)) {
            Pos c = *p;
            c.side ^= 1; c.key ^= zside;
            if (c.ep >= 0) { c.key ^= zep[c.ep & 7]; c.ep = -1; }
            c.half++;
            int R0 = 2 + depth / 4;
            int s = -search(&c, depth - 1 - R0, -beta, -beta + 1, ply + 1, 0);
            if (stopflag) return 0;
            if (s >= beta) return s > MATE - 300 ? beta : s;
        }
    }
    Move l[256];
    int n = gen(p, l, 0);
    scoremoves(p, l, n, ttm, ply);
    int best = -INF, bestm = 0, legal = 0, oalpha = alpha;
    for (int i = 0; i < n; i++) {
        int m = pick(l, n, i);
        Pos c;
        if (!make(p, m, &c)) continue;
        legal++;
        int quiet = !p->b[TO(m)] && !PROMO(m) && !(FLAG(m) & F_EP);
        int gc = incheck(&c);
        /* futility for quiet moves at low depth */
        if (!pv && !inC && quiet && !gc && legal > 1 && depth <= 2 && ev + 150 * depth < alpha) continue;
        if (!pv && !inC && quiet && !gc && depth <= 3 && legal > 4 + depth * depth * 2) continue;
        int s;
        if (legal == 1) s = -search(&c, depth - 1, -beta, -alpha, ply + 1, 1);
        else {
            int red = 0;
            if (depth >= 3 && quiet && !inC && !gc && legal > 3) {
                red = lmrt[depth < 64 ? depth : 63][legal < 64 ? legal : 63];
                if (pv) red--;
                if (l[i].s >= (1 << 23) - 1) red--;
                if (red > depth - 2) red = depth - 2;
                if (red < 0) red = 0;
            }
            s = -search(&c, depth - 1 - red, -alpha - 1, -alpha, ply + 1, 1);
            if (s > alpha && red) s = -search(&c, depth - 1, -alpha - 1, -alpha, ply + 1, 1);
            if (s > alpha && s < beta) s = -search(&c, depth - 1, -beta, -alpha, ply + 1, 1);
        }
        if (stopflag) return 0;
        if (s > best) {
            best = s; bestm = m;
            if (s > alpha) {
                alpha = s;
                if (s >= beta) {
                    if (quiet) {
                        if (killers[ply][0] != m) { killers[ply][1] = killers[ply][0]; killers[ply][0] = m; }
                        int *h = &hist[p->b[FROM(m)]][TO(m)];
                        *h += depth * depth;
                        if (*h > (1 << 20)) for (int a = 0; a < 16; a++) for (int b2 = 0; b2 < 64; b2++) hist[a][b2] /= 2;
                    }
                    break;
                }
            }
        }
    }
    if (!legal) return inC ? -MATE + ply : 0;
    int ss = best;
    if (ss > MATE - 300) ss += ply; else if (ss < -MATE + 300) ss -= ply;
    e->key = p->key; e->move = bestm; e->score = (int16_t)ss; e->depth = (int8_t)depth;
    e->flag = best >= beta ? 1 : (best > oalpha ? 0 : 2);
    return best;
}

/* ---------------- interface ---------------- */
static int parse(const char *str, Pos *p) {
    memset(p, 0, sizeof *p);
    char f[5][128];
    int k = sscanf(str, "%127s %127s %127s %127s %127s", f[0], f[1], f[2], f[3], f[4]);
    if (k < 2) return 0;
    int r = 7, c = 0;
    for (const char *s = f[0]; *s; s++) {
        if (*s == '/') { r--; c = 0; continue; }
        if (r < 0 || c > 7) return 0;
        int pc = 0;
        switch (*s) {
        case 'M': pc = P; break; case 'C': pc = N; break; case 'E': pc = B; break;
        case 'B': pc = R; break; case 'S': pc = Q; break; case 'L': pc = K; break;
        case 'm': pc = P | 8; break; case 'c': pc = N | 8; break; case 'e': pc = B | 8; break;
        case 'b': pc = R | 8; break; case 's': pc = Q | 8; break; case 'l': pc = K | 8; break;
        default: pc = 0;
        }
        if (pc && *s != '.') p->b[r * 8 + c] = pc;
        if (TYP(pc) == K) p->ksq[COL(pc)] = r * 8 + c;
        c++;
    }
    p->side = f[1][0] == 'I' ? 1 : 0;
    p->castle = 0;
    if (k >= 3) for (const char *s = f[2]; *s; s++) {
        if (*s == 'A') p->castle |= 1; if (*s == 'H') p->castle |= 2;
        if (*s == 'a') p->castle |= 4; if (*s == 'h') p->castle |= 8;
    }
    p->ep = -1;
    if (k >= 4 && f[3][0] >= '1' && f[3][0] <= '8') p->ep = (f[3][1] - '1') * 8 + (f[3][0] - '1');
    p->half = k >= 5 ? atoi(f[4]) : 0;
    p->key = fullkey(p);
    return 1;
}

static void mstr(int m, char *buf) {
    int f = FROM(m), t = TO(m);
    sprintf(buf, "%d%d-%d%d", (f & 7) + 1, (f >> 3) + 1, (t & 7) + 1, (t >> 3) + 1);
    if (PROMO(m)) {
        const char *L = "..CEBS";
        int n = (int)strlen(buf);
        buf[n] = '='; buf[n + 1] = L[PROMO(m)]; buf[n + 2] = 0;
    }
}

typedef struct { int m, score, cur; } Root;

static long long perft(const Pos *p, int d) {
    Move l[256]; int n = gen(p, l, 0); long long t = 0;
    for (int i = 0; i < n; i++) { Pos c; if (!make(p, l[i].m, &c)) continue;
        if (c.key != fullkey(&c)) { fprintf(stderr, "key mismatch\n"); exit(1); }
        t += d > 1 ? perft(&c, d - 1) : 1; }
    return t;
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: engine move|analyze \"<pos>\" <ms>\n"); return 1; }
    int ms = argc >= 4 ? atoi(argv[3]) : 1000;
    if (ms <= 0) ms = 1000;
    tstart = now();
    init();
    Pos root;
    if (!parse(argv[2], &root)) { fprintf(stderr, "bad position\n"); return 1; }
    for (int a = 1; a < 64; a++) for (int b2 = 1; b2 < 64; b2++) lmrt[a][b2] = (int)(0.75 + log(a) * log(b2) / 2.25);
    tt = calloc((size_t)1 << TTBITS, sizeof(TTE));
    if (!tt) return 1;
    if (!strcmp(argv[1], "perft")) { printf("%lld\n", perft(&root, ms)); return 0; }
    int analyze = strcmp(argv[1], "analyze") == 0;
    hardlim = ms * 0.82 - 40;
    if (hardlim < ms * 0.4) hardlim = ms * 0.4;
    double soft = ms * 0.42;

    Move l[256];
    Root rm[256];
    int n = gen(&root, l, 0), nr = 0;
    for (int i = 0; i < n; i++) {
        Pos c;
        if (make(&root, l[i].m, &c)) { rm[nr].m = l[i].m; rm[nr].score = 0; rm[nr].cur = 0; nr++; }
    }
    if (!nr) { printf("0000\n"); return 0; }
    /* initial ordering by capture value */
    scoremoves(&root, l, 0, 0, 0);
    for (int d = 1; d < MAXPLY - 10; d++) {
        canstop = d > 1;
        for (int i = 0; i < nr; i++) {
            Pos c;
            make(&root, rm[i].m, &c);
            keys[0] = root.key;
            int s;
            if (d >= 4 && abs(rm[i].score) < MATE - 300) {
                int lo = rm[i].score - 50, hi = rm[i].score + 50;
                s = -search(&c, d - 1, -hi, -lo, 1, 1);
                if (!stopflag && (s <= lo || s >= hi)) s = -search(&c, d - 1, -INF, INF, 1, 1);
            } else s = -search(&c, d - 1, -INF, INF, 1, 1);
            if (stopflag) break;
            rm[i].cur = s;
        }
        if (stopflag) break;
        for (int i = 0; i < nr; i++) rm[i].score = rm[i].cur;
        /* stable insertion sort by score desc */
        for (int i = 1; i < nr; i++) {
            Root t = rm[i]; int j = i - 1;
            while (j >= 0 && rm[j].score < t.score) { rm[j + 1] = rm[j]; j--; }
            rm[j + 1] = t;
        }
        if (getenv("TCDEBUG")) fprintf(stderr, "depth %d nodes %lld time %.0f best %d\n", d, nodes, now() - tstart, rm[0].score);
        if (now() - tstart > soft) break;
        if (nr == 1 && d >= 4) break;
        if (rm[0].score > MATE - 100 && d > 2 * (MATE - rm[0].score) + 2) break;
    }
    char buf[16];
    if (analyze) {
        for (int i = 0; i < nr; i++) { mstr(rm[i].m, buf); printf("%s %d\n", buf, rm[i].score); }
    } else {
        mstr(rm[0].m, buf); printf("%s\n", buf);
    }
    return 0;
}

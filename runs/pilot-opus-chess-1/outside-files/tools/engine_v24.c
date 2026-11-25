/* Simple chess engine: 10x12 mailbox, alpha-beta with exact per-move root scores. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <math.h>
#ifndef KS_NUM
#define KS_NUM 8
#endif
#ifndef LMR_DIV
#define LMR_DIV 1.9
#endif
#ifndef RFP_M
#define RFP_M 75
#endif
#ifndef MOBW
#define MOBW 4
#endif
#ifndef PASSW
#define PASSW 4
#endif

enum { EMPTY = 0, P = 1, N = 2, B = 3, R = 4, Q = 5, K = 6 };
#define OFF 0x40
#define WHITE 0
#define BLACK 1
#define COL(p) ((p) >> 3)
#define TYP(p) ((p) & 7)
#define INF 32500
#define MATE 32000
#define MAXPLY 128

#define FROM(m) ((m) & 127)
#define TO(m) (((m) >> 7) & 127)
#define PROMO(m) (((m) >> 14) & 7)
#define FLAGS(m) (((m) >> 17) & 7)
#define F_EP 1
#define F_CASTLE 2
#define F_DOUBLE 4
#define MKMOVE(f, t, p, fl) ((f) | ((t) << 7) | ((p) << 14) | ((fl) << 17))

static int bd[120];
static int side, castle, ep, half, kpos[2];
static uint64_t hash;
static int cmask[120];

static uint64_t zpc[16][120], zside, zcastle[16], zep[120];

typedef struct { int move, cap, castle, ep, half; uint64_t hash; } Undo;
static Undo ustack[1024];
static int usp = 0;
static uint64_t hstack[1024];
static int hsp = 0; /* number of positions in hstack (root included) */

static const int NDIR[8] = {8, 12, 19, 21, -8, -12, -19, -21};
static const int KDIR[8] = {1, 9, 10, 11, -1, -9, -10, -11};
static const int BDIR[4] = {9, 11, -9, -11};
static const int RDIR[4] = {1, 10, -1, -10};

static uint64_t rng = 0x9E3779B97F4A7C15ULL;
static uint64_t rnd64(void) {
    rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return rng;
}

static int SQ(int f, int r) { return 21 + f + 10 * r; }
static int FILEOF(int s) { return (s - 21) % 10; }
static int RANKOF(int s) { return (s - 21) / 10; }
static int S64(int s) { return FILEOF(s) + 8 * RANKOF(s); }

static void init_tables(void) {
    for (int p = 0; p < 16; p++) for (int s = 0; s < 120; s++) zpc[p][s] = rnd64();
    zside = rnd64();
    for (int i = 0; i < 16; i++) zcastle[i] = rnd64();
    for (int s = 0; s < 120; s++) zep[s] = rnd64();
    for (int s = 0; s < 120; s++) cmask[s] = 15;
    cmask[SQ(0, 0)] &= ~2; cmask[SQ(4, 0)] &= ~3; cmask[SQ(7, 0)] &= ~1;
    cmask[SQ(0, 7)] &= ~8; cmask[SQ(4, 7)] &= ~12; cmask[SQ(7, 7)] &= ~4;
}

static uint64_t compute_hash(void) {
    uint64_t h = 0;
    for (int s = 21; s < 99; s++) if (bd[s] != OFF && bd[s] != EMPTY) h ^= zpc[bd[s]][s];
    if (side) h ^= zside;
    h ^= zcastle[castle];
    if (ep) h ^= zep[ep];
    return h;
}

static int parse_fen(const char *fen) {
    for (int i = 0; i < 120; i++) bd[i] = OFF;
    for (int r = 0; r < 8; r++) for (int f = 0; f < 8; f++) bd[SQ(f, r)] = EMPTY;
    int r = 7, f = 0;
    const char *p = fen;
    for (; *p && *p != ' '; p++) {
        char c = *p;
        if (c == '/') { r--; f = 0; continue; }
        if (c >= '1' && c <= '8') { f += c - '0'; continue; }
        int col = (c >= 'a') ? BLACK : WHITE;
        int t = 0;
        switch (c | 32) { case 'p': t = P; break; case 'n': t = N; break; case 'b': t = B; break;
            case 'r': t = R; break; case 'q': t = Q; break; case 'k': t = K; break; }
        if (!t || f > 7 || r < 0) return 0;
        bd[SQ(f, r)] = col * 8 + t;
        if (t == K) kpos[col] = SQ(f, r);
        f++;
    }
    while (*p == ' ') p++;
    side = (*p == 'b') ? BLACK : WHITE;
    if (*p) p++;
    while (*p == ' ') p++;
    castle = 0;
    for (; *p && *p != ' '; p++) {
        if (*p == 'K') castle |= 1; else if (*p == 'Q') castle |= 2;
        else if (*p == 'k') castle |= 4; else if (*p == 'q') castle |= 8;
    }
    while (*p == ' ') p++;
    ep = 0;
    if (*p && *p != '-') { ep = SQ(p[0] - 'a', p[1] - '1'); p += 2; }
    else if (*p) p++;
    while (*p == ' ') p++;
    half = 0;
    if (*p) half = atoi(p);
    hash = compute_hash();
    return 1;
}

static int attacked(int sq, int by) {
    if (by == WHITE) {
        if (bd[sq - 9] == P || bd[sq - 11] == P) return 1;
    } else {
        if (bd[sq + 9] == 8 + P || bd[sq + 11] == 8 + P) return 1;
    }
    int kn = by * 8 + N, kg = by * 8 + K, bi = by * 8 + B, ro = by * 8 + R, qu = by * 8 + Q;
    for (int i = 0; i < 8; i++) {
        if (bd[sq + NDIR[i]] == kn) return 1;
        if (bd[sq + KDIR[i]] == kg) return 1;
    }
    for (int i = 0; i < 4; i++) {
        int d = BDIR[i], s = sq + d;
        while (bd[s] == EMPTY) s += d;
        if (bd[s] == bi || bd[s] == qu) return 1;
        d = RDIR[i]; s = sq + d;
        while (bd[s] == EMPTY) s += d;
        if (bd[s] == ro || bd[s] == qu) return 1;
    }
    return 0;
}

static int in_check(int c) { return attacked(kpos[c], c ^ 1); }

/* make move; returns 0 (and undoes) if illegal */
static void unmake(void);
static int make(int m) {
    Undo *u = &ustack[usp++];
    u->move = m; u->castle = castle; u->ep = ep; u->half = half; u->hash = hash;
    int from = FROM(m), to = TO(m), fl = FLAGS(m), pr = PROMO(m);
    int pc = bd[from];
    int cap = bd[to];
    hash ^= zcastle[castle];
    if (ep) hash ^= zep[ep];
    if (fl & F_EP) {
        int cs = to + (side == WHITE ? -10 : 10);
        cap = bd[cs];
        hash ^= zpc[cap][cs];
        bd[cs] = EMPTY;
    } else if (cap) {
        hash ^= zpc[cap][to];
    }
    u->cap = cap;
    hash ^= zpc[pc][from];
    bd[from] = EMPTY;
    int np = pr ? side * 8 + pr : pc;
    bd[to] = np;
    hash ^= zpc[np][to];
    if (fl & F_CASTLE) {
        int rf, rt;
        if (FILEOF(to) == 6) { rf = to + 1; rt = to - 1; } else { rf = to - 2; rt = to + 1; }
        int rk = bd[rf];
        bd[rf] = EMPTY; bd[rt] = rk;
        hash ^= zpc[rk][rf] ^ zpc[rk][rt];
    }
    if (TYP(pc) == K) kpos[side] = to;
    if (TYP(pc) == P || cap) half = 0; else half++;
    ep = 0;
    if (fl & F_DOUBLE) {
        int e = (from + to) / 2;
        int ep_pawn = (side ^ 1) * 8 + P;
        if (bd[to - 1] == ep_pawn || bd[to + 1] == ep_pawn) ep = e;
    }
    if (ep) hash ^= zep[ep];
    castle &= cmask[from] & cmask[to];
    hash ^= zcastle[castle];
    side ^= 1;
    hash ^= zside;
    hstack[hsp++] = hash;
    if (in_check(side ^ 1)) { unmake(); return 0; }
    return 1;
}

static void unmake(void) {
    Undo *u = &ustack[--usp];
    hsp--;
    side ^= 1;
    int m = u->move;
    int from = FROM(m), to = TO(m), fl = FLAGS(m), pr = PROMO(m);
    int pc = bd[to];
    if (pr) pc = side * 8 + P;
    bd[from] = pc;
    if (fl & F_EP) {
        bd[to] = EMPTY;
        bd[to + (side == WHITE ? -10 : 10)] = u->cap;
    } else bd[to] = u->cap;
    if (fl & F_CASTLE) {
        int rf, rt;
        if (FILEOF(to) == 6) { rf = to + 1; rt = to - 1; } else { rf = to - 2; rt = to + 1; }
        bd[rf] = bd[rt]; bd[rt] = EMPTY;
    }
    if (TYP(pc) == K) kpos[side] = from;
    castle = u->castle; ep = u->ep; half = u->half; hash = u->hash;
}

static void make_null(void) {
    Undo *u = &ustack[usp++];
    u->move = 0; u->castle = castle; u->ep = ep; u->half = half; u->hash = hash;
    if (ep) hash ^= zep[ep];
    ep = 0; half++;
    side ^= 1; hash ^= zside;
    hstack[hsp++] = hash;
}
static void unmake_null(void) {
    Undo *u = &ustack[--usp];
    hsp--;
    side ^= 1;
    castle = u->castle; ep = u->ep; half = u->half; hash = u->hash;
}

typedef struct { int m; int s; } MoveS;

static void add(MoveS *l, int *n, int m) { l[*n].m = m; l[*n].s = 0; (*n)++; }

static void add_pawn(MoveS *l, int *n, int f, int t, int fl, int caponly) {
    int r = RANKOF(t);
    if (r == 7 || r == 0) {
        add(l, n, MKMOVE(f, t, Q, fl));
        if (!caponly) {
            add(l, n, MKMOVE(f, t, N, fl));
            add(l, n, MKMOVE(f, t, R, fl));
            add(l, n, MKMOVE(f, t, B, fl));
        }
    } else add(l, n, MKMOVE(f, t, 0, fl));
}

/* caponly: captures + queen promotions */
static int gen(MoveS *l, int caponly) {
    int n = 0, us = side, them = side ^ 1;
    for (int s = 21; s < 99; s++) {
        int pc = bd[s];
        if (pc == OFF || pc == EMPTY || COL(pc) != us) continue;
        int t = TYP(pc);
        if (t == P) {
            int dir = us == WHITE ? 10 : -10;
            int startr = us == WHITE ? 1 : 6;
            int to = s + dir;
            int promo = RANKOF(to) == 0 || RANKOF(to) == 7;
            if (bd[to] == EMPTY) {
                if (!caponly || promo) add_pawn(l, &n, s, to, 0, caponly);
                if (!caponly && RANKOF(s) == startr && bd[to + dir] == EMPTY)
                    add(l, &n, MKMOVE(s, to + dir, 0, F_DOUBLE));
            }
            for (int k = -1; k <= 1; k += 2) {
                int c = to + k;
                if (bd[c] != OFF && bd[c] != EMPTY && COL(bd[c]) == them) add_pawn(l, &n, s, c, 0, caponly);
                else if (c == ep && ep) add(l, &n, MKMOVE(s, c, 0, F_EP));
            }
        } else if (t == N || t == K) {
            const int *d = t == N ? NDIR : KDIR;
            for (int i = 0; i < 8; i++) {
                int to = s + d[i];
                int x = bd[to];
                if (x == OFF) continue;
                if (x == EMPTY) { if (!caponly) add(l, &n, MKMOVE(s, to, 0, 0)); }
                else if (COL(x) == them) add(l, &n, MKMOVE(s, to, 0, 0));
            }
        } else {
            for (int i = 0; i < 8; i++) {
                int d;
                if (t == B) { if (i >= 4) break; d = BDIR[i]; }
                else if (t == R) { if (i >= 4) break; d = RDIR[i]; }
                else d = KDIR[i];
                int to = s + d;
                for (;;) {
                    int x = bd[to];
                    if (x == OFF) break;
                    if (x == EMPTY) { if (!caponly) add(l, &n, MKMOVE(s, to, 0, 0)); }
                    else { if (COL(x) == them) add(l, &n, MKMOVE(s, to, 0, 0)); break; }
                    to += d;
                }
            }
        }
    }
    if (!caponly) {
        if (us == WHITE) {
            int e = SQ(4, 0);
            if (bd[e] == K) {
                if ((castle & 1) && bd[e + 1] == EMPTY && bd[e + 2] == EMPTY && bd[e + 3] == R &&
                    !attacked(e, BLACK) && !attacked(e + 1, BLACK) && !attacked(e + 2, BLACK))
                    add(l, &n, MKMOVE(e, e + 2, 0, F_CASTLE));
                if ((castle & 2) && bd[e - 1] == EMPTY && bd[e - 2] == EMPTY && bd[e - 3] == EMPTY && bd[e - 4] == R &&
                    !attacked(e, BLACK) && !attacked(e - 1, BLACK) && !attacked(e - 2, BLACK))
                    add(l, &n, MKMOVE(e, e - 2, 0, F_CASTLE));
            }
        } else {
            int e = SQ(4, 7);
            if (bd[e] == 8 + K) {
                if ((castle & 4) && bd[e + 1] == EMPTY && bd[e + 2] == EMPTY && bd[e + 3] == 8 + R &&
                    !attacked(e, WHITE) && !attacked(e + 1, WHITE) && !attacked(e + 2, WHITE))
                    add(l, &n, MKMOVE(e, e + 2, 0, F_CASTLE));
                if ((castle & 8) && bd[e - 1] == EMPTY && bd[e - 2] == EMPTY && bd[e - 3] == EMPTY && bd[e - 4] == 8 + R &&
                    !attacked(e, WHITE) && !attacked(e - 1, WHITE) && !attacked(e - 2, WHITE))
                    add(l, &n, MKMOVE(e, e - 2, 0, F_CASTLE));
            }
        }
    }
    return n;
}

/* ---------------- Evaluation ---------------- */
static const int MATMG[7] = {0, 82, 337, 365, 477, 1025, 0};
static const int MATEG[7] = {0, 94, 281, 297, 512, 936, 0};
static const int PHASEW[7] = {0, 0, 1, 1, 2, 4, 0};


static const int MG_P[64] = {
      0,   0,   0,   0,   0,   0,  0,   0,
     98, 134,  61,  95,  68, 126, 34, -11,
     -6,   7,  26,  31,  65,  56, 25, -20,
    -14,  13,   6,  21,  23,  12, 17, -23,
    -27,  -2,  -5,  12,  17,   6, 10, -25,
    -26,  -4,  -4, -10,   3,   3, 33, -12,
    -35,  -1, -20, -23, -15,  24, 38, -22,
      0,   0,   0,   0,   0,   0,  0,   0};
static const int EG_P[64] = {
      0,   0,   0,   0,   0,   0,   0,   0,
    178, 173, 158, 134, 147, 132, 165, 187,
     94, 100,  85,  67,  56,  53,  82,  84,
     32,  24,  13,   5,  -2,   4,  17,  17,
     13,   9,  -3,  -7,  -7,  -8,   3,  -1,
      4,   7,  -6,   1,   0,  -5,  -1,  -8,
     13,   8,   8,  10,  13,   0,   2,  -7,
      0,   0,   0,   0,   0,   0,   0,   0};
static const int MG_N[64] = {
    -167, -89, -34, -49,  61, -97, -15, -107,
     -73, -41,  72,  36,  23,  62,   7,  -17,
     -47,  60,  37,  65,  84, 129,  73,   44,
      -9,  17,  19,  53,  37,  69,  18,   22,
     -13,   4,  16,  13,  28,  19,  21,   -8,
     -23,  -9,  12,  10,  19,  17,  25,  -16,
     -29, -53, -12,  -3,  -1,  18, -14,  -19,
    -105, -21, -58, -33, -17, -28, -19,  -23};
static const int EG_N[64] = {
    -58, -38, -13, -28, -31, -27, -63, -99,
    -25,  -8, -25,  -2,  -9, -25, -24, -52,
    -24, -20,  10,   9,  -1,  -9, -19, -41,
    -17,   3,  22,  22,  22,  11,   8, -18,
    -18,  -6,  16,  25,  16,  17,   4, -18,
    -23,  -3,  -1,  15,  10,  -3, -20, -22,
    -42, -20, -10,  -5,  -2, -20, -23, -44,
    -29, -51, -23, -15, -22, -18, -50, -64};
static const int MG_B[64] = {
    -29,   4, -82, -37, -25, -42,   7,  -8,
    -26,  16, -18, -13,  30,  59,  18, -47,
    -16,  37,  43,  40,  35,  50,  37,  -2,
     -4,   5,  19,  50,  37,  37,   7,  -2,
     -6,  13,  13,  26,  34,  12,  10,   4,
      0,  15,  15,  15,  14,  27,  18,  10,
      4,  15,  16,   0,   7,  21,  33,   1,
    -33,  -3, -14, -21, -13, -12, -39, -21};
static const int EG_B[64] = {
    -14, -21, -11,  -8, -7,  -9, -17, -24,
     -8,  -4,   7, -12, -3, -13,  -4, -14,
      2,  -8,   0,  -1, -2,   6,   0,   4,
     -3,   9,  12,   9, 14,  10,   3,   2,
     -6,   3,  13,  19,  7,  10,  -3,  -9,
    -12,  -3,   8,  10, 13,   3,  -7, -15,
    -14, -18,  -7,  -1,  4,  -9, -15, -27,
    -23,  -9, -23,  -5, -9, -16,  -5, -17};
static const int MG_R[64] = {
     32,  42,  32,  51, 63,  9,  31,  43,
     27,  32,  58,  62, 80, 67,  26,  44,
     -5,  19,  26,  36, 17, 45,  61,  16,
    -24, -11,   7,  26, 24, 35,  -8, -20,
    -36, -26, -12,  -1,  9, -7,   6, -23,
    -45, -25, -16, -17,  3,  0,  -5, -33,
    -44, -16, -20,  -9, -1, 11,  -6, -71,
    -19, -13,   1,  17, 16,  7, -37, -26};
static const int EG_R[64] = {
    13, 10, 18, 15, 12,  12,   8,   5,
    11, 13, 13, 11, -3,   3,   8,   3,
     7,  7,  7,  5,  4,  -3,  -5,  -3,
     4,  3, 13,  1,  2,   1,  -1,   2,
     3,  5,  8,  4, -5,  -6,  -8, -11,
    -4,  0, -5, -1, -7, -12,  -8, -16,
    -6, -6,  0,  2, -9,  -9, -11,  -3,
    -9,  2,  3, -1, -5, -13,   4, -20};
static const int MG_Q[64] = {
    -28,   0,  29,  12,  59,  44,  43,  45,
    -24, -39,  -5,   1, -16,  57,  28,  54,
    -13, -17,   7,   8,  29,  56,  47,  57,
    -27, -27, -16, -16,  -1,  17,  -2,   1,
     -9, -26,  -9, -10,  -2,  -4,   3,  -3,
    -14,   2, -11,  -2,  -5,   2,  14,   5,
    -35,  -8,  11,   2,   8,  15,  -3,   1,
     -1, -18,  -9,  10, -15, -25, -31, -50};
static const int EG_Q[64] = {
     -9,  22,  22,  27,  27,  19,  10,  20,
    -17,  20,  32,  41,  58,  25,  30,   0,
    -20,   6,   9,  49,  47,  35,  19,   9,
      3,  22,  24,  45,  57,  40,  57,  36,
    -18,  28,  19,  47,  31,  34,  39,  23,
    -16, -27,  15,   6,   9,  17,  10,   5,
    -22, -23, -30, -16, -16, -23, -36, -32,
    -33, -28, -22, -43,  -5, -32, -20, -41};
static const int MG_K[64] = {
    -65,  23,  16, -15, -56, -34,   2,  13,
     29,  -1, -20,  -7,  -8,  -4, -38, -29,
     -9,  24,   2, -16, -20,   6,  22, -22,
    -17, -20, -12, -27, -30, -25, -14, -36,
    -49,  -1, -27, -39, -46, -44, -33, -51,
    -14, -14, -22, -46, -44, -30, -15, -27,
      1,   7,  -8, -64, -43, -16,   9,   8,
    -15,  36,  12, -54,   8, -28,  24,  14};
static const int EG_K[64] = {
    -74, -35, -18, -18, -11,  15,   4, -17,
    -12,  17,  14,  17,  17,  38,  23,  11,
     10,  17,  23,  15,  20,  45,  44,  13,
     -8,  22,  24,  27,  26,  33,  26,   3,
    -18,  -4,  21,  24,  27,  23,   9, -11,
    -19,  -3,  11,  21,  23,  16,   7,  -9,
    -27, -11,   4,  13,  14,   4,  -5, -17,
    -53, -34, -21, -11, -28, -14, -24, -43};

static const int PASS_MG[8] = {0, 5, 10, 15, 25, 40, 60, 0};
static const int PASS_EG[8] = {0, 10, 20, 35, 60, 95, 140, 0};

static int evaluate_raw(void);
#define EC_BITS 18
static uint64_t ec_key[1 << EC_BITS];
static int ec_val[1 << EC_BITS];
static int evaluate(void) {
    unsigned i = (unsigned)(hash & ((1u << EC_BITS) - 1));
    if (ec_key[i] == hash) return ec_val[i];
    int v = evaluate_raw();
    ec_key[i] = hash; ec_val[i] = v;
    return v;
}
static int kdist(int a, int b) {
    int df = abs(FILEOF(a) - FILEOF(b)), dr = abs(RANKOF(a) - RANKOF(b));
    return df > dr ? df : dr;
}
static int evaluate_raw(void) {
    int mg[2] = {0, 0}, eg[2] = {0, 0};
    int phase = 0;
    int pcount[2][8], pmin[2][8], pmax[2][8];
    int npcs[2][7];
    memset(npcs, 0, sizeof npcs);
    for (int c = 0; c < 2; c++) for (int f = 0; f < 8; f++) { pcount[c][f] = 0; pmin[c][f] = 8; pmax[c][f] = -1; }
    for (int s = 21; s < 99; s++) {
        int pc = bd[s];
        if (pc == OFF || pc == EMPTY) continue;
        if (TYP(pc) == P) {
            int c = COL(pc), f = FILEOF(s), r = RANKOF(s);
            pcount[c][f]++;
            if (r < pmin[c][f]) pmin[c][f] = r;
            if (r > pmax[c][f]) pmax[c][f] = r;
        }
    }
    static unsigned char zone[2][120];
    memset(zone, 0, sizeof zone);
    for (int c = 0; c < 2; c++) {
        zone[c][kpos[c]] = 1;
        for (int i = 0; i < 8; i++) zone[c][kpos[c] + KDIR[i]] = 1;
    }
    int units[2] = {0, 0}, acnt[2] = {0, 0};
    static unsigned char patt[2][120];
    memset(patt, 0, sizeof patt);
    for (int s = 21; s < 99; s++) {
        if (bd[s] == P) { patt[0][s + 9] = 1; patt[0][s + 11] = 1; }
        else if (bd[s] == 8 + P) { patt[1][s - 9] = 1; patt[1][s - 11] = 1; }
    }
    for (int s = 21; s < 99; s++) {
        int pc = bd[s];
        if (pc == OFF || pc == EMPTY) continue;
        int c = COL(pc), t = TYP(pc);
        int zc = 0;
        const unsigned char *ez = zone[c ^ 1];
        const unsigned char *ep_att = patt[c ^ 1];
        if (t != P && t != K) {
            int ep_ = (c ^ 1) * 8 + P;
            int hit = c == WHITE ? (bd[s + 9] == ep_ || bd[s + 11] == ep_) : (bd[s - 9] == ep_ || bd[s - 11] == ep_);
            if (hit) { int v = MATMG[t] / 8 + 10; mg[c] -= v; eg[c] -= v; }
        }
        int s64 = S64(s);
        int idx = c == WHITE ? (7 - (s64 >> 3)) * 8 + (s64 & 7) : s64;
        int f = FILEOF(s), r = RANKOF(s);
        int rr = c == WHITE ? r : 7 - r;
        npcs[c][t]++;
        mg[c] += MATMG[t]; eg[c] += MATEG[t];
        phase += PHASEW[t];
        int mob = 0;
        switch (t) {
        case P: {
            mg[c] += MG_P[idx]; eg[c] += EG_P[idx];
            int o = c ^ 1;
            int passed = 1;
            for (int ff = f - 1; ff <= f + 1; ff++) {
                if (ff < 0 || ff > 7) continue;
                if (c == WHITE) { if (pmax[o][ff] > r) passed = 0; }
                else { if (pcount[o][ff] && pmin[o][ff] < r) passed = 0; }
            }
            if (passed) {
                mg[c] += PASS_MG[rr] * PASSW / 4; eg[c] += PASS_EG[rr] * PASSW / 8;
                int front = s + (c == WHITE ? 10 : -10);
                if (bd[front] != EMPTY) eg[c] -= PASS_EG[rr] / 3;
                if (rr >= 3) {
                    eg[c] += (kdist(kpos[c ^ 1], front) * 5 - kdist(kpos[c], front) * 2) * (rr - 2);
                }
            }
            int iso = (f == 0 || !pcount[c][f - 1]) && (f == 7 || !pcount[c][f + 1]);
            if (iso) { mg[c] -= 10; eg[c] -= 15; }
            if (pcount[c][f] > 1) { mg[c] -= 6; eg[c] -= 12; }
            {
                int own = c * 8 + P, bk = c == WHITE ? -10 : 10;
                if (bd[s + bk - 1] == own || bd[s + bk + 1] == own || bd[s - 1] == own || bd[s + 1] == own) {
                    mg[c] += 3 + rr * 2; eg[c] += 3 + rr * 3;
                }
            }
            break;
        }
        case N:
            if (rr >= 3 && rr <= 5 && patt[c][s]) {
                int safe = 1, o = c ^ 1;
                for (int ff = f - 1; ff <= f + 1; ff += 2) {
                    if (ff < 0 || ff > 7 || !pcount[o][ff]) continue;
                    if (c == WHITE ? pmax[o][ff] > r : pmin[o][ff] < r) safe = 0;
                }
                if (safe) { mg[c] += 25; eg[c] += 10; }
            }
            mg[c] += MG_N[idx]; eg[c] += EG_N[idx];
            for (int i = 0; i < 8; i++) {
                int x = bd[s + NDIR[i]];
                if ((x == EMPTY || (x != OFF && COL(x) != c)) && !ep_att[s + NDIR[i]]) mob++;
                zc += ez[s + NDIR[i]];
            }
            if (zc) { units[c] += 2 * zc; acnt[c]++; }
            mg[c] += MOBW * 4 * (mob - 4) / 4; eg[c] += MOBW * 4 * (mob - 4) / 4;
            break;
        case B: case R: case Q: {
            const int *pm = t == B ? MG_B : t == R ? MG_R : MG_Q;
            const int *pe = t == B ? EG_B : t == R ? EG_R : EG_Q;
            mg[c] += pm[idx]; eg[c] += pe[idx];
            int nd = t == Q ? 8 : 4;
            for (int i = 0; i < nd; i++) {
                int d = t == B ? BDIR[i] : t == R ? RDIR[i] : KDIR[i];
                int to = s + d;
                while (bd[to] == EMPTY) { mob += !ep_att[to]; zc += ez[to]; to += d; }
                if (bd[to] != OFF) { zc += ez[to]; if (COL(bd[to]) != c && !ep_att[to]) mob++; }
            }
            if (zc) { units[c] += (t == B ? 2 : t == R ? 3 : 5) * zc; acnt[c]++; }
            if (t == B) { mg[c] += MOBW * 5 * (mob - 6) / 4; eg[c] += MOBW * 5 * (mob - 6) / 4; }
            else if (t == R) {
                mg[c] += MOBW * 2 * (mob - 6) / 4; eg[c] += MOBW * 4 * (mob - 6) / 4;
                if (!pcount[c][f]) {
                    if (!pcount[c ^ 1][f]) { mg[c] += 25; eg[c] += 10; }
                    else { mg[c] += 12; eg[c] += 5; }
                }
                if (rr == 6) { mg[c] += 10; eg[c] += 15; }
            } else { mg[c] += MOBW * 1 * (mob - 12) / 4; eg[c] += MOBW * 2 * (mob - 12) / 4; }
            break;
        }
        case K: {
            mg[c] += MG_K[idx]; eg[c] += EG_K[idx];
            if (rr <= 1) {
                int dir = c == WHITE ? 10 : -10;
                for (int ff = f - 1; ff <= f + 1; ff++) {
                    if (ff < 0 || ff > 7) continue;
                    int s1 = SQ(ff, r) + dir;
                    int own = c * 8 + P;
                    if (bd[s1] == own) mg[c] += 12;
                    else if (bd[s1 + dir] == own) mg[c] += 6;
                    else mg[c] -= 12;
                    if (!pcount[c][ff]) mg[c] -= 10;
                }
            }
            break;
        }
        }
    }
    for (int c = 0; c < 2; c++) if (npcs[c][B] >= 2) { mg[c] += 30; eg[c] += 45; }
    for (int c = 0; c < 2; c++) {
        if (acnt[c] >= 2 && npcs[c][Q]) {
            int u = units[c];
            int pen = u * u * KS_NUM / 16;
            if (pen > 500) pen = 500;
            mg[c ^ 1] -= pen;
        }
    }
    if (phase > 24) phase = 24;
    int w = ((mg[0] - mg[1]) * phase + (eg[0] - eg[1]) * (24 - phase)) / 24;
    /* draw-ish material */
    for (int c = 0; c < 2; c++) {
        int sgn = c == WHITE ? 1 : -1;
        if (w * sgn > 0 && npcs[c][P] == 0) {
            int minors = npcs[c][N] + npcs[c][B];
            int heavy = npcs[c][R] * 5 + npcs[c][Q] * 9;
            int ominors = npcs[c ^ 1][N] + npcs[c ^ 1][B];
            int oheavy = npcs[c ^ 1][R] * 5 + npcs[c ^ 1][Q] * 9;
            int mymat = minors * 3 + heavy, omat = ominors * 3 + oheavy;
            if (heavy == 0 && minors <= 1) w = 0;
            else if (heavy == 0 && minors == 2 && npcs[c][B] < 2) w /= 16;
            else if (mymat - omat <= 3) w /= 4;
        }
    }
    int sc = side == WHITE ? w : -w;
    return sc + 10;
}

/* ---------------- Search ---------------- */
typedef struct { uint64_t key; int32_t move; int16_t score; int8_t depth; uint8_t flag; } TTE;
#define TT_BITS 22
static TTE *tt;
#define TT_EXACT 1
#define TT_LOWER 2
#define TT_UPPER 3

static long long nodes;
static int stop_flag;
static double t_start, t_hard;
static int killers[MAXPLY][2];
static int histt[16][120];
static int counter[16][120];
static int cmh[16][64][16][64];
static void hist_upd(int pc, int to, int bonus) {
    int *h = &histt[pc][to];
    *h += bonus - *h * abs(bonus) / 16384;
}
static int *cmh_ptr(int pc, int to) {
    if (usp <= 0 || !ustack[usp - 1].move) return NULL;
    int pm = ustack[usp - 1].move;
    return &cmh[bd[TO(pm)]][S64(TO(pm))][pc][S64(to)];
}
static void cmh_upd(int pc, int to, int bonus) {
    int *h = cmh_ptr(pc, to);
    if (h) *h += bonus - *h * abs(bonus) / 16384;
}

static double now_ms(void) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static void check_time(void) {
    if ((nodes & 1023) == 0 && now_ms() >= t_hard) stop_flag = 1;
}

static int is_repetition(void) {
    /* current hash at hstack[hsp-1] */
    int lim = hsp - 1 - half;
    if (lim < 0) lim = 0;
    for (int i = hsp - 3; i >= lim; i -= 2)
        if (hstack[i] == hash) return 1;
    return 0;
}

static const int SEEV[7] = {0, 100, 320, 330, 500, 900, 20000};
static int lva(int sq, int c, int *from) {
    if (c == WHITE) {
        if (bd[sq - 9] == P) { *from = sq - 9; return P; }
        if (bd[sq - 11] == P) { *from = sq - 11; return P; }
    } else {
        if (bd[sq + 9] == 8 + P) { *from = sq + 9; return P; }
        if (bd[sq + 11] == 8 + P) { *from = sq + 11; return P; }
    }
    for (int i = 0; i < 8; i++) if (bd[sq + NDIR[i]] == c * 8 + N) { *from = sq + NDIR[i]; return N; }
    int bs = 0, rs = 0, qs = 0;
    for (int i = 0; i < 4; i++) {
        int d = BDIR[i], s = sq + d;
        while (bd[s] == EMPTY) s += d;
        if (bd[s] == c * 8 + B && !bs) bs = s;
        if (bd[s] == c * 8 + Q && !qs) qs = s;
        d = RDIR[i]; s = sq + d;
        while (bd[s] == EMPTY) s += d;
        if (bd[s] == c * 8 + R && !rs) rs = s;
        if (bd[s] == c * 8 + Q && !qs) qs = s;
    }
    if (bs) { *from = bs; return B; }
    if (rs) { *from = rs; return R; }
    if (qs) { *from = qs; return Q; }
    for (int i = 0; i < 8; i++) if (bd[sq + KDIR[i]] == c * 8 + K) { *from = sq + KDIR[i]; return K; }
    return 0;
}

static int see(int m) {
    int from = FROM(m), to = TO(m);
    if (FLAGS(m) & (F_EP | F_CASTLE)) return 0;
    int gain[40], rsq[40], rpc[40], nr = 0, d = 0;
    int victim = TYP(bd[to]);
    int cur = TYP(bd[from]);
    int c = COL(bd[from]);
    gain[0] = SEEV[victim];
    if (PROMO(m)) { gain[0] += SEEV[PROMO(m)] - 100; cur = PROMO(m); }
    rsq[nr] = from; rpc[nr] = bd[from]; nr++; bd[from] = EMPTY;
    c ^= 1;
    for (;;) {
        int f;
        int t = lva(to, c, &f);
        if (!t) break;
        d++;
        gain[d] = SEEV[cur] - gain[d - 1];
        cur = t;
        rsq[nr] = f; rpc[nr] = bd[f]; nr++; bd[f] = EMPTY;
        c ^= 1;
        if (d >= 38) break;
    }
    while (nr) { nr--; bd[rsq[nr]] = rpc[nr]; }
    while (d) { if (-gain[d] < gain[d - 1]) gain[d - 1] = -gain[d]; d--; }
    return gain[0];
}

static void score_moves(MoveS *l, int n, int ttm, int ply) {
    int cm = -1;
    if (usp > 0 && ustack[usp - 1].move) { int pm = ustack[usp - 1].move; cm = counter[bd[TO(pm)]][TO(pm)]; }
    for (int i = 0; i < n; i++) {
        int m = l[i].m;
        if (m == ttm) { l[i].s = 2000000; continue; }
        int to = TO(m), from = FROM(m);
        int victim = (FLAGS(m) & F_EP) ? P : TYP(bd[to]);
        if (victim) {
            l[i].s = 1000000 + MATMG[victim] * 10 - TYP(bd[from]);
            if (TYP(bd[from]) > victim && see(m) < 0) l[i].s -= 1200000;
        }
        else if (PROMO(m) == Q) l[i].s = 950000;
        else if (ply < MAXPLY && m == killers[ply][0]) l[i].s = 900000;
        else if (ply < MAXPLY && m == killers[ply][1]) l[i].s = 890000;
        else if (m == cm) l[i].s = 880000;
        else { int *h = cmh_ptr(bd[from], to); l[i].s = histt[bd[from]][to] + (h ? *h : 0); }
    }
}

static int pick(MoveS *l, int n, int i) {
    int b = i;
    for (int j = i + 1; j < n; j++) if (l[j].s > l[b].s) b = j;
    MoveS t = l[i]; l[i] = l[b]; l[b] = t;
    return l[i].m;
}

static int qsearch(int alpha, int beta, int ply) {
    nodes++;
    check_time();
    if (stop_flag) return 0;
    int chk = in_check(side);
    if (ply >= MAXPLY - 1) return evaluate();
    TTE *e = &tt[hash & ((1u << TT_BITS) - 1)];
    int ttm = 0;
    if (e->key == hash) {
        int s = e->score;
        if (s > MATE - 1000) s -= ply; else if (s < -MATE + 1000) s += ply;
        if (e->flag == TT_EXACT || (e->flag == TT_LOWER && s >= beta) || (e->flag == TT_UPPER && s <= alpha)) return s;
        ttm = e->move;
    }
    int oalpha = alpha, bestm = 0;
    int best = -INF;
    if (!chk) {
        int stand = evaluate();
        if (stand >= beta) return stand;
        if (stand > alpha) alpha = stand;
        best = stand;
    }
    MoveS l[256];
    int n = gen(l, !chk);
    score_moves(l, n, ttm, MAXPLY);
    int legal = 0;
    for (int i = 0; i < n; i++) {
        int m = pick(l, n, i);
        if (!chk && !PROMO(m)) {
            int victim = (FLAGS(m) & F_EP) ? P : TYP(bd[TO(m)]);
            if (best + MATEG[victim] + 200 < alpha) continue;
            if (TYP(bd[FROM(m)]) > victim && see(m) < 0) continue;
        }
        if (!make(m)) continue;
        legal++;
        int s = -qsearch(-beta, -alpha, ply + 1);
        unmake();
        if (stop_flag) return 0;
        if (s > best) {
            best = s; bestm = m;
            if (s > alpha) { alpha = s; if (s >= beta) break; }
        }
    }
    if (chk && !legal) return -MATE + ply;
    if (e->key != hash || e->depth <= 0) {
        int ss = best;
        if (ss > MATE - 1000) ss += ply; else if (ss < -MATE + 1000) ss -= ply;
        e->key = hash; e->move = bestm; e->score = (int16_t)ss; e->depth = 0;
        e->flag = best >= beta ? TT_LOWER : best > oalpha ? TT_EXACT : TT_UPPER;
    }
    return best;
}

static int has_pieces(int c) {
    for (int s = 21; s < 99; s++) {
        int p = bd[s];
        if (p != OFF && p != EMPTY && COL(p) == c && TYP(p) != P && TYP(p) != K) return 1;
    }
    return 0;
}

static int lmr_tab[64][64];
static int evst[MAXPLY + 2];
static void init_lmr(void) {
    for (int d = 1; d < 64; d++) for (int m = 1; m < 64; m++) lmr_tab[d][m] = (int)(0.5 + log(d) * log(m) / LMR_DIV);
}

static int search(int depth, int alpha, int beta, int ply, int can_null) {
    if (half >= 100 || is_repetition()) return 0;
    int chk = in_check(side);
    if (chk) depth++;
    if (depth <= 0) return qsearch(alpha, beta, ply);
    nodes++;
    check_time();
    if (stop_flag) return 0;
    if (ply >= MAXPLY - 1) return evaluate();
    /* mate distance pruning */
    if (alpha < -MATE + ply) alpha = -MATE + ply;
    if (beta > MATE - ply - 1) beta = MATE - ply - 1;
    if (alpha >= beta) return alpha;

    int pv = beta - alpha > 1;
    TTE *e = &tt[hash & ((1u << TT_BITS) - 1)];
    int ttm = 0;
    if (e->key == hash) {
        ttm = e->move;
        if (e->depth >= depth) {
            int s = e->score;
            if (s > MATE - 1000) s -= ply; else if (s < -MATE + 1000) s += ply;
            if (e->flag == TT_EXACT || (e->flag == TT_LOWER && s >= beta) || (e->flag == TT_UPPER && s <= alpha))
                if (!pv || e->flag == TT_EXACT) return s;
        }
    }
    if (!ttm && depth >= 5) depth--;
    int stat = chk ? -INF : evaluate();
    evst[ply] = stat;
    int improving = !chk && ply >= 2 && stat > evst[ply - 2];
    if (!chk && !pv) {
        if (depth <= 3 && stat - RFP_M * depth + 40 * improving >= beta && beta < MATE - 1000) return stat;
        if (can_null && depth >= 3 && stat >= beta && has_pieces(side)) {
            int rd = 2 + depth / 4;
            make_null();
            int s = -search(depth - 1 - rd, -beta, -beta + 1, ply + 1, 0);
            unmake_null();
            if (stop_flag) return 0;
            if (s >= beta) return s > MATE - 1000 ? beta : s;
        }
    }
    MoveS l[256];
    int n = gen(l, 0);
    score_moves(l, n, ttm, ply);
    int best = -INF, bestm = 0, legal = 0, oalpha = alpha;
    int quiets[256], nq = 0;
    for (int i = 0; i < n; i++) {
        int m = pick(l, n, i);
        int iscap = bd[TO(m)] != EMPTY || (FLAGS(m) & F_EP) || PROMO(m);
        int piece = bd[FROM(m)];
        /* futility pruning for quiet moves */
        if (!pv && !chk && !iscap && legal > 0 && depth <= 2 && stat + 150 * depth <= alpha) {
            continue;
        }
        if (!pv && !chk && !iscap && depth <= 4 && legal >= (improving ? 4 + 2 * depth * depth : 3 + depth * depth) && best > -MATE + 1000) continue;
        if (!pv && !chk && legal > 0 && depth <= 4 && best > -MATE + 1000 && !PROMO(m)) {
            if (see(m) < (iscap ? -100 * depth : -60 * depth)) continue;
        }
        if (!make(m)) continue;
        legal++;
        int gchk = in_check(side);
        int s;
        if (legal == 1) s = -search(depth - 1, -beta, -alpha, ply + 1, 1);
        else {
            int red = 0;
            if (depth >= 3 && !iscap && !chk && !gchk && legal > 3) {
                red = lmr_tab[depth < 64 ? depth : 63][legal < 64 ? legal : 63];
                if (l[i].s >= 880000) red--;
                else red -= l[i].s / 10000;
                if (pv) red--;
                if (!improving) red++;
                if (red > depth - 2) red = depth - 2;
                if (red < 0) red = 0;
            }
            s = -search(depth - 1 - red, -alpha - 1, -alpha, ply + 1, 1);
            if (s > alpha && red) s = -search(depth - 1, -alpha - 1, -alpha, ply + 1, 1);
            if (s > alpha && s < beta) s = -search(depth - 1, -beta, -alpha, ply + 1, 1);
        }
        unmake();
        if (stop_flag) return 0;
        if (!iscap && nq < 256) quiets[nq++] = m;
        if (s > best) {
            best = s; bestm = m;
            if (s > alpha) {
                alpha = s;
                if (s >= beta) {
                    if (!iscap && ply < MAXPLY) {
                        if (killers[ply][0] != m) { killers[ply][1] = killers[ply][0]; killers[ply][0] = m; }
                        int bonus = depth * depth > 400 ? 400 * 16 : depth * depth * 16;
                        hist_upd(piece, TO(m), bonus);
                        cmh_upd(piece, TO(m), bonus);
                        for (int q = 0; q < nq - 1; q++) {
                            hist_upd(bd[FROM(quiets[q])], TO(quiets[q]), -bonus);
                            cmh_upd(bd[FROM(quiets[q])], TO(quiets[q]), -bonus);
                        }
                        if (usp > 0 && ustack[usp - 1].move) { int pm = ustack[usp - 1].move; counter[bd[TO(pm)]][TO(pm)] = m; }
                    }
                    break;
                }
            }
        }
    }
    if (!legal) {
        if (chk) return -MATE + ply;
        /* all moves might have been futility-pruned: check whether any legal move exists */
        for (int i = 0; i < n; i++) if (make(l[i].m)) { unmake(); return best == -INF ? stat : best; }
        return 0;
    }
    int flag = best >= beta ? TT_LOWER : best > oalpha ? TT_EXACT : TT_UPPER;
    int ss = best;
    if (ss > MATE - 1000) ss += ply; else if (ss < -MATE + 1000) ss -= ply;
    e->key = hash; e->move = bestm; e->score = (int16_t)ss; e->depth = (int8_t)depth; e->flag = (uint8_t)flag;
    return best;
}

static void move_str(int m, char *buf) {
    int f = FROM(m), t = TO(m);
    buf[0] = 'a' + FILEOF(f); buf[1] = '1' + RANKOF(f);
    buf[2] = 'a' + FILEOF(t); buf[3] = '1' + RANKOF(t);
    int p = PROMO(m);
    if (p) { buf[4] = " pnbrqk"[p]; buf[5] = 0; } else buf[4] = 0;
}

typedef struct { int m; int score; int prev; } RootMove;

static int root_search(int ms, RootMove *rm, int *nout) {
    MoveS l[256];
    int n = gen(l, 0), nr = 0;
    for (int i = 0; i < n; i++) {
        if (make(l[i].m)) { unmake(); rm[nr].m = l[i].m; rm[nr].score = 0; rm[nr].prev = 0; nr++; }
    }
    *nout = nr;
    if (nr == 0) return 0;
    t_start = now_ms();
    double limit = ms;
    t_hard = t_start + limit * 0.80 - 20;
    if (t_hard < t_start + limit * 0.5) t_hard = t_start + limit * 0.5;
    double soft = limit * 0.55;
    stop_flag = 0;
    int scores[256];
    /* initial ordering: by static score of the position after move (quiescence) */
    double last_it = 0, prev_it = 0;
    for (int d = 1; d < 64; d++) {
        double it0 = now_ms();
        int done = 0, ibest = -INF;
        for (int i = 0; i < nr && !stop_flag; i++) {
            make(rm[i].m);
            int s;
            if (d == 1) {
                s = -search(0, -INF, INF, 1, 1);
            } else {
                int rd = 0;
                if (i > 0 && d >= 5 && rm[i].prev < rm[0].prev - 250) rd = 2;
                else if (i > 0 && d >= 4 && rm[i].prev < rm[0].prev - 100) rd = 1;
                for (;;) {
                    int w = 25;
                    int a = rm[i].prev - w, b = rm[i].prev + w;
                    for (;;) {
                        if (a < -INF) a = -INF;
                        if (b > INF) b = INF;
                        s = -search(d - 1 - rd, -b, -a, 1, 1);
                        if (stop_flag) break;
                        if (s <= a && a > -INF) { w *= 4; a = s - w; }
                        else if (s >= b && b < INF) { w *= 4; b = s + w; }
                        else break;
                    }
                    if (stop_flag || rd == 0 || s <= ibest - 50) break;
                    rd = 0;
                }
            }
            unmake();
            if (!stop_flag) { scores[i] = s; done = i + 1; if (s > ibest) ibest = s; }
        }
        if (stop_flag) {
            /* keep deeper results for moves finished in this iteration */
            if (done > 0) {
                for (int i = 0; i < done; i++) rm[i].score = scores[i];
                for (int i = 1; i < nr; i++) {
                    RootMove x = rm[i]; int j = i - 1;
                    while (j >= 0 && rm[j].score < x.score) { rm[j + 1] = rm[j]; j--; }
                    rm[j + 1] = x;
                }
            }
            break;
        }
        for (int i = 0; i < nr; i++) rm[i].prev = rm[i].score = scores[i];
        /* stable insertion sort descending */
        for (int i = 1; i < nr; i++) {
            RootMove x = rm[i]; int j = i - 1;
            while (j >= 0 && rm[j].score < x.score) { rm[j + 1] = rm[j]; j--; }
            rm[j + 1] = x;
        }
        if (rm[0].score > MATE - 200 && d > 8) break;
        if (nr == 1 && d >= 4) break;
        prev_it = last_it; last_it = now_ms() - it0;
        double ratio = prev_it > 1 ? last_it / prev_it : 3.0;
        if (ratio < 1.5) ratio = 1.5;
        if (ratio > 5) ratio = 5;
        double el = now_ms() - t_start;
        if (getenv("ENGINE_DEBUG")) fprintf(stderr, "depth %d time %.0f nodes %lld best %d\n", d, el, nodes, rm[0].score);
        (void)ratio;
        if (el > soft) break;
    }
    return 1;
}

static long long perft(int d) {
    if (d == 0) return 1;
    MoveS l[256]; int n = gen(l, 0); long long c = 0;
    for (int i = 0; i < n; i++) if (make(l[i].m)) { c += perft(d - 1); unmake(); }
    return c;
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: engine move|analyze FEN ms\n"); return 1; }
    int ms = argc >= 4 ? atoi(argv[3]) : 1000;
    if (ms <= 0) ms = 1000;
    init_tables();
    init_lmr();
    if (!parse_fen(argv[2])) { printf("0000\n"); return 0; }
    if (!strcmp(argv[1], "perft")) { printf("%lld\n", perft(ms)); return 0; }
    tt = calloc((size_t)1 << TT_BITS, sizeof(TTE));
    if (!tt) return 1;
    hsp = 0; hstack[hsp++] = hash;
    static RootMove rm[256];
    int nr = 0;
    root_search(ms, rm, &nr);
    char buf[8];
    if (!strcmp(argv[1], "analyze")) {
        for (int i = 0; i < nr; i++) { move_str(rm[i].m, buf); printf("%s %d\n", buf, rm[i].score); }
    } else {
        if (nr == 0) printf("0000\n");
        else { move_str(rm[0].m, buf); printf("%s\n", buf); }
    }
    fflush(stdout);
    return 0;
}

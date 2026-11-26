/* Tidecourt engine: alpha-beta search with iterative deepening. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>

enum { EMPTY = 0, P = 1, N = 2, B = 3, R = 4, Q = 5, K = 6, OFF = 7 };
#define WHITE 0
#define BLACK 1
#define COL(p) ((p) >> 3)
#define TYP(p) ((p) & 7)
#define INF 32500
#define MATE 32000
#define MAXPLY 100

static int bd[120];
static int side, castle, ep, half;
static int ksq[2];
static int cnt[16];
static int tmg[16][120], teg[16][120];
static int psq_mg, psq_eg, gphase;
static const int phase_w[7] = {0, 0, 1, 1, 2, 4, 0};
static uint64_t hash;
static uint64_t zob[16][120], zside, zcastle[16], zep[120];

#define MV(f, t, pr, fl) ((f) | ((t) << 7) | ((pr) << 14) | ((fl) << 18))
#define FROM(m) ((m) & 127)
#define TO(m) (((m) >> 7) & 127)
#define PROMO(m) (((m) >> 14) & 7)
#define FLAG(m) (((m) >> 18) & 3)
enum { F_NORMAL = 0, F_EP = 1, F_CASTLE = 2, F_DOUBLE = 3 };

static int castlemask[120];
static const int ndir[8] = {21, 19, 12, 8, -21, -19, -12, -8};
static const int kdir[8] = {1, -1, 10, -10, 11, 9, -11, -9};
static const int bdir[4] = {11, 9, -11, -9};
static const int rdir[4] = {1, -1, 10, -10};

static int SQ(int col, int row) { return 21 + (row - 1) * 10 + (col - 1); }
static int SCOL(int sq) { return (sq - 21) % 10 + 1; }
static int SROW(int sq) { return (sq - 21) / 10 + 1; }

static uint64_t rngs = 0x9E3779B97F4A7C15ULL;
static uint64_t rnd64(void) {
    uint64_t z = (rngs += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

static void init_tables(void) {
    for (int p = 0; p < 16; p++)
        for (int s = 0; s < 120; s++) zob[p][s] = rnd64();
    zside = rnd64();
    for (int i = 0; i < 16; i++) zcastle[i] = rnd64();
    for (int s = 0; s < 120; s++) zep[s] = rnd64();
    for (int s = 0; s < 120; s++) castlemask[s] = 15;
    castlemask[SQ(1, 1)] &= ~1;
    castlemask[SQ(8, 1)] &= ~2;
    castlemask[SQ(5, 1)] &= ~3;
    castlemask[SQ(1, 8)] &= ~4;
    castlemask[SQ(8, 8)] &= ~8;
    castlemask[SQ(5, 8)] &= ~12;
}

static uint64_t compute_hash(void) {
    uint64_t h = 0;
    for (int s = 21; s < 99; s++)
        if (bd[s] != EMPTY && bd[s] != OFF) h ^= zob[bd[s]][s];
    if (side) h ^= zside;
    h ^= zcastle[castle];
    if (ep) h ^= zep[ep];
    return h;
}

static int piece_of_char(char c) {
    switch (c) {
    case 'L': return K; case 'S': return Q; case 'B': return R;
    case 'E': return B; case 'C': return N; case 'M': return P;
    case 'l': return K | 8; case 's': return Q | 8; case 'b': return R | 8;
    case 'e': return B | 8; case 'c': return N | 8; case 'm': return P | 8;
    }
    return -1;
}

static int parse_pos(const char *s) {
    for (int i = 0; i < 120; i++) bd[i] = OFF;
    for (int r = 1; r <= 8; r++)
        for (int c = 1; c <= 8; c++) bd[SQ(c, r)] = EMPTY;
    int row = 8, col = 1;
    const char *p = s;
    while (*p && *p != ' ') {
        if (*p == '/') { row--; col = 1; }
        else if (*p >= '1' && *p <= '8' && 0) { col += *p - '0'; }
        else if (*p == '.') col++;
        else {
            int pc = piece_of_char(*p);
            if (pc < 0) return 0;
            if (row >= 1 && col <= 8) {
                bd[SQ(col, row)] = pc;
                cnt[pc]++;
                if (TYP(pc) == K) ksq[COL(pc)] = SQ(col, row);
            }
            col++;
        }
        p++;
    }
    while (*p == ' ') p++;
    side = (*p == 'I' || *p == 'i') ? BLACK : WHITE;
    while (*p && *p != ' ') p++;
    while (*p == ' ') p++;
    castle = 0;
    while (*p && *p != ' ') {
        if (*p == 'A') castle |= 1;
        if (*p == 'H') castle |= 2;
        if (*p == 'a') castle |= 4;
        if (*p == 'h') castle |= 8;
        p++;
    }
    while (*p == ' ') p++;
    ep = 0;
    if (*p >= '1' && *p <= '8' && p[1] >= '1' && p[1] <= '8') ep = SQ(p[0] - '0', p[1] - '0');
    while (*p && *p != ' ') p++;
    while (*p == ' ') p++;
    half = atoi(p);
    hash = compute_hash();
    return 1;
}

static int attacked(int sq, int by) {
    int c8 = by << 3;
    /* pawns */
    if (by == WHITE) {
        if (bd[sq - 9] == P || bd[sq - 11] == P) return 1;
    } else {
        if (bd[sq + 9] == (P | 8) || bd[sq + 11] == (P | 8)) return 1;
    }
    for (int i = 0; i < 8; i++) {
        if (bd[sq + ndir[i]] == (N | c8)) return 1;
        if (bd[sq + kdir[i]] == (K | c8)) return 1;
    }
    for (int i = 0; i < 4; i++) {
        int d = bdir[i], t = sq + d;
        while (bd[t] == EMPTY) t += d;
        if (bd[t] == (B | c8) || bd[t] == (Q | c8)) return 1;
        d = rdir[i]; t = sq + d;
        while (bd[t] == EMPTY) t += d;
        if (bd[t] == (R | c8) || bd[t] == (Q | c8)) return 1;
    }
    return 0;
}

static int in_check(int s) { return attacked(ksq[s], s ^ 1); }

/* move generation */
static int gen_moves(int *list, int caponly) {
    int n = 0, us = side, them = side ^ 1;
    int fwd = us == WHITE ? 10 : -10;
    int startrow = us == WHITE ? 2 : 7, lastrow = us == WHITE ? 8 : 1;
    for (int s = 21; s < 99; s++) {
        int pc = bd[s];
        if (pc == EMPTY || pc == OFF || COL(pc) != us) continue;
        int t = TYP(pc);
        if (t == P) {
            int to = s + fwd;
            int caps[2] = {to - 1, to + 1};
            for (int k = 0; k < 2; k++) {
                int c = caps[k];
                int q = bd[c];
                if (q != EMPTY && q != OFF && COL(q) == them) {
                    if (SROW(c) == lastrow) {
                        list[n++] = MV(s, c, Q, 0);
                        list[n++] = MV(s, c, N, 0);
                        list[n++] = MV(s, c, R, 0);
                        list[n++] = MV(s, c, B, 0);
                    } else list[n++] = MV(s, c, 0, 0);
                } else if (c == ep && ep && q == EMPTY) {
                    list[n++] = MV(s, c, 0, F_EP);
                }
            }
            if (bd[to] == EMPTY) {
                if (SROW(to) == lastrow) {
                    list[n++] = MV(s, to, Q, 0);
                    if (!caponly) {
                        list[n++] = MV(s, to, N, 0);
                        list[n++] = MV(s, to, R, 0);
                        list[n++] = MV(s, to, B, 0);
                    }
                } else if (!caponly) {
                    list[n++] = MV(s, to, 0, 0);
                    if (SROW(s) == startrow && bd[to + fwd] == EMPTY)
                        list[n++] = MV(s, to + fwd, 0, F_DOUBLE);
                }
            }
        } else if (t == N || t == K) {
            const int *d = t == N ? ndir : kdir;
            for (int i = 0; i < 8; i++) {
                int to = s + d[i], q = bd[to];
                if (q == OFF) continue;
                if (q == EMPTY) { if (!caponly) list[n++] = MV(s, to, 0, 0); }
                else if (COL(q) == them) list[n++] = MV(s, to, 0, 0);
            }
        } else {
            for (int i = 0; i < 8; i++) {
                int d = kdir[i];
                if (t == B && (i < 4)) continue;
                if (t == R && (i >= 4)) continue;
                int to = s + d;
                while (bd[to] == EMPTY) {
                    if (!caponly) list[n++] = MV(s, to, 0, 0);
                    to += d;
                }
                if (bd[to] != OFF && COL(bd[to]) == them) list[n++] = MV(s, to, 0, 0);
            }
        }
    }
    if (!caponly) {
        if (us == WHITE) {
            if ((castle & 2) && bd[SQ(5, 1)] == K && bd[SQ(8, 1)] == R && bd[SQ(6, 1)] == EMPTY && bd[SQ(7, 1)] == EMPTY &&
                !attacked(SQ(5, 1), BLACK) && !attacked(SQ(6, 1), BLACK) && !attacked(SQ(7, 1), BLACK))
                list[n++] = MV(SQ(5, 1), SQ(7, 1), 0, F_CASTLE);
            if ((castle & 1) && bd[SQ(5, 1)] == K && bd[SQ(1, 1)] == R && bd[SQ(2, 1)] == EMPTY && bd[SQ(3, 1)] == EMPTY &&
                bd[SQ(4, 1)] == EMPTY && !attacked(SQ(5, 1), BLACK) && !attacked(SQ(4, 1), BLACK) && !attacked(SQ(3, 1), BLACK))
                list[n++] = MV(SQ(5, 1), SQ(3, 1), 0, F_CASTLE);
        } else {
            if ((castle & 8) && bd[SQ(5, 8)] == (K | 8) && bd[SQ(8, 8)] == (R | 8) && bd[SQ(6, 8)] == EMPTY && bd[SQ(7, 8)] == EMPTY &&
                !attacked(SQ(5, 8), WHITE) && !attacked(SQ(6, 8), WHITE) && !attacked(SQ(7, 8), WHITE))
                list[n++] = MV(SQ(5, 8), SQ(7, 8), 0, F_CASTLE);
            if ((castle & 4) && bd[SQ(5, 8)] == (K | 8) && bd[SQ(1, 8)] == (R | 8) && bd[SQ(2, 8)] == EMPTY && bd[SQ(3, 8)] == EMPTY &&
                bd[SQ(4, 8)] == EMPTY && !attacked(SQ(5, 8), WHITE) && !attacked(SQ(4, 8), WHITE) && !attacked(SQ(3, 8), WHITE))
                list[n++] = MV(SQ(5, 8), SQ(3, 8), 0, F_CASTLE);
        }
    }
    return n;
}

typedef struct { int move, captured, castle, ep, half, pm, pe, ph; uint64_t hash; } Undo;
static Undo ustack[1024];
static uint64_t hist[1200];
static int hply;

static void make_move(int m) {
    int f = FROM(m), t = TO(m), fl = FLAG(m), pr = PROMO(m);
    Undo *u = &ustack[hply];
    u->move = m; u->castle = castle; u->ep = ep; u->half = half; u->hash = hash;
    u->pm = psq_mg; u->pe = psq_eg; u->ph = gphase;
    hist[hply] = hash;
    hply++;
    int pc = bd[f];
    int cap = bd[t];
    int us = side;
    if (fl == F_EP) {
        int cs = t + (us == WHITE ? -10 : 10);
        cap = bd[cs];
        hash ^= zob[cap][cs];
        bd[cs] = EMPTY;
        u->captured = cap;
        cnt[cap]--;
        psq_mg -= tmg[cap][cs]; psq_eg -= teg[cap][cs];
    } else {
        u->captured = cap;
        if (cap) { hash ^= zob[cap][t]; cnt[cap]--; psq_mg -= tmg[cap][t]; psq_eg -= teg[cap][t]; gphase -= phase_w[TYP(cap)]; }
    }
    hash ^= zob[pc][f];
    bd[f] = EMPTY;
    int np = pr ? (pr | (us << 3)) : pc;
    if (pr) { cnt[pc]--; cnt[np]++; gphase += phase_w[pr]; }
    psq_mg += tmg[np][t] - tmg[pc][f]; psq_eg += teg[np][t] - teg[pc][f];
    bd[t] = np;
    hash ^= zob[np][t];
    if (TYP(pc) == K) ksq[us] = t;
    if (fl == F_CASTLE) {
        int rf, rt;
        if (t > f) { rf = f + 3; rt = f + 1; } else { rf = f - 4; rt = f - 1; }
        int rp = bd[rf];
        hash ^= zob[rp][rf] ^ zob[rp][rt];
        psq_mg += tmg[rp][rt] - tmg[rp][rf]; psq_eg += teg[rp][rt] - teg[rp][rf];
        bd[rt] = rp; bd[rf] = EMPTY;
    }
    if (ep) hash ^= zep[ep];
    ep = 0;
    if (fl == F_DOUBLE) { ep = (f + t) / 2; hash ^= zep[ep]; }
    hash ^= zcastle[castle];
    castle &= castlemask[f] & castlemask[t];
    hash ^= zcastle[castle];
    if (TYP(pc) == P || u->captured) half = 0; else half++;
    side ^= 1;
    hash ^= zside;
}

static void unmake_move(void) {
    hply--;
    Undo *u = &ustack[hply];
    int m = u->move;
    int f = FROM(m), t = TO(m), fl = FLAG(m), pr = PROMO(m);
    side ^= 1;
    int us = side;
    int pc = bd[t];
    if (pr) { cnt[pc]--; pc = P | (us << 3); cnt[pc]++; }
    bd[f] = pc;
    if (u->captured) cnt[u->captured]++;
    if (fl == F_EP) {
        bd[t] = EMPTY;
        bd[t + (us == WHITE ? -10 : 10)] = u->captured;
    } else bd[t] = u->captured;
    if (TYP(pc) == K) ksq[us] = f;
    if (fl == F_CASTLE) {
        int rf, rt;
        if (t > f) { rf = f + 3; rt = f + 1; } else { rf = f - 4; rt = f - 1; }
        bd[rf] = bd[rt]; bd[rt] = EMPTY;
    }
    castle = u->castle; ep = u->ep; half = u->half; hash = u->hash;
    psq_mg = u->pm; psq_eg = u->pe; gphase = u->ph;
}

static void make_null(void) {
    Undo *u = &ustack[hply];
    u->move = 0; u->castle = castle; u->ep = ep; u->half = half; u->hash = hash;
    hist[hply] = hash;
    hply++;
    if (ep) hash ^= zep[ep];
    ep = 0;
    half++;
    side ^= 1;
    hash ^= zside;
}
static void unmake_null(void) {
    hply--;
    Undo *u = &ustack[hply];
    side ^= 1;
    castle = u->castle; ep = u->ep; half = u->half; hash = u->hash;
}

/* ---------------- evaluation ---------------- */
static const int val_mg[7] = {0, 100, 320, 330, 500, 950, 0};
static const int val_eg[7] = {0, 120, 300, 320, 530, 940, 0};

static const int pst_p[64] = {
     0,  0,  0,  0,  0,  0,  0,  0,
    50, 50, 50, 50, 50, 50, 50, 50,
    10, 10, 20, 30, 30, 20, 10, 10,
     5,  5, 10, 25, 25, 10,  5,  5,
     0,  0,  0, 20, 20,  0,  0,  0,
     5, -5,-10,  0,  0,-10, -5,  5,
     5, 10, 10,-20,-20, 10, 10,  5,
     0,  0,  0,  0,  0,  0,  0,  0};
static const int pst_n[64] = {
    -50,-40,-30,-30,-30,-30,-40,-50,
    -40,-20,  0,  0,  0,  0,-20,-40,
    -30,  0, 10, 15, 15, 10,  0,-30,
    -30,  5, 15, 20, 20, 15,  5,-30,
    -30,  0, 15, 20, 20, 15,  0,-30,
    -30,  5, 10, 15, 15, 10,  5,-30,
    -40,-20,  0,  5,  5,  0,-20,-40,
    -50,-40,-30,-30,-30,-30,-40,-50};
static const int pst_b[64] = {
    -20,-10,-10,-10,-10,-10,-10,-20,
    -10,  0,  0,  0,  0,  0,  0,-10,
    -10,  0,  5, 10, 10,  5,  0,-10,
    -10,  5,  5, 10, 10,  5,  5,-10,
    -10,  0, 10, 10, 10, 10,  0,-10,
    -10, 10, 10, 10, 10, 10, 10,-10,
    -10,  5,  0,  0,  0,  0,  5,-10,
    -20,-10,-10,-10,-10,-10,-10,-20};
static const int pst_r[64] = {
     0,  0,  0,  0,  0,  0,  0,  0,
     5, 10, 10, 10, 10, 10, 10,  5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
     0,  0,  0,  5,  5,  0,  0,  0};
static const int pst_q[64] = {
    -20,-10,-10, -5, -5,-10,-10,-20,
    -10,  0,  0,  0,  0,  0,  0,-10,
    -10,  0,  5,  5,  5,  5,  0,-10,
     -5,  0,  5,  5,  5,  5,  0, -5,
      0,  0,  5,  5,  5,  5,  0, -5,
    -10,  5,  5,  5,  5,  5,  0,-10,
    -10,  0,  5,  0,  0,  0,  0,-10,
    -20,-10,-10, -5, -5,-10,-10,-20};
static const int pst_kmg[64] = {
    -30,-40,-40,-50,-50,-40,-40,-30,
    -30,-40,-40,-50,-50,-40,-40,-30,
    -30,-40,-40,-50,-50,-40,-40,-30,
    -30,-40,-40,-50,-50,-40,-40,-30,
    -20,-30,-30,-40,-40,-30,-30,-20,
    -10,-20,-20,-20,-20,-20,-20,-10,
     20, 20,  0,  0,  0,  0, 20, 20,
     20, 30, 10,  0,  0, 10, 30, 20};
static const int pst_keg[64] = {
    -50,-40,-30,-20,-20,-30,-40,-50,
    -30,-20,-10,  0,  0,-10,-20,-30,
    -30,-10, 20, 30, 30, 20,-10,-30,
    -30,-10, 30, 40, 40, 30,-10,-30,
    -30,-10, 30, 40, 40, 30,-10,-30,
    -30,-10, 20, 30, 30, 20,-10,-30,
    -30,-30,  0,  0,  0,  0,-30,-30,
    -50,-30,-30,-30,-30,-30,-30,-50};
static const int *pst_tab[7] = {0, pst_p, pst_n, pst_b, pst_r, pst_q, pst_kmg};
static const int passed_bonus[9] = {0, 0, 5, 10, 20, 35, 60, 100, 0};

static void init_psq(void) {
    for (int pc = 0; pc < 16; pc++)
        for (int s = 0; s < 120; s++) { tmg[pc][s] = teg[pc][s] = 0; }
    for (int c = 0; c < 2; c++)
        for (int t = 1; t <= 6; t++)
            for (int r = 1; r <= 8; r++)
                for (int f = 1; f <= 8; f++) {
                    int idx = c == WHITE ? (8 - r) * 8 + (f - 1) : (r - 1) * 8 + (f - 1);
                    int m, e;
                    if (t == K) { m = pst_kmg[idx]; e = pst_keg[idx]; }
                    else { m = val_mg[t] + pst_tab[t][idx]; e = val_eg[t] + (t == P ? pst_tab[t][idx] / 2 : pst_tab[t][idx]); }
                    int sg = c == WHITE ? 1 : -1;
                    tmg[t | (c << 3)][SQ(f, r)] = sg * m;
                    teg[t | (c << 3)][SQ(f, r)] = sg * e;
                }
}

static void compute_psq(void) {
    psq_mg = psq_eg = gphase = 0;
    for (int s = 21; s < 99; s++) {
        int pc = bd[s];
        if (pc == EMPTY || pc == OFF) continue;
        psq_mg += tmg[pc][s]; psq_eg += teg[pc][s]; gphase += phase_w[TYP(pc)];
    }
}

static int lazy_eval(void) {
    int ph = gphase > 24 ? 24 : gphase;
    int score = (psq_mg * ph + psq_eg * (24 - ph)) / 24;
    if (half > 8) score = score * (160 - half) / 152;
    score += side == WHITE ? 10 : -10;
    return side == WHITE ? score : -score;
}

static int insufficient(void) {
    if (cnt[P] || cnt[P | 8] || cnt[R] || cnt[R | 8] || cnt[Q] || cnt[Q | 8]) return 0;
    return cnt[N] + cnt[B] <= 1 && cnt[N | 8] + cnt[B | 8] <= 1;
}

static int evaluate_raw(void) {
    int mg[2] = {0, 0}, eg[2] = {0, 0}, phase = 0;
    int pawncnt[2][10];
    int pawnmin[2][10], pawnmax[2][10]; /* min/max row of pawns per file */
    int bishops[2] = {0, 0}, mat[2] = {0, 0}, pawns[2] = {0, 0};
    memset(pawncnt, 0, sizeof pawncnt);
    static unsigned char kz[2][120];
    int katt[2] = {0, 0}, kunits[2] = {0, 0};
    memset(kz, 0, sizeof kz);
    for (int c = 0; c < 2; c++) {
        kz[c][ksq[c]] = 1;
        for (int i = 0; i < 8; i++) kz[c][ksq[c] + kdir[i]] = 1;
    }
    for (int c = 0; c < 10; c++) { pawnmin[0][c] = pawnmin[1][c] = 9; pawnmax[0][c] = pawnmax[1][c] = 0; }
    for (int s = 21; s < 99; s++) {
        int pc = bd[s];
        if (pc == EMPTY || pc == OFF) continue;
        if (TYP(pc) == P) {
            int c = COL(pc), f = SCOL(s), r = SROW(s);
            pawncnt[c][f]++;
            if (r < pawnmin[c][f]) pawnmin[c][f] = r;
            if (r > pawnmax[c][f]) pawnmax[c][f] = r;
        }
    }
    for (int s = 21; s < 99; s++) {
        int pc = bd[s];
        if (pc == EMPTY || pc == OFF) continue;
        int c = COL(pc), t = TYP(pc), f = SCOL(s), r = SROW(s);
        int idx = c == WHITE ? (8 - r) * 8 + (f - 1) : (r - 1) * 8 + (f - 1);
        phase += phase_w[t];
        mg[c] += val_mg[t];
        eg[c] += val_eg[t];
        if (t != K && t != P) mat[c] += val_mg[t];
        if (t == P) pawns[c]++;
        if (t == K) {
            mg[c] += pst_kmg[idx];
            eg[c] += pst_keg[idx];
            /* pawn shield */
            int fwd = c == WHITE ? 10 : -10, sh = 0;
            for (int d = -1; d <= 1; d++) {
                int q = bd[s + fwd + d];
                if (q == (P | (c << 3))) sh += 12;
                else if (bd[s + 2 * fwd + d] == (P | (c << 3))) sh += 6;
            }
            mg[c] += sh;
            continue;
        }
        mg[c] += pst_tab[t][idx];
        eg[c] += (t == P) ? pst_tab[t][idx] / 2 : pst_tab[t][idx];
        if (t == P) {
            int opp = c ^ 1;
            {
                int fw = c == WHITE ? 10 : -10;
                for (int d = -1; d <= 1; d += 2) {
                    int q = bd[s + fw + d];
                    if (q != EMPTY && q != OFF && COL(q) == opp && TYP(q) != P && TYP(q) != K) { mg[c] += 30; eg[c] += 25; }
                }
            }
            /* isolated */
            if (pawncnt[c][f - 1] == 0 && pawncnt[c][f + 1] == 0) { mg[c] -= 12; eg[c] -= 15; }
            /* passed */
            int passed = 1;
            for (int ff = f - 1; ff <= f + 1; ff++) {
                if (ff < 1 || ff > 8 || !pawncnt[opp][ff]) continue;
                if (c == WHITE) { if (pawnmax[opp][ff] > r) passed = 0; }
                else { if (pawnmin[opp][ff] < r) passed = 0; }
            }
            if (passed) {
                int rr = c == WHITE ? r : 9 - r;
                mg[c] += passed_bonus[rr] / 2;
                eg[c] += passed_bonus[rr];
                int front = s + (c == WHITE ? 10 : -10);
                if (bd[front] != EMPTY) eg[c] -= passed_bonus[rr] / 4;
                if (rr >= 4) {
                    int pr = c == WHITE ? 8 : 1;
                    int ek = ksq[opp], ok = ksq[c];
                    int de = abs(SCOL(ek) - f); if (abs(SROW(ek) - pr) > de) de = abs(SROW(ek) - pr);
                    int dm = abs(SCOL(ok) - f); if (abs(SROW(ok) - pr) > dm) dm = abs(SROW(ok) - pr);
                    eg[c] += (de * 5 - dm * 2) * (rr - 3);
                }
            }
        } else {
            int mob = 0, zh = 0;
            if (t == N) {
                for (int i = 0; i < 8; i++) {
                    int q = bd[s + ndir[i]];
                    if (q == EMPTY || (q != OFF && COL(q) != c)) mob++;
                    if (kz[c ^ 1][s + ndir[i]]) zh++;
                }
                if (zh) { katt[c]++; kunits[c] += 2 * zh; }
                {   /* outpost: supported by own pawn, on enemy half */
                    int rr = c == WHITE ? r : 9 - r;
                    int bk = c == WHITE ? -10 : 10, own = P | (c << 3);
                    if (rr >= 4 && rr <= 6 && (bd[s + bk - 1] == own || bd[s + bk + 1] == own)) { mg[c] += 15; eg[c] += 5; }
                }
                mg[c] += 4 * (mob - 4); eg[c] += 4 * (mob - 4);
            } else {
                int lo = t == B ? 4 : 0, hi = t == R ? 4 : 8;
                for (int i = lo; i < hi; i++) {
                    int d = kdir[i], to = s + d;
                    while (bd[to] == EMPTY) { mob++; if (kz[c ^ 1][to]) zh++; to += d; }
                    if (bd[to] != OFF) { if (COL(bd[to]) != c) mob++; if (kz[c ^ 1][to]) zh++; }
                }
                if (zh) { katt[c]++; kunits[c] += (t == Q ? 4 : t == R ? 3 : 2) * zh; }
                if (t == B) { bishops[c]++; mg[c] += 4 * (mob - 6); eg[c] += 5 * (mob - 6); }
                else if (t == R) {
                    mg[c] += 2 * (mob - 7); eg[c] += 4 * (mob - 7);
                    if ((c == WHITE && r == 7) || (c == BLACK && r == 2)) { mg[c] += 20; eg[c] += 25; }
                    if (!pawncnt[c][f]) { if (!pawncnt[c ^ 1][f]) { mg[c] += 20; eg[c] += 10; } else { mg[c] += 10; eg[c] += 5; } }
                } else { mg[c] += 1 * (mob - 12); eg[c] += 2 * (mob - 12); }
            }
        }
    }
    for (int c = 0; c < 2; c++) {
        if (katt[c] >= 2) { int u = kunits[c] > 40 ? 40 : kunits[c]; mg[c] += u * u / 5 + 2 * u; }
        if (bishops[c] >= 2) { mg[c] += 30; eg[c] += 45; }
        for (int f = 1; f <= 8; f++)
            if (pawncnt[c][f] > 1) { mg[c] -= 10 * (pawncnt[c][f] - 1); eg[c] -= 20 * (pawncnt[c][f] - 1); }
    }
    if (phase > 24) phase = 24;
    int mgs = mg[WHITE] - mg[BLACK], egs = eg[WHITE] - eg[BLACK];
    /* mop-up: drive lone king to edge */
    for (int c = 0; c < 2; c++) {
        int o = c ^ 1;
        if (pawns[o] == 0 && mat[c] >= mat[o] + 400) {
            int ok = ksq[o], mk = ksq[c];
            int of = SCOL(ok), orr = SROW(ok);
            int cd = abs(2 * of - 9) + abs(2 * orr - 9);
            int kd = abs(SCOL(mk) - of) + abs(SROW(mk) - orr);
            int bonus = cd * 10 + (14 - kd) * 6;
            egs += c == WHITE ? bonus : -bonus;
        }
    }
    int score = (mgs * phase + egs * (24 - phase)) / 24;
    /* drawish: no pawns and small advantage */
    for (int c = 0; c < 2; c++) {
        int sc = c == WHITE ? score : -score;
        if (sc > 0 && pawns[c] == 0 && mat[c] - mat[c ^ 1] < 400) {
            score /= 4; break;
        }
    }
    return score;
}

#define EC_BITS 18
static uint64_t ec_key[1 << EC_BITS];
static int ec_val[1 << EC_BITS];

static int evaluate(void) {
    uint64_t k = hash ^ (side ? zside : 0);
    unsigned idx = (unsigned)(k & ((1u << EC_BITS) - 1));
    int score;
    if (ec_key[idx] == k) score = ec_val[idx];
    else { score = evaluate_raw(); ec_key[idx] = k; ec_val[idx] = score; }
    if (half > 8) score = score * (160 - half) / 152; /* encourage progress */
    score += side == WHITE ? 10 : -10; /* tempo */
    return side == WHITE ? score : -score;
}

/* ---------------- search ---------------- */
typedef struct { uint64_t key; int move; int16_t score; int8_t depth; uint8_t flag; } TTE;
#define TT_BITS 22
static TTE *tt;
enum { TT_EXACT = 1, TT_LOWER = 2, TT_UPPER = 3 };

static long long nodes;
static int stop_search;
static double t_start, t_hard;
static int killers[MAXPLY + 8][2];
static int histo[16][120];

static double now_ms(void) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static void check_time(void) {
    if ((nodes & 1023) == 0 && now_ms() >= t_hard) stop_search = 1;
}

static int score_to_tt(int s, int ply) {
    if (s > MATE - 200) return s + ply;
    if (s < -MATE + 200) return s - ply;
    return s;
}
static int score_from_tt(int s, int ply) {
    if (s > MATE - 200) return s - ply;
    if (s < -MATE + 200) return s + ply;
    return s;
}

static int is_repetition(void) {
    for (int i = hply - 2; i >= 0 && i >= hply - half; i -= 2)
        if (hist[i] == hash) return 1;
    return 0;
}

static const int mvv[8] = {0, 100, 320, 330, 500, 950, 10000, 0};

static int capture_score(int m) {
    int t = TO(m);
    int victim = FLAG(m) == F_EP ? P : TYP(bd[t]);
    int attacker = TYP(bd[FROM(m)]);
    return mvv[victim] * 10 - mvv[attacker] / 10 + (PROMO(m) == Q ? 9000 : 0);
}

static int qsearch(int alpha, int beta, int ply) {
    nodes++;
    check_time();
    if (stop_search) return 0;
    int chk = in_check(side);
    int best = -INF;
    if (!chk) {
        int lz = lazy_eval();
        if (lz - 350 >= beta) return lz - 350;
        int stand = evaluate();
        if (ply >= MAXPLY) return stand;
        if (stand >= beta) return stand;
        if (stand > alpha) alpha = stand;
        best = stand;
    } else if (ply >= MAXPLY) return evaluate();
    int list[256], sc[256];
    int n = gen_moves(list, !chk);
    for (int i = 0; i < n; i++) {
        int m = list[i];
        if (bd[TO(m)] != EMPTY || FLAG(m) == F_EP || PROMO(m)) sc[i] = 100000 + capture_score(m);
        else sc[i] = 0;
    }
    int legal = 0;
    for (int i = 0; i < n; i++) {
        int bi = i;
        for (int j = i + 1; j < n; j++) if (sc[j] > sc[bi]) bi = j;
        int tm = list[i]; list[i] = list[bi]; list[bi] = tm;
        int ts = sc[i]; sc[i] = sc[bi]; sc[bi] = ts;
        int m = list[i];
        if (!chk && best > -INF) {
            /* delta pruning */
            int victim = FLAG(m) == F_EP ? P : TYP(bd[TO(m)]);
            if (!PROMO(m) && best + val_eg[victim] + 200 < alpha) continue;
            /* losing capture of a defended piece */
            int att = TYP(bd[FROM(m)]);
            if (!PROMO(m) && att != K && val_mg[att] > val_mg[victim] + 50 && attacked(TO(m), side ^ 1)) continue;
        }
        make_move(m);
        if (in_check(side ^ 1)) { unmake_move(); continue; }
        legal++;
        int s = -qsearch(-beta, -alpha, ply + 1);
        unmake_move();
        if (stop_search) return 0;
        if (s > best) {
            best = s;
            if (s > alpha) { alpha = s; if (s >= beta) break; }
        }
    }
    if (chk && legal == 0) return -MATE + ply;
    return best;
}

static int has_nonpawn(int c) {
    int o = c << 3;
    return cnt[N | o] + cnt[B | o] + cnt[R | o] + cnt[Q | o] > 0;
}

static int search(int depth, int alpha, int beta, int ply, int nullok) {
    if (stop_search) return 0;
    if (ply > 0) {
        if (half >= 100 || is_repetition() || insufficient()) return 0;
    }
    int chk = in_check(side);
    if (chk) depth++;
    if (depth <= 0) return qsearch(alpha, beta, ply);
    if (ply >= MAXPLY) return evaluate();
    nodes++;
    check_time();
    int pv = beta - alpha > 1;
    TTE *e = &tt[hash & ((1u << TT_BITS) - 1)];
    int ttmove = 0;
    if (e->key == hash) {
        ttmove = e->move;
        if (!pv && e->depth >= depth) {
            int s = score_from_tt(e->score, ply);
            if (e->flag == TT_EXACT) return s;
            if (e->flag == TT_LOWER && s >= beta) return s;
            if (e->flag == TT_UPPER && s <= alpha) return s;
        }
    }
    int stat = chk ? -INF : evaluate();
    if (!pv && !chk) {
        if (depth <= 3 && stat - 120 * depth >= beta && abs(beta) < MATE - 200) return stat;
        if (nullok && depth >= 3 && stat >= beta && has_nonpawn(side)) {
            int r = 2 + depth / 4;
            make_null();
            int s = -search(depth - 1 - r, -beta, -beta + 1, ply + 1, 0);
            unmake_null();
            if (stop_search) return 0;
            if (s >= beta) return s > MATE - 200 ? beta : s;
        }
    }
    int list[256], sc[256];
    int n = gen_moves(list, 0);
    for (int i = 0; i < n; i++) {
        int m = list[i];
        if (m == ttmove) sc[i] = 1000000;
        else if (bd[TO(m)] != EMPTY || FLAG(m) == F_EP || PROMO(m) == Q) {
            int a = TYP(bd[FROM(m)]), v = FLAG(m) == F_EP ? P : TYP(bd[TO(m)]);
            if (!PROMO(m) && a != K && val_mg[a] > val_mg[v] + 50 && attacked(TO(m), side ^ 1)) sc[i] = 80000 + capture_score(m) / 100;
            else sc[i] = 100000 + capture_score(m);
        }
        else if (m == killers[ply][0]) sc[i] = 90000;
        else if (m == killers[ply][1]) sc[i] = 89000;
        else sc[i] = histo[bd[FROM(m)]][TO(m)];
    }
    int best = -INF, bestmove = 0, legal = 0, oalpha = alpha;
    for (int i = 0; i < n; i++) {
        int bi = i;
        for (int j = i + 1; j < n; j++) if (sc[j] > sc[bi]) bi = j;
        int tm = list[i]; list[i] = list[bi]; list[bi] = tm;
        int ts = sc[i]; sc[i] = sc[bi]; sc[bi] = ts;
        int m = list[i];
        int quiet = sc[i] < 100000 || (sc[i] == 1000000 && bd[TO(m)] == EMPTY && !PROMO(m) && FLAG(m) != F_EP);
        /* late move pruning */
        if (!pv && !chk && quiet && sc[i] < 89000 && depth <= 3 && legal >= 4 + 3 * depth * depth && best > -MATE + 200)
            continue;
        /* futility pruning */
        if (!pv && !chk && quiet && legal > 0 && depth <= 2 && stat + 100 + 150 * depth <= alpha) {
            make_move(m);
            int gives = in_check(side);
            int ill = in_check(side ^ 1);
            unmake_move();
            if (ill) continue;
            if (!gives) { legal++; continue; }
        }
        make_move(m);
        if (in_check(side ^ 1)) { unmake_move(); continue; }
        legal++;
        int gives = in_check(side);
        int s;
        if (legal == 1) {
            s = -search(depth - 1, -beta, -alpha, ply + 1, 1);
        } else {
            int red = 0;
            if (depth >= 3 && quiet && !chk && !gives && legal > 3) {
                red = 1 + (legal > 8) + (depth > 6);
                if (pv) red--;
                if (red > depth - 2) red = depth - 2;
                if (red < 0) red = 0;
            }
            s = -search(depth - 1 - red, -alpha - 1, -alpha, ply + 1, 1);
            if (s > alpha && red) s = -search(depth - 1, -alpha - 1, -alpha, ply + 1, 1);
            if (s > alpha && s < beta) s = -search(depth - 1, -beta, -alpha, ply + 1, 1);
        }
        unmake_move();
        if (stop_search) return 0;
        if (s > best) {
            best = s; bestmove = m;
            if (s > alpha) {
                alpha = s;
                if (s >= beta) {
                    if (quiet) {
                        if (killers[ply][0] != m) { killers[ply][1] = killers[ply][0]; killers[ply][0] = m; }
                        int *h = &histo[bd[FROM(m)]][TO(m)];
                        *h += depth * depth;
                        if (*h > 80000) for (int a = 0; a < 16; a++) for (int b = 0; b < 120; b++) histo[a][b] /= 2;
                    }
                    break;
                }
            }
        }
    }
    if (legal == 0) return chk ? -MATE + ply : 0;
    if (best == -INF) best = alpha; /* all pruned */
    int flag = best >= beta ? TT_LOWER : (best > oalpha ? TT_EXACT : TT_UPPER);
    if (e->key != hash || depth >= e->depth || flag == TT_EXACT) {
        e->key = hash; e->move = bestmove; e->score = (int16_t)score_to_tt(best, ply);
        e->depth = (int8_t)depth; e->flag = (uint8_t)flag;
    }
    return best;
}

/* ---------------- root ---------------- */
static int rmoves[256], rscore[256], nroot;

static void movestr(int m, char *buf) {
    int f = FROM(m), t = TO(m);
    int n = sprintf(buf, "%d%d-%d%d", SCOL(f), SROW(f), SCOL(t), SROW(t));
    if (PROMO(m)) {
        const char *L = "??CEBS";
        sprintf(buf + n, "=%c", L[PROMO(m)]);
    }
}

static void root_search(int ms) {
    int list[256];
    int n = gen_moves(list, 0);
    nroot = 0;
    for (int i = 0; i < n; i++) {
        make_move(list[i]);
        if (!in_check(side ^ 1)) rmoves[nroot++] = list[i];
        unmake_move();
    }
    if (nroot == 0) return;
    t_start = now_ms();
    t_hard = t_start + ms * 0.86 - 25;
    if (t_hard < t_start + 5) t_hard = t_start + 5;
    /* initial ordering via quick static score */
    for (int i = 0; i < nroot; i++) {
        make_move(rmoves[i]);
        rscore[i] = -qsearch(-INF, INF, 1);
        unmake_move();
    }
    if (stop_search) { stop_search = 0; t_hard = now_ms() + 5; }
    double soft = ms * 0.40;
    int cur[256];
    for (int depth = 1; depth <= 64; depth++) {
        /* sort by previous scores (stable) */
        for (int i = 1; i < nroot; i++) {
            int m = rmoves[i], s = rscore[i], j = i - 1;
            while (j >= 0 && rscore[j] < s) { rmoves[j + 1] = rmoves[j]; rscore[j + 1] = rscore[j]; j--; }
            rmoves[j + 1] = m; rscore[j + 1] = s;
        }
        if (nroot == 1 && depth > 4) break;
        int done = 1, rbest = -INF;
        for (int i = 0; i < nroot; i++) {
            make_move(rmoves[i]);
            int s;
            if (half >= 100 || insufficient()) s = 0;
            else s = -search(depth - 1, -INF, INF, 1, 1);
            if (i == 0 || s > rbest) rbest = s;
            unmake_move();
            if (stop_search) { done = 0; break; }
            cur[i] = s;
        }
        if (!done) break;
        for (int i = 0; i < nroot; i++) rscore[i] = cur[i];
        double el = now_ms() - t_start;
        if (el > soft) break;
        /* forced mate found for best move and everything resolved */
        int allmate = 1;
        for (int i = 0; i < nroot; i++) if (abs(rscore[i]) < MATE - 200) allmate = 0;
        if (allmate && depth > 2) break;
    }
    for (int i = 1; i < nroot; i++) {
        int m = rmoves[i], s = rscore[i], j = i - 1;
        while (j >= 0 && rscore[j] < s) { rmoves[j + 1] = rmoves[j]; rscore[j + 1] = rscore[j]; j--; }
        rmoves[j + 1] = m; rscore[j + 1] = s;
    }
}

static void print_pos(void) {
    const char *wc = "?MCEBSL", *bc = "?mcebsl";
    for (int r = 8; r >= 1; r--) {
        for (int c = 1; c <= 8; c++) {
            int pc = bd[SQ(c, r)];
            putchar(pc == EMPTY ? '.' : COL(pc) ? bc[TYP(pc)] : wc[TYP(pc)]);
        }
        if (r > 1) putchar('/');
    }
    printf(" %c ", side ? 'I' : 'P');
    if (!castle) putchar('-');
    if (castle & 1) putchar('A');
    if (castle & 2) putchar('H');
    if (castle & 4) putchar('a');
    if (castle & 8) putchar('h');
    if (ep) printf(" %d%d", SCOL(ep), SROW(ep)); else printf(" -");
    printf(" %d\n", half);
}

static long long perft(int d) {
    if (d == 0) { int a = psq_mg, b = psq_eg, c = gphase; compute_psq(); if (a != psq_mg || b != psq_eg || c != gphase) { printf("MISMATCH\n"); exit(1); } return 1; }
    int list[256]; int n = gen_moves(list, 0); long long c = 0;
    for (int i = 0; i < n; i++) { make_move(list[i]); if (!in_check(side ^ 1)) c += perft(d - 1); unmake_move(); }
    return c;
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: engine move|analyze \"<position>\" <ms>\n"); return 1; }
    int ms = argc >= 4 ? atoi(argv[3]) : 1000;
    if (ms <= 0) ms = 1000;
    init_tables();
    tt = calloc((size_t)1 << TT_BITS, sizeof(TTE));
    if (!tt) return 1;
    if (!parse_pos(argv[2])) return 1;
    init_psq();
    compute_psq();
    hply = 0;
    if (strcmp(argv[1], "apply") == 0 || strcmp(argv[1], "status") == 0) {
        int list[256], n = gen_moves(list, 0), legal = 0;
        char b2[16];
        for (int i = 0; i < n; i++) {
            make_move(list[i]);
            int ok = !in_check(side ^ 1);
            unmake_move();
            if (!ok) continue;
            legal++;
            movestr(list[i], b2);
            if (argv[1][0] == 'a' && strcmp(b2, argv[3]) == 0) { make_move(list[i]); print_pos(); return 0; }
        }
        if (argv[1][0] == 'a') { printf("illegal\n"); return 0; }
        if (legal == 0) printf(in_check(side) ? (side ? "winner: Pearl\n" : "winner: Ink\n") : "draw\n");
        else if (insufficient()) printf("draw\n");
        else printf("ongoing\n");
        return 0;
    }
    if (strcmp(argv[1], "perft") == 0) { printf("%lld\n", perft(ms)); return 0; }
    root_search(ms);
    char buf[16];
    if (strcmp(argv[1], "analyze") == 0) {
        for (int i = 0; i < nroot; i++) {
            movestr(rmoves[i], buf);
            printf("%s %d\n", buf, rscore[i]);
        }
    } else {
        if (nroot > 0) { movestr(rmoves[0], buf); printf("%s\n", buf); }
    }
    fflush(stdout);
    return 0;
}

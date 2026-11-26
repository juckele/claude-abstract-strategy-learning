/* Simple chess engine: 0x88 board, alpha-beta PVS with TT, exact multi-PV root analysis. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <math.h>

enum { EMPTY = 0, P = 1, N, B, R, Q, K };
#define WHITE 0
#define BLACK 8
#define INF 32500
#define MATE 32000
#define MATEB (MATE - 1000)
#define MAXPLY 100
#ifndef KSW
#define KSW 50
#endif
#ifndef PESTO_W
#define PESTO_W 70
#endif

#define FROM(m) ((m) & 127)
#define TO(m) (((m) >> 7) & 127)
#define PROMO(m) (((m) >> 14) & 7)
#define FLAGS(m) ((m) >> 17)
#define F_CAP 1
#define F_EP 2
#define F_CASTLE 4
#define F_DBL 8
#define MKMOVE(f, t, p, fl) ((f) | ((t) << 7) | ((p) << 14) | ((fl) << 17))

static int board[128];
static int side, castle, ep, fifty;
static int kingsq[2];
static uint64_t hash;
static uint64_t zp[16][128], zside, zc[16], zep[128];
static int cmask[128];

typedef struct { int move, cap, castle, ep, fifty, pmg, peg, ph; uint64_t hash; } Undo;
static int psqmg, psqeg, gphase;
static int PMG[16][128], PEG[16][128];
static const int phv[16] = {0, 0, 1, 1, 2, 4, 0, 0, 0, 0, 1, 1, 2, 4, 0, 0};
#define ADDP(pc, sq) (psqmg += PMG[pc][sq], psqeg += PEG[pc][sq], gphase += phv[pc])
#define SUBP(pc, sq) (psqmg -= PMG[pc][sq], psqeg -= PEG[pc][sq], gphase -= phv[pc])
static Undo ust[1200];
static uint64_t hhist[1200];
static int hply;

static const int noff[8] = {33, 31, 18, 14, -33, -31, -18, -14};
static const int koff[8] = {1, -1, 16, -16, 15, 17, -15, -17};
static const int boff[4] = {15, 17, -15, -17};
static const int roff[4] = {1, -1, 16, -16};

static uint64_t rng = 0x9E3779B97F4A7C15ULL;
static uint64_t rand64(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return rng; }

static int64_t now_ms(void) {
    struct timespec ts; timespec_get(&ts, TIME_UTC);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void init_tables(void) {
    for (int p = 0; p < 16; p++) for (int s = 0; s < 128; s++) zp[p][s] = rand64();
    zside = rand64();
    for (int i = 0; i < 16; i++) zc[i] = rand64();
    for (int s = 0; s < 128; s++) zep[s] = rand64();
    for (int s = 0; s < 128; s++) cmask[s] = 15;
    cmask[4] &= ~3; cmask[7] &= ~1; cmask[0] &= ~2;
    cmask[116] &= ~12; cmask[119] &= ~4; cmask[112] &= ~8;
}

static uint64_t compute_hash(void) {
    uint64_t h = 0;
    for (int s = 0; s < 128; s++) if (!(s & 0x88) && board[s]) h ^= zp[board[s]][s];
    if (side) h ^= zside;
    h ^= zc[castle];
    if (ep >= 0) h ^= zep[ep];
    return h;
}

static int parse_fen(const char *fen) {
    memset(board, 0, sizeof board);
    int r = 7, f = 0; const char *p = fen;
    for (; *p && *p != ' '; p++) {
        char c = *p;
        if (c == '/') { r--; f = 0; continue; }
        if (c >= '1' && c <= '8') { f += c - '0'; continue; }
        int col = (c >= 'a') ? BLACK : WHITE; char lc = c | 32; int t = 0;
        switch (lc) { case 'p': t = P; break; case 'n': t = N; break; case 'b': t = B; break;
            case 'r': t = R; break; case 'q': t = Q; break; case 'k': t = K; break; }
        if (t && r >= 0 && f < 8) { int s = r * 16 + f; board[s] = t | col; if (t == K) kingsq[col >> 3] = s; }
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
    ep = -1;
    if (*p >= 'a' && *p <= 'h' && p[1] >= '1' && p[1] <= '8') { ep = (p[1] - '1') * 16 + (p[0] - 'a'); p += 2; }
    else if (*p) p++;
    while (*p == ' ') p++;
    fifty = 0;
    if (*p) fifty = atoi(p);
    /* sanity: castling rights need pieces in place */
    if (board[4] != (K | WHITE)) castle &= ~3;
    if (board[7] != (R | WHITE)) castle &= ~1;
    if (board[0] != (R | WHITE)) castle &= ~2;
    if (board[116] != (K | BLACK)) castle &= ~12;
    if (board[119] != (R | BLACK)) castle &= ~4;
    if (board[112] != (R | BLACK)) castle &= ~8;
    hash = compute_hash();
    hply = 0;
    psqmg = psqeg = gphase = 0;
    for (int s = 0; s < 128; s++) if (!(s & 0x88) && board[s]) ADDP(board[s], s);
    return 1;
}

static int attacked(int sq, int by) {
    int s;
    if (by == WHITE) {
        s = sq - 15; if (!(s & 0x88) && board[s] == (P | WHITE)) return 1;
        s = sq - 17; if (!(s & 0x88) && board[s] == (P | WHITE)) return 1;
    } else {
        s = sq + 15; if (!(s & 0x88) && board[s] == (P | BLACK)) return 1;
        s = sq + 17; if (!(s & 0x88) && board[s] == (P | BLACK)) return 1;
    }
    for (int i = 0; i < 8; i++) {
        s = sq + noff[i]; if (!(s & 0x88) && board[s] == (N | by)) return 1;
        s = sq + koff[i]; if (!(s & 0x88) && board[s] == (K | by)) return 1;
    }
    for (int i = 0; i < 4; i++) {
        int d = boff[i];
        for (s = sq + d; !(s & 0x88); s += d) {
            int pc = board[s];
            if (pc) { if (pc == (B | by) || pc == (Q | by)) return 1; break; }
        }
        d = roff[i];
        for (s = sq + d; !(s & 0x88); s += d) {
            int pc = board[s];
            if (pc) { if (pc == (R | by) || pc == (Q | by)) return 1; break; }
        }
    }
    return 0;
}

static inline int in_check(void) { return attacked(kingsq[side >> 3], side ^ 8); }

static int gen(int *ml, int caps) {
    int n = 0;
    for (int sq = 0; sq < 128; sq++) {
        if (sq & 0x88) { sq += 7; continue; }
        int pc = board[sq];
        if (!pc || (pc & 8) != side) continue;
        int t = pc & 7;
        if (t == P) {
            int dir = side == WHITE ? 16 : -16;
            int rank = sq >> 4;
            int start = side == WHITE ? 1 : 6, prom = side == WHITE ? 6 : 1;
            int to = sq + dir;
            if (!(to & 0x88) && !board[to]) {
                if (rank == prom) {
                    ml[n++] = MKMOVE(sq, to, Q, 0);
                    if (!caps) { ml[n++] = MKMOVE(sq, to, R, 0); ml[n++] = MKMOVE(sq, to, B, 0); ml[n++] = MKMOVE(sq, to, N, 0); }
                } else if (!caps) {
                    ml[n++] = MKMOVE(sq, to, 0, 0);
                    if (rank == start && !board[to + dir]) ml[n++] = MKMOVE(sq, to + dir, 0, F_DBL);
                }
            }
            for (int k = -1; k <= 1; k += 2) {
                to = sq + dir + k;
                if (to & 0x88) continue;
                if (board[to] && (board[to] & 8) != side) {
                    if (rank == prom) {
                        ml[n++] = MKMOVE(sq, to, Q, F_CAP);
                        ml[n++] = MKMOVE(sq, to, R, F_CAP); ml[n++] = MKMOVE(sq, to, B, F_CAP); ml[n++] = MKMOVE(sq, to, N, F_CAP);
                    } else ml[n++] = MKMOVE(sq, to, 0, F_CAP);
                } else if (to == ep) ml[n++] = MKMOVE(sq, to, 0, F_CAP | F_EP);
            }
        } else if (t == N || t == K) {
            const int *off = t == N ? noff : koff;
            for (int i = 0; i < 8; i++) {
                int to = sq + off[i];
                if (to & 0x88) continue;
                int c = board[to];
                if (!c) { if (!caps) ml[n++] = MKMOVE(sq, to, 0, 0); }
                else if ((c & 8) != side) ml[n++] = MKMOVE(sq, to, 0, F_CAP);
            }
        } else {
            for (int i = 0; i < 8; i++) {
                int d;
                if (i < 4) { if (t == R) continue; d = boff[i]; } else { if (t == B) continue; d = roff[i - 4]; }
                for (int to = sq + d; !(to & 0x88); to += d) {
                    int c = board[to];
                    if (!c) { if (!caps) ml[n++] = MKMOVE(sq, to, 0, 0); }
                    else { if ((c & 8) != side) ml[n++] = MKMOVE(sq, to, 0, F_CAP); break; }
                }
            }
        }
    }
    if (!caps) {
        if (side == WHITE) {
            if ((castle & 1) && !board[5] && !board[6] && board[7] == (R | WHITE) && !attacked(4, BLACK) && !attacked(5, BLACK))
                ml[n++] = MKMOVE(4, 6, 0, F_CASTLE);
            if ((castle & 2) && !board[3] && !board[2] && !board[1] && board[0] == (R | WHITE) && !attacked(4, BLACK) && !attacked(3, BLACK))
                ml[n++] = MKMOVE(4, 2, 0, F_CASTLE);
        } else {
            if ((castle & 4) && !board[117] && !board[118] && board[119] == (R | BLACK) && !attacked(116, WHITE) && !attacked(117, WHITE))
                ml[n++] = MKMOVE(116, 118, 0, F_CASTLE);
            if ((castle & 8) && !board[115] && !board[114] && !board[113] && board[112] == (R | BLACK) && !attacked(116, WHITE) && !attacked(115, WHITE))
                ml[n++] = MKMOVE(116, 114, 0, F_CASTLE);
        }
    }
    return n;
}

static void unmake(void);

static int make(int m) {
    Undo *u = &ust[hply];
    u->move = m; u->castle = castle; u->ep = ep; u->fifty = fifty; u->hash = hash;
    u->pmg = psqmg; u->peg = psqeg; u->ph = gphase;
    int f = FROM(m), t = TO(m), fl = FLAGS(m), pc = board[f];
    int capsq = t;
    if (fl & F_EP) capsq = side == WHITE ? t - 16 : t + 16;
    int cap = board[capsq];
    u->cap = cap;
    hhist[hply] = hash; hply++;
    if (cap) { hash ^= zp[cap][capsq]; board[capsq] = 0; SUBP(cap, capsq); }
    hash ^= zp[pc][f]; board[f] = 0; SUBP(pc, f);
    int np = PROMO(m) ? (PROMO(m) | side) : pc;
    board[t] = np; hash ^= zp[np][t]; ADDP(np, t);
    if ((pc & 7) == K) {
        kingsq[side >> 3] = t;
        if (fl & F_CASTLE) {
            int rf, rt;
            if (t == f + 2) { rf = f + 3; rt = f + 1; } else { rf = f - 4; rt = f - 1; }
            int r = board[rf]; board[rf] = 0; board[rt] = r; hash ^= zp[r][rf] ^ zp[r][rt]; SUBP(r, rf); ADDP(r, rt);
        }
    }
    if (ep >= 0) hash ^= zep[ep];
    ep = -1;
    if (fl & F_DBL) { ep = (f + t) / 2; hash ^= zep[ep]; }
    hash ^= zc[castle]; castle &= cmask[f] & cmask[t]; hash ^= zc[castle];
    fifty = ((pc & 7) == P || cap) ? 0 : fifty + 1;
    side ^= 8; hash ^= zside;
    if (attacked(kingsq[(side ^ 8) >> 3], side)) { unmake(); return 0; }
    return 1;
}

static void unmake(void) {
    hply--;
    Undo *u = &ust[hply];
    int m = u->move, f = FROM(m), t = TO(m), fl = FLAGS(m);
    side ^= 8;
    int pc = board[t];
    if (PROMO(m)) pc = P | side;
    board[f] = pc; board[t] = 0;
    if (fl & F_EP) board[side == WHITE ? t - 16 : t + 16] = u->cap;
    else board[t] = u->cap;
    if ((pc & 7) == K) {
        kingsq[side >> 3] = f;
        if (fl & F_CASTLE) {
            int rf, rt;
            if (t == f + 2) { rf = f + 3; rt = f + 1; } else { rf = f - 4; rt = f - 1; }
            board[rf] = board[rt]; board[rt] = 0;
        }
    }
    castle = u->castle; ep = u->ep; fifty = u->fifty; hash = u->hash;
    psqmg = u->pmg; psqeg = u->peg; gphase = u->ph;
}

static void make_null(void) {
    Undo *u = &ust[hply];
    u->move = 0; u->castle = castle; u->ep = ep; u->fifty = fifty; u->hash = hash;
    hhist[hply] = hash; hply++;
    if (ep >= 0) hash ^= zep[ep];
    ep = -1; fifty++;
    side ^= 8; hash ^= zside;
}
static void unmake_null(void) {
    hply--; Undo *u = &ust[hply];
    side ^= 8; castle = u->castle; ep = u->ep; fifty = u->fifty; hash = u->hash;
}

/* ---------------- evaluation ---------------- */
static const int mval[7] = {0, 82, 337, 365, 477, 1025, 0};
static const int eval_[7] = {0, 94, 281, 297, 512, 936, 0};
static int pmg[7][64], peg[7][64];
static const int passmg[8] = {0, 5, 10, 15, 30, 50, 90, 0};
static const int passeg[8] = {0, 10, 15, 30, 55, 90, 150, 0};


static const int pesto[12][64] = {
{0,0,0,0,0,0,0,0,98,134,61,95,68,126,34,-11,-6,7,26,31,65,56,25,-20,-14,13,6,21,23,12,17,-23,-27,-2,-5,12,17,6,10,-25,-26,-4,-4,-10,3,3,33,-12,-35,-1,-20,-23,-15,24,38,-22,0,0,0,0,0,0,0,0},
{0,0,0,0,0,0,0,0,178,173,158,134,147,132,165,187,94,100,85,67,56,53,82,84,32,24,13,5,-2,4,17,17,13,9,-3,-7,-7,-8,3,-1,4,7,-6,1,0,-5,-1,-8,13,8,8,10,13,0,2,-7,0,0,0,0,0,0,0,0},
{-167,-89,-34,-49,61,-97,-15,-107,-73,-41,72,36,23,62,7,-17,-47,60,37,65,84,129,73,44,-9,17,19,53,37,69,18,22,-13,4,16,13,28,19,21,-8,-23,-9,12,10,19,17,25,-16,-29,-53,-12,-3,-1,18,-14,-19,-105,-21,-58,-33,-17,-28,-19,-23},
{-58,-38,-13,-28,-31,-27,-63,-99,-25,-8,-25,-2,-9,-25,-24,-52,-24,-20,10,9,-1,-9,-19,-41,-17,3,22,22,22,11,8,-18,-18,-6,16,25,16,17,4,-18,-23,-3,-1,15,10,-3,-20,-22,-42,-20,-10,-5,-2,-20,-23,-44,-29,-51,-23,-15,-22,-18,-50,-64},
{-29,4,-82,-37,-25,-42,7,-8,-26,16,-18,-13,30,59,18,-47,-16,37,43,40,35,50,37,-2,-4,5,19,50,37,37,7,-2,-6,13,13,26,34,12,10,4,0,15,15,15,14,27,18,10,4,15,16,0,7,21,33,1,-33,-3,-14,-21,-13,-12,-39,-21},
{-14,-21,-11,-8,-7,-9,-17,-24,-8,-4,7,-12,-3,-13,-4,-14,2,-8,0,-1,-2,6,0,4,-3,9,12,9,14,10,3,2,-6,3,13,19,7,10,-3,-9,-12,-3,8,10,13,3,-7,-15,-14,-18,-7,-1,4,-9,-15,-27,-23,-9,-23,-5,-9,-16,-5,-17},
{32,42,32,51,63,9,31,43,27,32,58,62,80,67,26,44,-5,19,26,36,17,45,61,16,-24,-11,7,26,24,35,-8,-20,-36,-26,-12,-1,9,-7,6,-23,-45,-25,-16,-17,3,0,-5,-33,-44,-16,-20,-9,-1,11,-6,-71,-19,-13,1,17,16,7,-37,-26},
{13,10,18,15,12,12,8,5,11,13,13,11,-3,3,8,3,7,7,7,5,4,-3,-5,-3,4,3,13,1,2,1,-1,2,3,5,8,4,-5,-6,-8,-11,-4,0,-5,-1,-7,-12,-8,-16,-6,-6,0,2,-9,-9,-11,-3,-9,2,3,-1,-5,-13,4,-20},
{-28,0,29,12,59,44,43,45,-24,-39,-5,1,-16,57,28,54,-13,-17,7,8,29,56,47,57,-27,-27,-16,-16,-1,17,-2,1,-9,-26,-9,-10,-2,-4,3,-3,-14,2,-11,-2,-5,2,14,5,-35,-8,11,2,8,15,-3,1,-1,-18,-9,10,-15,-25,-31,-50},
{-9,22,22,27,27,19,10,20,-17,20,32,41,58,25,30,0,-20,6,9,49,47,35,19,9,3,22,24,45,57,40,57,36,-18,28,19,47,31,34,39,23,-16,-27,15,6,9,17,10,5,-22,-23,-30,-16,-16,-23,-36,-32,-33,-28,-22,-43,-5,-32,-20,-41},
{-65,23,16,-15,-56,-34,2,13,29,-1,-20,-7,-8,-4,-38,-29,-9,24,2,-16,-20,6,22,-22,-17,-20,-12,-27,-30,-25,-14,-36,-49,-1,-27,-39,-46,-44,-33,-51,-14,-14,-22,-46,-44,-30,-15,-27,1,7,-8,-64,-43,-16,9,8,-15,36,12,-54,8,-28,24,14},
{-74,-35,-18,-18,-11,15,4,-17,-12,17,14,17,17,38,23,11,10,17,23,15,20,45,44,13,-8,22,24,27,26,33,26,3,-18,-4,21,24,27,23,9,-11,-19,-3,11,21,23,16,7,-9,-27,-11,4,13,14,4,-5,-17,-53,-34,-21,-11,-28,-14,-24,-43}};
static void init_pst(void) {
    for (int r = 0; r < 8; r++) for (int f = 0; f < 8; f++) {
        int i = r * 8 + f;
        int dr = abs(2 * r - 7), df = abs(2 * f - 7);
        int cd = ((dr > df ? dr : df) - 1) / 2; /* 0..3 */
        int cm = (dr + df) / 2 - 1;             /* 0..6 manhattan-ish */
        /* pawns */
        int pm = 0;
        if (r >= 1 && r <= 6) {
            pm = (r - 1) * 4;
            if (f == 3 || f == 4) pm += (r >= 2 && r <= 4) ? 15 : (r == 1 ? -5 : 5);
            if ((f == 2 || f == 5) && r >= 2 && r <= 4) pm += 6;
        }
        pmg[P][i] = pm; peg[P][i] = r >= 1 ? (r - 1) * 8 : 0;
        pmg[N][i] = 16 - 8 * cm + (cm == 0 ? 4 : 0); peg[N][i] = 12 - 7 * cm;
        if (r == 0 && (f == 1 || f == 6)) pmg[N][i] -= 10;
        pmg[B][i] = 12 - 4 * cm; peg[B][i] = 10 - 4 * cm;
        if (r == 0) pmg[B][i] -= 8;
        pmg[R][i] = (r == 6 ? 20 : 0) + ((f == 3 || f == 4) ? 6 : 0) - ((f == 0 || f == 7) ? 4 : 0);
        peg[R][i] = (r == 6 ? 10 : 0);
        pmg[Q][i] = 4 - 2 * cd - (r == 0 ? 0 : 0); peg[Q][i] = 12 - 6 * cd;
        int km;
        if (r == 0) km = (f == 1 || f == 6) ? 30 : (f == 0 || f == 2 || f == 7) ? 20 : (f == 3 || f == 5 ? 0 : -5);
        else if (r == 1) km = (f <= 2 || f >= 5) ? 0 : -15;
        else km = -30 - 15 * (r - 2);
        pmg[K][i] = km; peg[K][i] = 24 - 12 * cd - (cm > 4 ? 8 : 0);
    }
    if (!getenv("ENGINE_OLDPST")) for (int t = 1; t <= 6; t++) for (int i = 0; i < 64; i++) {
        int r = i >> 3, f = i & 7;
        pmg[t][i] = pesto[2 * (t - 1)][(7 - r) * 8 + f] * PESTO_W / 100;
        peg[t][i] = pesto[2 * (t - 1) + 1][(7 - r) * 8 + f] * PESTO_W / 100;
    }
    for (int t = 1; t <= 6; t++) for (int sq = 0; sq < 128; sq++) {
        if (sq & 0x88) continue;
        int r = sq >> 4, f = sq & 7;
        PMG[t][sq] = mval[t] + pmg[t][r * 8 + f]; PEG[t][sq] = eval_[t] + peg[t][r * 8 + f];
        PMG[t | 8][sq] = -(mval[t] + pmg[t][(7 - r) * 8 + f]); PEG[t | 8][sq] = -(eval_[t] + peg[t][(7 - r) * 8 + f]);
    }
}

typedef struct { uint64_t key; int mg[2], eg[2]; uint64_t passed; signed char pcnt[2][10], maxr[2][10], minr[2][10]; } PawnE;
#define PT_SIZE (1 << 14)
static PawnE ptab[PT_SIZE];
static void pawn_eval(PawnE *pe, uint64_t pk, const int *plist, int np) {
    pe->key = pk; pe->passed = 0;
    for (int c = 0; c < 2; c++) { pe->mg[c] = pe->eg[c] = 0; for (int f = 0; f < 10; f++) { pe->pcnt[c][f] = 0; pe->maxr[c][f] = -1; pe->minr[c][f] = 8; } }
    for (int i = 0; i < np; i++) {
        int sq = plist[i], pc = board[sq];
        if ((pc & 7) != P) continue;
        int c = pc >> 3, f = (sq & 7) + 1, r = sq >> 4;
        pe->pcnt[c][f]++;
        if (r > pe->maxr[c][f]) pe->maxr[c][f] = r;
        if (r < pe->minr[c][f]) pe->minr[c][f] = r;
    }
    for (int i = 0; i < np; i++) {
        int sq = plist[i], pc = board[sq];
        if ((pc & 7) != P) continue;
        int c = pc >> 3, r = sq >> 4, f = sq & 7, rr = c ? 7 - r : r, col = c ? BLACK : WHITE, o = c ^ 1, passed = 1;
        int *mg = pe->mg, *eg = pe->eg;
        for (int ff = f; ff <= f + 2; ff++) {
            if (c == 0) { if (pe->maxr[o][ff] > r) passed = 0; }
            else { if (pe->minr[o][ff] < r) passed = 0; }
        }
        if (passed) { mg[c] += passmg[rr]; eg[c] += passeg[rr]; pe->passed |= 1ULL << (r * 8 + f); }
        if (pe->pcnt[c][f + 1] > 1) { mg[c] -= 8; eg[c] -= 16; }
        int b1 = c ? sq + 15 : sq - 15, b2 = c ? sq + 17 : sq - 17, pp = P | col;
        if ((!(b1 & 0x88) && board[b1] == pp) || (!(b2 & 0x88) && board[b2] == pp)) { mg[c] += 3 + rr * 2; eg[c] += 2 + rr * 2; }
        else if ((!((sq + 1) & 0x88) && board[sq + 1] == pp) || (!((sq - 1) & 0x88) && board[sq - 1] == pp)) { mg[c] += 2 + rr * 2; eg[c] += 1 + rr; }
        if (!pe->pcnt[c][f] && !pe->pcnt[c][f + 2]) { mg[c] -= 10; eg[c] -= 12; }
    }
}
typedef struct { uint64_t key; int score; } ECE;
static ECE ecache[1 << 18];
static int evaluate_full(void);
static int evaluate(void) {
    ECE *e = &ecache[hash & ((1 << 18) - 1)];
    if (e->key == hash) return e->score;
    int v = evaluate_full();
    e->key = hash; e->score = v;
    return v;
}
static int lazy_eval(void) {
    int ph = gphase > 24 ? 24 : gphase;
    int v = (psqmg * ph + psqeg * (24 - ph)) / 24;
    return (side == WHITE ? v : -v) + 10;
}
static int evaluate_full(void) {
    int mg[2] = {0, 0}, eg[2] = {0, 0}, phase = 0;
    int katt[2] = {0, 0}, kcnt[2] = {0, 0};
    int bish[2] = {0, 0}, nonpawn[2] = {0, 0}, npawn[2] = {0, 0}, minors[2] = {0, 0}, majors[2] = {0, 0};
    int plist[64], np = 0, npc[2] = {0, 0};
    uint64_t pk = 0x5bd1e9955bd1e995ULL;
    unsigned char kzone[2][128 + 40];
    memset(kzone, 0, sizeof kzone);
    for (int c = 0; c < 2; c++) {
        int k = kingsq[c] + 20; /* offset so neighbours stay in range */
        for (int d = -17; d <= 17; d++) if ((d >= -17 && d <= -15) || (d >= -1 && d <= 1) || (d >= 15 && d <= 17)) kzone[c][k + d] = 1;
    }
    for (int sq = 0; sq < 128; sq++) {
        if (sq & 0x88) { sq += 7; continue; }
        int pc = board[sq];
        if (!pc) continue;
        plist[np++] = sq;
        if ((pc & 7) != P && (pc & 7) != K) npc[pc >> 3]++;
        if ((pc & 7) == P) { pk ^= zp[pc][sq]; npawn[pc >> 3]++; }
    }
    PawnE *pe = &ptab[pk & (PT_SIZE - 1)];
    if (pe->key != pk) pawn_eval(pe, pk, plist, np);
    signed char (*pcnt)[10] = pe->pcnt, (*maxr)[10] = pe->maxr, (*minr)[10] = pe->minr;
    mg[0] += pe->mg[0]; mg[1] += pe->mg[1]; eg[0] += pe->eg[0]; eg[1] += pe->eg[1];
    for (int pi = 0; pi < np; pi++) {
        int sq = plist[pi];
        int pc = board[sq];
        int c = pc >> 3, t = pc & 7, r = sq >> 4, f = sq & 7;
        int rr = c ? 7 - r : r;
        int col = c ? BLACK : WHITE;
        int mob = 0, kz = 0;
        if (t != P && t != K) {
            int a1 = c ? sq - 15 : sq + 15, a2 = c ? sq - 17 : sq + 17, ep_ = (P | (col ^ 8));
            if ((!(a1 & 0x88) && board[a1] == ep_) || (!(a2 & 0x88) && board[a2] == ep_)) { mg[c] -= 40; eg[c] -= 30; }
        }
        const unsigned char *kzo = kzone[c ^ 1] + 20;
        switch (t) {
        case P: {
            if ((pe->passed >> (r * 8 + f)) & 1) {
                int front = sq + (c ? -16 : 16);
                if (!(front & 0x88) && board[front]) eg[c] -= passeg[rr] / 3;
                if (!npc[c ^ 1]) {
                    int psq = c ? f : 112 + f, ok2 = kingsq[c ^ 1];
                    int pd = 7 - rr; if (rr == 1) pd = 5;
                    int kd = abs((ok2 >> 4) - (psq >> 4)); int t3 = abs((ok2 & 7) - (psq & 7)); if (t3 > kd) kd = t3;
                    if ((side >> 3) == (c ^ 1)) kd--;
                    if (kd > pd) eg[c] += 500;
                }
                if (rr >= 3) {
                    int ok = kingsq[c ^ 1], mk = kingsq[c];
                    int dO = abs((ok >> 4) - (front >> 4)); int t2 = abs((ok & 7) - (front & 7)); if (t2 > dO) dO = t2;
                    int dM = abs((mk >> 4) - (front >> 4)); t2 = abs((mk & 7) - (front & 7)); if (t2 > dM) dM = t2;
                    eg[c] += (dO * 5 - dM * 2) * (rr - 2);
                }
            }
            break;
        }
        case N:
            if (rr >= 3 && rr <= 5) {
                int b1 = c ? sq + 15 : sq - 15, b2 = c ? sq + 17 : sq - 17, op = c ^ 1, safe = 1;
                if ((!(b1 & 0x88) && board[b1] == (P | col)) || (!(b2 & 0x88) && board[b2] == (P | col))) {
                    for (int ff = f; ff <= f + 2; ff += 2) {
                        if (c == 0) { if (maxr[op][ff] > r) safe = 0; } else { if (minr[op][ff] < r) safe = 0; }
                    }
                    if (safe) { mg[c] += 25; eg[c] += 10; }
                }
            }
            phase += 1; nonpawn[c] += 3; minors[c]++;
            for (int i = 0; i < 8; i++) {
                int s = sq + noff[i];
                if (s & 0x88) continue;
                if (!board[s] || (board[s] & 8) != col) mob++;
                kz += kzo[s];
            }
            mg[c] += 4 * (mob - 4); eg[c] += 4 * (mob - 4);
            if (kz) { katt[c] += 2 * kz; kcnt[c]++; }
            break;
        case B: case R: case Q: {
            if (t == B) { phase += 1; nonpawn[c] += 3; bish[c]++; minors[c]++; }
            else if (t == R) { phase += 2; nonpawn[c] += 5; majors[c]++; }
            else { phase += 4; nonpawn[c] += 9; majors[c]++; }
            for (int i = 0; i < 8; i++) {
                int d;
                if (i < 4) { if (t == R) continue; d = boff[i]; } else { if (t == B) continue; d = roff[i - 4]; }
                for (int s = sq + d; !(s & 0x88); s += d) {
                    kz += kzo[s];
                    if (!board[s]) mob++;
                    else { if ((board[s] & 8) != col) mob++; break; }
                }
            }
            if (kz) { katt[c] += (t == B ? 2 : t == R ? 3 : 5) * kz; kcnt[c]++; }
            if (t == B) { mg[c] += 5 * (mob - 7); eg[c] += 5 * (mob - 7); }
            else if (t == R) {
                mg[c] += 2 * (mob - 7); eg[c] += 4 * (mob - 7);
                if (!pcnt[c][f + 1]) { if (!pcnt[c ^ 1][f + 1]) { mg[c] += 25; eg[c] += 10; } else { mg[c] += 12; eg[c] += 5; } }
            } else { mg[c] += 1 * (mob - 14); eg[c] += 2 * (mob - 14); }
            break;
        }
        case K: {
            if (rr <= 1) {
                int dir = c ? -16 : 16, sh = 0;
                for (int df = -1; df <= 1; df++) {
                    int s1 = sq + dir + df, s2 = sq + 2 * dir + df;
                    if (!(s1 & 0x88) && board[s1] == (P | col)) sh += 12;
                    else if (!(s2 & 0x88) && board[s2] == (P | col)) sh += 6;
                    else sh -= 8;
                }
                mg[c] += sh;
                for (int ff = f; ff <= f + 2; ff++) {
                    if (ff < 1 || ff > 8) continue;
                    if (!pcnt[c][ff]) mg[c] -= pcnt[c ^ 1][ff] ? 12 : 22;
                }
            }
            break;
        }
        }
    }
    for (int c = 0; c < 2; c++) if (kcnt[c] >= 2) { int u = katt[c]; int b = u * u * KSW / 100; if (b > 700) b = 700; mg[c] += b; }
    if (bish[0] >= 2) { mg[0] += 30; eg[0] += 50; }
    if (bish[1] >= 2) { mg[1] += 30; eg[1] += 50; }
    if (phase > 24) phase = 24;
    {
        int d = (eg[0] - eg[1] + psqeg);
        if (phase <= 8 && abs(d) > 300) {
            int w = d > 0 ? 0 : 1, lk = kingsq[w ^ 1], wk = kingsq[w];
            if (npawn[w ^ 1] == 0) {
                int cdist = abs(2 * (lk >> 4) - 7) + abs(2 * (lk & 7) - 7);
                int kd = abs((lk >> 4) - (wk >> 4)) + abs((lk & 7) - (wk & 7));
                eg[w] += 12 * cdist + 6 * (14 - kd);
            }
        }
    }
    int mgd = mg[0] - mg[1] + psqmg, egd = eg[0] - eg[1] + psqeg;
    int score = (mgd * phase + egd * (24 - phase)) / 24;
    /* draw-ish material */
    if (!npawn[0] && !npawn[1] && !majors[0] && !majors[1] && minors[0] <= 1 && minors[1] <= 1) return 0;
    int strong = score > 0 ? 0 : 1;
    if (!npawn[strong]) {
        int diff = nonpawn[strong] - nonpawn[strong ^ 1];
        if (diff <= 3) score /= (majors[strong] || minors[strong] > 1) ? 4 : 16;
    }
    if (score > 20000) score = 20000;
    if (score < -20000) score = -20000;
    return (side == WHITE ? score : -score) + 10;
}

/* ---------------- search ---------------- */
typedef struct { uint64_t key; int32_t move; int16_t score; int8_t depth; uint8_t flag; } TTE;
#define TT_BITS 22
static TTE *tt;
enum { TT_NONE, TT_UPPER, TT_LOWER, TT_EXACT };

static int64_t nodes, t_hard, node_limit;
static int stop, can_stop;
static int killers[MAXPLY + 2][2];
static int hist_t[16][128];
static int counter[16][128];
static int prev_cm(void) {
    if (!hply) return 0;
    int pm = ust[hply - 1].move;
    if (!pm) return 0;
    return counter[board[TO(pm)]][TO(pm)];
}
static int lmr[64][64];

static void check_time(void) {
    if (can_stop && (nodes >= node_limit || ((nodes & 1023) == 0 && now_ms() >= t_hard))) stop = 1;
}

static int is_rep(void) {
    for (int i = hply - 2; i >= 0 && i >= hply - fifty; i -= 2)
        if (hhist[i] == hash) return 1;
    return 0;
}

static const int seev[7] = {0, 100, 320, 330, 500, 900, 20000};
static int lva(int sq, int by, int *from) {
    int s;
    if (by == WHITE) {
        s = sq - 15; if (!(s & 0x88) && board[s] == (P | WHITE)) { *from = s; return P; }
        s = sq - 17; if (!(s & 0x88) && board[s] == (P | WHITE)) { *from = s; return P; }
    } else {
        s = sq + 15; if (!(s & 0x88) && board[s] == (P | BLACK)) { *from = s; return P; }
        s = sq + 17; if (!(s & 0x88) && board[s] == (P | BLACK)) { *from = s; return P; }
    }
    for (int i = 0; i < 8; i++) { s = sq + noff[i]; if (!(s & 0x88) && board[s] == (N | by)) { *from = s; return N; } }
    int bq = -1, rq = -1, rr = -1;
    for (int i = 0; i < 4; i++) {
        for (s = sq + boff[i]; !(s & 0x88); s += boff[i]) {
            int pc = board[s];
            if (pc) { if (pc == (B | by)) { *from = s; return B; } if (pc == (Q | by)) bq = s; break; }
        }
    }
    for (int i = 0; i < 4; i++) {
        for (s = sq + roff[i]; !(s & 0x88); s += roff[i]) {
            int pc = board[s];
            if (pc) { if (pc == (R | by)) rr = s; else if (pc == (Q | by)) rq = s; break; }
        }
    }
    if (rr >= 0) { *from = rr; return R; }
    if (bq >= 0) { *from = bq; return Q; }
    if (rq >= 0) { *from = rq; return Q; }
    for (int i = 0; i < 8; i++) { s = sq + koff[i]; if (!(s & 0x88) && board[s] == (K | by)) { *from = s; return K; } }
    return 0;
}
static int see(int m) {
    int f = FROM(m), t = TO(m);
    int gain[40], d = 0, rem[40], remp[40], nr = 0;
    int victim = (FLAGS(m) & F_EP) ? P : (board[t] & 7);
    int cur = PROMO(m) ? PROMO(m) : (board[f] & 7);
    gain[0] = seev[victim] + (PROMO(m) ? seev[PROMO(m)] - 100 : 0);
    int savedT = board[t];
    rem[nr] = f; remp[nr++] = board[f]; board[f] = 0;
    if (FLAGS(m) & F_EP) { int cs = side == WHITE ? t - 16 : t + 16; rem[nr] = cs; remp[nr++] = board[cs]; board[cs] = 0; }
    int stm = side ^ 8;
    while (d < 38) {
        int from, a = lva(t, stm, &from);
        if (!a) break;
        d++;
        gain[d] = seev[cur] - gain[d - 1];
        if (cur == K) { d -= 2; if (d < 0) d = 0; break; }
        rem[nr] = from; remp[nr++] = board[from]; board[from] = 0;
        board[t] = a | stm;
        cur = a; stm ^= 8;
    }
    while (nr) { nr--; board[rem[nr]] = remp[nr]; }
    board[t] = savedT;
    while (d > 0) { if (-gain[d - 1] > gain[d]) ; else gain[d - 1] = -gain[d]; d--; }
    return gain[0];
}

static int victim_val(int m) {
    if (FLAGS(m) & F_EP) return 100;
    return mval[board[TO(m)] & 7];
}

static void score_moves(int *ml, int *sc, int n, int ttm, int ply) {
    int cm = ply <= MAXPLY ? prev_cm() : 0;
    for (int i = 0; i < n; i++) {
        int m = ml[i];
        if (m == ttm) sc[i] = 1 << 30;
        else if (FLAGS(m) & F_CAP) {
            sc[i] = 1000000 + victim_val(m) * 10 - (board[FROM(m)] & 7) + (PROMO(m) == Q ? 5000 : 0);
            if (!PROMO(m) && seev[board[FROM(m)] & 7] > victim_val(m) && see(m) < 0) sc[i] -= 1100000 - 500000;
        }
        else if (PROMO(m)) sc[i] = PROMO(m) == Q ? 990000 : -100000;
        else if (ply <= MAXPLY && m == killers[ply][0]) sc[i] = 900000;
        else if (ply <= MAXPLY && m == killers[ply][1]) sc[i] = 899000;
        else if (m == cm) sc[i] = 898000;
        else sc[i] = hist_t[board[FROM(m)]][TO(m)];
    }
}

static int pick(int *ml, int *sc, int n, int i) {
    int b = i;
    for (int j = i + 1; j < n; j++) if (sc[j] > sc[b]) b = j;
    int t = ml[i]; ml[i] = ml[b]; ml[b] = t;
    t = sc[i]; sc[i] = sc[b]; sc[b] = t;
    return ml[i];
}

static int qsearch(int alpha, int beta, int ply) {
    nodes++; check_time();
    if (stop) return 0;
    if (ply >= MAXPLY) return evaluate();
    int incheck = in_check();
    int stand = -INF, best = -INF;
    TTE *e = &tt[hash & ((1u << TT_BITS) - 1)];
    int ttm = 0, oldalpha = alpha;
    if (e->key == hash) {
        int s = e->score;
        if (s > MATEB) s -= ply; else if (s < -MATEB) s += ply;
        if (e->flag == TT_EXACT || (e->flag == TT_LOWER && s >= beta) || (e->flag == TT_UPPER && s <= alpha)) return s;
        ttm = e->move;
    }
    if (!incheck) {
        int lz = lazy_eval();
        if (lz - 450 >= beta) return lz - 450;
        stand = evaluate();
        if (stand >= beta) return stand;
        if (stand > alpha) alpha = stand;
        best = stand;
    }
    int ml[256], sc[256];
    int n = gen(ml, !incheck);
    score_moves(ml, sc, n, ttm, MAXPLY + 1);
    int legal = 0, bestm = 0;
    for (int i = 0; i < n; i++) {
        int m = pick(ml, sc, n, i);
        int vv = victim_val(m);
        if (!incheck && !PROMO(m)) {
            if (stand + vv + 200 < alpha) continue;
            if (seev[board[FROM(m)] & 7] > vv && see(m) < 0) continue;
        }
        if (!make(m)) continue;
        legal++;
        int v = -qsearch(-beta, -alpha, ply + 1);
        unmake();
        if (stop) return 0;
        if (v > best) { best = v; bestm = m; if (v > alpha) { alpha = v; if (v >= beta) break; } }
    }
    if (incheck && !legal) return -MATE + ply;
    if (e->key != hash ? e->depth <= 1 : e->depth <= 0) {
        int s = best;
        if (s > MATEB) s += ply; else if (s < -MATEB) s -= ply;
        e->key = hash; e->move = bestm; e->score = (int16_t)s; e->depth = 0;
        e->flag = best >= beta ? TT_LOWER : (best > oldalpha ? TT_EXACT : TT_UPPER);
    }
    return best;
}

static int nonpawn_side(void) {
    for (int sq = 0; sq < 128; sq++) {
        if (sq & 0x88) { sq += 7; continue; }
        int pc = board[sq];
        if (pc && (pc & 8) == side && (pc & 7) != P && (pc & 7) != K) return 1;
    }
    return 0;
}

static int search(int depth, int alpha, int beta, int ply, int donull) {
    int pv = beta - alpha > 1;
    if (ply && (fifty >= 100 || is_rep())) return 0;
    int incheck = in_check();
    if (incheck) depth++;
    if (depth <= 0) return qsearch(alpha, beta, ply);
    nodes++; check_time();
    if (stop) return 0;
    if (ply >= MAXPLY) return evaluate();
    /* mate distance pruning */
    if (alpha < -MATE + ply) alpha = -MATE + ply;
    if (beta > MATE - ply - 1) beta = MATE - ply - 1;
    if (alpha >= beta) return alpha;

    TTE *e = &tt[hash & ((1u << TT_BITS) - 1)];
    int ttm = 0;
    if (e->key == hash) {
        ttm = e->move;
        if (e->depth >= depth && !pv) {
            int s = e->score;
            if (s > MATEB) s -= ply; else if (s < -MATEB) s += ply;
            if (e->flag == TT_EXACT || (e->flag == TT_LOWER && s >= beta) || (e->flag == TT_UPPER && s <= alpha)) return s;
        }
    }
    if (!ttm && depth >= 4) depth--;
    int ev = incheck ? -INF : evaluate();
    if (!pv && !incheck) {
        if (depth <= 6 && ev - 80 * depth >= beta && beta < MATEB && beta > -MATEB) return ev;
        if (donull && depth >= 3 && ev >= beta && nonpawn_side()) {
            int Rr = 3 + depth / 6;
            make_null();
            int v = -search(depth - 1 - Rr, -beta, -beta + 1, ply + 1, 0);
            unmake_null();
            if (stop) return 0;
            if (v >= beta) return v >= MATEB ? beta : v;
        }
    }
    int ml[256], sc[256];
    int n = gen(ml, 0);
    score_moves(ml, sc, n, ttm, ply);
    int best = -INF, bestm = 0, legal = 0, oldalpha = alpha;
    int quiets[256], nq = 0;
    for (int i = 0; i < n; i++) {
        int m = pick(ml, sc, n, i);
        int quiet = !(FLAGS(m) & F_CAP) && !PROMO(m);
        if (!pv && !incheck && quiet && legal > 0 && best > -MATEB) {
            if (depth <= 3 && legal >= 3 + depth * depth * 2) continue;
            if (depth <= 2 && ev + 120 * depth <= alpha) continue;
        }
        if (!make(m)) continue;
        legal++;
        int gives = in_check();
        int nd = depth - 1, v;
        if (legal == 1) v = -search(nd, -beta, -alpha, ply + 1, 1);
        else {
            int r = 0;
            if (depth >= 3 && quiet && !incheck && !gives && legal > 3) {
                r = lmr[depth < 63 ? depth : 63][legal < 63 ? legal : 63];
                if (pv) r--;
                if (m == killers[ply][0] || m == killers[ply][1]) r--;
                { int h = hist_t[board[TO(m)]][TO(m)]; if (h > 30000) r--; else if (h < -30000) r++; }
                if (r < 0) r = 0;
                if (r > nd - 1) r = nd - 1;
                if (r < 0) r = 0;
            }
            v = -search(nd - r, -alpha - 1, -alpha, ply + 1, 1);
            if (v > alpha && r) v = -search(nd, -alpha - 1, -alpha, ply + 1, 1);
            if (v > alpha && v < beta) v = -search(nd, -beta, -alpha, ply + 1, 1);
        }
        unmake();
        if (stop) return 0;
        if (v > best) {
            best = v; bestm = m;
            if (v > alpha) {
                alpha = v;
                if (v >= beta) {
                    if (quiet) {
                        if (killers[ply][0] != m) { killers[ply][1] = killers[ply][0]; killers[ply][0] = m; }
                        if (hply && ust[hply - 1].move) { int pm = ust[hply - 1].move; counter[board[TO(pm)]][TO(pm)] = m; }
                        int pc = board[FROM(m)];
                        hist_t[pc][TO(m)] += depth * depth;
                        for (int q = 0; q < nq; q++) { int qm = quiets[q]; hist_t[board[FROM(qm)]][TO(qm)] -= depth * depth; }
                        if (hist_t[pc][TO(m)] > 400000) for (int a = 0; a < 16; a++) for (int b = 0; b < 128; b++) hist_t[a][b] /= 2;
                    }
                    break;
                }
            }
        }
        if (quiet && nq < 256) quiets[nq++] = m;
    }
    if (!legal) return incheck ? -MATE + ply : 0;
    int s = best;
    if (s > MATEB) s += ply; else if (s < -MATEB) s -= ply;
    if (e->key != hash || depth >= e->depth || best >= beta || best > oldalpha) {
        e->key = hash; e->move = bestm; e->score = (int16_t)s; e->depth = (int8_t)depth;
        e->flag = best >= beta ? TT_LOWER : (best > oldalpha ? TT_EXACT : TT_UPPER);
    }
    return best;
}

/* ---------------- root ---------------- */
static void move_str(int m, char *buf) {
    int f = FROM(m), t = TO(m);
    buf[0] = 'a' + (f & 7); buf[1] = '1' + (f >> 4); buf[2] = 'a' + (t & 7); buf[3] = '1' + (t >> 4);
    int p = PROMO(m), k = 4;
    if (p) buf[k++] = " pnbrqk"[p];
    buf[k] = 0;
}

static int root_moves(int *rm) {
    int ml[256], n = gen(ml, 0), k = 0;
    for (int i = 0; i < n; i++) if (make(ml[i])) { unmake(); rm[k++] = ml[i]; }
    return k;
}

static int search_root_move(int m, int depth, int prev, int have_prev) {
    make(m);
    int v;
    if (!have_prev || prev > MATEB || prev < -MATEB) {
        v = -search(depth - 1, -INF, INF, 1, 1);
    } else {
        int delta = 35, a = prev - delta, b = prev + delta;
        for (;;) {
            if (a < -INF) a = -INF;
            if (b > INF) b = INF;
            v = -search(depth - 1, -b, -a, 1, 1);
            if (stop) break;
            if (v <= a && a > -INF) { a = v - delta; delta *= 3; if (delta > 1000) a = -INF; }
            else if (v >= b && b < INF) { b = v + delta; delta *= 3; if (delta > 1000) b = INF; }
            else break;
        }
    }
    unmake();
    return v;
}

static int run(int ms, int *rm, int *rs) {
    int64_t start = now_ms();
    int n = root_moves(rm);
    if (n == 0) return 0;
    tt = calloc((size_t)1 << TT_BITS, sizeof(TTE));
    for (int d = 1; d < 64; d++) for (int m = 1; m < 64; m++) {
        int r = (int)(0.75 + log((double)d) * log((double)m) / 2.25);
        lmr[d][m] = r;
    }
    int64_t budget = ms;
    t_hard = start + (int64_t)(budget * 0.85) - 20;
    node_limit = budget * 2000;
    int nodes_only = getenv("ENGINE_NODES_ONLY") != NULL;
    if (nodes_only) t_hard = INT64_MAX;
    int64_t soft_nodes = node_limit * 50 / 100;
    for (int i = 0; i < n; i++) rs[i] = 0;
    int cur[256];
    for (int depth = 1; depth < MAXPLY - 10; depth++) {
        can_stop = depth > 1;
        int done = 0;
        for (int i = 0; i < n; i++) {
            int dd = depth;
            if (depth >= 5 && i > 0 && rs[0] < MATEB && rs[i] > -MATEB) {
                if (rs[i] < rs[0] - 400) dd -= 2; else if (rs[i] < rs[0] - 150) dd -= 1;
            }
            cur[i] = search_root_move(rm[i], dd, rs[i], depth > 1);
            if (stop) break;
            done++;
        }
        if (done == 0) break;
        if (done < n) {
            int delta = cur[0] - rs[0];
            if (rs[0] > MATEB || rs[0] < -MATEB || cur[0] > MATEB || cur[0] < -MATEB) delta = 0;
            for (int i = done; i < n; i++) {
                int v = rs[i];
                if (v < MATEB && v > -MATEB) { v += delta; if (v > MATEB - 1) v = MATEB - 1; if (v < -MATEB + 1) v = -MATEB + 1; }
                cur[i] = v;
            }
        }
        for (int i = 0; i < n; i++) rs[i] = cur[i];
        /* stable insertion sort by score desc */
        for (int i = 1; i < n; i++) {
            int m = rm[i], s = rs[i], j = i - 1;
            while (j >= 0 && rs[j] < s) { rm[j + 1] = rm[j]; rs[j + 1] = rs[j]; j--; }
            rm[j + 1] = m; rs[j + 1] = s;
        }
        if (getenv("ENGINE_DEBUG")) fprintf(stderr, "depth %d nodes %lld ms %lld best %d\n", depth, (long long)nodes, (long long)(now_ms() - start), rs[0]);
        if (done < n || nodes > soft_nodes) break;
        if (!nodes_only && now_ms() - start > budget * 55 / 100) break;
        if (n == 1 && depth >= 4) break;
        if (rs[0] > MATEB && depth > MATE - rs[0] + 2) break;
    }
    return n;
}

static uint64_t perft(int d) {
    if (d == 0) return 1;
    int ml[256], n = gen(ml, 0); uint64_t c = 0;
    for (int i = 0; i < n; i++) if (make(ml[i])) { c += perft(d - 1); unmake(); }
    return c;
}

int main(int argc, char **argv) {
    init_tables(); init_pst();
    if (argc < 3) { fprintf(stderr, "usage: engine move|analyze \"<fen>\" <ms>\n"); return 1; }
    parse_fen(argv[2]);
    int ms = argc > 3 ? atoi(argv[3]) : 1000;
    if (ms < 1) ms = 1;
    if (!strcmp(argv[1], "perft")) { printf("%llu\n", (unsigned long long)perft(ms)); return 0; }
    if (!strcmp(argv[1], "bench")) { int64_t t0 = now_ms(); int x = 0; for (int i = 0; i < 1000000; i++) { board[0x77] = (i & 1) ? (R | BLACK) : 0; x += evaluate_full(); } printf("%d %lld ms/1M evals\n", x, (long long)(now_ms() - t0));
        t0 = now_ms(); int ml[256]; for (int i = 0; i < 1000000; i++) x += gen(ml, 0); printf("%d %lld ms/1M gens\n", x, (long long)(now_ms() - t0)); return 0; }
    if (!strcmp(argv[1], "eval")) { printf("%d\n", evaluate()); return 0; }
    int rm[256], rs[256]; char buf[8];
    int n = run(ms, rm, rs);
    if (!strcmp(argv[1], "analyze")) {
        for (int i = 0; i < n; i++) { move_str(rm[i], buf); printf("%s %d\n", buf, rs[i]); }
    } else {
        if (n == 0) printf("0000\n");
        else { move_str(rm[0], buf); printf("%s\n", buf); }
    }
    fflush(stdout);
    return 0;
}

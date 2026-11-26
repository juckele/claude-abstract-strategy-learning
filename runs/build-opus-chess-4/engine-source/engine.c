/* Simple 0x88 chess engine: alpha-beta PVS, TT, quiescence, tapered eval. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <math.h>

enum { EMPTY = 0, PAWN = 1, KNIGHT, BISHOP, ROOK, QUEEN, KING };
#define WHITE 0
#define BLACK 1
#define INF 32500
#define MATE 32000
#define MATEB 31000
#define MAXPLY 128

static int board[128];
static int side, castle, ep, half, ksq[2];
static uint64_t hash;

static uint64_t zob[16][128], zside, zcas[16], zep[128];
static int cmask[128];
static unsigned char aligned[240];

typedef struct { int move, captured, castle, ep, half; uint64_t hash; } Undo;
static Undo stk[1200];
static int sp;

#define MV(f, t, p, fl) ((f) | ((t) << 7) | ((p) << 14) | ((fl) << 18))
#define FROM(m) ((m) & 127)
#define TO(m) (((m) >> 7) & 127)
#define PROMO(m) (((m) >> 14) & 7)
#define FLAGS(m) ((m) >> 18)
#define F_CAP 1
#define F_EP 2
#define F_CASTLE 4
#define F_DOUBLE 8

static const int KN[8] = {33, 31, 18, 14, -33, -31, -18, -14};
static const int KG[8] = {1, -1, 16, -16, 15, 17, -15, -17};
static const int BD[4] = {15, 17, -15, -17};
static const int RD[4] = {1, -1, 16, -16};

static uint64_t rs = 0x9E3779B97F4A7C15ULL;
static uint64_t rnd64(void) {
    rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return rs;
}

static void init_tables(void) {
    for (int p = 0; p < 16; p++)
        for (int s = 0; s < 128; s++) zob[p][s] = rnd64();
    zside = rnd64();
    for (int i = 0; i < 16; i++) zcas[i] = rnd64();
    for (int i = 0; i < 128; i++) zep[i] = rnd64();
    for (int i = 0; i < 128; i++) cmask[i] = 15;
    cmask[0] &= ~2; cmask[7] &= ~1; cmask[4] &= ~3;
    cmask[0x70] &= ~8; cmask[0x77] &= ~4; cmask[0x74] &= ~12;
    {
        static const int D8[8] = {1, -1, 16, -16, 15, 17, -15, -17};
        for (int i = 0; i < 8; i++) for (int k = 1; k < 8; k++) aligned[D8[i] * k + 119] = 1;
    }
}

static uint64_t compute_hash(void) {
    uint64_t h = 0;
    for (int s = 0; s < 128; s++)
        if (!(s & 0x88) && board[s]) h ^= zob[board[s]][s];
    if (side == BLACK) h ^= zside;
    h ^= zcas[castle];
    if (ep >= 0) h ^= zep[ep];
    return h;
}

static int parse_fen(const char *fen) {
    memset(board, 0, sizeof(board));
    int r = 7, f = 0;
    const char *p = fen;
    for (; *p && *p != ' '; p++) {
        char c = *p;
        if (c == '/') { r--; f = 0; continue; }
        if (c >= '1' && c <= '8') { f += c - '0'; continue; }
        int col = (c >= 'a') ? BLACK : WHITE;
        char lc = c | 32;
        int t = lc == 'p' ? PAWN : lc == 'n' ? KNIGHT : lc == 'b' ? BISHOP : lc == 'r' ? ROOK : lc == 'q' ? QUEEN : KING;
        if (r >= 0 && f < 8) {
            board[r * 16 + f] = t | (col << 3);
            if (t == KING) ksq[col] = r * 16 + f;
        }
        f++;
    }
    while (*p == ' ') p++;
    side = (*p == 'b') ? BLACK : WHITE;
    if (*p) p++;
    while (*p == ' ') p++;
    castle = 0;
    for (; *p && *p != ' '; p++) {
        if (*p == 'K') castle |= 1;
        else if (*p == 'Q') castle |= 2;
        else if (*p == 'k') castle |= 4;
        else if (*p == 'q') castle |= 8;
    }
    while (*p == ' ') p++;
    ep = -1;
    if (*p && *p != '-') {
        int ef = p[0] - 'a', er = p[1] - '1';
        if (ef >= 0 && ef < 8 && er >= 0 && er < 8) ep = er * 16 + ef;
        p += 2;
    } else if (*p) p++;
    while (*p == ' ') p++;
    half = 0;
    if (*p) half = atoi(p);
    /* sanity on castling rights */
    if (board[4] != KING) castle &= ~3;
    if (board[7] != ROOK) castle &= ~1;
    if (board[0] != ROOK) castle &= ~2;
    if (board[0x74] != (KING | 8)) castle &= ~12;
    if (board[0x77] != (ROOK | 8)) castle &= ~4;
    if (board[0x70] != (ROOK | 8)) castle &= ~8;
    sp = 0;
    hash = compute_hash();
    return 1;
}

static int attacked(int sq, int by) {
    int s;
    if (by == WHITE) {
        s = sq - 15; if (!(s & 0x88) && board[s] == PAWN) return 1;
        s = sq - 17; if (!(s & 0x88) && board[s] == PAWN) return 1;
    } else {
        s = sq + 15; if (!(s & 0x88) && board[s] == (PAWN | 8)) return 1;
        s = sq + 17; if (!(s & 0x88) && board[s] == (PAWN | 8)) return 1;
    }
    int c = by << 3;
    for (int i = 0; i < 8; i++) {
        s = sq + KN[i]; if (!(s & 0x88) && board[s] == (KNIGHT | c)) return 1;
        s = sq + KG[i]; if (!(s & 0x88) && board[s] == (KING | c)) return 1;
    }
    for (int i = 0; i < 4; i++) {
        int d = BD[i];
        for (s = sq + d; !(s & 0x88); s += d) {
            int p = board[s];
            if (p) { if (p == (BISHOP | c) || p == (QUEEN | c)) return 1; break; }
        }
        d = RD[i];
        for (s = sq + d; !(s & 0x88); s += d) {
            int p = board[s];
            if (p) { if (p == (ROOK | c) || p == (QUEEN | c)) return 1; break; }
        }
    }
    return 0;
}

static int gen(int *ml, int caps) {
    int n = 0, us = side, them = us ^ 1;
    for (int sq = 0; sq < 128; sq++) {
        if (sq & 0x88) { sq += 7; continue; }
        int p = board[sq];
        if (!p || (p >> 3) != us) continue;
        int t = p & 7;
        if (t == PAWN) {
            int dir = us == WHITE ? 16 : -16;
            int startr = us == WHITE ? 1 : 6, promr = us == WHITE ? 7 : 0;
            int to = sq + dir;
            if (!(to & 0x88) && !board[to]) {
                if ((to >> 4) == promr) {
                    ml[n++] = MV(sq, to, QUEEN, 0);
                    if (!caps) for (int pr = ROOK; pr >= KNIGHT; pr--) ml[n++] = MV(sq, to, pr, 0);
                } else if (!caps) {
                    ml[n++] = MV(sq, to, 0, 0);
                    int to2 = to + dir;
                    if ((sq >> 4) == startr && !board[to2]) ml[n++] = MV(sq, to2, 0, F_DOUBLE);
                }
            }
            for (int k = -1; k <= 1; k += 2) {
                to = sq + dir + k;
                if (to & 0x88) continue;
                if (board[to] && (board[to] >> 3) == them) {
                    if ((to >> 4) == promr) {
                        ml[n++] = MV(sq, to, QUEEN, F_CAP);
                        if (!caps) for (int pr = ROOK; pr >= KNIGHT; pr--) ml[n++] = MV(sq, to, pr, F_CAP);
                    } else ml[n++] = MV(sq, to, 0, F_CAP);
                } else if (to == ep) ml[n++] = MV(sq, to, 0, F_CAP | F_EP);
            }
        } else if (t == KNIGHT || t == KING) {
            const int *off = t == KNIGHT ? KN : KG;
            for (int i = 0; i < 8; i++) {
                int to = sq + off[i];
                if (to & 0x88) continue;
                int q = board[to];
                if (!q) { if (!caps) ml[n++] = MV(sq, to, 0, 0); }
                else if ((q >> 3) == them) ml[n++] = MV(sq, to, 0, F_CAP);
            }
        } else {
            int dirs[8], nd = 0;
            if (t != ROOK) for (int i = 0; i < 4; i++) dirs[nd++] = BD[i];
            if (t != BISHOP) for (int i = 0; i < 4; i++) dirs[nd++] = RD[i];
            for (int i = 0; i < nd; i++) {
                int d = dirs[i];
                for (int to = sq + d; !(to & 0x88); to += d) {
                    int q = board[to];
                    if (!q) { if (!caps) ml[n++] = MV(sq, to, 0, 0); }
                    else { if ((q >> 3) == them) ml[n++] = MV(sq, to, 0, F_CAP); break; }
                }
            }
        }
    }
    if (!caps) {
        if (us == WHITE) {
            if ((castle & 1) && !board[5] && !board[6] && board[7] == ROOK &&
                !attacked(4, BLACK) && !attacked(5, BLACK) && !attacked(6, BLACK))
                ml[n++] = MV(4, 6, 0, F_CASTLE);
            if ((castle & 2) && !board[1] && !board[2] && !board[3] && board[0] == ROOK &&
                !attacked(4, BLACK) && !attacked(3, BLACK) && !attacked(2, BLACK))
                ml[n++] = MV(4, 2, 0, F_CASTLE);
        } else {
            if ((castle & 4) && !board[0x75] && !board[0x76] && board[0x77] == (ROOK | 8) &&
                !attacked(0x74, WHITE) && !attacked(0x75, WHITE) && !attacked(0x76, WHITE))
                ml[n++] = MV(0x74, 0x76, 0, F_CASTLE);
            if ((castle & 8) && !board[0x71] && !board[0x72] && !board[0x73] && board[0x70] == (ROOK | 8) &&
                !attacked(0x74, WHITE) && !attacked(0x73, WHITE) && !attacked(0x72, WHITE))
                ml[n++] = MV(0x74, 0x72, 0, F_CASTLE);
        }
    }
    return n;
}

static void unmake(void) {
    sp--;
    Undo *u = &stk[sp];
    int m = u->move, f = FROM(m), t = TO(m), fl = FLAGS(m);
    side ^= 1;
    int p = board[t];
    if (PROMO(m)) p = PAWN | (side << 3);
    board[f] = p;
    board[t] = 0;
    if (fl & F_EP) board[t + (side == WHITE ? -16 : 16)] = u->captured;
    else board[t] = u->captured;
    if (fl & F_CASTLE) {
        if (t > f) { board[t + 1] = board[t - 1]; board[t - 1] = 0; }
        else { board[t - 2] = board[t + 1]; board[t + 1] = 0; }
    }
    if ((p & 7) == KING) ksq[side] = f;
    castle = u->castle; ep = u->ep; half = u->half; hash = u->hash;
}

static int make_chk(int m, int need);
static int make(int m) { return make_chk(m, 1); }
static int make_chk(int m, int need) {
    Undo *u = &stk[sp];
    u->move = m; u->castle = castle; u->ep = ep; u->half = half; u->hash = hash;
    int f = FROM(m), t = TO(m), fl = FLAGS(m), p = board[f], cap;
    hash ^= zside;
    if (ep >= 0) hash ^= zep[ep];
    hash ^= zcas[castle];
    if (fl & F_EP) {
        int cs = t + (side == WHITE ? -16 : 16);
        cap = board[cs]; board[cs] = 0; hash ^= zob[cap][cs];
    } else {
        cap = board[t];
        if (cap) hash ^= zob[cap][t];
    }
    u->captured = cap;
    board[t] = p; board[f] = 0;
    hash ^= zob[p][f] ^ zob[p][t];
    if (PROMO(m)) {
        int np = PROMO(m) | (side << 3);
        board[t] = np;
        hash ^= zob[p][t] ^ zob[np][t];
    }
    if (fl & F_CASTLE) {
        int rf, rt;
        if (t > f) { rf = t + 1; rt = t - 1; } else { rf = t - 2; rt = t + 1; }
        int r = board[rf];
        board[rt] = r; board[rf] = 0;
        hash ^= zob[r][rf] ^ zob[r][rt];
    }
    if ((p & 7) == KING) ksq[side] = t;
    castle &= cmask[f] & cmask[t];
    hash ^= zcas[castle];
    ep = -1;
    if (fl & F_DOUBLE) { ep = (f + t) / 2; hash ^= zep[ep]; }
    if ((p & 7) == PAWN || cap) half = 0; else half++;
    sp++;
    side ^= 1;
    if (!need && (p & 7) != KING && !(fl & F_EP) && !aligned[ksq[side ^ 1] - f + 119]) return 1;
    if (attacked(ksq[side ^ 1], side)) { unmake(); return 0; }
    return 1;
}

static void make_null(void) {
    Undo *u = &stk[sp];
    u->move = 0; u->castle = castle; u->ep = ep; u->half = half; u->hash = hash;
    hash ^= zside;
    if (ep >= 0) hash ^= zep[ep];
    ep = -1;
    half++;
    sp++;
    side ^= 1;
}
static void unmake_null(void) {
    sp--;
    Undo *u = &stk[sp];
    side ^= 1;
    castle = u->castle; ep = u->ep; half = u->half; hash = u->hash;
}

static void move_str(int m, char *buf) {
    int f = FROM(m), t = TO(m);
    buf[0] = 'a' + (f & 7); buf[1] = '1' + (f >> 4);
    buf[2] = 'a' + (t & 7); buf[3] = '1' + (t >> 4);
    int pr = PROMO(m);
    if (pr) { buf[4] = " pnbrqk"[pr]; buf[5] = 0; } else buf[4] = 0;
}

/* ---------------- evaluation ---------------- */
static const int mgval[7] = {0, 82, 337, 365, 477, 1025, 0};
static const int egval[7] = {0, 94, 281, 297, 512, 936, 0};
static const int phase_w[7] = {0, 0, 1, 1, 2, 4, 0};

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
static const int *pst_mg[7] = {0, pst_p, pst_n, pst_b, pst_r, pst_q, pst_kmg};
static const int *pst_eg[7] = {0, pst_p, pst_n, pst_b, pst_r, pst_q, pst_keg};
static const int pass_mg[8] = {0, 5, 10, 15, 30, 50, 80, 0};
static const int pass_eg[8] = {0, 10, 20, 35, 60, 100, 160, 0};

#ifndef KSW
#define KSW 100
#endif
#ifndef PPW
#define PPW 100
#endif
#ifndef THR
#define THR 1
#endif
static const int see_v2[7] = {0, 100, 320, 330, 500, 900, 2000};
static int iabs(int x) { return x < 0 ? -x : x; }
static int imax(int a, int b) { return a > b ? a : b; }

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
#ifndef OUTPOST
#define OUTPOST 1
#endif
static int outpost(int sq, int c, const int maxr[2][10], const int minr[2][10]) {
    int r = sq >> 4, f = (sq & 7) + 1, rr = c == WHITE ? r : 7 - r;
    if (rr < 3 || rr > 5) return 0;
    int back = sq + (c == WHITE ? -16 : 16), own = PAWN | (c << 3), prot = 0;
    if (!((back - 1) & 0x88) && board[back - 1] == own) prot = 1;
    if (!((back + 1) & 0x88) && board[back + 1] == own) prot = 1;
    if (!prot) return 0;
    if (c == WHITE) { if (maxr[BLACK][f - 1] > r || maxr[BLACK][f + 1] > r) return 0; }
    else { if (minr[WHITE][f - 1] < r || minr[WHITE][f + 1] < r) return 0; }
    return 1;
}
static unsigned char kzone[2][128];
static int evaluate_inner(void);
static int evaluate_raw(void) {
    for (int c = 0; c < 2; c++)
        for (int i = 0; i < 8; i++) { int t = ksq[c] + KG[i]; if (!(t & 0x88)) kzone[c][t] = 1; }
    int v = evaluate_inner();
    for (int c = 0; c < 2; c++)
        for (int i = 0; i < 8; i++) { int t = ksq[c] + KG[i]; if (!(t & 0x88)) kzone[c][t] = 0; }
    return v;
}
static int evaluate_inner(void) {
    int mg[2] = {0, 0}, eg[2] = {0, 0}, phase = 0;
    int pc[2][10], maxr[2][10], minr[2][10];
    int kan[2] = {0, 0}, kaw[2] = {0, 0};
    int npm[2] = {0, 0}, pawns[2] = {0, 0}, bish[2] = {0, 0}, minors[2] = {0, 0};
    for (int i = 0; i < 10; i++) {
        pc[0][i] = pc[1][i] = 0;
        maxr[0][i] = maxr[1][i] = -1;
        minr[0][i] = minr[1][i] = 8;
    }
    for (int sq = 0; sq < 128; sq++) {
        if (sq & 0x88) { sq += 7; continue; }
        int p = board[sq];
        if ((p & 7) == PAWN) {
            int c = p >> 3, f = (sq & 7) + 1, r = sq >> 4;
            pc[c][f]++;
            if (r > maxr[c][f]) maxr[c][f] = r;
            if (r < minr[c][f]) minr[c][f] = r;
        }
    }
    for (int sq = 0; sq < 128; sq++) {
        if (sq & 0x88) { sq += 7; continue; }
        int p = board[sq];
        if (!p) continue;
        int c = p >> 3, t = p & 7, r = sq >> 4, f = sq & 7;
        int idx = c == WHITE ? (7 - r) * 8 + f : r * 8 + f;
        int rr = c == WHITE ? r : 7 - r;
        mg[c] += mgval[t] + pst_mg[t][idx];
        eg[c] += egval[t] + pst_eg[t][idx];
        phase += phase_w[t];
        if (t != PAWN && t != KING) npm[c] += mgval[t];
        int mob = 0, katt = 0;
        const unsigned char *kz = kzone[c ^ 1];
#define KZ(to) (kz[to])
        switch (t) {
        case PAWN: {
            pawns[c]++;
            if (pc[c][f + 1] > 1) { mg[c] -= 8; eg[c] -= 18; }
            if (!pc[c][f] && !pc[c][f + 2]) { mg[c] -= 10; eg[c] -= 14; }
            {
                int dir = c == WHITE ? 16 : -16;
                for (int k = -1; k <= 1; k += 2) {
                    int a = sq + dir + k;
                    if (!(a & 0x88) && board[a] && (board[a] >> 3) != c && (board[a] & 7) != PAWN) { mg[c] += 45; eg[c] += 30; }
                    int b = sq - dir + k;
                    if (!(b & 0x88) && board[b] == (PAWN | (c << 3))) { mg[c] += 7; eg[c] += 9; }
                }
            }
            int passed;
            if (c == WHITE)
                passed = maxr[BLACK][f] <= r && maxr[BLACK][f + 1] <= r && maxr[BLACK][f + 2] <= r;
            else
                passed = minr[WHITE][f] >= r && minr[WHITE][f + 1] >= r && minr[WHITE][f + 2] >= r;
            if (passed) {
                mg[c] += pass_mg[rr] * PPW / 100;
                int b = pass_eg[rr] * PPW / 100;
                int front = sq + (c == WHITE ? 16 : -16);
                if (!(front & 0x88) && board[front]) b = b * 2 / 3;
                /* king proximity in endgame */
                int ek = ksq[c ^ 1], ok = ksq[c];
                int de = imax(iabs((ek >> 4) - (front >> 4)), iabs((ek & 7) - (front & 7)));
                int dk = imax(iabs((ok >> 4) - (front >> 4)), iabs((ok & 7) - (front & 7)));
                b += (de * 5 - dk * 2) * rr / 2;
                eg[c] += b;
            }
            break;
        }
        case KNIGHT:
            minors[c]++;
            if (OUTPOST && outpost(sq, c, maxr, minr)) { mg[c] += 25; eg[c] += 10; }
            for (int i = 0; i < 8; i++) {
                int to = sq + KN[i];
                if (to & 0x88) continue;
                int q = board[to];
                if (!q || (q >> 3) != c) mob++;
                if (THR && q && (q >> 3) != c && (q & 7) >= ROOK && (q & 7) != KING) { mg[c] += 25; eg[c] += 15; }
                if (KZ(to)) katt = 1;
            }
            mg[c] += 4 * (mob - 4); eg[c] += 4 * (mob - 4);
            if (katt) { kan[c]++; kaw[c] += 20; }
            break;
        case BISHOP:
        case ROOK:
        case QUEEN: {
            if (t == BISHOP) { bish[c]++; minors[c]++; if (OUTPOST && outpost(sq, c, maxr, minr)) { mg[c] += 12; eg[c] += 5; } }
            for (int i = 0; i < 8; i++) {
                int d;
                if (i < 4) { if (t == ROOK) continue; d = BD[i]; }
                else { if (t == BISHOP) continue; d = RD[i - 4]; }
                for (int to = sq + d; !(to & 0x88); to += d) {
                    int q = board[to];
                    if (KZ(to)) katt = 1;
                    if (!q) mob++;
                    else {
                        if ((q >> 3) != c) {
                            mob++;
                            if (THR && (q & 7) != KING && see_v2[q & 7] > see_v2[t]) { mg[c] += 25; eg[c] += 15; }
                        }
                        break;
                    }
                }
            }
            if (t == BISHOP) { mg[c] += 5 * (mob - 6); eg[c] += 5 * (mob - 6); }
            else if (t == ROOK) {
                mg[c] += 2 * (mob - 7); eg[c] += 4 * (mob - 7);
                if (!pc[c][f + 1]) { mg[c] += pc[c ^ 1][f + 1] ? 10 : 25; eg[c] += 10; }
                if (rr == 6) { mg[c] += 10; eg[c] += 15; }
            } else { mg[c] += 1 * (mob - 14); eg[c] += 2 * (mob - 14); }
            if (katt) { kan[c]++; kaw[c] += t == BISHOP ? 20 : t == ROOK ? 40 : 80; }
            break;
        }
        case KING: {
            if (rr <= 1) {
                int dir = c == WHITE ? 16 : -16, sh = 0;
                for (int df = -1; df <= 1; df++) {
                    int s1 = sq + dir + df;
                    if (s1 & 0x88) continue;
                    if (board[s1] == (PAWN | (c << 3))) sh += 12;
                    else {
                        int s2 = s1 + dir;
                        if (!(s2 & 0x88) && board[s2] == (PAWN | (c << 3))) sh += 6;
                    }
                    int ff = f + df + 1;
                    if (!pc[c][ff]) sh -= 10;
                }
                mg[c] += sh;
            } else mg[c] -= 20;
            break;
        }
        }
    }
    for (int c = 0; c < 2; c++)
        if (bish[c] >= 2) { mg[c] += 30; eg[c] += 50; }
    static const int kmult[8] = {0, 0, 50, 75, 88, 94, 97, 99};
    for (int c = 0; c < 2; c++) mg[c] += kaw[c] * kmult[kan[c] > 7 ? 7 : kan[c]] * KSW / 10000;
    if (phase > 24) phase = 24;
    int smg = mg[0] - mg[1], seg = eg[0] - eg[1];
    int score = (smg * phase + seg * (24 - phase)) / 24;

    /* insufficient material / drawish */
    if (!pawns[0] && !pawns[1]) {
        if (npm[0] <= 365 && npm[1] <= 365) return 0;
    }
    if (score > 0 && !pawns[0] && npm[0] - npm[1] < 400) score /= 6;
    if (score < 0 && !pawns[1] && npm[1] - npm[0] < 400) score /= 6;
    if (score > 0 && !pawns[0] && npm[0] == 2 * 337 && npm[1] == 0) score /= 8;
    if (score < 0 && !pawns[1] && npm[1] == 2 * 337 && npm[0] == 0) score /= 8;
    /* mop-up */
    for (int c = 0; c < 2; c++) {
        int o = c ^ 1;
        if (!pawns[o] && npm[o] == 0 && npm[c] >= 477) {
            int ek = ksq[o], k = ksq[c];
            int er = ek >> 4, ef = ek & 7;
            int cd = imax(3 - er, er - 4) + imax(3 - ef, ef - 4);
            int kd = iabs((ek >> 4) - (k >> 4)) + iabs((ek & 7) - (k & 7));
            int b = 300 + 20 * cd + 8 * (14 - kd);
            score += c == WHITE ? b : -b;
        }
    }
    return (side == WHITE ? score : -score) + 10;
}

/* ---------------- search ---------------- */
typedef struct { uint64_t key; int move; int16_t score; int8_t depth; uint8_t flag; } TTE;
#define TT_BITS 21
static TTE *tt;
static const uint64_t tt_mask = (1ULL << TT_BITS) - 1;
enum { TT_EXACT = 1, TT_LOWER = 2, TT_UPPER = 3 };

static long long nodes;
static int stop, can_stop;
static long long t_start, t_hard, node_limit = (1LL << 62);
static int killers[MAXPLY][2];
static int histt[16][128];
#ifndef HG
#define HG 0
#endif
static int cmove[16][128];
#ifndef CM
#define CM 1
#endif
static int prev_cm(void) {
    if (!sp) return 0;
    int pm = stk[sp - 1].move;
    if (!pm) return 0;
    return cmove[board[TO(pm)]][TO(pm)];
}

static long long now_ms(void) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000;
}

static void check_time(void) {
    if (can_stop && (nodes >= node_limit || now_ms() >= t_hard)) stop = 1;
}

static int is_rep(void) {
    for (int i = sp - 2; i >= 0 && i >= sp - half; i -= 2)
        if (stk[i].hash == hash) return 1;
    return 0;
}

static int score_to_tt(int s, int ply) {
    if (s > MATEB) return s + ply;
    if (s < -MATEB) return s - ply;
    return s;
}
static int score_from_tt(int s, int ply) {
    if (s > MATEB) return s - ply;
    if (s < -MATEB) return s + ply;
    return s;
}

static const int see_val[7] = {0, 100, 320, 330, 500, 900, 2000};

static int lva(int sq, int c, int *from) {
    int s;
    if (c == WHITE) {
        s = sq - 15; if (!(s & 0x88) && board[s] == PAWN) { *from = s; return PAWN; }
        s = sq - 17; if (!(s & 0x88) && board[s] == PAWN) { *from = s; return PAWN; }
    } else {
        s = sq + 15; if (!(s & 0x88) && board[s] == (PAWN | 8)) { *from = s; return PAWN; }
        s = sq + 17; if (!(s & 0x88) && board[s] == (PAWN | 8)) { *from = s; return PAWN; }
    }
    int cc = c << 3;
    for (int i = 0; i < 8; i++) { s = sq + KN[i]; if (!(s & 0x88) && board[s] == (KNIGHT | cc)) { *from = s; return KNIGHT; } }
    int bestt = 0, bf = -1;
    for (int i = 0; i < 8; i++) {
        int d = i < 4 ? BD[i] : RD[i - 4];
        for (s = sq + d; !(s & 0x88); s += d) {
            int p = board[s];
            if (p) {
                if ((p >> 3) == c) {
                    int t = p & 7;
                    int ok = t == QUEEN || (i < 4 && t == BISHOP) || (i >= 4 && t == ROOK);
                    if (ok && (!bestt || see_val[t] < see_val[bestt])) { bestt = t; bf = s; }
                }
                break;
            }
        }
    }
    if (bestt && bestt != QUEEN) { *from = bf; return bestt; }
    if (bestt == QUEEN) { *from = bf; return QUEEN; }
    for (int i = 0; i < 8; i++) { s = sq + KG[i]; if (!(s & 0x88) && board[s] == (KING | cc)) { *from = s; return KING; } }
    return 0;
}
static int see_rec(int sq, int c, int onsq) {
    int from;
    int t = lva(sq, c, &from);
    if (!t) return 0;
    int saved = board[from], victim = board[sq];
    board[from] = 0; board[sq] = saved;
    int v = see_val[onsq] - see_rec(sq, c ^ 1, t);
    board[sq] = victim; board[from] = saved;
    return v > 0 ? v : 0;
}
static int see(int m) {
    int f = FROM(m), t = TO(m);
    if (FLAGS(m) & F_EP) return 0;
    int p = board[f], victim = board[t];
    board[f] = 0; board[t] = p;
    int v = see_val[victim & 7] - see_rec(t, (p >> 3) ^ 1, p & 7);
    board[t] = victim; board[f] = p;
    return v;
}

static void score_moves(int *ml, int *sc, int n, int ttm, int ply) {
    int cmv = CM ? prev_cm() : 0;
    for (int i = 0; i < n; i++) {
        int m = ml[i];
        if (m == ttm) sc[i] = 2000000;
        else if (FLAGS(m) & F_CAP) {
            int victim = (FLAGS(m) & F_EP) ? PAWN : (board[TO(m)] & 7);
            sc[i] = 1000000 + see_val[victim] * 10 - (board[FROM(m)] & 7) + (PROMO(m) == QUEEN ? 5000 : 0);
            if (!PROMO(m) && see_val[board[FROM(m)] & 7] > see_val[victim] && see(m) < 0) sc[i] -= 1200000;
        } else if (PROMO(m) == QUEEN) sc[i] = 990000;
        else if (m == killers[ply][0]) sc[i] = 900000;
        else if (m == killers[ply][1]) sc[i] = 890000;
        else if (m == cmv) sc[i] = 880000;
        else {
            int h = histt[board[FROM(m)]][TO(m)];
            sc[i] = h > 800000 ? 800000 : h;
            if (PROMO(m)) sc[i] = -100000;
        }
    }
}

static int pick(int *ml, int *sc, int n, int i) {
    int b = i;
    for (int j = i + 1; j < n; j++) if (sc[j] > sc[b]) b = j;
    int t = ml[i]; ml[i] = ml[b]; ml[b] = t;
    t = sc[i]; sc[i] = sc[b]; sc[b] = t;
    return ml[i];
}

static int qs(int alpha, int beta, int ply) {
    if ((++nodes & 1023) == 0) check_time();
    if (stop) return 0;
    if (ply >= MAXPLY - 1) return evaluate();
    {
        TTE *e = &tt[hash & tt_mask];
        if (e->key == hash) {
            int s = score_from_tt(e->score, ply);
            if (e->flag == TT_EXACT) return s;
            if (e->flag == TT_LOWER && s >= beta) return s;
            if (e->flag == TT_UPPER && s <= alpha) return s;
        }
    }
    int inCheck = attacked(ksq[side], side ^ 1);
    int best, stand = 0;
    int ml[256], sc[256], n;
    if (!inCheck) {
        stand = best = evaluate();
        if (best >= beta) return best;
        if (best > alpha) alpha = best;
        n = gen(ml, 1);
    } else {
        best = -INF;
        n = gen(ml, 0);
    }
    score_moves(ml, sc, n, 0, ply);
    int legal = 0;
    for (int i = 0; i < n; i++) {
        int m = pick(ml, sc, n, i);
        if (!inCheck) {
            int victim = (FLAGS(m) & F_EP) ? PAWN : (board[TO(m)] & 7);
            int gain = see_val[victim] + (PROMO(m) ? 800 : 0);
            if (stand + gain + 200 < alpha) continue;
            /* skip obviously losing captures: higher piece takes defended lower piece */
            if (sc[i] < 0) continue;
        }
        if (!make_chk(m, inCheck)) continue;
        legal++;
        int s = -qs(-beta, -alpha, ply + 1);
        unmake();
        if (stop) return 0;
        if (s > best) {
            best = s;
            if (s > alpha) { alpha = s; if (s >= beta) break; }
        }
    }
    if (inCheck && !legal) return -MATE + ply;
    return best;
}

static int has_npm(int c) {
    for (int sq = 0; sq < 128; sq++) {
        if (sq & 0x88) { sq += 7; continue; }
        int p = board[sq];
        if (p && (p >> 3) == c && (p & 7) != PAWN && (p & 7) != KING) return 1;
    }
    return 0;
}

static int lmr_t[64][64];
#ifndef FUTD
#define FUTD 4
#define FUTM(d) (60 + 80 * (d))
#endif
#ifndef LMPD
#define LMPD 5
#endif
#ifndef LMPB
#define LMPB 2
#endif
static int evst[MAXPLY + 2];
#ifndef IMP
#define IMP 1
#endif
static int search(int depth, int alpha, int beta, int ply, int doNull) {
    if (ply && (half >= 100 || is_rep())) return 0;
    if ((++nodes & 1023) == 0) check_time();
    if (stop) return 0;
    if (ply >= MAXPLY - 1) return evaluate();
    int inCheck = attacked(ksq[side], side ^ 1);
    if (inCheck) depth++;
    if (depth <= 0) return qs(alpha, beta, ply);
    int pv = beta - alpha > 1;
    /* mate distance pruning */
    if (alpha < -MATE + ply) alpha = -MATE + ply;
    if (beta > MATE - ply - 1) beta = MATE - ply - 1;
    if (alpha >= beta) return alpha;

    TTE *e = &tt[hash & tt_mask];
    int ttm = 0;
    if (e->key == hash) {
        ttm = e->move;
        if (e->depth >= depth && !pv) {
            int s = score_from_tt(e->score, ply);
            if (e->flag == TT_EXACT) return s;
            if (e->flag == TT_LOWER && s >= beta) return s;
            if (e->flag == TT_UPPER && s <= alpha) return s;
        }
    }
    int sev = (inCheck || (pv && !IMP)) ? -INF : evaluate();
    evst[ply] = inCheck ? -INF : sev;
    int improving = IMP && !inCheck && ply >= 2 && sev > evst[ply - 2];
    if (!pv && !inCheck) {
        if (depth <= 6 && sev - 85 * (depth - improving) >= beta && beta > -MATEB && beta < MATEB) return sev;
        if (doNull && depth >= 3 && sev >= beta && has_npm(side)) {
            make_null();
            int R = 3 + depth / 4 + ((sev - beta) > 200);
            int s = -search(depth - 1 - R, -beta, -beta + 1, ply + 1, 0);
            unmake_null();
            if (stop) return 0;
            if (s >= beta) return s >= MATEB ? beta : s;
        }
    }
    /* internal iterative deepening */
    if (!ttm && pv && depth >= 5) {
        search(depth - 2, alpha, beta, ply, 0);
        if (stop) return 0;
        if (e->key == hash) ttm = e->move;
    }
    int ml[256], sc[256];
    int n = gen(ml, 0);
    score_moves(ml, sc, n, ttm, ply);
    int legal = 0, best = -INF, bm = 0, oalpha = alpha;
    int quiets[256], nq = 0;
    for (int i = 0; i < n; i++) {
        int m = pick(ml, sc, n, i);
        int quiet = !(FLAGS(m) & F_CAP) && !PROMO(m);
        int hv = quiet ? histt[board[FROM(m)]][TO(m)] : 0;
        if (!make_chk(m, inCheck)) continue;
        legal++;
        int gives = attacked(ksq[side], side ^ 1);
        if (!pv && !inCheck && quiet && !gives && legal > 1 && best > -MATEB) {
            if (depth <= FUTD && sev + FUTM(depth) <= alpha) {
                unmake();
                if (sev + FUTM(depth) > best) best = sev + FUTM(depth);
                continue;
            }
            if (depth <= LMPD && legal > (LMPB + depth * depth * 2) * (IMP ? (2 + improving) : 2) / 2) {
                unmake();
                continue;
            }
        }
        int s;
        if (legal == 1) s = -search(depth - 1, -beta, -alpha, ply + 1, 1);
        else {
            int r = 0;
            if (depth >= 3 && quiet && !inCheck && !gives && legal > 3) {
                r = lmr_t[depth < 64 ? depth : 63][legal < 64 ? legal : 63];
                if (pv && r > 0) r--;
                if (IMP && !improving && !pv) r++;
                if (HG) { r -= hv / 8192; if (r < 0) r = 0; }
                if (m == killers[ply][0] || m == killers[ply][1]) r = r > 0 ? r - 1 : 0;
                if (r > depth - 2) r = depth - 2;
            }
            s = -search(depth - 1 - r, -alpha - 1, -alpha, ply + 1, 1);
            if (s > alpha && r) s = -search(depth - 1, -alpha - 1, -alpha, ply + 1, 1);
            if (s > alpha && s < beta) s = -search(depth - 1, -beta, -alpha, ply + 1, 1);
        }
        unmake();
        if (stop) return 0;
        if (s > best) {
            best = s; bm = m;
            if (s > alpha) {
                alpha = s;
                if (s >= beta) {
                    if (quiet) {
                        if (killers[ply][0] != m) { killers[ply][1] = killers[ply][0]; killers[ply][0] = m; }
                        if (sp && stk[sp - 1].move) { int pm = stk[sp - 1].move; cmove[board[TO(pm)]][TO(pm)] = m; }
                        if (HG) {
                            int b = depth * depth > 400 ? 400 : depth * depth;
                            int *h = &histt[board[FROM(m)]][TO(m)];
                            *h += b - *h * b / 16384;
                            for (int j = 0; j < nq; j++) {
                                h = &histt[board[FROM(quiets[j])]][TO(quiets[j])];
                                *h += -b - *h * b / 16384;
                            }
                        } else {
                        histt[board[FROM(m)]][TO(m)] += depth * depth;
                        for (int j = 0; j < nq; j++) {
                            int *h = &histt[board[FROM(quiets[j])]][TO(quiets[j])];
                            *h -= depth * depth; if (*h < 0) *h = 0;
                        }
                        }
                    }
                    break;
                }
            }
        }
        if (quiet && nq < 256) quiets[nq++] = m;
    }
    if (!legal) return inCheck ? -MATE + ply : 0;
    int flag = best >= beta ? TT_LOWER : (best > oalpha ? TT_EXACT : TT_UPPER);
    if (e->key != hash || depth >= e->depth || flag == TT_EXACT) {
        e->key = hash; e->move = bm ? bm : ttm; e->score = (int16_t)score_to_tt(best, ply);
        e->depth = (int8_t)depth; e->flag = (uint8_t)flag;
    }
    return best;
}

static long long perft(int d) {
    int ml[256]; int n = gen(ml, 0); long long c = 0;
    for (int i = 0; i < n; i++) if (make(ml[i])) { c += d > 1 ? perft(d - 1) : 1; unmake(); }
    return c;
}
/* ---------------- root ---------------- */
static int dbg;
static long long fixed_nodes;
#ifndef P1S
#define P1S 250
#endif
#ifndef P1H
#define P1H 600
#endif
static int root_moves[256], root_scores[256], nroot;

static void think(int ms) {
    int ml[256];
    int n = gen(ml, 0);
    nroot = 0;
    for (int i = 0; i < n; i++)
        if (make(ml[i])) { unmake(); root_moves[nroot++] = ml[i]; }
    if (!nroot) return;
    t_start = now_ms();
    long long budget = ms;
    t_hard = t_start + budget * 82 / 100 - 10;
    if (t_hard < t_start + 1) t_hard = t_start + 1;
    int prev[256], cur[256];
    /* initial order by quiescence */
    can_stop = 0; stop = 0;
    for (int i = 0; i < nroot; i++) {
        make(root_moves[i]);
        prev[i] = -qs(-INF, INF, 1);
        unmake();
    }
    for (int i = 1; i < nroot; i++) {
        int m = root_moves[i], s = prev[i], j = i - 1;
        while (j >= 0 && prev[j] < s) { root_moves[j + 1] = root_moves[j]; prev[j + 1] = prev[j]; j--; }
        root_moves[j + 1] = m; prev[j + 1] = s;
    }
    for (int i = 0; i < nroot; i++) root_scores[i] = prev[i];
    /* phase 1: PVS iterative deepening to find the best move */
    long long hard1 = t_start + budget * 75 / 100, hard2 = t_hard;
    int best_s = prev[0], D = 0;
    for (int depth = 1; depth < 64; depth++) {
        can_stop = depth > 1; t_hard = hard1; node_limit = (long long)ms * P1H;
        if (fixed_nodes) { t_hard = t_start + 1000000; node_limit = fixed_nodes; }
        int bs = -INF, bi = 0, i;
        for (i = 0; i < nroot; i++) {
            make(root_moves[i]);
            int s;
            if (i == 0) {
                if (depth == 1) s = -search(0, -INF, INF, 1, 1);
                else {
                    int a = best_s - 30, b = best_s + 30;
                    s = -search(depth - 1, -b, -a, 1, 1);
                    if (!stop && (s <= a || s >= b)) s = -search(depth - 1, -INF, INF, 1, 1);
                }
            } else {
                s = -search(depth - 1, -bs - 1, -bs, 1, 1);
                if (!stop && s > bs) s = -search(depth - 1, -INF, -bs, 1, 1);
            }
            unmake();
            if (stop) break;
            if (i == 0 || s > bs) { bs = s; bi = i; }
        }
        if (stop) break;
        int m = root_moves[bi];
        for (int k = bi; k > 0; k--) root_moves[k] = root_moves[k - 1];
        root_moves[0] = m;
        best_s = bs; D = depth;
        if (dbg) { char b[8]; move_str(m, b); fprintf(stderr, "p1 depth %d %s %d nodes %lld t %lld cpu %ld\n", depth, b, bs, nodes, now_ms() - t_start, (long)(clock() * 1000 / CLOCKS_PER_SEC)); }
        if (fixed_nodes) { if (nodes >= fixed_nodes * 3 / 8) break; } else if (nodes >= (long long)ms * P1S || now_ms() - t_start > budget * 45 / 100) break;
        if (nroot == 1 && depth >= 4) break;
    }
    int best_m = root_moves[0];
    if (fixed_nodes) return;
    /* phase 2: exact scores for every move */
    stop = 0; t_hard = hard2; node_limit = (1LL << 62);
    for (int i = 0; i < nroot; i++) prev[i] = 0;
    int p2m[256], p2s[256];
    for (int depth = 1; depth < 64; depth++) {
        can_stop = depth > 1;
        int i;
        for (i = 0; i < nroot; i++) {
            make(root_moves[i]);
            int s;
            if (depth == 1) s = -search(0, -INF, INF, 1, 1);
            else {
                int a = prev[i] - 40, b = prev[i] + 40;
                s = -search(depth - 1, -b, -a, 1, 1);
                if (!stop && (s <= a || s >= b)) s = -search(depth - 1, -INF, INF, 1, 1);
            }
            unmake();
            if (stop) break;
            cur[i] = s;
        }
        if (stop) break;
        for (int k = 1; k < nroot; k++) {
            int m = root_moves[k], s = cur[k], j = k - 1;
            while (j >= 0 && cur[j] < s) { root_moves[j + 1] = root_moves[j]; cur[j + 1] = cur[j]; j--; }
            root_moves[j + 1] = m; cur[j + 1] = s;
        }
        for (int k = 0; k < nroot; k++) { prev[k] = cur[k]; p2m[k] = root_moves[k]; p2s[k] = cur[k]; }

        if (dbg) { char b[8]; move_str(root_moves[0], b); fprintf(stderr, "p2 depth %d %s %d nodes %lld t %lld\n", depth, b, cur[0], nodes, now_ms() - t_start); }
        if (nroot == 1 && depth >= 4) break;
        if (depth >= D) break;
    }
    int sb2 = 0;
    for (int k = 0; k < nroot; k++) if (p2m[k] == best_m) sb2 = p2s[k];
    int delta = (iabs(best_s) < MATEB && iabs(sb2) < MATEB) ? best_s - sb2 : 0;
    int n2 = 0;
    root_moves[n2] = best_m; root_scores[n2++] = best_s;
    for (int k = 0; k < nroot; k++) {
        if (p2m[k] == best_m) continue;
        int s = p2s[k];
        if (iabs(s) < MATEB) s += delta;
        if (s > best_s) s = best_s;
        int j = n2 - 1;
        while (j >= 1 && root_scores[j] < s) { root_moves[j + 1] = root_moves[j]; root_scores[j + 1] = root_scores[j]; j--; }
        root_moves[j + 1] = p2m[k]; root_scores[j + 1] = s; n2++;
    }
}

static int fullmove = 1;
static void print_fen(void) {
    char out[128]; int k = 0;
    for (int r = 7; r >= 0; r--) {
        int e = 0;
        for (int f = 0; f < 8; f++) {
            int p = board[r * 16 + f];
            if (!p) { e++; continue; }
            if (e) { out[k++] = '0' + e; e = 0; }
            char c = " pnbrqk"[p & 7];
            if (!(p >> 3)) c -= 32;
            out[k++] = c;
        }
        if (e) out[k++] = '0' + e;
        if (r) out[k++] = '/';
    }
    out[k] = 0;
    char cs[5]; int n = 0;
    if (castle & 1) cs[n++] = 'K';
    if (castle & 2) cs[n++] = 'Q';
    if (castle & 4) cs[n++] = 'k';
    if (castle & 8) cs[n++] = 'q';
    if (!n) cs[n++] = '-';
    cs[n] = 0;
    char eps[3] = "-";
    if (ep >= 0) { eps[0] = 'a' + (ep & 7); eps[1] = '1' + (ep >> 4); eps[2] = 0; }
    printf("%s %c %s %s %d %d\n", out, side ? 'b' : 'w', cs, eps, half, fullmove);
}
static int tool_cmd(const char *cmd, const char *fen, const char *arg) {
    const char *p = fen; int sp_ = 0;
    while (*p) { if (*p == ' ') sp_++; p++; if (sp_ == 5) break; }
    if (sp_ == 5) fullmove = atoi(p);
    int ml[256]; int n = gen(ml, 0), legal = 0;
    if (!strcmp(cmd, "apply")) {
        for (int i = 0; i < n; i++) {
            char b[8]; move_str(ml[i], b);
            if (!strcmp(b, arg) && make(ml[i])) {
                if (side == WHITE) fullmove++;
                print_fen(); return 0;
            }
        }
        printf("illegal\n"); return 1;
    }
    for (int i = 0; i < n; i++) if (make(ml[i])) {
        unmake(); legal++;
        if (!strcmp(cmd, "legal")) { char b[8]; move_str(ml[i], b); printf("%s ", b); }
    }
    if (!strcmp(cmd, "legal")) { printf("\n"); return 0; }
    int chk = attacked(ksq[side], side ^ 1);
    if (!legal) { printf(chk ? (side ? "white\n" : "black\n") : "draw\n"); return 0; }
    if (half >= 100) { printf("draw\n"); return 0; }
    int minor = 0, other = 0;
    for (int s = 0; s < 128; s++) {
        if (s & 0x88) continue;
        int t = board[s] & 7;
        if (t == KNIGHT || t == BISHOP) minor++;
        else if (t && t != KING) other++;
    }
    if (!other && minor <= 1) { printf("draw\n"); return 0; }
    printf("none\n");
    return 0;
}
int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: engine move|analyze \"<fen>\" <ms>\n"); return 1; }
    int ms = argc > 3 ? atoi(argv[3]) : 1000;
    if (ms <= 0) ms = 1000;
    init_tables();
    for (int d = 1; d < 64; d++) for (int k = 1; k < 64; k++) lmr_t[d][k] = (int)(0.75 + log(d) * log(k) / 2.25);
    tt = calloc(1ULL << TT_BITS, sizeof(TTE));
    if (!tt) return 1;
    parse_fen(argv[2]);
    if (!strcmp(argv[1], "perft")) { printf("%lld\n", perft(ms)); return 0; }
    dbg = !strcmp(argv[1], "debug");
    if (!strcmp(argv[1], "nodes")) fixed_nodes = ms;
    if (!strcmp(argv[1], "apply") || !strcmp(argv[1], "status") || !strcmp(argv[1], "legal")) return tool_cmd(argv[1], argv[2], argc > 3 ? argv[3] : "");
    think(ms);
    char buf[8];
    if (!strcmp(argv[1], "analyze")) {
        for (int i = 0; i < nroot; i++) {
            move_str(root_moves[i], buf);
            printf("%s %d\n", buf, root_scores[i]);
        }
    } else {
        if (nroot) { move_str(root_moves[0], buf); printf("%s\n", buf); }
        else printf("0000\n");
    }
    fflush(stdout);
    return 0;
}

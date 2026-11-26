/* Simple chess engine: 0x88 board, alpha-beta with PVS, TT, null move, LMR, quiescence. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <math.h>

typedef uint64_t U64;
enum { EMPTY = 0, PAWN = 1, KNIGHT, BISHOP, ROOK, QUEEN, KING };
#define WHITE 0
#define BLACK 1
#define COL(p) ((p) >> 3)
#define TYP(p) ((p) & 7)
#define MK(t, c) ((t) | ((c) << 3))
#define OFFB(s) ((s) & 0x88)
#define RANK(s) ((s) >> 4)
#define FILE_(s) ((s) & 7)

#define F_CAP 1
#define F_EP 2
#define F_CASTLE 4
#define F_DOUBLE 8
#define M_FROM(m) ((m) & 127)
#define M_TO(m) (((m) >> 7) & 127)
#define M_PROMO(m) (((m) >> 14) & 7)
#define M_FLAGS(m) (((m) >> 17) & 15)
#define MOVE(f, t, p, fl) ((f) | ((t) << 7) | ((p) << 14) | ((fl) << 17))

#define INF 32500
#define MATE 32000
#define MAXPLY 100

static int board[128];
static int side, castle, ep, half, ksq[2];
static U64 hash;
static U64 zpiece[16][128], zside, zcastle[16], zep[128];
static int cmask[128];

typedef struct { int move, cap, castle, ep, half; U64 hash; } Undo;
static Undo ustack[1024];
static int usp = 0;
static U64 hist[1200];
static int histlen = 0;

static const int knight_off[8] = {33, 31, 18, 14, -33, -31, -18, -14};
static const int king_off[8] = {17, 15, -17, -15, 16, -16, 1, -1};
static const int bish_off[4] = {17, 15, -17, -15};
static const int rook_off[4] = {16, -16, 1, -1};

static U64 rng_state = 0x9E3779B97F4A7C15ULL;
static U64 rnd64(void) {
    U64 z = (rng_state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

static void init_tables(void) {
    for (int p = 0; p < 16; p++)
        for (int s = 0; s < 128; s++) zpiece[p][s] = rnd64();
    zside = rnd64();
    for (int i = 0; i < 16; i++) zcastle[i] = rnd64();
    for (int s = 0; s < 128; s++) zep[s] = rnd64();
    for (int s = 0; s < 128; s++) cmask[s] = 15;
    cmask[0] &= ~2;  /* a1: white queenside */
    cmask[7] &= ~1;  /* h1: white kingside */
    cmask[4] &= ~3;
    cmask[112] &= ~8;
    cmask[119] &= ~4;
    cmask[116] &= ~12;
}

static U64 compute_hash(void) {
    U64 h = 0;
    for (int s = 0; s < 128; s++)
        if (!OFFB(s) && board[s]) h ^= zpiece[board[s]][s];
    if (side) h ^= zside;
    h ^= zcastle[castle];
    if (ep >= 0) h ^= zep[ep];
    return h;
}

static int parse_fen(const char *fen) {
    memset(board, 0, sizeof board);
    int r = 7, f = 0;
    const char *p = fen;
    while (*p && *p != ' ') {
        char c = *p++;
        if (c == '/') { r--; f = 0; continue; }
        if (c >= '1' && c <= '8') { f += c - '0'; continue; }
        int col = (c >= 'a' && c <= 'z') ? BLACK : WHITE;
        char l = (char)(c | 32);
        int t = l == 'p' ? PAWN : l == 'n' ? KNIGHT : l == 'b' ? BISHOP : l == 'r' ? ROOK : l == 'q' ? QUEEN : KING;
        if (r >= 0 && f < 8) {
            int s = r * 16 + f;
            board[s] = MK(t, col);
            if (t == KING) ksq[col] = s;
        }
        f++;
    }
    while (*p == ' ') p++;
    side = (*p == 'b') ? BLACK : WHITE;
    if (*p) p++;
    while (*p == ' ') p++;
    castle = 0;
    while (*p && *p != ' ') {
        if (*p == 'K') castle |= 1;
        if (*p == 'Q') castle |= 2;
        if (*p == 'k') castle |= 4;
        if (*p == 'q') castle |= 8;
        p++;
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
    if (board[4] != MK(KING, WHITE)) castle &= ~3;
    if (board[7] != MK(ROOK, WHITE)) castle &= ~1;
    if (board[0] != MK(ROOK, WHITE)) castle &= ~2;
    if (board[116] != MK(KING, BLACK)) castle &= ~12;
    if (board[119] != MK(ROOK, BLACK)) castle &= ~4;
    if (board[112] != MK(ROOK, BLACK)) castle &= ~8;
    hash = compute_hash();
    return 1;
}

static int attacked(int sq, int by) {
    if (by == WHITE) {
        int a = sq - 15, b = sq - 17;
        if (!OFFB(a) && board[a] == MK(PAWN, WHITE)) return 1;
        if (!OFFB(b) && board[b] == MK(PAWN, WHITE)) return 1;
    } else {
        int a = sq + 15, b = sq + 17;
        if (!OFFB(a) && board[a] == MK(PAWN, BLACK)) return 1;
        if (!OFFB(b) && board[b] == MK(PAWN, BLACK)) return 1;
    }
    int kn = MK(KNIGHT, by), kg = MK(KING, by);
    for (int i = 0; i < 8; i++) {
        int t = sq + knight_off[i];
        if (!OFFB(t) && board[t] == kn) return 1;
        t = sq + king_off[i];
        if (!OFFB(t) && board[t] == kg) return 1;
    }
    int bq = MK(BISHOP, by), rq = MK(ROOK, by), qq = MK(QUEEN, by);
    for (int i = 0; i < 4; i++) {
        int d = bish_off[i], t = sq + d;
        while (!OFFB(t)) {
            int pc = board[t];
            if (pc) { if (pc == bq || pc == qq) return 1; break; }
            t += d;
        }
        d = rook_off[i]; t = sq + d;
        while (!OFFB(t)) {
            int pc = board[t];
            if (pc) { if (pc == rq || pc == qq) return 1; break; }
            t += d;
        }
    }
    return 0;
}

static inline int in_check(int s) { return attacked(ksq[s], s ^ 1); }

static int gen_moves(int *mv, int caponly) {
    int n = 0, us = side, them = side ^ 1;
    int dir = us == WHITE ? 16 : -16;
    int startr = us == WHITE ? 1 : 6, promr = us == WHITE ? 7 : 0;
    for (int s = 0; s < 128; s++) {
        if (OFFB(s)) { s += 7; continue; }
        int pc = board[s];
        if (!pc || COL(pc) != us) continue;
        int t = TYP(pc);
        if (t == PAWN) {
            int to = s + dir;
            if (!OFFB(to) && !board[to]) {
                if (RANK(to) == promr) {
                    mv[n++] = MOVE(s, to, QUEEN, 0);
                    if (!caponly) {
                        mv[n++] = MOVE(s, to, KNIGHT, 0);
                        mv[n++] = MOVE(s, to, ROOK, 0);
                        mv[n++] = MOVE(s, to, BISHOP, 0);
                    }
                } else if (!caponly) {
                    mv[n++] = MOVE(s, to, 0, 0);
                    if (RANK(s) == startr && !board[to + dir]) mv[n++] = MOVE(s, to + dir, 0, F_DOUBLE);
                }
            }
            for (int k = -1; k <= 1; k += 2) {
                to = s + dir + k;
                if (OFFB(to)) continue;
                if (board[to] && COL(board[to]) == them) {
                    if (RANK(to) == promr) {
                        mv[n++] = MOVE(s, to, QUEEN, F_CAP);
                        if (!caponly) {
                            mv[n++] = MOVE(s, to, KNIGHT, F_CAP);
                            mv[n++] = MOVE(s, to, ROOK, F_CAP);
                            mv[n++] = MOVE(s, to, BISHOP, F_CAP);
                        }
                    } else mv[n++] = MOVE(s, to, 0, F_CAP);
                } else if (to == ep && !board[to]) {
                    mv[n++] = MOVE(s, to, 0, F_CAP | F_EP);
                }
            }
        } else if (t == KNIGHT || t == KING) {
            const int *off = t == KNIGHT ? knight_off : king_off;
            for (int i = 0; i < 8; i++) {
                int to = s + off[i];
                if (OFFB(to)) continue;
                int c = board[to];
                if (!c) { if (!caponly) mv[n++] = MOVE(s, to, 0, 0); }
                else if (COL(c) == them) mv[n++] = MOVE(s, to, 0, F_CAP);
            }
            if (t == KING && !caponly) {
                if (us == WHITE && s == 4) {
                    if ((castle & 1) && !board[5] && !board[6] && board[7] == MK(ROOK, WHITE) &&
                        !attacked(4, BLACK) && !attacked(5, BLACK) && !attacked(6, BLACK))
                        mv[n++] = MOVE(4, 6, 0, F_CASTLE);
                    if ((castle & 2) && !board[3] && !board[2] && !board[1] && board[0] == MK(ROOK, WHITE) &&
                        !attacked(4, BLACK) && !attacked(3, BLACK) && !attacked(2, BLACK))
                        mv[n++] = MOVE(4, 2, 0, F_CASTLE);
                } else if (us == BLACK && s == 116) {
                    if ((castle & 4) && !board[117] && !board[118] && board[119] == MK(ROOK, BLACK) &&
                        !attacked(116, WHITE) && !attacked(117, WHITE) && !attacked(118, WHITE))
                        mv[n++] = MOVE(116, 118, 0, F_CASTLE);
                    if ((castle & 8) && !board[115] && !board[114] && !board[113] && board[112] == MK(ROOK, BLACK) &&
                        !attacked(116, WHITE) && !attacked(115, WHITE) && !attacked(114, WHITE))
                        mv[n++] = MOVE(116, 114, 0, F_CASTLE);
                }
            }
        } else {
            int d0 = (t == BISHOP) ? 0 : 0;
            (void)d0;
            for (int pass = 0; pass < 2; pass++) {
                const int *off;
                if (pass == 0) { if (t == ROOK) continue; off = bish_off; }
                else { if (t == BISHOP) continue; off = rook_off; }
                for (int i = 0; i < 4; i++) {
                    int d = off[i], to = s + d;
                    while (!OFFB(to)) {
                        int c = board[to];
                        if (!c) { if (!caponly) mv[n++] = MOVE(s, to, 0, 0); }
                        else { if (COL(c) == them) mv[n++] = MOVE(s, to, 0, F_CAP); break; }
                        to += d;
                    }
                }
            }
        }
    }
    return n;
}

static void make_move(int m) {
    Undo *u = &ustack[usp++];
    u->move = m; u->castle = castle; u->ep = ep; u->half = half; u->hash = hash;
    hist[histlen++] = hash;
    int from = M_FROM(m), to = M_TO(m), pr = M_PROMO(m), fl = M_FLAGS(m);
    int pc = board[from];
    int cap = board[to];
    if (fl & F_EP) {
        int cs = to + (side == WHITE ? -16 : 16);
        cap = board[cs];
        board[cs] = 0;
        hash ^= zpiece[cap][cs];
    } else if (cap) hash ^= zpiece[cap][to];
    u->cap = cap;
    hash ^= zpiece[pc][from];
    board[from] = 0;
    int np = pr ? MK(pr, side) : pc;
    board[to] = np;
    hash ^= zpiece[np][to];
    if (fl & F_CASTLE) {
        int rf, rt;
        if (to == 6) { rf = 7; rt = 5; }
        else if (to == 2) { rf = 0; rt = 3; }
        else if (to == 118) { rf = 119; rt = 117; }
        else { rf = 112; rt = 115; }
        int rk = board[rf];
        board[rf] = 0; board[rt] = rk;
        hash ^= zpiece[rk][rf] ^ zpiece[rk][rt];
    }
    if (TYP(pc) == KING) ksq[side] = to;
    hash ^= zcastle[castle];
    castle &= cmask[from] & cmask[to];
    hash ^= zcastle[castle];
    if (ep >= 0) hash ^= zep[ep];
    ep = -1;
    if (fl & F_DOUBLE) { ep = (from + to) / 2; hash ^= zep[ep]; }
    if (TYP(pc) == PAWN || cap) half = 0; else half++;
    side ^= 1;
    hash ^= zside;
}

static void unmake_move(void) {
    Undo *u = &ustack[--usp];
    histlen--;
    side ^= 1;
    int m = u->move;
    int from = M_FROM(m), to = M_TO(m), pr = M_PROMO(m), fl = M_FLAGS(m);
    int pc = board[to];
    if (pr) pc = MK(PAWN, side);
    board[from] = pc;
    board[to] = 0;
    if (fl & F_EP) board[to + (side == WHITE ? -16 : 16)] = u->cap;
    else board[to] = u->cap;
    if (fl & F_CASTLE) {
        int rf, rt;
        if (to == 6) { rf = 7; rt = 5; }
        else if (to == 2) { rf = 0; rt = 3; }
        else if (to == 118) { rf = 119; rt = 117; }
        else { rf = 112; rt = 115; }
        board[rf] = board[rt]; board[rt] = 0;
    }
    if (TYP(pc) == KING) ksq[side] = from;
    castle = u->castle; ep = u->ep; half = u->half; hash = u->hash;
}

static void make_null(void) {
    Undo *u = &ustack[usp++];
    u->move = 0; u->castle = castle; u->ep = ep; u->half = half; u->hash = hash; u->cap = 0;
    hist[histlen++] = hash;
    if (ep >= 0) hash ^= zep[ep];
    ep = -1;
    half++;
    side ^= 1;
    hash ^= zside;
}
static void unmake_null(void) {
    Undo *u = &ustack[--usp];
    histlen--;
    side ^= 1;
    castle = u->castle; ep = u->ep; half = u->half; hash = u->hash;
}

/* ---------------- Evaluation ---------------- */
static const int pst_p[64] = {
    0, 0, 0, 0, 0, 0, 0, 0,
    50, 50, 50, 50, 50, 50, 50, 50,
    10, 10, 20, 30, 30, 20, 10, 10,
    5, 5, 10, 25, 25, 10, 5, 5,
    0, 0, 0, 20, 20, 0, 0, 0,
    5, -5, -10, 0, 0, -10, -5, 5,
    5, 10, 10, -20, -20, 10, 10, 5,
    0, 0, 0, 0, 0, 0, 0, 0};
static const int pst_pe[64] = {
    0, 0, 0, 0, 0, 0, 0, 0,
    60, 60, 60, 60, 60, 60, 60, 60,
    35, 35, 35, 35, 35, 35, 35, 35,
    20, 20, 20, 20, 20, 20, 20, 20,
    10, 10, 10, 10, 10, 10, 10, 10,
    3, 3, 3, 3, 3, 3, 3, 3,
    0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0};
static const int pst_n[64] = {
    -50, -40, -30, -30, -30, -30, -40, -50,
    -40, -20, 0, 0, 0, 0, -20, -40,
    -30, 0, 10, 15, 15, 10, 0, -30,
    -30, 5, 15, 20, 20, 15, 5, -30,
    -30, 0, 15, 20, 20, 15, 0, -30,
    -30, 5, 10, 15, 15, 10, 5, -30,
    -40, -20, 0, 5, 5, 0, -20, -40,
    -50, -40, -30, -30, -30, -30, -40, -50};
static const int pst_b[64] = {
    -20, -10, -10, -10, -10, -10, -10, -20,
    -10, 0, 0, 0, 0, 0, 0, -10,
    -10, 0, 5, 10, 10, 5, 0, -10,
    -10, 5, 5, 10, 10, 5, 5, -10,
    -10, 0, 10, 10, 10, 10, 0, -10,
    -10, 10, 10, 10, 10, 10, 10, -10,
    -10, 5, 0, 0, 0, 0, 5, -10,
    -20, -10, -10, -10, -10, -10, -10, -20};
static const int pst_r[64] = {
    0, 0, 0, 0, 0, 0, 0, 0,
    5, 10, 10, 10, 10, 10, 10, 5,
    -5, 0, 0, 0, 0, 0, 0, -5,
    -5, 0, 0, 0, 0, 0, 0, -5,
    -5, 0, 0, 0, 0, 0, 0, -5,
    -5, 0, 0, 0, 0, 0, 0, -5,
    -5, 0, 0, 0, 0, 0, 0, -5,
    0, 0, 0, 5, 5, 0, 0, 0};
static const int pst_q[64] = {
    -20, -10, -10, -5, -5, -10, -10, -20,
    -10, 0, 0, 0, 0, 0, 0, -10,
    -10, 0, 5, 5, 5, 5, 0, -10,
    -5, 0, 5, 5, 5, 5, 0, -5,
    0, 0, 5, 5, 5, 5, 0, -5,
    -10, 5, 5, 5, 5, 5, 0, -10,
    -10, 0, 5, 0, 0, 0, 0, -10,
    -20, -10, -10, -5, -5, -10, -10, -20};
static const int pst_k[64] = {
    -30, -40, -40, -50, -50, -40, -40, -30,
    -30, -40, -40, -50, -50, -40, -40, -30,
    -30, -40, -40, -50, -50, -40, -40, -30,
    -30, -40, -40, -50, -50, -40, -40, -30,
    -20, -30, -30, -40, -40, -30, -30, -20,
    -10, -20, -20, -20, -20, -20, -20, -10,
    20, 20, 0, 0, 0, 0, 20, 20,
    20, 30, 10, 0, 0, 10, 30, 20};
static const int pst_ke[64] = {
    -50, -40, -30, -20, -20, -30, -40, -50,
    -30, -20, -10, 0, 0, -10, -20, -30,
    -30, -10, 20, 30, 30, 20, -10, -30,
    -30, -10, 30, 40, 40, 30, -10, -30,
    -30, -10, 30, 40, 40, 30, -10, -30,
    -30, -10, 20, 30, 30, 20, -10, -30,
    -30, -30, 0, 0, 0, 0, -30, -30,
    -50, -30, -30, -30, -30, -30, -30, -50};

static const int val_mg[7] = {0, 100, 320, 330, 500, 950, 0};
static const int val_eg[7] = {0, 120, 300, 320, 530, 950, 0};
static const int phase_w[7] = {0, 0, 1, 1, 2, 4, 0};
static const int passed_mg[8] = {0, 5, 10, 15, 25, 45, 70, 0};
static const int passed_eg[8] = {0, 10, 15, 30, 50, 85, 130, 0};
static const int see_val[7] = {0, 100, 320, 330, 500, 950, 20000};

static int dist_tab[240];
static void init_dist(void) {
    for (int a = 0; a < 128; a++) {
        if (OFFB(a)) continue;
        for (int b = 0; b < 128; b++) {
            if (OFFB(b)) continue;
            int dr = abs(RANK(a) - RANK(b)), df = abs(FILE_(a) - FILE_(b));
            dist_tab[b - a + 119] = dr > df ? dr : df;
        }
    }
}
#define dist(a, b) dist_tab[(b) - (a) + 119]
#define EC_SIZE (1 << 18)
static U64 ec_key[EC_SIZE];
static int ec_val[EC_SIZE];
static int evaluate_raw(void);
static int evaluate(void) {
    unsigned i = (unsigned)(hash & (EC_SIZE - 1));
    if (ec_key[i] == hash) return ec_val[i];
    int v = evaluate_raw();
    ec_key[i] = hash; ec_val[i] = v;
    return v;
}

static int evaluate_raw(void) {
    int mg[2] = {0, 0}, eg[2] = {0, 0};
    int phase = 0;
    int katt_n[2] = {0, 0}, katt_u[2] = {0, 0};
    int pawnfiles[2][10];
    int pawnmin[2][10], pawnmax[2][10]; /* rank extremes per file (+1 offset files) */
    int npieces[2][7];
    memset(pawnfiles, 0, sizeof pawnfiles);
    memset(npieces, 0, sizeof npieces);
    int plist[64], np = 0;
    for (int c = 0; c < 2; c++)
        for (int f = 0; f < 10; f++) { pawnmin[c][f] = 8; pawnmax[c][f] = -1; }
    for (int s = 0; s < 128; s++) {
        if (OFFB(s)) { s += 7; continue; }
        int pc = board[s];
        if (!pc) continue;
        plist[np++] = s;
        int c = COL(pc), t = TYP(pc);
        npieces[c][t]++;
        if (t == PAWN) {
            int f = FILE_(s) + 1, r = RANK(s);
            pawnfiles[c][f]++;
            if (r < pawnmin[c][f]) pawnmin[c][f] = r;
            if (r > pawnmax[c][f]) pawnmax[c][f] = r;
        }
    }
    /* insufficient material */
    int minors[2], majors[2];
    for (int c = 0; c < 2; c++) {
        minors[c] = npieces[c][KNIGHT] + npieces[c][BISHOP];
        majors[c] = npieces[c][ROOK] + npieces[c][QUEEN];
    }
    if (!npieces[0][PAWN] && !npieces[1][PAWN] && !majors[0] && !majors[1] && minors[0] <= 1 && minors[1] <= 1)
        return 0;

    for (int pi = 0; pi < np; pi++) {
        int s = plist[pi];
        int pc = board[s];
        int c = COL(pc), t = TYP(pc);
        int idx = c == WHITE ? (7 - RANK(s)) * 8 + FILE_(s) : RANK(s) * 8 + FILE_(s);
        mg[c] += val_mg[t];
        eg[c] += val_eg[t];
        phase += phase_w[t];
        int f = FILE_(s) + 1;
        switch (t) {
        case PAWN: {
            mg[c] += pst_p[idx];
            eg[c] += pst_pe[idx];
            int r = RANK(s);
            int rel = c == WHITE ? r : 7 - r;
            if (pawnfiles[c][f] > 1) { mg[c] -= 8; eg[c] -= 15; }
            if (!pawnfiles[c][f - 1] && !pawnfiles[c][f + 1]) { mg[c] -= 10; eg[c] -= 12; }
            /* passed? */
            int e = c ^ 1, passed = 1;
            for (int ff = f - 1; ff <= f + 1; ff++) {
                if (!pawnfiles[e][ff]) continue;
                if (c == WHITE) { if (pawnmax[e][ff] > r) { passed = 0; break; } }
                else { if (pawnmin[e][ff] < r) { passed = 0; break; } }
            }
            if (passed) {
                mg[c] += passed_mg[rel];
                int b = passed_eg[rel];
                int front = s + (c == WHITE ? 16 : -16);
                if (!OFFB(front) && board[front]) b -= b / 3;
                /* king proximity */
                if (!OFFB(front)) {
                    b += (dist(ksq[e], front) * 5 - dist(ksq[c], front) * 2) * rel / 3;
                }
                eg[c] += b;
            }
            break;
        }
        case KNIGHT: {
            int kz = 0;
            mg[c] += pst_n[idx];
            eg[c] += pst_n[idx] / 2;
            {
                int r = RANK(s), rel = c == WHITE ? r : 7 - r;
                if (rel >= 3 && rel <= 5) {
                    int bk = s + (c == WHITE ? -16 : 16), mp = MK(PAWN, c);
                    if ((!OFFB(bk - 1) && board[bk - 1] == mp) || (!OFFB(bk + 1) && board[bk + 1] == mp)) {
                        int e = c ^ 1, safe = 1;
                        for (int ff = f - 1; ff <= f + 1; ff += 2) {
                            if (!pawnfiles[e][ff]) continue;
                            if (c == WHITE ? pawnmax[e][ff] > r : pawnmin[e][ff] < r) safe = 0;
                        }
                        if (safe) { mg[c] += 20; eg[c] += 10; }
                    }
                }
            }
            int mob = 0;
            for (int i = 0; i < 8; i++) {
                int to = s + knight_off[i];
                if (OFFB(to)) continue;
                if (dist(to, ksq[c ^ 1]) <= 1) kz++;
                if (board[to] && COL(board[to]) == c) continue;
                /* not attacked by enemy pawn */
                int pd = c == WHITE ? 16 : -16;
                int a1 = to + pd - 1, a2 = to + pd + 1;
                int ep_ = MK(PAWN, c ^ 1);
                if ((!OFFB(a1) && board[a1] == ep_) || (!OFFB(a2) && board[a2] == ep_)) continue;
                mob++;
            }
            mg[c] += (mob - 4) * 4;
            eg[c] += (mob - 4) * 4;
            if (kz) { katt_n[c]++; katt_u[c] += 2 * kz; }
            break;
        }
        case BISHOP:
        case ROOK:
        case QUEEN: {
            if (t == BISHOP) { mg[c] += pst_b[idx]; eg[c] += pst_b[idx] / 2; }
            else if (t == ROOK) {
                mg[c] += pst_r[idx];
                if ((c == WHITE ? RANK(s) : 7 - RANK(s)) == 6) { mg[c] += 15; eg[c] += 25; }
                if (!pawnfiles[c][f]) {
                    if (!pawnfiles[c ^ 1][f]) { mg[c] += 25; eg[c] += 10; }
                    else { mg[c] += 12; eg[c] += 5; }
                }
            } else { mg[c] += pst_q[idx]; eg[c] += pst_q[idx]; }
            int mob = 0, kz = 0;
            int ek = ksq[c ^ 1];
            for (int i = 0; i < 8; i++) {
                int d = king_off[i];
                int diag = i < 4;
                if (t == BISHOP && !diag) continue;
                if (t == ROOK && diag) continue;
                int to = s + d;
                while (!OFFB(to)) {
                    if (dist(to, ek) <= 1) kz++;
                    if (board[to]) { if (COL(board[to]) != c) mob++; break; }
                    mob++;
                    to += d;
                }
            }
            if (t == BISHOP) { mg[c] += (mob - 6) * 5; eg[c] += (mob - 6) * 5; }
            else if (t == ROOK) { mg[c] += (mob - 6) * 2; eg[c] += (mob - 6) * 4; }
            else { mg[c] += (mob - 12) * 1; eg[c] += (mob - 12) * 2; }
            if (kz) { katt_n[c]++; katt_u[c] += (t == QUEEN ? 4 : t == ROOK ? 3 : 2) * kz; }
            break;
        }
        case KING: {
            mg[c] += pst_k[idx];
            eg[c] += pst_ke[idx];
            /* pawn shield */
            int r = RANK(s);
            int rel = c == WHITE ? r : 7 - r;
            if (rel <= 1) {
                int pen = 0;
                for (int ff = f - 1; ff <= f + 1; ff++) {
                    if (ff < 1 || ff > 8) continue;
                    int fl = ff - 1;
                    int s1 = s + (c == WHITE ? 16 : -16) + (fl - FILE_(s));
                    int s2 = s1 + (c == WHITE ? 16 : -16);
                    int mp = MK(PAWN, c);
                    if (!OFFB(s1) && board[s1] == mp) continue;
                    if (!OFFB(s2) && board[s2] == mp) { pen += 8; continue; }
                    pen += 20;
                    if (!pawnfiles[c ^ 1][ff]) pen += 5;
                }
                mg[c] -= pen;
            }
            break;
        }
        }
    }
    for (int c = 0; c < 2; c++) {
        if (katt_n[c] >= 2) {
            int u = katt_u[c];
            int b = u * u * (katt_n[c] >= 3 ? 2 : 1) / 8;
            if (!npieces[c][QUEEN]) b /= 2;
            if (b > 300) b = 300;
            mg[c] += b;
        }
    }
    for (int c = 0; c < 2; c++)
        if (npieces[c][BISHOP] >= 2) { mg[c] += 30; eg[c] += 50; }
    if (phase > 24) phase = 24;
    int mgs = mg[WHITE] - mg[BLACK], egs = eg[WHITE] - eg[BLACK];
    /* mop-up: drive losing king to edge */
    int matw = 0, matb = 0;
    for (int t = KNIGHT; t <= QUEEN; t++) { matw += npieces[0][t] * val_eg[t]; matb += npieces[1][t] * val_eg[t]; }
    if ((!npieces[0][PAWN] && !npieces[1][PAWN]) || phase <= 6) {
        int diff = matw - matb;
        if (diff > 250 || diff < -250) {
            int win = diff > 0 ? WHITE : BLACK, lose = win ^ 1;
            int lk = ksq[lose];
            int cd = abs(2 * FILE_(lk) - 7) + abs(2 * RANK(lk) - 7);
            int bonus = cd * 8 + (14 - 2 * dist(ksq[win], lk)) * 4;
            egs += win == WHITE ? bonus : -bonus;
        }
    }
    int score = (mgs * phase + egs * (24 - phase)) / 24;
    /* drawish scaling: side ahead without pawns and only a minor up */
    int strong = score > 0 ? WHITE : BLACK;
    if (!npieces[strong][PAWN]) {
        int ms = strong == WHITE ? matw : matb, mw = strong == WHITE ? matb : matw;
        if (ms - mw <= 330) score /= 8;
    }
    score += side == WHITE ? 10 : -10;
    return side == WHITE ? score : -score;
}


static int lva(int sq, int c, int *from) {
    int best = 0, bsq = -1;
    int pd = c == WHITE ? -16 : 16;
    int pp = MK(PAWN, c);
    for (int k = -1; k <= 1; k += 2) {
        int t = sq + pd + k;
        if (!OFFB(t) && board[t] == pp) { *from = t; return PAWN; }
    }
    int kn = MK(KNIGHT, c);
    for (int i = 0; i < 8; i++) {
        int t = sq + knight_off[i];
        if (!OFFB(t) && board[t] == kn) { *from = t; return KNIGHT; }
    }
    for (int i = 0; i < 8; i++) {
        int d = king_off[i], t = sq + d;
        int diag = i < 4;
        while (!OFFB(t)) {
            int pc = board[t];
            if (pc) {
                if (COL(pc) == c) {
                    int ty = TYP(pc);
                    int ok = ty == QUEEN || (diag && ty == BISHOP) || (!diag && ty == ROOK) ||
                             (ty == KING && t == sq + d);
                    if (ok && (bsq < 0 || see_val[ty] < see_val[best])) { best = ty; bsq = t; }
                }
                break;
            }
            t += d;
        }
    }
    if (bsq < 0) return 0;
    *from = bsq;
    return best;
}

static int see(int m) {
    int from = M_FROM(m), to = M_TO(m);
    int saved_sq[34], saved_pc[34], ns = 0;
    int gain[34], d = 0;
    int victim = (M_FLAGS(m) & F_EP) ? PAWN : TYP(board[to]);
    int cur = TYP(board[from]);
    if (M_PROMO(m)) cur = M_PROMO(m);
    gain[0] = see_val[victim];
    saved_sq[ns] = from; saved_pc[ns++] = board[from]; board[from] = 0;
    if (M_FLAGS(m) & F_EP) {
        int cs = to + (side == WHITE ? -16 : 16);
        saved_sq[ns] = cs; saved_pc[ns++] = board[cs]; board[cs] = 0;
    }
    int c = side ^ 1;
    while (d < 32) {
        int fs;
        int t = lva(to, c, &fs);
        if (!t) break;
        d++;
        gain[d] = see_val[cur] - gain[d - 1];
        saved_sq[ns] = fs; saved_pc[ns++] = board[fs]; board[fs] = 0;
        cur = t;
        c ^= 1;
    }
    while (d > 0) {
        int v = -gain[d - 1] > gain[d] ? -gain[d - 1] : gain[d];
        gain[d - 1] = -v;
        d--;
    }
    for (int i = ns - 1; i >= 0; i--) board[saved_sq[i]] = saved_pc[i];
    return gain[0];
}

/* ---------------- Search ---------------- */
typedef struct { U64 key; int move; int16_t score; int8_t depth; uint8_t flag; } TTEntry;
#define TT_BITS 21
#define TT_SIZE (1u << TT_BITS)
static TTEntry *tt;
enum { TT_EXACT = 1, TT_LOWER = 2, TT_UPPER = 3 };

static long long nodes;
static int stop_flag;
static double t_start;
static double now_ms(void) { struct timespec ts; timespec_get(&ts, TIME_UTC); return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6; }
static double hard_ms;
static int killers[MAXPLY + 2][2];
static int history[16][128];
static int lmr_table[64][64];
static int countermove[16][128];

static double elapsed_ms(void) { return now_ms() - t_start; }

static void check_time(void) {
    if ((nodes & 255) == 0 && elapsed_ms() >= hard_ms) stop_flag = 1;
}

static int is_repetition(void) {
    int lim = histlen - half;
    if (lim < 0) lim = 0;
    for (int i = histlen - 2; i >= lim; i -= 2)
        if (hist[i] == hash) return 1;
    return 0;
}

static int score_to_tt(int s, int ply) {
    if (s > MATE - 1000) return s + ply;
    if (s < -MATE + 1000) return s - ply;
    return s;
}
static int score_from_tt(int s, int ply) {
    if (s > MATE - 1000) return s - ply;
    if (s < -MATE + 1000) return s + ply;
    return s;
}

static void score_moves(int *mv, int *sc, int n, int ttm, int ply) {
    int cm = 0;
    if (usp > 0 && ustack[usp - 1].move) { int pm = ustack[usp - 1].move; cm = countermove[board[M_TO(pm)]][M_TO(pm)]; }
    for (int i = 0; i < n; i++) {
        int m = mv[i];
        if (m == ttm) { sc[i] = 10000000; continue; }
        int fl = M_FLAGS(m);
        if (fl & F_CAP) {
            int victim = (fl & F_EP) ? PAWN : TYP(board[M_TO(m)]);
            int att = TYP(board[M_FROM(m)]);
            sc[i] = 1000000 + victim * 100 - att + (M_PROMO(m) ? 5000 : 0);
            if (see_val[att] > see_val[victim] && !M_PROMO(m) && see(m) < 0) sc[i] = -200000 + victim * 100 - att;
        } else if (M_PROMO(m)) {
            sc[i] = M_PROMO(m) == QUEEN ? 990000 : -100000;
        } else if (ply < MAXPLY && m == killers[ply][0]) sc[i] = 900000;
        else if (ply < MAXPLY && m == killers[ply][1]) sc[i] = 800000;
        else if (m == cm) sc[i] = 700000;
        else sc[i] = history[board[M_FROM(m)]][M_TO(m)];
    }
}

static inline int pick(int *mv, int *sc, int n, int i) {
    int b = i;
    for (int j = i + 1; j < n; j++) if (sc[j] > sc[b]) b = j;
    int t = mv[i]; mv[i] = mv[b]; mv[b] = t;
    t = sc[i]; sc[i] = sc[b]; sc[b] = t;
    return mv[i];
}

static int qsearch(int alpha, int beta, int ply) {
    nodes++;
    check_time();
    if (stop_flag) return 0;
    int incheck = in_check(side);
    if (ply >= MAXPLY) return evaluate();
    TTEntry *e = &tt[hash & (TT_SIZE - 1)];
    int ttm = 0, oalpha = alpha;
    if (e->key == hash) {
        ttm = e->move;
        int s = score_from_tt(e->score, ply);
        if (e->flag == TT_EXACT) return s;
        if (e->flag == TT_LOWER && s >= beta) return s;
        if (e->flag == TT_UPPER && s <= alpha) return s;
    }
    int stand = -INF;
    if (!incheck) {
        stand = evaluate();
        if (stand >= beta) return stand;
        if (stand > alpha) alpha = stand;
    }
    int mv[256], sc[256];
    int n = gen_moves(mv, !incheck);
    score_moves(mv, sc, n, ttm, MAXPLY);
    int best = incheck ? -INF : stand, legal = 0, bestm = 0;
    for (int i = 0; i < n; i++) {
        int m = pick(mv, sc, n, i);
        if (!incheck && (M_FLAGS(m) & F_CAP) && !M_PROMO(m)) {
            int victim = (M_FLAGS(m) & F_EP) ? PAWN : TYP(board[M_TO(m)]);
            if (stand + see_val[victim] + 200 < alpha) continue;
            if (sc[i] < 0) continue;
        }
        make_move(m);
        if (in_check(side ^ 1)) { unmake_move(); continue; }
        legal++;
        int s = -qsearch(-beta, -alpha, ply + 1);
        unmake_move();
        if (stop_flag) return 0;
        if (s > best) {
            best = s; bestm = m;
            if (s > alpha) { alpha = s; if (s >= beta) break; }
        }
    }
    if (incheck && !legal) return -MATE + ply;
    if (e->key != hash || e->depth <= 0) {
        e->key = hash; e->move = bestm; e->score = (int16_t)score_to_tt(best, ply);
        e->depth = 0; e->flag = (uint8_t)(best >= beta ? TT_LOWER : best > oalpha ? TT_EXACT : TT_UPPER);
    }
    return best;
}

static int has_nonpawn(int c) {
    for (int s = 0; s < 128; s++) {
        if (OFFB(s)) { s += 7; continue; }
        int pc = board[s];
        if (pc && COL(pc) == c && TYP(pc) != PAWN && TYP(pc) != KING) return 1;
    }
    return 0;
}

static int search(int depth, int alpha, int beta, int ply, int donull) {
    nodes++;
    check_time();
    if (stop_flag) return 0;
    if (ply > 0) {
        if (half >= 100) return 0;
        if (is_repetition()) return 0;
        /* mate distance pruning */
        int ma = -MATE + ply, mb = MATE - ply - 1;
        if (ma > alpha) alpha = ma;
        if (mb < beta) beta = mb;
        if (alpha >= beta) return alpha;
    }
    int incheck = in_check(side);
    if (incheck) depth++;
    if (depth <= 0) return qsearch(alpha, beta, ply);
    if (ply >= MAXPLY) return evaluate();
    int pv = beta - alpha > 1;
    TTEntry *e = &tt[hash & (TT_SIZE - 1)];
    int ttm = 0;
    if (e->key == hash) {
        ttm = e->move;
        if (!pv && e->depth >= depth) {
            int s = score_from_tt(e->score, ply);
            if (e->flag == TT_EXACT) return s;
            if (e->flag == TT_LOWER && s >= beta) return s;
            if (e->flag == TT_UPPER && s <= alpha) return s;
        }
    }
    int ev = incheck ? -INF : evaluate();
    if (!pv && !incheck) {
        if (depth <= 3 && ev - 110 * depth >= beta && ev < MATE - 1000) return ev;
        if (depth <= 2 && ev + 250 * depth < alpha) {
            int q = qsearch(alpha, beta, ply);
            if (q < alpha) return q;
        }
        if (donull && depth >= 3 && ev >= beta && has_nonpawn(side)) {
            int R = 3 + depth / 6;
            make_null();
            int s = -search(depth - 1 - R, -beta, -beta + 1, ply + 1, 0);
            unmake_null();
            if (stop_flag) return 0;
            if (s >= beta) return s > MATE - 1000 ? beta : s;
        }
    }
    /* internal iterative deepening substitute */
    if (pv && !ttm && depth >= 5) {
        search(depth - 2, alpha, beta, ply, 0);
        if (e->key == hash) ttm = e->move;
    }
    int mv[256], sc[256];
    int n = gen_moves(mv, 0);
    score_moves(mv, sc, n, ttm, ply);
    int best = -INF, bestm = 0, legal = 0, oalpha = alpha;
    int quiets[256], nq = 0;
    for (int i = 0; i < n; i++) {
        int m = pick(mv, sc, n, i);
        int quiet = !(M_FLAGS(m) & F_CAP) && !M_PROMO(m);
        make_move(m);
        if (in_check(side ^ 1)) { unmake_move(); continue; }
        legal++;
        int gives = in_check(side);
        if (!pv && !incheck && quiet && !gives && legal > 1 && best > -MATE + 1000) {
            if (depth <= 2 && ev + 120 + 100 * depth <= alpha) { unmake_move(); continue; }
            if (depth <= 3 && legal > 5 + depth * depth * 2) { unmake_move(); continue; }
        }
        int s;
        if (legal == 1) {
            s = -search(depth - 1, -beta, -alpha, ply + 1, 1);
        } else {
            int R = 0;
            if (depth >= 3 && quiet && !incheck && !gives && legal > 3 &&
                m != killers[ply][0] && m != killers[ply][1]) {
                R = lmr_table[depth < 64 ? depth : 63][legal < 64 ? legal : 63];
                if (pv && R > 0) R--;
                if (sc[i] > 2000 && R > 0) R--;
                if (R > depth - 2) R = depth - 2;
            }
            s = -search(depth - 1 - R, -alpha - 1, -alpha, ply + 1, 1);
            if (s > alpha && R > 0) s = -search(depth - 1, -alpha - 1, -alpha, ply + 1, 1);
            if (s > alpha && s < beta) s = -search(depth - 1, -beta, -alpha, ply + 1, 1);
        }
        unmake_move();
        if (stop_flag) return 0;
        if (s > best) {
            best = s; bestm = m;
            if (s > alpha) {
                alpha = s;
                if (s >= beta) {
                    if (quiet) {
                        if (killers[ply][0] != m) { killers[ply][1] = killers[ply][0]; killers[ply][0] = m; }
                        if (usp > 0 && ustack[usp - 1].move) { int pm = ustack[usp - 1].move; countermove[board[M_TO(pm)]][M_TO(pm)] = m; }
                        int bonus = depth * depth;
                        int *h = &history[board[M_FROM(m)]][M_TO(m)];
                        *h += bonus; if (*h > 400000) *h = 400000;
                        for (int q = 0; q < nq; q++) {
                            int *hq = &history[board[M_FROM(quiets[q])]][M_TO(quiets[q])];
                            *hq -= bonus; if (*hq < -400000) *hq = -400000;
                        }
                    }
                    break;
                }
            }
        }
        if (quiet && nq < 256) quiets[nq++] = m;
    }
    if (!legal) return incheck ? -MATE + ply : 0;
    int flag = best >= beta ? TT_LOWER : (best > oalpha ? TT_EXACT : TT_UPPER);
    if (e->key != hash || depth >= e->depth || flag == TT_EXACT) {
        e->key = hash; e->move = bestm; e->score = (int16_t)score_to_tt(best, ply);
        e->depth = (int8_t)depth; e->flag = (uint8_t)flag;
    }
    return best;
}

static void move_str(int m, char *buf) {
    int f = M_FROM(m), t = M_TO(m);
    buf[0] = 'a' + FILE_(f); buf[1] = '1' + RANK(f);
    buf[2] = 'a' + FILE_(t); buf[3] = '1' + RANK(t);
    int p = M_PROMO(m), k = 4;
    if (p) buf[k++] = " pnbrqk"[p];
    buf[k] = 0;
}

static int root_moves[256], root_scores[256], nroot;

/* Search every root move with an exact score. Results sorted best first. */
static void root_search(int ms, int analyze_mode) {
    int mv[256];
    int n = gen_moves(mv, 0);
    nroot = 0;
    for (int i = 0; i < n; i++) {
        make_move(mv[i]);
        if (!in_check(side ^ 1)) root_moves[nroot++] = mv[i];
        unmake_move();
    }
    if (nroot == 0) return;
    for (int i = 0; i < nroot; i++) root_scores[i] = 0;
    if (nroot == 1 && !analyze_mode) return;
    t_start = now_ms();
    hard_ms = ms * 0.85 - 20;
    if (hard_ms < 5) hard_ms = 5;
    double soft = ms * 0.50;
    int cur[256];
    for (int depth = 1; depth <= 64; depth++) {
        int done = 1;
        for (int i = 0; i < nroot; i++) {
            int m = root_moves[i];
            make_move(m);
            int s;
            if (depth == 1) {
                s = -search(0, -INF, INF, 1, 1);
            } else {
                int prev = root_scores[i];
                int delta = 25;
                int a = prev - delta, b = prev + delta;
                if (prev > MATE - 1000 || prev < -MATE + 1000) { a = -INF; b = INF; }
                for (;;) {
                    if (a < -INF) a = -INF;
                    if (b > INF) b = INF;
                    s = -search(depth - 1, -b, -a, 1, 1);
                    if (stop_flag) break;
                    if (s <= a && a > -INF) { a = s - delta; delta *= 2; }
                    else if (s >= b && b < INF) { b = s + delta; delta *= 2; }
                    else break;
                }
            }
            unmake_move();
            if (stop_flag) { done = 0; break; }
            cur[i] = s;
        }
        if (!done) break;
#ifdef DEBUG
        fprintf(stderr, "depth %d nodes %lld time %.0f best %d\n", depth, nodes, elapsed_ms(), cur[0]);
#endif
        /* commit + stable sort descending */
        for (int i = 0; i < nroot; i++) root_scores[i] = cur[i];
        for (int i = 1; i < nroot; i++) {
            int m = root_moves[i], s = root_scores[i], j = i - 1;
            while (j >= 0 && root_scores[j] < s) {
                root_moves[j + 1] = root_moves[j]; root_scores[j + 1] = root_scores[j]; j--;
            }
            root_moves[j + 1] = m; root_scores[j + 1] = s;
        }
        if (root_scores[0] > MATE - depth && depth > 4) break; /* found fastest mate likely */
        if (elapsed_ms() > soft) break;
    }
}

static unsigned long long perft(int d) {
    if (d == 0) return 1;
    int mv[256]; int n = gen_moves(mv, 0); unsigned long long c = 0;
    for (int i = 0; i < n; i++) { make_move(mv[i]); if (!in_check(side ^ 1)) c += perft(d - 1); unmake_move(); }
    return c;
}

int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: engine move|analyze \"<fen>\" <ms>\n");
        return 1;
    }
    int ms = argc >= 4 ? atoi(argv[3]) : 1000;
    if (ms <= 0) ms = 1000;
    init_tables();
    init_dist();
    for (int d = 1; d < 64; d++) for (int l = 1; l < 64; l++) lmr_table[d][l] = (int)(0.75 + log((double)d) * log((double)l) / 2.25);
    parse_fen(argv[2]);
    tt = (TTEntry *)calloc(TT_SIZE, sizeof(TTEntry));
    if (!tt) return 1;
    if (strcmp(argv[1], "see") == 0) { int mv[256]; int n = gen_moves(mv, 1); char b[8]; for (int i = 0; i < n; i++) { move_str(mv[i], b); printf("%s %d\n", b, see(mv[i])); } return 0; }
    if (strcmp(argv[1], "perft") == 0) { printf("%llu\n", perft(ms)); return 0; }
    int analyze = strcmp(argv[1], "analyze") == 0;
    root_search(ms, analyze);
    char buf[8];
    if (nroot == 0) {
        if (!analyze) printf("0000\n");
        fflush(stdout);
        return 0;
    }
    if (analyze) {
        for (int i = 0; i < nroot; i++) {
            move_str(root_moves[i], buf);
            printf("%s %d\n", buf, root_scores[i]);
        }
    } else {
        move_str(root_moves[0], buf);
        printf("%s\n", buf);
    }
    fflush(stdout);
    return 0;
}

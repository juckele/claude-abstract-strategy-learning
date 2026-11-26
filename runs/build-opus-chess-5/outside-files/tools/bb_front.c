/* Chess engine: bitboards + mailbox, alpha-beta PVS with TT, quiescence, tapered eval. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include <time.h>

enum { EMPTY = 0, P = 1, N, B, R, Q, K };
#define WHITE 0
#define BLACK 1
#define COL(p) ((p) >> 3)
#define TYP(p) ((p) & 7)
#define MK(c, t) (((c) << 3) | (t))
#define INF 32500
#define MATE 32000
#define MATE_BOUND 31000
#define MAXPLY 128

typedef uint64_t U64;
#define BIT(s) (1ULL << (s))
#define POP(b) __builtin_popcountll(b)
#define LSB(b) __builtin_ctzll(b)
#define MSB(b) (63 - __builtin_clzll(b))
#define FILE_OF(s) ((s) & 7)
#define RANK_OF(s) ((s) >> 3)

static int board[64];
static U64 pbb[16];      /* per piece code */
static U64 occ_c[2], occ;
static int side, castle, ep, halfmove, ksq[2];
static int cnt[16];
static U64 hash;

typedef struct { int move, cap, castle, ep, half; U64 hash; } Undo;
static Undo ustack[1024];
static U64 hstack[1024];
static int hsp;

static U64 zpiece[16][64], zside, zcastle[16], zep[64];
static int castle_mask[64];

#define M_FROM(m) ((m) & 127)
#define M_TO(m) (((m) >> 7) & 127)
#define M_PROMO(m) (((m) >> 14) & 7)
#define M_FLAG(m) (((m) >> 17) & 7)
#define F_EP 1
#define F_CASTLE 2
#define F_DOUBLE 4
#define MOVE(f, t, pr, fl) ((f) | ((t) << 7) | ((pr) << 14) | ((fl) << 17))

static U64 knight_att[64], king_att[64], pawn_att[2][64];
static U64 rays[8][64]; /* 0:N 1:S 2:E 3:W 4:NE 5:NW 6:SE 7:SW */
static U64 file_mask[8], adj_files[8];
static U64 passed_mask[2][64], front_span[2][64];
static U64 king_zone[64];
static int dist_tab[64][64];

static U64 rng = 0x9E3779B97F4A7C15ULL;
static U64 rand64(void) {
    rng ^= rng >> 12; rng ^= rng << 25; rng ^= rng >> 27;
    return rng * 2685821657736338717ULL;
}

static void init_tables(void) {
    for (int p = 0; p < 16; p++)
        for (int s = 0; s < 64; s++) zpiece[p][s] = rand64();
    zside = rand64();
    for (int i = 0; i < 16; i++) zcastle[i] = rand64();
    for (int s = 0; s < 64; s++) zep[s] = rand64();
    for (int s = 0; s < 64; s++) castle_mask[s] = 15;
    castle_mask[4] = 15 & ~3;
    castle_mask[0] = 15 & ~2;
    castle_mask[7] = 15 & ~1;
    castle_mask[60] = 15 & ~12;
    castle_mask[56] = 15 & ~8;
    castle_mask[63] = 15 & ~4;
    static const int kn[8][2] = {{1,2},{2,1},{2,-1},{1,-2},{-1,-2},{-2,-1},{-2,1},{-1,2}};
    static const int kg[8][2] = {{1,0},{1,1},{0,1},{-1,1},{-1,0},{-1,-1},{0,-1},{1,-1}};
    static const int rd[8][2] = {{0,1},{0,-1},{1,0},{-1,0},{1,1},{-1,1},{1,-1},{-1,-1}};
    for (int s = 0; s < 64; s++) {
        int f = FILE_OF(s), r = RANK_OF(s);
        knight_att[s] = king_att[s] = 0;
        for (int i = 0; i < 8; i++) {
            int nf = f + kn[i][0], nr = r + kn[i][1];
            if (nf >= 0 && nf < 8 && nr >= 0 && nr < 8) knight_att[s] |= BIT(nr * 8 + nf);
            nf = f + kg[i][0]; nr = r + kg[i][1];
            if (nf >= 0 && nf < 8 && nr >= 0 && nr < 8) king_att[s] |= BIT(nr * 8 + nf);
        }
        pawn_att[0][s] = pawn_att[1][s] = 0;
        if (r < 7) { if (f > 0) pawn_att[0][s] |= BIT(s + 7); if (f < 7) pawn_att[0][s] |= BIT(s + 9); }
        if (r > 0) { if (f > 0) pawn_att[1][s] |= BIT(s - 9); if (f < 7) pawn_att[1][s] |= BIT(s - 7); }
        for (int d = 0; d < 8; d++) {
            rays[d][s] = 0;
            int nf = f + rd[d][0], nr = r + rd[d][1];
            while (nf >= 0 && nf < 8 && nr >= 0 && nr < 8) { rays[d][s] |= BIT(nr * 8 + nf); nf += rd[d][0]; nr += rd[d][1]; }
        }
        king_zone[s] = king_att[s] | BIT(s);
        for (int t = 0; t < 64; t++) {
            int a = abs(FILE_OF(t) - f), b = abs(RANK_OF(t) - r);
            dist_tab[s][t] = a > b ? a : b;
        }
    }
    for (int f = 0; f < 8; f++) file_mask[f] = 0x0101010101010101ULL << f;
    for (int f = 0; f < 8; f++) {
        adj_files[f] = (f > 0 ? file_mask[f - 1] : 0) | (f < 7 ? file_mask[f + 1] : 0);
    }
    for (int s = 0; s < 64; s++) {
        int f = FILE_OF(s), r = RANK_OF(s);
        U64 fw = 0, bw = 0;
        for (int rr = r + 1; rr < 8; rr++) fw |= 0xFFULL << (rr * 8);
        for (int rr = r - 1; rr >= 0; rr--) bw |= 0xFFULL << (rr * 8);
        front_span[0][s] = fw & file_mask[f];
        front_span[1][s] = bw & file_mask[f];
        passed_mask[0][s] = fw & (file_mask[f] | adj_files[f]);
        passed_mask[1][s] = bw & (file_mask[f] | adj_files[f]);
    }
}

/* positive directions: N(0) E(2) NE(4) NW(5) use LSB; negative: S(1) W(3) SE(6) SW(7) use MSB */
static inline U64 ray_att(int d, int s, U64 o) {
    U64 a = rays[d][s], bl = a & o;
    if (bl) {
        int b = (d == 0 || d == 2 || d == 4 || d == 5) ? LSB(bl) : MSB(bl);
        a ^= rays[d][b];
    }
    return a;
}
static inline U64 rook_att(int s, U64 o) { return ray_att(0, s, o) | ray_att(1, s, o) | ray_att(2, s, o) | ray_att(3, s, o); }
static inline U64 bishop_att(int s, U64 o) { return ray_att(4, s, o) | ray_att(5, s, o) | ray_att(6, s, o) | ray_att(7, s, o); }

static inline void put_piece(int pc, int s) { board[s] = pc; pbb[pc] |= BIT(s); occ_c[COL(pc)] |= BIT(s); occ |= BIT(s); }
static inline void del_piece(int s) { int pc = board[s]; board[s] = 0; pbb[pc] &= ~BIT(s); occ_c[COL(pc)] &= ~BIT(s); occ &= ~BIT(s); }

static U64 compute_hash(void) {
    U64 h = 0;
    for (int s = 0; s < 64; s++) if (board[s]) h ^= zpiece[board[s]][s];
    if (side) h ^= zside;
    h ^= zcastle[castle];
    if (ep >= 0) h ^= zep[ep];
    return h;
}

static int parse_fen(const char *fen) {
    memset(board, 0, sizeof board);
    memset(cnt, 0, sizeof cnt);
    memset(pbb, 0, sizeof pbb);
    occ_c[0] = occ_c[1] = occ = 0;
    int r = 7, f = 0;
    const char *p = fen;
    while (*p && *p != ' ') {
        char c = *p++;
        if (c == '/') { r--; f = 0; continue; }
        if (c >= '1' && c <= '8') { f += c - '0'; continue; }
        int col = (c >= 'a') ? BLACK : WHITE;
        int t = 0;
        switch (c | 32) {
            case 'p': t = P; break; case 'n': t = N; break; case 'b': t = B; break;
            case 'r': t = R; break; case 'q': t = Q; break; case 'k': t = K; break;
        }
        if (t && r >= 0 && f < 8) {
            put_piece(MK(col, t), r * 8 + f);
            cnt[MK(col, t)]++;
            if (t == K) ksq[col] = r * 8 + f;
        }
        f++;
    }
    while (*p == ' ') p++;
    side = (*p == 'b') ? BLACK : WHITE;
    while (*p && *p != ' ') p++;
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
    if (*p && *p != '-' && p[1]) ep = (p[1] - '1') * 8 + (p[0] - 'a');
    while (*p && *p != ' ') p++;
    while (*p == ' ') p++;
    halfmove = 0;
    if (*p) halfmove = atoi(p);
    hash = compute_hash();
    hsp = 0;
    return 1;
}

static inline U64 attackers_to(int sq, U64 o) {
    return (pawn_att[1][sq] & pbb[MK(0, P)]) | (pawn_att[0][sq] & pbb[MK(1, P)]) |
           (knight_att[sq] & (pbb[MK(0, N)] | pbb[MK(1, N)])) |
           (king_att[sq] & (pbb[MK(0, K)] | pbb[MK(1, K)])) |
           (bishop_att(sq, o) & (pbb[MK(0, B)] | pbb[MK(1, B)] | pbb[MK(0, Q)] | pbb[MK(1, Q)])) |
           (rook_att(sq, o) & (pbb[MK(0, R)] | pbb[MK(1, R)] | pbb[MK(0, Q)] | pbb[MK(1, Q)]));
}

static int attacked(int sq, int by) {
    if (pawn_att[by ^ 1][sq] & pbb[MK(by, P)]) return 1;
    if (knight_att[sq] & pbb[MK(by, N)]) return 1;
    if (king_att[sq] & pbb[MK(by, K)]) return 1;
    U64 bq = pbb[MK(by, B)] | pbb[MK(by, Q)];
    if (bq && (bishop_att(sq, occ) & bq)) return 1;
    U64 rq = pbb[MK(by, R)] | pbb[MK(by, Q)];
    if (rq && (rook_att(sq, occ) & rq)) return 1;
    return 0;
}

static inline int in_check(int c) { return attacked(ksq[c], c ^ 1); }

static int gen_moves(int *mv, int caps_only) {
    int n = 0, us = side, them = side ^ 1;
    U64 own = occ_c[us], enemy = occ_c[them];
    U64 targets = caps_only ? enemy : ~own;
    /* pawns */
    U64 pawns = pbb[MK(us, P)];
    int fwd = us == WHITE ? 8 : -8;
    U64 promo_rank = us == WHITE ? 0xFF00000000000000ULL : 0xFFULL;
    while (pawns) {
        int s = LSB(pawns); pawns &= pawns - 1;
        int to = s + fwd;
        if (!(occ & BIT(to))) {
            if (BIT(to) & promo_rank) {
                mv[n++] = MOVE(s, to, Q, 0);
                if (!caps_only) { mv[n++] = MOVE(s, to, N, 0); mv[n++] = MOVE(s, to, R, 0); mv[n++] = MOVE(s, to, B, 0); }
            } else if (!caps_only) {
                mv[n++] = MOVE(s, to, 0, 0);
                int sr = RANK_OF(s);
                if ((us == WHITE ? sr == 1 : sr == 6) && !(occ & BIT(to + fwd))) mv[n++] = MOVE(s, to + fwd, 0, F_DOUBLE);
            }
        }
        U64 caps = pawn_att[us][s] & enemy;
        while (caps) {
            int t = LSB(caps); caps &= caps - 1;
            if (BIT(t) & promo_rank) {
                mv[n++] = MOVE(s, t, Q, 0);
                if (!caps_only) { mv[n++] = MOVE(s, t, N, 0); mv[n++] = MOVE(s, t, R, 0); mv[n++] = MOVE(s, t, B, 0); }
            } else mv[n++] = MOVE(s, t, 0, 0);
        }
        if (ep >= 0 && (pawn_att[us][s] & BIT(ep))) mv[n++] = MOVE(s, ep, 0, F_EP);
    }
    for (int t = N; t <= K; t++) {
        U64 pcs = pbb[MK(us, t)];
        while (pcs) {
            int s = LSB(pcs); pcs &= pcs - 1;
            U64 a;
            switch (t) {
                case N: a = knight_att[s]; break;
                case B: a = bishop_att(s, occ); break;
                case R: a = rook_att(s, occ); break;
                case Q: a = bishop_att(s, occ) | rook_att(s, occ); break;
                default: a = king_att[s]; break;
            }
            a &= targets;
            while (a) { int to = LSB(a); a &= a - 1; mv[n++] = MOVE(s, to, 0, 0); }
        }
    }
    if (!caps_only) {
        if (us == WHITE && ksq[0] == 4) {
            if ((castle & 1) && !(occ & 0x60ULL) && board[7] == MK(WHITE, R) && !attacked(4, BLACK) && !attacked(5, BLACK))
                mv[n++] = MOVE(4, 6, 0, F_CASTLE);
            if ((castle & 2) && !(occ & 0x0EULL) && board[0] == MK(WHITE, R) && !attacked(4, BLACK) && !attacked(3, BLACK))
                mv[n++] = MOVE(4, 2, 0, F_CASTLE);
        } else if (us == BLACK && ksq[1] == 60) {
            if ((castle & 4) && !(occ & (0x60ULL << 56)) && board[63] == MK(BLACK, R) && !attacked(60, WHITE) && !attacked(61, WHITE))
                mv[n++] = MOVE(60, 62, 0, F_CASTLE);
            if ((castle & 8) && !(occ & (0x0EULL << 56)) && board[56] == MK(BLACK, R) && !attacked(60, WHITE) && !attacked(59, WHITE))
                mv[n++] = MOVE(60, 58, 0, F_CASTLE);
        }
    }
    return n;
}

static int make_move(int m) {
    Undo *u = &ustack[hsp];
    u->move = m; u->castle = castle; u->ep = ep; u->half = halfmove; u->hash = hash;
    hstack[hsp] = hash;
    hsp++;
    int from = M_FROM(m), to = M_TO(m), fl = M_FLAG(m), pr = M_PROMO(m);
    int pc = board[from];
    int cap = board[to];
    u->cap = cap;
    if (ep >= 0) hash ^= zep[ep];
    hash ^= zcastle[castle];
    halfmove++;
    if (cap) { hash ^= zpiece[cap][to]; halfmove = 0; cnt[cap]--; del_piece(to); }
    if (TYP(pc) == P) halfmove = 0;
    hash ^= zpiece[pc][from];
    del_piece(from);
    if (pr) { pc = MK(side, pr); cnt[pc]++; cnt[MK(side, P)]--; }
    put_piece(pc, to);
    hash ^= zpiece[pc][to];
    if (fl & F_EP) {
        int cs = to + (side == WHITE ? -8 : 8);
        u->cap = board[cs];
        cnt[board[cs]]--;
        hash ^= zpiece[board[cs]][cs];
        del_piece(cs);
    }
    if (fl & F_CASTLE) {
        int rf, rt;
        if (to == from + 2) { rf = from + 3; rt = from + 1; } else { rf = from - 4; rt = from - 1; }
        int rk = board[rf];
        del_piece(rf); put_piece(rk, rt);
        hash ^= zpiece[rk][rf] ^ zpiece[rk][rt];
    }
    if (TYP(pc) == K) ksq[side] = to;
    ep = -1;
    if (fl & F_DOUBLE) ep = (from + to) / 2;
    if (ep >= 0) hash ^= zep[ep];
    castle &= castle_mask[from] & castle_mask[to];
    hash ^= zcastle[castle];
    side ^= 1;
    hash ^= zside;
    return !attacked(ksq[side ^ 1], side);
}

static void unmake_move(void) {
    hsp--;
    Undo *u = &ustack[hsp];
    int m = u->move;
    side ^= 1;
    int from = M_FROM(m), to = M_TO(m), fl = M_FLAG(m), pr = M_PROMO(m);
    int pc = board[to];
    del_piece(to);
    if (pr) { cnt[pc]--; pc = MK(side, P); cnt[pc]++; }
    if (u->cap) cnt[u->cap]++;
    put_piece(pc, from);
    if (fl & F_EP) put_piece(u->cap, to + (side == WHITE ? -8 : 8));
    else if (u->cap) put_piece(u->cap, to);
    if (fl & F_CASTLE) {
        int rf, rt;
        if (to == from + 2) { rf = from + 3; rt = from + 1; } else { rf = from - 4; rt = from - 1; }
        int rk = board[rt];
        del_piece(rt); put_piece(rk, rf);
    }
    if (TYP(pc) == K) ksq[side] = from;
    castle = u->castle; ep = u->ep; halfmove = u->half; hash = u->hash;
}

static void make_null(void) {
    Undo *u = &ustack[hsp];
    u->move = 0; u->castle = castle; u->ep = ep; u->half = halfmove; u->hash = hash;
    hstack[hsp] = hash;
    hsp++;
    if (ep >= 0) hash ^= zep[ep];
    ep = -1;
    halfmove++;
    side ^= 1; hash ^= zside;
}
static void unmake_null(void) {
    hsp--;
    Undo *u = &ustack[hsp];
    side ^= 1;
    ep = u->ep; halfmove = u->half; hash = u->hash; castle = u->castle;
}

/* ---------------- evaluation ---------------- */
static const int mat_mg[7] = {0, 82, 337, 365, 477, 1025, 0};
static const int mat_eg[7] = {0, 94, 281, 297, 512, 936, 0};
static const int phase_w[7] = {0, 0, 1, 1, 2, 4, 0};
static int pst_mg[7][64], pst_eg[7][64]; /* from white's view, index r*8+f */

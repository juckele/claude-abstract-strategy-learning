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

static void init_lines(void);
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
    init_lines();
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
static U64 line_tab[4][64][64];
static U64 line_mask[4][64];
static inline int line_idx(int l, int s, U64 o) {
    switch (l) {
        case 0: return (int)((o >> (8 * RANK_OF(s) + 1)) & 63);
        case 1: return (int)((((o >> FILE_OF(s)) & 0x0101010101010101ULL) * 0x0004081020408000ULL) >> 58);
        default: return (int)(((o & line_mask[l][s]) * 0x0202020202020202ULL) >> 58);
    }
}
static void init_lines(void) {
    static const int dirs[4][2] = {{2, 3}, {0, 1}, {4, 7}, {5, 6}};
    for (int l = 0; l < 4; l++)
        for (int s = 0; s < 64; s++) {
            U64 m = rays[dirs[l][0]][s] | rays[dirs[l][1]][s];
            line_mask[l][s] = m;
            for (int i = 0; i < 64; i++) line_tab[l][s][i] = ~0ULL;
            /* enumerate subsets of m */
            U64 sub = 0;
            do {
                U64 att = ray_att(dirs[l][0], s, sub) | ray_att(dirs[l][1], s, sub);
                int idx = line_idx(l, s, sub | BIT(s));
                if (line_tab[l][s][idx] != ~0ULL && line_tab[l][s][idx] != att) {
                    fprintf(stderr, "line table collision %d %d\n", l, s); exit(1);
                }
                line_tab[l][s][idx] = att;
                sub = (sub - m) & m;
            } while (sub);
        }
}
static inline U64 rook_att(int s, U64 o) {
    o |= BIT(s);
    return line_tab[0][s][(o >> (8 * RANK_OF(s) + 1)) & 63] |
           line_tab[1][s][(((o >> FILE_OF(s)) & 0x0101010101010101ULL) * 0x0004081020408000ULL) >> 58];
}
static inline U64 bishop_att(int s, U64 o) {
    return line_tab[2][s][((o & line_mask[2][s]) * 0x0202020202020202ULL) >> 58] |
           line_tab[3][s][((o & line_mask[3][s]) * 0x0202020202020202ULL) >> 58];
}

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
/* PeSTO-style tables, a8..h8 first */
static const int pe_mg[7][64] = { {0},
{0,0,0,0,0,0,0,0, 98,134,61,95,68,126,34,-11, -6,7,26,31,65,56,25,-20, -14,13,6,21,23,12,17,-23, -27,-2,-5,12,17,6,10,-25, -26,-4,-4,-10,3,3,33,-12, -35,-1,-20,-23,-15,24,38,-22, 0,0,0,0,0,0,0,0},
{-167,-89,-34,-49,61,-97,-15,-107, -73,-41,72,36,23,62,7,-17, -47,60,37,65,84,129,73,44, -9,17,19,53,37,69,18,22, -13,4,16,13,28,19,21,-8, -23,-9,12,10,19,17,25,-16, -29,-53,-12,-3,-1,18,-14,-19, -105,-21,-58,-33,-17,-28,-19,-23},
{-29,4,-82,-37,-25,-42,7,-8, -26,16,-18,-13,30,59,18,-47, -16,37,43,40,35,50,37,-2, -4,5,19,50,37,37,7,-2, -6,13,13,26,34,12,10,4, 0,15,15,15,14,27,18,10, 4,15,16,0,7,21,33,1, -33,-3,-14,-21,-13,-12,-39,-21},
{32,42,32,51,63,9,31,43, 27,32,58,62,80,67,26,44, -5,19,26,36,17,45,61,16, -24,-11,7,26,24,35,-8,-20, -36,-26,-12,-1,9,-7,6,-23, -45,-25,-16,-17,3,0,-5,-33, -44,-16,-20,-9,-1,11,-6,-71, -19,-13,1,17,16,7,-37,-26},
{-28,0,29,12,59,44,43,45, -24,-39,-5,1,-16,57,28,54, -13,-17,7,8,29,56,47,57, -27,-27,-16,-16,-1,17,-2,1, -9,-26,-9,-10,-2,-4,3,-3, -14,2,-11,-2,-5,2,14,5, -35,-8,11,2,8,15,-3,1, -1,-18,-9,10,-15,-25,-31,-50},
{-65,23,16,-15,-56,-34,2,13, 29,-1,-20,-7,-8,-4,-38,-29, -9,24,2,-16,-20,6,22,-22, -17,-20,-12,-27,-30,-25,-14,-36, -49,-1,-27,-39,-46,-44,-33,-51, -14,-14,-22,-46,-44,-30,-15,-27, 1,7,-8,-64,-43,-16,9,8, -15,36,12,-54,8,-28,24,14}};
static const int pe_eg[7][64] = { {0},
{0,0,0,0,0,0,0,0, 178,173,158,134,147,132,165,187, 94,100,85,67,56,53,82,84, 32,24,13,5,-2,4,17,17, 13,9,-3,-7,-7,-8,3,-1, 4,7,-6,1,0,-5,-1,-8, 13,8,8,10,13,0,2,-7, 0,0,0,0,0,0,0,0},
{-58,-38,-13,-28,-31,-27,-63,-99, -25,-8,-25,-2,-9,-25,-24,-52, -24,-20,10,9,-1,-9,-19,-41, -17,3,22,22,22,11,8,-18, -18,-6,16,25,16,17,4,-18, -23,-3,-1,15,10,-3,-20,-22, -42,-20,-10,-5,-2,-20,-23,-44, -29,-51,-23,-15,-22,-18,-50,-64},
{-14,-21,-11,-8,-7,-9,-17,-24, -8,-4,7,-12,-3,-13,-4,-14, 2,-8,0,-1,-2,6,0,4, -3,9,12,9,14,10,3,2, -6,3,13,19,7,10,-3,-9, -12,-3,8,10,13,3,-7,-15, -14,-18,-7,-1,4,-9,-15,-27, -23,-9,-23,-5,-9,-16,-5,-17},
{13,10,18,15,12,12,8,5, 11,13,13,11,-3,3,8,3, 7,7,7,5,4,-3,-5,-3, 4,3,13,1,2,1,-1,2, 3,5,8,4,-5,-6,-8,-11, -4,0,-5,-1,-7,-12,-8,-16, -6,-6,0,2,-9,-9,-11,-3, -9,2,3,-1,-5,-13,4,-20},
{-9,22,22,27,27,19,10,20, -17,20,32,41,58,25,30,0, -20,6,9,49,47,35,19,9, 3,22,24,45,57,40,57,36, -18,28,19,47,31,34,39,23, -16,-27,15,6,9,17,10,5, -22,-23,-30,-16,-16,-23,-36,-32, -33,-28,-22,-43,-5,-32,-20,-41},
{-74,-35,-18,-18,-11,15,4,-17, -12,17,14,17,17,38,23,11, 10,17,23,15,20,45,44,13, -8,22,24,27,26,33,26,3, -18,-4,21,24,27,23,9,-11, -19,-3,11,21,23,16,7,-9, -27,-11,4,13,14,4,-5,-17, -53,-34,-21,-11,-28,-14,-24,-43}};

static int pesto_w = 50;
static void init_pst(void) {
    for (int r = 0; r < 8; r++)
        for (int f = 0; f < 8; f++) {
            int i = r * 8 + f;
            int df = f < 4 ? 3 - f : f - 4, dr = r < 4 ? 3 - r : r - 4;
            int cb = 7 - df - dr; /* 1..7 */
            int center = (f == 3 || f == 4);
            /* pawn */
            pst_mg[P][i] = (r - 1) * 4 + (center && r >= 2 && r <= 4 ? 12 + 4 * (r - 2) : 0) + ((f == 2 || f == 5) && r >= 2 && r <= 4 ? 5 : 0);
            if (r == 1 && center) pst_mg[P][i] -= 10;
            pst_eg[P][i] = (r - 1) * 8;
            if (r == 0 || r == 7) { pst_mg[P][i] = pst_eg[P][i] = 0; }
            pst_mg[N][i] = cb * 8 - 34 + (r == 0 ? -8 : 0);
            pst_eg[N][i] = cb * 6 - 24;
            pst_mg[B][i] = cb * 4 - 14 + (r == 0 ? -6 : 0);
            pst_eg[B][i] = cb * 3 - 10;
            pst_mg[R][i] = (r == 6 ? 18 : 0) + (center ? 6 : 0) + ((f == 0 || f == 7) ? -4 : 0);
            pst_eg[R][i] = (r == 6 ? 10 : 0);
            pst_mg[Q][i] = cb * 2 - 8 + (r == 0 ? -2 : 0);
            pst_eg[Q][i] = cb * 4 - 14;
            {
                static const int kr0[8] = {20, 30, 25, 0, 5, 10, 35, 25};
                pst_mg[K][i] = r == 0 ? kr0[f] : (r == 1 ? kr0[f] / 2 - 10 : -25 * r);
                pst_eg[K][i] = cb * 9 - 36 + (r == 0 || r == 7 || f == 0 || f == 7 ? -8 : 0);
            }
            for (int t = 1; t <= 6; t++) {
                int pi = (7 - r) * 8 + f;
                pst_mg[t][i] = (pst_mg[t][i] * (100 - pesto_w) + pe_mg[t][pi] * pesto_w) / 100;
                pst_eg[t][i] = (pst_eg[t][i] * (100 - pesto_w) + pe_eg[t][pi] * pesto_w) / 100;
            }
        }
}


static const int passed_mg[8] = {0, 5, 8, 14, 28, 48, 80, 0};
static const int passed_eg[8] = {0, 12, 18, 32, 55, 90, 140, 0};
static const int king_att_pen[16] = {0, 0, 8, 20, 36, 56, 80, 105, 130, 155, 180, 200, 215, 225, 230, 235};

static int evaluate_full(void);
static void init_zone(void) {}
#define EC_SIZE (1u << 18)
static U64 ec_key[EC_SIZE];
static int ec_val[EC_SIZE];
static int evaluate(void) {
    unsigned i = (unsigned)(hash & (EC_SIZE - 1));
    int v;
    if (ec_key[i] == hash) v = ec_val[i];
    else { v = evaluate_full(); ec_key[i] = hash; ec_val[i] = v; }
    if (halfmove > 8) v = v * (208 - halfmove) / 200;
    return v;
}

#define FILE_A 0x0101010101010101ULL
#define FILE_H 0x8080808080808080ULL
static inline U64 pawn_attacks_bb(U64 p, int c) {
    if (c == WHITE) return ((p & ~FILE_A) << 7) | ((p & ~FILE_H) << 9);
    return ((p & ~FILE_A) >> 9) | ((p & ~FILE_H) >> 7);
}

static int evaluate_full(void) {
    int mg[2] = {0, 0}, eg[2] = {0, 0};
    int phase = 0;
    int nonpawn[2] = {0, 0}, bishops[2] = {0, 0}, bcol[2] = {0, 0};
    int katt[2] = {0, 0};
    U64 patt[2] = { pawn_attacks_bb(pbb[MK(0, P)], 0), pawn_attacks_bb(pbb[MK(1, P)], 1) };
    for (int c = 0; c < 2; c++) {
        int oc = c ^ 1;
        U64 own = occ_c[c];
        U64 myp = pbb[MK(c, P)], opp = pbb[MK(oc, P)];
        int ek = ksq[oc];
        U64 ezone = king_zone[ek];
        for (int t = P; t <= K; t++) {
            U64 pcs = pbb[MK(c, t)];
            while (pcs) {
                int s = LSB(pcs); pcs &= pcs - 1;
                int f = FILE_OF(s), r = RANK_OF(s);
                int rr = c == WHITE ? r : 7 - r;
                int idx = c == WHITE ? s : (7 - r) * 8 + f;
                mg[c] += mat_mg[t] + pst_mg[t][idx];
                eg[c] += mat_eg[t] + pst_eg[t][idx];
                phase += phase_w[t];
                if (t != P && t != K) nonpawn[c] += mat_mg[t];
                if (t == P) {
                    if (POP(myp & file_mask[f]) > 1) { mg[c] -= 6; eg[c] -= 12; }
                    if (!(myp & adj_files[f])) { mg[c] -= 10; eg[c] -= 10; }
                    else {
                        U64 ph = 0;
                        if (f > 0) ph |= BIT(s - 1);
                        if (f < 7) ph |= BIT(s + 1);
                        if ((pawn_att[oc][s] & myp) || (ph & myp)) { mg[c] += 4 + 3 * rr; eg[c] += 2 + 3 * rr; }
                    }
                    if (!(passed_mask[c][s] & opp) && !(front_span[c][s] & myp)) {
                        mg[c] += passed_mg[rr];
                        int bonus = passed_eg[rr];
                        int stop = s + (c == WHITE ? 8 : -8);
                        if (stop >= 0 && stop < 64) {
                            if (board[stop]) bonus = bonus * 2 / 3;
                            int dk_e = dist_tab[ek][stop], dk_o = dist_tab[ksq[c]][stop];
                            bonus += (dk_e * 5 - dk_o * 2) * rr / 3;
                        }
                        eg[c] += bonus;
                        if (cnt[MK(oc, N)] + cnt[MK(oc, B)] + cnt[MK(oc, R)] + cnt[MK(oc, Q)] == 0) {
                            int promo = c == WHITE ? 56 + f : f;
                            int dpro = 7 - rr;
                            if (rr == 1) dpro--;
                            int kd = dist_tab[ek][promo];
                            if (side != c) kd--;
                            if (!(front_span[c][s] & occ) && kd > dpro) eg[c] += 500;
                        }
                    }
                    int th = POP(pawn_att[c][s] & occ_c[oc] & ~opp & ~pbb[MK(oc, K)]);
                    mg[c] += 35 * th; eg[c] += 25 * th;
                    continue;
                }
                if (t == K) continue;
                int mob, att;
                if (t == N) {
                    if (rr >= 3 && rr <= 5) {
                        int safe = !(passed_mask[c][s] & adj_files[f] & opp);
                        int prot = (pawn_att[oc][s] & myp) != 0;
                        if (safe && prot) { mg[c] += 25; eg[c] += 12; }
                        else if (safe) mg[c] += 10;
                    }
                    U64 a = knight_att[s] & ~own;
                    mob = POP(a & ~patt[oc]);
                    att = POP(a & ezone);
                    mg[c] += (mob - 4) * 4; eg[c] += (mob - 4) * 4;
                } else if (t == B) {
                    bishops[c]++; bcol[c] |= 1 << ((f + r) & 1);
                    U64 a = bishop_att(s, occ);
                    mob = POP(a & ~own); att = POP(a & ezone);
                    mg[c] += (mob - 6) * 5; eg[c] += (mob - 6) * 5;
                } else if (t == R) {
                    U64 a = rook_att(s, occ);
                    mob = POP(a & ~own); att = POP(a & ezone);
                    mg[c] += (mob - 7) * 2; eg[c] += (mob - 7) * 4;
                    if (!(myp & file_mask[f])) {
                        if (!(opp & file_mask[f])) { mg[c] += 25; eg[c] += 10; }
                        else { mg[c] += 12; eg[c] += 5; }
                    }
                } else {
                    U64 a = bishop_att(s, occ) | rook_att(s, occ);
                    mob = POP(a & ~own); att = POP(a & ezone);
                    mg[c] += (mob - 13); eg[c] += (mob - 13) * 2;
                }
                if (att) katt[oc] += att * (t == Q ? 4 : (t == R ? 3 : 2));
            }
        }
    }
    for (int c = 0; c < 2; c++) {
        if (bishops[c] >= 2) { mg[c] += 30; eg[c] += 45; }
        int k = ksq[c], kf = FILE_OF(k), kr = RANK_OF(k);
        int rr = c == WHITE ? kr : 7 - kr;
        U64 myp = pbb[MK(c, P)];
        if (rr <= 1) {
            int shield = 0;
            for (int f = kf - 1; f <= kf + 1; f++) {
                if (f < 0 || f > 7) continue;
                int r1 = kr + (c == WHITE ? 1 : -1), r2 = kr + (c == WHITE ? 2 : -2);
                if (r1 >= 0 && r1 < 8 && (myp & BIT(r1 * 8 + f))) shield += 2;
                else if (r2 >= 0 && r2 < 8 && (myp & BIT(r2 * 8 + f))) shield += 1;
                if (!(myp & file_mask[f])) mg[c] -= 12;
            }
            mg[c] += shield * 8;
        }
        int a = katt[c] / 2;
        if (a > 15) a = 15;
        if (nonpawn[c ^ 1] >= mat_mg[Q]) mg[c] -= king_att_pen[a];
        else mg[c] -= king_att_pen[a] / 2;
    }
    if (phase > 24) phase = 24;
    int mgs = mg[WHITE] - mg[BLACK], egs = eg[WHITE] - eg[BLACK];
    int npawns[2] = { cnt[MK(0, P)], cnt[MK(1, P)] };
    for (int c = 0; c < 2; c++) {
        if (npawns[c ^ 1] == 0 && nonpawn[c] - nonpawn[c ^ 1] >= 400) {
            int ek = ksq[c ^ 1], ok = ksq[c];
            int ef = FILE_OF(ek), er = RANK_OF(ek);
            int edge = (ef < 4 ? 3 - ef : ef - 4) + (er < 4 ? 3 - er : er - 4);
            int dist = abs(ef - FILE_OF(ok)) + abs(er - RANK_OF(ok));
            int bonus = edge * 15 + (14 - dist) * 6;
            egs += c == WHITE ? bonus : -bonus;
        }
    }
    int score = (mgs * phase + egs * (24 - phase)) / 24;
    if (bishops[0] == 1 && bishops[1] == 1 && bcol[0] != bcol[1] &&
        nonpawn[0] == mat_mg[B] && nonpawn[1] == mat_mg[B]) score = score / 2;
    int strong = score > 0 ? WHITE : BLACK;
    if (npawns[strong] == 0) {
        int diff = nonpawn[strong] - nonpawn[strong ^ 1];
        if (nonpawn[strong] <= mat_mg[B]) score /= 16;
        else if (diff < 400) score /= 4;
    }
    score = side == WHITE ? score : -score;
    return score + 10;
}

static int insufficient(void) {
    if (cnt[MK(0, P)] | cnt[MK(1, P)] | cnt[MK(0, R)] | cnt[MK(1, R)] | cnt[MK(0, Q)] | cnt[MK(1, Q)]) return 0;
    return cnt[MK(0, N)] + cnt[MK(1, N)] + cnt[MK(0, B)] + cnt[MK(1, B)] <= 1;
}

/* ---------------- search ---------------- */
typedef struct { U64 key; int32_t move; int16_t score; int8_t depth; uint8_t flag; } TTE;
#define TT_BITS 22
#define TT_SIZE (1u << TT_BITS)
static TTE *tt;
#define TT_EXACT 1
#define TT_LOWER 2
#define TT_UPPER 3

static long long nodes;
static double t_start, t_limit;
static int stop_search;
static int killers[MAXPLY][2];
static int history[16][128];
static int conthist[16][128][16][128];
static int cur_cpc, cur_cto;
static int countermove[16][128];
static int eval_stack[MAXPLY + 2];
static int cur_counter;
static int excl[MAXPLY + 2];
static int lmr_table[64][64];

static double now_ms(void) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static int score_to_tt(int s, int ply) { if (s > MATE_BOUND) return s + ply; if (s < -MATE_BOUND) return s - ply; return s; }
static int score_from_tt(int s, int ply) { if (s > MATE_BOUND) return s - ply; if (s < -MATE_BOUND) return s + ply; return s; }

static int is_repetition(void) {
    int lim = hsp - halfmove;
    if (lim < 0) lim = 0;
    for (int i = hsp - 2; i >= lim; i -= 2)
        if (hstack[i] == hash) return 1;
    return 0;
}

static const int see_val[7] = {0, 100, 320, 330, 500, 900, 20000};


static int see(int m) {
    static const int v[7] = {0, 100, 320, 330, 500, 900, 20000};
    int from = M_FROM(m), to = M_TO(m);
    int gain[40], d = 0;
    int captured = board[to];
    gain[0] = captured ? v[TYP(captured)] : ((M_FLAG(m) & F_EP) ? 100 : 0);
    int onsq = v[TYP(board[from])];
    U64 o = occ ^ BIT(from);
    if (M_FLAG(m) & F_EP) o ^= BIT(to + (side == WHITE ? -8 : 8));
    U64 bq = pbb[MK(0, B)] | pbb[MK(1, B)] | pbb[MK(0, Q)] | pbb[MK(1, Q)];
    U64 rq = pbb[MK(0, R)] | pbb[MK(1, R)] | pbb[MK(0, Q)] | pbb[MK(1, Q)];
    U64 atts = attackers_to(to, o) & o;
    int stm = side ^ 1;
    while (d < 38) {
        U64 my = atts & occ_c[stm];
        if (!my) break;
        int t, sq = -1;
        for (t = P; t <= K; t++) { U64 b = my & pbb[MK(stm, t)]; if (b) { sq = LSB(b); break; } }
        if (sq < 0) break;
        d++;
        gain[d] = onsq - gain[d - 1];
        onsq = v[t];
        o ^= BIT(sq);
        atts |= (bishop_att(to, o) & bq) | (rook_att(to, o) & rq);
        atts &= o;
        stm ^= 1;
    }
    while (d > 0) { int x = -gain[d - 1]; if (gain[d] > x) x = gain[d]; gain[d - 1] = -x; d--; }
    return gain[0];
}

static void score_moves(int *mv, int *sc, int n, int ttmove, int ply) {
    for (int i = 0; i < n; i++) {
        int m = mv[i];
        if (m == ttmove) { sc[i] = 10000000; continue; }
        int to = M_TO(m), from = M_FROM(m);
        int cap = board[to];
        if (M_FLAG(m) & F_EP) cap = P;
        if (cap) {
            sc[i] = 1000000 + see_val[TYP(cap)] * 10 - see_val[TYP(board[from])] / 10;
            if (see_val[TYP(board[from])] > see_val[TYP(cap)] && see(m) < 0) sc[i] -= 1200000;
        }
        else if (M_PROMO(m)) sc[i] = M_PROMO(m) == Q ? 1500000 : -100000;
        else if (ply < MAXPLY && m == killers[ply][0]) sc[i] = 900000;
        else if (ply < MAXPLY && m == killers[ply][1]) sc[i] = 800000;
        else if (ply < MAXPLY && m == cur_counter) sc[i] = 700000;
        else sc[i] = history[board[from]][to] + conthist[cur_cpc][cur_cto][board[from]][to];
    }
}

static inline void pick(int *mv, int *sc, int n, int i) {
    int best = i;
    for (int j = i + 1; j < n; j++) if (sc[j] > sc[best]) best = j;
    if (best != i) {
        int t = mv[i]; mv[i] = mv[best]; mv[best] = t;
        t = sc[i]; sc[i] = sc[best]; sc[best] = t;
    }
}

static void check_time(void) {
    if ((nodes & 1023) == 0 && now_ms() - t_start > t_limit) stop_search = 1;
}

static int qsearch(int alpha, int beta, int ply) {
    nodes++;
    check_time();
    if (stop_search) return 0;
    TTE *e = &tt[hash & (TT_SIZE - 1)];
    int ttmove = 0;
    if (e->key == hash) {
        int ts = score_from_tt(e->score, ply);
        if (e->flag == TT_EXACT || (e->flag == TT_LOWER && ts >= beta) || (e->flag == TT_UPPER && ts <= alpha)) return ts;
        ttmove = e->move;
    }
    int qcheck = in_check(side);
    int stand = qcheck ? -MATE + ply : evaluate();
    if (ply >= MAXPLY - 1) return qcheck ? evaluate() : stand;
    if (stand >= beta) return stand;
    int orig_alpha = alpha, bestmove = 0;
    if (stand > alpha) alpha = stand;
    int mv[256], sc[256];
    int n = gen_moves(mv, qcheck ? 0 : 1);
    score_moves(mv, sc, n, ttmove, MAXPLY);
    int best = stand;
    for (int i = 0; i < n; i++) {
        pick(mv, sc, n, i);
        int m = mv[i];
        int cap = board[M_TO(m)];
        int cv = cap ? see_val[TYP(cap)] : (M_FLAG(m) & F_EP ? 100 : 0);
        if (!qcheck && !M_PROMO(m) && stand + cv + 200 <= alpha) continue;
        if (!qcheck && !M_PROMO(m) && sc[i] < 0) continue; /* losing capture by SEE */
        if (!make_move(m)) { unmake_move(); continue; }
        int s = -qsearch(-beta, -alpha, ply + 1);
        unmake_move();
        if (stop_search) return 0;
        if (s > best) {
            best = s;
            if (s > alpha) { alpha = s; bestmove = m; if (s >= beta) break; }
        }
    }
    if (e->key != hash ? e->depth <= 0 : e->depth <= 0) {
        e->key = hash; e->move = bestmove; e->score = (int16_t)score_to_tt(best, ply); e->depth = 0;
        e->flag = best >= beta ? TT_LOWER : (best > orig_alpha ? TT_EXACT : TT_UPPER);
    }
    return best;
}

static int search(int depth, int alpha, int beta, int ply, int can_null) {
    int pv = beta - alpha > 1;
    if (ply > 0) {
        if (is_repetition() || insufficient()) return 0;
        if (halfmove >= 100) {
            if (in_check(side)) {
                int tm[256], tn = gen_moves(tm, 0), any = 0;
                for (int i = 0; i < tn && !any; i++) { if (make_move(tm[i])) any = 1; unmake_move(); }
                if (!any) return -MATE + ply;
            }
            return 0;
        }
        /* mate distance pruning */
        int ma = -MATE + ply, mb = MATE - ply - 1;
        if (ma > alpha) alpha = ma;
        if (mb < beta) beta = mb;
        if (alpha >= beta) return alpha;
    }
    int incheck = in_check(side);
    if (incheck && ply < MAXPLY - 10) depth++;
    if (depth <= 0) return qsearch(alpha, beta, ply);
    nodes++;
    check_time();
    if (stop_search) return 0;
    if (ply >= MAXPLY - 1) return evaluate();

    TTE *e = &tt[hash & (TT_SIZE - 1)];
    int ttmove = 0, ex = excl[ply];
    int tt_hit = 0, tt_score = 0, tt_depth = 0, tt_flag = 0;
    if (e->key == hash) {
        ttmove = e->move;
        tt_hit = 1; tt_score = score_from_tt(e->score, ply); tt_depth = e->depth; tt_flag = e->flag;
        if (!pv && !ex && e->depth >= depth) {
            int s = score_from_tt(e->score, ply);
            if (e->flag == TT_EXACT) return s;
            if (e->flag == TT_LOWER && s >= beta) return s;
            if (e->flag == TT_UPPER && s <= alpha) return s;
        }
    }
    int static_eval = incheck ? -INF : evaluate();
    eval_stack[ply] = static_eval;
    int improving = !incheck && (ply < 2 || static_eval > eval_stack[ply - 2]);
    if (!pv && !incheck && !ex) {
        if (depth <= 6 && static_eval - 85 * depth >= beta && abs(beta) < MATE_BOUND) return static_eval;
        int stm_np = cnt[MK(side, N)] + cnt[MK(side, B)] + cnt[MK(side, R)] + cnt[MK(side, Q)];
        if (can_null && depth >= 3 && static_eval >= beta && stm_np) {
            int Rr = 3 + depth / 6;
            make_null();
            int s = -search(depth - 1 - Rr, -beta, -beta + 1, ply + 1, 0);
            unmake_null();
            if (stop_search) return 0;
            if (s >= beta) return s > MATE_BOUND ? beta : s;
        }
        /* razoring */
        if (depth <= 2 && static_eval + 300 * depth < alpha) {
            int s = qsearch(alpha, beta, ply);
            if (s < alpha) return s;
        }
    }
    /* internal iterative reduction */
    if (!ttmove && depth >= 5) depth--;

    int mv[256], sc[256];
    int n = gen_moves(mv, 0);
    int prevm = hsp > 0 ? ustack[hsp - 1].move : 0;
    int cm_pc = prevm ? board[M_TO(prevm)] : 0, cm_to = prevm ? M_TO(prevm) : 0;
    cur_counter = prevm ? countermove[cm_pc][cm_to] : 0;
    cur_cpc = cm_pc; cur_cto = cm_to;
    score_moves(mv, sc, n, ttmove, ply);
    int sing_ext = 0;
    if (ply > 0 && depth >= 8 && ttmove && !ex && tt_hit && tt_depth >= depth - 3 && tt_flag != TT_UPPER &&
        abs(tt_score) < MATE_BOUND) {
        int sbeta = tt_score - 2 * depth;
        excl[ply] = ttmove;
        int s = search((depth - 1) / 2, sbeta - 1, sbeta, ply, 0);
        excl[ply] = 0;
        if (stop_search) return 0;
        if (s < sbeta) sing_ext = 1;
        else if (sbeta >= beta) return sbeta;
        /* restore move ordering state clobbered by the nested search */
        cur_counter = prevm ? countermove[cm_pc][cm_to] : 0;
        cur_cpc = cm_pc; cur_cto = cm_to;
    }
    int best = -INF, bestmove = 0, legal = 0, orig_alpha = alpha;
    int quiets[256], nq = 0;
    for (int i = 0; i < n; i++) {
        pick(mv, sc, n, i);
        int m = mv[i];
        int iscap = board[M_TO(m)] || (M_FLAG(m) & F_EP);
        int quiet = !iscap && !M_PROMO(m);
        if (m == ex) continue;
        int ext = (m == ttmove) ? sing_ext : 0;
        if (!pv && !incheck && iscap && sc[i] < 0 && depth <= 4 && legal > 0 && best > -MATE_BOUND) {
            if (see(m) < -90 * depth) continue;
        }
        if (!make_move(m)) { unmake_move(); continue; }
        legal++;
        int givescheck = in_check(side);
        if (!pv && !incheck && quiet && !givescheck && best > -MATE_BOUND && legal > 1) {
            if (depth <= 4 && legal > (improving ? 3 + depth * depth * 2 : 2 + depth * depth)) { unmake_move(); continue; }
            if (depth <= 3 && static_eval + 100 + 120 * depth <= alpha) { unmake_move(); continue; }
        }
        int s;
        if (legal == 1) {
            s = -search(depth - 1 + ext, -beta, -alpha, ply + 1, 1);
        } else {
            int red = 0;
            if (depth >= 3 && quiet && !incheck && !givescheck) {
                red = lmr_table[depth < 64 ? depth : 63][legal < 64 ? legal : 63];
                if (pv) red--;
                if (m == killers[ply][0] || m == killers[ply][1]) red--;
                if (!improving) red++;
                red -= (history[board[M_TO(m)]][M_TO(m)] + conthist[cm_pc][cm_to][board[M_TO(m)]][M_TO(m)]) / 8000;
                if (red < 0) red = 0;
                if (red > depth - 2) red = depth - 2;
            }
            s = -search(depth - 1 + ext - red, -alpha - 1, -alpha, ply + 1, 1);
            if (s > alpha && red) s = -search(depth - 1 + ext, -alpha - 1, -alpha, ply + 1, 1);
            if (s > alpha && s < beta) s = -search(depth - 1 + ext, -beta, -alpha, ply + 1, 1);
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
                        if (prevm) countermove[cm_pc][cm_to] = m;
                        int bonus = depth * depth; if (bonus > 400) bonus = 400;
                        int pc = board[M_FROM(m)];
                        int *h = &history[pc][M_TO(m)];
                        *h += bonus * 32 - *h * bonus / 512;
                        h = &conthist[cm_pc][cm_to][pc][M_TO(m)];
                        *h += bonus * 32 - *h * bonus / 512;
                        for (int q = 0; q < nq; q++) {
                            int qm = quiets[q], qp = board[M_FROM(qm)];
                            h = &history[qp][M_TO(qm)];
                            *h -= bonus * 32 + *h * bonus / 512;
                            h = &conthist[cm_pc][cm_to][qp][M_TO(qm)];
                            *h -= bonus * 32 + *h * bonus / 512;
                        }
                    }
                    break;
                }
            }
        }
        if (quiet && nq < 256) quiets[nq++] = m;
    }
    if (!legal) return ex ? alpha : (incheck ? -MATE + ply : 0);
    if (ex) return best;
    int flag = best >= beta ? TT_LOWER : (best > orig_alpha ? TT_EXACT : TT_UPPER);
    if (e->key != hash || depth >= e->depth || flag == TT_EXACT) {
        e->key = hash; e->move = bestmove; e->score = (int16_t)score_to_tt(best, ply);
        e->depth = (int8_t)depth; e->flag = (uint8_t)flag;
    }
    return best;
}

static long long perft(int d) {
    if (d == 0) return 1;
    int mv[256], n = gen_moves(mv, 0);
    long long c = 0;
    for (int i = 0; i < n; i++) { if (make_move(mv[i])) c += perft(d - 1); unmake_move(); }
    return c;
}

static void move_str(int m, char *buf) {
    int f = M_FROM(m), t = M_TO(m);
    buf[0] = 'a' + (f & 7); buf[1] = '1' + (f >> 3);
    buf[2] = 'a' + (t & 7); buf[3] = '1' + (t >> 3);
    int pr = M_PROMO(m);
    if (pr) { buf[4] = " pnbrqk"[pr]; buf[5] = 0; } else buf[4] = 0;
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: engine move|analyze \"<fen>\" <ms>\n"); return 1; }
    int analyze = strcmp(argv[1], "analyze") == 0;
    if (strcmp(argv[1], "slidertest") == 0) {
        init_tables();
        for (int it = 0; it < 200000; it++) {
            U64 o = rand64() & rand64();
            int sq = it & 63;
            if (it & 64) o |= BIT(sq); else o &= ~BIT(sq);
            U64 r1 = ray_att(0, sq, o) | ray_att(1, sq, o) | ray_att(2, sq, o) | ray_att(3, sq, o);
            U64 b1 = ray_att(4, sq, o) | ray_att(5, sq, o) | ray_att(6, sq, o) | ray_att(7, sq, o);
            if (r1 != rook_att(sq, o)) { printf("rook mismatch sq %d\n", sq); return 1; }
            if (b1 != bishop_att(sq, o)) { printf("bishop mismatch sq %d o %llx\n", sq, (unsigned long long)o); return 1; }
        }
        printf("ok\n");
        return 0;
    }
    if (strcmp(argv[1], "eval") == 0) {
        init_tables(); init_pst(); init_zone(); parse_fen(argv[2]);
        printf("%d\n", evaluate());
        return 0;
    }
    if (strcmp(argv[1], "perft") == 0) {
        init_tables(); parse_fen(argv[2]);
        printf("%lld\n", perft(atoi(argv[3])));
        return 0;
    }
    double ms = argc >= 4 ? atof(argv[3]) : 1000;
    if (ms < 10) ms = 10;
    t_start = now_ms();
    init_tables();
    init_pst();
    init_zone();
    for (int d = 1; d < 64; d++)
        for (int m = 1; m < 64; m++) lmr_table[d][m] = (int)(0.75 + log((double)d) * log((double)m) / 2.25);
    tt = calloc(TT_SIZE, sizeof(TTE));
    if (!tt) return 1;
    parse_fen(argv[2]);

    int mv[256], n = gen_moves(mv, 0);
    int root[256], nr = 0;
    for (int i = 0; i < n; i++) {
        if (make_move(mv[i])) root[nr++] = mv[i];
        unmake_move();
    }
    if (nr == 0) { if (!analyze) printf("0000\n"); return 0; }

    t_limit = ms * 0.85 - 20;
    if (t_limit < 5) t_limit = 5;
    int scores[256], donecnt[256];
    int order[256];
    for (int i = 0; i < nr; i++) { order[i] = i; scores[i] = 0; donecnt[i] = 0; }
    /* initial order: captures first via static scoring */
    {
        int sc[256];
        score_moves(root, sc, nr, 0, 0);
        for (int i = 0; i < nr; i++)
            for (int j = i + 1; j < nr; j++)
                if (sc[order[j]] > sc[order[i]]) { int t = order[i]; order[i] = order[j]; order[j] = t; }
    }
    double full_limit = t_limit;
    t_limit = full_limit * 0.75;
    int best_score = 0, D = 0;
    /* ---- phase 1: PVS root to choose the move ---- */
    for (int depth = 1; depth < 64; depth++) {
        int i = order[0], s;
        int prev = best_score;
        make_move(root[i]);
        if (depth >= 4 && abs(prev) < MATE_BOUND) {
            int delta = 30, a = prev - delta, b = prev + delta;
            for (;;) {
                s = -search(depth - 1, -b, -a, 1, 1);
                if (stop_search) break;
                if (s <= a) { a = s - delta; delta *= 2; }
                else if (s >= b) { b = s + delta; delta *= 2; }
                else break;
                if (delta > 500) { a = -INF; b = INF; }
                if (a < -INF) a = -INF;
                if (b > INF) b = INF;
            }
        } else s = -search(depth - 1, -INF, INF, 1, 1);
        unmake_move();
        if (stop_search) break;
        int cur_best = s;
        for (int k = 1; k < nr; k++) {
            i = order[k];
            make_move(root[i]);
            s = -search(depth - 1, -cur_best - 1, -cur_best, 1, 1);
            if (!stop_search && s > cur_best) s = -search(depth - 1, -INF, -cur_best, 1, 1);
            unmake_move();
            if (stop_search) break;
            if (s > cur_best) {
                cur_best = s;
                for (int j = k; j > 0; j--) order[j] = order[j - 1];
                order[0] = i;
            }
        }
        best_score = cur_best;
        if (stop_search) break;
        D = depth;
        if (getenv("ENGINE_DEBUG")) fprintf(stderr, "p1 depth %d nodes %lld time %.0f score %d\n", depth, nodes, now_ms() - t_start, best_score);
        double el = now_ms() - t_start;
        if (el > full_limit * 0.45) break;
        if (best_score > MATE_BOUND && depth > 2 * (MATE - best_score) + 2) break;
        if (nr == 1 && depth >= 6) break;
        if (getenv("ENGINE_DEPTH") && depth >= atoi(getenv("ENGINE_DEPTH"))) break;
    }
    stop_search = 0;
    scores[order[0]] = best_score;
    if (analyze && nr > 1) {
        /* ---- phase 2: exact scores for the other moves ---- */
        int ed[256];
        t_limit = 1e18;
        for (int k = 1; k < nr; k++) {
            int i = order[k];
            make_move(root[i]);
            scores[i] = -qsearch(-INF, INF, 1);
            unmake_move();
            ed[i] = 0;
        }
        t_limit = full_limit;
        int maxd = D > 1 ? D : 1;
        for (int d2 = 1; d2 <= maxd && !stop_search; d2++) {
            for (int k = 1; k < nr; k++) {
                int i = order[k], s;
                int prev = scores[i];
                make_move(root[i]);
                if (d2 >= 4 && abs(prev) < MATE_BOUND) {
                    int delta = 35, a = prev - delta, b = prev + delta;
                    for (;;) {
                        s = -search(d2 - 1, -b, -a, 1, 1);
                        if (stop_search) break;
                        if (s <= a) { a = s - delta; delta *= 2; }
                        else if (s >= b) { b = s + delta; delta *= 2; }
                        else break;
                        if (delta > 600) { a = -INF; b = INF; }
                        if (a < -INF) a = -INF;
                        if (b > INF) b = INF;
                    }
                } else s = -search(d2 - 1, -INF, INF, 1, 1);
                unmake_move();
                if (stop_search) break;
                scores[i] = s;
                ed[i] = d2;
            }
            if (getenv("ENGINE_DEBUG") && !stop_search) fprintf(stderr, "p2 depth %d nodes %lld time %.0f\n", d2, nodes, now_ms() - t_start);
            /* reorder the others by score for the next pass */
            for (int a = 2; a < nr; a++) {
                int x = order[a], b = a - 1;
                while (b >= 1 && scores[order[b]] < scores[x]) { order[b + 1] = order[b]; b--; }
                order[b + 1] = x;
            }
        }
        for (int k = 1; k < nr; k++) {
            int i = order[k];
            if (scores[i] > best_score) scores[i] = best_score;
        }
        for (int a = 2; a < nr; a++) {
            int x = order[a], b = a - 1;
            while (b >= 1 && scores[order[b]] < scores[x]) { order[b + 1] = order[b]; b--; }
            order[b + 1] = x;
        }
    }
    char buf[8];
    if (analyze) {
        for (int k = 0; k < nr; k++) {
            int i = order[k];
            move_str(root[i], buf);
            printf("%s %d\n", buf, scores[i]);
        }
    } else {
        move_str(root[order[0]], buf);
        printf("%s\n", buf);
    }
    return 0;
}

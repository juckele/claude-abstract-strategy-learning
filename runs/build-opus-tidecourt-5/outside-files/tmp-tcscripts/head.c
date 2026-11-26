/* Tidecourt engine: bitboard move generation, alpha-beta search with exact root scores. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <math.h>

enum { EMPTY = 0, P = 1, N, B, R, Q, K };
#define BLK 8
#define COL(p) ((p) >> 3)
#define TYP(p) ((p) & 7)
#define INF 32500
#define MATE 32000
#define MAXPLY 128
#define BIT(s) (1ULL << (s))
#define CTZ(x) __builtin_ctzll(x)
#define POP(x) __builtin_popcountll(x)

static int board[64];
static uint64_t bb[16], occ[2], occall;
static int side, castle, ep, half;
static int ksq[2];
static int cnt[16];
static uint64_t hkey;
static uint64_t zp[16][64], zside, zcas[16], zep[64];

static uint64_t hist_keys[2048];
static int hist_n;

typedef struct { int cap, castle, ep, half; uint64_t key; } Undo;
static Undo ustack[2048];
static int usp;

#define M_FROM(m) ((m) & 127)
#define M_TO(m) (((m) >> 7) & 127)
#define M_PRO(m) (((m) >> 14) & 7)
#define M_FL(m) ((m) >> 17)
#define F_EP 1
#define F_CAS 2
#define F_DBL 4
#define MK(f, t, p, fl) ((f) | ((t) << 7) | ((p) << 14) | ((fl) << 17))

static const int val[7] = {0, 100, 320, 330, 500, 900, 0};

static uint64_t knight_att[64], king_att[64], pawn_att[2][64], ray[8][64];
static uint64_t file_mask[8], adj_files[8], passed_mask[2][64];
static const int ray_dr[8] = {1, -1, 0, 0, 1, 1, -1, -1};
static const int ray_df[8] = {0, 0, 1, -1, 1, -1, 1, -1};
static const int ray_pos[8] = {1, 0, 1, 0, 1, 1, 0, 0};

static uint64_t rng_state = 0x9E3779B97F4A7C15ULL;
static uint64_t rnd64(void) {
    uint64_t z = (rng_state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

static void init_tables(void) {
    for (int p = 0; p < 16; p++) for (int s = 0; s < 64; s++) zp[p][s] = rnd64();
    zside = rnd64();
    for (int i = 0; i < 16; i++) zcas[i] = rnd64();
    for (int i = 0; i < 64; i++) zep[i] = rnd64();
    static const int nd[8][2] = {{1, 2}, {2, 1}, {-1, 2}, {-2, 1}, {1, -2}, {2, -1}, {-1, -2}, {-2, -1}};
    for (int s = 0; s < 64; s++) {
        int r = s >> 3, f = s & 7;
        for (int i = 0; i < 8; i++) {
            int rr = r + nd[i][0], ff = f + nd[i][1];
            if (rr >= 0 && rr < 8 && ff >= 0 && ff < 8) knight_att[s] |= BIT(rr * 8 + ff);
            rr = r + ray_dr[i]; ff = f + ray_df[i];
            if (rr >= 0 && rr < 8 && ff >= 0 && ff < 8) king_att[s] |= BIT(rr * 8 + ff);
            uint64_t m = 0;
            rr = r + ray_dr[i]; ff = f + ray_df[i];
            while (rr >= 0 && rr < 8 && ff >= 0 && ff < 8) { m |= BIT(rr * 8 + ff); rr += ray_dr[i]; ff += ray_df[i]; }
            ray[i][s] = m;
        }
        if (r < 7) { if (f > 0) pawn_att[0][s] |= BIT(s + 7); if (f < 7) pawn_att[0][s] |= BIT(s + 9); }
        if (r > 0) { if (f > 0) pawn_att[1][s] |= BIT(s - 9); if (f < 7) pawn_att[1][s] |= BIT(s - 7); }
    }
    for (int f = 0; f < 8; f++) {
        file_mask[f] = 0x0101010101010101ULL << f;
    }
    for (int f = 0; f < 8; f++) {
        adj_files[f] = (f > 0 ? file_mask[f - 1] : 0) | (f < 7 ? file_mask[f + 1] : 0);
    }
    for (int s = 0; s < 64; s++) {
        int r = s >> 3, f = s & 7;
        uint64_t span = file_mask[f] | adj_files[f];
        uint64_t up = 0, down = 0;
        for (int rr = r + 1; rr < 8; rr++) up |= 0xFFULL << (rr * 8);
        for (int rr = r - 1; rr >= 0; rr--) down |= 0xFFULL << (rr * 8);
        passed_mask[0][s] = span & up;
        passed_mask[1][s] = span & down;
    }
}

static inline uint64_t ray_att(int d, int s, uint64_t o) {
    uint64_t a = ray[d][s], b = a & o;
    if (b) {
        int f = ray_pos[d] ? CTZ(b) : 63 - __builtin_clzll(b);
        a ^= ray[d][f];
    }
    return a;
}
static inline uint64_t rook_att(int s, uint64_t o) {
    return ray_att(0, s, o) | ray_att(1, s, o) | ray_att(2, s, o) | ray_att(3, s, o);
}
static inline uint64_t bishop_att(int s, uint64_t o) {
    return ray_att(4, s, o) | ray_att(5, s, o) | ray_att(6, s, o) | ray_att(7, s, o);
}

static uint64_t compute_key(void) {
    uint64_t k = 0;
    for (int s = 0; s < 64; s++) if (board[s]) k ^= zp[board[s]][s];
    if (side) k ^= zside;
    k ^= zcas[castle];
    if (ep >= 0) k ^= zep[ep];
    return k;
}

static inline void put(int p, int s) { board[s] = p; bb[p] |= BIT(s); occ[COL(p)] |= BIT(s); occall |= BIT(s); }
static inline void del(int p, int s) { board[s] = 0; bb[p] &= ~BIT(s); occ[COL(p)] &= ~BIT(s); occall &= ~BIT(s); }

static int attacked(int s, int by) {
    int c = by ? BLK : 0;
    if (pawn_att[by ^ 1][s] & bb[P | c]) return 1;
    if (knight_att[s] & bb[N | c]) return 1;
    if (king_att[s] & bb[K | c]) return 1;
    uint64_t bq = bb[B | c] | bb[Q | c], rq = bb[R | c] | bb[Q | c];
    if (bq && (bishop_att(s, occall) & bq)) return 1;
    if (rq && (rook_att(s, occall) & rq)) return 1;
    return 0;
}

static inline int in_check(int s) { return attacked(ksq[s], s ^ 1); }

static int gen(int *mv, int caps_only) {
    int n = 0;
    int us = side, c = us ? BLK : 0;
    uint64_t them = occ[us ^ 1];
    uint64_t tgt = caps_only ? them : ~occ[us];
    /* pawns */
    uint64_t pw = bb[P | c];
    int dir = us ? -8 : 8, startrow = us ? 6 : 1, promrow = us ? 0 : 7;
    while (pw) {
        int s = CTZ(pw); pw &= pw - 1;
        int to = s + dir;
        if (!board[to]) {
            if ((to >> 3) == promrow) {
                mv[n++] = MK(s, to, Q, 0);
                if (!caps_only) { mv[n++] = MK(s, to, R, 0); mv[n++] = MK(s, to, B, 0); mv[n++] = MK(s, to, N, 0); }
            } else if (!caps_only) {
                mv[n++] = MK(s, to, 0, 0);
                if ((s >> 3) == startrow && !board[to + dir]) mv[n++] = MK(s, to + dir, 0, F_DBL);
            }
        }
        uint64_t a = pawn_att[us][s] & them;
        while (a) {
            int tc = CTZ(a); a &= a - 1;
            if ((tc >> 3) == promrow) {
                mv[n++] = MK(s, tc, Q, 0); mv[n++] = MK(s, tc, R, 0);
                mv[n++] = MK(s, tc, B, 0); mv[n++] = MK(s, tc, N, 0);
            } else mv[n++] = MK(s, tc, 0, 0);
        }
        if (ep >= 0 && (pawn_att[us][s] & BIT(ep))) mv[n++] = MK(s, ep, 0, F_EP);
    }
    uint64_t x = bb[N | c];
    while (x) { int s = CTZ(x); x &= x - 1; uint64_t a = knight_att[s] & tgt; while (a) { int t = CTZ(a); a &= a - 1; mv[n++] = MK(s, t, 0, 0); } }
    x = bb[B | c] | bb[Q | c];
    while (x) { int s = CTZ(x); x &= x - 1; uint64_t a = bishop_att(s, occall) & tgt; while (a) { int t = CTZ(a); a &= a - 1; mv[n++] = MK(s, t, 0, 0); } }
    x = bb[R | c] | bb[Q | c];
    while (x) { int s = CTZ(x); x &= x - 1; uint64_t a = rook_att(s, occall) & tgt; while (a) { int t = CTZ(a); a &= a - 1; mv[n++] = MK(s, t, 0, 0); } }
    {
        int s = ksq[us];
        uint64_t a = king_att[s] & tgt;
        while (a) { int t = CTZ(a); a &= a - 1; mv[n++] = MK(s, t, 0, 0); }
    }
    if (!caps_only) {
        int base = us ? 56 : 0;
        int kb = us ? 8 : 2, qb = us ? 4 : 1;
        if ((castle & kb) && board[base + 4] == (K | c) && board[base + 7] == (R | c) &&
            !board[base + 5] && !board[base + 6] &&
            !attacked(base + 4, us ^ 1) && !attacked(base + 5, us ^ 1) && !attacked(base + 6, us ^ 1))
            mv[n++] = MK(base + 4, base + 6, 0, F_CAS);
        if ((castle & qb) && board[base + 4] == (K | c) && board[base + 0] == (R | c) &&
            !board[base + 1] && !board[base + 2] && !board[base + 3] &&
            !attacked(base + 4, us ^ 1) && !attacked(base + 3, us ^ 1) && !attacked(base + 2, us ^ 1))
            mv[n++] = MK(base + 4, base + 2, 0, F_CAS);
    }
    return n;
}

static int cas_mask[64];

static void make(int m) {
    int from = M_FROM(m), to = M_TO(m), pro = M_PRO(m), fl = M_FL(m);
    Undo *u = &ustack[usp++];
    u->castle = castle; u->ep = ep; u->half = half; u->key = hkey;
    hist_keys[hist_n++] = hkey;
    int p = board[from];
    int cap = board[to];
    int c = side ? BLK : 0;
    if (ep >= 0) hkey ^= zep[ep];
    if (fl & F_EP) {
        int cs = to + (side ? 8 : -8);
        cap = board[cs];
        del(cap, cs);
        hkey ^= zp[cap][cs];
        cnt[cap]--;
    } else if (cap) {
        del(cap, to);
        hkey ^= zp[cap][to];
        cnt[cap]--;
    }
    u->cap = cap;
    del(p, from); hkey ^= zp[p][from];
    int np = pro ? (pro | c) : p;
    put(np, to); hkey ^= zp[np][to];
    if (pro) { cnt[p]--; cnt[np]++; }
    if (TYP(p) == K) ksq[side] = to;
    if (fl & F_CAS) {
        int rf, rt;
        if (to > from) { rf = from + 3; rt = from + 1; } else { rf = from - 4; rt = from - 1; }
        int r = board[rf];
        del(r, rf); put(r, rt);
        hkey ^= zp[r][rf] ^ zp[r][rt];
    }
    hkey ^= zcas[castle];
    castle &= cas_mask[from] & cas_mask[to];
    hkey ^= zcas[castle];
    ep = -1;
    if (fl & F_DBL) { ep = (from + to) / 2; hkey ^= zep[ep]; }
    half = (TYP(p) == P || cap) ? 0 : half + 1;
    side ^= 1; hkey ^= zside;
}

static void unmake(int m) {
    int from = M_FROM(m), to = M_TO(m), pro = M_PRO(m), fl = M_FL(m);
    Undo *u = &ustack[--usp];
    hist_n--;
    side ^= 1;
    int p = board[to];
    del(p, to);
    if (pro) { cnt[p]--; p = P | (side ? BLK : 0); cnt[p]++; }
    put(p, from);
    if (u->cap) {
        cnt[u->cap]++;
        if (fl & F_EP) put(u->cap, to + (side ? 8 : -8));
        else put(u->cap, to);
    }
    if (TYP(p) == K) ksq[side] = from;
    if (fl & F_CAS) {
        int rf, rt;
        if (to > from) { rf = from + 3; rt = from + 1; } else { rf = from - 4; rt = from - 1; }
        int r = board[rt];
        del(r, rt); put(r, rf);
    }
    castle = u->castle; ep = u->ep; half = u->half; hkey = u->key;
}

static void make_null(void) {
    Undo *u = &ustack[usp++];
    u->castle = castle; u->ep = ep; u->half = half; u->key = hkey; u->cap = 0;
    hist_keys[hist_n++] = hkey;
    if (ep >= 0) hkey ^= zep[ep];
    ep = -1; half++;
    side ^= 1; hkey ^= zside;
}
static void unmake_null(void) {
    Undo *u = &ustack[--usp];
    hist_n--;
    side ^= 1;
    castle = u->castle; ep = u->ep; half = u->half; hkey = u->key;
}

/* ---------------- evaluation ---------------- */
static const int pst_p[64] = {
    0, 0, 0, 0, 0, 0, 0, 0, 50, 50, 50, 50, 50, 50, 50, 50, 10, 10, 20, 30, 30, 20, 10, 10,
    5, 5, 10, 25, 25, 10, 5, 5, 0, 0, 0, 20, 20, 0, 0, 0, 5, -5, -10, 0, 0, -10, -5, 5,
    5, 10, 10, -20, -20, 10, 10, 5, 0, 0, 0, 0, 0, 0, 0, 0};
static const int pst_n[64] = {
    -50, -40, -30, -30, -30, -30, -40, -50, -40, -20, 0, 0, 0, 0, -20, -40,
    -30, 0, 10, 15, 15, 10, 0, -30, -30, 5, 15, 20, 20, 15, 5, -30,
    -30, 0, 15, 20, 20, 15, 0, -30, -30, 5, 10, 15, 15, 10, 5, -30,
    -40, -20, 0, 5, 5, 0, -20, -40, -50, -40, -30, -30, -30, -30, -40, -50};
static const int pst_b[64] = {
    -20, -10, -10, -10, -10, -10, -10, -20, -10, 0, 0, 0, 0, 0, 0, -10,
    -10, 0, 5, 10, 10, 5, 0, -10, -10, 5, 5, 10, 10, 5, 5, -10,
    -10, 0, 10, 10, 10, 10, 0, -10, -10, 10, 10, 10, 10, 10, 10, -10,
    -10, 5, 0, 0, 0, 0, 5, -10, -20, -10, -10, -10, -10, -10, -10, -20};
static const int pst_r[64] = {
    0, 0, 0, 0, 0, 0, 0, 0, 5, 10, 10, 10, 10, 10, 10, 5, -5, 0, 0, 0, 0, 0, 0, -5,
    -5, 0, 0, 0, 0, 0, 0, -5, -5, 0, 0, 0, 0, 0, 0, -5, -5, 0, 0, 0, 0, 0, 0, -5,
    -5, 0, 0, 0, 0, 0, 0, -5, 0, 0, 0, 5, 5, 0, 0, 0};
static const int pst_q[64] = {
    -20, -10, -10, -5, -5, -10, -10, -20, -10, 0, 0, 0, 0, 0, 0, -10,
    -10, 0, 5, 5, 5, 5, 0, -10, -5, 0, 5, 5, 5, 5, 0, -5,
    0, 0, 5, 5, 5, 5, 0, -5, -10, 5, 5, 5, 5, 5, 0, -10,
    -10, 0, 5, 0, 0, 0, 0, -10, -20, -10, -10, -5, -5, -10, -10, -20};
static const int pst_kmg[64] = {
    -30, -40, -40, -50, -50, -40, -40, -30, -30, -40, -40, -50, -50, -40, -40, -30,
    -30, -40, -40, -50, -50, -40, -40, -30, -30, -40, -40, -50, -50, -40, -40, -30,
    -20, -30, -30, -40, -40, -30, -30, -20, -10, -20, -20, -20, -20, -20, -20, -10,
    20, 20, 0, 0, 0, 0, 20, 20, 20, 30, 10, 0, 0, 10, 30, 20};
static const int pst_keg[64] = {
    -50, -40, -30, -20, -20, -30, -40, -50, -30, -20, -10, 0, 0, -10, -20, -30,
    -30, -10, 20, 30, 30, 20, -10, -30, -30, -10, 30, 40, 40, 30, -10, -30,
    -30, -10, 30, 40, 40, 30, -10, -30, -30, -10, 20, 30, 30, 20, -10, -30,
    -30, -30, 0, 0, 0, 0, -30, -30, -50, -30, -30, -30, -30, -30, -30, -50};
static const int passed_mg[8] = {0, 5, 10, 15, 30, 50, 80, 0};
static const int passed_eg[8] = {0, 10, 20, 35, 60, 100, 150, 0};
static const int egval[7] = {0, 120, 300, 320, 520, 930, 0};

static inline int cheb(int a, int b) {
    int df = abs((a & 7) - (b & 7)), dr = abs((a >> 3) - (b >> 3));
    return df > dr ? df : dr;
}

static int evaluate_full(void);
#define EC_SIZE (1u << 20)
static uint64_t ec_key[EC_SIZE];
static int ec_val[EC_SIZE];
static int evaluate(void) {
    uint32_t i = (uint32_t)(hkey >> 40) & (EC_SIZE - 1);
    if (ec_key[i] == hkey) return ec_val[i];
    int v = evaluate_full();
    ec_key[i] = hkey; ec_val[i] = v;
    return v;
}

static int evaluate_full(void) {
    int mg[2] = {0, 0}, eg[2] = {0, 0};
    int npm[2], pawns[2];
    int katt_units[2] = {0, 0}, katt_n[2] = {0, 0};
    static const int kw[7] = {0, 0, 2, 2, 3, 5, 0};
    for (int c = 0; c < 2; c++) {
        int cc = c ? BLK : 0;
        npm[c] = 320 * cnt[N | cc] + 330 * cnt[B | cc] + 500 * cnt[R | cc] + 900 * cnt[Q | cc];
        pawns[c] = cnt[P | cc];
    }
    int phase = cnt[N] + cnt[N | BLK] + cnt[B] + cnt[B | BLK] + 2 * (cnt[R] + cnt[R | BLK]) + 4 * (cnt[Q] + cnt[Q | BLK]);
    /* insufficient material */
    if (!pawns[0] && !pawns[1] && !cnt[R] && !cnt[R | BLK] && !cnt[Q] && !cnt[Q | BLK] &&
        cnt[N] + cnt[B] <= 1 && cnt[N | BLK] + cnt[B | BLK] <= 1) return 0;
    for (int c = 0; c < 2; c++) {
        int cc = c ? BLK : 0, oc = c ? 0 : BLK;
        uint64_t own = occ[c];
        uint64_t mypawns = bb[P | cc], opawns = bb[P | oc];
        int ek = ksq[c ^ 1];
        uint64_t zone = king_att[ek] | BIT(ek);
        uint64_t x = mypawns;
        while (x) {
            int s = CTZ(x); x &= x - 1;
            int f = s & 7, r = s >> 3;
            int idx = c == 0 ? (7 - r) * 8 + f : r * 8 + f;
            int rel = c == 0 ? r : 7 - r;
            mg[c] += val[P] + pst_p[idx]; eg[c] += egval[P] + rel * 4;
            if (!(passed_mask[c][s] & opawns)) {
                mg[c] += passed_mg[rel]; eg[c] += passed_eg[rel];
                int front = s + (c ? -8 : 8);
                if (board[front]) eg[c] -= passed_eg[rel] / 3;
                if (rel >= 3) eg[c] += (rel - 2) * (5 * cheb(ksq[c ^ 1], front) - 2 * cheb(ksq[c], front));
            }
            if (POP(mypawns & file_mask[f]) > 1) { mg[c] -= 8; eg[c] -= 15; }
            if (!(mypawns & adj_files[f])) { mg[c] -= 12; eg[c] -= 15; }
        }
        x = bb[N | cc];
        while (x) {
            int s = CTZ(x); x &= x - 1;
            int f = s & 7, r = s >> 3, idx = c == 0 ? (7 - r) * 8 + f : r * 8 + f;
            uint64_t a = knight_att[s];
            int m = POP(a & ~own);
            mg[c] += val[N] + pst_n[idx] + 4 * (m - 4); eg[c] += egval[N] + pst_n[idx] + 4 * (m - 4);
            if (a & zone) { katt_n[c]++; katt_units[c] += kw[N] * POP(a & zone); }
        }
        x = bb[B | cc];
        while (x) {
            int s = CTZ(x); x &= x - 1;
            int f = s & 7, r = s >> 3, idx = c == 0 ? (7 - r) * 8 + f : r * 8 + f;
            uint64_t a = bishop_att(s, occall);
            int m = POP(a & ~own);
            mg[c] += val[B] + pst_b[idx] + 5 * (m - 6); eg[c] += egval[B] + pst_b[idx] + 5 * (m - 6);
            if (a & zone) { katt_n[c]++; katt_units[c] += kw[B] * POP(a & zone); }
        }
        x = bb[R | cc];
        while (x) {
            int s = CTZ(x); x &= x - 1;
            int f = s & 7, r = s >> 3, idx = c == 0 ? (7 - r) * 8 + f : r * 8 + f;
            uint64_t a = rook_att(s, occall);
            int m = POP(a & ~own);
            mg[c] += val[R] + pst_r[idx] + 2 * (m - 7); eg[c] += egval[R] + 4 * (m - 7);
            if (!(mypawns & file_mask[f])) {
                if (!(opawns & file_mask[f])) { mg[c] += 20; eg[c] += 10; }
                else { mg[c] += 10; eg[c] += 5; }
            }
            if (a & zone) { katt_n[c]++; katt_units[c] += kw[R] * POP(a & zone); }
        }
        x = bb[Q | cc];
        while (x) {
            int s = CTZ(x); x &= x - 1;
            int f = s & 7, r = s >> 3, idx = c == 0 ? (7 - r) * 8 + f : r * 8 + f;
            uint64_t a = rook_att(s, occall) | bishop_att(s, occall);
            int m = POP(a & ~own);
            mg[c] += val[Q] + pst_q[idx] + (m - 14); eg[c] += egval[Q] + pst_q[idx] + 2 * (m - 14);
            if (a & zone) { katt_n[c]++; katt_units[c] += kw[Q] * POP(a & zone); }
        }
        {
            int s = ksq[c], f = s & 7, r = s >> 3, idx = c == 0 ? (7 - r) * 8 + f : r * 8 + f;
            int rel = c == 0 ? r : 7 - r;
            mg[c] += pst_kmg[idx]; eg[c] += pst_keg[idx];
            if (rel <= 1) {
                int r1 = r + (c ? -1 : 1), r2 = r1 + (c ? -1 : 1);
                int sh = 0;
                for (int ff = f - 1; ff <= f + 1; ff++) {
                    if (ff < 0 || ff > 7) continue;
                    if (mypawns & BIT(r1 * 8 + ff)) sh += 12;
                    else if (r2 >= 0 && r2 < 8 && (mypawns & BIT(r2 * 8 + ff))) sh += 6;
                    else sh -= 8;
                    if (!(mypawns & file_mask[ff])) sh -= 10;
                }
                mg[c] += sh;
            }
        }
    }
    for (int c = 0; c < 2; c++) {
        if (cnt[B | (c ? BLK : 0)] >= 2) { mg[c] += 30; eg[c] += 50; }
        if (katt_n[c] >= 2) {
            int u = katt_units[c];
            int b = u * u / 3;
            if (b > 450) b = 450;
            if (!cnt[Q | (c ? BLK : 0)]) b /= 2;
            mg[c] += b;
        }
    }
    if (phase > 24) phase = 24;
    int mgs = mg[0] - mg[1], egs = eg[0] - eg[1];
    /* mop-up: drive lone king into corner */
    int strong = egs > 0 ? 0 : 1;
    int weak = strong ^ 1;
    if (!pawns[weak] && npm[weak] <= 330 && npm[strong] >= npm[weak] + 400) {
        int wk = ksq[weak], sk = ksq[strong];
        int wf = wk & 7, wr = wk >> 3, sf = sk & 7, sr = sk >> 3;
        int cd = (wf < 4 ? 3 - wf : wf - 4) + (wr < 4 ? 3 - wr : wr - 4);
        int kd = abs(wf - sf) + abs(wr - sr);
        int bonus = 15 * cd + 8 * (14 - kd) + 200;
        egs += strong == 0 ? bonus : -bonus;
    }
    int sc = (mgs * phase + egs * (24 - phase)) / 24;
    int up = sc > 0 ? 0 : 1;
    if (!pawns[up] && npm[up] - npm[up ^ 1] < 400 && !(npm[up ^ 1] == 0 && npm[up] >= 500)) sc /= 4;
    sc += side == 0 ? 10 : -10;
    return side == 0 ? sc : -sc;
}

/* SEE with x-rays via occupancy */
static int lva(int to, int by, uint64_t o, int *pt) {
    int c = by ? BLK : 0;
    uint64_t a;
    if ((a = pawn_att[by ^ 1][to] & bb[P | c] & o)) { *pt = P; return CTZ(a); }
    if ((a = knight_att[to] & bb[N | c] & o)) { *pt = N; return CTZ(a); }
    uint64_t ba = bishop_att(to, o);
    if ((a = ba & bb[B | c] & o)) { *pt = B; return CTZ(a); }
    uint64_t ra = rook_att(to, o);
    if ((a = ra & bb[R | c] & o)) { *pt = R; return CTZ(a); }
    if ((a = (ba | ra) & bb[Q | c] & o)) { *pt = Q; return CTZ(a); }
    if ((a = king_att[to] & bb[K | c] & o)) { *pt = K; return CTZ(a); }
    return -1;
}
static const int seev[7] = {0, 100, 320, 330, 500, 900, 20000};
static int see(int m) {
    int from = M_FROM(m), to = M_TO(m);
    int gain[40], d = 0;
    int us = COL(board[from]);
    uint64_t o = occall;
    gain[0] = (M_FL(m) & F_EP) ? 100 : seev[TYP(board[to])];
    int occv = M_PRO(m) ? seev[M_PRO(m)] : seev[TYP(board[from])];
    if (M_PRO(m)) gain[0] += seev[M_PRO(m)] - 100;
    o &= ~BIT(from);
    if (M_FL(m) & F_EP) o &= ~BIT(to + (us ? 8 : -8));
    int col = us ^ 1;
    while (d < 38) {
        int pt;
        int s = lva(to, col, o, &pt);
        if (s < 0) break;
        d++;
        gain[d] = occv - gain[d - 1];
        occv = seev[pt];
        o &= ~BIT(s);
        col ^= 1;
    }
    while (d > 0) { if (-gain[d] < gain[d - 1]) gain[d - 1] = -gain[d]; d--; }
    return gain[0];
}


/* Tidecourt engine: bitboard move generation, alpha-beta search with exact root scores. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <math.h>
#define CM 1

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

typedef struct { int cap, castle, ep, half, move; uint64_t key; } Undo;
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
    u->castle = castle; u->ep = ep; u->half = half; u->key = hkey; u->move = m;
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
    u->castle = castle; u->ep = ep; u->half = half; u->key = hkey; u->cap = 0; u->move = 0;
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
#define EC_SIZE (1u << 18)
static uint64_t ec_key[EC_SIZE];
static int ec_val[EC_SIZE];
static int evaluate(void) {
    uint32_t i = (uint32_t)(hkey >> 40) & (EC_SIZE - 1);
    int v;
    if (ec_key[i] == hkey) v = ec_val[i];
    else { v = evaluate_full(); ec_key[i] = hkey; ec_val[i] = v; }
    if (half > 8) v = v * (208 - half) / 200;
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
#ifdef EV2
                if (pawn_att[c ^ 1][s] & mypawns) { mg[c] += 5 * rel; eg[c] += 8 * rel; }
#endif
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
#ifdef EV2
            {
                int rel = c == 0 ? r : 7 - r;
                if (rel >= 3 && rel <= 5 && (pawn_att[c ^ 1][s] & mypawns) && !(passed_mask[c][s] & adj_files[f] & opawns)) mg[c] += 20;
            }
#endif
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
#ifdef EV2
            if ((c == 0 ? r : 7 - r) == 6) { mg[c] += 15; eg[c] += 25; }
#endif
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

/* ---------------- search ---------------- */
typedef struct { uint64_t key; int32_t move; int16_t score; uint8_t depth, flag; } TTE;
#define TT_BITS 20
#define TT_SIZE (1u << TT_BITS)
static TTE *tt;
enum { TT_EXACT = 1, TT_LOWER = 2, TT_UPPER = 3 };

static int killers[MAXPLY][2];
#ifndef CONTEMPT
#define CONTEMPT 0
#endif
static int root_side;
#define DRAWV (side == root_side ? -CONTEMPT : CONTEMPT)
static int lmr_tab[64][64];
#ifdef CM
static int countermove[16][64];
#endif
static int history[16][128];
static long long nodes;
static int stopped;
static double t_start, t_hard;

static double now_ms(void) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static void check_time(void) {
    if ((nodes & 1023) == 0 && now_ms() > t_hard) stopped = 1;
}

static int is_rep(void) {
    int lim = hist_n - half;
    if (lim < 0) lim = 0;
    for (int i = hist_n - 2; i >= lim; i -= 2)
        if (hist_keys[i] == hkey) return 1;
    return 0;
}

static int insufficient(void) {
    if (cnt[P] || cnt[P|BLK] || cnt[R] || cnt[R|BLK] || cnt[Q] || cnt[Q|BLK]) return 0;
    return cnt[N] + cnt[B] + cnt[N|BLK] + cnt[B|BLK] <= 1;
}
static int score_move(int m, int ttm, int ply) {
    if (m == ttm) return 2000000000;
    int to = M_TO(m), cap = board[to];
    if (M_FL(m) & F_EP) cap = P;
    if (cap || M_PRO(m)) {
        int base = val[TYP(cap)] * 16 + (M_PRO(m) == Q ? 800 * 16 : 0) - TYP(board[M_FROM(m)]);
        if (val[TYP(cap)] < val[TYP(board[M_FROM(m)])] && !M_PRO(m) && see(m) < 0) return 100000 + base;
        return 1000000 + base;
    }
    if (m == killers[ply][0]) return 900000;
    if (m == killers[ply][1]) return 800000;
#ifdef CM
    if (usp > 0 && ustack[usp - 1].move) {
        int pm = ustack[usp - 1].move;
        if (countermove[board[M_TO(pm)]][M_TO(pm)] == m) return 700000;
    }
#endif
    return history[board[M_FROM(m)]][to];
}

static int pick(int *mv, int *sc, int n, int i) {
    int b = i;
    for (int j = i + 1; j < n; j++) if (sc[j] > sc[b]) b = j;
    int t = mv[i]; mv[i] = mv[b]; mv[b] = t;
    t = sc[i]; sc[i] = sc[b]; sc[b] = t;
    return mv[i];
}

#ifndef RFPM
#define RFPM 85
#endif
#ifndef LMPB
#define LMPB 4
#endif
#ifndef LMPM
#define LMPM 2
#endif
static int qsearch(int alpha, int beta, int ply) {
    nodes++;
    check_time();
    if (stopped) return 0;
#ifdef QTT
    if (beta - alpha == 1) {
        TTE *e = &tt[hkey & (TT_SIZE - 1)];
        if (e->key == hkey) {
            int s = e->score;
            if (s > MATE - 1000) s -= ply;
            else if (s < -MATE + 1000) s += ply;
            if (e->flag == TT_EXACT || (e->flag == TT_LOWER && s >= beta) || (e->flag == TT_UPPER && s <= alpha)) return s;
        }
    }
#endif
    int chk = in_check(side);
    int best = -INF;
    if (ply >= MAXPLY - 1) return evaluate();
    if (!chk) {
        int sp = evaluate();
        if (sp >= beta) return sp;
        if (sp > alpha) alpha = sp;
        best = sp;
    }
    int mv[256], sc[256];
    int n = gen(mv, !chk);
    for (int i = 0; i < n; i++) sc[i] = score_move(mv[i], 0, ply);
    int legal = 0;
    for (int i = 0; i < n; i++) {
        int m = pick(mv, sc, n, i);
        if (!chk && best > -INF) {
            int cap = board[M_TO(m)];
            int gain = val[TYP(cap)] + (M_FL(m) & F_EP ? 100 : 0) + (M_PRO(m) ? 800 : 0);
            if (best + gain + 200 < alpha) continue;
            if (sc[i] < 1000000) continue; /* losing capture by SEE */
        }
        make(m);
        if (in_check(side ^ 1)) { unmake(m); continue; }
        legal++;
        int s = -qsearch(-beta, -alpha, ply + 1);
        unmake(m);
        if (stopped) return 0;
        if (s > best) {
            best = s;
            if (s > alpha) { alpha = s; if (s >= beta) break; }
        }
    }
    if (chk && !legal) return -MATE + ply;
    return best;
}

static int has_pieces(int s) {
    int c = s ? BLK : 0;
    return cnt[N|c] + cnt[B|c] + cnt[R|c] + cnt[Q|c] > 0;
}
static int search(int depth, int alpha, int beta, int ply, int nullok) {
    int pv = beta - alpha > 1;
    if (ply > 0) {
        if (half >= 100 || is_rep() || insufficient()) return DRAWV;
    }
    if (ply >= MAXPLY - 2) return evaluate();
    int chk = in_check(side);
    if (chk) depth++;
    if (depth <= 0) return qsearch(alpha, beta, ply);
    nodes++;
    check_time();
    if (stopped) return 0;

    TTE *e = &tt[hkey & (TT_SIZE - 1)];
    int ttm = 0;
    if (e->key == hkey) {
        ttm = e->move;
        if (!pv && e->depth >= depth) {
            int s = e->score;
            if (s > MATE - 1000) s -= ply;
            else if (s < -MATE + 1000) s += ply;
            if (e->flag == TT_EXACT) return s;
            if (e->flag == TT_LOWER && s >= beta) return s;
            if (e->flag == TT_UPPER && s <= alpha) return s;
        }
    }
    int ev = chk ? -INF : evaluate();
    if (!pv && !chk) {
        if (depth <= 6 && ev - RFPM * depth >= beta && abs(beta) < MATE - 1000) return ev;
        if (nullok && depth >= 3 && ev >= beta && has_pieces(side)) {
            int r = 3 + depth / 6;
            make_null();
            int s = -search(depth - 1 - r, -beta, -beta + 1, ply + 1, 0);
            unmake_null();
            if (stopped) return 0;
            if (s >= beta) return s > MATE - 1000 ? beta : s;
        }
    }
    if (pv && !ttm && depth >= 4) { /* internal iterative deepening */
        search(depth - 2, alpha, beta, ply, 0);
        if (e->key == hkey) ttm = e->move;
    }
    int mv[256], sc[256];
    int n = gen(mv, 0);
    for (int i = 0; i < n; i++) sc[i] = score_move(mv[i], ttm, ply);
    int best = -INF, bestm = 0, legal = 0, oalpha = alpha;
    for (int i = 0; i < n; i++) {
        int m = pick(mv, sc, n, i);
        int quiet = !board[M_TO(m)] && !M_PRO(m) && !(M_FL(m) & F_EP);
        make(m);
        if (in_check(side ^ 1)) { unmake(m); continue; }
        legal++;
        int gives = in_check(side);
        /* futility / late move pruning */
        if (!pv && !chk && !gives && quiet && legal > 1 && best > -MATE + 1000) {
            if (depth <= 3 && ev + 100 + 120 * depth <= alpha) { unmake(m); continue; }
            if (depth <= 4 && legal > LMPB + depth * depth * LMPM) { unmake(m); continue; }
        }
        int s;
        if (legal == 1) s = -search(depth - 1, -beta, -alpha, ply + 1, 1);
        else {
            int red = 0;
            if (depth >= 3 && quiet && !chk && !gives && legal > 3) {
                red = lmr_tab[depth < 64 ? depth : 63][legal < 64 ? legal : 63];
                if (pv) red--;
                if (m == killers[ply][0] || m == killers[ply][1]) red--;
                if (red < 0) red = 0;
                if (red > depth - 2) red = depth - 2;
            }
            s = -search(depth - 1 - red, -alpha - 1, -alpha, ply + 1, 1);
            if (s > alpha && red) s = -search(depth - 1, -alpha - 1, -alpha, ply + 1, 1);
            if (s > alpha && s < beta) s = -search(depth - 1, -beta, -alpha, ply + 1, 1);
        }
        unmake(m);
        if (stopped) return 0;
        if (s > best) {
            best = s; bestm = m;
            if (s > alpha) {
                alpha = s;
                if (s >= beta) {
                    if (quiet) {
                        if (killers[ply][0] != m) { killers[ply][1] = killers[ply][0]; killers[ply][0] = m; }
#ifdef CM
                        if (usp > 0 && ustack[usp - 1].move) {
                            int pm = ustack[usp - 1].move;
                            countermove[board[M_TO(pm)]][M_TO(pm)] = m;
                        }
#endif
                        int *h = &history[board[M_FROM(m)]][M_TO(m)];
                        *h += depth * depth;
                        if (*h > 400000) for (int a = 0; a < 16; a++) for (int b = 0; b < 128; b++) history[a][b] /= 2;
                    }
                    break;
                }
            }
        }
    }
    if (!legal) return chk ? -MATE + ply : DRAWV;
    int flag = best >= beta ? TT_LOWER : (best > oalpha ? TT_EXACT : TT_UPPER);
    int ss = best;
    if (ss > MATE - 1000) ss += ply;
    else if (ss < -MATE + 1000) ss -= ply;
    if (e->key != hkey || depth >= e->depth || flag == TT_EXACT) {
        e->key = hkey; e->move = bestm; e->score = (int16_t)ss; e->depth = (uint8_t)depth; e->flag = (uint8_t)flag;
    }
    return best;
}

/* ---------------- root ---------------- */
static int root_mv[256], root_sc[256], root_n, g_depth;

static int legal_moves(int *out) {
    int mv[256];
    int n = gen(mv, 0), k = 0;
    for (int i = 0; i < n; i++) {
        make(mv[i]);
        if (!in_check(side ^ 1)) out[k++] = mv[i];
        unmake(mv[i]);
    }
    return k;
}

static void sort_root(int *mv, int *sc, int n) {
    for (int i = 1; i < n; i++) {
        int m = mv[i], s = sc[i], j = i - 1;
        while (j >= 0 && sc[j] < s) { mv[j + 1] = mv[j]; sc[j + 1] = sc[j]; j--; }
        mv[j + 1] = m; sc[j + 1] = s;
    }
}

static int root_search_move(int m, int depth, int prev) {
    make(m);
    int s;
    if (prev > -INF && depth > 2 && abs(prev) < MATE - 1000) {
        int w = 40;
        int lo = prev - w, hi = prev + w;
        for (;;) {
            s = -search(depth - 1, -hi, -lo, 1, 1);
            if (stopped) break;
            if (s <= lo) { w *= 3; lo = s - w; if (w > 1500) lo = -INF; }
            else if (s >= hi) { w *= 3; hi = s + w; if (w > 1500) hi = INF; }
            else break;
        }
    } else s = -search(depth - 1, -INF, INF, 1, 1);
    unmake(m);
    return s;
}

static int root_best_score;

/* PVS root: exact score for best move only. Returns completed depth. */
#ifndef MOVE_TF
#define MOVE_TF 2.2
#endif
static double tfac = 2.2;
static int think_pvs(double budget_ms) {
    t_hard = t_start + budget_ms * 0.86 - 25;
    double last_t = now_ms();
    int mvw[256];
    int depth, done = 0;
    root_best_score = root_sc[0];
    for (depth = 1; depth < MAXPLY - 10; depth++) {
        memcpy(mvw, root_mv, sizeof(int) * root_n);
        int best = root_search_move(mvw[0], depth, depth > 1 ? root_best_score : -INF);
        if (stopped) break;
        int bi = 0;
        for (int i = 1; i < root_n; i++) {
            make(mvw[i]);
            int s = -search(depth - 1, -best - 1, -best, 1, 1);
            if (s > best && !stopped) s = -search(depth - 1, -INF, -best, 1, 1);
            unmake(mvw[i]);
            if (stopped) break;
            if (s > best) {
                best = s;
                /* move new best to the front, keep others in order */
                int m = mvw[i];
                memmove(&mvw[1], &mvw[0], sizeof(int) * i);
                mvw[0] = m;
                bi = i;
            }
        }
        (void)bi;
        /* adopt result (also from a partial iteration: mvw[0] was fully searched) */
        memcpy(root_mv, mvw, sizeof(int) * root_n);
        root_best_score = best;
        if (stopped) break;
        done = depth;
        g_depth = depth;
        double tnow = now_ms(), it = tnow - last_t;
        last_t = tnow;
        if (tnow + it * tfac > t_hard) break;
        if (best > MATE - 1000 && depth > MATE - best + 2) break;
    }
    stopped = 0;
    return done;
}

static void think(int ms, int analyze) {
    t_start = now_ms();
    root_side = side;
    t_hard = t_start + ms * 0.86 - 25;
    root_n = legal_moves(root_mv);
    for (int i = 0; i < root_n; i++) {
        make(root_mv[i]);
        root_sc[i] = -qsearch(-INF, INF, 1);
        unmake(root_mv[i]);
    }
    sort_root(root_mv, root_sc, root_n);
    if (root_n <= 1) {
        if (analyze && root_n == 1) {
            t_hard = t_start + ms * 0.5;
            for (int d = 1; d < 64; d++) {
                int s = root_search_move(root_mv[0], d, root_sc[0]);
                if (stopped) break;
                root_sc[0] = s;
                if (now_ms() > t_start + ms * 0.1) break;
            }
            stopped = 0;
        }
        return;
    }
    if (!analyze) tfac = MOVE_TF;
    int D = think_pvs(analyze ? ms * 0.55 : ms);
    if (!analyze) return;
    /* phase 2: exact scores for all other moves */
    t_hard = t_start + ms * 0.86 - 25;
    int best = root_best_score;
    int n2 = root_n - 1;
    int *om = root_mv + 1;
    int sc[256], cur[256];
    for (int i = 0; i < n2; i++) sc[i] = root_sc[0] - 1; /* placeholder replaced at depth 1 */
    /* depth-1 exact scores always computed */
    int lastd = 0;
    for (int d = 1; d <= (D > 0 ? D : 1) + 1; d++) {
        int i;
        for (i = 0; i < n2; i++) {
            cur[i] = root_search_move(om[i], d, lastd ? sc[i] : -INF);
            if (stopped) break;
        }
        if (stopped) {
            /* use fresh scores for moves done at depth d if they are not shallower than the rest */
            break;
        }
        memcpy(sc, cur, sizeof(int) * n2);
        lastd = d;
        if (now_ms() > t_hard) break;
    }
    stopped = 0;
    if (!lastd) {
        /* fallback: should not happen, quick depth-1 search */
        t_hard = 1e300;
        for (int i = 0; i < n2; i++) sc[i] = root_search_move(om[i], 1, -INF);
    }
    if (getenv("TCDEBUG")) fprintf(stderr, "phase2 depth %d of %d time %.0f\n", lastd, D, now_ms() - t_start);
    for (int i = 0; i < n2; i++) if (sc[i] > best) sc[i] = best;
    sort_root(om, sc, n2);
    root_sc[0] = best;
    memcpy(root_sc + 1, sc, sizeof(int) * n2);
}

static void mstr(int m, char *buf) {
    int f = M_FROM(m), t = M_TO(m);
    int k = sprintf(buf, "%d%d-%d%d", (f & 7) + 1, (f >> 3) + 1, (t & 7) + 1, (t >> 3) + 1);
    if (M_PRO(m)) {
        const char *L = "..CEBS";
        buf[k++] = '=';
        buf[k++] = L[M_PRO(m)];
        buf[k] = 0;
    }
}

static void print_pos(void) {
    const char *pc = ".MCEBSL..mcebsl";
    for (int r = 7; r >= 0; r--) {
        for (int f = 0; f < 8; f++) putchar(pc[board[r * 8 + f]]);
        if (r) putchar('/');
    }
    printf(" %c ", side ? 'I' : 'P');
    if (!castle) putchar('-');
    if (castle & 1) putchar('A');
    if (castle & 2) putchar('H');
    if (castle & 4) putchar('a');
    if (castle & 8) putchar('h');
    if (ep >= 0) printf(" %d%d", (ep & 7) + 1, (ep >> 3) + 1); else printf(" -");
    printf(" %d\n", half);
}

static int parse(const char *fen) {
    memset(board, 0, sizeof(board)); memset(bb, 0, sizeof(bb)); occ[0] = occ[1] = occall = 0;
    const char *p = fen;
    int r = 7, f = 0;
    while (*p && *p != ' ') {
        char ch = *p++;
        if (ch == '/') { r--; f = 0; continue; }
        if (ch >= '1' && ch <= '8') { f += ch - '0'; continue; }
        int t = 0, c = (ch >= 'a' && ch <= 'z') ? BLK : 0;
        switch (ch | 32) {
        case 'l': t = K; break; case 's': t = Q; break; case 'b': t = R; break;
        case 'e': t = B; break; case 'c': t = N; break; case 'm': t = P; break;
        default: t = 0;
        }
        if (t && r >= 0 && f < 8) {
            put(t | c, r * 8 + f); cnt[t | c]++;
            if (t == K) ksq[c ? 1 : 0] = r * 8 + f;
        }
        f++;
    }
    while (*p == ' ') p++;
    side = (*p == 'I' || *p == 'i') ? 1 : 0;
    if (*p) p++;
    while (*p == ' ') p++;
    castle = 0;
    while (*p && *p != ' ') {
        if (*p == 'A') castle |= 1;
        else if (*p == 'H') castle |= 2;
        else if (*p == 'a') castle |= 4;
        else if (*p == 'h') castle |= 8;
        p++;
    }
    while (*p == ' ') p++;
    ep = -1;
    if (*p && *p != '-' && p[1]) ep = (p[1] - '1') * 8 + (p[0] - '1');
    while (*p && *p != ' ') p++;
    while (*p == ' ') p++;
    half = *p ? atoi(p) : 0;
    hkey = compute_key();
    return 1;
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: engine move|analyze \"<position>\" <ms>\n"); return 1; }
    int ms = argc > 3 ? atoi(argv[3]) : 1000;
    if (ms < 10) ms = 10;
    init_tables();
    for (int i = 0; i < 64; i++) cas_mask[i] = 15;
    cas_mask[0] &= ~1; cas_mask[7] &= ~2; cas_mask[4] &= ~3;
    cas_mask[56] &= ~4; cas_mask[63] &= ~8; cas_mask[60] &= ~12;
    for (int d = 1; d < 64; d++) for (int m = 1; m < 64; m++) lmr_tab[d][m] = (int)(0.75 + log(d) * log(m) / 2.25);
    parse(argv[2]);
    tt = calloc(TT_SIZE, sizeof(TTE));
    if (!tt) return 1;
    char buf[16];
    if (!strcmp(argv[1], "apply") && argc > 3) {
        int mv[256]; int n = legal_moves(mv);
        for (int i = 0; i < n; i++) {
            mstr(mv[i], buf);
            if (!strcmp(buf, argv[3])) { make(mv[i]); print_pos(); return 0; }
        }
        printf("illegal\n");
        return 0;
    }
    if (!strcmp(argv[1], "status")) {
        int mv[256]; int n = legal_moves(mv);
        int chk = in_check(side);
        if (!n) printf(chk ? "over %s\n" : "over draw\n", side ? "Pearl" : "Ink");
        else if (half >= 100 || insufficient()) printf("over draw\n");
        else printf("on\n");
        return 0;
    }
    if (!strcmp(argv[1], "legal")) {
        int mv[256]; int n = legal_moves(mv);
        for (int i = 0; i < n; i++) { mstr(mv[i], buf); printf("%s\n", buf); }
        return 0;
    }
    think(ms, !strcmp(argv[1], "analyze"));
    if (getenv("TCDEBUG")) fprintf(stderr, "depth %d nodes %lld time %.0f\n", g_depth, nodes, now_ms() - t_start);
    if (!strcmp(argv[1], "analyze")) {
        for (int i = 0; i < root_n; i++) {
            mstr(root_mv[i], buf);
            printf("%s %d\n", buf, root_sc[i]);
        }
    } else {
        if (root_n > 0) { mstr(root_mv[0], buf); printf("%s\n", buf); }
    }
    fflush(stdout);
    return 0;
}

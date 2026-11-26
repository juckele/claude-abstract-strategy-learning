/* Tidecourt engine: alpha-beta search with exact root scores. */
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
#define OFF(s) ((s) & 0x88)
#define INF 32500
#define MATE 32000
#define MAXPLY 128

static int board[128];
static int side, castle, ep, half;
static int ksq[2];
static int cnt[16];
static uint64_t hkey;
static uint64_t zp[16][128], zside, zcas[16], zep[128];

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

static const int kdir[8] = {1, -1, 16, -16, 15, -15, 17, -17};
static const int ndir[8] = {14, -14, 18, -18, 31, -31, 33, -33};
static const int val[7] = {0, 100, 320, 330, 500, 900, 0};

static uint64_t rng_state = 0x9E3779B97F4A7C15ULL;
static uint64_t rnd64(void) {
    uint64_t z = (rng_state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

static void init_zobrist(void) {
    for (int p = 0; p < 16; p++) for (int s = 0; s < 128; s++) zp[p][s] = rnd64();
    zside = rnd64();
    for (int i = 0; i < 16; i++) zcas[i] = rnd64();
    for (int i = 0; i < 128; i++) zep[i] = rnd64();
}

static uint64_t compute_key(void) {
    uint64_t k = 0;
    for (int s = 0; s < 128; s++) if (!OFF(s) && board[s]) k ^= zp[board[s]][s];
    if (side) k ^= zside;
    k ^= zcas[castle];
    if (ep >= 0) k ^= zep[ep];
    return k;
}

static int attacked(int s, int by) {
    /* pawns */
    if (by == 0) {
        int a = s - 15, b = s - 17;
        if (!OFF(a) && board[a] == P) return 1;
        if (!OFF(b) && board[b] == P) return 1;
    } else {
        int a = s + 15, b = s + 17;
        if (!OFF(a) && board[a] == (P | BLK)) return 1;
        if (!OFF(b) && board[b] == (P | BLK)) return 1;
    }
    int c = by ? BLK : 0;
    for (int i = 0; i < 8; i++) {
        int t = s + ndir[i];
        if (!OFF(t) && board[t] == (N | c)) return 1;
        t = s + kdir[i];
        if (!OFF(t) && board[t] == (K | c)) return 1;
    }
    for (int i = 0; i < 8; i++) {
        int d = kdir[i];
        int diag = i >= 4;
        int t = s + d;
        while (!OFF(t)) {
            int p = board[t];
            if (p) {
                if (COL(p) == by) {
                    int ty = TYP(p);
                    if (ty == Q || (diag && ty == B) || (!diag && ty == R)) return 1;
                }
                break;
            }
            t += d;
        }
    }
    return 0;
}

static inline int in_check(int s) { return attacked(ksq[s], s ^ 1); }

static int gen(int *mv, int caps_only) {
    int n = 0;
    int us = side, c = us ? BLK : 0;
    for (int s = 0; s < 128; s++) {
        if (OFF(s)) { s += 7; continue; }
        int p = board[s];
        if (!p || COL(p) != us) continue;
        int t = TYP(p);
        if (t == P) {
            int dir = us ? -16 : 16;
            int startrow = us ? 6 : 1, promrow = us ? 0 : 7;
            int to = s + dir;
            if (!OFF(to) && !board[to]) {
                if ((to >> 4) == promrow) {
                    mv[n++] = MK(s, to, Q, 0);
                    if (!caps_only) {
                        mv[n++] = MK(s, to, R, 0);
                        mv[n++] = MK(s, to, B, 0);
                        mv[n++] = MK(s, to, N, 0);
                    }
                } else if (!caps_only) {
                    mv[n++] = MK(s, to, 0, 0);
                    if ((s >> 4) == startrow && !board[to + dir]) mv[n++] = MK(s, to + dir, 0, F_DBL);
                }
            }
            for (int k = -1; k <= 1; k += 2) {
                int tc = s + dir + k;
                if (OFF(tc)) continue;
                if (board[tc] && COL(board[tc]) != us) {
                    if ((tc >> 4) == promrow) {
                        mv[n++] = MK(s, tc, Q, 0);
                        mv[n++] = MK(s, tc, R, 0);
                        mv[n++] = MK(s, tc, B, 0);
                        mv[n++] = MK(s, tc, N, 0);
                    } else mv[n++] = MK(s, tc, 0, 0);
                } else if (tc == ep && !board[tc]) {
                    mv[n++] = MK(s, tc, 0, F_EP);
                }
            }
        } else if (t == N || t == K) {
            const int *d = t == N ? ndir : kdir;
            for (int i = 0; i < 8; i++) {
                int to = s + d[i];
                if (OFF(to)) continue;
                int q = board[to];
                if (q) { if (COL(q) != us) mv[n++] = MK(s, to, 0, 0); }
                else if (!caps_only) mv[n++] = MK(s, to, 0, 0);
            }
        } else {
            int lo = (t == B) ? 4 : 0, hi = (t == R) ? 4 : 8;
            for (int i = lo; i < hi; i++) {
                int d = kdir[i];
                int to = s + d;
                while (!OFF(to)) {
                    int q = board[to];
                    if (q) { if (COL(q) != us) mv[n++] = MK(s, to, 0, 0); break; }
                    if (!caps_only) mv[n++] = MK(s, to, 0, 0);
                    to += d;
                }
            }
        }
    }
    if (!caps_only) {
        int base = us ? 0x70 : 0;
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

static int cas_mask[128];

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
        int cs = to + (side ? 16 : -16);
        cap = board[cs];
        board[cs] = 0;
        hkey ^= zp[cap][cs];
        u->cap = cap; cnt[cap]--;
    } else {
        u->cap = cap;
        if (cap) { hkey ^= zp[cap][to]; cnt[cap]--; }
    }
    board[from] = 0; hkey ^= zp[p][from];
    int np = pro ? (pro | c) : p;
    board[to] = np; hkey ^= zp[np][to];
    if (pro) { cnt[p]--; cnt[np]++; }
    if (TYP(p) == K) ksq[side] = to;
    if (fl & F_CAS) {
        int rf, rt;
        if (to > from) { rf = from + 3; rt = from + 1; } else { rf = from - 4; rt = from - 1; }
        int r = board[rf];
        board[rf] = 0; board[rt] = r;
        hkey ^= zp[r][rf] ^ zp[r][rt];
    }
    hkey ^= zcas[castle];
    castle &= cas_mask[from] & cas_mask[to];
    hkey ^= zcas[castle];
    ep = -1;
    if (fl & F_DBL) { ep = (from + to) / 2; hkey ^= zep[ep]; }
    half = (TYP(p) == P || u->cap) ? 0 : half + 1;
    side ^= 1; hkey ^= zside;
}

static void unmake(int m) {
    int from = M_FROM(m), to = M_TO(m), pro = M_PRO(m), fl = M_FL(m);
    Undo *u = &ustack[--usp];
    hist_n--;
    side ^= 1;
    int p = board[to];
    if (pro) { cnt[p]--; p = P | (side ? BLK : 0); cnt[p]++; }
    if (u->cap) cnt[u->cap]++;
    board[from] = p;
    if (fl & F_EP) {
        board[to] = 0;
        board[to + (side ? 16 : -16)] = u->cap;
    } else board[to] = u->cap;
    if (TYP(p) == K) ksq[side] = from;
    if (fl & F_CAS) {
        int rf, rt;
        if (to > from) { rf = from + 3; rt = from + 1; } else { rf = from - 4; rt = from - 1; }
        board[rf] = board[rt]; board[rt] = 0;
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
static const int phase_w[7] = {0, 0, 1, 1, 2, 4, 0};

static int zone_hits;
static int ek_sq;
#define INZONE(to) (abs(((to) & 7) - (ek_sq & 7)) <= 1 && abs(((to) >> 4) - (ek_sq >> 4)) <= 1)
static int mobility(int s, int t, int us) {
    int m = 0;
    zone_hits = 0;
    if (t == N) {
        for (int i = 0; i < 8; i++) {
            int to = s + ndir[i];
            if (!OFF(to)) {
                if (!board[to] || COL(board[to]) != us) m++;
                if (INZONE(to)) zone_hits++;
            }
        }
        return m;
    }
    int lo = (t == B) ? 4 : 0, hi = (t == R) ? 4 : 8;
    for (int i = lo; i < hi; i++) {
        int d = kdir[i], to = s + d;
        while (!OFF(to)) {
            if (INZONE(to)) zone_hits++;
            if (board[to]) { if (COL(board[to]) != us) m++; break; }
            m++; to += d;
        }
    }
    return m;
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
    int mg[2] = {0, 0}, eg[2] = {0, 0}, phase = 0;
    int pf[2][8] = {{0}}, wmin[8], bmax[8];
    int npm[2] = {0, 0}, minors[2] = {0, 0}, majors[2] = {0, 0}, pawns[2] = {0, 0}, bishops[2] = {0, 0};
    int katt_units[2] = {0, 0}, katt_n[2] = {0, 0};
    static const int kw[7] = {0, 0, 2, 2, 3, 5, 0};
    for (int f = 0; f < 8; f++) { wmin[f] = 8; bmax[f] = -1; }
    for (int s = 0; s < 128; s++) {
        if (OFF(s)) { s += 7; continue; }
        int p = board[s];
        if (TYP(p) == P) {
            int f = s & 7, r = s >> 4;
            if (COL(p) == 0) { pf[0][f]++; if (r < wmin[f]) wmin[f] = r; }
            else { pf[1][f]++; if (r > bmax[f]) bmax[f] = r; }
        }
    }
    for (int s = 0; s < 128; s++) {
        if (OFF(s)) { s += 7; continue; }
        int p = board[s];
        if (!p) continue;
        int t = TYP(p), c = COL(p), f = s & 7, r = s >> 4;
        int idx = c == 0 ? (7 - r) * 8 + f : r * 8 + f;
        int rel = c == 0 ? r : 7 - r;
        ek_sq = ksq[c ^ 1];
        phase += phase_w[t];
        mg[c] += val[t]; eg[c] += egval[t];
        switch (t) {
        case P: {
            pawns[c]++;
            mg[c] += pst_p[idx]; eg[c] += rel * 4;
            int passed = 1;
            for (int ff = f - 1; ff <= f + 1; ff++) {
                if (ff < 0 || ff > 7) continue;
                if (c == 0 ? (bmax[ff] > r) : (wmin[ff] < r)) { passed = 0; break; }
            }
            if (passed) {
                mg[c] += passed_mg[rel]; eg[c] += passed_eg[rel];
                int front = s + (c ? -16 : 16);
                if (rel >= 3) {
                    int ok = ksq[c], ok2 = ksq[c ^ 1];
                    int d1 = abs((ok & 7) - (front & 7)), d1r = abs((ok >> 4) - (front >> 4));
                    int d2 = abs((ok2 & 7) - (front & 7)), d2r = abs((ok2 >> 4) - (front >> 4));
                    if (d1r > d1) d1 = d1r;
                    if (d2r > d2) d2 = d2r;
                    eg[c] += (rel - 2) * (5 * d2 - 2 * d1);
                }
                if (!OFF(front) && board[front]) eg[c] -= passed_eg[rel] / 3;
            }
            if (pf[c][f] > 1) { mg[c] -= 8; eg[c] -= 15; }
            int iso = 1;
            if (f > 0 && pf[c][f - 1]) iso = 0;
            if (f < 7 && pf[c][f + 1]) iso = 0;
            if (iso) { mg[c] -= 12; eg[c] -= 15; }
            break;
        }
        case N: {
            minors[c]++; npm[c] += 320;
            mg[c] += pst_n[idx]; eg[c] += pst_n[idx];
            int m = mobility(s, t, c);
            if (zone_hits) { katt_n[c]++; katt_units[c] += kw[t] * zone_hits; }
            mg[c] += 4 * (m - 4); eg[c] += 4 * (m - 4);
            break;
        }
        case B: {
            minors[c]++; bishops[c]++; npm[c] += 330;
            mg[c] += pst_b[idx]; eg[c] += pst_b[idx];
            int m = mobility(s, t, c);
            if (zone_hits) { katt_n[c]++; katt_units[c] += kw[t] * zone_hits; }
            mg[c] += 5 * (m - 6); eg[c] += 5 * (m - 6);
            break;
        }
        case R: {
            majors[c]++; npm[c] += 500;
            mg[c] += pst_r[idx];
            int m = mobility(s, t, c);
            if (zone_hits) { katt_n[c]++; katt_units[c] += kw[t] * zone_hits; }
            mg[c] += 2 * (m - 7); eg[c] += 4 * (m - 7);
            if (!pf[c][f]) {
                if (!pf[c ^ 1][f]) { mg[c] += 20; eg[c] += 10; }
                else { mg[c] += 10; eg[c] += 5; }
            }
            break;
        }
        case Q: {
            majors[c]++; npm[c] += 900;
            mg[c] += pst_q[idx]; eg[c] += pst_q[idx];
            int m = mobility(s, t, c);
            if (zone_hits) { katt_n[c]++; katt_units[c] += kw[t] * zone_hits; }
            mg[c] += 1 * (m - 14); eg[c] += 2 * (m - 14);
            break;
        }
        case K: {
            mg[c] += pst_kmg[idx]; eg[c] += pst_keg[idx];
            /* pawn shield */
            if (rel <= 1) {
                int dir = c ? -16 : 16, own = P | (c ? BLK : 0);
                int sh = 0;
                for (int ff = f - 1; ff <= f + 1; ff++) {
                    if (ff < 0 || ff > 7) continue;
                    int s1 = s - f + ff + dir, s2 = s1 + dir;
                    if (!OFF(s1) && board[s1] == own) sh += 12;
                    else if (!OFF(s2) && board[s2] == own) sh += 6;
                    else sh -= 8;
                    if (!pf[c][ff]) sh -= 10;
                }
                mg[c] += sh;
            }
            break;
        }
        }
    }
    for (int c = 0; c < 2; c++) {
        if (bishops[c] >= 2) { mg[c] += 30; eg[c] += 50; }
        if (katt_n[c] >= 2) {
            int u = katt_units[c];
            int b = u * u / 3;
            if (b > 450) b = 450;
            if (!cnt[Q | (c ? BLK : 0)]) b /= 2;
            mg[c] += b;
        }
    }
    /* insufficient material */
    if (!pawns[0] && !pawns[1] && !majors[0] && !majors[1] && minors[0] <= 1 && minors[1] <= 1) return 0;
    if (phase > 24) phase = 24;
    int mgs = mg[0] - mg[1], egs = eg[0] - eg[1];
    /* mop-up: drive lone king into corner */
    int strong = egs > 0 ? 0 : 1;
    int weak = strong ^ 1;
    if (!pawns[weak] && npm[weak] <= 330 && npm[strong] >= npm[weak] + 400) {
        int wk = ksq[weak], sk = ksq[strong];
        int wf = wk & 7, wr = wk >> 4, sf = sk & 7, sr = sk >> 4;
        int cd = (wf < 4 ? 3 - wf : wf - 4) + (wr < 4 ? 3 - wr : wr - 4);
        int kd = abs(wf - sf) + abs(wr - sr);
        int bonus = 15 * cd + 8 * (14 - kd) + 200;
        egs += strong == 0 ? bonus : -bonus;
    }
    /* drawish scaling: side ahead without pawns and small material edge */
    int sc = (mgs * phase + egs * (24 - phase)) / 24;
    int up = sc > 0 ? 0 : 1;
    if (!pawns[up] && npm[up] - npm[up ^ 1] < 400 && !(npm[up ^ 1] == 0 && npm[up] >= 500)) sc /= 4;
    sc += side == 0 ? 10 : -10;
    return side == 0 ? sc : -sc;
}

/* ---------------- search ---------------- */
typedef struct { uint64_t key; int32_t move; int16_t score; uint8_t depth, flag; } TTE;
#define TT_BITS 22
#define TT_SIZE (1u << TT_BITS)
static TTE *tt;
enum { TT_EXACT = 1, TT_LOWER = 2, TT_UPPER = 3 };

static int killers[MAXPLY][2];
static int lmr_tab[64][64];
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
static int insufficient_old(void) {
    int minors = 0;
    for (int s = 0; s < 128; s++) {
        if (OFF(s)) { s += 7; continue; }
        int t = TYP(board[s]);
        if (t == P || t == R || t == Q) return 0;
        if (t == N || t == B) { minors++; if (minors > 1) return 0; }
    }
    return 1;
}


static int lva(int to, int by) {
    int c = by ? BLK : 0;
    int a = by ? to + 15 : to - 15, b = by ? to + 17 : to - 17;
    if (!OFF(a) && board[a] == (P | c)) return a;
    if (!OFF(b) && board[b] == (P | c)) return b;
    for (int i = 0; i < 8; i++) { int t = to + ndir[i]; if (!OFF(t) && board[t] == (N | c)) return t; }
    int best = -1, bv = 99;
    for (int i = 0; i < 8; i++) {
        int d = kdir[i], diag = i >= 4, t = to + d;
        while (!OFF(t)) {
            int p = board[t];
            if (p) {
                if (COL(p) == by) {
                    int ty = TYP(p);
                    if (ty == Q || (diag && ty == B) || (!diag && ty == R)) { if (ty < bv) { bv = ty; best = t; } }
                }
                break;
            }
            t += d;
        }
    }
    if (best >= 0) return best;
    for (int i = 0; i < 8; i++) { int t = to + kdir[i]; if (!OFF(t) && board[t] == (K | c)) return t; }
    return -1;
}
static const int seev[7] = {0, 100, 320, 330, 500, 900, 20000};
static int see(int m) {
    int from = M_FROM(m), to = M_TO(m);
    int saved[128];
    memcpy(saved, board, sizeof(saved));
    int gain[40], d = 0;
    int us = COL(board[from]);
    gain[0] = (M_FL(m) & F_EP) ? 100 : seev[TYP(board[to])];
    int occ = M_PRO(m) ? seev[M_PRO(m)] : seev[TYP(board[from])];
    if (M_PRO(m)) gain[0] += seev[M_PRO(m)] - 100;
    board[from] = 0;
    if (M_FL(m) & F_EP) board[to + (us ? 16 : -16)] = 0;
    int col = us ^ 1;
    while (d < 38) {
        int s = lva(to, col);
        if (s < 0) break;
        d++;
        gain[d] = occ - gain[d - 1];
        occ = seev[TYP(board[s])];
        board[s] = 0;
        col ^= 1;
    }
    while (d > 0) { if (-gain[d] < gain[d - 1]) gain[d - 1] = -gain[d]; d--; }
    memcpy(board, saved, sizeof(saved));
    return gain[0];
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
    return history[board[M_FROM(m)]][to];
}

static int pick(int *mv, int *sc, int n, int i) {
    int b = i;
    for (int j = i + 1; j < n; j++) if (sc[j] > sc[b]) b = j;
    int t = mv[i]; mv[i] = mv[b]; mv[b] = t;
    t = sc[i]; sc[i] = sc[b]; sc[b] = t;
    return mv[i];
}

static int qsearch(int alpha, int beta, int ply) {
    nodes++;
    check_time();
    if (stopped) return 0;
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
static int has_pieces_old(int s) {
    int c = s ? BLK : 0;
    for (int q = 0; q < 128; q++) {
        if (OFF(q)) { q += 7; continue; }
        int p = board[q];
        if (p && COL(p) == (c ? 1 : 0) && TYP(p) != P && TYP(p) != K) return 1;
    }
    return 0;
}

static int search(int depth, int alpha, int beta, int ply, int nullok) {
    int pv = beta - alpha > 1;
    if (ply > 0) {
        if (half >= 100 || is_rep() || insufficient()) return 0;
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
        if (depth <= 6 && ev - 85 * depth >= beta && abs(beta) < MATE - 1000) return ev;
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
            if (depth <= 4 && legal > 4 + depth * depth * 2) { unmake(m); continue; }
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
                        int *h = &history[board[M_FROM(m)]][M_TO(m)];
                        *h += depth * depth;
                        if (*h > 400000) for (int a = 0; a < 16; a++) for (int b = 0; b < 128; b++) history[a][b] /= 2;
                    }
                    break;
                }
            }
        }
    }
    if (!legal) return chk ? -MATE + ply : 0;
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
    t_hard = t_start + budget_ms * 0.88 - 20;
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
    t_hard = t_start + ms * 0.88 - 20;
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
    t_hard = t_start + ms * 0.88 - 20;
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
    int k = sprintf(buf, "%d%d-%d%d", (f & 7) + 1, (f >> 4) + 1, (t & 7) + 1, (t >> 4) + 1);
    if (M_PRO(m)) {
        const char *L = "..CEBS";
        buf[k++] = '=';
        buf[k++] = L[M_PRO(m)];
        buf[k] = 0;
    }
}

static int parse(const char *fen) {
    memset(board, 0, sizeof(board));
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
            board[r * 16 + f] = t | c; cnt[t | c]++;
            if (t == K) ksq[c ? 1 : 0] = r * 16 + f;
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
    if (*p && *p != '-' && p[1]) ep = (p[1] - '1') * 16 + (p[0] - '1');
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
    init_zobrist();
    for (int i = 0; i < 128; i++) cas_mask[i] = 15;
    cas_mask[0x00] &= ~1; cas_mask[0x07] &= ~2; cas_mask[0x04] &= ~3;
    cas_mask[0x70] &= ~4; cas_mask[0x77] &= ~8; cas_mask[0x74] &= ~12;
    for (int d = 1; d < 64; d++) for (int m = 1; m < 64; m++) lmr_tab[d][m] = (int)(0.75 + log(d) * log(m) / 2.25);
    parse(argv[2]);
    tt = calloc(TT_SIZE, sizeof(TTE));
    if (!tt) return 1;
    char buf[16];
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

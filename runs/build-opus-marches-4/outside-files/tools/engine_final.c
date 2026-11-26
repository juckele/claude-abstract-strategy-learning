/* Marches engine: alpha-beta with iterative deepening, TT, quiescence. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>

#ifndef EV_F
#define EV_F 60          /* percent of potential advance credited to troops */
#endif
#ifndef EV_MODE
#define EV_MODE 1
#endif
#ifndef EV_LV
#define EV_LV 2
#endif
#ifndef ROOT_ASP
#define ROOT_ASP 60
#endif
#ifndef EV_F2
#define EV_F2 0
#endif
#ifndef EV_ATT
#define EV_ATT 0
#endif
#ifndef EV_ATT2
#define EV_ATT2 0
#endif
#ifndef PARTIAL
#define PARTIAL 1
#endif
#ifndef TFRAC
#define TFRAC 80
#endif
#ifndef NEXTFRAC
#define NEXTFRAC 60
#endif
#ifndef LMR
#define LMR 0
#endif
#ifndef FEAT2
#define FEAT2 0
#endif
#ifndef NULLMOVE
#define NULLMOVE 0
#endif
#ifndef FUTIL
#define FUTIL 0
#endif
#ifndef EV_TAB
#define EV_TAB 5
#endif
#if EV_TAB == 1
#include "weights.h"
#endif
#ifndef EV_TEMPO
#define EV_TEMPO 0
#endif

#define INF 100000000
#define WIN 4000000      /* internal units: 1 point = 100 */
#define MAXPLY 128
#define MAXMOVES 256

/* cell codes: 0 empty; side*8 + t, t=1..4 troop with t marches, t=5 wall */
#define WALLT 5
static int board[81];
static int stm;                 /* 0 blue, 1 red */
static int troops[2];
static int wallsc[2];
static uint64_t hashv;
static uint64_t zob[16][81], zside;

static int bestrow[10][5];      /* best reachable relative row ignoring blocking */

typedef int Move;               /* from | to<<7 | flag<<14 ; flag 1=build ; -1 pass */
#define PASS (-1)
#define MFROM(m) ((m) & 127)
#define MTO(m) (((m) >> 7) & 127)
#define MBUILD(m) (((m) >> 14) & 1)

static inline int relrow(int side, int sq) { int y = sq / 9; return side == 0 ? y + 1 : 9 - y; }

static const int DX[8] = {1, 1, 0, -1, -1, -1, 0, 1};
static const int DY[8] = {0, 1, 1, 1, 0, -1, -1, -1};

static uint64_t rng = 0x9E3779B97F4A7C15ULL;
static uint64_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return rng; }

static void init_tables(void) {
    for (int c = 0; c < 16; c++) for (int s = 0; s < 81; s++) zob[c][s] = rnd();
    zside = rnd();
    for (int r = 1; r <= 9; r++) bestrow[r][0] = r;
    for (int n = 1; n <= 4; n++)
        for (int r = 1; r <= 9; r++) {
            int b = r;
            int cand[3] = {r - n, r, r + n};
            for (int k = 0; k < 3; k++) {
                int rr = cand[k];
                if (rr < 1 || rr > 9) continue;
                if (bestrow[rr][n - 1] > b) b = bestrow[rr][n - 1];
            }
            bestrow[r][n] = b;
        }
}

static int parse_pos(const char *s) {
    memset(board, 0, sizeof board);
    troops[0] = troops[1] = 0; wallsc[0] = wallsc[1] = 0;
    int row = 8, col = 0;
    const char *p = s;
    for (; *p && *p != ' '; p++) {
        char ch = *p;
        if (ch == '/') { row--; col = 0; continue; }
        if (row < 0 || col > 8) return 0;
        int sq = row * 9 + col, code = 0;
        if (ch >= 'A' && ch <= 'D') code = ch - 'A' + 1;
        else if (ch == 'W') code = WALLT;
        else if (ch >= 'a' && ch <= 'd') code = 8 + ch - 'a' + 1;
        else if (ch == 'w') code = 8 + WALLT;
        board[sq] = code;
        col++;
    }
    while (*p == ' ') p++;
    stm = (*p == 'R' || *p == 'r') ? 1 : 0;
    hashv = 0;
    for (int sq = 0; sq < 81; sq++) {
        int c = board[sq];
        if (!c) continue;
        int side = c >> 3, t = c & 7;
        if (t == WALLT) wallsc[side] += relrow(side, sq); else troops[side]++;
        hashv ^= zob[c][sq];
    }
    if (stm) hashv ^= zside;
    return 1;
}

static int gen_moves(Move *ml, int capsOnly) {
    int n = 0;
    if (troops[stm] == 0) { if (!capsOnly) ml[n++] = PASS; return n; }
    int me = stm << 3;
    for (int sq = 0; sq < 81; sq++) {
        int c = board[sq];
        if (!c || (c & 8) != me) continue;
        int t = c & 7;
        if (t == WALLT) continue;
        int x = sq % 9, y = sq / 9;
        for (int d = 0; d < 8; d++) {
            int tx = x + DX[d] * t, ty = y + DY[d] * t;
            if (tx < 0 || tx > 8 || ty < 0 || ty > 8) continue;
            int ok = 1;
            for (int k = 1; k < t; k++) if (board[(y + DY[d] * k) * 9 + x + DX[d] * k]) { ok = 0; break; }
            if (!ok) continue;
            int tc = board[ty * 9 + tx];
            if (tc) { if ((tc & 8) == me || (tc & 7) == WALLT) continue; }
            else if (capsOnly) continue;
            ml[n++] = sq | ((ty * 9 + tx) << 7);
        }
        if (!capsOnly) ml[n++] = sq | (sq << 7) | (1 << 14);
    }
    return n;
}

typedef struct { int cap; } Undo;

static void make(Move m, Undo *u) {
    if (m == PASS) { stm ^= 1; hashv ^= zside; u->cap = 0; return; }
    int f = MFROM(m), to = MTO(m);
    int c = board[f], side = c >> 3, t = c & 7;
    if (MBUILD(m)) {
        hashv ^= zob[c][f];
        board[f] = (side << 3) | WALLT;
        hashv ^= zob[board[f]][f];
        wallsc[side] += relrow(side, f);
        troops[side]--;
        u->cap = 0;
    } else {
        int cap = board[to];
        u->cap = cap;
        if (cap) { hashv ^= zob[cap][to]; troops[side ^ 1]--; }
        hashv ^= zob[c][f];
        board[f] = 0;
        int nt = t - 1;
        int nc;
        if (nt == 0) { nc = (side << 3) | WALLT; wallsc[side] += relrow(side, to); troops[side]--; }
        else nc = (side << 3) | nt;
        board[to] = nc;
        hashv ^= zob[nc][to];
    }
    stm ^= 1; hashv ^= zside;
}

static void unmake(Move m, Undo *u) {
    stm ^= 1; hashv ^= zside;
    if (m == PASS) return;
    int f = MFROM(m), to = MTO(m);
    int side = stm;
    if (MBUILD(m)) {
        int wc = board[f];
        hashv ^= zob[wc][f];
        int c = 0; (void)c;
        /* original troop code unknown from wall; stored in cap field encoding */
        board[f] = u->cap;  /* set below in make_build path */
        hashv ^= zob[board[f]][f];
        wallsc[side] -= relrow(side, f);
        troops[side]++;
    } else {
        int nc = board[to];
        hashv ^= zob[nc][to];
        int nt = nc & 7;
        int t;
        if (nt == WALLT) { t = 1; wallsc[side] -= relrow(side, to); troops[side]++; }
        else t = nt + 1;
        int c = (side << 3) | t;
        board[f] = c; hashv ^= zob[c][f];
        board[to] = u->cap;
        if (u->cap) { hashv ^= zob[u->cap][to]; troops[side ^ 1]++; }
    }
}

static void make_full(Move m, Undo *u) {
    if (m != PASS && MBUILD(m)) { int c = board[MFROM(m)]; make(m, u); u->cap = c; }
    else make(m, u);
}

/* ---------------- evaluation ---------------- */
static int reach(int sq, int t, int side, int lv) {
    int x = sq % 9, y = sq / 9;
    int b = side == 0 ? y + 1 : 9 - y;
    for (int d = 0; d < 8; d++) {
        int tx = x + DX[d] * t, ty = y + DY[d] * t;
        if (tx < 0 || tx > 8 || ty < 0 || ty > 8) continue;
        int ok = 1;
        for (int k = 1; k < t; k++) if (board[(y + DY[d] * k) * 9 + x + DX[d] * k]) { ok = 0; break; }
        if (!ok) continue;
        int tc = board[ty * 9 + tx];
        if (tc) { if ((tc & 8) == (side << 3) || (tc & 7) == WALLT) continue; }
        int rr = side == 0 ? ty + 1 : 9 - ty;
        int v = (lv > 1 && t > 1) ? reach(ty * 9 + tx, t - 1, side, lv - 1) : bestrow[rr][t - 1];
        if (v > b) b = v;
        if (b == 9) break;
    }
    return b;
}

#define NF 137
static void compute_feats(int *f) {
    unsigned char att[2][81], cov[2][81]; int tl[40], nt = 0;
    memset(att, 0, sizeof att); memset(cov, 0, sizeof cov);
    memset(f, 0, sizeof(int) * NF);
    for (int sq = 0; sq < 81; sq++) {
        int c = board[sq]; if (!c) continue; int t = c & 7; if (t == WALLT) continue;
        int side = c >> 3, sg = side ? -1 : 1, r = relrow(side, sq);
        int x = sq % 9, y = sq / 9, b = r;
        for (int d = 0; d < 8; d++) {
            int tx = x + DX[d] * t, ty = y + DY[d] * t;
            if (tx < 0 || tx > 8 || ty < 0 || ty > 8) continue;
            int ok = 1;
            for (int k = 1; k < t; k++) if (board[(y + DY[d] * k) * 9 + x + DX[d] * k]) { ok = 0; break; }
            if (!ok) continue;
            int ts = ty * 9 + tx, tc = board[ts];
            if (tc) {
                if ((tc & 7) == WALLT) continue;
                if ((tc & 8) == (side << 3)) { cov[side][ts] = 1; continue; }
                att[side][ts] = 1;
                f[(side == stm ? 92 : 96) + (tc & 7) - 1] += sg;
            }
            f[100] += sg;
            int rr = side == 0 ? ty + 1 : 9 - ty;
            if (bestrow[rr][t - 1] > b) b = bestrow[rr][t - 1];
        }
        f[(r - 1) * 4 + t - 1] += sg;
        f[36 + t - 1] += sg * (b - r);
        f[40 + t - 1] += sg * (bestrow[r][t] - b);
        f[56 + (t - 1) * 9 + b - 1] += sg;
#if FEAT2
        if (t > 1) { board[sq] = 0; int b2 = reach(sq, t, side, 2); board[sq] = c; f[101 + (t - 1) * 9 + b2 - 1] += sg; }
        else f[101 + b - 1] += sg;
#endif
        tl[nt++] = sq;
    }
    f[44] = stm ? -1 : 1;
    for (int i = 0; i < nt; i++) {
        int sq = tl[i], c = board[sq], side = c >> 3, t = c & 7, sg = side ? -1 : 1;
        if (!att[side ^ 1][sq]) continue;
        int base = side == stm ? 45 : 49;
        if (!cov[side][sq]) f[base + t - 1] += sg;
        else f[53 + (side == stm)] += sg;
    }
    f[55] = 0;
}
#ifndef NFUSE
#define NFUSE 56
#endif
#if EV_TAB == 4 || EV_TAB == 5 || EV_TAB == 6
#if EV_TAB == 6
#include "weights6.h"
#elif EV_TAB == 5
#include "weights5.h"
#else
#include "weights4.h"
#endif
static int eval_pos(void) {
    int f[NF]; compute_feats(f);
    int p = troops[0] + troops[1], v = 0;
    for (int i = 0; i < (int)(sizeof W4O / sizeof W4O[0]); i++) if (f[i]) v += (W4O[i] * p + W4E[i] * (36 - p)) * f[i];
    v = v / 36 + wallsc[0] * 100 - wallsc[1] * 100;
    return stm ? -v : v;
}
#elif EV_TAB == 2 || EV_TAB == 3
#if EV_TAB == 3
#include "weights3.h"
#else
#include "weights2.h"
#endif
static int eval_pos(void) {
    int f[NF]; compute_feats(f);
    int v = wallsc[0] * 100 - wallsc[1] * 100;
    for (int i = 0; i < NFUSE; i++) v += W2[i] * f[i];
    return stm ? -v : v;
}
#else
static int eval_pos(void) {
    int s[2] = {wallsc[0] * 100, wallsc[1] * 100};
#if EV_ATT || EV_ATT2
    unsigned char att[2][81]; int val[81]; int tl[40], nt = 0;
    memset(att, 0, sizeof att);
#endif
    for (int sq = 0; sq < 81; sq++) {
        int c = board[sq];
        if (!c) continue;
        int t = c & 7;
        if (t == WALLT) continue;
        int side = c >> 3;
        int r = relrow(side, sq);
#if EV_MODE == 1
        int x = sq % 9, y = sq / 9, b = r, cap = 0;
        for (int d = 0; d < 8; d++) {
            int tx = x + DX[d] * t, ty = y + DY[d] * t;
            if (tx < 0 || tx > 8 || ty < 0 || ty > 8) continue;
            int ok = 1;
            for (int k = 1; k < t; k++) if (board[(y + DY[d] * k) * 9 + x + DX[d] * k]) { ok = 0; break; }
            if (!ok) continue;
            int tc = board[ty * 9 + tx];
            if (tc) { if ((tc & 8) == (side << 3) || (tc & 7) == WALLT) continue; cap = 1;
#if EV_ATT || EV_ATT2
                att[side][ty * 9 + tx] = 1;
#endif
            }
            int rr = side == 0 ? ty + 1 : 9 - ty;
            if (bestrow[rr][t - 1] > b) b = bestrow[rr][t - 1];
        }
        (void)cap;
#if EV_TAB
        int tv = WT[r][t] + WG[t] * (b - r) + WB[t] * (bestrow[r][t] - b);
#else
        int tv = 100 * r + EV_F * (b - r) + EV_F2 * (bestrow[r][t] - b);
#endif
        s[side] += tv;
#if EV_ATT || EV_ATT2
        val[sq] = tv; tl[nt++] = sq;
#endif
#elif EV_MODE == 2
        int c0 = board[sq]; board[sq] = 0;
        int b = reach(sq, t, side, EV_LV);
        board[sq] = c0;
        s[side] += 100 * r + EV_F * (b - r);
#else
        s[side] += 100 * r + EV_F * (bestrow[r][t] - r);
#endif
    }
#if EV_ATT || EV_ATT2
    for (int i = 0; i < nt; i++) {
        int sq = tl[i], side = board[sq] >> 3;
        if (att[side ^ 1][sq]) s[side] -= (side == stm ? EV_ATT : EV_ATT2) * val[sq] / 100;
    }
#endif
    int v = s[stm] - s[stm ^ 1];
#if EV_TAB
    return v + WTEMPO;
#else
    return v + EV_TEMPO;
#endif
}
#endif

static int terminal_score(int ply) {
    int d = wallsc[stm] - wallsc[stm ^ 1];
    int win = d > 0 || (d == 0 && stm == 1);
    (void)ply;
    return win ? WIN + d * 100 : -WIN + d * 100;
}

/* ---------------- TT ---------------- */
typedef struct { uint64_t key; int32_t score; int16_t depth; uint8_t flag; uint8_t pad; int32_t move; int32_t pad2; } TTE;
#define TTBITS 22
static TTE *tt;
enum { TT_EXACT = 1, TT_LOWER = 2, TT_UPPER = 3 };

static int to_tt(int s, int ply) { (void)ply; return s; }
static int from_tt(int s, int ply) { (void)ply; return s; }

/* ---------------- search ---------------- */
static double t_start; static double t_limit; static int stopflag; static long nodes;
static int history[2][81][81];
static Move killers[MAXPLY][2];

static double now_ms(void) { struct timespec ts; timespec_get(&ts, TIME_UTC); return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6; }
static double elapsed_ms(void) { return now_ms() - t_start; }
static void check_time(void) { if ((nodes & 1023) == 0 && elapsed_ms() > t_limit) stopflag = 1; }

static int qsearch(int alpha, int beta, int ply) {
    nodes++; check_time();
    if (stopflag) return 0;
    if (troops[0] == 0 && troops[1] == 0) return terminal_score(ply);
    int sp = eval_pos();
    if (sp >= beta || ply >= MAXPLY - 1) return sp;
    if (sp > alpha) alpha = sp;
    Move ml[MAXMOVES]; int n = gen_moves(ml, 1);
    int sc[MAXMOVES];
    for (int i = 0; i < n; i++) { int v = board[MTO(ml[i])] & 7; sc[i] = relrow(stm ^ 1, MTO(ml[i])) * 10 + v; }
    for (int i = 0; i < n; i++) {
        int bi = i; for (int j = i + 1; j < n; j++) if (sc[j] > sc[bi]) bi = j;
        Move m = ml[bi]; ml[bi] = ml[i]; ml[i] = m; int t = sc[bi]; sc[bi] = sc[i]; sc[i] = t;
        Undo u; make_full(m, &u);
        int v = -qsearch(-beta, -alpha, ply + 1);
        unmake(m, &u);
        if (stopflag) return 0;
        if (v > alpha) { alpha = v; if (v >= beta) return v; }
    }
    return alpha;
}

static void order(Move *ml, int n, Move ttm, int ply, int *sc) {
    for (int i = 0; i < n; i++) {
        Move m = ml[i]; int s;
        if (m == ttm) s = 1 << 30;
        else if (m == PASS) s = 0;
        else {
            int to = MTO(m), f = MFROM(m);
            if (!MBUILD(m) && board[to]) s = (1 << 29) + (board[to] & 7) * 16 + relrow(stm ^ 1, to);
            else if (m == killers[ply][0]) s = (1 << 28);
            else if (m == killers[ply][1]) s = (1 << 28) - 1;
            else s = history[stm][f][to];
        }
        sc[i] = s;
    }
}

static int search(int depth, int alpha, int beta, int ply) {
    if (troops[0] == 0 && troops[1] == 0) return terminal_score(ply);
    if (depth <= 0) return qsearch(alpha, beta, ply);
    nodes++; check_time();
    if (stopflag) return 0;
    if (ply >= MAXPLY - 1) return eval_pos();
    int alpha0 = alpha;
    TTE *e = &tt[hashv & ((1u << TTBITS) - 1)];
    Move ttm = 0x7fffffff;
    if (e->key == hashv) {
        ttm = e->move;
        if (e->depth >= depth) {
            int s = from_tt(e->score, ply);
            if (e->flag == TT_EXACT) return s;
            if (e->flag == TT_LOWER && s >= beta) return s;
            if (e->flag == TT_UPPER && s <= alpha) return s;
        }
    }
    Move ml[MAXMOVES]; int n = gen_moves(ml, 0);
    if (n == 1 && ml[0] == PASS) {
        Undo u; make(PASS, &u);
        int v = -search(depth, -beta, -alpha, ply + 1);
        unmake(PASS, &u);
        return v;
    }
    int pv = beta - alpha > 1;
#if NULLMOVE || FUTIL
    int se = !pv ? eval_pos() : 0;
#else
    int se = 0;
#endif
#if NULLMOVE
    if (!pv && depth >= 3 && troops[stm ^ 1] > 0 && se >= beta && beta < WIN / 2 && beta > -WIN / 2) {
        Undo u; make(PASS, &u);
        int v = -search(depth - 1 - NULLMOVE, -beta, -beta + 1, ply + 1);
        unmake(PASS, &u);
        if (stopflag) return 0;
        if (v >= beta && v < WIN / 2) return v;
    }
#endif
    int futile = 0;
#if FUTIL
    if (!pv && depth <= 2 && se + FUTIL * depth <= alpha && alpha < WIN / 2 && alpha > -WIN / 2) futile = 1;
#endif
    int sc[MAXMOVES]; order(ml, n, ttm, ply, sc);
    int best = -INF; Move bm = 0;
    for (int i = 0; i < n; i++) {
        int bi = i; for (int j = i + 1; j < n; j++) if (sc[j] > sc[bi]) bi = j;
        Move m = ml[bi]; ml[bi] = ml[i]; ml[i] = m; int t = sc[bi]; sc[bi] = sc[i]; sc[i] = t;
        int quiet = !(m != PASS && !MBUILD(m) && board[MTO(m)]);
        if (futile && quiet && i > 0) { if (best < se + FUTIL * depth) best = se + FUTIL * depth > alpha ? alpha : se + FUTIL * depth; continue; }
        Undo u; make_full(m, &u);
        int v;
        if (i == 0) v = -search(depth - 1, -beta, -alpha, ply + 1);
        else {
            int r = 0;
#if LMR == 0
            if (depth >= 3 && i >= 4 && quiet && m != killers[ply][0] && m != killers[ply][1]) r = (i >= 12 && depth >= 5) ? 2 : 1;
#elif LMR == 1
            (void)quiet;
#else
            if (depth >= 3 && i >= 3 && quiet && m != killers[ply][0] && m != killers[ply][1]) {
                r = 1 + (i >= 8) + (depth >= 6 && i >= 16);
                if (r > depth - 2) r = depth - 2;
            }
#endif
            v = -search(depth - 1 - r, -alpha - 1, -alpha, ply + 1);
            if (v > alpha && r) v = -search(depth - 1, -alpha - 1, -alpha, ply + 1);
            if (v > alpha && v < beta) v = -search(depth - 1, -beta, -alpha, ply + 1);
        }
        unmake(m, &u);
        if (stopflag) return 0;
        if (v > best) {
            best = v; bm = m;
            if (v > alpha) {
                alpha = v;
                if (v >= beta) {
                    if (quiet && m != PASS) {
                        history[stm][MFROM(m)][MTO(m)] += depth * depth;
                        if (killers[ply][0] != m) { killers[ply][1] = killers[ply][0]; killers[ply][0] = m; }
                    }
                    break;
                }
            }
        }
    }
    e->key = hashv; e->score = to_tt(best, ply); e->depth = depth; e->move = bm;
    e->flag = best >= beta ? TT_LOWER : (best > alpha0 ? TT_EXACT : TT_UPPER);
    return best;
}

static void move_str(Move m, char *buf) {
    if (m == PASS) { strcpy(buf, "pass"); return; }
    int f = MFROM(m), to = MTO(m);
    if (MBUILD(m)) sprintf(buf, "%c%d#", 'a' + f % 9, f / 9 + 1);
    else sprintf(buf, "%c%d-%c%d", 'a' + f % 9, f / 9 + 1, 'a' + to % 9, to / 9 + 1);
}

static Move rmoves[MAXMOVES]; static int rscore[MAXMOVES]; static int nroot;

static int lastdepth;
static void move_str(Move m, char *buf);
static void root_search(double ms) {
    t_limit = ms * TFRAC / 100.0; if (t_limit < 5) t_limit = 5;
    nroot = gen_moves(rmoves, 0);
    int tmp[MAXMOVES];
    /* initial static ordering */
    for (int i = 0; i < nroot; i++) {
        Undo u; make_full(rmoves[i], &u); rscore[i] = -qsearch(-INF, INF, 1); unmake(rmoves[i], &u);
    }
    stopflag = 0;
    for (int depth = 1; depth < 100; depth++) {
        /* sort by previous scores (stable) */
        for (int i = 1; i < nroot; i++) {
            Move m = rmoves[i]; int s = rscore[i]; int j = i - 1;
            while (j >= 0 && rscore[j] < s) { rmoves[j + 1] = rmoves[j]; rscore[j + 1] = rscore[j]; j--; }
            rmoves[j + 1] = m; rscore[j + 1] = s;
        }
        if (nroot == 1 && depth > 1 && elapsed_ms() > t_limit * 0.25) break;
        int done = 1;
        for (int i = 0; i < nroot; i++) {
            Undo u; make_full(rmoves[i], &u);
            int v;
#if ROOT_ASP
            if (depth >= 3 && rscore[i] > -WIN / 2 && rscore[i] < WIN / 2) {
                int w = ROOT_ASP, lo = rscore[i] - w, hi = rscore[i] + w;
                for (;;) {
                    v = -search(depth - 1, -hi, -lo, 1);
                    if (stopflag) break;
                    if (v <= lo) { w *= 4; lo = v - w; if (w > 5000) lo = -INF; }
                    else if (v >= hi) { w *= 4; hi = v + w; if (w > 5000) hi = INF; }
                    else break;
                }
            } else
#endif
            v = -search(depth - 1, -INF, INF, 1);
            unmake(rmoves[i], &u);
            if (stopflag) { done = 0;
#if PARTIAL
                if (i > 0) {
                    long sh = 0; int ns = 0;
                    for (int j = 0; j < i; j++)
                        if (tmp[j] > -WIN / 2 && tmp[j] < WIN / 2 && rscore[j] > -WIN / 2 && rscore[j] < WIN / 2) { sh += tmp[j] - rscore[j]; ns++; }
                    if (ns) sh /= ns;
                    for (int j = 0; j < nroot; j++) {
                        if (j < i) rscore[j] = tmp[j];
                        else if (rscore[j] > -WIN / 2 && rscore[j] < WIN / 2) rscore[j] += (int)sh;
                    }
                }
#endif
                break; }
            tmp[i] = v;
        }
        if (!done) {
            for (int i = 1; i < nroot; i++) {
                Move m = rmoves[i]; int s = rscore[i]; int j = i - 1;
                while (j >= 0 && rscore[j] < s) { rmoves[j + 1] = rmoves[j]; rscore[j + 1] = rscore[j]; j--; }
                rmoves[j + 1] = m; rscore[j + 1] = s;
            }
            break;
        }
        lastdepth = depth;
        for (int i = 0; i < nroot; i++) rscore[i] = tmp[i];
        if (getenv("MDEBUG")) { int b = 0; for (int i = 1; i < nroot; i++) if (tmp[i] > tmp[b]) b = i; char mb[16]; move_str(rmoves[b], mb); fprintf(stderr, "d%d %s %d t=%.0f\n", depth, mb, tmp[b], elapsed_ms()); }
        int allsolved = 1;
        for (int i = 0; i < nroot; i++) if (rscore[i] < WIN / 2 && rscore[i] > -WIN / 2) { allsolved = 0; break; }
        if (allsolved && depth > 1) { /* still sort */ }
        if (elapsed_ms() > t_limit * NEXTFRAC / 100.0) { depth++; /* sort then stop */
            for (int i = 1; i < nroot; i++) {
                Move m = rmoves[i]; int s = rscore[i]; int j = i - 1;
                while (j >= 0 && rscore[j] < s) { rmoves[j + 1] = rmoves[j]; rscore[j + 1] = rscore[j]; j--; }
                rmoves[j + 1] = m; rscore[j + 1] = s;
            }
            break;
        }
        if (allsolved) {
            for (int i = 1; i < nroot; i++) {
                Move m = rmoves[i]; int s = rscore[i]; int j = i - 1;
                while (j >= 0 && rscore[j] < s) { rmoves[j + 1] = rmoves[j]; rscore[j + 1] = rscore[j]; j--; }
                rmoves[j + 1] = m; rscore[j + 1] = s;
            }
            break;
        }
    }
}

static int out_score(int s) {
    if (s >= 0) return (s + 50) / 100;
    return -((-s + 50) / 100);
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: engine move|analyze \"<pos>\" <ms>\n"); return 1; }
    t_start = now_ms();
    double ms = argc >= 4 ? atof(argv[3]) : 1000;
    init_tables();
#ifdef TOOLS
    if (strcmp(argv[1], "featstdin") == 0) {
        static char line[512];
        while (fgets(line, sizeof line, stdin)) {
            char *bar = strchr(line, 124); if (!bar) continue; *bar = 0; line[strcspn(bar + 1, "\r\n") + (bar + 1 - line)] = 0;
            parse_pos(line);
            int f[NF]; compute_feats(f);
            printf("%s %d", bar + 1 + strspn(bar + 1, " "), wallsc[0] - wallsc[1]);
            for (int i = 0; i < NF; i++) printf(" %d", f[i]);
            printf(" %d\n", troops[0] + troops[1]);
        }
        return 0;
    }
#endif
    if (strcmp(argv[1], "feat") == 0) {
        parse_pos(argv[2]);
        int f[NF]; compute_feats(f);
        printf("%d", wallsc[0] - wallsc[1]);
        for (int i = 0; i < NF; i++) printf(" %d", f[i]);
        printf("\n");
        return 0;
    }
    tt = calloc((size_t)1 << TTBITS, sizeof(TTE));
    if (!tt) return 1;
    parse_pos(argv[2]);
    if (strcmp(argv[1], "legal") == 0) {
        Move ml[MAXMOVES]; int n = gen_moves(ml, 0); char b[16];
        for (int i = 0; i < n; i++) { move_str(ml[i], b); printf("%s\n", b); }
        return 0;
    }
    root_search(ms);
    char buf[16];
    if (getenv("MDEBUG")) fprintf(stderr, "depth %d nodes %ld time %.0f\n", lastdepth, nodes, elapsed_ms());
    if (strcmp(argv[1], "analyze") == 0) {
        for (int i = 0; i < nroot; i++) { move_str(rmoves[i], buf); printf("%s %d\n", buf, out_score(rscore[i])); }
    } else {
        move_str(rmoves[0], buf); printf("%s\n", buf);
    }
    return 0;
}

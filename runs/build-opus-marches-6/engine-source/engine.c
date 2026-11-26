/* Marches engine: iterative-deepening alpha-beta with TT and capture quiescence. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <math.h>
#include "weights.h"
#include "book.h"

typedef uint64_t u64;

/* cell codes: 0 empty; Blue troop n -> n (1..4); Blue wall 5;
   Red troop n -> 8+n (9..12); Red wall 13 */
#define BW 5
#define RW 13
#define ISTROOP(p, s) ((s) == 0 ? ((p) >= 1 && (p) <= 4) : ((p) >= 9 && (p) <= 12))
#define OWNER(p) ((p) >= 8 ? 1 : 0)

#define INF 100000000
#define MATE 3000000
#define MATE_TH 2000000

static int8_t bd[81];
static int side;
static u64 hkey;
static int evalsum;            /* blue minus red, centipoints */
static int ntroops[2];
static u64 zob[14][81], zside;
static int val[14][81];        /* signed (blue +) */
static int phv[14][81];        /* phase table, unsigned per owner */
static int phs[2];

static int KFRAC = 55;         /* percent of forward potential credited */

static int bestrow[10][5];
static int bestrec(int r, int n) {
    if (n == 0) return r;
    int b = r;
    if (r + n <= 9) { int v = bestrec(r + n, n - 1); if (v > b) b = v; }
    { int v = bestrec(r, n - 1); if (v > b) b = v; }
    if (r - n >= 1) { int v = bestrec(r - n, n - 1); if (v > b) b = v; }
    return b;
}

static void init_tables(void) {
    u64 s = 0x9E3779B97F4A7C15ULL;
    for (int p = 0; p < 14; p++)
        for (int q = 0; q < 81; q++) {
            s ^= s << 13; s ^= s >> 7; s ^= s << 17;
            zob[p][q] = s * 0x2545F4914F6CDD1DULL;
        }
    s ^= s << 13; s ^= s >> 7; s ^= s << 17;
    zside = s;
    for (int r = 1; r <= 9; r++)
        for (int n = 0; n <= 4; n++) bestrow[r][n] = bestrec(r, n);
    memset(val, 0, sizeof val);
    for (int q = 0; q < 81; q++) {
        int y = q / 9 + 1; /* board row 1..9 */
        int rb = y, rr = 10 - y;
        int mc = q % 9 < 4 ? q % 9 : 8 - q % 9;
        val[BW][q] = WPST[rb - 1][mc];
        val[RW][q] = -WPST[rr - 1][mc];
        for (int n = 1; n <= 4; n++) {
            val[n][q] = TPST[n - 1][rb - 1][mc];
            val[8 + n][q] = -TPST[n - 1][rr - 1][mc];
            phv[n][q] = TPH[n - 1][rb - 1];
            phv[8 + n][q] = TPH[n - 1][rr - 1];
        }
    }
}

static void recompute(void) {
    hkey = 0; evalsum = 0; phs[0] = phs[1] = 0; ntroops[0] = ntroops[1] = 0;
    for (int q = 0; q < 81; q++) {
        int p = bd[q];
        if (!p) continue;
        hkey ^= zob[p][q];
        evalsum += val[p][q]; phs[OWNER(p)] += phv[p][q];
        if (p >= 1 && p <= 4) ntroops[0]++;
        if (p >= 9 && p <= 12) ntroops[1]++;
    }
    if (side) hkey ^= zside;
}

/* move: from | to<<7 | flag<<14 ; flag 1 = build ; PASS special */
#define PASS 0x3FFFF
#define MFROM(m) ((m) & 127)
#define MTO(m) (((m) >> 7) & 127)
#define MBUILD(m) (((m) >> 14) & 1)

static const int DX[8] = {1, 1, 0, -1, -1, -1, 0, 1};
static const int DY[8] = {0, 1, 1, 1, 0, -1, -1, -1};

static int gen_moves(int *mv, int caponly) {
    int n = 0;
    if (ntroops[side] == 0) {
        if (!caponly) mv[n++] = PASS;
        return n;
    }
    for (int q = 0; q < 81; q++) {
        int p = bd[q];
        if (!ISTROOP(p, side)) continue;
        int k = side ? p - 8 : p;
        int x = q % 9, y = q / 9;
        for (int d = 0; d < 8; d++) {
            int tx = x + DX[d] * k, ty = y + DY[d] * k;
            if (tx < 0 || tx > 8 || ty < 0 || ty > 8) continue;
            int ok = 1;
            for (int i = 1; i < k; i++) {
                if (bd[(y + DY[d] * i) * 9 + x + DX[d] * i]) { ok = 0; break; }
            }
            if (!ok) continue;
            int t = ty * 9 + tx;
            int c = bd[t];
            if (c == 0) { if (!caponly) mv[n++] = q | (t << 7); }
            else if (ISTROOP(c, side ^ 1)) mv[n++] = q | (t << 7);
        }
        if (!caponly) mv[n++] = q | (q << 7) | (1 << 14);
    }
    return n;
}

typedef struct { int8_t moved, cap; } Undo;

static void make(int m, Undo *u) {
    if (m == PASS) { side ^= 1; hkey ^= zside; return; }
    int f = MFROM(m), t = MTO(m);
    int p = bd[f];
    u->moved = p;
    if (MBUILD(m)) {
        int w = side ? RW : BW;
        hkey ^= zob[p][f] ^ zob[w][f];
        evalsum += val[w][f] - val[p][f]; phs[side] -= phv[p][f];
        bd[f] = w; ntroops[side]--;
        u->cap = 0;
    } else {
        int c = bd[t];
        u->cap = c;
        if (c) { hkey ^= zob[c][t]; evalsum -= val[c][t]; phs[side ^ 1] -= phv[c][t]; ntroops[side ^ 1]--; }
        int k = side ? p - 8 : p;
        int np;
        if (k == 1) { np = side ? RW : BW; ntroops[side]--; }
        else np = p - 1;
        hkey ^= zob[p][f] ^ zob[np][t];
        evalsum += val[np][t] - val[p][f]; phs[side] += phv[np][t] - phv[p][f];
        bd[f] = 0; bd[t] = np;
    }
    side ^= 1; hkey ^= zside;
}

static void unmake(int m, Undo *u) {
    side ^= 1; hkey ^= zside;
    if (m == PASS) return;
    int f = MFROM(m), t = MTO(m);
    int p = u->moved;
    if (MBUILD(m)) {
        int w = bd[f];
        hkey ^= zob[p][f] ^ zob[w][f];
        evalsum -= val[w][f] - val[p][f]; phs[side] += phv[p][f];
        bd[f] = p; ntroops[side]++;
    } else {
        int np = bd[t];
        if (np == BW || np == RW) ntroops[side]++;
        hkey ^= zob[p][f] ^ zob[np][t];
        evalsum -= val[np][t] - val[p][f]; phs[side] -= phv[np][t] - phv[p][f];
        bd[f] = p; bd[t] = u->cap;
        int c = u->cap;
        if (c) { hkey ^= zob[c][t]; evalsum += val[c][t]; phs[side ^ 1] += phv[c][t]; ntroops[side ^ 1]++; }
    }
}

static inline int gameover(void) { return ntroops[0] == 0 && ntroops[1] == 0; }

static int terminal_score(void) {
    int d = 0; /* blue - red points */
    for (int q = 0; q < 81; q++) { if (bd[q] == BW) d += q / 9 + 1; else if (bd[q] == RW) d -= 9 - q / 9; }
    int dm = side ? -d : d;
    int win = side == 0 ? (dm > 0) : (dm >= 0);
    return win ? MATE + dm * 100 : -MATE + dm * 100;
}

static int mobw = 0, attw = 0, attw2 = 0, attw3 = 0, tempo = 230;
static int nullr = 2, lmrmode = 2, qdepth = 6;
static int lmrtab[64][200];
static int nullok[130];
static int evaluate(void) {
    int pb = phs[0] * (18 - ntroops[1]) / 18 - phs[1] * (18 - ntroops[0]) / 18;
    if (!mobw && !attw && !attw2) return (side ? -(evalsum + pb) : evalsum + pb) + tempo;
    int e = side ? -(evalsum + pb) : evalsum + pb;
    int mob[2] = {0, 0}, att[2] = {0, 0}, attv[2] = {0, 0};
    for (int q = 0; q < 81; q++) {
        int p = bd[q];
        if (!p || p == BW || p == RW) continue;
        int s = OWNER(p), k = s ? p - 8 : p;
        int x = q % 9, y = q / 9;
        for (int d = 0; d < 8; d++) {
            int tx = x + DX[d] * k, ty = y + DY[d] * k;
            if ((unsigned)tx > 8 || (unsigned)ty > 8) continue;
            int ok = 1;
            for (int i = 1; i < k; i++)
                if (bd[(y + DY[d] * i) * 9 + x + DX[d] * i]) { ok = 0; break; }
            if (!ok) continue;
            int c = bd[ty * 9 + tx];
            if (c == 0) mob[s]++;
            else if (ISTROOP(c, s ^ 1)) { mob[s]++; att[s ^ 1]++; attv[s] += abs(val[c][ty * 9 + tx]); }
        }
    }
    return e + tempo + mobw * (mob[side] - mob[side ^ 1]) + attw * att[side] + attw2 * att[side ^ 1] + attw3 * attv[side] / 100;
}

/* ---------------- TT ---------------- */
typedef struct { u64 key; int32_t score; int32_t move; int8_t depth; int8_t flag; } TTE;
#define TTBITS 22
static TTE *tt;
enum { TT_EXACT = 1, TT_LOWER = 2, TT_UPPER = 3 };

/* ---------------- time ---------------- */
static double t_start, t_limit;
static long nodes, cut_first, cut_total, cut_idx;
static int stop_flag;
static double now(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}
static inline void check_time(void) {
    if ((++nodes & 1023) == 0 && now() - t_start > t_limit) stop_flag = 1;
}

static int history[81][81];
static int killers[128][2];

static int move_delta(int m) {
    if (m == PASS) return 0;
    int f = MFROM(m), t = MTO(m), p = bd[f];
    int s = side ? -1 : 1;
    if (MBUILD(m)) { int w = side ? RW : BW; return s * (val[w][f] - val[p][f]); }
    int c = bd[t];
    int k = side ? p - 8 : p;
    int np = k == 1 ? (side ? RW : BW) : p - 1;
    return s * (val[np][t] - val[p][f] - (c ? val[c][t] : 0));
}

static void order(int *mv, int n, int ttm, int ply) {
    int sc[200];
    for (int i = 0; i < n; i++) {
        int m = mv[i];
        int s;
        if (m == ttm) s = 1 << 29;
        else {
            s = move_delta(m) * 64;
            if (m != PASS && !MBUILD(m) && bd[MTO(m)]) s += 1 << 24;
            else if (ply < 128 && (m == killers[ply][0] || m == killers[ply][1])) s += 1 << 23;
            if (m != PASS) s += history[MFROM(m)][MTO(m)];
        }
        sc[i] = s;
    }
    for (int i = 1; i < n; i++) {
        int m = mv[i], s = sc[i], j = i - 1;
        while (j >= 0 && sc[j] < s) { mv[j + 1] = mv[j]; sc[j + 1] = sc[j]; j--; }
        mv[j + 1] = m; sc[j + 1] = s;
    }
}

static int qsearch(int alpha, int beta, int qd) {
    check_time();
    if (gameover()) return terminal_score();
    int stand = evaluate();
    if (stand >= beta || qd <= 0) return stand;
    if (stand > alpha) alpha = stand;
    int mv[200];
    int n = gen_moves(mv, 1);
    if (n == 0) return stand;
    order(mv, n, 0, 127);
    for (int i = 0; i < n; i++) {
        Undo u;
        make(mv[i], &u);
        int s = -qsearch(-beta, -alpha, qd - 1);
        unmake(mv[i], &u);
        if (stop_flag) return 0;
        if (s > alpha) { alpha = s; if (s >= beta) break; }
    }
    return alpha;
}

static int search(int depth, int alpha, int beta, int ply) {
    check_time();
    if (stop_flag) return 0;
    if (gameover()) return terminal_score();
    if (depth <= 0) return qsearch(alpha, beta, qdepth);
    TTE *e = &tt[hkey & ((1u << TTBITS) - 1)];
    int ttm = 0;
    if (e->key == hkey) {
        ttm = e->move;
        if (e->depth >= depth) {
            int s = e->score;
            if (e->flag == TT_EXACT) return s;
            if (e->flag == TT_LOWER && s >= beta) return s;
            if (e->flag == TT_UPPER && s <= alpha) return s;
        }
    }
    if (nullr && depth >= 3 && ply < 128 && nullok[ply] && beta < MATE_TH && beta > -MATE_TH
        && ntroops[side] >= 3 && ntroops[side ^ 1] >= 1 && evaluate() >= beta) {
        side ^= 1; hkey ^= zside; nullok[ply + 1] = 0;
        int s = -search(depth - 1 - nullr, -beta, -beta + 1, ply + 1);
        side ^= 1; hkey ^= zside; nullok[ply + 1] = 1;
        if (stop_flag) return 0;
        if (s >= beta) return s;
    }
    if (ply < 128) nullok[ply + 1] = 1;
    int mv[200];
    int n = gen_moves(mv, 0);
    order(mv, n, ttm, ply);
    int a0 = alpha, best = -INF, bm = 0;
    for (int i = 0; i < n; i++) {
        int m = mv[i];
        Undo u;
        make(m, &u);
        int s;
        if (i == 0) s = -search(depth - 1, -beta, -alpha, ply + 1);
        else {
            int r = 0;
            if (lmrmode == 0) { if (depth >= 3 && i >= 6 && !u.cap && m != PASS) r = 1; }
            else if (depth >= 3 && i >= 3 && !u.cap && m != PASS) {
                r = lmrtab[depth < 63 ? depth : 63][i];
                if (r > depth - 2) r = depth - 2;
            }
            s = -search(depth - 1 - r, -alpha - 1, -alpha, ply + 1);
            if (!stop_flag && s > alpha && (r || s < beta))
                s = -search(depth - 1, -beta, -alpha, ply + 1);
        }
        unmake(m, &u);
        if (stop_flag) return 0;
        if (s > best) {
            best = s; bm = m;
            if (s > alpha) {
                alpha = s;
                if (s >= beta) {
                    cut_total++; if (i == 0) cut_first++; cut_idx += i;
                    if (m != PASS && !u.cap) {
                        history[MFROM(m)][MTO(m)] += depth * depth;
                        if (history[MFROM(m)][MTO(m)] > (1 << 20)) {
                            for (int a = 0; a < 81; a++) for (int b = 0; b < 81; b++) history[a][b] >>= 1;
                        }
                        if (ply < 128 && killers[ply][0] != m) { killers[ply][1] = killers[ply][0]; killers[ply][0] = m; }
                    }
                    break;
                }
            }
        }
    }
    e->key = hkey; e->score = best; e->move = bm; e->depth = depth;
    e->flag = best >= beta ? TT_LOWER : (best > a0 ? TT_EXACT : TT_UPPER);
    return best;
}

/* ---------------- root ---------------- */
static int rmv[200], rsc[200], rn;

static void move_str(int m, char *buf) {
    if (m == PASS) { strcpy(buf, "pass"); return; }
    int f = MFROM(m), t = MTO(m);
    if (MBUILD(m)) sprintf(buf, "%c%d#", 'a' + f % 9, f / 9 + 1);
    else sprintf(buf, "%c%d-%c%d", 'a' + f % 9, f / 9 + 1, 'a' + t % 9, t / 9 + 1);
}

static void sort_root(void) {
    for (int i = 1; i < rn; i++) {
        int m = rmv[i], s = rsc[i], j = i - 1;
        while (j >= 0 && rsc[j] < s) { rmv[j + 1] = rmv[j]; rsc[j + 1] = rsc[j]; j--; }
        rmv[j + 1] = m; rsc[j + 1] = s;
    }
}

static double phase_a_frac = 0.7;

/* Phase B: exact scores for every root move by iterative deepening. Returns last completed depth. */
static int exact_phase(double hard, double soft, int maxdepth) {
    t_limit = hard;
    int last = 0;
    for (int depth = 1; depth <= maxdepth; depth++) {
        int nsc[200];
        int done = 0;
        for (int i = 0; i < rn; i++) {
            Undo u; make(rmv[i], &u);
            int prev = rsc[i], s;
            if (prev > MATE_TH || prev < -MATE_TH) s = -search(depth - 1, -INF, INF, 1);
            else {
                int lo = prev - 60, hi = prev + 60;
                s = -search(depth - 1, -hi, -lo, 1);
                if (!stop_flag && (s <= lo || s >= hi)) s = -search(depth - 1, -INF, INF, 1);
            }
            unmake(rmv[i], &u);
            if (stop_flag) break;
            nsc[i] = s; done++;
        }
        if (stop_flag && done > 0 && done < rn) {
            /* partial iteration: shift unsearched scores by the mean change seen on searched moves */
            long sum = 0; int cnt = 0;
            for (int i = 0; i < done; i++)
                if (abs(nsc[i]) < MATE_TH && abs(rsc[i]) < MATE_TH) { sum += nsc[i] - rsc[i]; cnt++; }
            if (cnt) {
                int delta = (int)(sum / cnt);
                for (int i = done; i < rn; i++) if (abs(rsc[i]) < MATE_TH) rsc[i] += delta;
            }
        }
        for (int i = 0; i < done; i++) rsc[i] = nsc[i];
        sort_root();
        if (stop_flag) break;
        last = depth;
        int allmate = 1;
        for (int i = 0; i < rn; i++) if (rsc[i] < MATE_TH && rsc[i] > -MATE_TH) { allmate = 0; break; }
        if (getenv("MDEBUG")) fprintf(stderr, "B depth %d best %d t %.3f\n", depth, rsc[0], now() - t_start);
        if (allmate && depth > 2) return 1000;
        if (now() - t_start > soft) break;
    }
    return last;
}

/* Phase A: PVS at the root to choose the move. Returns completed depth; sets *bm, *bs. */
static int pvs_phase(double hard, double soft, int *bm, int *bs) {
    t_limit = hard;
    int mv[200], n = rn;
    memcpy(mv, rmv, sizeof(int) * n);
    int best = mv[0], bsc = rsc[0], last = 0;
    for (int depth = 1; depth < 100; depth++) {
        int alpha, beta = INF, cur = -INF, curm = best;
        /* first move with aspiration */
        {
            Undo u; make(mv[0], &u);
            int lo = bsc - 60, hi = bsc + 60, s;
            if (bsc > MATE_TH || bsc < -MATE_TH) { lo = -INF; hi = INF; }
            s = -search(depth - 1, -hi, -lo, 1);
            if (!stop_flag && (s <= lo || s >= hi)) s = -search(depth - 1, -INF, INF, 1);
            unmake(mv[0], &u);
            if (stop_flag) break;
            cur = s; curm = mv[0];
        }
        alpha = cur;
        int complete = 1;
        for (int i = 1; i < n; i++) {
            Undo u; make(mv[i], &u);
            int s = -search(depth - 1, -alpha - 1, -alpha, 1);
            if (!stop_flag && s > alpha) s = -search(depth - 1, -beta, -alpha, 1);
            unmake(mv[i], &u);
            if (stop_flag) { complete = 0; break; }
            if (s > alpha) {
                alpha = s; cur = s; curm = mv[i];
                /* move to front */
                int m = mv[i];
                memmove(mv + 1, mv, sizeof(int) * i);
                mv[0] = m;
            }
        }
        best = curm; bsc = cur;
        if (complete) last = depth;
        if (getenv("MDEBUG")) fprintf(stderr, "A depth %d best %d complete %d t %.3f\n", depth, bsc, complete, now() - t_start);
        if (!complete) break;
        if (bsc > MATE_TH || bsc < -MATE_TH) { if (depth > 2) break; }
        if (now() - t_start > soft) break;
    }
    *bm = best; *bs = bsc;
    return last;
}

static void root_search(double ms) {
    rn = gen_moves(rmv, 0);
    for (int i = 0; i < rn; i++) {
        Undo u; make(rmv[i], &u);
        rsc[i] = gameover() ? -terminal_score() : -qsearch(-INF, INF, 6);
        unmake(rmv[i], &u);
    }
    sort_root();
    if (rn <= 1) return;
    double total = ms * 0.001 * 0.80 - 0.015;
    if (total < 0.005) total = 0.005;
    if (phase_a_frac <= 0) { exact_phase(total, ms * 0.001 * 0.55, 1000); return; }
    int bm, bs;
    int dA = pvs_phase(total * phase_a_frac, total * phase_a_frac * 0.6, &bm, &bs);
    stop_flag = 0;
    double used = now() - t_start;
    double remain = total - used;
    int dB = exact_phase(used + remain, used + remain * 0.6, dA > 0 ? dA : 1000);
    if (dB >= dA || dA == 0) return;
    /* combine: best move from phase A with its score; others from phase B shifted to A's depth */
    int bi = 0;
    for (int i = 0; i < rn; i++) if (rmv[i] == bm) bi = i;
    int delta = 0;
    if (abs(bs) < MATE_TH && abs(rsc[bi]) < MATE_TH) delta = bs - rsc[bi];
    int top = bs;
    for (int i = 0; i < rn; i++) {
        if (i == bi) continue;
        int s = rsc[i];
        if (abs(s) < MATE_TH) s += delta;
        rsc[i] = s;
        if (s > top) top = s;
    }
    /* the chosen move must head the list: if a shallower score of another move is higher,
       lift the chosen move's score to that level rather than flattening the others */
    rsc[bi] = top;
    sort_root();
    if (rmv[0] != bm) { /* tie safety */
        for (int i = 0; i < rn; i++) if (rmv[i] == bm) { int t = rsc[i]; rsc[i] = rsc[0]; rsc[0] = t; rmv[i] = rmv[0]; rmv[0] = bm; break; }
    }
}

static int out_score(int s) {
    if (s > MATE_TH) { int dm = (s - MATE) / 100; return 30001 + (dm > 0 ? dm : 0); }
    if (s < -MATE_TH) { int dm = (s + MATE) / 100; return -30001 + (dm < 0 ? dm : 0); }
    return s >= 0 ? (s + 50) / 100 : -((-s + 50) / 100);
}

static int parse(const char *s) {
    int y = 8, x = 0;
    memset(bd, 0, sizeof bd);
    const char *c = s;
    for (; *c && *c != ' '; c++) {
        if (*c == '/') { y--; x = 0; continue; }
        if (x > 8 || y < 0) return 0;
        int p = 0;
        switch (*c) {
            case '.': p = 0; break;
            case 'A': p = 1; break; case 'B': p = 2; break; case 'C': p = 3; break; case 'D': p = 4; break;
            case 'W': p = BW; break;
            case 'a': p = 9; break; case 'b': p = 10; break; case 'c': p = 11; break; case 'd': p = 12; break;
            case 'w': p = RW; break;
            default: return 0;
        }
        bd[y * 9 + x] = p; x++;
    }
    while (*c == ' ') c++;
    side = (*c == 'R' || *c == 'r') ? 1 : 0;
    recompute();
    return 1;
}

static void pos_str(char *o) {
    const char *map = ".ABCDW..abcdw";
    int k = 0;
    for (int y = 8; y >= 0; y--) {
        for (int x = 0; x < 9; x++) { int p = bd[y * 9 + x]; o[k++] = p >= 8 ? map[p - 1] : map[p]; }
        if (y) o[k++] = '/';
    }
    o[k++] = ' '; o[k++] = side ? 'R' : 'B'; o[k] = 0;
}

static int selfplay(int seed, double ms, int randplies) {
    if (getenv("KFRAC")) KFRAC = atoi(getenv("KFRAC"));
    init_tables();
    tt = calloc((size_t)1 << TTBITS, sizeof(TTE));
    parse("ddddddddd/ddddddddd/........./........./........./........./........./DDDDDDDDD/DDDDDDDDD B");
    srand(seed * 7919 + 13);
    char buf[128];
    int ply = 0;
    while (!gameover()) {
        int mv[200], n = gen_moves(mv, 0), m;
        int cm[200]; int caps = gen_moves(cm, 1);
        n = gen_moves(mv, 0);
        if (ply < randplies || rand() % 100 < 3) m = mv[rand() % n];
        else {
            if (!caps) { pos_str(buf); printf("%s\n", buf); }
            t_start = now(); stop_flag = 0; nodes = 0;
            root_search(ms); m = rmv[0];
        }
        Undo u; make(m, &u); ply++;
        { int e0 = evalsum, p0 = phs[0], p1 = phs[1]; u64 h0 = hkey; recompute();
          if (e0 != evalsum || p0 != phs[0] || p1 != phs[1] || h0 != hkey) { fprintf(stderr, "INCONSISTENT\n"); exit(3); } }
    }
    int d = 0;
    for (int q = 0; q < 81; q++) { if (bd[q] == BW) d += q / 9 + 1; else if (bd[q] == RW) d -= 9 - q / 9; }
    printf("RESULT %d\n", d);
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: engine move|analyze \"<pos>\" <ms>\n"); return 1; }
    t_start = now();
    if (strcmp(argv[1], "selfplay") == 0) return selfplay(atoi(argv[2]), atof(argv[3]), argc > 4 ? atoi(argv[4]) : 4);
    double ms = argc > 3 ? atof(argv[3]) : 1000;
    if (ms < 10) ms = 10;
    if (getenv("KFRAC")) KFRAC = atoi(getenv("KFRAC"));
    if (getenv("PAF")) phase_a_frac = atof(getenv("PAF"));
    if (getenv("QD")) qdepth = atoi(getenv("QD"));
    if (getenv("NULLR")) nullr = atoi(getenv("NULLR"));
    if (getenv("LMR")) lmrmode = atoi(getenv("LMR"));
    for (int d = 1; d < 64; d++) for (int i = 1; i < 200; i++) {
        double r = 0.3 + log((double)d) * log((double)i) / (lmrmode == 2 ? 1.8 : 2.5);
        lmrtab[d][i] = r < 1 ? 1 : (int)r;
    }
    for (int i = 0; i < 130; i++) nullok[i] = 1;
    if (getenv("MOBW")) mobw = atoi(getenv("MOBW"));
    if (getenv("ATTW")) attw = atoi(getenv("ATTW"));
    if (getenv("TEMPOV")) tempo = atoi(getenv("TEMPOV"));
    if (getenv("ATTW3")) attw3 = atoi(getenv("ATTW3"));
    if (getenv("ATTW2")) attw2 = atoi(getenv("ATTW2"));
    init_tables();
    if (!parse(argv[2])) { fprintf(stderr, "bad position\n"); return 1; }
    tt = calloc((size_t)1 << TTBITS, sizeof(TTE));
    if (!tt) return 1;
    if (gameover()) { printf("pass\n"); return 0; }
    {
        char ps[128]; pos_str(ps);
        for (size_t b = 0; b < sizeof BOOK / sizeof BOOK[0]; b++) {
            if (strcmp(ps, BOOK[b][0]) == 0) {
                const char *a = BOOK[b][1];
                if (strcmp(argv[1], "analyze") == 0) printf("%s\n", a);
                else { const char *sp = strchr(a, ' '); printf("%.*s\n", (int)(sp - a), a); }
                return 0;
            }
        }
    }
    root_search(ms);
    char buf[16];
    if (strcmp(argv[1], "analyze") == 0) {
        for (int i = 0; i < rn; i++) { move_str(rmv[i], buf); printf("%s %d\n", buf, out_score(rsc[i])); }
    } else {
        move_str(rmv[0], buf); printf("%s\n", buf);
    }
    return 0;
}

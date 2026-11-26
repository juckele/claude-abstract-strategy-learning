/* Marches engine: alpha-beta with iterative deepening, TT, quiescence. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>

/* tuning/debug parameters are only read from the environment in development mode */
static const char *dev_getenv(const char *name) {
    static int dev = -1;
    if (dev < 0) dev = getenv("MARCHES_DEV") != NULL;
    return dev ? getenv(name) : NULL;
}

#define INF 100000000
#define WINBASE 3000100   /* internal units: 1 point = 100 */
#define MAXPLY 128
#define MAXMOVES 400

typedef uint16_t Move; /* from | to<<7 | flag<<14 ; flag 1=build, 2=pass */
#define MV(f, t, fl) ((Move)((f) | ((t) << 7) | ((fl) << 14)))
#define MFROM(m) ((m) & 127)
#define MTO(m) (((m) >> 7) & 127)
#define MFLAG(m) ((m) >> 14)
#define PASSMOVE MV(0, 0, 2)

static int8_t bd[81];
static int stm; /* 0 blue, 1 red */
static int ntroops[2];
static uint64_t hashkey;
static uint64_t zob[81][11], zside;

static const int DR[8] = {1, 1, 0, -1, -1, -1, 0, 1};
static const int DC[8] = {0, 1, 1, 1, 0, -1, -1, -1};

/* eval parameters */
static double ITERSTOP = 0.6;
static int LMRF = 1;
static int NULLMOVE = 1, QDELTA = 600;
static int usettab = 1, ttab[5][10] = {{0,0,0,0,0,0,0,0,0,0},{0,197,596,754,846,849,885,956,1095,1166},{0,634,769,662,701,904,992,910,1031,1071},{0,699,785,390,520,1039,1008,910,1040,1170},{0,353,470,390,520,650,780,910,1040,1170}};
static int TROW1 = 130, THREAT = 0;
static int W_POT = 0, TROW = 130, TBASE = 0, TN = 0;
static int TEMPO = 331, TEMPOLATE = -402, TDLATE = -323;
static int potf[5][10];     /* best reachable relative row */

static int zi(int p) { return p + 5; }

static void init_tables(void) {
    uint64_t s = 0x9E3779B97F4A7C15ULL;
    for (int i = 0; i < 81; i++)
        for (int j = 0; j < 11; j++) {
            s ^= s << 13; s ^= s >> 7; s ^= s << 17;
            zob[i][j] = s * 0x2545F4914F6CDD1DULL;
        }
    s ^= s << 13; s ^= s >> 7; s ^= s << 17;
    zside = s;
    for (int r = 1; r <= 9; r++) potf[0][r] = r;
    for (int n = 1; n <= 4; n++)
        for (int r = 1; r <= 9; r++) {
            int b = r;
            int ds[3] = {n, 0, -n};
            for (int k = 0; k < 3; k++) {
                int nr = r + ds[k];
                if (nr >= 1 && nr <= 9 && potf[n - 1][nr] > b) b = potf[n - 1][nr];
            }
            potf[n][r] = b;
        }
}

static int parse_pos(const char *s) {
    int idx = 0;
    memset(bd, 0, sizeof bd);
    int row = 8, col = 0;
    for (; *s && *s != ' '; s++) {
        char c = *s;
        if (c == '/') { row--; col = 0; continue; }
        if (row < 0 || col > 8) return 0;
        int v = 0;
        switch (c) {
            case '.': v = 0; break;
            case 'A': v = 1; break; case 'B': v = 2; break; case 'C': v = 3; break; case 'D': v = 4; break;
            case 'W': v = 5; break;
            case 'a': v = -1; break; case 'b': v = -2; break; case 'c': v = -3; break; case 'd': v = -4; break;
            case 'w': v = -5; break;
            default: return 0;
        }
        bd[row * 9 + col] = (int8_t)v;
        col++; idx++;
    }
    while (*s == ' ') s++;
    stm = (*s == 'R' || *s == 'r') ? 1 : 0;
    ntroops[0] = ntroops[1] = 0;
    hashkey = 0;
    for (int i = 0; i < 81; i++) {
        int p = bd[i];
        if (p >= 1 && p <= 4) ntroops[0]++;
        if (p <= -1 && p >= -4) ntroops[1]++;
        if (p) hashkey ^= zob[i][zi(p)];
    }
    if (stm) hashkey ^= zside;
    return idx == 81;
}

static void move_str(Move m, char *buf) {
    if (MFLAG(m) == 2) { strcpy(buf, "pass"); return; }
    int f = MFROM(m), t = MTO(m);
    if (MFLAG(m) == 1) { sprintf(buf, "%c%d#", 'a' + f % 9, f / 9 + 1); return; }
    sprintf(buf, "%c%d-%c%d", 'a' + f % 9, f / 9 + 1, 'a' + t % 9, t / 9 + 1);
}

/* generate moves; if caponly only captures */
static int gen_moves(Move *ml, int caponly) {
    int n = 0;
    int sgn = stm ? -1 : 1;
    if (ntroops[stm] == 0) {
        if (!caponly) ml[n++] = PASSMOVE;
        return n;
    }
    for (int sq = 0; sq < 81; sq++) {
        int p = bd[sq] * sgn;
        if (p < 1 || p > 4) continue;
        int r = sq / 9, c = sq % 9;
        for (int d = 0; d < 8; d++) {
            int tr = r + DR[d] * p, tc = c + DC[d] * p;
            if (tr < 0 || tr > 8 || tc < 0 || tc > 8) continue;
            int ok = 1;
            for (int k = 1; k < p; k++) {
                if (bd[(r + DR[d] * k) * 9 + c + DC[d] * k]) { ok = 0; break; }
            }
            if (!ok) continue;
            int t = tr * 9 + tc;
            int q = bd[t] * sgn;
            if (q == 0) { if (!caponly) ml[n++] = MV(sq, t, 0); }
            else if (q <= -1 && q >= -4) ml[n++] = MV(sq, t, 0);
        }
        if (!caponly) ml[n++] = MV(sq, sq, 1);
    }
    return n;
}

typedef struct { int8_t moved, captured; } Undo;

static int evs; /* incremental material eval, blue - red */
static int cval[11][81];
#define ADDP(sq, p) do { hashkey ^= zob[sq][zi(p)]; evs += cval[zi(p)][sq]; } while (0)
#define REMP(sq, p) do { hashkey ^= zob[sq][zi(p)]; evs -= cval[zi(p)][sq]; } while (0)

static void make_move(Move m, Undo *u) {
    int fl = MFLAG(m);
    int sgn = stm ? -1 : 1;
    if (fl == 2) {
        u->moved = 0; u->captured = 0;
    } else if (fl == 1) {
        int f = MFROM(m);
        u->moved = bd[f]; u->captured = 0;
        REMP(f, bd[f]);
        bd[f] = (int8_t)(5 * sgn);
        ADDP(f, bd[f]);
        ntroops[stm]--;
    } else {
        int f = MFROM(m), t = MTO(m);
        int p = bd[f];
        u->moved = (int8_t)p; u->captured = bd[t];
        REMP(f, p);
        bd[f] = 0;
        if (bd[t]) { REMP(t, bd[t]); ntroops[stm ^ 1]--; }
        int np = p * sgn - 1;
        if (np == 0) { np = 5; ntroops[stm]--; }
        bd[t] = (int8_t)(np * sgn);
        ADDP(t, bd[t]);
    }
    stm ^= 1;
    hashkey ^= zside;
}

static void unmake_move(Move m, const Undo *u) {
    stm ^= 1;
    hashkey ^= zside;
    int fl = MFLAG(m);
    if (fl == 2) return;
    if (fl == 1) {
        int f = MFROM(m);
        REMP(f, bd[f]);
        bd[f] = u->moved;
        ADDP(f, bd[f]);
        ntroops[stm]++;
    } else {
        int f = MFROM(m), t = MTO(m);
        int np = bd[t];
        if (np == 5 || np == -5) ntroops[stm]++;
        REMP(t, np);
        bd[t] = u->captured;
        if (u->captured) { ADDP(t, u->captured); ntroops[stm ^ 1]++; }
        bd[f] = u->moved;
        ADDP(f, u->moved);
    }
}

static int final_diff(void) { /* blue - red points */
    int s = 0;
    for (int i = 0; i < 81; i++) {
        if (bd[i] == 5) s += i / 9 + 1;
        else if (bd[i] == -5) s -= 9 - i / 9;
    }
    return s;
}

static int terminal_score(int ply) {
    (void)ply;
    int d = final_diff();
    int bluewin = d > 0;
    int margin = d > 0 ? d : -d;
    int v = WINBASE + margin * 100;
    int blue_v = bluewin ? v : -v;
    return stm == 0 ? blue_v : -blue_v;
}

static int cell_value(int p, int i) {
    if (!p) return 0;
    int r = i / 9 + 1;
    if (p == 5) return r * 100;
    if (p == -5) return -(10 - r) * 100;
    if (usettab && p >= -4 && p <= 4) {
        int n = p > 0 ? p : -p, rr = p > 0 ? r : 10 - r;
        int v = ttab[n][rr];
        return p > 0 ? v : -v;
    }
    if (p == 1 || p == -1) {
        int rr = p > 0 ? r : 10 - r;
        int v = rr * TROW1;
        return p > 0 ? v : -v;
    }
    if (p > 0) {
        int pot = potf[p][r];
        return r * TROW + TBASE + p * TN + (pot - r) * W_POT;
    }
    int rr = 10 - r;
    int pot = potf[-p][rr];
    return -(rr * TROW + TBASE - p * TN + (pot - rr) * W_POT);
}

static void init_eval(void) {
    for (int p = -5; p <= 5; p++)
        for (int i = 0; i < 81; i++) cval[zi(p)][i] = cell_value(p, i);
    evs = 0;
    for (int i = 0; i < 81; i++) evs += cval[zi(bd[i])][i];
}

/* values of the two largest enemy captures available against side `side` */
static int threat_pen(int side) {
    int sgn = side ? 1 : -1; /* attacker sign */
    int b1 = 0, b2 = 0;
    for (int sq = 0; sq < 81; sq++) {
        int p = bd[sq] * sgn;
        if (p < 1 || p > 4) continue;
        int r = sq / 9, c = sq % 9;
        for (int d = 0; d < 8; d++) {
            int tr = r + DR[d] * p, tc = c + DC[d] * p;
            if (tr < 0 || tr > 8 || tc < 0 || tc > 8) continue;
            int t = tr * 9 + tc;
            int q = bd[t] * sgn;
            if (q > -1 || q < -4) continue;
            int ok = 1;
            for (int k = 1; k < p; k++)
                if (bd[(r + DR[d] * k) * 9 + c + DC[d] * k]) { ok = 0; break; }
            if (!ok) continue;
            int v = abs(cval[zi(bd[t])][t]);
            if (v > b1) { b2 = b1; b1 = v; } else if (v > b2) b2 = v;
        }
    }
    return b2;
}

static int MOBF = 1;
static int noadv[5] = {0, -37, 30, -43, 112}, nomob[5] = {0, -65, -97, -61, -150};
static int ATTF = 0, FWDF = 1;
static int fwdw[5] = {0, 20, 64, 30, 273}, edge0[5] = {0, -36, -21, 4, 109}, edge1[5] = {0, 10, -52, -14, 43};
static int attown[5] = {0, -149, -266, -244, -143}, attopp[5] = {0, -234, -383, -266, -182};
static int mob_eval(void) {
    int s = 0;
    uint8_t att[81];
    memset(att, 0, sizeof att);
    for (int sq = 0; sq < 81; sq++) {
        int p = bd[sq];
        if (p == 0 || p == 5 || p == -5) continue;
        int sgn = p > 0 ? 1 : -1, n = p * sgn;
        int r = sq / 9, c = sq % 9;
        int adv = 0, mob = 0;
        for (int d = 0; d < 8; d++) {
            int tr = r + DR[d] * n, tc = c + DC[d] * n;
            if (tr < 0 || tr > 8 || tc < 0 || tc > 8) continue;
            int q = bd[tr * 9 + tc] * sgn;
            if (q == 5 || q == -5 || q > 0) continue;
            int ok = 1;
            for (int k = 1; k < n; k++)
                if (bd[(r + DR[d] * k) * 9 + c + DC[d] * k]) { ok = 0; break; }
            if (!ok) continue;
            mob++;
            if (q < 0) att[tr * 9 + tc] = 1;
            if (DR[d] == sgn) adv++;
        }
        int v = 0;
        if (!adv) v += noadv[n];
        if (!mob) v += nomob[n];
        if (FWDF) {
            v += fwdw[n] * adv;
            if (c == 0 || c == 8) v += edge0[n];
            else if (c == 1 || c == 7) v += edge1[n];
        }
        s += v * sgn;
    }
    if (ATTF) {
        int stmsgn = stm ? -1 : 1;
        for (int sq = 0; sq < 81; sq++) {
            if (!att[sq]) continue;
            int p = bd[sq];
            int sgn = p > 0 ? 1 : -1, n = p * sgn;
            s += (sgn == stmsgn ? attown[n] : attopp[n]) * sgn;
        }
    }
    return s;
}

static int LAZY = 0;
static int evaluate_w(int alpha, int beta) {
    int s0 = evs;
    int lateq = 36 - ntroops[0] - ntroops[1]; /* lateness in 36ths */
    if (lateq < 0) lateq = 0;
    s0 += (ntroops[0] - ntroops[1]) * TDLATE * lateq / 36;
    int base = (stm == 0 ? s0 : -s0) + TEMPO + TEMPOLATE * lateq / 36;
    if (!MOBF) return base;
    if (LAZY && (base - LAZY >= beta || base + LAZY <= alpha)) return base;
    int m = mob_eval();
    return base + (stm == 0 ? m : -m);
}
static int evaluate(void) { return evaluate_w(-INF, INF); }

/* ---------- search ---------- */
typedef struct { uint64_t key; int32_t score; Move move; int8_t depth; uint8_t flag; } TTE;
#define TTBITS 22
static TTE *tt;
static Move killers[MAXPLY][2];
static int history[81][81];
static long long nodes;
static int stop_flag;
static double t_start;
static double now(void) { struct timespec ts; timespec_get(&ts, TIME_UTC); return ts.tv_sec + ts.tv_nsec * 1e-9; }
static double t_limit; /* seconds, hard */

static double nodelimit = 0; /* testing: pseudo-time from node count, 1 s = nodelimit nodes */
static double elapsed(void) { return nodelimit > 0 ? nodes / nodelimit : now() - t_start; }

static void check_time(void) {
    if ((nodes & 1023) == 0 && elapsed() > t_limit) stop_flag = 1;
}

static int cap_value(Move m) {
    if (MFLAG(m)) return 0;
    int c = bd[MTO(m)];
    return c < 0 ? -c : c;
}

static void score_moves(Move *ml, int *sc, int n, Move ttm, int ply) {
    int sgn = stm ? -1 : 1;
    for (int i = 0; i < n; i++) {
        Move m = ml[i];
        int v;
        if (m == ttm) v = 1 << 28;
        else {
            int cv = cap_value(m);
            if (cv) v = (1 << 26) + cv * 1000 - (bd[MFROM(m)] * sgn);
            else if (ply < MAXPLY && m == killers[ply][0]) v = 1 << 25;
            else if (ply < MAXPLY && m == killers[ply][1]) v = (1 << 25) - 1;
            else {
                v = history[MFROM(m)][MTO(m)];
                if (MFLAG(m) == 0) {
                    int dr = MTO(m) / 9 - MFROM(m) / 9;
                    if (stm) dr = -dr;
                    v += dr * 50;
                }
            }
        }
        sc[i] = v;
    }
}

static Move pick(Move *ml, int *sc, int n, int i) {
    int b = i;
    for (int j = i + 1; j < n; j++) if (sc[j] > sc[b]) b = j;
    Move m = ml[b]; ml[b] = ml[i]; ml[i] = m;
    int t = sc[b]; sc[b] = sc[i]; sc[i] = t;
    return m;
}

static long long qnodes;
static int qsearch(int alpha, int beta, int ply) {
    nodes++; qnodes++;
    check_time();
    if (stop_flag) return 0;
    if (ntroops[0] == 0 && ntroops[1] == 0) return terminal_score(ply);
    int stand = evaluate_w(alpha, beta);
    if (ply >= MAXPLY - 1) return stand;
    if (stand >= beta) return stand;
    if (stand > alpha) alpha = stand;
    Move ml[MAXMOVES]; int sc[MAXMOVES];
    int n = gen_moves(ml, 1);
    score_moves(ml, sc, n, 0, MAXPLY);
    int best = stand;
    for (int i = 0; i < n; i++) {
        Move m = pick(ml, sc, n, i);
        if (stand + abs(cval[zi(bd[MTO(m)])][MTO(m)]) + QDELTA <= alpha) continue;
        Undo u;
        make_move(m, &u);
        int v = -qsearch(-beta, -alpha, ply + 1);
        unmake_move(m, &u);
        if (stop_flag) return 0;
        if (v > best) {
            best = v;
            if (v > alpha) { alpha = v; if (v >= beta) break; }
        }
    }
    return best;
}

static int search(int depth, int alpha, int beta, int ply) {
    if (ntroops[0] == 0 && ntroops[1] == 0) return terminal_score(ply);
    if (depth <= 0) return qsearch(alpha, beta, ply);
    nodes++;
    check_time();
    if (stop_flag) return 0;
    if (ply >= MAXPLY - 1) return evaluate();

    TTE *e = &tt[hashkey & ((1u << TTBITS) - 1)];
    Move ttm = 0;
    if (e->key == hashkey) {
        ttm = e->move;
        if (e->depth >= depth) {
            int s = e->score;
            if (e->flag == 0) return s;
            if (e->flag == 1 && s >= beta) return s;
            if (e->flag == 2 && s <= alpha) return s;
        }
    }
    if (NULLMOVE && depth >= 3 && beta - alpha == 1 && ntroops[0] && ntroops[1] && abs(beta) < WINBASE - 100000 && evaluate() >= beta) {
        int R = depth >= 6 ? 3 : 2;
        stm ^= 1; hashkey ^= zside;
        int v = -search(depth - 1 - R, -beta, -beta + 1, ply + 1);
        stm ^= 1; hashkey ^= zside;
        if (stop_flag) return 0;
        if (v >= beta) return v;
    }
    int alpha0 = alpha;
    Move ml[MAXMOVES]; int sc[MAXMOVES];
    int n = gen_moves(ml, 0);
    score_moves(ml, sc, n, ttm, ply);
    int best = -INF; Move bm = 0;
    for (int i = 0; i < n; i++) {
        Move m = pick(ml, sc, n, i);
        Undo u;
        make_move(m, &u);
        int v;
        int quiet = !u.captured;
        if (i == 0) v = -search(depth - 1, -beta, -alpha, ply + 1);
        else {
            int red = 0;
            if (LMRF == 0) { if (depth >= 3 && i >= 4 && quiet && MFLAG(m) != 2) red = 1 + (i >= 12 && depth >= 5); }
            else if (depth >= 2 && i >= 3 && quiet && MFLAG(m) != 2) { red = 1 + (i >= 8 && depth >= 4) + (i >= 20 && depth >= 6); if (red > depth - 1) red = depth - 1; }
            if (LMRF == 2 && depth >= 2 && i >= 2 && quiet && MFLAG(m) != 2) { red = 1 + (i >= 5 && depth >= 3) + (i >= 12 && depth >= 5) + (i >= 30 && depth >= 7); if (red > depth - 1) red = depth - 1; }
            v = -search(depth - 1 - red, -alpha - 1, -alpha, ply + 1);
            if (red && v > alpha) v = -search(depth - 1, -alpha - 1, -alpha, ply + 1);
            if (v > alpha && v < beta) v = -search(depth - 1, -beta, -alpha, ply + 1);
        }
        unmake_move(m, &u);
        if (stop_flag) return 0;
        if (v > best) {
            best = v; bm = m;
            if (v > alpha) {
                alpha = v;
                if (v >= beta) {
                    if (quiet && ply < MAXPLY) {
                        if (killers[ply][0] != m) { killers[ply][1] = killers[ply][0]; killers[ply][0] = m; }
                        history[MFROM(m)][MTO(m)] += depth * depth;
                        if (history[MFROM(m)][MTO(m)] > (1 << 20))
                            for (int a = 0; a < 81; a++) for (int b = 0; b < 81; b++) history[a][b] >>= 1;
                    }
                    break;
                }
            }
        }
    }
    e->key = hashkey; e->score = best; e->move = bm; e->depth = (int8_t)depth;
    e->flag = best >= beta ? 1 : (best <= alpha0 ? 2 : 0);
    return best;
}

/* ---------- root ---------- */
static Move rmoves[MAXMOVES];
static int rscore[MAXMOVES];   /* best known exact score */
static int rnew[MAXMOVES];
static int nroot;

static int root_search_move(int i, int depth, int guess) {
    Undo u;
    Move m = rmoves[i];
    make_move(m, &u);
    int v;
    int delta = 40;
    int lo = guess - delta, hi = guess + delta;
    if (depth <= 1) { lo = -INF; hi = INF; }
    for (;;) {
        v = -search(depth - 1, -hi, -lo, 1);
        if (stop_flag) break;
        if (v <= lo) { lo = (lo - delta * 4 < -INF) ? -INF : v - delta * 4; delta *= 4; if (delta > 5000) lo = -INF; }
        else if (v >= hi) { hi = v + delta * 4; delta *= 4; if (delta > 5000) hi = INF; }
        else break;
    }
    unmake_move(m, &u);
    return v;
}

static int sort_root(void) {
    /* insertion sort by rscore descending */
    for (int i = 1; i < nroot; i++) {
        Move m = rmoves[i]; int s = rscore[i]; int j = i - 1;
        while (j >= 0 && rscore[j] < s) { rmoves[j + 1] = rmoves[j]; rscore[j + 1] = rscore[j]; j--; }
        rmoves[j + 1] = m; rscore[j + 1] = s;
    }
    return 0;
}

static void run(double secs) {
    t_limit = secs;
    nroot = gen_moves(rmoves, 0);
    /* initial ordering: static */
    for (int i = 0; i < nroot; i++) {
        Undo u; make_move(rmoves[i], &u);
        rscore[i] = (ntroops[0] == 0 && ntroops[1] == 0) ? -terminal_score(1) : -qsearch(-INF, INF, 1);
        unmake_move(rmoves[i], &u);
    }
    stop_flag = 0;
    sort_root();
    if (nroot == 1) secs *= 0.15; /* forced move: search briefly for a real score */
    t_limit = secs;
    for (int depth = 2; depth < 100; depth++) {
        int done = 0;
        for (int i = 0; i < nroot; i++) {
            int v = root_search_move(i, depth, rscore[i]);
            if (stop_flag) break;
            rnew[i] = v; done++;
        }
        for (int i = 0; i < done; i++) rscore[i] = rnew[i];
        if (done > 0 && done < nroot) {
            int mx = -INF;
            for (int i = 0; i < done; i++) if (rnew[i] > mx) mx = rnew[i];
            int ms = -INF;
            for (int i = done; i < nroot; i++) if (rscore[i] > ms) ms = rscore[i];
            if (ms >= mx) {
                int off = ms - mx + 1;
                for (int i = done; i < nroot; i++)
                    if (abs(rscore[i]) < WINBASE) rscore[i] -= off; else if (rscore[i] >= mx) rscore[i] = mx - 1;
            }
        }
        if (dev_getenv("MDEBUG")) fprintf(stderr, "depth %d done %d/%d nodes %lld q %lld t %.2f\n", depth, done, nroot, nodes, qnodes, elapsed());
        sort_root();
        if (stop_flag) break;
        if (elapsed() > secs * ITERSTOP) break;
        /* if all moves proven, stop */
        int allp = 1;
        for (int i = 0; i < nroot; i++) if (abs(rscore[i]) < WINBASE) { allp = 0; break; }
        if (allp) break;
    }
}



static double P2START = 0.25, P2HARD = 0.55;
static int rootmode = 0;

static int root_search_m(Move m, int depth, int guess) {
    for (int i = 0; i < nroot; i++) if (rmoves[i] == m) return root_search_move(i, depth, guess);
    return 0;
}

static int find_root(Move m) { for (int i = 0; i < nroot; i++) if (rmoves[i] == m) return i; return -1; }

static void run2(double secs) {
    t_limit = secs;
    nroot = gen_moves(rmoves, 0);
    for (int i = 0; i < nroot; i++) {
        Undo u; make_move(rmoves[i], &u);
        rscore[i] = (ntroops[0] == 0 && ntroops[1] == 0) ? -terminal_score(1) : -qsearch(-INF, INF, 1);
        unmake_move(rmoves[i], &u);
    }
    stop_flag = 0;
    sort_root();
    if (nroot == 1) return;
    int dbg = dev_getenv("MDEBUG") != NULL;
    /* phase 1: exact scores for all moves at shallow depth */
    int exd = 1;
    for (int depth = 2; depth <= 4; depth++) {
        int done = 0;
        for (int i = 0; i < nroot; i++) {
            int v = root_search_move(i, depth, rscore[i]);
            if (stop_flag) break;
            rnew[i] = v; done++;
        }
        if (stop_flag) { for (int i = 0; i < done; i++) rscore[i] = rnew[i]; sort_root(); return; }
        for (int i = 0; i < nroot; i++) rscore[i] = rnew[i];
        sort_root();
        exd = depth;
        if (elapsed() > secs * 0.05) break;
    }
    /* phase 2: PVS iterative deepening for the best move */
    Move pm[MAXMOVES];
    for (int i = 0; i < nroot; i++) pm[i] = rmoves[i];
    Move bm = rmoves[0]; int bs = rscore[0]; int pvd = exd;
    t_limit = secs * P2HARD;
    for (int d = exd + 1; d < 100; d++) {
        if (elapsed() > secs * P2START) break;
        if (abs(bs) >= WINBASE) break;
        int v0 = root_search_m(pm[0], d, bs);
        if (stop_flag) break;
        int alpha = v0; Move best = pm[0];
        for (int i = 1; i < nroot; i++) {
            Undo u; Move m = pm[i];
            make_move(m, &u);
            int v = -search(d - 1, -alpha - 1, -alpha, 1);
            if (!stop_flag && v > alpha) v = -search(d - 1, -INF, -alpha, 1);
            unmake_move(m, &u);
            if (stop_flag) break;
            if (v > alpha) {
                alpha = v; best = m;
                for (int j = i; j > 0; j--) pm[j] = pm[j - 1];
                pm[0] = m;
            }
        }
        if (stop_flag) {
            if (best != pm[0] || best != bm) { if (best != bm) { bm = best; bs = alpha; } }
            break;
        }
        bm = best; bs = alpha; pvd = d;
        if (dbg) fprintf(stderr, "pvs depth %d best score %d nodes %lld t %.2f\n", d, bs, nodes, elapsed());
    }
    /* phase 3: exact scores for the other moves */
    t_limit = secs; stop_flag = 0;
    int bi = find_root(bm);
    rscore[bi] = INF; sort_root(); /* bm at front */
    for (int ed = exd + 1; ed <= pvd; ed++) {
        int done = 0;
        for (int i = 1; i < nroot; i++) {
            int v = root_search_move(i, ed, rscore[i]);
            if (stop_flag) break;
            rnew[i] = v; done++;
        }
        for (int i = 1; i <= done; i++) rscore[i] = rnew[i];
        if (dbg) for (int i = 0; i < 4; i++) fprintf(stderr, " %d", rscore[i]);
        if (dbg) fprintf(stderr, "exact depth %d done %d/%d t %.2f\n", ed, done, nroot - 1, elapsed());
        if (stop_flag) break;
        if (ed == pvd - 1 && elapsed() > secs * 0.75) break;
    }
    rscore[0] = INF; sort_root();
    rscore[0] = bs;
    for (int i = 1; i < nroot; i++) if (rscore[i] > bs) rscore[i] = bs;
    sort_root();
    if (stop_flag || elapsed() > secs * 0.5) return;
    /* plenty of time left: continue with full exact iterations */
    for (int depth = pvd + 1; depth < 100; depth++) {
        int done = 0;
        for (int i = 0; i < nroot; i++) {
            int v = root_search_move(i, depth, rscore[i]);
            if (stop_flag) break;
            rnew[i] = v; done++;
        }
        if (done == 0) break;
        for (int i = 0; i < done; i++) rscore[i] = rnew[i];
        if (done < nroot) { /* keep the previously chosen best on top unless beaten at the new depth */
            for (int i = done; i < nroot; i++) if (rscore[i] > rscore[0]) rscore[i] = rscore[0];
        }
        sort_root();
        if (dbg) fprintf(stderr, "full depth %d done %d/%d t %.2f\n", depth, done, nroot, elapsed());
        if (stop_flag || elapsed() > secs * 0.6) break;
        int allp = 1;
        for (int i = 0; i < nroot; i++) if (abs(rscore[i]) < WINBASE) { allp = 0; break; }
        if (allp) break;
    }
}

static int out_score(int s) {
    if (s >= 0) return (s + 50) / 100;
    return -((-s + 50) / 100);
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: engine move|analyze \"<pos>\" <ms>\n"); return 1; }
    t_start = now();
    if (dev_getenv("WPOT")) W_POT = atoi(dev_getenv("WPOT"));
    if (dev_getenv("TROW")) TROW = atoi(dev_getenv("TROW"));
    if (dev_getenv("NULLM")) NULLMOVE = atoi(dev_getenv("NULLM"));
    if (dev_getenv("QDELTA")) QDELTA = atoi(dev_getenv("QDELTA"));
    if (dev_getenv("TROW1")) TROW1 = atoi(dev_getenv("TROW1"));
    if (dev_getenv("THREAT")) THREAT = atoi(dev_getenv("THREAT"));
    if (dev_getenv("TTAB")) {
        const char *s = dev_getenv("TTAB");
        for (int n = 1; n <= 4; n++) for (int r = 1; r <= 9; r++) { ttab[n][r] = (int)strtol(s, (char **)&s, 10); if (*s == ',') s++; }
        usettab = 1;
    }
    if (dev_getenv("MOBF")) MOBF = atoi(dev_getenv("MOBF"));
    if (dev_getenv("ATTF")) ATTF = atoi(dev_getenv("ATTF"));
    if (dev_getenv("ADVW")) {
        const char *s = dev_getenv("ADVW");
        for (int i = 0; i < 8; i++) { int v = (int)strtol(s, (char **)&s, 10); if (*s == ',') s++; if (i < 4) noadv[i + 1] = v; else nomob[i - 3] = v; }
    }
    if (dev_getenv("FWDF")) FWDF = atoi(dev_getenv("FWDF"));
    if (dev_getenv("TEMPOLATE")) TEMPOLATE = atoi(dev_getenv("TEMPOLATE"));
    if (dev_getenv("TDLATE")) TDLATE = atoi(dev_getenv("TDLATE"));
    if (dev_getenv("FWDW")) { const char *s = dev_getenv("FWDW"); for (int i = 0; i < 12; i++) { int v = (int)strtol(s, (char **)&s, 10); if (*s == ',') s++; if (i < 4) fwdw[i + 1] = v; else if (i < 8) edge0[i - 3] = v; else edge1[i - 7] = v; } }
    if (dev_getenv("LMRF")) LMRF = atoi(dev_getenv("LMRF"));
    (void)threat_pen;
    if (dev_getenv("LAZY")) LAZY = atoi(dev_getenv("LAZY"));
    if (dev_getenv("TN")) TN = atoi(dev_getenv("TN"));
    if (dev_getenv("TBASE")) TBASE = atoi(dev_getenv("TBASE"));
    if (dev_getenv("TEMPO")) TEMPO = atoi(dev_getenv("TEMPO"));
    init_tables();
    if (!parse_pos(argv[2])) { fprintf(stderr, "bad position\n"); }
    int ms = argc > 3 ? atoi(argv[3]) : 1000;
    if (ms < 10) ms = 10;
    init_eval();
    tt = calloc((size_t)1 << TTBITS, sizeof(TTE));
    if (!tt) return 1;
    double secs = ms / 1000.0 * 0.82 - 0.03;
    if (secs < 0.005) secs = 0.005;
    if (dev_getenv("NPS")) nodelimit = atof(dev_getenv("NPS"));
    if (dev_getenv("ITERSTOP")) ITERSTOP = atof(dev_getenv("ITERSTOP"));
    if (dev_getenv("ROOTMODE")) rootmode = atoi(dev_getenv("ROOTMODE"));
    if (dev_getenv("P2START")) P2START = atof(dev_getenv("P2START"));
    if (rootmode) run2(secs); else run(secs);
    char buf[16];
    if (strcmp(argv[1], "analyze") == 0) {
        for (int i = 0; i < nroot; i++) {
            move_str(rmoves[i], buf);
            printf("%s %d\n", buf, out_score(rscore[i]));
        }
    } else {
        move_str(rmoves[0], buf);
        printf("%s\n", buf);
    }
    return 0;
}

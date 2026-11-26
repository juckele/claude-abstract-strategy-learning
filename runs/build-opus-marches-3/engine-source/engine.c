// Marches engine: iterative-deepening alpha-beta with TT, quiescence on captures.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>

#define EMPTY 0
#define BWALL 5
#define RWALL 13
#define ISB(p) ((p) >= 1 && (p) <= 4)
#define ISR(p) ((p) >= 9 && (p) <= 12)
#define INF 1000000
#define WIN 300000

typedef uint16_t Move; // from | to<<7 | flags; build: from==to; pass: 0xFFFF
#define MV(f, t) ((Move)((f) | ((t) << 7)))
#define MFROM(m) ((m) & 127)
#define MTO(m) (((m) >> 7) & 127)
#define PASS 0xFFFF

static unsigned char bd[81];
static int stm; // 0 blue, 1 red
static uint64_t zob[81][14], zside, hkey;
static int ntroops[2];

static int dr8[8] = {1, 1, 0, -1, -1, -1, 0, 1};
static int dc8[8] = {0, 1, 1, 1, 0, -1, -1, -1};

// troop forward potential in tenths of a row
static int KPOT[5] = {0, 7, 17, 30, 42};

static inline int pmarch(int p) { return p >= 9 ? p - 8 : p; }

static void sethash(void) {
    hkey = 0;
    for (int i = 0; i < 81; i++) if (bd[i]) hkey ^= zob[i][bd[i]];
    if (stm) hkey ^= zside;
}

static int parse(const char *s) {
    int r = 8, c = 0;
    memset(bd, 0, sizeof bd);
    ntroops[0] = ntroops[1] = 0;
    for (; *s && *s != ' '; s++) {
        if (*s == '/') { r--; c = 0; continue; }
        int p = 0;
        switch (*s) {
        case '.': p = 0; break;
        case 'A': p = 1; break; case 'B': p = 2; break; case 'C': p = 3; break; case 'D': p = 4; break;
        case 'W': p = BWALL; break;
        case 'a': p = 9; break; case 'b': p = 10; break; case 'c': p = 11; break; case 'd': p = 12; break;
        case 'w': p = RWALL; break;
        default: return 0;
        }
        if (r < 0 || c > 8) return 0;
        bd[r * 9 + c] = p;
        if (ISB(p)) ntroops[0]++;
        if (ISR(p)) ntroops[1]++;
        c++;
    }
    while (*s == ' ') s++;
    stm = (*s == 'R') ? 1 : 0;
    sethash();
    return 1;
}

static int genmoves(Move *ml, int capsonly) {
    int n = 0;
    if (ntroops[stm] == 0) { if (!capsonly) ml[n++] = PASS; return n; }
    int lo = stm ? 9 : 1, hi = stm ? 12 : 4;
    for (int i = 0; i < 81; i++) {
        int p = bd[i];
        if (p < lo || p > hi) continue;
        int k = p - lo + 1;
        int r = i / 9, c = i % 9;
        if (!capsonly) ml[n++] = MV(i, i);
        for (int d = 0; d < 8; d++) {
            int rr = r + dr8[d] * k, cc = c + dc8[d] * k;
            if (rr < 0 || rr > 8 || cc < 0 || cc > 8) continue;
            int ok = 1;
            for (int s = 1; s < k; s++) {
                if (bd[(r + dr8[d] * s) * 9 + c + dc8[d] * s]) { ok = 0; break; }
            }
            if (!ok) continue;
            int t = rr * 9 + cc, q = bd[t];
            if (q == EMPTY) { if (!capsonly) ml[n++] = MV(i, t); }
            else if (stm ? ISB(q) : ISR(q)) ml[n++] = MV(i, t);
        }
    }
    return n;
}

typedef struct { unsigned char f, t, pf, pt; } Undo;
static int pst[81][14], pstE[81][14];
static int evinc, evincE; // blue perspective, tenths (phase-full / phase-empty)
static inline void putp(int c, int p) { bd[c] = p; hkey ^= zob[c][p]; evinc += pst[c][p]; evincE += pstE[c][p]; }
static inline void remp(int c) { int p = bd[c]; hkey ^= zob[c][p]; evinc -= pst[c][p]; evincE -= pstE[c][p]; bd[c] = 0; }

static void domove(Move m, Undo *u) {
    if (m == PASS) { stm ^= 1; hkey ^= zside; u->f = 255; return; }
    int f = MFROM(m), t = MTO(m);
    u->f = f; u->t = t; u->pf = bd[f]; u->pt = bd[t];
    int p = bd[f];
    int wall = stm ? RWALL : BWALL;
    if (f == t) {
        remp(f); putp(f, wall);
        ntroops[stm]--;
    } else {
        if (bd[t]) { remp(t); ntroops[stm ^ 1]--; }
        remp(f);
        int np = (pmarch(p) == 1) ? wall : p - 1;
        if (np == wall) ntroops[stm]--;
        putp(t, np);
    }
    stm ^= 1; hkey ^= zside;
}

static void undomove(Undo *u) {
    stm ^= 1; hkey ^= zside;
    if (u->f == 255) return;
    int f = u->f, t = u->t;
    if (f == t) {
        remp(f); putp(f, u->pf); ntroops[stm]++;
    } else {
        int np = bd[t];
        if (np == BWALL || np == RWALL) ntroops[stm]++;
        remp(t);
        if (u->pt) { putp(t, u->pt); ntroops[stm ^ 1]++; }
        putp(f, u->pf);
    }
}

// final score diff (blue - red) in points
static int walldiff(void) {
    int s = 0;
    for (int i = 0; i < 81; i++) {
        if (bd[i] == BWALL) s += i / 9 + 1;
        else if (bd[i] == RWALL) s -= 9 - i / 9;
    }
    return s;
}

static int terminal_score(void) { // from stm perspective, scaled by 10
    int d = walldiff();
    int bluewins = d > 0;
    int ad = d < 0 ? -d : d;
    int v = WIN + 10 * ad;
    int stmwins = (stm == 0) ? bluewins : !bluewins;
    return stmwins ? v : -v;
}

static int HANG = 0;   // percent of largest hanging troop value lost
static int OPPHANG = 0; // percent bonus for opponent troops we attack beyond best (qsearch covers best)
static int MOBB = 0;    // tenths per troop with no forward march (penalty)

#include "fitc.h"
#include "fitc2.h"
static int USEFIT = 3;
static int FASTEV = 1;
static int FITV[4][9] = {
{41,53,47,62,58,83,74,82,88},{9,82,60,68,77,108,80,80,88},{87,93,90,90,86,105,100,100,100},{32,65,70,70,70,70,70,70,70}};
static inline int troopval(int i, int p) {
    int r = i / 9;
    if (USEFIT == 2) { if (p <= 4) return FITC[p - 1][r][i % 9]; return FITC[p - 9][8 - r][i % 9]; }
    if (USEFIT) { if (p <= 4) return FITV[p - 1][r]; return FITV[p - 9][8 - r]; }
    if (p <= 4) { int e = 10 * r + KPOT[p]; if (e > 80) e = 80; return e + 10; }
    int e = 10 * (8 - r) + KPOT[p - 8]; if (e > 80) e = 80; return e + 10;
}


static int evaluate(void) { // tenths of points, stm perspective
    if (FASTEV) {
        int v;
        if (USEFIT == 3) { int tc = ntroops[0] + ntroops[1]; v = (evinc * tc + evincE * (36 - tc)) / 36; }
        else v = evinc;
        v = stm ? -v : v;
        if (HANG) {
            // opponent troops that can capture one of stm's troops
            int opp = stm ^ 1, lo = opp ? 9 : 1, hi = opp ? 12 : 4, best = 0;
            int mlo = stm ? 9 : 1, mhi = stm ? 12 : 4;
            for (int i = 0; i < 81; i++) {
                int p = bd[i];
                if (p < lo || p > hi) continue;
                int k = p - lo + 1, r = i / 9, c = i % 9;
                for (int d = 0; d < 8; d++) {
                    int rr = r + dr8[d] * k, cc = c + dc8[d] * k;
                    if ((unsigned)rr > 8 || (unsigned)cc > 8) continue;
                    int t = rr * 9 + cc, q = bd[t];
                    if (q < mlo || q > mhi) continue;
                    int ok = 1;
                    for (int s = 1; s < k; s++) if (bd[(r + dr8[d] * s) * 9 + c + dc8[d] * s]) { ok = 0; break; }
                    if (!ok) continue;
                    int val = pst[t][q] < 0 ? -pst[t][q] : pst[t][q];
                    if (val > best) best = val;
                }
            }
            v -= best * HANG / 100;
        }
        return v;
    }
    int s = 0;
    int hang[2] = {0, 0};
    int stuck[2] = {0, 0};
    for (int i = 0; i < 81; i++) {
        int p = bd[i];
        if (!p) continue;
        int r = i / 9;
        if (p == BWALL) { s += 10 * (r + 1); continue; }
        if (p == RWALL) { s -= 10 * (9 - r); continue; }
        int side = p >= 9;
        int k = pmarch(p);
        int c = i % 9;
        int fwd = side ? -1 : 1;
        int canfwd = 0;
        for (int d = 0; d < 8; d++) {
            int rr = r + dr8[d] * k, cc = c + dc8[d] * k;
            if (rr < 0 || rr > 8 || cc < 0 || cc > 8) continue;
            int ok = 1;
            for (int st = 1; st < k; st++)
                if (bd[(r + dr8[d] * st) * 9 + c + dc8[d] * st]) { ok = 0; break; }
            if (!ok) continue;
            int t = rr * 9 + cc, q = bd[t];
            if (q == EMPTY) { if (dr8[d] == fwd) canfwd = 1; }
            else if (side ? ISB(q) : ISR(q)) {
                if (dr8[d] == fwd) canfwd = 1;
                int v = troopval(t, q);
                if (v > hang[!side]) hang[!side] = v;
            }
        }
        if (!canfwd && k > 1) stuck[side]++;
        int v = troopval(i, p);
        s += side ? -v : v;
    }
    s -= MOBB * (stuck[0] - stuck[1]);
    int me = stm;
    int sc = stm ? -s : s;
    sc -= hang[me] * HANG / 100;
    sc += hang[!me] * OPPHANG / 100;
    return sc;
}

// ---------------- TT ----------------
typedef struct { uint64_t key; int32_t score; Move move; int8_t depth; uint8_t flag; } TTE;
#define TTBITS 22
static TTE *tt;
enum { TT_EXACT = 1, TT_LOWER = 2, TT_UPPER = 3 };

static long long nodes;
static double tstart, tlimit;
static int stopflag;
static double now(void) { struct timespec ts; timespec_get(&ts, TIME_UTC); return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6; }

static int history[81][81];
static Move killers[128][2];

static int captval(Move m) {
    int q = bd[MTO(m)];
    if (MFROM(m) == MTO(m) || !q) return 0;
    return pmarch(q);
}

static void order(Move *ml, int n, int *sc, Move ttm, int ply) {
    for (int i = 0; i < n; i++) {
        Move m = ml[i];
        int s;
        if (m == ttm) s = 1 << 30;
        else if (m == PASS) s = 0;
        else {
            int cv = captval(m);
            if (cv) s = (1 << 28) + cv * 100 + pmarch(bd[MFROM(m)]);
            else if (m == killers[ply][0]) s = (1 << 27);
            else if (m == killers[ply][1]) s = (1 << 27) - 1;
            else s = history[MFROM(m)][MTO(m)];
        }
        sc[i] = s;
    }
}

static inline void pickbest(Move *ml, int *sc, int i, int n) {
    int b = i;
    for (int j = i + 1; j < n; j++) if (sc[j] > sc[b]) b = j;
    if (b != i) {
        Move t = ml[i]; ml[i] = ml[b]; ml[b] = t;
        int x = sc[i]; sc[i] = sc[b]; sc[b] = x;
    }
}

static int QDMAX = 6;
static int qsearch(int alpha, int beta, int qd) {
    nodes++;
    if ((nodes & 2047) == 0 && now() - tstart > tlimit) stopflag = 1;
    if (ntroops[0] == 0 && ntroops[1] == 0) return terminal_score();
    int stand = evaluate();
    if (stand >= beta || qd >= QDMAX) return stand;
    if (stand > alpha) alpha = stand;
    Move ml[400]; int sc[400];
    int n = genmoves(ml, 1);
    for (int i = 0; i < n; i++) sc[i] = captval(ml[i]) * 10 + pmarch(bd[MFROM(ml[i])]);
    for (int i = 0; i < n; i++) {
        pickbest(ml, sc, i, n);
        Undo u; domove(ml[i], &u);
        int v = -qsearch(-beta, -alpha, qd + 1);
        undomove(&u);
        if (v > alpha) { alpha = v; if (v >= beta) break; }
    }
    return alpha;
}

static int NULLMV = 0, LMRN = 6;
static int search(int depth, int alpha, int beta, int ply) {
    if (ntroops[0] == 0 && ntroops[1] == 0) return terminal_score();
    if (depth <= 0) return qsearch(alpha, beta, 0);
    nodes++;
    if ((nodes & 2047) == 0 && now() - tstart > tlimit) stopflag = 1;
    if (stopflag) return 0;

    TTE *e = &tt[hkey & ((1u << TTBITS) - 1)];
    Move ttm = 0xFFFE;
    if (e->key == hkey) {
        ttm = e->move;
        if (e->depth >= depth) {
            int s = e->score;
            if (e->flag == TT_EXACT) return s;
            if (e->flag == TT_LOWER && s >= beta) return s;
            if (e->flag == TT_UPPER && s <= alpha) return s;
        }
    }
    if (NULLMV && depth >= 3 && beta - alpha == 1 && ntroops[stm] >= 3 && ntroops[stm ^ 1] >= 1 && beta < WIN / 2 && evaluate() >= beta) {
        stm ^= 1; hkey ^= zside;
        int v = -search(depth - 3, -beta, -beta + 1, ply + 1);
        stm ^= 1; hkey ^= zside;
        if (stopflag) return 0;
        if (v >= beta) return v;
    }
    Move ml[400]; int sc[400];
    int n = genmoves(ml, 0);
    order(ml, n, sc, ttm, ply);
    int best = -INF, a0 = alpha; Move bm = ml[0];
    for (int i = 0; i < n; i++) {
        pickbest(ml, sc, i, n);
        Move m = ml[i];
        Undo u; domove(m, &u);
        int v;
        if (i == 0) v = -search(depth - 1, -beta, -alpha, ply + 1);
        else {
            int red = (depth >= 3 && i >= LMRN && sc[i] < (1 << 27)) ? 1 : 0;
            v = -search(depth - 1 - red, -alpha - 1, -alpha, ply + 1);
            if (!stopflag && v > alpha && (red || v < beta))
                v = -search(depth - 1, -beta, -alpha, ply + 1);
        }
        undomove(&u);
        if (stopflag) return 0;
        if (v > best) {
            best = v; bm = m;
            if (v > alpha) {
                alpha = v;
                if (v >= beta) {
                    if (m != PASS && !captval(m)) {
                        history[MFROM(m)][MTO(m)] += depth * depth;
                        if (killers[ply][0] != m) { killers[ply][1] = killers[ply][0]; killers[ply][0] = m; }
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

static void mvstr(Move m, char *buf) {
    if (m == PASS) { strcpy(buf, "pass"); return; }
    int f = MFROM(m), t = MTO(m);
    if (f == t) sprintf(buf, "%c%d#", 'a' + f % 9, f / 9 + 1);
    else sprintf(buf, "%c%d-%c%d", 'a' + f % 9, f / 9 + 1, 'a' + t % 9, t / 9 + 1);
}

static int outscore(int s) {
    if (s >= WIN) return 31000 + (s - WIN) / 10;
    if (s <= -WIN) return -31000 - (-s - WIN) / 10;
    // round to nearest
    return s >= 0 ? (s + 5) / 10 : -((-s + 5) / 10);
}

static void initpst(void) {
    for (int i = 0; i < 81; i++) for (int p = 0; p < 14; p++) {
        int r = i / 9, v = 0;
        if (p == BWALL) v = 10 * (r + 1);
        else if (p == RWALL) v = -10 * (9 - r);
        else if (ISB(p) || ISR(p)) v = ISB(p) ? troopval(i, p) : -troopval(i, p);
        pst[i][p] = v; pstE[i][p] = v;
        if (USEFIT == 3 && (ISB(p) || ISR(p))) {
            int b = ISB(p), n = b ? p - 1 : p - 9, rr = b ? r : 8 - r, c = i % 9;
            pst[i][p] = b ? FITC0[n][rr][c] : -FITC0[n][rr][c];
            pstE[i][p] = b ? FITC1[n][rr][c] : -FITC1[n][rr][c];
        }
    }
}

static void sortml(Move *ml, int *prev, int n) {
    for (int i = 1; i < n; i++) {
        Move m = ml[i]; int s = prev[i]; int j = i - 1;
        while (j >= 0 && prev[j] < s) { ml[j + 1] = ml[j]; prev[j + 1] = prev[j]; j--; }
        ml[j + 1] = m; prev[j + 1] = s;
    }
}

static int dbg;
// searches current position; fills ml/prev sorted best first; returns n
static int rootsearch(Move *ml, int *prev, double ms) {
    tstart = now(); stopflag = 0; nodes = 0;
    tlimit = ms * 0.85 - 20;
    if (tlimit < 5) tlimit = 5;
    evinc = evincE = 0; for (int i = 0; i < 81; i++) if (bd[i]) { evinc += pst[i][bd[i]]; evincE += pstE[i][bd[i]]; }
    memset(history, 0, sizeof history); memset(killers, 0, sizeof killers);
    int n = genmoves(ml, 0);
    int sc[400];
    for (int i = 0; i < n; i++) {
        Undo u; domove(ml[i], &u);
        prev[i] = -qsearch(-INF, INF, 0);
        undomove(&u);
    }
    stopflag = 0;
    if (n > 1) {
        for (int depth = 1; depth <= 64; depth++) {
            sortml(ml, prev, n);
            double t0 = now();
            for (int i = 0; i < n && !stopflag; i++) {
                Undo u; domove(ml[i], &u);
                sc[i] = -search(depth - 1, -INF, INF, 1);
                undomove(&u);
            }
            if (stopflag) break;
            memcpy(prev, sc, sizeof(int) * n);
            if (dbg) fprintf(stderr, "depth %d nodes %lld time %.0f\n", depth, nodes, now() - tstart);
            double el = now() - tstart, it = now() - t0;
            int solved = 1;
            for (int i = 0; i < n; i++) if (prev[i] < WIN && prev[i] > -WIN) { solved = 0; break; }
            if (solved) break;
            if (el + it * 3 > tlimit) break;
        }
        sortml(ml, prev, n);
    }
    return n;
}

static void pos2str(char *o) {
    static const char ch[14] = {'.', 'A', 'B', 'C', 'D', 'W', '?', '?', '?', 'a', 'b', 'c', 'd', 'w'};
    int k = 0;
    for (int r = 8; r >= 0; r--) {
        for (int c = 0; c < 9; c++) o[k++] = ch[bd[r * 9 + c]];
        if (r) o[k++] = '/';
    }
    o[k++] = ' '; o[k++] = stm ? 'R' : 'B'; o[k] = 0;
}

static void initzob(void) {
    uint64_t x = 0x9E3779B97F4A7C15ULL;
    for (int i = 0; i < 81; i++) for (int j = 0; j < 14; j++) {
        x ^= x << 13; x ^= x >> 7; x ^= x << 17; zob[i][j] = x;
    }
    x ^= x << 13; x ^= x >> 7; x ^= x << 17; zside = x;
}

int main(int argc, char **argv) {
    if (argc < 4) { fprintf(stderr, "usage: engine move|analyze <pos> <ms>\n"); return 1; }
    int analyze = strcmp(argv[1], "analyze") == 0;
    double ms = atof(argv[3]);
    dbg = getenv("EDEBUG") != NULL;
    initzob();
    { char *e;
      if ((e = getenv("K1"))) KPOT[1] = atoi(e);
      if ((e = getenv("K2"))) KPOT[2] = atoi(e);
      if ((e = getenv("K3"))) KPOT[3] = atoi(e);
      if ((e = getenv("K4"))) KPOT[4] = atoi(e);
      if ((e = getenv("HANG"))) HANG = atoi(e);
      if ((e = getenv("QD"))) QDMAX = atoi(e);
      if ((e = getenv("NULLMV"))) NULLMV = atoi(e);
      if ((e = getenv("LMRN"))) LMRN = atoi(e);
      if ((e = getenv("USEFIT"))) USEFIT = atoi(e);
      if ((e = getenv("FASTEV"))) FASTEV = atoi(e); }
    initpst();
    tt = calloc((size_t)1 << TTBITS, sizeof(TTE));
    Move ml[400]; int prev[400];
#ifdef SELFPLAY
    if (strcmp(argv[1], "selfplay") == 0) {
        // argv[2] = ngames, argv[3] = ms, argv[4] = seed
        int ng = atoi(argv[2]); unsigned seed = argc > 4 ? atoi(argv[4]) : 1;
        static char hist[300][100];
        for (int g = 0; g < ng; g++) {
            parse("ddddddddd/ddddddddd/........./........./........./........./........./DDDDDDDDD/DDDDDDDDD B");
            int ply = 0, nrand = 4 + (seed % 5);
            while (ntroops[0] || ntroops[1]) {
                pos2str(hist[ply]);
                int n;
                if (ply < nrand) {
                    n = genmoves(ml, 0);
                    seed = seed * 1103515245u + 12345u;
                    ml[0] = ml[(seed >> 8) % n];
                } else n = rootsearch(ml, prev, ms);
                (void)n;
                Undo u; domove(ml[0], &u);
                ply++;
            }
            int d = walldiff();
            for (int i = nrand; i < ply; i++) printf("%s %d\n", hist[i], d);
            fflush(stdout);
        }
        return 0;
    }
#endif
    if (!parse(argv[2])) { fprintf(stderr, "bad position\n"); return 1; }
    int n = rootsearch(ml, prev, ms);
    char buf[16];
    if (analyze) {
        for (int i = 0; i < n; i++) { mvstr(ml[i], buf); printf("%s %d\n", buf, outscore(prev[i])); }
    } else {
        mvstr(ml[0], buf); printf("%s\n", buf);
    }
    fflush(stdout);
    return 0;
}

/* Marches engine: alpha-beta with iterative deepening, TT, quiescence on captures. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>

#define NSQ 81
#define EMPTY 0
#define BWALL 5
#define RWALL 13
#define WIN 1000000
#define INF 2000000
#define MAXPLY 128

typedef uint32_t Move; /* from | to<<7 | type<<14 ; type 0 march,1 build,2 pass */
#define MV(f, t, ty) ((Move)(f) | ((Move)(t) << 7) | ((Move)(ty) << 14))
#define MFROM(m) ((m) & 127)
#define MTO(m) (((m) >> 7) & 127)
#define MTYPE(m) ((m) >> 14)
#define PASSMOVE MV(0, 0, 2)

static int8_t bd[NSQ];
static int stm; /* 0 blue, 1 red */
static int ntroops[2];
static int wsc[2];
static uint64_t hsh;
static uint64_t zob[16][NSQ], zside;

static int isTroop(int p) { int k = p & 7; return p && k >= 1 && k <= 4; }
static int colorOf(int p) { return p >> 3; }
static int relRow(int sq, int c) { int r = sq / 9 + 1; return c == 0 ? r : 10 - r; }

static const int DR[8] = {1, 1, 0, -1, -1, -1, 0, 1};
static const int DC[8] = {0, 1, 1, 1, 0, -1, -1, -1};

/* parameters */
static double PA = 0.7, PB = 0.6;
static int Ptab[10][5]; /* centipoints potential value for rel row r with m marches left */
static int ftab[10][5];

static void initE(void);
static void initTables(void) {
    for (int m = 0; m <= 4; m++)
        for (int r = 1; r <= 9; r++) {
            int best = r;
            if (m > 0) {
                if (r + m <= 9 && ftab[r + m][m - 1] > best) best = ftab[r + m][m - 1];
                if (ftab[r][m - 1] > best) best = ftab[r][m - 1];
                if (r - m >= 1 && ftab[r - m][m - 1] > best) best = ftab[r - m][m - 1];
            }
            ftab[r][m] = best;
            Ptab[r][m] = (int)(100.0 * (r + PB * (best - r)));
        }
    initE();
}

static uint64_t rng = 0x9E3779B97F4A7C15ULL;
static uint64_t rnd64(void) {
    rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return rng;
}

static void initZob(void) {
    for (int p = 0; p < 16; p++)
        for (int s = 0; s < NSQ; s++) zob[p][s] = rnd64();
    zside = rnd64();
}

static void wallScores(int *ws);
static int parsePos(const char *s) {
    memset(bd, 0, sizeof bd);
    int row = 9, col = 0;
    const char *p = s;
    while (*p && *p != ' ') {
        char ch = *p++;
        if (ch == '/') { row--; col = 0; continue; }
        if (row < 1 || col > 8) return 0;
        int v = 0;
        switch (ch) {
        case '.': v = 0; break;
        case 'A': v = 1; break; case 'B': v = 2; break; case 'C': v = 3; break; case 'D': v = 4; break;
        case 'W': v = BWALL; break;
        case 'a': v = 9; break; case 'b': v = 10; break; case 'c': v = 11; break; case 'd': v = 12; break;
        case 'w': v = RWALL; break;
        default: return 0;
        }
        bd[(row - 1) * 9 + col] = (int8_t)v;
        col++;
    }
    while (*p == ' ') p++;
    stm = (*p == 'R' || *p == 'r') ? 1 : 0;
    ntroops[0] = ntroops[1] = 0;
    hsh = 0;
    for (int i = 0; i < NSQ; i++) {
        if (isTroop(bd[i])) ntroops[colorOf(bd[i])]++;
        if (bd[i]) hsh ^= zob[(int)bd[i]][i];
    }
    if (stm) hsh ^= zside;
    wallScores(wsc);
    return 1;
}

static void sqName(int sq, char *out) { out[0] = 'a' + sq % 9; out[1] = '1' + sq / 9; out[2] = 0; }
static void moveStr(Move m, char *out) {
    if (MTYPE(m) == 2) { strcpy(out, "pass"); return; }
    char a[3], b[3];
    sqName(MFROM(m), a);
    if (MTYPE(m) == 1) { sprintf(out, "%s#", a); return; }
    sqName(MTO(m), b);
    sprintf(out, "%s-%s", a, b);
}

/* ---------- move generation ---------- */
static int genMoves(Move *ml, int capsOnly) {
    int n = 0;
    if (ntroops[stm] == 0) { if (!capsOnly) ml[n++] = PASSMOVE; return n; }
    for (int sq = 0; sq < NSQ; sq++) {
        int p = bd[sq];
        if (!isTroop(p) || colorOf(p) != stm) continue;
        int k = p & 7, r = sq / 9, c = sq % 9;
        for (int d = 0; d < 8; d++) {
            int tr = r + DR[d] * k, tc = c + DC[d] * k;
            if (tr < 0 || tr > 8 || tc < 0 || tc > 8) continue;
            int ok = 1;
            for (int i = 1; i < k; i++)
                if (bd[(r + DR[d] * i) * 9 + c + DC[d] * i]) { ok = 0; break; }
            if (!ok) continue;
            int t = tr * 9 + tc, q = bd[t];
            if (q == 0) { if (!capsOnly) ml[n++] = MV(sq, t, 0); }
            else if (isTroop(q) && colorOf(q) != stm) ml[n++] = MV(sq, t, 0);
        }
        if (!capsOnly) ml[n++] = MV(sq, sq, 1);
    }
    return n;
}

typedef struct { int8_t from, to, fp, cap; Move m; } Undo;

static void makeMove(Move m, Undo *u) {
    u->m = m;
    if (MTYPE(m) == 2) { stm ^= 1; hsh ^= zside; return; }
    int f = MFROM(m), t = MTO(m), p = bd[f];
    u->from = (int8_t)f; u->to = (int8_t)t; u->fp = (int8_t)p;
    int wall = stm ? RWALL : BWALL;
    if (MTYPE(m) == 1) {
        hsh ^= zob[p][f] ^ zob[wall][f];
        bd[f] = (int8_t)wall; ntroops[stm]--; u->cap = 0; wsc[stm] += relRow(f, stm);
    } else {
        int q = bd[t];
        u->cap = (int8_t)q;
        if (q) { hsh ^= zob[q][t]; ntroops[stm ^ 1]--; }
        hsh ^= zob[p][f];
        bd[f] = 0;
        int np = ((p & 7) == 1) ? wall : p - 1;
        if (np == wall) { ntroops[stm]--; wsc[stm] += relRow(t, stm); }
        bd[t] = (int8_t)np;
        hsh ^= zob[np][t];
    }
    stm ^= 1; hsh ^= zside;
}

static void unmakeMove(Undo *u) {
    Move m = u->m;
    stm ^= 1; hsh ^= zside;
    if (MTYPE(m) == 2) return;
    int f = u->from, t = u->to, p = u->fp;
    int wall = stm ? RWALL : BWALL;
    if (MTYPE(m) == 1) {
        hsh ^= zob[p][f] ^ zob[wall][f];
        bd[f] = (int8_t)p; ntroops[stm]++; wsc[stm] -= relRow(f, stm);
    } else {
        int np = bd[t];
        hsh ^= zob[np][t];
        if (np == wall) { ntroops[stm]++; wsc[stm] -= relRow(t, stm); }
        bd[t] = u->cap;
        if (u->cap) { hsh ^= zob[(int)u->cap][t]; ntroops[stm ^ 1]++; }
        bd[f] = (int8_t)p;
        hsh ^= zob[p][f];
    }
}

/* ---------- evaluation ---------- */
static void wallScores(int *ws) {
    ws[0] = ws[1] = 0;
    for (int sq = 0; sq < NSQ; sq++) {
        if (bd[sq] == BWALL) ws[0] += relRow(sq, 0);
        else if (bd[sq] == RWALL) ws[1] += relRow(sq, 1);
    }
}

static int8_t attacked[NSQ];
static int EV = 0; static double EK = 0.3;
static const double Edat[10][5] = {
    {0},
    {1, 1.93, 3.00, 4.94, 2.37},
    {2, 2.06, 3.54, 3.46, 3.42},
    {3, 3.58, 4.70, -1, -1},
    {4, 4.49, 6.19, -1, -1},
    {5, 5.51, 6.58, 5.94, -1},
    {6, 6.35, 6.84, 6.22, -1},
    {7, 7.41, -1, -1, -1},
    {8, 8.46, 7.59, -1, -1},
    {9, 8.66, 8.63, -1, -1}};
static int Etab[10][5];
static void initE(void) {
    for (int r = 1; r <= 9; r++) for (int m = 0; m <= 4; m++)
        Etab[r][m] = Edat[r][m] >= 0 ? (int)(100 * Edat[r][m]) : Ptab[r][m];
}
static double PH = 0.3, PH2 = 0.05;
static int QD = 2;
static int LM = 0;
static int MOB = 0, mob1 = 0;
static int NM = 0, NMR = 2, TEMPO = 100, tempo1 = 100;
static int FP = 1, FPR = 250, FPM = 300;

static int troopValue(int sq) {
    int p = bd[sq], c = colorOf(p), k = p & 7, r = sq / 9, cc = sq % 9;
    int rr = relRow(sq, c);
    int base = 100 * rr;
    int best = base, nmob = 0;
    for (int d = 0; d < 8; d++) {
        int tr = r + DR[d] * k, tc = cc + DC[d] * k;
        if (tr < 0 || tr > 8 || tc < 0 || tc > 8) continue;
        int ok = 1;
        for (int i = 1; i < k; i++)
            if (bd[(r + DR[d] * i) * 9 + cc + DC[d] * i]) { ok = 0; break; }
        if (!ok) continue;
        int t = tr * 9 + tc, q = bd[t];
        if (q != 0) {
            if (!(isTroop(q) && colorOf(q) != c)) continue;
            attacked[t] = 1;
        }
        int v = EV ? Etab[relRow(t, c)][k - 1] : Ptab[relRow(t, c)][k - 1];
        if (v > best) best = v;
        nmob++;
    }
    base += MOB * nmob;
    if (EV) { int e = Etab[rr][k]; return e + (int)(EK * (best - e)); }
    return base + (int)(PA * (best - base));
}

static int evaluate(void) {
    int s[2] = {0, 0};
    int tv[NSQ];
    memset(attacked, 0, sizeof attacked);
    for (int sq = 0; sq < NSQ; sq++) {
        int p = bd[sq];
        if (!p) continue;
        int c = colorOf(p);
        if ((p & 7) == 5) s[c] += 100 * relRow(sq, c);
        else { tv[sq] = troopValue(sq); s[c] += tv[sq]; }
    }
    /* hanging troops of side to move: it can save at most one */
    int sum = 0, mx = 0;
    for (int sq = 0; sq < NSQ; sq++) {
        if (!attacked[sq]) continue;
        int p = bd[sq];
        if (colorOf(p) != stm) continue;
        sum += tv[sq];
        if (tv[sq] > mx) mx = tv[sq];
    }
    s[stm] -= (int)(PH * (sum - mx) + PH2 * mx);
    int v = s[0] - s[1];
    return (stm ? -v : v) + TEMPO;
}

/* terminal / proven: returns 1 if decided and sets *score (stm perspective) */
static int decided(int *score) {
    int *ws = wsc;
    int me = stm, op = stm ^ 1;
    if (ntroops[0] == 0 && ntroops[1] == 0) {
        int d = ws[me] - ws[op];
        int iwin = (ws[0] > ws[1]) ? (me == 0) : (me == 1);
        *score = (iwin ? WIN : -WIN) + 100 * d;
        return 1;
    }
    /* Blue certainly wins if blue walls > red walls + 9*red troops */
    int bwin = ws[0] > ws[1] + 9 * ntroops[1];
    int rwin = ws[1] >= ws[0] + 9 * ntroops[0];
    if (bwin || rwin) {
        int e = evaluate();
        if (e > 50000) e = 50000;
        if (e < -50000) e = -50000;
        int iwin = bwin ? (me == 0) : (me == 1);
        *score = iwin ? WIN + (e > 0 ? e : 0) : -WIN + (e < 0 ? e : 0);
        return 1;
    }
    return 0;
}

/* ---------- search ---------- */
typedef struct { uint64_t key; int32_t score; Move move; int8_t depth; uint8_t flag; } TTE;
#define TTBITS 22
static TTE *tt;
static double tStart, tHard;
static int stopFlag;
static long long nodes;
static Move killers[MAXPLY][2];
static int hist[2][NSQ][NSQ];

static double now(void) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static void checkTime(void) {
    if ((nodes & 1023) == 0 && now() > tHard) stopFlag = 1;
}

static int pieceVal(int p) { return (p & 7) * 10; }

static void scoreMoves(Move *ml, int *sc, int n, Move ttm, int ply) {
    for (int i = 0; i < n; i++) {
        Move m = ml[i];
        int s;
        if (m == ttm) s = 1 << 30;
        else if (MTYPE(m) == 0 && bd[MTO(m)]) s = (1 << 28) + pieceVal(bd[MTO(m)]) * 16 - (bd[MFROM(m)] & 7);
        else if (ply < MAXPLY && (m == killers[ply][0] || m == killers[ply][1])) s = 1 << 27;
        else {
            s = hist[stm][MFROM(m)][MTO(m)];
            /* forward progress hint */
            if (MTYPE(m) == 0) s += 4 * (relRow(MTO(m), stm) - relRow(MFROM(m), stm));
        }
        sc[i] = s;
    }
}

static Move pickNext(Move *ml, int *sc, int n, int i) {
    int b = i;
    for (int j = i + 1; j < n; j++) if (sc[j] > sc[b]) b = j;
    Move t = ml[i]; ml[i] = ml[b]; ml[b] = t;
    int ts = sc[i]; sc[i] = sc[b]; sc[b] = ts;
    return ml[i];
}

static int qsearch(int alpha, int beta, int ply, int qd) {
    nodes++; checkTime();
    if (stopFlag) return 0;
    int ds;
    if (decided(&ds)) return ds;
    int stand = evaluate();
    if (stand >= beta || qd >= QD || ply >= MAXPLY - 1) return stand;
    if (stand > alpha) alpha = stand;
    Move ml[64 * 9]; int sc[64 * 9];
    int n = genMoves(ml, 1);
    scoreMoves(ml, sc, n, 0, MAXPLY);
    for (int i = 0; i < n; i++) {
        Move m = pickNext(ml, sc, n, i);
        Undo u; makeMove(m, &u);
        int v = -qsearch(-beta, -alpha, ply + 1, qd + 1);
        unmakeMove(&u);
        if (stopFlag) return 0;
        if (v > alpha) { alpha = v; if (v >= beta) return v; }
    }
    return alpha;
}

static int search(int depth, int alpha, int beta, int ply) {
    int ds;
    if (decided(&ds)) return ds;
    if (depth <= 0) return qsearch(alpha, beta, ply, 0);
    nodes++; checkTime();
    if (stopFlag) return 0;
    if (ply >= MAXPLY - 1) return evaluate();
    int pv = beta - alpha > 1;
    TTE *e = &tt[hsh & ((1u << TTBITS) - 1)];
    Move ttm = 0;
    if (e->key == hsh) {
        ttm = e->move;
        if (!pv && e->depth >= depth) {
            int s = e->score;
            if (e->flag == 0) return s;
            if (e->flag == 1 && s >= beta) return s;
            if (e->flag == 2 && s <= alpha) return s;
        }
    }
    int fut = 0;
    if (!pv && FP && depth <= 3 && ntroops[stm] > 0) {
        int se = evaluate();
        if (se - FPR * depth >= beta) return se;
        if (depth <= 2 && se + FPM * depth <= alpha) fut = 1;
    }
    if (NM && !pv && depth >= 3 && ntroops[stm] > 0 && ntroops[stm ^ 1] > 0 && ply > 0) {
        int se = evaluate();
        if (se >= beta) {
            stm ^= 1; hsh ^= zside;
            int v = -search(depth - 1 - NMR, -beta, -beta + 1, ply + 1);
            stm ^= 1; hsh ^= zside;
            if (stopFlag) return 0;
            if (v >= beta && v < WIN / 2) return v;
        }
    }
    Move ml[64 * 9]; int sc[64 * 9];
    int n = genMoves(ml, 0);
    scoreMoves(ml, sc, n, ttm, ply);
    int best = -INF, oalpha = alpha;
    Move bm = 0;
    for (int i = 0; i < n; i++) {
        Move m = pickNext(ml, sc, n, i);
        int quiet = !(MTYPE(m) == 0 && bd[MTO(m)]);
        if (fut && quiet && i > 0 && m != ttm) continue;
        Undo u; makeMove(m, &u);
        int v;
        if (i == 0) v = -search(depth - 1, -beta, -alpha, ply + 1);
        else {
            int red = 0;
            if (LM == 0) { if (depth >= 3 && i >= 4 && quiet) red = 1 + (i >= 16 && depth >= 5); }
            else if (LM == 1) { if (depth >= 3 && i >= 3 && quiet) red = 1 + (i >= 8 && depth >= 4) + (i >= 30 && depth >= 6); }
            else if (LM == 2) { if (depth >= 2 && i >= 3 && quiet) red = 1 + (i >= 10 && depth >= 4); }
            else if (LM == 3) { red = 0; }
            if (red > depth - 1) red = depth - 1;
            v = -search(depth - 1 - red, -alpha - 1, -alpha, ply + 1);
            if (v > alpha && red) v = -search(depth - 1, -alpha - 1, -alpha, ply + 1);
            if (v > alpha && v < beta) v = -search(depth - 1, -beta, -alpha, ply + 1);
        }
        unmakeMove(&u);
        if (stopFlag) return 0;
        if (v > best) {
            best = v; bm = m;
            if (v > alpha) {
                alpha = v;
                if (v >= beta) {
                    if (quiet && ply < MAXPLY) {
                        if (killers[ply][0] != m) { killers[ply][1] = killers[ply][0]; killers[ply][0] = m; }
                        int *h = &hist[stm][MFROM(m)][MTO(m)];
                        *h += depth * depth;
                        if (*h > (1 << 26)) {
                            for (int a = 0; a < 2; a++) for (int b = 0; b < NSQ; b++) for (int c = 0; c < NSQ; c++) hist[a][b][c] /= 2;
                        }
                    }
                    break;
                }
            }
        }
    }
    e->key = hsh; e->score = best; e->move = bm; e->depth = (int8_t)depth;
    e->flag = best >= beta ? 1 : (best <= oalpha ? 2 : 0);
    return best;
}

/* ---------- root ---------- */
typedef struct { Move m; int score; int depth; } RootMove;
static RootMove rm[64 * 9];
static int nroot;
static int maxDepthDone;
static int fixedDepth = 0, phase2Depth = 0;
static int rootMode = 0, rootMode1 = 0, rootMode2 = 0;

static void rootSearchOld(double ms) {
    Move ml[64 * 9];
    nroot = genMoves(ml, 0);
    for (int i = 0; i < nroot; i++) { rm[i].m = ml[i]; rm[i].score = 0; rm[i].depth = 0; }
    tStart = now();
    tHard = tStart + ms * 0.8;
    stopFlag = 0; nodes = 0;
    memset(killers, 0, sizeof killers);
    memset(hist, 0, sizeof hist);
    /* initial ordering by static eval after move */
    for (int i = 0; i < nroot; i++) {
        Undo u; makeMove(rm[i].m, &u);
        int ds;
        rm[i].score = decided(&ds) ? -ds : -qsearch(-INF, INF, 1, 0);
        unmakeMove(&u);
    }
    maxDepthDone = 0;
    for (int depth = 1; depth < 60; depth++) {
        int completed = 1, iterBest = -INF;
        for (int i = 0; i < nroot; i++) {
            Undo u; makeMove(rm[i].m, &u);
            int prev = rm[i].score, v;
            if (depth == 1) v = -search(0, -INF, INF, 1);
            else if (rootMode == 1 && i > 0) {
                int a = iterBest;
                v = -search(depth - 1, -a - 1, -a, 1);
                if (!stopFlag && v > a) v = -search(depth - 1, -INF, -a, 1);
            } else {
                int w = 40;
                int lo = prev - w, hi = prev + w;
                for (;;) {
                    if (lo < -INF) lo = -INF;
                    if (hi > INF) hi = INF;
                    v = -search(depth - 1, -hi, -lo, 1);
                    if (stopFlag) break;
                    if (v <= lo && lo > -INF) { w *= 4; lo = v - w; }
                    else if (v >= hi && hi < INF) { w *= 4; hi = v + w; }
                    else break;
                }
            }
            unmakeMove(&u);
            if (stopFlag) { completed = 0; break; }
            rm[i].score = v; rm[i].depth = depth;
            if (v > iterBest) iterBest = v;
        }
        /* stable sort by depth then score: prefer deeper searched */
        for (int i = 1; i < nroot; i++) {
            RootMove x = rm[i]; int j = i - 1;
            while (j >= 0 && (rm[j].score < x.score)) { rm[j + 1] = rm[j]; j--; }
            rm[j + 1] = x;
        }
        if (!completed) break;
        maxDepthDone = depth;
        /* all decided? stop */
        int allDecided = 1;
        for (int i = 0; i < nroot; i++) if (rm[i].score < WIN / 2 && rm[i].score > -WIN / 2) { allDecided = 0; break; }
        if (allDecided && depth > 2) break;
        double el = now() - tStart;
        if (fixedDepth) { if (depth >= fixedDepth) break; }
        else if (el > ms * 0.5) break;
        if (nroot == 1 && depth >= 2) break;
    }
}


/* exact score of current position's parent move (call after makeMove): aspiration around prev */
static int exactChild(int depth, int prev, int asp) {
    if (!asp) return -search(depth - 1, -INF, INF, 1);
    int w = 40, lo = prev - w, hi = prev + w, v;
    for (;;) {
        if (lo < -INF) lo = -INF;
        if (hi > INF) hi = INF;
        v = -search(depth - 1, -hi, -lo, 1);
        if (stopFlag) return v;
        if (v <= lo && lo > -INF) { w *= 4; lo = v - w; }
        else if (v >= hi && hi < INF) { w *= 4; hi = v + w; }
        else return v;
    }
}

static double P1S = 0.3, P1H = 0.6, TOTH = 0.8;

static void rootSearchNew(double ms) {
    Move ml[64 * 9];
    nroot = genMoves(ml, 0);
    for (int i = 0; i < nroot; i++) { rm[i].m = ml[i]; rm[i].score = 0; rm[i].depth = 0; }
    tStart = now();
    tHard = tStart + ms * P1H;
    stopFlag = 0; nodes = 0;
    memset(killers, 0, sizeof killers);
    memset(hist, 0, sizeof hist);
    for (int i = 0; i < nroot; i++) {
        Undo u; makeMove(rm[i].m, &u);
        int ds;
        rm[i].score = decided(&ds) ? -ds : -qsearch(-INF, INF, 1, 0);
        unmakeMove(&u);
    }
    for (int i = 1; i < nroot; i++) {
        RootMove x = rm[i]; int j = i - 1;
        while (j >= 0 && rm[j].score < x.score) { rm[j + 1] = rm[j]; j--; }
        rm[j + 1] = x;
    }
    if (nroot == 1) return;
    /* phase 1: PVS root to find the best move */
    tHard = tStart + ms * P1H;
    int bestScore = rm[0].score;
    maxDepthDone = 0;
    for (int depth = 1; depth < 60; depth++) {
        int iterBest = -INF;
        for (int i = 0; i < nroot; i++) {
            Undo u; makeMove(rm[i].m, &u);
            int v;
            if (i == 0) v = exactChild(depth, rm[0].score, depth > 1);
            else {
                v = -search(depth - 1, -iterBest - 1, -iterBest, 1);
                if (!stopFlag && v > iterBest) v = -search(depth - 1, -INF, -iterBest, 1);
            }
            unmakeMove(&u);
            if (stopFlag) break;
            rm[i].score = v;
            if (i == 0 || v > iterBest) {
                iterBest = v;
                RootMove x = rm[i];
                for (int j = i; j > 0; j--) rm[j] = rm[j - 1];
                rm[0] = x;
            }
        }
        if (stopFlag) {
            if (iterBest > -INF) bestScore = rm[0].score;
            break;
        }
        bestScore = rm[0].score;
        maxDepthDone = depth;
        /* order the rest by their (bound) scores */
        for (int i = 2; i < nroot; i++) {
            RootMove x = rm[i]; int j = i - 1;
            while (j >= 1 && rm[j].score < x.score) { rm[j + 1] = rm[j]; j--; }
            rm[j + 1] = x;
        }
        if (bestScore >= WIN / 2 || bestScore <= -WIN / 2) { if (depth > 2) break; }
        if (fixedDepth) { if (depth >= fixedDepth) break; }
        else if (now() - tStart > ms * P1S) break;
    }
    if (maxDepthDone == 0) maxDepthDone = 1;
    /* phase 2: exact scores for every move at a common depth */
    stopFlag = 0;
    tHard = tStart + ms * TOTH;
    static int cur[64 * 9], done[64 * 9];
    int doneDepth = 0;
    for (int i = 0; i < nroot; i++) cur[i] = rm[i].score;
    for (int d2 = 1; d2 <= maxDepthDone; d2++) {
        int i;
        for (i = 0; i < nroot; i++) {
            Undo u; makeMove(rm[i].m, &u);
            int v = exactChild(d2, cur[i], d2 > 1);
            unmakeMove(&u);
            if (stopFlag) break;
            cur[i] = v;
        }
        if (stopFlag) break;
        memcpy(done, cur, sizeof(int) * nroot);
        doneDepth = d2;
    }
    if (doneDepth == 0) {
        /* fall back: initial scores ordering only (clamped below best) */
        for (int i = 1; i < nroot; i++) if (rm[i].score > bestScore) rm[i].score = bestScore;
        rm[0].score = bestScore;
    } else {
        int vm = done[0];
        int normal = bestScore < WIN / 2 && bestScore > -WIN / 2 && vm < WIN / 2 && vm > -WIN / 2;
        rm[0].score = bestScore;
        for (int i = 1; i < nroot; i++) {
            int v = done[i];
            if (doneDepth == maxDepthDone) { /* same depth: raw */ }
            else if (normal && v < WIN / 2 && v > -WIN / 2) {
                v = bestScore + (v - vm);
                if (v >= WIN / 2) v = WIN / 2 - 1;
                if (v <= -WIN / 2) v = -WIN / 2 + 1;
            }
            if (v > bestScore) v = bestScore;
            rm[i].score = v;
        }
    }
    for (int i = 2; i < nroot; i++) {
        RootMove x = rm[i]; int j = i - 1;
        while (j >= 1 && rm[j].score < x.score) { rm[j + 1] = rm[j]; j--; }
        rm[j + 1] = x;
    }
    phase2Depth = doneDepth;
}

static void rootSearch(double ms) {
    if (rootMode == 2) rootSearchOld(ms); else rootSearchNew(ms);
}

static int outScore(int s) {
    if (s >= WIN / 2) { int d = (s - WIN) / 100; if (d < 0) d = 0; return 30001 + d; }
    if (s <= -WIN / 2) { int d = (s + WIN) / 100; if (d > 0) d = 0; return -30001 + d; }
    return (s >= 0) ? (s + 50) / 100 : -((-s + 50) / 100);
}

/* ---------- self-play for tuning ---------- */
static void posStr(char *out) {
    const char *ch = ".ABCDW..?abcdw";
    int n = 0;
    for (int r = 8; r >= 0; r--) {
        for (int c = 0; c < 9; c++) out[n++] = ch[(int)bd[r * 9 + c]];
        if (r) out[n++] = '/';
    }
    out[n++] = ' '; out[n++] = stm ? 'R' : 'B'; out[n] = 0;
}
static double ph1, ph2, phb1, phb2;
static int ev1 = 0, ev2 = 0; static double ek1 = 0.3, ek2 = 0.3;
static int nm1 = 0;
static int fp1 = 1, fpr1 = 250, fpm1 = 300;
static double tmul = 1, p1s1 = 0.3, p1h1 = 0.6;
static int qd1 = 2, qd2 = 2, lm1 = 0, lm2 = 0;
static double sumv[10][5]; static long cntv[10][5];
static void selfplay(int games, double ms, double a1, double b1, double a2, double b2) {
    const char *start = "ddddddddd/ddddddddd/........./........./........./........./........./DDDDDDDDD/DDDDDDDDD B";
    int win1 = 0; double marg = 0;
    if (getenv("SEED")) rng ^= (uint64_t)atoi(getenv("SEED")) * 0x9E3779B97F4A7C15ULL;
    for (int g = 0; g < games; g++) {
        parsePos(start);
        rng ^= (uint64_t)(g + 1) * 0x123456789ULL;
        int p1blue = (g % 2 == 0);
        static int idb[NSQ]; static int obsId[20000], obsR[20000], obsM[20000]; int nobs = 0;
        static int outcome[64];
        for (int q = 0; q < NSQ; q++) idb[q] = isTroop(bd[q]) ? q % 64 : -1;
        { int k = 0; for (int q = 0; q < NSQ; q++) if (isTroop(bd[q])) idb[q] = k++; }
        for (int q = 0; q < 64; q++) outcome[q] = 0;
        for (int ply = 0; ply < 400; ply++) {
            if (ntroops[0] == 0 && ntroops[1] == 0) break;
            for (int q = 0; q < NSQ; q++) if (isTroop(bd[q]) && nobs < 20000) {
                obsId[nobs] = idb[q]; obsR[nobs] = relRow(q, colorOf(bd[q])); obsM[nobs] = bd[q] & 7; nobs++; }
            Move ml[64 * 9];
            Move m;
            if (ply < 2) { int n = genMoves(ml, 0); m = ml[rnd64() % n]; (void)n; }
            else {
                int p1 = (stm == 0) == p1blue;
                PA = p1 ? a1 : a2; PB = p1 ? b1 : b2; PH = p1 ? ph1 : ph2; PH2 = p1 ? phb1 : phb2; initTables(); rootMode = p1 ? rootMode1 : rootMode2; QD = p1 ? qd1 : qd2; P1S = p1 ? p1s1 : 0.3; P1H = p1 ? p1h1 : 0.6; LM = p1 ? lm1 : lm2; FP = p1 ? fp1 : 1; NM = p1 ? nm1 : 0; TEMPO = p1 ? tempo1 : 100; MOB = p1 ? mob1 : 0; EV = p1 ? ev1 : ev2; EK = p1 ? ek1 : ek2; FPR = fpr1; FPM = fpm1;
                memset(tt, 0, sizeof(TTE) << TTBITS);
                rootSearch(p1 ? ms * tmul : ms);
                m = rm[0].m;
            }
            if (getenv("VERB")) { char ps[100], mb[16]; posStr(ps); moveStr(m, mb); printf("%d %s %s %d\n", ply, ps, mb, ply>=2?outScore(rm[0].score):0); }
            int mf = MFROM(m), mt = MTO(m), mc = stm;
            Undo u; makeMove(m, &u);
            if (MTYPE(m) == 1) outcome[idb[mf]] = relRow(mf, mc);
            else if (MTYPE(m) == 0) {
                int id = idb[mf]; idb[mf] = -1; idb[mt] = id;
                if (!isTroop(bd[mt])) outcome[id] = relRow(mt, mc);
            }
        }
        for (int q = 0; q < nobs; q++) { sumv[obsR[q]][obsM[q]] += outcome[obsId[q]]; cntv[obsR[q]][obsM[q]]++; }
        int ws[2]; wallScores(ws);
        int blueWins = ws[0] > ws[1];
        if (blueWins == p1blue) win1++;
        marg += p1blue ? ws[0] - ws[1] : ws[1] - ws[0];
        printf("game %d: p1 %s B%d R%d -> %s\n", g, p1blue ? "blue" : "red", ws[0], ws[1], (blueWins == p1blue) ? "p1" : "p2");
        fflush(stdout);
    }
    if (getenv("RAW")) for (int r = 1; r <= 9; r++) for (int m = 1; m <= 4; m++) printf("S %d %d %.0f %ld\n", r, m, sumv[r][m], cntv[r][m]);
    if (getenv("STATS")) for (int r = 1; r <= 9; r++) { for (int m = 1; m <= 4; m++) printf(" %5.2f(%6ld)", cntv[r][m] ? sumv[r][m] / cntv[r][m] : 0, cntv[r][m]); printf("  row %d\n", r); }
    printf("p1 wins %d/%d margin %.2f\n", win1, games, marg / games);
}

int main(int argc, char **argv) {
    initZob();
    initTables();
    tt = calloc((size_t)1 << TTBITS, sizeof(TTE));
    if (!tt) return 1;
    if (argc >= 2 && !strcmp(argv[1], "selfplay")) {
        int g = argc > 2 ? atoi(argv[2]) : 10;
        double ms = argc > 3 ? atof(argv[3]) : 200;
        double a1 = argc > 4 ? atof(argv[4]) : PA, b1 = argc > 5 ? atof(argv[5]) : PB;
        double a2 = argc > 6 ? atof(argv[6]) : PA, b2 = argc > 7 ? atof(argv[7]) : PB;
        ph1 = argc > 8 ? atof(argv[8]) : PH; phb1 = argc > 9 ? atof(argv[9]) : PH2;
        ph2 = argc > 10 ? atof(argv[10]) : PH; phb2 = argc > 11 ? atof(argv[11]) : PH2;
        if (getenv("P1S1")) p1s1 = atof(getenv("P1S1"));
        if (getenv("P1H1")) p1h1 = atof(getenv("P1H1"));
        if (getenv("EV1")) ev1 = atoi(getenv("EV1"));
        if (getenv("EV2")) ev2 = atoi(getenv("EV2"));
        if (getenv("EK1")) ek1 = atof(getenv("EK1"));
        if (getenv("EK2")) ek2 = atof(getenv("EK2"));
        if (getenv("MOB1")) mob1 = atoi(getenv("MOB1"));
        if (getenv("TEMPO1")) tempo1 = atoi(getenv("TEMPO1"));
        if (getenv("NM1")) nm1 = atoi(getenv("NM1"));
        if (getenv("NMR")) NMR = atoi(getenv("NMR"));
        if (getenv("FP1")) fp1 = atoi(getenv("FP1"));
        if (getenv("FPR")) fpr1 = atoi(getenv("FPR"));
        if (getenv("FPM")) fpm1 = atoi(getenv("FPM"));
        if (getenv("TM1")) tmul = atof(getenv("TM1"));
        if (getenv("LM1")) lm1 = atoi(getenv("LM1"));
        if (getenv("QD1")) qd1 = atoi(getenv("QD1"));
        if (getenv("QD2")) qd2 = atoi(getenv("QD2"));
        if (getenv("RM1")) rootMode1 = atoi(getenv("RM1"));
        if (getenv("RM2")) rootMode2 = atoi(getenv("RM2"));
        selfplay(g, ms, a1, b1, a2, b2);
        return 0;
    }
    if (getenv("DEPTH")) fixedDepth = atoi(getenv("DEPTH"));
    if (getenv("RM")) rootMode = atoi(getenv("RM"));
    if (getenv("QD")) QD = atoi(getenv("QD"));
    if (argc < 4) { fprintf(stderr, "usage: engine move|analyze \"<pos>\" ms\n"); return 1; }
    if (!parsePos(argv[2])) { fprintf(stderr, "bad position\n"); return 1; }
    double ms = atof(argv[3]);
    if (ms < 1) ms = 1;
    rootSearch(ms);
    char buf[16];
    if (!strcmp(argv[1], "move")) {
        moveStr(rm[0].m, buf);
        printf("%s\n", buf);
    } else {
        for (int i = 0; i < nroot; i++) {
            moveStr(rm[i].m, buf);
            printf("%s %d\n", buf, outScore(rm[i].score));
        }
        if (getenv("MARCHES_DEBUG")) fprintf(stderr, "depth %d p2 %d nodes %lld\n", maxDepthDone, phase2Depth, nodes);
    }
    fflush(stdout);
    return 0;
}

/* Marches engine: iterative deepening alpha-beta with TT, quiescence on captures. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <math.h>
#ifdef DEV
#define DEBUGP getenv("MDEBUG")
#else
#define DEBUGP 0
#endif

/* piece codes: 0 empty, 1..4 blue troop, 5 blue wall, 6..9 red troop (n=code-5), 10 red wall */
#define EMPTY 0
#define BWALL 5
#define RWALL 10
#define SCALE 100
#define WINBASE (30001 * SCALE)
#define INF 100000000
#define MAXPLY 128

typedef struct { uint8_t from, to; } Move; /* to==from: build; from==255: pass */

static uint8_t board[81];
static int side; /* 0 blue, 1 red */
static int ntroops[2];
static uint64_t zob[11][81], zside, hkey;

/* eval params */
static int P_ALPHA = 55; /* percent of potential gain credited */
static int bestrow[10][5];

static int isTroop(int p) { return (p >= 1 && p <= 4) || (p >= 6 && p <= 9); }
static int owner(int p) { return p <= 5 ? 0 : 1; }
static int marches(int p) { return p <= 5 ? p : p - 5; }

static const int DR[8] = {1, 1, 0, -1, -1, -1, 0, 1};
static const int DC[8] = {0, 1, 1, 1, 0, -1, -1, -1};
static const int DELTA[8] = {9, 10, 1, -8, -9, -10, -1, 8};
static uint8_t land[5][81][8];

static struct timespec tstart;
static double tlimit;
static long nodes;
static int stopflag;
static long nodelimit;
static int P_TEMPO = 0;
static int P_NMP = 1;
static int P_LMR = 1;
static int lmrtab[64][200];

static double elapsed_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (t.tv_sec - tstart.tv_sec) * 1000.0 + (t.tv_nsec - tstart.tv_nsec) / 1e6; }

/* ---------------- TT ---------------- */
typedef struct { uint64_t key; int32_t score; uint8_t mf, mt; int8_t depth; uint8_t flag; } TTE;
#define TTBITS 22
static TTE *tt;
enum { TT_EXACT = 1, TT_LOWER = 2, TT_UPPER = 3 };

static uint64_t rng = 0x9E3779B97F4A7C15ULL;
static uint64_t rnd64(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return rng; }

static void init_tables(void) {
    for (int n = 0; n <= 4; n++) for (int sq = 0; sq < 81; sq++) for (int d = 0; d < 8; d++) {
        int rr = sq / 9 + DR[d] * n, cc = sq % 9 + DC[d] * n;
        land[n][sq][d] = (rr < 0 || rr > 8 || cc < 0 || cc > 8) ? 255 : rr * 9 + cc;
    }
    for (int p = 0; p < 11; p++) for (int s = 0; s < 81; s++) zob[p][s] = rnd64();
    zside = rnd64();
    for (int n = 0; n <= 4; n++)
        for (int r = 1; r <= 9; r++) {
            int b = r;
            if (n > 0) {
                if (bestrow[r][n - 1] > b) b = bestrow[r][n - 1];
                if (r + n <= 9 && bestrow[r + n][n - 1] > b) b = bestrow[r + n][n - 1];
                if (r - n >= 1 && bestrow[r - n][n - 1] > b) b = bestrow[r - n][n - 1];
            }
            bestrow[r][n] = b;
        }
}

static uint64_t compute_hash(void) {
    uint64_t h = 0;
    for (int s = 0; s < 81; s++) if (board[s]) h ^= zob[board[s]][s];
    if (side) h ^= zside;
    return h;
}

/* ---------------- moves ---------------- */
static int gen_moves(Move *mv, int capsOnly) {
    int n = 0;
    if (ntroops[side] == 0) { if (!capsOnly) { mv[0].from = 255; mv[0].to = 255; n = 1; } return n; }
    for (int s = 0; s < 81; s++) {
        int p = board[s];
        if (!isTroop(p) || owner(p) != side) continue;
        int m = marches(p);
        for (int d = 0; d < 8; d++) {
            int t = land[m][s][d];
            if (t == 255) continue;
            int ok = 1, dl = DELTA[d];
            for (int k = 1, x = s + dl; k < m; k++, x += dl) if (board[x]) { ok = 0; break; }
            if (!ok) continue;
            int q = board[t];
            if (q == EMPTY) { if (capsOnly) continue; }
            else if (!(isTroop(q) && owner(q) != side)) continue;
            mv[n].from = s; mv[n].to = t; n++;
        }
        if (!capsOnly) { mv[n].from = s; mv[n].to = s; n++; }
    }
    return n;
}

typedef struct { uint8_t cap, moved; } Undo;

static void make_move(Move m, Undo *u) {
    if (m.from == 255) { side ^= 1; hkey ^= zside; return; }
    int p = board[m.from];
    u->moved = p;
    if (m.to == m.from) {
        int w = side ? RWALL : BWALL;
        hkey ^= zob[p][m.from] ^ zob[w][m.from];
        board[m.from] = w; ntroops[side]--; u->cap = 0;
    } else {
        int q = board[m.to];
        u->cap = q;
        if (q) { hkey ^= zob[q][m.to]; ntroops[side ^ 1]--; }
        int np;
        if (marches(p) == 1) { np = side ? RWALL : BWALL; ntroops[side]--; }
        else np = p - 1;
        hkey ^= zob[p][m.from] ^ zob[np][m.to];
        board[m.from] = EMPTY; board[m.to] = np;
    }
    side ^= 1; hkey ^= zside;
}

static void unmake_move(Move m, Undo *u) {
    side ^= 1; hkey ^= zside;
    if (m.from == 255) return;
    int p = u->moved;
    if (m.to == m.from) {
        hkey ^= zob[p][m.from] ^ zob[board[m.from]][m.from];
        board[m.from] = p; ntroops[side]++;
    } else {
        int np = board[m.to];
        if (np == BWALL || np == RWALL) ntroops[side]++;
        hkey ^= zob[p][m.from] ^ zob[np][m.to];
        board[m.from] = p; board[m.to] = u->cap;
        if (u->cap) { hkey ^= zob[u->cap][m.to]; ntroops[side ^ 1]++; }
    }
}

/* ---------------- eval ---------------- */
static int final_diff_blue(void) {
    int d = 0;
    for (int s = 0; s < 81; s++) {
        if (board[s] == BWALL) d += s / 9 + 1;
        else if (board[s] == RWALL) d -= 9 - s / 9;
    }
    return d;
}

static int terminal_score(void) { /* from side to move */
    int d = final_diff_blue();
    int bluewins = d > 0;
    int v = WINBASE + (d < 0 ? -d : d) * SCALE;
    if (side == 0) return bluewins ? v : -v;
    return bluewins ? -v : v;
}

static int P_MODE = 1;

static int P_THREAT = 0;
static uint8_t attacked[81];

/* one-step board-aware potential; marks enemy troops this troop can capture */
static int P_MODE2 = 0;
static int reach2(int bl, int n, int r0, int c0) {
    int rel = bl ? r0 + 1 : 9 - r0;
    if (n == 0) return rel;
    int b = rel;
    for (int d = 0; d < 8; d++) {
        int rr = r0 + DR[d] * n, cc = c0 + DC[d] * n;
        if (rr < 0 || rr > 8 || cc < 0 || cc > 8) continue;
        int nr = bl ? rr + 1 : 9 - rr;
        if (bestrow[nr][n - 1] <= b) continue;
        int ok = 1;
        for (int k = 1; k < n; k++) if (board[(r0 + DR[d] * k) * 9 + c0 + DC[d] * k]) { ok = 0; break; }
        if (!ok) continue;
        int q = board[rr * 9 + cc];
        if (q && !(isTroop(q) && (q <= 5) != bl)) continue;
        if (bestrow[nr][n - 1] > b) b = bestrow[nr][n - 1];
    }
    return b;
}
static int mobil;
static uint8_t ctrl[81];
static int troop_eval(int s, int p) {
    int bl = p < 5, n = bl ? p : p - 5, r0 = s / 9;
    int rel = bl ? r0 + 1 : 9 - r0;
    int b = rel; mobil = 0;
    for (int d = 0; d < 8; d++) {
        int t = land[n][s][d];
        if (t == 255) continue;
        int ok = 1, dl = DELTA[d];
        for (int k = 1, x = s + dl; k < n; k++, x += dl) if (board[x]) { ok = 0; break; }
        if (!ok) continue;
        int rr = t / 9, cc = t % 9, q = board[t];
        (void)cc;
        if (q != BWALL && q != RWALL) ctrl[t] |= bl ? 1 : 2;
        if (q) {
            if (!(isTroop(q) && (q <= 5) != bl)) continue;
            attacked[t] = 1;
        }
        mobil++;
        int nr = bl ? rr + 1 : 9 - rr;
        int v;
        if (P_MODE2 && n > 1 && bestrow[nr][n - 1] > b) { board[s] = 0; v = reach2(bl, n - 1, rr, cc); board[s] = p; } else v = bestrow[nr][n - 1];
        if (v > b) b = v;
    }
    return b;
}

/* learned weights (centipoints). feature layout:
   0..35  troop one-hot (n-1)*9 + (r-1)
   36..39 (b - r) for n = 1..4
   40     attacked troop of side to move
   41     attacked troop of side not to move
   42     side to move (+1 blue, -1 red)                      */
#define NF 88
static int W[NF];
static int W_loaded = 0;

static const int DEFW[NF] = {9, 256, 188, 222, 340, 512, 551, 713, 878, 180, 76, 164, 436, 316, 628, 0, 701, 816, 6, 47, 0, 0, 325, 446, 0, 0, 0, 15, 64, 0, 0, 0, 0, 0, 0, 0, 157, 59, 55, 50, -169, -205, 51, 12, -24, -244, 6, 17, 30, 20, -23, 35, -11, -51, 9, -23, -16, -16, -12, -26, -11, -56, -1, 15, -2, 7, 36, 0, -20, -2, -40, -21, 0, 0, -16, 10, 0, 0, 0, -23, -10, 0, 0, 0, 0, 0, 0, 0};
static const int DEFW2[NF] = {274, -434, 167, 509, 211, 55, 210, -9, -37, -181, 854, 678, 254, 658, 85, 0, 258, 199, 864, 916, 0, 0, 804, 612, 0, 0, 0, 424, 582, 0, 0, 0, 0, 0, 0, 0, -157, -26, -40, -32, 141, 223, -244, -60, -25, 1013, 24, -5, -31, 159, 153, 123, -80, 89, -83, 73, 63, 53, 25, 81, 21, 289, 24, -15, 7, -59, -116, 0, 44, 4, 225, -13, 0, 0, 38, -41, 0, 0, 0, 47, -9, 0, 0, 0, 0, 0, 0, 0};
static int W2[NF]; /* phase weights, scaled by troops-left/36 */
static void default_weights(void) { memcpy(W, DEFW, sizeof W); memcpy(W2, DEFW2, sizeof W2); }

static int compute_feats(int *fi, int *ntp) { /* blue-minus-red integer features; fi[45] is x36 */
    int walls = 0;
    int tb[81], tm[81];
    int tl[40], nt = 0;
    memset(attacked, 0, sizeof attacked);
    memset(ctrl, 0, sizeof ctrl);
    for (int s = 0; s < 81; s++) {
        int p = board[s];
        if (!p) continue;
        int row = s / 9 + 1;
        if (p == BWALL) walls += row * SCALE;
        else if (p == RWALL) walls -= (10 - row) * SCALE;
        else { tb[s] = troop_eval(s, p); tm[s] = mobil; tl[nt++] = s; }
    }
    for (int i = 0; i < NF; i++) fi[i] = 0;
    for (int i = 0; i < nt; i++) {
        int s = tl[i], p = board[s], bl = p < 5, n = marches(p);
        int r = bl ? s / 9 + 1 : 9 - s / 9;
        int sg = bl ? 1 : -1;
        fi[(n - 1) * 9 + r - 1] += sg;
        fi[52 + (n - 1) * 9 + r - 1] += 1;
        fi[46 + n - 1] += sg * tm[s];
        fi[36 + n - 1] += sg * (tb[s] - r);
        if (attacked[s]) {
            fi[owner(p) == side ? 40 : 41] += sg; fi[owner(p) == side ? 43 : 44] += sg * r;
            if (ctrl[s] & (bl ? 1 : 2)) fi[owner(p) == side ? 50 : 51] += sg;
        }
    }
    fi[42] = side == 0 ? 1 : -1;
    fi[45] = fi[42] * nt;
    *ntp = nt;
    return walls;
}

static int eval_features(double *f) { /* fills 2*NF doubles */
    int fi[NF], nt;
    int walls = compute_feats(fi, &nt);
    for (int i = 0; i < NF; i++) {
        double x = i == 45 ? fi[i] / 36.0 : fi[i];
        f[i] = x; f[NF + i] = x * nt / 36.0;
    }
    return walls;
}

#define ECBITS 20
static uint64_t ecache[1 << ECBITS];
static int evaluate_raw(void);
static int evaluate(void) {
    uint64_t *e = &ecache[hkey & ((1u << ECBITS) - 1)];
    if ((*e >> 32) == (hkey >> 32) && *e) return (int32_t)(uint32_t)*e;
    int v = evaluate_raw();
    *e = (hkey & 0xFFFFFFFF00000000ULL) | (uint32_t)v;
    return v;
}
static int evaluate_raw(void) {
    int fi[NF], nt;
    int v = compute_feats(fi, &nt);
    long a = 0, b = 0;
    for (int i = 0; i < NF; i++) if (fi[i]) { a += (long)W[i] * fi[i]; b += (long)W2[i] * fi[i]; }
    a -= (long)W[45] * fi[45]; b -= (long)W2[45] * fi[45];
    a += (long)W[45] * fi[45] / 36; b += (long)W2[45] * fi[45] / 36;
    v += (int)(a + b * nt / 36);
    v -= SCALE / 2; /* ties go to red */
    return side == 0 ? v : -v;
}

/* ---------------- search ---------------- */
static Move killers[MAXPLY][2];
static int history[81][81];

static int victim_val(int q) { return q ? marches(q) + 1 : 0; }

static int qsearch(int alpha, int beta, int ply) {
    nodes++;
    if ((nodes & 1023) == 0 && (nodes > nodelimit || elapsed_ms() > tlimit)) stopflag = 1;
    if (stopflag) return 0;
    if (ntroops[0] == 0 && ntroops[1] == 0) return terminal_score();
    int stand = evaluate();
    if (stand >= beta || ply >= MAXPLY - 1) return stand;
    if (stand > alpha) alpha = stand;
    Move mv[200]; int sc[200];
    int n = gen_moves(mv, 1);
    for (int i = 0; i < n; i++) sc[i] = victim_val(board[mv[i].to]) * 10 - marches(board[mv[i].from]);
    for (int i = 0; i < n; i++) {
        int bi = i;
        for (int j = i + 1; j < n; j++) if (sc[j] > sc[bi]) bi = j;
        Move t = mv[i]; mv[i] = mv[bi]; mv[bi] = t; int ts = sc[i]; sc[i] = sc[bi]; sc[bi] = ts;
        Undo u; make_move(mv[i], &u);
        int s = -qsearch(-beta, -alpha, ply + 1);
        unmake_move(mv[i], &u);
        if (stopflag) return 0;
        if (s > alpha) { alpha = s; if (s >= beta) return s; }
    }
    return alpha;
}

static int search(int depth, int alpha, int beta, int ply) {
    if (ntroops[0] == 0 && ntroops[1] == 0) return terminal_score();
    if (depth <= 0) return qsearch(alpha, beta, ply);
    nodes++;
    if ((nodes & 1023) == 0 && (nodes > nodelimit || elapsed_ms() > tlimit)) stopflag = 1;
    if (stopflag) return 0;
    if (ply >= MAXPLY - 1) return evaluate();

    if (ntroops[side] == 0) { /* forced pass */
        Move m = {255, 255}; Undo u;
        make_move(m, &u);
        int s = -search(depth, -beta, -alpha, ply + 1);
        unmake_move(m, &u);
        return s;
    }

    TTE *e = &tt[hkey & ((1u << TTBITS) - 1)];
    Move ttm = {0, 0}; int hasTT = 0;
    if (e->key == hkey) {
        hasTT = 1; ttm.from = e->mf; ttm.to = e->mt;
        if (e->depth >= depth) {
            int s = e->score;
            if (e->flag == TT_EXACT) return s;
            if (e->flag == TT_LOWER && s >= beta) return s;
            if (e->flag == TT_UPPER && s <= alpha) return s;
        }
    }

    if (P_NMP && depth >= 3 && beta < WINBASE && beta > -WINBASE && ntroops[side ^ 1] > 0 && ntroops[side] > 1) {
        int ev = evaluate();
        if (ev >= beta) {
            Move pm = {255, 255}; Undo u;
            make_move(pm, &u);
            int R = depth >= 6 ? 3 : 2;
            int s = -search(depth - 1 - R, -beta, -beta + 1, ply + 1);
            unmake_move(pm, &u);
            if (stopflag) return 0;
            if (s >= beta) return s >= WINBASE ? beta : s;
        }
    }
    Move mv[200]; int sc[200];
    int n = gen_moves(mv, 0);
    for (int i = 0; i < n; i++) {
        Move m = mv[i];
        int s;
        if (hasTT && m.from == ttm.from && m.to == ttm.to) s = 1 << 28;
        else if (m.to != m.from && board[m.to]) s = (1 << 26) + victim_val(board[m.to]) * 100 - marches(board[m.from]);
        else if (killers[ply][0].from == m.from && killers[ply][0].to == m.to) s = 1 << 25;
        else if (killers[ply][1].from == m.from && killers[ply][1].to == m.to) s = (1 << 25) - 1;
        else s = history[m.from][m.to];
        sc[i] = s;
    }
    int origAlpha = alpha, best = -INF; Move bestm = mv[0];
    for (int i = 0; i < n; i++) {
        int bi = i;
        for (int j = i + 1; j < n; j++) if (sc[j] > sc[bi]) bi = j;
        Move t = mv[i]; mv[i] = mv[bi]; mv[bi] = t; int ts = sc[i]; sc[i] = sc[bi]; sc[bi] = ts;
        Move m = mv[i];
        int isCap = m.to != m.from && board[m.to];
        Undo u; make_move(m, &u);
        int s;
        if (i == 0) s = -search(depth - 1, -beta, -alpha, ply + 1);
        else {
            int red = 0;
            if (depth >= 3 && i >= 4 && !isCap) red = P_LMR == 2 ? lmrtab[depth < 64 ? depth : 63][i < 200 ? i : 199] : P_LMR ? (i >= 30 && depth >= 5 ? 3 : i >= 10 ? 2 : 1) : (i >= 12 ? 2 : 1);
            if (red > depth - 1) red = depth - 1;
            s = -search(depth - 1 - red, -alpha - 1, -alpha, ply + 1);
            if (s > alpha && red) s = -search(depth - 1, -alpha - 1, -alpha, ply + 1);
            if (s > alpha && s < beta) s = -search(depth - 1, -beta, -alpha, ply + 1);
        }
        unmake_move(m, &u);
        if (stopflag) return 0;
        if (s > best) {
            best = s; bestm = m;
            if (s > alpha) {
                alpha = s;
                if (s >= beta) {
                    if (!isCap) {
                        killers[ply][1] = killers[ply][0]; killers[ply][0] = m;
                        history[m.from][m.to] += depth * depth;
                    }
                    break;
                }
            }
        }
    }
    e->key = hkey; e->score = best; e->depth = depth; e->mf = bestm.from; e->mt = bestm.to;
    e->flag = best >= beta ? TT_LOWER : (best <= origAlpha ? TT_UPPER : TT_EXACT);
    return best;
}

/* ---------------- I/O ---------------- */
static int parse_pos(const char *s) {
    memset(board, 0, sizeof board);
    ntroops[0] = ntroops[1] = 0;
    int row = 8, col = 0;
    const char *p = s;
    for (; *p && *p != ' '; p++) {
        char ch = *p;
        if (ch == '/') { row--; col = 0; continue; }
        if (row < 0 || col > 8) return 0;
        int code = 0;
        switch (ch) {
            case '.': code = 0; break;
            case 'A': code = 1; break; case 'B': code = 2; break; case 'C': code = 3; break; case 'D': code = 4; break;
            case 'W': code = BWALL; break;
            case 'a': code = 6; break; case 'b': code = 7; break; case 'c': code = 8; break; case 'd': code = 9; break;
            case 'w': code = RWALL; break;
            default: return 0;
        }
        board[row * 9 + col] = code;
        if (isTroop(code)) ntroops[owner(code)]++;
        col++;
    }
    while (*p == ' ') p++;
    side = (*p == 'R' || *p == 'r') ? 1 : 0;
    hkey = compute_hash();
    return 1;
}

static void move_str(Move m, char *buf) {
    if (m.from == 255) { strcpy(buf, "pass"); return; }
    if (m.to == m.from) { sprintf(buf, "%c%d#", 'a' + m.from % 9, m.from / 9 + 1); return; }
    sprintf(buf, "%c%d-%c%d", 'a' + m.from % 9, m.from / 9 + 1, 'a' + m.to % 9, m.to / 9 + 1);
}

static int to_points(int s) {
    if (s >= WINBASE) return s / SCALE;
    if (s <= -WINBASE) return -((-s) / SCALE);
    int v = s >= 0 ? (s + SCALE / 2) / SCALE : -((-s + SCALE / 2) / SCALE);
    if (v > 29999) v = 29999;
    if (v < -29999) v = -29999;
    return v;
}

static Move rootm[200];
static int rootsc[200], rootn;

static void root_search(double ms) {
    clock_gettime(CLOCK_MONOTONIC, &tstart);
    tlimit = ms;
    stopflag = 0; nodes = 0;
    rootn = gen_moves(rootm, 0);
    int tmp[200];
    for (int i = 0; i < rootn; i++) rootsc[i] = 0;
    for (int depth = 1; depth <= 60; depth++) {
        int done = 1;
        for (int i = 0; i < rootn; i++) {
            Undo u; make_move(rootm[i], &u);
            tmp[i] = -search(depth - 1, -INF, INF, 1);
            unmake_move(rootm[i], &u);
            if (stopflag) { done = 0; break; }
        }
        if (!done && depth > 1) break;
        if (!done) { /* depth 1 incomplete: unlikely; use static eval for rest */
            for (int i = 0; i < rootn; i++) {
                Undo u; make_move(rootm[i], &u);
                tmp[i] = (ntroops[0] == 0 && ntroops[1] == 0) ? -terminal_score() : -evaluate();
                unmake_move(rootm[i], &u);
            }
        }
        for (int i = 0; i < rootn; i++) rootsc[i] = tmp[i];
        /* stable sort by score desc */
        for (int i = 1; i < rootn; i++) {
            Move m = rootm[i]; int s = rootsc[i], j = i - 1;
            while (j >= 0 && rootsc[j] < s) { rootm[j + 1] = rootm[j]; rootsc[j + 1] = rootsc[j]; j--; }
            rootm[j + 1] = m; rootsc[j + 1] = s;
        }
        if (DEBUGP) fprintf(stderr, "depth %d nodes %ld t %.0f best %d\n", depth, nodes, elapsed_ms(), rootsc[0]);
        if (!done) break;
        /* stop if all moves resolved */
        int allwon = 1;
        for (int i = 0; i < rootn; i++) if (rootsc[i] < WINBASE && rootsc[i] > -WINBASE) { allwon = 0; break; }
        if (allwon) break;
        if (nodes > nodelimit * 0.4) break; /* next iteration unlikely to finish */
    }
}

int main(int argc, char **argv) {
    init_tables();
    (void)P_ALPHA; (void)P_TEMPO; (void)P_MODE; (void)P_THREAT;
#ifdef DEV
    if (getenv("MODE2")) P_MODE2 = 1;
    if (getenv("LMR")) P_LMR = atoi(getenv("LMR"));
#endif
    for (int d = 1; d < 64; d++) for (int i = 1; i < 200; i++) { int r = (int)(0.75 + log(d) * log(i) / 2.0); lmrtab[d][i] = r < 1 ? 1 : r; }
    if (argc >= 2 && strcmp(argv[1], "features") == 0) {
        static char line[512]; double f[2 * NF];
        while (fgets(line, sizeof line, stdin)) {
            if (!parse_pos(line)) continue;
            int w = eval_features(f);
            Move cm[200];
            printf("%d %d", gen_moves(cm, 1) > 0, w / SCALE);
            for (int i = 0; i < 2 * NF; i++) printf(" %g", f[i]);
            printf("\n");
        }
        return 0;
    }
    if (argc < 4) { fprintf(stderr, "usage: engine move|analyze \"<pos>\" <ms>\n"); return 1; }
#ifdef DEV
    if (argc > 4) P_ALPHA = atoi(argv[4]);
    if (argc > 5) P_MODE = atoi(argv[5]);
    if (argc > 6) P_TEMPO = atoi(argv[6]);
    if (argc > 7) P_NMP = atoi(argv[7]);
    if (argc > 8) P_THREAT = atoi(argv[8]);
#endif
    if (!W_loaded) default_weights();
#ifdef DEV
    if (argc > 9) { FILE *fw = fopen(argv[9], "r"); for (int i = 0; i < 2 * NF && fw; i++) if (fscanf(fw, "%d", i < NF ? &W[i] : &W2[i - NF]) != 1) break; if (fw) fclose(fw); }
#endif
    tt = calloc((size_t)1 << TTBITS, sizeof(TTE));
    if (!tt) return 1;
    if (!parse_pos(argv[2])) { fprintf(stderr, "bad position\n"); return 1; }
    double ms = atof(argv[3]);
    double budget = ms * 0.9 - 20;
    if (budget < 5) budget = 5;
    nodelimit = (long)(ms * 950);
    if (nodelimit < 2000) nodelimit = 2000;
    root_search(budget);
    char buf[16];
    if (strcmp(argv[1], "analyze") == 0) {
        for (int i = 0; i < rootn; i++) { move_str(rootm[i], buf); printf("%s %d\n", buf, to_points(rootsc[i])); }
    } else {
        move_str(rootm[0], buf); printf("%s\n", buf);
    }
    fflush(stdout);
    return 0;
}

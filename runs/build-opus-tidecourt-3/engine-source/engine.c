/* Tidecourt engine: alpha-beta (PVS) with TT, null move, LMR, quiescence. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <math.h>

#define INF 32500
#define MATE 32000
#define MAXPLY 96

enum { PAWN = 1, KNIGHT, BISHOP, ROOK, QUEEN, KING };
#define PC(c, t) (((c) << 3) | (t))
#define CLR(p) ((p) >> 3)
#define TYP(p) ((p) & 7)
#define OFF(s) ((s) & 0x88)
#define F_EP 1
#define F_CASTLE 2
#define F_DOUBLE 4
#define MFROM(m) ((m) & 127)
#define MTO(m) (((m) >> 7) & 127)
#define MPRO(m) (((m) >> 14) & 7)
#define MFLAG(m) ((m) >> 17)
#define MK(f, t, p, fl) ((f) | ((t) << 7) | ((p) << 14) | ((fl) << 17))

static int board[128];
static int side, castle, ep, hm;
static int ksq[2];
static int cnt[16];
static uint64_t hash;
static uint64_t zob[16][128], zside, zcastle[16], zep[128];
static uint64_t hist[2048];
static int histLen;
static int castleMask[128];

static const int knOff[8] = {14, 18, 31, 33, -14, -18, -31, -33};
static const int kgOff[8] = {1, -1, 15, 16, 17, -15, -16, -17};
static const int dgOff[4] = {15, 17, -15, -17};
static const int orOff[4] = {1, -1, 16, -16};

typedef struct { int m, cap, castle, ep, hm; uint64_t hash; } Undo;
static Undo ust[MAXPLY * 2 + 64];
static int usp;

/* ---------- time ---------- */
static double t0, hardLimit;
static long long nodes;
static int stopFlag, canStop;
static double now_ms(void) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}
static double elapsed(void) { return now_ms() - t0; }

/* ---------- zobrist ---------- */
static uint64_t rs = 0x9E3779B97F4A7C15ULL;
static uint64_t rnd(void) {
    rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return rs;
}
static void initZ(void) {
    for (int p = 0; p < 16; p++) for (int s = 0; s < 128; s++) zob[p][s] = rnd();
    zside = rnd();
    for (int i = 0; i < 16; i++) zcastle[i] = rnd();
    for (int i = 0; i < 128; i++) zep[i] = rnd();
    for (int i = 0; i < 128; i++) castleMask[i] = 15;
    castleMask[0] = 15 & ~2; castleMask[7] = 15 & ~1; castleMask[4] = 15 & ~3;
    castleMask[112] = 15 & ~8; castleMask[119] = 15 & ~4; castleMask[116] = 15 & ~12;
}
static uint64_t computeHash(void) {
    uint64_t h = 0;
    for (int s = 0; s < 128; s++) if (!OFF(s) && board[s]) h ^= zob[board[s]][s];
    if (side) h ^= zside;
    h ^= zcastle[castle];
    if (ep >= 0) h ^= zep[ep];
    return h;
}

/* ---------- attacks ---------- */
static int attacked(int s, int c) {
    int t, p;
    if (c == 0) {
        t = s - 15; if (!OFF(t) && board[t] == PC(0, PAWN)) return 1;
        t = s - 17; if (!OFF(t) && board[t] == PC(0, PAWN)) return 1;
    } else {
        t = s + 15; if (!OFF(t) && board[t] == PC(1, PAWN)) return 1;
        t = s + 17; if (!OFF(t) && board[t] == PC(1, PAWN)) return 1;
    }
    for (int i = 0; i < 8; i++) {
        t = s + knOff[i]; if (!OFF(t) && board[t] == PC(c, KNIGHT)) return 1;
        t = s + kgOff[i]; if (!OFF(t) && board[t] == PC(c, KING)) return 1;
    }
    for (int i = 0; i < 4; i++) {
        int d = dgOff[i];
        for (t = s + d; !OFF(t); t += d) {
            p = board[t];
            if (p) { if (CLR(p) == c && (TYP(p) == BISHOP || TYP(p) == QUEEN)) return 1; break; }
        }
        d = orOff[i];
        for (t = s + d; !OFF(t); t += d) {
            p = board[t];
            if (p) { if (CLR(p) == c && (TYP(p) == ROOK || TYP(p) == QUEEN)) return 1; break; }
        }
    }
    return 0;
}
static int inCheckNow(void) { return attacked(ksq[side], side ^ 1); }

/* ---------- move generation ---------- */
static int gen(int *mv, int capsOnly) {
    int n = 0;
    for (int s = 0; s < 128; s++) {
        if (OFF(s)) { s += 7; continue; }
        int p = board[s];
        if (!p || CLR(p) != side) continue;
        int ty = TYP(p), t;
        switch (ty) {
        case PAWN: {
            int dir = side ? -16 : 16, startRow = side ? 6 : 1, promoRow = side ? 0 : 7;
            t = s + dir;
            if (!OFF(t) && !board[t]) {
                if ((t >> 4) == promoRow) {
                    mv[n++] = MK(s, t, QUEEN, 0);
                    if (!capsOnly) { mv[n++] = MK(s, t, KNIGHT, 0); mv[n++] = MK(s, t, ROOK, 0); mv[n++] = MK(s, t, BISHOP, 0); }
                } else if (!capsOnly) {
                    mv[n++] = MK(s, t, 0, 0);
                    if ((s >> 4) == startRow && !board[t + dir]) mv[n++] = MK(s, t + dir, 0, F_DOUBLE);
                }
            }
            for (int dx = -1; dx <= 1; dx += 2) {
                t = s + dir + dx;
                if (OFF(t)) continue;
                if (board[t] && CLR(board[t]) != side) {
                    if ((t >> 4) == promoRow) {
                        mv[n++] = MK(s, t, QUEEN, 0);
                        if (!capsOnly) { mv[n++] = MK(s, t, KNIGHT, 0); mv[n++] = MK(s, t, ROOK, 0); mv[n++] = MK(s, t, BISHOP, 0); }
                    } else mv[n++] = MK(s, t, 0, 0);
                } else if (t == ep && !board[t]) mv[n++] = MK(s, t, 0, F_EP);
            }
            break;
        }
        case KNIGHT: case KING: {
            const int *o = ty == KNIGHT ? knOff : kgOff;
            for (int i = 0; i < 8; i++) {
                t = s + o[i];
                if (OFF(t)) continue;
                if (!board[t]) { if (!capsOnly) mv[n++] = MK(s, t, 0, 0); }
                else if (CLR(board[t]) != side) mv[n++] = MK(s, t, 0, 0);
            }
            break;
        }
        default: {
            for (int k = 0; k < 8; k++) {
                int d;
                if (k < 4) { if (ty == ROOK) continue; d = dgOff[k]; }
                else { if (ty == BISHOP) continue; d = orOff[k - 4]; }
                for (t = s + d; !OFF(t); t += d) {
                    if (!board[t]) { if (!capsOnly) mv[n++] = MK(s, t, 0, 0); continue; }
                    if (CLR(board[t]) != side) mv[n++] = MK(s, t, 0, 0);
                    break;
                }
            }
        }
        }
    }
    if (!capsOnly) {
        int b = side ? 112 : 0, opp = side ^ 1;
        int kb = side ? 4 : 1, qb = side ? 8 : 2;
        if (board[b + 4] == PC(side, KING)) {
            if ((castle & kb) && board[b + 7] == PC(side, ROOK) && !board[b + 5] && !board[b + 6] &&
                !attacked(b + 4, opp) && !attacked(b + 5, opp) && !attacked(b + 6, opp))
                mv[n++] = MK(b + 4, b + 6, 0, F_CASTLE);
            if ((castle & qb) && board[b] == PC(side, ROOK) && !board[b + 1] && !board[b + 2] && !board[b + 3] &&
                !attacked(b + 4, opp) && !attacked(b + 3, opp) && !attacked(b + 2, opp))
                mv[n++] = MK(b + 4, b + 2, 0, F_CASTLE);
        }
    }
    return n;
}

static void unmake(void);
static int make(int m) {
    Undo *u = &ust[usp++];
    u->m = m; u->castle = castle; u->ep = ep; u->hm = hm; u->hash = hash;
    hist[histLen++] = hash;
    int f = MFROM(m), t = MTO(m), pr = MPRO(m), fl = MFLAG(m);
    int p = board[f], cap = board[t];
    hash ^= zob[p][f];
    if (fl & F_EP) {
        int cs = t + (side ? 16 : -16);
        cap = board[cs]; hash ^= zob[cap][cs]; board[cs] = 0;
    } else if (cap) hash ^= zob[cap][t];
    u->cap = cap;
    if (cap) cnt[cap]--;
    board[f] = 0;
    int np = pr ? PC(side, pr) : p;
    if (pr) { cnt[p]--; cnt[np]++; }
    board[t] = np; hash ^= zob[np][t];
    if (fl & F_CASTLE) {
        int rf, rt;
        if (t == f + 2) { rf = f + 3; rt = f + 1; } else { rf = f - 4; rt = f - 1; }
        int r = board[rf]; board[rf] = 0; board[rt] = r;
        hash ^= zob[r][rf] ^ zob[r][rt];
    }
    if (TYP(p) == KING) ksq[side] = t;
    hash ^= zcastle[castle];
    castle &= castleMask[f] & castleMask[t];
    hash ^= zcastle[castle];
    if (ep >= 0) hash ^= zep[ep];
    ep = -1;
    if (fl & F_DOUBLE) { ep = (f + t) / 2; hash ^= zep[ep]; }
    hm = (cap || TYP(p) == PAWN) ? 0 : hm + 1;
    side ^= 1; hash ^= zside;
    if (attacked(ksq[side ^ 1], side)) { unmake(); return 0; }
    return 1;
}
static void unmake(void) {
    Undo *u = &ust[--usp];
    histLen--;
    side ^= 1;
    int m = u->m, f = MFROM(m), t = MTO(m), pr = MPRO(m), fl = MFLAG(m);
    int np = board[t];
    int p = pr ? PC(side, PAWN) : np;
    if (pr) { cnt[np]--; cnt[p]++; }
    board[f] = p;
    if (fl & F_EP) { board[t] = 0; board[t + (side ? 16 : -16)] = u->cap; }
    else board[t] = u->cap;
    if (u->cap) cnt[u->cap]++;
    if (fl & F_CASTLE) {
        int rf, rt;
        if (t == f + 2) { rf = f + 3; rt = f + 1; } else { rf = f - 4; rt = f - 1; }
        board[rf] = board[rt]; board[rt] = 0;
    }
    if (TYP(p) == KING) ksq[side] = f;
    castle = u->castle; ep = u->ep; hm = u->hm; hash = u->hash;
}

/* ---------- evaluation ---------- */
static const int valMg[7] = {0, 90, 320, 330, 480, 950, 0};
static const int valEg[7] = {0, 110, 300, 320, 530, 980, 0};
static const int phaseW[7] = {0, 0, 1, 1, 2, 4, 0};

static const int pstP[64] = {
     0,  0,  0,  0,  0,  0,  0,  0,
    50, 50, 50, 50, 50, 50, 50, 50,
    10, 10, 20, 30, 30, 20, 10, 10,
     5,  5, 10, 25, 25, 10,  5,  5,
     0,  0,  0, 20, 20,  0,  0,  0,
     5, -5,-10,  0,  0,-10, -5,  5,
     5, 10, 10,-20,-20, 10, 10,  5,
     0,  0,  0,  0,  0,  0,  0,  0};
static const int pstN[64] = {
   -50,-40,-30,-30,-30,-30,-40,-50,
   -40,-20,  0,  0,  0,  0,-20,-40,
   -30,  0, 10, 15, 15, 10,  0,-30,
   -30,  5, 15, 20, 20, 15,  5,-30,
   -30,  0, 15, 20, 20, 15,  0,-30,
   -30,  5, 10, 15, 15, 10,  5,-30,
   -40,-20,  0,  5,  5,  0,-20,-40,
   -50,-40,-30,-30,-30,-30,-40,-50};
static const int pstB[64] = {
   -20,-10,-10,-10,-10,-10,-10,-20,
   -10,  0,  0,  0,  0,  0,  0,-10,
   -10,  0,  5, 10, 10,  5,  0,-10,
   -10,  5,  5, 10, 10,  5,  5,-10,
   -10,  0, 10, 10, 10, 10,  0,-10,
   -10, 10, 10, 10, 10, 10, 10,-10,
   -10,  5,  0,  0,  0,  0,  5,-10,
   -20,-10,-10,-10,-10,-10,-10,-20};
static const int pstR[64] = {
     0,  0,  0,  0,  0,  0,  0,  0,
     5, 10, 10, 10, 10, 10, 10,  5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
     0,  0,  0,  5,  5,  0,  0,  0};
static const int pstQ[64] = {
   -20,-10,-10, -5, -5,-10,-10,-20,
   -10,  0,  0,  0,  0,  0,  0,-10,
   -10,  0,  5,  5,  5,  5,  0,-10,
    -5,  0,  5,  5,  5,  5,  0, -5,
     0,  0,  5,  5,  5,  5,  0, -5,
   -10,  5,  5,  5,  5,  5,  0,-10,
   -10,  0,  5,  0,  0,  0,  0,-10,
   -20,-10,-10, -5, -5,-10,-10,-20};
static const int pstKm[64] = {
   -30,-40,-40,-50,-50,-40,-40,-30,
   -30,-40,-40,-50,-50,-40,-40,-30,
   -30,-40,-40,-50,-50,-40,-40,-30,
   -30,-40,-40,-50,-50,-40,-40,-30,
   -20,-30,-30,-40,-40,-30,-30,-20,
   -10,-20,-20,-20,-20,-20,-20,-10,
    20, 20,  0,  0,  0,  0, 20, 20,
    20, 30, 10,  0,  0, 10, 30, 20};
static const int pstKe[64] = {
   -50,-40,-30,-20,-20,-30,-40,-50,
   -30,-20,-10,  0,  0,-10,-20,-30,
   -30,-10, 20, 30, 30, 20,-10,-30,
   -30,-10, 30, 40, 40, 30,-10,-30,
   -30,-10, 30, 40, 40, 30,-10,-30,
   -30,-10, 20, 30, 30, 20,-10,-30,
   -30,-30,  0,  0,  0,  0,-30,-30,
   -50,-30,-30,-30,-30,-30,-30,-50};
static const int passMg[8] = {0, 5, 10, 15, 25, 40, 60, 0};
static const int passEg[8] = {0, 10, 20, 35, 60, 90, 130, 0};

static int iabs(int x) { return x < 0 ? -x : x; }
static int imax(int a, int b) { return a > b ? a : b; }
static int imin(int a, int b) { return a < b ? a : b; }

#define KZ(t, o) (iabs(((t) >> 4) - (ksq[o] >> 4)) <= 1 && iabs(((t) & 7) - (ksq[o] & 7)) <= 1)
static int eval(void) {
    int mg[2] = {0, 0}, eg[2] = {0, 0}, phase = 0;
    int pc[2][8], maxRow[2][8], minRow[2][8];
    int katt[2] = {0, 0}, kcnt[2] = {0, 0};
    int bish[2] = {0, 0}, npm[2] = {0, 0}, pawns[2] = {0, 0};
    for (int f = 0; f < 8; f++)
        for (int c = 0; c < 2; c++) { pc[c][f] = 0; maxRow[c][f] = -1; minRow[c][f] = 8; }
    for (int s = 0; s < 128; s++) {
        if (OFF(s)) { s += 7; continue; }
        int p = board[s];
        if (TYP(p) != PAWN) continue;
        int c = CLR(p), r = s >> 4, f = s & 7;
        pc[c][f]++;
        if (r > maxRow[c][f]) maxRow[c][f] = r;
        if (r < minRow[c][f]) minRow[c][f] = r;
    }
    for (int s = 0; s < 128; s++) {
        if (OFF(s)) { s += 7; continue; }
        int p = board[s];
        if (!p) continue;
        int c = CLR(p), ty = TYP(p), r = s >> 4, f = s & 7;
        int idx = c ? r * 8 + f : (7 - r) * 8 + f;
        mg[c] += valMg[ty]; eg[c] += valEg[ty];
        phase += phaseW[ty];
        if (ty != PAWN && ty != KING) npm[c] += valMg[ty];
        int mob = 0, t, zh = 0;
        switch (ty) {
        case PAWN: {
            pawns[c]++;
            mg[c] += pstP[idx]; eg[c] += pstP[idx] / 2;
            int rr = c ? 7 - r : r;
            int passed = 1, o = c ^ 1;
            for (int ff = imax(0, f - 1); ff <= imin(7, f + 1); ff++) {
                if (c == 0) { if (maxRow[o][ff] > r) passed = 0; }
                else { if (minRow[o][ff] < r) passed = 0; }
            }
            if (passed) {
                mg[c] += passMg[rr]; eg[c] += passEg[rr];
                int ahead = s + (c ? -16 : 16);
                if (!OFF(ahead) && board[ahead]) eg[c] -= passEg[rr] / 3;
                /* king distance in endgame */
                int ks = ksq[o], ok = ksq[c];
                int dO = imax(iabs((ks >> 4) - (ahead >> 4)), iabs((ks & 7) - (ahead & 7)));
                int dM = imax(iabs((ok >> 4) - (ahead >> 4)), iabs((ok & 7) - (ahead & 7)));
                eg[c] += (dO * 5 - dM * 2) * rr / 2;
            }
            int iso = (f == 0 || !pc[c][f - 1]) && (f == 7 || !pc[c][f + 1]);
            if (iso) { mg[c] -= 10; eg[c] -= 15; }
            break;
        }
        case KNIGHT:
            mg[c] += pstN[idx]; eg[c] += pstN[idx];
            for (int i = 0; i < 8; i++) { t = s + knOff[i]; if (!OFF(t)) { if (!board[t] || CLR(board[t]) != c) mob++; if (KZ(t, c ^ 1)) zh++; } }
            if (zh) { katt[c] += 2 * zh; kcnt[c]++; }
            mg[c] += 4 * (mob - 4); eg[c] += 4 * (mob - 4);
            break;
        case KING:
            mg[c] += pstKm[idx]; eg[c] += pstKe[idx];
            {
                int rr = c ? 7 - r : r;
                if (rr <= 1) {
                    int dir = c ? -16 : 16, sh = 0;
                    for (int ff = imax(0, f - 1); ff <= imin(7, f + 1); ff++) {
                        int s1 = (s & 0x70) + ff + dir, s2 = s1 + dir;
                        if (!OFF(s1) && board[s1] == PC(c, PAWN)) sh += 12;
                        else if (!OFF(s2) && board[s2] == PC(c, PAWN)) sh += 6;
                        else if (!pc[c][ff]) sh -= 10;
                    }
                    mg[c] += sh;
                }
            }
            break;
        default: {
            if (ty == BISHOP) { bish[c]++; mg[c] += pstB[idx]; eg[c] += pstB[idx]; }
            else if (ty == ROOK) {
                mg[c] += pstR[idx];
                if (!pc[c][f]) { if (!pc[c ^ 1][f]) { mg[c] += 20; eg[c] += 10; } else { mg[c] += 10; eg[c] += 5; } }
            } else { mg[c] += pstQ[idx]; eg[c] += pstQ[idx]; }
            for (int k = 0; k < 8; k++) {
                int d;
                if (k < 4) { if (ty == ROOK) continue; d = dgOff[k]; }
                else { if (ty == BISHOP) continue; d = orOff[k - 4]; }
                for (t = s + d; !OFF(t); t += d) {
                    if (KZ(t, c ^ 1)) zh++;
                    if (!board[t]) { mob++; continue; }
                    if (CLR(board[t]) != c) mob++;
                    break;
                }
            }
            if (zh) { katt[c] += (ty == QUEEN ? 5 : ty == ROOK ? 3 : 2) * zh; kcnt[c]++; }
            if (ty == BISHOP) { mg[c] += 5 * (mob - 7); eg[c] += 5 * (mob - 7); }
            else if (ty == ROOK) { mg[c] += 2 * (mob - 7); eg[c] += 4 * (mob - 7); }
            else { mg[c] += (mob - 14); eg[c] += 2 * (mob - 14); }
        }
        }
    }
    for (int c = 0; c < 2; c++) {
        if (bish[c] >= 2) { mg[c] += 30; eg[c] += 50; }
        if (kcnt[c] >= 2 && cnt[PC(c, QUEEN)]) mg[c] += imin(500, katt[c] * katt[c] * kcnt[c] / 8);
        for (int f = 0; f < 8; f++) if (pc[c][f] > 1) { mg[c] -= 10 * (pc[c][f] - 1); eg[c] -= 20 * (pc[c][f] - 1); }
    }
    if (phase > 24) phase = 24;
    int score = ((mg[0] - mg[1]) * phase + (eg[0] - eg[1]) * (24 - phase)) / 24;
    /* mop-up and drawish scaling */
    for (int c = 0; c < 2; c++) {
        int o = c ^ 1;
        int adv = c == 0 ? score : -score;
        if (adv > 0 && pawns[c] == 0 && npm[c] <= 330) { score /= 8; adv /= 8; }
        if (adv > 300 && pawns[o] == 0 && phase < 12) {
            int lk = ksq[o], wk = ksq[c];
            int lr = lk >> 4, lf = lk & 7;
            int cd = imax(3 - lr, lr - 4) + imax(3 - lf, lf - 4);
            int kd = iabs(lr - (wk >> 4)) + iabs(lf - (wk & 7));
            int bonus = 10 * cd + 4 * (14 - kd);
            score += c == 0 ? bonus : -bonus;
        }
    }
    if (score > 20000) score = 20000;
    if (score < -20000) score = -20000;
    return (side ? -score : score) + 10;
}

/* ---------- TT ---------- */
typedef struct { uint64_t key; int move; int16_t score; uint8_t depth, flag; } TTE;
#define TT_BITS 22
static TTE *tt;
#define T_EXACT 1
#define T_LOWER 2
#define T_UPPER 3
static int toTT(int s, int ply) { return s > 30000 ? s + ply : s < -30000 ? s - ply : s; }
static int fromTT(int s, int ply) { return s > 30000 ? s - ply : s < -30000 ? s + ply : s; }

/* ---------- search ---------- */
static int killers[MAXPLY + 8][2];
static int histTab[16][128];
static int lmrT[64][64];

static int isRep(void) {
    int lim = histLen - hm;
    if (lim < 0) lim = 0;
    for (int i = histLen - 4; i >= lim; i -= 2) if (hist[i] == hash) return 1;
    return 0;
}
static int insufficient(void) {
    if (cnt[PC(0, PAWN)] || cnt[PC(1, PAWN)] || cnt[PC(0, ROOK)] || cnt[PC(1, ROOK)] || cnt[PC(0, QUEEN)] || cnt[PC(1, QUEEN)]) return 0;
    return cnt[PC(0, KNIGHT)] + cnt[PC(0, BISHOP)] + cnt[PC(1, KNIGHT)] + cnt[PC(1, BISHOP)] <= 1;
}
static int hasPieces(int c) {
    return cnt[PC(c, KNIGHT)] + cnt[PC(c, BISHOP)] + cnt[PC(c, ROOK)] + cnt[PC(c, QUEEN)] > 0;
}
static void checkTime(void) {
    if ((++nodes & 1023) == 0 && canStop && elapsed() >= hardLimit) stopFlag = 1;
}

static void scoreMoves(int *mv, int *sc, int n, int ttMove, int ply) {
    for (int i = 0; i < n; i++) {
        int m = mv[i];
        if (m == ttMove) { sc[i] = 1000000; continue; }
        int f = MFROM(m), t = MTO(m);
        int victim = board[t];
        if (MFLAG(m) & F_EP) victim = PAWN;
        if (victim) {
            sc[i] = 100000 + valMg[TYP(victim)] * 10 - TYP(board[f]);
            if (valMg[TYP(board[f])] > valMg[TYP(victim)] + 50 && attacked(t, side ^ 1)) sc[i] -= 120000;
        }
        else if (MPRO(m) == QUEEN) sc[i] = 95000;
        else if (MPRO(m)) sc[i] = -100000;
        else if (m == killers[ply][0]) sc[i] = 90000;
        else if (m == killers[ply][1]) sc[i] = 89000;
        else sc[i] = histTab[board[f]][t];
    }
}
static int pickNext(int *mv, int *sc, int n, int i) {
    int b = i;
    for (int j = i + 1; j < n; j++) if (sc[j] > sc[b]) b = j;
    int tm = mv[i]; mv[i] = mv[b]; mv[b] = tm;
    int ts = sc[i]; sc[i] = sc[b]; sc[b] = ts;
    return mv[i];
}

static int qsearch(int alpha, int beta, int ply) {
    checkTime();
    if (stopFlag) return 0;
    int inC = inCheckNow();
    int best = -INF;
    if (!inC) {
        int stand = eval();
        if (ply >= MAXPLY) return stand;
        if (stand >= beta) return stand;
        if (stand > alpha) alpha = stand;
        best = stand;
    } else if (ply >= MAXPLY) return eval();
    int mv[256], sc[256];
    int n = gen(mv, !inC);
    scoreMoves(mv, sc, n, 0, ply);
    int legal = 0;
    for (int i = 0; i < n; i++) {
        int m = pickNext(mv, sc, n, i);
        if (!inC && !MPRO(m)) {
            int v = board[MTO(m)];
            int vv = v ? valEg[TYP(v)] : valEg[PAWN];
            if (best + vv + 200 < alpha) continue;
            if (v && valMg[TYP(board[MFROM(m)])] > valMg[TYP(v)] + 50 && attacked(MTO(m), side ^ 1)) continue;
        }
        if (!make(m)) continue;
        legal++;
        int s = -qsearch(-beta, -alpha, ply + 1);
        unmake();
        if (stopFlag) return 0;
        if (s > best) {
            best = s;
            if (s > alpha) { alpha = s; if (s >= beta) break; }
        }
    }
    if (inC && !legal) return -MATE + ply;
    return best;
}

static int negamax(int depth, int alpha, int beta, int ply, int doNull) {
    checkTime();
    if (stopFlag) return 0;
    int pv = beta - alpha > 1;
    if (hm >= 100 || isRep() || insufficient()) return 0;
    int ma = -MATE + ply, mb = MATE - ply - 1;
    if (alpha < ma) alpha = ma;
    if (beta > mb) beta = mb;
    if (alpha >= beta) return alpha;
    int inC = inCheckNow();
    if (inC) depth++;
    if (depth <= 0) return qsearch(alpha, beta, ply);
    if (ply >= MAXPLY) return eval();

    TTE *e = &tt[hash & ((1u << TT_BITS) - 1)];
    int ttMove = 0;
    if (e->key == hash) {
        ttMove = e->move;
        if (!pv && e->depth >= depth) {
            int s = fromTT(e->score, ply);
            if (e->flag == T_EXACT || (e->flag == T_LOWER && s >= beta) || (e->flag == T_UPPER && s <= alpha)) return s;
        }
    }
    int sev = inC ? -INF : eval();
    if (!pv && !inC) {
        if (depth <= 3 && sev - 100 * depth >= beta && iabs(beta) < 29000) return sev;
        if (doNull && depth >= 3 && sev >= beta && hasPieces(side)) {
            int R = 3 + depth / 6;
            int sEp = ep, sHm = hm; uint64_t sH = hash;
            hist[histLen++] = hash;
            if (ep >= 0) hash ^= zep[ep];
            ep = -1; hm = 0; side ^= 1; hash ^= zside;
            int s = -negamax(depth - 1 - R, -beta, -beta + 1, ply + 1, 0);
            side ^= 1; ep = sEp; hm = sHm; hash = sH; histLen--;
            if (stopFlag) return 0;
            if (s >= beta) return s > 29000 ? beta : s;
        }
    }
    /* internal iterative deepening */
    if (!ttMove && pv && depth >= 5) {
        negamax(depth - 2, alpha, beta, ply, 0);
        if (stopFlag) return 0;
        if (e->key == hash) ttMove = e->move;
    }
    int mv[256], sc[256];
    int n = gen(mv, 0);
    scoreMoves(mv, sc, n, ttMove, ply);
    int best = -INF, bestMove = 0, legal = 0, origAlpha = alpha;
    for (int i = 0; i < n; i++) {
        int m = pickNext(mv, sc, n, i);
        if (!make(m)) continue;
        legal++;
        int isCap = ust[usp - 1].cap || MPRO(m);
        int gc = inCheckNow();
        int quiet = !isCap && !gc;
        if (!pv && !inC && quiet && best > -29000) {
            if (depth <= 3 && legal > 3 + depth * 4) { unmake(); continue; }
            if (depth <= 2 && sev + 120 * depth <= alpha) { unmake(); continue; }
        }
        int s;
        if (legal == 1) s = -negamax(depth - 1, -beta, -alpha, ply + 1, 1);
        else {
            int r = 0;
            if (depth >= 3 && quiet && legal > 3) {
                r = lmrT[imin(depth, 63)][imin(legal, 63)];
                if (pv) r--;
                if (m == killers[ply][0] || m == killers[ply][1]) r--;
                if (r < 0) r = 0;
                if (r > depth - 2) r = depth - 2;
            }
            s = -negamax(depth - 1 - r, -alpha - 1, -alpha, ply + 1, 1);
            if (s > alpha && r) s = -negamax(depth - 1, -alpha - 1, -alpha, ply + 1, 1);
            if (s > alpha && s < beta) s = -negamax(depth - 1, -beta, -alpha, ply + 1, 1);
        }
        unmake();
        if (stopFlag) return 0;
        if (s > best) {
            best = s; bestMove = m;
            if (s > alpha) {
                alpha = s;
                if (s >= beta) {
                    if (!isCap) {
                        if (killers[ply][0] != m) { killers[ply][1] = killers[ply][0]; killers[ply][0] = m; }
                        int *h = &histTab[board[MFROM(m)]][MTO(m)];
                        *h += depth * depth;
                        if (*h > 80000) for (int a = 0; a < 16; a++) for (int b = 0; b < 128; b++) histTab[a][b] /= 2;
                    }
                    break;
                }
            }
        }
    }
    if (!legal) return inC ? -MATE + ply : 0;
    if (e->key != hash || depth >= e->depth || best >= beta) {
        e->key = hash; e->move = bestMove; e->score = (int16_t)toTT(best, ply);
        e->depth = (uint8_t)depth;
        e->flag = best >= beta ? T_LOWER : best > origAlpha ? T_EXACT : T_UPPER;
    }
    return best;
}

/* ---------- I/O ---------- */
static int parsePos(const char *s) {
    char b[128], sd[8], cs[8], es[8];
    int h = 0;
    if (sscanf(s, "%127s %7s %7s %7s %d", b, sd, cs, es, &h) < 4) return 0;
    memset(board, 0, sizeof board);
    memset(cnt, 0, sizeof cnt);
    int r = 7, f = 0;
    for (char *p = b; *p; p++) {
        if (*p == '/') { r--; f = 0; continue; }
        if (*p >= '1' && *p <= '8') { f += *p - '0'; continue; }
        int ty = 0, c = (*p >= 'a');
        switch (*p | 32) {
        case 'l': ty = KING; break; case 's': ty = QUEEN; break; case 'b': ty = ROOK; break;
        case 'e': ty = BISHOP; break; case 'c': ty = KNIGHT; break; case 'm': ty = PAWN; break;
        default: ty = 0;
        }
        if (ty && r >= 0 && f < 8) {
            int sq = r * 16 + f;
            board[sq] = PC(c, ty); cnt[PC(c, ty)]++;
            if (ty == KING) ksq[c] = sq;
        }
        f++;
    }
    side = sd[0] == 'I' ? 1 : 0;
    castle = 0;
    for (char *p = cs; *p; p++) {
        if (*p == 'A') castle |= 2; if (*p == 'H') castle |= 1;
        if (*p == 'a') castle |= 8; if (*p == 'h') castle |= 4;
    }
    ep = -1;
    if (es[0] >= '1' && es[0] <= '8' && es[1] >= '1' && es[1] <= '8') ep = (es[1] - '1') * 16 + (es[0] - '1');
    hm = h;
    hash = computeHash();
    return 1;
}
static void moveStr(int m, char *out) {
    int f = MFROM(m), t = MTO(m), p = MPRO(m);
    int n = sprintf(out, "%d%d-%d%d", (f & 7) + 1, (f >> 4) + 1, (t & 7) + 1, (t >> 4) + 1);
    if (p) { static const char L[7] = {0, 0, 'C', 'E', 'B', 'S', 0}; out[n++] = '='; out[n++] = L[p]; out[n] = 0; }
}

static int rootMv[256], rootSc[256], rootN;

static void rootSearch(double ms) {
    int mv[256];
    int n = gen(mv, 0);
    rootN = 0;
    for (int i = 0; i < n; i++) if (make(mv[i])) { unmake(); rootMv[rootN++] = mv[i]; }
    if (!rootN) return;
    hardLimit = ms * 0.92;
    if (hardLimit > ms - 40) hardLimit = ms - 40;
    if (hardLimit < ms * 0.5) hardLimit = ms * 0.5;
    int newSc[256];
    double lastIter = 0;
    for (int d = 1; d < 64; d++) {
        double is = elapsed();
        canStop = d > 1;
        for (int i = 0; i < rootN; i++) {
            make(rootMv[i]);
            int s;
            if (d == 1) s = -negamax(0, -INF, INF, 1, 1);
            else {
                int ps = rootSc[i], delta = 35;
                int a = ps - delta, b = ps + delta;
                if (iabs(ps) > 20000) { a = -INF; b = INF; }
                for (;;) {
                    s = -negamax(d - 1, -b, -a, 1, 1);
                    if (stopFlag) break;
                    if (s <= a && a > -INF) { delta *= 3; a = delta > 600 ? -INF : imax(-INF, s - delta); }
                    else if (s >= b && b < INF) { delta *= 3; b = delta > 600 ? INF : imin(INF, s + delta); }
                    else break;
                }
            }
            unmake();
            if (stopFlag) break;
            newSc[i] = s;
        }
        if (stopFlag) break;
        /* stable sort by score */
        for (int i = 0; i < rootN; i++) rootSc[i] = newSc[i];
        for (int i = 1; i < rootN; i++) {
            int m = rootMv[i], s = rootSc[i], j = i - 1;
            while (j >= 0 && rootSc[j] < s) { rootMv[j + 1] = rootMv[j]; rootSc[j + 1] = rootSc[j]; j--; }
            rootMv[j + 1] = m; rootSc[j + 1] = s;
        }
        lastIter = elapsed() - is; if (getenv("DBG")) fprintf(stderr, "d=%d t=%.0f nodes=%lld best=%d\n", d, elapsed(), nodes, rootSc[0]);
        double el = elapsed();
        if (rootN == 1 && d >= 4) break;
        if (rootSc[0] > 30000 && d >= 2 && MATE - rootSc[0] <= d) break;
        if (el + lastIter * 1.8 > hardLimit) break;
    }
}

int main(int argc, char **argv) {
    t0 = now_ms();
    if (argc < 3) { fprintf(stderr, "usage: engine move|analyze \"<pos>\" <ms>\n"); return 1; }
    double ms = argc > 3 ? atof(argv[3]) : 1000;
    if (ms < 20) ms = 20;
    initZ();
    for (int d = 0; d < 64; d++) for (int m = 0; m < 64; m++)
        lmrT[d][m] = (d && m) ? (int)(0.75 + log((double)d) * log((double)m) / 2.25) : 0;
    tt = calloc((size_t)1 << TT_BITS, sizeof(TTE));
    if (!tt) return 1;
    if (!parsePos(argv[2])) return 1;
    histLen = 0; usp = 0;
    rootSearch(ms);
    char buf[16];
    if (!strcmp(argv[1], "analyze")) {
        for (int i = 0; i < rootN; i++) { moveStr(rootMv[i], buf); printf("%s %d\n", buf, rootSc[i]); }
    } else {
        if (rootN) { moveStr(rootMv[0], buf); printf("%s\n", buf); }
    }
    fflush(stdout);
    return 0;
}

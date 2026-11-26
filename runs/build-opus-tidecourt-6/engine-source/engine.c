/* Tidecourt engine: alpha-beta search with iterative deepening. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <math.h>

#define INF 32700
#define MATE 32000
#define MATEB (MATE - 300)
#define MAXPLY 100

enum { PAWN = 1, KNIGHT, BISHOP, ROOK, QUEEN, KING };

static int board[128];
static int side, castle, ep, halfmove;
static int ksq[2];
static int cnt[16];
static uint64_t hash;
static uint64_t zob[16][128], zc[16], zep[128], zside;
static uint64_t hist[1200];
static int histlen;
static int cmask[128];

typedef struct { int m, cap, castle, ep, half; uint64_t hash; } Undo;
static Undo ustack[1200];
static int usp;

#define FROM(m) ((m) & 127)
#define TO(m) (((m) >> 7) & 127)
#define PROMO(m) (((m) >> 14) & 7)
#define FLAGS(m) ((m) >> 17)
#define F_EP 1
#define F_CASTLE 2
#define F_DOUBLE 4
#define MK(f, t, p, fl) ((f) | ((t) << 7) | ((p) << 14) | ((fl) << 17))

static const int NOFF[8] = {33, 31, 18, 14, -33, -31, -18, -14};
static const int KOFF[8] = {1, -1, 16, -16, 15, 17, -15, -17};
static const int BOFF[4] = {15, 17, -15, -17};
static const int ROFF[4] = {1, -1, 16, -16};

static uint64_t rs = 0x9E3779B97F4A7C15ULL;
static uint64_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return rs; }

static int attacked(int sq, int by) {
    int t;
    if (by == 0) {
        t = sq - 15; if (!(t & 0x88) && board[t] == PAWN) return 1;
        t = sq - 17; if (!(t & 0x88) && board[t] == PAWN) return 1;
    } else {
        t = sq + 15; if (!(t & 0x88) && board[t] == (PAWN | 8)) return 1;
        t = sq + 17; if (!(t & 0x88) && board[t] == (PAWN | 8)) return 1;
    }
    int c = by << 3;
    for (int i = 0; i < 8; i++) { t = sq + NOFF[i]; if (!(t & 0x88) && board[t] == (KNIGHT | c)) return 1; }
    for (int i = 0; i < 8; i++) { t = sq + KOFF[i]; if (!(t & 0x88) && board[t] == (KING | c)) return 1; }
    for (int i = 0; i < 4; i++) {
        int d = BOFF[i]; t = sq + d;
        while (!(t & 0x88)) { int p = board[t]; if (p) { if (p == (BISHOP | c) || p == (QUEEN | c)) return 1; break; } t += d; }
    }
    for (int i = 0; i < 4; i++) {
        int d = ROFF[i]; t = sq + d;
        while (!(t & 0x88)) { int p = board[t]; if (p) { if (p == (ROOK | c) || p == (QUEEN | c)) return 1; break; } t += d; }
    }
    return 0;
}

static int gen(int *ml, int caps) {
    int n = 0, us = side;
    for (int sq = 0; sq < 128; sq++) {
        if (sq & 0x88) { sq += 7; continue; }
        int p = board[sq];
        if (!p || (p >> 3) != us) continue;
        int t = p & 7;
        if (t == PAWN) {
            int dir = us ? -16 : 16, r = sq >> 4, prank = us ? 0 : 7;
            int to = sq + dir;
            if (!(to & 0x88) && !board[to]) {
                if ((to >> 4) == prank) {
                    ml[n++] = MK(sq, to, QUEEN, 0);
                    if (!caps) { ml[n++] = MK(sq, to, KNIGHT, 0); ml[n++] = MK(sq, to, ROOK, 0); ml[n++] = MK(sq, to, BISHOP, 0); }
                } else if (!caps) {
                    ml[n++] = MK(sq, to, 0, 0);
                    if (r == (us ? 6 : 1) && !board[to + dir]) ml[n++] = MK(sq, to + dir, 0, F_DOUBLE);
                }
            }
            for (int s = -1; s <= 1; s += 2) {
                to = sq + dir + s;
                if (to & 0x88) continue;
                if (board[to] && (board[to] >> 3) != us) {
                    if ((to >> 4) == prank) {
                        ml[n++] = MK(sq, to, QUEEN, 0);
                        if (!caps) { ml[n++] = MK(sq, to, KNIGHT, 0); ml[n++] = MK(sq, to, ROOK, 0); ml[n++] = MK(sq, to, BISHOP, 0); }
                    } else ml[n++] = MK(sq, to, 0, 0);
                } else if (to == ep && !board[to]) ml[n++] = MK(sq, to, 0, F_EP);
            }
        } else if (t == KNIGHT || t == KING) {
            const int *off = t == KNIGHT ? NOFF : KOFF;
            for (int i = 0; i < 8; i++) {
                int to = sq + off[i];
                if (to & 0x88) continue;
                int q = board[to];
                if (!q) { if (!caps) ml[n++] = MK(sq, to, 0, 0); }
                else if ((q >> 3) != us) ml[n++] = MK(sq, to, 0, 0);
            }
        } else {
            for (int i = 0; i < 8; i++) {
                int d;
                if (t == BISHOP) { if (i >= 4) break; d = BOFF[i]; }
                else if (t == ROOK) { if (i >= 4) break; d = ROFF[i]; }
                else d = KOFF[i];
                int to = sq + d;
                while (!(to & 0x88)) {
                    int q = board[to];
                    if (!q) { if (!caps) ml[n++] = MK(sq, to, 0, 0); }
                    else { if ((q >> 3) != us) ml[n++] = MK(sq, to, 0, 0); break; }
                    to += d;
                }
            }
        }
    }
    if (!caps) {
        int b = us ? 0x70 : 0, them = us ^ 1, rb = us ? 8 : 0;
        int kr = us ? 8 : 2, qr = us ? 4 : 1;
        if (ksq[us] == b + 4 && board[b + 4] == (KING | rb)) {
            if ((castle & kr) && !board[b + 5] && !board[b + 6] && board[b + 7] == (ROOK | rb) &&
                !attacked(b + 4, them) && !attacked(b + 5, them) && !attacked(b + 6, them))
                ml[n++] = MK(b + 4, b + 6, 0, F_CASTLE);
            if ((castle & qr) && !board[b + 1] && !board[b + 2] && !board[b + 3] && board[b] == (ROOK | rb) &&
                !attacked(b + 4, them) && !attacked(b + 3, them) && !attacked(b + 2, them))
                ml[n++] = MK(b + 4, b + 2, 0, F_CASTLE);
        }
    }
    return n;
}

static int make(int m) {
    Undo *u = &ustack[usp++];
    u->m = m; u->castle = castle; u->ep = ep; u->half = halfmove; u->hash = hash;
    int f = FROM(m), t = TO(m), fl = FLAGS(m), pr = PROMO(m);
    int p = board[f], cap = board[t], us = side;
    if (ep >= 0) hash ^= zep[ep];
    if (fl & F_EP) { int cs = t + (us ? 16 : -16); cap = board[cs]; board[cs] = 0; hash ^= zob[cap][cs]; }
    else if (cap) hash ^= zob[cap][t];
    if (cap) cnt[cap]--;
    u->cap = cap;
    hash ^= zob[p][f]; board[f] = 0;
    int np = p;
    if (pr) { np = pr | (us << 3); cnt[p]--; cnt[np]++; }
    board[t] = np; hash ^= zob[np][t];
    if ((p & 7) == KING) {
        ksq[us] = t;
        if (fl & F_CASTLE) {
            int rf, rt;
            if (t > f) { rf = f + 3; rt = f + 1; } else { rf = f - 4; rt = f - 1; }
            int r = board[rf]; board[rf] = 0; board[rt] = r; hash ^= zob[r][rf] ^ zob[r][rt];
        }
    }
    hash ^= zc[castle]; castle &= cmask[f] & cmask[t]; hash ^= zc[castle];
    ep = -1;
    if (fl & F_DOUBLE) { ep = f + (us ? -16 : 16); hash ^= zep[ep]; }
    halfmove = ((p & 7) == PAWN || cap) ? 0 : halfmove + 1;
    side ^= 1; hash ^= zside;
    hist[histlen++] = hash;
    return !attacked(ksq[us], side);
}

static void unmake(void) {
    Undo *u = &ustack[--usp];
    int m = u->m;
    side ^= 1;
    int us = side, f = FROM(m), t = TO(m), fl = FLAGS(m), pr = PROMO(m);
    int np = board[t], p = np;
    if (pr) { p = PAWN | (us << 3); cnt[np]--; cnt[p]++; }
    board[f] = p; board[t] = 0;
    if (u->cap) cnt[u->cap]++;
    if (fl & F_EP) board[t + (us ? 16 : -16)] = u->cap; else board[t] = u->cap;
    if ((p & 7) == KING) {
        ksq[us] = f;
        if (fl & F_CASTLE) {
            int rf, rt;
            if (t > f) { rf = f + 3; rt = f + 1; } else { rf = f - 4; rt = f - 1; }
            board[rf] = board[rt]; board[rt] = 0;
        }
    }
    castle = u->castle; ep = u->ep; halfmove = u->half; hash = u->hash; histlen--;
}

static void makeNull(void) {
    Undo *u = &ustack[usp++];
    u->m = 0; u->castle = castle; u->ep = ep; u->half = halfmove; u->hash = hash;
    if (ep >= 0) hash ^= zep[ep];
    ep = -1; side ^= 1; hash ^= zside; halfmove++;
    hist[histlen++] = hash;
}
static void unmakeNull(void) {
    Undo *u = &ustack[--usp];
    side ^= 1; ep = u->ep; halfmove = u->half; hash = u->hash; histlen--;
}

/* ---------------- evaluation ---------------- */
static const int VAL[7] = {0, 100, 320, 330, 500, 900, 0};
static const int VMG[7] = {0, 100, 330, 340, 480, 950, 0};
static const int VEG[7] = {0, 100, 290, 305, 520, 930, 0};
static int pstMg[7][64], pstEg[7][64];
static const int passMg[8] = {0, 5, 10, 15, 30, 50, 80, 0};
static const int passEg[8] = {0, 10, 15, 30, 55, 90, 140, 0};

static void initPst(void) {
    static const int kmg0[8] = {15, 25, 10, -5, 0, -5, 25, 15};
    for (int s = 0; s < 64; s++) {
        int r = s >> 3, f = s & 7;
        int cd = (int)(fabs(f - 3.5) + fabs(r - 3.5)); /* 1..7 */
        int pm = (r - 1) * 4;
        if ((f == 3 || f == 4) && (r == 3 || r == 4)) pm += 15;
        if ((f == 3 || f == 4) && r == 2) pm += 5;
        if (r == 0 || r == 7) pm = 0;
        pstMg[PAWN][s] = pm;
        pstEg[PAWN][s] = (r >= 1 && r <= 6) ? (r - 1) * 8 : 0;
        pstMg[KNIGHT][s] = 20 - 8 * cd; pstEg[KNIGHT][s] = 16 - 7 * cd;
        pstMg[BISHOP][s] = 10 - 4 * cd; pstEg[BISHOP][s] = 10 - 4 * cd;
        pstMg[ROOK][s] = (r == 6 ? 20 : 0) + ((f == 3 || f == 4) ? 5 : 0);
        pstEg[ROOK][s] = r == 6 ? 10 : 0;
        pstMg[QUEEN][s] = 4 - 2 * cd; pstEg[QUEEN][s] = 10 - 4 * cd;
        pstMg[KING][s] = r == 0 ? kmg0[f] : (r == 1 ? -15 : -30 - 10 * r);
        pstEg[KING][s] = 25 - 9 * cd;
    }
}

static inline int near(int a, int b) {
    int dr = (a >> 4) - (b >> 4), df = (a & 7) - (b & 7);
    return dr >= -1 && dr <= 1 && df >= -1 && df <= 1;
}

static int evaluate(void) {
    int mg[2] = {0, 0}, eg[2] = {0, 0}, phase = 0;
    int pc[2][8], pmin[2][8], pmax[2][8];
    int bish[2] = {0, 0}, npm[2] = {0, 0}, pawns[2] = {0, 0}, att[2] = {0, 0};
    for (int i = 0; i < 8; i++) { pc[0][i] = pc[1][i] = 0; pmin[0][i] = pmin[1][i] = 8; pmax[0][i] = pmax[1][i] = -1; }
    for (int sq = 0; sq < 128; sq++) {
        if (sq & 0x88) { sq += 7; continue; }
        int p = board[sq];
        if ((p & 7) == PAWN) {
            int c = p >> 3, r = sq >> 4, f = sq & 7;
            pc[c][f]++; pawns[c]++;
            if (r < pmin[c][f]) pmin[c][f] = r;
            if (r > pmax[c][f]) pmax[c][f] = r;
        }
    }
    for (int sq = 0; sq < 128; sq++) {
        if (sq & 0x88) { sq += 7; continue; }
        int p = board[sq];
        if (!p) continue;
        int c = p >> 3, t = p & 7, r = sq >> 4, f = sq & 7;
        int s = c ? ((7 - r) * 8 + f) : (r * 8 + f);
        int rr = c ? 7 - r : r;
        int ek = ksq[c ^ 1];
        mg[c] += VMG[t] + pstMg[t][s];
        eg[c] += VEG[t] + pstEg[t][s];
        if (t != PAWN && t != KING) npm[c] += VAL[t];
        switch (t) {
        case PAWN: {
            if (pc[c][f] > 1) { mg[c] -= 10; eg[c] -= 20; }
            int iso = 1, passed = 1;
            for (int ff = f - 1; ff <= f + 1; ff++) {
                if (ff < 0 || ff > 7) continue;
                if (ff != f && pc[c][ff]) iso = 0;
                if (c == 0) { if (pmax[1][ff] > r) passed = 0; }
                else { if (pmin[0][ff] < r) passed = 0; }
            }
            if (iso) { mg[c] -= 10; eg[c] -= 15; }
            if (passed) {
                mg[c] += passMg[rr]; eg[c] += passEg[rr];
                int ahead = sq + (c ? -16 : 16);
                if (!(ahead & 0x88) && board[ahead] && (board[ahead] >> 3) != c) eg[c] -= passEg[rr] / 3;
                /* king proximity in endgame */
                int dk = abs((ek >> 4) - (ahead >> 4)); int dk2 = abs((ek & 7) - (ahead & 7));
                int de = dk > dk2 ? dk : dk2;
                int ok = ksq[c];
                int dm = abs((ok >> 4) - (ahead >> 4)); int dm2 = abs((ok & 7) - (ahead & 7));
                int dmy = dm > dm2 ? dm : dm2;
                eg[c] += (de * 5 - dmy * 2) * rr / 3;
            }
            break;
        }
        case KNIGHT: {
            phase += 1;
            int mob = 0;
            for (int i = 0; i < 8; i++) {
                int to = sq + NOFF[i];
                if (to & 0x88) continue;
                if (near(to, ek)) att[c ^ 1] += 2;
                if (!board[to] || (board[to] >> 3) != c) mob++;
            }
            mg[c] += 4 * (mob - 4); eg[c] += 4 * (mob - 4);
            break;
        }
        case BISHOP: case ROOK: case QUEEN: {
            int mob = 0, nd = t == QUEEN ? 8 : 4, w = t == QUEEN ? 4 : (t == ROOK ? 3 : 2);
            for (int i = 0; i < nd; i++) {
                int d = t == BISHOP ? BOFF[i] : (t == ROOK ? ROFF[i] : KOFF[i]);
                int to = sq + d;
                while (!(to & 0x88)) {
                    if (near(to, ek)) att[c ^ 1] += w;
                    int q = board[to];
                    if (!q) mob++;
                    else { if ((q >> 3) != c) mob++; break; }
                    to += d;
                }
            }
            if (t == BISHOP) { phase += 1; bish[c]++; mg[c] += 5 * (mob - 6); eg[c] += 5 * (mob - 6); }
            else if (t == ROOK) {
                phase += 2;
                mg[c] += 2 * (mob - 7); eg[c] += 4 * (mob - 7);
                if (!pc[c][f]) { if (!pc[c ^ 1][f]) { mg[c] += 25; eg[c] += 10; } else { mg[c] += 12; eg[c] += 5; } }
            } else { phase += 4; mg[c] += mob - 14; eg[c] += 2 * (mob - 14); }
            break;
        }
        default: break;
        }
    }
    for (int c = 0; c < 2; c++) {
        if (bish[c] >= 2) { mg[c] += 30; eg[c] += 50; }
        int k = ksq[c], kf = k & 7, kr = k >> 4, dir = c ? -1 : 1;
        int sh = 0;
        for (int ff = kf - 1; ff <= kf + 1; ff++) {
            if (ff < 0 || ff > 7) continue;
            int r1 = kr + dir, r2 = kr + 2 * dir;
            int pw = PAWN | (c << 3);
            if (r1 >= 0 && r1 < 8 && board[r1 * 16 + ff] == pw) sh += 12;
            else if (r2 >= 0 && r2 < 8 && board[r2 * 16 + ff] == pw) sh += 6;
            if (!pc[c][ff]) sh -= 12;
        }
        if (cnt[QUEEN | ((c ^ 1) << 3)]) {
            int a = att[c];
            int pen = a * a / 2;
            if (pen > 500) pen = 500;
            mg[c] += sh - pen;
        } else mg[c] += sh / 2 - att[c] * att[c] / 6;
    }
    if (phase > 24) phase = 24;
    int score = ((mg[0] - mg[1]) * phase + (eg[0] - eg[1]) * (24 - phase)) / 24;
    int strong = score > 0 ? 0 : 1;
    if (pawns[strong] == 0 && npm[strong] - npm[strong ^ 1] < 400) score /= 4;
    if (halfmove > 8) score = score * (220 - halfmove) / 212;
    return (side ? -score : score) + 10;
}

static int insufficient(void) {
    if (cnt[PAWN] || cnt[PAWN | 8] || cnt[ROOK] || cnt[ROOK | 8] || cnt[QUEEN] || cnt[QUEEN | 8]) return 0;
    return cnt[KNIGHT] + cnt[BISHOP] + cnt[KNIGHT | 8] + cnt[BISHOP | 8] <= 1;
}
static int hasNonPawn(int c) {
    int b = c << 3;
    return cnt[KNIGHT | b] + cnt[BISHOP | b] + cnt[ROOK | b] + cnt[QUEEN | b] > 0;
}

/* ---------------- search ---------------- */
typedef struct { uint64_t key; int32_t move; int16_t score; int8_t depth; uint8_t flag; } TTE;
static TTE *tt;
static uint64_t ttmask;
enum { T_EXACT = 1, T_LOWER = 2, T_UPPER = 3 };

static int killers[MAXPLY + 2][2];
static int histT[16][128];
static int lmr[64][64];
static long nodes;
static int stopflag, canstop;
static double thard;
static long nodeHard;

static double now(void) {
    struct timespec ts; timespec_get(&ts, TIME_UTC);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static inline void checkTime(void) {
    if ((++nodes & 1023) == 0 && canstop && (nodes > nodeHard || now() > thard)) stopflag = 1;
}

static int qsearch(int alpha, int beta, int ply) {
    checkTime();
    if (stopflag) return 0;
    if (ply >= MAXPLY) return evaluate();
    int inCheck = 0;
    int stand = inCheck ? -MATE + ply : evaluate();
    if (!inCheck) {
        if (stand >= beta) return stand;
        if (stand > alpha) alpha = stand;
    }
    int ml[256], sc[256];
    int n = gen(ml, !inCheck);
    for (int i = 0; i < n; i++) {
        int m = ml[i], v = (FLAGS(m) & F_EP) ? PAWN : (board[TO(m)] & 7);
        sc[i] = (v ? 100000 : 0) + VAL[v] * 16 - (board[FROM(m)] & 7) + (PROMO(m) ? 8000 : 0);
    }
    for (int i = 0; i < n; i++) {
        int bi = i;
        for (int j = i + 1; j < n; j++) if (sc[j] > sc[bi]) bi = j;
        int m = ml[bi]; ml[bi] = ml[i]; sc[bi] = sc[i]; ml[i] = m;
        if (!inCheck) {
            int v = (FLAGS(m) & F_EP) ? PAWN : (board[TO(m)] & 7);
            if (!PROMO(m)) {
                if (stand + VAL[v] + 200 <= alpha) continue;
                int at = board[FROM(m)] & 7;
                int av = at == KING ? 0 : VAL[at];
                if (av > VAL[v] + 50 && attacked(TO(m), side ^ 1)) continue;
            }
        }
        if (!make(m)) { unmake(); continue; }
        int s = -qsearch(-beta, -alpha, ply + 1);
        unmake();
        if (stopflag) return 0;
        if (s > stand) { stand = s; if (s > alpha) { alpha = s; if (s >= beta) break; } }
    }
    return stand;
}

static int search(int depth, int alpha, int beta, int ply, int donull) {
    checkTime();
    if (stopflag) return 0;
    int pv = beta - alpha > 1;
    if (halfmove >= 100) return 0;
    for (int i = histlen - 3; i >= 0 && i >= histlen - 1 - halfmove; i -= 2)
        if (hist[i] == hash) return 0;
    if (insufficient()) return 0;
    if (ply >= MAXPLY) return evaluate();
    int inCheck = attacked(ksq[side], side ^ 1);
    if (inCheck) depth++;
    if (depth <= 0) return qsearch(alpha, beta, ply);

    TTE *e = &tt[hash & ttmask];
    int ttmove = 0;
    if (e->key == hash) {
        ttmove = e->move;
        if (e->depth >= depth && !pv) {
            int s = e->score;
            if (s > MATEB) s -= ply; else if (s < -MATEB) s += ply;
            if (e->flag == T_EXACT) return s;
            if (e->flag == T_LOWER && s >= beta) return s;
            if (e->flag == T_UPPER && s <= alpha) return s;
        }
    }
    int sev = inCheck ? -INF : evaluate();
    if (!pv && !inCheck && beta < MATEB && beta > -MATEB) {
        if (depth <= 3 && sev - 110 * depth >= beta) return sev;
        if (donull && depth >= 3 && sev >= beta && hasNonPawn(side)) {
            int R = 3 + depth / 6;
            makeNull();
            int s = -search(depth - 1 - R, -beta, -beta + 1, ply + 1, 0);
            unmakeNull();
            if (stopflag) return 0;
            if (s >= beta) return s >= MATEB ? beta : s;
        }
    }
    int ml[256], sc[256];
    int n = gen(ml, 0);
    for (int i = 0; i < n; i++) {
        int m = ml[i];
        if (m == ttmove) sc[i] = 1 << 30;
        else if (board[TO(m)] || (FLAGS(m) & F_EP)) {
            int v = (FLAGS(m) & F_EP) ? PAWN : (board[TO(m)] & 7);
            sc[i] = 1000000 + VAL[v] * 16 - (board[FROM(m)] & 7);
        } else if (PROMO(m)) sc[i] = PROMO(m) == QUEEN ? 1100000 : -1000;
        else if (m == killers[ply][0]) sc[i] = 900000;
        else if (m == killers[ply][1]) sc[i] = 800000;
        else sc[i] = histT[board[FROM(m)]][TO(m)];
    }
    int best = -INF, bestm = 0, legal = 0, oalpha = alpha;
    int qtried[64], qpiece[64], nq = 0;
    for (int i = 0; i < n; i++) {
        int bi = i;
        for (int j = i + 1; j < n; j++) if (sc[j] > sc[bi]) bi = j;
        int m = ml[bi]; ml[bi] = ml[i]; { int t = sc[bi]; sc[bi] = sc[i]; sc[i] = t; } ml[i] = m;
        int isCap = board[TO(m)] || (FLAGS(m) & F_EP);
        int quiet = !isCap && !PROMO(m);
        int piece = board[FROM(m)];
        if (!make(m)) { unmake(); continue; }
        legal++;
        int givesCheck = attacked(ksq[side], side ^ 1);
        if (!pv && !inCheck && quiet && !givesCheck && legal > 1 && best > -MATEB) {
            if (depth <= 3 && legal > 4 + depth * depth * 2) { unmake(); continue; }
            if (depth <= 2 && sev + 100 * depth + 60 <= alpha) { unmake(); continue; }
        }
        int s;
        if (legal == 1) s = -search(depth - 1, -beta, -alpha, ply + 1, 1);
        else {
            int red = 0;
            if (depth >= 3 && quiet && !inCheck && !givesCheck && legal > 3) {
                red = lmr[depth < 63 ? depth : 63][legal < 63 ? legal : 63];
                if (pv) red--;
                if (sc[i] >= 800000) red--;
                if (red < 0) red = 0;
                if (red > depth - 2) red = depth - 2;
            }
            s = -search(depth - 1 - red, -alpha - 1, -alpha, ply + 1, 1);
            if (s > alpha && red) s = -search(depth - 1, -alpha - 1, -alpha, ply + 1, 1);
            if (s > alpha && s < beta) s = -search(depth - 1, -beta, -alpha, ply + 1, 1);
        }
        unmake();
        if (stopflag) return 0;
        if (quiet && s <= alpha && nq < 64) { qtried[nq] = m; qpiece[nq] = piece; nq++; }
        if (s > best) {
            best = s; bestm = m;
            if (s > alpha) {
                alpha = s;
                if (s >= beta) {
                    if (quiet) {
                        if (killers[ply][0] != m) { killers[ply][1] = killers[ply][0]; killers[ply][0] = m; }
                        histT[piece][TO(m)] += depth * depth;
                        for (int q = 0; q < nq; q++) {
                            int *h = &histT[qpiece[q]][TO(qtried[q])];
                            *h -= depth * depth; if (*h < -700000) *h = -700000;
                        }
                        if (histT[piece][TO(m)] > 700000) {
                            for (int a = 0; a < 16; a++) for (int b = 0; b < 128; b++) histT[a][b] /= 2;
                        }
                    }
                    break;
                }
            }
        }
    }
    if (!legal) return inCheck ? -MATE + ply : 0;
    int flag = best >= beta ? T_LOWER : (best > oalpha ? T_EXACT : T_UPPER);
    int s = best;
    if (s > MATEB) s += ply; else if (s < -MATEB) s -= ply;
    if (e->key != hash || depth >= e->depth || flag == T_EXACT) {
        e->key = hash; e->move = bestm; e->score = (int16_t)s; e->depth = (int8_t)depth; e->flag = (uint8_t)flag;
    }
    return best;
}

/* ---------------- I/O ---------------- */
static void moveStr(int m, char *buf) {
    int f = FROM(m), t = TO(m);
    sprintf(buf, "%d%d-%d%d", (f & 7) + 1, (f >> 4) + 1, (t & 7) + 1, (t >> 4) + 1);
    if (PROMO(m)) {
        static const char pl[7] = {0, 0, 'C', 'E', 'B', 'S', 0};
        int l = (int)strlen(buf); buf[l] = '='; buf[l + 1] = pl[PROMO(m)]; buf[l + 2] = 0;
    }
}

static int pieceOf(char ch) {
    int c = (ch >= 'a' && ch <= 'z') ? 8 : 0;
    switch (ch | 32) {
    case 'l': return KING | c; case 's': return QUEEN | c; case 'b': return ROOK | c;
    case 'e': return BISHOP | c; case 'c': return KNIGHT | c; case 'm': return PAWN | c;
    }
    return 0;
}

static int parse(const char *pos) {
    memset(board, 0, sizeof board);
    memset(cnt, 0, sizeof cnt);
    char f1[200], f2[8], f3[8], f4[8]; int hm = 0;
    f2[0] = 'P'; strcpy(f3, "-"); strcpy(f4, "-");
    int k = sscanf(pos, "%199s %7s %7s %7s %d", f1, f2, f3, f4, &hm);
    if (k < 1) return 0;
    int r = 7, c = 0;
    for (char *p = f1; *p; p++) {
        if (*p == '/') { r--; c = 0; continue; }
        if (*p >= '1' && *p <= '8') { c += *p - '0'; continue; }
        if (*p == '.') { c++; continue; }
        if (r < 0 || c > 7) continue;
        int pc = pieceOf(*p);
        int sq = r * 16 + c;
        board[sq] = pc; if (pc) cnt[pc]++;
        if (pc == KING) ksq[0] = sq; if (pc == (KING | 8)) ksq[1] = sq;
        c++;
    }
    side = (f2[0] == 'I' || f2[0] == 'i') ? 1 : 0;
    castle = 0;
    for (char *p = f3; *p; p++) {
        if (*p == 'A') castle |= 1; else if (*p == 'H') castle |= 2;
        else if (*p == 'a') castle |= 4; else if (*p == 'h') castle |= 8;
    }
    ep = -1;
    if (f4[0] >= '1' && f4[0] <= '8' && f4[1] >= '1' && f4[1] <= '8') ep = (f4[1] - '1') * 16 + (f4[0] - '1');
    halfmove = hm;
    hash = 0;
    for (int sq = 0; sq < 128; sq++) if (!(sq & 0x88) && board[sq]) hash ^= zob[board[sq]][sq];
    hash ^= zc[castle];
    if (ep >= 0) hash ^= zep[ep];
    if (side) hash ^= zside;
    histlen = 0; hist[histlen++] = hash;
    usp = 0;
    return 1;
}

static void init(void) {
    for (int i = 0; i < 16; i++) for (int j = 0; j < 128; j++) zob[i][j] = rnd();
    for (int i = 0; i < 16; i++) zc[i] = rnd();
    for (int i = 0; i < 128; i++) zep[i] = rnd();
    zside = rnd();
    for (int i = 0; i < 128; i++) cmask[i] = 15;
    cmask[0] &= ~1; cmask[7] &= ~2; cmask[4] &= ~3;
    cmask[0x70] &= ~4; cmask[0x77] &= ~8; cmask[0x74] &= ~12;
    for (int d = 1; d < 64; d++) for (int m = 1; m < 64; m++) lmr[d][m] = (int)(0.5 + log(d) * log(m) / 2.1);
    initPst();
    ttmask = (1u << 22) - 1;
    tt = calloc(ttmask + 1, sizeof(TTE));
    if (!tt) { ttmask = (1u << 16) - 1; tt = calloc(ttmask + 1, sizeof(TTE)); }
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: engine move|analyze \"<position>\" <ms>\n"); return 1; }
    double t0 = now();
    init();
    int analyze = strcmp(argv[1], "analyze") == 0;
    int ms = argc >= 4 ? atoi(argv[3]) : 1000;
    if (ms <= 0) ms = 100;
    if (!parse(argv[2])) return 1;

    int ml[256], n = gen(ml, 0), rm[256], rsc[256], nr = 0;
    if (!strcmp(argv[1], "legal")) { char b[16]; for (int i = 0; i < n; i++) { if (make(ml[i])) { moveStr(ml[i], b); printf("%s\n", b); } unmake(); } return 0; }
    for (int i = 0; i < n; i++) { if (make(ml[i])) rm[nr++] = ml[i]; unmake(); }
    if (nr == 0) { fflush(stdout); return 0; }
    for (int i = 0; i < nr; i++) rsc[i] = 0;

    thard = t0 + ms * 0.8 - 10;
    long nodeSoft = (long)ms * 750;
    nodeHard = (long)ms * 1300;
    canstop = 0; stopflag = 0;
    int cur[256];
    for (int depth = 1; depth <= 64; depth++) {
        int i;
        for (i = 0; i < nr; i++) {
            int m = rm[i];
            int prev = rsc[i], delta = 30;
            int a = -INF, b = INF;
            if (depth > 2 && prev > -MATEB && prev < MATEB) { a = prev - delta; b = prev + delta; }
            int s;
            make(m);
            for (;;) {
                s = -search(depth - 1, -b, -a, 1, 1);
                if (stopflag) break;
                if (s <= a && a > -INF) { delta *= 2; a = delta > 600 ? -INF : s - delta; }
                else if (s >= b && b < INF) { delta *= 2; b = delta > 600 ? INF : s + delta; }
                else break;
            }
            unmake();
            if (stopflag) break;
            cur[i] = s;
        }
        if (stopflag) {
            /* keep the moves finished at this depth; the rest keep last depth's scores */
            for (int j = i; j < nr; j++) cur[j] = rsc[j];
            if (i > 0) {
                for (int x = 1; x < nr; x++) {
                    int m = rm[x], s = cur[x], y = x - 1;
                    while (y >= 0 && cur[y] < s) { rm[y + 1] = rm[y]; cur[y + 1] = cur[y]; y--; }
                    rm[y + 1] = m; cur[y + 1] = s;
                }
                memcpy(rsc, cur, sizeof(int) * nr);
            }
            break;
        }
        /* stable sort by score descending */
        for (int x = 1; x < nr; x++) {
            int m = rm[x], s = cur[x], y = x - 1;
            while (y >= 0 && cur[y] < s) { rm[y + 1] = rm[y]; cur[y + 1] = cur[y]; y--; }
            rm[y + 1] = m; cur[y + 1] = s;
        }
        memcpy(rsc, cur, sizeof(int) * nr);
        canstop = 1;
        if (getenv("DBG")) fprintf(stderr, "depth %d %.0fms nodes %ld\n", depth, now() - t0, nodes);
        if (nodes > nodeSoft || now() > t0 + ms * 0.6) break;
    }
    char buf[16];
    if (analyze) {
        for (int i = 0; i < nr; i++) { moveStr(rm[i], buf); printf("%s %d\n", buf, rsc[i]); }
    } else {
        moveStr(rm[0], buf); printf("%s\n", buf);
    }
    fflush(stdout);
    return 0;
}

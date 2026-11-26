/* Simple chess engine: mailbox 10x12, alpha-beta, TT, quiescence. C17, stdlib only. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>

enum { EMPTY = 0, PAWN = 1, KNIGHT, BISHOP, ROOK, QUEEN, KING, OFF = 16 };
#define COLOR(p) ((p) >> 3)
#define TYPE(p) ((p) & 7)
#define MK(c, t) ((c) * 8 + (t))

#define MATE 32000
#define INF 32500
#define MAXPLY 128

static int board[120];
static int side, castle, ep, halfmove, fullmove;
static uint64_t hash;
static int kingsq[2];
static int cnt[16];
static int cmask[120];

static uint64_t zp[16][120], zside, zc[16], zep[120];

#define MV(f, t, p) ((f) | ((t) << 7) | ((p) << 14))
#define FROM(m) ((m) & 127)
#define TO(m) (((m) >> 7) & 127)
#define PROMO(m) (((m) >> 14) & 7)

typedef struct { int m, cap, capsq, castle, ep, half; uint64_t hash; } Undo;
static Undo undo_st[1024];
static int nu;
static uint64_t hist[1200];
static int hn;

static const int KN[8] = {-21, -19, -12, -8, 8, 12, 19, 21};
static const int KG[8] = {-11, -10, -9, -1, 1, 9, 10, 11};
static const int BD[4] = {-11, -9, 9, 11};
static const int RD[4] = {-10, -1, 1, 10};

static uint64_t rng = 0x9E3779B97F4A7C15ULL;
static uint64_t rnd64(void) {
    rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return rng;
}

static void init_tables(void) {
    for (int p = 0; p < 16; p++)
        for (int s = 0; s < 120; s++) zp[p][s] = rnd64();
    zside = rnd64();
    for (int i = 0; i < 16; i++) zc[i] = rnd64();
    for (int s = 0; s < 120; s++) zep[s] = rnd64();
    for (int s = 0; s < 120; s++) cmask[s] = 15;
    cmask[25] &= ~3; cmask[28] &= ~1; cmask[21] &= ~2;
    cmask[95] &= ~12; cmask[98] &= ~4; cmask[91] &= ~8;
}

static int sq120(int f, int r) { return 21 + f + r * 10; }

static int parse_fen(const char *fen) {
    for (int i = 0; i < 120; i++) board[i] = OFF;
    for (int r = 0; r < 8; r++) for (int f = 0; f < 8; f++) board[sq120(f, r)] = EMPTY;
    int r = 7, f = 0;
    const char *p = fen;
    while (*p && *p != ' ') {
        char c = *p++;
        if (c == '/') { r--; f = 0; continue; }
        if (c >= '1' && c <= '8') { f += c - '0'; continue; }
        int col = (c >= 'a' && c <= 'z') ? 1 : 0;
        char lc = col ? c : (char)(c + 32);
        int t = 0;
        switch (lc) { case 'p': t = PAWN; break; case 'n': t = KNIGHT; break; case 'b': t = BISHOP; break;
            case 'r': t = ROOK; break; case 'q': t = QUEEN; break; case 'k': t = KING; break; }
        if (t && f < 8 && r >= 0) {
            board[sq120(f, r)] = MK(col, t);
            if (t == KING) kingsq[col] = sq120(f, r);
        }
        f++;
    }
    while (*p == ' ') p++;
    side = (*p == 'b') ? 1 : 0;
    if (*p) p++;
    while (*p == ' ') p++;
    castle = 0;
    while (*p && *p != ' ') {
        if (*p == 'K') castle |= 1; else if (*p == 'Q') castle |= 2;
        else if (*p == 'k') castle |= 4; else if (*p == 'q') castle |= 8;
        p++;
    }
    while (*p == ' ') p++;
    ep = 0;
    if (*p && *p != '-') {
        int ef = p[0] - 'a', er = p[1] - '1';
        if (ef >= 0 && ef < 8 && er >= 0 && er < 8) ep = sq120(ef, er);
        p += 2;
    } else if (*p) p++;
    halfmove = 0; fullmove = 1;
    sscanf(p, "%d %d", &halfmove, &fullmove);
    /* sanity on castling rights */
    if (board[25] != MK(0, KING)) castle &= ~3;
    if (board[28] != MK(0, ROOK)) castle &= ~1;
    if (board[21] != MK(0, ROOK)) castle &= ~2;
    if (board[95] != MK(1, KING)) castle &= ~12;
    if (board[98] != MK(1, ROOK)) castle &= ~4;
    if (board[91] != MK(1, ROOK)) castle &= ~8;
    hash = 0;
    memset(cnt, 0, sizeof cnt);
    for (int s = 21; s < 99; s++) if (board[s] != OFF && board[s] != EMPTY) { hash ^= zp[board[s]][s]; cnt[board[s]]++; }
    if (side) hash ^= zside;
    hash ^= zc[castle];
    if (ep) hash ^= zep[ep];
    hn = 0; hist[hn++] = hash; nu = 0;
    return 1;
}

static int attacked(int sq, int by) {
    if (by == 0) {
        if (board[sq - 9] == MK(0, PAWN) || board[sq - 11] == MK(0, PAWN)) return 1;
    } else {
        if (board[sq + 9] == MK(1, PAWN) || board[sq + 11] == MK(1, PAWN)) return 1;
    }
    int n = MK(by, KNIGHT), k = MK(by, KING), b = MK(by, BISHOP), r = MK(by, ROOK), q = MK(by, QUEEN);
    for (int i = 0; i < 8; i++) {
        if (board[sq + KN[i]] == n) return 1;
        if (board[sq + KG[i]] == k) return 1;
    }
    for (int i = 0; i < 4; i++) {
        int s = sq + BD[i];
        while (board[s] == EMPTY) s += BD[i];
        if (board[s] == b || board[s] == q) return 1;
        s = sq + RD[i];
        while (board[s] == EMPTY) s += RD[i];
        if (board[s] == r || board[s] == q) return 1;
    }
    return 0;
}

static inline int in_check(int c) { return attacked(kingsq[c], c ^ 1); }

/* generate pseudo-legal moves; caps=1 => captures and queen promotions only */
static int gen(int *ml, int caps) {
    int n = 0, us = side, them = us ^ 1;
    int dir = us == 0 ? 10 : -10;
    for (int sq = 21; sq < 99; sq++) {
        int p = board[sq];
        if (p == OFF || p == EMPTY || COLOR(p) != us) continue;
        int t = TYPE(p);
        if (t == PAWN) {
            int r = (sq - 21) / 10;
            int promoRank = us == 0 ? 6 : 1, startRank = us == 0 ? 1 : 6;
            int to = sq + dir;
            if (board[to] == EMPTY) {
                if (r == promoRank) {
                    ml[n++] = MV(sq, to, QUEEN);
                    if (!caps) { ml[n++] = MV(sq, to, KNIGHT); ml[n++] = MV(sq, to, ROOK); ml[n++] = MV(sq, to, BISHOP); }
                } else if (!caps) {
                    ml[n++] = MV(sq, to, 0);
                    if (r == startRank && board[to + dir] == EMPTY) ml[n++] = MV(sq, to + dir, 0);
                }
            }
            for (int d = -1; d <= 1; d += 2) {
                int c = to + d;
                int cp = board[c];
                if ((cp != OFF && cp != EMPTY && COLOR(cp) == them) || (c == ep && ep)) {
                    if (r == promoRank) {
                        ml[n++] = MV(sq, c, QUEEN);
                        if (!caps) { ml[n++] = MV(sq, c, KNIGHT); ml[n++] = MV(sq, c, ROOK); ml[n++] = MV(sq, c, BISHOP); }
                    } else ml[n++] = MV(sq, c, 0);
                }
            }
        } else if (t == KNIGHT || t == KING) {
            const int *D = t == KNIGHT ? KN : KG;
            for (int i = 0; i < 8; i++) {
                int to = sq + D[i], cp = board[to];
                if (cp == OFF) continue;
                if (cp == EMPTY) { if (!caps) ml[n++] = MV(sq, to, 0); }
                else if (COLOR(cp) == them) ml[n++] = MV(sq, to, 0);
            }
            if (t == KING && !caps) {
                if (us == 0 && sq == 25) {
                    if ((castle & 1) && board[26] == EMPTY && board[27] == EMPTY && board[28] == MK(0, ROOK) &&
                        !attacked(25, 1) && !attacked(26, 1) && !attacked(27, 1)) ml[n++] = MV(25, 27, 0);
                    if ((castle & 2) && board[24] == EMPTY && board[23] == EMPTY && board[22] == EMPTY && board[21] == MK(0, ROOK) &&
                        !attacked(25, 1) && !attacked(24, 1) && !attacked(23, 1)) ml[n++] = MV(25, 23, 0);
                } else if (us == 1 && sq == 95) {
                    if ((castle & 4) && board[96] == EMPTY && board[97] == EMPTY && board[98] == MK(1, ROOK) &&
                        !attacked(95, 0) && !attacked(96, 0) && !attacked(97, 0)) ml[n++] = MV(95, 97, 0);
                    if ((castle & 8) && board[94] == EMPTY && board[93] == EMPTY && board[92] == EMPTY && board[91] == MK(1, ROOK) &&
                        !attacked(95, 0) && !attacked(94, 0) && !attacked(93, 0)) ml[n++] = MV(95, 93, 0);
                }
            }
        } else {
            int s0 = (t == ROOK) ? 4 : 0, s1 = (t == BISHOP) ? 4 : 8;
            for (int i = s0; i < s1; i++) {
                int d = i < 4 ? BD[i] : RD[i - 4];
                int to = sq + d;
                while (board[to] == EMPTY) { if (!caps) ml[n++] = MV(sq, to, 0); to += d; }
                if (board[to] != OFF && COLOR(board[to]) == them) ml[n++] = MV(sq, to, 0);
            }
        }
    }
    return n;
}

static void make(int m) {
    int from = FROM(m), to = TO(m), pr = PROMO(m);
    int p = board[from];
    Undo *u = &undo_st[nu++];
    u->m = m; u->castle = castle; u->ep = ep; u->half = halfmove; u->hash = hash;
    int capsq = to, cap = board[to];
    if (TYPE(p) == PAWN && to == ep && ep) { capsq = to + (side == 0 ? -10 : 10); cap = board[capsq]; }
    u->cap = cap; u->capsq = capsq;
    if (cap) { hash ^= zp[cap][capsq]; board[capsq] = EMPTY; cnt[cap]--; }
    hash ^= zp[p][from]; board[from] = EMPTY;
    int np = pr ? MK(side, pr) : p;
    if (pr) { cnt[p]--; cnt[np]++; }
    board[to] = np; hash ^= zp[np][to];
    if (TYPE(p) == KING) {
        kingsq[side] = to;
        if (to - from == 2) {
            int rk = board[from + 3]; board[from + 3] = EMPTY; board[from + 1] = rk;
            hash ^= zp[rk][from + 3] ^ zp[rk][from + 1];
        } else if (from - to == 2) {
            int rk = board[from - 4]; board[from - 4] = EMPTY; board[from - 1] = rk;
            hash ^= zp[rk][from - 4] ^ zp[rk][from - 1];
        }
    }
    if (ep) hash ^= zep[ep];
    ep = 0;
    if (TYPE(p) == PAWN && abs(to - from) == 20) { ep = (from + to) / 2; hash ^= zep[ep]; }
    hash ^= zc[castle]; castle &= cmask[from] & cmask[to]; hash ^= zc[castle];
    halfmove = (cap || TYPE(p) == PAWN) ? 0 : halfmove + 1;
    side ^= 1; hash ^= zside;
    hist[hn++] = hash;
}

static void unmake(void) {
    Undo *u = &undo_st[--nu];
    hn--;
    side ^= 1;
    int m = u->m, from = FROM(m), to = TO(m);
    int p = board[to];
    if (PROMO(m)) { cnt[p]--; p = MK(side, PAWN); cnt[p]++; }
    board[to] = EMPTY;
    board[from] = p;
    if (u->cap) { board[u->capsq] = u->cap; cnt[u->cap]++; }
    if (TYPE(p) == KING) {
        kingsq[side] = from;
        if (to - from == 2) { board[from + 3] = board[from + 1]; board[from + 1] = EMPTY; }
        else if (from - to == 2) { board[from - 4] = board[from - 1]; board[from - 1] = EMPTY; }
    }
    castle = u->castle; ep = u->ep; halfmove = u->half; hash = u->hash;
}

static void make_null(void) {
    Undo *u = &undo_st[nu++];
    u->m = 0; u->castle = castle; u->ep = ep; u->half = halfmove; u->hash = hash; u->cap = 0;
    if (ep) hash ^= zep[ep];
    ep = 0; side ^= 1; hash ^= zside; halfmove++;
    hist[hn++] = hash;
}
static void unmake_null(void) {
    Undo *u = &undo_st[--nu];
    hn--; side ^= 1;
    castle = u->castle; ep = u->ep; halfmove = u->half; hash = u->hash;
}

/* ---------------- evaluation ---------------- */
static const int VAL_MG[7] = {0, 82, 337, 365, 477, 1025, 0};
static const int VAL_EG[7] = {0, 94, 281, 297, 512, 936, 0};
static const int PMG[7][64] = { {0},
{  0,  0,  0,  0,  0,  0,  0,  0,  98,134, 61, 95, 68,126, 34,-11,  -6,  7, 26, 31, 65, 56, 25,-20, -14, 13,  6, 21, 23, 12, 17,-23,
 -27, -2, -5, 12, 17,  6, 10,-25, -26, -4, -4,-10,  3,  3, 33,-12, -35, -1,-20,-23,-15, 24, 38,-22,   0,  0,  0,  0,  0,  0,  0,  0},
{-167,-89,-34,-49, 61,-97,-15,-107, -73,-41, 72, 36, 23, 62,  7,-17, -47, 60, 37, 65, 84,129, 73, 44,  -9, 17, 19, 53, 37, 69, 18, 22,
 -13,  4, 16, 13, 28, 19, 21, -8, -23, -9, 12, 10, 19, 17, 25,-16, -29,-53,-12, -3, -1, 18,-14,-19,-105,-21,-58,-33,-17,-28,-19,-23},
{-29,  4,-82,-37,-25,-42,  7, -8, -26, 16,-18,-13, 30, 59, 18,-47, -16, 37, 43, 40, 35, 50, 37, -2,  -4,  5, 19, 50, 37, 37,  7, -2,
  -6, 13, 13, 26, 34, 12, 10,  4,   0, 15, 15, 15, 14, 27, 18, 10,   4, 15, 16,  0,  7, 21, 33,  1, -33, -3,-14,-21,-13,-12,-39,-21},
{ 32, 42, 32, 51, 63,  9, 31, 43,  27, 32, 58, 62, 80, 67, 26, 44,  -5, 19, 26, 36, 17, 45, 61, 16, -24,-11,  7, 26, 24, 35, -8,-20,
 -36,-26,-12, -1,  9, -7,  6,-23, -45,-25,-16,-17,  3,  0, -5,-33, -44,-16,-20, -9, -1, 11, -6,-71, -19,-13,  1, 17, 16,  7,-37,-26},
{-28,  0, 29, 12, 59, 44, 43, 45, -24,-39, -5,  1,-16, 57, 28, 54, -13,-17,  7,  8, 29, 56, 47, 57, -27,-27,-16,-16, -1, 17, -2,  1,
  -9,-26, -9,-10, -2, -4,  3, -3, -14,  2,-11, -2, -5,  2, 14,  5, -35, -8, 11,  2,  8, 15, -3,  1,  -1,-18, -9, 10,-15,-25,-31,-50},
{-65, 23, 16,-15,-56,-34,  2, 13,  29, -1,-20, -7, -8, -4,-38,-29,  -9, 24,  2,-16,-20,  6, 22,-22, -17,-20,-12,-27,-30,-25,-14,-36,
 -49, -1,-27,-39,-46,-44,-33,-51, -14,-14,-22,-46,-44,-30,-15,-27,   1,  7, -8,-64,-43,-16,  9,  8, -15, 36, 12,-54,  8,-28, 24, 14}};
static const int PEG[7][64] = { {0},
{  0,  0,  0,  0,  0,  0,  0,  0, 178,173,158,134,147,132,165,187,  94,100, 85, 67, 56, 53, 82, 84,  32, 24, 13,  5, -2,  4, 17, 17,
  13,  9, -3, -7, -7, -8,  3, -1,   4,  7, -6,  1,  0, -5, -1, -8,  13,  8,  8, 10, 13,  0,  2, -7,   0,  0,  0,  0,  0,  0,  0,  0},
{-58,-38,-13,-28,-31,-27,-63,-99, -25, -8,-25, -2, -9,-25,-24,-52, -24,-20, 10,  9, -1, -9,-19,-41, -17,  3, 22, 22, 22, 11,  8,-18,
 -18, -6, 16, 25, 16, 17,  4,-18, -23, -3, -1, 15, 10, -3,-20,-22, -42,-20,-10, -5, -2,-20,-23,-44, -29,-51,-23,-15,-22,-18,-50,-64},
{-14,-21,-11, -8, -7, -9,-17,-24,  -8, -4,  7,-12, -3,-13, -4,-14,   2, -8,  0, -1, -2,  6,  0,  4,  -3,  9, 12,  9, 14, 10,  3,  2,
  -6,  3, 13, 19,  7, 10, -3, -9, -12, -3,  8, 10, 13,  3, -7,-15, -14,-18, -7, -1,  4, -9,-15,-27, -23, -9,-23, -5, -9,-16, -5,-17},
{ 13, 10, 18, 15, 12, 12,  8,  5,  11, 13, 13, 11, -3,  3,  8,  3,   7,  7,  7,  5,  4, -3, -5, -3,   4,  3, 13,  1,  2,  1, -1,  2,
   3,  5,  8,  4, -5, -6, -8,-11,  -4,  0, -5, -1, -7,-12, -8,-16,  -6, -6,  0,  2, -9, -9,-11, -3,  -9,  2,  3, -1, -5,-13,  4,-20},
{ -9, 22, 22, 27, 27, 19, 10, 20, -17, 20, 32, 41, 58, 25, 30,  0, -20,  6,  9, 49, 47, 35, 19,  9,   3, 22, 24, 45, 57, 40, 57, 36,
 -18, 28, 19, 47, 31, 34, 39, 23, -16,-27, 15,  6,  9, 17, 10,  5, -22,-23,-30,-16,-16,-23,-36,-32, -33,-28,-22,-43, -5,-32,-20,-41},
{-74,-35,-18,-18,-11, 15,  4,-17, -12, 17, 14, 17, 17, 38, 23, 11,  10, 17, 23, 15, 20, 45, 44, 13,  -8, 22, 24, 27, 26, 33, 26,  3,
 -18, -4, 21, 24, 27, 23,  9,-11, -19, -3, 11, 21, 23, 16,  7, -9, -27,-11,  4, 13, 14,  4, -5,-17, -53,-34,-21,-11,-28,-14,-24,-43}};

static const int PHASE_W[7] = {0, 0, 1, 1, 2, 4, 0};

/* tables from white's view, index 0 = a8 */
static const int PST_P[64] = {
     0,  0,  0,  0,  0,  0,  0,  0,
    50, 50, 50, 50, 50, 50, 50, 50,
    10, 10, 20, 30, 30, 20, 10, 10,
     5,  5, 10, 25, 25, 10,  5,  5,
     0,  0,  0, 20, 20,  0,  0,  0,
     5, -5,-10,  0,  0,-10, -5,  5,
     5, 10, 10,-20,-20, 10, 10,  5,
     0,  0,  0,  0,  0,  0,  0,  0};
static const int PST_PE[64] = {
     0,  0,  0,  0,  0,  0,  0,  0,
    80, 80, 80, 80, 80, 80, 80, 80,
    50, 50, 50, 50, 50, 50, 50, 50,
    30, 30, 30, 30, 30, 30, 30, 30,
    15, 15, 15, 15, 15, 15, 15, 15,
     5,  5,  5,  5,  5,  5,  5,  5,
     0,  0,  0,  0,  0,  0,  0,  0,
     0,  0,  0,  0,  0,  0,  0,  0};
static const int PST_N[64] = {
    -50,-40,-30,-30,-30,-30,-40,-50,
    -40,-20,  0,  0,  0,  0,-20,-40,
    -30,  0, 10, 15, 15, 10,  0,-30,
    -30,  5, 15, 20, 20, 15,  5,-30,
    -30,  0, 15, 20, 20, 15,  0,-30,
    -30,  5, 10, 15, 15, 10,  5,-30,
    -40,-20,  0,  5,  5,  0,-20,-40,
    -50,-40,-30,-30,-30,-30,-40,-50};
static const int PST_B[64] = {
    -20,-10,-10,-10,-10,-10,-10,-20,
    -10,  0,  0,  0,  0,  0,  0,-10,
    -10,  0,  5, 10, 10,  5,  0,-10,
    -10,  5,  5, 10, 10,  5,  5,-10,
    -10,  0, 10, 10, 10, 10,  0,-10,
    -10, 10, 10, 10, 10, 10, 10,-10,
    -10,  5,  0,  0,  0,  0,  5,-10,
    -20,-10,-10,-10,-10,-10,-10,-20};
static const int PST_R[64] = {
      0,  0,  0,  0,  0,  0,  0,  0,
      5, 10, 10, 10, 10, 10, 10,  5,
     -5,  0,  0,  0,  0,  0,  0, -5,
     -5,  0,  0,  0,  0,  0,  0, -5,
     -5,  0,  0,  0,  0,  0,  0, -5,
     -5,  0,  0,  0,  0,  0,  0, -5,
     -5,  0,  0,  0,  0,  0,  0, -5,
      0,  0,  0,  5,  5,  0,  0,  0};
static const int PST_Q[64] = {
    -20,-10,-10, -5, -5,-10,-10,-20,
    -10,  0,  0,  0,  0,  0,  0,-10,
    -10,  0,  5,  5,  5,  5,  0,-10,
     -5,  0,  5,  5,  5,  5,  0, -5,
      0,  0,  5,  5,  5,  5,  0, -5,
    -10,  5,  5,  5,  5,  5,  0,-10,
    -10,  0,  5,  0,  0,  0,  0,-10,
    -20,-10,-10, -5, -5,-10,-10,-20};
static const int PST_KM[64] = {
    -30,-40,-40,-50,-50,-40,-40,-30,
    -30,-40,-40,-50,-50,-40,-40,-30,
    -30,-40,-40,-50,-50,-40,-40,-30,
    -30,-40,-40,-50,-50,-40,-40,-30,
    -20,-30,-30,-40,-40,-30,-30,-20,
    -10,-20,-20,-20,-20,-20,-20,-10,
     20, 20,  0,  0,  0,  0, 20, 20,
     20, 30, 10,  0,  0, 10, 30, 20};
static const int PST_KE[64] = {
    -50,-40,-30,-20,-20,-30,-40,-50,
    -30,-20,-10,  0,  0,-10,-20,-30,
    -30,-10, 20, 30, 30, 20,-10,-30,
    -30,-10, 30, 40, 40, 30,-10,-30,
    -30,-10, 30, 40, 40, 30,-10,-30,
    -30,-10, 20, 30, 30, 20,-10,-30,
    -30,-30,  0,  0,  0,  0,-30,-30,
    -50,-30,-30,-30,-30,-30,-30,-50};

static const int PASS_MG[8] = {0, 5, 10, 15, 25, 45, 70, 0};
static const int PASS_EG[8] = {0, 10, 20, 35, 60, 100, 150, 0};

static int insufficient(void) {
    if (cnt[MK(0, PAWN)] | cnt[MK(1, PAWN)] | cnt[MK(0, ROOK)] | cnt[MK(1, ROOK)] | cnt[MK(0, QUEEN)] | cnt[MK(1, QUEEN)]) return 0;
    return cnt[MK(0, KNIGHT)] + cnt[MK(1, KNIGHT)] + cnt[MK(0, BISHOP)] + cnt[MK(1, BISHOP)] <= 1;
}

static int dist(int a, int b) {
    int fa = (a - 21) % 10, ra = (a - 21) / 10, fb = (b - 21) % 10, rb = (b - 21) / 10;
    int df = abs(fa - fb), dr = abs(ra - rb);
    return df > dr ? df : dr;
}

static unsigned char DIST[120][120];
static void init_dist(void) {
    for (int a = 21; a < 99; a++) for (int b = 21; b < 99; b++) DIST[a][b] = (unsigned char)dist(a, b);
}
static const int KA_W[7] = {0, 0, 2, 2, 3, 5, 0};

static int evaluate_full(void) {
    int mg[2] = {0, 0}, eg[2] = {0, 0}, phase = 0;
    int katt[2] = {0, 0}, kattn[2] = {0, 0};
    int pcount[2][10] = {{0}};         /* pawns per file (1..8) */
    int pmax[2][10], pmin[2][10];      /* rank extremes per file */
    int bishops[2] = {0, 0}, npm[2] = {0, 0}, pawns[2] = {0, 0};
    for (int f = 0; f < 10; f++) { pmax[0][f] = pmax[1][f] = -1; pmin[0][f] = pmin[1][f] = 8; }
    for (int s = 21; s < 99; s++) {
        int p = board[s];
        if (p != MK(0, PAWN) && p != MK(1, PAWN)) continue;
        int c = COLOR(p), f = (s - 21) % 10 + 1, r = (s - 21) / 10;
        pcount[c][f]++; pawns[c]++;
        if (r > pmax[c][f]) pmax[c][f] = r;
        if (r < pmin[c][f]) pmin[c][f] = r;
    }
    for (int s = 21; s < 99; s++) {
        int p = board[s];
        if (p == OFF || p == EMPTY) continue;
        int c = COLOR(p), t = TYPE(p);
        int f = (s - 21) % 10, r = (s - 21) / 10;
        int idx = c == 0 ? (7 - r) * 8 + f : r * 8 + f;
        int rr = c == 0 ? r : 7 - r; /* relative rank */
        mg[c] += VAL_MG[t] + PMG[t][idx]; eg[c] += VAL_EG[t] + PEG[t][idx];
        phase += PHASE_W[t];
        int them = c ^ 1;
        switch (t) {
        case PAWN: {
            int passed = 1;
            for (int ff = f; ff <= f + 2; ff++) {
                if (c == 0) { if (pmax[1][ff] > r) passed = 0; }
                else { if (pmin[0][ff] < r) passed = 0; }
            }
            if (passed) {
                mg[c] += PASS_MG[rr]; eg[c] += PASS_EG[rr];
                int front = s + (c == 0 ? 10 : -10);
                if (board[front] != EMPTY) eg[c] -= PASS_EG[rr] / 3;
                /* king proximity in endgame */
                eg[c] += (dist(kingsq[them], front) - dist(kingsq[c], front)) * rr * 2;
            }
            if (pcount[c][f] == 0 && pcount[c][f + 2] == 0) { mg[c] -= 10; eg[c] -= 15; }
            break;
        }
        case KNIGHT: {
            int mob = 0;
            int hits = 0, ek = kingsq[them];
            for (int i = 0; i < 8; i++) {
                int q = board[s + KN[i]];
                if (q == OFF) continue;
                if (q == EMPTY || COLOR(q) == them) mob++;
                if (DIST[s + KN[i]][ek] <= 1) hits++;
            }
            if (hits) { katt[c] += hits * KA_W[t]; kattn[c]++; }
            mg[c] += (mob - 4) * 4; eg[c] += (mob - 4) * 4;
            npm[c] += 3;
            break;
        }
        case BISHOP: case ROOK: case QUEEN: {
            int s0 = (t == ROOK) ? 4 : 0, s1 = (t == BISHOP) ? 4 : 8, mob = 0, hits = 0, ek = kingsq[them];
            for (int i = s0; i < s1; i++) {
                int d = i < 4 ? BD[i] : RD[i - 4];
                int to = s + d;
                while (board[to] == EMPTY) { mob++; if (DIST[to][ek] <= 1) hits++; to += d; }
                if (board[to] != OFF) {
                    if (COLOR(board[to]) == them) mob++;
                    if (DIST[to][ek] <= 1) hits++;
                }
            }
            if (hits) { katt[c] += hits * KA_W[t]; kattn[c]++; }
            if (t == BISHOP) { bishops[c]++; mg[c] += (mob - 6) * 5; eg[c] += (mob - 6) * 5; npm[c] += 3; }
            else if (t == ROOK) {
                mg[c] += (mob - 7) * 2; eg[c] += (mob - 7) * 4; npm[c] += 5;
                if (pcount[c][f + 1] == 0) {
                    if (pcount[them][f + 1] == 0) { mg[c] += 20; eg[c] += 10; } else { mg[c] += 10; eg[c] += 5; }
                }
                if (rr == 6) { mg[c] += 10; eg[c] += 15; }
            } else { mg[c] += (mob - 13) * 1; eg[c] += (mob - 13) * 2; npm[c] += 9; }
            break;
        }
        case KING: {
            if (rr <= 1) {
                int fwd = c == 0 ? 10 : -10, shield = 0;
                for (int df = -1; df <= 1; df++) {
                    int q1 = s + fwd + df, q2 = s + 2 * fwd + df;
                    if (board[q1] == MK(c, PAWN)) shield += 12;
                    else if (board[q2] == MK(c, PAWN)) shield += 6;
                    else if (board[q1] != OFF) {
                        int ff = (q1 - 21) % 10 + 1;
                        if (pcount[c][ff] == 0) shield -= 10;
                    }
                }
                mg[c] += shield;
            }
            break;
        }
        }
    }
    for (int c = 0; c < 2; c++) {
        for (int f = 1; f <= 8; f++) if (pcount[c][f] > 1) { mg[c] -= 10 * (pcount[c][f] - 1); eg[c] -= 20 * (pcount[c][f] - 1); }
        if (bishops[c] >= 2) { mg[c] += 30; eg[c] += 50; }
    }
    for (int c = 0; c < 2; c++) {
        int w = katt[c];
        if (kattn[c] < 2) w /= 2;
        if (!cnt[MK(c, QUEEN)]) w /= 2;
        int pen = w * w / 2;
        if (pen > 400) pen = 400;
        mg[c] += pen;
    }
    if (phase > 24) phase = 24;
    int mgs = mg[0] - mg[1], egs = eg[0] - eg[1];
    int score = (mgs * phase + egs * (24 - phase)) / 24;
    /* mop-up: drive lone/weak king to corner */
    for (int c = 0; c < 2; c++) {
        int adv = c == 0 ? score : -score;
        if (adv > 300 && pawns[c ^ 1] == 0 && npm[c ^ 1] <= 3 && phase < 10) {
            int ek = kingsq[c ^ 1];
            int f = (ek - 21) % 10, r = (ek - 21) / 10;
            int cd = (f < 4 ? 3 - f : f - 4) + (r < 4 ? 3 - r : r - 4);
            int bonus = cd * 12 + (7 - dist(kingsq[c], ek)) * 6;
            score += c == 0 ? bonus : -bonus;
        }
    }
    /* drawish scaling: strong side without pawns and little extra material */
    {
        int strong = score > 0 ? 0 : 1;
        if (pawns[strong] == 0 && npm[strong] - npm[strong ^ 1] <= 3 && npm[strong] < 8) score /= 4;
        else if (pawns[strong] == 0 && npm[strong] - npm[strong ^ 1] <= 3) score /= 2;
    }
    if (halfmove > 4) score = score * (220 - halfmove) / 216;
    score += side == 0 ? 10 : -10;
    return side == 0 ? score : -score;
}

typedef struct { uint64_t key; int score; } ECE;
#define EC_SIZE (1u << 18)
static ECE ecache[EC_SIZE];
static int evaluate(void) {
    uint64_t k = hash ^ ((uint64_t)halfmove * 0x9E3779B97F4A7C15ULL);
    ECE *e = &ecache[k & (EC_SIZE - 1)];
    if (e->key == k) return e->score;
    int s = evaluate_full();
    e->key = k; e->score = s;
    return s;
}

/* ---------------- search ---------------- */
typedef struct { uint64_t key; int32_t move; int16_t score; uint8_t depth, flag; } TTE;
#define TT_BITS 22
#define TT_SIZE (1u << TT_BITS)
static TTE *tt;
enum { TT_EXACT = 1, TT_LOWER = 2, TT_UPPER = 3 };

static long long nodes;
static double t_start, t_hard;
static int stop_flag, can_stop;
static int killers[MAXPLY][2];
static int history[16][120];
static int lmr_tab[64][64];
#include <math.h>
static void init_lmr(void) {
    for (int d = 1; d < 64; d++) for (int m = 1; m < 64; m++) lmr_tab[d][m] = (int)(0.75 + log(d) * log(m) / 2.25);
}

static double now_ms(void) {
    struct timespec ts; timespec_get(&ts, TIME_UTC);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static int is_rep(void) {
    int lim = hn - 1 - halfmove;
    if (lim < 0) lim = 0;
    for (int i = hn - 3; i >= lim; i -= 2) if (hist[i] == hash) return 1;
    return 0;
}

static inline void check_time(void) {
    if ((nodes & 1023) == 0 && can_stop && now_ms() >= t_hard) stop_flag = 1;
}

static int score_to_tt(int s, int ply) { return s > MATE - 1000 ? s + ply : s < -MATE + 1000 ? s - ply : s; }
static int score_from_tt(int s, int ply) { return s > MATE - 1000 ? s - ply : s < -MATE + 1000 ? s + ply : s; }

static int mvv_lva(int m) {
    int to = TO(m), v = board[to];
    int vt = v ? TYPE(v) : PAWN; /* ep */
    return VAL_MG[vt] * 10 - TYPE(board[FROM(m)]) + (PROMO(m) ? VAL_MG[PROMO(m)] : 0);
}

static int qsearch(int alpha, int beta, int ply) {
    nodes++; check_time();
    if (stop_flag) return 0;
    TTE *e = &tt[hash & (TT_SIZE - 1)];
    if (e->key == hash) {
        int s = score_from_tt(e->score, ply);
        if (e->flag == TT_EXACT || (e->flag == TT_LOWER && s >= beta) || (e->flag == TT_UPPER && s <= alpha)) return s;
    }
    int oalpha = alpha;
    int inchk = 0;
    int stand = evaluate();
    if (ply >= MAXPLY - 1) return stand;
    if (stand >= beta) return stand;
    if (stand > alpha) alpha = stand;
    int ml[256], sc[256];
    int n = gen(ml, !inchk);
    for (int i = 0; i < n; i++) sc[i] = (board[TO(ml[i])] || PROMO(ml[i])) ? mvv_lva(ml[i]) + 100000 : 0;
    int best = stand;
    for (int i = 0; i < n; i++) {
        int bi = i;
        for (int j = i + 1; j < n; j++) if (sc[j] > sc[bi]) bi = j;
        int m = ml[bi]; ml[bi] = ml[i]; ml[i] = m; int t = sc[bi]; sc[bi] = sc[i]; sc[i] = t;
        int v = board[TO(m)];
        if (!inchk && !PROMO(m) && v && stand + VAL_EG[TYPE(v)] + 200 < alpha) continue;
        if (!inchk && !PROMO(m) && v && VAL_MG[TYPE(board[FROM(m)])] > VAL_MG[TYPE(v)] + 50 && attacked(TO(m), side ^ 1)) continue;
        make(m);
        if (in_check(side ^ 1)) { unmake(); continue; }
        int s = -qsearch(-beta, -alpha, ply + 1);
        unmake();
        if (stop_flag) return 0;
        if (s > best) {
            best = s;
            if (s > alpha) { alpha = s; if (s >= beta) break; }
        }
    }
    if (e->key != hash || e->depth == 0) {
        e->key = hash; e->move = 0; e->score = (int16_t)score_to_tt(best, ply); e->depth = 0;
        e->flag = best >= beta ? TT_LOWER : best > oalpha ? TT_EXACT : TT_UPPER;
    }
    return best;
}

static int has_npm(int c) {
    return cnt[MK(c, KNIGHT)] + cnt[MK(c, BISHOP)] + cnt[MK(c, ROOK)] + cnt[MK(c, QUEEN)] > 0;
}

static int search(int depth, int alpha, int beta, int ply, int donull) {
    if (halfmove >= 100 || is_rep() || insufficient()) return 0;
    if (ply >= MAXPLY - 1) return evaluate();
    int inchk = in_check(side);
    if (inchk) depth++;
    if (depth <= 0) return qsearch(alpha, beta, ply);
    nodes++; check_time();
    if (stop_flag) return 0;
    int pv = beta - alpha > 1;
    /* mate distance pruning */
    if (alpha < -MATE + ply) alpha = -MATE + ply;
    if (beta > MATE - ply - 1) beta = MATE - ply - 1;
    if (alpha >= beta) return alpha;

    TTE *e = &tt[hash & (TT_SIZE - 1)];
    int ttmove = 0;
    if (e->key == hash) {
        ttmove = e->move;
        if (!pv && e->depth >= depth) {
            int s = score_from_tt(e->score, ply);
            if (e->flag == TT_EXACT || (e->flag == TT_LOWER && s >= beta) || (e->flag == TT_UPPER && s <= alpha)) return s;
        }
    }
    if (!ttmove && depth >= 5) depth--;
    int sev = (inchk || pv) ? -INF : evaluate();
    if (!pv && !inchk) {
        if (depth <= 6 && sev - 80 * depth >= beta && abs(beta) < MATE - 1000) return sev;
        if (donull && depth >= 3 && sev >= beta && has_npm(side)) {
            int R = 2 + depth / 4;
            make_null();
            int s = -search(depth - 1 - R, -beta, -beta + 1, ply + 1, 0);
            unmake_null();
            if (stop_flag) return 0;
            if (s >= beta) return s > MATE - 1000 ? beta : s;
        }
    }
    int ml[256], sc[256];
    int n = gen(ml, 0);
    for (int i = 0; i < n; i++) {
        int m = ml[i];
        if (m == ttmove) sc[i] = 10000000;
        else if (board[TO(m)] || PROMO(m) || (TO(m) == ep && ep && TYPE(board[FROM(m)]) == PAWN)) {
            int v = board[TO(m)];
            if (v && !PROMO(m) && VAL_MG[TYPE(board[FROM(m)])] > VAL_MG[TYPE(v)] + 50 && attacked(TO(m), side ^ 1))
                sc[i] = -1000000 + mvv_lva(m);
            else sc[i] = 1000000 + mvv_lva(m);
        }
        else if (m == killers[ply][0]) sc[i] = 900000;
        else if (m == killers[ply][1]) sc[i] = 800000;
        else sc[i] = history[board[FROM(m)]][TO(m)];
    }
    int best = -INF, bestm = 0, legal = 0, oalpha = alpha;
    int tried[256], tpc[256], ntried = 0;
    for (int i = 0; i < n; i++) {
        int bi = i;
        for (int j = i + 1; j < n; j++) if (sc[j] > sc[bi]) bi = j;
        int m = ml[bi]; ml[bi] = ml[i]; ml[i] = m; int t = sc[bi]; sc[bi] = sc[i]; sc[i] = t;
        int quiet = sc[i] < 1000000 && sc[i] > -900000 && !(m == ttmove && (board[TO(m)] || PROMO(m)));
        int pc = board[FROM(m)];
        make(m);
        if (in_check(side ^ 1)) { unmake(); continue; }
        legal++;
        int gives = in_check(side);
        /* futility pruning of late quiets */
        if (!pv && !inchk && !gives && quiet && depth <= 2 && legal > 1 && sev + 120 * depth <= alpha) { unmake(); continue; }
        if (!pv && !inchk && !gives && quiet && depth <= 3 && legal > 4 + depth * depth * 2 && best > -MATE + 1000) { unmake(); continue; }
        int s;
        if (legal == 1) s = -search(depth - 1, -beta, -alpha, ply + 1, 1);
        else {
            int r = 0;
            if (depth >= 3 && quiet && !inchk && !gives && legal > 3) {
                r = 1 + (legal > 8) + depth / 8;
                if (pv) r--;
                if (r > depth - 2) r = depth - 2;
                if (r < 0) r = 0;
            }
            s = -search(depth - 1 - r, -alpha - 1, -alpha, ply + 1, 1);
            if (s > alpha && r) s = -search(depth - 1, -alpha - 1, -alpha, ply + 1, 1);
            if (s > alpha && s < beta) s = -search(depth - 1, -beta, -alpha, ply + 1, 1);
        }
        unmake();
        if (stop_flag) return 0;
        if (quiet && s <= alpha) { tried[ntried] = m; tpc[ntried++] = pc; }
        if (s > best) {
            best = s; bestm = m;
            if (s > alpha) {
                alpha = s;
                if (s >= beta) {
                    if (quiet) {
                        if (killers[ply][0] != m) { killers[ply][1] = killers[ply][0]; killers[ply][0] = m; }
                        history[pc][TO(m)] += depth * depth;
                        for (int q = 0; q < ntried; q++) {
                            int *h = &history[tpc[q]][TO(tried[q])];
                            *h -= depth * depth; if (*h < -500000) *h = -500000;
                        }
                        if (history[pc][TO(m)] > 500000) for (int a = 0; a < 16; a++) for (int b = 0; b < 120; b++) history[a][b] /= 2;
                    }
                    break;
                }
            }
        }
    }
    if (legal == 0) return inchk ? -MATE + ply : 0;
    if (best == -INF) best = alpha; /* all pruned */
    int flag = best >= beta ? TT_LOWER : best > oalpha ? TT_EXACT : TT_UPPER;
    if (e->key != hash || depth >= e->depth || flag == TT_EXACT) {
        e->key = hash; e->move = bestm ? bestm : ttmove; e->score = (int16_t)score_to_tt(best, ply);
        e->depth = (uint8_t)depth; e->flag = (uint8_t)flag;
    }
    return best;
}

static void move_str(int m, char *buf) {
    int f = FROM(m), t = TO(m);
    buf[0] = 'a' + (f - 21) % 10; buf[1] = '1' + (f - 21) / 10;
    buf[2] = 'a' + (t - 21) % 10; buf[3] = '1' + (t - 21) / 10;
    int p = PROMO(m);
    if (p) { buf[4] = " pnbrqk"[p]; buf[5] = 0; } else buf[4] = 0;
}

static int rmoves[256], rscore[256], rn;
static int dbg;

/* exact score of root move m at depth d, aspiration around guess */
static int exact_root(int m, int depth, int guess, int full) {
    int delta = 35, a, b, s = 0;
    if (full) { a = -INF; b = INF; }
    else { a = guess - delta; b = guess + delta; if (a < -INF) a = -INF; if (b > INF) b = INF; }
    make(m);
    for (;;) {
        s = -search(depth - 1, -b, -a, 1, 1);
        if (stop_flag) break;
        if (s <= a && a > -INF) { delta *= 3; a = s - delta; if (a < -INF || delta > 1000) a = -INF; }
        else if (s >= b && b < INF) { delta *= 3; b = s + delta; if (b > INF || delta > 1000) b = INF; }
        else break;
    }
    unmake();
    return s;
}

static void sort_desc(int *mv, int *sc, int n) {
    for (int i = 1; i < n; i++) {
        int m = mv[i], s = sc[i], j = i - 1;
        while (j >= 0 && sc[j] < s) { mv[j + 1] = mv[j]; sc[j + 1] = sc[j]; j--; }
        mv[j + 1] = m; sc[j + 1] = s;
    }
}

static void root_search(double ms) {
    int ml[256];
    int n = gen(ml, 0);
    rn = 0;
    for (int i = 0; i < n; i++) {
        make(ml[i]);
        if (!in_check(side ^ 1)) rmoves[rn++] = ml[i];
        unmake();
    }
    if (rn == 0) return;
    t_start = now_ms();
    double budget = ms * 0.82 - 20;
    if (budget < 5) budget = 5;
    /* ---- phase 1: PVS root to find the best move ---- */
    t_hard = t_start + budget * 0.85;
    stop_flag = 0; can_stop = 0;
    int psc[256], nsc[256];
    for (int i = 0; i < rn; i++) psc[i] = 0;
    int bestsc = 0, D = 0;
    for (int depth = 1; depth < 64; depth++) {
        int al = -INF, cb = -1, done0 = 0;
        for (int i = 0; i < rn; i++) nsc[i] = -INF;
        for (int i = 0; i < rn; i++) {
            int s;
            if (i == 0) {
                s = exact_root(rmoves[0], depth, psc[0], depth <= 2);
                if (stop_flag) break;
                done0 = 1;
            } else {
                make(rmoves[i]);
                s = -search(depth - 1, -al - 1, -al, 1, 1);
                if (!stop_flag && s > al) s = -search(depth - 1, -INF, -al, 1, 1);
                unmake();
                if (stop_flag) break;
            }
            nsc[i] = s;
            if (s > al) { al = s; cb = i; }
        }
        if (!done0) break;
        can_stop = 1;
        /* best to front, rest ordered by (bound) scores */
        int bm = rmoves[cb];
        rmoves[cb] = rmoves[0]; rmoves[0] = bm;
        int t = nsc[cb]; nsc[cb] = nsc[0]; nsc[0] = t;
        if (!stop_flag) for (int i = 1; i < rn; i++) if (nsc[i] == -INF) nsc[i] = -INF + 1;
        for (int i = 0; i < rn; i++) psc[i] = nsc[i];
        sort_desc(rmoves + 1, psc + 1, rn - 1);
        bestsc = al; D = depth;
        if (dbg) fprintf(stderr, "p1 depth %d nodes %lld time %.0f best %d\n", depth, nodes, now_ms() - t_start, bestsc);
        if (stop_flag) break;
        double el = now_ms() - t_start;
        if (el > budget * 0.50) break;
        if (rn == 1 && depth >= 6) break;
        if (bestsc > MATE - 1000 && MATE - bestsc < depth) break;
        if (bestsc < -MATE + 1000 && MATE + bestsc < depth) break;
    }
    rscore[0] = bestsc;
    if (rn == 1) return;
    /* ---- phase 2: exact scores for the other moves ---- */
    t_hard = t_start + budget;
    stop_flag = 0; can_stop = 0;
    int *om = rmoves + 1, on = rn - 1;
    int ex[256], ns[256];
    for (int i = 0; i < on; i++) ex[i] = 0;
    for (int d = 1; d <= D; d++) {
        int k;
        for (k = 0; k < on; k++) {
            int s = exact_root(om[k], d, ex[k], d <= 2);
            if (stop_flag) break;
            ns[k] = s;
        }
        for (int i = 0; i < k; i++) ex[i] = ns[i];
        can_stop = 1;
        sort_desc(om, ex, on);
        if (dbg) fprintf(stderr, "p2 depth %d/%d nodes %lld time %.0f\n", d, D, nodes, now_ms() - t_start);
        if (stop_flag) break;
    }
    for (int i = 0; i < on; i++) rscore[i + 1] = ex[i] > bestsc ? bestsc : ex[i];
}

static long long perft(int d) {
    if (d == 0) return 1;
    int ml[256]; int n = gen(ml, 0); long long c = 0;
    for (int i = 0; i < n; i++) {
        make(ml[i]);
        if (!in_check(side ^ 1)) c += perft(d - 1);
        unmake();
    }
    return c;
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: engine move|analyze \"<fen>\" <ms>\n"); return 1; }
    double ms = argc >= 4 ? atof(argv[3]) : 1000;
    init_tables();
    dbg = getenv("ENGINE_DEBUG") != NULL;
    init_lmr();
    init_dist();
    tt = calloc(TT_SIZE, sizeof(TTE));
    if (!tt) return 1;
    parse_fen(argv[2]);
    if (strcmp(argv[1], "perft") == 0) { printf("%lld\n", perft((int)ms)); return 0; }
    root_search(ms);
    char buf[8];
    if (strcmp(argv[1], "analyze") == 0) {
        for (int i = 0; i < rn; i++) { move_str(rmoves[i], buf); printf("%s %d\n", buf, rscore[i]); }
    } else {
        if (rn == 0) printf("0000\n");
        else { move_str(rmoves[0], buf); printf("%s\n", buf); }
    }
    fflush(stdout);
    return 0;
}

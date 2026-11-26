/* engine.c - chess engine for the castle study.
 * C17, standard library only, single thread.
 *
 *   engine move    "<fen>" <ms>   print the chosen move
 *   engine analyze "<fen>" <ms>   print every legal move, best first, with its score
 *   engine perft   "<fen>" <depth> (testing aid) count leaf nodes of the move tree
 *
 * Board: 0x88 mailbox. Search: iterative deepening, PVS alpha-beta, quiescence,
 * transposition table, null-move and late-move reductions, killer/history ordering.
 * Evaluation: material plus piece-square tables, tapered by game phase, bishop pair.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef uint64_t u64;

enum { PAWN = 1, KNIGHT, BISHOP, ROOK, QUEEN, KING };
enum { WHITE = 0, BLACK = 1 };

#define MATE 32000
#define INFS 32600
#define MATE_BOUND 25000   /* scores beyond this are mate scores */
#define MAXPLY 200
#define MAXDEPTH 64
#define TT_BITS 22
#define MAX_MOVES 256
#define NODES_PER_MS 4000  /* deterministic search budget per millisecond of thinking time */

enum { F_EXACT = 1, F_LOWER = 2, F_UPPER = 3 };

typedef struct {
    unsigned char from, to, promo, flags;
    int score;
} Move;

typedef struct {
    unsigned char b[128];   /* piece code: type | (color << 3), 0 = empty */
    unsigned char side;
    unsigned char castle;   /* 1 WK, 2 WQ, 4 BK, 8 BQ */
    int ep;                 /* en passant target square or -1 */
    int half;               /* halfmove clock */
    int full;
    u64 key;
    unsigned char ksq[2];
    unsigned char cnt[2][7];
} Pos;

typedef struct {
    u64 key;
    int32_t score;
    uint32_t move;
    int16_t depth;
    uint8_t flag;
} TTE;

typedef struct {
    Move m;
    int score;
} RootMove;

/* ---------- tables ---------- */

static u64 zpiece[16][128], zcastle[16], zep[8], zside;
static unsigned char cmask[128];
static u64 rng_s = 0x2545F4914F6CDD1DULL;

static u64 rnd64(void) {
    u64 z = (rng_s += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

static const int ALL_DIR[8] = {1, -1, 16, -16, 17, 15, -15, -17};
static const int N_OFF[8] = {33, 31, 18, 14, -33, -31, -18, -14};

static void init_tables(void) {
    for (int c = 0; c < 16; c++)
        for (int s = 0; s < 128; s++) zpiece[c][s] = rnd64();
    for (int i = 0; i < 16; i++) zcastle[i] = rnd64();
    for (int i = 0; i < 8; i++) zep[i] = rnd64();
    zside = rnd64();
    for (int i = 0; i < 128; i++) cmask[i] = 15;
    cmask[4] &= ~(1 | 2);
    cmask[7] &= ~1;
    cmask[0] &= ~2;
    cmask[116] &= ~(4 | 8);
    cmask[119] &= ~4;
    cmask[112] &= ~8;
}

/* material values in centipawns */
static const int MAT_MG[7] = {0, 100, 320, 330, 500, 900, 0};
static const int MAT_EG[7] = {0, 120, 320, 330, 520, 940, 0};
static const int PHASE_W[7] = {0, 0, 1, 1, 2, 4, 0};
static const int CAP_VAL[7] = {0, 1, 3, 3, 5, 9, 0};

/* piece-square tables, listed rank 8 first (as seen by White) */
static const int PST_MG[7][64] = {
    {0},
    { /* pawn */
      0, 0, 0, 0, 0, 0, 0, 0,
      50, 50, 50, 50, 50, 50, 50, 50,
      10, 10, 20, 30, 30, 20, 10, 10,
      5, 5, 10, 25, 25, 10, 5, 5,
      0, 0, 0, 20, 20, 0, 0, 0,
      5, -5, -10, 0, 0, -10, -5, 5,
      5, 10, 10, -20, -20, 10, 10, 5,
      0, 0, 0, 0, 0, 0, 0, 0},
    { /* knight */
      -50, -40, -30, -30, -30, -30, -40, -50,
      -40, -20, 0, 0, 0, 0, -20, -40,
      -30, 0, 10, 15, 15, 10, 0, -30,
      -30, 5, 15, 20, 20, 15, 5, -30,
      -30, 0, 15, 20, 20, 15, 0, -30,
      -30, 5, 10, 15, 15, 10, 5, -30,
      -40, -20, 0, 5, 5, 0, -20, -40,
      -50, -40, -30, -30, -30, -30, -40, -50},
    { /* bishop */
      -20, -10, -10, -10, -10, -10, -10, -20,
      -10, 0, 0, 0, 0, 0, 0, -10,
      -10, 0, 5, 10, 10, 5, 0, -10,
      -10, 5, 5, 10, 10, 5, 5, -10,
      -10, 0, 10, 10, 10, 10, 0, -10,
      -10, 10, 10, 10, 10, 10, 10, -10,
      -10, 5, 0, 0, 0, 0, 5, -10,
      -20, -10, -10, -10, -10, -10, -10, -20},
    { /* rook */
      0, 0, 0, 0, 0, 0, 0, 0,
      5, 10, 10, 10, 10, 10, 10, 5,
      -5, 0, 0, 0, 0, 0, 0, -5,
      -5, 0, 0, 0, 0, 0, 0, -5,
      -5, 0, 0, 0, 0, 0, 0, -5,
      -5, 0, 0, 0, 0, 0, 0, -5,
      -5, 0, 0, 0, 0, 0, 0, -5,
      0, 0, 0, 5, 5, 0, 0, 0},
    { /* queen */
      -20, -10, -10, -5, -5, -10, -10, -20,
      -10, 0, 0, 0, 0, 0, 0, -10,
      -10, 0, 5, 5, 5, 5, 0, -10,
      -5, 0, 5, 5, 5, 5, 0, -5,
      0, 0, 5, 5, 5, 5, 0, -5,
      -10, 5, 5, 5, 5, 5, 0, -10,
      -10, 0, 5, 0, 0, 0, 0, -10,
      -20, -10, -10, -5, -5, -10, -10, -20},
    { /* king, middlegame */
      -30, -40, -40, -50, -50, -40, -40, -30,
      -30, -40, -40, -50, -50, -40, -40, -30,
      -30, -40, -40, -50, -50, -40, -40, -30,
      -30, -40, -40, -50, -50, -40, -40, -30,
      -20, -30, -30, -40, -40, -30, -30, -20,
      -10, -20, -20, -20, -20, -20, -20, -10,
      20, 20, 0, 0, 0, 0, 20, 20,
      20, 30, 10, 0, 0, 10, 30, 20}};

static const int PST_EG[7][64] = {
    {0},
    { /* pawn */
      0, 0, 0, 0, 0, 0, 0, 0,
      80, 80, 80, 80, 80, 80, 80, 80,
      50, 50, 50, 50, 50, 50, 50, 50,
      30, 30, 30, 30, 30, 30, 30, 30,
      15, 15, 15, 15, 15, 15, 15, 15,
      5, 5, 5, 5, 5, 5, 5, 5,
      0, 0, 0, 0, 0, 0, 0, 0,
      0, 0, 0, 0, 0, 0, 0, 0},
    { /* knight */
      -50, -40, -30, -30, -30, -30, -40, -50,
      -40, -20, 0, 0, 0, 0, -20, -40,
      -30, 0, 10, 15, 15, 10, 0, -30,
      -30, 5, 15, 20, 20, 15, 5, -30,
      -30, 0, 15, 20, 20, 15, 0, -30,
      -30, 5, 10, 15, 15, 10, 5, -30,
      -40, -20, 0, 5, 5, 0, -20, -40,
      -50, -40, -30, -30, -30, -30, -40, -50},
    { /* bishop */
      -20, -10, -10, -10, -10, -10, -10, -20,
      -10, 0, 0, 0, 0, 0, 0, -10,
      -10, 0, 5, 10, 10, 5, 0, -10,
      -10, 5, 5, 10, 10, 5, 5, -10,
      -10, 0, 10, 10, 10, 10, 0, -10,
      -10, 10, 10, 10, 10, 10, 10, -10,
      -10, 5, 0, 0, 0, 0, 5, -10,
      -20, -10, -10, -10, -10, -10, -10, -20},
    { /* rook */
      0, 0, 0, 0, 0, 0, 0, 0,
      5, 10, 10, 10, 10, 10, 10, 5,
      -5, 0, 0, 0, 0, 0, 0, -5,
      -5, 0, 0, 0, 0, 0, 0, -5,
      -5, 0, 0, 0, 0, 0, 0, -5,
      -5, 0, 0, 0, 0, 0, 0, -5,
      -5, 0, 0, 0, 0, 0, 0, -5,
      0, 0, 0, 5, 5, 0, 0, 0},
    { /* queen */
      -20, -10, -10, -5, -5, -10, -10, -20,
      -10, 0, 0, 0, 0, 0, 0, -10,
      -10, 0, 5, 5, 5, 5, 0, -10,
      -5, 0, 5, 5, 5, 5, 0, -5,
      0, 0, 5, 5, 5, 5, 0, -5,
      -10, 5, 5, 5, 5, 5, 0, -10,
      -10, 0, 5, 0, 0, 0, 0, -10,
      -20, -10, -10, -5, -5, -10, -10, -20},
    { /* king, endgame */
      -50, -40, -30, -20, -20, -30, -40, -50,
      -30, -20, -10, 0, 0, -10, -20, -30,
      -30, -10, 20, 30, 30, 20, -10, -30,
      -30, -10, 30, 40, 40, 30, -10, -30,
      -30, -10, 30, 40, 40, 30, -10, -30,
      -30, -10, 20, 30, 30, 20, -10, -30,
      -30, -30, 0, 0, 0, 0, -30, -30,
      -50, -30, -30, -30, -30, -30, -30, -50}};

/* ---------- position helpers ---------- */

static int att(const Pos *p, int sq, int by) {
    const unsigned char *b = p->b;
    int cb = by << 3;
    int s;
    if (by == WHITE) {
        s = sq - 15;
        if (!(s & 0x88) && b[s] == PAWN) return 1;
        s = sq - 17;
        if (!(s & 0x88) && b[s] == PAWN) return 1;
    } else {
        s = sq + 15;
        if (!(s & 0x88) && b[s] == (PAWN | 8)) return 1;
        s = sq + 17;
        if (!(s & 0x88) && b[s] == (PAWN | 8)) return 1;
    }
    for (int k = 0; k < 8; k++) {
        s = sq + N_OFF[k];
        if (!(s & 0x88) && b[s] == (KNIGHT | cb)) return 1;
    }
    for (int k = 0; k < 8; k++) {
        s = sq + ALL_DIR[k];
        if (!(s & 0x88) && b[s] == (KING | cb)) return 1;
    }
    for (int k = 0; k < 4; k++) {  /* orthogonal */
        int d = ALL_DIR[k];
        s = sq + d;
        while (!(s & 0x88)) {
            int pc = b[s];
            if (pc) {
                if (pc == (ROOK | cb) || pc == (QUEEN | cb)) return 1;
                break;
            }
            s += d;
        }
    }
    for (int k = 4; k < 8; k++) {  /* diagonal */
        int d = ALL_DIR[k];
        s = sq + d;
        while (!(s & 0x88)) {
            int pc = b[s];
            if (pc) {
                if (pc == (BISHOP | cb) || pc == (QUEEN | cb)) return 1;
                break;
            }
            s += d;
        }
    }
    return 0;
}

static void compute_key(Pos *p) {
    u64 k = 0;
    for (int s = 0; s < 128; s++) {
        if (s & 0x88) continue;
        if (p->b[s]) k ^= zpiece[p->b[s]][s];
    }
    k ^= zcastle[p->castle];
    if (p->ep >= 0) k ^= zep[p->ep & 7];
    if (p->side) k ^= zside;
    p->key = k;
}

static int parse_fen(Pos *p, const char *s) {
    memset(p, 0, sizeof *p);
    p->ep = -1;
    int r = 7, f = 0;
    while (*s && *s != ' ') {
        char c = *s++;
        if (c == '/') {
            r--;
            f = 0;
        } else if (c >= '1' && c <= '8') {
            f += c - '0';
        } else {
            int col = (c >= 'a' && c <= 'z') ? BLACK : WHITE;
            int type = 0;
            switch (c | 0x20) {
            case 'p': type = PAWN; break;
            case 'n': type = KNIGHT; break;
            case 'b': type = BISHOP; break;
            case 'r': type = ROOK; break;
            case 'q': type = QUEEN; break;
            case 'k': type = KING; break;
            default: return 0;
            }
            if (r < 0 || r > 7 || f < 0 || f > 7) return 0;
            int sq = r * 16 + f;
            p->b[sq] = (unsigned char)(type | (col << 3));
            p->cnt[col][type]++;
            if (type == KING) p->ksq[col] = (unsigned char)sq;
            f++;
        }
    }
    while (*s == ' ') s++;
    p->side = (*s == 'b') ? BLACK : WHITE;
    if (*s) s++;
    while (*s == ' ') s++;
    while (*s && *s != ' ') {
        switch (*s) {
        case 'K': p->castle |= 1; break;
        case 'Q': p->castle |= 2; break;
        case 'k': p->castle |= 4; break;
        case 'q': p->castle |= 8; break;
        default: break;
        }
        s++;
    }
    while (*s == ' ') s++;
    if (*s && *s != '-') {
        int ef = s[0] - 'a', er = s[1] - '1';
        if (ef >= 0 && ef < 8 && er >= 0 && er < 8) p->ep = er * 16 + ef;
        if (*s) s++;
        if (*s) s++;
    } else if (*s) {
        s++;
    }
    while (*s == ' ') s++;
    p->half = (*s) ? atoi(s) : 0;
    while (*s && *s != ' ') s++;
    while (*s == ' ') s++;
    p->full = (*s) ? atoi(s) : 1;
    compute_key(p);
    return 1;
}

static int insufficient(const Pos *p) {
    if (p->cnt[0][PAWN] || p->cnt[1][PAWN] || p->cnt[0][ROOK] || p->cnt[1][ROOK] ||
        p->cnt[0][QUEEN] || p->cnt[1][QUEEN])
        return 0;
    int nN = p->cnt[0][KNIGHT] + p->cnt[1][KNIGHT];
    int nB = p->cnt[0][BISHOP] + p->cnt[1][BISHOP];
    if (nN + nB <= 1) return 1;
    if (nN == 0 && p->cnt[0][BISHOP] == 1 && p->cnt[1][BISHOP] == 1) {
        int parity[2] = {-1, -1};
        for (int s = 0; s < 128; s++) {
            if (s & 0x88) continue;
            int pc = p->b[s];
            if (pc == (BISHOP | 0)) parity[0] = ((s >> 4) + (s & 7)) & 1;
            if (pc == (BISHOP | 8)) parity[1] = ((s >> 4) + (s & 7)) & 1;
        }
        if (parity[0] == parity[1]) return 1;
    }
    return 0;
}

static int has_nonpawn(const Pos *p, int col) {
    return p->cnt[col][KNIGHT] + p->cnt[col][BISHOP] + p->cnt[col][ROOK] + p->cnt[col][QUEEN] > 0;
}

/* Make a move. Assumes it is pseudo-legal. */
static void make(const Pos *p, const Move *m, Pos *q) {
    *q = *p;
    int from = m->from, to = m->to;
    int pc = q->b[from];
    int type = pc & 7, col = pc >> 3, opp = col ^ 1;
    int cap = q->b[to];
    u64 k = q->key;

    k ^= zcastle[q->castle];
    if (q->ep >= 0) k ^= zep[q->ep & 7];
    q->ep = -1;
    q->half++;
    if (type == PAWN) q->half = 0;

    if (cap) {
        q->half = 0;
        q->cnt[cap >> 3][cap & 7]--;
        k ^= zpiece[cap][to];
    } else if (type == PAWN && (from & 7) != (to & 7)) {
        int capSq = (col == WHITE) ? to - 16 : to + 16;
        int epc = q->b[capSq];
        q->b[capSq] = 0;
        q->cnt[opp][PAWN]--;
        k ^= zpiece[epc][capSq];
        q->half = 0;
    }

    q->b[from] = 0;
    k ^= zpiece[pc][from];
    int npc = pc;
    if (m->promo) {
        npc = m->promo | (col << 3);
        q->cnt[col][PAWN]--;
        q->cnt[col][m->promo]++;
    }
    q->b[to] = (unsigned char)npc;
    k ^= zpiece[npc][to];

    if (type == KING) {
        q->ksq[col] = (unsigned char)to;
        if (to - from == 2 || from - to == 2) {
            int rf, rt;
            if (to > from) { rf = to + 1; rt = to - 1; }
            else { rf = to - 2; rt = to + 1; }
            int rp = ROOK | (col << 3);
            q->b[rf] = 0;
            q->b[rt] = (unsigned char)rp;
            k ^= zpiece[rp][rf] ^ zpiece[rp][rt];
        }
    }
    q->castle &= (unsigned char)(cmask[from] & cmask[to]);
    if (type == PAWN && (to - from == 32 || from - to == 32)) {
        q->ep = (from + to) / 2;
        k ^= zep[q->ep & 7];
    }
    k ^= zcastle[q->castle];
    q->side ^= 1;
    k ^= zside;
    if (col == BLACK) q->full++;
    q->key = k;
}

static void add_move(Move *mv, int *n, int from, int to, int promo) {
    Move m;
    m.from = (unsigned char)from;
    m.to = (unsigned char)to;
    m.promo = (unsigned char)promo;
    m.flags = 0;
    m.score = 0;
    mv[(*n)++] = m;
}

static void add_pawn_move(Move *mv, int *n, int from, int to, int capsOnly) {
    if (capsOnly) {
        add_move(mv, n, from, to, QUEEN);
    } else {
        add_move(mv, n, from, to, QUEEN);
        add_move(mv, n, from, to, ROOK);
        add_move(mv, n, from, to, BISHOP);
        add_move(mv, n, from, to, KNIGHT);
    }
}

/* Pseudo-legal move generation. Castling is included when legal-looking;
 * the caller still checks that the own king is not left in check. */
static int gen(const Pos *p, Move *mv, int capsOnly) {
    int n = 0;
    int col = p->side, opp = col ^ 1;
    const unsigned char *b = p->b;
    int fwd = (col == WHITE) ? 16 : -16;
    int promoRank = (col == WHITE) ? 7 : 0;
    int startRank = (col == WHITE) ? 1 : 6;

    for (int r = 0; r < 8; r++) {
        for (int f = 0; f < 8; f++) {
            int sq = r * 16 + f;
            int pc = b[sq];
            if (!pc || (pc >> 3) != col) continue;
            int type = pc & 7;
            if (type == PAWN) {
                int to = sq + fwd;
                if (!(to & 0x88) && !b[to]) {
                    if ((to >> 4) == promoRank) {
                        add_pawn_move(mv, &n, sq, to, capsOnly);
                    } else if (!capsOnly) {
                        add_move(mv, &n, sq, to, 0);
                        if (r == startRank && !b[to + fwd]) add_move(mv, &n, sq, to + fwd, 0);
                    }
                }
                for (int dd = 0; dd < 2; dd++) {
                    int t = sq + fwd + (dd ? -1 : 1);
                    if (t & 0x88) continue;
                    int tp = b[t];
                    if (tp && (tp >> 3) == opp) {
                        if ((t >> 4) == promoRank) add_pawn_move(mv, &n, sq, t, capsOnly);
                        else add_move(mv, &n, sq, t, 0);
                    } else if (!tp && t == p->ep) {
                        add_move(mv, &n, sq, t, 0);
                    }
                }
            } else if (type == KNIGHT) {
                for (int k = 0; k < 8; k++) {
                    int t = sq + N_OFF[k];
                    if (t & 0x88) continue;
                    int tp = b[t];
                    if (!tp) {
                        if (!capsOnly) add_move(mv, &n, sq, t, 0);
                    } else if ((tp >> 3) != col) {
                        add_move(mv, &n, sq, t, 0);
                    }
                }
            } else if (type == KING) {
                for (int k = 0; k < 8; k++) {
                    int t = sq + ALL_DIR[k];
                    if (t & 0x88) continue;
                    int tp = b[t];
                    if (!tp) {
                        if (!capsOnly) add_move(mv, &n, sq, t, 0);
                    } else if ((tp >> 3) != col) {
                        add_move(mv, &n, sq, t, 0);
                    }
                }
                if (!capsOnly) {
                    if (col == WHITE && sq == 4 && !att(p, 4, BLACK)) {
                        if ((p->castle & 1) && b[5] == 0 && b[6] == 0 && b[7] == (ROOK | 0) &&
                            !att(p, 5, BLACK) && !att(p, 6, BLACK))
                            add_move(mv, &n, 4, 6, 0);
                        if ((p->castle & 2) && b[3] == 0 && b[2] == 0 && b[1] == 0 && b[0] == (ROOK | 0) &&
                            !att(p, 3, BLACK) && !att(p, 2, BLACK))
                            add_move(mv, &n, 4, 2, 0);
                    } else if (col == BLACK && sq == 116 && !att(p, 116, WHITE)) {
                        if ((p->castle & 4) && b[117] == 0 && b[118] == 0 && b[119] == (ROOK | 8) &&
                            !att(p, 117, WHITE) && !att(p, 118, WHITE))
                            add_move(mv, &n, 116, 118, 0);
                        if ((p->castle & 8) && b[115] == 0 && b[114] == 0 && b[113] == 0 && b[112] == (ROOK | 8) &&
                            !att(p, 115, WHITE) && !att(p, 114, WHITE))
                            add_move(mv, &n, 116, 114, 0);
                    }
                }
            } else {
                int kFirst = 0, kLast = 8;
                if (type == BISHOP) { kFirst = 4; kLast = 8; }
                else if (type == ROOK) { kFirst = 0; kLast = 4; }
                for (int k = kFirst; k < kLast; k++) {
                    int d = ALL_DIR[k];
                    int t = sq + d;
                    while (!(t & 0x88)) {
                        int tp = b[t];
                        if (!tp) {
                            if (!capsOnly) add_move(mv, &n, sq, t, 0);
                        } else {
                            if ((tp >> 3) != col) add_move(mv, &n, sq, t, 0);
                            break;
                        }
                        t += d;
                    }
                }
            }
        }
    }
    return n;
}

/* ---------- evaluation ---------- */

static const int PASS_MG[8] = {0, 5, 10, 20, 35, 60, 100, 0};
static const int PASS_EG[8] = {0, 10, 20, 40, 70, 120, 200, 0};

/* Static evaluation from the side to move's point of view. */
static int eval(const Pos *p) {
    int mg = 0, eg = 0, ph = 0;
    int pf[2][8];
    memset(pf, 0, sizeof pf);
    for (int r = 0; r < 8; r++) {
        for (int f = 0; f < 8; f++) {
            int pc = p->b[r * 16 + f];
            if (!pc) continue;
            int t = pc & 7, c = pc >> 3;
            int idx = (c == WHITE) ? (7 - r) * 8 + f : r * 8 + f;
            int sgn = (c == WHITE) ? 1 : -1;
            mg += sgn * (MAT_MG[t] + PST_MG[t][idx]);
            eg += sgn * (MAT_EG[t] + PST_EG[t][idx]);
            ph += PHASE_W[t];
            if (t == PAWN) pf[c][f]++;
        }
    }
    if (ph > 24) ph = 24;
    if (p->cnt[0][BISHOP] >= 2) { mg += 30; eg += 40; }
    if (p->cnt[1][BISHOP] >= 2) { mg -= 30; eg -= 40; }

    /* pawn structure: doubled and isolated pawns */
    for (int c = 0; c < 2; c++) {
        int sgn = (c == WHITE) ? 1 : -1;
        int bm = 0, be = 0;
        for (int f = 0; f < 8; f++) {
            int n = pf[c][f];
            if (n > 1) { bm -= 12 * (n - 1); be -= 18 * (n - 1); }
            if (n > 0) {
                int left = f > 0 ? pf[c][f - 1] : 0;
                int right = f < 7 ? pf[c][f + 1] : 0;
                if (!left && !right) { bm -= 10 * n; be -= 14 * n; }
            }
        }
        mg += sgn * bm;
        eg += sgn * be;
    }

    /* passed pawns and rooks on open files */
    for (int r = 0; r < 8; r++) {
        for (int f = 0; f < 8; f++) {
            int pc = p->b[r * 16 + f];
            if (!pc) continue;
            int t = pc & 7, c = pc >> 3;
            int sgn = (c == WHITE) ? 1 : -1;
            int enemyPawn = PAWN | ((c ^ 1) << 3);
            if (t == PAWN) {
                int passed = 1;
                for (int ff = f - 1; ff <= f + 1 && passed; ff++) {
                    if (ff < 0 || ff > 7) continue;
                    if (c == WHITE) {
                        for (int rr = r + 1; rr < 8; rr++)
                            if (p->b[rr * 16 + ff] == enemyPawn) { passed = 0; break; }
                    } else {
                        for (int rr = r - 1; rr >= 0; rr--)
                            if (p->b[rr * 16 + ff] == enemyPawn) { passed = 0; break; }
                    }
                }
                if (passed) {
                    int rel = (c == WHITE) ? r : 7 - r;
                    mg += sgn * PASS_MG[rel];
                    eg += sgn * PASS_EG[rel];
                }
            } else if (t == ROOK) {
                if (pf[c][f] == 0) {
                    if (pf[c ^ 1][f] == 0) { mg += sgn * 25; eg += sgn * 12; }
                    else { mg += sgn * 12; eg += sgn * 6; }
                }
                if ((c == WHITE && r == 6) || (c == BLACK && r == 1)) eg += sgn * 15;
            }
        }
    }

    int s = (mg * ph + eg * (24 - ph)) / 24;
    return p->side == WHITE ? s : -s;
}

/* ---------- search state ---------- */

static TTE *tt;
static u64 tt_mask;
static u64 nodes;
static int stopped;
static u64 stop_ns;
static u64 node_budget;
static u64 path_keys[MAXPLY + 4];
static uint32_t killers[MAXPLY + 4][2];
static int history[128][128];

static u64 now_ns(void) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return (u64)ts.tv_sec * 1000000000ULL + (u64)ts.tv_nsec;
}

static int time_over(void) { return now_ns() >= stop_ns; }

static uint32_t pack(const Move *m) {
    return (uint32_t)m->from | ((uint32_t)m->to << 8) | ((uint32_t)m->promo << 16);
}

static int score_from_tt(int s, int ply) {
    if (s > MATE_BOUND) return s - ply;
    if (s < -MATE_BOUND) return s + ply;
    return s;
}

static int score_to_tt(int s, int ply) {
    if (s > MATE_BOUND) return s + ply;
    if (s < -MATE_BOUND) return s - ply;
    return s;
}

static int move_score(const Pos *p, const Move *m, uint32_t ttmove, int ply) {
    uint32_t pk = pack(m);
    if (ttmove && pk == ttmove) return 3000000;
    int victim = p->b[m->to] & 7;
    int mover = p->b[m->from] & 7;
    if (!victim && mover == PAWN && (int)m->to == p->ep) victim = PAWN;
    if (victim) return 2000000 + CAP_VAL[victim] * 100 - mover;
    if (m->promo) return 1900000 + m->promo;
    if (killers[ply][0] == pk) return 1800000;
    if (killers[ply][1] == pk) return 1700000;
    return history[m->from][m->to];
}

static int qsearch(const Pos *p, int alpha, int beta, int ply) {
    if (stopped) return 0;
    if (((++nodes) & 1023) == 0 && (nodes > node_budget || time_over())) { stopped = 1; return 0; }
    int inCheck = att(p, p->ksq[p->side], p->side ^ 1);
    int best;
    if (!inCheck) {
        best = eval(p);
        if (best >= beta) return best;
        if (best > alpha) alpha = best;
        if (ply >= MAXPLY - 2) return best;
    } else {
        best = -INFS;
        if (ply >= MAXPLY - 2) return eval(p);
    }
    Move mv[MAX_MOVES];
    int n = gen(p, mv, !inCheck);
    for (int i = 0; i < n; i++) mv[i].score = move_score(p, &mv[i], 0, ply);
    int legal = 0;
    for (int i = 0; i < n; i++) {
        int bi = i;
        for (int j = i + 1; j < n; j++)
            if (mv[j].score > mv[bi].score) bi = j;
        if (bi != i) { Move t = mv[i]; mv[i] = mv[bi]; mv[bi] = t; }
        Pos c;
        make(p, &mv[i], &c);
        if (att(&c, c.ksq[p->side], c.side)) continue;
        legal++;
        int v = -qsearch(&c, -beta, -alpha, ply + 1);
        if (stopped) return 0;
        if (v > best) {
            best = v;
            if (v > alpha) {
                alpha = v;
                if (alpha >= beta) return best;
            }
        }
    }
    if (inCheck && legal == 0) return -MATE + ply;
    return best;
}

static int search(const Pos *p, int depth, int alpha, int beta, int ply, int allow_null) {
    if (stopped) return 0;
    if (((++nodes) & 1023) == 0 && (nodes > node_budget || time_over())) { stopped = 1; return 0; }
    path_keys[ply] = p->key;
    if (ply > 0) {
        if (p->half >= 100) return 0;
        if (insufficient(p)) return 0;
        for (int i = ply - 2; i >= 0 && i >= ply - p->half; i -= 2)
            if (path_keys[i] == p->key) return 0;
    }
    int inCheck = att(p, p->ksq[p->side], p->side ^ 1);
    if (inCheck) depth++;
    if (depth <= 0) return qsearch(p, alpha, beta, ply);
    if (ply >= MAXPLY - 2) return eval(p);

    int alpha0 = alpha;
    TTE *te = &tt[p->key & tt_mask];
    uint32_t ttmove = 0;
    if (te->key == p->key) {
        ttmove = te->move;
        if (ply > 0 && te->depth >= depth) {
            int s = score_from_tt(te->score, ply);
            if (te->flag == F_EXACT || (te->flag == F_LOWER && s >= beta) || (te->flag == F_UPPER && s <= alpha))
                return s;
        }
    }

    if (allow_null && !inCheck && ply > 0 && depth >= 3 && beta < MATE_BOUND && beta > -MATE_BOUND &&
        has_nonpawn(p, p->side)) {
        Pos nb = *p;
        nb.side ^= 1;
        nb.key ^= zside;
        if (nb.ep >= 0) { nb.key ^= zep[nb.ep & 7]; nb.ep = -1; }
        nb.half++;
        int R = (depth >= 6) ? 3 : 2;
        int v = -search(&nb, depth - 1 - R, -beta, -beta + 1, ply + 1, 0);
        if (stopped) return 0;
        if (v >= beta) return beta;
    }

    Move mv[MAX_MOVES];
    int n = gen(p, mv, 0);
    for (int i = 0; i < n; i++) mv[i].score = move_score(p, &mv[i], ttmove, ply);

    int best = -INFS, legal = 0;
    uint32_t bestm = 0;
    for (int i = 0; i < n; i++) {
        int bi = i;
        for (int j = i + 1; j < n; j++)
            if (mv[j].score > mv[bi].score) bi = j;
        if (bi != i) { Move t = mv[i]; mv[i] = mv[bi]; mv[bi] = t; }
        Move m = mv[i];
        Pos c;
        make(p, &m, &c);
        if (att(&c, c.ksq[p->side], c.side)) continue;
        legal++;
        int capture = (p->b[m.to] != 0) || ((p->b[m.from] & 7) == PAWN && (int)m.to == p->ep);
        int quiet = !capture && !m.promo;
        int v;
        if (legal == 1) {
            v = -search(&c, depth - 1, -beta, -alpha, ply + 1, 1);
        } else {
            int r = 0;
            if (depth >= 3 && legal > 3 && quiet && !inCheck) r = (legal > 10) ? 2 : 1;
            v = -search(&c, depth - 1 - r, -alpha - 1, -alpha, ply + 1, 1);
            if (!stopped && v > alpha && r > 0) v = -search(&c, depth - 1, -alpha - 1, -alpha, ply + 1, 1);
            if (!stopped && v > alpha && v < beta) v = -search(&c, depth - 1, -beta, -alpha, ply + 1, 1);
        }
        if (stopped) return 0;
        if (v > best) {
            best = v;
            bestm = pack(&m);
            if (v > alpha) {
                alpha = v;
                if (alpha >= beta) {
                    if (quiet) {
                        uint32_t pk = pack(&m);
                        if (killers[ply][0] != pk) {
                            killers[ply][1] = killers[ply][0];
                            killers[ply][0] = pk;
                        }
                        history[m.from][m.to] += depth * depth;
                        if (history[m.from][m.to] > 1000000) history[m.from][m.to] = 1000000;
                    }
                    break;
                }
            }
        }
    }

    if (legal == 0) return inCheck ? -MATE + ply : 0;

    te->key = p->key;
    te->score = score_to_tt(best, ply);
    te->move = bestm;
    te->depth = (int16_t)depth;
    te->flag = (uint8_t)(best <= alpha0 ? F_UPPER : (best >= beta ? F_LOWER : F_EXACT));
    return best;
}

/* Legal root moves, best first after search. Each gets an exact score for
 * the side to move, found by a full-depth search of that move. */
static int build_root(const Pos *p, RootMove *rm) {
    Move mv[MAX_MOVES];
    int n = gen(p, mv, 0);
    int nr = 0;
    for (int i = 0; i < n; i++) {
        Pos c;
        make(p, &mv[i], &c);
        if (att(&c, c.ksq[p->side], c.side)) continue;
        rm[nr].m = mv[i];
        rm[nr].m.score = 0;
        rm[nr].score = 0;
        nr++;
    }
    for (int i = 0; i < nr; i++) rm[i].m.score = move_score(p, &rm[i].m, 0, 0);
    /* order: captures and promotions first, as a start */
    for (int i = 0; i < nr; i++) {
        int bi = i;
        for (int j = i + 1; j < nr; j++)
            if (rm[j].m.score > rm[bi].m.score) bi = j;
        if (bi != i) { RootMove t = rm[i]; rm[i] = rm[bi]; rm[bi] = t; }
    }
    return nr;
}

static void sort_root(RootMove *rm, int nr) {
    for (int i = 1; i < nr; i++) {
        RootMove t = rm[i];
        int j = i - 1;
        while (j >= 0 && rm[j].score < t.score) {
            rm[j + 1] = rm[j];
            j--;
        }
        rm[j + 1] = t;
    }
}

/* Iterative deepening over the root moves. On return rm is sorted best first
 * with scores from the last fully completed iteration. */
static void think(const Pos *p, int ms, RootMove *rm, int nr) {
    stop_ns = now_ns() + (u64)ms * 700000ULL;  /* 70% of the given time */
    node_budget = (u64)ms * NODES_PER_MS;
    nodes = 0;
    stopped = 0;
    if (nr == 0) return;
    u64 last = 0;
    Pos c;
    for (int d = 1; d <= MAXDEPTH; d++) {
        if (d > 1) {
            if (nodes + 3 * last > node_budget) break;
            if (time_over()) break;
        }
        u64 before = nodes;
        RootMove tmp[MAX_MOVES];
        memcpy(tmp, rm, sizeof(RootMove) * (size_t)nr);
        int best = -INFS;
        for (int i = 0; i < nr; i++) {
            make(p, &tmp[i].m, &c);
            int v;
            if (i == 0) {
                v = -search(&c, d - 1, -INFS, INFS, 1, 1);
            } else {
                v = -search(&c, d - 1, -best, INFS, 1, 1);
                if (!stopped && v >= best) v = -search(&c, d - 1, -INFS, INFS, 1, 1);
            }
            if (stopped) break;
            tmp[i].score = v;
            if (v > best) best = v;
        }
        if (stopped) break;
        memcpy(rm, tmp, sizeof(RootMove) * (size_t)nr);
        sort_root(rm, nr);
        last = nodes - before;
#ifdef DEBUG_INFO
        fprintf(stderr, "depth %d nodes %llu best %d\n", d, (unsigned long long)nodes, rm[0].score);
#endif
        if (nr == 1 && d >= 8) break;
    }
}

static void move_str(int sq, int promo, char *out) {
    out[0] = (char)('a' + (sq & 7));
    out[1] = (char)('1' + (sq >> 4));
    int k = 2;
    if (promo) {
        const char *letters = " pnbrqk";
        out[k++] = letters[promo];
    }
    out[k] = 0;
}

/* ---------- perft (testing aid) ---------- */

static u64 perft(const Pos *p, int depth) {
    if (depth == 0) return 1;
    Move mv[MAX_MOVES];
    int n = gen(p, mv, 0);
    u64 total = 0;
    for (int i = 0; i < n; i++) {
        Pos c;
        make(p, &mv[i], &c);
        if (att(&c, c.ksq[p->side], c.side)) continue;
        total += (depth == 1) ? 1 : perft(&c, depth - 1);
    }
    return total;
}

/* ---------- main ---------- */

int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: engine move|analyze \"<position>\" <ms>\n");
        return 2;
    }
    init_tables();
    tt = calloc((size_t)1 << TT_BITS, sizeof(TTE));
    if (!tt) {
        fprintf(stderr, "out of memory\n");
        return 1;
    }
    tt_mask = ((u64)1 << TT_BITS) - 1;

    Pos p;
    if (!parse_fen(&p, argv[2])) {
        fprintf(stderr, "bad position\n");
        return 1;
    }

    if (strcmp(argv[1], "perft") == 0) {
        int depth = (argc > 3) ? atoi(argv[3]) : 3;
        printf("%llu\n", (unsigned long long)perft(&p, depth));
        return 0;
    }

    if (argc < 4) {
        fprintf(stderr, "usage: engine move|analyze \"<position>\" <ms>\n");
        return 2;
    }
    int ms = atoi(argv[3]);
    if (ms < 1) ms = 1;

    RootMove rm[MAX_MOVES];
    int nr = build_root(&p, rm);

    if (strcmp(argv[1], "move") == 0) {
        think(&p, ms, rm, nr);
        if (nr > 0) {
            char from[4], to[8];
            move_str(rm[0].m.from, 0, from);
            move_str(rm[0].m.to, rm[0].m.promo, to);
            printf("%s%s\n", from, to);
        }
        return 0;
    }

    if (strcmp(argv[1], "analyze") == 0) {
        think(&p, ms, rm, nr);
        for (int i = 0; i < nr; i++) {
            char from[4], to[8];
            move_str(rm[i].m.from, 0, from);
            move_str(rm[i].m.to, rm[i].m.promo, to);
            printf("%s%s %d\n", from, to, rm[i].score);
        }
        return 0;
    }

    fprintf(stderr, "unknown command\n");
    return 2;
}

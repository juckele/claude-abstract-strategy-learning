/*
 * engine.c - chess engine for the castle study.
 *
 *   engine move    "<fen>" <ms>   print the chosen move
 *   engine analyze "<fen>" <ms>   print every legal move, best first, with its score
 *   engine legal   "<fen>"        (debug) print the legal moves, no search
 *
 * Board: 0x88 mailbox, copy-make. Search: iterative deepening, negamax with
 * alpha-beta, quiescence, transposition table, null-move pruning, killer and
 * history ordering. Analysis gives every root move an exact full-window score.
 */
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef uint64_t u64;

enum { PAWN = 1, KNIGHT, BISHOP, ROOK, QUEEN, KING };
#define WHITE 0
#define BLACK 1

#define MATE 32000
#define MATE_BOUND 31000
#define INF 1000000
#define MAXPLY 256
#define MAXDEPTH 64

#define TT_BITS 20
#ifndef NODES_PER_MS
#define NODES_PER_MS 800
#endif
#define F_EXACT 1
#define F_LOWER 2
#define F_UPPER 3

typedef struct {
    signed char b[128]; /* +type white, -type black, 0 empty */
    int side, castle, ep, half, full;
    int ksq[2];
    u64 key;
} Pos;

typedef struct {
    int from, to, promo, score;
} Move;

typedef struct {
    u64 key;
    int move, score;
    signed char depth;
    unsigned char flag;
} TTE;

typedef struct {
    Move m;
    int score;
} Root;

/* ---------- tables ---------- */

static u64 zpc[13][128], zside, zcas[16], zep[8];
static int cmask[128];
static const int KN_OFF[8] = {33, 31, 18, 14, -14, -18, -31, -33};
static const int KG_OFF[8] = {17, 16, 15, 1, -1, -15, -16, -17};
static const int RK_DIR[4] = {16, -16, 1, -1};
static const int BP_DIR[4] = {17, 15, -15, -17};
static const int VAL[7] = {0, 100, 320, 330, 500, 900, 0};
static const int PHASE[7] = {0, 0, 1, 1, 2, 4, 0};

static const int PST[7][64] = {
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
      20, 30, 10, 0, 0, 10, 30, 20},
};

static const int KING_END[64] = {
    -50, -40, -30, -20, -20, -30, -40, -50,
    -30, -20, -10, 0, 0, -10, -20, -30,
    -30, -10, 20, 30, 30, 20, -10, -30,
    -30, -10, 30, 40, 40, 30, -10, -30,
    -30, -10, 30, 40, 40, 30, -10, -30,
    -30, -10, 20, 30, 30, 20, -10, -30,
    -30, -30, 0, 0, 0, 0, -30, -30,
    -50, -30, -30, -30, -30, -30, -30, -50};

/* ---------- globals for search ---------- */

static TTE *tt;
static u64 ttmask;
static long long nodes, node_limit;
static int stopped, allow_stop;
static double deadline;
static int killers[MAXPLY][2];
static int hist[2][128][128];
static Root roots[256];
static int nroots, done_depth;

static u64 splitmix(u64 *s) {
    u64 z = (*s += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

static void init_tables(void) {
    u64 seed = 0x1234567890ABCDEFULL;
    for (int i = 0; i < 13; i++)
        for (int s = 0; s < 128; s++) zpc[i][s] = splitmix(&seed);
    zside = splitmix(&seed);
    for (int i = 0; i < 16; i++) zcas[i] = splitmix(&seed);
    for (int i = 0; i < 8; i++) zep[i] = splitmix(&seed);
    for (int s = 0; s < 128; s++) cmask[s] = 15;
    cmask[0x00] = ~2 & 15;
    cmask[0x07] = ~1 & 15;
    cmask[0x04] = ~3 & 15;
    cmask[0x70] = ~8 & 15;
    cmask[0x77] = ~4 & 15;
    cmask[0x74] = ~12 & 15;
}

static double now_ms(void) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static u64 full_key(const Pos *p) {
    u64 k = 0;
    for (int s = 0; s < 128; s++) {
        if (s & 0x88) continue;
        if (p->b[s]) k ^= zpc[p->b[s] + 6][s];
    }
    k ^= zcas[p->castle];
    if (p->ep >= 0) k ^= zep[p->ep & 7];
    if (p->side == BLACK) k ^= zside;
    return k;
}

/* ---------- FEN ---------- */

static int parse_fen(Pos *p, const char *s) {
    memset(p, 0, sizeof *p);
    p->ep = -1;
    p->ksq[0] = p->ksq[1] = 0;
    int r = 7, f = 0;
    const char *c = s;
    while (*c && *c != ' ') {
        char ch = *c++;
        if (ch == '/') {
            r--;
            f = 0;
        } else if (ch >= '1' && ch <= '8') {
            f += ch - '0';
        } else {
            int col = isupper((unsigned char)ch) ? WHITE : BLACK;
            int t = 0;
            switch (tolower((unsigned char)ch)) {
            case 'p': t = PAWN; break;
            case 'n': t = KNIGHT; break;
            case 'b': t = BISHOP; break;
            case 'r': t = ROOK; break;
            case 'q': t = QUEEN; break;
            case 'k': t = KING; break;
            default: return 0;
            }
            if (r >= 0 && r < 8 && f >= 0 && f < 8) {
                int sq = r * 16 + f;
                p->b[sq] = (signed char)(col == WHITE ? t : -t);
                if (t == KING) p->ksq[col] = sq;
            }
            f++;
        }
    }
    while (*c == ' ') c++;
    p->side = (*c == 'b') ? BLACK : WHITE;
    if (*c) c++;
    while (*c == ' ') c++;
    while (*c && *c != ' ') {
        switch (*c) {
        case 'K': p->castle |= 1; break;
        case 'Q': p->castle |= 2; break;
        case 'k': p->castle |= 4; break;
        case 'q': p->castle |= 8; break;
        default: break;
        }
        c++;
    }
    while (*c == ' ') c++;
    if (*c == '-') {
        p->ep = -1;
        c++;
    } else if (*c && c[1]) {
        int file = c[0] - 'a', rank = c[1] - '1';
        if (file >= 0 && file < 8 && rank >= 0 && rank < 8) p->ep = rank * 16 + file;
        c += 2;
    }
    while (*c == ' ') c++;
    p->half = 0;
    while (*c >= '0' && *c <= '9') p->half = p->half * 10 + (*c++ - '0');
    while (*c == ' ') c++;
    p->full = 0;
    while (*c >= '0' && *c <= '9') p->full = p->full * 10 + (*c++ - '0');
    if (p->full < 1) p->full = 1;
    p->key = full_key(p);
    return 1;
}

/* ---------- attacks and moves ---------- */

/* Is square sq attacked by side 'by'? */
static int attacked(const Pos *p, int sq, int by) {
    int sg = (by == WHITE) ? 1 : -1;
    int pd = (sg == 1) ? -16 : 16;
    for (int d = -1; d <= 1; d += 2) {
        int s = sq + pd + d;
        if (!(s & 0x88) && p->b[s] == sg * PAWN) return 1;
    }
    for (int i = 0; i < 8; i++) {
        int s = sq + KN_OFF[i];
        if (!(s & 0x88) && p->b[s] == sg * KNIGHT) return 1;
    }
    for (int i = 0; i < 8; i++) {
        int s = sq + KG_OFF[i];
        if (!(s & 0x88) && p->b[s] == sg * KING) return 1;
    }
    for (int i = 0; i < 4; i++) {
        int d = RK_DIR[i];
        int s = sq + d;
        while (!(s & 0x88)) {
            int pc = p->b[s];
            if (pc) {
                if (pc == sg * ROOK || pc == sg * QUEEN) return 1;
                break;
            }
            s += d;
        }
    }
    for (int i = 0; i < 4; i++) {
        int d = BP_DIR[i];
        int s = sq + d;
        while (!(s & 0x88)) {
            int pc = p->b[s];
            if (pc) {
                if (pc == sg * BISHOP || pc == sg * QUEEN) return 1;
                break;
            }
            s += d;
        }
    }
    return 0;
}

static int pack(const Move *m) { return m->from | (m->to << 8) | (m->promo << 16); }

#define ADD(f, t, pr)                                  \
    do {                                               \
        mv[n].from = (f);                              \
        mv[n].to = (t);                                \
        mv[n].promo = (pr);                            \
        mv[n].score = 0;                               \
        n++;                                           \
    } while (0)

/* Pseudo-legal moves. caponly: captures and promotions only. */
static int gen(const Pos *p, Move *mv, int caponly) {
    int n = 0, us = p->side, sg = (us == WHITE) ? 1 : -1, opp = 1 - us;
    for (int sq = 0; sq < 128; sq++) {
        if (sq & 0x88) continue;
        int pc = p->b[sq];
        if (pc == 0 || (pc > 0) != (us == WHITE)) continue;
        int t = abs(pc);
        if (t == PAWN) {
            int dir = sg * 16, r = sq >> 4;
            int promoR = (us == WHITE) ? 7 : 0, startR = (us == WHITE) ? 1 : 6;
            int one = sq + dir;
            if (!(one & 0x88) && p->b[one] == 0) {
                if ((one >> 4) == promoR) {
                    ADD(sq, one, QUEEN);
                    ADD(sq, one, ROOK);
                    ADD(sq, one, BISHOP);
                    ADD(sq, one, KNIGHT);
                } else if (!caponly) {
                    ADD(sq, one, 0);
                    if (r == startR) {
                        int two = one + dir;
                        if (p->b[two] == 0) ADD(sq, two, 0);
                    }
                }
            }
            for (int d = -1; d <= 1; d += 2) {
                int to = sq + dir + d;
                if (to & 0x88) continue;
                int tp = p->b[to];
                if (tp != 0 && tp * sg < 0) {
                    if ((to >> 4) == promoR) {
                        ADD(sq, to, QUEEN);
                        ADD(sq, to, ROOK);
                        ADD(sq, to, BISHOP);
                        ADD(sq, to, KNIGHT);
                    } else {
                        ADD(sq, to, 0);
                    }
                } else if (tp == 0 && to == p->ep) {
                    ADD(sq, to, 0);
                }
            }
        } else if (t == KNIGHT) {
            for (int i = 0; i < 8; i++) {
                int to = sq + KN_OFF[i];
                if (to & 0x88) continue;
                int tp = p->b[to];
                if (tp * sg > 0) continue;
                if (caponly && tp == 0) continue;
                ADD(sq, to, 0);
            }
        } else if (t == KING) {
            for (int i = 0; i < 8; i++) {
                int to = sq + KG_OFF[i];
                if (to & 0x88) continue;
                int tp = p->b[to];
                if (tp * sg > 0) continue;
                if (caponly && tp == 0) continue;
                ADD(sq, to, 0);
            }
            if (!caponly) {
                if (us == WHITE && sq == 0x04 && !attacked(p, 0x04, opp)) {
                    if ((p->castle & 1) && p->b[0x05] == 0 && p->b[0x06] == 0 &&
                        p->b[0x07] == ROOK && !attacked(p, 0x05, opp) && !attacked(p, 0x06, opp))
                        ADD(0x04, 0x06, 0);
                    if ((p->castle & 2) && p->b[0x01] == 0 && p->b[0x02] == 0 && p->b[0x03] == 0 &&
                        p->b[0x00] == ROOK && !attacked(p, 0x03, opp) && !attacked(p, 0x02, opp))
                        ADD(0x04, 0x02, 0);
                }
                if (us == BLACK && sq == 0x74 && !attacked(p, 0x74, opp)) {
                    if ((p->castle & 4) && p->b[0x75] == 0 && p->b[0x76] == 0 &&
                        p->b[0x77] == -ROOK && !attacked(p, 0x75, opp) && !attacked(p, 0x76, opp))
                        ADD(0x74, 0x76, 0);
                    if ((p->castle & 8) && p->b[0x71] == 0 && p->b[0x72] == 0 && p->b[0x73] == 0 &&
                        p->b[0x70] == -ROOK && !attacked(p, 0x73, opp) && !attacked(p, 0x72, opp))
                        ADD(0x74, 0x72, 0);
                }
            }
        } else {
            int lastd = (t == QUEEN) ? 8 : 4; /* bishop and rook: 4 directions; queen: 8 */
            for (int k = 0; k < lastd; k++) {
                int d;
                if (t == BISHOP) d = BP_DIR[k];
                else if (t == ROOK) d = RK_DIR[k];
                else d = (k < 4) ? RK_DIR[k] : BP_DIR[k - 4];
                int to = sq + d;
                while (!(to & 0x88)) {
                    int tp = p->b[to];
                    if (tp == 0) {
                        if (!caponly) ADD(sq, to, 0);
                    } else {
                        if (tp * sg < 0) ADD(sq, to, 0);
                        break;
                    }
                    to += d;
                }
            }
        }
    }
    return n;
}

/* Copy-make: apply m to c. */
static void make(Pos *c, const Move *m) {
    int from = m->from, to = m->to, us = c->side, sg = (us == WHITE) ? 1 : -1;
    int pc = c->b[from], type = abs(pc), cap = c->b[to];
    if (c->ep >= 0) c->key ^= zep[c->ep & 7];
    c->ep = -1;
    int epcap = (type == PAWN && cap == 0 && (to & 7) != (from & 7));
    if (epcap) {
        int es = to - sg * 16;
        c->key ^= zpc[c->b[es] + 6][es];
        c->b[es] = 0;
    }
    if (cap) c->key ^= zpc[cap + 6][to];
    c->key ^= zpc[pc + 6][from];
    c->b[from] = 0;
    int np = m->promo ? sg * m->promo : pc;
    c->b[to] = (signed char)np;
    c->key ^= zpc[np + 6][to];
    if (type == KING) {
        c->ksq[us] = to;
        if (abs(to - from) == 2) {
            int rf, rt;
            if (to == 0x06) { rf = 0x07; rt = 0x05; }
            else if (to == 0x02) { rf = 0x00; rt = 0x03; }
            else if (to == 0x76) { rf = 0x77; rt = 0x75; }
            else { rf = 0x70; rt = 0x73; }
            int rp = c->b[rf];
            c->key ^= zpc[rp + 6][rf];
            c->b[rf] = 0;
            c->b[rt] = (signed char)rp;
            c->key ^= zpc[rp + 6][rt];
        }
    }
    c->key ^= zcas[c->castle];
    c->castle &= cmask[from] & cmask[to];
    c->key ^= zcas[c->castle];
    if (type == PAWN && abs(to - from) == 32) {
        c->ep = (from + to) / 2;
        c->key ^= zep[c->ep & 7];
    }
    if (type == PAWN || cap || epcap) c->half = 0;
    else c->half++;
    if (us == BLACK) c->full++;
    c->side = 1 - us;
    c->key ^= zside;
}

static void make_null(Pos *c) {
    if (c->ep >= 0) c->key ^= zep[c->ep & 7];
    c->ep = -1;
    c->side ^= 1;
    c->key ^= zside;
    c->half++;
}

static int is_capture(const Pos *p, const Move *m) {
    return p->b[m->to] != 0 || (abs(p->b[m->from]) == PAWN && (m->from & 7) != (m->to & 7));
}

static int legal_move(const Pos *p, const Move *m) {
    Pos c = *p;
    make(&c, m);
    return !attacked(&c, c.ksq[p->side], 1 - p->side);
}

/* ---------- evaluation ---------- */

static const int PASSED_MG[8] = {0, 0, 5, 10, 20, 35, 60, 0};   /* by rank from own side */
static const int PASSED_EG[8] = {0, 0, 10, 20, 40, 70, 110, 0};

static int evaluate(const Pos *p) {
    int mg = 0, eg = 0, ph = 0;
    int pawns_f[2][8];       /* pawns per file: [0] white, [1] black */
    int bishops[2] = {0, 0};
    memset(pawns_f, 0, sizeof pawns_f);
    for (int sq = 0; sq < 128; sq++) {
        if (sq & 0x88) continue;
        int pc = p->b[sq];
        if (!pc) continue;
        int t = abs(pc), r = sq >> 4, f = sq & 7;
        int c = (pc > 0) ? 0 : 1;
        int idx = (pc > 0) ? (7 - r) * 8 + f : r * 8 + f;
        int s = (pc > 0) ? 1 : -1;
        mg += s * (VAL[t] + PST[t][idx]);
        eg += s * (VAL[t] + ((t == KING) ? KING_END[idx] : PST[t][idx]));
        ph += PHASE[t];
        if (t == PAWN) pawns_f[c][f]++;
        else if (t == BISHOP) bishops[c]++;
    }
    for (int sq = 0; sq < 128; sq++) {
        if (sq & 0x88) continue;
        int pc = p->b[sq];
        if (!pc) continue;
        int t = abs(pc), r = sq >> 4, f = sq & 7;
        int c = (pc > 0) ? 0 : 1;
        int s = (pc > 0) ? 1 : -1;
        int bm = 0, be = 0;
        if (t == PAWN) {
            if (pawns_f[c][f] > 1) { bm -= 10; be -= 20; }
            if ((f == 0 || !pawns_f[c][f - 1]) && (f == 7 || !pawns_f[c][f + 1])) { bm -= 10; be -= 15; }
            int passed = 1;
            int r0 = (c == 0) ? r + 1 : 0, r1 = (c == 0) ? 7 : r - 1;
            int enemy = (c == 0) ? -PAWN : PAWN;
            for (int rr = r0; rr <= r1 && passed; rr++)
                for (int ff = f - 1; ff <= f + 1; ff++) {
                    if (ff < 0 || ff > 7) continue;
                    if (p->b[rr * 16 + ff] == enemy) { passed = 0; break; }
                }
            if (passed) {
                int rel = (c == 0) ? r : 7 - r;
                bm += PASSED_MG[rel];
                be += PASSED_EG[rel];
            }
        } else if (t == BISHOP) {
            if (bishops[c] >= 2) { bm += 30; be += 50; }
        } else if (t == ROOK) {
            if (pawns_f[c][f] == 0) {
                if (pawns_f[1 - c][f] == 0) { bm += 20; be += 10; }
                else { bm += 10; be += 5; }
            }
        } else if (t == KING) {
            /* pawn shield: own pawns one or two ranks in front of the king, on adjacent files */
            int dir = (c == 0) ? 16 : -16, own = (c == 0) ? PAWN : -PAWN;
            for (int ff = f - 1; ff <= f + 1; ff++) {
                if (ff < 0 || ff > 7) continue;
                int s1 = sq + dir + (ff - f), s2 = sq + 2 * dir + (ff - f);
                if (!(s1 & 0x88) && p->b[s1] == own) bm += 12;
                else if (!(s2 & 0x88) && p->b[s2] == own) bm += 6;
            }
        }
        mg += s * bm;
        eg += s * be;
    }
    if (ph > 24) ph = 24;
    int sc = (mg * ph + eg * (24 - ph)) / 24;
    return (p->side == WHITE) ? sc : -sc;
}

/* Dead positions: K v K, K+minor v K, K+B v K+B with bishops on one colour. */
static int insufficient(const Pos *p) {
    int minors = 0, knights = 0, light = 0, dark = 0;
    for (int sq = 0; sq < 128; sq++) {
        if (sq & 0x88) continue;
        int pc = p->b[sq];
        if (!pc) continue;
        int t = abs(pc);
        if (t == PAWN || t == ROOK || t == QUEEN) return 0;
        if (t == KNIGHT) { knights++; minors++; }
        if (t == BISHOP) {
            minors++;
            if (((sq >> 4) + (sq & 7)) & 1) light++;
            else dark++;
        }
    }
    if (minors <= 1) return 1;
    if (knights == 0 && (light == 0 || dark == 0)) return 1;
    return 0;
}

static int has_nonpawn(const Pos *p, int us) {
    for (int sq = 0; sq < 128; sq++) {
        if (sq & 0x88) continue;
        int pc = p->b[sq];
        if (!pc || (pc > 0) != (us == WHITE)) continue;
        int t = abs(pc);
        if (t != PAWN && t != KING) return 1;
    }
    return 0;
}

/* ---------- search ---------- */

static void score_moves(const Pos *p, Move *mv, int n, int ttm, int ply) {
    for (int i = 0; i < n; i++) {
        Move *m = &mv[i];
        int pk = pack(m);
        int victim = abs(p->b[m->to]);
        int att = abs(p->b[m->from]);
        if (ttm && pk == ttm) m->score = 3000000;
        else if (m->promo) m->score = 2000000 + m->promo;
        else if (victim || (att == PAWN && (m->from & 7) != (m->to & 7))) {
            if (!victim) victim = PAWN;
            m->score = 1000000 + victim * 16 - att;
        } else if (ply < MAXPLY && killers[ply][0] == pk) m->score = 900000;
        else if (ply < MAXPLY && killers[ply][1] == pk) m->score = 890000;
        else m->score = hist[p->side][m->from][m->to];
    }
}

static void pick(Move *mv, int n, int i) {
    int best = i;
    for (int j = i + 1; j < n; j++)
        if (mv[j].score > mv[best].score) best = j;
    if (best != i) {
        Move t = mv[i];
        mv[i] = mv[best];
        mv[best] = t;
    }
}

static int qsearch(const Pos *p, int alpha, int beta, int ply) {
    nodes++;
    if ((nodes & 1023) == 0 && allow_stop && (now_ms() > deadline || (node_limit && nodes > node_limit))) stopped = 1;
    if (stopped) return 0;
    int stand = evaluate(p);
    if (stand >= beta) return stand;
    if (stand > alpha) alpha = stand;
    int best = stand;
    Move mv[256];
    int n = gen(p, mv, 1);
    score_moves(p, mv, n, 0, ply);
    for (int i = 0; i < n; i++) {
        pick(mv, n, i);
        Pos c = *p;
        make(&c, &mv[i]);
        if (attacked(&c, c.ksq[p->side], 1 - p->side)) continue;
        int s = -qsearch(&c, -beta, -alpha, ply + 1);
        if (stopped) return 0;
        if (s > best) {
            best = s;
            if (s > alpha) {
                alpha = s;
                if (s >= beta) break;
            }
        }
    }
    return best;
}

static int negamax(const Pos *p, int depth, int ply, int alpha, int beta, int allow_null) {
    nodes++;
    if ((nodes & 1023) == 0 && allow_stop && (now_ms() > deadline || (node_limit && nodes > node_limit))) stopped = 1;
    if (stopped) return 0;
    if (ply > 0 && (p->half >= 100 || insufficient(p))) return 0;

    int us = p->side;
    int in_check = attacked(p, p->ksq[us], 1 - us);
    if (in_check) depth++;
    if (depth <= 0) return qsearch(p, alpha, beta, ply);

    int orig_alpha = alpha;
    int ttm = 0;
    TTE *e = &tt[p->key & ttmask];
    if (e->flag && e->key == p->key) {
        ttm = e->move;
        if (ply > 0 && e->depth >= depth) {
            int s = e->score;
            if (s > MATE_BOUND) s -= ply;
            else if (s < -MATE_BOUND) s += ply;
            if (e->flag == F_EXACT) return s;
            if (e->flag == F_LOWER && s >= beta) return s;
            if (e->flag == F_UPPER && s <= alpha) return s;
        }
    }

    if (!in_check && allow_null && depth >= 3 && ply > 0 && beta < MATE_BOUND &&
        has_nonpawn(p, us) && evaluate(p) >= beta) {
        Pos c = *p;
        make_null(&c);
        int R = 2 + depth / 4;
        int s = -negamax(&c, depth - 1 - R, ply + 1, -beta, -beta + 1, 0);
        if (stopped) return 0;
        if (s >= beta) return beta;
    }

    Move mv[256];
    int n = gen(p, mv, 0);
    score_moves(p, mv, n, ttm, ply);
    int best = -INF, bestm = 0, legal = 0;
    for (int i = 0; i < n; i++) {
        pick(mv, n, i);
        Move *m = &mv[i];
        Pos c = *p;
        make(&c, m);
        if (attacked(&c, c.ksq[us], 1 - us)) continue;
        legal++;
        int s;
        if (depth >= 3 && i >= 3 && !in_check && !is_capture(p, m) && !m->promo) {
            /* late move reduction: a null-window search first, full search only if it beats alpha */
            int red = (i >= 6) ? 2 : 1;
            s = -negamax(&c, depth - 1 - red, ply + 1, -alpha - 1, -alpha, 1);
            if (!stopped && s > alpha) s = -negamax(&c, depth - 1, ply + 1, -beta, -alpha, 1);
        } else {
            s = -negamax(&c, depth - 1, ply + 1, -beta, -alpha, 1);
        }
        if (stopped) return 0;
        if (s > best) {
            best = s;
            bestm = pack(m);
            if (s > alpha) {
                alpha = s;
                if (s >= beta) {
                    if (!is_capture(p, m) && !m->promo) {
                        if (ply < MAXPLY) {
                            if (killers[ply][0] != bestm) {
                                killers[ply][1] = killers[ply][0];
                                killers[ply][0] = bestm;
                            }
                        }
                        int *h = &hist[us][m->from][m->to];
                        *h += depth * depth;
                        if (*h > 400000) *h = 400000;
                    }
                    break;
                }
            }
        }
    }
    if (legal == 0) return in_check ? -(MATE - ply) : 0;

    int flag = (best <= orig_alpha) ? F_UPPER : (best >= beta) ? F_LOWER : F_EXACT;
    int ts = best;
    if (ts > MATE_BOUND) ts += ply;
    else if (ts < -MATE_BOUND) ts -= ply;
    e = &tt[p->key & ttmask];
    e->key = p->key;
    e->move = bestm;
    e->score = ts;
    e->depth = (signed char)depth;
    e->flag = (unsigned char)flag;
    return best;
}

/* ---------- root ---------- */

static void sort_roots(void) {
    for (int i = 1; i < nroots; i++) {
        Root t = roots[i];
        int j = i - 1;
        while (j >= 0 && roots[j].score < t.score) {
            roots[j + 1] = roots[j];
            j--;
        }
        roots[j + 1] = t;
    }
}

/* Search every legal root move with an exact (full-window) score, deepening
 * while time allows. Leaves roots[] sorted best first. */
static void analyze(const Pos *p, double budget) {
    double start = now_ms();
    deadline = start + budget;
    nodes = 0;
    Move mv[256];
    int n = gen(p, mv, 0);
    nroots = 0;
    for (int i = 0; i < n; i++) {
        if (legal_move(p, &mv[i])) {
            roots[nroots].m = mv[i];
            roots[nroots].score = 0;
            nroots++;
        }
    }
    if (nroots == 0) return;
    stopped = 0;
    done_depth = 0;
    for (int depth = 1; depth <= MAXDEPTH; depth++) {
        allow_stop = (depth >= 2);
        int scores[256];
        int ok = 1;
        for (int i = 0; i < nroots; i++) {
            Pos c = *p;
            make(&c, &roots[i].m);
            int s = -negamax(&c, depth - 1, 1, -INF, INF, 1);
            if (stopped) {
                ok = 0;
                break;
            }
            scores[i] = s;
        }
        if (!ok) break;
        for (int i = 0; i < nroots; i++) roots[i].score = scores[i];
        sort_roots();
        done_depth = depth;
    }
}

static void move_str(const Move *m, char *out) {
    out[0] = (char)('a' + (m->from & 7));
    out[1] = (char)('1' + (m->from >> 4));
    out[2] = (char)('a' + (m->to & 7));
    out[3] = (char)('1' + (m->to >> 4));
    int k = 4;
    if (m->promo) out[k++] = "xxnbrq"[m->promo];
    out[k] = 0;
}

static void usage(void) {
    fprintf(stderr, "usage: engine move|analyze \"<fen>\" <ms>\n");
}

int main(int argc, char **argv) {
    if (argc < 3) {
        usage();
        return 2;
    }
    const char *cmd = argv[1];
    Pos p;
    if (!parse_fen(&p, argv[2])) {
        fprintf(stderr, "bad position\n");
        return 2;
    }
    init_tables();
    if (strcmp(cmd, "legal") == 0) {
        Move mv[256];
        int n = gen(&p, mv, 0);
        char buf[8];
        for (int i = 0; i < n; i++) {
            if (!legal_move(&p, &mv[i])) continue;
            move_str(&mv[i], buf);
            printf("%s\n", buf);
        }
        return 0;
    }
    if (argc < 4 || (strcmp(cmd, "move") != 0 && strcmp(cmd, "analyze") != 0 && strcmp(cmd, "bench") != 0)) {
        usage();
        return 2;
    }
    double ms = atof(argv[3]);
    if (ms <= 0) ms = 100;
    double budget = ms * 0.8 - 20.0;
    if (budget < 10.0) budget = 10.0;

    tt = calloc((size_t)1 << TT_BITS, sizeof(TTE));
    if (!tt) {
        fprintf(stderr, "out of memory\n");
        return 1;
    }
    ttmask = ((u64)1 << TT_BITS) - 1;

    node_limit = (long long)(ms * NODES_PER_MS);
    analyze(&p, budget);
    char buf[8];
    if (strcmp(cmd, "bench") == 0) {
        printf("depth %d nodes %lld\n", done_depth, nodes);
        free(tt);
        return 0;
    }
    if (strcmp(cmd, "move") == 0) {
        if (nroots > 0) {
            move_str(&roots[0].m, buf);
            printf("%s\n", buf);
        }
    } else {
        for (int i = 0; i < nroots; i++) {
            move_str(&roots[i].m, buf);
            printf("%s %d\n", buf, roots[i].score);
        }
    }
    free(tt);
    return 0;
}

/*
 * engine.c - chess engine for the castle study.
 * C17, standard library only, single thread.
 *
 *   ./engine move    "<fen>" <ms>   print the best move
 *   ./engine analyze "<fen>" <ms>   print every legal move with its score, best first
 *   ./engine legal   "<fen>"        print the legal moves (debugging aid, no search)
 *
 * Board: 0x88 mailbox. Search: iterative deepening, negamax with principal
 * variation search, quiescence search, transposition table, killer and history
 * ordering. Evaluation: material plus piece-square tables, tapered by phase.
 */
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define INF 32000
#define MATE 31000
#define MAXPLY 128
#define TT_BITS 22
#define TT_SIZE ((size_t)1 << TT_BITS)

enum { PAWN = 1, KNIGHT, BISHOP, ROOK, QUEEN, KING };
enum { WHITE = 0, BLACK = 1 };
enum { TT_EXACT = 1, TT_LOWER = 2, TT_UPPER = 3 };

/* Piece codes: color * 8 + type. White: 1..6, black: 9..14. */
#define WP 1
#define WN 2
#define WB 3
#define WR 4
#define WQ 5
#define WK 6
#define BP 9
#define BN 10
#define BB 11
#define BR 12
#define BQ 13
#define BK 14

typedef struct {
    uint8_t sq[128];
    int stm;
    int castle; /* 1 WK, 2 WQ, 4 BK, 8 BQ */
    int ep;     /* 0x88 square or -1 */
    int half;   /* halfmove clock */
    int ksq[2];
    uint64_t key;
} Pos;

typedef struct {
    uint64_t key;
    int32_t move;
    int16_t score;
    int8_t depth;
    uint8_t flag;
} TTE;

typedef struct {
    int move;
    int score;
} Root;

static const int VAL[7] = {0, 100, 320, 330, 500, 900, 0};
static const int PHASE_W[7] = {0, 0, 1, 1, 2, 4, 0};
static const int NOFF[8] = {31, 33, 14, 18, -31, -33, -14, -18};
static const int KOFF[8] = {1, -1, 16, -16, 15, -15, 17, -17};
static const int RDIR[4] = {16, -16, 1, -1};
static const int BDIR[4] = {15, -15, 17, -17};

/* Piece-square tables, row 0 is rank 8 (as seen by white). */
static const int PST_PAWN[64] = {
    0, 0, 0, 0, 0, 0, 0, 0,
    50, 50, 50, 50, 50, 50, 50, 50,
    10, 10, 20, 30, 30, 20, 10, 10,
    5, 5, 10, 25, 25, 10, 5, 5,
    0, 0, 0, 20, 20, 0, 0, 0,
    5, -5, -10, 0, 0, -10, -5, 5,
    5, 10, 10, -20, -20, 10, 10, 5,
    0, 0, 0, 0, 0, 0, 0, 0};
static const int PST_KNIGHT[64] = {
    -50, -40, -30, -30, -30, -30, -40, -50,
    -40, -20, 0, 0, 0, 0, -20, -40,
    -30, 0, 10, 15, 15, 10, 0, -30,
    -30, 5, 15, 20, 20, 15, 5, -30,
    -30, 0, 15, 20, 20, 15, 0, -30,
    -30, 5, 10, 15, 15, 10, 5, -30,
    -40, -20, 0, 5, 5, 0, -20, -40,
    -50, -40, -30, -30, -30, -30, -40, -50};
static const int PST_BISHOP[64] = {
    -20, -10, -10, -10, -10, -10, -10, -20,
    -10, 0, 0, 0, 0, 0, 0, -10,
    -10, 0, 5, 10, 10, 5, 0, -10,
    -10, 5, 5, 10, 10, 5, 5, -10,
    -10, 0, 10, 10, 10, 10, 0, -10,
    -10, 10, 10, 10, 10, 10, 10, -10,
    -10, 5, 0, 0, 0, 0, 5, -10,
    -20, -10, -10, -10, -10, -10, -10, -20};
static const int PST_ROOK[64] = {
    0, 0, 0, 0, 0, 0, 0, 0,
    5, 10, 10, 10, 10, 10, 10, 5,
    -5, 0, 0, 0, 0, 0, 0, -5,
    -5, 0, 0, 0, 0, 0, 0, -5,
    -5, 0, 0, 0, 0, 0, 0, -5,
    -5, 0, 0, 0, 0, 0, 0, -5,
    -5, 0, 0, 0, 0, 0, 0, -5,
    0, 0, 0, 5, 5, 0, 0, 0};
static const int PST_QUEEN[64] = {
    -20, -10, -10, -5, -5, -10, -10, -20,
    -10, 0, 0, 0, 0, 0, 0, -10,
    -10, 0, 5, 5, 5, 5, 0, -10,
    -5, 0, 5, 5, 5, 5, 0, -5,
    0, 0, 5, 5, 5, 5, 0, -5,
    -10, 5, 5, 5, 5, 5, 0, -10,
    -10, 0, 5, 0, 0, 0, 0, -10,
    -20, -10, -10, -5, -5, -10, -10, -20};
static const int PST_KING_MG[64] = {
    -30, -40, -40, -50, -50, -40, -40, -30,
    -30, -40, -40, -50, -50, -40, -40, -30,
    -30, -40, -40, -50, -50, -40, -40, -30,
    -30, -40, -40, -50, -50, -40, -40, -30,
    -20, -30, -30, -40, -40, -30, -30, -20,
    -10, -20, -20, -20, -20, -20, -20, -10,
    20, 20, 0, 0, 0, 0, 20, 20,
    20, 30, 10, 0, 0, 10, 30, 20};
static const int PST_KING_EG[64] = {
    -50, -40, -30, -20, -20, -30, -40, -50,
    -30, -20, -10, 0, 0, -10, -20, -30,
    -30, -10, 20, 30, 30, 20, -10, -30,
    -30, -10, 30, 40, 40, 30, -10, -30,
    -30, -10, 30, 40, 40, 30, -10, -30,
    -30, -10, 20, 30, 30, 20, -10, -30,
    -30, -30, 0, 0, 0, 0, -30, -30,
    -50, -30, -30, -30, -30, -30, -30, -50};

static const int *PST[7] = {NULL, PST_PAWN, PST_KNIGHT, PST_BISHOP, PST_ROOK, PST_QUEEN, NULL};

/* Search state */
static uint64_t Zp[16][128], Zcas[16], Zep[8], Zside;
static int cmask[128];
static TTE *tt;
static int hist[2][128][128];
static int killer[MAXPLY][2];
static int stopflag;
static int allow_stop;
static unsigned long long nodes;
static double hard_deadline;

static double now_ms(void) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
}

static void check_time(void) {
    if (allow_stop && now_ms() > hard_deadline) stopflag = 1;
}

static uint64_t rng_state = 0x2545F4914F6CDD1DULL;
static uint64_t rnd64(void) {
    uint64_t z = (rng_state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

static void init_tables(void) {
    for (int p = 1; p < 16; p++) {
        if ((p & 7) == 0 || (p & 7) > 6 || (p >> 3) > 1) continue;
        for (int s = 0; s < 128; s++)
            if (!(s & 0x88)) Zp[p][s] = rnd64();
    }
    for (int i = 0; i < 16; i++) Zcas[i] = rnd64();
    for (int i = 0; i < 8; i++) Zep[i] = rnd64();
    Zside = rnd64();
    for (int s = 0; s < 128; s++) cmask[s] = 15;
    cmask[0] = 13;    /* a1 */
    cmask[4] = 12;    /* e1 */
    cmask[7] = 14;    /* h1 */
    cmask[0x70] = 7;  /* a8 */
    cmask[0x74] = 3;  /* e8 */
    cmask[0x77] = 11; /* h8 */
}

static uint64_t compute_key(const Pos *p) {
    uint64_t k = 0;
    for (int s = 0; s < 128; s++)
        if (!(s & 0x88) && p->sq[s]) k ^= Zp[p->sq[s]][s];
    k ^= Zcas[p->castle];
    if (p->ep >= 0) k ^= Zep[p->ep & 7];
    if (p->stm == BLACK) k ^= Zside;
    return k;
}

static int piece_of(char c) {
    int col = (c >= 'a' && c <= 'z') ? BLACK : WHITE;
    int t;
    switch (tolower((unsigned char)c)) {
    case 'p': t = PAWN; break;
    case 'n': t = KNIGHT; break;
    case 'b': t = BISHOP; break;
    case 'r': t = ROOK; break;
    case 'q': t = QUEEN; break;
    case 'k': t = KING; break;
    default: return -1;
    }
    return col * 8 + t;
}

static int parse_fen(Pos *p, const char *fen) {
    char bd[256] = "", st[32] = "w", ca[32] = "-", ep[32] = "-";
    int half = 0, full = 1;
    int n = sscanf(fen, "%255s %31s %31s %31s %d %d", bd, st, ca, ep, &half, &full);
    if (n < 1) return 0;
    memset(p, 0, sizeof *p);
    p->ep = -1;
    p->ksq[0] = p->ksq[1] = -1;
    int r = 7, f = 0;
    for (const char *c = bd; *c; c++) {
        if (*c == '/') {
            r--;
            f = 0;
            continue;
        }
        if (*c >= '1' && *c <= '8') {
            f += *c - '0';
            continue;
        }
        int pc = piece_of(*c);
        if (pc < 0 || r < 0 || f > 7) return 0;
        int s = r * 16 + f;
        p->sq[s] = (uint8_t)pc;
        if ((pc & 7) == KING) p->ksq[pc >> 3] = s;
        f++;
    }
    p->stm = (st[0] == 'b') ? BLACK : WHITE;
    for (const char *c = ca; *c; c++) {
        if (*c == 'K') p->castle |= 1;
        if (*c == 'Q') p->castle |= 2;
        if (*c == 'k') p->castle |= 4;
        if (*c == 'q') p->castle |= 8;
    }
    if (ep[0] >= 'a' && ep[0] <= 'h' && ep[1] >= '1' && ep[1] <= '8')
        p->ep = (ep[1] - '1') * 16 + (ep[0] - 'a');
    p->half = half;
    if (p->ksq[0] < 0 || p->ksq[1] < 0) return 0;
    p->key = compute_key(p);
    return 1;
}

/* Is square s attacked by side `by`? */
static int attacked(const Pos *p, int s, int by) {
    int base = by * 8;
    if (by == WHITE) {
        int a = s - 15, b = s - 17;
        if (!(a & 0x88) && p->sq[a] == WP) return 1;
        if (!(b & 0x88) && p->sq[b] == WP) return 1;
    } else {
        int a = s + 15, b = s + 17;
        if (!(a & 0x88) && p->sq[a] == BP) return 1;
        if (!(b & 0x88) && p->sq[b] == BP) return 1;
    }
    for (int i = 0; i < 8; i++) {
        int t = s + NOFF[i];
        if (!(t & 0x88) && p->sq[t] == base + KNIGHT) return 1;
    }
    for (int i = 0; i < 8; i++) {
        int t = s + KOFF[i];
        if (!(t & 0x88) && p->sq[t] == base + KING) return 1;
    }
    for (int i = 0; i < 4; i++) {
        int d = RDIR[i], t = s + d;
        while (!(t & 0x88)) {
            int q = p->sq[t];
            if (q) {
                if (q == base + ROOK || q == base + QUEEN) return 1;
                break;
            }
            t += d;
        }
    }
    for (int i = 0; i < 4; i++) {
        int d = BDIR[i], t = s + d;
        while (!(t & 0x88)) {
            int q = p->sq[t];
            if (q) {
                if (q == base + BISHOP || q == base + QUEEN) return 1;
                break;
            }
            t += d;
        }
    }
    return 0;
}

/* Move encoding: from | to << 8 | promotion piece type << 16 */
#define MV(f, t) ((f) | ((t) << 8))

static void add_promos(int *out, int *n, int from, int to) {
    static const int order[4] = {QUEEN, ROOK, BISHOP, KNIGHT};
    for (int i = 0; i < 4; i++) out[(*n)++] = MV(from, to) | (order[i] << 16);
}

static int gen_moves(const Pos *p, int *out, int caps_only) {
    int n = 0;
    int me = p->stm, them = 1 - me;
    int base = me * 8;
    for (int r = 0; r < 8; r++) {
        for (int f = 0; f < 8; f++) {
            int s = r * 16 + f;
            int pc = p->sq[s];
            if (!pc || (pc >> 3) != me) continue;
            int t = pc & 7;
            if (t == PAWN) {
                int dir = me == WHITE ? 16 : -16;
                int promo_rank = me == WHITE ? 6 : 1;
                int start_rank = me == WHITE ? 1 : 6;
                int to = s + dir;
                if (!(to & 0x88) && !p->sq[to]) {
                    if (r == promo_rank) {
                        add_promos(out, &n, s, to);
                    } else if (!caps_only) {
                        out[n++] = MV(s, to);
                        if (r == start_rank && !p->sq[to + dir]) out[n++] = MV(s, to + dir);
                    }
                }
                for (int d = dir - 1; d <= dir + 1; d += 2) {
                    int c = s + d;
                    if (c & 0x88) continue;
                    int tp = p->sq[c];
                    if (tp && (tp >> 3) == them) {
                        if (r == promo_rank) add_promos(out, &n, s, c);
                        else out[n++] = MV(s, c);
                    } else if (!tp && c == p->ep) {
                        out[n++] = MV(s, c);
                    }
                }
            } else if (t == KNIGHT || t == KING) {
                for (int i = 0; i < 8; i++) {
                    int c = s + (t == KNIGHT ? NOFF[i] : KOFF[i]);
                    if (c & 0x88) continue;
                    int tp = p->sq[c];
                    if (tp && (tp >> 3) == me) continue;
                    if (!tp && caps_only) continue;
                    out[n++] = MV(s, c);
                }
                if (t == KING && !caps_only) {
                    if (me == WHITE && s == 4) {
                        if ((p->castle & 1) && !p->sq[5] && !p->sq[6] && p->sq[7] == WR &&
                            !attacked(p, 4, them) && !attacked(p, 5, them) && !attacked(p, 6, them))
                            out[n++] = MV(4, 6);
                        if ((p->castle & 2) && !p->sq[3] && !p->sq[2] && !p->sq[1] && p->sq[0] == WR &&
                            !attacked(p, 4, them) && !attacked(p, 3, them) && !attacked(p, 2, them))
                            out[n++] = MV(4, 2);
                    } else if (me == BLACK && s == 0x74) {
                        if ((p->castle & 4) && !p->sq[0x75] && !p->sq[0x76] && p->sq[0x77] == BR &&
                            !attacked(p, 0x74, them) && !attacked(p, 0x75, them) && !attacked(p, 0x76, them))
                            out[n++] = MV(0x74, 0x76);
                        if ((p->castle & 8) && !p->sq[0x73] && !p->sq[0x72] && !p->sq[0x71] && p->sq[0x70] == BR &&
                            !attacked(p, 0x74, them) && !attacked(p, 0x73, them) && !attacked(p, 0x72, them))
                            out[n++] = MV(0x74, 0x72);
                    }
                }
            } else {
                int nd = (t == QUEEN) ? 8 : 4;
                for (int i = 0; i < nd; i++) {
                    int d;
                    if (t == ROOK) d = RDIR[i];
                    else if (t == BISHOP) d = BDIR[i];
                    else d = (i < 4) ? RDIR[i] : BDIR[i - 4];
                    int c = s + d;
                    while (!(c & 0x88)) {
                        int tp = p->sq[c];
                        if (!tp) {
                            if (!caps_only) out[n++] = MV(s, c);
                        } else {
                            if ((tp >> 3) != me) out[n++] = MV(s, c);
                            break;
                        }
                        c += d;
                    }
                }
            }
            (void)base;
        }
    }
    return n;
}

static void make(const Pos *p, int m, Pos *np) {
    *np = *p;
    int from = m & 0xff, to = (m >> 8) & 0xff, promo = (m >> 16) & 0xff;
    int me = p->stm;
    int pc = np->sq[from];
    int type = pc & 7;
    uint64_t k = np->key;
    int captured = np->sq[to];
    int epcap = 0;

    np->sq[from] = 0;
    k ^= Zp[pc][from];
    if (captured) k ^= Zp[captured][to];
    if (type == PAWN && to == p->ep && !captured && ((from ^ to) & 0xf)) {
        int cap = to + (me == WHITE ? -16 : 16);
        int cp = np->sq[cap];
        np->sq[cap] = 0;
        k ^= Zp[cp][cap];
        epcap = 1;
    }
    int placed = pc;
    if (promo) placed = (me << 3) | promo;
    np->sq[to] = (uint8_t)placed;
    k ^= Zp[placed][to];

    if (type == KING) {
        np->ksq[me] = to;
        if (to - from == 2) { /* kingside */
            int rf = to + 1, rt = to - 1;
            int rp = np->sq[rf];
            np->sq[rf] = 0;
            k ^= Zp[rp][rf];
            np->sq[rt] = (uint8_t)rp;
            k ^= Zp[rp][rt];
        } else if (from - to == 2) { /* queenside */
            int rf = to - 2, rt = to + 1;
            int rp = np->sq[rf];
            np->sq[rf] = 0;
            k ^= Zp[rp][rf];
            np->sq[rt] = (uint8_t)rp;
            k ^= Zp[rp][rt];
        }
    }

    int oldc = np->castle;
    np->castle &= cmask[from] & cmask[to];
    k ^= Zcas[oldc] ^ Zcas[np->castle];

    if (np->ep >= 0) k ^= Zep[np->ep & 7];
    np->ep = -1;
    if (type == PAWN && (to - from == 32 || from - to == 32)) {
        np->ep = (from + to) / 2;
        k ^= Zep[np->ep & 7];
    }

    if (type == PAWN || captured || epcap) np->half = 0;
    else np->half++;

    np->stm = 1 - me;
    k ^= Zside;
    np->key = k;
}

static int legal_moves(const Pos *p, int *out) {
    int tmp[256];
    int n = gen_moves(p, tmp, 0), k = 0;
    for (int i = 0; i < n; i++) {
        Pos np;
        make(p, tmp[i], &np);
        if (!attacked(&np, np.ksq[p->stm], 1 - p->stm)) out[k++] = tmp[i];
    }
    return k;
}

static int eval(const Pos *p) {
    int mg[2] = {0, 0}, eg[2] = {0, 0}, phase = 0, bishops[2] = {0, 0};
    for (int r = 0; r < 8; r++) {
        for (int f = 0; f < 8; f++) {
            int s = r * 16 + f;
            int pc = p->sq[s];
            if (!pc) continue;
            int c = pc >> 3, t = pc & 7;
            int idx = (c == WHITE) ? (7 - r) * 8 + f : r * 8 + f;
            if (t == KING) {
                mg[c] += PST_KING_MG[idx];
                eg[c] += PST_KING_EG[idx];
                continue;
            }
            int v = VAL[t] + PST[t][idx];
            mg[c] += v;
            eg[c] += v;
            phase += PHASE_W[t];
            if (t == BISHOP) bishops[c]++;
        }
    }
    /* Passed pawns: no enemy pawn ahead on the same or adjacent files. */
    static const int PASSED[8] = {0, 5, 10, 20, 35, 60, 100, 0};
    for (int r = 0; r < 8; r++) {
        for (int f = 0; f < 8; f++) {
            int pc = p->sq[r * 16 + f];
            if ((pc & 7) != PAWN) continue;
            int c = pc >> 3;
            int enemy_pawn = ((1 - c) << 3) | PAWN;
            int passed = 1;
            for (int rr = 0; rr < 8 && passed; rr++) {
                if (c == WHITE ? rr <= r : rr >= r) continue;
                for (int ff = f - 1; ff <= f + 1; ff++) {
                    if (ff < 0 || ff > 7) continue;
                    if (p->sq[rr * 16 + ff] == enemy_pawn) {
                        passed = 0;
                        break;
                    }
                }
            }
            if (passed) {
                int rel = (c == WHITE) ? r : 7 - r;
                mg[c] += PASSED[rel] / 2;
                eg[c] += PASSED[rel];
            }
        }
    }
    for (int c = 0; c < 2; c++) {
        if (bishops[c] >= 2) {
            mg[c] += 30;
            eg[c] += 40;
        }
    }
    if (phase > 24) phase = 24;
    int v = ((mg[0] - mg[1]) * phase + (eg[0] - eg[1]) * (24 - phase)) / 24;
    v += 10; /* side to move */
    return p->stm == WHITE ? v : -v;
}

static int insufficient(const Pos *p) {
    int knights = 0, bishops = 0, colors = 0;
    for (int r = 0; r < 8; r++) {
        for (int f = 0; f < 8; f++) {
            int pc = p->sq[r * 16 + f];
            if (!pc) continue;
            int t = pc & 7;
            if (t == KING) continue;
            if (t == PAWN || t == ROOK || t == QUEEN) return 0;
            if (t == KNIGHT) knights++;
            else {
                bishops++;
                colors |= 1 << ((r + f) & 1);
            }
        }
    }
    if (knights + bishops <= 1) return 1;
    if (knights == 0 && colors != 3) return 1;
    return 0;
}

static int has_big_piece(const Pos *p, int col) {
    for (int r = 0; r < 8; r++) {
        for (int f = 0; f < 8; f++) {
            int pc = p->sq[r * 16 + f];
            if (pc && (pc >> 3) == col) {
                int t = pc & 7;
                if (t == KNIGHT || t == BISHOP || t == ROOK || t == QUEEN) return 1;
            }
        }
    }
    return 0;
}

static void score_moves(const Pos *p, const int *mv, int *sc, int n, int ttmove, int ply) {
    for (int i = 0; i < n; i++) {
        int m = mv[i];
        int from = m & 0xff, to = (m >> 8) & 0xff, pr = (m >> 16) & 0xff;
        int victim = p->sq[to];
        int t = p->sq[from] & 7;
        if (m == ttmove) {
            sc[i] = 10000000;
        } else if (victim || (t == PAWN && to == p->ep)) {
            int vt = victim ? (victim & 7) : PAWN;
            sc[i] = 5000000 + vt * 100 - t + (pr ? 5000 : 0);
        } else if (pr) {
            sc[i] = 4500000 + pr;
        } else if (ply < MAXPLY && m == killer[ply][0]) {
            sc[i] = 3000000;
        } else if (ply < MAXPLY && m == killer[ply][1]) {
            sc[i] = 2999000;
        } else {
            sc[i] = hist[p->stm][from][to];
        }
    }
}

#define PICK_BEST(i)                                       \
    for (int j_ = (i) + 1; j_ < n; j_++) {                 \
        if (sc[j_] > sc[(i)]) {                            \
            int tm_ = mv[(i)];                             \
            mv[(i)] = mv[j_];                              \
            mv[j_] = tm_;                                  \
            int ts_ = sc[(i)];                             \
            sc[(i)] = sc[j_];                              \
            sc[j_] = ts_;                                  \
        }                                                  \
    }

static int to_tt(int v, int ply) {
    if (v >= MATE - 1000) return v + ply;
    if (v <= -(MATE - 1000)) return v - ply;
    return v;
}

static int from_tt(int v, int ply) {
    if (v >= MATE - 1000) return v - ply;
    if (v <= -(MATE - 1000)) return v + ply;
    return v;
}

static int qsearch(const Pos *p, int alpha, int beta, int ply) {
    if (stopflag) return 0;
    if ((++nodes & 2047) == 0) check_time();
    if (stopflag) return 0;
    if (ply >= MAXPLY - 1) return eval(p);
    int stand = eval(p);
    if (stand >= beta) return stand;
    if (stand > alpha) alpha = stand;
    int best = stand;
    int mv[256], sc[256];
    int n = gen_moves(p, mv, 1);
    score_moves(p, mv, sc, n, 0, ply);
    int me = p->stm;
    for (int i = 0; i < n; i++) {
        PICK_BEST(i)
        Pos np;
        make(p, mv[i], &np);
        if (attacked(&np, np.ksq[me], 1 - me)) continue;
        int v = -qsearch(&np, -beta, -alpha, ply + 1);
        if (stopflag) return 0;
        if (v > best) {
            best = v;
            if (v > alpha) {
                alpha = v;
                if (alpha >= beta) break;
            }
        }
    }
    return best;
}

static int search(const Pos *p, int depth, int alpha, int beta, int ply) {
    if (stopflag) return 0;
    if ((++nodes & 2047) == 0) check_time();
    if (stopflag) return 0;
    if (ply > 0 && (p->half >= 100 || insufficient(p))) return 0;
    if (ply >= MAXPLY - 2) return eval(p);
    int me = p->stm;
    int inchk = attacked(p, p->ksq[me], 1 - me);
    if (depth <= 0) return qsearch(p, alpha, beta, ply);

    TTE *e = &tt[p->key & (TT_SIZE - 1)];
    int ttmove = 0;
    if (e->key == p->key) {
        ttmove = e->move;
        if (ply > 0 && e->depth >= depth) {
            int s = from_tt(e->score, ply);
            if (e->flag == TT_EXACT) return s;
            if (e->flag == TT_LOWER && s >= beta) return s;
            if (e->flag == TT_UPPER && s <= alpha) return s;
        }
    }

    /* Null-move pruning: skip our turn; if the opponent still cannot reach beta, cut. */
    if (ply > 0 && depth >= 3 && !inchk && beta < MATE - 1000 && has_big_piece(p, me)) {
        Pos np = *p;
        np.stm = 1 - me;
        np.key ^= Zside;
        if (np.ep >= 0) np.key ^= Zep[np.ep & 7];
        np.ep = -1;
        np.half++;
        int R = depth >= 6 ? 3 : 2;
        int v = -search(&np, depth - 1 - R, -beta, -beta + 1, ply + 1);
        if (stopflag) return 0;
        if (v >= beta) return v;
    }

    int mv[256], sc[256];
    int n = gen_moves(p, mv, 0);
    score_moves(p, mv, sc, n, ttmove, ply);
    int oldalpha = alpha;
    int best = -INF, bestmove = 0, legal = 0;
    for (int i = 0; i < n; i++) {
        PICK_BEST(i)
        Pos np;
        make(p, mv[i], &np);
        if (attacked(&np, np.ksq[me], 1 - me)) continue;
        legal++;
        int v;
        if (legal == 1) {
            v = -search(&np, depth - 1, -beta, -alpha, ply + 1);
        } else {
            v = -search(&np, depth - 1, -alpha - 1, -alpha, ply + 1);
            if (!stopflag && v > alpha && v < beta) v = -search(&np, depth - 1, -beta, -alpha, ply + 1);
        }
        if (stopflag) return 0;
        if (v > best) {
            best = v;
            bestmove = mv[i];
            if (v > alpha) {
                alpha = v;
                if (alpha >= beta) {
                    int from = mv[i] & 0xff, to = (mv[i] >> 8) & 0xff;
                    int quiet = !p->sq[to] && !((mv[i] >> 16) & 0xff) && (p->sq[from] & 7) != PAWN;
                    if (quiet && ply < MAXPLY) {
                        if (killer[ply][0] != mv[i]) {
                            killer[ply][1] = killer[ply][0];
                            killer[ply][0] = mv[i];
                        }
                        int h = hist[me][from][to] + depth * depth;
                        hist[me][from][to] = h > 400000 ? 400000 : h;
                    }
                    break;
                }
            }
        }
    }
    if (legal == 0) return inchk ? -MATE + ply : 0;

    e->key = p->key;
    e->move = bestmove;
    e->score = (int16_t)to_tt(best, ply);
    e->depth = (int8_t)depth;
    e->flag = (uint8_t)(best <= oldalpha ? TT_UPPER : (best >= beta ? TT_LOWER : TT_EXACT));
    return best;
}

/* Scores every legal root move with an exact full-window search, deepening
 * until the time budget is used. Results come from the last completed depth. */
static int analyze(const Pos *root, double budget, Root *out) {
    int mv[256];
    int n = legal_moves(root, mv);
    for (int i = 0; i < n; i++) {
        out[i].move = mv[i];
        out[i].score = 0;
    }
    if (n == 0) return 0;

    double t0 = now_ms();
    double soft = t0 + budget * 0.4;
    hard_deadline = t0 + budget * 0.6;
    memset(hist, 0, sizeof hist);
    memset(killer, 0, sizeof killer);

    double last = 0;
    for (int depth = 1; depth < 100; depth++) {
        double it0 = now_ms();
        if (depth > 1 && it0 + 2.5 * last > soft) break;
        allow_stop = depth > 1;
        stopflag = 0;
        int sc[256];
        int ok = 1;
        for (int i = 0; i < n; i++) {
            Pos np;
            make(root, out[i].move, &np);
            int v = -search(&np, depth - 1, -INF, INF, 1);
            if (stopflag) {
                ok = 0;
                break;
            }
            sc[i] = v;
        }
        if (!ok) break;
        for (int i = 0; i < n; i++) out[i].score = sc[i];
        /* stable insertion sort, best first */
        for (int i = 1; i < n; i++) {
            Root x = out[i];
            int j = i - 1;
            while (j >= 0 && out[j].score < x.score) {
                out[j + 1] = out[j];
                j--;
            }
            out[j + 1] = x;
        }
        last = now_ms() - it0;
    }
    stopflag = 0;
    return n;
}

static const char *move_str(int m) {
    static char b[8];
    int from = m & 0xff, to = (m >> 8) & 0xff, pr = (m >> 16) & 0xff;
    int k = 0;
    b[k++] = (char)('a' + (from & 15));
    b[k++] = (char)('1' + (from >> 4));
    b[k++] = (char)('a' + (to & 15));
    b[k++] = (char)('1' + (to >> 4));
    if (pr) {
        static const char *pl = "nbrq";
        b[k++] = pl[pr - KNIGHT];
    }
    b[k] = 0;
    return b;
}

int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: engine move|analyze \"<position>\" <ms>\n");
        return 2;
    }
    init_tables();
    Pos p;
    if (!parse_fen(&p, argv[2])) {
        fprintf(stderr, "bad position\n");
        return 1;
    }
    if (strcmp(argv[1], "legal") == 0) {
        int mv[256];
        int n = legal_moves(&p, mv);
        for (int i = 0; i < n; i++) printf("%s\n", move_str(mv[i]));
        return 0;
    }
    if (argc < 4 || (strcmp(argv[1], "move") != 0 && strcmp(argv[1], "analyze") != 0)) {
        fprintf(stderr, "usage: engine move|analyze \"<position>\" <ms>\n");
        return 2;
    }
    long ms = strtol(argv[3], NULL, 10);
    if (ms <= 0) ms = 1;
    tt = calloc(TT_SIZE, sizeof *tt);
    if (!tt) return 1;
    Root *out = malloc(sizeof(Root) * 256);
    if (!out) return 1;
    int n = analyze(&p, (double)ms, out);
    if (strcmp(argv[1], "move") == 0) {
        if (n > 0) printf("%s\n", move_str(out[0].move));
    } else {
        for (int i = 0; i < n; i++) printf("%s %d\n", move_str(out[i].move), out[i].score);
    }
    free(out);
    free(tt);
    return 0;
}

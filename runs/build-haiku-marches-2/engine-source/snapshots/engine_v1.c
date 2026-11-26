/*
 * engine.c - search engine for Marches.
 *
 *   ./engine move    "<position>" <ms>   print the chosen move
 *   ./engine analyze "<position>" <ms>   print every legal move with its score, best first
 *   ./engine legal   "<position>"        (debug) print the legal moves
 *
 * Search: iterative deepening negamax with alpha-beta, a transposition table,
 * quiescence search over captures, and capture/advance move ordering. Every root
 * move is searched with a full window at each completed depth, so every score is
 * an exact minimax value for the search depth reached.
 *
 * Evaluation: Blue total minus Red total, where every troop and wall scores the
 * row it stands on (Blue row r -> r, Red row r -> 10 - r). At the end of the game
 * (no troops left) this is exactly the final score difference.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define PASS 6561
#define INF 1000000
#define MAXMOVES 256
#define MAXDEPTH 80
#define QMAX 8
#define TT_BITS 20
#define TT_SIZE (1u << TT_BITS)
#define TT_MASK (TT_SIZE - 1)

enum { TT_EXACT = 1, TT_LOWER = 2, TT_UPPER = 3 };

/* Cell codes: 0 empty; 1..4 Blue troop with that many marches; 5 Blue wall;
 * 6..9 Red troop with (code-5) marches; 10 Red wall. Blue is side 0, Red side 1.
 * Index i = row*9 + col, row 0 is row 1, col 0 is column a. */
typedef struct {
    uint8_t b[81];
    uint8_t turn;
} Pos;

typedef struct {
    uint64_t key;
    int16_t score;
    uint16_t move;
    int8_t depth;
    uint8_t flag;
} TTE;

typedef struct {
    uint16_t mv;
    int score;
} RootMove;

static const int DR[8] = {-1, -1, -1, 0, 0, 1, 1, 1};
static const int DC[8] = {-1, 0, 1, -1, 1, -1, 0, 1};

static uint64_t Z[81][11];
static uint64_t ZT;
static TTE *tt;

static uint64_t deadline_ms;
static uint64_t nodes;
static int stop;
static int allow_stop;

static uint64_t now_ms(void) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

static int owner(int c) { return c == 0 ? -1 : (c <= 5 ? 0 : 1); }
static int is_troop(int c) { return (c >= 1 && c <= 4) || (c >= 6 && c <= 9); }
static int marches(int c) { return c <= 4 ? c : c - 5; }
static int make_troop(int s, int m) { return s == 0 ? m : 5 + m; }
static int make_wall(int s) { return s == 0 ? 5 : 10; }
/* Score a piece of side s standing on cell i would give if it became a wall. */
static int rowscore(int s, int i) {
    int r = i / 9;
    return s == 0 ? r + 1 : 9 - r;
}

static void init_zobrist(void) {
    uint64_t x = 0x9E3779B97F4A7C15ull;
    for (int i = 0; i < 81; i++)
        for (int v = 0; v < 11; v++) {
            x += 0x9E3779B97F4A7C15ull;
            uint64_t z = x;
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
            z ^= z >> 31;
            Z[i][v] = v == 0 ? 0 : z;
        }
    x += 0x9E3779B97F4A7C15ull;
    ZT = x * 0xD6E8FEB86659FD93ull;
}

static uint64_t full_key(const Pos *p) {
    uint64_t k = p->turn ? ZT : 0;
    for (int i = 0; i < 81; i++) k ^= Z[i][p->b[i]];
    return k;
}

static void counts(const Pos *p, int *nb, int *nr) {
    int b = 0, r = 0;
    for (int i = 0; i < 81; i++) {
        int c = p->b[i];
        if (!is_troop(c)) continue;
        if (owner(c) == 0) b++;
        else r++;
    }
    *nb = b;
    *nr = r;
}

/* Blue total minus Red total over all walls and troops on the board. */
static int g_troop_bonus = 0; /* points added to each troop on top of its row */
static int g_march_bonus = 0; /* points added per march a troop has left */

static int eval_blue(const Pos *p) {
    int s = 0;
    for (int i = 0; i < 81; i++) {
        int c = p->b[i];
        if (!c) continue;
        if (c <= 5) {
            s += rowscore(0, i);
            if (c <= 4) s += g_troop_bonus + g_march_bonus * c;
        } else {
            s -= rowscore(1, i);
            if (c >= 6) s -= g_troop_bonus + g_march_bonus * (c - 5);
        }
    }
    return s;
}

/* Score from the point of view of the side to move. */
static int persp(const Pos *p) {
    int v = eval_blue(p);
    return p->turn == 0 ? v : -v;
}

/* Generate pseudo-legal = legal moves for the side to move. Returns the count.
 * If capOnly is set, only captures are produced. Sc gets an ordering key. */
static int gen(const Pos *p, uint16_t *mv, int *sc, int capOnly) {
    int n = 0, s = p->turn, e = 1 - s;
    for (int i = 0; i < 81; i++) {
        int c = p->b[i];
        if (!is_troop(c) || owner(c) != s) continue;
        int m = marches(c), r = i / 9, col = i % 9;
        if (!capOnly) {
            mv[n] = (uint16_t)(i * 81 + i);
            sc[n] = 0;
            n++;
        }
        for (int d = 0; d < 8; d++) {
            int r2 = r + DR[d] * m, c2 = col + DC[d] * m;
            if (r2 < 0 || r2 > 8 || c2 < 0 || c2 > 8) continue;
            int blocked = 0;
            for (int k = 1; k < m; k++) {
                if (p->b[(r + DR[d] * k) * 9 + (col + DC[d] * k)]) {
                    blocked = 1;
                    break;
                }
            }
            if (blocked) continue;
            int t = r2 * 9 + c2, tc = p->b[t], score;
            if (tc == 0) {
                if (capOnly) continue;
                score = 100 + 50 * (s == 0 ? r2 - r : r - r2);
            } else if (is_troop(tc) && owner(tc) == e) {
                score = 2000 + 10 * rowscore(e, t);
            } else {
                continue;
            }
            mv[n] = (uint16_t)(i * 81 + t);
            sc[n] = score;
            n++;
        }
    }
    return n;
}

static void apply(const Pos *p, uint64_t key, uint16_t mv, Pos *q, uint64_t *nk) {
    *q = *p;
    int s = p->turn;
    if (mv == PASS) {
        q->turn = (uint8_t)(1 - s);
        *nk = key ^ ZT;
        return;
    }
    int f = mv / 81, t = mv % 81;
    int c = p->b[f];
    if (f == t) {
        int w = make_wall(s);
        q->b[f] = (uint8_t)w;
        *nk = key ^ Z[f][c] ^ Z[f][w] ^ ZT;
    } else {
        int m = marches(c) - 1;
        int nt = m == 0 ? make_wall(s) : make_troop(s, m);
        int d = p->b[t];
        q->b[f] = 0;
        q->b[t] = (uint8_t)nt;
        *nk = key ^ Z[f][c] ^ Z[t][d] ^ Z[t][nt] ^ Z[f][0] ^ ZT;
    }
    q->turn = (uint8_t)(1 - s);
}

static void pick(uint16_t *mv, int *sc, int n, int i) {
    int best = i;
    for (int j = i + 1; j < n; j++)
        if (sc[j] > sc[best]) best = j;
    if (best != i) {
        uint16_t tm = mv[i];
        mv[i] = mv[best];
        mv[best] = tm;
        int ts = sc[i];
        sc[i] = sc[best];
        sc[best] = ts;
    }
}

static int qsearch(const Pos *p, uint64_t key, int alpha, int beta, int qd) {
    if (stop) return 0;
    if (allow_stop && (++nodes & 2047) == 0 && now_ms() > deadline_ms) {
        stop = 1;
        return 0;
    }
    int stand = persp(p);
    if (stand >= beta) return stand;
    if (stand > alpha) alpha = stand;
    if (qd >= QMAX) return stand;
    uint16_t mv[MAXMOVES];
    int sc[MAXMOVES];
    int n = gen(p, mv, sc, 1);
    int best = stand;
    for (int k = 0; k < n; k++) {
        pick(mv, sc, n, k);
        Pos q;
        uint64_t nk;
        apply(p, key, mv[k], &q, &nk);
        int v = -qsearch(&q, nk, -beta, -alpha, qd + 1);
        if (stop) return 0;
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

static int negamax(const Pos *p, uint64_t key, int depth, int alpha, int beta) {
    if (stop) return 0;
    if (allow_stop && (++nodes & 2047) == 0 && now_ms() > deadline_ms) {
        stop = 1;
        return 0;
    }
    int nb, nr;
    counts(p, &nb, &nr);
    if (nb == 0 && nr == 0) return persp(p);
    if (depth <= 0) return qsearch(p, key, alpha, beta, 0);

    int mine = p->turn == 0 ? nb : nr;
    if (mine == 0) {
        Pos q;
        uint64_t nk;
        apply(p, key, PASS, &q, &nk);
        return -negamax(&q, nk, depth - 1, -beta, -alpha);
    }

    int ttmove = -1;
    TTE *te = &tt[key & TT_MASK];
    if (te->key == key) {
        ttmove = te->move;
        if (te->depth >= depth) {
            if (te->flag == TT_EXACT) return te->score;
            if (te->flag == TT_LOWER && te->score >= beta) return te->score;
            if (te->flag == TT_UPPER && te->score <= alpha) return te->score;
        }
    }

    uint16_t mv[MAXMOVES];
    int sc[MAXMOVES];
    int n = gen(p, mv, sc, 0);
    for (int i = 0; i < n; i++)
        if ((int)mv[i] == ttmove) sc[i] += 1000000;

    int a0 = alpha, best = -INF;
    uint16_t bestmv = 0;
    for (int k = 0; k < n; k++) {
        pick(mv, sc, n, k);
        Pos q;
        uint64_t nk;
        apply(p, key, mv[k], &q, &nk);
        int v = -negamax(&q, nk, depth - 1, -beta, -alpha);
        if (stop) return 0;
        if (v > best) {
            best = v;
            bestmv = mv[k];
            if (v > alpha) {
                alpha = v;
                if (alpha >= beta) break;
            }
        }
    }

    if (te->key != key || depth >= te->depth) {
        te->key = key;
        te->score = (int16_t)best;
        te->move = bestmv;
        te->depth = (int8_t)depth;
        te->flag = best <= a0 ? TT_UPPER : (best >= beta ? TT_LOWER : TT_EXACT);
    }
    return best;
}

static void cellname(int i, char *o) {
    o[0] = (char)('a' + i % 9);
    o[1] = (char)('1' + i / 9);
    o[2] = 0;
}

static void movestr(uint16_t mv, char *o) {
    if (mv == PASS) {
        strcpy(o, "pass");
        return;
    }
    int f = mv / 81, t = mv % 81;
    char a[3], b[3];
    cellname(f, a);
    if (f == t) {
        sprintf(o, "%s#", a);
    } else {
        cellname(t, b);
        sprintf(o, "%s-%s", a, b);
    }
}

static int root_moves(const Pos *p, uint16_t *mv) {
    int nb, nr;
    counts(p, &nb, &nr);
    if (nb == 0 && nr == 0) return 0;
    int mine = p->turn == 0 ? nb : nr;
    if (mine == 0) {
        mv[0] = PASS;
        return 1;
    }
    int sc[MAXMOVES];
    return gen(p, mv, sc, 0);
}

/* Iterative deepening over the root moves. Returns the number of root moves and
 * fills out[] with the results of the last fully completed depth, best first. */
static int search_root(const Pos *root, uint64_t rootkey, RootMove *out, int *depth_done) {
    uint16_t mv[MAXMOVES];
    int n = root_moves(root, mv);
    *depth_done = 0;
    if (n == 0) return 0;

    RootMove rm[MAXMOVES];
    for (int i = 0; i < n; i++) {
        rm[i].mv = mv[i];
        rm[i].score = 0;
    }
    for (int depth = 1; depth <= MAXDEPTH; depth++) {
        allow_stop = depth >= 2;
        int vals[MAXMOVES];
        int ok = 1;
        for (int i = 0; i < n; i++) {
            Pos q;
            uint64_t nk;
            apply(root, rootkey, rm[i].mv, &q, &nk);
            int v = -negamax(&q, nk, depth - 1, -INF, INF);
            if (stop) {
                ok = 0;
                break;
            }
            vals[i] = v;
        }
        if (!ok) break;
        for (int i = 0; i < n; i++) rm[i].score = vals[i];
        /* stable insertion sort, best first */
        for (int i = 1; i < n; i++) {
            RootMove x = rm[i];
            int j = i - 1;
            while (j >= 0 && rm[j].score < x.score) {
                rm[j + 1] = rm[j];
                j--;
            }
            rm[j + 1] = x;
        }
        memcpy(out, rm, sizeof(RootMove) * (size_t)n);
        *depth_done = depth;
        if (now_ms() >= deadline_ms) break;
    }
    return n;
}

/* Position: nine rows from row 9 down to row 1 separated by '/', a space, then B or R. */
static int parse_pos(const char *s, Pos *p) {
    memset(p, 0, sizeof *p);
    int row = 8, col = 0;
    const char *c = s;
    for (; *c && *c != ' '; c++) {
        if (*c == '/') {
            if (col != 9 || row == 0) return 0;
            row--;
            col = 0;
            continue;
        }
        if (col >= 9) return 0;
        int v;
        switch (*c) {
        case '.': v = 0; break;
        case 'A': v = 1; break;
        case 'B': v = 2; break;
        case 'C': v = 3; break;
        case 'D': v = 4; break;
        case 'W': v = 5; break;
        case 'a': v = 6; break;
        case 'b': v = 7; break;
        case 'c': v = 8; break;
        case 'd': v = 9; break;
        case 'w': v = 10; break;
        default: return 0;
        }
        p->b[row * 9 + col] = (uint8_t)v;
        col++;
    }
    if (row != 0 || col != 9) return 0;
    while (*c == ' ') c++;
    if (*c == 'B') p->turn = 0;
    else if (*c == 'R') p->turn = 1;
    else return 0;
    return 1;
}

static void usage(void) {
    fprintf(stderr, "usage: engine move|analyze \"<position>\" <ms>\n");
}

int main(int argc, char **argv) {
    if (argc < 3) {
        usage();
        return 2;
    }
    init_zobrist();
    tt = calloc(TT_SIZE, sizeof *tt);
    if (!tt) return 1;

    Pos root;
    if (!parse_pos(argv[2], &root)) {
        fprintf(stderr, "bad position\n");
        return 1;
    }
    uint64_t rootkey = full_key(&root);

    if (strcmp(argv[1], "legal") == 0) {
        uint16_t mv[MAXMOVES];
        int n = root_moves(&root, mv);
        for (int i = 0; i < n; i++) {
            char buf[16];
            movestr(mv[i], buf);
            printf("%s%s", i ? " " : "", buf);
        }
        printf("\n");
        return 0;
    }

    if (argc < 4 || (strcmp(argv[1], "move") != 0 && strcmp(argv[1], "analyze") != 0)) {
        usage();
        return 2;
    }
    long ms = atol(argv[3]);
    if (ms < 1) ms = 1;
    uint64_t start = now_ms();
    deadline_ms = start + (uint64_t)ms * 80u / 100u;

    RootMove res[MAXMOVES];
    int depth = 0;
    int n = search_root(&root, rootkey, res, &depth);
    if (argc >= 5) fprintf(stderr, "depth %d nodes %llu\n", depth, (unsigned long long)nodes);

    if (strcmp(argv[1], "move") == 0) {
        if (n > 0) {
            char buf[16];
            movestr(res[0].mv, buf);
            printf("%s\n", buf);
        }
    } else {
        for (int i = 0; i < n; i++) {
            char buf[16];
            movestr(res[i].mv, buf);
            printf("%s %d\n", buf, res[i].score);
        }
    }
    return 0;
}

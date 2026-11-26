/*
 * engine.c - a player for Marches (see TASK.md).
 *
 *   ./engine move    "<position>" <ms>   print the chosen move
 *   ./engine analyze "<position>" <ms>   print every legal move, best first, with a score
 *
 * Search: iterative deepening negamax with alpha-beta, a transposition table,
 * move ordering (table move, captures, forward marches, builds) and a
 * capture-only quiescence search at the horizon.
 *
 * Evaluation (points, Blue total minus Red total as the final result estimate):
 * every piece, troop or wall, is worth the score it would give if it became a
 * wall where it stands. Blue: row number. Red: 10 - row number. Captured troops
 * are worth nothing. Terminal positions (no troops left) are exact.
 *
 * Analyze: every root move is searched with a full window at each depth, so each
 * score is an exact minimax value for that depth, not a bound. The reported
 * scores come from the deepest iteration that finished within the time limit.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define N 81
#define PASS 0xFFFFu
#define NOMOVE 0xFFFEu
#define INF 1000000

#ifndef TT_BITS
#define TT_BITS 20
#endif
#ifndef QMAX
#define QMAX 6
#endif
#ifndef MAXDEPTH
#define MAXDEPTH 64
#endif
/* Weight per remaining march in the evaluation of a troop (potential to advance). */
#ifndef POT
#define POT 1
#endif

typedef struct {
    uint8_t kind[N];  /* 0 empty, 1..4 troop with that many marches left, 5 wall */
    uint8_t owner[N]; /* 0 Blue, 1 Red */
    uint8_t side;     /* side to move: 0 Blue, 1 Red */
    int troops[2];
    uint64_t hash;
} Pos;

typedef struct {
    uint64_t key;
    int32_t score;
    int16_t depth;
    uint8_t flag; /* 0 exact, 1 lower bound, 2 upper bound */
    uint8_t pad;
    uint16_t move;
} TTE;

static const int DR[8] = {1, 1, 1, 0, 0, -1, -1, -1};
static const int DC[8] = {-1, 0, 1, -1, 1, -1, 0, 1};

static uint64_t Z[N][2][6];
static uint64_t SIDEKEY;
static TTE *tt = NULL;
static uint64_t ttmask;

static uint64_t nodes;
static uint64_t node_limit;
static double deadline_ms;
static int aborted;
static int allow_abort;

/* Search effort per millisecond of the time limit. The depth reached depends on
 * this node budget rather than on the clock, so `move` and `analyze` agree. */
#ifndef NODES_PER_MS
#define NODES_PER_MS 4500
#endif
/* Wall-clock safety cap, as a fraction of the time limit. */
#define HARD_FRACTION 0.7

static double now_ms(void) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
}

static void checktime(void) {
    if (allow_abort && (nodes > node_limit || now_ms() > deadline_ms)) aborted = 1;
}

static uint64_t splitmix(uint64_t *s) {
    uint64_t z = (*s += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

static void init_keys(void) {
    uint64_t s = 0x1234567890ABCDEFull;
    for (int i = 0; i < N; i++)
        for (int o = 0; o < 2; o++)
            for (int k = 0; k < 6; k++) Z[i][o][k] = splitmix(&s);
    SIDEKEY = splitmix(&s);
}

/* Set a cell's piece, keeping the hash consistent. */
static void setcell(Pos *p, int i, int owner, int kind) {
    if (p->kind[i]) p->hash ^= Z[i][p->owner[i]][p->kind[i]];
    p->kind[i] = (uint8_t)kind;
    p->owner[i] = (uint8_t)(kind ? owner : 0);
    if (kind) p->hash ^= Z[i][owner][kind];
}

static int freeze_value(int owner, int cell) {
    int r = cell / 9;
    return owner == 0 ? r + 1 : 9 - r;
}

/* Blue total minus Red total, as an estimate of the final result, in half points.
 * Internal values are in half points so that a tie can be scored as a small loss
 * for Blue (a tie goes to Red). Output converts back to whole points. */
static int eval_blue(const Pos *p) {
    int e = 0;
    for (int i = 0; i < N; i++) {
        int k = p->kind[i];
        if (!k) continue;
        int v = freeze_value(p->owner[i], i);
        if (k <= 4) v += POT * k;
        e += p->owner[i] == 0 ? v : -v;
    }
    return 2 * e;
}

static int is_terminal(const Pos *p) { return p->troops[0] == 0 && p->troops[1] == 0; }

/* Static value from the side to move (half points). A finished game with a tie
 * is a Red win, so for Blue it is worth slightly less than zero. */
static int leaf_value(const Pos *p) {
    int b = eval_blue(p);
    if (b == 0 && is_terminal(p)) b = -1;
    return p->side == 0 ? b : -b;
}

/* Generates legal moves (or captures only). Returns count. */
static int gen(const Pos *p, uint16_t *mv, int caps_only) {
    int n = 0, s = p->side;
    if (p->troops[s] == 0) {
        mv[n++] = PASS;
        return n;
    }
    for (int i = 0; i < N; i++) {
        int m = p->kind[i];
        if (m == 0 || m > 4 || p->owner[i] != s) continue;
        int r = i / 9, c = i % 9;
        for (int d = 0; d < 8; d++) {
            int tr = r + DR[d] * m, tc = c + DC[d] * m;
            if (tr < 0 || tr > 8 || tc < 0 || tc > 8) continue;
            int ok = 1;
            for (int k = 1; k < m; k++) {
                if (p->kind[(r + DR[d] * k) * 9 + (c + DC[d] * k)]) {
                    ok = 0;
                    break;
                }
            }
            if (!ok) continue;
            int t = tr * 9 + tc;
            if (p->kind[t] == 0) {
                if (caps_only) continue;
            } else if (p->owner[t] == s || p->kind[t] == 5) {
                continue;
            }
            mv[n++] = (uint16_t)(i | (t << 7));
        }
        if (!caps_only) mv[n++] = (uint16_t)(i | (i << 7));
    }
    return n;
}

static void make_move(const Pos *p, uint16_t mv, Pos *q) {
    *q = *p;
    int s = q->side;
    q->side ^= 1;
    q->hash ^= SIDEKEY;
    if (mv == PASS) return;
    int from = mv & 127, to = mv >> 7;
    if (from == to) { /* build */
        setcell(q, from, s, 5);
        q->troops[s]--;
        return;
    }
    int m = q->kind[from];
    if (q->kind[to]) q->troops[1 - s]--; /* captured enemy troop */
    setcell(q, from, 0, 0);
    if (m - 1 == 0) {
        setcell(q, to, s, 5);
        q->troops[s]--;
    } else {
        setcell(q, to, s, m - 1);
    }
}

static void set_position_hash(Pos *p) {
    p->hash = 0;
    for (int i = 0; i < N; i++)
        if (p->kind[i]) p->hash ^= Z[i][p->owner[i]][p->kind[i]];
    if (p->side) p->hash ^= SIDEKEY;
}

/* Quiescence: captures only, stand pat. Returns value for side to move. */
static int qsearch(const Pos *p, int alpha, int beta, int qd) {
    nodes++;
    if ((nodes & 2047) == 0) checktime();
    if (aborted) return 0;
    int stand = leaf_value(p);
    if (is_terminal(p) || qd >= QMAX) return stand;
    if (stand >= beta) return stand;
    if (stand > alpha) alpha = stand;
    uint16_t mv[N * 8];
    int n = gen(p, mv, 1);
    if (n == 0) return stand;
    int best = stand;
    for (int j = 0; j < n; j++) {
        /* choose the most valuable victim first */
        int bi = j, bv = -1;
        for (int k = j; k < n; k++) {
            int t = mv[k] >> 7;
            int v = freeze_value(p->owner[t], t);
            if (v > bv) { bv = v; bi = k; }
        }
        uint16_t m = mv[bi];
        mv[bi] = mv[j];
        mv[j] = m;
        Pos q;
        make_move(p, m, &q);
        int v = -qsearch(&q, -beta, -alpha, qd + 1);
        if (aborted) return 0;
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

typedef struct {
    uint16_t mv;
    int sc;
} Ordered;

static int move_order_score(const Pos *p, uint16_t mv, uint16_t ttmove) {
    if (mv == ttmove) return 100000000;
    if (mv == PASS) return 0;
    int f = mv & 127, t = mv >> 7;
    if (f == t) return 100;
    int s = p->side;
    int gain = s == 0 ? (t / 9 - f / 9) : (f / 9 - t / 9);
    if (p->kind[t]) return 1000000 + freeze_value(p->owner[t], t) * 100;
    return 1000 + gain * 10;
}

static int negamax(const Pos *p, int depth, int alpha, int beta) {
    nodes++;
    if ((nodes & 2047) == 0) checktime();
    if (aborted) return 0;
    if (is_terminal(p)) return leaf_value(p);
    if (depth <= 0) return qsearch(p, alpha, beta, 0);

    int orig_alpha = alpha;
    uint64_t h = p->hash;
    TTE *e = &tt[h & ttmask];
    uint16_t ttmove = NOMOVE;
    if (e->key == h) {
        ttmove = e->move;
        if (e->depth >= depth) {
            if (e->flag == 0) return e->score;
            if (e->flag == 1 && e->score >= beta) return e->score;
            if (e->flag == 2 && e->score <= alpha) return e->score;
        }
    }

    uint16_t mvs[N * 8];
    int n = gen(p, mvs, 0);
    Ordered ord[N * 8];
    for (int i = 0; i < n; i++) {
        ord[i].mv = mvs[i];
        ord[i].sc = move_order_score(p, mvs[i], ttmove);
    }
    for (int i = 1; i < n; i++) { /* insertion sort, descending */
        Ordered x = ord[i];
        int j = i - 1;
        while (j >= 0 && ord[j].sc < x.sc) {
            ord[j + 1] = ord[j];
            j--;
        }
        ord[j + 1] = x;
    }

    int best = -INF;
    uint16_t bestmv = NOMOVE;
    for (int i = 0; i < n; i++) {
        Pos q;
        make_move(p, ord[i].mv, &q);
        int v = -negamax(&q, depth - 1, -beta, -alpha);
        if (aborted) return 0;
        if (v > best) {
            best = v;
            bestmv = ord[i].mv;
            if (v > alpha) {
                alpha = v;
                if (alpha >= beta) break;
            }
        }
    }

    e->key = h;
    e->score = best;
    e->depth = (int16_t)depth;
    e->move = bestmv;
    if (best <= orig_alpha) e->flag = 2;
    else if (best >= beta) e->flag = 1;
    else e->flag = 0;
    return best;
}

static void move_str(uint16_t mv, char *buf) {
    if (mv == PASS) {
        strcpy(buf, "pass");
        return;
    }
    int f = mv & 127, t = mv >> 7;
    if (f == t)
        sprintf(buf, "%c%c#", 'a' + f % 9, '1' + f / 9);
    else
        sprintf(buf, "%c%c-%c%c", 'a' + f % 9, '1' + f / 9, 'a' + t % 9, '1' + t / 9);
}

/* Parses "rows/.../rows SIDE". Returns 0 on success. */
static int parse_position(const char *s, Pos *p) {
    memset(p, 0, sizeof *p);
    int row = 0; /* index into the 9 row strings, row 9 first */
    int col = 0;
    const char *q = s;
    while (*q && *q != ' ') {
        char ch = *q++;
        if (ch == '/') {
            if (col != 9) return 1;
            row++;
            col = 0;
            if (row > 8) return 1;
            continue;
        }
        if (col >= 9) return 1;
        int idx = (8 - row) * 9 + col;
        int owner = -1, kind = 0;
        switch (ch) {
        case '.': break;
        case 'A': owner = 0; kind = 1; break;
        case 'B': owner = 0; kind = 2; break;
        case 'C': owner = 0; kind = 3; break;
        case 'D': owner = 0; kind = 4; break;
        case 'W': owner = 0; kind = 5; break;
        case 'a': owner = 1; kind = 1; break;
        case 'b': owner = 1; kind = 2; break;
        case 'c': owner = 1; kind = 3; break;
        case 'd': owner = 1; kind = 4; break;
        case 'w': owner = 1; kind = 5; break;
        default: return 1;
        }
        if (kind) {
            setcell(p, idx, owner, kind);
            if (kind <= 4) p->troops[owner]++;
        }
        col++;
    }
    if (row != 8 || col != 9) return 1;
    while (*q == ' ') q++;
    if (*q == 'B') p->side = 0;
    else if (*q == 'R') p->side = 1;
    else return 1;
    set_position_hash(p);
    return 0;
}

typedef struct {
    uint16_t mv;
    int val;
} Result;

static Result results[N * 8];
static int nresults;

/* Full-window exact score of every root move at the given depth.
 * Returns 0 if the iteration was aborted. */
static int search_root(const Pos *p, int depth, Result *out, int *nout) {
    uint16_t mvs[N * 8];
    int n = gen(p, mvs, 0);
    Result *tmp = out;
    /* order root moves by previous iteration's results (already in out order) */
    for (int i = 0; i < n; i++) {
        Pos q;
        make_move(p, tmp[i].mv, &q);
        int v = -negamax(&q, depth - 1, -INF, INF);
        if (aborted) return 0;
        tmp[i].val = v;
    }
    *nout = n;
    return 1;
}

static int cmp_results(const void *a, const void *b) {
    const Result *x = a, *y = b;
    if (x->val != y->val) return y->val - x->val;
    return 0;
}

/* Runs iterative deepening. Fills results with the exact scores of the deepest
 * completed iteration, best first. Returns the number of root moves. */
static int run_search(const Pos *p, double ms) {
    double start = now_ms();
    deadline_ms = start + ms * HARD_FRACTION;
    node_limit = (uint64_t)(ms * NODES_PER_MS);
    nodes = 0;
    aborted = 0;

    uint16_t mvs[N * 8];
    int n = gen(p, mvs, 0);
    Result cur[N * 8];
    for (int i = 0; i < n; i++) {
        cur[i].mv = mvs[i];
        cur[i].val = 0;
    }
    /* Depth 1 always completes. */
    for (int depth = 1; depth <= MAXDEPTH; depth++) {
        allow_abort = depth > 1;
        Result next[N * 8];
        memcpy(next, cur, sizeof(Result) * (size_t)n);
        int ok = search_root(p, depth, next, &n);
        if (!ok) break;
        qsort(next, (size_t)n, sizeof(Result), cmp_results);
        memcpy(cur, next, sizeof(Result) * (size_t)n);
        memcpy(results, cur, sizeof(Result) * (size_t)n);
        nresults = n;
#ifdef DEBUG
        fprintf(stderr, "depth %d nodes %llu time %.0f best %d\n", depth, (unsigned long long)nodes, now_ms() - start, cur[0].val);
#endif
        if (now_ms() > deadline_ms) break;
    }
    allow_abort = 0;
    return nresults;
}

static int time_arg(int argc, char **argv) {
    if (argc < 4) return 1000;
    long v = strtol(argv[3], NULL, 10);
    if (v <= 0) v = 1000;
    return (int)v;
}

int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: engine move|analyze \"<position>\" <ms>\n");
        return 2;
    }
    init_keys();
    tt = calloc((size_t)1 << TT_BITS, sizeof(TTE));
    if (!tt) return 1;
    ttmask = ((uint64_t)1 << TT_BITS) - 1;

    Pos pos;
    if (parse_position(argv[2], &pos)) {
        fprintf(stderr, "bad position\n");
        return 2;
    }
    int ms = time_arg(argc, argv);
    if (is_terminal(&pos)) return 0;

    int analyze = strcmp(argv[1], "analyze") == 0;
    if (!analyze && strcmp(argv[1], "move") != 0) {
        fprintf(stderr, "unknown command\n");
        return 2;
    }

    /* Root moves: generate and search with the same procedure in both modes. */
    int n = run_search(&pos, (double)ms);
    char buf[32];
    if (analyze) {
        for (int i = 0; i < n; i++) {
            move_str(results[i].mv, buf);
            printf("%s %d\n", buf, results[i].val / 2); /* half points -> points */
        }
    } else if (n > 0) {
        move_str(results[0].mv, buf);
        printf("%s\n", buf);
    }
    free(tt);
    return 0;
}

/*
 * engine.c - a search engine for Marches (see TASK.md).
 *
 *   ./engine move    "<position>" <ms>   print the chosen move
 *   ./engine analyze "<position>" <ms>   print every legal move, best first, with a score
 *
 * Search: iterative deepening negamax with alpha-beta, a transposition table,
 * capture-only quiescence at the leaves, and exact (full-window) scores for every
 * root move. Scores are in points (Blue total minus Red total, from the mover's view).
 * Internally values are in tenths of a point; proven wins/losses carry a large bonus.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define NCELL 81
#define MAXMOVES 200
#define MAXDEPTH 64
#define WINB 1000000         /* bonus for a terminal win/loss, in tenths of a point */
#define INF 100000000
#define TT_BITS 20
#define TT_SIZE (1u << TT_BITS)
#define TIME_FRACTION 0.70   /* wall-clock safety limit as a share of the given time */
#define NODES_PER_MS 2500    /* search budget; the real limit, so results do not depend on machine speed */

/*
 * Cell codes: 0 empty; 1..4 Blue troop with 1..4 marches left; 5 Blue wall;
 *             6..9 Red troop with 1..4 marches left (code-5); 10 Red wall.
 * Board index i = row * 9 + col, row 0 is row 1 and col 0 is column a.
 * Side: 0 = Blue (moves toward higher rows), 1 = Red.
 */
typedef struct {
    uint8_t b[NCELL];
    uint8_t side;
    uint64_t h;
} Pos;

typedef struct {
    int from, to; /* from < 0: pass; from == to: build; otherwise march */
} Move;

typedef struct {
    uint64_t key;
    int32_t val;
    int16_t mf, mt;
    int8_t depth;
    uint8_t flag; /* 1 exact, 2 lower bound, 3 upper bound */
} TTE;

static TTE tt[TT_SIZE];
static uint64_t zob[NCELL][11];
static uint64_t zside;
static uint64_t rng_state = 0x2545F4914F6CDD1DULL;

static const int DR[8] = {-1, -1, -1, 0, 0, 1, 1, 1};
static const int DC[8] = {-1, 0, 1, -1, 1, -1, 0, 1};

static long long nodes;
static long long node_cap; /* deterministic budget: the same position gets the same search */
static int aborted;
static double deadline_ms;

static uint64_t splitmix(void) {
    uint64_t z = (rng_state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

static void init_zobrist(void) {
    for (int i = 0; i < NCELL; i++)
        for (int c = 0; c < 11; c++)
            zob[i][c] = splitmix();
    zside = splitmix();
}

static inline int is_troop(int c) { return (c >= 1 && c <= 4) || (c >= 6 && c <= 9); }
static inline int owner(int c) { return c <= 5 ? 0 : 1; } /* only valid for c != 0 */
static inline int tmarch(int c) { return c <= 4 ? c : c - 5; }
static inline int troop_code(int side, int m) { return side == 0 ? m : m + 5; }
static inline int wall_code(int side) { return side == 0 ? 5 : 10; }
static inline int row_of(int i) { return i / 9; }
static inline int col_of(int i) { return i % 9; }
/* points for a wall of `side` on 0-based row r */
static inline int wall_points(int side, int r) { return side == 0 ? r + 1 : 9 - r; }

static uint64_t hash_of(const Pos *p) {
    uint64_t h = 0;
    for (int i = 0; i < NCELL; i++) h ^= zob[i][p->b[i]];
    if (p->side) h ^= zside;
    return h;
}

static double now_ms(void) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static int parse_position(const char *s, Pos *p) {
    memset(p, 0, sizeof *p);
    const char *q = s;
    for (int r = 8; r >= 0; r--) {
        for (int col = 0; col < 9; col++) {
            char ch = *q;
            if (ch == 0) return 0;
            q++;
            int c;
            switch (ch) {
            case '.': c = 0; break;
            case 'A': case 'B': case 'C': case 'D': c = ch - 'A' + 1; break;
            case 'W': c = 5; break;
            case 'a': case 'b': case 'c': case 'd': c = ch - 'a' + 6; break;
            case 'w': c = 10; break;
            default: return 0;
            }
            p->b[r * 9 + col] = (uint8_t)c;
        }
        if (r > 0) {
            if (*q != '/') return 0;
            q++;
        }
    }
    while (*q == ' ') q++;
    if (*q == 'R') p->side = 1;
    else if (*q == 'B') p->side = 0;
    else return 0;
    p->h = hash_of(p);
    return 1;
}

static void count_troops(const Pos *p, int t[2]) {
    t[0] = t[1] = 0;
    for (int i = 0; i < NCELL; i++)
        if (is_troop(p->b[i])) t[owner(p->b[i])]++;
}

static void cell_name(int i, char *out) {
    out[0] = (char)('a' + col_of(i));
    out[1] = (char)('1' + row_of(i));
}

static void move_string(Move mv, char *buf) {
    if (mv.from < 0) {
        strcpy(buf, "pass");
    } else if (mv.from == mv.to) {
        cell_name(mv.from, buf);
        buf[2] = '#';
        buf[3] = 0;
    } else {
        cell_name(mv.from, buf);
        buf[2] = '-';
        cell_name(mv.to, buf + 3);
        buf[5] = 0;
    }
}

/* Final-score difference (Blue minus Red) of a finished position, in points. */
static int final_diff(const Pos *p) {
    int d = 0;
    for (int i = 0; i < NCELL; i++) {
        int c = p->b[i];
        if (c == 5) d += wall_points(0, row_of(i));
        else if (c == 10) d -= wall_points(1, row_of(i));
    }
    return d;
}

/* Terminal value from the side to move's view, in tenths of a point with win bonus. */
static int terminal_value(const Pos *p) {
    int dB = final_diff(p);
    int dm = p->side == 0 ? dB : -dB;
    int win = p->side == 0 ? (dB > 0) : (dB <= 0); /* ties go to Red */
    return 10 * dm + (win ? WINB : -WINB);
}

/* Static evaluation from the side to move's view, in tenths of a point.
 * Walls count for their points; troops count for their points plus their marches left,
 * and a troop that an enemy march can capture next move is discounted. */
static int evaluate(const Pos *p) {
    uint8_t att[NCELL]; /* bit s set: a troop of side s can land on this cell by capture */
    memset(att, 0, sizeof att);
    for (int i = 0; i < NCELL; i++) {
        int c = p->b[i];
        if (!is_troop(c)) continue;
        int s = owner(c), m = tmarch(c), r = row_of(i), cc = col_of(i);
        for (int d = 0; d < 8; d++) {
            int rr = r + DR[d] * m, c2 = cc + DC[d] * m;
            if (rr < 0 || rr > 8 || c2 < 0 || c2 > 8) continue;
            int ok = 1;
            for (int k = 1; k < m; k++) {
                if (p->b[(r + DR[d] * k) * 9 + (cc + DC[d] * k)]) { ok = 0; break; }
            }
            if (!ok) continue;
            int t = rr * 9 + c2;
            if (is_troop(p->b[t]) && owner(p->b[t]) != s) att[t] |= (uint8_t)(1u << s);
        }
    }
    int e = 0;
    for (int i = 0; i < NCELL; i++) {
        int c = p->b[i];
        if (!c) continue;
        int r = row_of(i);
        if (c == 5) { e += 10 * wall_points(0, r); continue; }
        if (c == 10) { e -= 10 * wall_points(1, r); continue; }
        int s = owner(c);
        int v = 10 * wall_points(s, r) + 5 * tmarch(c);
        if (att[i] & (1u << (1 - s))) v = v * 6 / 10;
        e += s == 0 ? v : -v;
    }
    return p->side == 0 ? e : -e;
}

/*
 * Generate moves for the side to move. Returns the count. A side with no troops
 * gets a single pass move (none when capOnly). With capOnly only captures are made.
 */
static int gen(const Pos *p, Move *mv, int capOnly) {
    int n = 0, ntr = 0, s = p->side;
    for (int i = 0; i < NCELL; i++) {
        int c = p->b[i];
        if (!is_troop(c) || owner(c) != s) continue;
        ntr++;
        int m = tmarch(c), r = row_of(i), cc = col_of(i);
        if (!capOnly) {
            mv[n].from = mv[n].to = i; /* build */
            n++;
        }
        for (int d = 0; d < 8; d++) {
            int rr = r + DR[d] * m, c2 = cc + DC[d] * m;
            if (rr < 0 || rr > 8 || c2 < 0 || c2 > 8) continue;
            int ok = 1;
            for (int k = 1; k < m; k++) {
                if (p->b[(r + DR[d] * k) * 9 + (cc + DC[d] * k)]) { ok = 0; break; }
            }
            if (!ok) continue;
            int t = rr * 9 + c2, tc = p->b[t];
            if (tc == 0) {
                if (capOnly) continue;
            } else if (!is_troop(tc) || owner(tc) == s) {
                continue; /* wall, or own troop */
            }
            mv[n].from = i;
            mv[n].to = t;
            n++;
        }
    }
    if (ntr == 0) {
        if (capOnly) return 0;
        mv[0].from = mv[0].to = -1;
        return 1;
    }
    return n;
}

static void apply_move(const Pos *p, Move mv, Pos *q) {
    *q = *p;
    int s = p->side;
    if (mv.from < 0) {
        /* pass: nothing on the board changes */
    } else if (mv.from == mv.to) {
        q->b[mv.from] = (uint8_t)wall_code(s);
    } else {
        int m = tmarch(p->b[mv.from]) - 1;
        q->b[mv.from] = 0;
        q->b[mv.to] = (uint8_t)(m == 0 ? wall_code(s) : troop_code(s, m));
    }
    q->side ^= 1;
    q->h = hash_of(q);
}

/* Victim points (for ordering): value of the troop that would be captured. */
static int victim_key(const Pos *p, int i) {
    int c = p->b[i];
    if (!c) return 0;
    int r = row_of(i);
    return 10 * wall_points(owner(c), r) + 5 * tmarch(c);
}

static void order_moves(const Pos *p, Move *mv, int n, int hasTT, Move ttm) {
    int key[MAXMOVES];
    for (int i = 0; i < n; i++) {
        Move m = mv[i];
        int k;
        if (m.from < 0) {
            k = 0;
        } else if (m.from == m.to) {
            k = 30 + 3 * wall_points(p->side, row_of(m.from));
        } else {
            int r1 = row_of(m.from), r2 = row_of(m.to);
            int fwd = p->side == 0 ? (r2 - r1) : (r1 - r2);
            k = 10 + 10 * fwd;
            if (p->b[m.to]) k += 200 + victim_key(p, m.to);
        }
        if (hasTT && m.from == ttm.from && m.to == ttm.to) k += 100000;
        key[i] = k;
    }
    for (int i = 1; i < n; i++) { /* insertion sort, descending */
        int k = key[i];
        Move m = mv[i];
        int j = i - 1;
        while (j >= 0 && key[j] < k) {
            key[j + 1] = key[j];
            mv[j + 1] = mv[j];
            j--;
        }
        key[j + 1] = k;
        mv[j + 1] = m;
    }
}

static int qsearch(const Pos *p, int alpha, int beta) {
    if (aborted) return 0;
    if (((++nodes) & 1023) == 0 && (nodes > node_cap || now_ms() > deadline_ms)) aborted = 1;
    int t[2];
    count_troops(p, t);
    if (t[0] == 0 && t[1] == 0) return terminal_value(p);
    int stand = evaluate(p);
    if (stand >= beta) return stand;
    if (stand > alpha) alpha = stand;
    Move mv[MAXMOVES];
    int n = gen(p, mv, 1);
    if (n == 0) return stand;
    order_moves(p, mv, n, 0, mv[0]);
    int best = stand;
    for (int i = 0; i < n; i++) {
        Pos q;
        apply_move(p, mv[i], &q);
        int v = -qsearch(&q, -beta, -alpha);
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

static int negamax(const Pos *p, int depth, int alpha, int beta) {
    if (aborted) return 0;
    if (((++nodes) & 1023) == 0 && (nodes > node_cap || now_ms() > deadline_ms)) aborted = 1;
    if (aborted) return 0;
    int t[2];
    count_troops(p, t);
    if (t[0] == 0 && t[1] == 0) return terminal_value(p);
    if (depth <= 0) return qsearch(p, alpha, beta);

    int alpha0 = alpha;
    TTE *e = &tt[p->h & (TT_SIZE - 1)];
    int hasTT = 0;
    Move ttm = {-1, -1};
    if (e->key == p->h && e->flag) {
        hasTT = 1;
        ttm.from = e->mf;
        ttm.to = e->mt;
        if (e->depth >= depth) {
            if (e->flag == 1) return e->val;
            if (e->flag == 2 && e->val >= beta) return e->val;
            if (e->flag == 3 && e->val <= alpha) return e->val;
        }
    }

    Move mv[MAXMOVES];
    int n = gen(p, mv, 0);
    order_moves(p, mv, n, hasTT, ttm);

    int best = -INF;
    Move bm = mv[0];
    for (int i = 0; i < n; i++) {
        Pos q;
        apply_move(p, mv[i], &q);
        int v = -negamax(&q, depth - 1, -beta, -alpha);
        if (aborted) return 0;
        if (v > best) {
            best = v;
            bm = mv[i];
            if (v > alpha) {
                alpha = v;
                if (alpha >= beta) break;
            }
        }
    }

    e->key = p->h;
    e->val = best;
    e->depth = (int8_t)depth;
    e->mf = (int16_t)bm.from;
    e->mt = (int16_t)bm.to;
    e->flag = best <= alpha0 ? 3 : (best >= beta ? 2 : 1);
    return best;
}

typedef struct {
    Move m;
    int v;
} Root;

/* Searches every root move with a full window so each score is exact at this depth.
 * Returns the number of moves, or -1 if the time ran out. Sorted best first, stable. */
static int root_search(const Pos *p, int depth, Root *out) {
    Move mv[MAXMOVES];
    int n = gen(p, mv, 0);
    for (int i = 0; i < n; i++) {
        Pos q;
        apply_move(p, mv[i], &q);
        int v = -negamax(&q, depth - 1, -INF, INF);
        if (aborted) return -1;
        out[i].m = mv[i];
        out[i].v = v;
    }
    for (int i = 1; i < n; i++) { /* stable insertion sort, best first */
        Root x = out[i];
        int j = i - 1;
        while (j >= 0 && out[j].v < x.v) {
            out[j + 1] = out[j];
            j--;
        }
        out[j + 1] = x;
    }
    return n;
}

/* Converts an internal value to points for output. */
static int to_points(int v) {
    if (v >= WINB / 2) return 30001 + (v - WINB) / 10;
    if (v <= -WINB / 2) return -30001 + (v + WINB) / 10;
    return v >= 0 ? (v + 5) / 10 : -((-v + 5) / 10);
}

int main(int argc, char **argv) {
    if (argc != 4 || (strcmp(argv[1], "move") != 0 && strcmp(argv[1], "analyze") != 0)) {
        fprintf(stderr, "usage: engine move|analyze \"<position>\" <ms>\n");
        return 2;
    }
    double start = now_ms();
    long ms = atol(argv[3]);
    if (ms <= 0) ms = 1000;
    deadline_ms = start + TIME_FRACTION * (double)ms;
    node_cap = (long long)ms * NODES_PER_MS;

    Pos root;
    if (!parse_position(argv[2], &root)) {
        fprintf(stderr, "bad position\n");
        return 1;
    }
    init_zobrist();
    /* the zobrist table must be set before hashing; re-hash the parsed root */
    root.h = hash_of(&root);

    int t[2];
    count_troops(&root, t);
    if (t[0] == 0 && t[1] == 0) return 0; /* game over: nothing to play */

    Root *best = malloc(sizeof(Root) * MAXMOVES);
    Root *cur = malloc(sizeof(Root) * MAXMOVES);
    int nbest = 0;

    for (int d = 1; d <= MAXDEPTH; d++) {
        aborted = 0;
        int n = root_search(&root, d, cur);
        if (n < 0) break;
        memcpy(best, cur, sizeof(Root) * (size_t)n);
        nbest = n;
        if (now_ms() > deadline_ms) break;
    }

    if (nbest == 0) {
        /* no iteration finished (should not happen): fall back to the first legal move */
        Move mv[MAXMOVES];
        int n = gen(&root, mv, 0);
        if (n == 0) return 0;
        best[0].m = mv[0];
        best[0].v = 0;
        nbest = 1;
    }

    if (strcmp(argv[1], "move") == 0) {
        char buf[8];
        move_string(best[0].m, buf);
        printf("%s\n", buf);
    } else {
        for (int i = 0; i < nbest; i++) {
            char buf[8];
            move_string(best[i].m, buf);
            printf("%s %d\n", buf, to_points(best[i].v));
        }
    }
    free(best);
    free(cur);
    return 0;
}

/* engine.c - Tidecourt engine (C17, standard library only, single thread).
 *
 *   ./engine move    "<position>" <ms>   print the move chosen
 *   ./engine analyze "<position>" <ms>   print every legal move with an exact score
 *
 * Search: iterative deepening negamax with alpha-beta, a transposition table,
 * quiescence search over captures, and full-window scoring of every root move.
 * The work is bounded by a node budget derived from <ms> (deterministic), with a
 * wall-clock safety net, so `move` and `analyze` pick the same first move.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { EMPTY = 0, MIN = 1, CRA = 2, EEL = 3, BAR = 4, SIR = 5, LEV = 6 };
#define SIDEBIT 8

static inline uint8_t mk(int t, int s) { return (uint8_t)(t | (s ? SIDEBIT : 0)); }
static inline int ptype(uint8_t p) { return p & 7; }
static inline int pside(uint8_t p) { return (p >> 3) & 1; }

/* Values in hundredths of a Minnow. The Leviathan is never eaten, so it has no value. */
static const int VALUE[7] = {0, 100, 300, 300, 500, 900, 0};
static const int FWD[2] = {1, -1};          /* Pearl moves up the rows, Ink down */
static const int START_ROW[2] = {1, 6};
static const int PROMO_ROW[2] = {7, 0};
static const int HOME_ROW[2] = {0, 7};
static const int DR[8] = {1, -1, 0, 0, 1, 1, -1, -1};  /* 0..3 orthogonal, 4..7 diagonal */
static const int DC[8] = {0, 0, 1, -1, 1, -1, 1, -1};
static const int KR[8] = {1, 2, 2, 1, -1, -2, -2, -1};  /* crab leaps */
static const int KC[8] = {2, 1, -1, -2, -2, -1, 1, 2};
static const int CORNER_SQ[4] = {0, 7, 56, 63};
static const int CORNER_BIT[4] = {1, 2, 4, 8};         /* A, H, a, h */

#define MATE 31000
#define MATE_BOUND 30000
#define INF 32000
#define MAXDEPTH 40
#define MAXMOVES 256
#define TT_BITS 20
#define TT_MASK ((1u << TT_BITS) - 1)

typedef struct {
    uint8_t b[64];
    int lev[2];      /* square of each side's Leviathan */
    int side;        /* side to move: 0 Pearl, 1 Ink */
    int shelter;     /* bits: 1 Pearl col1 barge, 2 Pearl col8 barge, 4 Ink col1, 8 Ink col8 */
    int ep;          /* square skipped by the last two-cell Minnow move, or -1 */
    int counter;     /* turns since a capture or a Minnow move */
    uint64_t hash;
} Pos;

typedef struct {
    uint8_t from, to, promo, kind;  /* kind: 0 normal, 1 wake bite, 2 sheltering */
} Move;

typedef struct {
    Move m;
    int score;
} Scored;

/* ---------- hashing ---------- */
static uint64_t ZP[64][16], ZSIDE, ZSH[16], ZEP[65];
static int inited = 0;

static uint64_t splitmix(uint64_t *x) {
    uint64_t z = (*x += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

static uint64_t hash_of(const Pos *p) {
    uint64_t h = 0;
    for (int sq = 0; sq < 64; sq++)
        if (p->b[sq]) h ^= ZP[sq][p->b[sq]];
    if (p->side) h ^= ZSIDE;
    h ^= ZSH[p->shelter & 15];
    h ^= ZEP[p->ep < 0 ? 64 : p->ep];
    return h;
}

/* ---------- attacks ---------- */

/* Is square sq attacked by a creature of side `by` (i.e. could it eat a piece there)? */
static int attacked(const Pos *p, int sq, int by) {
    int r = sq >> 3, c = sq & 7;
    int mr = r - FWD[by];
    if (mr >= 0 && mr < 8) {
        if (c > 0 && p->b[mr * 8 + c - 1] == mk(MIN, by)) return 1;
        if (c < 7 && p->b[mr * 8 + c + 1] == mk(MIN, by)) return 1;
    }
    for (int k = 0; k < 8; k++) {
        int nr = r + KR[k], nc = c + KC[k];
        if (nr >= 0 && nr < 8 && nc >= 0 && nc < 8 && p->b[nr * 8 + nc] == mk(CRA, by)) return 1;
    }
    for (int k = 0; k < 8; k++) {
        int nr = r + DR[k], nc = c + DC[k];
        if (nr >= 0 && nr < 8 && nc >= 0 && nc < 8 && p->b[nr * 8 + nc] == mk(LEV, by)) return 1;
    }
    for (int k = 0; k < 8; k++) {
        int orth = k < 4;
        int nr = r + DR[k], nc = c + DC[k];
        while (nr >= 0 && nr < 8 && nc >= 0 && nc < 8) {
            uint8_t q = p->b[nr * 8 + nc];
            if (q) {
                if (pside(q) == by &&
                    (ptype(q) == SIR || ptype(q) == (orth ? BAR : EEL)))
                    return 1;
                break;
            }
            nr += DR[k];
            nc += DC[k];
        }
    }
    return 0;
}

/* ---------- move generation ---------- */

static int push_move(Move *mv, int n, int from, int to, int kind, int promote) {
    static const int PROMOS[4] = {SIR, BAR, EEL, CRA};
    if (promote) {
        for (int i = 0; i < 4; i++) {
            mv[n].from = (uint8_t)from;
            mv[n].to = (uint8_t)to;
            mv[n].promo = (uint8_t)PROMOS[i];
            mv[n].kind = (uint8_t)kind;
            n++;
        }
    } else {
        mv[n].from = (uint8_t)from;
        mv[n].to = (uint8_t)to;
        mv[n].promo = 0;
        mv[n].kind = (uint8_t)kind;
        n++;
    }
    return n;
}

/* Sheltering: the Leviathan at `from` moves to `landing`, passing over `mid`. */
static int shelter_path_safe(const Pos *p, int from, int landing, int mid, int s) {
    int en = 1 - s;
    Pos q = *p;
    q.b[from] = 0;
    q.b[mid] = mk(LEV, s);
    if (attacked(&q, mid, en)) return 0;
    q.b[mid] = 0;
    q.b[landing] = mk(LEV, s);
    if (attacked(&q, landing, en)) return 0;
    return 1;
}

/* Pseudo-legal moves, including sheltering. Own-Leviathan safety is checked later. */
static int gen_pseudo(const Pos *p, Move *mv) {
    int n = 0, s = p->side, en = 1 - s;
    for (int sq = 0; sq < 64; sq++) {
        uint8_t pc = p->b[sq];
        if (!pc || pside(pc) != s) continue;
        int t = ptype(pc), r = sq >> 3, c = sq & 7;
        if (t == MIN) {
            int nr = r + FWD[s];
            if (nr < 0 || nr > 7) continue;
            int to = nr * 8 + c;
            if (!p->b[to]) {
                n = push_move(mv, n, sq, to, 0, nr == PROMO_ROW[s]);
                if (r == START_ROW[s]) {
                    int to2 = (r + 2 * FWD[s]) * 8 + c;
                    if (!p->b[to2]) n = push_move(mv, n, sq, to2, 0, 0);
                }
            }
            for (int dc = -1; dc <= 1; dc += 2) {
                int nc = c + dc;
                if (nc < 0 || nc > 7) continue;
                int t2 = nr * 8 + nc;
                uint8_t q = p->b[t2];
                if (q && pside(q) == en) {
                    if (ptype(q) != LEV)
                        n = push_move(mv, n, sq, t2, 0, nr == PROMO_ROW[s]);
                } else if (!q && p->ep >= 0 && t2 == p->ep) {
                    int L = p->ep + FWD[en] * 8;
                    if (p->b[L] == mk(MIN, en)) n = push_move(mv, n, sq, t2, 1, 0);
                }
            }
        } else if (t == LEV) {
            for (int k = 0; k < 8; k++) {
                int nr = r + DR[k], nc = c + DC[k];
                if (nr < 0 || nr > 7 || nc < 0 || nc > 7) continue;
                int to = nr * 8 + nc;
                uint8_t q = p->b[to];
                if (!q || (pside(q) == en && ptype(q) != LEV))
                    n = push_move(mv, n, sq, to, 0, 0);
            }
        } else if (t == CRA) {
            for (int k = 0; k < 8; k++) {
                int nr = r + KR[k], nc = c + KC[k];
                if (nr < 0 || nr > 7 || nc < 0 || nc > 7) continue;
                int to = nr * 8 + nc;
                uint8_t q = p->b[to];
                if (!q || (pside(q) == en && ptype(q) != LEV))
                    n = push_move(mv, n, sq, to, 0, 0);
            }
        } else {
            int k0 = (t == EEL) ? 4 : 0;
            int k1 = (t == BAR) ? 4 : 8;
            for (int k = k0; k < k1; k++) {
                int nr = r + DR[k], nc = c + DC[k];
                while (nr >= 0 && nr < 8 && nc >= 0 && nc < 8) {
                    int to = nr * 8 + nc;
                    uint8_t q = p->b[to];
                    if (!q) {
                        n = push_move(mv, n, sq, to, 0, 0);
                    } else {
                        if (pside(q) == en && ptype(q) != LEV)
                            n = push_move(mv, n, sq, to, 0, 0);
                        break;
                    }
                    nr += DR[k];
                    nc += DC[k];
                }
            }
        }
    }

    /* Sheltering: the Leviathan on its home square moves two cells towards a Barge. */
    int home = HOME_ROW[s] * 8 + 4;
    if (p->lev[s] == home && !attacked(p, home, en)) {
        int bitL = s == 0 ? 1 : 4, bitR = s == 0 ? 2 : 8;
        if ((p->shelter & bitR) && p->b[home + 3] == mk(BAR, s) &&
            !p->b[home + 1] && !p->b[home + 2] &&
            shelter_path_safe(p, home, home + 2, home + 1, s))
            n = push_move(mv, n, home, home + 2, 2, 0);
        if ((p->shelter & bitL) && p->b[home - 4] == mk(BAR, s) &&
            !p->b[home - 1] && !p->b[home - 2] && !p->b[home - 3] &&
            shelter_path_safe(p, home, home - 2, home - 1, s))
            n = push_move(mv, n, home, home - 2, 2, 0);
    }
    return n;
}

/* Make a move. The caller has checked it is pseudo-legal. */
static Pos make_move(const Pos *p, Move m) {
    Pos q = *p;
    int s = p->side, en = 1 - s;
    uint8_t pc = q.b[m.from];
    int reset = 0;
    q.ep = -1;
    if (m.kind == 2) {
        int from = m.from, landing = m.to;
        int mid = (from + landing) / 2;
        int corner = landing > from ? landing + 1 : landing - 2;
        q.b[from] = 0;
        q.b[landing] = pc;
        q.b[mid] = q.b[corner];
        q.b[corner] = 0;
        q.lev[s] = landing;
        q.shelter &= ~(s == 0 ? 3 : 12);
    } else {
        if (m.kind == 1) {
            int L = p->ep + FWD[en] * 8;
            q.b[L] = 0;
            reset = 1;
        }
        if (q.b[m.to]) reset = 1;
        q.b[m.to] = m.promo ? mk(m.promo, s) : pc;
        q.b[m.from] = 0;
        if (ptype(pc) == LEV) {
            q.lev[s] = m.to;
            q.shelter &= ~(s == 0 ? 3 : 12);
        }
        if (ptype(pc) == MIN) {
            reset = 1;
            if (abs(m.to - m.from) == 16) q.ep = (m.from + m.to) / 2;
        }
    }
    for (int i = 0; i < 4; i++)
        if (m.from == CORNER_SQ[i] || m.to == CORNER_SQ[i]) q.shelter &= ~CORNER_BIT[i];
    q.counter = reset ? 0 : p->counter + 1;
    q.side = en;
    q.hash = hash_of(&q);
    return q;
}

static int is_capture_move(const Pos *p, Move m) {
    return m.kind == 1 || m.promo || p->b[m.to] != 0;
}

/* Legal moves: no move may leave the mover's own Leviathan attacked. */
static int gen_legal(const Pos *p, Move *out) {
    Move mv[MAXMOVES];
    int np = gen_pseudo(p, mv), n = 0;
    for (int i = 0; i < np; i++) {
        Pos q = make_move(p, mv[i]);
        if (!attacked(&q, q.lev[p->side], 1 - p->side)) out[n++] = mv[i];
    }
    return n;
}

/* Legal captures and promotions only (used by quiescence search). */
static int gen_legal_captures(const Pos *p, Move *out) {
    Move mv[MAXMOVES];
    int np = gen_pseudo(p, mv), n = 0;
    for (int i = 0; i < np; i++) {
        if (!is_capture_move(p, mv[i])) continue;
        Pos q = make_move(p, mv[i]);
        if (!attacked(&q, q.lev[p->side], 1 - p->side)) out[n++] = mv[i];
    }
    return n;
}

/* ---------- evaluation (from the side to move) ---------- */

static int eval(const Pos *p) {
    int s = p->side, score = 0;
    for (int sq = 0; sq < 64; sq++) {
        uint8_t pc = p->b[sq];
        if (!pc) continue;
        int t = ptype(pc), side = pside(pc);
        int v = VALUE[t];
        if (t == MIN) {
            int r = sq >> 3;
            int prog = side == 0 ? r - 1 : 6 - r;
            if (prog < 0) prog = 0;
            v += prog * prog * 3;
        }
        score += (side == s) ? v : -v;
    }
    for (int x = 0; x < 2; x++) {
        int L = p->lev[x], r = L >> 3, c = L & 7, freeSq = 0;
        for (int k = 0; k < 8; k++) {
            int nr = r + DR[k], nc = c + DC[k];
            if (nr < 0 || nr > 7 || nc < 0 || nc > 7) continue;
            uint8_t q = p->b[nr * 8 + nc];
            if ((!q || (pside(q) != x && ptype(q) != LEV)) && !attacked(p, nr * 8 + nc, 1 - x)) freeSq++;
        }
        int bonus = freeSq * 12;
        score += (x == s) ? bonus : -bonus;
    }
    if (attacked(p, p->lev[s], 1 - s)) score -= 40;
    if (attacked(p, p->lev[1 - s], s)) score += 40;
    if (score > 20000) score = 20000;
    if (score < -20000) score = -20000;
    return score;
}

/* ---------- search state ---------- */

typedef struct {
    uint64_t key;
    int32_t value;
    int16_t depth;
    uint8_t flag;   /* 0 exact, 1 lower bound, 2 upper bound */
    uint32_t move;
} TTE;

enum { TT_EXACT = 0, TT_LOWER = 1, TT_UPPER = 2 };

static TTE *tt;
static uint32_t killers[128][2];
static uint64_t nodes, nodeLimit;
static int aborted, abortEnabled;
static struct timespec t0;
static double hardMs;

static double elapsed_ms(void) {
    struct timespec now;
    timespec_get(&now, TIME_UTC);
    return (double)(now.tv_sec - t0.tv_sec) * 1000.0 + (double)(now.tv_nsec - t0.tv_nsec) / 1e6;
}

static inline void tick(void) {
    if ((++nodes & 1023) == 0 && abortEnabled) {
        if (nodes > nodeLimit || elapsed_ms() > hardMs) aborted = 1;
    }
}

static inline uint32_t pack_move(Move m) {
    return (uint32_t)m.from | ((uint32_t)m.to << 6) | ((uint32_t)m.promo << 12) | ((uint32_t)m.kind << 16);
}


static int tt_to(int v, int ply) {
    if (v > MATE_BOUND) return v + ply;
    if (v < -MATE_BOUND) return v - ply;
    return v;
}

static int tt_from(int v, int ply) {
    if (v > MATE_BOUND) return v - ply;
    if (v < -MATE_BOUND) return v + ply;
    return v;
}

static int no_trap_material(const Pos *p) {
    /* Neither side has anything but its Leviathan: nobody can trap one. */
    for (int sq = 0; sq < 64; sq++) {
        uint8_t pc = p->b[sq];
        if (pc && ptype(pc) != LEV) return 0;
    }
    return 1;
}

/* Move ordering keys: transposition move, captures by value, promotions, quiet moves. */
static void score_moves(const Pos *p, const Move *mv, int n, uint32_t ttm, int ply, int *keys) {
    for (int i = 0; i < n; i++) {
        Move m = mv[i];
        int k = 0;
        if (ttm && pack_move(m) == ttm) {
            k = 1000000;
        } else if (ply >= 0 && !is_capture_move(p, m) && pack_move(m) == killers[ply][0]) {
            k = 90000;
        } else if (ply >= 0 && !is_capture_move(p, m) && pack_move(m) == killers[ply][1]) {
            k = 89000;
        } else {
            if (m.kind == 1) k = 100000 + VALUE[MIN] * 16;
            else if (p->b[m.to]) k = 100000 + VALUE[ptype(p->b[m.to])] * 16 - VALUE[ptype(p->b[m.from])] / 10;
            if (m.promo) k += 50000 + VALUE[m.promo];
        }
        keys[i] = k;
    }
}

static void select_best(Move *mv, int *keys, int n, int i) {
    int bi = i;
    for (int j = i + 1; j < n; j++)
        if (keys[j] > keys[bi]) bi = j;
    if (bi != i) {
        Move tm = mv[i]; mv[i] = mv[bi]; mv[bi] = tm;
        int tk = keys[i]; keys[i] = keys[bi]; keys[bi] = tk;
    }
}

#define QCAP 6

static int qsearch(const Pos *p, int alpha, int beta, int ply, int qd) {
    tick();
    if (aborted) return 0;
    int s = p->side;
    if (qd >= QCAP) return eval(p);
    int snared = attacked(p, p->lev[s], 1 - s);
    Move lm[MAXMOVES];
    int n, best;
    if (!snared) {
        int stand = eval(p);
        if (stand >= beta) return stand;
        if (stand > alpha) alpha = stand;
        best = stand;
        n = gen_legal_captures(p, lm);
    } else {
        n = gen_legal(p, lm);
        if (n == 0) return -(MATE - ply);
        best = -INF;
    }
    int keys[MAXMOVES];
    score_moves(p, lm, n, 0, -1, keys);
    for (int i = 0; i < n; i++) {
        select_best(lm, keys, n, i);
        Pos c = make_move(p, lm[i]);
        int v = -qsearch(&c, -beta, -alpha, ply + 1, qd + 1);
        if (aborted) return 0;
        if (v > best) {
            best = v;
            if (v > alpha) {
                alpha = v;
                if (v >= beta) break;
            }
        }
    }
    return best;
}

static int negamax(const Pos *p, int depth, int alpha, int beta, int ply) {
    tick();
    if (aborted) return 0;
    if (ply > 0) {
        if (p->counter >= 100) return 0;
        if (no_trap_material(p)) return 0;
    }
    if (depth <= 0) return qsearch(p, alpha, beta, ply, 0);

    TTE *e = &tt[p->hash & TT_MASK];
    uint32_t ttm = 0;
    if (e->key == p->hash) {
        ttm = e->move;
        if (ply > 0 && e->depth >= depth) {
            int v = tt_from(e->value, ply);
            if (e->flag == TT_EXACT) return v;
            if (e->flag == TT_LOWER && v >= beta) return v;
            if (e->flag == TT_UPPER && v <= alpha) return v;
        }
    }

    Move lm[MAXMOVES];
    int n = gen_legal(p, lm);
    if (n == 0) {
        if (attacked(p, p->lev[p->side], 1 - p->side)) return -(MATE - ply);
        return 0;
    }

    int keys[MAXMOVES];
    score_moves(p, lm, n, ttm, ply, keys);
    int origAlpha = alpha, best = -INF;
    uint32_t bestm = 0;
    for (int i = 0; i < n; i++) {
        select_best(lm, keys, n, i);
        Pos c = make_move(p, lm[i]);
        int v = -negamax(&c, depth - 1, -beta, -alpha, ply + 1);
        if (aborted) return 0;
        if (v > best) {
            best = v;
            bestm = pack_move(lm[i]);
            if (v > alpha) {
                alpha = v;
                if (v >= beta) {
                    if (!is_capture_move(p, lm[i]) && bestm != killers[ply][0]) {
                        killers[ply][1] = killers[ply][0];
                        killers[ply][0] = bestm;
                    }
                    break;
                }
            }
        }
    }

    e->key = p->hash;
    e->depth = (int16_t)depth;
    e->value = tt_to(best, ply);
    e->move = bestm;
    e->flag = best <= origAlpha ? TT_UPPER : (best >= beta ? TT_LOWER : TT_EXACT);
    return best;
}

/* ---------- root analysis ---------- */

static void sort_scored(Scored *a, int n) {
    /* Stable insertion sort, best score first. */
    for (int i = 1; i < n; i++) {
        Scored x = a[i];
        int j = i - 1;
        while (j >= 0 && a[j].score < x.score) {
            a[j + 1] = a[j];
            j--;
        }
        a[j + 1] = x;
    }
}

/* Analyse the root: iterative deepening, each root move searched with a full window so
 * its score is exact for the depth reached. Returns the number of legal moves written. */
static int analyze_root(const Pos *root, double ms, Scored *out) {
    Move lm[MAXMOVES];
    int n = gen_legal(root, lm);
    if (n == 0) return 0;

    Scored cur[MAXMOVES], tmp[MAXMOVES], best[MAXMOVES];
    for (int i = 0; i < n; i++) {
        cur[i].m = lm[i];
        cur[i].score = 0;
        best[i] = cur[i];
    }

    timespec_get(&t0, TIME_UTC);
    nodes = 0;
    nodeLimit = (uint64_t)(ms * 400.0);
    hardMs = ms * 0.8;

    for (int depth = 1; depth <= MAXDEPTH; depth++) {
        abortEnabled = depth >= 2;
        aborted = 0;
        for (int i = 0; i < n; i++) {
            Pos c = make_move(root, cur[i].m);
            int v = -negamax(&c, depth - 1, -INF, INF, 1);
            if (aborted) break;
            tmp[i].m = cur[i].m;
            tmp[i].score = v;
        }
        if (aborted) break;
        memcpy(best, tmp, sizeof(Scored) * (size_t)n);
        memcpy(cur, tmp, sizeof(Scored) * (size_t)n);
        sort_scored(cur, n);
        if (n == 1 && depth >= 4) break;
    }
    memcpy(out, best, sizeof(Scored) * (size_t)n);
    sort_scored(out, n);
    return n;
}

/* ---------- notation and position parsing ---------- */

static void fmt_move(char *buf, size_t size, Move m, int side) {
    int f = m.from, t = m.to;
    (void)side;
    int len = snprintf(buf, size, "%d%d-%d%d", (f & 7) + 1, (f >> 3) + 1, (t & 7) + 1, (t >> 3) + 1);
    if (m.promo && (size_t)len + 2 < size) {
        static const char LET[7] = {'?', 'M', 'C', 'E', 'B', 'S', 'L'};
        char L = LET[m.promo];
        buf[len] = '=';
        buf[len + 1] = L;
        buf[len + 2] = 0;
    }
}

static int parse_position(const char *s, Pos *p) {
    char board[128], side[8], flags[16], ep[8];
    long counter = 0;
    if (sscanf(s, "%127s %7s %15s %7s %ld", board, side, flags, ep, &counter) != 5) return 0;
    memset(p, 0, sizeof *p);
    int r = 7, c = 0;
    for (const char *x = board; *x; x++) {
        if (*x == '/') {
            r--;
            c = 0;
            continue;
        }
        if (r < 0 || c > 7) return 0;
        int sq = r * 8 + c;
        if (*x == '.') {
            p->b[sq] = 0;
        } else {
            char u = (char)((*x >= 'a' && *x <= 'z') ? *x - 'a' + 'A' : *x);
            int t;
            switch (u) {
                case 'M': t = MIN; break;
                case 'C': t = CRA; break;
                case 'E': t = EEL; break;
                case 'B': t = BAR; break;
                case 'S': t = SIR; break;
                case 'L': t = LEV; break;
                default: return 0;
            }
            int sd = (*x >= 'a' && *x <= 'z') ? 1 : 0;
            p->b[sq] = mk(t, sd);
            if (t == LEV) p->lev[sd] = sq;
        }
        c++;
    }
    p->side = side[0] == 'I' || side[0] == 'i' ? 1 : 0;
    p->shelter = 0;
    for (const char *x = flags; *x; x++) {
        if (*x == 'A') p->shelter |= 1;
        else if (*x == 'H') p->shelter |= 2;
        else if (*x == 'a') p->shelter |= 4;
        else if (*x == 'h') p->shelter |= 8;
    }
    p->ep = -1;
    if (ep[0] >= '1' && ep[0] <= '8' && ep[1] >= '1' && ep[1] <= '8')
        p->ep = (ep[1] - '1') * 8 + (ep[0] - '1');
    p->counter = (int)counter;
    p->hash = hash_of(p);
    return 1;
}

static void init_tables(void) {
    if (inited) return;
    inited = 1;
    uint64_t x = 0x1234567ULL;
    for (int sq = 0; sq < 64; sq++)
        for (int k = 0; k < 16; k++) ZP[sq][k] = splitmix(&x);
    ZSIDE = splitmix(&x);
    for (int i = 0; i < 16; i++) ZSH[i] = splitmix(&x);
    for (int i = 0; i < 65; i++) ZEP[i] = splitmix(&x);
    tt = calloc((size_t)1 << TT_BITS, sizeof(TTE));
    if (!tt) {
        fprintf(stderr, "out of memory\n");
        exit(1);
    }
}

int main(int argc, char **argv) {
    if (argc != 4 || (strcmp(argv[1], "move") != 0 && strcmp(argv[1], "analyze") != 0)) {
        fprintf(stderr, "usage: engine move|analyze \"<position>\" <ms>\n");
        return 2;
    }
    init_tables();
    Pos p;
    if (!parse_position(argv[2], &p)) {
        fprintf(stderr, "bad position\n");
        return 2;
    }
    double ms = atof(argv[3]);
    if (ms <= 0) ms = 1000;

    Scored res[MAXMOVES];
    int n = analyze_root(&p, ms, res);
    char buf[32];
    if (strcmp(argv[1], "move") == 0) {
        if (n > 0) {
            fmt_move(buf, sizeof buf, res[0].m, p.side);
            printf("%s\n", buf);
        }
    } else {
        for (int i = 0; i < n; i++) {
            fmt_move(buf, sizeof buf, res[i].m, p.side);
            printf("%s %d\n", buf, res[i].score);
        }
    }
    return 0;
}

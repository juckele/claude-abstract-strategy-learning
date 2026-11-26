/* engine.c - Tidecourt engine (C17, standard library only, single thread).
 *
 *   ./engine move    "<position>" <ms>   print the chosen move
 *   ./engine analyze "<position>" <ms>   print every legal move with its score, best first
 *
 * Development helpers (used for testing against the referee):
 *   ./engine legal  "<position>"          legal moves, space separated
 *   ./engine apply  "<position>" <move>   position after a legal move
 *   ./engine status "<position>"          over / draw / loss reasons
 *
 * Search: iterative deepening negamax alpha-beta with a transposition table,
 * killer moves, MVV-LVA ordering, quiescence search over captures (full
 * evasion search while in check), and a bounded check extension. Every root
 * move gets an exact score at the deepest completed iteration (aspiration
 * window, re-searched on failure). The node budget scales with the time given
 * so that `move` and `analyze` reach the same depth; the clock is a backstop.
 *
 * Evaluation: material, minnow advancement and king danger (squares next to
 * our Leviathan that the enemy attacks).
 */
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define MATE 31000 /* forced win scores MATE - ply, forced loss -(MATE - ply) */
#define INF 1000000
#define MAXMOVES 256
#define MAXPLY 128
#define MAXDEPTH 64
#define TT_BITS 20
#define TT_SIZE ((size_t)1 << TT_BITS)

enum { K_NORMAL = 0, K_DOUBLE = 1, K_EP = 2, K_SHELTER = 3 };

typedef struct {
    uint8_t from, to;
    char promo; /* 0 or one of S B E C (upper case) */
    uint8_t kind;
} Move;

typedef struct {
    char b[64];      /* '.' empty, letters: upper = Pearl (side 0), lower = Ink (side 1) */
    int8_t kp[2];    /* Leviathan square per side, -1 if none */
    uint8_t side;    /* side to move */
    uint8_t flags;   /* sheltering rights: 1 = A, 2 = H (Pearl), 4 = a, 8 = h (Ink) */
    int8_t ep;       /* skipped cell of the last two-cell Minnow move, or -1 */
    uint8_t half;    /* turns since a capture or a Minnow move */
    uint64_t hash;
} Pos;

typedef struct {
    uint64_t key;
    int32_t score;
    uint8_t depth;
    uint8_t flag; /* 0 exact, 1 lower bound, 2 upper bound */
    Move mv;
} TTEntry;

typedef struct {
    Move m;
    int score;
} RootMove;

/* ---------- hashing ---------- */

static uint64_t zpiece[64][128], zside, zflag[16], zep[65];
static uint64_t rng_state = 0x2545F4914F6CDD1DULL;

static uint64_t rnd64(void) {
    uint64_t z = (rng_state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

static void init_zobrist(void) {
    for (int i = 0; i < 64; i++)
        for (int j = 0; j < 128; j++) zpiece[i][j] = rnd64();
    zside = rnd64();
    for (int i = 0; i < 16; i++) zflag[i] = rnd64();
    for (int i = 0; i < 65; i++) zep[i] = rnd64();
}

static uint64_t compute_hash(const Pos *p) {
    uint64_t h = 0;
    for (int sq = 0; sq < 64; sq++) h ^= zpiece[sq][(unsigned char)p->b[sq]];
    if (p->side) h ^= zside;
    h ^= zflag[p->flags];
    h ^= zep[p->ep + 1];
    return h;
}

/* ---------- small helpers ---------- */

static inline int side_of(char ch) {
    if (ch == '.') return -1;
    return islower((unsigned char)ch) ? 1 : 0;
}

/* the character for piece type t (upper case letter) owned by side s */
static inline char PC(int s, char t) {
    return s ? (char)tolower((unsigned char)t) : t;
}

static int piece_val(char t) {
    switch (toupper((unsigned char)t)) {
    case 'M': return 100;
    case 'C': return 300;
    case 'E': return 300;
    case 'B': return 500;
    case 'S': return 900;
    default: return 0;
    }
}

static double now_ms(void) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
}

static int sq_row(int sq) { return sq >> 3; }
static int sq_col(int sq) { return sq & 7; }

/* ---------- board mutation with incremental hash ---------- */

static void hset(Pos *p, int sq, char ch) {
    p->hash ^= zpiece[sq][(unsigned char)p->b[sq]] ^ zpiece[sq][(unsigned char)ch];
    p->b[sq] = ch;
}

static void hset_flags(Pos *p, uint8_t nf) {
    p->hash ^= zflag[p->flags] ^ zflag[nf];
    p->flags = nf;
}

static void hset_ep(Pos *p, int ep) {
    p->hash ^= zep[p->ep + 1] ^ zep[ep + 1];
    p->ep = (int8_t)ep;
}

/* sheltering rights lost when a square is vacated, entered or captured on */
static uint8_t flags_clear_sq(uint8_t f, int sq) {
    switch (sq) {
    case 4: return (uint8_t)(f & ~(1 | 2));  /* Pearl Leviathan home */
    case 0: return (uint8_t)(f & ~1);        /* Pearl Barge, column 1 */
    case 7: return (uint8_t)(f & ~2);        /* Pearl Barge, column 8 */
    case 60: return (uint8_t)(f & ~(4 | 8)); /* Ink Leviathan home */
    case 56: return (uint8_t)(f & ~4);       /* Ink Barge, column 1 */
    case 63: return (uint8_t)(f & ~8);       /* Ink Barge, column 8 */
    default: return f;
    }
}

static void apply_move(Pos *p, Move m) {
    int s = p->side, from = m.from, to = m.to;
    char pc = p->b[from];
    int capsq = to;
    if (m.kind == K_EP) capsq = (from & ~7) | (to & 7);
    char cap = p->b[capsq];
    int is_minnow = (pc == 'M' || pc == 'm');
    int bf = 0;
    uint8_t nf = p->flags;

    if (m.kind == K_SHELTER) bf = (to < from) ? (from & ~7) : ((from & ~7) + 7);
    nf = flags_clear_sq(nf, from);
    nf = flags_clear_sq(nf, to);
    nf = flags_clear_sq(nf, capsq);
    if (m.kind == K_SHELTER) nf = flags_clear_sq(nf, bf);

    if (m.kind == K_SHELTER) {
        char bc = p->b[bf];
        int mid = (from + to) / 2;
        hset(p, from, '.');
        hset(p, bf, '.');
        hset(p, mid, bc);
        hset(p, to, pc);
    } else {
        hset(p, from, '.');
        if (m.kind == K_EP) hset(p, capsq, '.');
        hset(p, to, m.promo ? PC(s, m.promo) : pc);
    }
    hset_flags(p, nf);
    if (pc == 'L' || pc == 'l') p->kp[s] = (int8_t)to;
    if (cap == 'L' || cap == 'l') p->kp[1 - s] = -1;
    hset_ep(p, m.kind == K_DOUBLE ? (from + to) / 2 : -1);
    if (cap != '.' || is_minnow) p->half = 0;
    else if (p->half < 200) p->half++;
    p->hash ^= zside;
    p->side = (uint8_t)(1 - s);
}

/* ---------- attacks ---------- */

static const int KN_DR[8] = {2, 2, -2, -2, 1, 1, -1, -1};
static const int KN_DC[8] = {1, -1, 1, -1, 2, -2, 2, -2};
static const int OR_DR[4] = {1, -1, 0, 0}, OR_DC[4] = {0, 0, 1, -1};
static const int DG_DR[4] = {1, 1, -1, -1}, DG_DC[4] = {1, -1, 1, -1};
static const int KG_DR[8] = {1, 1, 1, 0, 0, -1, -1, -1};
static const int KG_DC[8] = {1, 0, -1, 1, -1, 1, 0, -1};

/* can a creature of side `by` move onto square sq (capturing whatever is there)? */
static int attacked(const Pos *p, int sq, int by) {
    if (sq < 0) return 0;
    int r = sq_row(sq), c = sq_col(sq);
    const char *b = p->b;

    int mr = (by == 0) ? r - 1 : r + 1; /* Minnows capture diagonally forward */
    if (mr >= 0 && mr < 8) {
        char m = PC(by, 'M');
        if (c > 0 && b[mr * 8 + c - 1] == m) return 1;
        if (c < 7 && b[mr * 8 + c + 1] == m) return 1;
    }
    char L = PC(by, 'L');
    for (int d = 0; d < 8; d++) {
        int nr = r + KG_DR[d], nc = c + KG_DC[d];
        if (nr < 0 || nr > 7 || nc < 0 || nc > 7) continue;
        if (b[nr * 8 + nc] == L) return 1;
    }
    char C = PC(by, 'C');
    for (int d = 0; d < 8; d++) {
        int nr = r + KN_DR[d], nc = c + KN_DC[d];
        if (nr < 0 || nr > 7 || nc < 0 || nc > 7) continue;
        if (b[nr * 8 + nc] == C) return 1;
    }
    char B = PC(by, 'B'), E = PC(by, 'E'), S = PC(by, 'S');
    for (int d = 0; d < 4; d++) {
        for (int k = 1;; k++) {
            int nr = r + OR_DR[d] * k, nc = c + OR_DC[d] * k;
            if (nr < 0 || nr > 7 || nc < 0 || nc > 7) break;
            char ch = b[nr * 8 + nc];
            if (ch != '.') {
                if (ch == B || ch == S) return 1;
                break;
            }
        }
    }
    for (int d = 0; d < 4; d++) {
        for (int k = 1;; k++) {
            int nr = r + DG_DR[d] * k, nc = c + DG_DC[d] * k;
            if (nr < 0 || nr > 7 || nc < 0 || nc > 7) break;
            char ch = b[nr * 8 + nc];
            if (ch != '.') {
                if (ch == E || ch == S) return 1;
                break;
            }
        }
    }
    return 0;
}

/* ---------- move generation ---------- */

static void add_move(Move *out, int *n, int from, int to, char promo, int kind) {
    Move m;
    m.from = (uint8_t)from;
    m.to = (uint8_t)to;
    m.promo = promo;
    m.kind = (uint8_t)kind;
    out[(*n)++] = m;
}

static void add_promos(Move *out, int *n, int from, int to) {
    static const char P[4] = {'S', 'B', 'E', 'C'};
    for (int i = 0; i < 4; i++) add_move(out, n, from, to, P[i], K_NORMAL);
}

/* sliding (steps = 7) or single-step (steps = 1) moves along direction list */
static int gen_dirs(const Pos *p, int sq, const int *dr, const int *dc, int nd, int steps,
                    int capsonly, Move *out, int n) {
    int s = p->side, r = sq_row(sq), c = sq_col(sq);
    for (int d = 0; d < nd; d++) {
        for (int k = 1; k <= steps; k++) {
            int nr = r + dr[d] * k, nc = c + dc[d] * k;
            if (nr < 0 || nr > 7 || nc < 0 || nc > 7) break;
            int t = nr * 8 + nc;
            char tc = p->b[t];
            if (tc == '.') {
                if (!capsonly) add_move(out, &n, sq, t, 0, K_NORMAL);
                continue;
            }
            if (side_of(tc) != s) add_move(out, &n, sq, t, 0, K_NORMAL);
            break;
        }
    }
    return n;
}

static int gen_pseudo(const Pos *p, Move *out, int capsonly) {
    int n = 0, s = p->side;
    for (int sq = 0; sq < 64; sq++) {
        char ch = p->b[sq];
        if (ch == '.' || side_of(ch) != s) continue;
        int r = sq_row(sq), c = sq_col(sq);
        char t = (char)toupper((unsigned char)ch);
        switch (t) {
        case 'B':
            n = gen_dirs(p, sq, OR_DR, OR_DC, 4, 7, capsonly, out, n);
            break;
        case 'E':
            n = gen_dirs(p, sq, DG_DR, DG_DC, 4, 7, capsonly, out, n);
            break;
        case 'S':
            n = gen_dirs(p, sq, KG_DR, KG_DC, 8, 7, capsonly, out, n);
            break;
        case 'L':
            n = gen_dirs(p, sq, KG_DR, KG_DC, 8, 1, capsonly, out, n);
            break;
        case 'C':
            n = gen_dirs(p, sq, KN_DR, KN_DC, 8, 1, capsonly, out, n);
            break;
        case 'M': {
            int f = (s == 0) ? 1 : -1;
            int start = (s == 0) ? 1 : 6;
            int last = (s == 0) ? 7 : 0;
            int nr = r + f;
            if (nr < 0 || nr > 7) break;
            int one = nr * 8 + c;
            if (p->b[one] == '.') {
                if (nr == last) add_promos(out, &n, sq, one);
                else if (!capsonly) add_move(out, &n, sq, one, 0, K_NORMAL);
                if (!capsonly && r == start && p->b[(r + 2 * f) * 8 + c] == '.')
                    add_move(out, &n, sq, (r + 2 * f) * 8 + c, 0, K_DOUBLE);
            }
            for (int dc = -1; dc <= 1; dc += 2) {
                int nc = c + dc;
                if (nc < 0 || nc > 7) continue;
                int tt = nr * 8 + nc;
                char tc = p->b[tt];
                if (tc != '.' && side_of(tc) != s) {
                    if (nr == last) add_promos(out, &n, sq, tt);
                    else add_move(out, &n, sq, tt, 0, K_NORMAL);
                }
            }
            /* wake bite: an enemy Minnow beside a two-cell landing eats the skipped Minnow */
            if (p->ep >= 0 && sq_row(p->ep) == nr) {
                int ec = sq_col(p->ep);
                if (ec - c == 1 || c - ec == 1) {
                    if (p->b[r * 8 + ec] == PC(1 - s, 'M'))
                        add_move(out, &n, sq, p->ep, 0, K_EP);
                }
            }
            break;
        }
        default:
            break;
        }
    }
    return n;
}

/* sheltering: Leviathan two cells along its home row towards a Barge */
static int gen_shelter(const Pos *p, Move *out, int n) {
    int s = p->side;
    int hr = (s == 0) ? 0 : 7;
    int lsq = hr * 8 + 4;
    if (p->b[lsq] != PC(s, 'L')) return n;
    if (attacked(p, lsq, 1 - s)) return n; /* Leviathan may not be snared */
    Pos tmp = *p;
    tmp.b[lsq] = '.';
    char B = PC(s, 'B');
    int lflag = (s == 0) ? 1 : 4, rflag = (s == 0) ? 2 : 8;

    /* towards column 1: Leviathan to column 3, Barge to column 4 */
    if ((p->flags & lflag) && p->b[hr * 8] == B && p->b[hr * 8 + 1] == '.' &&
        p->b[hr * 8 + 2] == '.' && p->b[hr * 8 + 3] == '.') {
        if (!attacked(&tmp, hr * 8 + 3, 1 - s) && !attacked(&tmp, hr * 8 + 2, 1 - s))
            add_move(out, &n, lsq, hr * 8 + 2, 0, K_SHELTER);
    }
    /* towards column 8: Leviathan to column 7, Barge to column 6 */
    if ((p->flags & rflag) && p->b[hr * 8 + 7] == B && p->b[hr * 8 + 5] == '.' &&
        p->b[hr * 8 + 6] == '.') {
        if (!attacked(&tmp, hr * 8 + 5, 1 - s) && !attacked(&tmp, hr * 8 + 6, 1 - s))
            add_move(out, &n, lsq, hr * 8 + 6, 0, K_SHELTER);
    }
    return n;
}

/* legal moves (capsonly: only captures and promotions, used in quiescence) */
static int gen_legal(const Pos *p, Move *out, int capsonly) {
    int s = p->side;
    if (p->kp[s] < 0) return 0;
    Move ps[MAXMOVES];
    int n = gen_pseudo(p, ps, capsonly);
    if (!capsonly) n = gen_shelter(p, ps, n);
    int k = 0;
    for (int i = 0; i < n; i++) {
        Pos c = *p;
        apply_move(&c, ps[i]);
        if (!attacked(&c, c.kp[s], 1 - s)) out[k++] = ps[i];
    }
    return k;
}

/* ---------- evaluation and draws ---------- */

/* score from the side to move's point of view, hundredths of a Minnow */
static int evaluate(const Pos *p) {
    int v = 0;
    for (int s = 0; s < 2; s++) {
        /* king danger: enemy-attacked squares next to our Leviathan */
        int ksq = p->kp[s];
        if (ksq < 0) continue;
        int r = sq_row(ksq), c = sq_col(ksq), pen = 0;
        for (int d = 0; d < 8; d++) {
            int nr = r + KG_DR[d], nc = c + KG_DC[d];
            if (nr < 0 || nr > 7 || nc < 0 || nc > 7) continue;
            if (attacked(p, nr * 8 + nc, 1 - s)) pen += 12;
        }
        v += (s == p->side) ? -pen : pen;
    }
    for (int sq = 0; sq < 64; sq++) {
        char ch = p->b[sq];
        if (ch == '.') continue;
        int s = side_of(ch);
        char t = (char)toupper((unsigned char)ch);
        int val = piece_val(t);
        if (t == 'M') {
            int r = sq_row(sq);
            int adv = (s == 0) ? r - 1 : 6 - r;
            if (adv < 0) adv = 0;
            val += 10 * adv + (adv >= 4 ? 20 : 0);
        }
        v += (s == p->side) ? val : -val;
    }
    return v;
}

/* the referee's draw for lack of trappers: no Barge, Siren or Minnow on the
   board and at most one creature other than a Leviathan */
static int insufficient(const Pos *p) {
    int others = 0;
    for (int sq = 0; sq < 64; sq++) {
        char ch = p->b[sq];
        if (ch == '.') continue;
        char t = (char)toupper((unsigned char)ch);
        if (t == 'L') continue;
        if (t == 'B' || t == 'S' || t == 'M') return 0;
        others++;
    }
    return others <= 1;
}

/* ---------- search ---------- */

static TTEntry *tt;
static uint64_t nodes;
static int stop;
static double stop_time;
static uint64_t node_budget;
static Move killers[MAXPLY][2];

static int score_to_tt(int v, int ply) {
    if (v >= MATE - 1000) return v + ply;
    if (v <= -(MATE - 1000)) return v - ply;
    return v;
}

static int score_from_tt(int v, int ply) {
    if (v >= MATE - 1000) return v - ply;
    if (v <= -(MATE - 1000)) return v + ply;
    return v;
}

static int same_move(Move a, Move b) {
    return a.from == b.from && a.to == b.to && a.promo == b.promo && a.kind == b.kind;
}

static void order_moves(const Pos *p, Move *mv, int n, Move ttmv, int ply) {
    int sc[MAXMOVES];
    for (int i = 0; i < n; i++) {
        Move m = mv[i];
        int v = 0;
        if (same_move(m, ttmv)) {
            v = 10000000;
        } else {
            char victim = (m.kind == K_EP) ? 'M' : p->b[m.to];
            char attacker = p->b[m.from];
            if (victim != '.') {
                v = 1000000 + piece_val(victim) * 16 - piece_val(attacker) / 16;
            } else if (m.kind == K_SHELTER) {
                v = 5000;
            } else if (m.promo) {
                v = 900000;
            } else if (ply < MAXPLY && (same_move(killers[ply][0], m) || same_move(killers[ply][1], m))) {
                v = 500000;
            }
        }
        sc[i] = v;
    }
    /* selection sort, best first */
    for (int i = 0; i < n; i++) {
        int best = i;
        for (int j = i + 1; j < n; j++)
            if (sc[j] > sc[best]) best = j;
        if (best != i) {
            Move tm = mv[i];
            mv[i] = mv[best];
            mv[best] = tm;
            int ts = sc[i];
            sc[i] = sc[best];
            sc[best] = ts;
        }
    }
}

static int qsearch(const Pos *p, int alpha, int beta, int ply) {
    if (stop) return 0;
    if ((++nodes & 1023) == 0 && (nodes > node_budget || now_ms() > stop_time)) stop = 1;
    if (stop) return 0;
    int s = p->side;
    if (p->kp[s] < 0) return -(MATE - ply);
    if (p->kp[1 - s] < 0) return MATE - ply;
    if (p->half >= 100 || insufficient(p)) return 0;
    if (ply >= MAXPLY - 1) return evaluate(p);

    int inchk = attacked(p, p->kp[s], 1 - s);
    Move mv[MAXMOVES];
    int n;
    int best;
    if (!inchk) {
        int stand = evaluate(p);
        if (stand >= beta) return stand;
        if (stand > alpha) alpha = stand;
        best = stand;
        n = gen_legal(p, mv, 1);
    } else {
        n = gen_legal(p, mv, 0);
        if (n == 0) return -(MATE - ply);
        best = -INF;
    }
    order_moves(p, mv, n, (Move){0, 0, 0, 0}, ply);
    for (int i = 0; i < n; i++) {
        Pos c = *p;
        apply_move(&c, mv[i]);
        int v = -qsearch(&c, -beta, -alpha, ply + 1);
        if (stop) return 0;
        if (v > best) best = v;
        if (v > alpha) {
            alpha = v;
            if (alpha >= beta) break;
        }
    }
    return best;
}

static int search(const Pos *p, int depth, int alpha, int beta, int ply) {
    if (stop) return 0;
    if ((++nodes & 1023) == 0 && (nodes > node_budget || now_ms() > stop_time)) stop = 1;
    if (stop) return 0;
    int s = p->side;
    if (p->kp[s] < 0) return -(MATE - ply);
    if (p->kp[1 - s] < 0) return MATE - ply;
    if (p->half >= 100 || insufficient(p)) return 0;
    if (depth > 0 && ply < 16 && attacked(p, p->kp[s], 1 - s)) depth++; /* check extension */
    if (depth <= 0 || ply >= MAXPLY - 1) return qsearch(p, alpha, beta, ply);

    Move ttmv = {0, 0, 0, 0};
    TTEntry *e = &tt[p->hash & (TT_SIZE - 1)];
    if (e->key == p->hash) {
        ttmv = e->mv;
        if (e->depth >= depth) {
            int sc = score_from_tt(e->score, ply);
            if (e->flag == 0) return sc;
            if (e->flag == 1 && sc >= beta) return sc;
            if (e->flag == 2 && sc <= alpha) return sc;
        }
    }

    Move mv[MAXMOVES];
    int n = gen_legal(p, mv, 0);
    if (n == 0) return attacked(p, p->kp[s], 1 - s) ? -(MATE - ply) : 0;
    order_moves(p, mv, n, ttmv, ply);

    int oldalpha = alpha;
    int best = -INF;
    Move bestmv = mv[0];
    for (int i = 0; i < n; i++) {
        Pos c = *p;
        apply_move(&c, mv[i]);
        int v = -search(&c, depth - 1, -beta, -alpha, ply + 1);
        if (stop) return 0;
        if (v > best) {
            best = v;
            bestmv = mv[i];
        }
        if (v > alpha) {
            alpha = v;
            if (alpha >= beta) {
                if (mv[i].kind != K_EP && p->b[mv[i].to] == '.' && ply < MAXPLY) {
                    if (!same_move(killers[ply][0], mv[i])) {
                        killers[ply][1] = killers[ply][0];
                        killers[ply][0] = mv[i];
                    }
                }
                break;
            }
        }
    }

    e->key = p->hash;
    e->depth = (uint8_t)depth;
    e->score = score_to_tt(best, ply);
    e->flag = (best <= oldalpha) ? 2 : (best >= beta ? 1 : 0);
    e->mv = bestmv;
    return best;
}

/* Scores every legal move exactly at the deepest completed iteration.
   Returns the number of moves, sorted best first in res. */
static int analyze_root(const Pos *root, double ms, RootMove *res) {
    Move mv[MAXMOVES];
    int n = gen_legal(root, mv, 0);
    if (n == 0) return 0;
    RootMove cur[MAXMOVES];
    for (int i = 0; i < n; i++) {
        cur[i].m = mv[i];
        cur[i].score = 0;
    }
    double t0 = now_ms();
    double deadline = t0 + ms * 0.6;
    nodes = 0;
    stop = 0;
    /* Deterministic budget (nodes scale with ms), so `move` and `analyze` on the
       same position reach the same depth. The wall clock is only a backstop. */
    uint64_t budget = (uint64_t)(ms * 1500.0);
    memset(killers, 0, sizeof killers);
    int have = 0;

    for (int depth = 1; depth <= MAXDEPTH; depth++) {
        if (depth == 1) {
            node_budget = UINT64_MAX;
            stop_time = 1e30;
        } else {
            if (nodes > budget) break;
            node_budget = budget;
            stop_time = deadline;
        }
        int sc[MAXMOVES];
        int ok = 1;
        for (int i = 0; i < n && ok; i++) {
            Pos c = *root;
            apply_move(&c, cur[i].m);
            int v;
            if (have) {
                int a = cur[i].score - 40, b = cur[i].score + 40;
                v = -search(&c, depth - 1, -b, -a, 1);
                if (stop) { ok = 0; break; }
                if (v <= a || v >= b) {
                    v = -search(&c, depth - 1, -INF, INF, 1);
                    if (stop) { ok = 0; break; }
                }
            } else {
                v = -search(&c, depth - 1, -INF, INF, 1);
                if (stop) { ok = 0; break; }
            }
            sc[i] = v;
        }
        if (!ok) break;
        for (int i = 0; i < n; i++) cur[i].score = sc[i];
        /* stable insertion sort, best first */
        for (int i = 1; i < n; i++) {
            RootMove x = cur[i];
            int j = i - 1;
            while (j >= 0 && cur[j].score < x.score) {
                cur[j + 1] = cur[j];
                j--;
            }
            cur[j + 1] = x;
        }
        have = 1;
#ifdef TIDE_DEBUG
        fprintf(stderr, "depth %d nodes %llu time %.0f\n", depth, (unsigned long long)nodes, now_ms() - t0);
#endif
        if (now_ms() > deadline) break;
    }
    for (int i = 0; i < n; i++) res[i] = cur[i];
    return n;
}

/* ---------- text formats ---------- */

static void sq_name(int sq, char *buf) {
    buf[0] = (char)('1' + sq_col(sq));
    buf[1] = (char)('1' + sq_row(sq));
}

static void move_str(Move m, char *buf) {
    sq_name(m.from, buf);
    buf[2] = '-';
    sq_name(m.to, buf + 3);
    if (m.promo) {
        buf[5] = '=';
        buf[6] = m.promo;
        buf[7] = '\0';
    } else {
        buf[5] = '\0';
    }
}

static void pos_str(const Pos *p, char *buf) {
    int k = 0;
    for (int r = 7; r >= 0; r--) {
        for (int c = 0; c < 8; c++) buf[k++] = p->b[r * 8 + c];
        if (r > 0) buf[k++] = '/';
    }
    buf[k++] = ' ';
    buf[k++] = p->side ? 'I' : 'P';
    buf[k++] = ' ';
    if (!p->flags) {
        buf[k++] = '-';
    } else {
        if (p->flags & 1) buf[k++] = 'A';
        if (p->flags & 2) buf[k++] = 'H';
        if (p->flags & 4) buf[k++] = 'a';
        if (p->flags & 8) buf[k++] = 'h';
    }
    buf[k++] = ' ';
    if (p->ep < 0) {
        buf[k++] = '-';
    } else {
        sq_name(p->ep, buf + k);
        k += 2;
    }
    k += sprintf(buf + k, " %d", (int)p->half);
    buf[k] = '\0';
}

/* returns 0 on success */
static int parse_pos(const char *s, Pos *p) {
    char rows[128], side[4], flags[8], ep[8];
    int half = 0;
    if (sscanf(s, "%127s %3s %7s %7s %d", rows, side, flags, ep, &half) != 5) return -1;
    memset(p, 0, sizeof *p);
    int r = 7, c = 0;
    for (const char *q = rows; *q; q++) {
        if (*q == '/') {
            if (c != 8 || r == 0) return -1;
            r--;
            c = 0;
            continue;
        }
        if (c >= 8) return -1;
        char ch = *q;
        if (ch != '.' && !strchr("LSBECMlsbecm", ch)) return -1;
        p->b[r * 8 + c] = ch;
        c++;
    }
    if (r != 0 || c != 8) return -1;
    if (side[0] == 'P' || side[0] == 'p') p->side = 0;
    else if (side[0] == 'I' || side[0] == 'i') p->side = 1;
    else return -1;
    p->flags = 0;
    if (flags[0] != '-') {
        for (const char *q = flags; *q; q++) {
            if (*q == 'A') p->flags |= 1;
            else if (*q == 'H') p->flags |= 2;
            else if (*q == 'a') p->flags |= 4;
            else if (*q == 'h') p->flags |= 8;
        }
    }
    p->ep = -1;
    if (ep[0] != '-') {
        if (ep[0] < '1' || ep[0] > '8' || ep[1] < '1' || ep[1] > '8') return -1;
        p->ep = (int8_t)((ep[1] - '1') * 8 + (ep[0] - '1'));
    }
    p->half = (uint8_t)(half < 0 ? 0 : (half > 200 ? 200 : half));
    p->kp[0] = p->kp[1] = -1;
    for (int sq = 0; sq < 64; sq++) {
        if (p->b[sq] == 'L') p->kp[0] = (int8_t)sq;
        if (p->b[sq] == 'l') p->kp[1] = (int8_t)sq;
    }
    p->hash = compute_hash(p);
    return 0;
}

/* ---------- main ---------- */

static void usage(void) {
    fprintf(stderr,
            "usage: engine move \"<position>\" <ms>\n"
            "       engine analyze \"<position>\" <ms>\n");
}

int main(int argc, char **argv) {
    if (argc < 3) {
        usage();
        return 2;
    }
    init_zobrist();
    Pos p;
    if (parse_pos(argv[2], &p) != 0) {
        fprintf(stderr, "bad position\n");
        return 2;
    }
    const char *cmd = argv[1];
    char buf[64], buf2[64];

    if (strcmp(cmd, "move") == 0 || strcmp(cmd, "analyze") == 0) {
        double ms = (argc > 3) ? atof(argv[3]) : 1000.0;
        tt = calloc(TT_SIZE, sizeof *tt);
        if (!tt) return 1;
        RootMove res[MAXMOVES];
        int n = analyze_root(&p, ms, res);
        if (strcmp(cmd, "move") == 0) {
            if (n > 0) {
                move_str(res[0].m, buf);
                printf("%s\n", buf);
            }
        } else {
            for (int i = 0; i < n; i++) {
                move_str(res[i].m, buf);
                printf("%s %d\n", buf, res[i].score);
            }
        }
        free(tt);
        return 0;
    }
    if (strcmp(cmd, "legal") == 0) {
        Move mv[MAXMOVES];
        int n = gen_legal(&p, mv, 0);
        for (int i = 0; i < n; i++) {
            move_str(mv[i], buf);
            printf(i ? " %s" : "%s", buf);
        }
        printf("\n");
        return 0;
    }
    if (strcmp(cmd, "apply") == 0 && argc > 3) {
        Move mv[MAXMOVES];
        int n = gen_legal(&p, mv, 0);
        for (int i = 0; i < n; i++) {
            move_str(mv[i], buf);
            if (strcmp(buf, argv[3]) == 0) {
                apply_move(&p, mv[i]);
                pos_str(&p, buf2);
                printf("%s\n", buf2);
                return 0;
            }
        }
        printf("illegal\n");
        return 1;
    }
    if (strcmp(cmd, "status") == 0) {
        int s = p.side;
        Move mv[MAXMOVES];
        int n = gen_legal(&p, mv, 0);
        if (p.kp[1 - s] < 0) printf("over: win for side to move\n");
        else if (p.kp[s] < 0) printf("over: loss for side to move\n");
        else if (p.half >= 100) printf("over: draw (fifty turns)\n");
        else if (insufficient(&p)) printf("over: draw (insufficient)\n");
        else if (n == 0) printf(attacked(&p, p.kp[s], 1 - s) ? "over: loss (no move, snared)\n"
                                                            : "over: draw (no move)\n");
        else printf("not over\n");
        return 0;
    }
    usage();
    return 2;
}

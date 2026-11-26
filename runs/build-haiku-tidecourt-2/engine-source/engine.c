/* Tidecourt engine: legal move generation, alpha-beta search with
 * iterative deepening, and exact root scores for every legal move.
 *
 *   engine move    "<position>" <ms>   print the chosen move
 *   engine analyze "<position>" <ms>   print every legal move with its score
 *   engine status  "<position>"        print game status (testing aid)
 */
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define WIN 32000
#define INF 1000000
#define MAXMOVES 256
#define MAXD 64
#define TTBITS 20
#define TTSIZE (1u << TTBITS)
#define TTMASK (TTSIZE - 1)
#define MATE_BAND 1000
#define MOB_W 1

enum { T_L = 1, T_S = 2, T_B = 3, T_E = 4, T_C = 5, T_M = 6 };
static const char TLET[] = " LSBECM";
enum { KN = 0, KDBL = 1, KEP = 2, KSH = 3 };
/* castling-style flags: barge on column 1 / column 8, for Pearl (upper) and Ink (lower) */
enum { CA = 1, CH = 2, Ca = 4, Ch = 8 };
enum { TT_EXACT = 0, TT_LOWER = 1, TT_UPPER = 2 };

/* material in hundredths of a Minnow; the Leviathan itself counts nothing (eating it wins) */
static const int VAL[8] = {0, 0, 900, 500, 300, 300, 100, 0};

/* directions: 0-3 orthogonal, 4-7 diagonal */
static const int DC[8] = {1, -1, 0, 0, 1, 1, -1, -1};
static const int DR[8] = {0, 0, 1, -1, 1, -1, 1, -1};
static const int JC[8] = {1, 2, -1, -2, 1, 2, -1, -2};
static const int JR[8] = {2, 1, 2, 1, -2, -1, -2, -1};

typedef struct {
  uint8_t b[64]; /* square = row*8 + col, row 0 = rank 1, col 0 = column 1 */
  int stm;       /* 0 Pearl, 1 Ink */
  int castle;    /* CA CH Ca Ch */
  int ep;        /* skipped square of a double Minnow move, or -1 */
  int halfc;     /* turns since a capture or a Minnow move */
} Pos;

typedef struct {
  uint8_t from, to, promo, kind;
} Move;

typedef struct {
  uint64_t key;
  int32_t score;
  int16_t depth;
  uint8_t flag;
  uint8_t hasmove;
  Move mv;
} TTE;

typedef struct {
  Move m;
  int score;
  int win; /* move eats the enemy Leviathan */
  char str[16];
} Root;

static TTE *tt;
static Move killers[128][2];
static uint64_t zob[64][16], zstm, zep[65], zcas[16];
static double deadline;
static int stop_allowed = 0, stop = 0;
static uint64_t nodes = 0;

static double now_ms(void) {
  struct timespec ts;
  timespec_get(&ts, TIME_UTC);
  return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
}

static inline int ptype(int pc) { return pc & 7; }
static inline int pside(int pc) { return pc >> 3; }

static uint64_t splitmix(uint64_t *x) {
  uint64_t z = (*x += 0x9E3779B97F4A7C15ULL);
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
  return z ^ (z >> 31);
}

static void init_zobrist(void) {
  uint64_t x = 12345;
  for (int s = 0; s < 64; s++)
    for (int k = 0; k < 16; k++) zob[s][k] = splitmix(&x);
  zstm = splitmix(&x);
  for (int i = 0; i < 65; i++) zep[i] = splitmix(&x);
  for (int i = 0; i < 16; i++) zcas[i] = splitmix(&x);
}

static uint64_t hashpos(const Pos *p) {
  uint64_t h = 0;
  for (int s = 0; s < 64; s++)
    if (p->b[s]) h ^= zob[s][p->b[s]];
  if (p->stm) h ^= zstm;
  h ^= zep[p->ep + 1];
  h ^= zcas[p->castle];
  return h;
}

/* ---------- position I/O ---------- */

static int letter_type(int u) {
  switch (u) {
    case 'L': return T_L;
    case 'S': return T_S;
    case 'B': return T_B;
    case 'E': return T_E;
    case 'C': return T_C;
    case 'M': return T_M;
  }
  return 0;
}

static int parse_pos(const char *s, Pos *p) {
  memset(p, 0, sizeof *p);
  p->ep = -1;
  const char *q = s;
  for (int r = 7; r >= 0; r--) {
    for (int c = 0; c < 8; c++) {
      char ch = *q;
      if (!ch) return 0;
      q++;
      if (ch == '.') { p->b[r * 8 + c] = 0; continue; }
      int sd = islower((unsigned char)ch) ? 1 : 0;
      int tp = letter_type(toupper((unsigned char)ch));
      if (!tp) return 0;
      p->b[r * 8 + c] = (uint8_t)((sd << 3) | tp);
    }
    if (r > 0) {
      if (*q != '/') return 0;
      q++;
    }
  }
  char sidec[8] = {0}, fl[16] = {0}, ep[16] = {0};
  int hc = 0;
  if (sscanf(q, "%7s %15s %15s %d", sidec, fl, ep, &hc) != 4) return 0;
  p->stm = (sidec[0] == 'I' || sidec[0] == 'i') ? 1 : 0;
  for (const char *x = fl; *x; x++) {
    switch (*x) {
      case 'A': p->castle |= CA; break;
      case 'H': p->castle |= CH; break;
      case 'a': p->castle |= Ca; break;
      case 'h': p->castle |= Ch; break;
      default: break;
    }
  }
  if (ep[0] != '-' && ep[0] && ep[1])
    p->ep = (ep[1] - '1') * 8 + (ep[0] - '1');
  p->halfc = hc;
  return 1;
}

static void mstr(Move m, char *out) {
  int n = sprintf(out, "%c%c-%c%c", '1' + (m.from & 7), '1' + (m.from >> 3),
                  '1' + (m.to & 7), '1' + (m.to >> 3));
  if (m.promo) sprintf(out + n, "=%c", TLET[m.promo]);
}

/* ---------- attacks ---------- */

static int ray_hits(const Pos *p, int s, int dc, int dr, int t) {
  int c = (s & 7) + dc, r = (s >> 3) + dr;
  while (c >= 0 && c < 8 && r >= 0 && r < 8) {
    int u = r * 8 + c;
    if (u == t) return 1;
    if (p->b[u]) return 0;
    c += dc;
    r += dr;
  }
  return 0;
}

/* Could a creature of side `by` eat a creature standing on square t? */
static int attacked(const Pos *p, int t, int by) {
  int tc = t & 7, tr = t >> 3;
  for (int s = 0; s < 64; s++) {
    int pc = p->b[s];
    if (!pc || pside(pc) != by) continue;
    int sc = s & 7, sr = s >> 3;
    int k;
    switch (ptype(pc)) {
      case T_M: {
        int f = by == 0 ? 1 : -1;
        if (tr == sr + f && (tc == sc - 1 || tc == sc + 1)) return 1;
        break;
      }
      case T_B:
        for (k = 0; k < 4; k++)
          if (ray_hits(p, s, DC[k], DR[k], t)) return 1;
        break;
      case T_E:
        for (k = 4; k < 8; k++)
          if (ray_hits(p, s, DC[k], DR[k], t)) return 1;
        break;
      case T_S:
        for (k = 0; k < 8; k++)
          if (ray_hits(p, s, DC[k], DR[k], t)) return 1;
        break;
      case T_C: {
        int dc = abs(tc - sc), dr = abs(tr - sr);
        if ((dc == 1 && dr == 2) || (dc == 2 && dr == 1)) return 1;
        break;
      }
      case T_L: {
        int dc = abs(tc - sc), dr = abs(tr - sr);
        if (dc <= 1 && dr <= 1 && (dc || dr)) return 1;
        break;
      }
    }
  }
  return 0;
}

static int findlev(const Pos *p, int side) {
  int want = (side << 3) | T_L;
  for (int s = 0; s < 64; s++)
    if (p->b[s] == want) return s;
  return -1;
}

/* ---------- move generation (pseudo-legal, plus sheltering) ---------- */

static inline int addm(Move *mv, int n, int from, int to, int promo, int kind) {
  Move m;
  m.from = (uint8_t)from;
  m.to = (uint8_t)to;
  m.promo = (uint8_t)promo;
  m.kind = (uint8_t)kind;
  mv[n] = m;
  return n + 1;
}

static int gen(const Pos *p, Move *mv) {
  int n = 0, me = p->stm, en = 1 - me;
  int f = me == 0 ? 1 : -1;
  int startr = me == 0 ? 1 : 6, lastr = me == 0 ? 7 : 0;
  for (int s = 0; s < 64; s++) {
    int pc = p->b[s];
    if (!pc || pside(pc) != me) continue;
    int c = s & 7, r = s >> 3;
    int tp = ptype(pc);
    switch (tp) {
      case T_B:
      case T_E:
      case T_S: {
        int k0 = tp == T_E ? 4 : 0;
        int k1 = tp == T_B ? 4 : 8;
        for (int k = k0; k < k1; k++) {
          int cc = c + DC[k], rr = r + DR[k];
          while (cc >= 0 && cc < 8 && rr >= 0 && rr < 8) {
            int t = rr * 8 + cc, tq = p->b[t];
            if (!tq) {
              n = addm(mv, n, s, t, 0, KN);
            } else {
              if (pside(tq) != me) n = addm(mv, n, s, t, 0, KN);
              break;
            }
            cc += DC[k];
            rr += DR[k];
          }
        }
        break;
      }
      case T_C:
        for (int k = 0; k < 8; k++) {
          int cc = c + JC[k], rr = r + JR[k];
          if (cc < 0 || cc > 7 || rr < 0 || rr > 7) continue;
          int t = rr * 8 + cc, tq = p->b[t];
          if (!tq || pside(tq) != me) n = addm(mv, n, s, t, 0, KN);
        }
        break;
      case T_L:
        for (int k = 0; k < 8; k++) {
          int cc = c + DC[k], rr = r + DR[k];
          if (cc < 0 || cc > 7 || rr < 0 || rr > 7) continue;
          int t = rr * 8 + cc, tq = p->b[t];
          if (!tq || pside(tq) != me) n = addm(mv, n, s, t, 0, KN);
        }
        break;
      case T_M: {
        int rr = r + f;
        if (rr < 0 || rr > 7) break;
        int t = rr * 8 + c;
        if (!p->b[t]) {
          if (rr == lastr) {
            n = addm(mv, n, s, t, T_S, KN);
            n = addm(mv, n, s, t, T_B, KN);
            n = addm(mv, n, s, t, T_E, KN);
            n = addm(mv, n, s, t, T_C, KN);
          } else {
            n = addm(mv, n, s, t, 0, KN);
          }
          if (r == startr) {
            int t2 = (r + 2 * f) * 8 + c;
            if (!p->b[t2]) n = addm(mv, n, s, t2, 0, KDBL);
          }
        }
        for (int dc = -1; dc <= 1; dc += 2) {
          int cc = c + dc;
          if (cc < 0 || cc > 7) continue;
          int t2 = rr * 8 + cc, tq = p->b[t2];
          if (tq && pside(tq) == en) {
            if (rr == lastr) {
              n = addm(mv, n, s, t2, T_S, KN);
              n = addm(mv, n, s, t2, T_B, KN);
              n = addm(mv, n, s, t2, T_E, KN);
              n = addm(mv, n, s, t2, T_C, KN);
            } else {
              n = addm(mv, n, s, t2, 0, KN);
            }
          }
        }
        break;
      }
    }
  }

  /* wake bite: enemy Minnow that just passed beside us captured en passant */
  if (p->ep >= 0) {
    int e = p->ep, ec = e & 7, er = e >> 3;
    int sr = er - f;
    if (sr >= 0 && sr < 8) {
      int enemyp = p->b[sr * 8 + ec];
      if (enemyp && pside(enemyp) == en && ptype(enemyp) == T_M) {
        for (int dc = -1; dc <= 1; dc += 2) {
          int cc = ec + dc;
          if (cc < 0 || cc > 7) continue;
          int sp = p->b[sr * 8 + cc];
          if (sp && pside(sp) == me && ptype(sp) == T_M)
            n = addm(mv, n, sr * 8 + cc, e, 0, KEP);
        }
      }
    }
  }

  /* sheltering */
  {
    int home = me == 0 ? 0 : 56;
    int lh = home + 4;
    int ownB = (me << 3) | T_B;
    if (p->b[lh] == ((me << 3) | T_L)) {
      int bl = me == 0 ? CA : Ca, br = me == 0 ? CH : Ch;
      if ((p->castle & bl) && p->b[home] == ownB && !p->b[home + 1] &&
          !p->b[home + 2] && !p->b[home + 3]) {
        if (!attacked(p, lh, en) && !attacked(p, lh - 1, en) &&
            !attacked(p, lh - 2, en))
          n = addm(mv, n, lh, lh - 2, 0, KSH);
      }
      if ((p->castle & br) && p->b[home + 7] == ownB && !p->b[home + 5] &&
          !p->b[home + 6]) {
        if (!attacked(p, lh, en) && !attacked(p, lh + 1, en) &&
            !attacked(p, lh + 2, en))
          n = addm(mv, n, lh, lh + 2, 0, KSH);
      }
    }
  }
  return n;
}

/* ---------- making moves ---------- */

static void clear_touch(Pos *q, int sq) {
  switch (sq) {
    case 4: q->castle &= ~(CA | CH); break;
    case 0: q->castle &= ~CA; break;
    case 7: q->castle &= ~CH; break;
    case 60: q->castle &= ~(Ca | Ch); break;
    case 56: q->castle &= ~Ca; break;
    case 63: q->castle &= ~Ch; break;
    default: break;
  }
}

static void make(const Pos *p, Move m, Pos *q) {
  *q = *p;
  int me = p->stm, f = me == 0 ? 1 : -1;
  int pc = p->b[m.from], tp = ptype(pc);
  int cap = p->b[m.to];
  int homeclr = me == 0 ? (CA | CH) : (Ca | Ch);
  q->ep = -1;
  if (m.kind == KSH) {
    int home = me == 0 ? 0 : 56;
    int bfrom = (m.to < m.from) ? home : home + 7;
    int mid = (m.from + m.to) / 2;
    q->b[mid] = p->b[bfrom];
    q->b[bfrom] = 0;
    q->b[m.to] = (uint8_t)pc;
    q->b[m.from] = 0;
    q->castle &= ~homeclr;
    q->halfc = p->halfc + 1;
  } else {
    if (m.kind == KEP) {
      int capsq = m.to - 8 * f;
      cap = p->b[capsq];
      q->b[capsq] = 0;
    }
    q->b[m.to] = m.promo ? (uint8_t)((me << 3) | m.promo) : (uint8_t)pc;
    q->b[m.from] = 0;
    clear_touch(q, m.from);
    clear_touch(q, m.to);
    if (tp == T_L) q->castle &= ~homeclr;
    if (m.kind == KDBL) q->ep = (m.from + m.to) / 2;
    q->halfc = (cap || tp == T_M) ? 0 : p->halfc + 1;
  }
  q->stm = 1 - me;
}

/* Returns 0 illegal, 1 legal, 2 legal and eats the enemy Leviathan (game over). */
static int try_move(const Pos *p, Move m, int ls, Pos *q) {
  int en = 1 - p->stm;
  int cap = p->b[m.to];
  if (cap && ptype(cap) == T_L && pside(cap) == en) return 2;
  make(p, m, q);
  int nls = (ls >= 0 && m.from == ls) ? m.to : ls;
  if (nls >= 0 && attacked(q, nls, en)) return 0;
  return 1;
}

/* ---------- evaluation ---------- */

static int mobility_of(const Pos *p, int side) {
  Pos t = *p;
  Move mv[MAXMOVES];
  t.stm = side;
  t.ep = -1;
  return gen(&t, mv);
}

static int eval(const Pos *p) {
  int sc = 0;
  for (int s = 0; s < 64; s++) {
    int pc = p->b[s];
    if (!pc) continue;
    int sd = pside(pc), tp = ptype(pc);
    int v = VAL[tp];
    if (tp == T_M) {
      int r = s >> 3;
      int adv = sd == 0 ? (r - 1) : (6 - r);
      v += adv * 4;
    }
    sc += (sd == p->stm) ? v : -v;
  }
  sc += MOB_W * (mobility_of(p, p->stm) - mobility_of(p, 1 - p->stm));
  return sc;
}

/* ---------- transposition table helpers ---------- */

static int to_tt(int sc, int ply) {
  if (sc >= WIN - MATE_BAND) return sc + ply;
  if (sc <= -(WIN - MATE_BAND)) return sc - ply;
  return sc;
}

static int from_tt(int sc, int ply) {
  if (sc >= WIN - MATE_BAND) return sc - ply;
  if (sc <= -(WIN - MATE_BAND)) return sc + ply;
  return sc;
}

static inline int same_move(Move a, Move b) {
  return a.from == b.from && a.to == b.to && a.promo == b.promo && a.kind == b.kind;
}

static void order_moves(const Pos *p, Move *mv, int n, const Move *ttm, int hasTT,
                        int ply, int *sc) {
  for (int i = 0; i < n; i++) {
    Move m = mv[i];
    int s = 0;
    if (hasTT && same_move(m, *ttm)) {
      s = 1000000;
    } else {
      int cap = p->b[m.to];
      if (m.kind == KEP) s = 50000 + VAL[T_M] * 10;
      else if (cap) s = 50000 + VAL[ptype(cap)] * 10 - VAL[ptype(p->b[m.from])];
      else if (ply < 128 && (same_move(m, killers[ply][0]) || same_move(m, killers[ply][1])))
        s = 30000;
      if (m.promo) s += 40000;
    }
    sc[i] = s;
  }
}

static inline void pick_best(Move *mv, int *sc, int n, int i) {
  int j = i;
  for (int k = i + 1; k < n; k++)
    if (sc[k] > sc[j]) j = k;
  if (j != i) {
    Move tm = mv[i];
    mv[i] = mv[j];
    mv[j] = tm;
    int ts = sc[i];
    sc[i] = sc[j];
    sc[j] = ts;
  }
}

/* A side can trap a Leviathan if it has a Barge, Siren or Minnow, or two Crabs/Eels.
 * The game is drawn when neither side can (as the referee decides). */
static int can_trap(const Pos *p, int side) {
  int minor = 0;
  for (int s = 0; s < 64; s++) {
    int pc = p->b[s];
    if (!pc || pside(pc) != side) continue;
    int tp = ptype(pc);
    if (tp == T_B || tp == T_S || tp == T_M) return 1;
    if (tp == T_C || tp == T_E) minor++;
  }
  return minor >= 2;
}

static int dead_material(const Pos *p) { return !can_trap(p, 0) && !can_trap(p, 1); }

static void check_time(void) {
  if (stop_allowed && now_ms() > deadline) stop = 1;
}

/* ---------- search ---------- */

static int qsearch(const Pos *p, int alpha, int beta, int ply) {
  if (stop) return 0;
  if ((++nodes & 1023) == 0) check_time();
  if (stop) return 0;
  if (p->halfc >= 100 || dead_material(p)) return 0;
  int me = p->stm, en = 1 - me;
  int ls = findlev(p, me);
  int snared = ls >= 0 && attacked(p, ls, en);
  int best;
  if (!snared) {
    int st = eval(p);
    if (st >= beta) return st;
    if (st > alpha) alpha = st;
    best = st;
  } else {
    best = -INF;
  }
  Move mv[MAXMOVES];
  int sc[MAXMOVES];
  int n = gen(p, mv);
  order_moves(p, mv, n, NULL, 0, ply, sc);
  int legal = 0;
  for (int i = 0; i < n; i++) {
    pick_best(mv, sc, n, i);
    Move m = mv[i];
    int cap = p->b[m.to];
    int iscap = (cap && pside(cap) == en) || m.kind == KEP || m.promo;
    if (!snared && !iscap) continue;
    Pos q;
    int r = try_move(p, m, ls, &q);
    if (r == 2) return WIN - ply;
    if (r == 0) continue;
    legal++;
    int v = -qsearch(&q, -beta, -alpha, ply + 1);
    if (stop) return 0;
    if (v > best) {
      best = v;
      if (v > alpha) {
        alpha = v;
        if (alpha >= beta) return best;
      }
    }
  }
  if (snared && legal == 0) return -WIN + ply;
  return best;
}

static int negamax(const Pos *p, int depth, int alpha, int beta, int ply) {
  if (stop) return 0;
  if ((++nodes & 1023) == 0) check_time();
  if (stop) return 0;
  if (p->halfc >= 100 || dead_material(p)) return 0;
  if (depth <= 0) return qsearch(p, alpha, beta, ply);

  int me = p->stm, en = 1 - me;
  uint64_t key = hashpos(p);
  TTE *e = &tt[key & TTMASK];
  Move ttm = {0, 0, 0, 0};
  int hasTT = 0;
  if (e->key == key && e->hasmove) {
    ttm = e->mv;
    hasTT = 1;
  }
  if (e->key == key && e->depth >= depth) {
    int sc = from_tt(e->score, ply);
    if (e->flag == TT_EXACT) return sc;
    if (e->flag == TT_LOWER && sc >= beta) return sc;
    if (e->flag == TT_UPPER && sc <= alpha) return sc;
  }

  Move mv[MAXMOVES];
  int sc[MAXMOVES];
  int n = gen(p, mv);
  order_moves(p, mv, n, &ttm, hasTT, ply, sc);
  int ls = findlev(p, me);
  int oldalpha = alpha;
  int best = -INF;
  Move bestm = {0, 0, 0, 0};
  int legal = 0;
  for (int i = 0; i < n; i++) {
    pick_best(mv, sc, n, i);
    Move m = mv[i];
    int cap = p->b[m.to];
    if (cap && ptype(cap) == T_L && pside(cap) == en) return WIN - ply;
    Pos q;
    int r = try_move(p, m, ls, &q);
    if (r == 0) continue;
    legal++;
    int v = -negamax(&q, depth - 1, -beta, -alpha, ply + 1);
    if (stop) return 0;
    if (v > best) {
      best = v;
      bestm = m;
      if (v > alpha) {
        alpha = v;
        if (alpha >= beta) {
          if (!p->b[m.to] && m.kind != KEP && ply < 128 && !same_move(m, killers[ply][0])) {
            killers[ply][1] = killers[ply][0];
            killers[ply][0] = m;
          }
          break;
        }
      }
    }
  }
  if (legal == 0) {
    if (ls >= 0 && attacked(p, ls, en)) return -WIN + ply; /* snared, no move: lost */
    return 0;                                              /* stalemate: draw */
  }
  e->key = key;
  e->depth = (int16_t)depth;
  e->score = to_tt(best, ply);
  e->flag = (uint8_t)(best <= oldalpha ? TT_UPPER : (best >= beta ? TT_LOWER : TT_EXACT));
  e->mv = bestm;
  e->hasmove = 1;
  return best;
}

/* ---------- driver ---------- */

static void sort_roots(Root *r, int n) {
  for (int i = 1; i < n; i++) {
    Root t = r[i];
    int j = i - 1;
    while (j >= 0 && r[j].score < t.score) {
      r[j + 1] = r[j];
      j--;
    }
    r[j + 1] = t;
  }
}

static int game_status(const Pos *p) {
  /* prints the status like the referee and returns 0 */
  int me = p->stm, en = 1 - me;
  int ls = findlev(p, me);
  int snared = ls >= 0 && attacked(p, ls, en);
  Move mv[MAXMOVES];
  int n = gen(p, mv), legal = 0;
  for (int i = 0; i < n && !legal; i++) {
    Pos q;
    if (try_move(p, mv[i], ls, &q)) legal = 1;
  }
  printf("snared: %s\n", snared ? "yes" : "no");
  if (findlev(p, en) < 0) {
    printf("over: yes\nwinner: %s\n", me == 0 ? "Pearl" : "Ink");
  } else if (findlev(p, me) < 0) {
    printf("over: yes\nwinner: %s\n", en == 0 ? "Pearl" : "Ink");
  } else if (p->halfc >= 100 || dead_material(p) || (!legal && !snared)) {
    printf("over: yes\nresult: draw\n");
  } else if (!legal && snared) {
    printf("over: yes\nwinner: %s\n", en == 0 ? "Pearl" : "Ink");
  } else {
    printf("over: no\nto move: %s\n", me == 0 ? "Pearl" : "Ink");
  }
  return 0;
}

int main(int argc, char **argv) {
  if (argc < 3) {
    fprintf(stderr, "usage: engine move|analyze \"<position>\" <ms>\n");
    return 2;
  }
  Pos root;
  if (!parse_pos(argv[2], &root)) {
    fprintf(stderr, "bad position\n");
    return 2;
  }
  if (strcmp(argv[1], "status") == 0) return game_status(&root);
  int analyze = strcmp(argv[1], "analyze") == 0;
  if (!analyze && strcmp(argv[1], "move") != 0) {
    fprintf(stderr, "unknown mode\n");
    return 2;
  }
  double ms = argc > 3 ? atof(argv[3]) : 1000.0;
  double t0 = now_ms();
  double budget = ms * 0.65;
  if (budget < 20) budget = 20;
  deadline = t0 + budget;

  init_zobrist();
  tt = calloc(TTSIZE, sizeof(TTE));
  if (!tt) return 1;

  Move mv[MAXMOVES];
  int n = gen(&root, mv);
  int ls = findlev(&root, root.stm);
  static Root roots[MAXMOVES];
  int nr = 0;
  for (int i = 0; i < n; i++) {
    Pos q;
    int r = try_move(&root, mv[i], ls, &q);
    if (!r) continue;
    roots[nr].m = mv[i];
    roots[nr].win = (r == 2);
    roots[nr].score = 0;
    mstr(mv[i], roots[nr].str);
    nr++;
  }
  if (nr == 0) return 0;

  int completed_depth = 0;
  for (int d = 1; d <= MAXD; d++) {
    stop_allowed = d > 1;
    stop = 0;
    int ns[MAXMOVES];
    int ok = 1;
    for (int i = 0; i < nr; i++) {
      if (roots[i].win) {
        ns[i] = WIN;
        continue;
      }
      Pos q;
      make(&root, roots[i].m, &q);
      int v = -negamax(&q, d - 1, -INF, INF, 1);
      if (stop) {
        ok = 0;
        break;
      }
      ns[i] = v;
    }
    if (!ok) break;
    for (int i = 0; i < nr; i++) roots[i].score = ns[i];
    sort_roots(roots, nr);
    completed_depth = d;
    (void)completed_depth;
    if (now_ms() > deadline) break;
  }

#ifdef DEBUG
  fprintf(stderr, "depth %d nodes %llu ms %.0f\n", completed_depth, (unsigned long long)nodes, now_ms() - t0);
#endif
  if (analyze) {
    for (int i = 0; i < nr; i++) printf("%s %d\n", roots[i].str, roots[i].score);
  } else {
    printf("%s\n", roots[0].str);
  }
  free(tt);
  return 0;
}

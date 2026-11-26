/* Tidecourt engine. C17, standard library only, single thread. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <math.h>

typedef uint64_t U64;
enum { PAWN, KNIGHT, BISHOP, ROOK, QUEEN, KING };
#define INF 32500
#define MATE 32000
#define MATE_BOUND 31000
#define MAXPLY 128

static U64 knightA[64], kingA[64], pawnA[2][64], rays[8][64];
static U64 fileMask[8], adjFiles[8], passedMask[2][64], frontMask[2][64];
static U64 zob[12][64], zside, zcastle[16], zep[64];
static int castleMask[64];

static int popc(U64 b) { return __builtin_popcountll(b); }
static int lsb(U64 b) { return __builtin_ctzll(b); }
static int msb(U64 b) { return 63 - __builtin_clzll(b); }

static U64 rng_state = 0x9E3779B97F4A7C15ULL;
static U64 rnd64(void) {
    rng_state ^= rng_state >> 12; rng_state ^= rng_state << 25; rng_state ^= rng_state >> 27;
    return rng_state * 2685821657736338717ULL;
}

static void init_tables(void) {
    static const int dr[8] = {1, 0, 1, 1, -1, 0, -1, -1};
    static const int dc[8] = {0, 1, 1, -1, 0, -1, -1, 1};
    for (int sq = 0; sq < 64; sq++) {
        int r = sq / 8, c = sq % 8;
        for (int d = 0; d < 8; d++) {
            U64 m = 0; int rr = r + dr[d], cc = c + dc[d];
            while (rr >= 0 && rr < 8 && cc >= 0 && cc < 8) { m |= 1ULL << (rr * 8 + cc); rr += dr[d]; cc += dc[d]; }
            rays[d][sq] = m;
        }
        static const int kn[8][2] = {{1,2},{2,1},{-1,2},{-2,1},{1,-2},{2,-1},{-1,-2},{-2,-1}};
        U64 m = 0;
        for (int i = 0; i < 8; i++) { int rr = r + kn[i][0], cc = c + kn[i][1]; if (rr >= 0 && rr < 8 && cc >= 0 && cc < 8) m |= 1ULL << (rr*8+cc); }
        knightA[sq] = m; m = 0;
        for (int a = -1; a <= 1; a++) for (int b = -1; b <= 1; b++) { if (!a && !b) continue; int rr = r + a, cc = c + b; if (rr >= 0 && rr < 8 && cc >= 0 && cc < 8) m |= 1ULL << (rr*8+cc); }
        kingA[sq] = m;
        pawnA[0][sq] = pawnA[1][sq] = 0;
        if (r < 7) { if (c > 0) pawnA[0][sq] |= 1ULL << (sq + 7); if (c < 7) pawnA[0][sq] |= 1ULL << (sq + 9); }
        if (r > 0) { if (c > 0) pawnA[1][sq] |= 1ULL << (sq - 9); if (c < 7) pawnA[1][sq] |= 1ULL << (sq - 7); }
    }
    for (int f = 0; f < 8; f++) { fileMask[f] = 0x0101010101010101ULL << f; }
    for (int f = 0; f < 8; f++) adjFiles[f] = (f > 0 ? fileMask[f-1] : 0) | (f < 7 ? fileMask[f+1] : 0);
    for (int sq = 0; sq < 64; sq++) {
        int f = sq % 8, r = sq / 8;
        U64 fw = 0, bw = 0;
        for (int rr = r + 1; rr < 8; rr++) fw |= 0xFFULL << (rr * 8);
        for (int rr = r - 1; rr >= 0; rr--) bw |= 0xFFULL << (rr * 8);
        frontMask[0][sq] = fw & fileMask[f]; frontMask[1][sq] = bw & fileMask[f];
        passedMask[0][sq] = fw & (fileMask[f] | adjFiles[f]);
        passedMask[1][sq] = bw & (fileMask[f] | adjFiles[f]);
    }
    for (int p = 0; p < 12; p++) for (int s = 0; s < 64; s++) zob[p][s] = rnd64();
    zside = rnd64();
    for (int i = 0; i < 16; i++) zcastle[i] = rnd64();
    for (int i = 0; i < 64; i++) zep[i] = rnd64();
    for (int i = 0; i < 64; i++) castleMask[i] = 15;
    castleMask[4] &= ~3; castleMask[7] &= ~1; castleMask[0] &= ~2;
    castleMask[60] &= ~12; castleMask[63] &= ~4; castleMask[56] &= ~8;
}

static inline U64 rayAtt(int d, int sq, U64 occ) {
    U64 a = rays[d][sq], b = a & occ;
    if (b) a ^= rays[d][d < 4 ? lsb(b) : msb(b)];
    return a;
}
static inline U64 rookAtt(int sq, U64 occ) { return rayAtt(0,sq,occ)|rayAtt(1,sq,occ)|rayAtt(4,sq,occ)|rayAtt(5,sq,occ); }
static inline U64 bishopAtt(int sq, U64 occ) { return rayAtt(2,sq,occ)|rayAtt(3,sq,occ)|rayAtt(6,sq,occ)|rayAtt(7,sq,occ); }

typedef struct {
    U64 bb[2][6];
    U64 occ[2];
    signed char board[64]; /* -1 empty, else color*6+type */
    int side, castle, ep, half;
    U64 key;
} Pos;

/* move: from | to<<6 | promo<<12 (0 none, else piece type) | flags<<16 */
#define M_FROM(m) ((m) & 63)
#define M_TO(m) (((m) >> 6) & 63)
#define M_PROMO(m) (((m) >> 12) & 7)
#define F_EP 1
#define F_CASTLE 2
#define F_DOUBLE 4
#define M_FLAGS(m) (((m) >> 16) & 7)
#define MK(f,t,p,fl) ((f) | ((t) << 6) | ((p) << 12) | ((fl) << 16))

static inline U64 allOcc(const Pos *p) { return p->occ[0] | p->occ[1]; }

static inline int attacked(const Pos *p, int sq, int by) {
    U64 occ = allOcc(p);
    if (pawnA[by ^ 1][sq] & p->bb[by][PAWN]) return 1;
    if (knightA[sq] & p->bb[by][KNIGHT]) return 1;
    if (kingA[sq] & p->bb[by][KING]) return 1;
    U64 rq = p->bb[by][ROOK] | p->bb[by][QUEEN];
    if (rq && (rookAtt(sq, occ) & rq)) return 1;
    U64 bq = p->bb[by][BISHOP] | p->bb[by][QUEEN];
    if (bq && (bishopAtt(sq, occ) & bq)) return 1;
    return 0;
}
static inline int inCheck(const Pos *p) { return attacked(p, lsb(p->bb[p->side][KING]), p->side ^ 1); }

static void put(Pos *p, int c, int t, int sq) {
    p->bb[c][t] |= 1ULL << sq; p->occ[c] |= 1ULL << sq; p->board[sq] = c * 6 + t; p->key ^= zob[c*6+t][sq];
}
static void rem(Pos *p, int sq) {
    int pc = p->board[sq]; int c = pc / 6, t = pc % 6;
    p->bb[c][t] &= ~(1ULL << sq); p->occ[c] &= ~(1ULL << sq); p->board[sq] = -1; p->key ^= zob[pc][sq];
}

static int parse_pos(Pos *p, const char *s) {
    memset(p, 0, sizeof *p);
    for (int i = 0; i < 64; i++) p->board[i] = -1;
    int row = 7, col = 0; const char *q = s;
    while (*q && *q != ' ') {
        char ch = *q++;
        if (ch == '/') { row--; col = 0; continue; }
        if (ch >= '1' && ch <= '8') { col += ch - '0'; continue; }
        if (ch == '.') { col++; continue; }
        int c = (ch >= 'a' && ch <= 'z') ? 1 : 0;
        char u = c ? ch - 32 : ch; int t;
        switch (u) { case 'M': t = PAWN; break; case 'C': t = KNIGHT; break; case 'E': t = BISHOP; break;
            case 'B': t = ROOK; break; case 'S': t = QUEEN; break; case 'L': t = KING; break; default: return 0; }
        if (row < 0 || col > 7) return 0;
        put(p, c, t, row * 8 + col); col++;
    }
    while (*q == ' ') q++;
    p->side = (*q == 'I' || *q == 'i') ? 1 : 0; if (*q) q++;
    while (*q == ' ') q++;
    p->castle = 0;
    while (*q && *q != ' ') {
        if (*q == 'A') p->castle |= 2; else if (*q == 'H') p->castle |= 1;
        else if (*q == 'a') p->castle |= 8; else if (*q == 'h') p->castle |= 4;
        q++;
    }
    while (*q == ' ') q++;
    p->ep = -1;
    if (*q >= '1' && *q <= '8' && q[1] >= '1' && q[1] <= '8') { p->ep = (q[1]-'1')*8 + (q[0]-'1'); q += 2; }
    else if (*q) q++;
    while (*q == ' ') q++;
    p->half = atoi(q);
    /* sanity of castling rights */
    if (!(p->bb[0][KING] & (1ULL<<4))) p->castle &= ~3;
    if (!(p->bb[0][ROOK] & (1ULL<<7))) p->castle &= ~1;
    if (!(p->bb[0][ROOK] & (1ULL<<0))) p->castle &= ~2;
    if (!(p->bb[1][KING] & (1ULL<<60))) p->castle &= ~12;
    if (!(p->bb[1][ROOK] & (1ULL<<63))) p->castle &= ~4;
    if (!(p->bb[1][ROOK] & (1ULL<<56))) p->castle &= ~8;
    if (p->side) p->key ^= zside;
    p->key ^= zcastle[p->castle];
    if (p->ep >= 0) p->key ^= zep[p->ep];
    return p->bb[0][KING] && p->bb[1][KING];
}

static int gen(const Pos *p, int *mv, int capsOnly) {
    int n = 0, us = p->side, them = us ^ 1;
    U64 own = p->occ[us], enemy = p->occ[them], occ = own | enemy;
    U64 targets = capsOnly ? enemy : ~own;
    /* pawns */
    U64 pw = p->bb[us][PAWN];
    int fwd = us ? -8 : 8, promoRank = us ? 0 : 7, startRank = us ? 6 : 1;
    while (pw) {
        int s = lsb(pw); pw &= pw - 1;
        int r = s / 8;
        int t = s + fwd;
        if (!(occ & (1ULL << t))) {
            if (t / 8 == promoRank) {
                mv[n++] = MK(s,t,QUEEN,0);
                if (!capsOnly) { mv[n++] = MK(s,t,KNIGHT,0); mv[n++] = MK(s,t,ROOK,0); mv[n++] = MK(s,t,BISHOP,0); }
            } else if (!capsOnly) {
                mv[n++] = MK(s,t,0,0);
                if (r == startRank) { int t2 = t + fwd; if (!(occ & (1ULL << t2))) mv[n++] = MK(s,t2,0,F_DOUBLE); }
            }
        }
        U64 ca = pawnA[us][s] & enemy;
        while (ca) {
            int t2 = lsb(ca); ca &= ca - 1;
            if (t2 / 8 == promoRank) { mv[n++] = MK(s,t2,QUEEN,0); mv[n++] = MK(s,t2,KNIGHT,0); mv[n++] = MK(s,t2,ROOK,0); mv[n++] = MK(s,t2,BISHOP,0); }
            else mv[n++] = MK(s,t2,0,0);
        }
        if (p->ep >= 0 && (pawnA[us][s] & (1ULL << p->ep))) mv[n++] = MK(s,p->ep,0,F_EP);
    }
    U64 b;
    b = p->bb[us][KNIGHT];
    while (b) { int s = lsb(b); b &= b-1; U64 a = knightA[s] & targets; while (a) { int t = lsb(a); a &= a-1; mv[n++] = MK(s,t,0,0); } }
    b = p->bb[us][BISHOP] | p->bb[us][QUEEN];
    while (b) { int s = lsb(b); b &= b-1; U64 a = bishopAtt(s,occ) & targets; while (a) { int t = lsb(a); a &= a-1; mv[n++] = MK(s,t,0,0); } }
    b = p->bb[us][ROOK] | p->bb[us][QUEEN];
    while (b) { int s = lsb(b); b &= b-1; U64 a = rookAtt(s,occ) & targets; while (a) { int t = lsb(a); a &= a-1; mv[n++] = MK(s,t,0,0); } }
    int ks = lsb(p->bb[us][KING]);
    { U64 a = kingA[ks] & targets; while (a) { int t = lsb(a); a &= a-1; mv[n++] = MK(ks,t,0,0); } }
    if (!capsOnly && p->castle) {
        if (us == 0) {
            if ((p->castle & 1) && !(occ & 0x60ULL) && !attacked(p,4,1) && !attacked(p,5,1) && !attacked(p,6,1)) mv[n++] = MK(4,6,0,F_CASTLE);
            if ((p->castle & 2) && !(occ & 0x0EULL) && !attacked(p,4,1) && !attacked(p,3,1) && !attacked(p,2,1)) mv[n++] = MK(4,2,0,F_CASTLE);
        } else {
            if ((p->castle & 4) && !(occ & (0x60ULL<<56)) && !attacked(p,60,0) && !attacked(p,61,0) && !attacked(p,62,0)) mv[n++] = MK(60,62,0,F_CASTLE);
            if ((p->castle & 8) && !(occ & (0x0EULL<<56)) && !attacked(p,60,0) && !attacked(p,59,0) && !attacked(p,58,0)) mv[n++] = MK(60,58,0,F_CASTLE);
        }
    }
    return n;
}

/* returns 1 if legal (own king not attacked) */
static int make(const Pos *p, int m, Pos *n) {
    *n = *p;
    int us = p->side, them = us ^ 1;
    int f = M_FROM(m), t = M_TO(m), fl = M_FLAGS(m), pr = M_PROMO(m);
    int pc = p->board[f], type = pc % 6;
    n->key ^= zcastle[n->castle];
    if (n->ep >= 0) n->key ^= zep[n->ep];
    n->ep = -1;
    n->half++;
    if (fl & F_EP) { rem(n, t + (us ? 8 : -8)); n->half = 0; }
    else if (n->board[t] >= 0) { rem(n, t); n->half = 0; }
    rem(n, f);
    put(n, us, pr ? pr : type, t);
    if (type == PAWN) {
        n->half = 0;
        if (fl & F_DOUBLE) {
            int sk = (f + t) / 2;
            /* only record wake cell if an enemy minnow can actually bite (keeps keys consistent) */
            if (pawnA[us][sk] & p->bb[them][PAWN]) { n->ep = sk; }
        }
    }
    if (fl & F_CASTLE) {
        if (t == f + 2) { rem(n, f + 3); put(n, us, ROOK, f + 1); }
        else { rem(n, f - 4); put(n, us, ROOK, f - 1); }
    }
    n->castle &= castleMask[f] & castleMask[t];
    n->key ^= zcastle[n->castle];
    if (n->ep >= 0) n->key ^= zep[n->ep];
    n->side = them; n->key ^= zside;
    return !attacked(n, lsb(n->bb[us][KING]), them);
}

static void mvstr(int m, char *buf) {
    int f = M_FROM(m), t = M_TO(m), pr = M_PROMO(m);
    sprintf(buf, "%d%d-%d%d", f % 8 + 1, f / 8 + 1, t % 8 + 1, t / 8 + 1);
    if (pr) { static const char L[] = "MCEBSL"; size_t l = strlen(buf); buf[l] = '='; buf[l+1] = L[pr]; buf[l+2] = 0; }
}

/* ---------------- evaluation ---------------- */
static const int matMg[6] = {90, 320, 335, 470, 960, 0};
static const int matEg[6] = {110, 300, 320, 520, 950, 0};
static const int phaseW[6] = {0, 1, 1, 2, 4, 0};

/* tables written from Pearl's view, index = row*8+col with row 0 = Pearl's home row */
static const int pstPawnMg[64] = {
     0,  0,  0,  0,  0,  0,  0,  0,
     5, 10, 10,-20,-20, 10, 10,  5,
     5, -5,-10,  0,  0,-10, -5,  5,
     0,  0,  0, 20, 20,  0,  0,  0,
     5,  5, 10, 25, 25, 10,  5,  5,
    10, 10, 20, 30, 30, 20, 10, 10,
    40, 40, 40, 40, 40, 40, 40, 40,
     0,  0,  0,  0,  0,  0,  0,  0 };
static const int pstPawnEg[64] = {
     0,  0,  0,  0,  0,  0,  0,  0,
     0,  0,  0,  0,  0,  0,  0,  0,
     5,  5,  5,  5,  5,  5,  5,  5,
    10, 10, 10, 10, 10, 10, 10, 10,
    20, 20, 20, 20, 20, 20, 20, 20,
    35, 35, 35, 35, 35, 35, 35, 35,
    60, 60, 60, 60, 60, 60, 60, 60,
     0,  0,  0,  0,  0,  0,  0,  0 };
static const int pstKnight[64] = {
    -50,-40,-30,-30,-30,-30,-40,-50,
    -40,-20,  0,  5,  5,  0,-20,-40,
    -30,  5, 10, 15, 15, 10,  5,-30,
    -30,  0, 15, 20, 20, 15,  0,-30,
    -30,  5, 15, 20, 20, 15,  5,-30,
    -30,  0, 10, 15, 15, 10,  0,-30,
    -40,-20,  0,  0,  0,  0,-20,-40,
    -50,-40,-30,-30,-30,-30,-40,-50 };
static const int pstBishop[64] = {
    -20,-10,-10,-10,-10,-10,-10,-20,
    -10,  5,  0,  0,  0,  0,  5,-10,
    -10, 10, 10, 10, 10, 10, 10,-10,
    -10,  0, 10, 10, 10, 10,  0,-10,
    -10,  5,  5, 10, 10,  5,  5,-10,
    -10,  0,  5, 10, 10,  5,  0,-10,
    -10,  0,  0,  0,  0,  0,  0,-10,
    -20,-10,-10,-10,-10,-10,-10,-20 };
static const int pstRook[64] = {
      0,  0,  0,  5,  5,  0,  0,  0,
     -5,  0,  0,  0,  0,  0,  0, -5,
     -5,  0,  0,  0,  0,  0,  0, -5,
     -5,  0,  0,  0,  0,  0,  0, -5,
     -5,  0,  0,  0,  0,  0,  0, -5,
     -5,  0,  0,  0,  0,  0,  0, -5,
      5, 10, 10, 10, 10, 10, 10,  5,
      0,  0,  0,  0,  0,  0,  0,  0 };
static const int pstQueen[64] = {
    -20,-10,-10, -5, -5,-10,-10,-20,
    -10,  0,  5,  0,  0,  0,  0,-10,
    -10,  5,  5,  5,  5,  5,  0,-10,
      0,  0,  5,  5,  5,  5,  0, -5,
     -5,  0,  5,  5,  5,  5,  0, -5,
    -10,  0,  5,  5,  5,  5,  0,-10,
    -10,  0,  0,  0,  0,  0,  0,-10,
    -20,-10,-10, -5, -5,-10,-10,-20 };
static const int pstKingMg[64] = {
     20, 30, 10,  0,  0, 10, 30, 20,
     20, 20,  0,  0,  0,  0, 20, 20,
    -10,-20,-20,-20,-20,-20,-20,-10,
    -20,-30,-30,-40,-40,-30,-30,-20,
    -30,-40,-40,-50,-50,-40,-40,-30,
    -30,-40,-40,-50,-50,-40,-40,-30,
    -30,-40,-40,-50,-50,-40,-40,-30,
    -30,-40,-40,-50,-50,-40,-40,-30 };
static const int pstKingEg[64] = {
    -50,-30,-30,-30,-30,-30,-30,-50,
    -30,-30,  0,  0,  0,  0,-30,-30,
    -30,-10, 20, 30, 30, 20,-10,-30,
    -30,-10, 30, 40, 40, 30,-10,-30,
    -30,-10, 30, 40, 40, 30,-10,-30,
    -30,-10, 20, 30, 30, 20,-10,-30,
    -30,-20,-10,  0,  0,-10,-20,-30,
    -50,-40,-30,-20,-20,-30,-40,-50 };

static int pstMg[6][64], pstEg[6][64];
static void init_eval(void) {
    for (int s = 0; s < 64; s++) {
        pstMg[PAWN][s] = matMg[PAWN] + pstPawnMg[s]; pstEg[PAWN][s] = matEg[PAWN] + pstPawnEg[s];
        pstMg[KNIGHT][s] = matMg[KNIGHT] + pstKnight[s]; pstEg[KNIGHT][s] = matEg[KNIGHT] + pstKnight[s];
        pstMg[BISHOP][s] = matMg[BISHOP] + pstBishop[s]; pstEg[BISHOP][s] = matEg[BISHOP] + pstBishop[s] / 2;
        pstMg[ROOK][s] = matMg[ROOK] + pstRook[s]; pstEg[ROOK][s] = matEg[ROOK] + pstRook[s] / 2;
        pstMg[QUEEN][s] = matMg[QUEEN] + pstQueen[s]; pstEg[QUEEN][s] = matEg[QUEEN] + pstQueen[s];
        pstMg[KING][s] = pstKingMg[s]; pstEg[KING][s] = pstKingEg[s];
    }
}

static int nonPawnMatE(const Pos *p, int c) { return (p->bb[c][KNIGHT]|p->bb[c][BISHOP]|p->bb[c][ROOK]|p->bb[c][QUEEN]) != 0; }
static const int passedMg[8] = {0, 5, 10, 15, 30, 50, 80, 0};
static const int passedEg[8] = {0, 10, 15, 25, 45, 75, 120, 0};

static int insufficient(const Pos *p) {
    if (p->bb[0][PAWN] | p->bb[1][PAWN] | p->bb[0][ROOK] | p->bb[1][ROOK] | p->bb[0][QUEEN] | p->bb[1][QUEEN]) return 0;
    int n0 = popc(p->bb[0][KNIGHT]), b0 = popc(p->bb[0][BISHOP]);
    int n1 = popc(p->bb[1][KNIGHT]), b1 = popc(p->bb[1][BISHOP]);
    if (n0 + b0 + n1 + b1 <= 1) return 1;
    if (n0 + n1 == 0) { /* only bishops: all on same color */
        U64 bs = p->bb[0][BISHOP] | p->bb[1][BISHOP];
        U64 dark = 0xAA55AA55AA55AA55ULL; /* (r+c) even => dark: sq 0 is dark */
        dark = 0; for (int s = 0; s < 64; s++) if (((s/8)+(s%8)) % 2 == 0) dark |= 1ULL << s;
        if (!(bs & dark) || !(bs & ~dark)) return 1;
    }
    return 0;
}

static int evaluate_raw(const Pos *p);
#define EC_BITS 18
static U64 ecKey[1 << EC_BITS]; static int ecVal[1 << EC_BITS];
static int evaluate(const Pos *p) {
    unsigned i = (unsigned)(p->key & ((1u << EC_BITS) - 1));
    if (ecKey[i] == p->key) return ecVal[i];
    int v = evaluate_raw(p); ecKey[i] = p->key; ecVal[i] = v; return v;
}
static int evaluate_raw(const Pos *p) {
    int mg[2] = {0,0}, eg[2] = {0,0}, phase = 0;
    U64 occ = allOcc(p);
    int ksq[2] = { lsb(p->bb[0][KING]), lsb(p->bb[1][KING]) };
    U64 pawnAttacks[2] = {0,0};
    for (int c = 0; c < 2; c++) {
        U64 pw = p->bb[c][PAWN];
        if (c == 0) pawnAttacks[0] = ((pw << 7) & ~fileMask[7]) | ((pw << 9) & ~fileMask[0]);
        else pawnAttacks[1] = ((pw >> 9) & ~fileMask[7]) | ((pw >> 7) & ~fileMask[0]);
    }
    for (int c = 0; c < 2; c++) {
        int them = c ^ 1;
        int kingAttackers = 0, kingAttackW = 0;
        U64 kzone = kingA[ksq[them]] | p->bb[them][KING];
        U64 safe = ~p->occ[c] & ~pawnAttacks[them];
        for (int t = 0; t < 6; t++) {
            U64 b = p->bb[c][t];
            phase += phaseW[t] * popc(b);
            while (b) {
                int s = lsb(b); b &= b - 1;
                int ps = c ? (s ^ 56) : s;
                mg[c] += pstMg[t][ps]; eg[c] += pstEg[t][ps];
                U64 a = 0;
                switch (t) {
                case PAWN: {
                    int f = s % 8, rr = c ? 7 - s / 8 : s / 8;
                    if (!(passedMask[c][s] & p->bb[them][PAWN])) {
                        int bm = passedMg[rr], be = passedEg[rr];
                        int stop = s + (c ? -8 : 8);
                        if (occ & (1ULL << stop)) { bm /= 2; be /= 2; }
                        /* king distances in endgame */
                        int dk = abs(ksq[them] / 8 - stop / 8); int dk2 = abs(ksq[them] % 8 - stop % 8); if (dk2 > dk) dk = dk2;
                        int ok = abs(ksq[c] / 8 - stop / 8); int ok2 = abs(ksq[c] % 8 - stop % 8); if (ok2 > ok) ok = ok2;
                        be += (dk * 5 - ok * 2) * rr / 2;
                        /* rule of the square when the defender has only pawns */
                        if (!nonPawnMatE(p, them) && !(frontMask[c][s] & occ)) {
                            int prom = c ? f : 56 + f;
                            int pd = 7 - rr; if (rr == 1) pd = 5;
                            int kd = abs(ksq[them] / 8 - prom / 8); int kd2 = abs(ksq[them] % 8 - f); if (kd2 > kd) kd = kd2;
                            if (kd - (p->side != c) > pd) be += 400;
                        }
                        mg[c] += bm; eg[c] += be;
                    }
                    if (!(adjFiles[f] & p->bb[c][PAWN])) { mg[c] -= 10; eg[c] -= 15; }
                    else {
                        if (pawnAttacks[c] & (1ULL << s)) { mg[c] += 5 + rr * 2; eg[c] += 3 + rr * 2; }
                        else if ((s % 8 > 0 && (p->bb[c][PAWN] & (1ULL << (s - 1)))) || (s % 8 < 7 && (p->bb[c][PAWN] & (1ULL << (s + 1))))) { mg[c] += 3 + rr; eg[c] += 2 + rr; }
                    }
                    if (frontMask[c][s] & p->bb[c][PAWN]) { mg[c] -= 10; eg[c] -= 20; }
                    break; }
                case KNIGHT:
                    a = knightA[s];
                    {
                        int rr = c ? 7 - s / 8 : s / 8;
                        if (rr >= 3 && rr <= 5 && (pawnAttacks[c] & (1ULL << s)) && !(passedMask[c][s] & adjFiles[s % 8] & p->bb[them][PAWN])) { mg[c] += 20; eg[c] += 10; }
                    }
                    mg[c] += 4 * (popc(a & safe) - 4); eg[c] += 4 * (popc(a & safe) - 4);
                    break;
                case BISHOP:
                    a = bishopAtt(s, occ);
                    mg[c] += 5 * (popc(a & safe) - 6); eg[c] += 5 * (popc(a & safe) - 6);
                    break;
                case ROOK: {
                    a = rookAtt(s, occ);
                    mg[c] += 2 * (popc(a & safe) - 7); eg[c] += 4 * (popc(a & safe) - 7);
                    U64 fm = fileMask[s % 8];
                    { int rr = c ? 7 - s / 8 : s / 8; U64 r7 = c ? 0xFF00ULL : 0xFF000000000000ULL; U64 r8 = c ? 0xFFULL : 0xFF00000000000000ULL;
                      if (rr == 6 && ((p->bb[them][PAWN] & r7) || (p->bb[them][KING] & r8))) { mg[c] += 20; eg[c] += 30; } }
                    if (!(fm & p->bb[c][PAWN])) { if (!(fm & p->bb[them][PAWN])) { mg[c] += 25; eg[c] += 10; } else { mg[c] += 12; eg[c] += 5; } }
                    break; }
                case QUEEN:
                    a = rookAtt(s, occ) | bishopAtt(s, occ);
                    mg[c] += 1 * (popc(a & safe) - 14); eg[c] += 2 * (popc(a & safe) - 14);
                    break;
                default: break;
                }
                if (t >= KNIGHT && t <= QUEEN && (a & kzone)) {
                    kingAttackers++;
                    static const int w[6] = {0, 20, 20, 40, 80, 0};
                    kingAttackW += w[t] * popc(a & kzone);
                }
            }
        }
        if (popc(p->bb[c][BISHOP]) >= 2) { mg[c] += 30; eg[c] += 50; }
        if (kingAttackers >= 2) mg[c] += kingAttackW * kingAttackers / (p->bb[c][QUEEN] ? 8 : 16);
        /* minor/major pieces attacked by enemy pawns */
        { U64 hit = pawnAttacks[them] & (p->occ[c] & ~p->bb[c][PAWN] & ~p->bb[c][KING]); int nh = popc(hit); mg[c] -= 30 * nh; eg[c] -= 25 * nh; }
        /* own king shelter */
        int k = ksq[c], kf = k % 8, kr = c ? 7 - k / 8 : k / 8;
        if (kr <= 1) {
            int shelter = 0;
            for (int f = kf - 1; f <= kf + 1; f++) {
                if (f < 0 || f > 7) continue;
                U64 fp = fileMask[f] & p->bb[c][PAWN] & passedMask[c][k < 8 || k >= 56 ? k : k] ;
                (void)fp;
                U64 own = fileMask[f] & p->bb[c][PAWN];
                int r1 = c ? (k / 8 - 1) : (k / 8 + 1);
                int r2 = c ? (k / 8 - 2) : (k / 8 + 2);
                if (r1 >= 0 && r1 < 8 && (own & (1ULL << (r1 * 8 + f)))) shelter += 12;
                else if (r2 >= 0 && r2 < 8 && (own & (1ULL << (r2 * 8 + f)))) shelter += 6;
                else if (!(fileMask[f] & p->bb[c][PAWN])) shelter -= 10 + ((fileMask[f] & p->bb[them][PAWN]) ? 0 : 10);
            }
            mg[c] += shelter;
        }
    }
    if (phase > 24) phase = 24;
    int mgs = mg[0] - mg[1], egs = eg[0] - eg[1];
    int score = (mgs * phase + egs * (24 - phase)) / 24;
    /* endgame scaling / mop-up */
    int strong = score > 0 ? 0 : 1;
    if (!p->bb[strong][PAWN]) {
        int matS = 0, matW = 0;
        for (int t = KNIGHT; t <= QUEEN; t++) { matS += popc(p->bb[strong][t]) * matEg[t]; matW += popc(p->bb[strong^1][t]) * matEg[t]; }
        if (matS - matW < 400) score /= 8; /* cannot win without pawns with small edge */
        else if (!p->bb[strong^1][PAWN] && matW == 0) {
            int wk = ksq[strong ^ 1], sk = ksq[strong];
            int cd = abs(2 * (wk % 8) - 7) + abs(2 * (wk / 8) - 7);
            int kd = abs(wk % 8 - sk % 8) + abs(wk / 8 - sk / 8);
            int bonus = cd * 10 + (14 - kd) * 6;
            score += strong == 0 ? bonus : -bonus;
        }
    }
    score = p->side == 0 ? score : -score;
    return score + 10;
}

/* ---------------- search ---------------- */
typedef struct { U64 key; int32_t move; int16_t score; int8_t depth; uint8_t flag; } TTE;
#define TT_BITS 22
static TTE *tt;
#define TT_EXACT 1
#define TT_LOWER 2
#define TT_UPPER 3

static long long nodes;
static int stopFlag;
static double startT;
static double now_ms(void){ struct timespec ts; timespec_get(&ts, TIME_UTC); return ts.tv_sec*1000.0 + ts.tv_nsec/1e6; }
static double hardLimit;
static int killers[MAXPLY][2];
static int history[2][64][64];
static U64 pathKeys[MAXPLY + 256];
static int lmrTable[64][64];
static int evalStack[MAXPLY + 4];
static int moveStack[MAXPLY + 4];

static double elapsed_ms(void) { return now_ms() - startT; }

static void checkTime(void) {
    if ((nodes & 1023) == 0 && elapsed_ms() >= hardLimit) stopFlag = 1;
}

static int scoreToTT(int s, int ply) { if (s > MATE_BOUND) return s + ply; if (s < -MATE_BOUND) return s - ply; return s; }
static int scoreFromTT(int s, int ply) { if (s > MATE_BOUND) return s - ply; if (s < -MATE_BOUND) return s + ply; return s; }

static const int seeVal[6] = {100, 320, 330, 500, 950, 20000};

static int see(const Pos *p, int m) {
    int from = M_FROM(m), to = M_TO(m);
    if (M_FLAGS(m) & F_EP) return 0;
    int gain[32], d = 0;
    U64 occ = allOcc(p);
    int victim = p->board[to];
    gain[0] = victim >= 0 ? seeVal[victim % 6] : 0;
    int attackerType = p->board[from] % 6;
    if (M_PROMO(m)) { gain[0] += seeVal[QUEEN] - seeVal[PAWN]; attackerType = QUEEN; }
    occ &= ~(1ULL << from);
    int side = p->side ^ 1;
    U64 bq = p->bb[0][BISHOP]|p->bb[1][BISHOP]|p->bb[0][QUEEN]|p->bb[1][QUEEN];
    U64 rq = p->bb[0][ROOK]|p->bb[1][ROOK]|p->bb[0][QUEEN]|p->bb[1][QUEEN];
    for (;;) {
        U64 att = ((pawnA[1][to] & p->bb[0][PAWN]) | (pawnA[0][to] & p->bb[1][PAWN]) |
                   (knightA[to] & (p->bb[0][KNIGHT]|p->bb[1][KNIGHT])) |
                   (kingA[to] & (p->bb[0][KING]|p->bb[1][KING])) |
                   (bishopAtt(to, occ) & bq) | (rookAtt(to, occ) & rq)) & occ & p->occ[side];
        if (!att) break;
        int t; U64 sel = 0;
        for (t = 0; t < 6; t++) { sel = att & p->bb[side][t]; if (sel) break; }
        d++;
        gain[d] = seeVal[attackerType] - gain[d-1];
        if (t == KING) {
            /* king can only capture if no further attackers of other side */
            U64 att2 = ((pawnA[1][to] & p->bb[0][PAWN]) | (pawnA[0][to] & p->bb[1][PAWN]) |
                   (knightA[to] & (p->bb[0][KNIGHT]|p->bb[1][KNIGHT])) |
                   (kingA[to] & (p->bb[0][KING]|p->bb[1][KING])) |
                   (bishopAtt(to, occ) & bq) | (rookAtt(to, occ) & rq)) & occ & p->occ[side ^ 1];
            if (att2) { d--; break; }
        }
        attackerType = t;
        occ &= ~(sel & -sel);
        side ^= 1;
        if (d >= 31) break;
    }
    while (d > 0) { if (-gain[d] < gain[d-1]) gain[d-1] = -gain[d]; d--; }
    return gain[0];
}

static int qsearch(Pos *p, int alpha, int beta, int ply) {
    nodes++; checkTime();
    if (stopFlag) return 0;
    if (ply >= MAXPLY - 1) return evaluate(p);
    int check = inCheck(p);
    int best = -INF;
    if (!check) {
        int sp = evaluate(p);
        if (sp >= beta) return sp;
        if (sp > alpha) alpha = sp;
        best = sp;
    }
    int mv[256], sc[256];
    int n = gen(p, mv, !check);
    for (int i = 0; i < n; i++) {
        int v = p->board[M_TO(mv[i])];
        int a = p->board[M_FROM(mv[i])] % 6;
        sc[i] = (v >= 0 ? seeVal[v % 6] * 10 : (M_FLAGS(mv[i]) & F_EP ? 1000 : 0)) - a + (M_PROMO(mv[i]) == QUEEN ? 9000 : 0);
    }
    int legal = 0;
    for (int i = 0; i < n; i++) {
        int bi = i; for (int j = i + 1; j < n; j++) if (sc[j] > sc[bi]) bi = j;
        int m = mv[bi]; mv[bi] = mv[i]; mv[i] = m; int t = sc[bi]; sc[bi] = sc[i]; sc[i] = t;
        if (!check) {
            int v = p->board[M_TO(m)];
            if (v >= 0 && best + seeVal[v % 6] + 200 < alpha && !M_PROMO(m)) continue; /* delta */
            if (see(p, m) < 0) continue;
        }
        Pos c;
        if (!make(p, m, &c)) continue;
        legal++;
        int s = -qsearch(&c, -beta, -alpha, ply + 1);
        if (stopFlag) return 0;
        if (s > best) { best = s; if (s > alpha) { alpha = s; if (s >= beta) break; } }
    }
    if (check && !legal) return -MATE + ply;
    return best;
}

static int nonPawnMat(const Pos *p, int c) { return (p->bb[c][KNIGHT]|p->bb[c][BISHOP]|p->bb[c][ROOK]|p->bb[c][QUEEN]) != 0; }

static int search(Pos *p, int alpha, int beta, int depth, int ply, int doNull) {
    int pv = beta - alpha > 1;
    if (ply > 0) {
        nodes++; checkTime();
        if (stopFlag) return 0;
        if (p->half >= 100) { if (!inCheck(p)) return 0; }
        /* repetition along the path */
        for (int i = ply - 2; i >= 0 && i >= ply - p->half; i -= 2)
            if (pathKeys[i] == p->key) return 0;
        if (insufficient(p)) return 0;
        int ma = -MATE + ply; if (ma > alpha) { alpha = ma; if (alpha >= beta) return alpha; }
        int mb = MATE - ply - 1; if (mb < beta) { beta = mb; if (alpha >= beta) return beta; }
    }
    pathKeys[ply] = p->key;
    if (ply >= MAXPLY - 2) return evaluate(p);
    int check = inCheck(p);
    if (check) depth++;
    if (depth <= 0) return qsearch(p, alpha, beta, ply);

    TTE *e = &tt[p->key & ((1ULL << TT_BITS) - 1)];
    int ttMove = 0;
    if (e->key == p->key) {
        ttMove = e->move;
        if (!pv && e->depth >= depth && ply > 0) {
            int s = scoreFromTT(e->score, ply);
            if (e->flag == TT_EXACT || (e->flag == TT_LOWER && s >= beta) || (e->flag == TT_UPPER && s <= alpha)) return s;
        }
    }
    int staticEval = check ? -INF : evaluate(p);
    evalStack[ply] = staticEval;
    if (!pv && !check) {
        if (depth <= 6 && staticEval - 80 * depth >= beta && abs(beta) < MATE_BOUND) return staticEval - 80 * depth;
        if (doNull && depth >= 3 && staticEval >= beta && nonPawnMat(p, p->side)) {
            Pos c = *p;
            c.side ^= 1; c.key ^= zside;
            if (c.ep >= 0) { c.key ^= zep[c.ep]; c.ep = -1; }
            c.half++;
            moveStack[ply] = 0;
            int R = 3 + depth / 4 + (staticEval - beta > 200 ? 1 : 0);
            int s = -search(&c, -beta, -beta + 1, depth - 1 - R, ply + 1, 0);
            if (stopFlag) return 0;
            if (s >= beta) return s > MATE_BOUND ? beta : s;
        }
    }
    /* internal iterative reduction */
    if (!ttMove && depth >= 5 && pv) depth--;

    int mv[256], sc[256];
    int n = gen(p, mv, 0);
    for (int i = 0; i < n; i++) {
        int m = mv[i];
        if (m == ttMove) sc[i] = 1 << 30;
        else {
            int v = p->board[M_TO(m)];
            if (v >= 0 || (M_FLAGS(m) & F_EP) || M_PROMO(m) == QUEEN) {
                int vv = v >= 0 ? seeVal[v % 6] : 100;
                sc[i] = 1000000 + vv * 10 - p->board[M_FROM(m)] % 6 + (M_PROMO(m) == QUEEN ? 9000 : 0);
                if (see(p, m) < 0) sc[i] -= 1100000;
            }
            else if (m == killers[ply][0]) sc[i] = 900000;
            else if (m == killers[ply][1]) sc[i] = 800000;
            else sc[i] = history[p->side][M_FROM(m)][M_TO(m)];
        }
    }
    int best = -INF, bestMove = 0, legal = 0, origAlpha = alpha;
    int quietsTried[256], nq = 0;
    for (int i = 0; i < n; i++) {
        int bi = i; for (int j = i + 1; j < n; j++) if (sc[j] > sc[bi]) bi = j;
        int m = mv[bi]; mv[bi] = mv[i]; mv[i] = m; int t = sc[bi]; sc[bi] = sc[i]; sc[i] = t;
        int isCap = p->board[M_TO(m)] >= 0 || (M_FLAGS(m) & F_EP) || M_PROMO(m);
        Pos c;
        if (!make(p, m, &c)) continue;
        legal++;
        moveStack[ply] = m;
        int givesCheck = inCheck(&c);
        if (!pv && !check && !isCap && !givesCheck && legal > 1 && best > -MATE_BOUND) {
            if (depth <= 3 && legal > 3 + depth * depth * 2) continue;
            if (depth <= 3 && staticEval + 100 + 90 * depth <= alpha) continue;
        }
        if (!pv && !check && !givesCheck && legal > 1 && depth <= 4 && best > -MATE_BOUND && !M_PROMO(m)) {
            if (see(p, m) < (isCap ? -100 : -60) * depth) continue;
        }
        int s;
        if (legal == 1) s = -search(&c, -beta, -alpha, depth - 1, ply + 1, 1);
        else {
            int red = 0;
            if (depth >= 3 && !isCap && !check && !givesCheck && legal > (pv ? 3 : 2)) {
                red = lmrTable[depth < 64 ? depth : 63][legal < 64 ? legal : 63];
                if (pv) red--;
                if (m == killers[ply][0] || m == killers[ply][1]) red--;
                if (red < 0) red = 0;
                if (red > depth - 2) red = depth - 2;
            }
            s = -search(&c, -alpha - 1, -alpha, depth - 1 - red, ply + 1, 1);
            if (s > alpha && red) s = -search(&c, -alpha - 1, -alpha, depth - 1, ply + 1, 1);
            if (s > alpha && s < beta) s = -search(&c, -beta, -alpha, depth - 1, ply + 1, 1);
        }
        if (stopFlag) return 0;
        if (s > best) {
            best = s; bestMove = m;
            if (s > alpha) {
                alpha = s;
                if (s >= beta) {
                    if (!isCap) {
                        if (killers[ply][0] != m) { killers[ply][1] = killers[ply][0]; killers[ply][0] = m; }
                        int bonus = depth * depth;
                        int *h = &history[p->side][M_FROM(m)][M_TO(m)];
                        *h += bonus - *h * bonus / 16384;
                        for (int k = 0; k < nq; k++) { int *h2 = &history[p->side][M_FROM(quietsTried[k])][M_TO(quietsTried[k])]; *h2 -= bonus + *h2 * bonus / 16384; }
                    }
                    break;
                }
            }
        }
        if (!isCap && nq < 256) quietsTried[nq++] = m;
    }
    if (!legal) return check ? -MATE + ply : 0;
    if (p->half >= 100) return 0; /* fifty-move: draw unless mated (handled above) */
    int flag = best >= beta ? TT_LOWER : (best > origAlpha ? TT_EXACT : TT_UPPER);
    if (e->key != p->key || depth >= e->depth || flag == TT_EXACT) {
        e->key = p->key; e->move = bestMove; e->score = (int16_t)scoreToTT(best, ply); e->depth = (int8_t)depth; e->flag = (uint8_t)flag;
    }
    return best;
}

/* ---------------- root ---------------- */
typedef struct { int move; int score; int depth; int order; } RootMove;

static int cmpRoot(const void *a, const void *b) {
    const RootMove *x = a, *y = b;
    if (x->score != y->score) return y->score - x->score;
    return x->order - y->order;
}

static int analyse(Pos *root, int ms, RootMove *rm) {
    int mv[256];
    int n = gen(root, mv, 0), k = 0;
    for (int i = 0; i < n; i++) { Pos c; if (make(root, mv[i], &c)) { rm[k].move = mv[i]; rm[k].score = 0; rm[k].depth = 0; rm[k].order = k; k++; } }
    if (k == 0) return 0;
    double budget = ms * 0.8 - 20; if (budget < 5) budget = 5;
    hardLimit = budget;
    /* quick ordering at depth 0: qsearch */
    for (int i = 0; i < k; i++) {
        Pos c; make(root, rm[i].move, &c);
        pathKeys[0] = root->key;
        rm[i].score = -qsearch(&c, -INF, INF, 1);
    }
    for (int depth = 1; depth < 100; depth++) {
        qsort(rm, k, sizeof(RootMove), cmpRoot);
        for (int i = 0; i < k; i++) rm[i].order = i;
        if (depth > 1 && elapsed_ms() > budget * 0.6) break;
        int newScore[256]; int done = 0;
        for (int i = 0; i < k; i++) {
            Pos c; make(root, rm[i].move, &c);
            pathKeys[0] = root->key; moveStack[0] = rm[i].move; evalStack[0] = inCheck(root) ? -INF : evaluate(root);
            int prev = rm[i].score, s;
            if (depth <= 2 || abs(prev) > MATE_BOUND) s = -search(&c, -INF, INF, depth - 1, 1, 1);
            else {
                int dl = 25, dh = 25;
                for (;;) {
                    int a = prev - dl, b = prev + dh;
                    if (a < -INF) a = -INF; if (b > INF) b = INF;
                    s = -search(&c, -b, -a, depth - 1, 1, 1);
                    if (stopFlag) break;
                    if (s <= a && a > -INF) { dl *= 4; continue; }
                    if (s >= b && b < INF) { dh *= 4; continue; }
                    break;
                }
            }
            if (stopFlag) break;
            newScore[i] = s; done = i + 1;
            rm[i].score = s; rm[i].depth = depth;
        }
        (void)newScore; (void)done;
        if (getenv("TDEBUG")) fprintf(stderr, "depth %d nodes %lld time %.0f best %d\n", depth, nodes, elapsed_ms(), rm[0].score);
        if (stopFlag) break;
        /* stop early if forced mate found for best move and depth sufficient */
        if (k == 1 && depth >= 6) break;
    }
    qsort(rm, k, sizeof(RootMove), cmpRoot);
    return k;
}

int main(int argc, char **argv) {
    startT = now_ms();
    if (argc < 3) { fprintf(stderr, "usage: engine move|analyze \"<position>\" <ms>\n"); return 1; }
    int ms = argc >= 4 ? atoi(argv[3]) : 1000;
    if (ms <= 0) ms = 1000;
    init_tables(); init_eval();
    for (int d = 0; d < 64; d++) for (int m = 0; m < 64; m++) lmrTable[d][m] = (d && m) ? (int)(0.75 + log(d) * log(m) / 2.25) : 0;
    tt = calloc((size_t)1 << TT_BITS, sizeof(TTE));
    if (!tt) return 1;
    Pos p;
    if (!parse_pos(&p, argv[2])) { fprintf(stderr, "bad position\n"); return 1; }
    if (!strcmp(argv[1], "legal")) {
        int mv[256]; int n = gen(&p, mv, 0); char b2[16];
        for (int i = 0; i < n; i++) { Pos c; if (make(&p, mv[i], &c)) { mvstr(mv[i], b2); printf("%s\n", b2); } }
        return 0;
    }
    static RootMove rm[256];
    int k = analyse(&p, ms, rm);
    char buf[16];
    if (k == 0) { printf("none\n"); return 0; }
    if (!strcmp(argv[1], "analyze")) {
        for (int i = 0; i < k; i++) { mvstr(rm[i].move, buf); printf("%s %d\n", buf, rm[i].score); }
    } else {
        mvstr(rm[0].move, buf); printf("%s\n", buf);
    }
    fflush(stdout);
    return 0;
}

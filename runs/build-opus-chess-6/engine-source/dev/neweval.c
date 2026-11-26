enum {
    T_MAT = 0,
    T_PST = 7,
    T_DOUBLED = T_PST + 384,
    T_ISOLATED,
    T_PASSED,
    T_PASSBLK = T_PASSED + 8,
    T_PASS_OWNK = T_PASSBLK + 8,
    T_PASS_ENK,
    T_OUTPOST,
    T_MOBN,
    T_MOBB = T_MOBN + 9,
    T_MOBR = T_MOBB + 14,
    T_MOBQ = T_MOBR + 15,
    T_ROOK7 = T_MOBQ + 28,
    T_ROOKOPEN,
    T_ROOKSEMI,
    T_SHIELD2,
    T_SHIELDMISS,
    T_SHIELDOPEN,
    T_BPAIR,
    NTERMS
};
static int Pm[NTERMS], Pe[NTERMS];
static int trace_on, tr[NTERMS], tr_phase, tr_mgc, tr_egc, tr_scalew, tr_scaleb, tr_skip;

#ifdef TUNED
#include "params.h"
static void init_params(void) {
    for (int i = 0; i < NTERMS; i++) { Pm[i] = tuned_mg[i]; Pe[i] = tuned_eg[i]; }
}
#else
static void init_params(void) {
    const int *pm[7] = {0, pst_p, pst_n, pst_b, pst_r, pst_q, pst_k};
    for (int t = 1; t <= 6; t++) {
        Pm[T_MAT + t] = val_mg[t]; Pe[T_MAT + t] = val_eg[t];
        for (int i = 0; i < 64; i++) {
            int v = pm[t][i], e;
            switch (t) {
            case PAWN: e = pst_pe[i]; break;
            case KNIGHT: case BISHOP: e = v / 2; break;
            case ROOK: e = 0; break;
            case QUEEN: e = v; break;
            default: e = pst_ke[i];
            }
            Pm[T_PST + (t - 1) * 64 + i] = v; Pe[T_PST + (t - 1) * 64 + i] = e;
        }
    }
    Pm[T_DOUBLED] = -8; Pe[T_DOUBLED] = -15;
    Pm[T_ISOLATED] = -10; Pe[T_ISOLATED] = -12;
    for (int r = 0; r < 8; r++) {
        Pm[T_PASSED + r] = passed_mg[r]; Pe[T_PASSED + r] = passed_eg[r];
        Pm[T_PASSBLK + r] = 0; Pe[T_PASSBLK + r] = -passed_eg[r] / 3;
    }
    Pe[T_PASS_OWNK] = -1; Pe[T_PASS_ENK] = 2;
    Pm[T_OUTPOST] = 20; Pe[T_OUTPOST] = 10;
    for (int m = 0; m < 9; m++) { Pm[T_MOBN + m] = (m - 4) * 4; Pe[T_MOBN + m] = (m - 4) * 4; }
    for (int m = 0; m < 14; m++) { Pm[T_MOBB + m] = (m - 6) * 5; Pe[T_MOBB + m] = (m - 6) * 5; }
    for (int m = 0; m < 15; m++) { Pm[T_MOBR + m] = (m - 6) * 2; Pe[T_MOBR + m] = (m - 6) * 4; }
    for (int m = 0; m < 28; m++) { Pm[T_MOBQ + m] = (m - 12); Pe[T_MOBQ + m] = (m - 12) * 2; }
    Pm[T_ROOK7] = 15; Pe[T_ROOK7] = 25;
    Pm[T_ROOKOPEN] = 25; Pe[T_ROOKOPEN] = 10;
    Pm[T_ROOKSEMI] = 12; Pe[T_ROOKSEMI] = 5;
    Pm[T_SHIELD2] = -8; Pm[T_SHIELDMISS] = -20; Pm[T_SHIELDOPEN] = -5;
    Pm[T_BPAIR] = 30; Pe[T_BPAIR] = 50;
}
#endif

#define ADD(c, T, n) do { int _n = (n); mg[c] += _n * Pm[T]; eg[c] += _n * Pe[T]; \
    if (trace_on) tr[T] += (c) == WHITE ? _n : -_n; } while (0)

static int evaluate_raw(void) {
    int mg[2] = {0, 0}, eg[2] = {0, 0};
    int phase = 0;
    int katt_n[2] = {0, 0}, katt_u[2] = {0, 0};
    int pawnfiles[2][10];
    int pawnmin[2][10], pawnmax[2][10];
    int npieces[2][7];
    memset(pawnfiles, 0, sizeof pawnfiles);
    memset(npieces, 0, sizeof npieces);
    if (trace_on) { memset(tr, 0, sizeof tr); tr_mgc = tr_egc = tr_scalew = tr_scaleb = tr_skip = 0; }
    int plist[64], np = 0;
    for (int c = 0; c < 2; c++)
        for (int f = 0; f < 10; f++) { pawnmin[c][f] = 8; pawnmax[c][f] = -1; }
    for (int s = 0; s < 128; s++) {
        if (OFFB(s)) { s += 7; continue; }
        int pc = board[s];
        if (!pc) continue;
        plist[np++] = s;
        int c = COL(pc), t = TYP(pc);
        npieces[c][t]++;
        if (t == PAWN) {
            int f = FILE_(s) + 1, r = RANK(s);
            pawnfiles[c][f]++;
            if (r < pawnmin[c][f]) pawnmin[c][f] = r;
            if (r > pawnmax[c][f]) pawnmax[c][f] = r;
        }
    }
    int minors[2], majors[2];
    for (int c = 0; c < 2; c++) {
        minors[c] = npieces[c][KNIGHT] + npieces[c][BISHOP];
        majors[c] = npieces[c][ROOK] + npieces[c][QUEEN];
    }
    if (!npieces[0][PAWN] && !npieces[1][PAWN] && !majors[0] && !majors[1] && minors[0] <= 1 && minors[1] <= 1) {
        tr_skip = 1;
        return 0;
    }

    for (int pi = 0; pi < np; pi++) {
        int s = plist[pi];
        int pc = board[s];
        int c = COL(pc), t = TYP(pc);
        int idx = c == WHITE ? (7 - RANK(s)) * 8 + FILE_(s) : RANK(s) * 8 + FILE_(s);
        ADD(c, T_MAT + t, 1);
        ADD(c, T_PST + (t - 1) * 64 + idx, 1);
        phase += phase_w[t];
        int f = FILE_(s) + 1;
        int r = RANK(s), rel = c == WHITE ? r : 7 - r;
        switch (t) {
        case PAWN: {
            if (pawnfiles[c][f] > 1) ADD(c, T_DOUBLED, 1);
            if (!pawnfiles[c][f - 1] && !pawnfiles[c][f + 1]) ADD(c, T_ISOLATED, 1);
            int e = c ^ 1, passed = 1;
            for (int ff = f - 1; ff <= f + 1; ff++) {
                if (!pawnfiles[e][ff]) continue;
                if (c == WHITE) { if (pawnmax[e][ff] > r) { passed = 0; break; } }
                else { if (pawnmin[e][ff] < r) { passed = 0; break; } }
            }
            if (passed) {
                ADD(c, T_PASSED + rel, 1);
                int front = s + (c == WHITE ? 16 : -16);
                if (!OFFB(front)) {
                    if (board[front]) ADD(c, T_PASSBLK + rel, 1);
                    ADD(c, T_PASS_OWNK, dist(ksq[c], front) * rel);
                    ADD(c, T_PASS_ENK, dist(ksq[e], front) * rel);
                }
            }
            break;
        }
        case KNIGHT: {
            int kz = 0;
            if (rel >= 3 && rel <= 5) {
                int bk = s + (c == WHITE ? -16 : 16), mp = MK(PAWN, c);
                if ((!OFFB(bk - 1) && board[bk - 1] == mp) || (!OFFB(bk + 1) && board[bk + 1] == mp)) {
                    int e = c ^ 1, safe = 1;
                    for (int ff = f - 1; ff <= f + 1; ff += 2) {
                        if (!pawnfiles[e][ff]) continue;
                        if (c == WHITE ? pawnmax[e][ff] > r : pawnmin[e][ff] < r) safe = 0;
                    }
                    if (safe) ADD(c, T_OUTPOST, 1);
                }
            }
            int mob = 0;
            int pd = c == WHITE ? 16 : -16;
            int ep_ = MK(PAWN, c ^ 1);
            for (int i = 0; i < 8; i++) {
                int to = s + knight_off[i];
                if (OFFB(to)) continue;
                if (dist(to, ksq[c ^ 1]) <= 1) kz++;
                if (board[to] && COL(board[to]) == c) continue;
                int a1 = to + pd - 1, a2 = to + pd + 1;
                if ((!OFFB(a1) && board[a1] == ep_) || (!OFFB(a2) && board[a2] == ep_)) continue;
                mob++;
            }
            ADD(c, T_MOBN + mob, 1);
            if (kz) { katt_n[c]++; katt_u[c] += 2 * kz; }
            break;
        }
        case BISHOP:
        case ROOK:
        case QUEEN: {
            if (t == ROOK) {
                if (rel == 6) ADD(c, T_ROOK7, 1);
                if (!pawnfiles[c][f]) {
                    if (!pawnfiles[c ^ 1][f]) ADD(c, T_ROOKOPEN, 1);
                    else ADD(c, T_ROOKSEMI, 1);
                }
            }
            int mob = 0, kz = 0;
            int ek = ksq[c ^ 1];
            for (int i = 0; i < 8; i++) {
                int d = king_off[i];
                int diag = i < 4;
                if (t == BISHOP && !diag) continue;
                if (t == ROOK && diag) continue;
                int to = s + d;
                while (!OFFB(to)) {
                    if (dist(to, ek) <= 1) kz++;
                    if (board[to]) { if (COL(board[to]) != c) mob++; break; }
                    mob++;
                    to += d;
                }
            }
            if (t == BISHOP) ADD(c, T_MOBB + (mob > 13 ? 13 : mob), 1);
            else if (t == ROOK) ADD(c, T_MOBR + (mob > 14 ? 14 : mob), 1);
            else ADD(c, T_MOBQ + (mob > 27 ? 27 : mob), 1);
            if (kz) { katt_n[c]++; katt_u[c] += (t == QUEEN ? 4 : t == ROOK ? 3 : 2) * kz; }
            break;
        }
        case KING: {
            if (rel <= 1) {
                for (int ff = f - 1; ff <= f + 1; ff++) {
                    if (ff < 1 || ff > 8) continue;
                    int fl = ff - 1;
                    int s1 = s + (c == WHITE ? 16 : -16) + (fl - FILE_(s));
                    int s2 = s1 + (c == WHITE ? 16 : -16);
                    int mp = MK(PAWN, c);
                    if (!OFFB(s1) && board[s1] == mp) continue;
                    if (!OFFB(s2) && board[s2] == mp) { ADD(c, T_SHIELD2, 1); continue; }
                    ADD(c, T_SHIELDMISS, 1);
                    if (!pawnfiles[c ^ 1][ff]) ADD(c, T_SHIELDOPEN, 1);
                }
            }
            break;
        }
        }
    }
    int kmg = 0;
    for (int c = 0; c < 2; c++) {
        if (katt_n[c] >= 2) {
            int u = katt_u[c];
            int b = u * u * (katt_n[c] >= 3 ? 2 : 1) / 8;
            if (!npieces[c][QUEEN]) b /= 2;
            if (b > 300) b = 300;
            kmg += c == WHITE ? b : -b;
        }
    }
    for (int c = 0; c < 2; c++)
        if (npieces[c][BISHOP] >= 2) ADD(c, T_BPAIR, 1);
    if (phase > 24) phase = 24;
    int mgs = mg[WHITE] - mg[BLACK] + kmg, egs = eg[WHITE] - eg[BLACK];
    int matw = 0, matb = 0;
    for (int t = KNIGHT; t <= QUEEN; t++) { matw += npieces[0][t] * val_eg[t]; matb += npieces[1][t] * val_eg[t]; }
    int mop = 0;
    if ((!npieces[0][PAWN] && !npieces[1][PAWN]) || phase <= 6) {
        int diff = matw - matb;
        if (diff > 250 || diff < -250) {
            int win = diff > 0 ? WHITE : BLACK, lose = win ^ 1;
            int lk = ksq[lose];
            int cd = abs(2 * FILE_(lk) - 7) + abs(2 * RANK(lk) - 7);
            int bonus = cd * 8 + (14 - 2 * dist(ksq[win], lk)) * 4;
            mop = win == WHITE ? bonus : -bonus;
        }
    }
    egs += mop;
    int sw = !npieces[WHITE][PAWN] && matw - matb <= 330;
    int sb = !npieces[BLACK][PAWN] && matb - matw <= 330;
    if (trace_on) { tr_phase = phase; tr_mgc = kmg; tr_egc = mop; tr_scalew = sw; tr_scaleb = sb; }
    int score = (mgs * phase + egs * (24 - phase)) / 24;
    if (score > 0 ? sw : sb) score /= 8;
    score += side == WHITE ? 10 : -10;
    return side == WHITE ? score : -score;
}

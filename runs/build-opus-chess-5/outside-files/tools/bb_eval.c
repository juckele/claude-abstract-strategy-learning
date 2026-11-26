
static const int passed_mg[8] = {0, 5, 8, 14, 28, 48, 80, 0};
static const int passed_eg[8] = {0, 12, 18, 32, 55, 90, 140, 0};
static const int king_att_pen[16] = {0, 0, 8, 20, 36, 56, 80, 105, 130, 155, 180, 200, 215, 225, 230, 235};

static int evaluate_full(void);
static void init_zone(void) {}
#define EC_SIZE (1u << 18)
static U64 ec_key[EC_SIZE];
static int ec_val[EC_SIZE];
static int evaluate(void) {
    unsigned i = (unsigned)(hash & (EC_SIZE - 1));
    int v;
    if (ec_key[i] == hash) v = ec_val[i];
    else { v = evaluate_full(); ec_key[i] = hash; ec_val[i] = v; }
    if (halfmove > 8) v = v * (208 - halfmove) / 200;
    return v;
}

#define FILE_A 0x0101010101010101ULL
#define FILE_H 0x8080808080808080ULL
static inline U64 pawn_attacks_bb(U64 p, int c) {
    if (c == WHITE) return ((p & ~FILE_A) << 7) | ((p & ~FILE_H) << 9);
    return ((p & ~FILE_A) >> 9) | ((p & ~FILE_H) >> 7);
}

static int evaluate_full(void) {
    int mg[2] = {0, 0}, eg[2] = {0, 0};
    int phase = 0;
    int nonpawn[2] = {0, 0}, bishops[2] = {0, 0}, bcol[2] = {0, 0};
    int katt[2] = {0, 0};
    U64 patt[2] = { pawn_attacks_bb(pbb[MK(0, P)], 0), pawn_attacks_bb(pbb[MK(1, P)], 1) };
    for (int c = 0; c < 2; c++) {
        int oc = c ^ 1;
        U64 own = occ_c[c];
        U64 myp = pbb[MK(c, P)], opp = pbb[MK(oc, P)];
        int ek = ksq[oc];
        U64 ezone = king_zone[ek];
        for (int t = P; t <= K; t++) {
            U64 pcs = pbb[MK(c, t)];
            while (pcs) {
                int s = LSB(pcs); pcs &= pcs - 1;
                int f = FILE_OF(s), r = RANK_OF(s);
                int rr = c == WHITE ? r : 7 - r;
                int idx = c == WHITE ? s : (7 - r) * 8 + f;
                mg[c] += mat_mg[t] + pst_mg[t][idx];
                eg[c] += mat_eg[t] + pst_eg[t][idx];
                phase += phase_w[t];
                if (t != P && t != K) nonpawn[c] += mat_mg[t];
                if (t == P) {
                    if (POP(myp & file_mask[f]) > 1) { mg[c] -= 6; eg[c] -= 12; }
                    if (!(myp & adj_files[f])) { mg[c] -= 10; eg[c] -= 10; }
                    else {
                        U64 ph = 0;
                        if (f > 0) ph |= BIT(s - 1);
                        if (f < 7) ph |= BIT(s + 1);
                        if ((pawn_att[oc][s] & myp) || (ph & myp)) { mg[c] += 4 + 3 * rr; eg[c] += 2 + 3 * rr; }
                    }
                    if (!(passed_mask[c][s] & opp) && !(front_span[c][s] & myp)) {
                        mg[c] += passed_mg[rr];
                        int bonus = passed_eg[rr];
                        int stop = s + (c == WHITE ? 8 : -8);
                        if (stop >= 0 && stop < 64) {
                            if (board[stop]) bonus = bonus * 2 / 3;
                            int dk_e = dist_tab[ek][stop], dk_o = dist_tab[ksq[c]][stop];
                            bonus += (dk_e * 5 - dk_o * 2) * rr / 3;
                        }
                        eg[c] += bonus;
                        if (cnt[MK(oc, N)] + cnt[MK(oc, B)] + cnt[MK(oc, R)] + cnt[MK(oc, Q)] == 0) {
                            int promo = c == WHITE ? 56 + f : f;
                            int dpro = 7 - rr;
                            if (rr == 1) dpro--;
                            int kd = dist_tab[ek][promo];
                            if (side != c) kd--;
                            if (!(front_span[c][s] & occ) && kd > dpro) eg[c] += 500;
                        }
                    }
                    int th = POP(pawn_att[c][s] & occ_c[oc] & ~opp & ~pbb[MK(oc, K)]);
                    mg[c] += 35 * th; eg[c] += 25 * th;
                    continue;
                }
                if (t == K) continue;
                int mob, att;
                if (t == N) {
                    if (rr >= 3 && rr <= 5) {
                        int safe = !(passed_mask[c][s] & adj_files[f] & opp);
                        int prot = (pawn_att[oc][s] & myp) != 0;
                        if (safe && prot) { mg[c] += 25; eg[c] += 12; }
                        else if (safe) mg[c] += 10;
                    }
                    U64 a = knight_att[s] & ~own;
                    mob = POP(a & ~patt[oc]);
                    att = POP(a & ezone);
                    mg[c] += (mob - 4) * 4; eg[c] += (mob - 4) * 4;
                } else if (t == B) {
                    bishops[c]++; bcol[c] |= 1 << ((f + r) & 1);
                    U64 a = bishop_att(s, occ);
                    mob = POP(a & ~own); att = POP(a & ezone);
                    mg[c] += (mob - 6) * 5; eg[c] += (mob - 6) * 5;
                } else if (t == R) {
                    U64 a = rook_att(s, occ);
                    mob = POP(a & ~own); att = POP(a & ezone);
                    mg[c] += (mob - 7) * 2; eg[c] += (mob - 7) * 4;
                    if (!(myp & file_mask[f])) {
                        if (!(opp & file_mask[f])) { mg[c] += 25; eg[c] += 10; }
                        else { mg[c] += 12; eg[c] += 5; }
                    }
                } else {
                    U64 a = bishop_att(s, occ) | rook_att(s, occ);
                    mob = POP(a & ~own); att = POP(a & ezone);
                    mg[c] += (mob - 13); eg[c] += (mob - 13) * 2;
                }
                if (att) katt[oc] += att * (t == Q ? 4 : (t == R ? 3 : 2));
            }
        }
    }
    for (int c = 0; c < 2; c++) {
        if (bishops[c] >= 2) { mg[c] += 30; eg[c] += 45; }
        int k = ksq[c], kf = FILE_OF(k), kr = RANK_OF(k);
        int rr = c == WHITE ? kr : 7 - kr;
        U64 myp = pbb[MK(c, P)];
        if (rr <= 1) {
            int shield = 0;
            for (int f = kf - 1; f <= kf + 1; f++) {
                if (f < 0 || f > 7) continue;
                int r1 = kr + (c == WHITE ? 1 : -1), r2 = kr + (c == WHITE ? 2 : -2);
                if (r1 >= 0 && r1 < 8 && (myp & BIT(r1 * 8 + f))) shield += 2;
                else if (r2 >= 0 && r2 < 8 && (myp & BIT(r2 * 8 + f))) shield += 1;
                if (!(myp & file_mask[f])) mg[c] -= 12;
            }
            mg[c] += shield * 8;
        }
        int a = katt[c] / 2;
        if (a > 15) a = 15;
        if (nonpawn[c ^ 1] >= mat_mg[Q]) mg[c] -= king_att_pen[a];
        else mg[c] -= king_att_pen[a] / 2;
    }
    if (phase > 24) phase = 24;
    int mgs = mg[WHITE] - mg[BLACK], egs = eg[WHITE] - eg[BLACK];
    int npawns[2] = { cnt[MK(0, P)], cnt[MK(1, P)] };
    for (int c = 0; c < 2; c++) {
        if (npawns[c ^ 1] == 0 && nonpawn[c] - nonpawn[c ^ 1] >= 400) {
            int ek = ksq[c ^ 1], ok = ksq[c];
            int ef = FILE_OF(ek), er = RANK_OF(ek);
            int edge = (ef < 4 ? 3 - ef : ef - 4) + (er < 4 ? 3 - er : er - 4);
            int dist = abs(ef - FILE_OF(ok)) + abs(er - RANK_OF(ok));
            int bonus = edge * 15 + (14 - dist) * 6;
            egs += c == WHITE ? bonus : -bonus;
        }
    }
    int score = (mgs * phase + egs * (24 - phase)) / 24;
    if (bishops[0] == 1 && bishops[1] == 1 && bcol[0] != bcol[1] &&
        nonpawn[0] == mat_mg[B] && nonpawn[1] == mat_mg[B]) score = score / 2;
    int strong = score > 0 ? WHITE : BLACK;
    if (npawns[strong] == 0) {
        int diff = nonpawn[strong] - nonpawn[strong ^ 1];
        if (nonpawn[strong] <= mat_mg[B]) score /= 16;
        else if (diff < 400) score /= 4;
    }
    score = side == WHITE ? score : -score;
    return score + 10;
}

static int insufficient(void) {
    if (cnt[MK(0, P)] | cnt[MK(1, P)] | cnt[MK(0, R)] | cnt[MK(1, R)] | cnt[MK(0, Q)] | cnt[MK(1, Q)]) return 0;
    return cnt[MK(0, N)] + cnt[MK(1, N)] + cnt[MK(0, B)] + cnt[MK(1, B)] <= 1;
}


static int see(int m) {
    static const int v[7] = {0, 100, 320, 330, 500, 900, 20000};
    int from = M_FROM(m), to = M_TO(m);
    int gain[40], d = 0;
    int captured = board[to];
    gain[0] = captured ? v[TYP(captured)] : ((M_FLAG(m) & F_EP) ? 100 : 0);
    int onsq = v[TYP(board[from])];
    U64 o = occ ^ BIT(from);
    if (M_FLAG(m) & F_EP) o ^= BIT(to + (side == WHITE ? -8 : 8));
    U64 bq = pbb[MK(0, B)] | pbb[MK(1, B)] | pbb[MK(0, Q)] | pbb[MK(1, Q)];
    U64 rq = pbb[MK(0, R)] | pbb[MK(1, R)] | pbb[MK(0, Q)] | pbb[MK(1, Q)];
    U64 atts = attackers_to(to, o) & o;
    int stm = side ^ 1;
    while (d < 38) {
        U64 my = atts & occ_c[stm];
        if (!my) break;
        int t, sq = -1;
        for (t = P; t <= K; t++) { U64 b = my & pbb[MK(stm, t)]; if (b) { sq = LSB(b); break; } }
        if (sq < 0) break;
        d++;
        gain[d] = onsq - gain[d - 1];
        onsq = v[t];
        o ^= BIT(sq);
        atts |= (bishop_att(to, o) & bq) | (rook_att(to, o) & rq);
        atts &= o;
        stm ^= 1;
    }
    while (d > 0) { int x = -gain[d - 1]; if (gain[d] > x) x = gain[d]; gain[d - 1] = -x; d--; }
    return gain[0];
}

/* Local self-play harness (testing only; not part of the engine).
 * Usage: selfplay <games> <ms> [verbose]
 * Plays the engine against itself, both sides with the same search at <ms> per move,
 * and reports the final scores. */
#define main engine_main
#include "../engine.c"
#undef main

static void print_board(const Pos *p) {
    for (int r = 8; r >= 0; r--) {
        for (int c = 0; c < 9; c++) {
            static const char sym[] = ".ABCDWabcdw";
            putchar(sym[p->b[r * 9 + c]]);
        }
        putchar('\n');
    }
}

int main(int argc, char **argv) {
    if (argc < 3) return 2;
    int games = atoi(argv[1]);
    long ms = atol(argv[2]);
    int verbose = 0;
    int tb[2] = {0, 0}, mb[2] = {0, 0};
    if (argc > 3) { tb[0] = tb[1] = atoi(argv[3]); }
    if (argc > 4) { mb[0] = mb[1] = atoi(argv[4]); }
    if (argc > 5) { tb[1] = atoi(argv[5]); }
    if (argc > 6) { mb[1] = atoi(argv[6]); }
    if (argc > 7) { verbose = 1; }
    init_zobrist();
    tt = calloc(TT_SIZE, sizeof *tt);
    int blueWins = 0, redWins = 0;
    long sumDiff = 0;
    for (int g = 0; g < games; g++) {
        Pos p;
        parse_pos("ddddddddd/ddddddddd/........./........./........./........./........./DDDDDDDDD/DDDDDDDDD B", &p);
        int plies = 0;
        int blueSide = g % 2; /* engine index for Blue; colours alternate between games */
        while (1) {
            int nb, nr;
            counts(&p, &nb, &nr);
            if (nb == 0 && nr == 0) break;
            uint16_t mv[MAXMOVES];
            int n = root_moves(&p, mv);
            if (n == 0) break;
            uint16_t chosen;
            if (n == 1) {
                chosen = mv[0];
            } else {
                memset(tt, 0, sizeof(TTE) * TT_SIZE);
                int who = p.turn == 0 ? blueSide : 1 - blueSide;
                g_troop_bonus = tb[who];
                g_march_bonus = mb[who];
                RootMove res[MAXMOVES];
                int depth;
                nodes = 0;
                stop = 0;
                deadline_ms = now_ms() + (uint64_t)ms * 85u / 100u;
                search_root(&p, full_key(&p), res, &depth);
                chosen = res[0].mv;
            }
            Pos q;
            uint64_t nk;
            apply(&p, full_key(&p), chosen, &q, &nk);
            p = q;
            plies++;
            if (verbose) {
                char buf[16];
                movestr(chosen, buf);
                printf("%d %s\n", plies, buf);
            }
        }
        int bs = 0, rs = 0;
        for (int i = 0; i < 81; i++) {
            int c = p.b[i];
            if (!c) continue;
            if (c <= 5) bs += rowscore(0, i);
            else rs += rowscore(1, i);
        }
        if (verbose) print_board(&p);
        printf("game %d: Blue %d Red %d plies %d %s\n", g, bs, rs, plies, bs > rs ? "Blue" : "Red");
        int e0 = blueSide == 0 ? bs - rs : rs - bs; /* engine 0 margin */
        sumDiff += e0;
        if (e0 > 0) blueWins++;
        else redWins++;
    }
    printf("engine0 wins %d engine1 wins %d; engine0 average margin %.2f\n", blueWins, redWins, (double)sumDiff / games);
    return 0;
}

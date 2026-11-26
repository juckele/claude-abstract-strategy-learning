/* Test helper: lists legal moves of a position and the position after a move,
 * using the engine's own rules code. Build: cc -DENGINE_TEST -include ... (see run_checks.sh). */
#define main engine_main
#include "../engine.c"
#undef main
#include <stdio.h>

static void pos_str(const Pos *p, char *out) {
    int k = 0;
    for (int r = 8; r >= 0; r--) {
        for (int c = 0; c < 9; c++) {
            int i = r * 9 + c, ch = '.';
            if (p->kind[i]) {
                int o = p->owner[i], kd = p->kind[i];
                if (kd == 5) ch = o == 0 ? 'W' : 'w';
                else ch = (o == 0 ? 'A' : 'a') + (kd - 1);
            }
            out[k++] = (char)ch;
        }
        if (r) out[k++] = '/';
    }
    out[k++] = ' ';
    out[k++] = p->side == 0 ? 'B' : 'R';
    out[k] = 0;
}

int main(int argc, char **argv) {
    init_keys();
    tt = calloc((size_t)1 << TT_BITS, sizeof(TTE));
    ttmask = ((uint64_t)1 << TT_BITS) - 1;
    Pos p;
    if (parse_position(argv[1], &p)) { printf("BADPOS\n"); return 1; }
    if (is_terminal(&p)) { printf("OVER %d\n", eval_blue(&p) / 2); return 0; }
    uint16_t mv[N * 8];
    int n = gen(&p, mv, 0);
    for (int i = 0; i < n; i++) {
        char b[32];
        move_str(mv[i], b);
        printf("L %s\n", b);
    }
    if (argc > 2 && strcmp(argv[2], "-") != 0) {
        /* find the move by notation */
        for (int i = 0; i < n; i++) {
            char b[32];
            move_str(mv[i], b);
            if (strcmp(b, argv[2]) == 0) {
                Pos q;
                make_move(&p, mv[i], &q);
                char s[128];
                pos_str(&q, s);
                printf("R %s\n", s);
                /* hash consistency: incremental hash equals recomputed hash */
                Pos chk = q;
                set_position_hash(&chk);
                if (chk.hash != q.hash) printf("HASHMISMATCH\n");
                return 0;
            }
        }
        printf("NOMOVE\n");
    }
    return 0;
}

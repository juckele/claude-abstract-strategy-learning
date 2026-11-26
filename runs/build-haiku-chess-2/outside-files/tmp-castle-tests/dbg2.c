#define main engine_main
#include "/private/tmp/castle-batch/ef310550-97d9-47d7-85f7-5db30e71eede/build-haiku-chess-2/work/engine.c"
#undef main
int main(int argc, char **argv) {
    init_tables();
    tt = calloc((size_t)1 << TT_BITS, sizeof(TTE)); ttmask = ((u64)1 << TT_BITS) - 1;
    allow_stop = 0; stopped = 0; node_limit = 0;
    Pos p; parse_fen(&p, argv[1]);
    Move mv[256]; int n = gen(&p, mv, 0);
    for (int i = 0; i < n; i++) {
        char b[8]; move_str(&mv[i], b);
        if (strcmp(b, argv[2]) != 0) continue;
        Pos c = p; make(&c, &mv[i]);
        for (int d = 0; d <= 4; d++) {
            memset(tt, 0, sizeof(TTE) << TT_BITS);
            int s = -negamax(&c, d, 1, -INF, INF, 1);
            printf("depth %d score %d\n", d, s);
        }
    }
    return 0;
}

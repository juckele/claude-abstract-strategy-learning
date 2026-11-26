#define main engine_main
#include "/private/tmp/castle-batch/ef310550-97d9-47d7-85f7-5db30e71eede/build-haiku-chess-2/work/engine.c"
#undef main
int main(int argc, char **argv) {
    init_tables();
    Pos p; parse_fen(&p, argv[1]);
    printf("eval %d key-ok %d\n", evaluate(&p), full_key(&p) == p.key);
    Move mv[256]; int n = gen(&p, mv, 0);
    for (int i = 0; i < n; i++) {
        if (!legal_move(&p, &mv[i])) continue;
        Pos c = p; make(&c, &mv[i]);
        char b[8]; move_str(&mv[i], b);
        printf("%s eval-after(opp persp) %d keyok %d\n", b, evaluate(&c), full_key(&c) == c.key);
    }
    return 0;
}

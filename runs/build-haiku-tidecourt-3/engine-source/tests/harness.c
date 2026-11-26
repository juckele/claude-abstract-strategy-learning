/* Test harness: includes the engine and plays random games with its rules.
 *   harness walk <seed> <games> <maxplies>   prints POS / LEGAL / MOVE lines
 *   harness legal "<position>"               prints sorted legal moves
 */
#define main engine_main
#include "../engine.c"
#undef main

static void fmt_pos(char *buf, const Pos *p) {
    char *o = buf;
    static const char LET[7] = {'?', 'M', 'C', 'E', 'B', 'S', 'L'};
    for (int r = 7; r >= 0; r--) {
        for (int c = 0; c < 8; c++) {
            uint8_t pc = p->b[r * 8 + c];
            if (!pc) *o++ = '.';
            else {
                char ch = LET[ptype(pc)];
                if (pside(pc)) ch = (char)(ch - 'A' + 'a');
                *o++ = ch;
            }
        }
        if (r > 0) *o++ = '/';
    }
    o += sprintf(o, " %c ", p->side ? 'I' : 'P');
    if (!p->shelter) *o++ = '-';
    if (p->shelter & 1) *o++ = 'A';
    if (p->shelter & 2) *o++ = 'H';
    if (p->shelter & 4) *o++ = 'a';
    if (p->shelter & 8) *o++ = 'h';
    if (p->ep >= 0) o += sprintf(o, " %d%d", (p->ep & 7) + 1, (p->ep >> 3) + 1);
    else o += sprintf(o, " -");
    sprintf(o, " %d", p->counter);
}

static int cmpstr(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static void print_legal(const Pos *p) {
    Move lm[MAXMOVES];
    int n = gen_legal(p, lm);
    char *names[MAXMOVES];
    char bufs[MAXMOVES][32];
    for (int i = 0; i < n; i++) {
        fmt_move(bufs[i], sizeof bufs[i], lm[i], p->side);
        names[i] = bufs[i];
    }
    qsort(names, (size_t)n, sizeof names[0], cmpstr);
    printf("LEGAL");
    for (int i = 0; i < n; i++) printf(" %s", names[i]);
    printf("\n");
}

int main(int argc, char **argv) {
    init_tables();
    if (argc >= 3 && strcmp(argv[1], "legal") == 0) {
        Pos p;
        if (!parse_position(argv[2], &p)) return 2;
        print_legal(&p);
        return 0;
    }
    unsigned seed = (unsigned)atoi(argv[2]);
    int games = atoi(argv[3]), maxplies = atoi(argv[4]);
    srand(seed);
    const char *start = "bceslecb/mmmmmmmm/......../......../......../......../MMMMMMMM/BCESLECB P AHah - 0";
    for (int g = 0; g < games; g++) {
        Pos p;
        parse_position(start, &p);
        for (int ply = 0; ply < maxplies; ply++) {
            char buf[128];
            fmt_pos(buf, &p);
            printf("POS %s\n", buf);
            print_legal(&p);
            Move lm[MAXMOVES];
            int n = gen_legal(&p, lm);
            if (n == 0) { printf("END none\n"); break; }
            /* Prefer captures, promotions and sheltering sometimes so they get tested. */
            Move m = lm[rand() % n];
            char mb[32];
            fmt_move(mb, sizeof mb, m, p.side);
            printf("MOVE %s\n", mb);
            p = make_move(&p, m);
            if (p.counter >= 100) { printf("END fifty\n"); break; }
        }
        printf("GAME\n");
    }
    return 0;
}

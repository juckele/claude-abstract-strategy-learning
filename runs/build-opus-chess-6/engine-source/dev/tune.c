#ifdef TUNE
static void make_fen(char *out) {
    int k = 0;
    for (int r = 7; r >= 0; r--) {
        int e = 0;
        for (int f = 0; f < 8; f++) {
            int pc = board[r * 16 + f];
            if (!pc) { e++; continue; }
            if (e) { out[k++] = '0' + e; e = 0; }
            char ch = " pnbrqk"[TYP(pc)];
            if (COL(pc) == WHITE) ch -= 32;
            out[k++] = ch;
        }
        if (e) out[k++] = '0' + e;
        if (r) out[k++] = '/';
    }
    k += sprintf(out + k, " %c ", side == WHITE ? 'w' : 'b');
    if (!castle) out[k++] = '-';
    if (castle & 1) out[k++] = 'K';
    if (castle & 2) out[k++] = 'Q';
    if (castle & 4) out[k++] = 'k';
    if (castle & 8) out[k++] = 'q';
    if (ep >= 0) k += sprintf(out + k, " %c%c", 'a' + FILE_(ep), '1' + RANK(ep));
    else k += sprintf(out + k, " -");
    sprintf(out + k, " %d 1", half);
}

static int legal_moves(int *out) {
    int mv[256], n = gen_moves(mv, 0), k = 0;
    for (int i = 0; i < n; i++) {
        make_move(mv[i]);
        if (!in_check(side ^ 1)) out[k++] = mv[i];
        unmake_move();
    }
    return k;
}

/* selfplay <games> <ms> <seed> : prints "fen|result" lines */
static void selfplay(int games, int ms, int seed) {
    rng_state = 0x1234567ULL * (U64)(seed + 1);
    static char fens[600][100];
    static int keep[600];
    for (int g = 0; g < games; g++) {
        parse_fen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
        usp = 0; histlen = 0;
        int nf = 0, result = -1, adj = 0;
        int lm[256];
        for (int ply = 0; ply < 500; ply++) {
            int n = legal_moves(lm);
            if (n == 0) { result = in_check(side) ? (side == WHITE ? 0 : 2) : 1; break; }
            if (half >= 100 || is_repetition3()) { result = 1; break; }
            trace_on = 0;
            { int sv = side; side = WHITE; int ev = evaluate_raw(); side = sv; if (tr_skip) { result = 1; break; } (void)ev; }
            int m;
            if (ply < 8) m = lm[rnd64() % n];
            else {
                memset(tt, 0, sizeof(TTEntry) * TT_SIZE);
                U64 h = hash; int sv_usp = usp, sv_hl = histlen;
                (void)h; (void)sv_usp; (void)sv_hl;
                root_search(ms, 0);
                m = root_moves[0];
                int sc = root_scores[0];
                int quiet = !(M_FLAGS(m) & F_CAP) && !M_PROMO(m) && !in_check(side);
                if (nf < 600) { make_fen(fens[nf]); keep[nf] = quiet && sc > -MATE + 1000 && sc < MATE - 1000; nf++; }
                if (sc > 1200) adj = adj > 0 ? adj + 1 : 1;
                else if (sc < -1200) adj = adj < 0 ? adj - 1 : -1;
                else adj = 0;
                if (adj >= 4) { result = side == WHITE ? 2 : 0; break; }
                if (adj <= -4) { result = side == WHITE ? 0 : 2; break; }
            }
            make_move(m);
        }
        if (result < 0) result = 1;
        for (int i = 0; i < nf; i++)
            if (keep[i]) printf("%s|%.1f\n", fens[i], result / 2.0);
        fflush(stdout);
    }
}

/* ---- tuner ---- */
typedef struct { int nf; int off; float res; int16_t phase; int16_t mgc, egc; uint8_t sw, sb; } TPos;
static TPos *tpos; static int ntp;
static uint16_t *fidx; static int16_t *fval; static long nfeat, capfeat;
static double Wm[NTERMS], We[NTERMS];

static double tscore(TPos *p) {
    double mg = p->mgc, eg = p->egc;
    for (int i = 0; i < p->nf; i++) { int k = fidx[p->off + i]; mg += fval[p->off + i] * Wm[k]; eg += fval[p->off + i] * We[k]; }
    double s = (mg * p->phase + eg * (24 - p->phase)) / 24.0;
    if (s > 0 ? p->sw : p->sb) s /= 8;
    return s;
}
static double sigm(double s, double K) { return 1.0 / (1.0 + pow(10.0, -K * s / 400.0)); }
static double total_err(double K) {
    double e = 0;
    for (int i = 0; i < ntp; i++) { double d = tpos[i].res - sigm(tscore(&tpos[i]), K); e += d * d; }
    return e / ntp;
}

static void tune(const char *file, int iters) {
    FILE *fp = fopen(file, "r");
    if (!fp) { perror("open"); return; }
    char line[256];
    int cap = 1 << 20; tpos = malloc(sizeof(TPos) * cap);
    capfeat = 1 << 24; fidx = malloc(2 * capfeat); fval = malloc(2 * capfeat);
    while (fgets(line, sizeof line, fp)) {
        char *bar = strchr(line, '|');
        if (!bar) continue;
        *bar = 0;
        parse_fen(line);
        trace_on = 1;
        evaluate_raw();
        trace_on = 0;
        if (tr_skip) continue;
        if (ntp >= cap) { cap *= 2; tpos = realloc(tpos, sizeof(TPos) * cap); }
        TPos *p = &tpos[ntp++];
        p->res = (float)atof(bar + 1); p->phase = tr_phase; p->mgc = tr_mgc; p->egc = tr_egc; p->sw = tr_scalew; p->sb = tr_scaleb;
        p->off = nfeat; p->nf = 0;
        for (int k = 0; k < NTERMS; k++) if (tr[k]) {
            if (nfeat >= capfeat) { capfeat *= 2; fidx = realloc(fidx, 2 * capfeat); fval = realloc(fval, 2 * capfeat); }
            fidx[nfeat] = k; fval[nfeat] = tr[k]; nfeat++; p->nf++;
        }
    }
    fclose(fp);
    fprintf(stderr, "loaded %d positions, %ld features\n", ntp, nfeat);
    for (int k = 0; k < NTERMS; k++) { Wm[k] = Pm[k]; We[k] = Pe[k]; }
    double K = 1.0, best = total_err(K);
    for (double k = 0.5; k <= 2.5; k += 0.05) { double e = total_err(k); if (e < best) { best = e; K = k; } }
    fprintf(stderr, "K=%.2f err=%.6f\n", K, best);
    /* Adam */
    static double gm[NTERMS], ge[NTERMS], mm[NTERMS], me[NTERMS], vm[NTERMS], ve[NTERMS];
    double lr = 2.0, b1 = 0.9, b2 = 0.999;
    const double ln10 = log(10.0);
    for (int it = 1; it <= iters; it++) {
        memset(gm, 0, sizeof gm); memset(ge, 0, sizeof ge);
        for (int i = 0; i < ntp; i++) {
            TPos *p = &tpos[i];
            double s = tscore(p);
            double sg = sigm(s, K);
            double scale = (s > 0 ? p->sw : p->sb) ? 0.125 : 1.0;
            double g = -2.0 * (p->res - sg) * sg * (1 - sg) * K * ln10 / 400.0 * scale;
            double gmg = g * p->phase / 24.0, geg = g * (24 - p->phase) / 24.0;
            for (int j = 0; j < p->nf; j++) { int k = fidx[p->off + j]; gm[k] += gmg * fval[p->off + j]; ge[k] += geg * fval[p->off + j]; }
        }
        for (int k = 0; k < NTERMS; k++) {
            if (k == T_MAT + KING || k == T_MAT) continue;
            double a = gm[k] / ntp, b = ge[k] / ntp;
            mm[k] = b1 * mm[k] + (1 - b1) * a; vm[k] = b2 * vm[k] + (1 - b2) * a * a;
            me[k] = b1 * me[k] + (1 - b1) * b; ve[k] = b2 * ve[k] + (1 - b2) * b * b;
            double c1 = 1 - pow(b1, it), c2 = 1 - pow(b2, it);
            Wm[k] -= lr * (mm[k] / c1) / (sqrt(vm[k] / c2) + 1e-12);
            We[k] -= lr * (me[k] / c1) / (sqrt(ve[k] / c2) + 1e-12);
        }
        if (it % 50 == 0) fprintf(stderr, "iter %d err %.6f\n", it, total_err(K));
    }
    printf("static const int tuned_mg[%d] = {", NTERMS);
    for (int k = 0; k < NTERMS; k++) printf("%s%d", k ? "," : "", (int)lround(Wm[k]));
    printf("};\nstatic const int tuned_eg[%d] = {", NTERMS);
    for (int k = 0; k < NTERMS; k++) printf("%s%d", k ? "," : "", (int)lround(We[k]));
    printf("};\n");
}
#endif

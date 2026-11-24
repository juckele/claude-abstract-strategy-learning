// Self-play metrics for candidate rule sets.
//   node lab/playtest.js [seed[:variant] ...] [--games 200] [--g4 60] [--gp 30] [--t3 12] [--t4 15] [--workers 8]
//   node lab/playtest.js --table [seed ...]   print a markdown table from lab/results/*.json
// Matchups per variant: d2vd2, d3vd3, d4vd4, d2 v random, d3vd1, d4vd2, d5vd3, and, for games that define
// passiveEval, the passive checks d3 v p3 and d2 v p4 (no random opening plies). --g4 sets the game count for
// matchups with a depth 4 or 5 bot, --gp for the passive checks; --t3/--t4 are their time limits in seconds.
// Each matchup stops starting new games after its time limit (seconds); the JSON says how many ran.
import { Worker, isMainThread, parentPort } from 'node:worker_threads';
import { readdirSync, readFileSync, writeFileSync, mkdirSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { GAMES } from './games/index.js';
import { playGame, mulberry32 } from './core.js';
import { makeBot } from './bots.js';

const RESULTS = fileURLToPath(new URL('./results/', import.meta.url));

function runTask(t) {
  const game = GAMES[t.seed], rng = mulberry32(t.rngSeed);
  const A = makeBot(t.a, rng), B = makeBot(t.b, rng);
  const r = playGame(game, t.variant, t.aIs === 0 ? [A, B] : [B, A], rng, { deadline: t.deadline, randomPlies: t.randomPlies ?? 4 });
  if (r.aborted) return { aborted: true };
  const side = r.winner === 'draw' ? 'draw' : (r.winner === t.aIs ? 'a' : 'b');
  return { winner: r.winner, side, plies: r.plies, capHit: r.capHit, branchSum: r.branchSum, branchN: r.branchN, captures: r.captures, leadChanges: r.leadChanges, noMoves: r.noMoves,
    aMargin: r.margin == null ? null : (t.aIs === 0 ? r.margin : -r.margin), instant: r.instant, tiebreak: r.tiebreak, aLost: r.lost[t.aIs], bLost: r.lost[1 - t.aIs] };
}

if (!isMainThread) {
  parentPort.on('message', t => parentPort.postMessage(runTask(t)));
} else {
  const args = process.argv.slice(2);
  const opt = (k, d) => { const i = args.indexOf('--' + k); return i >= 0 ? +args[i + 1] : d; };
  if (args.includes('--table')) { table(args.filter(a => !a.startsWith('--'))); process.exit(0); }
  const games = opt('games', 200), g4 = opt('g4', 60), gp = opt('gp', 30), t3 = opt('t3', 12), t4 = opt('t4', 15), nw = opt('workers', 8);
  const targets = [];
  const names = args.filter((a, i) => !a.startsWith('--') && !(i > 0 && args[i - 1].startsWith('--')));
  for (const n of names.length ? names : Object.keys(GAMES)) {
    const [seed, variant] = n.split(':');
    for (const v of variant ? [variant] : Object.keys(GAMES[seed].variants)) targets.push([seed, v]);
  }
  const workers = Array.from({ length: nw }, () => new Worker(new URL(import.meta.url)));

  const runMatchup = (tasks, limitSec) => new Promise(resolve => {
    const out = [], deadline = Date.now() + limitSec * 1000;
    let next = 0, busy = 0;
    const feed = w => {
      if (next < tasks.length && Date.now() < deadline) {
        busy++;
        w.once('message', r => { busy--; if (!r.aborted) out.push(r); feed(w); });
        w.postMessage({ ...tasks[next++], deadline: deadline + 20000 });
      } else if (busy === 0) resolve(out);
    };
    workers.forEach(feed);
  });

  const pct = (a, p) => a.length ? a[Math.min(a.length - 1, Math.floor(p * a.length))] : null;
  const summarize = rs => {
    const n = rs.length, pl = rs.map(r => r.plies).sort((x, y) => x - y);
    const sum = f => rs.reduce((s, r) => s + f(r), 0);
    const decisive = rs.filter(r => r.side !== 'draw').length;
    return {
      games: n, aWins: sum(r => r.side === 'a'), bWins: sum(r => r.side === 'b'), draws: n - decisive,
      aWinRate: decisive ? sum(r => r.side === 'a') / decisive : null,
      firstPlayerWinRate: decisive ? sum(r => r.winner === 0) / decisive : null,
      pliesMean: sum(r => r.plies) / n, pliesMedian: pct(pl, 0.5), pliesP10: pct(pl, 0.1), pliesP90: pct(pl, 0.9),
      capPct: 100 * sum(r => r.capHit) / n, branching: sum(r => r.branchSum) / sum(r => r.branchN),
      captures: sum(r => r.captures) / n, leadChanges: sum(r => r.leadChanges) / n, noMovesPct: 100 * sum(r => r.noMoves) / n,
      ...margins(rs),
    };
  };

  // Score margins (games that define margin): how often the tie-break or an instant win decided the game, and
  // the spread of |final score difference| over games that went to scoring.
  const margins = rs => {
    const ms = rs.filter(r => r.aMargin != null);
    if (!ms.length) return {};
    const n = rs.length, scored = ms.filter(r => !r.instant).map(r => Math.abs(r.aMargin)).sort((x, y) => x - y);
    const hist = {}; for (const m of scored) hist[m] = (hist[m] || 0) + 1;
    return {
      tiebreakPct: 100 * rs.filter(r => r.tiebreak).length / n, instantPct: 100 * rs.filter(r => r.instant).length / n,
      marginAbsMean: scored.length ? scored.reduce((x, y) => x + y, 0) / scored.length : null,
      marginAbsMedian: pct(scored, 0.5), marginAbsP10: pct(scored, 0.1), marginAbsP90: pct(scored, 0.9), marginAbsHist: hist,
      aMarginMean: ms.reduce((x, r) => x + r.aMargin, 0) / ms.length,
      aLostMean: rs.reduce((x, r) => x + r.aLost, 0) / n, bLostMean: rs.reduce((x, r) => x + r.bLost, 0) / n,
    };
  };
  mkdirSync(RESULTS, { recursive: true });
  for (const [seed, variant] of targets) {
    const t0 = Date.now(), res = { seed, variant, rules: GAMES[seed].variants[variant], matchups: {} };
    const plan = [['d2', 'd2', games, 15], ['d3', 'd3', games, t3], ['d4', 'd4', g4, t4], ['d2', 'random', games, 10], ['d3', 'd1', games, t3], ['d4', 'd2', g4, t4], ['d5', 'd3', g4, t4]];
    if (GAMES[seed].passiveEval) plan.push(['d3', 'p3', gp, t3, 0], ['d2', 'p4', gp, t4, 0]);
    for (const [a, b, n, lim, randomPlies] of plan) {
      const tasks = Array.from({ length: n }, (_, i) => ({ seed, variant, a, b, aIs: i % 2, rngSeed: 1000 * i + 7, randomPlies }));
      res.matchups[a + 'v' + b] = summarize(await runMatchup(tasks, lim));
    }
    res.seconds = (Date.now() - t0) / 1000;
    writeFileSync(RESULTS + seed + '-' + variant + '.json', JSON.stringify(res, null, 1));
    console.log(row(res));
  }
  workers.forEach(w => w.terminate());
}

function row(r) {
  const m = r.matchups, f = (x, d = 0) => x == null ? '-' : x.toFixed(d), p = x => x == null ? '-' : Math.round(100 * x) + '%';
  const g = k => m[k] && m[k].games ? p(m[k].aWinRate) + ' (' + m[k].games + ')' : '-';
  const b = m.d3vd3, q = m.d4vd4;
  const len = x => x && x.games ? `${f(x.pliesMean)} / ${x.pliesMedian} / ${x.pliesP10}-${x.pliesP90}` : '-';
  const p1 = ['d2vd2', 'd3vd3', 'd4vd4'].map(k => m[k] && m[k].games ? p(m[k].firstPlayerWinRate) : '-').join(' / ');
  const caps = ['d2vd2', 'd3vd3', 'd4vd4'].map(k => m[k] && m[k].games ? f(m[k].capPct) + '%' : '-').join(' / ');
  const mar = x => x && x.marginAbsMedian != null ? `${x.marginAbsMedian} (${x.marginAbsP10}-${x.marginAbsP90})` : '-';
  const pas = k => m[k] && m[k].games ? `${m[k].aWins}/${m[k].bWins}/${m[k].draws} of ${m[k].games}, ${f(m[k].pliesMean)} plies` + (m[k].aMarginMean != null ? `, margin ${f(m[k].aMarginMean, 1)}` : '') : '-';
  return `| ${r.seed}:${r.variant} | ${len(b)} (${b.games}) | ${len(q)}${q && q.games ? ' (' + q.games + ')' : ''} | ${caps} | ${p1} | ${f(b.branching, 1)} | ${g('d2vrandom')} | ${g('d3vd1')} | ${g('d4vd2')} | ${g('d5vd3')} | ${f(b.captures, 1)} | ${f(b.leadChanges, 2)} | ${f(b.tiebreakPct)}% | ${f(b.instantPct)}% | ${mar(b)} | ${pas('d3vp3')} | ${pas('d2vp4')} |`;
}
function table(seeds) {
  console.log('| variant | d3vd3 plies: mean / median / p10-p90 (games) | d4vd4 plies (games) | cap hit d2/d3/d4 | P1 wins d2/d3/d4 | branching | d2 beats random | d3 beats d1 | d4 beats d2 | d5 beats d3 | removals/game | lead changes/game | tie-break decided | instant win | abs margin median (p10-p90) | d3 v passive d3: normal/passive/cap | d2 v passive d4 |');
  console.log('|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|');
  for (const f of readdirSync(RESULTS).filter(f => f.endsWith('.json') && (!seeds.length || seeds.some(s => f.startsWith(s + '-')))).sort()) console.log(row(JSON.parse(readFileSync(RESULTS + f))));
}

#!/usr/bin/env node
// Charts and the strength scale behind them. Unmeasured: it reads results only.
//
//   node study/charts.mjs            writes analysis/charts/*.svg and analysis/strength.json
//
// The strength scale. Every engine-against-engine game filed under matches/batch/ goes into one fit per game
// (Bradley-Terry: the chance a beats b is 1 / (1 + 10^((Rb - Ra) / 400)), a draw counting as half a win):
//   <game>-scale/   the rungs of the ladder against each other (study/play.mjs --chain): chain and skip-*
//                   for 100% down to 2%, tail-* for 1%, 0.1% and 0% (the random mover)
//   <game>-rungs/   Sonnet's and Haiku's engines against four rungs
//   <game>-opus/    the league of the Opus engines; the pilot's engine is the 100% rung
// One drawn game is added to every pairing so that a clean sweep gives a finite gap. The pilot's engine is
// the zero of the scale. Intervals are the 5th to 95th percentile over refits to games drawn again, with
// replacement, within each pairing.
//
// A model playing a game itself has no match results worth using (few games, and many played on a loaded
// computer). It is put on the scale from the grading of its moves: analysis/placement-*-undecided.json gives
// the engine share it plays like by each independent judge, and the share is turned into points along the
// line through the rungs. That line never falls as the share rises: where the fit puts a rung below a weaker
// one (16 to 32 games a pairing leaves that much noise), the rungs out of order share their mean. Above the
// strongest rung the line is flat. A model's interval takes the lowest judge's 5th percentile and the highest
// judge's 95th, each turned into points on every refit, and keeps the 5th and 95th percentile of those.
import { existsSync, mkdirSync, readdirSync, readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { root, filedFolder } from './common.mjs';

const read = f => JSON.parse(readFileSync(f, 'utf8'));
const GAMES = ['chess', 'tidecourt', 'marches'];
const TITLE = { chess: 'Chess', tidecourt: 'Tidecourt', marches: 'Marches' };
const MODELS = ['opus', 'sonnet', 'haiku'];
const NAME = { opus: 'Opus', sonnet: 'Sonnet', haiku: 'Haiku' };

// ---- results -------------------------------------------------------------------------------------------
// A player's key: 'rung:<share>' for the pilot's engine weakened to that share, or the run id of a build.
function key(spec, game) {
  const mix = /^mix:(\d+(?:\.\d+)?):cmd:build\/pilot-opus-\w+-1\/engine$/.exec(spec);
  if (mix) return `rung:${Number(mix[1])}`;
  const cmd = /^cmd:build\/([\w-]+)\/engine$/.exec(spec);
  if (!cmd) throw new Error(`unknown player ${spec}`);
  return cmd[1] === `pilot-opus-${game}-1` ? 'rung:100' : cmd[1];
}
function pairings(game) {
  const out = [], batch = join(root, 'matches', 'batch');
  const take = (file, skip = () => false) => {
    if (!existsSync(file)) return;
    for (const m of read(file).matches) {
      if (skip(m)) continue;
      out.push({ a: key(m.a, game), b: key(m.b, game), s: m.results.filter(r => !r.fault).map(r => r.outcome === 'a' ? 1 : r.outcome === 'b' ? 0 : 0.5) });
    }
  };
  for (const part of ['chain', 'skip-a', 'skip-b', 'tail-chain', 'tail-skip-a', 'tail-skip-b']) take(join(batch, `${game}-scale`, part, 'summary.json'));
  take(join(batch, `${game}-opus`, 'summary.json'));
  const rungs = join(batch, `${game}-rungs`);
  if (existsSync(rungs)) {
    const dirs = readdirSync(rungs);
    for (const d of dirs) {
      if (dirs.includes(d + '-replay')) continue;      // a replay stands in for the games it replayed
      take(join(rungs, d, 'summary.json'));
    }
  }
  return out;
}

// ---- the fit -------------------------------------------------------------------------------------------
function fit(pairs, players) {
  const ix = new Map(players.map((p, i) => [p, i])), r = players.map(() => 0);
  const rows = pairs.map(p => ({ i: ix.get(p.a), j: ix.get(p.b), n: p.s.length + 1, w: p.s.reduce((t, x) => t + x, 0) + 0.5 }));
  for (let it = 0; it < 400; it++) {
    const g = r.map(() => 0), h = r.map(() => 1e-9);
    for (const { i, j, n, w } of rows) {
      const p = 1 / (1 + 10 ** ((r[j] - r[i]) / 400)), d = w - n * p, v = n * p * (1 - p);
      g[i] += d; g[j] -= d; h[i] += v; h[j] += v;
    }
    let move = 0;
    for (let k = 0; k < r.length; k++) { const step = Math.max(-200, Math.min(200, 0.7 * g[k] / h[k] * 400 / Math.LN10)); r[k] += step; move = Math.max(move, Math.abs(step)); }
    if (move < 0.01) break;
  }
  const zero = r[ix.get('rung:100')];
  return Object.fromEntries(players.map((p, i) => [p, r[i] - zero]));
}
function rng(seed) { let s = seed >>> 0; return () => ((s = Math.imul(s ^ (s >>> 15), 2246822507) + 0x9e3779b9 >>> 0) / 4294967296); }
function scale(game) {
  const pairs = pairings(game);
  const players = [...new Set(pairs.flatMap(p => [p.a, p.b]))];
  const points = fit(pairs, players), rand = rng(7), draws = [];
  for (let b = 0; b < 300; b++) draws.push(fit(pairs.map(p => ({ ...p, s: p.s.map(() => p.s[Math.floor(rand() * p.s.length)]) })), players));
  const at = (p, q) => { const v = draws.map(d => d[p]).sort((x, y) => x - y); return v[Math.floor(q * (v.length - 1))]; };
  const games = Object.fromEntries(players.map(p => [p, pairs.filter(x => x.a === p || x.b === p).reduce((t, x) => t + x.s.length, 0)]));
  return { draws, fitted: Object.fromEntries(players.map(p => [p, { points: Math.round(points[p]), low: Math.round(at(p, 0.05)), high: Math.round(at(p, 0.95)), games: games[p] }])) };
}

// ---- models, costs -------------------------------------------------------------------------------------
const runs = readdirSync(filedFolder()).filter(d => existsSync(join(filedFolder(), d, 'run.json'))).map(d => ({ id: d, ...read(join(filedFolder(), d, 'run.json')) }));
function placements(game) {
  const dir = join(root, 'analysis'), out = {};
  const files = readdirSync(dir).filter(f => new RegExp(`^placement-${game}-judged-by-grades-by-${game}-\\d+-by-model-list-undecided\\.json$`).test(f)).sort();
  const own = read(join(dir, `placement-${game}-by-model-list-undecided.json`));
  for (const row of own.rows) {
    const [model, list] = row.group.split(' / ');
    const judges = files.map(f => ({ judge: `build-opus-${game}-${/-(\d+)-by-model/.exec(f)[1]}`, row: read(join(dir, f)).rows.find(r => r.group === row.group) })).filter(j => j.row)
      .map(j => ({ judge: j.judge, share: j.row.engineShare, low: j.row.engineShare90[0], high: j.row.engineShare90[1] }));
    const mean = Math.exp(judges.reduce((t, j) => t + Math.log(j.share), 0) / judges.length);
    const played = runs.filter(r => r.kind === 'direct-play' && !r.void && r.game === game && r.model === model && Boolean(r.list) === (list === 'list'));
    out[`${model}${list === 'list' ? '+list' : ''}`] = {
      model, list: list === 'list', games: row.games, moves: row.moves, share: mean,
      low: Math.min(...judges.map(j => j.low)), high: Math.max(...judges.map(j => j.high)),
      ladder: { share: row.engineShare, low: row.engineShare90[0], high: row.engineShare90[1] }, judges,
      costAGame: played.reduce((t, r) => t + r.costUsd, 0) / played.length, gamesCosted: played.length,
    };
  }
  return out;
}
function builds(game, strength) {
  const on = r => strength[r.id === `pilot-opus-${game}-1` ? 'rung:100' : r.id];
  return runs.filter(r => new RegExp(`^(build|pilot)-(opus|sonnet|haiku)-${game}-\\d+$`).test(r.id) && !r.void && on(r))
    .map(r => ({ id: r.id, model: /-(opus|sonnet|haiku)-/.exec(r.id)[1], costUsd: r.costUsd, minutes: r.minutes, ...on(r) }))
    .sort((a, b) => MODELS.indexOf(a.model) - MODELS.indexOf(b.model) || a.costUsd - b.costUsd);
}
// The 0% rung is the random mover. It has no place on a logarithmic axis, so it is drawn (and the line is
// carried down to it) at ZERO_AT percent, past a break in the axis. No model's share comes near that stretch.
const ZERO_AT = 0.03, lg = share => Math.log(share || ZERO_AT);
// The line through the rungs: [log share, points] from the weakest rung up, made never to fall by giving
// neighbouring rungs that are out of order their mean (pool adjacent violators).
function curve(points) {
  const blocks = Object.entries(points).filter(([k]) => k.startsWith('rung:')).map(([k, v]) => ({ xs: [lg(Number(k.slice(5)))], sum: v, n: 1 })).sort((a, b) => a.xs[0] - b.xs[0]);
  for (let i = 1; i < blocks.length; i++) {
    if (blocks[i].sum / blocks[i].n >= blocks[i - 1].sum / blocks[i - 1].n) continue;
    blocks.splice(i - 1, 2, { xs: [...blocks[i - 1].xs, ...blocks[i].xs], sum: blocks[i - 1].sum + blocks[i].sum, n: blocks[i - 1].n + blocks[i].n });
    i = Math.max(0, i - 2);
  }
  return blocks.flatMap(b => b.xs.map(x => [x, b.sum / b.n]));
}
// Points for an engine share: straight lines between rungs in the logarithm of the share, flat outside them.
function pointsAt(share, pts) {
  const x = lg(share);
  if (x <= pts[0][0]) return pts[0][1];
  if (x >= pts.at(-1)[0]) return pts.at(-1)[1];
  const i = pts.findIndex(p => p[0] >= x), [a, b] = [pts[i - 1], pts[i]];
  return a[1] + (x - a[0]) / (b[0] - a[0]) * (b[1] - a[1]);
}

const data = {};
for (const game of GAMES) {
  const { fitted: s, draws } = scale(game);
  const line = curve(Object.fromEntries(Object.entries(s).map(([k, v]) => [k, v.points]))), lines = draws.map(curve);
  const rungs = Object.entries(s).filter(([k]) => k.startsWith('rung:')).map(([k, v]) => ({ share: Number(k.slice(5)), ...v, line: Math.round(pointsAt(Number(k.slice(5)), line)) })).sort((a, b) => b.share - a.share);
  const models = placements(game);
  const pct = (v, q) => { v.sort((a, b) => a - b); return v[Math.floor(q * (v.length - 1))]; };
  for (const m of Object.values(models)) Object.assign(m, {
    points: Math.round(pointsAt(m.share, line)), belowLadder: m.low < rungs.at(-1).share,
    pointsLow: Math.round(pct(lines.map(l => pointsAt(m.low, l)), 0.05)), pointsHigh: Math.round(pct(lines.map(l => pointsAt(m.high, l)), 0.95)),
  });
  data[game] = { rungs, builds: builds(game, s), models };
}
mkdirSync(join(root, 'analysis', 'charts'), { recursive: true });
writeFileSync(join(root, 'analysis', 'strength.json'), JSON.stringify(data, null, 1) + '\n');

// ---- drawing -------------------------------------------------------------------------------------------
const STYLE = `<style>
.cz{--cz-ink:#1d2a22;--cz-muted:#5d6b61;--cz-line:#d9d3c6;--cz-bg:#f4f1ea;--cz-opus:#2a78d6;--cz-sonnet:#eb6834;--cz-haiku:#1baf7a;font-family:ui-sans-serif,system-ui,-apple-system,"Segoe UI",sans-serif}
@media (prefers-color-scheme:dark){.cz{--cz-ink:#e8ede9;--cz-muted:#9aa89f;--cz-line:#26302a;--cz-bg:#111713;--cz-opus:#3987e5;--cz-sonnet:#d95926;--cz-haiku:#199e70}}
.cz text{fill:var(--cz-muted);font-size:13px}.cz .t{fill:var(--cz-ink);font-size:15px;font-weight:600}.cz .l{fill:var(--cz-ink);font-size:13px}
.cz .grid{stroke:var(--cz-line);stroke-width:1}.cz .axis{stroke:var(--cz-muted);stroke-width:1}.cz .zero{stroke:var(--cz-muted);stroke-width:1;stroke-dasharray:4 4}
.cz .rung{stroke:var(--cz-muted);stroke-width:2;fill:none}.cz .dash{stroke-dasharray:3 4}.cz .rungdot{fill:var(--cz-muted);stroke:var(--cz-bg);stroke-width:2}
.cz .opus{--c:var(--cz-opus)}.cz .sonnet{--c:var(--cz-sonnet)}.cz .haiku{--c:var(--cz-haiku)}
.cz .eng{fill:var(--c);stroke:var(--cz-bg);stroke-width:2}.cz .play{fill:var(--cz-bg);stroke:var(--c);stroke-width:2.5}.cz .bar{stroke:var(--c);stroke-width:2;fill:none}.cz .thin{stroke:var(--c);stroke-width:1.5;fill:none;opacity:.75}
.cz .key{fill:var(--cz-muted);stroke:var(--cz-bg);stroke-width:2}.cz .keyd{fill:var(--cz-bg);stroke:var(--cz-muted);stroke-width:2.5}
.cz .halo{paint-order:stroke;stroke:var(--cz-bg);stroke-width:5px;stroke-linejoin:round}.cz .mask{fill:var(--cz-bg)}
.cz .own{fill:var(--cz-bg);stroke:var(--cz-muted);stroke-width:2}.cz .ownbar{stroke:var(--cz-muted);stroke-width:1.5}
</style>`;
const esc = s => String(s).replace(/&/g, '&amp;').replace(/</g, '&lt;');
const svg = (w, h, label, body) => `<svg class="cz" xmlns="http://www.w3.org/2000/svg" viewBox="0 0 ${w} ${h}" role="img" aria-label="${esc(label)}">${STYLE}${body}</svg>\n`;
const text = (x, y, s, cls = '', anchor = 'start') => `<text x="${x.toFixed(1)}" y="${y.toFixed(1)}" text-anchor="${anchor}"${cls ? ` class="${cls}"` : ''}>${esc(s)}</text>`;
const diamond = (x, y, r, cls, tip) => `<path class="${cls}" d="M${x.toFixed(1)} ${(y - r).toFixed(1)}L${(x + r).toFixed(1)} ${y.toFixed(1)}L${x.toFixed(1)} ${(y + r).toFixed(1)}L${(x - r).toFixed(1)} ${y.toFixed(1)}Z"><title>${esc(tip)}</title></path>`;
const dot = (x, y, r, cls, tip) => `<circle class="${cls}" cx="${x.toFixed(1)}" cy="${y.toFixed(1)}" r="${r}"><title>${esc(tip)}</title></circle>`;
// A model's marker: a circle for Opus, a square for Sonnet, a triangle for Haiku, so that colour is never the only
// thing that tells the models apart. Filled (class eng) is an engine the model wrote; hollow (class play) is the
// model playing the game itself.
function mark(model, x, y, r, cls, tip) {
  const t = `<title>${esc(tip)}</title>`, f = v => v.toFixed(1);
  if (model === 'sonnet') { const h = r * 0.9; return `<rect class="${cls}" x="${f(x - h)}" y="${f(y - h)}" width="${f(2 * h)}" height="${f(2 * h)}">${t}</rect>`; }
  if (model === 'haiku') { const k = r * 1.4; return `<path class="${cls}" d="M${f(x)} ${f(y - k)}L${f(x + k * 0.866)} ${f(y + k / 2)}L${f(x - k * 0.866)} ${f(y + k / 2)}Z">${t}</path>`; }
  return `<circle class="${cls}" cx="${f(x)}" cy="${f(y)}" r="${r}">${t}</circle>`;
}
const line = (x1, y1, x2, y2, cls) => `<line class="${cls}" x1="${x1.toFixed(1)}" y1="${y1.toFixed(1)}" x2="${x2.toFixed(1)}" y2="${y2.toFixed(1)}"/>`;
const usd = x => x < 1 ? `$${x.toFixed(2)}` : x < 100 ? `$${x.toFixed(2)}` : `$${Math.round(x)}`;
const pc = x => `${x < 10 ? x.toFixed(1) : Math.round(x)}%`;

// One y scale for every game, so the panels compare: one for the ladders, which go down to the random mover,
// and one for the cost charts, which show only the engines and the models.
function yScale(values) {
  const span = Math.max(...values) - Math.min(...values), step = span > 4000 ? 1000 : span > 2000 ? 400 : 200;
  const Y0 = Math.floor(Math.min(...values) / step) * step, Y1 = Math.ceil(Math.max(...values) / step) * step, ticks = [];
  for (let v = Y0; v <= Y1; v += step) ticks.push(v);
  return { Y0, Y1, ticks };
}
const placed = GAMES.flatMap(g => [...data[g].builds.flatMap(b => [b.low, b.high]), ...Object.values(data[g].models).filter(m => !m.list).flatMap(m => [m.pointsLow, m.pointsHigh])]);
const LADDER_Y = yScale([...placed, ...GAMES.flatMap(g => data[g].rungs.map(r => r.points))]), COST_Y = yScale(placed);
const signed = v => v > 0 ? `+${v}` : `${v}`.replace('-', '−');

// 1. The ladder: strength against engine share, the models on the line, the built engines beside it.
function ladder(game) {
  const d = data[game], W = 680, H = 400, L = 56, R = 498, T = 44, B = 348;
  const { Y0, Y1, ticks } = LADDER_Y;
  const x = s => L + (lg(s) - lg(0)) / (Math.log(100) - lg(0)) * (R - L), y = v => B - (v - Y0) / (Y1 - Y0) * (B - T);
  let o = text(0, 18, `${TITLE[game]}: strength of the weakened engine, the models and the engines they wrote`, 't');
  for (const v of ticks) o += line(L, y(v), W - 8, y(v), v === 0 ? 'zero' : 'grid') + text(L - 8, y(v) + 4, signed(v), '', 'end');
  for (const s of [0, 0.1, 1, 2, 5, 10, 20, 50, 100]) o += line(x(s), B, x(s), B + 5, 'axis') + text(x(s), B + 20, `${s}%`, '', 'middle');
  // The break in the axis between the random mover and the 0.1% rung.
  const bx = (x(0) + x(0.1)) / 2;
  o += `<rect class="mask" x="${(bx - 4).toFixed(1)}" y="${B - 6}" width="8" height="12"/>` + line(bx - 6, B + 5, bx - 1, B - 5, 'axis') + line(bx + 1, B + 5, bx + 6, B - 5, 'axis');
  o += text((L + R) / 2, B + 40, 'Engine share of the weakened engine (log scale; 0% is the random mover)', '', 'middle');
  o += text(L - 44, T - 12, 'Strength, points');
  const onLog = d.rungs.filter(r => r.share > 0), zero = d.rungs.find(r => r.share === 0);
  o += `<polyline class="rung" points="${onLog.map(r => `${x(r.share).toFixed(1)},${y(r.line).toFixed(1)}`).join(' ')}"/>`;
  if (zero) o += line(x(onLog.at(-1).share), y(onLog.at(-1).line), x(0), y(zero.line), 'rung dash');
  for (const r of d.rungs) o += line(x(r.share), y(Math.max(Y0, r.low)), x(r.share), y(Math.min(Y1, r.high)), 'ownbar') + dot(x(r.share), y(r.points), 4, 'rungdot', `${r.share}% rung${r.share ? '' : ' (the random mover)'}: ${signed(r.points)} points (${signed(r.low)} to ${signed(r.high)})`);
  // Each model: across, the shares the judges give it; up and down, the points those shares come to.
  o += `<rect class="mask" x="${L + 8}" y="${T + 4}" width="262" height="68"/>`;
  MODELS.filter(m => d.models[m]).forEach((m, i) => {
    const p = d.models[m];
    o += `<g class="${m}">${mark(m, L + 22, T + 18 + i * 20, 5.5, 'play', '')}</g>` + text(L + 34, T + 22.5 + i * 20, `${NAME[m]} playing: like a ${pc(p.share)} engine`, 'l');
  });
  for (const m of MODELS) {
    const p = d.models[m]; if (!p) continue;
    o += `<g class="${m}">${line(x(p.low), y(p.points), x(p.high), y(p.points), 'bar')}${line(x(p.share), y(p.pointsLow), x(p.share), y(p.pointsHigh), 'thin')}${mark(m, x(p.share), y(p.points), 6.5, 'play', `${NAME[m]} playing ${TITLE[game]} itself: like a ${pc(p.share)} engine (${pc(p.low)} to ${pc(p.high)}), ${signed(p.points)} points, ${p.games} games`)}</g>`;
  }
  // The engines, one column per builder.
  const col = { opus: 548, sonnet: 606, haiku: 652 };
  o += text(600, T - 12, 'Engines written by', '', 'middle');
  for (const m of MODELS) {
    const list = d.builds.filter(b => b.model === m);
    o += text(col[m], B + 20, NAME[m], 'l', 'middle');
    list.forEach((b, i) => {
      const cx = col[m] + (i - (list.length - 1) / 2) * 9;
      o += `<g class="${m}">${line(cx, y(b.low), cx, y(b.high), 'thin')}${mark(m, cx, y(b.points), 4.5, 'eng', `${b.id}: ${signed(b.points)} points (${signed(b.low)} to ${signed(b.high)}), built for ${usd(b.costUsd)}`)}</g>`;
    });
  }
  o += line(520, T, 520, B, 'grid');
  return svg(W, H, `${TITLE[game]}: strength of the weakened engine at each share, of each model playing the game itself, and of each engine a model wrote`, o);
}

// Every measured run was a 5.5 model, and every one recorded the same effort (Claude Code's default).
const VERSION = '5.5', EFFORTS = [...new Set(runs.filter(r => MODELS.includes(r.model) && !r.void).flatMap(r => r.effort || []))];
if (EFFORTS.length !== 1) throw new Error(`the measured runs record more than one effort: ${EFFORTS.join(', ')}`);
const EFFORT = EFFORTS[0][0].toUpperCase() + EFFORTS[0].slice(1);

// 2. Cost against strength: an engine is paid for once; a model playing is paid for every game, and the chart
// shows one game.
function cost(game) {
  const d = data[game], W = 680, H = 464, L = 56, R = 664, T = 108, B = 412;
  const X0 = Math.log(0.03), X1 = Math.log(12), { Y0, Y1, ticks } = COST_Y;
  const x = c => L + (Math.log(c) - X0) / (X1 - X0) * (R - L), y = v => B - (v - Y0) / (Y1 - Y0) * (B - T);
  let o = text(0, 18, `${TITLE[game]}: Cost vs Strength`, 't');
  let lx = 0;
  // The key: each model by shape, with its version and effort, then what filled and hollow mean.
  for (const m of MODELS) { const label = `${NAME[m]} ${VERSION} ${EFFORT}`; o += `<g class="${m}">${mark(m, lx + 6, 36, 5, 'eng', '')}</g>` + text(lx + 16, 40.5, label, 'l'); lx += 36 + label.length * 6.9; }
  o += dot(6, 56, 5, 'key', '') + text(16, 60.5, 'Filled: Engine writing by this model, cost per engine', 'l') + dot(6, 76, 5, 'keyd', '') + text(16, 80.5, 'Hollow: Direct play by this model, cost per game', 'l');
  for (const v of ticks) o += line(L, y(v), R, y(v), v === 0 ? 'zero' : 'grid') + text(L - 8, y(v) + 4, signed(v), '', 'end');
  for (const c of [0.03, 0.1, 0.3, 1, 3, 10]) o += line(x(c), B, x(c), B + 5, 'axis') + text(x(c), B + 20, c < 1 ? `$${c.toFixed(2)}` : `$${c}`, '', 'middle');
  o += text((L + R) / 2, B + 40, 'Dollars at list prices (log scale)', '', 'middle') + text(L - 44, T - 12, 'Strength, points');
  for (const b of d.builds) o += `<g class="${b.model}">${line(x(b.costUsd), y(b.low), x(b.costUsd), y(b.high), 'thin')}${mark(b.model, x(b.costUsd), y(b.points), 5, 'eng', `Engine written by ${NAME[b.model]} (${b.id}): ${usd(b.costUsd)} once, ${signed(b.points)} points (${signed(b.low)} to ${signed(b.high)})`)}</g>`;
  for (const p of MODELS.map(m => d.models[m]).filter(Boolean)) {
    const m = p.model;
    o += `<g class="${m}">${line(x(p.costAGame), y(p.pointsLow), x(p.costAGame), y(p.pointsHigh), 'thin')}${mark(m, x(p.costAGame), y(p.points), 6.5, 'play', `${NAME[m]} playing one game itself: ${usd(p.costAGame)}, ${signed(p.points)} points (${signed(p.pointsLow)} to ${signed(p.pointsHigh)})`)}</g>`;
  }
  return svg(W, H, `${TITLE[game]}: cost in dollars against strength, for each engine a model wrote (paid once) and each model playing one game itself`, o);
}

// 3. The judges: each model's share by the ladder's own engine and by each engine built separately.
function judges() {
  const W = 680, rowH = 15, L = 150, R = 664, X0 = Math.log(2), X1 = Math.log(45);
  const x = s => L + (Math.log(Math.max(2, Math.min(45, s))) - X0) / (X1 - X0) * (R - L);
  let o = text(0, 18, 'Five engines grade the same moves: the share each says a model plays like', 't'), yy = 34;
  for (const game of GAMES) {
    const top = yy + 6;
    o += text(0, yy + 22, TITLE[game], 't');
    for (const m of MODELS) {
      const p = data[game].models[m]; if (!p) continue;
      const rows = [{ name: "the ladder's own engine", ...p.ladder, own: true }, ...p.judges.map((j, i) => ({ name: `judge ${i + 1}`, ...j }))];
      o += text(L - 12, yy + 22 + rows.length * rowH / 2, NAME[m], 'l', 'end');
      rows.forEach((r, i) => {
        const cy = yy + 18 + i * rowH;
        o += `<g class="${m}">${line(x(r.low), cy, x(r.high), cy, r.own ? 'ownbar' : 'bar')}${dot(x(r.share), cy, 4.5, r.own ? 'own' : 'eng', `${NAME[m]} at ${TITLE[game]}, by ${r.name}: ${pc(r.share)} (${pc(r.low)} to ${pc(r.high)})`)}</g>`;
      });
      yy += rows.length * rowH + 10;
    }
    for (const s of [2, 5, 10, 20, 40]) o += line(x(s), top, x(s), yy + 2, 'grid');
    yy += 14;
  }
  for (const s of [2, 5, 10, 20, 40]) o += text(x(s), yy + 6, `${s}%`, '', 'middle');
  o += text((L + R) / 2, yy + 26, 'Engine share the model plays like, with 90% interval (log scale)', '', 'middle');
  o += dot(L, yy + 46, 4.5, 'own', '') + text(L + 10, yy + 50, "hollow: graded by the ladder's own engine") + `<g class="opus">${dot(L + 290, yy + 46, 4.5, 'eng', '')}</g>` + text(L + 300, yy + 50, 'filled: graded by a separately built engine');
  return svg(W, yy + 62, 'For each game and model, the engine share the model plays like according to the engine the ladder is made from and four engines built separately, with 90% intervals', o);
}

// 4. The three boards at the start of a game: chess, the same position drawn as Tidecourt, and Marches.
function boards() {
  const W = 680, H = 250, size = 198, top = 14, lefts = [10, 241, 472];
  const grid = (x0, n, cls) => { const c = size / n; let o = ''; for (let r = 0; r < n; r++) for (let f = 0; f < n; f++) o += `<rect x="${(x0 + f * c).toFixed(1)}" y="${(top + r * c).toFixed(1)}" width="${c.toFixed(1)}" height="${c.toFixed(1)}" class="${(r + f) % 2 ? cls : 'sq'}"/>`; return o + `<rect x="${x0}" y="${top}" width="${size}" height="${size}" class="edge"/>`; };
  let o = `<style>.cz .sq{fill:var(--cz-bg)}.cz .sqd{fill:var(--cz-line)}.cz .edge{fill:none;stroke:var(--cz-muted);stroke-width:1}.cz .pw{fill:#f7f5ef;stroke:#1d2a22;stroke-width:1.2}.cz .pb{fill:#1d2a22;stroke:#f7f5ef;stroke-width:.8}.cz .gw{fill:#1d2a22;font-size:20px}.cz .gb{fill:#1d2a22;font-size:20px}.cz .tw{fill:#1d2a22;font-size:12px;font-weight:600}.cz .tb{fill:#f7f5ef;font-size:12px;font-weight:600}.cz .mb{fill:#2a78d6;stroke:var(--cz-bg);stroke-width:1}.cz .mr{fill:#e34948;stroke:var(--cz-bg);stroke-width:1}.cz .mt{fill:#fff;font-size:11px;font-weight:600}</style>`;
  // Chess, with the usual figurines.
  const c8 = size / 8, back = 'RNBQKBNR', white = { K: '♔', Q: '♕', R: '♖', B: '♗', N: '♘', P: '♙' }, black = { K: '♚', Q: '♛', R: '♜', B: '♝', N: '♞', P: '♟' };
  o += grid(lefts[0], 8, 'sqd');
  for (let f = 0; f < 8; f++) for (const [row, set, piece] of [[0, black, back[f]], [1, black, 'P'], [6, white, 'P'], [7, white, back[f]]])
    o += text(lefts[0] + (f + 0.5) * c8, top + (row + 0.5) * c8 + 7, set[piece] + '︎', row < 2 ? 'gb' : 'gw', 'middle');
  // Tidecourt: the same position, the creatures as lettered counters.
  const creatures = 'BCESLECB';
  o += grid(lefts[1], 8, 'sqd');
  for (let f = 0; f < 8; f++) for (const [row, ink, letter] of [[0, true, creatures[f]], [1, true, 'M'], [6, false, 'M'], [7, false, creatures[f]]]) {
    const cx = lefts[1] + (f + 0.5) * c8, cy = top + (row + 0.5) * c8;
    o += `<circle cx="${cx.toFixed(1)}" cy="${cy.toFixed(1)}" r="9.5" class="${ink ? 'pb' : 'pw'}"/>` + text(cx, cy + 4.2, letter, ink ? 'tb' : 'tw', 'middle');
  }
  // Marches: 18 troops a side, each with four marches left.
  const c9 = size / 9;
  o += grid(lefts[2], 9, 'sq');
  for (let i = 1; i < 9; i++) o += line(lefts[2] + i * c9, top, lefts[2] + i * c9, top + size, 'grid') + line(lefts[2], top + i * c9, lefts[2] + size, top + i * c9, 'grid');
  for (let f = 0; f < 9; f++) for (const [row, red] of [[0, true], [1, true], [7, false], [8, false]]) {
    const cx = lefts[2] + (f + 0.5) * c9, cy = top + (row + 0.5) * c9;
    o += `<circle cx="${cx.toFixed(1)}" cy="${cy.toFixed(1)}" r="8.5" class="${red ? 'mr' : 'mb'}"/>` + text(cx, cy + 4, '4', 'mt', 'middle');
  }
  ['Chess', 'Tidecourt', 'Marches'].forEach((n, i) => { o += text(lefts[i] + size / 2, top + size + 24, n, 'l', 'middle'); });
  return svg(W, H, 'Chess, Tidecourt and Marches at the start of a game', o);
}

for (const game of GAMES) {
  writeFileSync(join(root, 'analysis', 'charts', `ladder-${game}.svg`), ladder(game));
  writeFileSync(join(root, 'analysis', 'charts', `cost-${game}.svg`), cost(game));
}
writeFileSync(join(root, 'analysis', 'charts', 'judges.svg'), judges());
writeFileSync(join(root, 'analysis', 'charts', 'boards.svg'), boards());
for (const game of GAMES) {
  const d = data[game];
  console.log(`\n== ${game}: points on the scale (the pilot's engine is 0)`);
  console.log('  rungs   ' + d.rungs.map(r => `${r.share}%:${r.points}${r.line === r.points ? '' : `[line ${r.line}]`} (${r.low} to ${r.high})`).join('  '));
  for (const b of d.builds) console.log(`  ${b.id.padEnd(26)} ${String(b.points).padStart(5)} (${b.low} to ${b.high})  $${b.costUsd.toFixed(2)}`);
  for (const [k, m] of Object.entries(d.models)) console.log(`  ${k.padEnd(26)} ${String(m.points).padStart(5)} (${m.pointsLow} to ${m.pointsHigh})  ${m.share.toFixed(1)}% (${m.low.toFixed(1)} to ${m.high.toFixed(1)})  $${m.costAGame.toFixed(2)} a game`);
}

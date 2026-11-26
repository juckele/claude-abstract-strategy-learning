#!/usr/bin/env node
// Grades moves with an engine's analysis. Unmeasured: it calls no model.
//
// For every move a model made in a filed game of direct play, the engine analyses the position the model
// faced and the move is scored by what it gave up: the engine's score for its own best move minus its score
// for the move played ("points lost"). This reads far more from a game than who won it.
//
//   node study/grade.mjs --engine build/<run>/engine [--time-ms 1000] [--jobs 8] [--again] [runs/<id> ...]
//   node study/grade.mjs --engine build/<run>/engine --random matches/<folder> [--sample 400]
//
// With no run folders it grades every direct-play run not graded yet. Each run gets grades.json beside its
// game.json. --opponent grades the other player's moves instead (a weakened engine's, say) into
// grades-opponent.json: a check on the method, since a rung graded this way should land on its own share. --random grades moves made by the random player in match logs, to give the bottom of the scale;
// the result goes to <folder>/random-grades.json.
//
// --file <name> writes the grading under another name, such as grades-deep.json for a grading made with more
// time (--time-ms 5000). place.mjs --judge <name> then judges by that grading.
//
// A loss is capped at the game's margin (60 points in Marches), the same cap the weakened players use, so one
// move that throws away a won game doesn't swamp the mean.
import { existsSync, readdirSync, readFileSync, writeFileSync } from 'node:fs';
import { join, resolve } from 'node:path';
import { enginePlayer } from '../referee/players.js';
import { gameNamed } from '../referee/games/index.js';
import { mulberry32 } from '../referee/rules.js';
import { root, filedFolder } from './common.mjs';

const arg = { runs: [] };
for (let i = 2; i < process.argv.length; i++) {
  const a = process.argv[i];
  if (a === '--again' || a === '--opponent') arg[a.slice(2)] = true; else if (a.startsWith('--')) arg[a.slice(2)] = process.argv[++i]; else arg.runs.push(a);
}
if (!arg.engine) { console.error('usage: node study/grade.mjs --engine <engine> [--time-ms 1000] [--jobs 8] [--again] [runs/<id> ...] | --random <match folder>'); process.exit(2); }
const timeMs = Number(arg['time-ms'] || 1000), jobs = Number(arg.jobs || 8);

// One graded move. before: the position text the mover faced.
async function grade(game, analyst, before, move) {
  const state = game.parse(before), legal = game.legalMoves(state);
  const { lines } = await analyst.analyze(state, legal);
  const at = lines.findIndex(l => l.move === move);
  const loss = lines[0].score - lines[at].score;
  // scores: the engine's score for every legal move, best first. place.mjs uses them to work out what a
  // weakened engine would have lost in this same position.
  return { legalMoves: legal.length, rank: at + 1, best: lines[0].move, bestScore: lines[0].score, score: lines[at].score, loss, cappedLoss: Math.min(loss, game.mix.margin),
    scores: lines.map(l => l.score), lineMoves: lines.map(l => l.move) };
}
async function pool(items, work) {
  const out = new Array(items.length);
  let next = 0;
  await Promise.all(Array.from({ length: jobs }, async () => { for (let i; (i = next++) < items.length;) out[i] = await work(items[i]); }));
  return out;
}
const mean = xs => xs.length ? xs.reduce((s, x) => s + x, 0) / xs.length : null;
const round = (x, d = 2) => x === null ? null : Math.round(x * 10 ** d) / 10 ** d;
export const summarise = moves => {
  const ok = moves.filter(m => !m.error);
  return { moves: ok.length, failed: moves.length - ok.length, meanLoss: round(mean(ok.map(m => m.cappedLoss))), bestMoveShare: round(mean(ok.map(m => m.rank === 1 ? 1 : 0)), 3),
    meanRank: round(mean(ok.map(m => m.rank))), meanLegalMoves: round(mean(ok.map(m => m.legalMoves)), 1) };
};
const positionBefore = (log, i) => i === 0 ? log.start : log.moves[i - 1].position;

if (arg.random) {
  // Random moves from match logs, a sample spread over the games.
  const folder = resolve(arg.random), picks = [];
  (function scan(dir) {
    for (const f of readdirSync(dir, { withFileTypes: true })) {
      if (f.isDirectory()) { scan(join(dir, f.name)); continue; }
      if (!f.name.endsWith('.json') || /summary|grades/.test(f.name)) continue;
      const log = JSON.parse(readFileSync(join(dir, f.name), 'utf8'));
      if (!log.moves) continue;
      log.moves.forEach((m, i) => { if (m.by === 'random') picks.push({ game: log.game, file: join(dir, f.name).slice(folder.length + 1), ply: m.ply, before: positionBefore(log, i), move: m.move }); });
    }
  })(folder);
  const rng = mulberry32(1), sample = Number(arg.sample || 400);
  for (let i = picks.length - 1; i > 0; i--) { const j = Math.floor(rng() * (i + 1)); [picks[i], picks[j]] = [picks[j], picks[i]]; }
  const chosen = picks.slice(0, sample);
  if (!chosen.length) { console.error('no random moves in those logs'); process.exit(1); }
  const game = gameNamed(chosen[0].game), analyst = enginePlayer([arg.engine], { game, timeMs, cwd: root });
  const moves = await pool(chosen, async p => { try { return { file: p.file, ply: p.ply, move: p.move, ...await grade(game, analyst, p.before, p.move) }; } catch (e) { return { file: p.file, ply: p.ply, move: p.move, error: e.message }; } });
  writeFileSync(join(folder, 'random-grades.json'), JSON.stringify({ grader: { engine: arg.engine, timeMs }, from: picks.length, summary: summarise(moves), moves }, null, 1) + '\n');
  console.log(`random moves in ${arg.random}:`, JSON.stringify(summarise(moves)));
} else {
  const dirs = arg.runs.length ? arg.runs.map(d => resolve(d)) : readdirSync(filedFolder()).map(d => join(filedFolder(), d));
  for (const dir of dirs) {
    if (!existsSync(join(dir, 'game.json')) || !existsSync(join(dir, 'run.json'))) continue;
    const file = arg.file || (arg.opponent ? 'grades-opponent.json' : 'grades.json');
    if (existsSync(join(dir, file)) && !arg.again) continue;
    const run = JSON.parse(readFileSync(join(dir, 'run.json'), 'utf8')), log = JSON.parse(readFileSync(join(dir, 'game.json'), 'utf8'));
    if (run.kind !== 'direct-play') continue;
    const game = gameNamed(log.game), analyst = enginePlayer([arg.engine], { game, timeMs, cwd: root });
    const mine = log.moves.map((m, i) => ({ m, i })).filter(({ m }) => arg.opponent ? ['mix', 'engine', 'random'].includes(m.by) : m.by === 'model');
    const moves = await pool(mine, async ({ m, i }) => {
      try { return { ply: m.ply, move: m.move, illegalAnswersFirst: m.illegal || 0, ...await grade(game, analyst, positionBefore(log, i), m.move) }; }
      catch (e) { return { ply: m.ply, move: m.move, error: e.message }; }
    });
    const summary = summarise(moves);
    writeFileSync(join(dir, file), JSON.stringify({ run: run.id, model: run.model, graded: arg.opponent ? run.opponent : 'model', grader: { engine: arg.engine, timeMs }, summary, moves }, null, 1) + '\n');
    console.log(`${run.id}: ${summary.moves} moves, ${summary.meanLoss} points lost a move, best move ${(summary.bestMoveShare * 100).toFixed(0)}% of the time${summary.failed ? `, ${summary.failed} FAILED` : ''}`);
  }
}

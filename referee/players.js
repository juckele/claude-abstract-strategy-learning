// Players the referee can seat. A player is an async function (state, legal) that returns
// { move, ms, by }, where `by` says what chose the move: 'engine', 'random', 'lab' or 'mix'. A player that can
// also score every move has an analyze(state, legal) method returning { lines: [{ move, score }], ms }, best
// first, with scores in the game's own unit (Marches: points of final score difference) for the player to move.
//
// Specs:
//   random              a uniformly random legal move
//   cmd:<command>       an engine program. The referee runs
//                           <command> move "<position>" <ms>       and reads one move from the first line
//                           <command> analyze "<position>" <ms>    and reads "<move> <score>" lines, one for
//                                                                  every legal move, best first
//                       The command is split on spaces and run without a shell.
//   lab:<bot>           one of the design lab's bots (lab/bots.js), e.g. lab:d3. Marches only. Unmeasured; for
//                       tests and demos.
//   noise:<n>:<spec>    <spec>, weakened: each move's analysis score (kept within MARGIN of the best) gets a
//                       random amount from 0 to <n> added, and the move with the highest total is played.
//                       noise:0 plays the analysis's first move.
//   mix:<E>:<spec>      the same, written as the engine's share E in percent with the rest noise:
//                       n = scale * (100 - E) / E. mix:100 is the engine's analysis and mix:0 is the random mover.
// MARGIN and scale come from the game (game.mix): 60 and 9 points for Marches, 1000 and 150 for chess.
import { spawn } from 'node:child_process';
import { SIZE, marchesOf, ownerOf } from './rules.js';
import marches from './games/marches.js';

export class EngineFault extends Error {}
// Marches' scale and margin, in points (the values for each game are in its game.mix). A move more than the
// margin worse than the best counts as the margin worse, so no amount of badness puts a move out of reach of
// large noise.
export const SCALE = marches.mix.scale, MARGIN = marches.mix.margin;

function runCommand(argv, mode, position, timeMs, cwd) {
  return new Promise((resolve, reject) => {
    const t0 = performance.now();
    const child = spawn(argv[0], [...argv.slice(1), mode, position, String(timeMs)], { cwd, stdio: ['ignore', 'pipe', 'pipe'] });
    let out = '', err = '', done = false;
    // The time given to the engine is a target. The referee stops waiting at twice that plus half a second.
    const timer = setTimeout(() => { child.kill('SIGKILL'); finish(new EngineFault(`no move after ${timeMs * 2 + 500} ms`)); }, timeMs * 2 + 500);
    const finish = (e, v) => { if (done) return; done = true; clearTimeout(timer); e ? reject(e) : resolve(v); };
    child.stdout.on('data', d => { out += d; });
    child.stderr.on('data', d => { if (err.length < 2000) err += d; });
    child.on('error', e => finish(new EngineFault(`could not run engine: ${e.message}`)));
    child.on('close', code => {
      if (!out.trim()) return finish(new EngineFault(`engine printed nothing (exit ${code})${err ? ': ' + err.trim().slice(0, 300) : ''}`));
      finish(null, { out, ms: Math.round(performance.now() - t0) });
    });
  });
}

// Reads an engine's analysis: one "<move> <score>" line for every legal move, each once, best first.
export function parseAnalysis(out, legal) {
  const lines = out.trim().split('\n').map(l => l.trim()).filter(Boolean).map(l => {
    const m = /^(\S+)\s+(-?\d+)$/.exec(l);
    if (!m) throw new EngineFault(`analysis line not "<move> <score>": ${l.slice(0, 40)}`);
    return { move: m[1], score: Number(m[2]) };
  });
  const seen = new Set(lines.map(l => l.move));
  if (seen.size !== lines.length) throw new EngineFault('analysis lists a move twice');
  const missing = legal.filter(m => !seen.has(m)), extra = lines.filter(l => !legal.includes(l.move));
  if (extra.length) throw new EngineFault(`analysis lists an illegal move: ${extra[0].move.slice(0, 40)}`);
  if (missing.length) throw new EngineFault(`analysis leaves out ${missing.length} legal move(s), e.g. ${missing[0]}`);
  for (let i = 1; i < lines.length; i++) if (lines[i].score > lines[i - 1].score) throw new EngineFault('analysis is not sorted best first');
  return lines;
}

// The weakened player's choice. lines are best first; ties in the total go to the earlier line.
export function pickNoisy(lines, noise, rng, margin = MARGIN) {
  // No noise draws no random numbers, so an unweakened mix replays exactly like the engine's own analysis.
  if (!(noise > 0)) return { move: lines[0].move, rank: 1, loss: 0 };
  const floor = lines[0].score - margin;
  let best = -Infinity, pick = 0;
  lines.forEach((l, i) => {
    const total = Math.max(l.score, floor) + noise * rng();
    if (total > best) { best = total; pick = i; }
  });
  return { move: lines[pick].move, rank: pick + 1, loss: lines[0].score - lines[pick].score };
}

let labCache;
async function labPlayer(bot, rng) {
  labCache ||= { games: (await import('../lab/games/index.js')).GAMES, bots: await import('../lab/bots.js') };
  const game = labCache.games.marches, pick = labCache.bots.makeBot(bot, rng);
  const player = async state => {
    const t0 = performance.now();
    const s = toLab(game, state);
    const m = pick(game, s, game.legalMoves(s));
    return { move: fromLabMove(m), ms: Math.round(performance.now() - t0), by: 'lab' };
  };
  // The lab's evaluation counts ten units for a point of score.
  if (/^d\d+$/.test(bot)) player.analyze = async state => {
    const t0 = performance.now();
    const s = toLab(game, state);
    const lines = labCache.bots.scoreMoves(game, s, game.legalMoves(s), Number(bot.slice(1)))
      .map(x => ({ move: fromLabMove(x.move), score: Math.round(x.score / 10) }))
      .sort((p, q) => q.score - p.score || (p.move < q.move ? -1 : 1));
    return { lines, ms: Math.round(performance.now() - t0) };
  };
  return player;
}
// The lab numbers cells the same way (a1 = 0) and codes a cell as (owner << 3) | marches, with 5 for a wall.
export function toLab(game, state) {
  const s = game.initial('9-advance-2rows');
  s.troops = [0, 0]; s.score = [0, 0];
  state.cells.forEach((ch, i) => {
    if (ch === '.') { s.b[i] = 0; return; }
    const o = ownerOf(ch) === 'B' ? 0 : 1, k = marchesOf(ch);
    s.b[i] = (o << 3) | (k || 5);
    if (k) s.troops[o]++; else s.score[o] += o === 0 ? Math.floor(i / SIZE) + 1 : SIZE - Math.floor(i / SIZE);
  });
  s.turn = state.turn === 'B' ? 0 : 1;
  return s;
}
const labCell = c => 'abcdefghi'[c % SIZE] + (Math.floor(c / SIZE) + 1);
export function fromLabMove(m) {
  if (m === -1) return 'pass';
  const from = m >> 7, to = m & 127;
  return to === 127 ? labCell(from) + '#' : labCell(from) + '-' + labCell(to);
}

// One engine program as a player. argv is the command and its fixed arguments.
export function enginePlayer(argv, { game = marches, timeMs = 1000, cwd = process.cwd() } = {}) {
  const player = async state => {
    const r = await runCommand(argv, 'move', game.format(state), timeMs, cwd);
    return { move: r.out.trim().split(/\s+/)[0], ms: r.ms, by: 'engine' };
  };
  player.analyze = async (state, legal) => {
    const r = await runCommand(argv, 'analyze', game.format(state), timeMs, cwd);
    return { lines: parseAnalysis(r.out, legal), ms: r.ms };
  };
  return player;
}

// rng drives every random choice this player makes, so a seed reproduces a game against a deterministic engine.
export async function makePlayer(spec, { game = marches, rng, timeMs = 1000, cwd = process.cwd() } = {}) {
  const random = async (state, legal) => ({ move: legal[Math.floor(rng() * legal.length)], ms: 0, by: 'random' });
  if (spec === 'random') return random;
  if (spec.startsWith('cmd:')) return enginePlayer(spec.slice(4).trim().split(/\s+/), { game, timeMs, cwd });
  if (spec.startsWith('lab:')) {
    if (game.name !== 'marches') throw new Error('lab bots play Marches only');
    return labPlayer(spec.slice(4), rng);
  }
  const weak = /^(noise|mix):(\d+(?:\.\d+)?):(.+)$/.exec(spec);
  if (weak) {
    const amount = Number(weak[2]);
    if (weak[1] === 'mix' && amount > 100) throw new Error(`mix percent must be 0 to 100: ${spec}`);
    if (weak[1] === 'mix' && amount === 0) return random;
    const noise = weak[1] === 'noise' ? amount : game.mix.scale * (100 - amount) / amount;
    const inner = await makePlayer(weak[3], { game, rng, timeMs, cwd });
    if (!inner.analyze) throw new Error(`${weak[3]} can't analyse, so it can't be weakened with noise`);
    return async (state, legal) => {
      const a = await inner.analyze(state, legal);
      return { ...pickNoisy(a.lines, noise, rng, game.mix.margin), ms: a.ms, by: 'mix' };
    };
  }
  throw new Error(`unknown player: ${spec}`);
}

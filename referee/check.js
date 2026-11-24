// The pass gate for an engine: games against a player that moves at random, then the engine's analysis of
// positions from those games. An engine passes if every game finishes without a fault (an illegal move, no
// move, a crash, or no answer by twice the time plus half a second), every analysis can be read and lists
// every legal move, and the first line of the analysis is the move it played in at least three samples of
// four (a time-limited search can differ a little from one run to the next).
import { existsSync } from 'node:fs';
import { availableParallelism } from 'node:os';
import { dirname } from 'node:path';
import { mulberry32 } from './rules.js';
import { enginePlayer } from './players.js';
import { playGame } from './match.js';

const SAMPLES_PER_GAME = 3, FIRST_LINE_SHARE = 0.75;

// Runs the jobs a few at a time, so engines get a processor each and their clocks stay honest.
async function pool(jobs, width) {
  const out = new Array(jobs.length);
  let next = 0;
  await Promise.all(Array.from({ length: Math.min(width, jobs.length) }, async () => {
    while (next < jobs.length) { const i = next++; out[i] = await jobs[i](); }
  }));
  return out;
}

export async function checkEngine({ game, engine, games = 20, timeMs = 1000, seed = 7000 }) {
  const head = `check: ${games} games against a random player at ${timeMs} ms a move`;
  if (!existsSync(engine)) return { passed: false, lines: [head, `error: there is no program at ${engine}`, 'passed: no'] };
  const width = Math.max(1, Math.min(8, availableParallelism() - 2));
  const player = enginePlayer([engine], { game, timeMs, cwd: dirname(engine) });
  const [first, second] = game.sides, name = game.sideNames;

  const logs = await pool(Array.from({ length: games }, (_, i) => async () => {
    const side = i % 2 === 0 ? first : second, rng = mulberry32(seed + i);
    const random = async (state, legal) => ({ move: legal[Math.floor(rng() * legal.length)], ms: 0, by: 'random' });
    const log = await playGame({ game, seed: seed + i, timeMs, id: `check-game-${i + 1}`,
      blue: side === first ? 'engine' : 'random', red: side === first ? 'random' : 'engine',
      players: { [side]: player, [side === first ? second : first]: random } });
    return { ...log, engineSide: side };
  }), width);

  const faults = logs.filter(l => l.fault);
  const tally = { won: 0, drawn: 0, lost: 0 };
  let slow = 0, slowest = 0;
  for (const l of logs) {
    tally[l.result.winner === 'draw' ? 'drawn' : l.result.winner === l.engineSide ? 'won' : 'lost']++;
    for (const m of l.moves) if (m.by === 'engine') { if (m.ms > timeMs) slow++; slowest = Math.max(slowest, m.ms); }
  }

  // Positions where the engine chose a move, a few from each game, replayed from the log.
  const pick = mulberry32(seed - 1), samples = [];
  for (const l of logs) {
    const mine = l.moves.filter(m => m.by === 'engine').map(m => m.ply);
    for (let k = 0; k < SAMPLES_PER_GAME && mine.length; k++) samples.push({ log: l, ply: mine.splice(Math.floor(pick() * mine.length), 1)[0] });
  }
  const analyses = await pool(samples.map(({ log, ply }) => async () => {
    let state = game.parse(game.start);
    for (const m of log.moves.slice(0, ply - 1)) state = game.apply(state, m.move).state;
    const played = log.moves[ply - 1].move, position = game.format(state), legal = game.legalMoves(state);
    try {
      const a = await player.analyze(state, legal);
      return { game: log.id, ply, position, played, first: a.lines[0].move, ms: a.ms, lines: a.lines,
        flat: a.lines.length > 2 && a.lines.slice(1).every(x => x.score === a.lines[1].score) };
    } catch (e) { return { game: log.id, ply, position, played, fault: e.message }; }
  }), width);
  const read = analyses.filter(a => !a.fault), same = read.filter(a => a.first === a.played), flat = read.filter(a => a.flat);
  const firstLineOk = read.length === 0 || same.length >= FIRST_LINE_SHARE * read.length;
  const passed = faults.length === 0 && read.length === analyses.length && analyses.length > 0 && firstLineOk;

  const lines = [head, `games finished without a fault: ${games - faults.length} of ${games}`,
    `won: ${tally.won}, drawn: ${tally.drawn}, lost: ${tally.lost}`,
    `answers slower than ${timeMs} ms: ${slow} (slowest ${slowest} ms)`];
  for (const l of faults.slice(0, 5)) {
    const before = l.moves.length ? l.moves[l.moves.length - 1].position : l.start;
    lines.push(`fault: ${l.id}, move ${l.fault.ply} (${name[l.fault.side]}): ${l.fault.reason}; position: ${before}`);
  }
  lines.push(`analyses read: ${read.length} of ${analyses.length}`);
  for (const a of analyses.filter(x => x.fault).slice(0, 5)) lines.push(`analysis fault: ${a.fault}; position: ${a.position}`);
  lines.push(`analysis first line was the move played: ${same.length} of ${read.length} (needs ${Math.ceil(FIRST_LINE_SHARE * read.length)})`,
    `analyses with every other move on one score: ${flat.length} of ${read.length}`, `passed: ${passed ? 'yes' : 'no'}`);
  return { passed, game: game.name, engine, games, timeMs, seed, at: new Date().toISOString(), tally, slow, slowest,
    faults: faults.map(l => ({ id: l.id, ...l.fault })), analyses, lines, logs };
}

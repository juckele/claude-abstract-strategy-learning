// Plays games between two players with nobody in the loop, and logs every move.
//
//   node referee/match.js --blue <player> --red <player> [--game marches] [--games 10] [--seed 1]
//                         [--time-ms 1000] [--opening-plies 0] [--swap] [--out <folder>]
//
// --blue is the side that moves first and --red the side that moves second, whatever the game calls them.
// Players are described in players.js (random, cmd:<engine>, lab:<bot>, and noise:<n>:<player> or
// mix:<E>:<player> for a player weakened by noise on its analysis scores).
// --swap alternates sides from game to game. With --out, each game is written to <folder>/<id>.json.
// A game log holds the players, the seed, every move with its time, every position, and the result, which is
// enough to replay the game.
import { mkdirSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { pathToFileURL } from 'node:url';
import { mulberry32 } from './rules.js';
import { makePlayer } from './players.js';
import { gameNamed } from './games/index.js';
import marches from './games/marches.js';

// An engine that prints an illegal move, prints nothing, crashes or runs out of time forfeits the game.
// openingPlies: that many plies at the start are random legal moves, so two players that never vary don't
// replay one game. The seed fixes them. players: ready-made player functions, in place of blue and red specs.
// onMove is called with each move's log entry as it is played. A player that throws an error with `stop` set
// ends the game unfinished, with no winner, instead of forfeiting it.
export async function playGame({ game = marches, blue, red, seed = 1, timeMs = 1000, id = `game-${seed}`, cwd, openingPlies = 0, players, onMove }) {
  const rng = mulberry32(seed), [first, second] = game.sides;
  players ||= { [first]: await makePlayer(blue, { game, rng, timeMs, cwd }), [second]: await makePlayer(red, { game, rng, timeMs, cwd }) };
  let state = game.parse(game.start), result;
  const log = { id, game: game.name, started: new Date().toISOString(), blue, red, seed, timeMs, openingPlies,
    start: game.format(state), moves: [], fault: null, result: null };
  while (!(result = game.result(state))) {
    const side = state.turn, legal = game.legalMoves(state);
    let choice;
    if (game.isForced(legal)) choice = { move: legal[0], ms: 0, by: 'forced' };
    else if (log.moves.length < openingPlies) choice = { move: legal[Math.floor(rng() * legal.length)], ms: 0, by: 'opening' };
    else {
      try { choice = await players[side](state, legal); }
      catch (e) {
        if (e.stop) log.stopped = { side, ply: log.moves.length + 1, reason: e.message };
        else log.fault = { side, ply: log.moves.length + 1, reason: e.message };
        break;
      }
      if (!legal.includes(choice.move)) {
        log.fault = { side, ply: log.moves.length + 1, reason: `illegal move: ${String(choice.move).slice(0, 40)}`, ms: choice.ms };
        break;
      }
    }
    const step = game.apply(state, choice.move);
    state = step.state;
    log.moves.push({ ply: log.moves.length + 1, side, move: choice.move, by: choice.by, ms: choice.ms, rank: choice.rank, loss: choice.loss,
      illegal: choice.illegal, ...step.notes, position: game.format(state) });
    onMove?.(log.moves.at(-1));
  }
  log.result = log.stopped ? { winner: null, reason: 'unfinished', ...game.summary(state) } : log.fault
    ? { winner: game.sides.find(s => s !== log.fault.side), reason: 'forfeit', ...game.summary(state) }
    : { ...result, ...game.summary(state) };
  log.finished = new Date().toISOString();
  return log;
}

function args(argv) {
  const o = {};
  for (let i = 0; i < argv.length; i++) {
    const k = argv[i].replace(/^--/, '');
    if (k === 'swap') o.swap = true; else o[k] = argv[++i];
  }
  return o;
}

async function main() {
  const a = args(process.argv.slice(2));
  if (!a.blue || !a.red) { console.error('usage: node referee/match.js --blue <player> --red <player> [--game G] [--games N] [--seed S] [--time-ms T] [--opening-plies P] [--swap] [--out DIR]'); process.exit(2); }
  const game = gameNamed(a.game || 'marches');
  const games = Number(a.games || 1), seed0 = Number(a.seed || 1), timeMs = Number(a['time-ms'] || 1000);
  if (a.out) mkdirSync(a.out, { recursive: true });
  const wins = {}, tally = name => { wins[name] = (wins[name] || 0) + 1; };
  for (let g = 0; g < games; g++) {
    const swapped = a.swap && g % 2 === 1;
    const blue = swapped ? a.red : a.blue, red = swapped ? a.blue : a.red;
    const log = await playGame({ game, blue, red, seed: seed0 + g, timeMs, openingPlies: Number(a['opening-plies'] || 0), id: `game-${String(seed0 + g).padStart(4, '0')}` });
    if (a.out) writeFileSync(join(a.out, log.id + '.json'), JSON.stringify(log, null, 1));
    const w = log.result.winner, firstWon = w === game.sides[0];
    tally(w === 'draw' ? 'draw' : blue === red ? (firstWon ? 'first' : 'second') : firstWon ? blue : red);
    const sc = log.result.scores ? `  ${log.result.scores.B}-${log.result.scores.R}` : '';
    console.log(`${log.id}  first=${blue}  second=${red}${sc}  winner=${w === 'draw' ? 'draw' : game.sideNames[w]} (${log.result.reason})` +
      `  moves=${log.moves.length}${log.fault ? `  FORFEIT by ${game.sideNames[log.fault.side]}: ${log.fault.reason}` : ''}`);
  }
  console.log(JSON.stringify(wins));
}
if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) await main();

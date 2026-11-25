// Runs a Tidecourt engine as a chess engine, so engines built for the two games can play each other.
//
//   node referee/tidecourt-as-chess.js <engine> move    "<FEN>" <ms>
//   node referee/tidecourt-as-chess.js <engine> analyze "<FEN>" <ms>
//
// The position is translated to Tidecourt's notation, the engine is run with the same time, and the moves it
// prints are translated back. Scores pass through unchanged (a Minnow is a pawn). As a player:
//   cmd:node referee/tidecourt-as-chess.js path/to/engine
// Starting this translator takes a few tens of milliseconds a move, which the engine doesn't get to think in.
import { spawnSync } from 'node:child_process';
import { resolve } from 'node:path';
import { fromFen, moveToChess } from './games/tidecourt.js';

const [engine, mode, fen, ms] = process.argv.slice(2);
if (!engine || !['move', 'analyze'].includes(mode) || !fen || !ms) {
  console.error('usage: node referee/tidecourt-as-chess.js <engine> move|analyze "<FEN>" <ms>');
  process.exit(2);
}
const r = spawnSync(resolve(engine), [mode, fromFen(fen), ms], { encoding: 'utf8' });
if (r.error) { console.error(r.error.message); process.exit(1); }
process.stderr.write(r.stderr || '');
// A move the translator can't read is passed on as it is, so the referee reports it as the engine's fault.
const out = (r.stdout || '').split('\n').map(line => {
  const f = line.trim().split(/\s+/);
  if (!f[0]) return '';
  return [moveToChess(f[0]) || f[0], ...f.slice(1)].join(' ');
}).filter(Boolean);
if (out.length) console.log(out.join('\n'));
process.exit(r.status ?? 1);

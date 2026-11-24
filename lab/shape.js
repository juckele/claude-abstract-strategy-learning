// Shape of a variant's games at a given depth: when the first removal comes and how big the biggest single-move removal is.
//   node lab/shape.js <seed> <variant> [depth=3] [games=60]
import { GAMES } from './games/index.js';
import { mulberry32, PLY_CAP } from './core.js';
import { makeBot } from './bots.js';
const [seed, variant, d = '3', n = '60'] = process.argv.slice(2);
const game = GAMES[seed];
let first = 0, big = 0, multi = 0, moves = 0, removingMoves = 0, plies = 0, selfLoss = 0;
for (let g = 0; g < +n; g++) {
  const rng = mulberry32(g * 97 + 5), bot = makeBot('d' + d, rng);
  let s = game.initial(variant), ply = 0, f = null, mx = 0;
  while (game.winner(s) === null && ply < PLY_CAP) {
    const legal = game.legalMoves(s); if (!legal.length) break;
    const m = ply < 4 ? legal[Math.floor(rng() * legal.length)] : bot(game, s, legal);
    const t = game.apply(s, m), k = t.lost[0] + t.lost[1] - s.lost[0] - s.lost[1];
    if (ply >= 4) { moves++; if (k) { removingMoves++; if (f === null) f = ply; if (k > 1) multi++; if (t.lost[s.turn] > s.lost[s.turn]) selfLoss++; } mx = Math.max(mx, k); }
    s = t; ply++;
  }
  first += f ?? ply; big += mx; plies += ply;
}
console.log(`${seed}:${variant} d${d} x${n}: mean plies ${(plies / n).toFixed(1)}, first removal at ply ${(first / n).toFixed(1)}, biggest single-move removal ${(big / n).toFixed(2)} avg, ${(100 * multi / removingMoves).toFixed(0)}% of removing moves take 2+ pieces, ${(100 * selfLoss / removingMoves).toFixed(0)}% cost the mover a piece`);

// What Marches games look like at a given depth: how troops end up, where walls go, when captures start.
//   node lab/marchstats.js <variant> [depth=3] [games=60]
import { GAMES } from './games/index.js';
import { mulberry32 } from './core.js';
import { makeBot } from './bots.js';
import { BUILD, WALL, rankOf } from './games/marches.js';
const [variant, d = '3', n = '60'] = process.argv.slice(2);
const game = GAMES.marches, v = game.variants[variant], N = v.n;
let captured = 0, early = 0, finished = 0, firstCap = 0, plies = 0, rankSum = 0, walls = 0, farWalls = 0, homeWalls = 0, exch = 0, capMoves = 0, winnerMoreWalls = 0, winnerFewerLost = 0, decided = 0;
const rankHist = Array(N + 1).fill(0);
for (let g = 0; g < +n; g++) {
  const rng = mulberry32(g * 131 + 9), bot = makeBot('d' + d, rng);
  let s = game.initial(variant), ply = 0, f = null, lastCapTo = -1;
  while (game.winner(s) === null) {
    const legal = game.legalMoves(s);
    const m = legal.length === 1 ? legal[0] : ply < 4 ? legal[Math.floor(rng() * legal.length)] : bot(game, s, legal);
    if (m >= 0) {
      const to = m & 127, from = m >> 7;
      if (to === BUILD) early++;
      else {
        if (s.b[to]) { capMoves++; if (f === null) f = ply; if (to === lastCapTo) exch++; lastCapTo = to; } else lastCapTo = -1;
        if ((s.b[from] & 7) === 1) finished++;
      }
      ply++;
    }
    s = game.apply(s, m);
  }
  captured += s.lost[0] + s.lost[1]; firstCap += f ?? ply; plies += ply;
  const w = [0, 0];
  for (let c = 0; c < N * N; c++) if ((s.b[c] & 7) === WALL) { const o = s.b[c] >> 3, r = rankOf(c, o, N); w[o]++; walls++; rankSum += r; rankHist[r]++; if (r === N) farWalls++; if (r <= 2) homeWalls++; }
  const win = game.winner(s);
  decided++; if (w[win] > w[1 - win]) winnerMoreWalls++; if (s.lost[win] < s.lost[1 - win]) winnerFewerLost++;
}
const tot = captured + early + finished, p = x => (100 * x / tot).toFixed(0) + '%';
console.log(`marches:${variant} d${d} x${n}: mean plies ${(plies / n).toFixed(1)}; troops end as: captured ${p(captured)}, early build ${p(early)}, finished marches ${p(finished)}; ` +
  `first capture at ply ${(firstCap / n).toFixed(1)}; ${(100 * exch / capMoves).toFixed(0)}% of captures are recaptures on the same cell; mean wall rank ${(rankSum / walls).toFixed(2)} of ${N}; ` +
  `walls on the enemy back rank ${(100 * farWalls / walls).toFixed(0)}%, on own ranks 1-2 ${(100 * homeWalls / walls).toFixed(0)}%; winner had more walls in ${(100 * winnerMoreWalls / decided).toFixed(0)}% of games, lost fewer troops in ${(100 * winnerFewerLost / decided).toFixed(0)}%`);
console.log('  wall rank histogram (rank 1..' + N + '): ' + rankHist.slice(1).join(' '));

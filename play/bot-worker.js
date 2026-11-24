// Runs the lab's alpha-beta bot off the main thread. The page sends the whole move list so the worker can
// rebuild the position, including the history the repetition rule needs.
import { GAMES } from '../lab/games/index.js';
import { makeBot } from '../lab/bots.js';
import { mulberry32 } from '../lab/core.js';

onmessage = e => {
  const { id, game: name = 'outnumbered', variant, moves, spec, seed } = e.data;
  const game = GAMES[name];
  let s = game.initial(variant);
  for (const m of moves) s = game.apply(s, m);
  const legal = game.legalMoves(s);
  const t = performance.now();
  const move = makeBot(spec, mulberry32(seed))(game, s, legal);
  postMessage({ id, move, ms: Math.round(performance.now() - t) });
};

// Shared pieces for every candidate game: board geometry, position keys, the repetition rule,
// and the game loop used by playtests.
export const PLY_CAP = 300;
// First four are orthogonal: up, down, right, left. Then the diagonals.
export const DIRS8 = [[0, 1], [0, -1], [1, 0], [-1, 0], [1, 1], [1, -1], [-1, 1], [-1, -1]];
export const DIR_NAMES = ['N', 'S', 'E', 'W', 'NE', 'SE', 'NW', 'SW'];
// Geometry for an n x n board. Each game picks its own size (see game.boardSize(variant)).
//   rays[d][cell] = cells in direction d from cell, nearest first;  nbr4[cell] = orthogonal neighbours.
const GEO = {};
export function geo(n) {
  if (GEO[n]) return GEO[n];
  const nn = n * n;
  const rays = DIRS8.map(([dx, dy]) => {
    const t = [];
    for (let c = 0; c < nn; c++) {
      let x = c % n + dx, y = Math.floor(c / n) + dy;
      const a = [];
      while (x >= 0 && x < n && y >= 0 && y < n) { a.push(y * n + x); x += dx; y += dy; }
      t.push(a);
    }
    return t;
  });
  const nbr4 = Array.from({ length: nn }, (_, c) => [0, 1, 2, 3].map(d => rays[d][c][0]).filter(t => t !== undefined));
  const name = c => 'abcdefghijkl'[c % n] + (Math.floor(c / n) + 1);
  return GEO[n] = { n, nn, rays, nbr4, name };
}
// The first three candidates (outnumbered, bump, cadence) are 7x7 and use these directly.
export const N = 7, NN = 49;
export const RAYS = geo(7).rays;
export const cellName = c => 'abcdefg'[c % N] + (Math.floor(c / N) + 1);
export const keyOf = (b, turn) => String.fromCharCode(...b) + turn;

// A state is { b, turn, lost:[n0,n1], parent, rev, key, v }. rev = how many plies back a repeat could lie
// (plies since the last removal in the 7x7 games). cnt is an optional piece count, compared before the key.
// True if this position (same player to move) already occurred earlier in the game.
export function isRepeat(s) {
  let p = s.parent && s.parent.parent, k = 2;
  while (p && k <= s.rev) {
    if (p.cnt === s.cnt && p.key === s.key) return true;
    p = p.parent && p.parent.parent; k += 2;
  }
  return false;
}

// Adds legalMoves (pseudo-legal moves minus repetitions) and result (winner, or loss by no legal move).
export function finalize(game) {
  // Games that can pass (game.PASS) fall back to a pass when no other move is legal.
  game.legalMoves ||= s => {
    const ms = game.moves(s).filter(m => !isRepeat(game.apply(s, m)));
    return ms.length || game.PASS === undefined || game.winner(s) !== null ? ms : [game.PASS];
  };
  game.boardSize ||= () => 7;
  game.result ||= s => {
    const w = game.winner(s);
    if (w !== null) return w;
    return game.legalMoves(s).length ? null : 1 - s.turn;
  };
  return game;
}

export function mulberry32(a) {
  return () => {
    a |= 0; a = a + 0x6D2B79F5 | 0;
    let t = Math.imul(a ^ a >>> 15, 1 | a);
    t = t + Math.imul(t ^ t >>> 7, 61 | t) ^ t;
    return ((t ^ t >>> 14) >>> 0) / 4294967296;
  };
}

// Plays one game. bots[p](game, state, legal) returns a move. The first `randomPlies` plies are random.
// Optional game hooks: lead(s) = sign of who is ahead (default: fewer pieces lost), margin(s) = final score
// difference for player 0, PASS = the pass move (forced passes are not counted as plies).
export function playGame(game, variant, bots, rng, { randomPlies = 4, deadline = Infinity, record = false, start = null } = {}) {
  let s = start || game.initial(variant);
  let plies = 0, turns = 0, branchSum = 0, branchN = 0, leadChanges = 0, lastLead = 0, noMoves = false;
  const moves = [];
  const leadOf = game.lead || (t => Math.sign(t.lost[1] - t.lost[0]));
  let winner = null;
  for (;;) {
    winner = game.winner(s);
    if (winner !== null) break;
    const legal = game.legalMoves(s);
    if (!legal.length) { winner = 1 - s.turn; noMoves = true; break; }
    if (turns >= PLY_CAP) { winner = 'draw'; break; }
    if (Date.now() > deadline) return { aborted: true };
    const forced = legal.length === 1 && legal[0] === game.PASS;
    let m;
    if (forced) m = legal[0];
    else {
      branchSum += legal.length; branchN++;
      if (plies < randomPlies) {
        // Opening variety: a random move that doesn't cost the mover a piece or end the game on the spot.
        const safe = legal.filter(x => { const c = game.apply(s, x); return c.lost[s.turn] === s.lost[s.turn] && game.winner(c) === null; });
        const pool = safe.length ? safe : legal;
        m = pool[Math.floor(rng() * pool.length)];
      } else m = bots[s.turn](game, s, legal);
      plies++;
    }
    if (record) moves.push(game.moveToString(m, s));
    s = game.apply(s, m);
    turns++;
    const lead = leadOf(s);
    if (lead && lastLead && lead !== lastLead) leadChanges++;
    if (lead) lastLead = lead;
  }
  const margin = game.margin && winner !== 'draw' ? game.margin(s) : null;
  return { winner, plies, capHit: winner === 'draw', branchSum, branchN, captures: s.lost[0] + s.lost[1], lost: s.lost, leadChanges, noMoves, moves, final: s,
    margin, instant: s.win != null, tiebreak: margin === 0 && s.win == null };
}

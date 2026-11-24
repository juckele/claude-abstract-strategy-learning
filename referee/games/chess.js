// Chess for the referee, written for this study with no dependencies. Verified by counting move sequences
// from standard test positions (see ../test.js).
//
// A state is { board, turn, castling, ep, half, full, seen }: board is 64 characters with a1 = 0 ('.' empty,
// FEN piece letters), turn is 'w' or 'b', castling is a subset of "KQkq", ep is the square a pawn skipped on
// the previous move or null, and seen counts earlier positions of this game for the repetition rule.
const FILES = 'abcdefgh';
export const START = 'rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1';
const sq = name => FILES.indexOf(name[0]) + (Number(name[1]) - 1) * 8;
const sqName = i => FILES[i % 8] + ((i >> 3) + 1);
const sideOf = ch => ch === '.' ? null : ch === ch.toUpperCase() ? 'w' : 'b';
const other = side => side === 'w' ? 'b' : 'w';
const KNIGHT = [[1, 2], [2, 1], [2, -1], [1, -2], [-1, -2], [-2, -1], [-2, 1], [-1, 2]];
const ROOK = [[1, 0], [-1, 0], [0, 1], [0, -1]], BISHOP = [[1, 1], [1, -1], [-1, 1], [-1, -1]];
const ALL = [...ROOK, ...BISHOP];
const on = (x, y) => x >= 0 && x < 8 && y >= 0 && y < 8;
// What each castling right needs: king and rook squares, the squares that must be empty, the king's path.
const CASTLE = {
  K: { king: 4, rook: 7, empty: [5, 6], path: [4, 5, 6], to: 6, rookTo: 5 },
  Q: { king: 4, rook: 0, empty: [1, 2, 3], path: [4, 3, 2], to: 2, rookTo: 3 },
  k: { king: 60, rook: 63, empty: [61, 62], path: [60, 61, 62], to: 62, rookTo: 61 },
  q: { king: 60, rook: 56, empty: [57, 58, 59], path: [60, 59, 58], to: 58, rookTo: 59 },
};

export function parse(text) {
  if (typeof text !== 'string') throw new Error('position must be text');
  const f = text.trim().split(/\s+/);
  if (f.length < 4 || f.length > 6) throw new Error('a FEN position has six fields');
  const rows = f[0].split('/');
  if (rows.length !== 8) throw new Error('the board must have eight rows');
  const board = new Array(64);
  rows.forEach((row, k) => {
    let x = 0;
    for (const ch of row) {
      if (/[1-8]/.test(ch)) for (let i = 0; i < Number(ch); i++) board[(7 - k) * 8 + x++] = '.';
      else if (/[pnbrqkPNBRQK]/.test(ch)) board[(7 - k) * 8 + x++] = ch;
      else throw new Error(`unknown character in the board: ${ch}`);
      if (x > 8) break;
    }
    if (x !== 8) throw new Error(`row ${8 - k} does not have eight squares`);
  });
  if (board.filter(c => c === 'K').length !== 1 || board.filter(c => c === 'k').length !== 1) throw new Error('each side must have exactly one king');
  if (f[1] !== 'w' && f[1] !== 'b') throw new Error('the side to move must be w or b');
  if (!/^(-|K?Q?k?q?)$/.test(f[2]) || f[2] === '') throw new Error('castling rights must be - or letters from KQkq');
  const castling = f[2] === '-' ? '' : f[2];
  for (const c of castling) {
    const r = CASTLE[c], white = c === c.toUpperCase();
    if (board[r.king] !== (white ? 'K' : 'k') || board[r.rook] !== (white ? 'R' : 'r')) throw new Error(`castling right ${c} without king and rook on their squares`);
  }
  if (!/^(-|[a-h][36])$/.test(f[3])) throw new Error('the en passant field must be - or a square on rank 3 or 6');
  const half = f[4] === undefined ? 0 : Number(f[4]), full = f[5] === undefined ? 1 : Number(f[5]);
  if (!Number.isInteger(half) || half < 0 || !Number.isInteger(full) || full < 1) throw new Error('the move counters must be whole numbers');
  const s = { board, turn: f[1], castling, ep: f[3] === '-' ? null : sq(f[3]), half, full, seen: new Map() };
  if (attacked(board, board.indexOf(s.turn === 'w' ? 'k' : 'K'), s.turn)) throw new Error('the side not to move is in check');
  s.seen.set(key(s), 1);
  return s;
}
export function format(s) {
  const rows = [];
  for (let y = 7; y >= 0; y--) {
    let row = '', gap = 0;
    for (let x = 0; x < 8; x++) {
      const ch = s.board[y * 8 + x];
      if (ch === '.') gap++; else { row += (gap || '') + ch; gap = 0; }
    }
    rows.push(row + (gap || ''));
  }
  return `${rows.join('/')} ${s.turn} ${s.castling || '-'} ${s.ep === null ? '-' : sqName(s.ep)} ${s.half} ${s.full}`;
}

// True if the side `by` attacks square t.
export function attacked(b, t, by) {
  const x = t % 8, y = t >> 3, w = by === 'w';
  const py = w ? y - 1 : y + 1, P = w ? 'P' : 'p';
  if (py >= 0 && py < 8) for (const dx of [-1, 1]) if (on(x + dx, py) && b[py * 8 + x + dx] === P) return true;
  const N = w ? 'N' : 'n', K = w ? 'K' : 'k';
  for (const [dx, dy] of KNIGHT) if (on(x + dx, y + dy) && b[(y + dy) * 8 + x + dx] === N) return true;
  for (const [dx, dy] of ALL) if (on(x + dx, y + dy) && b[(y + dy) * 8 + x + dx] === K) return true;
  const slide = (dirs, a, c) => {
    for (const [dx, dy] of dirs) {
      let cx = x + dx, cy = y + dy;
      while (on(cx, cy)) {
        const ch = b[cy * 8 + cx];
        if (ch !== '.') { if (ch === a || ch === c) return true; break; }
        cx += dx; cy += dy;
      }
    }
    return false;
  };
  return slide(ROOK, w ? 'R' : 'r', w ? 'Q' : 'q') || slide(BISHOP, w ? 'B' : 'b', w ? 'Q' : 'q');
}
export const inCheck = s => attacked(s.board, s.board.indexOf(s.turn === 'w' ? 'K' : 'k'), other(s.turn));

// Moves that follow each piece's rule, before checking that the mover's king is left safe.
function pseudo(s) {
  const b = s.board, me = s.turn, w = me === 'w', out = [];
  for (let from = 0; from < 64; from++) {
    const ch = b[from];
    if (ch === '.' || sideOf(ch) !== me) continue;
    const x = from % 8, y = from >> 3, kind = ch.toLowerCase();
    const add = (to, promo) => out.push({ from, to, promo: promo || '' });
    if (kind === 'p') {
      const dy = w ? 1 : -1, home = w ? 1 : 6, last = w ? 7 : 0;
      const push = to => { if ((to >> 3) === last) for (const p of 'qrbn') add(to, p); else add(to); };
      if (b[(y + dy) * 8 + x] === '.') {
        push((y + dy) * 8 + x);
        if (y === home && b[(y + 2 * dy) * 8 + x] === '.') add((y + 2 * dy) * 8 + x);
      }
      for (const dx of [-1, 1]) {
        if (!on(x + dx, y + dy)) continue;
        const to = (y + dy) * 8 + x + dx;
        if (b[to] !== '.' && sideOf(b[to]) !== me) push(to);
        else if (to === s.ep && b[to] === '.') add(to);
      }
    } else if (kind === 'n' || kind === 'k') {
      for (const [dx, dy] of kind === 'n' ? KNIGHT : ALL) {
        if (!on(x + dx, y + dy)) continue;
        const to = (y + dy) * 8 + x + dx;
        if (sideOf(b[to]) !== me) add(to);
      }
    } else {
      for (const [dx, dy] of kind === 'r' ? ROOK : kind === 'b' ? BISHOP : ALL) {
        let cx = x + dx, cy = y + dy;
        while (on(cx, cy)) {
          const to = cy * 8 + cx;
          if (b[to] === '.') add(to);
          else { if (sideOf(b[to]) !== me) add(to); break; }
          cx += dx; cy += dy;
        }
      }
    }
  }
  for (const c of s.castling) {
    if ((c === c.toUpperCase()) !== w) continue;
    const r = CASTLE[c];
    if (r.empty.every(i => b[i] === '.') && r.path.every(i => !attacked(b, i, other(me)))) out.push({ from: r.king, to: r.to, promo: '', castle: c });
  }
  return out;
}
// The board after a move.
function moved(s, m) {
  const b = s.board.slice(), ch = b[m.from], w = s.turn === 'w';
  if (ch.toLowerCase() === 'p' && m.to === s.ep && b[m.to] === '.') b[m.to + (w ? -8 : 8)] = '.';
  b[m.to] = m.promo ? (w ? m.promo.toUpperCase() : m.promo) : ch;
  b[m.from] = '.';
  if (m.castle) { const r = CASTLE[m.castle]; b[r.rookTo] = b[r.rook]; b[r.rook] = '.'; }
  return b;
}
const moveName = m => sqName(m.from) + sqName(m.to) + m.promo;
function legal(s) {
  if (s._legal) return s._legal;
  const out = [];
  for (const m of pseudo(s)) {
    const b = moved(s, m);
    if (!attacked(b, b.indexOf(s.turn === 'w' ? 'K' : 'k'), other(s.turn))) out.push({ ...m, name: moveName(m), board: b });
  }
  out.sort((p, q) => p.name < q.name ? -1 : p.name > q.name ? 1 : 0);
  return s._legal = out;
}
export const legalMoves = s => legal(s).map(m => m.name);

// The repetition key: the en passant square counts only when a pawn stands ready to use it.
function key(s) {
  let ep = '-';
  if (s.ep !== null) {
    const y = (s.ep >> 3) + (s.turn === 'w' ? -1 : 1), x = s.ep % 8, P = s.turn === 'w' ? 'P' : 'p';
    if ([-1, 1].some(dx => on(x + dx, y) && s.board[y * 8 + x + dx] === P)) ep = sqName(s.ep);
  }
  return s.board.join('') + s.turn + s.castling + ep;
}

export function apply(s, name) {
  const m = legal(s).find(x => x.name === name);
  if (!m) throw new Error(`illegal move: ${name}`);
  const ch = s.board[m.from], pawn = ch.toLowerCase() === 'p';
  const capture = s.board[m.to] !== '.' || (pawn && m.to === s.ep);
  let castling = s.castling;
  const drop = letters => { for (const c of letters) castling = castling.replace(c, ''); };
  if (ch === 'K') drop('KQ'); if (ch === 'k') drop('kq');
  for (const c of 'KQkq') if (m.from === CASTLE[c].rook || m.to === CASTLE[c].rook) drop(c);
  const next = { board: m.board, turn: other(s.turn), castling,
    ep: pawn && Math.abs(m.to - m.from) === 16 ? (m.from + m.to) / 2 : null,
    half: pawn || capture ? 0 : s.half + 1, full: s.full + (s.turn === 'b' ? 1 : 0), seen: new Map(s.seen) };
  const k = key(next);
  next.seen.set(k, (next.seen.get(k) || 0) + 1);
  return { state: next, notes: { captured: capture ? sqName(pawn && m.to === s.ep && s.board[m.to] === '.' ? m.to + (s.turn === 'w' ? -8 : 8) : m.to) : null } };
}

function insufficient(b) {
  const pieces = [];
  for (let i = 0; i < 64; i++) if (b[i] !== '.' && b[i].toLowerCase() !== 'k') pieces.push([b[i].toLowerCase(), ((i % 8) + (i >> 3)) % 2]);
  if (pieces.length === 0) return true;
  if (pieces.length === 1) return pieces[0][0] === 'n' || pieces[0][0] === 'b';
  return pieces.every(p => p[0] === 'b' && p[1] === pieces[0][1]);
}
// null while the game goes on, otherwise { winner: 'w' | 'b' | 'draw', reason }.
export function result(s) {
  if (legal(s).length === 0) return inCheck(s) ? { winner: other(s.turn), reason: 'checkmate' } : { winner: 'draw', reason: 'stalemate' };
  if (insufficient(s.board)) return { winner: 'draw', reason: 'insufficient material' };
  if ((s.seen.get(key(s)) || 0) >= 3) return { winner: 'draw', reason: 'threefold repetition' };
  if (s.half >= 100) return { winner: 'draw', reason: 'fifty-move rule' };
  return null;
}
export function diagram(s) {
  const lines = [];
  for (let y = 7; y >= 0; y--) lines.push((y + 1) + '  ' + s.board.slice(y * 8, y * 8 + 8).join(' '));
  lines.push('   ' + FILES.split('').join(' '));
  return lines.join('\n');
}
// Number of move sequences of this length from a position: the standard check on a move generator.
export function perft(s, depth) {
  if (depth === 0) return 1;
  const ms = legalMoves(s);
  if (depth === 1) return ms.length;
  let n = 0;
  for (const m of ms) n += perft(apply(s, m).state, depth - 1);
  return n;
}

export default {
  name: 'chess', sides: ['w', 'b'], sideNames: { w: 'White', b: 'Black' }, start: START,
  parse, format, legalMoves, apply, result, diagram,
  isForced: () => false,
  statusLines: s => [`check: ${inCheck(s) ? 'yes' : 'no'}`],
  summary: () => ({}),
  mix: { scale: 150, margin: 1000 },
};

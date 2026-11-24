// The rules of Marches, as frozen in game/rules.md. This file is the referee's only source of truth for what
// is legal, and it shares no code with lab/ so the two can be checked against each other (see test.js).
//
// A state is { cells, turn }: cells is an array of 81 characters, index (row - 1) * 9 + column with a1 = 0, and
// turn is 'B' or 'R'. Characters are those of the position notation: '.', A-D and W for Blue, a-d and w for Red.
export const SIZE = 9;
export const START = 'ddddddddd/ddddddddd/........./........./........./........./........./DDDDDDDDD/DDDDDDDDD B';
const COLS = 'abcdefghi';
const DIRS = [[0, 1], [1, 1], [1, 0], [1, -1], [0, -1], [-1, -1], [-1, 0], [-1, 1]];
const TROOPS = { B: 'ABCD', R: 'abcd' };
const WALL = { B: 'W', R: 'w' };

export const other = side => side === 'B' ? 'R' : 'B';
export const cellName = i => COLS[i % SIZE] + (Math.floor(i / SIZE) + 1);
export const ownerOf = ch => ch === '.' ? null : ch === ch.toUpperCase() ? 'B' : 'R';
// Marches left for a troop character, 0 for a wall or an empty cell.
export const marchesOf = ch => 'ABCD'.indexOf(ch.toUpperCase()) + 1;

export function parsePosition(text) {
  if (typeof text !== 'string') throw new Error('position must be text');
  const m = /^(\S+) ([BR])$/.exec(text.trim());
  if (!m) throw new Error('position must be nine rows, a space, then B or R');
  const rows = m[1].split('/');
  if (rows.length !== SIZE) throw new Error(`position has ${rows.length} rows, expected 9`);
  const cells = new Array(SIZE * SIZE);
  rows.forEach((row, k) => {
    if (!/^[.A-DWa-dw]{9}$/.test(row)) throw new Error(`row ${SIZE - k} must be nine characters from . A B C D W a b c d w`);
    for (let x = 0; x < SIZE; x++) cells[(SIZE - 1 - k) * SIZE + x] = row[x];
  });
  return { cells, turn: m[2] };
}
export function formatPosition(s) {
  const rows = [];
  for (let y = SIZE - 1; y >= 0; y--) rows.push(s.cells.slice(y * SIZE, y * SIZE + SIZE).join(''));
  return rows.join('/') + ' ' + s.turn;
}
export const initial = () => parsePosition(START);

export function troopCount(s, side) {
  let n = 0;
  for (const ch of s.cells) if (ch !== '.' && ownerOf(ch) === side && marchesOf(ch)) n++;
  return n;
}
export const isOver = s => troopCount(s, 'B') + troopCount(s, 'R') === 0;

// Every legal move for the side to move, sorted as text. Empty only when the game is over.
export function legalMoves(s) {
  const me = s.turn, out = [];
  let mine = 0, theirs = 0;
  for (let i = 0; i < s.cells.length; i++) {
    const ch = s.cells[i], k = marchesOf(ch);
    if (!k) continue;
    if (ownerOf(ch) !== me) { theirs++; continue; }
    mine++;
    const x = i % SIZE, y = Math.floor(i / SIZE);
    for (const [dx, dy] of DIRS) {
      const tx = x + dx * k, ty = y + dy * k;
      if (tx < 0 || tx >= SIZE || ty < 0 || ty >= SIZE) continue;
      let clear = true;
      for (let j = 1; j < k; j++) if (s.cells[(y + dy * j) * SIZE + x + dx * j] !== '.') { clear = false; break; }
      if (!clear) continue;
      const target = s.cells[ty * SIZE + tx];
      if (target === '.' || (ownerOf(target) !== me && marchesOf(target))) out.push(cellName(i) + '-' + cellName(ty * SIZE + tx));
    }
    out.push(cellName(i) + '#');
  }
  if (mine === 0) return theirs === 0 ? [] : ['pass'];
  return out.sort();
}

const cellIndex = name => COLS.indexOf(name[0]) + (Number(name[1]) - 1) * SIZE;

// Plays a move. Returns { state, captured, wall }: captured is the cell of a captured troop or null, wall is
// the cell of a wall this move created or null. Throws if the move is not legal.
export function applyMove(s, move) {
  if (!legalMoves(s).includes(move)) throw new Error(`illegal move: ${move}`);
  const cells = s.cells.slice(), me = s.turn;
  let captured = null, wall = null;
  if (move !== 'pass') {
    const from = cellIndex(move.slice(0, 2));
    if (move.endsWith('#')) { cells[from] = WALL[me]; wall = cellName(from); }
    else {
      const to = cellIndex(move.slice(3, 5)), k = marchesOf(cells[from]) - 1;
      if (cells[to] !== '.') captured = cellName(to);
      cells[from] = '.';
      if (k === 0) { cells[to] = WALL[me]; wall = cellName(to); } else cells[to] = TROOPS[me][k - 1];
    }
  }
  return { state: { cells, turn: other(me) }, captured, wall };
}

// A wall scores its row counted from its owner's edge: row r for Blue, 10 - r for Red.
export function scores(s) {
  const out = { B: 0, R: 0 };
  for (let i = 0; i < s.cells.length; i++) {
    const ch = s.cells[i];
    if (ch === 'W') out.B += Math.floor(i / SIZE) + 1;
    else if (ch === 'w') out.R += SIZE - Math.floor(i / SIZE);
  }
  return out;
}
// 'B' or 'R' once the game is over (a tie goes to Red), otherwise null.
export function winner(s) {
  if (!isOver(s)) return null;
  const sc = scores(s);
  return sc.B > sc.R ? 'B' : 'R';
}

export function diagram(s) {
  const lines = [];
  for (let y = SIZE - 1; y >= 0; y--) lines.push((y + 1) + '  ' + s.cells.slice(y * SIZE, y * SIZE + SIZE).join(' '));
  lines.push('   ' + COLS.split('').join(' '));
  return lines.join('\n');
}

export function mulberry32(a) {
  return () => {
    a |= 0; a = a + 0x6D2B79F5 | 0;
    let t = Math.imul(a ^ a >>> 15, 1 | a);
    t = t + Math.imul(t ^ t >>> 7, 61 | t) ^ t;
    return ((t ^ t >>> 14) >>> 0) / 4294967296;
  };
}

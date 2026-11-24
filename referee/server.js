// The referee as a local service, so an agent under test can ask it questions and play games without being
// able to read its source. One service serves one game. Answers are plain text, one "key: value" per line.
//
//   CASTLE_ADMIN_TOKEN=<secret> node referee/server.js [--game marches] [--port 8064] [--log-dir <folder>]
//
// Open to anyone on this computer (the thin client is referee/castle):
//   POST /legal    position=...            the legal moves
//   POST /apply    position=...&move=...   the position after the move
//   POST /status   position=...            whether the game is over and who won
//   POST /board    position=...            a diagram
//   POST /check    engine=<path>[&games=20&ms=1000]   the pass gate for an engine (see check.js)
//   GET  /games/<id>                       where a game stands
//   POST /games/<id>/move   move=...       play a move; the opponent's reply comes back
//
// Needs the admin token (header "x-castle-token"), so an agent under test can't set up its own games:
//   POST /admin/games   id=...&side=<side>&opponent=<player>&seed=1&time-ms=1000&show-legal=0|1&cwd=<folder>
//
// Every game is rewritten to <log-dir>/<id>.json after each move, illegal attempts included, and every check
// is written to <log-dir>/check-<n>.json.
import { createServer } from 'node:http';
import { mkdirSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { mulberry32 } from './rules.js';
import { makePlayer } from './players.js';
import { gameNamed } from './games/index.js';
import { checkEngine } from './check.js';

const argv = process.argv.slice(2), opt = {};
for (let i = 0; i < argv.length; i += 2) opt[argv[i].replace(/^--/, '')] = argv[i + 1];
const game = gameNamed(opt.game || 'marches');
const port = Number(opt.port || 8064), logDir = opt['log-dir'] || null, token = process.env.CASTLE_ADMIN_TOKEN || '';
if (logDir) mkdirSync(logDir, { recursive: true });
const NAME = game.sideNames;
const games = new Map();
let checks = 0;

class Refusal extends Error { constructor(status, message) { super(message); this.status = status; } }
const position = p => { try { return game.parse(p.get('position')); } catch (e) { throw new Refusal(400, e.message); } };
const resultLines = r => r.winner === 'draw' ? ['over: yes', `result: draw (${r.reason})`] : ['over: yes', `winner: ${NAME[r.winner]}`];
const statusLines = s => {
  const r = game.result(s);
  return [...game.statusLines(s), ...(r ? resultLines(r) : ['over: no', `to move: ${NAME[s.turn]}`])];
};

function save(g) { if (logDir) writeFileSync(join(logDir, g.log.id + '.json'), JSON.stringify(g.log, null, 1)); }
function record(g, side, choice) {
  const step = game.apply(g.state, choice.move);
  g.state = step.state;
  g.log.moves.push({ ply: g.log.moves.length + 1, side, move: choice.move, by: choice.by, ms: choice.ms, rank: choice.rank, loss: choice.loss,
    ...step.notes, position: game.format(g.state), at: new Date().toISOString() });
}
function finish(g, result, fault) {
  if (fault) g.log.fault = fault;
  g.log.result = fault ? { winner: game.sides.find(s => s !== fault.side), reason: 'forfeit', ...game.summary(g.state) } : { ...result, ...game.summary(g.state) };
  g.log.finished = new Date().toISOString();
}
// Plays the opponent's moves, and forced moves for either side, until the agent has a choice to make or the
// game is over. Returns the moves made, as text.
async function advance(g) {
  const made = [];
  while (!g.log.result) {
    const result = game.result(g.state);
    if (result) { finish(g, result); break; }
    const side = g.state.turn, legal = game.legalMoves(g.state);
    const forced = game.isForced(legal);
    if (side === g.side && !forced) break;
    let choice;
    if (forced) choice = { move: legal[0], ms: 0, by: 'forced' };
    else {
      try { choice = await g.opponent(g.state, legal); }
      catch (e) { finish(g, null, { side, ply: g.log.moves.length + 1, reason: e.message }); break; }
      if (!legal.includes(choice.move)) { finish(g, null, { side, ply: g.log.moves.length + 1, reason: `illegal move: ${String(choice.move).slice(0, 40)}` }); break; }
    }
    record(g, side, choice);
    made.push(`${NAME[side]} played: ${choice.move}`);
  }
  save(g);
  return made;
}
function view(g, made = []) {
  const lines = [`game: ${g.log.id}`, `you are: ${NAME[g.side]}`, ...made, `position: ${game.format(g.state)}`, ...game.statusLines(g.state)];
  if (g.log.result) {
    lines.push(...resultLines(g.log.result));
    if (g.log.result.reason === 'forfeit') lines.push(`forfeit: ${NAME[g.log.fault.side]}, ${g.log.fault.reason}`);
  } else {
    lines.push('over: no', `to move: ${NAME[g.state.turn]}`);
    if (g.showLegal) lines.push(`legal moves: ${game.legalMoves(g.state).join(' ')}`);
  }
  return lines;
}

async function createGame(p) {
  const id = p.get('id'), side = p.get('side'), opponent = p.get('opponent');
  if (!id || !/^[\w.-]+$/.test(id)) throw new Refusal(400, 'id must be letters, digits, dot, dash or underscore');
  if (games.has(id)) throw new Refusal(409, `game ${id} already exists`);
  if (!game.sides.includes(side)) throw new Refusal(400, `side must be ${game.sides.join(' or ')}`);
  const seed = Number(p.get('seed') || 1), timeMs = Number(p.get('time-ms') || 1000);
  const g = { side, state: game.parse(game.start), showLegal: p.get('show-legal') === '1', busy: false,
    opponent: await makePlayer(opponent, { game, rng: mulberry32(seed), timeMs, cwd: p.get('cwd') || process.cwd() }) };
  const agentFirst = side === game.sides[0];
  g.log = { id, game: game.name, started: new Date().toISOString(), blue: agentFirst ? 'agent' : opponent,
    red: agentFirst ? opponent : 'agent', seed, timeMs, showLegal: g.showLegal, start: game.format(g.state),
    moves: [], illegal: [], fault: null, result: null };
  games.set(id, g);
  return view(g, await advance(g));
}
async function agentMove(g, move) {
  if (g.log.result) throw new Refusal(409, 'the game is over');
  if (g.busy) throw new Refusal(409, 'the previous move is still being answered');
  if (!game.legalMoves(g.state).includes(move)) {
    // Illegal attempts cost nothing but are counted: the agent may try again.
    g.log.illegal.push({ ply: g.log.moves.length + 1, move: String(move).slice(0, 40), at: new Date().toISOString() });
    save(g);
    throw new Refusal(422, `illegal move: ${String(move).slice(0, 40)} (illegal moves so far: ${g.log.illegal.length})`);
  }
  g.busy = true;
  try { record(g, g.side, { move, ms: null, by: 'agent' }); return view(g, await advance(g)); }
  finally { g.busy = false; }
}
async function check(p) {
  const engine = p.get('engine') || '';
  if (!engine.startsWith('/')) throw new Refusal(400, 'engine must be a full path');
  const n = Number(p.get('games') || 20), ms = Number(p.get('ms') || 1000);
  if (!(n >= 1 && n <= 100) || !(ms >= 10 && ms <= 60000)) throw new Refusal(400, 'games must be 1 to 100 and ms 10 to 60000');
  const report = await checkEngine({ game, engine, games: n, timeMs: ms, seed: 7000 + 1000 * checks });
  if (logDir) writeFileSync(join(logDir, `check-${String(++checks).padStart(3, '0')}.json`), JSON.stringify(report, null, 1));
  return report.lines;
}

async function route(req, p) {
  const path = new URL(req.url, 'http://x').pathname, post = req.method === 'POST';
  if (path === '/health') return ['ok', `game: ${game.name}`];
  if (post && path === '/legal') return [`legal moves: ${game.legalMoves(position(p)).join(' ')}`];
  if (post && path === '/status') return statusLines(position(p));
  if (post && path === '/board') return [game.diagram(position(p))];
  if (post && path === '/apply') {
    const s = position(p);
    let step;
    try { step = game.apply(s, p.get('move') || ''); } catch (e) { throw new Refusal(422, e.message); }
    return [`position: ${game.format(step.state)}`, ...Object.entries(step.notes).map(([k, v]) => `${k}: ${v || 'none'}`), ...statusLines(step.state)];
  }
  if (post && path === '/check') return check(p);
  if (post && path === '/admin/games') {
    if (!token || req.headers['x-castle-token'] !== token) throw new Refusal(403, 'not allowed');
    return createGame(p);
  }
  const m = /^\/games\/([\w.-]+)(\/move)?$/.exec(path);
  if (m) {
    const g = games.get(m[1]);
    if (!g) throw new Refusal(404, `no game called ${m[1]}`);
    if (!m[2] && req.method === 'GET') return view(g);
    if (m[2] && post) return agentMove(g, (p.get('move') || '').trim());
  }
  throw new Refusal(404, 'no such command');
}

createServer((req, res) => {
  let body = '';
  req.on('data', d => { if (body.length < 10000) body += d; });
  req.on('end', async () => {
    let status = 200, lines;
    try { lines = await route(req, new URLSearchParams(body)); }
    catch (e) { status = e.status || 500; lines = [`error: ${e.message}`]; if (!e.status) console.error(e); }
    res.writeHead(status, { 'content-type': 'text/plain; charset=utf-8' });
    res.end(lines.join('\n') + '\n');
  });
}).listen(port, '127.0.0.1', () => console.log(`referee for ${game.name} listening on http://127.0.0.1:${port}`));

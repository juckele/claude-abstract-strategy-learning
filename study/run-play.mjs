#!/usr/bin/env node
// Runs one measured game of direct play: a model plays a whole game in a single conversation, one move a
// message, with no tools, against a player the referee runs. Files the game, every call and the transcript
// under runs/<id>/.
//
//   node study/run-play.mjs --game marches|chess|tidecourt --model opus|sonnet|haiku --id <run-id>
//                           --opponent <player> --side first|second --view position|move [--list]
//                           [--budget 5] [--seed 1] [--time-ms 1000] [--opening-plies 0] [--effort L]
//                           [--max-illegal-row 10] [--allow-dirty]
//
// --view and --list choose the arm (see direct-play/prompt.mjs): whether each turn shows the new position or
// only the other player's move, and whether the legal moves are listed. --opponent is a player from
// referee/players.js, such as mix:50:cmd:build/pilot-opus-marches-1/engine or random.
//
// The conversation is one headless Claude Code session: the first message starts it and every later message
// resumes it. An answer that isn't a legal move is counted and asked again; it never loses the game. A game
// stops unfinished, with no winner, if the budget runs out, if a call fails, or if --max-illegal-row answers
// in a row for one position are not legal.
//
// --model test:<n> is a stand-in for trying the harness: it calls no model, answers with a random legal move,
// and makes every n-th answer an illegal one. Such a run is filed as a trial.
import { spawn } from 'node:child_process';
import { createHash, randomUUID } from 'node:crypto';
import { mkdirSync, writeFileSync, existsSync, cpSync } from 'node:fs';
import { join } from 'node:path';
import { readTranscript } from './audit.mjs';
import { root, git, isDirty, runsFolder, filedFolder, sessionEnv, SESSION_FLAGS, findTranscript, transcriptCost, effortsIn, redactTree } from './common.mjs';
import { firstMessage, turnMessage, illegalMessage, readMove, VIEWS } from './direct-play/prompt.mjs';
import { playGame } from '../referee/match.js';
import { makePlayer } from '../referee/players.js';
import { gameNamed } from '../referee/games/index.js';
import { mulberry32 } from '../referee/rules.js';

const arg = {};
for (let i = 2; i < process.argv.length; i++) { const k = process.argv[i].replace(/^--/, ''); if (k === 'allow-dirty' || k === 'list') arg[k] = true; else arg[k] = process.argv[++i]; }
const { model, id, opponent, view } = arg, list = !!arg.list;
const budget = Number(arg.budget || 5), seed = Number(arg.seed || 1), timeMs = Number(arg['time-ms'] || 1000);
const openingPlies = Number(arg['opening-plies'] || 0), maxIllegalRow = Number(arg['max-illegal-row'] || 10);
if (!['marches', 'chess', 'tidecourt'].includes(arg.game) || !model || !/^[\w.-]+$/.test(id || '') || !opponent
  || !['first', 'second'].includes(arg.side) || !VIEWS.includes(view)) {
  console.error('usage: node study/run-play.mjs --game G --model M --id <run-id> --opponent <player> --side first|second --view position|move [--list] [--budget 5] [--seed 1]');
  process.exit(2);
}
const game = gameNamed(arg.game), side = game.sides[arg.side === 'first' ? 0 : 1];
const trial = /^test:\d+$/.test(model) ? Number(model.slice(5)) : 0;
const dirty = isDirty();
if (dirty && !arg['allow-dirty'] && !trial) { console.error('the repo has uncommitted changes; commit first, or pass --allow-dirty for a trial'); process.exit(2); }

// The session's folder is empty and stays empty: the model has no tools, so it can read and write nothing.
const work = join(runsFolder(), id, 'work'), out = join(filedFolder(), id);
for (const d of [work, out]) if (existsSync(d)) { console.error(`${d} already exists; a run id is used once`); process.exit(2); }
mkdirSync(work, { recursive: true });

const session = randomUUID(), started = new Date();
const calls = [];          // one entry for every message sent to the model
let spent = 0;             // the session's cost so far, as the session reports it

// One message to the model and its reply. A resumed session reports its cost so far, so this call's cost is
// the difference. --max-budget-usd is given the whole game's budget for the same reason.
function askModel(text) {
  return new Promise((resolve, reject) => {
    const t0 = performance.now();
    const cli = spawn('claude', [...SESSION_FLAGS, '--model', model, ...(calls.length ? ['--resume', session] : ['--session-id', session]),
      '--tools', '', ...(arg.effort ? ['--effort', arg.effort] : []), '--max-budget-usd', String(budget), '--output-format', 'json'],
      { cwd: work, env: sessionEnv(), stdio: ['pipe', 'pipe', 'pipe'] });
    let stdout = '', stderr = '';
    cli.stdout.on('data', d => { stdout += d; });
    cli.stderr.on('data', d => { if (stderr.length < 2000) stderr += d; });
    cli.on('error', reject);
    cli.on('close', code => {
      let r; try { r = JSON.parse(stdout); } catch { return reject(new Error(`the model call printed no result (exit ${code}) ${stderr.trim().slice(0, 300)}`)); }
      const total = r.total_cost_usd ?? spent, cost = total - spent;
      spent = total;
      if (r.is_error || typeof r.result !== 'string') return reject(new Error(`the model call failed: ${r.subtype || r.terminal_reason || 'no reply'}`));
      resolve({ reply: r.result, costUsd: +cost.toFixed(6), ms: Math.round(performance.now() - t0), usage: r.usage, stopped: r.terminal_reason ?? r.subtype ?? null });
    });
    cli.stdin.end(text);
  });
}
// The stand-in for trials of the harness.
const trialRng = mulberry32(seed + 99);
let trialAnswers = 0;
async function askStandIn(text, legal) {
  const bad = ++trialAnswers % trial === 0;
  return { reply: bad ? 'I will try something odd.\n\nmove: zz' : `Thinking.\n\n**move: \`${legal[Math.floor(trialRng() * legal.length)]}\`**`, costUsd: 0, ms: 0, usage: null, stopped: null };
}

const stop = text => Object.assign(new Error(text), { stop: true });
const moves = [];          // every move of the game so far, from the referee's log
let firstText = null;
async function modelPlayer(state, legal) {
  const ply = moves.length + 1, first = calls.length === 0;
  let kind = first ? 'first' : 'turn', illegalHere = 0, ms = 0;
  let text = first ? firstMessage({ game, state, view, list, movesSoFar: moves.map(m => m.move) })
    : turnMessage({ game, state, view, list, opponentMove: moves.at(-1).move });
  if (first) firstText = text;
  for (;;) {
    if (spent >= budget) throw stop(`the budget of $${budget} was used up`);
    let r;
    try { r = trial ? await askStandIn(text, legal) : await askModel(text); } catch (e) { throw stop(e.message); }
    const answer = readMove(r.reply), ok = answer !== null && legal.includes(answer);
    calls.push({ call: calls.length + 1, ply, kind, answer, legal: ok, costUsd: r.costUsd, ms: r.ms,
      inputTokens: r.usage ? r.usage.input_tokens + (r.usage.cache_read_input_tokens || 0) + (r.usage.cache_creation_input_tokens || 0) : null,
      outputTokens: r.usage?.output_tokens ?? null, thinkingTokens: r.usage?.output_tokens_details?.thinking_tokens ?? null, messageWords: text.split(/\s+/).length });
    ms += r.ms;
    if (ok) return { move: answer, ms, by: 'model', illegal: illegalHere || undefined };
    if (++illegalHere >= maxIllegalRow) throw stop(`${illegalHere} answers in a row for one position were not legal`);
    kind = 'illegal';
    text = illegalMessage({ game, state, view, list, answer });
  }
}

console.log(`run ${id}: ${model} plays ${game.name} as ${game.sideNames[side]} against ${opponent}, view ${view}${list ? ', legal moves listed' : ''}, cap $${budget}, session ${session}`);
const other = game.sides.find(s => s !== side);
const opponentPlayer = await makePlayer(opponent, { game, rng: mulberry32(seed), timeMs, cwd: root });
const log = await playGame({ game, blue: side === game.sides[0] ? `model:${model}` : opponent, red: side === game.sides[0] ? opponent : `model:${model}`,
  seed, timeMs, id, openingPlies, players: { [side]: modelPlayer, [other]: opponentPlayer },
  onMove: m => { moves.push(m); if (m.side === side && m.by === 'model') process.stdout.write(`  ply ${m.ply}: ${m.move}${m.illegal ? ` (after ${m.illegal} illegal)` : ''}  $${spent.toFixed(3)}\n`); } });
const finished = new Date();

const transcriptFile = trial ? null : findTranscript(session);
const entries = transcriptFile ? readTranscript(transcriptFile) : [];
const fromTranscript = transcriptCost(entries);
// The model has no tools. Any tool use in the transcript means the session was not what it should have been.
const toolUses = entries.flatMap(e => Array.isArray(e.message?.content) ? e.message.content.filter(c => c.type === 'tool_use').map(c => ({ tool: c.name, text: JSON.stringify(c.input).slice(0, 500) })) : []);

const w = log.result.winner, modelMoves = log.moves.filter(m => m.side === side && m.by === 'model').length;
const illegal = calls.filter(c => !c.legal), sc = log.result.scores;
const run = {
  id, kind: 'direct-play', trial: !!trial, game: game.name, model, side, sideName: game.sideNames[side], opponent, view, list,
  seed, timeMs, openingPlies, budgetUsd: budget, commit: git('rev-parse', 'HEAD'), dirty,
  firstMessageSha256: firstText ? createHash('sha256').update(firstText).digest('hex') : null,
  started: started.toISOString(), finished: finished.toISOString(), minutes: +((finished - started) / 60000).toFixed(1), session,
  outcome: w === null ? 'unfinished' : w === 'draw' ? 'draw' : w === side ? 'win' : 'loss',
  result: log.result, stopped: log.stopped?.reason ?? null, plies: log.moves.length,
  // For Marches: the model's total minus the opponent's.
  margin: sc ? (side === 'B' ? sc.B - sc.R : sc.R - sc.B) : undefined,
  modelMoves, calls: calls.length, illegalAnswers: illegal.length, repliesWithNoMoveLine: illegal.filter(c => c.answer === null).length,
  movesWithAnIllegalAnswer: new Set(illegal.map(c => c.ply)).size,
  costUsd: +spent.toFixed(6), costFromTranscriptUsd: fromTranscript.costUsd, costPerMoveUsd: modelMoves ? +(spent / modelMoves).toFixed(6) : null,
  apiCalls: fromTranscript.apiCalls, effort: transcriptFile ? effortsIn(transcriptFile) : null,
  audit: { flagged: toolUses.length, status: toolUses.length ? 'needs review' : 'clean' },
  // false: reviewed and sound. A text: thrown out, and why. null: not reviewed yet.
  void: toolUses.length ? null : false,
};

mkdirSync(out, { recursive: true });
writeFileSync(join(out, 'run.json'), JSON.stringify(run, null, 1));
writeFileSync(join(out, 'game.json'), JSON.stringify(log, null, 1));
writeFileSync(join(out, 'calls.json'), JSON.stringify(calls, null, 1));
writeFileSync(join(out, 'audit.json'), JSON.stringify(toolUses, null, 1));
if (firstText) writeFileSync(join(out, 'first-message.md'), firstText);
if (transcriptFile) cpSync(transcriptFile, join(out, 'transcript.jsonl'));
run.redacted = redactTree(out);
writeFileSync(join(out, 'run.json'), JSON.stringify(run, null, 1));

console.log(`${run.outcome}${run.stopped ? ` (${run.stopped})` : ` (${log.result.reason})`}${run.margin === undefined ? '' : `, margin ${run.margin}`}, ${log.moves.length} plies, ${modelMoves} model moves, ` +
  `${run.illegalAnswers} illegal answer(s) on ${run.movesWithAnIllegalAnswer} move(s)`);
console.log(`cost $${run.costUsd} (transcript $${run.costFromTranscriptUsd}), $${run.costPerMoveUsd} a move, ${run.minutes} min, audit: ${run.audit.status}`);
console.log(`filed under ${out}`);

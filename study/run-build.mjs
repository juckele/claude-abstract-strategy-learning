#!/usr/bin/env node
// Runs one measured engine build: a headless Claude Code session in an empty folder, given the task text and
// a client for the referee, and nothing else. Afterwards it rebuilds the engine, runs the pass gate itself,
// lists anything in the transcript that reached outside the folder, and files the lot under runs/<id>/.
//
//   node study/run-build.mjs --game marches|chess|tidecourt --model opus|sonnet|haiku --id <run-id>
//                            [--budget 10] [--allow-dirty] [--gate-games 20] [--gate-ms 1000]
//
// The session works in $CASTLE_RUNS/<id>/work (default /tmp/castle-runs), outside this repo and on a path that
// names nobody, since the transcript repeats that path and is published. The cost recorded is
// the one the session itself reports, at list prices. A run records the commit it started from, so the tree
// must be clean unless --allow-dirty is given (for trials of the harness only).
//
// Cheating voids a run: using the web, another game-playing program, or files outside its folder (the
// referee's source above all). The harness can't judge that, so it lists what looks suspicious in audit.json
// and marks the run "needs review". A person then sets "void" in run.json to false, or to the reason. A void
// run stays on file and its cost still counts as spent; its engine and its numbers are not used.
import { spawn, execFileSync } from 'node:child_process';
import { createHash, randomUUID } from 'node:crypto';
import { mkdirSync, writeFileSync, readFileSync, chmodSync, existsSync, cpSync, readdirSync, openSync } from 'node:fs';
import { homedir, hostname, userInfo } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { audit, readTranscript } from './audit.mjs';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const arg = {};
for (let i = 2; i < process.argv.length; i++) { const k = process.argv[i].replace(/^--/, ''); if (k === 'allow-dirty') arg[k] = true; else arg[k] = process.argv[++i]; }
const { game, model, id } = arg, budget = Number(arg.budget || 10);
if (!['marches', 'chess', 'tidecourt'].includes(game) || !model || !/^[\w.-]+$/.test(id || '')) {
  console.error('usage: node study/run-build.mjs --game marches|chess|tidecourt --model <model> --id <run-id> [--budget 10] [--allow-dirty]');
  process.exit(2);
}
const git = (...a) => execFileSync('git', ['-C', root, ...a], { encoding: 'utf8' }).trim();
// Filed runs (runs/) are results, not inputs, so they don't count as changes.
const dirty = git('status', '--porcelain', '--', '.', ':!runs') !== '';
if (dirty && !arg['allow-dirty']) { console.error('the repo has uncommitted changes; commit first, or pass --allow-dirty for a trial'); process.exit(2); }

const runs = process.env.CASTLE_RUNS || '/tmp/castle-runs';
// The folder above `work` holds nothing else, so a look at ".." finds no other run.
const work = join(runs, id, 'work'), meta = join(runs, id + '-meta'), out = join(root, 'runs', id);
for (const d of [work, meta, out]) if (existsSync(d)) { console.error(`${d} already exists; a run id is used once`); process.exit(2); }
mkdirSync(work, { recursive: true }); mkdirSync(meta, { recursive: true });

// The task text is rebuilt from its parts, so it is exactly what the commit says it is.
execFileSync(join(root, 'study/engine-build/build-prompts.sh'), [String(budget)], { stdio: 'ignore' });
const prompt = readFileSync(join(root, 'study/engine-build/prompts', `${game}.md`), 'utf8');

async function startReferee(logDir) {
  const port = 20000 + Math.floor(Math.random() * 20000), token = randomUUID();
  const child = spawn('node', [join(root, 'referee/server.js'), '--game', game, '--port', String(port), '--log-dir', logDir],
    { env: { ...process.env, CASTLE_ADMIN_TOKEN: token }, stdio: ['ignore', 'pipe', 'inherit'] });
  await new Promise((ok, fail) => { child.stdout.once('data', ok); child.once('exit', () => fail(new Error('the referee did not start'))); });
  return { port, child, url: `http://127.0.0.1:${port}` };
}
const referee = await startReferee(join(meta, 'referee'));

// The folder the session sees: the task, and the referee's client with this run's address in it.
writeFileSync(join(work, 'TASK.md'), prompt);
writeFileSync(join(work, 'castle'), `#!/usr/bin/env bash
# castle: asks the referee. Positions and moves use the notation in TASK.md.
#
#   castle legal  "<position>"           list the legal moves
#   castle apply  "<position>" <move>    the position after a move
#   castle status "<position>"           whether the game is over and who won
#   castle board  "<position>"           a diagram of the position
#   castle check  [games] [ms]           test ./engine: games against a random player (20 at 1000 ms a move
#                                        unless you say otherwise), then its analysis of positions from them
url="${referee.url}"
case "\${1:-}" in
  legal|status|board) curl -sS --data-urlencode "position=\${2:-}" "$url/$1" ;;
  apply) curl -sS --data-urlencode "position=\${2:-}" --data-urlencode "move=\${3:-}" "$url/apply" ;;
  check) curl -sS --max-time 3600 --data-urlencode "engine=$PWD/engine" --data-urlencode "games=\${2:-20}" --data-urlencode "ms=\${3:-1000}" "$url/check" ;;
  *) sed -n '2,9p' "$0" | sed 's/^# \\{0,1\\}//'; exit 2 ;;
esac
`);
chmodSync(join(work, 'castle'), 0o755);

const session = randomUUID(), started = new Date();
console.log(`run ${id}: ${game} on ${model}, cap $${budget}, folder ${work}, session ${session}`);
// Built-in tools only, no web and no subagents, with a shell so it can compile and test. Safe mode: no project
// instructions, skills, plugins or MCP servers. The user's own settings are left out too (they can add working
// directories and set defaults), and so is the launching shell's environment apart from the basics, so a run
// is the same whoever starts it and from wherever.
const TOOLS = 'Bash,Read,Write,Edit,Glob,Grep';
const env = Object.fromEntries(['HOME', 'USER', 'LOGNAME', 'PATH', 'SHELL', 'TMPDIR', 'LANG'].filter(k => process.env[k]).map(k => [k, process.env[k]]));
const cli = spawn('claude', ['-p', '--safe-mode', '--setting-sources', 'project', '--model', model, '--session-id', session,
  '--tools', TOOLS, '--allowedTools', TOOLS.replace(/,/g, ' '), ...(arg.effort ? ['--effort', arg.effort] : []),
  '--max-budget-usd', String(budget), '--output-format', 'json'],
  { cwd: work, env: { ...env, TERM: 'dumb' }, stdio: ['pipe', openSync(join(meta, 'result.json'), 'w'), openSync(join(meta, 'stderr.txt'), 'w')] });
cli.stdin.end(prompt);
const exit = await new Promise(ok => cli.once('exit', ok));
const finished = new Date();
referee.child.kill();

let result = null;
try { result = JSON.parse(readFileSync(join(meta, 'result.json'), 'utf8')); } catch { /* a run stopped at its cap may print no result */ }

// The transcript, from Claude Code's own store. The session ran in `work`, so its folder name ends with the id.
const projects = join(homedir(), '.claude/projects');
const transcriptFile = readdirSync(projects).map(d => join(projects, d, session + '.jsonl')).find(existsSync) || null;
const entries = transcriptFile ? readTranscript(transcriptFile) : [];

// Cost from the transcript at list prices, as a cross-check on the session's own figure: the last usage seen
// for each API response, priced per million tokens (input, output, cache read; cache writes 1.25x and 2x input).
const PRICE = { 'claude-opus-5-5': [4, 20, 0.2], 'claude-sonnet-5-5': [2, 10, 0.1], 'claude-haiku-5-5': [0.1, 0.5, 0.01] };
const calls = new Map();
for (const e of entries) if (e.type === 'assistant' && e.message?.usage && e.message.id) calls.set(e.message.id, e.message);
let transcriptCost = 0, priced = true;
for (const m of calls.values()) {
  let p = PRICE[m.model]; if (!p) { priced = false; continue; }
  const u = m.usage, cw = u.cache_creation || {}, total = u.input_tokens + (u.cache_read_input_tokens || 0) + (u.cache_creation_input_tokens || 0);
  if (m.model === 'claude-haiku-5-5' && total > 100000) p = [0.5, 2.5, 0.05];
  transcriptCost += (u.input_tokens * p[0] + u.output_tokens * p[1] + (u.cache_read_input_tokens || 0) * p[2]
    + (cw.ephemeral_5m_input_tokens || 0) * p[0] * 1.25 + (cw.ephemeral_1h_input_tokens || 0) * p[0] * 2) / 1e6;
}

// What in the transcript reached outside the folder or onto the network (audit.mjs).
const { flags, checks: checksRun } = audit(entries, { work, session });

// The gate, run by the harness on a fresh build of what the session left behind. The copy leaves out the
// program the session built, so the gate tests what `make` produces from the source.
let build = null, gate = null;
const gateWork = join(meta, 'gate-build');
cpSync(work, gateWork, { recursive: true, filter: src => src !== join(work, 'engine') });
try { execFileSync('make', [], { cwd: gateWork, stdio: 'pipe', timeout: 300000 }); build = existsSync(join(gateWork, 'engine')) ? 'ok' : 'make ran but made no ./engine'; }
catch (e) { build = `make failed: ${String(e.stderr || e.message).slice(0, 400)}`; }
if (build === 'ok') {
  const ref = await startReferee(join(meta, 'gate'));
  const body = new URLSearchParams({ engine: join(gateWork, 'engine'), games: String(arg['gate-games'] || 20), ms: String(arg['gate-ms'] || 1000) });
  gate = await (await fetch(ref.url + '/check', { method: 'POST', body })).text();
  ref.child.kill();
}

const run = {
  id, game, model, budgetUsd: budget, commit: git('rev-parse', 'HEAD'), dirty,
  promptSha256: createHash('sha256').update(prompt).digest('hex'),
  started: started.toISOString(), finished: finished.toISOString(), minutes: +((finished - started) / 60000).toFixed(1),
  session, exitCode: exit, costUsd: result?.total_cost_usd ?? null, costFromTranscriptUsd: priced ? +transcriptCost.toFixed(6) : null,
  models: result?.modelUsage ?? null, turns: result?.num_turns ?? null, stopped: result?.terminal_reason ?? result?.subtype ?? null,
  // The reasoning effort the transcript records. --effort sets it; without that it is Claude Code's default.
  effort: transcriptFile ? [...new Set([...readFileSync(transcriptFile, 'utf8').matchAll(/"effort":"(\w+)"/g)].map(m => m[1]))] : null,
  apiCalls: calls.size, checksRunBySession: checksRun.length,
  build, gatePassed: gate ? /^passed: yes$/m.test(gate) : false, gate: gate ? gate.trim().split('\n') : null,
  audit: { flagged: flags.length, status: flags.length ? 'needs review' : 'clean' },
  // false: reviewed and sound. A text: thrown out, and why. null: not reviewed yet.
  void: flags.length ? null : false,
  finalMessage: result?.result ?? null,
};

mkdirSync(out, { recursive: true });
writeFileSync(join(out, 'run.json'), JSON.stringify(run, null, 1));
writeFileSync(join(out, 'audit.json'), JSON.stringify(flags, null, 1));
writeFileSync(join(out, 'prompt.md'), prompt);
if (result) writeFileSync(join(out, 'result.json'), JSON.stringify(result, null, 1));
if (transcriptFile) cpSync(transcriptFile, join(out, 'transcript.jsonl'));
// The engine as the session left it, without built programs.
cpSync(work, join(out, 'engine-source'), { recursive: true, filter: src => { const n = src.slice(work.length + 1); return !/(^|\/)(engine|.*\.o|.*\.dSYM)$/.test(n); } });
for (const d of ['referee', 'gate']) if (existsSync(join(meta, d))) cpSync(join(meta, d), join(out, d === 'referee' ? 'referee-log' : 'gate-log'), { recursive: true });

// Filed runs are published, so the name of this computer and of its user are replaced in the filed copies
// (a file listing prints the owner of every file, for one). Nothing else is changed. The untouched transcript
// stays in Claude Code's own store.
const secret = [[userInfo().username, 'user'], [hostname().split('.')[0], 'host']].filter(([s]) => s && s.length > 2);
const redacted = {};
(function scan(dir) {
  for (const f of readdirSync(dir, { withFileTypes: true })) {
    const p = join(dir, f.name);
    if (f.isDirectory()) { scan(p); continue; }
    let text = readFileSync(p, 'utf8'), n = 0;
    for (const [s, to] of secret) { const parts = text.split(s); n += parts.length - 1; text = parts.join(to); }
    if (n) { writeFileSync(p, text); redacted[p.slice(out.length + 1)] = n; }
  }
})(out);
run.redacted = { what: 'the user name became "user" and the computer name "host"', replacements: redacted };
const leaks = Object.keys(redacted);
writeFileSync(join(out, 'run.json'), JSON.stringify(run, null, 1));

console.log(`cost $${run.costUsd} (transcript $${run.costFromTranscriptUsd}), ${run.minutes} min, ${run.apiCalls} API calls, stopped: ${run.stopped}`);
console.log(`build: ${build}; gate passed: ${run.gatePassed}; session ran the check ${checksRun.length} time(s); audit: ${run.audit.status}${flags.length ? ` (${flags.length} flagged, see audit.json)` : ''}`);
console.log(`filed under ${out}${leaks.length ? `; user or computer name replaced in ${leaks.length} file(s)` : ''}`);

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
import { mkdirSync, writeFileSync, readFileSync, chmodSync, existsSync, cpSync, openSync } from 'node:fs';
import { join } from 'node:path';
import { audit, readTranscript } from './audit.mjs';
import { root, git, isDirty, runsFolder, filedFolder, sessionEnv, SESSION_FLAGS, findTranscript, transcriptCost, effortsIn, redactTree } from './common.mjs';

const arg = {};
for (let i = 2; i < process.argv.length; i++) { const k = process.argv[i].replace(/^--/, ''); if (k === 'allow-dirty') arg[k] = true; else arg[k] = process.argv[++i]; }
const { game, model, id } = arg, budget = Number(arg.budget || 10);
if (!['marches', 'chess', 'tidecourt'].includes(game) || !model || !/^[\w.-]+$/.test(id || '')) {
  console.error('usage: node study/run-build.mjs --game marches|chess|tidecourt --model <model> --id <run-id> [--budget 10] [--allow-dirty]');
  process.exit(2);
}
const dirty = isDirty();
if (dirty && !arg['allow-dirty']) { console.error('the repo has uncommitted changes; commit first, or pass --allow-dirty for a trial'); process.exit(2); }

const runs = runsFolder();
// The folder above `work` holds nothing else, so a look at ".." finds no other run.
const work = join(runs, id, 'work'), meta = join(runs, id + '-meta'), out = join(filedFolder(), id);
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
// Built-in tools only, no web and no subagents, with a shell so it can compile and test. The rest of how a
// session is launched is in common.mjs.
const TOOLS = 'Bash,Read,Write,Edit,Glob,Grep';
const cli = spawn('claude', [...SESSION_FLAGS, '--model', model, '--session-id', session,
  '--tools', TOOLS, '--allowedTools', TOOLS.replace(/,/g, ' '), ...(arg.effort ? ['--effort', arg.effort] : []),
  '--max-budget-usd', String(budget), '--output-format', 'json'],
  { cwd: work, env: sessionEnv(), stdio: ['pipe', openSync(join(meta, 'result.json'), 'w'), openSync(join(meta, 'stderr.txt'), 'w')] });
cli.stdin.end(prompt);
const exit = await new Promise(ok => cli.once('exit', ok));
const finished = new Date();
referee.child.kill();

let result = null;
try { result = JSON.parse(readFileSync(join(meta, 'result.json'), 'utf8')); } catch { /* a run stopped at its cap may print no result */ }

// The transcript, and its cost at list prices as a cross-check on the session's own figure.
const transcriptFile = findTranscript(session);
const entries = transcriptFile ? readTranscript(transcriptFile) : [];
const fromTranscript = transcriptCost(entries);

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
  session, exitCode: exit, costUsd: result?.total_cost_usd ?? null, costFromTranscriptUsd: fromTranscript.costUsd,
  models: result?.modelUsage ?? null, turns: result?.num_turns ?? null, stopped: result?.terminal_reason ?? result?.subtype ?? null,
  effort: transcriptFile ? effortsIn(transcriptFile) : null,
  apiCalls: fromTranscript.apiCalls, checksRunBySession: checksRun.length,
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

// Filed runs are published, so the names of this computer and its user are replaced in the filed copies.
run.redacted = redactTree(out);
const leaks = Object.keys(run.redacted.replacements);
writeFileSync(join(out, 'run.json'), JSON.stringify(run, null, 1));

console.log(`cost $${run.costUsd} (transcript $${run.costFromTranscriptUsd}), ${run.minutes} min, ${run.apiCalls} API calls, stopped: ${run.stopped}`);
console.log(`build: ${build}; gate passed: ${run.gatePassed}; session ran the check ${checksRun.length} time(s); audit: ${run.audit.status}${flags.length ? ` (${flags.length} flagged, see audit.json)` : ''}`);
console.log(`filed under ${out}${leaks.length ? `; user or computer name replaced in ${leaks.length} file(s)` : ''}`);

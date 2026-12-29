// SPDX-License-Identifier: GPL-3.0-or-later
// All the heavy work happens here, off the page's thread. Nothing in this file, or anywhere else, sends data out: the
// page's content security policy also forbids it.

import { BlobSource } from '../adapters/blob-source.ts';
import { MemorySink, PrivateStorageSink, SavedFileSink } from '../adapters/sinks.ts';
import { FolderTarget, ZipTarget } from '../adapters/targets.ts';
import type { ByteSource } from '../core/bytes.ts';
import { asFault, Fault } from '../core/errors.ts';
import { copyFromFolder, copyFromImage, readGameProgram } from '../core/game-copy.ts';
import { inspectNro } from '../core/nro.ts';
import { carryOut, type PackageTarget, type Progress } from '../core/packager.ts';
import { planFirstInstall, planUpdate, type GameCopy, type PackageTexts, type Plan } from '../core/plan.ts';
import { identify, type KnownRelease } from '../core/releases.ts';
import { applyChoices } from '../core/settings.ts';
import { regionNames } from '../core/xbe.ts';
import repo from '../repo-data.json';
import type { Destination, GameInput, GameReport, Reply, Request } from './protocol.ts';

const known: readonly KnownRelease[] = repo.releases;
const PROGRESS_EVERY_MS = 80;

let game: GameCopy | null = null;
let running: AbortController | null = null;

const reply = (message: Reply) => self.postMessage(message);

self.addEventListener('message', (event: MessageEvent<Request>) => {
  if (event.origin !== '') return; // the page that made this worker has no origin here; anything else is not ours
  handle(event.data).catch((error: unknown) => {
    const fault = asFault(error, event.data.type === 'pack' ? 'writeFailed' : 'readFailed');
    reply({ type: 'fault', code: fault.code, detail: fault.detail });
  });
});

async function handle(request: Request): Promise<void> {
  switch (request.type) {
    case 'inspect-game':
      return reply({ type: 'game', report: await inspectGame(request.input) });
    case 'inspect-program':
      return reply({ type: 'program', ...(await inspectNro(new BlobSource(request.file))) });
    case 'pack':
      return pack(request);
    case 'cancel':
      running?.abort();
  }
}

async function inspectGame(input: GameInput): Promise<GameReport> {
  game = null;
  const copy = await openCopy(input);
  const identity = await identify(await readGameProgram(copy), known);
  game = copy;
  return {
    verdict: identity.verdict,
    titleName: identity.facts.titleName,
    regions: regionNames(identity.facts.regionFlags),
    version: identity.facts.version,
    sha256: identity.sha256,
    files: copy.files.length,
    bytes: copy.files.reduce((sum, f) => sum + f.size, 0),
    marks: copy.files.flatMap((f) => (f.offset === null || f.size === 0 ? [] : [[f.offset, f.size] as const])),
    imageBytes: input.kind === 'image' ? input.file.size : 0,
  };
}

function openCopy(input: GameInput): GameCopy | Promise<GameCopy> {
  return input.kind === 'image'
    ? copyFromImage(input.file.name, new BlobSource(input.file))
    : copyFromFolder(input.files.map((f) => ({ path: f.path, source: new BlobSource(f.file) })));
}

async function pack(request: Extract<Request, { type: 'pack' }>): Promise<void> {
  const program = request.program ? new BlobSource(request.program) : null;
  const plan = planFor(request.scope, program, {
    settings: applyChoices(repo.settings, request.choices),
    install: request.installText,
    notices: repo.notices,
    license: repo.license,
  });
  const { target, result } = await openTarget(request.destination, plan);
  running = new AbortController();
  try {
    await carryOut(plan, target, throttled(), running.signal);
  } finally {
    running = null;
  }
  reply({ type: 'packed', download: await result() });
}

function planFor(scope: 'first-install' | 'update', program: ByteSource | null, texts: PackageTexts): Plan {
  if (scope === 'update') {
    if (!program) throw new Fault('notNro');
    return planUpdate(program, texts);
  }
  if (!game) throw new Fault('readFailed');
  return planFirstInstall(game, program, texts);
}

async function openTarget(
  destination: Destination,
  plan: Plan,
): Promise<{ target: PackageTarget; result: () => Promise<File | null> }> {
  switch (destination.kind) {
    case 'folder':
      return { target: new FolderTarget(destination.handle), result: async () => null };
    case 'saved-file':
      return { target: new ZipTarget(await SavedFileSink.open(destination.handle)), result: async () => null };
    case 'download':
      try {
        const { sink, handle } = await PrivateStorageSink.open(destination.name, plan.totalBytes);
        return { target: new ZipTarget(sink), result: () => handle.getFile() };
      } catch (error) {
        if (asFault(error).code === 'noRoom' || plan.totalBytes > MemorySink.limit) throw error;
        const sink = new MemorySink();
        return { target: new ZipTarget(sink), result: async () => sink.toFile(destination.name) };
      }
  }
}

function throttled(): (progress: Progress) => void {
  let last = 0;
  return (progress) => {
    const now = performance.now();
    if (now - last < PROGRESS_EVERY_MS && progress.doneBytes < progress.totalBytes) return;
    last = now;
    reply({ type: 'progress', progress });
  };
}

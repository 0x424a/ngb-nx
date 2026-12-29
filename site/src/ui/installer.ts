// SPDX-License-Identifier: GPL-3.0-or-later
// Joins the state machine, the views, the worker and the disc.

import type { Request, Reply } from '../app/protocol.ts';
import type { RuntimeTexts } from '../content/page.ts';
import { fill } from '../content/dictionary-fill.ts';
import { asFault } from '../core/errors.ts';
import type { Progress } from '../core/packager.ts';
import { DEFAULT_CHOICES, type Choices } from '../core/settings.ts';
import { askForCard, askForZip, canWriteToCard } from './destinations.ts';
import { fromDrop, fromFolderPicker, fromImagePicker } from './files.ts';
import { formatBytes, formatTime, TimeLeft } from './format.ts';
import type { DiscMap } from './disc-map.ts';
import { next, type Move, type Place, type State } from './state.ts';
import { view, ZIP_NAMES } from './views.ts';

export class Installer {
  readonly #stage: HTMLElement;
  readonly #disc: DiscMap;
  readonly #texts: RuntimeTexts;
  readonly #language: string;
  readonly #worker: Worker;
  #state: State = { at: 'idle' };
  #choices: Choices = DEFAULT_CHOICES;
  #program: File | null = null;
  #timeLeft = new TimeLeft();
  #downloadUrl: string | null = null;

  constructor(stage: HTMLElement, disc: DiscMap, texts: RuntimeTexts, language: string) {
    this.#stage = stage;
    this.#disc = disc;
    this.#texts = texts;
    this.#language = language;
    // Started now, not at the first click, so the page keeps working after the connection is cut.
    this.#worker = new Worker(new URL('../app/packer.worker.ts', import.meta.url), { type: 'module' });
  }

  start(): void {
    this.#worker.addEventListener('message', (e: MessageEvent<Reply>) => this.#onReply(e.data));
    this.#stage.addEventListener('click', (e) => this.#onClick(e));
    this.#stage.addEventListener('change', (e) => this.#onChange(e));
    window.addEventListener('beforeunload', (e) => {
      if (this.#state.at === 'packing') e.preventDefault();
    });
    this.#listenForDrops();
    this.#render(false);
  }

  #move(move: Move): void {
    const before = this.#state;
    this.#state = next(before, move, this.#program?.name);
    if (this.#state === before) return;
    if (this.#state.at === 'packing' && before.at === 'packing') return this.#showProgress(this.#state.progress);
    this.#render(true);
  }

  #render(focus: boolean): void {
    const state = this.#state;
    if (this.#downloadUrl && state.at !== 'done') {
      URL.revokeObjectURL(this.#downloadUrl);
      this.#downloadUrl = null;
    }
    if (state.at === 'done' && state.download) this.#downloadUrl ??= URL.createObjectURL(state.download);
    const wasOpen = this.#stage.querySelector<HTMLDetailsElement>('.settings')?.open ?? false;
    this.#stage.innerHTML = view(state, {
      texts: this.#texts, language: this.#language, choices: this.#choices, downloadUrl: this.#downloadUrl,
      can: { folders: 'webkitdirectory' in HTMLInputElement.prototype, card: canWriteToCard() },
    }).text;
    const settings = this.#stage.querySelector<HTMLDetailsElement>('.settings');
    if (settings) settings.open = wasOpen;
    this.#disc.show(state);
    if (focus) this.#stage.querySelector<HTMLElement>('[data-focus]')?.focus({ preventScroll: true });
    if (focus && this.#stage.getBoundingClientRect().top < 0) this.#stage.scrollIntoView({ block: 'center' });
    this.#stage.querySelector<HTMLAnchorElement>('[data-download]')?.click();
  }

  #showProgress(progress: Progress | null): void {
    if (!progress) return;
    const { pack } = this.#texts;
    const share = progress.totalBytes ? progress.doneBytes / progress.totalBytes : 1;
    const percent = Math.floor(share * 100);
    const set = (name: string, text: string) => {
      this.#stage.querySelector(`[data-live="${name}"]`)!.textContent = text;
    };
    this.#timeLeft.add(performance.now(), progress.doneBytes);
    const left = this.#timeLeft.seconds(progress.totalBytes);
    set('percent', `${percent} %`);
    set('amount', fill(pack.amount, { done: formatBytes(progress.doneBytes, this.#language), total: formatBytes(progress.totalBytes, this.#language) }));
    set('left', left === null ? '' : fill(pack.left, { time: formatTime(left, pack) }));
    set('file', progress.path.replace('switch/ngb-nx/', ''));
    const bar = this.#stage.querySelector<HTMLElement>('.bar')!;
    bar.setAttribute('aria-valuenow', String(percent));
    bar.style.setProperty('--done', String(share));
    this.#disc.progress(progress);
  }

  #onReply(reply: Reply): void {
    if (reply.type === 'fault' && this.#state.at !== 'packing') this.#program = null;
    this.#move({ do: 'reply', reply });
  }

  #onClick(event: Event): void {
    const act = (event.target as Element).closest<HTMLElement>('[data-act]')?.dataset['act'];
    switch (act) {
      case 'zip':
      case 'card':
        return void this.#pack(act);
      case 'stop':
        return this.#send({ type: 'cancel' });
      case 'drop-program':
        this.#program = null;
        return this.#move({ do: 'drop-program' });
      case 'reset':
      case 'update':
        this.#program = null;
        return this.#move({ do: act });
      case 'accept':
      case 'retry':
        return this.#move({ do: act });
    }
  }

  #onChange(event: Event): void {
    const target = event.target as HTMLInputElement | HTMLSelectElement;
    const choice = target.dataset['choice'];
    if (choice) {
      const value = target instanceof HTMLInputElement ? target.checked : target.value;
      this.#choices = { ...this.#choices, [choice]: value };
      return;
    }
    const files = target instanceof HTMLInputElement ? target.files : null;
    if (!files?.length) return;
    if (target.dataset['pick'] === 'program') return this.#checkProgram(files[0]!);
    this.#read(target.dataset['pick'] === 'folder' ? fromFolderPicker(files) : fromImagePicker(files[0]!));
  }

  #read(input: Extract<Request, { type: 'inspect-game' }>['input']): void {
    this.#program = null;
    this.#move({ do: 'read' });
    this.#send({ type: 'inspect-game', input });
  }

  #checkProgram(file: File): void {
    this.#program = file;
    this.#send({ type: 'inspect-program', file });
  }

  async #pack(place: Place): Promise<void> {
    const scope = this.#state.at === 'update' ? 'update' : 'first-install';
    try {
      const destination = await (place === 'card' ? askForCard() : askForZip(ZIP_NAMES[scope]));
      if (!destination) return; // the player closed the picker
      this.#timeLeft = new TimeLeft();
      this.#move({ do: 'pack', place });
      this.#send({
        type: 'pack', scope, program: this.#program, choices: this.#choices, destination,
        installText: `${this.#texts.install.lines.join('\n')}\n`,
      });
    } catch (error) {
      const fault = asFault(error);
      this.#move({ do: 'pack', place });
      this.#onReply({ type: 'fault', code: fault.code, detail: fault.detail });
    }
  }

  #send(request: Request): void {
    this.#worker.postMessage(request);
  }

  #listenForDrops(): void {
    let depth = 0;
    const hover = (on: boolean) => document.documentElement.toggleAttribute('data-hover-drop', on);
    window.addEventListener('dragenter', () => hover(++depth > 0 && this.#takesDrops()));
    window.addEventListener('dragleave', () => hover(--depth > 0 && this.#takesDrops()));
    window.addEventListener('dragover', (e) => e.preventDefault());
    window.addEventListener('drop', (e) => {
      e.preventDefault(); // never let the browser open the file in place of this page
      depth = 0;
      hover(false);
      if (!e.dataTransfer || !this.#takesDrops()) return;
      const dropped = e.dataTransfer.files[0];
      const wantsProgram = this.#state.at === 'update' || (this.#state.at === 'checked' && dropped?.name.toLowerCase().endsWith('.nro'));
      if (wantsProgram && dropped) return this.#checkProgram(dropped);
      const reading = fromDrop(e.dataTransfer);
      reading.then((input) => input && this.#read(input)).catch(() => {
        this.#move({ do: 'read' });
        this.#onReply({ type: 'fault', code: 'readFailed', detail: '' });
      });
    });
  }

  #takesDrops(): boolean {
    return this.#state.at !== 'packing' && this.#state.at !== 'reading';
  }
}

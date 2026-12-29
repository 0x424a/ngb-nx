// SPDX-License-Identifier: GPL-3.0-or-later
// Makes the copy of the port's menu work: pages, rows, values, and the button combination that opens it.

const HOLD_MS = 500; // the port's own default (overlay_chord, held for half a second)

export function startMenu(section: HTMLElement, closedText: string): void {
  const screen = section.querySelector<HTMLElement>('.osd')!;
  const tabs = [...section.querySelectorAll<HTMLButtonElement>('[role="tab"]')];
  const panels = [...section.querySelectorAll<HTMLElement>('[role="tabpanel"]')];
  const explains = [...section.querySelectorAll<HTMLElement>('[data-explains]')];
  section.querySelector<HTMLElement>('.try')!.hidden = false;
  screen.dataset['closed'] = closedText;

  const showPage = (at: number, focus = false) => {
    const index = (at + tabs.length) % tabs.length;
    tabs.forEach((tab, i) => {
      tab.setAttribute('aria-selected', String(i === index));
      tab.tabIndex = i === index ? 0 : -1;
      panels[i]!.toggleAttribute('data-idle', i !== index);
      explains[i]!.toggleAttribute('data-idle', i !== index);
    });
    if (focus) tabs[index]!.focus();
  };
  tabs.forEach((tab, i) => {
    tab.addEventListener('click', () => showPage(i));
    tab.addEventListener('keydown', (e) => {
      const to = { ArrowRight: i + 1, ArrowLeft: i - 1, Home: 0, End: tabs.length - 1 }[e.key];
      if (to === undefined) return;
      e.preventDefault();
      showPage(to, true);
    });
  });

  panels.forEach((panel, page) => {
    panel.removeAttribute('tabindex');
    const rows = [...panel.children] as HTMLElement[];
    const select = (at: number, focus: boolean) => {
      const index = Math.max(0, Math.min(rows.length - 1, at));
      rows.forEach((row, i) => {
        row.classList.toggle('on', i === index);
        row.tabIndex = i === index ? 0 : -1;
      });
      for (const entry of explains[page]!.querySelectorAll<HTMLElement>('[data-row]')) {
        entry.classList.toggle('on', entry.dataset['row'] === String(index));
      }
      if (focus) rows[index]!.focus({ preventScroll: true });
    };
    rows.forEach((row, i) => {
      const setting = new Setting(row);
      row.addEventListener('focus', () => select(i, false));
      row.addEventListener('click', (e) => {
        const already = row.classList.contains('on');
        select(i, true);
        const back = (e.target as Element).closest('b') && e.offsetX < (e.target as HTMLElement).offsetWidth * 0.3;
        if (already) setting.step(back ? -1 : 1, true);
      });
      row.addEventListener('keydown', (e) => {
        const act = {
          ArrowDown: () => select(i + 1, true), ArrowUp: () => select(i - 1, true),
          ArrowRight: () => setting.step(1), ArrowLeft: () => setting.step(-1),
          Enter: () => setting.step(1, true), ' ': () => setting.step(1, true),
        }[e.key];
        if (!act) return;
        e.preventDefault();
        act();
      });
    });
    select(0, false);
  });
  showPage(0);
  startHold(section.querySelector<HTMLButtonElement>('.hold')!, screen);
}

/** One row of the menu. */
class Setting {
  readonly #row: HTMLElement;
  readonly #value: HTMLElement;
  readonly #values: readonly string[];
  #at: number;

  constructor(row: HTMLElement) {
    this.#row = row;
    this.#value = row.querySelector('b')!;
    this.#values = JSON.parse(row.dataset['values']!) as string[];
    this.#at = Number(row.dataset['at']);
    row.setAttribute('role', this.#values.length > 1 ? 'spinbutton' : 'note');
    row.setAttribute('aria-label', row.querySelector('span')!.textContent!);
    row.toggleAttribute('data-changes', this.#values.length > 1);
    this.#show();
  }
  step(by: number, wrap = false): void {
    const count = this.#values.length;
    if (count < 2) return;
    const to = this.#at + by;
    this.#at = wrap ? (to + count) % count : Math.max(0, Math.min(count - 1, to));
    this.#show();
  }
  #show(): void {
    const text = this.#values[this.#at] ?? '';
    this.#value.textContent = text;
    if (this.#values.length < 2) return;
    this.#row.setAttribute('aria-valuenow', String(this.#at));
    this.#row.setAttribute('aria-valuemin', '0');
    this.#row.setAttribute('aria-valuemax', String(this.#values.length - 1));
    this.#row.setAttribute('aria-valuetext', text);
  }
}

function startHold(button: HTMLButtonElement, screen: HTMLElement): void {
  let timer = 0;
  button.hidden = false;
  button.setAttribute('aria-pressed', 'true');
  const toggle = () => {
    const open = screen.classList.toggle('closed') === false;
    button.setAttribute('aria-pressed', String(open));
    for (const child of screen.children) (child as HTMLElement).inert = !open;
  };
  const press = () => {
    clearTimeout(timer);
    button.classList.add('held');
    timer = window.setTimeout(() => {
      toggle();
      button.classList.remove('held');
    }, HOLD_MS);
  };
  const release = () => {
    clearTimeout(timer);
    button.classList.remove('held');
  };
  button.addEventListener('pointerdown', press);
  for (const end of ['pointerup', 'pointerleave', 'pointercancel', 'blur']) button.addEventListener(end, release);
  button.addEventListener('contextmenu', (e) => e.preventDefault());
  button.addEventListener('keydown', (e) => {
    if ((e.key === ' ' || e.key === 'Enter') && !e.repeat) press();
    if (e.key === ' ') e.preventDefault();
  });
  button.addEventListener('keyup', release);
}

// SPDX-License-Identifier: GPL-3.0-or-later
// The port's own menu, as src/overlay/menu.cpp and src/overlay/loc.hpp define it for the console build. The console
// has it in English and Spanish only, so the labels exist in those two languages and the explanations in all of them.

import type { Dictionary } from './dictionary.ts';

type Pair = readonly [en: string, es: string];
export interface MenuRow {
  readonly label: Pair;
  readonly values: readonly Pair[];
  readonly start?: number;
  readonly chip?: string;
  /** Applies after a scene change or a restart, not at once. */
  readonly later?: boolean;
  readonly help?: keyof Dictionary['menu']['help'];
}
export interface MenuPage {
  readonly id: 'graphics' | 'performance' | 'input' | 'general' | 'cheats' | 'lab' | 'info' | 'save';
  readonly name: Pair;
  readonly rows: readonly MenuRow[];
}

const same = (text: string): Pair => [text, text];
const ON: Pair = ['On', 'Sí'];
const OFF: Pair = ['Off', 'No'];
const SWITCH = [OFF, ON];
const steps = (from: number, to: number, by: number, suffix: string): Pair[] =>
  Array.from({ length: Math.round((to - from) / by) + 1 }, (_, i) => same(`${from + i * by}${suffix}`));
const DEFAULT: Pair = ['Default', 'Por defecto'];
const PROFILES: Pair[] = [['Docked', 'Sobremesa'], ['Handheld', 'Portátil']];

export const MENU: readonly MenuPage[] = [
  {
    id: 'graphics',
    name: ['Graphics', 'Gráficos'],
    rows: [
      { label: ['Editing profile', 'Perfil en edición'], values: PROFILES, start: 1, help: 'profile' },
      { label: ['Quality preset', 'Preset de calidad'], values: [['Performance', 'Rendimiento'], ['Balanced', 'Equilibrado'], ['Quality', 'Calidad']], start: 1, help: 'quality' },
      { label: ['Resolution', 'Resolución'], values: [same('Auto'), same('480p'), same('720p'), same('1080p'), ['Custom scale', 'Escala propia']], chip: '-GPU', help: 'resolution' },
      { label: ['Resolution scale', 'Escala de resolución'], values: [1, 1.25, 1.5, 1.75, 2, 2.25, 2.5, 2.75, 3].map((n) => same(`${n.toFixed(2)}x (${n * 480}p)`)), start: 4, chip: '-GPU', help: 'scale' },
      { label: ['Texture filtering', 'Filtrado de texturas'], values: [OFF, same('2x'), same('4x'), same('8x'), same('16x')], start: 2, chip: 'Q', help: 'filtering' },
      { label: ['Shadows', 'Sombras'], values: SWITCH, start: 1, chip: '-GPU', help: 'shadows' },
      { label: ['Widescreen 16:9', 'Panorámico 16:9'], values: SWITCH, start: 1, chip: '=', later: true, help: 'wide' },
      { label: ['Anti-aliasing (MSAA)', 'Antialiasing (MSAA)'], values: [OFF, same('MSAA 2x'), same('MSAA 4x')], chip: '-GPU', help: 'msaa' },
      { label: ['Upscaling (FSR 1)', 'Escalado (FSR 1)'], values: SWITCH, chip: '+FPS', help: 'upscaling' },
      { label: ['Movie upscaling (FSR 1)', 'Escalado de vídeos (FSR 1)'], values: SWITCH, start: 1, chip: 'Q', help: 'movie' },
      { label: ['Stable 30 (adaptive, EXPERIMENTAL)', '30 estable (adaptativo, EXPERIMENTAL)'], values: SWITCH, chip: 'EXP', help: 'stable30' },
      { label: ['Even 30 pacing (EXPERIMENTAL)', 'Ritmo 30 uniforme (EXPERIMENTAL)'], values: SWITCH, chip: 'EXP', help: 'even30' },
      { label: ['Renderer', 'Renderizador'], values: [same('deko3d'), ['Vulkan (fallback)', 'Vulkan (respaldo)']], later: true, help: 'renderer' },
    ],
  },
  {
    id: 'performance',
    name: ['Performance', 'Rendimiento'],
    rows: [
      { label: ['Editing profile', 'Perfil en edición'], values: PROFILES, start: 1, help: 'profile' },
      { label: ['Frame rate mode', 'Modo de fotogramas'], values: [same('60 fps'), ['30 (no CPU saving)', '30 (no ahorra CPU)']], chip: '+FPS', help: 'fps' },
      { label: ['Performance overlay', 'Panel de rendimiento'], values: SWITCH, chip: '=', help: 'overlay' },
      { label: ['Frame-time readout', 'Medidor de tiempo de cuadro'], values: SWITCH, chip: '=', help: 'frametime' },
      { label: ['Overclock (optional)', 'Overclock (opcional)'], values: [['Off (stock)', 'No (de fábrica)'], ['Mild', 'Suave'], ['Boosted', 'Alto'], ['Max', 'Máximo']], chip: '+FPS', help: 'overclock' },
      { label: ['Remember my overclock choice', 'Recordar mi elección'], values: SWITCH, chip: '=', help: 'remember' },
    ],
  },
  {
    id: 'input',
    name: ['Input', 'Controles'],
    rows: [
      { label: ['Controller layout', 'Disposición del mando'], values: [['Switch (Nintendo labels)', 'Switch (etiquetas Nintendo)'], ['Xbox (positions)', 'Xbox (posiciones)'], ['Classic (triggers on L/R)', 'Clásico (gatillos en L/R)'], ['Custom', 'Personalizado']], start: 1, chip: '=', help: 'layout' },
      { label: ['Left stick dead zone', 'Zona muerta stick izq.'], values: steps(0, 90, 5, '%'), start: 3, chip: '=', help: 'deadzone' },
      { label: ['Right stick dead zone', 'Zona muerta stick der.'], values: steps(0, 90, 5, '%'), start: 3, chip: '=', help: 'deadzone' },
      { label: ['Rumble strength', 'Intensidad de vibración'], values: steps(0, 100, 10, '%'), start: 10, chip: '=', help: 'rumble' },
      { label: ['Camera sensitivity', 'Sensibilidad de cámara'], values: steps(25, 200, 5, '%'), start: 15, chip: '=', help: 'camera' },
      { label: ['Invert camera Y', 'Invertir cámara en Y'], values: SWITCH, chip: '=', help: 'invert' },
    ],
  },
  {
    id: 'general',
    name: same('General'),
    rows: [
      { label: ['Language', 'Idioma'], values: [['Automatic', 'Automático'], same('English'), same('Español')], chip: '=', later: true, help: 'language' },
      { label: ['Game language', 'Idioma del juego'], values: [['Automatic (system)', 'Automático (sistema)'], ['English', 'Inglés'], ['Japanese', 'Japonés'], ['German', 'Alemán'], ['French', 'Francés'], ['Spanish', 'Español'], ['Italian', 'Italiano'], ['Korean', 'Coreano'], ['Chinese (Trad.)', 'Chino (trad.)'], ['Portuguese', 'Portugués']], chip: '=', later: true, help: 'gameLanguage' },
      { label: ['Profile in use', 'Perfil en uso'], values: [['Automatic', 'Automático'], ['Handheld', 'Portátil'], ['Docked', 'Sobremesa']], chip: '=', help: 'profileUse' },
      { label: ['Master volume', 'Volumen general'], values: steps(0, 100, 5, '%'), start: 20, chip: '=', help: 'volume' },
      { label: ['Room reverb', 'Reverberación de sala'], values: SWITCH, chip: '-CPU', help: 'reverb' },
      { label: ['Large text', 'Texto grande'], values: SWITCH, chip: '=', help: 'large' },
      { label: ['High contrast', 'Alto contraste'], values: SWITCH, chip: '=', help: 'contrast' },
      { label: ['Profiler in logs', 'Perfilador en registros'], values: SWITCH, chip: '-CPU', later: true, help: 'profiler' },
    ],
  },
  {
    id: 'cheats',
    name: ['Cheats', 'Trucos'],
    rows: [
      { label: ['Enable cheats', 'Activar trucos'], values: SWITCH, help: 'cheats' },
      { label: ['Block game saves while cheats are on', 'Bloquear guardado del juego con trucos'], values: SWITCH, start: 1, help: 'blockSaves' },
    ],
  },
  {
    id: 'lab',
    name: same('Lab'),
    rows: [
      { label: ['Even pacing (test)', 'Ritmo uniforme (prueba)'], values: [DEFAULT, same('On')], chip: 'EXP', later: true },
      { label: ['Pipeline (test)', 'Pipeline (prueba)'], values: [DEFAULT, same('Level 1'), same('Level 2')], chip: 'EXP', later: true },
      { label: ['Load caches (test)', 'Cachés de carga (prueba)'], values: [DEFAULT, same('Off')], chip: 'EXP', later: true },
      { label: ['Shadow path', 'Ruta de sombras'], values: [DEFAULT, same('map'), same('lit'), same('legacy')], chip: 'EXP', later: true },
      { label: ['Capture next frame', 'Capturar el siguiente fotograma'], values: [], help: 'capture' },
      { label: ['Export logs (one file to send)', 'Exportar registros (un archivo)'], values: [], help: 'logs' },
    ],
  },
  {
    id: 'info',
    name: same('Info'),
    rows: [
      { label: ['Console mode', 'Modo de consola'], values: [['Handheld', 'Portátil']] },
      { label: ['Render resolution', 'Resolución de render'], values: [same('1280x720')] },
      { label: ['Output resolution', 'Resolución de salida'], values: [same('1280x720')] },
      { label: ['Game speed', 'Velocidad del juego'], values: [['60 / 30 lock', '60 / 30 fijo']] },
      { label: ['Clocks', 'Relojes'], values: [['stock', 'de fábrica']] },
      { label: ['Audio output', 'Salida de audio'], values: [['stereo (fixed)', 'estéreo (fijo)']] },
    ],
  },
  {
    id: 'save',
    name: ['Save', 'Guardar'],
    rows: [
      { label: ['Save to file', 'Guardar en archivo'], values: [], help: 'save' },
      { label: ['Apply pending changes', 'Aplicar cambios pendientes'], values: [], help: 'apply' },
      { label: ['Discard unsaved changes', 'Descartar cambios sin guardar'], values: [], help: 'discard' },
      { label: ['Reset this page to defaults', 'Restablecer esta página'], values: [], help: 'resetPage' },
      { label: ['Reset everything to defaults', 'Restablecer todo'], values: [], help: 'resetAll' },
      { label: ['Exit to homebrew menu', 'Salir al menú homebrew'], values: [], help: 'exit' },
    ],
  },
];

/** Buttons of each combination, in the order of `menu.combos` in the dictionaries (docs/USER_GUIDE.md). */
export const COMBOS: Readonly<Record<keyof Dictionary['menu']['combos'], readonly string[]>> = {
  menu: ['−', 'R'],
  quit: ['+', '−'],
  cheats: ['ZL', 'ZR', '−'],
  details: ['Y'],
  vulkan: ['L', 'R'],
  clocks: ['L', 'R', '−'],
  boot: ['+'],
};

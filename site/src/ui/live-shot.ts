// SPDX-License-Identifier: GPL-3.0-or-later
// Brings the capture at the top to life: the fire flickers, smoke drifts behind the figure, and the two move apart a
// little with the pointer. The plain picture stays underneath and is all that shows without WebGL or with less motion.

import layersUrl from '../art/player-layers.webp';
import { whileVisible } from './visible.ts';

const MOST_PIXELS = 1_300_000;

const VERTEX = `attribute vec2 corner; varying vec2 at;
void main() { at = vec2(corner.x * .5 + .5, .5 - corner.y * .5); gl_Position = vec4(corner, 0., 1.); }`;

// player-layers.webp holds two pictures side by side: the cave without the figure, and the figure's outline.
const FRAGMENT = `precision highp float;
varying vec2 at;
uniform sampler2D shot, layers;
uniform vec2 lean;
uniform float time;
float hash(vec2 p) { p = fract(p * vec2(123.34, 456.21)); p += dot(p, p + 45.32); return fract(p.x * p.y); }
float noise(vec2 p) {
  vec2 i = floor(p), f = fract(p); f = f * f * (3. - 2. * f);
  return mix(mix(hash(i), hash(i + vec2(1., 0.)), f.x), mix(hash(i + vec2(0., 1.)), hash(i + 1.), f.x), f.y);
}
float smoke(vec2 p) { return .52 * noise(p) + .27 * noise(p * 2.03 + 7.) + .14 * noise(p * 4.1 + 3.) + .07 * noise(p * 8.3 + 1.); }
vec3 cave(vec2 p) { return texture2D(layers, vec2(clamp(p.x, .002, .998) * .5, p.y)).rgb; }
float figure(vec2 p) { return texture2D(layers, vec2(.5 + clamp(p.x, .002, .998) * .5, p.y)).g; }
void main() {
  float glow = exp(-2.3 * length((at - vec2(.27, .88)) * vec2(1.55, 1.)));
  vec2 heat = vec2(noise(at * vec2(46., 18.) + vec2(0., time * 1.7)), noise(at * vec2(30., 24.) + vec2(9., time * 1.3))) - .5;
  vec2 far = at + lean * .004 + heat * .0042 * smoothstep(.18, .8, glow), near = at + lean * .012;
  vec3 wall = mix(texture2D(shot, far).rgb, cave(far), smoothstep(.01, .12, figure(far)));
  float fire = 1. + .34 * (noise(vec2(time * 2.6, 1.)) - .5) + .22 * (noise(vec2(time * 7.5, 5.)) - .5);
  wall *= 1.1 * mix(1., fire, min(1., glow * 1.5));
  vec2 wind = vec2(-time * .045, time * .022);
  float drift = smoke(at * vec2(4.6, 3.1) + wind + 1.1 * smoke(at * 2.7 - wind * .7));
  float veil = smoothstep(.46, .82, drift);
  vec3 lit = mix(vec3(.085, .026, .034), vec3(.86, .22, .07) * fire, min(1., glow * 1.25));
  wall = mix(wall, lit, veil * (.10 + .42 * glow));
  vec3 man = texture2D(shot, near).rgb;
  man *= 1. + (fire - 1.) * .8 * smoothstep(.56, .40, at.x);
  vec3 c = mix(wall, man, figure(near));
  float low = smoothstep(.66, 1., at.y) * smoothstep(.38, .72, smoke(at * vec2(3.4, 5.) + wind * 1.6 + 20.));
  c = mix(c, lit * .8, low * .38);
  c += (hash(at * 913. + fract(time) * 7.) - .5) * .022;
  gl_FragColor = vec4(c, 1.);
}`;

export async function startLiveShot(box: HTMLElement): Promise<void> {
  if (matchMedia('(prefers-reduced-motion: reduce)').matches) return;
  const canvas = box.querySelector('canvas')!;
  const picture = box.querySelector('img')!;
  const gl = canvas.getContext('webgl', { alpha: false, antialias: false, powerPreference: 'low-power' });
  if (!gl) return;
  const program = link(gl);
  if (!program) return;
  const layers = new Image();
  layers.src = layersUrl;
  try {
    await Promise.all([picture.decode(), layers.decode()]);
  } catch {
    return; // the plain picture stays
  }
  gl.useProgram(program);
  gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer());
  gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([-1, -1, 3, -1, -1, 3]), gl.STATIC_DRAW);
  gl.enableVertexAttribArray(0);
  gl.vertexAttribPointer(0, 2, gl.FLOAT, false, 0, 0);
  [picture, layers].forEach((image, unit) => texture(gl, unit, image));
  gl.uniform1i(gl.getUniformLocation(program, 'layers'), 1);
  const time = gl.getUniformLocation(program, 'time');
  const lean = gl.getUniformLocation(program, 'lean');

  const target = { x: 0, y: 0 };
  const at = { x: 0, y: 0 };
  window.addEventListener('pointermove', (e) => {
    if (e.pointerType !== 'mouse') return;
    target.x = (e.clientX / innerWidth) * 2 - 1;
    target.y = (e.clientY / innerHeight) * 2 - 1;
  });
  const resize = () => {
    const { clientWidth: w, clientHeight: h } = canvas;
    const scale = Math.min(devicePixelRatio, 1.5, Math.sqrt(MOST_PIXELS / Math.max(1, w * h)));
    canvas.width = Math.max(1, Math.round(w * scale));
    canvas.height = Math.max(1, Math.round(h * scale));
    gl.viewport(0, 0, canvas.width, canvas.height);
  };
  resize();
  new ResizeObserver(resize).observe(canvas);
  canvas.addEventListener('webglcontextlost', () => canvas.classList.remove('on'));
  whileVisible(box, (dt, now) => {
    at.x += (target.x - at.x) * Math.min(1, dt * 3);
    at.y += (target.y - at.y) * Math.min(1, dt * 3);
    gl.uniform1f(time, now % 1000);
    gl.uniform2f(lean, at.x, at.y * 0.6);
    gl.drawArrays(gl.TRIANGLES, 0, 3);
    if (!canvas.classList.contains('on') && !gl.isContextLost()) canvas.classList.add('on');
  });
}

function link(gl: WebGLRenderingContext): WebGLProgram | null {
  const program = gl.createProgram();
  for (const [kind, source] of [[gl.VERTEX_SHADER, VERTEX], [gl.FRAGMENT_SHADER, FRAGMENT]] as const) {
    const shader = gl.createShader(kind)!;
    gl.shaderSource(shader, source);
    gl.compileShader(shader);
    gl.attachShader(program, shader);
  }
  gl.bindAttribLocation(program, 0, 'corner');
  gl.linkProgram(program);
  return gl.getProgramParameter(program, gl.LINK_STATUS) ? program : null;
}

function texture(gl: WebGLRenderingContext, unit: number, image: HTMLImageElement): void {
  gl.activeTexture(gl.TEXTURE0 + unit);
  gl.bindTexture(gl.TEXTURE_2D, gl.createTexture());
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGB, gl.RGB, gl.UNSIGNED_BYTE, image);
  for (const side of [gl.TEXTURE_WRAP_S, gl.TEXTURE_WRAP_T]) gl.texParameteri(gl.TEXTURE_2D, side, gl.CLAMP_TO_EDGE);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
}

// Mapa interactivo del código: módulos → ficheros → símbolos. Datos: grafo-datos.json (se genera al publicar).
const box = document.querySelector('#mapa .grafo');
const cv = box.querySelector('canvas'), ctx = cv.getContext('2d');
const crumbs = box.querySelector('.grafo-ruta'), info = box.querySelector('.grafo-info'), list = box.querySelector('.grafo-lista');
const prefiere = matchMedia('(prefers-reduced-motion: reduce)');
const still = { get matches() { return prefiere.matches && localStorage.getItem('animaciones') !== 'si'; } };
const COLORS = ['#9bea35', '#c2ff70', '#f1bd63', '#6ee7c8', '#8ab4ff', '#d79bff', '#ff9f8a'];
let D, nodes = [], edges = [], W = 0, H = 0, hover = null, born = 0, visible = false, raf = 0, path = [];

const hash = s => [...s].reduce((a, c) => (a * 31 + c.charCodeAt(0)) >>> 0, 7);
const top = s => COLORS[hash(s.split('/')[0]) % COLORS.length];
const limit = () => (W < 600 ? 40 : 110);

// Nodos y enlaces de un nivel: path=[] módulos, [m] ficheros del módulo, [m,f] símbolos del fichero.
function level() {
  const [m, f] = path;
  const key = f !== undefined ? i => (D.symbols[i][1] === f ? i : -1)
    : m !== undefined ? i => (D.files[D.symbols[i][1]][1] === m ? D.symbols[i][1] : -1)
    : i => D.files[D.symbols[i][1]][1];
  const count = new Map(), pair = new Map(), out = new Map();
  D.symbols.forEach((_, i) => { const k = key(i); if (k >= 0) count.set(k, (count.get(k) || 0) + 1); });
  for (const [a, b] of D.links) {
    const x = key(a), y = key(b);
    if (x >= 0 && y >= 0) {
      if (x === y) continue;
      const k = x < y ? x + ':' + y : y + ':' + x;
      pair.set(k, (pair.get(k) || 0) + 1);
    } else if (x >= 0 || y >= 0) { const k = x >= 0 ? x : y; out.set(k, (out.get(k) || 0) + 1); }
  }
  const degree = new Map();
  for (const [k, w] of pair) for (const id of k.split(':')) degree.set(+id, (degree.get(+id) || 0) + w);
  const all = [...count.keys()].map(id => {
    const n = { id, links: (degree.get(id) || 0) + (out.get(id) || 0) };
    if (f !== undefined) { const s = D.symbols[id]; Object.assign(n, { name: s[0], line: s[2], weight: n.links + 1, color: top(D.modules[m]) }); }
    else if (m !== undefined) Object.assign(n, { name: D.files[id][0].split('/').pop(), full: D.files[id][0], weight: count.get(id), size: count.get(id), color: top(D.files[id][0]) });
    else Object.assign(n, { name: D.modules[id], weight: count.get(id), size: count.get(id), color: top(D.modules[id]) });
    return n;
  }).sort((a, b) => b.weight - a.weight);
  return { all, pair };
}

function build(from) {
  const { all, pair } = level();
  const shown = all.slice(0, limit());
  const max = Math.sqrt(shown[0]?.weight || 1), R = Math.min(W, H) * (shown.length > 40 ? .042 : .075);
  nodes = shown.map((n, i) => {
    const a = i * 2.39996, d = Math.sqrt((i + .5) / shown.length);
    return Object.assign(n, { r: 4 + R * Math.sqrt(n.weight) / max, tx: W / 2 + Math.cos(a) * d * W * .4, ty: H / 2 + Math.sin(a) * d * H * .4 });
  });
  const by = new Map(nodes.map(n => [n.id, n]));
  edges = [...pair].map(([k, w]) => { const [a, b] = k.split(':'); return { a: by.get(+a), b: by.get(+b), w }; })
    .filter(e => e.a && e.b).sort((x, y) => y.w - x.w).slice(0, W < 600 ? 90 : 260);
  layout();
  for (const n of nodes) { n.x = from ? from.x : W / 2; n.y = from ? from.y : H / 2; }
  born = performance.now(); hover = null;
  describe(all);
  kick();
}

// Fuerzas, calculadas de una vez; la animación solo interpola hasta el resultado.
function layout() {
  const k = Math.sqrt((W * H) / (nodes.length || 1)) * .62;
  for (let it = 0; it < 220; it++) {
    const t = 1 - it / 220;
    for (const n of nodes) { n.dx = (W / 2 - n.tx) * .02 * (H / W); n.dy = (H / 2 - n.ty) * .02 * (W / H); }
    for (let i = 0; i < nodes.length; i++) for (let j = i + 1; j < nodes.length; j++) {
      const a = nodes[i], b = nodes[j];
      const x = a.tx - b.tx || .1, y = a.ty - b.ty || .1, d = Math.hypot(x, y);
      const f = (k * k) / (d * d) * .5 + Math.max(0, a.r + b.r + 14 - d) / d;
      a.dx += x * f; a.dy += y * f; b.dx -= x * f; b.dy -= y * f;
    }
    for (const { a, b, w } of edges) {
      const x = a.tx - b.tx, y = a.ty - b.ty, f = (Math.hypot(x, y) / k) * .004 * Math.min(4, Math.log2(w + 1));
      a.dx -= x * f; a.dy -= y * f; b.dx += x * f; b.dy += y * f;
    }
    for (const n of nodes) {
      const d = Math.hypot(n.dx, n.dy) || 1, step = Math.min(d, k * .25 * t);
      n.tx += (n.dx / d) * step; n.ty += (n.dy / d) * step;
    }
  }
  fit();
  // Separar los que aún se pisan.
  for (let it = 0; it < 40; it++) {
    for (let i = 0; i < nodes.length; i++) for (let j = i + 1; j < nodes.length; j++) {
      const a = nodes[i], b = nodes[j], x = a.tx - b.tx || .1, y = a.ty - b.ty || .1, d = Math.hypot(x, y), o = a.r + b.r + (nodes.length < 50 ? 22 : 8) - d;
      if (o > 0) { const u = (o / d) * .5; a.tx += x * u; a.ty += y * u; b.tx -= x * u; b.ty -= y * u; }
    }
    for (const n of nodes) { n.tx = Math.max(n.r + 8, Math.min(W - n.r - 8, n.tx)); n.ty = Math.max(n.r + 8, Math.min(H - n.r - 18, n.ty)); }
  }
}

// Encaja el resultado en el lienzo repartiendo por rango, para que no se amontone en los bordes.
function fit() {
  for (const [key, len] of [['tx', W], ['ty', H]]) {
    const order = [...nodes].sort((a, b) => a[key] - b[key]), lo = order[0]?.[key], span = order.at(-1)?.[key] - lo || 1;
    order.forEach((n, i) => {
      const u = .2 * (n[key] - lo) / span + .8 * i / Math.max(1, order.length - 1);
      n[key] = 30 + u * (len - 60);
    });
  }
}

function draw(now) {
  raf = 0;
  const calm = still.matches, p = calm ? 1 : Math.min(1, (now - born) / 900), ease = 1 - (1 - p) ** 3;
  ctx.clearRect(0, 0, W, H);
  nodes.forEach((n, i) => {
    const drift = calm ? 0 : 3;
    n.px = n.x + (n.tx - n.x) * ease + Math.sin(now / 1400 + i) * drift;
    n.py = n.y + (n.ty - n.y) * ease + Math.cos(now / 1700 + i * 2) * drift;
  });
  const near = new Set(hover ? [hover] : []);
  ctx.globalCompositeOperation = 'lighter';
  edges.forEach(({ a, b, w }, i) => {
    const lit = hover && (a === hover || b === hover);
    if (lit) { near.add(a); near.add(b); }
    const cx = (a.px + b.px) / 2 + (b.py - a.py) * .12, cy = (a.py + b.py) / 2 - (b.px - a.px) * .12;
    ctx.strokeStyle = lit ? a.color : '#9bea35';
    ctx.globalAlpha = (lit ? .85 : hover ? .04 : .07 + Math.min(.2, Math.log2(w + 1) * .025)) * ease;
    ctx.lineWidth = Math.min(3, .5 + Math.log2(w) * .3);
    ctx.beginPath(); ctx.moveTo(a.px, a.py); ctx.quadraticCurveTo(cx, cy, b.px, b.py); ctx.stroke();
    if (!calm && (lit || i < 70)) {
      const t = (now / (2600 + (i % 7) * 300) + i * .137) % 1, u = 1 - t;
      ctx.globalAlpha = (lit ? 1 : .6) * Math.sin(t * Math.PI) * ease; ctx.fillStyle = '#eaffc8';
      ctx.beginPath(); ctx.arc(u * u * a.px + 2 * u * t * cx + t * t * b.px, u * u * a.py + 2 * u * t * cy + t * t * b.py, lit ? 2.6 : 1.7, 0, 7); ctx.fill();
    }
  });
  ctx.globalCompositeOperation = 'source-over';
  ctx.textAlign = 'center';
  const labels = [];
  nodes.forEach((n, i) => {
    const on = !hover || near.has(n);
    ctx.globalAlpha = (on ? 1 : .25) * ease;
    ctx.fillStyle = n.color + '22'; ctx.beginPath(); ctx.arc(n.px, n.py, n.r * (n === hover ? 2.1 : 1.6), 0, 7); ctx.fill();
    ctx.fillStyle = n.color; ctx.beginPath(); ctx.arc(n.px, n.py, n.r, 0, 7); ctx.fill();
    if (on && (n === hover || (hover && near.size < 14) || i < (W < 600 ? 9 : 28))) labels.push(n);
  });
  const used = [];
  ctx.font = `11px ${getComputedStyle(box).getPropertyValue('--mono')}`;
  for (const n of labels.sort((a, b) => (b === hover) - (a === hover))) {
    const w = ctx.measureText(n.name).width, x = Math.max(w / 2 + 4, Math.min(W - w / 2 - 4, n.px)), y = n.py + n.r + 13;
    if (used.some(u => Math.abs(u.x - x) < (u.w + w) / 2 + 4 && Math.abs(u.y - y) < 13)) continue;
    used.push({ x, y, w });
    ctx.globalAlpha = ease; ctx.lineWidth = 3; ctx.strokeStyle = '#080a09'; ctx.strokeText(n.name, x, y);
    ctx.fillStyle = '#edf2ed'; ctx.fillText(n.name, x, y);
  }
  ctx.globalAlpha = 1;
  if (visible && !calm && !document.hidden) raf = requestAnimationFrame(draw);
}
const kick = () => { if (!raf) raf = requestAnimationFrame(draw); };

const text = (tag, t, attrs = {}) => Object.assign(document.createElement(tag), { textContent: t }, attrs);
const url = (file, line) => `https://github.com/TheFormidable/xnu-nvg/blob/${D.commit || 'main'}/${file.split('/').map(encodeURIComponent).join('/')}${line ? '#L' + line : ''}`;
const detail = n => `${n.name} · ${path.length < 2 ? n.size + ' símbolos · ' : 'línea ' + n.line + ' · '}${n.links} conexiones`;

function describe(all) {
  crumbs.replaceChildren();
  const names = ['Todo el driver', ...(path.length ? [D.modules[path[0]]] : []), ...(path.length > 1 ? [D.files[path[1]][0].split('/').pop()] : [])];
  names.forEach((name, i) => {
    const b = text('button', name, { type: 'button', disabled: i === names.length - 1 });
    b.onclick = () => go(path.slice(0, i));
    crumbs.append(b);
  });
  if (path.length === 2) crumbs.append(text('a', 'Abrir en GitHub ↗', { href: url(D.files[path[1]][0]), target: '_blank', rel: 'noopener' }));
  info.textContent = `${all.length} ${['módulos', 'ficheros', 'símbolos'][path.length]}${all.length > nodes.length ? ` · se dibujan los ${nodes.length} mayores, el resto está en la lista` : ''}`;
  list.querySelector('div').replaceChildren(...all.map(n => {
    const b = text('button', n.name, { type: 'button', title: detail(n) });
    b.onclick = () => open(n);
    return b;
  }));
}

function go(next, from) { path = next; build(from); }
function open(n) {
  if (path.length < 2) go([...path, n.id], n.px !== undefined ? { x: n.px, y: n.py } : null);
  else window.open(url(D.files[path[1]][0], n.line), '_blank', 'noopener');
}

const at = e => {
  const r = cv.getBoundingClientRect(), x = e.clientX - r.left, y = e.clientY - r.top;
  let best = null, d = e.pointerType === 'touch' ? 22 : 8;
  for (const n of nodes) { const k = Math.hypot(n.px - x, n.py - y) - n.r; if (k < d) { d = k; best = n; } }
  return best;
};
function select(n) {
  hover = n; cv.style.cursor = n ? 'pointer' : 'default';
  if (n) info.textContent = detail(n);
  kick();
}
cv.addEventListener('pointermove', e => { if (e.pointerType === 'mouse') select(at(e)); });
cv.addEventListener('pointerleave', e => { if (e.pointerType === 'mouse') select(null); });
// En táctil: el primer toque muestra las conexiones, el segundo entra.
cv.addEventListener('pointerup', e => {
  const n = at(e);
  if (!n) return select(null);
  if (e.pointerType !== 'mouse' && hover !== n) return select(n);
  open(n);
});

function size() {
  const r = cv.getBoundingClientRect(), dpr = Math.min(2, devicePixelRatio || 1);
  if (!r.width || Math.round(r.width) === W) return;
  W = Math.round(r.width); H = Math.round(r.height);
  cv.width = W * dpr; cv.height = H * dpr; ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  if (D) build();
}

let loading = false;
async function load() {
  if (loading) return;
  loading = true;
  try {
    const r = await fetch('grafo-datos.json');
    if (!r.ok) throw new Error(r.status);
    D = await r.json();
    size(); build();
  } catch { info.textContent = 'No se pudo cargar el mapa. Recarga la página.'; loading = false; }
}
new IntersectionObserver(([e]) => { visible = e.isIntersecting; if (visible) { if (D) kick(); else load(); } }, { rootMargin: '200px' }).observe(box);
addEventListener('resize', size);
document.addEventListener('visibilitychange', () => { if (D && visible) kick(); });
prefiere.addEventListener('change', () => D && kick());
size();

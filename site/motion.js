// Animaciones de la web con anime.js 5.1.0 (MIT, site/vendor/).
import { animate, createTimeline, stagger, splitText, scrambleText, createDrawable, utils } from './vendor/anime.esm.min.js';

const prefiere = matchMedia('(prefers-reduced-motion: reduce)').matches;
const reduce = prefiere && localStorage.getItem('animaciones') !== 'si';
// Si el sistema pide reducir movimiento, todo queda quieto, con un botón para activarlo a mano.
if (prefiere) {
  const b = Object.assign(document.createElement('button'), { type: 'button', textContent: reduce ? 'Activar animaciones' : 'Parar animaciones' });
  b.style.cssText = 'position:fixed;right:14px;bottom:14px;z-index:60;font:12px var(--mono);color:var(--ink);background:var(--panel2);border:1px solid var(--green);padding:10px 14px;cursor:pointer';
  b.onclick = () => { localStorage.setItem('animaciones', reduce ? 'si' : 'no'); location.reload(); };
  document.body.append(b);
}
const fine = matchMedia('(pointer: fine)').matches;
const $ = (s, r = document) => [...r.querySelectorAll(s)];
const ease = 'outExpo';

const css = `
.fx-progress{position:fixed;top:0;left:0;height:2px;width:100%;transform-origin:0 50%;transform:scaleX(0);z-index:50;background:linear-gradient(90deg,#9bea35,#c2ff70,#f1bd63);box-shadow:0 0 12px #9bea35}
.fx-spot{position:fixed;left:0;top:0;width:620px;height:620px;margin:-310px 0 0 -310px;border-radius:50%;pointer-events:none;z-index:0;background:radial-gradient(circle,#9bea3514 0,#9bea3508 35%,transparent 70%);mix-blend-mode:screen}
.fx-aurora{position:absolute;width:780px;height:780px;left:-260px;top:-200px;border-radius:50%;filter:blur(90px);opacity:.38;pointer-events:none;z-index:0;background:conic-gradient(from 0deg,#9bea35,#1f5f2a,#c2ff70,#0b2a14,#9bea35)}
.hero-copy{position:relative;z-index:1}
body{position:relative;overflow-x:hidden}.topbar,.hero,.section,.footer{position:relative;z-index:1}
.fx-chip{position:absolute;right:-60px;top:50%;width:640px;height:640px;margin-top:-320px;pointer-events:none;z-index:0;opacity:.32}
.fx-chip path,.fx-chip rect,.fx-chip line{fill:none;stroke:#9bea35;stroke-width:1.2;vector-effect:non-scaling-stroke}
.fx-chip .die{stroke:#c2ff70;stroke-width:1.6;filter:drop-shadow(0 0 6px #9bea35)}
.fx-chip circle{fill:#c2ff70;filter:drop-shadow(0 0 6px #c2ff70)}
.hero h1 .fx-ch{display:inline-block;transform-origin:50% 100%}
.hero h1 .hl .fx-ch{text-shadow:0 0 28px #9bea3566}
.fx-ticker{overflow:hidden;border-bottom:1px solid var(--line);background:#0b0e0c;white-space:nowrap;position:relative}
.fx-ticker-row{display:inline-flex;gap:46px;padding:15px 0;font:12px var(--mono);letter-spacing:.16em;text-transform:uppercase;color:#68736b}
.fx-ticker-row b{color:var(--green);font-weight:500}
.flowline{position:relative}
.fx-packet{position:absolute;left:0;top:50%;width:46px;height:3px;margin-top:-1.5px;border-radius:3px;pointer-events:none;background:linear-gradient(90deg,transparent,#c2ff70);box-shadow:0 0 14px #9bea35,0 0 4px #c2ff70;z-index:2}
.node.fx-hit{border-color:#9bea35;color:#c2ff70;box-shadow:0 0 18px #9bea3555}
.node{transition:border-color .35s,color .35s,box-shadow .35s}
.fx-tilt{transform-style:preserve-3d;will-change:transform;position:relative}
.fx-glare{position:absolute;inset:0;pointer-events:none;opacity:0;background:radial-gradient(circle at var(--gx,50%) var(--gy,50%),#c2ff7022,transparent 55%);transition:opacity .3s}
.fx-tilt:hover .fx-glare{opacity:1}
.fx-tilt:hover{border-color:#9bea3577}
.metric{position:relative;overflow:hidden}
.fx-sweep{position:absolute;top:0;bottom:0;width:40%;left:-40%;background:linear-gradient(90deg,transparent,#9bea3520,transparent);pointer-events:none}
.phase.current{position:relative;overflow:hidden}
.fx-bar{position:absolute;top:-2px;left:0;height:2px;width:35%;background:linear-gradient(90deg,transparent,#c2ff70,transparent);box-shadow:0 0 10px #9bea35}
.status-list b{display:inline-block}
`;

if (!reduce) {
  document.head.insertAdjacentHTML('beforeend', `<style>${css}</style>`);

  // Barra de progreso del scroll.
  const bar = Object.assign(document.createElement('div'), { className: 'fx-progress' });
  document.body.append(bar);
  const onScroll = () => {
    const h = document.documentElement.scrollHeight - innerHeight;
    bar.style.transform = `scaleX(${h > 0 ? scrollY / h : 0})`;
  };
  addEventListener('scroll', onScroll, { passive: true }); onScroll();

  // Foco de luz que sigue al ratón.
  if (fine) {
    const spot = Object.assign(document.createElement('div'), { className: 'fx-spot' });
    document.body.prepend(spot);
    addEventListener('pointermove', e => animate(spot, { x: e.clientX, y: e.clientY, duration: 900, ease: 'outQuart' }), { passive: true });
  }

  // Portada: aurora, chip GPU dibujándose y titular letra a letra.
  const hero = document.querySelector('.hero');
  const aurora = Object.assign(document.createElement('div'), { className: 'fx-aurora' });
  document.body.prepend(aurora);
  animate(aurora, { rotate: 360, duration: 26000, loop: true, ease: 'linear' });
  animate(aurora, { scale: [1, 1.18], x: [0, 80], y: [0, 40], duration: 7000, loop: true, alternate: true, ease: 'inOutSine' });

  const traces = [];
  for (let i = 0; i < 8; i++) {
    const o = 180 + i * 40;
    traces.push(`M${o} 210 V120 H${o - 60 + i * 10} V40`, `M${o} 430 V520 H${o + 40 - i * 12} V600`);
    traces.push(`M210 ${o} H120 V${o - 50 + i * 8} H40`, `M430 ${o} H520 V${o + 30 - i * 9} H600`);
  }
  const pins = [];
  for (let i = 0; i < 12; i++) { const p = 214 + i * 18.5; pins.push(`M${p} 200 V188`, `M${p} 440 V452`, `M200 ${p} H188`, `M440 ${p} H452`); }
  hero.insertAdjacentHTML('afterbegin', `<svg class="fx-chip" viewBox="0 0 640 640" aria-hidden="true">
    ${traces.map(d => `<path class="tr" d="${d}"/>`).join('')}
    ${pins.map(d => `<path class="pin" d="${d}"/>`).join('')}
    <rect class="die" x="200" y="200" width="240" height="240" rx="10"/>
    <rect class="die" x="250" y="250" width="140" height="140" rx="4"/>
    <path class="die" d="M250 320H390M320 250V390"/>
    ${Array.from({ length: 10 }, () => '<circle r="2.6" cx="-10" cy="-10"/>').join('')}
  </svg>`);
  const chip = hero.querySelector('.fx-chip');

  const h1 = hero.querySelector('h1');
  const { chars } = splitText(h1, { chars: { class: 'fx-ch' } });
  const eyebrow = hero.querySelector('.eyebrow');
  const asideH = hero.querySelector('.hero-aside h2');

  const tl = createTimeline({ defaults: { ease, duration: 1100 } })
    .add('.topbar > *', { opacity: [0, 1], y: [-14, 0], delay: stagger(90) })
    .add(eyebrow, { opacity: [0, 1], innerHTML: scrambleText({ chars: 'A-Z0-9/·', cursor: '█' }), duration: 1400 }, '-=800')
    .add(chars, { opacity: [0, 1], y: ['70%', '0%'], rotateX: [-90, 0], filter: ['blur(10px)', 'blur(0px)'], delay: stagger(28), duration: 900 }, '-=1200')
    .add('.hero-lede, .hero-actions', { opacity: [0, 1], y: [24, 0], delay: stagger(120) }, '-=500')
    .add(createDrawable(chip.querySelectorAll('.die')), { draw: ['0 0', '0 1'], duration: 1600, ease: 'inOutQuart', delay: stagger(150) }, 300)
    .add(createDrawable(chip.querySelectorAll('.pin')), { draw: ['0 0', '0 1'], duration: 500, delay: stagger(8, { from: 'random' }) }, 900)
    .add(createDrawable(chip.querySelectorAll('.tr')), { draw: ['0 0', '0 1'], duration: 1400, ease: 'inOutSine', delay: stagger(25, { from: 'random' }) }, 1100)
    .add('.hero-aside', { opacity: [0, 1], x: [48, 0] }, 900)
    .add(asideH, { opacity: [0, 1], y: [20, 0], filter: ['blur(8px)', 'blur(0px)'] }, 1100)
    .add('.hero-aside .spec', { opacity: [0, 1], x: [16, 0], delay: stagger(80) }, 1300);

  // Pulsos de datos que recorren las pistas del chip.
  const trPaths = $('.tr', chip);
  $('circle', chip).forEach((c, i) => {
    const run = () => {
      const p = utils.randomPick(trPaths), L = p.getTotalLength(), back = Math.random() < .5, o = { t: 0 };
      animate(o, { t: 1, duration: utils.random(900, 1800), ease: 'inOutSine', delay: utils.random(0, 900),
        onUpdate: () => { const pt = p.getPointAtLength((back ? 1 - o.t : o.t) * L); c.setAttribute('cx', pt.x); c.setAttribute('cy', pt.y); },
        onComplete: run });
    };
    setTimeout(run, 2600 + i * 120);
  });
  animate(chip.querySelectorAll('.die'), { opacity: [1, .45], duration: 1600, loop: true, alternate: true, ease: 'inOutSine', delay: 3000 });

  // Resplandor que respira en "nativa".
  const hl = hero.querySelectorAll('.hl .fx-ch');
  tl.then(() => animate(hl, { color: ['#9bea35', '#e4ffb8', '#9bea35'], textShadow: ['0 0 28px #9bea3566', '0 0 46px #c2ff70aa', '0 0 28px #9bea3566'], duration: 2400, delay: stagger(90), loop: true, loopDelay: 1400, ease: 'inOutSine' }));

  animate('.live-dot', { scale: [1, 1.8, 1], opacity: [1, .3, 1], duration: 1600, loop: true, ease: 'inOutSine' });

  // Botón magnético.
  if (fine) $('.button, .nav-cta').forEach(b => {
    b.addEventListener('pointermove', e => { const r = b.getBoundingClientRect();
      animate(b, { x: (e.clientX - r.left - r.width / 2) * .35, y: (e.clientY - r.top - r.height / 2) * .45, duration: 400, ease: 'outQuart' }); });
    b.addEventListener('pointerleave', () => animate(b, { x: 0, y: 0, duration: 900, ease: 'outElastic(1, .4)' }));
  });

  // Cinta de módulos en movimiento bajo la portada.
  const items = ['NVG-FBR', 'NVG-DSP', 'NVG-ACC', 'NVG-MTL', 'NVG-RMP', 'NVG-AIR', 'NVIDIA 620.85.02', 'Blackwell GB207', 'macOS 15.8.3', 'macOS 26.7.5', 'AIR → NVVM', 'Vulkan propietario'];
  const row = items.map(t => `<span><b>◆</b> ${t}</span>`).join('');
  hero.insertAdjacentHTML('afterend', `<div class="fx-ticker" aria-hidden="true"><div class="fx-ticker-row">${row}${row}</div></div>`);
  const tick = document.querySelector('.fx-ticker-row');
  animate(tick, { x: ['0%', '-50%'], duration: 32000, loop: true, ease: 'linear' });

  // Revelado al hacer scroll.
  const reveal = (el, fn, margin = '-12%') => {
    const io = new IntersectionObserver(es => es.forEach(e => { if (e.isIntersecting) { io.disconnect(); fn(el); } }), { rootMargin: `0px 0px ${margin} 0px` });
    io.observe(el);
  };
  $('.section-head').forEach(el => {
    const eb = el.querySelector('.eyebrow'), h2 = el.querySelector('h2'), rest = [...el.children].filter(k => !k.contains(h2));
    let hc = [];
    if (h2) ({ chars: hc } = splitText(h2, { chars: { class: 'fx-ch2' } }));
    utils.set([...hc, ...rest], { opacity: 0 });
    if (eb) utils.set(eb, { opacity: 0 });
    reveal(el, () => {
      if (eb) animate(eb, { opacity: [0, 1], innerHTML: scrambleText({ chars: 'A-Z0-9/', cursor: '█' }), duration: 1100 });
      animate(hc, { opacity: [0, 1], y: [30, 0], rotate: [8, 0], duration: 900, ease, delay: stagger(16) });
      animate(rest, { opacity: [0, 1], y: [30, 0], duration: 1200, ease, delay: 400 });
    });
  });
  ['.metrics', '.milestones', '.cmp', '.flow', '.status-grid', '.roadmap', '.manifesto', '.footer'].forEach(sel => $(sel).forEach(el => {
    const kids = [...el.children];
    utils.set(kids, { opacity: 0 });
    reveal(el, () => animate(kids, { opacity: [0, 1], y: [50, 0], rotateX: [-25, 0], scale: [.94, 1], duration: 1200, ease, delay: stagger(120) }));
  }));

  // Cifras: dígitos que ruedan y se fijan, con barrido de luz.
  $('.metric').forEach((m, i) => {
    const el = m.querySelector('strong'); if (!el) return;
    const txt = el.textContent.trim(), n = parseInt(txt, 10); if (Number.isNaN(n)) return;
    const pad = txt.length, o = { v: 0 };
    el.textContent = '0'.padStart(pad, '0');
    const sw = Object.assign(document.createElement('i'), { className: 'fx-sweep' }); m.append(sw);
    reveal(m, () => {
      animate(o, { v: n, duration: 1800, ease: 'outQuart', delay: i * 150, onUpdate: () => { el.textContent = String(Math.round(o.v)).padStart(pad, '0'); } });
      animate(sw, { left: ['-40%', '140%'], duration: 2200, ease: 'inOutSine', loop: true, loopDelay: 2600, delay: 600 + i * 200 });
    });
  });

  // Insignias PASS/OPEN apareciendo con rebote.
  $('.status-list').forEach(l => {
    const bs = $('b', l); utils.set(bs, { scale: 0 });
    reveal(l, () => animate(bs, { scale: [0, 1.25, 1], duration: 700, ease: 'outBack', delay: stagger(110, { start: 500 }) }));
  });

  // Paquetes de datos que recorren la pila y encienden cada nodo.
  $('.flowline').forEach((line, li) => {
    const nodes = $('.node', line), pk = Object.assign(document.createElement('i'), { className: 'fx-packet' });
    line.append(pk);
    reveal(line, () => {
      const run = () => {
        const last = nodes[nodes.length - 1], w = last.offsetLeft + last.offsetWidth - 40, o = { x: -50 };
        animate(o, { x: w, duration: 2600, ease: 'inOutQuad', delay: li * 700,
          onUpdate: () => {
            pk.style.transform = `translateX(${o.x}px)`;
            nodes.forEach(n => { const c = n.offsetLeft + n.offsetWidth / 2; if (Math.abs(o.x + 40 - c) < 30 && !n.classList.contains('fx-hit')) { n.classList.add('fx-hit'); setTimeout(() => n.classList.remove('fx-hit'), 700); } });
          },
          onComplete: () => setTimeout(run, 900) });
      };
      run();
    });
  });

  // Fase actual: barra de energía.
  $('.phase.current').forEach(p => { const b = Object.assign(document.createElement('i'), { className: 'fx-bar' }); p.append(b);
    animate(b, { left: ['-35%', '100%'], duration: 2000, loop: true, ease: 'inOutSine' }); });

  // Tarjetas con inclinación 3D y reflejo.
  if (fine) $('.status-card, .module, .phase, .metric, .ms').forEach(el => {
    el.classList.add('fx-tilt');
    el.append(Object.assign(document.createElement('i'), { className: 'fx-glare' }));
    el.addEventListener('pointermove', e => {
      const r = el.getBoundingClientRect(), px = (e.clientX - r.left) / r.width, py = (e.clientY - r.top) / r.height;
      el.style.setProperty('--gx', px * 100 + '%'); el.style.setProperty('--gy', py * 100 + '%');
      animate(el, { rotateY: (px - .5) * 12, rotateX: (.5 - py) * 10, scale: 1.025, transformPerspective: 900, duration: 500, ease: 'outQuart' });
    });
    el.addEventListener('pointerleave', () => animate(el, { rotateY: 0, rotateX: 0, scale: 1, duration: 900, ease: 'outElastic(1, .5)' }));
  });
}

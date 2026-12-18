// Animaciones de la web con anime.js 5.1.0 (MIT, site/vendor/).
import { animate, createTimeline, stagger, splitText } from './vendor/anime.esm.min.js';

if (!matchMedia('(prefers-reduced-motion: reduce)').matches) {
  const $ = (s, r = document) => [...r.querySelectorAll(s)];
  const ease = 'outExpo';
  document.documentElement.classList.add('js-motion');

  // Portada: entrada en cascada.
  const h1 = document.querySelector('.hero h1');
  const { words } = splitText(h1, { words: { wrap: 'clip' } });
  createTimeline({ defaults: { ease, duration: 1100 } })
    .add('.topbar > *', { opacity: [0, 1], y: [-14, 0], delay: stagger(90) })
    .add('.hero .eyebrow', { opacity: [0, 1], x: [-24, 0] }, '-=800')
    .add(words, { y: ['110%', '0%'], delay: stagger(70) }, '-=900')
    .add('.hero-lede, .hero-actions', { opacity: [0, 1], y: [24, 0], delay: stagger(120) }, '-=800')
    .add('.hero-aside', { opacity: [0, 1], x: [48, 0], scale: [.97, 1] }, '-=1000')
    .add('.hero-aside .spec', { opacity: [0, 1], x: [16, 0], delay: stagger(80) }, '-=700');

  // Punto "en vivo" latiendo.
  animate('.live-dot', { scale: [1, 1.6, 1], opacity: [1, .4, 1], duration: 1800, loop: true, ease: 'inOutSine' });

  // Revelado al hacer scroll.
  const reveal = (el, fn) => {
    const io = new IntersectionObserver(es => es.forEach(e => {
      if (e.isIntersecting) { io.disconnect(); fn(el); }
    }), { rootMargin: '0px 0px -12% 0px' });
    io.observe(el);
  };
  $('.section-head').forEach(el => {
    animate(el.children, { opacity: 0, duration: 0 });
    reveal(el, () => animate(el.children, { opacity: [0, 1], y: [40, 0], duration: 1200, ease, delay: stagger(140) }));
  });
  const groups = ['.metrics', '.flow', '.status-grid', '.roadmap', '.manifesto', '.footer'];
  groups.forEach(sel => $(sel).forEach(el => {
    const kids = [...el.children];
    animate(kids, { opacity: 0, duration: 0 });
    reveal(el, () => animate(kids, { opacity: [0, 1], y: [36, 0], scale: [.98, 1], duration: 1100, ease, delay: stagger(110) }));
  }));

  // Cifras: cuenta desde 0.
  $('.metric strong').forEach(el => {
    const txt = el.textContent.trim(), n = parseInt(txt, 10);
    if (Number.isNaN(n)) return;
    const pad = txt.length, o = { v: 0 };
    el.textContent = '0'.padStart(pad, '0');
    reveal(el, () => animate(o, { v: n, duration: 1600, ease: 'outQuart',
      onUpdate: () => { el.textContent = String(Math.round(o.v)).padStart(pad, '0'); } }));
  });

  // Flujo de la pila: los nodos se encienden en orden, en bucle.
  $('.flowline').forEach((line, i) => {
    const nodes = $('.node, .arrow', line);
    reveal(line, () => animate(nodes, {
      color: ['#9ba69d', '#c2ff70', '#9ba69d'],
      duration: 900, ease: 'inOutSine', loop: true, loopDelay: 1600,
      delay: stagger(140, { start: i * 300 })
    }));
  });

  // Tarjetas: elevación suave al pasar el ratón.
  $('.status-card, .module, .phase').forEach(el => {
    el.addEventListener('pointerenter', () => animate(el, { y: -6, duration: 500, ease: 'outBack' }));
    el.addEventListener('pointerleave', () => animate(el, { y: 0, duration: 600, ease: 'outElastic(1, .6)' }));
  });
}

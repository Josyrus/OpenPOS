// Juegos del menú web. Sin servidor ni sincronización: la mesa se pone de acuerdo en quién juega.
'use strict';

const Games = (() => {
  const truths = [
    '¿Cuál es la comida que más odias?', '¿Qué es lo más vergonzoso que te ha pasado en público?',
    '¿A quién de esta mesa conoces desde hace más tiempo?', '¿Cuál fue tu peor corte de cabello?',
    '¿Qué canción cantas cuando nadie te oye?', '¿Cuál es tu mayor miedo?', '¿Qué superpoder elegirías?',
    '¿Cuál ha sido tu peor cita?', '¿Qué es lo último que buscaste en internet?', '¿Qué apodo te ponían de niño?',
    '¿Cuál es tu placer culposo?', '¿Qué es lo más raro que has comido?', '¿A qué personaje famoso te pareces?',
    '¿Qué harías si ganaras la lotería?', '¿Cuál es la mentira más grande que le dijiste a tus papás?',
    '¿Qué talento escondido tienes?', '¿Cuál es tu recuerdo favorito con alguien de esta mesa?',
    '¿Qué es lo que más te cuesta admitir?', '¿Qué serie viste completa en un fin de semana?',
    '¿Cuál fue el regalo más feo que recibiste?', '¿Qué cambiarías de tu primer trabajo?',
    '¿Con quién de esta mesa irías a una isla desierta?', '¿Qué es lo más tonto por lo que has llorado?',
    '¿Qué palabra siempre escribes mal?', '¿Qué hábito tuyo molesta a los demás?',
  ];
  const dares = [
    'Imita a alguien de la mesa hasta que adivinen quién es.', 'Habla con acento extranjero hasta tu próximo turno.',
    'Cuenta un chiste; si nadie se ríe, cuenta otro.', 'Haz tu mejor imitación de un animal.',
    'Canta el coro de una canción que todos conozcan.', 'Deja que la mesa elija tu foto de perfil por un día.',
    'Describe tu platillo como si fueras crítico de cocina.', 'Haz 10 sentadillas junto a tu silla.',
    'Habla sin usar la letra "e" durante un minuto.', 'Inventa un brindis para la mesa.',
    'Di tres cumplidos a la persona de tu derecha.', 'Actúa una escena de película sin hablar hasta que la adivinen.',
    'Muestra el último emoji que usaste y explica por qué.', 'Habla como robot hasta tu próximo turno.',
    'Haz tu mejor cara de sorpresa y mantenla 10 segundos.', 'Baila sentado durante 15 segundos.',
    'Inventa un nombre nuevo para el restaurante.', 'Cuenta una historia de 3 frases con las palabras taco, luna y zapato.',
    'Imita al mesero (con respeto).', 'Di el abecedario al revés hasta la "p".',
    'Deja que la persona de tu izquierda te haga un peinado.', 'Cuenta tu sueño más raro.',
    'Haz un trabalenguas tres veces seguidas.', 'Escribe un poema de 4 versos sobre el postre.',
    'Elige a alguien para que tome tu próximo turno.',
  ];

  // Personajes propios (dibujados aquí): piel, cabello, peinado y accesorios para hacer preguntas de sí o no.
  const skins = { clara: '#f6d7b8', media: '#d9a577', morena: '#a86b44', oscura: '#6b4228' };
  const hairs = { negro: '#222', castaño: '#6b3e1e', rubio: '#e2c26a', pelirrojo: '#c2491d', canoso: '#c9c9c9' };
  const people = [
    ['Ana', 'clara', 'castaño', 'largo', ['lentes']], ['Beto', 'media', 'negro', 'corto', ['barba']],
    ['Carla', 'morena', 'negro', 'largo', ['aretes']], ['Diego', 'clara', 'rubio', 'corto', []],
    ['Elena', 'oscura', 'negro', 'largo', ['sombrero']], ['Fito', 'media', 'canoso', 'calvo', ['lentes', 'barba']],
    ['Gaby', 'clara', 'pelirrojo', 'largo', []], ['Hugo', 'morena', 'castaño', 'corto', ['sombrero']],
    ['Inés', 'media', 'rubio', 'largo', ['lentes', 'aretes']], ['Juan', 'oscura', 'negro', 'calvo', []],
    ['Karla', 'clara', 'negro', 'corto', ['aretes']], ['Lalo', 'media', 'pelirrojo', 'corto', ['barba']],
    ['Mónica', 'morena', 'canoso', 'largo', ['lentes']], ['Nico', 'clara', 'castaño', 'calvo', ['sombrero']],
    ['Olga', 'oscura', 'castaño', 'largo', []], ['Pepe', 'clara', 'canoso', 'corto', ['barba', 'sombrero']],
    ['Rosa', 'media', 'negro', 'largo', ['sombrero', 'aretes']], ['Sergio', 'morena', 'rubio', 'corto', ['lentes']],
    ['Tere', 'clara', 'rubio', 'largo', ['sombrero']], ['Uriel', 'oscura', 'negro', 'corto', ['lentes', 'barba']],
    ['Vale', 'morena', 'pelirrojo', 'largo', ['aretes']], ['Wendy', 'media', 'castaño', 'corto', ['lentes']],
    ['Xavi', 'clara', 'negro', 'calvo', ['barba']], ['Yola', 'oscura', 'canoso', 'corto', ['aretes']],
  ].map(([name, skin, hair, style, extras]) => ({ name, skin, hair, style, extras }));

  // Dos personajes iguales no se podrían distinguir con preguntas: avisa en la consola si alguien edita la lista mal.
  const keys = people.map((p) => [p.skin, p.hair, p.style, p.extras.slice().sort().join('+')].join('|'));
  console.assert(new Set(keys).size === people.length, 'Adivina el personaje: hay dos personajes con los mismos rasgos');

  const svgNs = 'http://www.w3.org/2000/svg';
  function shape(parent, tag, attrs) {
    const e = document.createElementNS(svgNs, tag);
    for (const [k, v] of Object.entries(attrs)) e.setAttribute(k, v);
    parent.append(e);
    return e;
  }

  function face(p) {
    const svg = document.createElementNS(svgNs, 'svg');
    svg.setAttribute('viewBox', '0 0 100 100');
    svg.setAttribute('aria-hidden', 'true');
    const hair = hairs[p.hair];
    if (p.style === 'largo') shape(svg, 'rect', { x: 18, y: 30, width: 64, height: 58, rx: 20, fill: hair });
    shape(svg, 'circle', { cx: 50, cy: 52, r: 28, fill: skins[p.skin] });
    if (p.style !== 'calvo') shape(svg, 'path', { d: 'M22 48 Q24 20 50 20 Q76 20 78 48 Q66 32 50 32 Q34 32 22 48Z', fill: hair });
    shape(svg, 'circle', { cx: 40, cy: 52, r: 3, fill: '#222' });
    shape(svg, 'circle', { cx: 60, cy: 52, r: 3, fill: '#222' });
    shape(svg, 'path', { d: 'M40 66 Q50 73 60 66', stroke: '#7a2e1f', 'stroke-width': 3, fill: 'none', 'stroke-linecap': 'round' });
    if (p.extras.includes('barba')) shape(svg, 'path', { d: 'M24 58 Q30 86 50 86 Q70 86 76 58 Q66 76 50 76 Q34 76 24 58Z', fill: hair });
    if (p.extras.includes('lentes')) {
      for (const cx of [40, 60]) shape(svg, 'circle', { cx, cy: 52, r: 8, fill: 'none', stroke: '#1f2a24', 'stroke-width': 2.5 });
      shape(svg, 'line', { x1: 48, y1: 52, x2: 52, y2: 52, stroke: '#1f2a24', 'stroke-width': 2.5 });
    }
    if (p.extras.includes('aretes')) for (const cx of [21, 79]) shape(svg, 'circle', { cx, cy: 62, r: 3.5, fill: '#f9a825' });
    if (p.extras.includes('sombrero')) {
      shape(svg, 'rect', { x: 14, y: 26, width: 72, height: 7, rx: 3, fill: '#2e7d32' });
      shape(svg, 'rect', { x: 30, y: 8, width: 40, height: 20, rx: 5, fill: '#2e7d32' });
    }
    return svg;
  }

  function el(tag, text, cls) {
    const e = document.createElement(tag);
    if (text !== undefined) e.textContent = text;
    if (cls) e.className = cls;
    return e;
  }

  // Bolsa barajada: no repite una frase ni un personaje hasta usarlos todos.
  function bag(list) {
    let left = [];
    return () => {
      if (!left.length) left = list.slice().sort(() => Math.random() - 0.5);
      return left.pop();
    };
  }

  // Personaje con foto (lo agrega el dueño o el gerente en el POS) o dibujado.
  function portrait(p) {
    if (!p.photo) return face(p);
    const img = document.createElement('img');
    img.src = p.photo;
    img.alt = '';
    return img;
  }

  // Capa a pantalla completa (si el teléfono lo permite); "Salir" la cierra y regresa a la lista de juegos.
  function fullscreen(build) {
    const layer = el('div', undefined, 'fs');
    layer.setAttribute('role', 'dialog');
    layer.setAttribute('aria-modal', 'true');
    const exit = el('button', 'Salir', 'fs-exit');
    const close = () => {
      if (document.fullscreenElement) document.exitFullscreen().catch(() => {});
      try { screen.orientation.unlock(); } catch (e) { /* no todos lo permiten */ }
      layer.remove();
    };
    exit.addEventListener('click', close);
    document.addEventListener('fullscreenchange', () => { if (!document.fullscreenElement && layer.isConnected && layer.dataset.full) close(); });
    layer.append(exit);
    document.body.append(layer);
    if (layer.requestFullscreen) layer.requestFullscreen().then(() => { layer.dataset.full = '1'; }).catch(() => {});
    build(layer);
    exit.focus();
  }

  function truthOrDare(layer, custom) {
    const nextTruth = bag(custom.verdad.length ? custom.verdad : truths);
    const nextDare = bag(custom.reto.length ? custom.reto : dares);
    const card = el('p', 'Pónganse de acuerdo en quién sigue. Esa persona elige.', 'fs-card');
    card.setAttribute('aria-live', 'polite');
    const row = el('div', undefined, 'fs-choices');
    const truth = el('button', 'Verdad', 'fs-choice truth');
    const dare = el('button', 'Reto', 'fs-choice dare');
    truth.addEventListener('click', () => { card.textContent = nextTruth(); card.dataset.kind = 'Verdad'; });
    dare.addEventListener('click', () => { card.textContent = nextDare(); card.dataset.kind = 'Reto'; });
    row.append(truth, dare);
    layer.append(card, row);
  }

  // Adivina el personaje, con el teléfono en la frente: los demás ven el personaje y tú preguntas de sí o no.
  // 1) "pon el teléfono en horizontal en tu frente" con cuenta de 3 s, 2) "toca para ver tu personaje",
  // 3) aparece el nombre, luego la imagen, y al final se acomodan: imagen a la izquierda, nombre a la derecha.
  function guessWho(layer, custom) {
    const next = bag(custom.length ? custom : people);
    const stage = el('div', undefined, 'gw');
    layer.append(stage);
    try { screen.orientation.lock('landscape').catch(() => {}); } catch (e) { /* no todos lo permiten */ }
    const timers = [];
    const later = (ms, fn) => timers.push(setTimeout(() => { if (layer.isConnected) fn(); }, ms));

    function countdown() {
      timers.forEach(clearTimeout);
      const msg = el('p', 'Coloca tu teléfono en horizontal sobre tu frente', 'gw-msg');
      const count = el('p', '3', 'gw-count');
      count.setAttribute('aria-live', 'assertive');
      stage.className = 'gw';
      stage.replaceChildren(msg, count);
      later(1000, () => { count.textContent = '2'; });
      later(2000, () => { count.textContent = '1'; });
      later(3000, () => {
        stage.replaceChildren(el('p', 'Toca la pantalla para ver tu personaje', 'gw-msg'));
        stage.addEventListener('click', reveal, { once: true });
      });
    }

    function reveal() {
      const who = next();
      const pic = el('div', undefined, 'gw-pic');
      pic.append(portrait(who));
      const name = el('p', who.name, 'gw-name');
      name.setAttribute('aria-live', 'assertive');
      const again = el('button', 'Otro personaje', 'gw-again');
      again.addEventListener('click', (e) => { e.stopPropagation(); countdown(); });
      stage.replaceChildren(pic, name, again);
      stage.className = 'gw show-name';
      later(1300, () => { stage.className = 'gw show-pic'; });
      later(2600, () => { stage.className = 'gw show-both'; });
    }
    countdown();
  }

  let shown = '';
  return {
    // games: {truth, guess} como los manda /api/mesa; custom: [{name, photo}] personajes con foto (vacío = dibujados);
    // prompts: {verdad: [], reto: []} frases del restaurante (vacía = las de fábrica).
    // Solo vuelve a dibujar si cambió algo.
    render(root, games, custom, prompts) {
      const key = JSON.stringify([games, custom, prompts]);
      if (key === shown) return;
      shown = key;
      root.replaceChildren(el('p', 'Elige un juego. Pónganse de acuerdo en quién juega.', 'hint'));
      const tiles = el('div', undefined, 'game-tiles');
      if (games.truth) {
        const b = el('button', undefined, 'game-tile truth');
        b.append(el('strong', 'Verdad o reto'), el('span', 'Para toda la mesa'));
        b.addEventListener('click', () => fullscreen((layer) => truthOrDare(layer, prompts)));
        tiles.append(b);
      }
      if (games.guess) {
        const b = el('button', undefined, 'game-tile guess');
        b.append(el('strong', 'Adivina el personaje'), el('span', 'Con el teléfono en la frente'));
        b.addEventListener('click', () => fullscreen((layer) => guessWho(layer, custom)));
        tiles.append(b);
      }
      root.append(tiles);
    },
    people, // para la prueba
  };
})();

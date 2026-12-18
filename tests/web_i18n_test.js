// Carga i18n.js y los textos de i18n/ con un DOM mínimo. Prueba t(), tServer() y la detección del idioma, y que
// ninguna clave quede sin texto: las de la página, app.js y games.js, y las que manda el POS al menú web.
// Uso: node web_i18n_test.js <carpeta del proyecto>
const fs = require('fs'), vm = require('vm'), path = require('path'), assert = require('assert');
const root = process.argv[2];
const web = (f) => fs.readFileSync(path.join(root, 'resources/web', f), 'utf8');
const LANGS = ['es', 'en', 'pt', 'fr', 'zh'];
const src = web('i18n.js') + LANGS.map((l) => web(`i18n/${l}.js`)).join('\n') + '\n;({ LANG, TEXTS, t, tServer });';

function load(languages, saved) {
  const store = saved ? { idioma: saved } : {};
  const ctx = { console, URLSearchParams, navigator: { languages }, localStorage: { getItem: (k) => store[k] ?? null },
                document: { addEventListener() {} } };
  return vm.runInNewContext(src, ctx);
}

let m = load(['fr-CA', 'en']);
assert.equal(m.LANG, 'fr');
assert.equal(m.t('ORDER.YOURS', 'Ana', '$5.00'), 'Votre part (Ana) : $5.00');
assert.equal(m.tServer({ body: '¡Hola, Ana!…', msg: 'key=CUSTOMER_REGISTERED&arg=Ana' }), 'Bonjour Ana ! Vous êtes enregistré sur cette addition.');
assert.equal(m.tServer({ body: '…', msg: 'key=RENAMED&arg=Luis%20(2)%20%26%201%2B1' }), 'Fait : ce que vous avez commandé est maintenant au nom de Luis (2) & 1+1.');
assert.equal(m.tServer({ body: 'Algo nuevo del servidor', msg: 'key=ALGO_NUEVO' }), 'Algo nuevo del servidor'); // clave que no conoce
assert.equal(m.tServer({ body: 'Sin conexión', msg: null }), 'Sin conexión');
assert.equal(load(['zh-CN']).LANG, 'zh');
assert.equal(load(['de-DE']).LANG, 'es');
assert.equal(load(['es-MX']).t('MENU.ALL'), 'Todo');
assert.equal(load(['en-US'], 'pt').LANG, 'pt'); // lo elegido a mano gana al idioma del teléfono

// Cada idioma tiene las mismas claves que el español y los mismos {n} en cada texto.
const holes = (s) => (s.match(/\{\d\}/g) || []).sort().join();
for (const l of LANGS) {
  assert.deepEqual(Object.keys(m.TEXTS[l]).sort(), Object.keys(m.TEXTS.es).sort(), `i18n/${l}.js no tiene las mismas claves`);
  for (const [k, es] of Object.entries(m.TEXTS.es)) assert.equal(holes(m.TEXTS[l][k]), holes(es), `${l} ${k}: {n} distintos`);
}

// Claves usadas en la página y en los scripts.
const used = [...(web('app.js') + web('games.js')).matchAll(/\bt\('([A-Z0-9_.]+)'/g)].map((x) => x[1])
  .concat([...web('index.html').matchAll(/data-i18n(?:-[a-z-]+)?="([^"]+)"/g)].map((x) => x[1]));
for (const k of used) assert.ok(k in m.TEXTS.es, `falta la clave ${k} en i18n/es.js`);

// Avisos que el POS manda al menú web (CustomerApi y parseOrder): cada clave debe tener texto.
const cpp = ['src/services/CustomerApi.cpp', 'src/database/RestaurantRepository.cpp']
  .map((f) => fs.readFileSync(path.join(root, f), 'utf8')).join('\n');
const sent = [...cpp.matchAll(/(?:text|OrderProblem\{)\(?\d*,? ?"([A-Z][A-Z0-9_]+)"/g)].map((x) => x[1]);
assert.ok(sent.length > 40, 'no se encontraron los avisos del POS');
for (const k of sent) assert.ok('POS.' + k in m.TEXTS.es, `el POS manda ${k} y la web no lo traduce (falta POS.${k})`);
console.log('ok');

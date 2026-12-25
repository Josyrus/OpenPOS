// Textos del programa: toda clave usada en src/ tiene texto en cada translations/openpos_<idioma>.ts, con los mismos %1.
// Uso: node translations_test.js <carpeta del proyecto>
const fs = require('fs'), path = require('path'), assert = require('assert');
const root = process.argv[2];
const LANGS = ['es', 'en', 'pt', 'fr', 'zh_CN'];
const texts = {};
for (const l of LANGS) {
  const xml = fs.readFileSync(path.join(root, `translations/openpos_${l}.ts`), 'utf8');
  texts[l] = {};
  for (const [, message] of xml.matchAll(/<message>([\s\S]*?)<\/message>/g)) {
    if (/type="(vanished|obsolete)"/.test(message)) continue;
    const key = message.match(/<source>([\s\S]*?)<\/source>/)[1];
    assert.match(key, /^[a-z][a-z0-9_]*$/, `"${key}" no es una clave: en el código va seccion_nombre, y el texto en los .ts`);
    assert.ok(!/type="unfinished"/.test(message), `${l}: ${key} sin traducir`);
    texts[l][key] = message.match(/<translation>([\s\S]*?)<\/translation>/)?.[1];
    assert.ok(texts[l][key], `${l}: ${key} está vacía`);
  }
}
const holes = (s) => [...new Set(s.match(/%\d/g) || [])].sort().join();
for (const l of LANGS) {
  assert.deepEqual(Object.keys(texts[l]).sort(), Object.keys(texts.es).sort(), `openpos_${l}.ts no tiene las mismas claves que el español`);
  for (const [k, es] of Object.entries(texts.es))
    if (!(l === 'zh_CN' && k === 'sell_next_product_piece')) // %2 es la "s" del plural: en chino no hay
      assert.equal(holes(texts[l][k]), holes(es), `${l} ${k}: %n distintos`);
}
const used = new Set();
const call = /\btr\(\s*"([^"]*)"|(?:QT_TRANSLATE_NOOP|::translate)\(\s*"QObject"\s*,\s*"([^"]*)"/g;
for (const f of fs.readdirSync(path.join(root, 'src'), { recursive: true }))
  if (/\.(cpp|h)$/.test(f) && !f.startsWith('third_party'))
    for (const m of fs.readFileSync(path.join(root, 'src', f), 'utf8').matchAll(call)) used.add(m[1] ?? m[2]);
assert.ok(used.size > 1000, 'no se encontraron los textos del código');
for (const k of used) assert.ok(k in texts.es, `falta la clave ${k} en openpos_es.ts`);
for (const k in texts.es) assert.ok(used.has(k), `la clave ${k} ya no se usa: corre update_translations y quítala`);
// Lo que se guarda en la base se reconoce por su texto en pantalla (StoredText.h): no puede haber dos iguales.
const stored = fs.readFileSync(path.join(root, 'src/models/StoredText.h'), 'utf8');
for (const list of ['Roles', 'Reasons']) {
  const keys = [...stored.split(`Phrase ${list}[]`)[1].split('};')[0].matchAll(/"QObject", "([^"]*)"/g)].map((x) => x[1]);
  assert.ok(keys.length >= 5, `no se encontró la lista ${list}`);
  for (const l of LANGS) assert.equal(new Set(keys.map((k) => texts[l][k])).size, keys.length, `${l}: dos textos iguales en ${list}`);
}
// Las notas del Release salen de la lista News: si cambia su forma, que falle aquí y no al publicar.
const news = fs.readFileSync(path.join(root, 'src/ui/WhatsNew.cpp'), 'utf8').match(/\{"([\d.]+)", "/)[1];
const notes = require('child_process').execFileSync(process.execPath, [path.join(root, 'scripts/release_notes.js'), news], { encoding: 'utf8' });
assert.match(notes, /^## Novedades\n\n### .+\n- /, 'release_notes.js no encontró las novedades');
console.log('ok');

// Notas del Release en GitHub: las novedades de esa versión en la lista News de src/ui/WhatsNew.cpp, con su texto en español.
// Uso: node scripts/release_notes.js 1.1.0     (sin novedades para esa versión no escribe nada)
const fs = require('fs'), path = require('path');
const root = path.join(__dirname, '..');
const read = (f) => fs.readFileSync(path.join(root, f), 'utf8').replace(/\r/g, ''); // en Windows git pone CRLF
const ts = read('translations/openpos_es.ts');
const text = (key) => {
  const found = ts.match(new RegExp(`<source>${key}</source>\\s*<translation>([\\s\\S]*?)</translation>`));
  if (!found) throw new Error(`falta el texto de ${key}`);
  return found[1].replace(/&apos;/g, "'").replace(/&quot;/g, '"').replace(/&lt;/g, '<').replace(/&gt;/g, '>').replace(/&amp;/g, '&');
};
const page = /^\s*\{"([\d.]+)", "[^"]*", QT_TRANSLATE_NOOP\("QObject", "(\w+)"\), QT_TRANSLATE_NOOP\("QObject", "(\w+)"\)/gm;
const pages = [...read('src/ui/WhatsNew.cpp').matchAll(page)].map(([, version, title, body]) => ({ version, title, body }));
if (!pages.length) throw new Error('no se pudo leer la lista News de WhatsNew.cpp');
const mine = pages.filter((p) => p.version === process.argv[2]);
if (mine.length)
  console.log('## Novedades\n\n' + mine.map((p) => `### ${text(p.title)}\n${text(p.body).split('\n').map((l) => `- ${l}`).join('\n')}`).join('\n\n') + '\n');

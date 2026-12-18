// Idiomas del menú web. Se elige solo con el idioma del teléfono; el cliente lo cambia en el selector de arriba
// (se guarda en este teléfono). Cada texto tiene una clave (MENU.ALL, ORDER.SEND…) y su texto en i18n/<idioma>.js;
// los avisos del POS llegan con su clave en la cabecera X-Msg y se buscan como POS.<CLAVE>.
// Lo que escribe el restaurante (platillos, categorías, frases y personajes propios) no se traduce.
'use strict';

const LANGS = { es: 'Español', en: 'English', pt: 'Português', fr: 'Français', zh: '中文' };
const LANG = (() => {
  const saved = localStorage.getItem('idioma');
  if (LANGS[saved]) return saved;
  for (const l of navigator.languages || [navigator.language || '']) {
    const code = String(l).slice(0, 2).toLowerCase();
    if (LANGS[code]) return code;
  }
  return 'es';
})();

const TEXTS = {}; // TEXTS.es, TEXTS.en…: los llena cada archivo de i18n/

// Texto de `key` en el idioma elegido; {0}, {1}… se cambian por args. Si falta, el español; si tampoco, la clave.
function t(key, ...args) {
  const text = TEXTS[LANG]?.[key] ?? TEXTS.es?.[key];
  if (text === undefined) console.warn('i18n: falta la clave', key);
  return (text ?? key).replace(/\{(\d)\}/g, (_, i) => String(args[i]));
}

// Aviso del POS (respuesta de api()): "X-Msg: key=CLAVE&arg=…" trae la clave y sus datos; sin cabecera o con
// una clave que esta página no conoce, se muestra el texto que mandó el POS (en español).
function tServer(reply) {
  if (!reply.msg) return reply.body;
  const params = new URLSearchParams(reply.msg);
  const key = 'POS.' + params.get('key');
  return key in (TEXTS[LANG] || {}) ? t(key, ...params.getAll('arg')) : reply.body;
}

// Textos fijos de index.html: data-i18n="CLAVE" cambia el texto; data-i18n-placeholder / -aria-label, ese atributo.
function translatePage() {
  document.documentElement.lang = LANG === 'zh' ? 'zh-CN' : LANG;
  document.title = t('PAGE.TITLE');
  for (const e of document.querySelectorAll('[data-i18n]')) e.textContent = t(e.dataset.i18n);
  for (const attr of ['placeholder', 'aria-label']) {
    for (const e of document.querySelectorAll(`[data-i18n-${attr}]`)) e.setAttribute(attr, t(e.getAttribute(`data-i18n-${attr}`)));
  }
  const select = document.getElementById('lang');
  for (const [code, name] of Object.entries(LANGS)) select.append(new Option(name, code, false, code === LANG));
  // Elegido a mano: se guarda en este teléfono y vuelve a cargar (el pedido sin enviar sigue en sessionStorage).
  select.addEventListener('change', () => { localStorage.setItem('idioma', select.value); location.reload(); });
}
// Después de cargar i18n/*.js y antes de que arranque app.js (su listener se registra después).
document.addEventListener('DOMContentLoaded', translatePage);

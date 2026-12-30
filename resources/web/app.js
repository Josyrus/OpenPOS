// Menú web de la mesa. Todo el texto que viene del servidor se pone con textContent (nunca como HTML).
'use strict';

const params = new URLSearchParams(location.search);
const auth = 'mesa=' + encodeURIComponent(params.get('mesa') || '') + '&k=' + encodeURIComponent(params.get('k') || '');
const cartKey = 'carrito-' + params.get('mesa');
const visitKey = 'visita-' + params.get('mesa'); // código de la visita: con él se califica un rato después de cobrar
const browse = !params.get('mesa'); // modo tienda: sin mesa, el menú solo se consulta y se pide en el mostrador
const $ = (id) => document.getElementById(id);
const money = (v) => '$' + Number(v).toFixed(2);
const priceOf = (p) => money(p.price) + (p.kg ? '/kg' : p.l ? '/L' : '');

let menu = [];
let category = '';
let table = null;
let cart = JSON.parse(sessionStorage.getItem(cartKey) || '[]'); // [{code, title, qty, note}]
let stars = 0;
// Nombre de este teléfono en la cuenta: va en cada platillo que pide; sin escribir uno, "Teléfono 123".
let diner = localStorage.getItem('comensal') || t('ORDER.PHONE') + ' ' + (100 + Math.floor(Math.random() * 900));
localStorage.setItem('comensal', diner);

function el(tag, text, cls) {
  const e = document.createElement(tag);
  if (text !== undefined) e.textContent = text;
  if (cls) e.className = cls;
  return e;
}

let toastTimer;
function toast(message, error) {
  const t = $('toast');
  t.textContent = message;
  t.className = 'toast' + (error ? ' error' : '');
  t.hidden = false;
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => { t.hidden = true; }, error ? 4000 : 2500);
}

async function api(path, options) {
  try {
    const v = localStorage.getItem(visitKey);
    const r = await fetch(path + (path.includes('?') ? '&' : '?') + auth + (v ? '&v=' + encodeURIComponent(v) : ''), options);
    const body = await r.text();
    return { ok: r.ok, status: r.status, body, msg: r.headers.get('X-Msg') };
  } catch (e) {
    return { ok: false, status: 0, body: t('COMMON.NO_CONNECTION') };
  }
}

async function post(path, data) {
  const r = await api(path, { method: 'POST', body: data === undefined ? '' : JSON.stringify(data) });
  toast(tServer(r), !r.ok);
  refreshTable();
  return r.ok;
}

function saveCart() {
  sessionStorage.setItem(cartKey, JSON.stringify(cart));
  const n = cart.reduce((s, l) => s + l.qty, 0);
  $('cart-count').textContent = n ? '· ' + n : '';
  $('cart-fab').classList.toggle('has-items', n > 0);
  renderCart();
}

function addToCart(item, qty) {
  const line = cart.find((l) => l.code === item.code && !l.note);
  if (line) line.qty = Math.min(99, line.qty + qty);
  else cart.push({ code: item.code, title: item.title, qty: Math.min(99, qty), note: '' });
  saveCart();
  renderProducts();
  toast(t('ORDER.ADDED', qty, item.title));
}

// Paneles (platillo y pedido): <dialog> modal que entra deslizándose; Esc o tocar fuera lo cierran.
function openPanel(d) {
  d.showModal();
  requestAnimationFrame(() => requestAnimationFrame(() => d.classList.add('in')));
}
function closePanel(d) {
  if (!d.open) return;
  d.classList.remove('in');
  setTimeout(() => d.close(), 260); // lo que dura la animación de salida
}

function renderCategories() {
  const nav = $('categories');
  nav.replaceChildren();
  const cats = [...new Set(menu.map((p) => p.category).filter(Boolean))];
  if (!cats.length) return;
  for (const c of [''].concat(cats)) {
    const b = el('button', c || t('MENU.ALL'));
    b.setAttribute('aria-pressed', String(c === category));
    b.addEventListener('click', () => { category = c; renderCategories(); renderProducts(); });
    nav.append(b);
  }
}

// Cada categoría es una lista que se abre y se cierra; cada platillo, un renglón completo con nombre, precio y
// descripción. Al tocarlo sube el panel del platillo.
const collapsed = new Set(); // categorías que el cliente cerró
function renderProducts() {
  const list = $('products');
  list.replaceChildren();
  const order = [...new Set(menu.map((p) => p.category || ''))];
  for (const cat of order) {
    if (category && cat !== category) continue;
    const items = menu.filter((p) => (p.category || '') === cat);
    const group = el('details', undefined, 'group');
    group.open = !collapsed.has(cat) || !!category;
    const summary = el('summary');
    summary.append(el('span', cat || t('PAGE.TITLE')), el('span', String(items.length), 'count'));
    group.append(summary);
    group.addEventListener('toggle', () => { if (group.open) collapsed.delete(cat); else collapsed.add(cat); });
    for (const p of items) {
      const row = el('button', undefined, 'item');
      const n = cart.filter((l) => l.code === p.code).reduce((s, l) => s + l.qty, 0);
      const top = el('span', undefined, 'item-top');
      top.append(el('strong', p.title), el('span', priceOf(p), 'price'));
      row.append(top);
      if (p.description) row.append(el('span', p.description, 'desc'));
      if (n) row.append(el('span', t('MENU.IN_ORDER', n), 'badge'));
      row.setAttribute('aria-label', [p.title, priceOf(p), p.description, n && t('MENU.YOU_HAVE', n)].filter(Boolean).join(', ') +
        '. ' + t('MENU.SEE_DETAILS'));
      row.addEventListener('click', () => openProduct(p));
      group.append(row);
    }
    list.append(group);
  }
}

// El visor (1 MB) se descarga la primera vez que alguien abre un platillo con modelo 3D, no al abrir el menú.
let viewerLoaded = null;
let sheetProduct = null, sheetQty = 1;
function setSheetQty(q) {
  sheetQty = Math.max(1, Math.min(99, q));
  $('sheet-qty').textContent = String(sheetQty);
  $('sheet-add').textContent = t('PRODUCT.ADD_TOTAL', sheetQty, money(sheetQty * sheetProduct.price));
}
async function openProduct(p) {
  sheetProduct = p;
  $('sheet-title').textContent = p.title + (browse ? ' · ' + priceOf(p) : ''); // con mesa, el precio va en "Agregar"
  $('sheet-desc').textContent = p.description || '';
  setSheetQty(1);
  const stage = $('sheet-stage');
  stage.replaceChildren();
  $('sheet-hint').hidden = !p.model;
  if (p.img && !p.model) {
    const img = el('img');
    img.src = '/img?code=' + encodeURIComponent(p.code);
    img.alt = p.title;
    stage.append(img);
  }
  stage.hidden = !p.img && !p.model;
  openPanel($('sheet'));
  if (!p.model) return;
  stage.append(el('p', t('PRODUCT.MODEL_LOADING'), 'hint center'));
  viewerLoaded = viewerLoaded || import('/vendor/model-viewer.min.js');
  try { await viewerLoaded; } catch (e) { viewerLoaded = null; stage.replaceChildren(el('p', t('PRODUCT.MODEL_VIEWER_FAILED'), 'hint center')); return; }
  if (sheetProduct !== p) return; // ya abrió otro
  const mv = document.createElement('model-viewer');
  mv.setAttribute('src', '/modelo?code=' + encodeURIComponent(p.code));
  mv.setAttribute('alt', t('PRODUCT.MODEL_LABEL', p.title));
  mv.setAttribute('camera-controls', '');
  mv.setAttribute('auto-rotate', '');
  mv.setAttribute('touch-action', 'pan-y');
  mv.addEventListener('error', () => stage.replaceChildren(el('p', t('PRODUCT.MODEL_FAILED'), 'hint center')));
  stage.replaceChildren(mv);
}

function renderCart() {
  const ul = $('cart');
  ul.replaceChildren();
  cart.forEach((line, i) => {
    const li = el('li');
    const top = el('div', undefined, 'top');
    top.append(el('span', line.title));
    const minus = el('button', '−');
    minus.setAttribute('aria-label', t('ORDER.REMOVE_ONE', line.title));
    minus.addEventListener('click', () => {
      if (line.qty > 1) line.qty--; else cart.splice(i, 1);
      saveCart(); renderProducts();
    });
    const plus = el('button', '+');
    plus.setAttribute('aria-label', t('ORDER.ADD_ONE', line.title));
    plus.addEventListener('click', () => { line.qty = Math.min(99, line.qty + 1); saveCart(); renderProducts(); });
    top.append(minus, el('span', String(line.qty), 'qty'), plus);
    const note = el('input');
    note.maxLength = 100;
    note.placeholder = t('ORDER.NOTE_PLACEHOLDER');
    note.setAttribute('aria-label', t('ORDER.NOTE_LABEL', line.title));
    note.value = line.note;
    note.addEventListener('change', () => { line.note = note.value.trim(); sessionStorage.setItem(cartKey, JSON.stringify(cart)); });
    li.append(top, note);
    ul.append(li);
  });
  $('cart-empty').hidden = cart.length > 0;
  $('send-order').hidden = cart.length === 0;
}

// Diseño elegido en Configuración; uno desconocido se queda en el clásico.
function setDesign(name) {
  document.body.dataset.design = ['elegante', 'dibujado', 'barra', 'naranja'].includes(name) ? name : 'clasico';
}

function renderTable() {
  if (!table) return;
  document.title = table.store + ' · ' + table.table;
  $('store').textContent = table.store;
  setDesign(table.design);
  $('table').textContent = table.table;
  $('waiter').hidden = !table.waiter;
  $('waiter-name').textContent = table.waiter;
  const photo = $('waiter-photo');
  if (table.waiterPhoto) {
    const src = '/api/mesero-foto?' + auth + '&w=' + encodeURIComponent(table.waiter); // cambia de mesero: otra foto
    if (photo.getAttribute('src') !== src) photo.src = src;
    photo.alt = t('PRODUCT.PHOTO_OF', table.waiter);
  }
  photo.hidden = !table.waiterPhoto;

  const notice = $('notice');
  notice.hidden = table.open;
  // Sin mesero se puede pedir igual: el POS guarda el pedido en la mesa y se lo pasa al mesero que la tome.
  const w = table.waitingItems || 0;
  notice.textContent = w ? t(w === 1 ? 'ORDER.QUEUED_ONE' : 'ORDER.QUEUED_MANY', w)
                         : t('ORDER.QUEUED_EMPTY');
  $('send-order').textContent = table.open ? t('ORDER.SEND') : t('ORDER.SEND_QUEUED');

  const consumed = $('consumed');
  consumed.replaceChildren();
  for (const it of table.items) {
    const li = el('li', it.qty + ' × ' + it.title + '   ' + money(it.qty * it.price) + (it.diner ? ' · ' + it.diner : ''));
    if (it.note) li.append(el('div', it.note, 'hint'));
    consumed.append(li);
  }
  if (!table.items.length) consumed.append(el('li', t('ORDER.NOTHING_YET'), 'hint'));
  const mine = table.items.filter((it) => it.diner === diner).reduce((s, it) => s + it.qty * it.price, 0);
  $('my-total').hidden = !mine;
  $('my-total').textContent = t('ORDER.YOURS', diner, money(mine));
  // Lo preordenado suma (no ver $0 con pedido), pero aparte: se cobra cuando el mesero lo confirma.
  const unconfirmed = table.pendingTotal || 0;
  $('total').textContent = money(table.total + unconfirmed) + (unconfirmed ? ' (' + t('ORDER.PENDING_COUNT', money(unconfirmed)) + ')' : '');

  renderPreorders();
  const names = { complementos: t('SERVICE.KIND_EXTRAS'), platos: t('SERVICE.KIND_PLATES') };
  const service = table.pending.filter((k) => names[k]).map((k) => names[k]);
  $('service-status').textContent = (service.length ? t('SERVICE.NOTIFIED', service.join(', ')) + ' ' : '') +
    (table.status === 'cuenta' ? t('SERVICE.BILL_ALREADY_ASKED') : '');

  // Un solo nombre por teléfono: el cliente frecuente queda a nombre de su cliente, sin otro campo de nombre.
  // Registrado sin mesero: queda pendiente hasta que el mesero lo confirme al tomar su pedido.
  const who = table.customer || table.customerPending;
  const isCustomer = !!who && who === diner;
  $('customer-form').hidden = !!who;
  $('diner-form').hidden = isCustomer;
  $('customer-done').hidden = !isCustomer;
  $('customer-done').textContent = t(table.customer ? 'CUSTOMER.REGISTERED_AS' : 'CUSTOMER.PENDING_AS', diner);

  $('rate-tab').hidden = !table.rateWaiter; // también un rato después de cobrar (tiempo de gracia)
  $('games-tab').hidden = !(table.games.truth || table.games.guess);
  Games.render($('tab-games'), table.games, characters, prompts);
  $('rate-title').textContent = t('RATE.QUESTION', table.rateWaiter || t('RATE.YOUR_WAITER'));
  $('rate-form').hidden = table.rated;
  $('rated').hidden = !table.rated;
}

async function setDiner(name) {
  const before = diner;
  diner = name.trim().replace(/\s+/g, ' ').slice(0, 20) || diner;
  $('diner').value = diner;
  localStorage.setItem('comensal', diner);
  // Lo que ya pidió con el nombre anterior (y falta cobrar) también pasa al nuevo.
  if (diner !== before) await post('/api/nombre?de=' + encodeURIComponent(before) + '&a=' + encodeURIComponent(diner));
  else if (table) renderTable();
}

let characters = []; // personajes con foto del juego; se leen al abrir el menú
let prompts = { verdad: [], reto: [] }; // frases de Verdad o reto del restaurante; vacías = las de fábrica
async function loadGames() {
  const r = await api('/api/personajes');
  if (r.ok) characters = JSON.parse(r.body).map((c) => ({ name: c.name, photo: '/personaje-foto?id=' + c.id }));
  const t = await api('/api/retos');
  if (t.ok) prompts = JSON.parse(t.body);
}

async function refreshTable() {
  const r = await api('/api/mesa');
  if (r.ok) {
    table = JSON.parse(r.body);
    if (table.visitKey) localStorage.setItem(visitKey, table.visitKey); // sobrevive a cerrar la pestaña
    renderTable();
  }
  else if (r.status === 403) { $('notice').hidden = false; $('notice').textContent = tServer(r); }
}

// Pedidos enviados que el mesero no ha confirmado (o en espera de mesero): se pueden quitar platillos o cancelar.
function renderPreorders() {
  const list = table.preorders || [];
  $('waiting').hidden = !list.length;
  const box = $('preorders');
  box.replaceChildren();
  for (const p of list) {
    const ul = el('ul', undefined, 'lines');
    p.lines.forEach((l, i) => {
      const li = el('li');
      const top = el('div', undefined, 'top');
      top.append(el('span', l.qty + ' × ' + (l.gone ? t('ORDER.ITEM_GONE') : l.title) + (l.diner ? ' · ' + l.diner : '')));
      const remove = el('button', t('ORDER.REMOVE'));
      remove.setAttribute('aria-label', t('ORDER.REMOVE_LABEL', l.title));
      remove.addEventListener('click', () => cancelPreorder(p, i));
      top.append(remove);
      li.append(top);
      if (l.note) li.append(el('div', l.note, 'hint'));
      ul.append(li);
    });
    const all = el('button', t('ORDER.CANCEL'), 'wide');
    all.addEventListener('click', () => cancelPreorder(p, -1));
    box.append(ul, all);
  }
}

async function cancelPreorder(p, line) {
  if (!confirm(line < 0 ? t('ORDER.CANCEL_CONFIRM') : t('ORDER.REMOVE_CONFIRM', p.lines[line].title))) return;
  // "de": cuántos renglones veía; si otro teléfono de la mesa ya lo cambió, el POS no quita el equivocado.
  await post('/api/cancelar?id=' + p.id + (line >= 0 ? '&linea=' + line + '&de=' + p.lines.length : ''));
}

async function sendOrder() {
  const lines = cart.map((l) => ({ code: l.code, qty: l.qty, note: l.note, diner }));
  if (await post('/api/preorden', lines)) { cart = []; saveCart(); renderProducts(); closePanel($('order')); }
}

function showTab(name) {
  for (const b of document.querySelectorAll('.tabs button')) {
    if (b.dataset.tab === name) b.setAttribute('aria-current', 'page'); else b.removeAttribute('aria-current');
  }
  for (const t of ['menu', 'service', 'games', 'rate']) $('tab-' + t).hidden = t !== name;
  $('cart-fab').hidden = name !== 'menu'; // el pedido se arma desde el menú
  window.scrollTo(0, 0);
}

document.addEventListener('DOMContentLoaded', async () => {
  for (const b of document.querySelectorAll('.tabs button')) b.addEventListener('click', () => showTab(b.dataset.tab));

  $('send-order').addEventListener('click', sendOrder);
  $('diner').value = diner;
  $('diner').addEventListener('change', () => setDiner($('diner').value));
  $('send-customer').addEventListener('click', async () => {
    const n = $('customer-number').value.trim(), tel = $('customer-phone').value.trim();
    if (!n) return toast(t('CUSTOMER.NUMBER_MISSING'), true);
    if (!/^\d{4}$/.test(tel)) return toast(t('CUSTOMER.PHONE_MISSING'), true);
    // diner: si cobran por separado, su descuento es solo para lo que pidió este teléfono.
    if (await post('/api/cliente?numero=' + encodeURIComponent(n) + '&tel=' + encodeURIComponent(tel) + '&diner=' + encodeURIComponent(diner))) {
      $('customer-number').value = ''; $('customer-phone').value = '';
      await refreshTable();
      const who = table && (table.customer || table.customerPending);
      if (who) await setDiner(who); // su nombre de cliente reemplaza al que escribió
    }
  });
  for (const b of document.querySelectorAll('[data-service]')) {
    b.addEventListener('click', async () => {
      const kind = b.dataset.service;
      if (kind === 'cuenta' && !confirm(t('SERVICE.ASK_BILL_CONFIRM'))) return;
      const note = kind === 'complementos' ? '&nota=' + encodeURIComponent($('extras-note').value.trim()) : '';
      if (await post('/api/servicio?tipo=' + kind + note) && kind === 'complementos') $('extras-note').value = '';
    });
  }
  for (const b of document.querySelectorAll('[data-stars]')) {
    b.addEventListener('click', () => {
      stars = Number(b.dataset.stars);
      for (const s of document.querySelectorAll('[data-stars]')) {
        s.classList.toggle('on', Number(s.dataset.stars) <= stars);
        s.setAttribute('aria-checked', String(Number(s.dataset.stars) === stars));
      }
      $('send-rate').disabled = false;
    });
  }
  for (const d of [$('sheet'), $('order')]) {
    d.addEventListener('cancel', (e) => { e.preventDefault(); closePanel(d); }); // Esc: con animación
    d.addEventListener('click', (e) => { if (e.target === d) closePanel(d); }); // tocar fuera del panel
  }
  $('sheet-close').addEventListener('click', () => closePanel($('sheet')));
  $('order-close').addEventListener('click', () => closePanel($('order')));
  $('sheet').addEventListener('close', () => { $('sheet-stage').replaceChildren(); sheetProduct = null; }); // libera el modelo
  $('sheet-minus').addEventListener('click', () => setSheetQty(sheetQty - 1));
  $('sheet-plus').addEventListener('click', () => setSheetQty(sheetQty + 1));
  $('sheet-add').addEventListener('click', () => { addToCart(sheetProduct, sheetQty); closePanel($('sheet')); });
  $('cart-fab').addEventListener('click', () => openPanel($('order')));
  $('comment').addEventListener('input', () => { $('comment-count').textContent = $('comment').value.length; });
  $('send-rate').addEventListener('click', () => post('/api/calificar', { stars, comment: $('comment').value.trim() }));

  if (browse) {
    for (const e of [document.querySelector('.tabs'), $('cart-fab'), document.querySelector('.sheet-buy')]) e.hidden = true;
    const local = await api('/api/local');
    if (local.ok) {
      const store = JSON.parse(local.body);
      document.title = $('store').textContent = store.store;
      setDesign(store.design);
    }
  }
  const r = await api('/api/menu');
  if (r.ok) { menu = JSON.parse(r.body); renderCategories(); renderProducts(); }
  else if (browse) { $('notice').hidden = false; $('notice').textContent = tServer(r); }
  else toast(tServer(r), true);
  if (browse) return;
  saveCart();
  await loadGames();
  refreshTable();
  setInterval(refreshTable, 8000);
});

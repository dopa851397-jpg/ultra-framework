// hello-html — تفاعل الصفحة. لا يعتمد على أي مكتبة خارجية.
'use strict';

const $ = (sel, root) => (root || document).querySelector(sel);
const $$ = (sel, root) => Array.from((root || document).querySelectorAll(sel));

// ---------- الوضع الليلي/النهاري ----------
(function initTheme() {
  const btn = $('#theme-toggle');
  let saved = null;
  try { saved = window.localStorage ? window.localStorage.getItem('ultra-theme') : null; } catch (_) { /* file:// أو وضع خاص */ }
  const apply = (dark) => {
    document.documentElement.setAttribute('data-theme', dark ? 'dark' : 'light');
    btn.setAttribute('aria-pressed', String(dark));
    btn.textContent = dark ? 'نهاري' : 'داكن';
  };
  apply(saved === 'dark');
  btn.addEventListener('click', () => {
    const dark = document.documentElement.getAttribute('data-theme') !== 'dark';
    apply(dark);
    try { window.localStorage && window.localStorage.setItem('ultra-theme', dark ? 'dark' : 'light'); } catch (_) { /* تجاهل */ }
  });
})();

// ---------- العدّاد ----------
(function initCounter() {
  const out = $('#count');
  const dec = $('#dec');
  const inc = $('#inc');
  const reset = $('#reset');
  let value = 0;
  const render = () => { out.textContent = String(value); };
  inc.addEventListener('click', () => { value += 1; render(); });
  dec.addEventListener('click', () => { value -= 1; render(); });
  reset.addEventListener('click', () => { value = 0; render(); });
  out.addEventListener('dblclick', () => { value += 10; render(); });
  render();
})();

// ---------- قراءة حجم الـ viewport (حدث resize) ----------
(function initResizeReadout() {
  const out = $('#viewport-size');
  const update = () => { out.textContent = window.innerWidth + '×' + window.innerHeight + ' px'; };
  window.addEventListener('resize', update);
  update();
})();

// ---------- قائمة الملاحظات (DOM manipulation) ----------
(function initNotes() {
  const form = $('#note-form');
  const input = $('#note-input');
  const left = $('#chars-left');
  const list = $('#note-list');
  const MAX = 140;
  const updateLeft = () => { left.textContent = String(MAX - input.value.length); };
  input.addEventListener('input', updateLeft);
  updateLeft();

  const seed = ['Blink يبني DOM حقيقيًا', 'V8 يشغّل هذه الشيفرة', 'Ultra تملك النافذة والأحداث'];
  const addNote = (text) => {
    const li = document.createElement('li');
    li.className = 'note-item';
    const span = document.createElement('span');
    span.textContent = text;
    const del = document.createElement('button');
    del.type = 'button';
    del.textContent = '✕';
    del.setAttribute('aria-label', 'احذف الملاحظة');
    del.addEventListener('click', () => { list.removeChild(li); });
    li.appendChild(span);
    li.appendChild(del);
    list.appendChild(li);
  };
  seed.forEach(addNote);

  form.addEventListener('submit', (ev) => {
    ev.preventDefault();
    const text = input.value.trim();
    if (!text) return;
    addNote(text);
    input.value = '';
    updateLeft();
    input.focus();
  });
})();

// ---------- fetch() محلي (assets/data.json) ----------
(function initMetaFetch() {
  const btn = $('#load-meta');
  const out = $('#meta-out');
  btn.addEventListener('click', async () => {
    out.textContent = 'جارٍ التحميل…';
    try {
      const res = await fetch('assets/data.json', { cache: 'no-store' });
      if (!res.ok) throw new Error('HTTP ' + res.status);
      const data = await res.json();
      out.textContent = JSON.stringify(data, null, 2);
    } catch (err) {
      out.textContent = 'فشل fetch: ' + (err && err.message ? err.message : String(err));
    }
  });
})();

// ---------- requestAnimationFrame + Canvas ----------
(function initOrbit() {
  const canvas = $('#orbit');
  const ctx2d = canvas.getContext('2d');
  if (!ctx2d) return;
  let angle = 0;
  const render = () => {
    const w = canvas.width, h = canvas.height;
    ctx2d.clearRect(0, 0, w, h);
    ctx2d.strokeStyle = '#2b3563';
    ctx2d.lineWidth = 3;
    ctx2d.beginPath();
    ctx2d.ellipse(w / 2, h / 2, 110, 46, 0, 0, Math.PI * 2);
    ctx2d.stroke();
    const x = w / 2 + Math.cos(angle) * 110;
    const y = h / 2 + Math.sin(angle) * 46;
    ctx2d.fillStyle = '#2ee0b0';
    ctx2d.beginPath();
    ctx2d.arc(x, y, 12, 0, Math.PI * 2);
    ctx2d.fill();
    angle += 0.02;
    window.requestAnimationFrame(render);
  };
  window.requestAnimationFrame(render);
})();

// ---------- ساعة حية (setInterval) ----------
(function initClock() {
  const el = $('#clock');
  const tick = () => { el.textContent = new Date().toLocaleTimeString('en-GB'); };
  window.setInterval(tick, 1000);
  tick();
})();

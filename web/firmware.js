// 펌웨어 탭 — 배포된 판을 골라 변경사항을 보고 보드에 굽는다.
//
//   1. 시리얼 포트를 1200bps 로 열었다 닫는다 -> 보드가 업데이트 모드(BOOTSEL)로 다시 뜬다
//      (flash.py 와 같은 길이다. v1.0.0 부터 모든 판이 알아듣는다)
//   2. 업데이트 모드의 보드에 WebUSB 로 쓴다 (picoboot.js)
//
// ★ 장치 선택 창이 두 번 뜬다. 브라우저 규칙이라 없앨 수 없다.
//   창은 **누른 직후에만** 띄울 수 있어서 버튼도 두 번 누르게 된다. 한 번 허락한
//   보드는 브라우저가 기억하므로 다음부터는 이어서 끝까지 간다.
//
// 릴리스 목록과 파일은 배포할 때 firmware/ 에 복사해 둔 것이다 (tools/gen_releases.py).

import { Picoboot, BOOT_FILTER, parseUf2 } from './picoboot.js';
import { renderMd } from './md.js';

const $ = (id) => document.getElementById(id);
const sleep = (ms) => new Promise(r => setTimeout(r, ms));

const VID = 0x0483;
const TREE_NAME = { via: 'VIA', vial: 'Vial' };

let opt   = null;        // app.js 가 준다 — pids, isDirty, disconnect, reattach
let rels  = null;        // releases.json (새 판이 먼저)
let board = null;        // { fw, tree, pid } — 연결돼 있을 때
let phase = 'ready';     // ready -> boot(업데이트 모드에서 쓰기를 기다린다)
let busy  = false;

export async function initFirmware(o) {
  opt = o;
  $('fwSelect').onchange = render;
  for (const e of document.getElementsByName('fwTree')) e.onchange = render;
  $('fwGo').onclick      = () => run(phase === 'boot' ? writeStep : touchStep);
  $('fwAlready').onclick = () => {
    if (phase === 'boot') { phase = 'ready'; say(''); render(); return; }
    phase = 'boot';
    run(writeStep);
  };
  window.addEventListener('beforeunload', (e) => { if (busy) e.preventDefault(); });

  try {
    const r = await fetch('./firmware/releases.json', { cache: 'no-cache' });
    if (!r.ok) throw new Error(r.status);
    rels = await r.json();
  } catch {
    $('fwNow').innerHTML = '배포된 펌웨어 목록을 읽지 못했다. '
      + '<a href="https://github.com/chcbaram/qmk-link/releases" target="_blank" rel="noopener">GitHub 릴리스</a>에서 받을 수 있다.';
    return;
  }

  rels.forEach((r, i) => {
    $('fwSelect').add(new Option(`${r.tag}  (${r.date})` + (i ? '' : ' — 최신'), r.tag));
  });
  $('fwBody').style.display = '';
  render();
}

// 연결이 바뀔 때마다 app.js 가 부른다. 끊기면 null.
export function setBoard(b) {
  board = b;
  if (b) {
    phase = 'ready';
    for (const e of document.getElementsByName('fwTree')) e.checked = (e.value === b.tree);
  }
  render();
}

// ── 화면 ────────────────────────────────────────────────
function num(tag) { return tag.slice(1).split('.').reduce((v, x) => v * 1000 + Number(x), 0); }

// 보드가 말하는 버전 문자열로 릴리스를 찾는다.
// (v1.0.0 과 v1.1.0 은 문자열이 같다. v1.0.0 은 이 페이지와 말이 안 통하므로 새 쪽이 맞다)
function installed() { return board && board.fw ? rels.find(r => r.fw === board.fw) : undefined; }

function picked() {
  const rel  = rels.find(r => r.tag === $('fwSelect').value);
  const tree = [...document.getElementsByName('fwTree')].find(e => e.checked)?.value;

  return { rel, tree, file: tree && rel.files[tree] };
}

function render() {
  if (!rels) return;

  const now = installed();
  const { rel, tree, file } = picked();
  const isNew = !!board && (!board.fw || board.fw < rels[0].fw);

  $('fwNew').style.display = isNew ? '' : 'none';
  $('fwNow').textContent = !board
    ? '연결하지 않아도 업데이트할 수 있다. 연결하면 지금 버전을 보여 준다.'
    : `지금 보드 : ${TREE_NAME[board.tree]} 펌웨어 ${now ? now.tag + ' (' + board.fw + ')' : (board.fw || '버전을 모른다') + (board.fw ? ' — 배포된 판이 아니다' : '')}`
      + (isNew ? ` → 새 버전 ${rels[0].tag} 이 있다` : ' — 최신이다');

  for (const o of $('fwSelect').options) {
    const r = rels.find(x => x.tag === o.value);
    o.text = `${r.tag}  (${r.date})` + (r === rels[0] ? ' — 최신' : '') + (r === now ? ' — 지금 보드' : '');
  }

  const warn = [];
  if (num(rel.tag) < num('v1.1.0')) {
    warn.push('이 판은 키맵을 다른 자리에 둔다. 지금 키맵과 담아 둔 배열이 <b>안 보이게 된다</b> '
      + '(지워지지는 않는다. 새 판으로 올리면 돌아온다). 이 페이지의 배열 · 보드 설정도 쓸 수 없다.');
  } else if (num(rel.tag) < num('v1.3.0')) {
    warn.push('이 판에는 <b>보드 설정</b>(LED · 잠금 해제 조합)이 없다. 저장한 값은 남아 있다가 새 판에서 다시 쓰인다.');
  }
  if (board && tree && tree !== board.tree) {
    warn.push('VIA 와 Vial 은 <b>키맵을 따로 저장한다.</b> 지금 키맵은 넘어가지 않지만 지워지지도 않는다. '
      + '담아 둔 배열과 보드 설정은 같이 쓴다.');
  }
  $('fwWarn').innerHTML = warn.map(w => `<div>★ ${w}</div>`).join('');

  $('fwNotes').innerHTML = renderMd(rel.notes);
  $('fwLink').href = rel.url;
  $('fwDown').style.display = file ? '' : 'none';
  if (file) { $('fwDown').href = './' + file.path; $('fwDown').textContent = `qmk-link-${tree}.uf2 (${rel.tag}) 받기`; }

  const can = 'usb' in navigator && 'serial' in navigator;
  $('fwGo').textContent = phase === 'boot' ? '펌웨어 쓰기 (2/2)'
    : now === rel && tree === board?.tree ? '다시 굽기' : '업데이트';
  $('fwGo').disabled      = busy || !file || !can;
  $('fwAlready').disabled = busy || !file || !can;
  $('fwAlready').textContent = phase === 'boot' ? '처음으로' : '이미 업데이트 모드다';
  $('fwSelect').disabled  = busy;
  for (const e of document.getElementsByName('fwTree')) e.disabled = busy;
  if (!can)       say('이 브라우저는 여기서 굽지 못한다 — Chrome / Edge 를 쓰거나 아래 방법으로 한다.', 'bad');
  else if (!file && !busy) say('VIA 와 Vial 중 하나를 고른다.');
  else if ($('fwState').textContent.startsWith('VIA 와 Vial')) say('');
}

function say(msg, cls) { $('fwState').textContent = msg; $('fwState').className = cls || ''; }

function bar(v) {
  $('fwBar').style.display = v === null ? 'none' : '';
  if (v !== null) $('fwBar').value = v;
}

// ── 굽기 ────────────────────────────────────────────────
async function run(step) {
  if (busy) return;
  busy = true;
  render();
  try { await step(); }
  catch (e) {
    if (e.name === 'NotFoundError') {
      say(phase === 'boot' ? '장치를 고르지 않았다. 보드는 업데이트 모드로 기다리고 있다 — 다시 [펌웨어 쓰기].'
                           : '장치를 고르지 않았다.');
    } else say(e.message, 'bad');
  }
  finally { busy = false; bar(null); render(); }
}

// 파일을 받아 확인한다. ★ 보드를 건드리기 전에 끝낸다.
async function loadImage() {
  const { rel, tree, file } = picked();
  const r = await fetch('./' + file.path);
  if (!r.ok) throw new Error(`펌웨어를 받지 못했다 (${r.status})`);

  const buf  = await r.arrayBuffer();
  const hash = [...new Uint8Array(await crypto.subtle.digest('SHA-256', buf))]
    .map(v => v.toString(16).padStart(2, '0')).join('');
  if (hash !== file.sha256) throw new Error('받은 파일이 깨졌다. 새로 고치고 다시 한다.');

  return { image: parseUf2(buf), name: `${TREE_NAME[tree]} ${rel.tag}` };
}

async function touchStep() {
  if (opt.isDirty() && !confirm('저장하지 않은 배열 편집이 있다. 그대로 업데이트할까?')) return;

  // 창은 누른 직후에만 띄울 수 있다. 다른 일보다 먼저 고른다.
  const known = (await navigator.serial.getPorts()).filter(p => {
    const i = p.getInfo();
    return i.usbVendorId === VID && opt.pids.includes(i.usbProductId) && (!board || i.usbProductId === board.pid);
  });
  say('QMK-LINK 의 시리얼 포트를 고른다.');
  const port = known.length === 1 ? known[0] : await navigator.serial.requestPort({
    filters: opt.pids.map(pid => ({ usbVendorId: VID, usbProductId: pid })),
  });

  say('펌웨어를 받아 확인하는 중…');
  await loadImage();

  say('보드를 업데이트 모드로 바꾸는 중…');
  await opt.disconnect();
  if (await touch(port) !== true) {
    throw new Error('보드가 업데이트 모드로 안 바뀌었다. 시리얼 터미널이 열려 있으면 닫고 다시 하거나, '
      + 'Key1(BOOTSEL)을 누른 채 다시 꽂고 [이미 업데이트 모드다] 를 누른다.');
  }

  phase = 'boot';
  const dev = await waitBoot(4000);
  if (dev) return write(dev);

  say('보드가 업데이트 모드로 바뀌었다. [펌웨어 쓰기] 를 누르고 "RP2350 Boot" 를 고른다.');
}

// 1200bps 로 열면 보드가 그 자리에서 재부팅한다. 여는 도중에 사라지므로
// open() 의 성패가 아니라 **포트가 없어졌는지**로 판단한다.
async function touch(port) {
  let gone = false;
  const on = (e) => { if (e.target === port) gone = true; };

  navigator.serial.addEventListener('disconnect', on);
  port.addEventListener('disconnect', on);
  try {
    try { await port.open({ baudRate: 1200 }); } catch { /* 아래에서 판단한다 */ }
    for (let i = 0; i < 40 && !gone; i++) {
      await sleep(100);
      if (i === 3) port.close().catch(() => {});
    }
  } finally {
    navigator.serial.removeEventListener('disconnect', on);
    port.removeEventListener('disconnect', on);
  }
  return gone;
}

// 전에 허락한 보드면 창 없이 잡힌다.
async function waitBoot(ms) {
  for (let t = 0; t < ms; t += 200) {
    const list = (await navigator.usb.getDevices())
      .filter(d => d.vendorId === BOOT_FILTER.vendorId && d.productId === BOOT_FILTER.productId);
    if (list.length === 1) return list[0];
    await sleep(200);
  }
  return null;
}

async function writeStep() {
  say('"RP2350 Boot" 를 고른다.');
  await write(await navigator.usb.requestDevice({ filters: [BOOT_FILTER] }));
}

async function write(dev) {
  const { image, name } = await loadImage();
  const pb = new Picoboot(dev);

  try {
    await pb.open();

    // ★ BOOTSEL 의 RP2350 은 전부 똑같이 보인다. 다른 보드를 덮어쓰지 않게 한 번 본다.
    if (!await pb.hasQmkLink() &&
        !confirm('이 보드에는 qmk-link 펌웨어가 없다.\n처음 굽는 보드거나 다른 RP2350 보드다. 덮어쓸까?')) {
      say('쓰지 않았다.');
      return;
    }

    say(`${name} 쓰는 중 — 뽑지 않는다`);
    await pb.flash(image, (what, v) => {
      if (what === 'write') bar(v * 0.8); else { bar(0.8 + v * 0.2); say('쓴 것을 확인하는 중 — 뽑지 않는다'); }
    });
    await pb.reboot();
  } catch (e) {
    throw new Error(`쓰지 못했다 : ${e.message}. 보드를 다시 꽂고(안 뜨면 Key1 을 누른 채) `
      + '[펌웨어 쓰기] 를 다시 누른다. 키맵과 설정은 그대로다.');
  } finally { await pb.close(); }

  phase = 'ready';
  say(`${name} 을 구웠다. 보드가 다시 뜨는 중…`);
  const back = await opt.reattach();
  say(`${name} 을 구웠다.` + (back ? '' : ' 위의 [보드 연결] 을 누르면 이어서 쓸 수 있다.'), 'good');
}

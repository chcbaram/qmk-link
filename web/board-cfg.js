// 보드 설정 — LED 밝기 · 레이어 색 · 드래그 스크롤 · Vial 잠금 해제 조합.
//
// 펌웨어 쪽은 firmware/.../link/link_cfg.c, 명령 형식은 link_cmd.h 에 있다.
//
// ★ 움직이는 동안은 미리보기(CFG_SET, RAM)고 [저장] 을 눌러야 플래시에 간다.
//   슬라이더를 끄는 내내 플래시를 구우면 안 된다.

const CMD_CFG_GET    = 0x0B;
const CMD_CFG_SET    = 0x0C;
const CMD_CFG_CTRL   = 0x0D;
const CMD_CFG_UNLOCK = 0x0E;
const CMD_ITEM_GET   = 0x0F;
const CMD_ITEM_SET   = 0x10;
const CMD_DRAG_GET   = 0x12;
const CMD_DRAG_SET   = 0x13;

const CTRL_SAVE = 0, CTRL_REVERT = 1, CTRL_DEFAULT = 2;
const CAP_WAIT  = 1, CAP_DONE    = 2;               // link_cap_t

const VERSION_MIN = 9;                              // LED 표시를 하나씩 끄는 버전
const VERSION_DRAG = 11;                            // 드래그 스크롤
const LAYER_MAX   = 8;

const DRAG_INVERT = 0x01, DRAG_VERT = 0x02;         // link_cfg.h 의 LINK_DRAG_*

// LED 표시. ★ 순서는 link_cfg.h 의 LINK_ITEM_*, bit 는 LINK_LED_* 와 같아야 한다.
// 레이어는 색이 여덟이라 아래 "레이어 색" 줄에 따로 있다.
const ITEMS = [
  { id: 'Layer', bit: 0x04, name: '레이어',      note: '평소에 켜져 있는 색 — 아래에서 고른다', color: false },
  { id: 'Key',   bit: 0x01, name: '키 누름',     note: '누를 때 짧게', color: true },
  { id: 'Caps',  bit: 0x08, name: 'CapsLock',    note: '레이어 표시가 켜져 있으면 레이어 0 에서만', color: true },
  { id: 'NoPc',  bit: 0x10, name: 'PC 미연결',   note: '빠른 점멸', color: true },
  { id: 'NoKbd', bit: 0x20, name: '키보드 없음', note: '느린 점멸', color: true },
];
const FLAG_UNSAVED = 0x02;

const $ = (id) => document.getElementById(id);
const sleep = (ms) => new Promise(r => setTimeout(r, ms));

let call     = null;       // (sub, args, timeout) => 응답
let nameOf   = () => '';
let ready    = false;      // 연결됐고 이 펌웨어가 지원한다
let hasDrag  = false;
let unsaved  = false;
let learning = false;
let sending  = false;      // 미리보기를 보내는 중
let again    = false;      // 그사이 또 바뀌었다
let unlock   = [0xE1, 0xE5];      // 옛 펌웨어는 좌우 Shift 로 고정돼 있다

const KEY_TEXT = { 0xE0: '왼쪽 Ctrl', 0xE1: '왼쪽 Shift', 0xE2: '왼쪽 Alt', 0xE3: '왼쪽 GUI',
                   0xE4: '오른쪽 Ctrl', 0xE5: '오른쪽 Shift', 0xE6: '오른쪽 Alt', 0xE7: '오른쪽 GUI' };

function unlockText() {
  // 모디파이어를 앞에 — 사람이 말하는 순서다
  return [...unlock].sort((a, b) => (b >= 0xE0) - (a >= 0xE0) || a - b)
    .map(u => KEY_TEXT[u] || nameOf(u) || '0x' + u.toString(16).toUpperCase().padStart(2, '0'))
    .join(' + ');
}

export function isLearning() { return learning; }

export function initBoardCfg(opt) {
  call   = opt.call;
  nameOf = opt.nameOf;

  for (let i = 0; i < LAYER_MAX; i++) {
    const box = document.createElement('label');
    const inp = document.createElement('input');

    box.className = 'layer';
    inp.type = 'color';
    inp.id   = 'cfgLayer' + i;
    inp.oninput = preview;
    box.append(inp, String(i));
    $('cfgLayers').append(box);
  }

  $('cfgBright').oninput  = preview;
  for (const it of ITEMS) {
    const row = document.createElement('div');

    row.className = 'item';
    row.id = 'cfgRow' + it.id;
    row.innerHTML = `<label><input type="checkbox" id="cfgOn${it.id}">${it.name}</label>`
      + (it.color ? `<input type="color" id="cfgRgb${it.id}" aria-label="${it.name} 색">` : '<span></span>')
      + `<input type="range" id="cfgDim${it.id}" min="0" max="100" aria-label="${it.name} 밝기">`
      + `<span id="cfgDimVal${it.id}"></span><span class="note">${it.note}</span>`;
    $('cfgItems').append(row);
    for (const e of row.querySelectorAll('input')) e.oninput = preview;
  }
  for (const id of ['cfgDragSpeed', 'cfgDragInvert', 'cfgDragVert']) $(id).oninput = preview;
  $('cfgSave').onclick    = () => ctrl(CTRL_SAVE, '저장했다');
  $('cfgRevert').onclick  = () => ctrl(CTRL_REVERT, '저장된 값으로 되돌렸다');
  $('cfgDefault').onclick = () => ctrl(CTRL_DEFAULT, '기본값이다. 저장해야 남는다');
  $('unlockStart').onclick = () => (learning ? cancelLearn() : learn());
}

// 연결한 직후에 부른다.
export async function loadBoardCfg(version, isVial) {
  ready  = false;
  unlock = [0xE1, 0xE5];
  $('cfgBody').style.display = 'none';

  if (version < VERSION_MIN) {
    $('cfgNote').textContent = `이 설정은 명령 v${VERSION_MIN} 이상 펌웨어에서 된다. [펌웨어] 탭에서 올리면 나온다.`;
    $('cfgNote').style.display = '';
    return;
  }

  hasDrag = version >= VERSION_DRAG;
  for (const e of document.querySelectorAll('.cfg-drag')) e.style.display = hasDrag ? '' : 'none';

  try {
    await readLed();
    await readUnlock();
  } catch {
    $('cfgNote').textContent = '설정을 읽지 못했다. 연결을 끊고 다시 연결한다.';
    $('cfgNote').style.display = '';
    return;
  }

  ready = true;
  for (const e of document.querySelectorAll('.cfg-vial')) e.style.display = isVial ? '' : 'none';
  $('unlockNote').textContent = '';
  $('cfgNote').style.display = 'none';
  $('cfgBody').style.display = '';
}

// 끊기 전에 부른다. 저장 안 한 미리보기를 보드에 남기지 않는다.
export async function closeBoardCfg() {
  const was = ready;

  ready = false;
  if (was) {
    try {
      if (learning) await call(CMD_CFG_UNLOCK, [2]);
      if (unsaved)  await call(CMD_CFG_CTRL, [CTRL_REVERT]);
    } catch { /* 이미 뽑혔으면 할 일이 없다 */ }
  }
  learning = false;
  unsaved  = false;
  $('cfgBody').style.display = 'none';
  $('cfgNote').textContent = '보드를 연결하면 여기서 바꿀 수 있다.';
  $('cfgNote').style.display = '';
}

// ── LED ────────────────────────────────────────────────
function hexColor(r, o) {
  return '#' + [...r.slice(o, o + 3)].map(v => v.toString(16).padStart(2, '0')).join('');
}

function putColor(a, o, id) {
  const v = parseInt($(id).value.slice(1), 16);

  a[o] = v >> 16; a[o + 1] = (v >> 8) & 0xFF; a[o + 2] = v & 0xFF;
}

async function readLed() {
  const r = await call(CMD_CFG_GET, []);
  if (r[2] !== 0) throw new Error('CFG_GET');

  $('cfgBright').value  = r[3];
  for (const it of ITEMS) $('cfgOn' + it.id).checked = (r[4] & it.bit) !== 0;
  for (let i = 0; i < LAYER_MAX; i++) {
    $('cfgLayer' + i).value = hexColor(r, 8 + i * 3);
  }

  const q = await call(CMD_ITEM_GET, []);
  if (q[2] !== 0) throw new Error('ITEM_GET');

  ITEMS.forEach((it, i) => {
    $('cfgDim' + it.id).value = q[3 + i];
    if (it.color) $('cfgRgb' + it.id).value = hexColor(q, 8 + (i - 1) * 3);
  });
  if (hasDrag) {
    const d = await call(CMD_DRAG_GET, []);
    if (d[2] !== 0) throw new Error('DRAG_GET');

    $('cfgDragSpeed').value    = d[3];
    $('cfgDragInvert').checked = (d[4] & DRAG_INVERT) !== 0;
    $('cfgDragVert').checked   = (d[4] & DRAG_VERT) !== 0;
  }
  showState((r[4] & FLAG_UNSAVED) !== 0);
}

function showState(isUnsaved, msg) {
  unsaved = isUnsaved;
  $('cfgBrightVal').textContent = $('cfgBright').value === '0' ? '끔' : $('cfgBright').value + '%';
  $('cfgDragSpeedVal').textContent = $('cfgDragSpeed').value;
  for (const it of ITEMS) {
    $('cfgDimVal' + it.id).textContent = $('cfgDim' + it.id).value + '%';
    $('cfgRow' + it.id).classList.toggle('off', !$('cfgOn' + it.id).checked);
  }
  $('cfgAllOff').style.display = ledFlags() === 0 ? '' : 'none';
  $('cfgSave').disabled   = !unsaved;
  $('cfgRevert').disabled = !unsaved;
  $('cfgState').textContent = msg || (unsaved ? '● 저장 안 함 — 지금은 미리보기다' : '');
}

function ledFlags() {
  return ITEMS.reduce((v, it) => v | ($('cfgOn' + it.id).checked ? it.bit : 0), 0);
}

function ledArgs() {
  const a = new Array(30).fill(0);        // 리포트의 [2..31]

  a[1] = Number($('cfgBright').value);
  a[2] = ledFlags();
  for (let i = 0; i < LAYER_MAX; i++) putColor(a, 6 + i * 3, 'cfgLayer' + i);
  return a;
}

function dragArgs() {
  return [0, Number($('cfgDragSpeed').value),
          ($('cfgDragInvert').checked ? DRAG_INVERT : 0) | ($('cfgDragVert').checked ? DRAG_VERT : 0)];
}

function itemArgs() {
  const a = new Array(30).fill(0);

  ITEMS.forEach((it, i) => {
    a[1 + i] = Number($('cfgDim' + it.id).value);
    if (it.color) putColor(a, 6 + (i - 1) * 3, 'cfgRgb' + it.id);
  });
  return a;
}

// ★ 하나 보내는 동안 바뀐 것은 모아서 마지막 값만 보낸다.
//   슬라이더는 초당 수십 번 이벤트를 낸다. 다 보내면 밀려서 뒤늦게 따라온다.
async function preview() {
  showState(true);
  if (sending) { again = true; return; }

  sending = true;
  try {
    do {
      again = false;
      const r = await call(CMD_CFG_SET, ledArgs());
      const q = await call(CMD_ITEM_SET, itemArgs());
      if (r[2] !== 0 || q[2] !== 0) throw new Error('CFG_SET');
      if (hasDrag) {
        const d = await call(CMD_DRAG_SET, dragArgs());
        if (d[2] !== 0) throw new Error('DRAG_SET');
      }
    } while (again);
  } catch {
    showState(true, '보드가 답하지 않는다');
  } finally { sending = false; }
}

async function ctrl(op, msg) {
  while (sending) await sleep(5);         // 마지막 미리보기까지 간 뒤에 저장한다

  try {
    const r = await call(CMD_CFG_CTRL, [op], 5000);
    if (r[2] !== 0) throw new Error('CFG_CTRL');
    await readLed();
    showState(unsaved, msg);
  } catch {
    showState(true, op === CTRL_SAVE ? '저장하지 못했다' : '보드가 답하지 않는다');
  }
}

// ── Vial 잠금 해제 조합 ─────────────────────────────────
//
// ★ 키 값을 보내지 않는다. 보드가 직접 눌린 키를 보고 배운다 (link_cfg.h).
async function readUnlock(op = 0) {
  const r = await call(CMD_CFG_UNLOCK, [op], 2000);
  if (r[2] !== 0) throw new Error('CFG_UNLOCK');

  unlock = [...r.slice(6, 6 + r[5])];
  $('unlockKeys').textContent = unlockText();
  return { state: r[3], percent: r[4] };
}

async function learn() {
  learning = true;
  $('unlockStart').textContent = '취소';
  $('unlockBar').style.display = '';
  $('unlockBar').value = 0;
  $('unlockNote').textContent = '새 조합(2~4키)을 키보드에서 함께 3초 동안 누르고 있는다. '
    + '그동안 키 입력은 PC 로 나가지 않는다.';

  try {
    let s = await readUnlock(1);
    while (learning && s.state === CAP_WAIT) {
      await sleep(80);
      if (!learning) break;
      s = await readUnlock();
      $('unlockBar').value = s.percent;
    }
    if (learning) {
      $('unlockNote').textContent = s.state === CAP_DONE
        ? `저장했다 — 이제 Vial 잠금은 ${unlockText()} 를 5초 동안 눌러 푼다.`
        : '시간이 지나서 바꾸지 않았다. 다시 하려면 [변경].';
    }
  } catch {
    if (learning) $('unlockNote').textContent = '보드가 답하지 않는다. 조합이 바뀌었는지 다시 연결해 확인한다.';
  } finally { endLearn(); }
}

async function cancelLearn() {
  learning = false;
  $('unlockNote').textContent = '취소했다.';
  try { await readUnlock(2); } catch { /* 20초 뒤 보드가 스스로 그만둔다 */ }
  endLearn();
}

function endLearn() {
  learning = false;
  $('unlockStart').textContent = '변경';
  $('unlockBar').style.display = 'none';
}

// 탭 — 배열 / 보드 설정 / 펌웨어.
//
// 주소의 # 뒤가 지금 탭이다. 새로 고쳐도 그 자리고, 링크로 바로 열 수도 있다.

const TABS = ['layout', 'board', 'firmware'];
const $ = (id) => document.getElementById(id);

let current = TABS[0];

export function currentTab() { return current; }

function show(name) {
  current = TABS.includes(name) ? name : TABS[0];
  for (const t of TABS) {
    const on = (t === current);

    $('panel-' + t).hidden = !on;
    $('tab-' + t).setAttribute('aria-selected', String(on));
    $('tab-' + t).tabIndex = on ? 0 : -1;
  }
}

export function initTabs() {
  TABS.forEach((t, i) => {
    $('tab-' + t).onclick = () => { history.replaceState(null, '', '#' + t); show(t); };
    $('tab-' + t).onkeydown = (e) => {
      const d = e.key === 'ArrowRight' ? 1 : e.key === 'ArrowLeft' ? -1 : 0;
      if (!d) return;
      const next = $('tab-' + TABS[(i + d + TABS.length) % TABS.length]);
      next.focus(); next.click();
    };
  });
  window.addEventListener('hashchange', () => show(location.hash.slice(1)));
  show(location.hash.slice(1));
}

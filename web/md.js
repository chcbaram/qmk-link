// 릴리스 노트를 보여 줄 만큼만 하는 마크다운.
//
// 제목 · 목록(두 단) · 표 · 문단 · 굵게 · 코드 · 링크. 코드 블록도 받는다.
// ★ 먼저 전부 이스케이프하고 우리가 아는 표시만 태그로 바꾼다. 링크는 http(s) 만.

const esc = (t) => t.replace(/[&<>"]/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]));

function inline(t) {
  const keep = [];                                    // 다 만든 조각은 치워 둔다
  const put  = (h) => `\u0000${keep.push(h) - 1}\u0000`;
  const link = (url, text) => put(`<a href="${url}" target="_blank" rel="noopener">${text}</a>`);

  t = esc(t.replace(/\u0000/g, ''))
    .replace(/`([^`]+)`/g, (_, c) => put(`<code>${c}</code>`))
    .replace(/\[([^\]]+)\]\((https?:\/\/[^\s)]+)\)/g, (_, a, u) => link(u, a))
    .replace(/&lt;(https?:\/\/\S+?)&gt;/g, (_, u) => link(u, u))
    .replace(/\*\*(.+?)\*\*/g, '<b>$1</b>');
  while (/\u0000\d+\u0000/.test(t)) t = t.replace(/\u0000(\d+)\u0000/g, (_, i) => keep[i]);
  return t;
}

export function renderMd(src) {
  const lines = src.replace(/\r/g, '').split('\n');
  const out = [];
  let para = [], list = [], table = [], code = null;

  const cells = (l) => l.trim().replace(/^\||\|$/g, '').split('|').map(c => inline(c.trim()));
  const flush = () => {
    if (para.length) out.push(`<p>${inline(para.join(' '))}</p>`);
    if (list.length) {
      let h = '<ul>', deep = false;
      for (const it of list) {
        if (it.deep && !deep) h += '<ul>';
        if (!it.deep && deep) h += '</ul>';
        deep = it.deep;
        h += `<li>${inline(it.text)}</li>`;
      }
      out.push(h + (deep ? '</ul>' : '') + '</ul>');
    }
    if (table.length) {
      out.push('<table>' + table.filter(l => !/^[\s|:-]+$/.test(l) || !l.includes('-'))
        .map((l, i) => '<tr>' + cells(l).map(c => i ? `<td>${c}</td>` : `<th>${c}</th>`).join('') + '</tr>')
        .join('') + '</table>');
    }
    para = []; list = []; table = [];
  };

  for (const l of lines) {
    if (/^\s*```/.test(l)) {
      if (code) { out.push(`<pre>${esc(code.join('\n'))}</pre>`); code = null; } else { flush(); code = []; }
      continue;
    }
    if (code) { code.push(l); continue; }

    const head = /^(#{1,4}) (.*)/.exec(l);
    const item = /^(\s*)[-*] (.*)/.exec(l);

    if (!l.trim()) { if (!list.length) flush(); else list.gap = true; }
    else if (head) { flush(); out.push(`<h4>${inline(head[2])}</h4>`); }
    else if (l.startsWith('|')) { if (!table.length) flush(); table.push(l); }
    else if (item) { if (!list.length) flush(); list.gap = false; list.push({ deep: item[1].length >= 2, text: item[2] }); }
    else if (list.length && /^\s/.test(l) && !list.gap) list[list.length - 1].text += ' ' + l.trim();
    else { if (list.length || table.length) flush(); para.push(l.trim()); }
  }
  if (code) out.push(`<pre>${esc(code.join('\n'))}</pre>`);
  flush();
  return out.join('\n');
}

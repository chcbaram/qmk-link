#!/usr/bin/env python3
"""
KLE 레이아웃 하나를 단일 진실 원본으로 삼아 VIA 정의 JSON 을 만든다.

    keyboards/<모델>/layout-kle.json   <- 손으로 편집하는 건 이것 하나
    keyboards/<모델>/menus.json        <- 커스텀 메뉴 (손으로 씀)
       ├──▶ keyboards/<모델>/layout-via.json   VIA 앱에 넣는 정의
       ├──▶ keyboards/<모델>/layout-vial.json  Vial 정의 (사람이 읽는 원본)
       └──▶ keyboards/<모델>/vial_generated_keyboard_definition.h
                                                Vial 이 장치에서 내주는 압축본

★ 이 보드의 매트릭스 좌표는 HID usage 다.

    row = usage >> 4,  col = usage & 0x0F

  물리 매트릭스가 없기 때문이다 — USB-A 에 꽂힌 키보드가 보낸 usage 를 그대로
  좌표로 쓴다 (src/ap/modules/link). 그래서 KLE 범례에는 주소가 아니라 **키 이름**
  을 적고, 이 스크립트가 이름 -> usage -> "row,col" 로 바꾼다.
  주소를 손으로 적으면 반드시 어긋난다.

사용법
    python3 tools/gen_keymap.py            # KLE + menus -> layout-via.json
    python3 tools/gen_keymap.py --show     # 매핑을 표로만 본다
    python3 tools/gen_keymap.py --check    # 생성물이 최신인지만 확인 (CI 용)

의존성 없음.
"""

import argparse
import json
import lzma
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BOARDS = ROOT / "keyboards"
DEFAULT_BOARD = "qmk-link"

VID, PID = "0x0483", "0x5306"
ROWS, COLS = 16, 16


# ── HID Keyboard/Keypad usage 표 (HUT 1.12 §10) ──────────────────────────
#
# 이름은 QMK 의 KC_ 별칭에서 접두어만 뺀 것이다. KLE 범례에 이 이름을 적는다.
def _usage_table():
    u = {}
    for i, c in enumerate("ABCDEFGHIJKLMNOPQRSTUVWXYZ"):
        u[c] = 0x04 + i
    for i, c in enumerate("1234567890"):
        u[c] = 0x1E + i
    u.update(ENT=0x28, ESC=0x29, BSPC=0x2A, TAB=0x2B, SPC=0x2C,
             MINS=0x2D, EQL=0x2E, LBRC=0x2F, RBRC=0x30, BSLS=0x31,
             NUHS=0x32, SCLN=0x33, QUOT=0x34, GRV=0x35,
             COMM=0x36, DOT=0x37, SLSH=0x38, CAPS=0x39)
    for i in range(12):
        u["F%d" % (i + 1)] = 0x3A + i
    u.update(PSCR=0x46, SCRL=0x47, PAUS=0x48, INS=0x49, HOME=0x4A, PGUP=0x4B,
             DEL=0x4C, END=0x4D, PGDN=0x4E, RGHT=0x4F, LEFT=0x50, DOWN=0x51,
             UP=0x52, NUM=0x53, PSLS=0x54, PAST=0x55, PMNS=0x56, PPLS=0x57,
             PENT=0x58)
    for i in range(9):
        u["P%d" % (i + 1)] = 0x59 + i
    u.update(P0=0x62, PDOT=0x63, NUBS=0x64, APP=0x65, PWR=0x66, PEQL=0x67)
    for i in range(12):
        u["F%d" % (i + 13)] = 0x68 + i          # F13 ~ F24
    u.update(EXEC=0x74, HELP=0x75, MENU=0x76, SLCT=0x77, STOP=0x78, AGIN=0x79,
             UNDO=0x7A, CUT=0x7B, COPY=0x7C, PSTE=0x7D, FIND=0x7E,
             MUTE=0x7F, VOLU=0x80, VOLD=0x81, PCMM=0x85)
    for i in range(9):
        u["INT%d" % (i + 1)] = 0x87 + i         # INT1 ~ INT9
    for i in range(9):
        u["LNG%d" % (i + 1)] = 0x90 + i         # LNG1 ~ LNG9
    u.update(LCTL=0xE0, LSFT=0xE1, LALT=0xE2, LGUI=0xE3,
             RCTL=0xE4, RSFT=0xE5, RALT=0xE6, RGUI=0xE7)
    # 마우스. HID usage 가 아니라 우리가 정한 자리다 (link_mouse.h).
    # QMK 의 마우스 키코드와 값이 같아서 기본 키맵이 그대로 맞는다.
    for i in range(8):
        u["BTN%d" % (i + 1)] = 0xD1 + i         # BTN1 ~ BTN8
    u.update(WH_U=0xD9, WH_D=0xDA, WH_L=0xDB, WH_R=0xDC)
    return u


USAGE = _usage_table()
NAME_OF = {v: k for k, v in USAGE.items()}

# 우리 전용 키. 순서가 곧 키코드다 (QK_KB_0 부터) — link_mouse.h 의 LINK_KEY_*.
# ★ web/app.js 의 CUSTOM_KEYCODES 와 같아야 한다. SLOT 의 정의는 웹이 만든다.
CUSTOM_KEYCODES = [
    {"name": "DRAG_SCROLL", "title": "Drag Scroll while held", "shortName": "Drag\nScroll"},
    {"name": "DRAG_TOGGLE", "title": "Drag Scroll on / off", "shortName": "Drag\nToggle"},
]


def addr_of(name):
    """키 이름 -> VIA 범례 "row,col" """
    if name not in USAGE:
        raise KeyError(name)
    u = USAGE[name]
    return "%d,%d" % (u >> 4, u & 0x0F)


def board_dir(name):
    d = BOARDS / name
    if not d.is_dir():
        sys.exit("키보드 폴더가 없다: %s" % d)
    return d


def kle_rows(doc):
    """
    KLE 문서에서 행 목록을 꺼낸다. 두 가지 모양을 다 받는다.

    ★ keyboard-layout-editor.com 이 내려주는 파일은 **최상위가 배열**이고
      첫 원소가 {"name": ...} 같은 메타데이터일 수 있다. 우리 저장소의
      layout-kle.json 은 주석을 달려고 {"_comment": ..., "layout": [...]} 로
      감싼 모양이다. 웹 마법사는 KLE 가 바로 열 수 있게 앞의 모양으로 내보낸다.

      두 벌을 관리하지 않으려면 읽는 쪽이 둘 다 받는 편이 낫다.
    """
    if isinstance(doc, dict):
        return doc["layout"]

    return [row for row in doc if isinstance(row, list)]


def load(path):
    try:
        return json.loads(path.read_text())
    except FileNotFoundError:
        sys.exit("파일이 없다: %s" % path)
    except json.JSONDecodeError as e:
        sys.exit("%s : JSON 오류 %s" % (path.name, e))


# VIA 스키마가 받는 컨트롤 타입
CONTROL_TYPES = {"toggle", "range", "dropdown", "color", "keycode"}


def check_menus(menus):
    """
    ★ 계층이 세 겹이어야 한다 — 메뉴 > 그룹 > 컨트롤.

    menus[i].content[] 에 컨트롤을 바로 넣으면 VIA 가 정의를 통째로 거부한다.
    스키마가 그 자리를 '그룹'({label, content:[객체...]}) 으로만 받기 때문이다.
    실제로 겪은 오류 —

        /menus/0/content/0: must NOT have additional properties   (type · options)
        /menus/0/content/0/content/0: must be object              (content 가 [id,ch,val])

    VIA 에 넣어 봐야 알 수 있는 종류의 실수라 여기서 막는다.
    """
    err = []

    def is_control(x):
        return isinstance(x, dict) and "type" in x

    for i, menu in enumerate(menus):
        at = "menus/%d" % i
        if not isinstance(menu, dict) or "content" not in menu:
            err.append("%s : {label, content} 여야 한다" % at)
            continue

        for j, group in enumerate(menu["content"]):
            gat = "%s/content/%d" % (at, j)

            if is_control(group):
                err.append("%s '%s' : 컨트롤이 그룹 자리에 있다. "
                           "메뉴 > 그룹 > 컨트롤 로 한 겹 감싸라"
                           % (gat, group.get("label", "?")))
                continue
            if not isinstance(group, dict) or "content" not in group:
                err.append("%s : 그룹은 {label, content} 여야 한다" % gat)
                continue

            for k, ctl in enumerate(group["content"]):
                cat = "%s/content/%d" % (gat, k)
                if not is_control(ctl):
                    err.append("%s : 컨트롤에 type 이 없다" % cat)
                    continue
                if ctl["type"] not in CONTROL_TYPES:
                    err.append("%s : 모르는 type '%s' (%s)"
                               % (cat, ctl["type"], " ".join(sorted(CONTROL_TYPES))))
                c = ctl.get("content")
                if not (isinstance(c, list) and len(c) == 3
                        and isinstance(c[0], str)
                        and isinstance(c[1], int) and isinstance(c[2], int)):
                    err.append("%s : content 는 [\"id\", 채널, 값ID] 여야 한다" % cat)
                elif c[1] < 6:
                    err.append("%s : 채널 %d 는 VIA 가 조명용으로 예약했다 (14 부터 써라)"
                               % (cat, c[1]))

    if err:
        for e in err:
            print("  " + e, file=sys.stderr)
        sys.exit("menus.json 을 고쳐라")


def build(kle_doc, menus_doc, name):
    """KLE 범례(키 이름)를 주소로 바꾼 VIA 정의를 만든다."""
    out_rows = []
    seen = {}
    unknown = []

    for r, row in enumerate(kle_rows(kle_doc)):
        out = []
        for item in row:
            if isinstance(item, dict):
                # KLE 속성(x/y/w/h ...)은 그대로 통과시킨다
                out.append(item)
                continue

            key = str(item)
            try:
                addr = addr_of(key)
            except KeyError:
                unknown.append((r, key))
                continue

            if addr in seen:
                sys.exit("좌표 중복: %s 와 %s 가 둘 다 %s (usage 0x%02X)"
                         % (seen[addr], key, addr, USAGE[key]))
            seen[addr] = key
            out.append(addr)
        out_rows.append(out)

    if unknown:
        for r, k in unknown:
            print("  %d행 : 모르는 키 이름 '%s'" % (r, k), file=sys.stderr)
        sys.exit("layout-kle.json 의 키 이름을 고쳐라 (usage 표는 이 스크립트 안에 있다)")

    via = {
        "name": name + " VIA",
        "vendorId": VID,
        "productId": PID,
        "matrix": {"rows": ROWS, "cols": COLS},
        "customKeycodes": CUSTOM_KEYCODES,
        "layouts": {"keymap": out_rows},
    }
    if menus_doc and menus_doc.get("menus"):
        check_menus(menus_doc["menus"])
        via["menus"] = menus_doc["menus"]

    return via, seen


def build_vial(via):
    """
    VIA 정의에서 Vial 정의를 만든다. 배열은 같은 KLE 에서 나온 것을 그대로 쓴다.

    다른 점은 두 가지뿐이다.
      - lighting 이 필수다 (안 켜므로 none)
      - menus 는 넣지 않는다. Vial 은 QMK 설정 UI 를 자기가 갖고 있다
    """
    vial = {
        "name":      via["name"].replace(" VIA", " VIAL"),
        "vendorId":  via["vendorId"],
        "productId": via["productId"],
        "lighting":  "none",
        "matrix":    via["matrix"],
        "customKeycodes": via["customKeycodes"],
        "layouts":   via["layouts"],
    }
    return vial


def gen_vial_header(vial):
    """
    vial-qmk 의 util/vial_generate_definition.py 와 같은 일을 한다.
    json 을 최소화하고 LZMA 로 압축해 C 배열로 박는다.

    ★ Vial 앱은 이 배열을 **장치에서 읽어간다** (vial.c 의 vial_get_size / vial_get_def).
      VIA 는 이 통로가 없어 앱이 자기 저장소에서 정의를 찾는다.
      09단계에서 키보드마다 다른 정의를 내주려는 근거가 이것이다.
    """
    data = json.dumps(vial, separators=(",", ":")).strip()
    blob = lzma.compress(data.encode("utf-8"))

    out = ["#pragma once",
           "",
           "// tools/gen_keymap.py 가 만든다. 손으로 고치지 않는다.",
           "// 원본은 keyboards/<모델>/layout-kle.json 이다.",
           "",
           "static const unsigned char keyboard_definition[] PROGMEM = {"]
    body = ", ".join("0x{:02X}".format(b) for b in blob)
    # 한 줄이 너무 길면 읽기 어렵다. 16개씩 끊는다.
    arr = ["0x{:02X}".format(b) for b in blob]
    lines = ["    " + ", ".join(arr[i:i+16]) for i in range(0, len(arr), 16)]
    out.append(",\n".join(lines))
    out.append("};")
    out.append("")
    return "\n".join(out), len(data), len(blob)


def show_rows(kle):
    """줄별 키 개수. 서랍이 직사각형인지 눈으로 확인하려고 찍는다."""
    print("줄별 키 개수")
    for i, row in enumerate(kle_rows(kle)):
        n = sum(1 for x in row if isinstance(x, str))
        print("  %2d : %2d 키" % (i, n))
    print()


def show(seen):
    print("%-6s %-6s %s" % ("이름", "usage", "좌표"))
    for addr, name in sorted(seen.items(), key=lambda kv: USAGE[kv[1]]):
        print("%-6s 0x%02X   %s" % (name, USAGE[name], addr))
    print("\n총 %d 키 / %d 칸 (%d x %d)" % (len(seen), ROWS * COLS, ROWS, COLS))

    used = {USAGE[n] for n in seen.values()}
    miss = [NAME_OF[u] for u in sorted(NAME_OF) if u not in used]
    if miss:
        print("\nKLE 에 없는 usage (동작은 하지만 VIA 에서 못 고친다):")
        print("  " + " ".join(miss))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--board", default=DEFAULT_BOARD)
    ap.add_argument("--show", action="store_true", help="매핑만 출력하고 쓰지 않는다")
    ap.add_argument("--check", action="store_true", help="생성물이 최신인지 확인만")
    args = ap.parse_args()

    d = board_dir(args.board)
    kle = load(d / "layout-kle.json")
    menus_path = d / "menus.json"
    menus = load(menus_path) if menus_path.exists() else None

    via, seen = build(kle, menus, args.board.upper())
    text = json.dumps(via, indent=2, ensure_ascii=False) + "\n"
    out = d / "layout-via.json"

    if args.show:
        show_rows(kle)
        show(seen)
        return

    if args.check:
        if not out.exists() or out.read_text() != text:
            sys.exit("layout-via.json 이 낡았다 — tools/gen_keymap.py 를 다시 돌려라")
        print("layout-via.json 최신")
        return

    out.write_text(text)
    print("%s  (%d 키)" % (out.relative_to(ROOT), len(seen)))
    if menus:
        n = sum(len(g["content"]) for m in menus["menus"] for g in m["content"])
        print("  커스텀 메뉴 %d 개 / 컨트롤 %d 개 포함" % (len(menus["menus"]), n))

    # ── Vial ────────────────────────────────────────────────
    vial = build_vial(via)
    vial_path = d / "layout-vial.json"
    vial_path.write_text(json.dumps(vial, indent=2, ensure_ascii=False) + "\n")

    hdr, raw_len, blob_len = gen_vial_header(vial)
    hdr_path = d / "vial_generated_keyboard_definition.h"
    hdr_path.write_text(hdr)

    print("%s" % vial_path.relative_to(ROOT))
    print("%s  (json %d B -> LZMA %d B)"
          % (hdr_path.relative_to(ROOT), raw_len, blob_len))


if __name__ == "__main__":
    main()

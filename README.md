# qmk-link

**USB 키보드를 QMK / VIA / Vial 키보드로 바꿔주는 어댑터.**

```
[일반 USB 키보드] --USB-A(J1)--> [RP2350] --Type-C--> [PC]
                    PIO USB host            HID(kbd/extra/raw) + CDC
```

USB-A 에 꽂힌 아무 키보드나 받아서 QMK 의 키 처리(레이어 · 매크로 · 탭홀드 등)를 태운 뒤,
PC 에는 **VIA / Vial 로 편집 가능한 키보드**로 보이게 한다.
Type-C 쪽에 CDC 도 얹어 CLI · 디버그 · 펌웨어 업데이트를 처리한다.

설정은 브라우저에서 한다 — [**배열 마법사**](https://chcbaram.github.io/qmk-link/)
([쓰는 법](#배열-만들기--배열-마법사))

---

## 보드 — RP2350-USB-A

| 항목 | 값 |
|---|---|
| MCU | RP2350A (QFN60) |
| Flash | W25Q16JVUXIQ — 2MB |
| XOSC | 12MHz |
| 시스템 클럭 | 120MHz (Pico-PIO-USB 요구사항) |
| WS2812 | GPIO16 (L1) |
| USB-A (J1) | D+ = GPIO12, D− = GPIO13 |
| Type-C | 네이티브 USB |
| Key1 / Key2 | BOOTSEL / Reset |

회로도: [`hardware/RP2350-USB-A.pdf`](hardware/RP2350-USB-A.pdf) ·
핀 배정 근거: [`firmware/docs/hardware.md`](firmware/docs/hardware.md)

---

## 진행 상태

| 단계 | 상태 |
|---|---|
| [01 LED](firmware/docs/01-led.md) | ✅ 완료 |
| [02 CLI/CDC](firmware/docs/02-cli-cdc.md) | ✅ 완료 |
| [03 USB HOST](firmware/docs/03-usb-host.md) | ✅ 완료 |
| [04 HID DEVICE](firmware/docs/04-usb-device-hid.md) | ✅ 완료 |
| [05 QMK](firmware/docs/05-qmk.md) | ✅ 완료 |
| [06 VIA](firmware/docs/06-via.md) | ✅ 완료 |
| [07 VIAL](firmware/docs/07-vial.md) | ✅ 완료 |
| [08 마감](firmware/docs/08-finalize.md) | ✅ 완료 |
| [09 키보드 프로파일](firmware/docs/09-keyboard-profile.md) | ✅ 완료 |

보고된 문제와 그 원인·수정은 [`firmware/docs/issues/`](firmware/docs/issues/README.md).

전체 계획: [`firmware/docs/roadmap.md`](firmware/docs/roadmap.md)

---

## 빌드

개발환경 구축은 OS 별 문서를 본다 —
[macOS](firmware/docs/setup-macos.md) ·
[Windows](firmware/docs/setup-windows.md) ·
[Linux](firmware/docs/setup-linux.md)

```bash
git clone https://github.com/chcbaram/qmk-link.git
cd qmk-link

git submodule update --init                                          # pico-sdk 2.3.0
git -C firmware/firm-sdk/pico-sdk submodule update --init lib/tinyusb

python3 firmware/firm-sdk/tools/fetch_upstream.py                    # QMK / vial-qmk
```

> `--recursive` 를 쓰지 않는다. 무선용 서브모듈(btstack 220MB 등)까지 받아 338MB 가 된다.
> 위처럼 받으면 49MB.

> QMK / vial-qmk 는 **저장소에 넣지 않는다.** `firm-sdk/upstream.json` 이 리비전을
> 고정하고 `fetch_upstream.py` 가 sparse 로 받는다 (둘 합쳐 25MB, gitignore).

**VIA 판**

```bash
cd firmware/qmk-link
cmake -S . -B build
cmake --build build -j16
python3 ../firm-sdk/tools/flash.py build/src/qmk-link-via.uf2
```

**Vial 판**

```bash
cmake -S . -B build-vial -DKEY_PROTOCOL=vial
cmake --build build-vial -j16
python3 ../firm-sdk/tools/flash.py build-vial/src/qmk-link-vial.uf2
```

USB 제품 이름이 `QMK-LINK VIA` / `QMK-LINK VIAL` 로 갈리므로
지금 어느 펌웨어가 올라가 있는지 OS 에서 바로 보인다.

### 웹에서 굽기

빌드하지 않고 배포된 판을 쓰려면 [웹페이지의 **펌웨어** 탭](https://chcbaram.github.io/qmk-link/#firmware)에서
버전을 골라 굽는다 (Chrome / Edge). 키맵과 설정은 그대로 남는다.

### 다운로드에 대해

OS 별 picotool 바이너리가 필요 없다. `flash.py` 하나로 macOS / Windows / Linux 를 처리한다.

- 실행 중인 펌웨어가 있으면 **1200bps touch** 로 BOOTSEL 재부팅시킨다
- 안 되면 **Key2(Reset) 를 빠르게 두 번** — 펌웨어가 뻗어도 된다 (하드웨어 기능)
- 그것도 안 되면 **Key1(BOOTSEL)** 을 누른 채 USB 를 연결한다
- `pyserial` 은 touch 에만 쓰이는 선택 의존이다

---

## 쓰는 법

1. USB-A(J1) 에 아무 USB 키보드나 꽂는다
2. Type-C 를 PC 에 연결한다 — LED 가 **초록**이면 둘 다 붙은 것이다
3. 그대로 타이핑된다. 설정 없이 동작한다

### 배열 만들기 — 배열 마법사

**<https://chcbaram.github.io/qmk-link/>**

담아 둔 것이 없으면 **풀사이즈 한 벌**로 보인다. 동작에는 문제가 없지만
편집 화면에 없는 키가 섞인다. 꽂은 키보드의 키를 눌러 배열을 만들어 담으면
화면이 실제 키보드와 같아지고, 키맵도 그 키보드 전용으로 갈린다.

설치할 것도, 내려받을 파일도 없다 (WebHID 를 쓰므로 Chrome · Edge).
키보드 16대까지 담기고 꽂는 대로 자동으로 바뀐다.
CLI 로 보려면 `kbd`, 파일로 넣고 빼려면 [`tools/kbd_upload.py`](firmware/qmk-link/tools/kbd_upload.py).

### 키맵 편집

| | |
|---|---|
| **VIA** | [usevia.app](https://usevia.app) → Design 탭에 [`keyboards/qmk-link/layout-via.json`](firmware/qmk-link/keyboards/qmk-link/layout-via.json) 을 넣는다 |
| **Vial** | [vial.rocks](https://vial.rocks) — **정의를 장치가 직접 내주므로 파일이 필요 없다** |

Vial 은 편집 전에 **잠금 해제**가 필요하다 — **왼쪽 Shift + A 를 함께 5초 이상** 누른다.
조합은 [웹페이지](https://chcbaram.github.io/qmk-link/)의 **보드 설정** 탭에서 바꾼다.

### 배열에 대해

담아 둔 것이 없을 때의 기본 배열은 **풀사이즈로 그려져 있다.**
(마법사로 담으면 그 키보드의 배열이 대신 쓰인다.)
이 보드의 매트릭스 좌표가 HID usage 라
(`row = usage>>4`, `col = usage&0xF`) TKL · 75% · 65% · 60% 는 전부 그 부분집합이다.
ISO Enter 든 ANSI Enter 든 같은 `0x28` 이라 레이아웃 옵션도 필요 없다.

**그림에 없는 키도 동작한다** — 못 고칠 뿐이다.
어떤 usage 가 오는지는 CLI `qmk matrix` 로 본다.

### 마우스

USB-A(허브 포함)에 꽂은 마우스의 **버튼 1~8 과 휠 4방향**도 키처럼 바꾼다. 레이어도 같이 탄다.
기본 배열의 맨 아래 줄이다 (`BTN1`~`BTN8`, `WH_U` `WH_D` `WH_L` `WH_R`).

- 배열을 따로 담아 쓰는 키보드는 [웹페이지](https://chcbaram.github.io/qmk-link/)에서 그 배열을 열고
  **[마우스 줄 넣기]** → 저장하면 보인다
- 위 레이어의 빈 자리는 투명이라, 안 바꾼 버튼은 어느 레이어에서든 그대로 클릭이다
- 커서 이동은 바꾸지 않고 그대로 넘긴다
- **드래그 스크롤** — 켜 있는 동안 마우스를 움직이면 커서 대신 화면이 스크롤된다. 아무 키나 버튼에
  `Drag Scroll`(누르는 동안) 또는 `Drag Toggle`(켜고 끄기)을 넣는다. Vial 은 User 탭, VIA 는 Custom 에 있다.
  속도와 방향은 웹페이지의 [보드 설정] 에서 바꾼다

### LED

| 상태 | 기본 색 |
|---|---|
| PC 가 잠듦 | 소등 |
| PC 미연결 | 빨강 빠른 점멸 |
| 키보드 없음 | 주황 느린 점멸 |
| 정상 | 지금 레이어의 색 (0 초록 · 1 파랑 · 2 빨강 · 3 노랑 · 4 하늘 · 5 흰색 · 6 주황 · 7 분홍) |
| CapsLock | 보라 (레이어 0 일 때만) |
| 키 눌림 | 흰색 짧게 |

표시마다 **색 · 밝기**를 바꾸고 **켜고 끄는 것**은 [웹페이지](https://chcbaram.github.io/qmk-link/)의
**보드 설정**에서 한다.
표시를 모두 끄거나 밝기를 0 으로 두면 LED 가 아예 안 켜진다.

### CLI

Type-C 의 CDC 포트로 붙는다 (115200). **엔터는 `\r` 만** — `\r\n` 은 반복 명령을 중단시킨다.

| 명령 | |
|---|---|
| `qmk info` / `qmk matrix` | QMK 상태 · 눌린 usage 보기 |
| `qmk eeprom` | 키맵 저장 상태 |
| `kbd info` / `kbd sel` / `kbd erase` | 담아 둔 배열(SLOT) 목록 · 고르기 · 지우기 |
| `cfg info` / `cfg bright` / `cfg save` / `cfg reset` | 보드 설정 (밝기 · 레이어 색 · 잠금 해제 조합) |
| `key info` | 키 입력 경로 진단 (리포트가 어디서 막히는지) |
| `key sim tap <usage>` | 가상 키를 넣고 QMK 가 만든 리포트를 본다 (호스트로는 안 나간다) |
| `usbh info` / `usbh dump` | USB 호스트 · 꽂힌 키보드 |
| `usb info` | PC 쪽 연결 · 지금 보고 중인 PID |
| `flash info` / `flash test` | 플래시 |
| `reset boot` | BOOTSEL 진입 |

`help` 로 전체 목록을 본다.

---

## 구조

```
hardware/           회로도
web/                배열 마법사 (GitHub Pages 로 배포)
firmware/
├── docs/           설계 · 로드맵 · 개발환경 문서 (issues/ 포함)
├── firm-sdk/       외부 SDK (pico-sdk 2.3.0) + 파이썬 도구
└── qmk-link/       펌웨어 프로젝트
    ├── src/        main → bsp → hw → ap
    ├── keyboards/  배열 정의 (layout-kle.json 하나만 손으로 고친다)
    ├── tools/      gen_keymap.py · kbd_upload.py
    └── test/       호스트에서 도는 시뮬레이션 (make)
```

이어서 작업하려면 [`firmware/docs/00-context.md`](firmware/docs/00-context.md) 부터 읽는다.

## License

[MIT](LICENSE)

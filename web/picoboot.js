// RP2350 의 BOOTSEL(업데이트 모드)에 WebUSB 로 펌웨어를 쓴다 — PICOBOOT.
//
// 규격은 pico-sdk 의 boot/picoboot.h 에 있다. picotool 이 쓰는 것과 같은 길이다.
// BOOTSEL 이면 RP2350 볼륨(대용량 저장장치)과 별개로 vendor 인터페이스가 하나 더
// 뜨고, 거기에 "지워라 / 써라 / 읽어라 / 재부팅해라" 를 보낸다.
//
// ★ 화면(DOM)을 모른다. 그래서 node 에서도 그대로 돌려 볼 수 있다.

export const BOOT_FILTER = { vendorId: 0x2E8A, productId: 0x000F };   // RP2350 BOOTSEL

const MAGIC          = 0x431FD10B;
const PC_EXCLUSIVE   = 0x01;
const PC_FLASH_ERASE = 0x03;
const PC_READ        = 0x84;
const PC_WRITE       = 0x05;
const PC_EXIT_XIP    = 0x06;
const PC_REBOOT2     = 0x0A;
const IF_RESET       = 0x41;
const IF_CMD_STATUS  = 0x42;

export const FLASH_BASE  = 0x10000000;
const SECTOR = 4096;
const READ_MAX = 32 * 1024;

// ★ 이 뒤는 사용자 데이터다 (키맵 · SLOT · 보드 설정). 절대 안 지운다.
//   hw_def.h 의 HW_FLASH_USER_BEGIN 과 같아야 한다.
export const USER_BEGIN = 0x1A0000;

const FAMILY_RP2350_ARM_S = 0xE48BFF59;

// ── UF2 ────────────────────────────────────────────────
//
// 512 바이트 블록의 나열이다. 우리 칩 것만 모아 한 덩어리로 편다.
//
// ★ 맨 앞 블록은 family 가 다르다 (0xE48BFF57, 주소 0x10FFFF00).
//   RP2350-E10 에라타 때문에 SDK 가 넣는 것으로, 볼륨에 복사할 때만 뜻이 있다.
export function parseUf2(buf) {
  const v = new DataView(buf);
  const blocks = [];

  if (buf.byteLength === 0 || buf.byteLength % 512) throw new Error('UF2 파일이 아니다 (크기)');

  for (let o = 0; o < buf.byteLength; o += 512) {
    if (v.getUint32(o, true) !== 0x0A324655 || v.getUint32(o + 4, true) !== 0x9E5D5157 ||
        v.getUint32(o + 508, true) !== 0x0AB16F30) throw new Error('UF2 파일이 아니다 (매직)');
    if (!(v.getUint32(o + 8, true) & 0x2000)) continue;               // family 가 안 적힘
    if (v.getUint32(o + 28, true) !== FAMILY_RP2350_ARM_S) continue;

    const len = v.getUint32(o + 16, true);
    if (len > 476) throw new Error('UF2 블록이 깨졌다');
    blocks.push({ addr: v.getUint32(o + 12, true), data: new Uint8Array(buf, o + 32, len) });
  }
  if (!blocks.length) throw new Error('RP2350 용 펌웨어가 아니다');

  const begin = Math.min(...blocks.map(b => b.addr));
  const end   = Math.max(...blocks.map(b => b.addr + b.data.length));

  if (begin !== FLASH_BASE) throw new Error('시작 주소가 다르다');
  if (end > FLASH_BASE + USER_BEGIN) throw new Error('펌웨어가 사용자 데이터 자리까지 온다');

  // 섹터 단위로 지우고 쓴다. 빈 곳은 지워진 값(0xFF)으로 채운다.
  const image = new Uint8Array(Math.ceil((end - begin) / SECTOR) * SECTOR).fill(0xFF);
  for (const b of blocks) image.set(b.data, b.addr - begin);
  return image;
}

// ── 장치 ───────────────────────────────────────────────
export class Picoboot {
  constructor(dev) { this.dev = dev; this.token = 1; }

  async open() {
    await this.dev.open();
    if (!this.dev.configuration) await this.dev.selectConfiguration(1);

    const itf = this.dev.configuration.interfaces.find(i => i.alternate.interfaceClass === 0xFF);
    if (!itf) throw new Error('PICOBOOT 인터페이스가 없다');

    this.itf = itf.interfaceNumber;
    await this.dev.claimInterface(this.itf);
    for (const e of itf.alternate.endpoints) {
      if (e.direction === 'in') this.epIn = e.endpointNumber; else this.epOut = e.endpointNumber;
    }

    // 앞서 하다 만 것이 있으면 털어 낸다 (끊고 다시 시도할 때)
    try {
      await this.dev.clearHalt('in', this.epIn);
      await this.dev.clearHalt('out', this.epOut);
    } catch { /* 멈춘 적이 없으면 상관없다 */ }
    await this.dev.controlTransferOut({ requestType: 'vendor', recipient: 'interface',
                                        request: IF_RESET, value: 0, index: this.itf });
    // 쓰는 동안 RP2350 볼륨 쪽에서 건드리지 못하게 한다
    await this.cmd(PC_EXCLUSIVE, [1]);
    await this.cmd(PC_EXIT_XIP, []);
  }

  async close() { try { await this.dev.close(); } catch { /* 이미 사라졌다 */ } }

  async cmd(id, args, { out = null, inLen = 0 } = {}) {
    const pkt = new Uint8Array(32);
    const v   = new DataView(pkt.buffer);

    v.setUint32(0, MAGIC, true);
    v.setUint32(4, this.token++, true);
    v.setUint8(8, id);
    v.setUint8(9, args.length);
    v.setUint32(12, out ? out.length : inLen, true);
    pkt.set(args, 16);

    try {
      this.ok(await this.dev.transferOut(this.epOut, pkt));

      if (inLen) {
        const got = new Uint8Array(inLen);
        let n = 0;
        while (n < inLen) {
          const r = this.ok(await this.dev.transferIn(this.epIn, inLen - n));
          if (!r.data || !r.data.byteLength) throw new Error('읽다가 끊겼다');
          got.set(new Uint8Array(r.data.buffer, r.data.byteOffset, r.data.byteLength), n);
          n += r.data.byteLength;
        }
        this.ok(await this.dev.transferOut(this.epOut, new Uint8Array(0)));   // 확인
        return got;
      }

      if (out) this.ok(await this.dev.transferOut(this.epOut, out));
      this.ok(await this.dev.transferIn(this.epIn, 64));                      // 빈 응답 = 끝났다
      return null;
    } catch (e) {
      throw new Error(`${e.message} (명령 0x${id.toString(16)}, 상태 ${await this.status()})`);
    }
  }

  ok(r) {
    if (r.status !== 'ok') throw new Error('USB 전송 실패: ' + r.status);
    return r;
  }

  async status() {
    try {
      const r = await this.dev.controlTransferIn({ requestType: 'vendor', recipient: 'interface',
                                                   request: IF_CMD_STATUS, value: 0, index: this.itf }, 16);
      return r.data.getUint32(4, true);
    } catch { return '?'; }
  }

  // 나눠 읽는다. 한 번에 크게 부르면 보드가 거절하는 일이 있었다 (384KB 에서 봤다).
  async read(addr, len) {
    const out = new Uint8Array(len);

    for (let o = 0; o < len; o += READ_MAX) {
      const n = Math.min(READ_MAX, len - o);
      out.set(await this.cmd(PC_READ, u32(addr + o, n), { inLen: n }), o);
    }
    return out;
  }

  /*
   * 쓰고, 다시 읽어 맞는지 본다.
   *
   * ★ 첫 섹터를 **맨 마지막에** 쓴다.
   *
   *   BOOTROM 은 앞쪽에서 부팅할 이미지를 찾는다. 첫 섹터부터 쓰면 중간에 끊겼을 때
   *   반쪽 펌웨어가 멀쩡한 것처럼 보여 부팅하다 죽는다. 먼저 지우고 나중에 쓰면
   *   끊긴 보드는 저절로 업데이트 모드로 다시 뜬다 — 버튼을 안 눌러도 된다.
   */
  async flash(image, onProgress = () => {}) {
    const total = image.length;
    const order = [];

    for (let o = SECTOR; o < total; o += SECTOR) order.push(o);
    order.push(0);

    await this.cmd(PC_FLASH_ERASE, u32(FLASH_BASE, SECTOR));

    let done = 0;
    for (const o of order) {
      const part = image.slice(o, o + SECTOR);

      if (o !== 0) await this.cmd(PC_FLASH_ERASE, u32(FLASH_BASE + o, SECTOR));
      else await this.verify(image, SECTOR, total, onProgress);     // 나머지가 맞을 때만 첫 섹터를 쓴다
      await this.cmd(PC_WRITE, u32(FLASH_BASE + o, SECTOR), { out: part });
      done += SECTOR;
      onProgress('write', done / total);
    }
    await this.verify(image, 0, SECTOR, () => {});
  }

  async verify(image, from, to, onProgress) {
    for (let o = from; o < to; o += SECTOR) {
      const got = await this.read(FLASH_BASE + o, SECTOR);
      for (let i = 0; i < SECTOR; i++) {
        if (got[i] !== image[o + i]) throw new Error('쓴 것과 읽은 것이 다르다 (0x' + (o + i).toString(16) + ')');
      }
      onProgress('verify', (o + SECTOR) / to);
    }
  }

  // 이 보드에 qmk-link 가 올라가 있었나. 다른 RP2350 보드를 고른 실수를 잡는다.
  async hasQmkLink() {
    const mark = [...'QMK-LINK'].map(c => c.charCodeAt(0));
    const data = await this.read(FLASH_BASE, 256 * 1024);

    outer: for (let i = 0; i + mark.length <= data.length; i++) {
      for (let k = 0; k < mark.length; k++) if (data[i + k] !== mark[k]) continue outer;
      return true;
    }
    return false;
  }

  async reboot() { await this.cmd(PC_REBOOT2, u32(0, 300, 0, 0)); }      // 0 = 보통 부팅
}

function u32(...vals) {
  const a = new Uint8Array(vals.length * 4);
  const v = new DataView(a.buffer);
  vals.forEach((x, i) => v.setUint32(i * 4, x, true));
  return a;
}

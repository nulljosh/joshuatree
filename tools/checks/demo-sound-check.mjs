#!/usr/bin/env node
// 28.0.0: what the browser demo's sound card hears. The real kernel runs in v86 (landing/v86/libv86.js) under plain Node, no
// browser and no speaker: this script stands in for the page's, asking the card for sound as it is used up and keeping it.
// Music plays BRAVO.WAV, 16-bit stereo, 660 Hz on the left and 550 Hz on the right. Each tone must come out on its own side,
// at the song's rate, with no click or gap: its phase may not move over five seconds. QEMU's Sound Blaster and v86's disagree
// on how long a stereo block is (one of them played every block twice), so tools/checks/music-check.py alone does not prove this.
// Usage: node tools/checks/demo-sound-check.mjs   (after make kernel.elf; needs mtools and python3 for the disk)
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { execFileSync } from 'node:child_process';
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
const { V86 } = createRequire(import.meta.url)(path.join(root, 'landing/v86/libv86.js'));
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'jt-demo-sound-')), disk = path.join(tmp, 'music.img');
execFileSync('python3', [path.join(root, 'tools/media/musicfix.py'), disk], { stdio: 'ignore' });
const bytes = f => { const b = fs.readFileSync(f); return b.buffer.slice(b.byteOffset, b.byteOffset + b.length); };

const vm = new V86({ wasm_path: path.join(root, 'landing/v86/v86.wasm'), memory_size: 64 << 20, vga_memory_size: 16 << 20,   // as landing/v86/embed.js
  multiboot: { buffer: bytes(path.join(root, 'kernel.elf')) }, hda: { buffer: bytes(disk) }, cmdline: 'open=musi', autostart: true, disable_speaker: true });
let serial = '', rate = 22050, on = false, until = 0, heard = [];
const now = () => performance.now() / 1000;
vm.add_listener('serial0-output-byte', b => { serial += String.fromCharCode(b); });
vm.bus.register('dac-tell-sampling-rate', r => { rate = r; }, null);
vm.bus.register('dac-enable', () => { on = true; }, null);
vm.bus.register('dac-disable', () => { on = false; }, null);
vm.bus.register('dac-send-data', d => { until = Math.max(until, now()) + d[0].length / rate; heard.push([rate, d[0], d[1]]); }, null);
setInterval(() => { if (on && until - now() < 0.1) vm.bus.send('dac-request-data'); }, 5);   // the page's speaker: never more than a tenth of a second ahead
const sleep = ms => new Promise(r => setTimeout(r, ms));
async function line(re, secs, what) {
  for (const end = now() + secs; now() < end; await sleep(50)) if (re.test(serial)) return;
  console.log('FAIL: ' + what + '\n' + serial.slice(-1500)); process.exit(1);
}
const key = s => vm.keyboard_send_scancodes([s, s | 0x80]);

await line(/music: library n=/, 120, 'Music did not open in v86'); key(0x39);
await line(/music: playing ALPHA/, 20, 'space did not play the first song'); await sleep(1000); key(0x31);
await line(/music: playing BRAVO/, 20, 'n did not move to BRAVO.WAV');
const fails = [], need = 11025 * 5;
let L, R;
for (const end = now() + 40; ; await sleep(200)) {
  const mine = heard.filter(h => h[0] === 11025); L = mine.flatMap(h => [...h[1]]); R = mine.flatMap(h => [...h[2]]);
  if (L.length > need + 11025 || now() > end) break;
}
const start = R.findIndex(v => Math.abs(v) > 0.1) + 4096;   // past the first blocks: a slow machine may still be drawing the window
function tone(s, hz, at, n) { let re = 0, im = 0; for (let i = at; i < at + n; i++) { const a = 2 * Math.PI * hz * i / 11025; re += s[i] * Math.cos(a); im -= s[i] * Math.sin(a); } return [Math.hypot(re, im) * 2 / n, Math.atan2(im, re)]; }
for (const [side, s, hz, other] of [['left', L, 660, 550], ['right', R, 550, 660]]) {
  if (s.length < start + need) { fails.push(`${side}: only ${s.length} frames came in 40 s`); continue; }
  let moved = 0, weak = 1, first = null;
  for (let at = start; at + 441 <= start + need; at += 441) {
    const [amp, ph] = tone(s, hz, at, 441); first ??= ph; weak = Math.min(weak, amp);
    moved = Math.max(moved, Math.abs(Math.atan2(Math.sin(ph - first), Math.cos(ph - first))));
  }
  const leak = tone(s, other, start, 11025)[0];
  console.log(`${side}: ${hz} Hz, never under ${weak.toFixed(2)} of full, its phase moves ${moved.toFixed(3)} rad in 5 s, the other side's ${other} Hz at ${leak.toFixed(4)}`);
  if (weak < 0.5) fails.push(`${side}: the ${hz} Hz tone drops to ${weak.toFixed(2)}`);
  if (moved > 0.15) fails.push(`${side}: the phase moves ${moved.toFixed(2)} rad: sound is skipped, repeated or missing between blocks`);
  if (leak > 0.01) fails.push(`${side}: the other side's tone is in it (${leak.toFixed(3)})`);
}
fs.rmSync(tmp, { recursive: true, force: true });
if (fails.length) { for (const f of fails) console.log('FAIL: ' + f); process.exit(1); }
console.log("PASS: in the browser demo's emulator a 16-bit stereo song comes out of the sound card whole: each side its own tone, no gap");
process.exit(0);

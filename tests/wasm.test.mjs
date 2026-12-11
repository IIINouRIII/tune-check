// Tests for the Tune Check core, compiled to WebAssembly. Node has no audio
// input, so every block is a tone made by the core itself.

import test from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';

const bytes = await readFile(new URL('../docs/tune.wasm', import.meta.url));
const { instance } = await WebAssembly.instantiate(bytes, {});
const ex = instance.exports;

const FRAMES = 4096;
const RATE = 48000;
const ptr = ex.tc_alloc(FRAMES * 4);
const view = new Float32Array(ex.memory.buffer, ptr, FRAMES);

function tone(hz) {
  ex.tc_tone(ptr, FRAMES, hz, RATE);
}

function near(a, b, tol) {
  return Math.abs(a - b) < tol;
}

test('the module exports the core and hands out a block', () => {
  assert.ok(ex.tc_detect, 'tc_detect is exported');
  assert.ok(ex.tc_alloc, 'tc_alloc is exported');
  assert.ok(ptr > 0, 'the block has an address');
  assert.equal(view.length, FRAMES);
});

test('a 440 Hz tone is detected at 440 Hz', () => {
  tone(440);
  const hz = ex.tc_detect(ptr, FRAMES, RATE);
  assert.ok(near(hz, 440, 0.3), 'got ' + hz);
  assert.equal(ex.tc_note(hz), 69);
  assert.ok(near(ex.tc_cents(hz), 0, 0.2), 'cents at A4');
});

test('confidence of a pure tone is high', () => {
  tone(440);
  ex.tc_detect(ptr, FRAMES, RATE);
  assert.ok(ex.tc_confidence() > 0.9, 'got ' + ex.tc_confidence());
});

test('the low E of a guitar is detected', () => {
  tone(82.41);
  const hz = ex.tc_detect(ptr, FRAMES, RATE);
  assert.ok(near(hz, 82.41, 0.15), 'got ' + hz);
  assert.equal(ex.tc_note(hz), 40);
});

test('the note table is right on both sides of A4', () => {
  assert.ok(near(ex.tc_freq(69), 440, 0.01));
  assert.ok(near(ex.tc_freq(60), 261.63, 0.01));
  assert.ok(near(ex.tc_freq(40), 82.41, 0.01));
});

test('cents are right for a sharp note', () => {
  assert.ok(near(ex.tc_cents(443), 11.76, 0.1));
  assert.ok(near(ex.tc_cents(430), -39.75, 0.1));
});

test('a tone with harmonics keeps its octave', () => {
  for (let i = 0; i < FRAMES; i++) {
    const t = i / RATE;
    view[i] = 0.4 * Math.sin(2 * Math.PI * 220 * t) +
              0.2 * Math.sin(2 * Math.PI * 440 * t) +
              0.1 * Math.sin(2 * Math.PI * 660 * t);
  }
  const hz = ex.tc_detect(ptr, FRAMES, RATE);
  assert.ok(near(hz, 220, 0.3), 'got ' + hz);
});

test('silence has no pitch and no level', () => {
  view.fill(0);
  assert.equal(ex.tc_detect(ptr, FRAMES, RATE), 0);
  assert.equal(ex.tc_level(ptr, FRAMES), 0);
});

test('level is the RMS of the block', () => {
  tone(440);
  assert.ok(near(ex.tc_level(ptr, FRAMES), 0.35355, 0.001));
});

test('the A4 calibration moves the cents', () => {
  ex.tc_set_a4(442);
  assert.ok(near(ex.tc_cents(442), 0, 0.05));
  assert.equal(ex.tc_note(442), 69);
  ex.tc_set_a4(440);
  assert.ok(near(ex.tc_cents(442), 7.85, 0.1));
});

test('the core self test passes 10 of 10', () => {
  assert.equal(ex.tc_selftest(), 10);
});

test('the wasm stays small', () => {
  assert.ok(bytes.byteLength < 20000, 'got ' + bytes.byteLength + ' bytes');
});

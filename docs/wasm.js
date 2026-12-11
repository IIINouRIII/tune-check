// Loader for the C++ core compiled to WebAssembly. No emscripten, no libc:
// the module exports plain C functions and one memory.

(function (root) {
  'use strict';

  function Core(ex) {
    this.ex = ex;
  }

  // One float block inside the core, reused for every audio frame. frames is
  // 4096 for the live tuner.
  Core.prototype.block = function (frames) {
    const ex = this.ex;
    const ptr = ex.tc_alloc(frames * 4);
    if (!ptr) throw new Error('The core has no memory for ' + frames + ' samples.');
    return { ptr: ptr, view: new Float32Array(ex.memory.buffer, ptr, frames) };
  };

  // Copies samples into the block and asks the core for the pitch.
  Core.prototype.analyze = function (block, samples, rate) {
    const ex = this.ex;
    block.view.set(samples);
    const hz = ex.tc_detect(block.ptr, block.view.length, rate);
    const level = ex.tc_level(block.ptr, block.view.length);
    if (!(hz > 0)) return { hz: 0, note: -1, cents: 0, confidence: 0, level: level };
    return {
      hz: hz,
      note: ex.tc_note(hz),
      cents: ex.tc_cents(hz),
      confidence: ex.tc_confidence(),
      level: level
    };
  };

  // Fills a block with a test sine at amplitude 0.5.
  Core.prototype.tone = function (block, hz, rate) {
    return this.ex.tc_tone(block.ptr, block.view.length, hz, rate);
  };

  Core.prototype.setA4 = function (hz) { this.ex.tc_set_a4(hz); };
  Core.prototype.a4 = function () { return this.ex.tc_a4(); };
  Core.prototype.note = function (hz) { return this.ex.tc_note(hz); };
  Core.prototype.cents = function (hz) { return this.ex.tc_cents(hz); };
  Core.prototype.centsBetween = function (hz, ref) { return this.ex.tc_cents_between(hz, ref); };
  Core.prototype.freq = function (midi) { return this.ex.tc_freq(midi); };
  Core.prototype.selftest = function () { return this.ex.tc_selftest(); };

  async function load(url) {
    const res = await fetch(url);
    if (!res.ok) throw new Error('Cannot load the core (' + res.status + ').');
    const bytes = await res.arrayBuffer();
    const { instance } = await WebAssembly.instantiate(bytes, {});
    if (!instance.exports.tc_detect) throw new Error('The core has no tc_detect export.');
    return new Core(instance.exports);
  }

  root.TuneCheckCore = { load: load };
})(typeof window !== 'undefined' ? window : globalThis);

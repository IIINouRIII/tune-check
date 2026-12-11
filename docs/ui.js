// Tune Check page: microphone tuner, reference tones, WAV analysis and the
// gauge. All pitch maths lives in the C++ core (tune.wasm).

(function () {
  'use strict';

  const NAMES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];
  const FRAMES = 4096;
  const REFERENCES = [40, 45, 50, 55, 59, 64, 69];
  const $ = function (id) { return document.getElementById(id); };

  const css = getComputedStyle(document.documentElement);
  const INK = css.getPropertyValue('--ink').trim() || '#e6f0ed';
  const MUTED = css.getPropertyValue('--muted').trim() || '#93a8a2';
  const LINE = css.getPropertyValue('--line').trim() || '#1d3330';
  const GOOD = css.getPropertyValue('--good').trim() || '#3fd6a8';
  const BAD = css.getPropertyValue('--bad').trim() || '#ff7b72';
  const WARN = css.getPropertyValue('--warn').trim() || '#e3b341';
  const ACCENT = css.getPropertyValue('--accent').trim() || '#2dd4bf';

  let core = null;
  let block = null;
  let ctx = null;
  let analyser = null;
  let stream = null;
  let micSource = null;
  let player = null;
  let decoded = null;
  let decodedLabel = '';
  let running = false;
  let lastHit = 0;
  let needle = 0;
  let lastActive = false;
  let refOsc = null;
  let refGain = null;
  let refButton = null;
  const frame = new Float32Array(FRAMES);

  function noteName(midi) {
    return NAMES[((midi % 12) + 12) % 12] + (Math.floor(midi / 12) - 1);
  }

  function fmtHz(hz) {
    return hz >= 100 ? hz.toFixed(1) : hz.toFixed(2);
  }

  function centsClass(cents) {
    const a = Math.abs(cents);
    return a <= 5 ? 'good' : a <= 15 ? 'warn' : 'bad';
  }

  function status(text, kind) {
    const el = $('status');
    el.textContent = text;
    el.className = 'status' + (kind ? ' ' + kind : '');
  }

  // ------------------------------------------------------------- audio set ---

  function ensureContext() {
    if (!ctx) {
      const AC = window.AudioContext || window.webkitAudioContext;
      ctx = new AC();
      analyser = ctx.createAnalyser();
      analyser.fftSize = FRAMES;
      analyser.smoothingTimeConstant = 0;
    }
    if (ctx.state === 'suspended') ctx.resume();
    return ctx;
  }

  function stopMic() {
    running = false;
    if (stream) {
      stream.getTracks().forEach(function (t) { t.stop(); });
      stream = null;
    }
    if (micSource) {
      try { micSource.disconnect(); } catch (e) { /* already gone */ }
      micSource = null;
    }
  }

  function stopPlayback() {
    if (player) {
      try { player.onended = null; player.stop(); } catch (e) { /* already stopped */ }
      try { player.disconnect(); } catch (e) { /* already gone */ }
      player = null;
    }
  }

  function stopReference() {
    if (refOsc) {
      try {
        if (refGain) {
          refGain.gain.setTargetAtTime(0, ctx.currentTime, 0.02);
          refOsc.stop(ctx.currentTime + 0.09);
        } else {
          refOsc.stop();
        }
      } catch (e) { /* already stopped */ }
      refOsc = null;
      refGain = null;
    }
    if (refButton) {
      refButton.classList.remove('active');
      refButton = null;
    }
  }

  function idle(text) {
    $('note').textContent = '\u00a0';
    $('note').className = 'note idle';
    $('cents').textContent = text;
    $('cents').className = 'cents';
    drawGauge(0, false, false);
  }

  function stopAll() {
    stopMic();
    stopPlayback();
    stopReference();
    $('mic').disabled = !core;
    $('stop').disabled = true;
    $('meterFill').style.width = '0%';
    $('hz').textContent = 'Start the microphone or load a sample file';
    idle('stopped');
    status('Microphone is off. Your audio stays on this computer.');
    document.title = 'Tune Check — a chromatic tuner whose core is C++';
  }

  // ------------------------------------------------------------- detection ---

  function showIdle(reason) {
    $('note').textContent = '\u00a0';
    $('note').className = 'note idle';
    $('cents').textContent = reason;
    $('cents').className = 'cents';
    drawGauge(0, false, false);
  }

  function showDetection(r) {
    const level = Math.max(0, Math.min(1, r.level * 4));
    $('meterFill').style.width = (level * 100).toFixed(1) + '%';

    if (!(r.hz > 0) || r.note < 0 || r.confidence < 0.5) {
      if (performance.now() - lastHit > 350) {
        showIdle(r.level > 0.003 ? 'a signal, but no clear note' : 'quiet');
      }
      return;
    }

    lastHit = performance.now();
    const cents = Math.max(-50, Math.min(50, r.cents));
    const name = noteName(r.note);

    $('note').textContent = name;
    $('note').className = 'note';
    const cEl = $('cents');
    cEl.textContent = (cents >= 0 ? '+' : '') + cents.toFixed(1) + ' cents';
    cEl.className = 'cents ' + centsClass(cents);
    $('hz').textContent = fmtHz(r.hz) + ' Hz';
    document.title = name + ' ' + (cents >= 0 ? '+' : '') + cents.toFixed(0) + ' cents — Tune Check';
    drawGauge(cents, true, !running);   // a file jumps, a live note glides
  }

  function loop() {
    if (!running) return;
    requestAnimationFrame(loop);
    analyser.getFloatTimeDomainData(frame);
    showDetection(core.analyze(block, frame, ctx.sampleRate));
  }

  async function startMic() {
    if (!core || running) return;
    ensureContext();
    stopReference();
    try {
      stream = await navigator.mediaDevices.getUserMedia({
        audio: { echoCancellation: false, noiseSuppression: false, autoGainControl: false }
      });
    } catch (err) {
      status('The browser did not allow the microphone. Use a sample file instead.', 'bad');
      return;
    }
    stopPlayback();
    micSource = ctx.createMediaStreamSource(stream);
    micSource.connect(analyser);   // no path to the speakers: no feedback loop
    running = true;
    $('mic').disabled = true;
    $('stop').disabled = false;
    status('Listening. Play one note near the microphone.', 'good');
    loop();
  }

  // ------------------------------------------------------- reference tones ---

  function buildReferences() {
    const box = $('refs');
    box.innerHTML = '';
    REFERENCES.forEach(function (midi) {
      const hz = core.freq(midi);
      const b = document.createElement('button');
      b.type = 'button';
      b.title = 'Play ' + noteName(midi) + ' at ' + hz.toFixed(2) + ' Hz';
      const name = document.createElement('b');
      name.textContent = noteName(midi);
      const val = document.createElement('span');
      val.textContent = hz.toFixed(1) + ' Hz';
      b.appendChild(name);
      b.appendChild(val);
      b.addEventListener('click', function () { playReference(midi, b); });
      box.appendChild(b);
    });
  }

  function playReference(midi, button) {
    if (!core) return;
    ensureContext();
    if (refButton === button) {
      stopReference();
      status('Reference tone stopped.');
      return;
    }
    stopReference();
    stopPlayback();
    stopMic();
    $('mic').disabled = false;
    $('stop').disabled = true;

    const hz = core.freq(midi);
    const osc = ctx.createOscillator();
    osc.type = 'sine';
    osc.frequency.value = hz;
    const gain = ctx.createGain();
    gain.gain.setValueAtTime(0, ctx.currentTime);
    gain.gain.linearRampToValueAtTime(0.16, ctx.currentTime + 0.02);
    osc.connect(gain);
    gain.connect(ctx.destination);
    osc.start();
    refOsc = osc;
    refGain = gain;
    refButton = button;
    button.classList.add('active');
    status('Reference ' + noteName(midi) + ' at ' + hz.toFixed(2) + ' Hz. Click again to stop.', 'good');
  }

  // ------------------------------------------------------------ WAV files ---

  function drawWave(ch, at) {
    const canvas = $('wave');
    const h = 90;
    const dpr = Math.min(window.devicePixelRatio || 1, 2);
    const w = canvas.clientWidth || 300;
    canvas.width = Math.round(w * dpr);
    canvas.height = Math.round(h * dpr);
    const g = canvas.getContext('2d');
    g.setTransform(dpr, 0, 0, dpr, 0, 0);
    g.clearRect(0, 0, w, h);

    const mid = h / 2;
    const scale = h / 2 - 6;
    g.strokeStyle = ACCENT;
    g.globalAlpha = 0.8;
    g.lineWidth = 1;
    g.beginPath();
    const step = Math.max(1, Math.floor(ch.length / w));
    for (let i = 0; i < w; i++) {
      let peak = 0;
      const from = i * step;
      const to = Math.min(ch.length, from + step);
      for (let j = from; j < to; j++) {
        const v = Math.abs(ch[j]);
        if (v > peak) peak = v;
      }
      const y = peak * scale;
      g.moveTo(i + 0.5, mid - y);
      g.lineTo(i + 0.5, mid + y);
    }
    g.stroke();
    g.globalAlpha = 1;

    // The window that was measured.
    const x = Math.max(0, Math.min(w, (at / ch.length) * w));
    const ww = Math.max(2, Math.min(w - x, (FRAMES / ch.length) * w));
    g.fillStyle = ACCENT;
    g.globalAlpha = 0.16;
    g.fillRect(x, 0, ww, h);
    g.globalAlpha = 1;

    g.strokeStyle = LINE;
    g.beginPath();
    g.moveTo(0, mid + 0.5);
    g.lineTo(w, mid + 0.5);
    g.stroke();
  }

  function setRows(pairs) {
    const box = $('rows');
    box.innerHTML = '';
    pairs.forEach(function (pair) {
      const row = document.createElement('div');
      row.className = 'row';
      const key = document.createElement('span');
      key.textContent = pair[0];
      const val = document.createElement('b');
      val.textContent = pair[1];
      row.appendChild(key);
      row.appendChild(val);
      box.appendChild(row);
    });
  }

  function measure(audio, label) {
    const ch = audio.getChannelData(0);
    const rate = audio.sampleRate;
    const win = new Float32Array(FRAMES);
    const results = [];

    [0.3, 0.5, 0.7].forEach(function (frac) {
      const at = Math.max(0, Math.min(Math.max(0, ch.length - FRAMES),
                                      Math.floor(ch.length * frac) - FRAMES / 2));
      win.fill(0);
      const take = Math.max(0, Math.min(FRAMES, ch.length - at));
      win.set(ch.subarray(at, at + take));
      const r = core.analyze(block, win, rate);
      if (r.hz > 0) {
        r.at = at;
        results.push(r);
      }
    });

    $('result').classList.remove('hidden');
    const noteEl = $('resultNote');
    const centsEl = $('resultCents');
    const channels = audio.numberOfChannels;

    if (!results.length) {
      noteEl.textContent = 'no pitch';
      centsEl.textContent = 'No clear note in this file.';
      centsEl.className = 'result-cents';
      setRows([
        ['Length', audio.duration.toFixed(2) + ' s'],
        ['Format', rate + ' Hz, ' + (channels === 1 ? 'mono' : channels + ' channels')],
        ['Windows', '0 of 3 with a pitch'],
        ['File', label]
      ]);
      drawWave(ch, 0);
      status('No clear pitch in ' + label + '.', 'bad');
      return;
    }

    const byPitch = results.map(function (r) { return r.hz; }).sort(function (a, b) { return a - b; });
    const median = results[Math.floor(results.length / 2)];
    const hz = byPitch[Math.floor(byPitch.length / 2)];
    const midi = core.note(hz);
    const cents = core.cents(hz);

    showDetection({
      hz: hz,
      note: midi,
      cents: cents,
      confidence: median.confidence,
      level: median.level
    });

    noteEl.textContent = noteName(midi);
    centsEl.textContent = (cents >= 0 ? '+' : '') + cents.toFixed(1) + ' cents · ' +
      (Math.abs(cents) <= 5 ? 'in tune' : Math.abs(cents) <= 15 ? 'close' : 'off');
    centsEl.className = 'result-cents ' + centsClass(cents);

    setRows([
      ['Note', noteName(midi)],
      ['Pitch', fmtHz(hz) + ' Hz'],
      ['Cents', (cents >= 0 ? '+' : '') + cents.toFixed(2)],
      ['Confidence', Math.round(median.confidence * 100) + ' %'],
      ['Length', audio.duration.toFixed(2) + ' s'],
      ['Format', rate + ' Hz, ' + (channels === 1 ? 'mono' : channels + ' channels')],
      ['Windows', results.length + ' of 3 with a pitch'],
      ['File', label]
    ]);

    drawWave(ch, median.at);
    status('Measured ' + label + '.', 'good');
  }

  async function loadBytes(arrayBuffer, label) {
    ensureContext();
    let audio;
    try {
      audio = await ctx.decodeAudioData(arrayBuffer.slice(0));
    } catch (err) {
      status('This file is not audio the browser can read.', 'bad');
      return;
    }
    decoded = audio;
    decodedLabel = label;
    measure(audio, label);
  }

  async function readFile(file) {
    status('Reading ' + file.name + '…');
    try {
      await loadBytes(await file.arrayBuffer(), file.name);
    } catch (err) {
      status('Cannot read that file.', 'bad');
    }
  }

  async function loadSample(button) {
    const name = button.getAttribute('data-sample');
    status('Loading ' + name + '…');
    try {
      const res = await fetch('samples/' + name);
      if (!res.ok) throw new Error('status ' + res.status);
      await loadBytes(await res.arrayBuffer(), name);
    } catch (err) {
      status('The sample did not load.', 'bad');
    }
  }

  function playDecoded() {
    if (!decoded || !core) return;
    ensureContext();
    stopReference();
    stopPlayback();
    stopMic();

    const src = ctx.createBufferSource();
    src.buffer = decoded;
    src.connect(analyser);
    src.connect(ctx.destination);
    src.start();
    player = src;
    running = true;
    $('mic').disabled = true;
    $('stop').disabled = false;
    status('Playing ' + decodedLabel + '.', 'good');
    loop();

    src.onended = function () {
      if (player !== src) return;
      player = null;
      running = false;
      $('mic').disabled = false;
      $('stop').disabled = true;
      $('meterFill').style.width = '0%';
      showIdle('the file ended');
      status('Playback ended.', '');
    };
  }

  // ----------------------------------------------------------------- gauge ---

  function drawGauge(cents, active, instant) {
    const canvas = $('gauge');
    const cssH = 210;
    const dpr = Math.min(window.devicePixelRatio || 1, 2);
    const w = canvas.clientWidth || 520;
    if (canvas.width !== Math.round(w * dpr) || canvas.height !== Math.round(cssH * dpr)) {
      canvas.width = Math.round(w * dpr);
      canvas.height = Math.round(cssH * dpr);
    }
    const g = canvas.getContext('2d');
    g.setTransform(dpr, 0, 0, dpr, 0, 0);
    g.clearRect(0, 0, w, cssH);

    if (instant) needle = cents;
    else needle += (cents - needle) * 0.3;
    lastActive = active;

    const cx = w / 2;
    const cy = cssH - 34;
    const r = Math.min(w * 0.42, (cssH - 70) * 0.95);
    const span = Math.PI / 3;
    const angle = function (c) {
      return -Math.PI / 2 + (Math.max(-50, Math.min(50, c)) / 50) * span;
    };

    const bands = [[BAD, -50, -15], [WARN, -15, -5], [GOOD, -5, 5], [WARN, 5, 15], [BAD, 15, 50]];
    g.lineCap = 'round';
    g.lineWidth = 9;
    g.globalAlpha = active ? 1 : 0.4;
    bands.forEach(function (b) {
      g.beginPath();
      g.strokeStyle = b[0];
      g.arc(cx, cy, r, angle(b[1]), angle(b[2]));
      g.stroke();
    });
    g.globalAlpha = 1;

    for (let c = -50; c <= 50; c += 5) {
      const a = angle(c);
      const long = c % 25 === 0;
      g.beginPath();
      g.strokeStyle = MUTED;
      g.globalAlpha = long ? 0.75 : 0.35;
      g.lineWidth = 1;
      g.moveTo(cx + Math.cos(a) * (r - (long ? 24 : 18)), cy + Math.sin(a) * (r - (long ? 24 : 18)));
      g.lineTo(cx + Math.cos(a) * (r - 12), cy + Math.sin(a) * (r - 12));
      g.stroke();
    }
    g.globalAlpha = 1;

    g.fillStyle = MUTED;
    g.font = '12px ui-monospace, SFMono-Regular, Menlo, monospace';
    g.textAlign = 'center';
    [-50, 0, 50].forEach(function (c) {
      const a = angle(c);
      g.fillText(c > 0 ? '+' + c : String(c),
                 cx + Math.cos(a) * (r - 38),
                 cy + Math.sin(a) * (r - 38) + 4);
    });

    const a = angle(active ? needle : 0);
    g.strokeStyle = active ? (Math.abs(needle) <= 5 ? GOOD : INK) : MUTED;
    g.lineWidth = 3;
    g.lineCap = 'round';
    g.beginPath();
    g.moveTo(cx, cy);
    g.lineTo(cx + Math.cos(a) * (r - 8), cy + Math.sin(a) * (r - 8));
    g.stroke();

    g.beginPath();
    g.fillStyle = ACCENT;
    g.arc(cx, cy, 7, 0, Math.PI * 2);
    g.fill();
    g.beginPath();
    g.fillStyle = INK;
    g.globalAlpha = 0.35;
    g.arc(cx, cy, 3, 0, Math.PI * 2);
    g.fill();
    g.globalAlpha = 1;
  }

  // ----------------------------------------------------------------- wiring ---

  function wire() {
    $('mic').addEventListener('click', startMic);
    $('stop').addEventListener('click', stopAll);
    $('play').addEventListener('click', playDecoded);

    $('cal').addEventListener('change', function () {
      core.setA4(parseFloat(this.value));
      buildReferences();
      if (decoded) measure(decoded, decodedLabel);
    });

    const drop = $('drop');
    const input = $('file');
    drop.addEventListener('click', function () { input.click(); });
    drop.addEventListener('keydown', function (e) {
      if (e.key === 'Enter' || e.key === ' ') {
        e.preventDefault();
        input.click();
      }
    });
    input.addEventListener('change', function () {
      if (input.files && input.files[0]) readFile(input.files[0]);
    });
    ['dragenter', 'dragover'].forEach(function (t) {
      drop.addEventListener(t, function (e) {
        e.preventDefault();
        drop.classList.add('hot');
      });
    });
    ['dragleave', 'drop'].forEach(function (t) {
      drop.addEventListener(t, function (e) {
        e.preventDefault();
        drop.classList.remove('hot');
      });
    });
    drop.addEventListener('drop', function (e) {
      const file = e.dataTransfer && e.dataTransfer.files && e.dataTransfer.files[0];
      if (file) readFile(file);
    });

    Array.prototype.forEach.call(document.querySelectorAll('[data-sample]'), function (b) {
      b.addEventListener('click', function () { loadSample(b); });
    });

    window.addEventListener('resize', function () {
      drawGauge(needle, lastActive, true);
      if (decoded) {
        const ch = decoded.getChannelData(0);
        drawWave(ch, 0);
      }
    });
  }

  async function boot() {
    drawGauge(0, false, true);
    try {
      core = await TuneCheckCore.load('tune.wasm');
    } catch (err) {
      status('The C++ core did not load: ' + err.message, 'bad');
      $('mic').disabled = true;
      return;
    }
    block = core.block(FRAMES);
    buildReferences();
    wire();
    $('mic').disabled = false;
    drawGauge(0, false, true);
  }

  if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', boot);
  } else {
    boot();
  }
})();

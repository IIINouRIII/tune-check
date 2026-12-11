// Tune Check core - pitch detection and note maths for a tuner.
//
// Freestanding C++17: no libc, no STL, no exceptions and no maths library.
// The same file builds for wasm32 (the web page) and natively (the command
// line tool and the tests).
//
// Input: one block of mono samples as float, plus the sample rate.
// Output: the fundamental frequency in Hz, or 0 when there is no clear pitch.
//
// The detector is YIN (de Cheveigne and Kawahara, 2002): squared difference
// function, cumulative mean normalised difference, the first dip under a
// threshold, then a parabola for the sub-sample minimum. Sine, cosine, square
// root and log2 are written here, because the wasm build links no libm.

typedef unsigned char u8;
typedef unsigned int u32;
typedef int i32;
typedef float f32;

// ---------------------------------------------------------------- memory ----

static const u32 kArenaBytes = 4u << 20;
__attribute__((aligned(16))) static u8 gArena[kArenaBytes];
static u32 gArenaTop = 0;

static void* alloc(u32 bytes) {
  u32 at = (gArenaTop + 15u) & ~15u;
  if (bytes > kArenaBytes || at + bytes > kArenaBytes) return 0;
  gArenaTop = at + bytes;
  u8* b = gArena + at;
  for (u32 i = 0; i < bytes; i++) b[i] = 0;
  return b;
}

// ----------------------------------------------------------- small maths ----

static f32 absf32(f32 x) { return x < 0.0f ? -x : x; }
static f32 floorf32(f32 x) { return __builtin_floorf(x); }
static f32 sqrtf32(f32 x) { return __builtin_sqrtf(x); }

static const f32 kPi = 3.14159265358979f;
static const f32 kTwoPi = 6.28318530717959f;

// Sine with a range reduction to [-pi/2, pi/2] and a Taylor series to r^11.
// The error is below 1e-8, which is far more than a tuner needs.
static f32 sinf32(f32 x) {
  f32 turns = floorf32(x / kTwoPi + 0.5f);
  f32 r = x - turns * kTwoPi;
  if (r > 1.5707963268f) r = kPi - r;
  else if (r < -1.5707963268f) r = -kPi - r;
  f32 r2 = r * r;
  return r * (1.0f + r2 * (-1.66666672e-1f + r2 * (8.33333377e-3f +
         r2 * (-1.98412698e-4f + r2 * (2.75573192e-6f + r2 * (-2.50521084e-8f))))));
}

// log2 by taking the exponent apart and a fast series on the mantissa.
// The mantissa is kept in [0.707, 1.414), so the series converges quickly and
// the result is accurate to about 1e-7 - under a thousandth of a cent.
static f32 log2f32(f32 x) {
  if (!(x > 0.0f)) return 0.0f;
  union { f32 f; u32 u; } v;
  v.f = x;
  i32 e = (i32)((v.u >> 23) & 0xFFu) - 127;
  v.u = (v.u & 0x007FFFFFu) | 0x3F800000u;
  f32 m = v.f;
  if (m > 1.41421354f) { m *= 0.5f; e += 1; }
  f32 y = (m - 1.0f) / (m + 1.0f);
  f32 y2 = y * y;
  f32 ln = 2.0f * y * (1.0f + y2 * (0.333333333f + y2 * (0.2f +
          y2 * (0.142857143f + y2 * 0.111111111f))));
  return (f32)e + ln * 1.44269504f;
}

// --------------------------------------------------------------- detector ---

static const i32 kMaxLag = 2400;   // one period at 40 Hz and 96 kHz
static const i32 kMaxWindow = 8192;
static f32 gDiff[kMaxLag + 1];
static f32 gCmnd[kMaxLag + 1];
static f32 gPitch = 0.0f;
static f32 gConfidence = 0.0f;
static f32 gA4 = 440.0f;

// YIN. Returns Hz, or 0 when the block has no clear period.
extern "C" f32 tc_detect(const f32* x, i32 n, f32 rate) {
  gPitch = 0.0f;
  gConfidence = 0.0f;
  if (!x || n < 512 || !(rate > 1000.0f)) return 0.0f;
  if (n > 65536) n = 65536;

  i32 minLag = (i32)(rate / 2000.0f);
  if (minLag < 2) minLag = 2;
  i32 maxLag = (i32)(rate / 40.0f);
  if (maxLag > kMaxLag) maxLag = kMaxLag;
  if (maxLag > n - 256) maxLag = n - 256;
  if (maxLag <= minLag + 2) return 0.0f;

  i32 window = n - maxLag;
  if (window > kMaxWindow) window = kMaxWindow;
  if (window < 256) return 0.0f;

  f32 energy = 0.0f;
  for (i32 i = 0; i < window + maxLag; i++) energy += x[i] * x[i];
  if (energy < 1e-12f) return 0.0f;

  for (i32 tau = 1; tau <= maxLag; tau++) {
    f32 sum = 0.0f;
    const f32* a = x;
    const f32* b = x + tau;
    for (i32 i = 0; i < window; i++) {
      f32 d = a[i] - b[i];
      sum += d * d;
    }
    gDiff[tau] = sum;
  }

  // Cumulative mean normalised difference: removes the bias towards long lags.
  gCmnd[0] = 1.0f;
  f32 running = 0.0f;
  for (i32 tau = 1; tau <= maxLag; tau++) {
    running += gDiff[tau];
    gCmnd[tau] = running > 1e-20f ? gDiff[tau] * (f32)tau / running : 1.0f;
  }

  // First dip under the threshold is the period; it beats octave errors.
  i32 pick = -1;
  for (i32 tau = minLag; tau <= maxLag; tau++) {
    if (gCmnd[tau] < 0.15f) {
      while (tau + 1 <= maxLag && gCmnd[tau + 1] < gCmnd[tau]) tau++;
      pick = tau;
      break;
    }
  }
  if (pick < 0) {
    f32 low = 1e30f;
    for (i32 tau = minLag; tau <= maxLag; tau++) {
      if (gCmnd[tau] < low) { low = gCmnd[tau]; pick = tau; }
    }
    if (pick < 0 || low > 0.55f) return 0.0f;
  }

  // Parabola through three points of the difference curve, for the fraction of
  // a sample: a 440 Hz tone at 48 kHz has a period of 109.09 samples.
  f32 period = (f32)pick;
  if (pick > 1 && pick < maxLag) {
    f32 y0 = gCmnd[pick - 1], y1 = gCmnd[pick], y2 = gCmnd[pick + 1];
    f32 den = y0 - 2.0f * y1 + y2;
    if (absf32(den) > 1e-12f) {
      f32 shift = 0.5f * (y0 - y2) / den;
      if (shift > -1.0f && shift < 1.0f) period += shift;
    }
  }

  f32 hz = rate / period;
  if (hz < 35.0f || hz > 2200.0f) return 0.0f;

  f32 conf = 1.0f - gCmnd[pick < maxLag + 1 ? pick : maxLag];
  if (conf < 0.0f) conf = 0.0f;
  if (conf > 1.0f) conf = 1.0f;
  gConfidence = conf;
  gPitch = hz;
  return hz;
}

extern "C" f32 tc_confidence() { return gConfidence; }

extern "C" f32 tc_level(const f32* x, i32 n) {
  if (!x || n <= 0) return 0.0f;
  f32 sum = 0.0f;
  for (i32 i = 0; i < n; i++) sum += x[i] * x[i];
  return sqrtf32(sum / (f32)n);
}

// ------------------------------------------------------------- note maths ---

// One semitone above A, as exact as a float holds: 2^(k/12).
static const f32 kSemitone[12] = {
  1.0f, 1.05946309f, 1.12246205f, 1.18920712f, 1.25992105f, 1.33483985f,
  1.41421356f, 1.49830708f, 1.58740105f, 1.68179283f, 1.78179744f, 1.88774863f
};

extern "C" void tc_set_a4(f32 hz) {
  if (hz >= 400.0f && hz <= 480.0f) gA4 = hz;
}

extern "C" f32 tc_a4() { return gA4; }

// MIDI number of a frequency: 69 is A4. -1 when out of the 0..127 range.
extern "C" i32 tc_note(f32 hz) {
  if (!(hz > 0.0f)) return -1;
  f32 semis = 69.0f + 12.0f * log2f32(hz / gA4);
  i32 note = (i32)floorf32(semis + 0.5f);
  if (note < 0 || note > 127) return -1;
  return note;
}

// Cents from the nearest note, in [-50, 50].
extern "C" f32 tc_cents(f32 hz) {
  i32 note = tc_note(hz);
  if (note < 0) return 0.0f;
  f32 semis = 69.0f + 12.0f * log2f32(hz / gA4);
  return (semis - (f32)note) * 100.0f;
}

// Cents between two frequencies, positive when hz is higher.
extern "C" f32 tc_cents_between(f32 hz, f32 ref) {
  if (!(hz > 0.0f) || !(ref > 0.0f)) return 0.0f;
  return 1200.0f * log2f32(hz / ref);
}

// Frequency of a MIDI note. A4 is the calibration, so it follows tc_set_a4.
extern "C" f32 tc_freq(i32 midi) {
  if (midi < 0 || midi > 127) return 0.0f;
  i32 d = midi - 69;
  i32 octaves = d / 12;
  i32 step = d - octaves * 12;
  if (step < 0) { step += 12; octaves -= 1; }
  f32 hz = gA4 * kSemitone[step];
  while (octaves > 0) { hz *= 2.0f; octaves--; }
  while (octaves < 0) { hz *= 0.5f; octaves++; }
  return hz;
}

// ------------------------------------------------------------ test signal ---

// Fills the block with a sine of amplitude 0.5. The page and the tests use it
// to check the detector without a microphone.
extern "C" i32 tc_tone(f32* out, i32 n, f32 hz, f32 rate) {
  if (!out || n <= 0 || !(hz > 0.0f) || !(rate > 0.0f)) return -1;
  f32 step = kTwoPi * hz / rate;
  for (i32 i = 0; i < n; i++) out[i] = 0.5f * sinf32(step * (f32)i);
  return n;
}

// Ten checks in the core itself: tones, harmonics, note names, cents, level
// and silence. Returns how many passed, so the CLI can report 10 of 10.
extern "C" i32 tc_selftest() {
  static f32 buf[4096];
  const i32 n = 4096;
  const f32 rate = 48000.0f;
  i32 pass = 0;

  tc_set_a4(440.0f);

  tc_tone(buf, n, 440.0f, rate);
  if (absf32(tc_detect(buf, n, rate) - 440.0f) < 0.3f) pass++;

  tc_tone(buf, n, 329.63f, rate);
  if (absf32(tc_detect(buf, n, rate) - 329.63f) < 0.3f) pass++;

  tc_tone(buf, n, 82.41f, rate);
  f32 low = tc_detect(buf, n, rate);
  if (absf32(low - 82.41f) < 0.15f) pass++;

  if (tc_note(440.0f) == 69) pass++;
  if (tc_note(261.63f) == 60) pass++;
  if (absf32(tc_cents(443.0f) - 11.76f) < 0.1f) pass++;
  if (absf32(tc_freq(69) - 440.0f) < 0.01f) pass++;

  // A tone with a strong second and third harmonic: the period stays the same.
  for (i32 i = 0; i < n; i++) {
    f32 t = (f32)i / rate;
    buf[i] = 0.4f * sinf32(kTwoPi * 220.0f * t) +
             0.2f * sinf32(kTwoPi * 440.0f * t) +
             0.1f * sinf32(kTwoPi * 660.0f * t);
  }
  if (absf32(tc_detect(buf, n, rate) - 220.0f) < 0.3f) pass++;

  tc_tone(buf, n, 440.0f, rate);
  f32 level = tc_level(buf, n);
  if (absf32(level - 0.35355339f) < 0.001f) pass++;

  for (i32 i = 0; i < n; i++) buf[i] = 0.0f;
  if (tc_detect(buf, n, rate) == 0.0f) pass++;

  tc_set_a4(440.0f);
  return pass;
}

extern "C" {

void tc_reset() {
  gArenaTop = 0;
  gPitch = 0.0f;
  gConfidence = 0.0f;
  gA4 = 440.0f;
}

// Returns the address of a zeroed block inside the arena, or 0. The page keeps
// one block and reuses it for every audio frame. Only the wasm build shares its
// memory with a host, so a native build reports the offset in the arena instead.
i32 tc_alloc(i32 bytes) {
  if (bytes <= 0) return 0;
  void* p = alloc((u32)bytes);
  if (!p) return 0;
#if defined(__wasm__)
  return (i32)(unsigned long)(p);
#else
  return (i32)((u8*)p - gArena) + 1;
#endif
}

}

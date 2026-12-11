// Native test for the Tune Check core: tones, harmonics, note names, cents,
// calibration and silence.

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

extern "C" {
float tc_detect(const float* x, int n, float rate);
float tc_confidence();
float tc_level(const float* x, int n);
void tc_set_a4(float hz);
float tc_a4();
int tc_note(float hz);
float tc_cents(float hz);
float tc_cents_between(float hz, float ref);
float tc_freq(int midi);
int tc_tone(float* out, int n, float hz, float rate);
int tc_selftest();
int tc_alloc(int bytes);
void tc_reset();
}

static int failures = 0;

static void check(bool ok, const char* what) {
  std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) failures++;
}

static const int N = 4096;
static const float RATE = 48000.0f;
static const double PI = 3.14159265358979;

static std::vector<float> tone(float hz) {
  std::vector<float> v((size_t)N);
  tc_tone(v.data(), N, hz, RATE);
  return v;
}

static bool near(double a, double b, double tol) { return std::fabs(a - b) < tol; }

int main() {
  tc_reset();

  // A pure sine at concert pitch.
  std::vector<float> a4 = tone(440.0f);
  float hz = tc_detect(a4.data(), N, RATE);
  check(near(hz, 440.0, 0.3), "detects A4 at 440 Hz");
  check(tc_confidence() > 0.9f, "confidence of a pure tone is high");

  // The notes around it.
  check(tc_note(440.0f) == 69, "A4 is MIDI note 69");
  check(tc_note(261.63f) == 60, "middle C is MIDI note 60");
  check(tc_note(82.41f) == 40, "the low E string is MIDI note 40");
  check(near(tc_cents(440.0f), 0.0, 0.01), "A4 is zero cents");
  check(near(tc_cents(443.0f), 11.76, 0.1), "443 Hz is 11.8 cents sharp");
  check(near(tc_cents(430.0f), -39.75, 0.1), "430 Hz is 39.8 cents flat");

  // Frequencies of notes, both sides of A4 and far below it.
  check(near(tc_freq(69), 440.0, 0.01), "note 69 is 440 Hz");
  check(near(tc_freq(60), 261.63, 0.01), "note 60 is 261.63 Hz");
  check(near(tc_freq(40), 82.41, 0.01), "note 40 is 82.41 Hz");
  check(near(tc_freq(21), 27.5, 0.01), "note 21 is 27.5 Hz");

  // A low note: the detector needs a long enough window for it.
  std::vector<float> e2 = tone(82.41f);
  check(near(tc_detect(e2.data(), N, RATE), 82.41, 0.15), "detects the low E at 82.41 Hz");

  // A tone with harmonics: the fundamental must not jump an octave.
  std::vector<float> rich((size_t)N);
  for (int i = 0; i < N; i++) {
    double t = (double)i / RATE;
    rich[(size_t)i] = (float)(0.4 * std::sin(2 * PI * 220.0 * t) +
                              0.2 * std::sin(2 * PI * 440.0 * t) +
                              0.1 * std::sin(2 * PI * 660.0 * t));
  }
  check(near(tc_detect(rich.data(), N, RATE), 220.0, 0.3), "harmonics do not shift the octave");

  // A quiet tone still has a period.
  std::vector<float> quiet((size_t)N);
  for (int i = 0; i < N; i++) quiet[(size_t)i] = 0.002f * a4[(size_t)i];
  check(near(tc_detect(quiet.data(), N, RATE), 440.0, 1.0), "a quiet tone is still detected");

  // Level: the RMS of a sine with amplitude 0.5 is 0.5 / sqrt(2).
  check(near(tc_level(a4.data(), N), 0.35355, 0.001), "level is the RMS of the block");
  std::vector<float> silence((size_t)N, 0.0f);
  check(tc_level(silence.data(), N) == 0.0f, "silence has no level");
  check(tc_detect(silence.data(), N, RATE) == 0.0f, "silence has no pitch");

  // Noise has no period.
  std::vector<float> noise((size_t)N);
  unsigned seed = 12345u;
  for (int i = 0; i < N; i++) {
    seed = seed * 1664525u + 1013904223u;
    noise[(size_t)i] = ((float)((seed >> 8) & 0xFFFFu) / 32768.0f) - 1.0f;
  }
  check(tc_detect(noise.data(), N, RATE) == 0.0f, "white noise is rejected");

  // A longer block: 8192 samples of a clean 440 Hz tone.
  std::vector<float> longer((size_t)N * 2);
  for (int i = 0; i < N * 2; i++) longer[(size_t)i] = 0.5f * (float)std::sin(2 * PI * 440.0 * i / RATE);
  check(near(tc_detect(longer.data(), N * 2, RATE), 440.0, 0.3), "a longer block keeps the pitch");

  // Calibration: an orchestra at A4 = 442.
  tc_set_a4(442.0f);
  check(near(tc_a4(), 442.0, 0.001), "A4 calibration is remembered");
  check(tc_note(442.0f) == 69, "442 Hz is A4 when A4 is 442");
  check(near(tc_cents(442.0f), 0.0, 0.01), "442 Hz is zero cents when A4 is 442");
  check(near(tc_freq(69), 442.0, 0.01), "note 69 follows the calibration");
  tc_set_a4(440.0f);
  check(tc_note(442.0f) == 69, "442 Hz is still note 69 at A4 = 440");
  check(near(tc_cents(442.0f), 7.85, 0.1), "442 Hz is 7.9 cents sharp at A4 = 440");

  // Cents between two frequencies, used for the spread report.
  check(near(tc_cents_between(880.0f, 440.0f), 1200.0, 0.01), "an octave is 1200 cents");
  check(near(tc_cents_between(440.0f, 880.0f), -1200.0, 0.01), "down an octave is -1200 cents");

  // Tone generator: the block holds the sine at the requested length.
  std::vector<float> half((size_t)512);
  check(tc_tone(half.data(), 512, 440.0f, RATE) == 512, "the tone generator fills the block");
  check(tc_tone(0, 512, 440.0f, RATE) < 0, "the tone generator rejects a null block");
  check(tc_alloc(-4) == 0, "a negative allocation is rejected");
  int block = tc_alloc(4096 * 4);
  check(block > 0, "the arena hands out a block");

  // The checks that live in the core, used by the CLI --selftest.
  check(tc_selftest() == 10, "the core self test passes 10 of 10");

  std::printf("%s\n", failures ? "FAILED" : "ALL PASS");
  return failures ? 1 : 0;
}

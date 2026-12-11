// tune - command line front end for the Tune Check core.
//
// Usage: tune file.wav [--a4 440] [--json]
//        tune --selftest

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

extern "C" {
float tc_detect(const float* x, int n, float rate);
float tc_confidence();
float tc_level(const float* x, int n);
void tc_set_a4(float hz);
int tc_note(float hz);
float tc_cents(float hz);
float tc_cents_between(float hz, float ref);
int tc_selftest();
void tc_reset();
}

static bool readFile(const char* path, std::vector<unsigned char>& out) {
  FILE* f = std::fopen(path, "rb");
  if (!f) return false;
  std::fseek(f, 0, SEEK_END);
  long size = std::ftell(f);
  std::fseek(f, 0, SEEK_SET);
  if (size <= 0) { std::fclose(f); return false; }
  out.resize((size_t)size);
  size_t got = std::fread(out.data(), 1, out.size(), f);
  std::fclose(f);
  return got == out.size();
}

static unsigned long le16(const unsigned char* p) { return p[0] | (p[1] << 8); }
static unsigned long le32(const unsigned char* p) {
  return (unsigned long)p[0] | ((unsigned long)p[1] << 8) |
         ((unsigned long)p[2] << 16) | ((unsigned long)p[3] << 24);
}

struct Wav {
  int format = 0;        // 1 = PCM, 3 = IEEE float
  int channels = 0;
  int bits = 0;
  long rate = 0;
  size_t dataOffset = 0;
  size_t dataBytes = 0;
};

static bool parseWav(const std::vector<unsigned char>& b, Wav& w) {
  if (b.size() < 44) return false;
  if (std::memcmp(b.data(), "RIFF", 4) || std::memcmp(b.data() + 8, "WAVE", 4)) return false;

  bool haveFmt = false, haveData = false;
  size_t p = 12;
  while (p + 8 <= b.size()) {
    const unsigned char* id = &b[p];
    size_t len = (size_t)le32(&b[p + 4]);
    p += 8;
    if (len > b.size() - p) len = b.size() - p;  // a cut file still gives samples
    if (!std::memcmp(id, "fmt ", 4) && len >= 16) {
      w.format = (int)le16(&b[p]);
      w.channels = (int)le16(&b[p + 2]);
      w.rate = (long)le32(&b[p + 4]);
      w.bits = (int)le16(&b[p + 14]);
      if (w.format == 0xFFFE && len >= 40) w.format = (int)le16(&b[p + 24]);
      haveFmt = true;
    } else if (!std::memcmp(id, "data", 4)) {
      w.dataOffset = p;
      w.dataBytes = len;
      haveData = true;
    }
    p += len + (len & 1u);
  }
  return haveFmt && haveData && w.channels > 0 && w.rate > 0;
}

static bool toMono(const std::vector<unsigned char>& b, const Wav& w, std::vector<float>& mono) {
  int bytes = w.bits / 8;
  if (bytes <= 0 || (w.format != 1 && w.format != 3)) return false;
  size_t stride = (size_t)bytes * (size_t)w.channels;
  if (stride == 0) return false;
  size_t frames = w.dataBytes / stride;
  if (frames < 1024) return false;
  mono.resize(frames);

  for (size_t f = 0; f < frames; f++) {
    double sum = 0.0;
    for (int c = 0; c < w.channels; c++) {
      const unsigned char* q = &b[w.dataOffset + f * stride + (size_t)c * bytes];
      double v = 0.0;
      if (w.format == 3 && w.bits == 32) {
        float x; std::memcpy(&x, q, 4); v = x;
      } else if (w.format == 1 && w.bits == 16) {
        short x; std::memcpy(&x, q, 2); v = x / 32768.0;
      } else if (w.format == 1 && w.bits == 24) {
        int x = q[0] | (q[1] << 8) | (q[2] << 16);
        if (x & 0x800000) x -= 0x1000000;
        v = x / 8388608.0;
      } else if (w.format == 1 && w.bits == 32) {
        int x; std::memcpy(&x, q, 4); v = x / 2147483648.0;
      } else if (w.format == 1 && w.bits == 8) {
        v = (q[0] - 128) / 128.0;
      } else {
        return false;
      }
      sum += v;
    }
    mono[f] = (float)(sum / w.channels);
  }
  return true;
}

static std::string noteName(int midi) {
  static const char* names[12] = {"C", "C#", "D", "D#", "E", "F",
                                  "F#", "G", "G#", "A", "A#", "B"};
  int octave = midi / 12 - 1;
  char buf[8];
  std::snprintf(buf, sizeof(buf), "%s%d", names[midi % 12], octave);
  return buf;
}

int main(int argc, char** argv) {
  const char* path = 0;
  float a4 = 440.0f;
  bool json = false;
  bool selftest = false;

  for (int i = 1; i < argc; i++) {
    if (!std::strcmp(argv[i], "--json")) json = true;
    else if (!std::strcmp(argv[i], "--selftest")) selftest = true;
    else if (!std::strcmp(argv[i], "--a4") && i + 1 < argc) a4 = (float)std::atof(argv[++i]);
    else if (argv[i][0] != '-') path = argv[i];
  }

  tc_reset();
  tc_set_a4(a4);

  if (selftest) {
    int pass = tc_selftest();
    std::printf("self test   %d of 10 checks passed\n", pass);
    return pass == 10 ? 0 : 1;
  }
  if (!path) {
    std::fprintf(stderr, "usage: tune file.wav [--a4 440] [--json]\n");
    std::fprintf(stderr, "       tune --selftest\n");
    return 2;
  }

  std::vector<unsigned char> bytes;
  if (!readFile(path, bytes)) {
    std::fprintf(stderr, "tune: cannot read %s\n", path);
    return 2;
  }

  Wav wav;
  if (!parseWav(bytes, wav)) {
    std::fprintf(stderr, "tune: %s is not a RIFF/WAVE file\n", path);
    return 1;
  }
  std::vector<float> mono;
  if (!toMono(bytes, wav, mono)) {
    std::fprintf(stderr, "tune: %s is %d bit in format %d, which this tool does not read\n",
                 path, wav.bits, wav.format);
    return 1;
  }

  const int frameSize = 4096;
  const int hop = 2048;
  const float rate = (float)wav.rate;
  std::vector<float> found;
  for (size_t at = 0; at + (size_t)frameSize <= mono.size(); at += (size_t)hop) {
    float hz = tc_detect(&mono[at], frameSize, rate);
    if (hz > 0.0f) found.push_back(hz);
  }

  size_t chunks = mono.size() >= (size_t)frameSize
                    ? (mono.size() - (size_t)frameSize) / (size_t)hop + 1 : 0;
  double duration = (double)mono.size() / (double)wav.rate;

  if (found.empty()) {
    if (json) {
      std::printf("{\n  \"file\": \"%s\",\n  \"seconds\": %.3f,\n  \"frames\": %zu,\n"
                  "  \"pitchHz\": 0\n}\n", path, duration, chunks);
    } else {
      std::printf("file        %s\n", path);
      std::printf("format      %ld Hz, %d channel%s, %d bit\n", wav.rate, wav.channels,
                  wav.channels == 1 ? "" : "s", wav.bits);
      std::printf("duration    %.2f s\n", duration);
      std::printf("pitch       none found in %zu frames\n", chunks);
    }
    return 1;
  }

  std::vector<float> sorted = found;
  std::sort(sorted.begin(), sorted.end());
  float median = sorted[sorted.size() / 2];
  int midi = tc_note(median);
  float cents = tc_cents(median);
  float lowCents = tc_cents_between(sorted.front(), median);
  float highCents = tc_cents_between(sorted.back(), median);
  float level = tc_level(&mono[mono.size() / 2 - frameSize / 2], frameSize);

  if (json) {
    std::printf("{\n");
    std::printf("  \"file\": \"%s\",\n", path);
    std::printf("  \"rateHz\": %ld,\n", wav.rate);
    std::printf("  \"channels\": %d,\n", wav.channels);
    std::printf("  \"seconds\": %.3f,\n", duration);
    std::printf("  \"frames\": %zu,\n", chunks);
    std::printf("  \"framesWithPitch\": %zu,\n", found.size());
    std::printf("  \"pitchHz\": %.3f,\n", median);
    std::printf("  \"note\": \"%s\",\n", noteName(midi).c_str());
    std::printf("  \"midi\": %d,\n", midi);
    std::printf("  \"cents\": %.2f,\n", cents);
    std::printf("  \"spreadCents\": [%.2f, %.2f],\n", lowCents, highCents);
    std::printf("  \"a4Hz\": %.1f,\n", a4);
    std::printf("  \"levelRms\": %.5f\n", level);
    std::printf("}\n");
    return 0;
  }

  const char* verdict = std::fabs(cents) <= 5.0f ? "in tune"
                       : std::fabs(cents) <= 15.0f ? "close" : "off";
  std::printf("file        %s\n", path);
  std::printf("format      %ld Hz, %d channel%s, %d bit\n", wav.rate, wav.channels,
              wav.channels == 1 ? "" : "s", wav.bits);
  std::printf("duration    %.2f s\n", duration);
  std::printf("frames      %zu, %zu with a pitch\n", chunks, found.size());
  std::printf("pitch       %.2f Hz\n", median);
  std::printf("note        %s, %+.1f cents (%s)\n", noteName(midi).c_str(), cents, verdict);
  std::printf("spread      %+.1f .. %+.1f cents\n", lowCents, highCents);
  std::printf("level       %.4f rms\n", level);
  std::printf("a4          %.1f Hz\n", a4);
  return 0;
}

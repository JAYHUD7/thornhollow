// Test runs only (env FOXHOLLOW_PC_SPIKES=<file>): for every frame well over the target time, writes how long
// each part of the frame took and what the main and render threads were doing (sampled call stacks, as offsets
// into Thornhollow.exe). Does nothing, and starts no thread, without the variable.
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>

extern "C" long long fhConfigFramePeriodNs(void);
extern "C" int fhConfigFrameLimit(void);
extern "C" unsigned int gFhTickNo;
extern "C" { extern std::atomic<int> gFhZlbHit, gFhZlbMiss; }

namespace {
enum { kMarks = 7, kDepth = 24, kMax = 1200 };
struct Sample { int ms10; int who; int n; DWORD64 pc[kDepth]; };
FILE* sFile;
std::atomic<long long> sFrameStart{0};
std::atomic<int> sSamples{0};
std::atomic<int> sBusy{0};
Sample sBuf[kMax];
HANDLE sMain, sRender, sDraw;
long long sFreq, sMark[kMarks];
double sSlowMs = 12.0;
long long qpc() { LARGE_INTEGER v; QueryPerformanceCounter(&v); return v.QuadPart; }
double ms(long long d) { return d * 1000.0 / sFreq; }

void grab(HANDLE t, int who, double at) {
  const int i = sSamples.load();
  if (i >= kMax || t == nullptr) return;
  Sample& s = sBuf[i];
  s.ms10 = static_cast<int>(at * 10); s.who = who; s.n = 0;
  CONTEXT c{};
  c.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
  if (SuspendThread(t) == static_cast<DWORD>(-1)) return;
  if (GetThreadContext(t, &c)) {
    while (s.n < kDepth && c.Rip != 0) {
      s.pc[s.n++] = c.Rip;
      DWORD64 base = 0, est = 0;
      void* hd = nullptr;
      PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(c.Rip, &base, nullptr);
      if (f == nullptr) { c.Rip = *reinterpret_cast<DWORD64*>(c.Rsp); c.Rsp += 8; continue; }
      RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, f, &c, &hd, &est, nullptr);
    }
  }
  ResumeThread(t);
  sSamples.store(i + 1);
}
void watch() {
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
  const bool full = std::getenv("FOXHOLLOW_PC_SPIKES_FULL") != nullptr; // sample every frame from its start, 4x per ms
  if (full) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
    long long next = qpc();
    for (;;) {
      next += sFreq / 4000;
      while (qpc() < next) YieldProcessor();
      const long long st = sFrameStart.load();
      if (st == 0) continue;
      sBusy.store(1);
      if (sFrameStart.load() == st) { const double at = ms(qpc() - st); grab(sMain, 0, at); grab(sDraw, 1, at); }
      sBusy.store(0);
    }
  }
  for (;;) {
    Sleep(1);
    const long long st = sFrameStart.load();
    if (st == 0) continue;
    const double at = ms(qpc() - st);
    if (at < sSlowMs) continue;
    sBusy.store(1);
    if (sFrameStart.load() == st) { grab(sMain, 0, at); grab(sRender, 1, at); }
    sBusy.store(0);
  }
}
void put(const Sample& s) {
  static const DWORD64 exe = reinterpret_cast<DWORD64>(GetModuleHandleW(nullptr));
  std::fprintf(sFile, " %c %.1f", s.who ? 'R' : 'M', s.ms10 / 10.0);
  for (int i = 0; i < s.n; ++i) {
    HMODULE m = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(s.pc[i]), &m);
    if (reinterpret_cast<DWORD64>(m) == exe) std::fprintf(sFile, " +%llx", s.pc[i] - exe);
    else {
      char n[MAX_PATH] = "?";
      if (m) GetModuleFileNameA(m, n, MAX_PATH);
      const char* b = std::strrchr(n, '\\');
      std::fprintf(sFile, " %s", b ? b + 1 : n);
    }
  }
  std::fputc('\n', sFile);
}
} // namespace

// Presented frames, as an overlay counts them: every 600 frames the average, the slowest 1% and the worst one.
extern "C" void fhPcSpikePresent(int at) {
  static const char* path = std::getenv("FOXHOLLOW_PC_SPIKES");
  if (path == nullptr) return;
  static struct { FILE* f; double t[600]; int n; long long last; } set[2];
  auto& [f, t, n, last] = set[at];
  if (f == nullptr) f = std::fopen((std::string(path) + (at ? ".present" : ".before")).c_str(), "w");
  LARGE_INTEGER hz; QueryPerformanceFrequency(&hz);
  const long long now = qpc();
  if (last != 0) t[n++] = (now - last) * 1000.0 / hz.QuadPart;
  last = now;
  if (n < 600 || f == nullptr) { if (n >= 600) n = 0; return; }
  double sum = 0, low = 0;
  for (double v : t) sum += v;
  std::sort(t, t + 600);
  for (int i = 594; i < 600; ++i) low += t[i] / 6;
  std::fprintf(f, "avg %.1f fps  1%%low %.1f fps  p99 %.2f ms  worst %.1f ms\n", 600000.0 / sum, 1000.0 / low, t[594], t[599]);
  std::fflush(f);
  n = 0;
}
extern "C" void fhPcSpikeDrawThread(void) {
  if (std::getenv("FOXHOLLOW_PC_SPIKES") != nullptr && sDraw == nullptr)
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &sDraw, 0, FALSE, DUPLICATE_SAME_ACCESS);
}
extern "C" void fhPcSpikeRenderThread(void) {
  if (std::getenv("FOXHOLLOW_PC_SPIKES") != nullptr && sRender == nullptr)
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &sRender, 0, FALSE, DUPLICATE_SAME_ACCESS);
}
// k: 0 game code done, 1 menus/mods drawn, 2 frame handed over, 3 mods/gallery/autosave done, 4 limiter wait done,
// 5 events handled, 6 next frame opened (= end of this frame)
extern "C" void fhPcSpikeMark(int k) {
  static const char* path = std::getenv("FOXHOLLOW_PC_SPIKES");
  if (path == nullptr) return;
  if (sFile == nullptr) {
    sFile = std::fopen(path, "w");
    if (sFile == nullptr) { path = nullptr; return; }
    LARGE_INTEGER f; QueryPerformanceFrequency(&f); sFreq = f.QuadPart;
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &sMain, 0, FALSE, DUPLICATE_SAME_ACCESS);
    std::thread(watch).detach();
  }
  const long long now = qpc();
  sMark[k] = now;
  if (k != 6) return;
  const long long st = sFrameStart.exchange(0);
  while (sBusy.load()) Sleep(0);
  const double period = fhConfigFramePeriodNs() * 1e-6;
  sSlowMs = period * 1.45;
  static int frame;
  ++frame;
  if (st != 0 && ms(now - st) > sSlowMs) {
    std::fprintf(sFile, "F %d tick %u total %.1f game %.1f draw %.1f end %.1f save %.1f limit %.1f events %.1f begin %.1f zlb %d/%d\n",
                 frame, gFhTickNo, ms(now - st), ms(sMark[0] - st), ms(sMark[1] - sMark[0]), ms(sMark[2] - sMark[1]),
                 ms(sMark[3] - sMark[2]), ms(sMark[4] - sMark[3]), ms(sMark[5] - sMark[4]), ms(sMark[6] - sMark[5]), gFhZlbHit.load(), gFhZlbMiss.load());
    const int n = sSamples.load(), step = n > 60 && std::getenv("FOXHOLLOW_PC_SPIKES_FULL") == nullptr ? n / 60 + 1 : 1;
    for (int i = 0; i < n; ++i) if ((i / 2) % step == 0) put(sBuf[i]);
    std::fflush(sFile);
  }
  sSamples.store(0);
  sFrameStart.store(qpc());
}
#endif

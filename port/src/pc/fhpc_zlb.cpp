// Unpacks the game's compressed files ahead of time. When the disc thread has read a file, the ZLB blocks in it are
// unpacked on spare cores; zlbDecompress() then only copies the finished block instead of doing 5-10 ms of work in the
// one frame an area loads. Blocks are found by a 128-bit hash of the compressed bytes, so a changed or missing block
// simply takes the original path.
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>
#include <zlib.h>
#include <atomic>
#define XXH_INLINE_ALL
#include <xxhash.h>

extern "C" { std::atomic<int> gFhZlbHit, gFhZlbMiss; } // counted for the slow-frame log
namespace {
constexpr size_t kMaxCached = 192u << 20;
using Bytes = std::vector<unsigned char>;
struct Key {
  unsigned long long lo, hi;
  bool operator==(const Key& o) const { return lo == o.lo && hi == o.hi; }
};
struct KeyHash { size_t operator()(const Key& k) const { return static_cast<size_t>(k.lo); } };
struct Job { std::shared_ptr<Bytes> file; size_t at, packed, plain; };
// Never destroyed: the worker threads outlive static destruction at exit.
struct State {
  std::mutex lock;
  std::condition_variable wake;
  std::deque<Job> jobs;
  std::deque<std::shared_ptr<Bytes>> files;
  std::unordered_map<Key, std::shared_ptr<Bytes>, KeyHash> done;
  std::deque<Key> order;
  size_t bytes = 0;
  bool started = false;
};
State& st() { static State* s = new State; return *s; }

Key key_of(const unsigned char* p, size_t n) { const XXH128_hash_t h = XXH3_128bits(p, n); return {h.low64, h.high64}; }
unsigned be32(const unsigned char* p) { return unsigned(p[0]) << 24 | unsigned(p[1]) << 16 | unsigned(p[2]) << 8 | p[3]; }

void scan(const std::shared_ptr<Bytes>& file, std::vector<Job>& out) {
  const unsigned char* d = file->data();
  const size_t n = file->size();
  for (size_t i = 0; i + 18 < n; i += 4) {
    if (d[i] != 'Z' || d[i + 1] != 'L' || d[i + 2] != 'B') continue;
    const size_t plain = be32(d + i + 8), packed = be32(d + i + 12), at = i + 16;
    if (packed < 8 || plain == 0 || plain > (16u << 20) || packed > n - at) continue;
    if ((d[at] & 15) != 8 || (d[at] * 256u + d[at + 1]) % 31 != 0) continue;
    out.push_back({file, at, packed, plain});
    i = (at + packed - 1) & ~size_t{3};
  }
}
void work() {
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
  State& s = st();
  std::unique_lock lk{s.lock};
  for (;;) {
    s.wake.wait(lk, [&] { return !s.jobs.empty() || !s.files.empty(); });
    if (!s.jobs.empty()) {
      const Job j = std::move(s.jobs.front());
      s.jobs.pop_front();
      lk.unlock();
      const Key k = key_of(j.file->data() + j.at, j.packed);
      lk.lock();
      if (s.done.count(k) != 0) continue;
      lk.unlock();
      auto plain = std::make_shared<Bytes>(j.plain);
      unsigned long len = static_cast<unsigned long>(j.plain);
      const bool ok = uncompress(plain->data(), &len, j.file->data() + j.at, static_cast<unsigned long>(j.packed)) == Z_OK;
      plain->resize(ok ? len : 0);
      lk.lock();
      if (ok && s.done.emplace(k, plain).second) {
        s.order.push_back(k);
        s.bytes += plain->size();
        while (s.bytes > kMaxCached && !s.order.empty()) {
          const auto it = s.done.find(s.order.front());
          s.bytes -= it->second->size();
          s.done.erase(it);
          s.order.pop_front();
        }
      }
    } else {
      const auto file = std::move(s.files.front());
      s.files.pop_front();
      lk.unlock();
      std::vector<Job> found;
      scan(file, found);
      lk.lock();
      for (auto& j : found) s.jobs.push_back(std::move(j));
      s.wake.notify_all();
    }
  }
}
} // namespace

// Disc thread, after a read finished and before the game is told: the buffer cannot go away meanwhile.
extern "C" void fhPcFileRead(const void* data, unsigned size) {
  if (size < 16384) return;
  const auto* p = static_cast<const unsigned char*>(data);
  auto copy = std::make_shared<Bytes>(p, p + size);
  State& s = st();
  std::lock_guard lk{s.lock};
  if (!s.started) {
    s.started = true;
    const unsigned n = std::clamp(std::thread::hardware_concurrency() / 4, 1u, 4u);
    for (unsigned i = 0; i < n; ++i) std::thread(work).detach();
  }
  s.files.push_back(std::move(copy));
  s.wake.notify_one();
}
// Size written, or -1 when this block has not been unpacked ahead of time.
extern "C" int fhPcZlbTake(const unsigned char* packed, int size, unsigned char* out, unsigned capacity) {
  if (size < 1024) return -1; // quicker to unpack than to look up
  State& s = st();
  std::shared_ptr<Bytes> hit;
  {
    std::unique_lock lk{s.lock};
    ++gFhZlbMiss;
    if (s.done.empty()) return -1;
    lk.unlock();
    const Key k = key_of(packed, static_cast<size_t>(size));
    lk.lock();
    const auto it = s.done.find(k);
    if (it == s.done.end()) return -1;
    hit = it->second;
  }
  if (hit->size() > capacity) return -1;
  --gFhZlbMiss;
  ++gFhZlbHit;
  std::memcpy(out, hit->data(), hit->size());
  return static_cast<int>(hit->size());
}
#endif

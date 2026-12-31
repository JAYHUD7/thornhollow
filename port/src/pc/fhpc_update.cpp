// Thornhollow PC layer: updates from the launcher. Looks at the newest GitHub release, downloads its zip, checks it
// against the SHA-256 GitHub publishes for it, and swaps the program files. Saves, settings and the disc are never touched.
#ifndef __ANDROID__
#include "fhpc.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <winhttp.h>
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "winhttp.lib")

#include <atomic>
#include <cstdio>
#include <filesystem>
#include <mutex>
#include <thread>

extern "C" void fhPcNote(const char* what, int stack);

namespace fhpc {
namespace fs = std::filesystem;
namespace {
std::atomic<int> sState{UpNone};
std::atomic<int> sPercent{0};
std::mutex sLock;
std::string sVersion, sUrl, sSha, sError;
long long sBytes = 0;
std::vector<std::string> sFiles;  // waiting in update/new, relative to the program folder

fs::path u8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
fs::path base() { return u8(gBaseDir); }

void fail(const std::string& why) {
  { std::lock_guard<std::mutex> g(sLock); sError = why; }
  fhPcNote(("update: " + why).c_str(), 0);
  sState = UpFailed;
}

struct Http {
  HINTERNET s = nullptr, c = nullptr, r = nullptr;
  ~Http() { if (r) WinHttpCloseHandle(r); if (c) WinHttpCloseHandle(c); if (s) WinHttpCloseHandle(s); }
};
// GET over https only. sink returns false to stop.
bool http_get(const std::string& url, const std::function<bool(const unsigned char*, size_t)>& sink) {
  const std::wstring w(url.begin(), url.end());
  wchar_t host[256]{}, path[4096]{};
  URL_COMPONENTS uc{};
  uc.dwStructSize = sizeof(uc);
  uc.lpszHostName = host; uc.dwHostNameLength = 255;
  uc.lpszUrlPath = path; uc.dwUrlPathLength = 4095;
  if (!WinHttpCrackUrl(w.c_str(), 0, 0, &uc) || uc.nScheme != INTERNET_SCHEME_HTTPS) return false;
  Http h;
  h.s = WinHttpOpen(L"Thornhollow", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!h.s) return false;
  WinHttpSetTimeouts(h.s, 8000, 8000, 15000, 30000);
  h.c = WinHttpConnect(h.s, host, uc.nPort, 0);
  if (!h.c) return false;
  h.r = WinHttpOpenRequest(h.c, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
  if (!h.r || !WinHttpSendRequest(h.r, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
      !WinHttpReceiveResponse(h.r, nullptr)) return false;
  DWORD status = 0, len = sizeof(status);
  WinHttpQueryHeaders(h.r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &len, WINHTTP_NO_HEADER_INDEX);
  if (status != 200) return false;
  std::vector<unsigned char> buf(256 * 1024);
  for (;;) {
    DWORD got = 0;
    if (!WinHttpReadData(h.r, buf.data(), static_cast<DWORD>(buf.size()), &got)) return false;
    if (got == 0) return true;
    if (!sink(buf.data(), got)) return false;
  }
}

bool newer(const std::string& a, const std::string& b) {
  int x[3]{}, y[3]{};
  std::sscanf(a.c_str(), "%d.%d.%d", &x[0], &x[1], &x[2]);
  std::sscanf(b.c_str(), "%d.%d.%d", &y[0], &y[1], &y[2]);
  for (int i = 0; i < 3; ++i) if (x[i] != y[i]) return x[i] > y[i];
  return false;
}

std::string sNotes;
// GitHub's formatting taken out: "#Heading" for headings, everything else as it reads. Stops at the update steps, which
// are for people on GitHub.
std::string plain_notes(const std::string& md) {
  std::string out;
  size_t pos = 0;
  int lines = 0;
  while (pos < md.size() && lines < 40) {
    size_t end = md.find('\n', pos);
    if (end == std::string::npos) end = md.size();
    std::string l = md.substr(pos, std::min<size_t>(end - pos, 600));
    pos = end + 1;
    while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
    if (l.empty()) continue;
    const bool head = l[0] == '#';
    if (head) l.erase(0, l.find_first_not_of("# ") == std::string::npos ? l.size() : l.find_first_not_of("# "));
    if (head && l.compare(0, 8, "Updating") == 0) break;
    if (l.compare(0, 2, "- ") == 0 || l.compare(0, 2, "* ") == 0) l.erase(0, 2);
    std::string t;
    for (size_t i = 0; i < l.size(); ++i) {
      if (l[i] == '`') continue;
      if (l[i] == '*' && i + 1 < l.size() && l[i + 1] == '*') { ++i; continue; }
      if (l[i] == '[') continue;
      if (l[i] == ']' && i + 1 < l.size() && l[i + 1] == '(') {
        const size_t close = l.find(')', i);
        if (close == std::string::npos) break;
        i = close;
        continue;
      }
      t += l[i];
    }
    if (t.empty()) continue;
    out += (head ? "#" : "") + t + "\n";
    ++lines;
  }
  return out;
}

void check_thread() {
  std::string body;
  if (!http_get("https://api.github.com/repos/JAYHUD7/thornhollow/releases/latest", [&](const unsigned char* p, size_t n) {
        body.append(reinterpret_cast<const char*>(p), n);
        return body.size() < 4u * 1024 * 1024;
      })) { sState = UpNone; return; }  // offline: say nothing
  const json j = json::parse(body, nullptr, false);
  if (!j.is_object() || !j.contains("assets") || !j["assets"].is_array()) { sState = UpNone; return; }
  std::string tag = j.value("tag_name", std::string());
  if (!tag.empty() && (tag[0] == 'v' || tag[0] == 'V')) tag.erase(0, 1);
  if (!newer(tag, kVersion)) { sState = UpCurrent; return; }
  // The small "-Update.zip" (program files only) if the release has one, else the full download.
  std::string url, sha;
  long long size = 0;
  bool small = false;
  for (const json& a : j["assets"]) {
    if (!a.is_object() || !a.contains("digest") || !a["digest"].is_string()) continue;
    const std::string name = a.value("name", std::string()), digest = a["digest"].get<std::string>();
    const bool isSmall = name.size() > 11 && name.compare(name.size() - 11, 11, "-Update.zip") == 0;
    const bool isFull = name.size() > 12 && name.compare(name.size() - 12, 12, "-Windows.zip") == 0;
    if ((!isSmall && !isFull) || small || digest.compare(0, 7, "sha256:") != 0) continue;
    url = a.value("browser_download_url", std::string());
    sha = digest.substr(7);
    size = a.value("size", 0LL);
    small = isSmall;
  }
  if (url.compare(0, 46, "https://github.com/JAYHUD7/thornhollow/release") != 0 || sha.size() != 64 || size <= 0) { sState = UpNone; return; }
  { std::lock_guard<std::mutex> g(sLock); sVersion = tag; sNotes = plain_notes(j.contains("body") && j["body"].is_string() ? j["body"].get<std::string>() : std::string()); sUrl = url; sSha = sha; sBytes = size; }
  sState = UpAvailable;
}

// Only plain paths below the program folder. From userdata only the mods that come with the game.
bool safe_name(const std::string& n) {
  if (n.empty() || n[0] == '/' || n.find(':') != std::string::npos || n.find('\\') != std::string::npos) return false;
  if (("/" + n + "/").find("/../") != std::string::npos || ("/" + n + "/").find("/./") != std::string::npos) return false;
  if (n.compare(0, 7, "update/") == 0) return false;
  return n.compare(0, 9, "userdata/") != 0 || n.compare(0, 14, "userdata/mods/") == 0;
}

void download_thread() {
  std::string url, sha;
  long long total = 0;
  { std::lock_guard<std::mutex> g(sLock); url = sUrl; sha = sSha; total = sBytes; }
  std::error_code ec;
  const fs::path dir = base() / "update";
  fs::remove_all(dir, ec);
  fs::create_directories(dir / "new", ec);
  const std::string zip = gBaseDir + "update/download.zip";
  FILE* f = _wfopen(u8(zip).c_str(), L"wb");
  if (!f) { fail("can't write to the Thornhollow folder"); return; }
  BCRYPT_HASH_HANDLE hash = nullptr;
  BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &hash, nullptr, 0, nullptr, 0, 0);
  long long got = 0;
  bool wrote = true;
  const bool ok = http_get(url, [&](const unsigned char* p, size_t n) {
    got += static_cast<long long>(n);
    if (got > total) return false;
    wrote = std::fwrite(p, 1, n, f) == n;
    if (hash) BCryptHashData(hash, const_cast<PUCHAR>(p), static_cast<ULONG>(n), 0);
    sPercent = static_cast<int>(got * 100 / total);
    return wrote;
  });
  wrote = std::fclose(f) == 0 && wrote;
  unsigned char d[32]{};
  if (hash) { BCryptFinishHash(hash, d, 32, 0); BCryptDestroyHash(hash); }
  char hex[65]{};
  for (int i = 0; i < 32; ++i) std::snprintf(hex + i * 2, 3, "%02x", d[i]);
  if (!wrote) { fail("not enough disk space"); return; }
  if (!ok || got != total) { fail("the download was cut off"); return; }
  if (sha != hex) { fail("the download was damaged"); return; }

  sState = UpUnpacking;
  const auto strip = [](std::string n) { return n.compare(0, 12, "Thornhollow/") == 0 ? n.substr(12) : n; };
  std::vector<ZipEntry> entries;
  if (!zip_read(zip, entries, [&](const std::string& n) { return safe_name(strip(n)); }, 512u * 1024 * 1024)) { fail("the download couldn't be opened"); return; }
  bool haveExe = false;
  std::vector<std::string> files;
  for (ZipEntry& e : entries) {
    const std::string name = strip(e.name);
    if (name == "Thornhollow.exe") haveExe = true;
    std::vector<unsigned char> now;
    if (file_size(gBaseDir + name) == static_cast<long long>(e.data.size()) && read_file(gBaseDir + name, now) && now == e.data) continue;
    const std::string to = gBaseDir + "update/new/" + name;
    fs::create_directories(u8(to).parent_path(), ec);
    if (!SDL_SaveFile(to.c_str(), e.data.data(), e.data.size())) { fail("not enough disk space"); return; }
    files.push_back(name);
    e.data = {};
  }
  if (!haveExe) { fail("the download is missing the game"); return; }
  { std::lock_guard<std::mutex> g(sLock); sFiles = files; }
  sState = UpReady;
}
} // namespace

int update_state() { return sState; }
int update_percent() { return sPercent; }
std::string update_version() { std::lock_guard<std::mutex> g(sLock); return sVersion; }
std::string update_notes() { std::lock_guard<std::mutex> g(sLock); return sNotes; }
std::string update_error() { std::lock_guard<std::mutex> g(sLock); return sError; }
long long update_bytes() { std::lock_guard<std::mutex> g(sLock); return sBytes; }

void update_check() {
  std::error_code ec;
  fs::remove_all(base() / "update", ec);  // what the last update left behind
  if (cfg("update_check", 1) == 0 || sState != UpNone) return;
  sState = UpChecking;
  std::thread(check_thread).detach();
}
void update_start() {
  if (sState != UpAvailable && sState != UpFailed) return;
  sPercent = 0;
  sState = UpDownloading;
  std::thread(download_thread).detach();
}
// Windows lets a running program's files be renamed, so the old ones step aside and the new ones take their place.
// Anything that goes wrong puts every file back. Returns true when the new version has been started.
bool update_install() {
  if (sState != UpReady) return false;
  std::vector<std::pair<fs::path, fs::path>> undo;  // where it is now, where it was
  const fs::path dir = base() / "update";
  std::error_code ec;
  fs::create_directories(dir / "old", ec);
  bool ok = true;
  int n = 0;
  for (const std::string& name : sFiles) {
    const fs::path to = base() / u8(name), from = dir / "new" / u8(name);
    fs::create_directories(to.parent_path(), ec);
    if (fs::exists(to, ec)) {
      const fs::path aside = dir / "old" / std::to_wstring(n++);
      fs::rename(to, aside, ec);
      if (ec) { ok = false; break; }
      undo.push_back({aside, to});
    }
    fs::rename(from, to, ec);
    if (ec) { ok = false; break; }
    undo.push_back({to, from});
  }
  if (ok) {
    env_export_ours();
    const std::string exe = gBaseDir + "Thornhollow.exe";
    const char* args[] = {exe.c_str(), nullptr};
    if (SDL_Process* p = SDL_CreateProcess(args, false)) {
      SDL_DestroyProcess(p);
      fhPcNote("update installed, restarting", 0);
      return true;
    }
  }
  for (auto it = undo.rbegin(); it != undo.rend(); ++it) fs::rename(it->first, it->second, ec);
  fail("a file was in use, nothing was changed");
  return false;
}
} // namespace fhpc
#else
namespace fhpc {
int update_state() { return UpNone; }
int update_percent() { return 0; }
std::string update_version() { return {}; }
std::string update_notes() { return {}; }
std::string update_error() { return {}; }
long long update_bytes() { return 0; }
void update_check() {}
void update_start() {}
bool update_install() { return false; }
} // namespace fhpc
#endif
#endif

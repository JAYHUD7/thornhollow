#ifdef _WIN32
// What the graphics card was doing when it stopped answering (Direct3D 12 "DRED"), written to userdata/gpu_crash.txt.
// enable() has to run before any Direct3D 12 device exists. Recording costs a few percent, so it is only on for the
// starts after a hang (gpu_hang.flag), until a report has been written.
#include <dawn/native/D3D12Backend.h>
#include "gpu.hpp"

#include <d3d12.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>

extern "C" void fhPcNote(const char* what, int stack);

namespace aurora::webgpu::gpu_crash {
namespace {
using Microsoft::WRL::ComPtr;
ComPtr<ID3D12Device> g_d3d;

std::string user_file(const char* name) {
  const char* dir = std::getenv("FOXHOLLOW_CACHE_DIR");
  return std::string(dir != nullptr && dir[0] != 0 ? dir : ".") + "/../" + name;
}
bool g_recording = false;

const char* op_name(D3D12_AUTO_BREADCRUMB_OP op) {
  switch (op) {
  case D3D12_AUTO_BREADCRUMB_OP_DRAWINSTANCED: return "Draw";
  case D3D12_AUTO_BREADCRUMB_OP_DRAWINDEXEDINSTANCED: return "DrawIndexed";
  case D3D12_AUTO_BREADCRUMB_OP_EXECUTEINDIRECT: return "Indirect";
  case D3D12_AUTO_BREADCRUMB_OP_DISPATCH: return "Dispatch";
  case D3D12_AUTO_BREADCRUMB_OP_COPYBUFFERREGION: return "CopyBuffer";
  case D3D12_AUTO_BREADCRUMB_OP_COPYTEXTUREREGION: return "CopyTexture";
  case D3D12_AUTO_BREADCRUMB_OP_COPYRESOURCE: return "CopyResource";
  case D3D12_AUTO_BREADCRUMB_OP_RESOLVESUBRESOURCE: return "Resolve";
  case D3D12_AUTO_BREADCRUMB_OP_CLEARRENDERTARGETVIEW: return "ClearColour";
  case D3D12_AUTO_BREADCRUMB_OP_CLEARDEPTHSTENCILVIEW: return "ClearDepth";
  case D3D12_AUTO_BREADCRUMB_OP_CLEARUNORDEREDACCESSVIEW: return "ClearUav";
  case D3D12_AUTO_BREADCRUMB_OP_RESOURCEBARRIER: return "Barrier";
  case D3D12_AUTO_BREADCRUMB_OP_BEGINEVENT: return "BeginEvent";
  case D3D12_AUTO_BREADCRUMB_OP_ENDEVENT: return "EndEvent";
  case D3D12_AUTO_BREADCRUMB_OP_SETMARKER: return "Marker";
  case D3D12_AUTO_BREADCRUMB_OP_PRESENT: return "Present";
  case D3D12_AUTO_BREADCRUMB_OP_BEGINSUBMISSION: return "BeginSubmission";
  case D3D12_AUTO_BREADCRUMB_OP_ENDSUBMISSION: return "EndSubmission";
  default: return nullptr;
  }
}

std::string narrow(const char* a, const wchar_t* w) {
  if (a != nullptr) return a;
  std::string out;
  for (; w != nullptr && *w != 0; ++w) out += *w < 128 ? static_cast<char>(*w) : '?';
  return out.empty() ? "(no name)" : out;
}

void print_ops(FILE* f, const D3D12_AUTO_BREADCRUMB_NODE1& node, UINT done) {
  UINT i = 0;
  while (i < node.BreadcrumbCount) {
    const auto op = node.pCommandHistory[i];
    UINT end = i + 1;
    while (end < node.BreadcrumbCount && node.pCommandHistory[end] == op && end != done) ++end;
    const char* name = op_name(op);
    std::fprintf(f, "%s   %5u  ", i == done ? ">> stopped here\n" : "", i);
    if (name != nullptr) std::fprintf(f, "%s", name);
    else std::fprintf(f, "op %d", static_cast<int>(op));
    std::fprintf(f, " x%u\n", end - i);
    i = end;
  }
}

void print_allocations(FILE* f, const char* title, const D3D12_DRED_ALLOCATION_NODE1* node) {
  std::fprintf(f, "%s\n", title);
  for (int n = 0; node != nullptr && n < 40; node = node->pNext, ++n) {
    std::fprintf(f, "  type %d  %s\n", static_cast<int>(node->AllocationType),
                 narrow(node->ObjectNameA, node->ObjectNameW).c_str());
  }
}
} // namespace

bool recording() { return g_recording; }
void enable() {
  FILE* flag = std::fopen(user_file("gpu_hang.flag").c_str(), "r");
  if (flag == nullptr) return;
  const bool keep = std::fgetc(flag) == 'k'; // one start only, unless the file says "keep"
  std::fclose(flag);
  if (!keep) std::remove(user_file("gpu_hang.flag").c_str());
  g_recording = true; // also turns the renderer's own checks back on (gpu.cpp)
  fhPcNote("gpu checks on for this start", 0);
  ComPtr<ID3D12DeviceRemovedExtendedDataSettings> settings;
  const HMODULE dll = LoadLibraryW(L"d3d12.dll");
  const auto get = dll != nullptr ? reinterpret_cast<PFN_D3D12_GET_DEBUG_INTERFACE>(GetProcAddress(dll, "D3D12GetDebugInterface")) : nullptr;
  if (get == nullptr || FAILED(get(IID_PPV_ARGS(&settings)))) return;
  settings->SetAutoBreadcrumbsEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
  settings->SetPageFaultEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
  g_recording = true;
}

void remember(const wgpu::Device& device) {
  if (g_backendType == wgpu::BackendType::D3D12) g_d3d = dawn::native::d3d12::GetD3D12Device(device.Get());
}

void write() {
  static bool s_done = false;
  if (s_done || !g_d3d || SUCCEEDED(g_d3d->GetDeviceRemovedReason())) return;
  s_done = true;
  if (!g_recording) {
    if (FILE* flag = std::fopen(user_file("gpu_hang.flag").c_str(), "w")) std::fclose(flag);
    fhPcNote("gpu hang: the next start records what the graphics card is doing", 0);
    return;
  }
  ComPtr<ID3D12DeviceRemovedExtendedData1> dred;
  if (FAILED(g_d3d.As(&dred))) {
    fhPcNote("gpu crash report: not available", 0);
    return;
  }
  const std::string path = user_file("gpu_crash.txt");
  FILE* f = std::fopen(path.c_str(), "w");
  if (f == nullptr) return;
  std::fprintf(f, "reason %#lx\n", static_cast<unsigned long>(g_d3d->GetDeviceRemovedReason()));
  D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT1 crumbs{};
  if (SUCCEEDED(dred->GetAutoBreadcrumbsOutput1(&crumbs))) {
    for (auto* node = crumbs.pHeadAutoBreadcrumbNode; node != nullptr; node = node->pNext) {
      const UINT done = node->pLastBreadcrumbValue != nullptr ? *node->pLastBreadcrumbValue : 0;
      if (done >= node->BreadcrumbCount) continue; // finished
      std::fprintf(f, "\nlist \"%s\" queue \"%s\": %u of %u steps done%s\n",
                   narrow(node->pCommandListDebugNameA, node->pCommandListDebugNameW).c_str(),
                   narrow(node->pCommandQueueDebugNameA, node->pCommandQueueDebugNameW).c_str(), done,
                   node->BreadcrumbCount, done == 0 ? " (not started)" : "  <<< RUNNING");
      for (UINT c = 0; c < node->BreadcrumbContextsCount; ++c) {
        const auto& context = node->pBreadcrumbContexts[c];
        std::fprintf(f, "   label at %u: %s\n", context.BreadcrumbIndex, narrow(nullptr, context.pContextString).c_str());
      }
      print_ops(f, *node, done);
    }
  } else {
    std::fprintf(f, "no step list\n");
  }
  D3D12_DRED_PAGE_FAULT_OUTPUT1 fault{};
  if (SUCCEEDED(dred->GetPageFaultAllocationOutput1(&fault))) {
    std::fprintf(f, "\nmemory fault address %#llx\n", static_cast<unsigned long long>(fault.PageFaultVA));
    print_allocations(f, "in use there:", fault.pHeadExistingAllocationNode);
    print_allocations(f, "recently freed there:", fault.pHeadRecentFreedAllocationNode);
  }
  std::fclose(f);
  std::remove(user_file("gpu_hang.flag").c_str());
  fhPcNote("gpu crash report written to gpu_crash.txt", 0);
}
} // namespace aurora::webgpu::gpu_crash
#endif

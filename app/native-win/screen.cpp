#include "screen.h"
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <vector>
#include <windows.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
template <class T> using Com = Microsoft::WRL::ComPtr<T>;

namespace {
double whiteOf(HMONITOR m) {   // the slider "SDR content brightness"
  MONITORINFOEXW info{}; info.cbSize = sizeof info; UINT32 paths = 0, modes = 0;
  if (!GetMonitorInfoW(m, &info) || GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &paths, &modes) != ERROR_SUCCESS) return 200;
  std::vector<DISPLAYCONFIG_PATH_INFO> p(paths); std::vector<DISPLAYCONFIG_MODE_INFO> q(modes);
  if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &paths, p.data(), &modes, q.data(), nullptr) != ERROR_SUCCESS) return 200;
  for (UINT32 i = 0; i < paths; i++) {
    DISPLAYCONFIG_SOURCE_DEVICE_NAME n{}; n.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof n, p[i].sourceInfo.adapterId, p[i].sourceInfo.id};
    if (DisplayConfigGetDeviceInfo(&n.header) != ERROR_SUCCESS || wcscmp(n.viewGdiDeviceName, info.szDevice)) continue;
    DISPLAYCONFIG_SDR_WHITE_LEVEL w{}; w.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL, sizeof w, p[i].targetInfo.adapterId, p[i].targetInfo.id};
    if (DisplayConfigGetDeviceInfo(&w.header) == ERROR_SUCCESS && w.SDRWhiteLevel) return w.SDRWhiteLevel * 80.0 / 1000;
  }
  return 200;
}
}

ScreenLight screenLight(void* monitor) {
  static const double test = [] { const char* e = getenv("BOXTUBE_TEST_SCREEN"); const char* x = e ? strchr(e, 'x') : nullptr; return x ? atof(x + 1) : 0; }();
  if (test) return {test > 1, test * 200, 200};
  static std::mutex lock; static Com<IDXGIFactory1> factory; static std::map<void*, ScreenLight> known;
  std::lock_guard<std::mutex> g(lock);
  if (!factory || !factory->IsCurrent()) { known.clear(); factory.Reset(); if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return {}; }
  if (const auto k = known.find(monitor); k != known.end()) return k->second;
  ScreenLight l; Com<IDXGIAdapter1> a;
  for (UINT i = 0; factory->EnumAdapters1(i, &a) == S_OK; i++) {
    Com<IDXGIOutput> o;
    for (UINT j = 0; a->EnumOutputs(j, &o) == S_OK; j++) {
      Com<IDXGIOutput6> o6; DXGI_OUTPUT_DESC1 d;
      if (FAILED(o.As(&o6)) || FAILED(o6->GetDesc1(&d)) || d.Monitor != monitor) continue;
      if (d.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020) l = {true, d.MaxLuminance >= 80 ? double(d.MaxLuminance) : 1000, whiteOf(static_cast<HMONITOR>(monitor))};   // (some screens do not say)
    }
  }
  return known[monitor] = l;
}

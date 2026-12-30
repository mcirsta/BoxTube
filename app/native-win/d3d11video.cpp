#include "d3d11video.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <d3d11_4.h>
#include <d3dcompiler.h>
extern "C" {
#include <libavutil/hwcontext_d3d11va.h>
}

namespace {
// Taps: seen from a pixel on the screen, the part of the picture it covers is looked at in Taps x Taps places, each the mean
// of four texels (the sampler's), so that every texel counts when the picture is made smaller. Made larger, the picture is
// drawn with a sharper curve (Catmull-Rom, in five looks instead of sixteen).
const char kShader[] = R"(
cbuffer C : register(b0) { float4 r, g, b; float2 size; float2 perPixel; int taps; int chromaTaps; int nv12; float chromaShift; float2 crop; int curve; int glow; float from; float to; float2 pad; };
Texture2D py : register(t0); Texture2D pu : register(t1); Texture2D pv : register(t2); SamplerState s : register(s0);
struct V { float4 at : SV_Position; float2 uv : TEXCOORD; };
V vs(uint i : SV_VertexID) { V o; o.uv = float2((i << 1) & 2, i & 2); o.at = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1); return o; }
float luma(float2 uv) {
  if (taps > 0) { float t = 0; for (int y = 0; y < taps; y++) for (int x = 0; x < taps; x++) t += py.SampleLevel(s, uv + (float2(x, y) + 0.5 - taps * 0.5) / taps * perPixel, 0).r; return t / (taps * taps); }
  float2 p = uv * size, c = floor(p - 0.5) + 0.5, f = p - c;
  float2 w0 = f * (-0.5 + f * (1 - 0.5 * f)), w1 = 1 + f * f * (-2.5 + 1.5 * f), w2 = f * (0.5 + f * (2 - 1.5 * f)), w3 = f * f * (-0.5 + 0.5 * f), w12 = w1 + w2;
  float2 a = (c - 1) / size, m = (c + w2 / w12) / size, d = (c + 2) / size;
  float t = py.SampleLevel(s, float2(m.x, a.y), 0).r * w12.x * w0.y + py.SampleLevel(s, float2(a.x, m.y), 0).r * w0.x * w12.y + py.SampleLevel(s, m, 0).r * w12.x * w12.y
          + py.SampleLevel(s, float2(d.x, m.y), 0).r * w3.x * w12.y + py.SampleLevel(s, float2(m.x, d.y), 0).r * w12.x * w3.y;
  return t / (w12.x * w0.y + w0.x * w12.y + w12.x * w12.y + w3.x * w12.y + w12.x * w3.y);
}
float2 chroma(float2 uv) {
  float2 t = 0; uv.x += chromaShift;
  for (int y = 0; y < chromaTaps; y++) for (int x = 0; x < chromaTaps; x++) { float2 q = uv + (float2(x, y) + 0.5 - chromaTaps * 0.5) / chromaTaps * perPixel; t += nv12 ? pu.SampleLevel(s, q, 0).rg : float2(pu.SampleLevel(s, q, 0).r, pv.SampleLevel(s, q, 0).r); }
  return t / (chromaTaps * chromaTaps);
}
// HDR. PQ (SMPTE ST 2084): 1 is 10000 cd/m2. HLG (ARIB STD-B67): as BT.2100 has it for a screen of 1000 cd/m2.
float3 pq(float3 l) { float3 p = pow(saturate(l / 10000), 0.1593017578125); return pow((0.8359375 + 18.8515625 * p) / (1 + 18.6875 * p), 78.84375); }
float3 unpq(float3 e) { float3 p = pow(saturate(e), 1 / 78.84375); return 10000 * pow(max(p - 0.8359375, 0) / (18.8515625 - 18.6875 * p), 1 / 0.1593017578125); }
float3 unhlg(float3 e) {
  e = saturate(e); float3 s = e <= 0.5 ? e * e / 3 : (exp((e - 0.55991073) / 0.17883277) + 0.28466892) / 12;
  return 1000 * pow(max(dot(s, float3(0.2627, 0.6780, 0.0593)), 1e-6), 0.2) * s;
}
// What is brighter than the screen can show is bent down under it, the rest left alone (BT.2390), by the brightest of the
// three so that colours keep their hue. from, to: the brightest in the picture and on the screen, as PQ.
float3 fit(float3 l) {
  float m = max(max(l.r, l.g), max(l.b, 1e-4)), top = to / from, k = 1.5 * top - 0.5, e = min(pq(m.xxx).x / from, 1);
  if (top >= 1 || e <= k) return l;
  float t = (e - k) / (1 - k), t2 = t * t, t3 = t2 * t;
  return l * (unpq((((2 * t3 - 3 * t2 + 1) * k + (t3 - 2 * t2 + t) * (1 - k) + (3 * t2 - 2 * t3) * top) * from).xxx).x / m);
}
float4 ps(V i) : SV_Target {
  float2 uv = i.uv * crop; float4 c = float4(luma(uv), chroma(uv), 1); float3 o = float3(dot(r, c), dot(g, c), dot(b, c));
  if (curve == 0) return float4(o, 1);
  o = fit(curve == 1 ? unpq(o) : unhlg(o));
  if (glow) return float4(pq(o), 1);
  o = float3(dot(o, float3(1.6605, -0.5876, -0.0728)), dot(o, float3(-0.1246, 1.1329, -0.0083)), dot(o, float3(-0.0182, -0.1006, 1.1187)));   // BT.2020 to BT.709
  return float4(pow(saturate(o / 203), 1 / 2.2), 1);   // 203 cd/m2: white in HDR (BT.2408)
}
)";
struct Constants { float r[4], g[4], b[4]; float size[2], perPixel[2]; int taps, chromaTaps, nv12; float chromaShift; float crop[2]; int curve, glow; float from, to, pad[2]; };
double pq(double l) { const double p = std::pow(l / 10000, 0.1593017578125); return std::pow((0.8359375 + 18.8515625 * p) / (1 + 18.6875 * p), 78.84375); }

// YUV to RGB with the levels taken in; `scale` makes the samples' largest value 1.
void matrix(Constants& c, const Picture& p, double scale) {
  double kr = 0.2126, kb = 0.0722;
  if (p.matrix == AVCOL_SPC_SMPTE170M || p.matrix == AVCOL_SPC_BT470BG) { kr = 0.299; kb = 0.114; }
  else if (p.matrix == AVCOL_SPC_BT2020_NCL || p.matrix == AVCOL_SPC_BT2020_CL) { kr = 0.2627; kb = 0.0593; }
  const double kg = 1 - kr - kb, unit = 1 << (p.bits - 8), top = (1 << p.bits) - 1;
  const double y0 = p.full ? 0 : 16 * unit / top, ys = p.full ? 1 : top / (219 * unit), c0 = 128 * unit / top, cs = p.full ? 1 : top / (224 * unit);
  const double ru = 0, rv = 2 * (1 - kr), gu = -2 * kb * (1 - kb) / kg, gv = -2 * kr * (1 - kr) / kg, bu = 2 * (1 - kb), bv = 0;
  auto row = [&](float* o, double u, double v) { o[0] = float(ys * scale); o[1] = float(u * cs * scale); o[2] = float(v * cs * scale); o[3] = float(-y0 * ys - (u + v) * c0 * cs); };
  row(c.r, ru, rv); row(c.g, gu, gv); row(c.b, bu, bv);
}
}

D3D11Video::~D3D11Video() { av_buffer_unref(&m_hw.device); }

bool D3D11Video::open(std::string& err) {
  if (m_dev) return true;
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
  HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_VIDEO_SUPPORT | D3D11_CREATE_DEVICE_BGRA_SUPPORT, &level, 1, D3D11_SDK_VERSION, &m_dev, nullptr, &m_ctx);
  const bool decodes = SUCCEEDED(hr);
  if (!decodes) hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, &level, 1, D3D11_SDK_VERSION, &m_dev, nullptr, &m_ctx);
  if (FAILED(hr)) hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, &level, 1, D3D11_SDK_VERSION, &m_dev, nullptr, &m_ctx);
  if (FAILED(hr)) { err = "no Direct3D 11 device"; return false; }
  Com<ID3D11Multithread> mt;   // the decoder's thread and the one that shows both use the context
  if (SUCCEEDED(m_ctx.As(&mt))) mt->SetMultithreadProtected(TRUE);

  Com<ID3DBlob> vs, ps, why;
  auto compile = [&](const char* entry, const char* target, Com<ID3DBlob>& out) {
    if (SUCCEEDED(D3DCompile(kShader, sizeof kShader - 1, nullptr, nullptr, nullptr, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &out, &why))) return true;
    err = why ? static_cast<const char*>(why->GetBufferPointer()) : "the shader does not compile"; return false;
  };
  if (!compile("vs", "vs_5_0", vs) || !compile("ps", "ps_5_0", ps)) return false;
  m_dev->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &m_vs);
  m_dev->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &m_ps);
  D3D11_BUFFER_DESC bd{sizeof(Constants), D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0};
  m_dev->CreateBuffer(&bd, nullptr, &m_constants);
  D3D11_SAMPLER_DESC sd{}; sd.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT; sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; sd.MaxLOD = D3D11_FLOAT32_MAX;
  m_dev->CreateSamplerState(&sd, &m_sampler);
  D3D11_RASTERIZER_DESC rd{}; rd.FillMode = D3D11_FILL_SOLID; rd.CullMode = D3D11_CULL_NONE; rd.DepthClipEnable = TRUE;
  m_dev->CreateRasterizerState(&rd, &m_raster);
  if (!m_vs || !m_ps || !m_constants || !m_sampler || !m_raster) { err = "Direct3D 11 lacks what the player needs"; return false; }

  if (decodes) {
    AVBufferRef* d = av_hwdevice_ctx_alloc(AV_HWDEVICE_TYPE_D3D11VA);
    auto* x = static_cast<AVD3D11VADeviceContext*>(reinterpret_cast<AVHWDeviceContext*>(d->data)->hwctx);
    x->device = m_dev.Get(); x->device->AddRef();
    x->BindFlags = D3D11_BIND_SHADER_RESOURCE;   // the shader reads the decoder's pictures where they are
    if (av_hwdevice_ctx_init(d) >= 0) { m_hw.device = d; m_hw.format = AV_PIX_FMT_D3D11; } else av_buffer_unref(&d);
  }
  m_timed = getenv("BOXTUBE_ABR_LOG") != nullptr;
  if (m_timed) for (Stamp& t : m_stamps) {
    const D3D11_QUERY_DESC j{D3D11_QUERY_TIMESTAMP_DISJOINT, 0}, q{D3D11_QUERY_TIMESTAMP, 0};
    m_dev->CreateQuery(&j, &t.disjoint); m_dev->CreateQuery(&q, &t.begin); m_dev->CreateQuery(&q, &t.end);
  }
  return true;
}

std::shared_ptr<CardPicture> D3D11Video::fresh(int w, int h, int bits) {
  std::unique_ptr<CardPicture> c;
  {
    std::lock_guard<std::mutex> g(m_pool->lock);
    auto& f = m_pool->free;
    f.erase(std::remove_if(f.begin(), f.end(), [&](const auto& x) { return x->width != w || x->height != h || x->bits != bits; }), f.end());
    if (!f.empty()) { c = std::move(f.back()); f.pop_back(); }
  }
  if (!c) {
    c = std::make_unique<CardPicture>(); c->width = w; c->height = h; c->bits = bits; c->views = 3;
    for (int i = 0; i < 3; i++) {
      D3D11_TEXTURE2D_DESC d{}; d.Width = UINT(i ? (w + 1) / 2 : w); d.Height = UINT(i ? (h + 1) / 2 : h); d.MipLevels = d.ArraySize = 1; d.SampleDesc.Count = 1;
      d.Format = bits > 8 ? DXGI_FORMAT_R16_UNORM : DXGI_FORMAT_R8_UNORM; d.Usage = D3D11_USAGE_DEFAULT; d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
      if (FAILED(m_dev->CreateTexture2D(&d, nullptr, &c->plane[i])) || FAILED(m_dev->CreateShaderResourceView(c->plane[i].Get(), nullptr, &c->view[i]))) return nullptr;
    }
  }
  return {c.release(), [pool = m_pool](CardPicture* x) { std::lock_guard<std::mutex> g(pool->lock); pool->free.emplace_back(x); }};
}

std::shared_ptr<CardPicture> D3D11Video::bring(Picture p) {
  if (p.texture) {   // decoded on the card: only a view of it
    auto c = std::make_shared<CardPicture>(); auto* t = static_cast<ID3D11Texture2D*>(p.texture);
    D3D11_TEXTURE2D_DESC d; t->GetDesc(&d); c->width = int(d.Width); c->height = int(d.Height); c->bits = p.bits; c->views = 2;
    for (int i = 0; i < 2; i++) {
      D3D11_SHADER_RESOURCE_VIEW_DESC v{}; v.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY; v.Texture2DArray.MipLevels = 1; v.Texture2DArray.FirstArraySlice = UINT(p.slice); v.Texture2DArray.ArraySize = 1;
      v.Format = p.bits > 8 ? (i ? DXGI_FORMAT_R16G16_UNORM : DXGI_FORMAT_R16_UNORM) : (i ? DXGI_FORMAT_R8G8_UNORM : DXGI_FORMAT_R8_UNORM);
      if (FAILED(m_dev->CreateShaderResourceView(t, &v, &c->view[i]))) return nullptr;
    }
    c->picture = std::move(p); return c;
  }
  auto c = fresh(p.width, p.height, p.bits);
  if (!c) return nullptr;
  // Written into memory the card reads by itself, outside any lock: the thread that shows is not held up.
  Staging& s = m_staging[m_next]; m_next = (m_next + 1) % 3;
  if (s.width != p.width || s.height != p.height || s.bits != p.bits) {
    s = {}; s.width = p.width; s.height = p.height; s.bits = p.bits;
    for (int i = 0; i < 3; i++) {
      D3D11_TEXTURE2D_DESC d; c->plane[i]->GetDesc(&d); d.Usage = D3D11_USAGE_STAGING; d.BindFlags = 0; d.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
      if (FAILED(m_dev->CreateTexture2D(&d, nullptr, &s.plane[i]))) { s = {}; return nullptr; }
    }
  }
  for (int i = 0; i < 3; i++) {
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(m_ctx->Map(s.plane[i].Get(), 0, D3D11_MAP_WRITE, 0, &m))) return nullptr;
    const size_t row = size_t(i ? (p.width + 1) / 2 : p.width) * (p.bits > 8 ? 2 : 1); const int rows = i ? (p.height + 1) / 2 : p.height;
    if (p.stride[i] == ptrdiff_t(m.RowPitch)) memcpy(m.pData, p.plane[i], size_t(m.RowPitch) * size_t(rows - 1) + row);
    else for (int y = 0; y < rows; y++) memcpy(static_cast<uint8_t*>(m.pData) + size_t(y) * m.RowPitch, p.plane[i] + y * p.stride[i], row);
    m_ctx->Unmap(s.plane[i].Get(), 0);
    m_ctx->CopyResource(c->plane[i].Get(), s.plane[i].Get());
  }
  m_ctx->Flush();
  p.hold.reset(); for (auto*& q : p.plane) q = nullptr;   // the decoder has its memory back
  c->picture = std::move(p);
  return c;
}

void D3D11Video::timing(bool begin) {
  if (!m_timed) return;
  Stamp& t = m_stamps[m_stamp];
  if (!begin) { m_ctx->End(t.end.Get()); m_ctx->End(t.disjoint.Get()); t.used = true; m_stamp = (m_stamp + 1) % 6; return; }
  D3D11_QUERY_DATA_TIMESTAMP_DISJOINT j; UINT64 a, b;
  if (t.used && m_ctx->GetData(t.disjoint.Get(), &j, sizeof j, 0) == S_OK && m_ctx->GetData(t.begin.Get(), &a, 8, 0) == S_OK && m_ctx->GetData(t.end.Get(), &b, 8, 0) == S_OK && !j.Disjoint) {
    const double ms = double(b - a) * 1000 / double(j.Frequency); m_ms = m_ms > 0 ? m_ms * 0.95 + ms * 0.05 : ms;
  }
  m_ctx->Begin(t.disjoint.Get()); m_ctx->End(t.begin.Get());
}

void D3D11Video::draw(ID3D11RenderTargetView* to, int width, int height, const CardPicture* c, double peak) {
  timing(true);
  const float black[4] = {0, 0, 0, 1};
  m_ctx->ClearRenderTargetView(to, black);
  if (c && c->picture.width > 0 && c->picture.height > 0) {
    const Picture& p = c->picture;
    const double fit = std::min(double(width) / p.width, double(height) / p.height);
    const double w = std::min<double>(width, std::round(p.width * fit)), h = std::min<double>(height, std::round(p.height * fit));
    const D3D11_VIEWPORT at{float(std::floor((width - w) / 2)), float(std::floor((height - h) / 2)), float(w), float(h), 0, 1};
    Constants k{};
    // Samples as the texture gives them: 10 bits in the low end of 16 (from memory) or in the high end (the card's own).
    matrix(k, p, p.bits == 8 ? 1 : c->views == 2 ? 65535.0 / (1023 * 64) : 65535.0 / 1023);
    k.size[0] = float(c->width); k.size[1] = float(c->height);
    k.crop[0] = float(double(p.width) / c->width); k.crop[1] = float(double(p.height) / c->height);
    k.perPixel[0] = float(p.width / w / c->width); k.perPixel[1] = float(p.height / h / c->height);
    const double smaller = std::max(p.width / w, p.height / h);
    k.taps = smaller > 1.02 ? std::clamp(int(std::ceil(smaller / 2 + 0.49)), 1, 6) : fit == 1 ? 1 : 0;
    k.chromaTaps = std::clamp(int(std::ceil(smaller / 4)), 1, 3);
    k.nv12 = c->views == 2; k.chromaShift = 0.5f / float(c->width);   // colour is sampled at the left of its two pixels
    k.curve = !p.hdr() ? 0 : p.transfer == AVCOL_TRC_SMPTE2084 ? 1 : 2; k.glow = peak > 0;
    k.from = float(pq(k.curve == 1 && p.peak > 0 ? std::clamp(p.peak, 203.0, 10000.0) : 1000)); k.to = float(pq(peak > 0 ? peak : 203));
    D3D11_MAPPED_SUBRESOURCE m;
    if (SUCCEEDED(m_ctx->Map(m_constants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) { memcpy(m.pData, &k, sizeof k); m_ctx->Unmap(m_constants.Get(), 0); }
    ID3D11ShaderResourceView* views[3] = {c->view[0].Get(), c->view[1].Get(), c->view[2].Get()};
    m_ctx->OMSetRenderTargets(1, &to, nullptr); m_ctx->RSSetViewports(1, &at); m_ctx->RSSetState(m_raster.Get());
    m_ctx->IASetInputLayout(nullptr); m_ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_ctx->VSSetShader(m_vs.Get(), nullptr, 0); m_ctx->PSSetShader(m_ps.Get(), nullptr, 0);
    m_ctx->PSSetConstantBuffers(0, 1, m_constants.GetAddressOf()); m_ctx->PSSetSamplers(0, 1, m_sampler.GetAddressOf());
    m_ctx->PSSetShaderResources(0, 3, views);
    m_ctx->Draw(3, 0);
    ID3D11ShaderResourceView* none[3] = {}; m_ctx->PSSetShaderResources(0, 3, none);   // the decoder may write there next
    ID3D11RenderTargetView* off = nullptr; m_ctx->OMSetRenderTargets(1, &off, nullptr);
  }
  timing(false);
}

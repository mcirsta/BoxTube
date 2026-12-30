// The player's Direct3D 11 side: a device of its own (Qt's is left alone), pictures brought to the card, and one shader that
// turns them into RGB and scales them, straight into what is shown.
#pragma once
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d11_1.h>
#include <wrl/client.h>
#include "../player/videodecoder.h"

template <class T> using Com = Microsoft::WRL::ComPtr<T>;

// A picture on the card: planes of its own, filled from memory, or a slice of the decoder's.
struct CardPicture {
  Picture picture;                                  // times, size, colours; the decoder's slice is held through it
  Com<ID3D11Texture2D> plane[3]; Com<ID3D11ShaderResourceView> view[3]; int views = 0;
  int width = 0, height = 0, bits = 0;              // of the planes, for using them again
};

class D3D11Video {
 public:
  ~D3D11Video();
  bool open(std::string& err);
  const HardwareDecoding* hardware() const { return m_hw.device ? &m_hw : nullptr; }
  ID3D11Device* device() const { return m_dev.Get(); }
  std::shared_ptr<CardPicture> bring(Picture p);    // decoder's thread
  // Shows it whole, as large as it fits, black around; null: black. One thread. peak: `to` takes PQ in BT.2020 and the screen
  // goes that bright (cd/m2); 0: an ordinary screen, to which an HDR picture is fitted.
  void draw(ID3D11RenderTargetView* to, int width, int height, const CardPicture* c, double peak = 0);
  bool lost() const { return m_dev && m_dev->GetDeviceRemovedReason() != S_OK; }   // the driver has started again: all on the card is gone
  double drawMs() const { return m_ms; }            // the card's time for drawing one, lately (with BOXTUBE_ABR_LOG set)

 private:
  std::shared_ptr<CardPicture> fresh(int w, int h, int bits);
  void timing(bool begin);
  Com<ID3D11Device> m_dev; Com<ID3D11DeviceContext> m_ctx; HardwareDecoding m_hw;
  Com<ID3D11VertexShader> m_vs; Com<ID3D11PixelShader> m_ps; Com<ID3D11Buffer> m_constants; Com<ID3D11SamplerState> m_sampler; Com<ID3D11RasterizerState> m_raster;
  struct Pool { std::mutex lock; std::vector<std::unique_ptr<CardPicture>> free; };
  std::shared_ptr<Pool> m_pool = std::make_shared<Pool>();   // planes no longer shown; outlives this in the pictures still held
  struct Staging { Com<ID3D11Texture2D> plane[3]; int width = 0, height = 0, bits = 0; } m_staging[3]; int m_next = 0;   // decoder's thread
  struct Stamp { Com<ID3D11Query> disjoint, begin, end; bool used = false; } m_stamps[6]; int m_stamp = 0; bool m_timed = false; std::atomic<double> m_ms{0};
};

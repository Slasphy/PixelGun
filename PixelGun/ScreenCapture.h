#pragma once

#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>

#include <cstring>
#include <vector>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")

class ScreenCapture {
public:
  enum CaptureResult {
    CAP_NEW_FRAME = 0,
    CAP_UNCHANGED = 1,
    CAP_FAILED = 2
  };

  ScreenCapture() = default;
  ~ScreenCapture() { Shutdown(); }

  ScreenCapture(const ScreenCapture &) = delete;
  ScreenCapture &operator=(const ScreenCapture &) = delete;

  void Init(int radius) {
    if (radius < 1)
      radius = 1;
    m_radius = radius;
    m_side = radius * 2 + 1;
    m_pixels.assign((size_t)m_side * m_side * 4, 0);
    m_hasValidBuffer = false;
    InitGDI();
    InitDXGI();
  }

  void Shutdown() {
    ShutdownDXGI();
    ShutdownGDI();
    m_pixels.clear();
    m_hasValidBuffer = false;
  }

  void OnSleep() { m_hasValidBuffer = false; }

  bool IsUsingDXGI() const { return m_dxgiReady; }

  CaptureResult Capture(int cx, int cy, int radius, UINT waitMs = 4) {
    if (radius < 1)
      radius = 1;
    if (radius != m_radius) {
      Resize(radius);
    }

    int left = cx - m_radius;
    int top = cy - m_radius;
    bool moved = (left != m_capLeft || top != m_capTop);
    m_capLeft = left;
    m_capTop = top;
    if (moved) {
      m_hasValidBuffer = false;
    }

    bool insidePrimary =
        m_dxgiReady && left >= m_deskRect.left && top >= m_deskRect.top &&
        (left + m_side) <= m_deskRect.right &&
        (top + m_side) <= m_deskRect.bottom;

    if (insidePrimary) {
      CaptureResult res = CaptureDXGI(left, top, waitMs);
      if (res == CAP_NEW_FRAME) {
        m_hasValidBuffer = true;
        return CAP_NEW_FRAME;
      }
      if (res == CAP_UNCHANGED) {
        if (m_hasValidBuffer) {
          return CAP_UNCHANGED;
        }

        if (CaptureGDI(left, top)) {
          m_hasValidBuffer = true;
          return CAP_NEW_FRAME;
        }
        return CAP_FAILED;
      }

      ShutdownDXGI();
      InitDXGI();
    } else if (!m_dxgiReady) {

      ULONGLONG now = GetTickCount64();
      if (now - m_lastDxgiRetry >= 2000) {
        m_lastDxgiRetry = now;
        InitDXGI();
      }
    }

    if (CaptureGDI(left, top)) {
      m_hasValidBuffer = true;
      return CAP_NEW_FRAME;
    }
    return CAP_FAILED;
  }

  inline bool GetPx(int sx, int sy, BYTE &r, BYTE &g, BYTE &b) const {
    int lx = sx - m_capLeft;
    int ly = sy - m_capTop;
    if (lx < 0 || lx >= m_side || ly < 0 || ly >= m_side)
      return false;
    const BYTE *px = &m_pixels[((size_t)ly * m_side + lx) * 4];
    b = px[0];
    g = px[1];
    r = px[2];
    return true;
  }

private:

  ID3D11Device *m_device = nullptr;
  ID3D11DeviceContext *m_context = nullptr;
  IDXGIOutputDuplication *m_dupl = nullptr;
  ID3D11Texture2D *m_staging = nullptr;
  RECT m_deskRect = {};
  bool m_dxgiReady = false;
  ULONGLONG m_lastDxgiRetry = 0;

  HDC m_hdcScr = nullptr;
  HDC m_hdcMem = nullptr;
  HBITMAP m_hbm = nullptr;
  HBITMAP m_hOld = nullptr;
  BYTE *m_gdiBits = nullptr;

  int m_radius = 4;
  int m_side = 9;
  int m_capLeft = 0;
  int m_capTop = 0;
  bool m_hasValidBuffer = false;
  std::vector<BYTE> m_pixels;

  void Resize(int newRadius) {
    m_radius = newRadius;
    m_side = newRadius * 2 + 1;
    m_pixels.assign((size_t)m_side * m_side * 4, 0);
    m_hasValidBuffer = false;

    if (m_staging) {
      m_staging->Release();
      m_staging = nullptr;
    }
    if (m_device) {
      CreateStagingTexture();
    }

    ShutdownGDI();
    InitGDI();
  }

  bool CreateStagingTexture() {
    if (!m_device)
      return false;
    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = (UINT)m_side;
    desc.Height = (UINT)m_side;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_STAGING;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    return SUCCEEDED(m_device->CreateTexture2D(&desc, nullptr, &m_staging));
  }

  void InitDXGI() {
    ShutdownDXGI();

    D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;
    HRESULT hr = D3D11CreateDevice(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
        D3D11_SDK_VERSION, &m_device, &fl, &m_context);
    if (FAILED(hr))
      return;

    IDXGIDevice *dxgiDev = nullptr;
    hr = m_device->QueryInterface(__uuidof(IDXGIDevice), (void **)&dxgiDev);
    if (FAILED(hr)) {
      ShutdownDXGI();
      return;
    }

    IDXGIAdapter *adapter = nullptr;
    hr = dxgiDev->GetParent(__uuidof(IDXGIAdapter), (void **)&adapter);
    dxgiDev->Release();
    if (FAILED(hr)) {
      ShutdownDXGI();
      return;
    }

    IDXGIOutput *output = nullptr;
    hr = adapter->EnumOutputs(0, &output);
    adapter->Release();
    if (FAILED(hr)) {
      ShutdownDXGI();
      return;
    }

    DXGI_OUTPUT_DESC odesc = {};
    output->GetDesc(&odesc);
    m_deskRect = odesc.DesktopCoordinates;

    IDXGIOutput1 *output1 = nullptr;
    hr = output->QueryInterface(__uuidof(IDXGIOutput1), (void **)&output1);
    output->Release();
    if (FAILED(hr)) {
      ShutdownDXGI();
      return;
    }

    hr = output1->DuplicateOutput(m_device, &m_dupl);
    output1->Release();
    if (FAILED(hr)) {
      ShutdownDXGI();
      return;
    }

    if (!CreateStagingTexture()) {
      ShutdownDXGI();
      return;
    }

    m_dxgiReady = true;
  }

  void ShutdownDXGI() {
    m_dxgiReady = false;
    if (m_staging) {
      m_staging->Release();
      m_staging = nullptr;
    }
    if (m_dupl) {
      m_dupl->Release();
      m_dupl = nullptr;
    }
    if (m_context) {
      m_context->Release();
      m_context = nullptr;
    }
    if (m_device) {
      m_device->Release();
      m_device = nullptr;
    }
  }

  CaptureResult CaptureDXGI(int left, int top, UINT waitMs) {
    if (!m_dupl || !m_staging)
      return CAP_FAILED;

    DXGI_OUTDUPL_FRAME_INFO frameInfo = {};
    IDXGIResource *desktopRes = nullptr;
    HRESULT hr = m_dupl->AcquireNextFrame(waitMs, &frameInfo, &desktopRes);

    if (hr == DXGI_ERROR_WAIT_TIMEOUT) {
      return CAP_UNCHANGED;
    }
    if (FAILED(hr)) {
      return CAP_FAILED;
    }

    ID3D11Texture2D *desktopTex = nullptr;
    hr = desktopRes->QueryInterface(__uuidof(ID3D11Texture2D),
                                    (void **)&desktopTex);
    desktopRes->Release();
    if (FAILED(hr)) {
      m_dupl->ReleaseFrame();
      return CAP_FAILED;
    }

    UINT srcLeft = (UINT)(left - m_deskRect.left);
    UINT srcTop = (UINT)(top - m_deskRect.top);
    D3D11_BOX box = {};
    box.left = srcLeft;
    box.top = srcTop;
    box.front = 0;
    box.right = srcLeft + (UINT)m_side;
    box.bottom = srcTop + (UINT)m_side;
    box.back = 1;

    m_context->CopySubresourceRegion(m_staging, 0, 0, 0, 0, desktopTex, 0,
                                     &box);
    desktopTex->Release();
    m_dupl->ReleaseFrame();

    D3D11_MAPPED_SUBRESOURCE mapped = {};
    hr = m_context->Map(m_staging, 0, D3D11_MAP_READ, 0, &mapped);
    if (FAILED(hr))
      return CAP_FAILED;

    const BYTE *src = (const BYTE *)mapped.pData;
    const size_t rowBytes = (size_t)m_side * 4;
    for (int y = 0; y < m_side; y++) {
      memcpy(&m_pixels[(size_t)y * rowBytes],
             src + (size_t)y * mapped.RowPitch, rowBytes);
    }
    m_context->Unmap(m_staging, 0);
    return CAP_NEW_FRAME;
  }

  void InitGDI() {
    m_hdcScr = CreateDCA("DISPLAY", nullptr, nullptr, nullptr);
    m_hdcMem = CreateCompatibleDC(m_hdcScr);
    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = m_side;
    bmi.bmiHeader.biHeight = -m_side;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    m_hbm = CreateDIBSection(m_hdcMem, &bmi, DIB_RGB_COLORS,
                             (void **)&m_gdiBits, nullptr, 0);
    m_hOld = (HBITMAP)SelectObject(m_hdcMem, m_hbm);
  }

  void ShutdownGDI() {
    if (m_hdcMem && m_hOld) {
      SelectObject(m_hdcMem, m_hOld);
      m_hOld = nullptr;
    }
    if (m_hbm) {
      DeleteObject(m_hbm);
      m_hbm = nullptr;
    }
    if (m_hdcMem) {
      DeleteDC(m_hdcMem);
      m_hdcMem = nullptr;
    }
    if (m_hdcScr) {
      DeleteDC(m_hdcScr);
      m_hdcScr = nullptr;
    }
    m_gdiBits = nullptr;
  }

  bool CaptureGDI(int left, int top) {
    if (!m_hdcMem || !m_hdcScr || !m_gdiBits)
      return false;
    if (!BitBlt(m_hdcMem, 0, 0, m_side, m_side, m_hdcScr, left, top, SRCCOPY))
      return false;
    GdiFlush();
    memcpy(m_pixels.data(), m_gdiBits, (size_t)m_side * m_side * 4);
    return true;
  }
};

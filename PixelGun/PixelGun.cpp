
#include <windows.h>
#include <dwmapi.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <set>
#include <thread>
#include <vector>

#include "ScreenCapture.h"
#include "resource.h"
#include "version.h"

#define WM_APP_STATUS (WM_APP + 1)

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "advapi32.lib")

#define C_BG RGB(11, 13, 18)
#define C_HEADER RGB(15, 18, 25)
#define C_CARD RGB(19, 22, 31)
#define C_PANEL RGB(15, 18, 25)
#define C_INPUT RGB(13, 15, 22)
#define C_BTN RGB(28, 33, 46)
#define C_BTN_H RGB(40, 47, 65)
#define C_BORDER RGB(38, 43, 58)
#define C_BORDER_HI RGB(56, 189, 248)
#define C_TEXT RGB(236, 240, 248)
#define C_DIM RGB(130, 140, 162)
#define C_SUBTLE RGB(78, 86, 108)
#define C_ACCENT RGB(56, 189, 248)
#define C_ACC_H RGB(100, 208, 255)
#define C_RED RGB(239, 68, 68)
#define C_RED_H RGB(248, 113, 113)
#define C_GREEN RGB(16, 185, 129)
#define C_GREEN_H RGB(52, 211, 153)
#define C_WHITE RGB(255, 255, 255)
#define C_ORANGE RGB(245, 158, 11)
#define C_ORANGE_H RGB(251, 191, 36)
#define C_SEL RGB(30, 58, 86)

enum {
  ID_LIST = 1001,
  ID_HEX,
  ID_TOL,
  ID_ADD,
  ID_UPDATE,
  ID_DEL,
  ID_PICK,
  ID_OFF,
  ID_DLY,
  ID_MINPX,
  ID_START,
  ID_GAME,
  ID_LOAD_T,
  ID_LOAD_CT,
  ID_VAL_PURP,
  ID_VAL_YEL,
  ID_VAL_RED,
  ID_LOAD_IMG,
  ID_CLEAR,
  ID_AUTO,
  ID_AUTO_THR,
  ID_TIMER,
  ID_OVERLAY,
  ID_MFOLLOW,
  ID_RESET,
  ID_KEY,
  ID_TAB_COLORS,
  ID_TAB_ANTI
};

struct TColor {
  char hex[8];
  BYTE r, g, b;
  int tol;
};
struct Preset {
  BYTE r, g, b;
  int tol;
};

static std::mutex g_colorMtx;
static std::atomic<uint64_t> g_colorVer{0};
static std::vector<TColor> g_colors;
static std::vector<TColor> g_antiColors;
static bool g_isAntiTab = false;
static std::atomic<int> g_off{4}, g_dly{30}, g_autoThr{35}, g_minPx{2};
static std::atomic<int> g_triggerKey{VK_XBUTTON2};
static std::atomic<bool> g_run{false};
static std::atomic<bool> g_isActiveScanning{false};
static std::atomic<bool> g_usingDXGI{false};
static std::atomic<bool> g_isAutoMode{false};
static std::atomic<bool> g_mouseFollow{false};
static std::thread g_thr;

static void KeyToName(int vk, char *out, size_t outSize) {
  const char *fixed = nullptr;
  switch (vk) {
  case VK_XBUTTON1:
    fixed = "MB4";
    break;
  case VK_XBUTTON2:
    fixed = "MB5";
    break;
  case VK_MBUTTON:
    fixed = "MB3";
    break;
  case VK_LMENU:
  case VK_MENU:
    fixed = "LALT";
    break;
  case VK_RMENU:
    fixed = "RALT";
    break;
  case VK_LSHIFT:
  case VK_SHIFT:
    fixed = "LSHIFT";
    break;
  case VK_RSHIFT:
    fixed = "RSHIFT";
    break;
  case VK_LCONTROL:
  case VK_CONTROL:
    fixed = "LCTRL";
    break;
  case VK_RCONTROL:
    fixed = "RCTRL";
    break;
  case VK_CAPITAL:
    fixed = "CAPS";
    break;
  case VK_SPACE:
    fixed = "SPACE";
    break;
  }
  if (fixed) {
    strcpy_s(out, outSize, fixed);
    return;
  }
  if (vk >= VK_F1 && vk <= VK_F12) {
    sprintf_s(out, outSize, "F%d", vk - VK_F1 + 1);
    return;
  }
  if (vk >= '0' && vk <= 'Z') {
    sprintf_s(out, outSize, "%c", (char)vk);
    return;
  }
  UINT scan = MapVirtualKeyA((UINT)vk, MAPVK_VK_TO_VSC);
  if (scan != 0 &&
      GetKeyNameTextA((LONG)(scan << 16), out, (int)outSize) > 0) {
    return;
  }
  sprintf_s(out, outSize, "VK_%02X", vk);
}

static std::atomic<bool> g_isListening{false};
static std::thread g_listThr;

static bool g_timerEnabled = false;
static std::atomic<bool> g_timerRun{false};
static std::thread g_timerThr;
static HWND g_timerWnd = NULL;
static std::atomic<int> g_bombTime{0};
static HFONT g_timerFont = NULL;

static bool g_showOverlay = false;
static HWND g_fovWnd = NULL;
static int g_fovSize = 200;
static bool g_isCS2 = false;

static HWND g_wnd, g_list, g_hexE, g_tolE, g_offE, g_dlyE, g_minPxE, g_startB,
    g_autoB, g_timerB, g_overlayB, g_mfollowB, g_autoThrE, g_gameC, g_keyC,
    g_resetB;
static HFONT g_fn, g_fnB, g_fnM, g_fnTitle, g_fnSec, g_fnSm;
static HFONT g_pickFn, g_pickFnS, g_pickFnH;
static HBRUSH g_brBg, g_brIn, g_brPn, g_brCard;
static HWND g_hov = NULL;
static WNDPROC g_origBtn = NULL;
static WNDPROC g_origEdit = NULL;

static BYTE g_hexPrevR = 255, g_hexPrevG = 0, g_hexPrevB = 0;
static bool g_hexPrevValid = true;

static BYTE g_pR, g_pG, g_pB;
static char g_pH[8] = "#000000";

static const Preset CS2_T[] = {
    {0x58, 0x64, 0x35, 22}, {0x6B, 0x78, 0x42, 22}, {0x4E, 0x56, 0x2E, 22},
    {0xB0, 0x9C, 0x84, 20}, {0xC4, 0xB0, 0x98, 20}, {0x98, 0x84, 0x6C, 20},
    {0x78, 0x78, 0x78, 18}, {0x90, 0x90, 0x90, 18}, {0x60, 0x60, 0x60, 18},
    {0x3C, 0x44, 0x28, 20}, {0x4C, 0x54, 0x38, 20}, {0x34, 0x38, 0x20, 20},
    {0x58, 0x48, 0x38, 18}, {0x48, 0x3C, 0x2E, 18}, {0xA0, 0x90, 0x70, 20},
    {0xC8, 0xA8, 0x88, 24}, {0xB0, 0x90, 0x70, 24},
};
static const Preset CS2_CT[] = {
    {0x28, 0x30, 0x48, 20}, {0x1E, 0x28, 0x3C, 20}, {0x34, 0x3C, 0x55, 20},
    {0x20, 0x28, 0x40, 20}, {0x38, 0x30, 0x2C, 18}, {0x48, 0x40, 0x3C, 18},
    {0x2C, 0x24, 0x20, 18}, {0xB0, 0xB0, 0xB0, 20}, {0xC8, 0xC8, 0xC8, 20},
    {0x88, 0x88, 0x30, 22}, {0x70, 0x70, 0x24, 22}, {0xA0, 0x98, 0x40, 22},
    {0x38, 0x48, 0x90, 20}, {0x1A, 0x1A, 0x22, 16}, {0xC0, 0xA0, 0x80, 24},
};
static const Preset VAL_PURPLE[] = {
    {0xFA, 0x50, 0xFF, 40}, {0xE0, 0x3C, 0xFA, 40}, {0xB4, 0x32, 0xE6, 38},
};
static const Preset VAL_YELLOW[] = {
    {0xF5, 0xF5, 0x30, 38}, {0xE6, 0xDC, 0x32, 38}, {0xD4, 0xC8, 0x28, 36},
};
static const Preset VAL_RED[] = {
    {0xFE, 0x44, 0x44, 38}, {0xE8, 0x30, 0x30, 38}, {0xFF, 0x5A, 0x5A, 36},
};

static bool ParseHex(const char *s, BYTE &r, BYTE &g, BYTE &b) {
  if (!s)
    return false;
  if (*s == '#')
    s++;
  if (strlen(s) != 6)
    return false;
  unsigned v = 0;
  for (int i = 0; i < 6; i++) {
    char c = s[i];
    v <<= 4;
    if (c >= '0' && c <= '9')
      v |= c - '0';
    else if (c >= 'a' && c <= 'f')
      v |= c - 'a' + 10;
    else if (c >= 'A' && c <= 'F')
      v |= c - 'A' + 10;
    else
      return false;
  }
  r = (BYTE)((v >> 16) & 0xFF);
  g = (BYTE)((v >> 8) & 0xFF);
  b = (BYTE)(v & 0xFF);
  return true;
}

static const char *REG_SUBKEY = "Software\\PixelGun";

#pragma pack(push, 1)
struct StoredColor {
  BYTE r, g, b;
  int tol;
};
#pragma pack(pop)

static void PreciseSleep(int ms, bool checkRun = false) {
  if (ms <= 0)
    return;
  LARGE_INTEGER freq, start, now;
  QueryPerformanceFrequency(&freq);
  QueryPerformanceCounter(&start);
  long long waitTicks = (long long)ms * freq.QuadPart / 1000;
  long long spinMargin = freq.QuadPart * 3 / 2000;

  while (true) {
    if (checkRun && !g_run.load())
      break;
    QueryPerformanceCounter(&now);
    long long rem = waitTicks - (now.QuadPart - start.QuadPart);
    if (rem <= 0)
      break;
    if (rem > spinMargin) {
      DWORD sleepMs = (DWORD)((rem - spinMargin) * 1000 / freq.QuadPart);
      if (sleepMs > 0) {
        Sleep(sleepMs > 5 ? 5 : sleepMs);
        continue;
      }
    }
    YieldProcessor();
  }
}

static void RegWriteDword(HKEY hKey, const char *name, DWORD val) {
  RegSetValueExA(hKey, name, 0, REG_DWORD, (const BYTE *)&val, sizeof(val));
}

static DWORD RegReadDword(HKEY hKey, const char *name, DWORD defVal) {
  DWORD val = defVal, type = 0, cb = sizeof(val);
  if (RegQueryValueExA(hKey, name, nullptr, &type, (BYTE *)&val, &cb) ==
          ERROR_SUCCESS &&
      type == REG_DWORD) {
    return val;
  }
  return defVal;
}

static void SaveSettings() {
  HKEY hKey = nullptr;
  if (RegCreateKeyExA(HKEY_CURRENT_USER, REG_SUBKEY, 0, nullptr, 0, KEY_WRITE,
                      nullptr, &hKey, nullptr) == ERROR_SUCCESS) {
    RegWriteDword(hKey, "Offset", (DWORD)g_off.load());
    RegWriteDword(hKey, "Delay", (DWORD)g_dly.load());
    RegWriteDword(hKey, "AutoThr", (DWORD)g_autoThr.load());
    RegWriteDword(hKey, "MinPx", (DWORD)g_minPx.load());
    RegWriteDword(hKey, "TriggerKey", (DWORD)g_triggerKey.load());
    RegWriteDword(hKey, "ShowOverlay", g_showOverlay ? 1u : 0u);
    RegWriteDword(hKey, "MouseFollow", g_mouseFollow.load() ? 1u : 0u);
    RegWriteDword(hKey, "IsCS2", g_isCS2 ? 1u : 0u);

    std::vector<StoredColor> colorsBlob, antiBlob;
    {
      std::lock_guard<std::mutex> lk(g_colorMtx);
      colorsBlob.reserve(g_colors.size());
      for (const auto &c : g_colors)
        colorsBlob.push_back({c.r, c.g, c.b, c.tol});
      antiBlob.reserve(g_antiColors.size());
      for (const auto &c : g_antiColors)
        antiBlob.push_back({c.r, c.g, c.b, c.tol});
    }

    if (colorsBlob.empty()) {
      RegDeleteValueA(hKey, "Colors");
    } else {
      RegSetValueExA(hKey, "Colors", 0, REG_BINARY,
                     (const BYTE *)colorsBlob.data(),
                     (DWORD)(colorsBlob.size() * sizeof(StoredColor)));
    }

    if (antiBlob.empty()) {
      RegDeleteValueA(hKey, "AntiColors");
    } else {
      RegSetValueExA(hKey, "AntiColors", 0, REG_BINARY,
                     (const BYTE *)antiBlob.data(),
                     (DWORD)(antiBlob.size() * sizeof(StoredColor)));
    }

    RegCloseKey(hKey);
  }

  if (g_fovWnd) {
    InvalidateRect(g_fovWnd, NULL, FALSE);
  }
}

static void LoadRegColors(HKEY hKey, const char *valName,
                          std::vector<TColor> &out) {
  DWORD type = 0, cb = 0;
  if (RegQueryValueExA(hKey, valName, nullptr, &type, nullptr, &cb) !=
          ERROR_SUCCESS ||
      type != REG_BINARY || cb == 0 || (cb % sizeof(StoredColor)) != 0) {
    return;
  }
  size_t count = cb / sizeof(StoredColor);
  std::vector<StoredColor> blob(count);
  if (RegQueryValueExA(hKey, valName, nullptr, &type, (BYTE *)blob.data(),
                       &cb) == ERROR_SUCCESS) {
    out.reserve(count);
    for (const auto &sc : blob) {
      TColor tc;
      tc.r = sc.r;
      tc.g = sc.g;
      tc.b = sc.b;
      tc.tol = sc.tol;
      sprintf_s(tc.hex, "#%02X%02X%02X", tc.r, tc.g, tc.b);
      out.push_back(tc);
    }
  }
}

static void LoadSettings() {
  HKEY hKey = nullptr;
  if (RegOpenKeyExA(HKEY_CURRENT_USER, REG_SUBKEY, 0, KEY_READ, &hKey) !=
      ERROR_SUCCESS) {
    return;
  }

  int off = (int)RegReadDword(hKey, "Offset", 4);
  g_off = off < 1 ? 4 : off;
  int dly = (int)RegReadDword(hKey, "Delay", 30);
  g_dly = dly < 0 ? 0 : dly;
  int thr = (int)RegReadDword(hKey, "AutoThr", 35);
  g_autoThr = thr < 1 ? 35 : thr;
  int mpx = (int)RegReadDword(hKey, "MinPx", 2);
  if (mpx < 1)
    mpx = 1;
  if (mpx > 9)
    mpx = 9;
  g_minPx = mpx;
  g_triggerKey = (int)RegReadDword(hKey, "TriggerKey", VK_XBUTTON2);
  g_showOverlay = RegReadDword(hKey, "ShowOverlay", 0) != 0;
  g_mouseFollow = RegReadDword(hKey, "MouseFollow", 0) != 0;
  g_isCS2 = RegReadDword(hKey, "IsCS2", 0) != 0;

  std::vector<TColor> loadedColors, loadedAnti;
  LoadRegColors(hKey, "Colors", loadedColors);
  LoadRegColors(hKey, "AntiColors", loadedAnti);
  RegCloseKey(hKey);

  {
    std::lock_guard<std::mutex> lk(g_colorMtx);
    g_colors = std::move(loadedColors);
    g_antiColors = std::move(loadedAnti);
    g_colorVer.fetch_add(1);
  }
}

static void ToClip(const char *t) {
  if (!OpenClipboard(NULL))
    return;
  EmptyClipboard();
  size_t n = strlen(t) + 1;
  HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, n);
  if (h) {
    void *mem = GlobalLock(h);
    if (mem) {
      memcpy(mem, t, n);
      GlobalUnlock(h);
      SetClipboardData(CF_TEXT, h);
    }
  }
  CloseClipboard();
}

static void MClick() {

  if (GetAsyncKeyState(VK_LBUTTON) & 0x8000)
    return;
  INPUT down = {};
  down.type = INPUT_MOUSE;
  down.mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
  SendInput(1, &down, sizeof(INPUT));

  PreciseSleep(8, true);

  INPUT up = {};
  up.type = INPUT_MOUSE;
  up.mi.dwFlags = MOUSEEVENTF_LEFTUP;
  SendInput(1, &up, sizeof(INPUT));
}

static void SyncList() {
  SendMessageA(g_list, LB_RESETCONTENT, 0, 0);
  size_t count = 0;
  {
    std::lock_guard<std::mutex> lk(g_colorMtx);
    auto &list = g_isAntiTab ? g_antiColors : g_colors;
    count = list.size();
  }
  for (size_t i = 0; i < count; i++)
    SendMessageA(g_list, LB_ADDSTRING, 0, (LPARAM) "");
  if (g_wnd) {
    HWND t1 = GetDlgItem(g_wnd, ID_TAB_COLORS);
    HWND t2 = GetDlgItem(g_wnd, ID_TAB_ANTI);
    if (t1)
      InvalidateRect(t1, NULL, FALSE);
    if (t2)
      InvalidateRect(t2, NULL, FALSE);
  }
}

static void LoadPreset(const Preset *p, int count) {
  {
    std::lock_guard<std::mutex> lk(g_colorMtx);
    auto &list = g_isAntiTab ? g_antiColors : g_colors;
    for (int i = 0; i < count; i++) {
      TColor tc;
      tc.r = p[i].r;
      tc.g = p[i].g;
      tc.b = p[i].b;
      tc.tol = p[i].tol;
      sprintf_s(tc.hex, "#%02X%02X%02X", tc.r, tc.g, tc.b);
      list.push_back(tc);
    }
    g_colorVer.fetch_add(1);
  }
  SyncList();
  SaveSettings();
  InvalidateRect(g_wnd, NULL, FALSE);
}

static void LoadBmpColors(const char *path, int defaultTol) {
  HBITMAP hbm =
      (HBITMAP)LoadImageA(NULL, path, IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE);
  if (!hbm) {
    MessageBoxA(g_wnd,
                "Image could not be loaded!\nOnly BMP files are supported.",
                "Error", MB_ICONERROR);
    return;
  }

  BITMAP bm;
  GetObject(hbm, sizeof(bm), &bm);
  int w = bm.bmWidth, h = bm.bmHeight;

  HDC hdcScr = GetDC(NULL);
  HDC hdcMem = CreateCompatibleDC(hdcScr);
  HGDIOBJ oldBm = SelectObject(hdcMem, hbm);

  std::set<DWORD> unique;
  const int STEP = 12;

  for (int y = 0; y < h; y++) {
    for (int x = 0; x < w; x++) {
      COLORREF c = GetPixel(hdcMem, x, y);
      BYTE cr = GetRValue(c), cg = GetGValue(c), cb = GetBValue(c);

      if (cr == 255 && cg == 0 && cb == 255)
        continue;
      if (cr == 0 && cg == 0 && cb == 0)
        continue;
      BYTE qr = (BYTE)((cr / STEP) * STEP);
      BYTE qg = (BYTE)((cg / STEP) * STEP);
      BYTE qb = (BYTE)((cb / STEP) * STEP);
      DWORD key = ((DWORD)qr << 16) | ((DWORD)qg << 8) | qb;
      unique.insert(key);
    }
  }
  SelectObject(hdcMem, oldBm);
  DeleteDC(hdcMem);
  ReleaseDC(NULL, hdcScr);
  DeleteObject(hbm);

  {
    std::lock_guard<std::mutex> lk(g_colorMtx);
    auto &list = g_isAntiTab ? g_antiColors : g_colors;
    for (DWORD key : unique) {
      TColor tc;
      tc.r = (BYTE)((key >> 16) & 0xFF);
      tc.g = (BYTE)((key >> 8) & 0xFF);
      tc.b = (BYTE)(key & 0xFF);
      sprintf_s(tc.hex, "#%02X%02X%02X", tc.r, tc.g, tc.b);
      tc.tol = defaultTol;
      list.push_back(tc);
    }
    g_colorVer.fetch_add(1);
  }
  SyncList();
  SaveSettings();
  InvalidateRect(g_wnd, NULL, FALSE);
  char msg[64];
  sprintf_s(msg, "Extracted %d colors.", (int)unique.size());
  MessageBoxA(g_wnd, msg, "Success", MB_ICONINFORMATION);
}

static void BrowseAndLoad() {
  char path[MAX_PATH] = {};
  OPENFILENAMEA ofn = {};
  ofn.lStructSize = sizeof(ofn);
  ofn.hwndOwner = g_wnd;
  ofn.lpstrFilter = "BMP Dosyalari\0*.bmp\0Tum Dosyalar\0*.*\0";
  ofn.lpstrFile = path;
  ofn.nMaxFile = MAX_PATH;
  ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
  if (GetOpenFileNameA(&ofn)) {
    char tb[8];
    GetWindowTextA(g_tolE, tb, sizeof(tb));
    int tol = atoi(tb);
    if (tol <= 0)
      tol = 20;
    if (tol > 255)
      tol = 255;
    LoadBmpColors(path, tol);
  }
}

struct ScanPt {
  int x, y;
};
static void BuildScanPts(ScanPt pts[9], int cx, int cy, int o) {
  pts[0] = {cx, cy};
  pts[1] = {cx, cy - o};
  pts[2] = {cx, cy + o};
  pts[3] = {cx - o, cy};
  pts[4] = {cx + o, cy};
  pts[5] = {cx - o / 2, cy - o / 2};
  pts[6] = {cx + o / 2, cy - o / 2};
  pts[7] = {cx - o / 2, cy + o / 2};
  pts[8] = {cx + o / 2, cy + o / 2};
}

static void BotRun() {
  int scx = GetSystemMetrics(SM_CXSCREEN) / 2;
  int scy = GetSystemMetrics(SM_CYSCREEN) / 2;

  ScreenCapture snap;
  snap.Init(g_off.load());
  g_usingDXGI = snap.IsUsingDXGI();

  std::vector<TColor> localColors, localAnti;
  uint64_t localVer = UINT64_MAX;
  bool awake = false;

  while (g_run.load()) {
    bool keyDown = (GetAsyncKeyState(g_triggerKey.load()) & 0x8000) != 0;
    if (!keyDown) {
      if (awake) {
        awake = false;
        g_isActiveScanning = false;
        snap.OnSleep();
        timeEndPeriod(1);
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
        if (g_wnd)
          PostMessageA(g_wnd, WM_APP_STATUS, 0, 0);
      }
      Sleep(10);
      continue;
    }

    if (!awake) {
      awake = true;
      g_isActiveScanning = true;
      timeBeginPeriod(1);
      SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
      if (g_wnd)
        PostMessageA(g_wnd, WM_APP_STATUS, 0, 0);
    }

    uint64_t ver = g_colorVer.load();
    if (ver != localVer) {
      std::lock_guard<std::mutex> lk(g_colorMtx);
      localColors = g_colors;
      localAnti = g_antiColors;
      localVer = ver;
    }

    int o = g_off.load();
    if (o < 1)
      o = 1;

    int cx = scx, cy = scy;
    if (g_mouseFollow.load()) {
      POINT mp;
      GetCursorPos(&mp);
      cx = mp.x;
      cy = mp.y;
    }

    auto capRes = snap.Capture(cx, cy, o, 4);
    g_usingDXGI = snap.IsUsingDXGI();
    if (capRes == ScreenCapture::CAP_FAILED) {
      Sleep(1);
      continue;
    }

    ScanPt pts[9];
    BuildScanPts(pts, cx, cy, o);

    BYTE px[9][3] = {};
    bool valid[9] = {};
    bool frameVetoed = false;
    for (int i = 0; i < 9; i++) {
      valid[i] = snap.GetPx(pts[i].x, pts[i].y, px[i][0], px[i][1], px[i][2]);
      if (!valid[i])
        continue;
      for (const auto &tc : localAnti) {
        if (abs((int)px[i][0] - (int)tc.r) <= tc.tol &&
            abs((int)px[i][1] - (int)tc.g) <= tc.tol &&
            abs((int)px[i][2] - (int)tc.b) <= tc.tol) {
          frameVetoed = true;
          break;
        }
      }
      if (frameVetoed)
        break;
    }
    if (frameVetoed)
      continue;

    int minPx = g_minPx.load();
    if (minPx < 1)
      minPx = 1;
    if (minPx > 9)
      minPx = 9;
    int matchCount = 0;
    for (int i = 0; i < 9; i++) {
      if (!valid[i])
        continue;
      BYTE pr = px[i][0], pg = px[i][1], pb = px[i][2];
      for (const auto &tc : localColors) {
        if (abs((int)pr - (int)tc.r) <= tc.tol &&
            abs((int)pg - (int)tc.g) <= tc.tol &&
            abs((int)pb - (int)tc.b) <= tc.tol) {
          matchCount++;
          break;
        }
      }
      if (matchCount >= minPx) {
        MClick();
        PreciseSleep(g_dly.load(), true);
        break;
      }
    }
  }

  if (awake) {
    timeEndPeriod(1);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
  }
  g_isActiveScanning = false;
  snap.Shutdown();
}

static void AutoRun() {
  int scx = GetSystemMetrics(SM_CXSCREEN) / 2;
  int scy = GetSystemMetrics(SM_CYSCREEN) / 2;

  ScreenCapture snap;
  snap.Init(g_off.load());
  g_usingDXGI = snap.IsUsingDXGI();

  std::vector<TColor> localAnti;
  uint64_t localVer = UINT64_MAX;

  struct {
    BYTE r, g, b;
  } refPx[9] = {};
  bool hasRef = false;
  bool awake = false;
  int lastCx = 0, lastCy = 0, lastOff = -1;

  while (g_run.load()) {
    bool keyDown = (GetAsyncKeyState(g_triggerKey.load()) & 0x8000) != 0;
    if (!keyDown) {
      hasRef = false;
      if (awake) {
        awake = false;
        g_isActiveScanning = false;
        snap.OnSleep();
        timeEndPeriod(1);
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
        if (g_wnd)
          PostMessageA(g_wnd, WM_APP_STATUS, 0, 0);
      }
      Sleep(10);
      continue;
    }

    if (!awake) {
      awake = true;
      g_isActiveScanning = true;
      timeBeginPeriod(1);
      SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
      if (g_wnd)
        PostMessageA(g_wnd, WM_APP_STATUS, 0, 0);
    }

    uint64_t ver = g_colorVer.load();
    if (ver != localVer) {
      std::lock_guard<std::mutex> lk(g_colorMtx);
      localAnti = g_antiColors;
      localVer = ver;
    }

    int o = g_off.load();
    if (o < 1)
      o = 1;
    if (hasRef && o != lastOff)
      hasRef = false;
    lastOff = o;

    int cx = scx, cy = scy;
    if (g_mouseFollow.load()) {
      POINT mp;
      GetCursorPos(&mp);
      cx = mp.x;
      cy = mp.y;
      if (hasRef && (abs(cx - lastCx) > 1 || abs(cy - lastCy) > 1))
        hasRef = false;
      lastCx = cx;
      lastCy = cy;
    }

    auto capRes = snap.Capture(cx, cy, o, 4);
    g_usingDXGI = snap.IsUsingDXGI();
    if (capRes == ScreenCapture::CAP_FAILED) {
      Sleep(1);
      continue;
    }

    if (hasRef && capRes == ScreenCapture::CAP_UNCHANGED)
      continue;

    ScanPt pts[9];
    BuildScanPts(pts, cx, cy, o);

    BYTE cur[9][3] = {};
    bool valid[9] = {};
    for (int i = 0; i < 9; i++)
      valid[i] =
          snap.GetPx(pts[i].x, pts[i].y, cur[i][0], cur[i][1], cur[i][2]);

    if (!hasRef) {
      for (int i = 0; i < 9; i++) {
        refPx[i].r = cur[i][0];
        refPx[i].g = cur[i][1];
        refPx[i].b = cur[i][2];
      }
      hasRef = true;
    } else {

      bool frameVetoed = false;
      for (int i = 0; i < 9; i++) {
        if (!valid[i])
          continue;
        BYTE cr = cur[i][0], cg = cur[i][1], cb = cur[i][2];
        for (const auto &tc : localAnti) {
          if (abs((int)cr - (int)tc.r) <= tc.tol &&
              abs((int)cg - (int)tc.g) <= tc.tol &&
              abs((int)cb - (int)tc.b) <= tc.tol) {
            frameVetoed = true;
            break;
          }
        }
        if (frameVetoed)
          break;
      }
      if (frameVetoed)
        continue;

      int thr = g_autoThr.load();
      int minPx = g_minPx.load();
      if (minPx < 1)
        minPx = 1;
      if (minPx > 9)
        minPx = 9;
      int changedCount = 0;
      for (int i = 0; i < 9; i++) {
        if (!valid[i])
          continue;
        BYTE cr = cur[i][0], cg = cur[i][1], cb = cur[i][2];
        if (abs((int)cr - (int)refPx[i].r) > thr ||
            abs((int)cg - (int)refPx[i].g) > thr ||
            abs((int)cb - (int)refPx[i].b) > thr) {
          changedCount++;
          if (changedCount >= minPx) {
            MClick();
            PreciseSleep(g_dly.load(), true);
            snap.Capture(cx, cy, o, 0);
            for (int j = 0; j < 9; j++)
              snap.GetPx(pts[j].x, pts[j].y, refPx[j].r, refPx[j].g,
                         refPx[j].b);
            break;
          }
        }
      }
    }
  }

  if (awake) {
    timeEndPeriod(1);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
  }
  g_isActiveScanning = false;
  snap.Shutdown();
}

static LRESULT CALLBACK PickProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == WM_PAINT) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(h, &ps);
    RECT rc;
    GetClientRect(h, &rc);
    HBRUSH bg = CreateSolidBrush(RGB(20, 20, 28));
    FillRect(dc, &rc, bg);
    DeleteObject(bg);

    HPEN bp = CreatePen(PS_SOLID, 2, RGB(70, 70, 85));
    HGDIOBJ oldPen = SelectObject(dc, bp);
    HGDIOBJ oldBr = SelectObject(dc, GetStockObject(NULL_BRUSH));
    RoundRect(dc, 0, 0, rc.right, rc.bottom, 10, 10);
    SelectObject(dc, oldPen);
    DeleteObject(bp);

    RECT sw = {8, 8, 52, 52};
    HBRUSH cb = CreateSolidBrush(RGB(g_pR, g_pG, g_pB));
    FillRect(dc, &sw, cb);
    DeleteObject(cb);

    HPEN sp = CreatePen(PS_SOLID, 1, RGB(90, 90, 105));
    oldPen = SelectObject(dc, sp);
    Rectangle(dc, 8, 8, 52, 52);
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBr);
    DeleteObject(sp);

    HFONT oldFn = (HFONT)SelectObject(dc, g_pickFn);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(230, 230, 240));
    RECT tr = {60, 10, 220, 32};
    DrawTextA(dc, g_pH, -1, &tr, DT_LEFT | DT_SINGLELINE);

    SelectObject(dc, g_pickFnS);
    SetTextColor(dc, RGB(130, 130, 155));
    char buf[48];
    sprintf_s(buf, "R:%d  G:%d  B:%d", g_pR, g_pG, g_pB);
    RECT tr2 = {60, 34, 220, 52};
    DrawTextA(dc, buf, -1, &tr2, DT_LEFT | DT_SINGLELINE);

    SelectObject(dc, g_pickFnH);
    SetTextColor(dc, RGB(140, 150, 175));
    RECT hr = {8, 56, 240, 72};
    DrawTextA(dc, "SPACE: Fill  |  ENTER: Add  |  ESC: Close", -1, &hr,
              DT_LEFT | DT_SINGLELINE);

    SelectObject(dc, oldFn);
    EndPaint(h, &ps);
    return 0;
  }
  if (m == WM_ERASEBKGND)
    return 1;
  return DefWindowProcA(h, m, w, l);
}

static void PickerMode() {
  HINSTANCE hi = GetModuleHandle(NULL);
  g_pickFn = CreateFontA(18, 0, 0, 0, FW_BOLD, 0, 0, 0, 0, 0, 0,
                         CLEARTYPE_QUALITY, 0, "Consolas");
  g_pickFnS = CreateFontA(12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, CLEARTYPE_QUALITY,
                          0, "Consolas");
  g_pickFnH = CreateFontA(11, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, CLEARTYPE_QUALITY,
                          0, "Segoe UI");

  WNDCLASSA wc = {};
  wc.lpfnWndProc = PickProc;
  wc.hInstance = hi;
  wc.lpszClassName = "PTPick";
  wc.hCursor = LoadCursor(NULL, IDC_CROSS);
  RegisterClassA(&wc);
  HWND pw = CreateWindowExA(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                            "PTPick", NULL, WS_POPUP | WS_VISIBLE, 100, 100,
                            248, 76, NULL, NULL, hi, NULL);
  HDC sdc = GetDC(NULL);
  bool fillDown = false, addDown = false;
  int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
  int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
  int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
  int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
  EnableWindow(g_wnd, FALSE);
  while (true) {
    if (GetAsyncKeyState(VK_ESCAPE) & 0x8000)
      break;
    MSG msg;
    while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
      TranslateMessage(&msg);
      DispatchMessageA(&msg);
    }
    POINT pt;
    GetCursorPos(&pt);
    COLORREF c = GetPixel(sdc, pt.x, pt.y);
    g_pR = GetRValue(c);
    g_pG = GetGValue(c);
    g_pB = GetBValue(c);
    sprintf_s(g_pH, "#%02X%02X%02X", g_pR, g_pG, g_pB);
    int wx = pt.x + 20, wy = pt.y + 20;
    if (wx + 248 > vx + vw)
      wx = pt.x - 258;
    if (wy + 76 > vy + vh)
      wy = pt.y - 86;
    if (wx < vx)
      wx = vx;
    if (wy < vy)
      wy = vy;
    SetWindowPos(pw, HWND_TOPMOST, wx, wy, 0, 0, SWP_NOACTIVATE | SWP_NOSIZE);
    InvalidateRect(pw, NULL, FALSE);
    UpdateWindow(pw);

    bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
    bool ck = (GetAsyncKeyState('C') & 0x8000) != 0;
    bool spc = (GetAsyncKeyState(VK_SPACE) & 0x8000) != 0;
    bool ent = (GetAsyncKeyState(VK_RETURN) & 0x8000) != 0;

    if (spc || (ctrl && ck)) {
      if (!fillDown) {
        ToClip(g_pH);
        SetWindowTextA(g_hexE, g_pH);
        g_hexPrevR = g_pR;
        g_hexPrevG = g_pG;
        g_hexPrevB = g_pB;
        g_hexPrevValid = true;
        Beep(1200, 50);
        fillDown = true;
      }
    } else {
      fillDown = false;
    }

    if (ent) {
      if (!addDown) {
        ToClip(g_pH);
        SetWindowTextA(g_hexE, g_pH);
        g_hexPrevR = g_pR;
        g_hexPrevG = g_pG;
        g_hexPrevB = g_pB;
        g_hexPrevValid = true;
        char tb[8] = {};
        GetWindowTextA(g_tolE, tb, sizeof(tb));
        int t = atoi(tb);
        if (t < 0)
          t = 0;
        if (t > 255)
          t = 255;
        TColor tc;
        strcpy_s(tc.hex, g_pH);
        tc.r = g_pR;
        tc.g = g_pG;
        tc.b = g_pB;
        tc.tol = t;
        {
          std::lock_guard<std::mutex> lk(g_colorMtx);
          auto &list = g_isAntiTab ? g_antiColors : g_colors;
          list.push_back(tc);
          g_colorVer.fetch_add(1);
        }
        SyncList();
        SaveSettings();
        Beep(1600, 60);
        addDown = true;
      }
    } else {
      addDown = false;
    }
    Sleep(16);
  }
  ReleaseDC(NULL, sdc);
  DestroyWindow(pw);
  UnregisterClassA("PTPick", hi);
  DeleteObject(g_pickFn);
  DeleteObject(g_pickFnS);
  DeleteObject(g_pickFnH);
  g_pickFn = g_pickFnS = g_pickFnH = NULL;
  EnableWindow(g_wnd, TRUE);
  SetForegroundWindow(g_wnd);
  InvalidateRect(g_wnd, NULL, FALSE);
}

static LRESULT CALLBACK TimerProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == WM_PAINT) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(h, &ps);
    RECT rc;
    GetClientRect(h, &rc);
    HBRUSH bg = CreateSolidBrush(RGB(0, 0, 0));
    FillRect(dc, &rc, bg);
    DeleteObject(bg);
    int msLeft = g_bombTime.load();
    if (msLeft > 0) {
      char buf[32];
      int sec = msLeft / 1000;
      int ms = (msLeft % 1000) / 10;
      sprintf_s(buf, "%02d:%02d", sec, ms);
      HFONT of = (HFONT)SelectObject(dc, g_timerFont);
      SetBkMode(dc, TRANSPARENT);
      if (sec > 10)
        SetTextColor(dc, RGB(220, 220, 220));
      else if (sec > 5)
        SetTextColor(dc, RGB(255, 150, 50));
      else
        SetTextColor(dc, RGB(255, 50, 50));
      DrawTextA(dc, buf, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
      SelectObject(dc, of);
    }
    EndPaint(h, &ps);
    return 0;
  }
  return DefWindowProcA(h, m, w, l);
}

static void TimerThread() {
  HINSTANCE hi = GetModuleHandle(NULL);
  g_timerFont = CreateFontA(48, 0, 0, 0, FW_BOLD, 0, 0, 0, 0, 0, 0,
                            CLEARTYPE_QUALITY, 0, "Consolas");
  WNDCLASSA wc = {};
  wc.lpfnWndProc = TimerProc;
  wc.hInstance = hi;
  wc.lpszClassName = "PTTimer";
  wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
  RegisterClassA(&wc);
  int scrw = GetSystemMetrics(SM_CXSCREEN);
  g_timerWnd = CreateWindowExA(
      WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED,
      "PTTimer", NULL, WS_POPUP, scrw - 220, 40, 180, 80, NULL, NULL, hi, NULL);

  SetLayeredWindowAttributes(g_timerWnd, RGB(0, 0, 0), 0, LWA_COLORKEY);

  ULONGLONG holdStart = 0;
  ULONGLONG bombEnd = 0;
  bool counting = false;

  while (g_timerRun) {
    MSG msg;
    while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
      TranslateMessage(&msg);
      DispatchMessageA(&msg);
    }

    if (!counting) {
      if (GetAsyncKeyState('E') & 0x8000) {
        if (holdStart == 0)
          holdStart = GetTickCount64();
        else if (GetTickCount64() - holdStart >= 3000) {
          bombEnd = GetTickCount64() + 40000;
          g_bombTime = 40000;
          counting = true;
          holdStart = 0;
          ShowWindow(g_timerWnd, SW_SHOWNA);
        }
      } else {
        holdStart = 0;
      }
      Sleep(15);
    } else {
      ULONGLONG now = GetTickCount64();
      if (now >= bombEnd) {
        g_bombTime = 0;
        counting = false;
        ShowWindow(g_timerWnd, SW_HIDE);
      } else {
        g_bombTime = (int)(bombEnd - now);
        InvalidateRect(g_timerWnd, NULL, FALSE);
      }
      Sleep(15);
    }
  }
  DestroyWindow(g_timerWnd);
  g_timerWnd = NULL;
  UnregisterClassA("PTTimer", hi);
  DeleteObject(g_timerFont);
  g_timerFont = NULL;
}

static LRESULT CALLBACK FOVWndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == WM_PAINT) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(h, &ps);
    RECT rc;
    GetClientRect(h, &rc);
    HBRUSH black = CreateSolidBrush(RGB(0, 0, 0));
    FillRect(dc, &rc, black);
    DeleteObject(black);

    int o = g_off.load();
    int cx = rc.right / 2;
    int cy = rc.bottom / 2;
    HPEN p = CreatePen(PS_SOLID, 1, C_ACCENT);
    HGDIOBJ oldPen = SelectObject(dc, p);
    HGDIOBJ oldBr = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Rectangle(dc, cx - o - 1, cy - o - 1, cx + o + 2, cy + o + 2);
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBr);
    DeleteObject(p);
    EndPaint(h, &ps);
    return 0;
  }
  return DefWindowProcA(h, m, w, l);
}

static void UpdateOverlay() {
  int needed = (g_off.load() + 8) * 2;
  if (needed < 200)
    needed = 200;
  g_fovSize = needed;

  if (g_showOverlay) {
    if (!g_fovWnd) {
      WNDCLASSEXA wc = {sizeof(wc)};
      wc.lpfnWndProc = FOVWndProc;
      wc.hInstance = GetModuleHandle(NULL);
      wc.lpszClassName = "PixelGunFOV";
      RegisterClassExA(&wc);

      int cx = GetSystemMetrics(SM_CXSCREEN) / 2;
      int cy = GetSystemMetrics(SM_CYSCREEN) / 2;
      g_fovWnd = CreateWindowExA(
          WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
          "PixelGunFOV", "", WS_POPUP, cx - g_fovSize / 2, cy - g_fovSize / 2,
          g_fovSize, g_fovSize, NULL, NULL, GetModuleHandle(NULL), NULL);
      SetLayeredWindowAttributes(g_fovWnd, RGB(0, 0, 0), 0, LWA_COLORKEY);
    }
    ShowWindow(g_fovWnd, SW_SHOWNOACTIVATE);
    InvalidateRect(g_fovWnd, NULL, FALSE);

    if (g_wnd)
      SetTimer(g_wnd, 1, 16, NULL);
  } else {
    if (g_fovWnd) {
      ShowWindow(g_fovWnd, SW_HIDE);
    }
    if (g_wnd)
      KillTimer(g_wnd, 1);
  }
}

static void KeyListenerThread() {

  Sleep(200);

  while (g_isListening.load()) {

    if (GetAsyncKeyState(VK_ESCAPE) & 0x8000) {
      g_isListening = false;
      if (g_keyC)
        InvalidateRect(g_keyC, NULL, FALSE);
      break;
    }

    bool keyFound = false;
    for (int i = 1; i <= 254; i++) {
      if (i == VK_LBUTTON || i == VK_RBUTTON || i == VK_ESCAPE ||
          i == VK_LWIN || i == VK_RWIN)
        continue;

      if (GetAsyncKeyState(i) & 0x8000) {
        g_triggerKey = i;
        keyFound = true;
        break;
      }
    }

    if (keyFound) {
      g_isListening = false;
      SaveSettings();
      if (g_keyC)
        InvalidateRect(g_keyC, NULL, FALSE);
      if (g_wnd)
        PostMessageA(g_wnd, WM_APP_STATUS, 0, 0);
      break;
    }
    Sleep(10);
  }
}

static LRESULT CALLBACK EditSub(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == WM_KEYDOWN && (w == 'A' || w == 'a')) {
    if (GetKeyState(VK_CONTROL) & 0x8000) {
      SendMessageA(h, EM_SETSEL, 0, -1);
      return 0;
    }
  }
  if (m == WM_CHAR && w == 1)
    return 0;

  return CallWindowProcA(g_origEdit, h, m, w, l);
}

static void DrawRoundBox(HDC dc, int x, int y, int w, int h, int r,
                         COLORREF fill, COLORREF border) {
  HBRUSH br = CreateSolidBrush(fill);
  HPEN pn = CreatePen(PS_SOLID, 1, border);
  HGDIOBJ oldBr = SelectObject(dc, br);
  HGDIOBJ oldPn = SelectObject(dc, pn);
  RoundRect(dc, x, y, x + w, y + h, r, r);
  SelectObject(dc, oldBr);
  SelectObject(dc, oldPn);
  DeleteObject(br);
  DeleteObject(pn);
}

static LRESULT CALLBACK BtnSub(HWND h, UINT m, WPARAM w, LPARAM l) {

  if (m == WM_ERASEBKGND) {
    HDC dc = (HDC)w;
    RECT rc;
    GetClientRect(h, &rc);
    int id = GetDlgCtrlID(h);
    bool isFooter = (id == ID_START || id == ID_AUTO);
    FillRect(dc, &rc, isFooter ? g_brBg : g_brCard);
    return 1;
  }
  if (m == WM_MOUSEMOVE && g_hov != h) {
    g_hov = h;
    InvalidateRect(h, NULL, FALSE);
    TRACKMOUSEEVENT t = {sizeof(t), TME_LEAVE, h, 0};
    TrackMouseEvent(&t);
  }
  if (m == WM_MOUSELEAVE && g_hov == h) {
    g_hov = NULL;
    InvalidateRect(h, NULL, FALSE);
  }
  return CallWindowProcA(g_origBtn, h, m, w, l);
}

static LRESULT CALLBACK WProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  switch (m) {
  case WM_CREATE: {
    LoadSettings();
    g_fn = CreateFontA(14, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                       CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, "Segoe UI");
    g_fnB = CreateFontA(15, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET,
                        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS,
                        "Segoe UI");
    g_fnM = CreateFontA(15, 0, 0, 0, FW_MEDIUM, 0, 0, 0, DEFAULT_CHARSET,
                        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                        CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, "Consolas");
    g_fnTitle = CreateFontA(20, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET,
                            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS,
                            "Segoe UI");
    g_fnSec = CreateFontA(12, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET,
                          OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                          CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS,
                          "Segoe UI");
    g_fnSm = CreateFontA(12, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                         OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                         CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS,
                         "Segoe UI");

    g_brBg = CreateSolidBrush(C_BG);
    g_brCard = CreateSolidBrush(C_CARD);
    g_brIn = CreateSolidBrush(C_INPUT);
    g_brPn = CreateSolidBrush(C_PANEL);
    HINSTANCE hi = (HINSTANCE)GetWindowLongPtr(h, GWLP_HINSTANCE);

    HWND bTabC = CreateWindowExA(0, "BUTTON", "",
                                 WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 102, 74,
                                 98, 24, h, (HMENU)(INT_PTR)ID_TAB_COLORS, hi,
                                 NULL);
    HWND bTabA = CreateWindowExA(0, "BUTTON", "",
                                 WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 206, 74,
                                 98, 24, h, (HMENU)(INT_PTR)ID_TAB_ANTI, hi,
                                 NULL);
    HWND bClr = CreateWindowExA(0, "BUTTON", "",
                                WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 374, 74,
                                56, 24, h, (HMENU)(INT_PTR)ID_CLEAR, hi, NULL);

    g_gameC = CreateWindowExA(0, "BUTTON", "",
                              WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 30, 106,
                              122, 24, h, (HMENU)(INT_PTR)ID_GAME, hi, NULL);
    HWND bT = CreateWindowExA(0, "BUTTON", "",
                              WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 158, 106,
                              86, 24, h, (HMENU)(INT_PTR)ID_LOAD_T, hi, NULL);
    HWND bCT = CreateWindowExA(0, "BUTTON", "",
                               WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 250, 106,
                               86, 24, h, (HMENU)(INT_PTR)ID_LOAD_CT, hi, NULL);
    HWND bVP = CreateWindowExA(0, "BUTTON", "",
                               WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 158, 106,
                               58, 24, h, (HMENU)(INT_PTR)ID_VAL_PURP, hi,
                               NULL);
    HWND bVY = CreateWindowExA(0, "BUTTON", "",
                               WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 220, 106,
                               58, 24, h, (HMENU)(INT_PTR)ID_VAL_YEL, hi, NULL);
    HWND bVR = CreateWindowExA(0, "BUTTON", "",
                               WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 282, 106,
                               54, 24, h, (HMENU)(INT_PTR)ID_VAL_RED, hi, NULL);
    HWND bImg = CreateWindowExA(0, "BUTTON", "",
                                WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 344, 106,
                                86, 24, h, (HMENU)(INT_PTR)ID_LOAD_IMG, hi,
                                NULL);

    g_list = CreateWindowExA(
        0, "LISTBOX", "",
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_OWNERDRAWFIXED |
            LBS_NOINTEGRALHEIGHT | LBS_NOTIFY,
        32, 140, 396, 84, h, (HMENU)(INT_PTR)ID_LIST, hi, NULL);
    SendMessageA(g_list, LB_SETITEMHEIGHT, 0, 28);

    g_hexE = CreateWindowExA(0, "EDIT", "#FF0000",
                             WS_CHILD | WS_VISIBLE | ES_LEFT | ES_AUTOHSCROLL,
                             64, 240, 100, 17, h, (HMENU)(INT_PTR)ID_HEX, hi,
                             NULL);
    g_tolE = CreateWindowExA(0, "EDIT", "20",
                             WS_CHILD | WS_VISIBLE | ES_LEFT | ES_NUMBER, 214,
                             240, 44, 17, h, (HMENU)(INT_PTR)ID_TOL, hi, NULL);

    HWND bPk = CreateWindowExA(0, "BUTTON", "",
                               WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 274, 236,
                               156, 24, h, (HMENU)(INT_PTR)ID_PICK, hi, NULL);
    HWND bAdd = CreateWindowExA(0, "BUTTON", "",
                                WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 30, 268,
                                128, 26, h, (HMENU)(INT_PTR)ID_ADD, hi, NULL);
    HWND bUpd = CreateWindowExA(0, "BUTTON", "",
                                WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 166, 268,
                                128, 26, h, (HMENU)(INT_PTR)ID_UPDATE, hi,
                                NULL);
    HWND bDel = CreateWindowExA(0, "BUTTON", "",
                                WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 302, 268,
                                128, 26, h, (HMENU)(INT_PTR)ID_DEL, hi, NULL);

    g_resetB = CreateWindowExA(0, "BUTTON", "",
                               WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 368, 328,
                               62, 22, h, (HMENU)(INT_PTR)ID_RESET, hi, NULL);

    char buf[16];
    sprintf_s(buf, "%d", g_off.load());
    g_offE = CreateWindowExA(0, "EDIT", buf,
                             WS_CHILD | WS_VISIBLE | ES_LEFT | ES_NUMBER, 152,
                             365, 60, 17, h, (HMENU)(INT_PTR)ID_OFF, hi, NULL);

    sprintf_s(buf, "%d", g_dly.load());
    g_dlyE = CreateWindowExA(0, "EDIT", buf,
                             WS_CHILD | WS_VISIBLE | ES_LEFT | ES_NUMBER, 364,
                             365, 60, 17, h, (HMENU)(INT_PTR)ID_DLY, hi, NULL);

    sprintf_s(buf, "%d", g_minPx.load());
    g_minPxE = CreateWindowExA(0, "EDIT", buf,
                               WS_CHILD | WS_VISIBLE | ES_LEFT | ES_NUMBER, 152,
                               405, 60, 17, h, (HMENU)(INT_PTR)ID_MINPX, hi,
                               NULL);

    sprintf_s(buf, "%d", g_autoThr.load());
    g_autoThrE = CreateWindowExA(
        0, "EDIT", buf, WS_CHILD | WS_VISIBLE | ES_LEFT | ES_NUMBER, 364, 405,
        60, 17, h, (HMENU)(INT_PTR)ID_AUTO_THR, hi, NULL);

    g_keyC = CreateWindowExA(0, "BUTTON", "",
                             WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 146, 440,
                             100, 26, h, (HMENU)(INT_PTR)ID_KEY, hi, NULL);

    g_timerB = CreateWindowExA(0, "BUTTON", "",
                               WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 30, 524,
                               128, 28, h, (HMENU)(INT_PTR)ID_TIMER, hi, NULL);
    g_overlayB = CreateWindowExA(0, "BUTTON", "",
                                 WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 166, 524,
                                 128, 28, h, (HMENU)(INT_PTR)ID_OVERLAY, hi,
                                 NULL);
    g_mfollowB = CreateWindowExA(0, "BUTTON", "",
                                 WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 302, 524,
                                 128, 28, h, (HMENU)(INT_PTR)ID_MFOLLOW, hi,
                                 NULL);

    g_startB = CreateWindowExA(0, "BUTTON", "",
                               WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 16, 574,
                               208, 44, h, (HMENU)(INT_PTR)ID_START, hi, NULL);
    g_autoB = CreateWindowExA(0, "BUTTON", "",
                              WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 236, 574,
                              208, 44, h, (HMENU)(INT_PTR)ID_AUTO, hi, NULL);

    HWND btns[] = {bT,         bCT,        bVP,      bVY,     bVR,
                   bImg,       bClr,       bAdd,     bUpd,    bDel,
                   bPk,        g_startB,   g_autoB,  g_timerB, g_overlayB,
                   g_mfollowB, g_resetB,   g_keyC,   bTabC,   bTabA,
                   g_gameC};
    for (auto b : btns) {
      SendMessageA(b, WM_SETFONT, (WPARAM)g_fn, TRUE);
      g_origBtn = (WNDPROC)SetWindowLongPtrA(b, GWLP_WNDPROC, (LONG_PTR)BtnSub);
    }
    HWND edits[] = {g_hexE, g_tolE, g_offE, g_dlyE, g_minPxE, g_autoThrE};
    for (auto e : edits) {
      SendMessageA(e, WM_SETFONT, (WPARAM)g_fnM, TRUE);
      g_origEdit =
          (WNDPROC)SetWindowLongPtrA(e, GWLP_WNDPROC, (LONG_PTR)EditSub);
    }

    SyncList();

    BOOL dk = TRUE;
    DwmSetWindowAttribute(h, 20, &dk, sizeof(dk));
    COLORREF capClr = C_HEADER;
    COLORREF txtClr = C_TEXT;
    DwmSetWindowAttribute(h, 35, &capClr, sizeof(capClr));
    DwmSetWindowAttribute(h, 36, &txtClr, sizeof(txtClr));

    UpdateOverlay();
    ShowWindow(bT, g_isCS2 ? SW_SHOW : SW_HIDE);
    ShowWindow(bCT, g_isCS2 ? SW_SHOW : SW_HIDE);
    ShowWindow(bVP, g_isCS2 ? SW_HIDE : SW_SHOW);
    ShowWindow(bVY, g_isCS2 ? SW_HIDE : SW_SHOW);
    ShowWindow(bVR, g_isCS2 ? SW_HIDE : SW_SHOW);
    return 0;
  }

  case WM_APP_STATUS: {

    RECT topRc = {230, 0, 460, 52};
    RECT botRc = {0, 620, 460, 658};
    InvalidateRect(h, &topRc, FALSE);
    InvalidateRect(h, &botRc, FALSE);
    return 0;
  }

  case WM_ERASEBKGND:
    return 1;

  case WM_TIMER: {
    if (w == 1 && g_fovWnd && g_showOverlay) {
      int needed = (g_off.load() + 8) * 2;
      if (needed < 200)
        needed = 200;
      g_fovSize = needed;
      int cx, cy;
      if (g_mouseFollow.load()) {
        POINT mp;
        GetCursorPos(&mp);
        cx = mp.x;
        cy = mp.y;
      } else {
        cx = GetSystemMetrics(SM_CXSCREEN) / 2;
        cy = GetSystemMetrics(SM_CYSCREEN) / 2;
      }
      SetWindowPos(g_fovWnd, HWND_TOPMOST, cx - g_fovSize / 2,
                   cy - g_fovSize / 2, g_fovSize, g_fovSize, SWP_NOACTIVATE);
      InvalidateRect(g_fovWnd, NULL, FALSE);
    }
    return 0;
  }

  case WM_PAINT: {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(h, &ps);
    RECT rc;
    GetClientRect(h, &rc);

    HDC dc = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
    HGDIOBJ oldBmp = SelectObject(dc, bmp);

    FillRect(dc, &rc, g_brBg);
    SetBkMode(dc, TRANSPARENT);

    RECT hdrRc = {0, 0, rc.right, 52};
    HBRUSH hdrBr = CreateSolidBrush(C_HEADER);
    FillRect(dc, &hdrRc, hdrBr);
    DeleteObject(hdrBr);

    HPEN hSep = CreatePen(PS_SOLID, 1, C_BORDER);
    HGDIOBJ oldPen = SelectObject(dc, hSep);
    MoveToEx(dc, 0, 51, NULL);
    LineTo(dc, rc.right, 51);
    SelectObject(dc, oldPen);
    DeleteObject(hSep);

    DrawRoundBox(dc, 16, 14, 4, 24, 3, C_ACCENT, C_ACCENT);
    HFONT oldFn = (HFONT)SelectObject(dc, g_fnTitle);
    SetTextColor(dc, C_TEXT);
    RECT tR = {28, 12, 132, 38};
    DrawTextA(dc, "PIXELGUN", -1, &tR, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    DrawRoundBox(dc, 126, 17, 46, 18, 9, C_BTN, C_BORDER);
    SelectObject(dc, g_fnSm);
    SetTextColor(dc, C_ACCENT);
    RECT vR = {126, 17, 172, 35};
    DrawTextA(dc, APP_VER_SHORT, -1, &vR, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    char stBuf[64];
    char keyNm[24];
    KeyToName(g_triggerKey.load(), keyNm, sizeof(keyNm));
    COLORREF stClr = C_DIM;
    COLORREF stBg = C_BTN;
    if (!g_run.load()) {
      strcpy_s(stBuf, "IDLE");
      stClr = C_DIM;
      stBg = C_BTN;
    } else if (!g_isActiveScanning.load()) {
      sprintf_s(stBuf, "SLEEPING (%s)", keyNm);
      stClr = C_ORANGE;
      stBg = RGB(42, 30, 12);
    } else {
      const char *eng = g_usingDXGI.load() ? "DXGI" : "GDI";
      sprintf_s(stBuf, "ACTIVE  [%s]", eng);
      stClr = C_GREEN;
      stBg = RGB(12, 40, 30);
    }
    DrawRoundBox(dc, 276, 13, 168, 26, 13, stBg, stClr);
    HBRUSH dotBr = CreateSolidBrush(stClr);
    HGDIOBJ oldBr = SelectObject(dc, dotBr);
    oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
    Ellipse(dc, 288, 22, 296, 30);
    SelectObject(dc, oldBr);
    SelectObject(dc, oldPen);
    DeleteObject(dotBr);

    SelectObject(dc, g_fnSec);
    SetTextColor(dc, stClr);
    RECT sR = {302, 13, 438, 39};
    DrawTextA(dc, stBuf, -1, &sR, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    DrawRoundBox(dc, 16, 64, 428, 240, 10, C_CARD, C_BORDER);
    SelectObject(dc, g_fnSec);
    SetTextColor(dc, C_DIM);
    TextOutA(dc, 30, 80, "PALETTE", 7);

    DrawRoundBox(dc, 30, 138, 400, 88, 6, C_PANEL, C_BORDER);

    DrawRoundBox(dc, 30, 236, 24, 24, 5,
                 g_hexPrevValid ? RGB(g_hexPrevR, g_hexPrevG, g_hexPrevB)
                                : C_INPUT,
                 g_hexPrevValid ? C_BORDER : C_RED);

    DrawRoundBox(dc, 58, 236, 112, 24, 5, C_INPUT, C_BORDER);
    DrawRoundBox(dc, 208, 236, 56, 24, 5, C_INPUT, C_BORDER);

    SelectObject(dc, g_fn);
    SetTextColor(dc, C_DIM);
    TextOutA(dc, 180, 240, "Tol:", 4);

    DrawRoundBox(dc, 16, 318, 428, 166, 10, C_CARD, C_BORDER);
    SelectObject(dc, g_fnSec);
    SetTextColor(dc, C_DIM);
    TextOutA(dc, 30, 332, "TRIGGER SETTINGS", 16);

    SelectObject(dc, g_fn);
    SetTextColor(dc, C_TEXT);
    TextOutA(dc, 30, 364, "Offset (px)", 11);
    TextOutA(dc, 242, 364, "Delay (ms)", 10);
    TextOutA(dc, 30, 404, "Min Pixels", 10);
    TextOutA(dc, 242, 404, "Auto Sens", 9);
    TextOutA(dc, 30, 444, "Trigger Key", 11);

    DrawRoundBox(dc, 146, 360, 72, 26, 5, C_INPUT, C_BORDER);
    DrawRoundBox(dc, 358, 360, 72, 26, 5, C_INPUT, C_BORDER);
    DrawRoundBox(dc, 146, 400, 72, 26, 5, C_INPUT, C_BORDER);
    DrawRoundBox(dc, 358, 400, 72, 26, 5, C_INPUT, C_BORDER);

    SelectObject(dc, g_fnSm);
    SetTextColor(dc, C_SUBTLE);
    RECT qInfo = {256, 440, 430, 466};
    DrawTextA(dc, "1-9 px quorum  |  Block = Veto", -1, &qInfo,
              DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

    DrawRoundBox(dc, 16, 496, 428, 66, 10, C_CARD, C_BORDER);
    SelectObject(dc, g_fnSec);
    SetTextColor(dc, C_DIM);
    TextOutA(dc, 30, 506, "UTILITIES", 9);

    SelectObject(dc, g_fnSm);
    SetTextColor(dc, C_SUBTLE);
    char hintBuf[96];
    sprintf_s(hintBuf, "Hold %s to scan  |  Auto-sleep when idle (~0%% CPU)",
              keyNm);
    RECT hintR = {16, 626, rc.right - 16, 648};
    DrawTextA(dc, hintBuf, -1, &hintR, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    SelectObject(dc, oldFn);
    BitBlt(hdc, 0, 0, rc.right, rc.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, oldBmp);
    DeleteObject(bmp);
    DeleteDC(dc);
    EndPaint(h, &ps);
    return 0;
  }

  case WM_CTLCOLOREDIT: {
    HDC dc = (HDC)w;
    SetTextColor(dc, C_TEXT);
    SetBkColor(dc, C_INPUT);
    return (LRESULT)g_brIn;
  }
  case WM_CTLCOLORLISTBOX: {
    HDC dc = (HDC)w;
    SetTextColor(dc, C_TEXT);
    SetBkColor(dc, C_PANEL);
    return (LRESULT)g_brPn;
  }
  case WM_CTLCOLORSTATIC: {
    HDC dc = (HDC)w;
    SetTextColor(dc, C_TEXT);
    SetBkColor(dc, C_INPUT);
    return (LRESULT)g_brIn;
  }

  case WM_MEASUREITEM: {
    MEASUREITEMSTRUCT *mi = (MEASUREITEMSTRUCT *)l;
    if (mi->CtlID == ID_LIST)
      mi->itemHeight = 28;
    return TRUE;
  }

  case WM_DRAWITEM: {
    DRAWITEMSTRUCT *di = (DRAWITEMSTRUCT *)l;
    if (di->CtlID == ID_LIST) {
      int idx = (int)di->itemID;
      TColor item = {};
      bool valid = false;
      {
        std::lock_guard<std::mutex> lk(g_colorMtx);
        auto &list = g_isAntiTab ? g_antiColors : g_colors;
        if (idx >= 0 && idx < (int)list.size()) {
          item = list[idx];
          valid = true;
        }
      }
      if (!valid)
        return TRUE;
      bool sel = (di->itemState & ODS_SELECTED) != 0;
      HBRUSH bg = CreateSolidBrush(sel ? C_SEL : C_PANEL);
      FillRect(di->hDC, &di->rcItem, bg);
      DeleteObject(bg);

      DrawRoundBox(di->hDC, di->rcItem.left + 8, di->rcItem.top + 5, 18, 18, 4,
                   RGB(item.r, item.g, item.b), C_BORDER);

      SetBkMode(di->hDC, TRANSPARENT);
      SetTextColor(di->hDC, sel ? C_WHITE : C_TEXT);
      HGDIOBJ oldFn = SelectObject(di->hDC, g_fnM);
      RECT tr = {di->rcItem.left + 36, di->rcItem.top, di->rcItem.left + 130,
                 di->rcItem.bottom};
      DrawTextA(di->hDC, item.hex, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

      char tolTxt[24];
      sprintf_s(tolTxt, "Tol %d", item.tol);
      int bx = di->rcItem.right - 68;
      DrawRoundBox(di->hDC, bx, di->rcItem.top + 5, 58, 18, 9,
                   sel ? RGB(20, 44, 68) : C_BTN, C_BORDER);
      SelectObject(di->hDC, g_fnSm);
      SetTextColor(di->hDC, sel ? C_ACCENT : C_DIM);
      RECT br = {bx, di->rcItem.top + 5, bx + 58, di->rcItem.top + 23};
      DrawTextA(di->hDC, tolTxt, -1, &br, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

      SelectObject(di->hDC, oldFn);
      return TRUE;
    }
    if (di->CtlType == ODT_BUTTON) {
      int id = di->CtlID;
      bool hv = (g_hov == di->hwndItem),
           pr = (di->itemState & ODS_SELECTED) != 0;
      bool isFooter = (id == ID_START || id == ID_AUTO);
      COLORREF bg = C_BTN;
      COLORREF border = C_BORDER;
      COLORREF txtClr = C_TEXT;
      bool hasDot = false;
      COLORREF dotClr = C_DIM;
      char dynLabel[48] = {};
      const char *label = "";

      switch (id) {
      case ID_TAB_COLORS: {
        size_t n = 0;
        {
          std::lock_guard<std::mutex> lk(g_colorMtx);
          n = g_colors.size();
        }
        sprintf_s(dynLabel, "Target (%zu)", n);
        label = dynLabel;
        if (!g_isAntiTab) {
          bg = RGB(18, 44, 62);
          border = C_ACCENT;
          txtClr = C_ACCENT;
        } else {
          bg = hv ? C_BTN_H : C_BTN;
          txtClr = C_DIM;
        }
        break;
      }
      case ID_TAB_ANTI: {
        size_t n = 0;
        {
          std::lock_guard<std::mutex> lk(g_colorMtx);
          n = g_antiColors.size();
        }
        sprintf_s(dynLabel, "Block (%zu)", n);
        label = dynLabel;
        if (g_isAntiTab) {
          bg = RGB(52, 22, 28);
          border = C_RED;
          txtClr = C_RED_H;
        } else {
          bg = hv ? C_BTN_H : C_BTN;
          txtClr = C_DIM;
        }
        break;
      }
      case ID_CLEAR:
        bg = hv ? RGB(68, 24, 28) : RGB(40, 20, 24);
        border = RGB(90, 35, 42);
        txtClr = C_RED_H;
        label = "Clear";
        break;
      case ID_GAME:
        bg = hv ? C_BTN_H : C_BTN;
        border = g_isCS2 ? C_ORANGE : RGB(168, 85, 247);
        txtClr = g_isCS2 ? C_ORANGE_H : RGB(216, 180, 254);
        label = g_isCS2 ? "Preset: CS2" : "Preset: Valorant";
        break;
      case ID_LOAD_T:
        bg = hv ? RGB(64, 44, 16) : RGB(44, 30, 14);
        border = C_ORANGE;
        txtClr = C_ORANGE_H;
        label = "CS2 T";
        break;
      case ID_LOAD_CT:
        bg = hv ? RGB(20, 52, 72) : RGB(16, 38, 54);
        border = C_ACCENT;
        txtClr = C_ACC_H;
        label = "CS2 CT";
        break;
      case ID_VAL_PURP:
        bg = hv ? RGB(72, 28, 86) : RGB(50, 20, 62);
        border = RGB(192, 84, 246);
        txtClr = RGB(233, 179, 255);
        label = "Purple";
        break;
      case ID_VAL_YEL:
        bg = hv ? RGB(70, 62, 16) : RGB(48, 44, 14);
        border = RGB(234, 210, 40);
        txtClr = RGB(254, 240, 138);
        label = "Yellow";
        break;
      case ID_VAL_RED:
        bg = hv ? RGB(76, 24, 28) : RGB(52, 18, 22);
        border = C_RED;
        txtClr = C_RED_H;
        label = "Red";
        break;
      case ID_LOAD_IMG:
        bg = hv ? C_BTN_H : C_BTN;
        txtClr = C_TEXT;
        label = "+ From BMP";
        break;
      case ID_PICK:
        bg = hv ? RGB(22, 56, 78) : RGB(16, 40, 58);
        border = C_ACCENT;
        txtClr = C_ACC_H;
        label = "Eyedropper (Pick)";
        break;
      case ID_ADD:
        bg = hv ? C_ACC_H : C_ACCENT;
        border = bg;
        txtClr = RGB(8, 12, 18);
        label = "+ Add";
        break;
      case ID_UPDATE:
        bg = hv ? C_BTN_H : C_BTN;
        border = hv ? C_ACCENT : C_BORDER;
        txtClr = C_TEXT;
        label = "Update";
        break;
      case ID_DEL:
        bg = hv ? RGB(68, 24, 28) : RGB(42, 20, 24);
        border = RGB(100, 38, 44);
        txtClr = C_RED_H;
        label = "Remove";
        break;
      case ID_RESET:
        bg = hv ? C_BTN_H : C_BTN;
        txtClr = C_DIM;
        label = "Reset";
        break;
      case ID_KEY:
        if (g_isListening.load()) {
          bg = RGB(48, 36, 14);
          border = C_ORANGE;
          txtClr = C_ORANGE_H;
          label = "Press Key...";
        } else {
          bg = hv ? C_BTN_H : C_INPUT;
          border = hv ? C_ACCENT : C_BORDER;
          txtClr = C_ACCENT;
          KeyToName(g_triggerKey.load(), dynLabel, sizeof(dynLabel));
          label = dynLabel;
        }
        break;
      case ID_TIMER:
        hasDot = true;
        label = "C4 Timer";
        if (g_timerEnabled) {
          bg = hv ? RGB(18, 56, 42) : RGB(14, 44, 34);
          border = C_GREEN;
          txtClr = C_GREEN_H;
          dotClr = C_GREEN;
        } else {
          bg = hv ? C_BTN_H : C_BTN;
          txtClr = C_DIM;
          dotClr = C_SUBTLE;
        }
        break;
      case ID_OVERLAY:
        hasDot = true;
        label = "FOV Box";
        if (g_showOverlay) {
          bg = hv ? RGB(18, 56, 42) : RGB(14, 44, 34);
          border = C_GREEN;
          txtClr = C_GREEN_H;
          dotClr = C_GREEN;
        } else {
          bg = hv ? C_BTN_H : C_BTN;
          txtClr = C_DIM;
          dotClr = C_SUBTLE;
        }
        break;
      case ID_MFOLLOW:
        hasDot = true;
        label = "Mouse Follow";
        if (g_mouseFollow.load()) {
          bg = hv ? RGB(18, 56, 42) : RGB(14, 44, 34);
          border = C_GREEN;
          txtClr = C_GREEN_H;
          dotClr = C_GREEN;
        } else {
          bg = hv ? C_BTN_H : C_BTN;
          txtClr = C_DIM;
          dotClr = C_SUBTLE;
        }
        break;
      case ID_START:
        if (g_run.load() && !g_isAutoMode.load()) {
          bg = hv ? C_RED_H : C_RED;
          border = bg;
          txtClr = C_WHITE;
          label = "STOP TRIGGER";
        } else {
          bg = hv ? C_GREEN_H : C_GREEN;
          border = bg;
          txtClr = RGB(6, 20, 14);
          label = "START COLOR MATCH";
        }
        break;
      case ID_AUTO:
        if (g_run.load() && g_isAutoMode.load()) {
          bg = hv ? C_RED_H : C_RED;
          border = bg;
          txtClr = C_WHITE;
          label = "STOP AUTO";
        } else {
          bg = hv ? C_ORANGE_H : C_ORANGE;
          border = bg;
          txtClr = RGB(20, 14, 4);
          label = "AUTO TRIGGER";
        }
        break;
      }

      if (pr) {
        BYTE rr = GetRValue(bg), gg = GetGValue(bg), bb = GetBValue(bg);
        bg = RGB(rr > 20 ? rr - 20 : 0, gg > 20 ? gg - 20 : 0,
                 bb > 20 ? bb - 20 : 0);
      }

      FillRect(di->hDC, &di->rcItem, isFooter ? g_brBg : g_brCard);

      int rad = isFooter ? 10 : 6;
      DrawRoundBox(di->hDC, di->rcItem.left, di->rcItem.top,
                   di->rcItem.right - di->rcItem.left,
                   di->rcItem.bottom - di->rcItem.top, rad, bg, border);

      SetBkMode(di->hDC, TRANSPARENT);
      SetTextColor(di->hDC, txtClr);
      HGDIOBJ oldFn = SelectObject(
          di->hDC, isFooter ? g_fnB : (id == ID_KEY ? g_fnM : g_fn));

      if (hasDot) {
        int cy = (di->rcItem.top + di->rcItem.bottom) / 2;
        HBRUSH dBr = CreateSolidBrush(dotClr);
        HGDIOBJ oBr = SelectObject(di->hDC, dBr);
        HGDIOBJ oPn = SelectObject(di->hDC, GetStockObject(NULL_PEN));
        Ellipse(di->hDC, di->rcItem.left + 12, cy - 3, di->rcItem.left + 19,
                cy + 4);
        SelectObject(di->hDC, oBr);
        SelectObject(di->hDC, oPn);
        DeleteObject(dBr);

        RECT tr = di->rcItem;
        tr.left += 24;
        DrawTextA(di->hDC, label, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
      } else {
        DrawTextA(di->hDC, label, -1, &di->rcItem,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE);
      }

      SelectObject(di->hDC, oldFn);
      return TRUE;
    }
    break;
  }

  case WM_COMMAND: {
    int id = LOWORD(w);
    int code = HIWORD(w);

    if (id == ID_LIST && code == LBN_SELCHANGE) {
      int sel = (int)SendMessageA(g_list, LB_GETCURSEL, 0, 0);
      TColor item = {};
      bool ok = false;
      {
        std::lock_guard<std::mutex> lk(g_colorMtx);
        auto &list = g_isAntiTab ? g_antiColors : g_colors;
        if (sel != LB_ERR && sel < (int)list.size()) {
          item = list[sel];
          ok = true;
        }
      }
      if (ok) {
        SetWindowTextA(g_hexE, item.hex);
        char tbuf[16];
        sprintf_s(tbuf, "%d", item.tol);
        SetWindowTextA(g_tolE, tbuf);
        g_hexPrevR = item.r;
        g_hexPrevG = item.g;
        g_hexPrevB = item.b;
        g_hexPrevValid = true;
        RECT swRc = {28, 234, 56, 262};
        InvalidateRect(h, &swRc, FALSE);
      }
      break;
    }

    if (code == EN_CHANGE) {
      char buf[16] = {};
      if (id == ID_HEX) {
        GetWindowTextA(g_hexE, buf, sizeof(buf));
        BYTE r, g, b;
        g_hexPrevValid = ParseHex(buf, r, g, b);
        if (g_hexPrevValid) {
          g_hexPrevR = r;
          g_hexPrevG = g;
          g_hexPrevB = b;
        }
        RECT swRc = {28, 234, 56, 262};
        InvalidateRect(h, &swRc, FALSE);
      } else if (id == ID_OFF) {
        GetWindowTextA(g_offE, buf, sizeof(buf));
        int v = atoi(buf);
        if (v > 0)
          g_off = v;
      } else if (id == ID_DLY) {
        GetWindowTextA(g_dlyE, buf, sizeof(buf));
        int v = atoi(buf);
        if (v >= 0)
          g_dly = v;
      } else if (id == ID_MINPX) {
        GetWindowTextA(g_minPxE, buf, sizeof(buf));
        int v = atoi(buf);
        if (v >= 1 && v <= 9)
          g_minPx = v;
      } else if (id == ID_AUTO_THR) {
        GetWindowTextA(g_autoThrE, buf, sizeof(buf));
        int v = atoi(buf);
        if (v > 0)
          g_autoThr = v;
      }
      break;
    }

    switch (id) {
    case ID_GAME: {
      g_isCS2 = !g_isCS2;
      SaveSettings();
      ShowWindow(GetDlgItem(h, ID_LOAD_T), g_isCS2 ? SW_SHOW : SW_HIDE);
      ShowWindow(GetDlgItem(h, ID_LOAD_CT), g_isCS2 ? SW_SHOW : SW_HIDE);
      ShowWindow(GetDlgItem(h, ID_VAL_PURP), g_isCS2 ? SW_HIDE : SW_SHOW);
      ShowWindow(GetDlgItem(h, ID_VAL_YEL), g_isCS2 ? SW_HIDE : SW_SHOW);
      ShowWindow(GetDlgItem(h, ID_VAL_RED), g_isCS2 ? SW_HIDE : SW_SHOW);
      InvalidateRect(g_gameC, NULL, FALSE);
      InvalidateRect(h, NULL, FALSE);
      break;
    }
    case ID_TAB_COLORS: {
      g_isAntiTab = false;
      SyncList();
      InvalidateRect(GetDlgItem(h, ID_TAB_COLORS), NULL, FALSE);
      InvalidateRect(GetDlgItem(h, ID_TAB_ANTI), NULL, FALSE);
      break;
    }
    case ID_TAB_ANTI: {
      g_isAntiTab = true;
      SyncList();
      InvalidateRect(GetDlgItem(h, ID_TAB_COLORS), NULL, FALSE);
      InvalidateRect(GetDlgItem(h, ID_TAB_ANTI), NULL, FALSE);
      break;
    }
    case ID_ADD: {
      char hex[16] = {}, tol[8] = {};
      GetWindowTextA(g_hexE, hex, sizeof(hex));
      GetWindowTextA(g_tolE, tol, sizeof(tol));
      BYTE r, g, b;
      if (!ParseHex(hex, r, g, b)) {
        MessageBoxA(h, "Invalid hex code!", "Error", MB_ICONERROR);
        break;
      }
      int t = atoi(tol);
      if (t < 0)
        t = 0;
      if (t > 255)
        t = 255;
      TColor tc;
      sprintf_s(tc.hex, "#%02X%02X%02X", r, g, b);
      tc.r = r;
      tc.g = g;
      tc.b = b;
      tc.tol = t;
      {
        std::lock_guard<std::mutex> lk(g_colorMtx);
        auto &list = g_isAntiTab ? g_antiColors : g_colors;
        list.push_back(tc);
        g_colorVer.fetch_add(1);
      }
      SyncList();
      SaveSettings();
      InvalidateRect(h, NULL, FALSE);
      break;
    }
    case ID_UPDATE: {
      int sel = (int)SendMessageA(g_list, LB_GETCURSEL, 0, 0);
      if (sel == LB_ERR)
        break;
      char hex[16] = {}, tol[8] = {};
      GetWindowTextA(g_hexE, hex, sizeof(hex));
      GetWindowTextA(g_tolE, tol, sizeof(tol));
      BYTE r, g, b;
      if (!ParseHex(hex, r, g, b)) {
        MessageBoxA(h, "Invalid hex code!", "Error", MB_ICONERROR);
        break;
      }
      int t = atoi(tol);
      if (t < 0)
        t = 0;
      if (t > 255)
        t = 255;
      bool updated = false;
      {
        std::lock_guard<std::mutex> lk(g_colorMtx);
        auto &list = g_isAntiTab ? g_antiColors : g_colors;
        if (sel < (int)list.size()) {
          sprintf_s(list[sel].hex, "#%02X%02X%02X", r, g, b);
          list[sel].r = r;
          list[sel].g = g;
          list[sel].b = b;
          list[sel].tol = t;
          g_colorVer.fetch_add(1);
          updated = true;
        }
      }
      if (updated) {
        SaveSettings();
        InvalidateRect(g_list, NULL, FALSE);
      }
      break;
    }
    case ID_DEL: {
      int sel = (int)SendMessageA(g_list, LB_GETCURSEL, 0, 0);
      bool removed = false;
      {
        std::lock_guard<std::mutex> lk(g_colorMtx);
        auto &list = g_isAntiTab ? g_antiColors : g_colors;
        if (sel != LB_ERR && sel < (int)list.size()) {
          list.erase(list.begin() + sel);
          g_colorVer.fetch_add(1);
          removed = true;
        }
      }
      if (removed) {
        SyncList();
        SaveSettings();
        InvalidateRect(h, NULL, FALSE);
      }
      break;
    }
    case ID_PICK:
      PickerMode();
      break;
    case ID_LOAD_T:
      LoadPreset(CS2_T, sizeof(CS2_T) / sizeof(CS2_T[0]));
      break;
    case ID_LOAD_CT:
      LoadPreset(CS2_CT, sizeof(CS2_CT) / sizeof(CS2_CT[0]));
      break;
    case ID_VAL_PURP:
      LoadPreset(VAL_PURPLE, sizeof(VAL_PURPLE) / sizeof(VAL_PURPLE[0]));
      break;
    case ID_VAL_YEL:
      LoadPreset(VAL_YELLOW, sizeof(VAL_YELLOW) / sizeof(VAL_YELLOW[0]));
      break;
    case ID_VAL_RED:
      LoadPreset(VAL_RED, sizeof(VAL_RED) / sizeof(VAL_RED[0]));
      break;
    case ID_LOAD_IMG:
      BrowseAndLoad();
      break;
    case ID_CLEAR: {
      {
        std::lock_guard<std::mutex> lk(g_colorMtx);
        auto &list = g_isAntiTab ? g_antiColors : g_colors;
        list.clear();
        g_colorVer.fetch_add(1);
      }
      SyncList();
      SaveSettings();
      InvalidateRect(h, NULL, FALSE);
      break;
    }
    case ID_START:
      if (g_run.load()) {
        g_run = false;
        if (g_thr.joinable())
          g_thr.join();
      } else {
        bool emptyColors = false;
        {
          std::lock_guard<std::mutex> lk(g_colorMtx);
          emptyColors = g_colors.empty();
        }
        if (emptyColors) {
          MessageBoxA(h, "Please add a target color first!", "Warning",
                      MB_ICONWARNING);
          break;
        }
        char buf[8];
        GetWindowTextA(g_offE, buf, sizeof(buf));
        int off = atoi(buf);
        g_off = off < 1 ? 1 : off;
        GetWindowTextA(g_dlyE, buf, sizeof(buf));
        int dly = atoi(buf);
        g_dly = dly < 0 ? 0 : dly;

        SaveSettings();
        g_isAutoMode = false;
        g_run = true;
        g_thr = std::thread(BotRun);
      }
      InvalidateRect(g_startB, NULL, FALSE);
      InvalidateRect(g_autoB, NULL, FALSE);
      InvalidateRect(h, NULL, FALSE);
      break;
    case ID_AUTO:
      if (g_run.load()) {
        g_run = false;
        if (g_thr.joinable())
          g_thr.join();
      } else {
        char buf[8];
        GetWindowTextA(g_offE, buf, sizeof(buf));
        int off = atoi(buf);
        g_off = off < 1 ? 1 : off;
        GetWindowTextA(g_dlyE, buf, sizeof(buf));
        int dly = atoi(buf);
        g_dly = dly < 0 ? 0 : dly;
        GetWindowTextA(g_autoThrE, buf, sizeof(buf));
        int thr = atoi(buf);
        g_autoThr = thr < 1 ? 1 : thr;

        SaveSettings();
        g_isAutoMode = true;
        g_run = true;
        g_thr = std::thread(AutoRun);
      }
      InvalidateRect(g_startB, NULL, FALSE);
      InvalidateRect(g_autoB, NULL, FALSE);
      InvalidateRect(h, NULL, FALSE);
      break;
    case ID_OVERLAY:
      g_showOverlay = !g_showOverlay;
      SaveSettings();
      UpdateOverlay();
      InvalidateRect(g_overlayB, NULL, FALSE);
      break;
    case ID_MFOLLOW:
      g_mouseFollow = !g_mouseFollow.load();
      SaveSettings();
      InvalidateRect(g_mfollowB, NULL, FALSE);
      break;
    case ID_TIMER:
      g_timerEnabled = !g_timerEnabled;
      if (g_timerEnabled) {
        g_timerRun = true;
        g_timerThr = std::thread(TimerThread);
      } else {
        g_timerRun = false;
        if (g_timerThr.joinable())
          g_timerThr.join();
      }
      InvalidateRect(g_timerB, NULL, FALSE);
      break;
    case ID_KEY:
      if (!g_isListening.load()) {
        g_isListening = true;
        if (g_listThr.joinable())
          g_listThr.join();
        g_listThr = std::thread(KeyListenerThread);
        InvalidateRect(g_keyC, NULL, FALSE);
      }
      break;
    case ID_RESET: {
      g_off = 4;
      g_dly = 30;
      g_autoThr = 35;
      g_minPx = 2;
      g_triggerKey = VK_XBUTTON2;
      SaveSettings();
      char buf[16];
      sprintf_s(buf, "%d", g_off.load());
      SetWindowTextA(g_offE, buf);
      sprintf_s(buf, "%d", g_dly.load());
      SetWindowTextA(g_dlyE, buf);
      sprintf_s(buf, "%d", g_minPx.load());
      SetWindowTextA(g_minPxE, buf);
      sprintf_s(buf, "%d", g_autoThr.load());
      SetWindowTextA(g_autoThrE, buf);
      InvalidateRect(g_keyC, NULL, FALSE);
      InvalidateRect(h, NULL, FALSE);
      break;
    }
    }
    break;
  }

  case WM_CLOSE:
    DestroyWindow(h);
    return 0;

  case WM_DESTROY: {

    char exitBuf[8];
    GetWindowTextA(g_offE, exitBuf, sizeof(exitBuf));
    if (atoi(exitBuf) > 0)
      g_off = atoi(exitBuf);
    GetWindowTextA(g_dlyE, exitBuf, sizeof(exitBuf));
    if (atoi(exitBuf) >= 0)
      g_dly = atoi(exitBuf);
    GetWindowTextA(g_minPxE, exitBuf, sizeof(exitBuf));
    int mpx = atoi(exitBuf);
    if (mpx >= 1 && mpx <= 9)
      g_minPx = mpx;
    GetWindowTextA(g_autoThrE, exitBuf, sizeof(exitBuf));
    if (atoi(exitBuf) > 0)
      g_autoThr = atoi(exitBuf);
    SaveSettings();

    KillTimer(h, 1);
    if (g_fovWnd) {
      DestroyWindow(g_fovWnd);
      g_fovWnd = NULL;
      UnregisterClassA("PixelGunFOV", GetModuleHandle(NULL));
    }

    g_isListening = false;
    if (g_listThr.joinable())
      g_listThr.join();
    g_timerRun = false;
    if (g_timerThr.joinable())
      g_timerThr.join();
    g_run = false;
    if (g_thr.joinable())
      g_thr.join();

    DeleteObject(g_fn);
    DeleteObject(g_fnB);
    DeleteObject(g_fnM);
    DeleteObject(g_fnTitle);
    DeleteObject(g_fnSec);
    DeleteObject(g_fnSm);
    DeleteObject(g_brBg);
    DeleteObject(g_brCard);
    DeleteObject(g_brIn);
    DeleteObject(g_brPn);
    PostQuitMessage(0);
    return 0;
  }
  }
  return DefWindowProcA(h, m, w, l);
}

int APIENTRY WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int nShow) {

  SetProcessDPIAware();

  WNDCLASSEXA wc = {sizeof(wc)};
  wc.style = CS_HREDRAW | CS_VREDRAW;
  wc.lpfnWndProc = WProc;
  wc.hInstance = hInst;
  wc.hCursor = LoadCursor(NULL, IDC_ARROW);
  wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
  wc.lpszClassName = "PixelGunMain";
  wc.hIcon = LoadIconA(hInst, MAKEINTRESOURCEA(IDI_ICON1));
  wc.hIconSm = LoadIconA(hInst, MAKEINTRESOURCEA(IDI_ICON1));
  RegisterClassExA(&wc);

  RECT wr = {0, 0, 460, 658};
  DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
  AdjustWindowRect(&wr, style, FALSE);
  g_wnd = CreateWindowExA(0, "PixelGunMain", APP_TITLE, style,
                          CW_USEDEFAULT, CW_USEDEFAULT, wr.right - wr.left,
                          wr.bottom - wr.top, NULL, NULL, hInst, NULL);
  if (!g_wnd) {
    MessageBoxA(NULL, "Window creation failed!", "Error", MB_ICONERROR);
    return 1;
  }
  ShowWindow(g_wnd, nShow);
  UpdateWindow(g_wnd);
  MSG msg;
  while (GetMessageA(&msg, NULL, 0, 0)) {
    TranslateMessage(&msg);
    DispatchMessageA(&msg);
  }
  return (int)msg.wParam;
}

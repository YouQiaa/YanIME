#include "CandidateWindow.h"

// GDI+ 头文件对 min/max 宏敏感，先关掉 windows.h 的宏。
#ifndef NOMINMAX
#define NOMINMAX
#endif
// WIN32_LEAN_AND_MEAN 下 windows.h 不带 objidl.h，GdiplusBitmap.h 需要 IStream。
#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <cmath>

#pragma comment(lib, "gdiplus.lib")

namespace yan {
namespace {

using namespace Gdiplus;

Color ToColor(unsigned int rgb, BYTE alpha = 255) {
  return Color(alpha, static_cast<BYTE>((rgb >> 16) & 0xFF),
               static_cast<BYTE>((rgb >> 8) & 0xFF),
               static_cast<BYTE>(rgb & 0xFF));
}

// 圆角矩形路径
void AddRoundedRect(GraphicsPath& path, const RectF& rect, float radius) {
  float d = radius * 2.0f;
  if (d > rect.Width) d = rect.Width;
  if (d > rect.Height) d = rect.Height;
  if (d <= 0.0f) {
    path.AddRectangle(rect);
    return;
  }
  path.AddArc(rect.X, rect.Y, d, d, 180.0f, 90.0f);
  path.AddArc(rect.X + rect.Width - d, rect.Y, d, d, 270.0f, 90.0f);
  path.AddArc(rect.X + rect.Width - d, rect.Y + rect.Height - d, d, d, 0.0f, 90.0f);
  path.AddArc(rect.X, rect.Y + rect.Height - d, d, d, 90.0f, 90.0f);
  path.CloseFigure();
}

const wchar_t* kWindowClass = L"YanCandidateWindow";

} // namespace

CandidateWindow::CandidateWindow() {
  // GDI+ 在每个宿主进程里各启动一次；失败时窗口仍可创建，只是画不出来，
  // 上层会因此看不到候选框，但打字链路不受影响。
  GdiplusStartupInput input;
  gdiplusStarted_ = GdiplusStartup(&gdiplusToken_, &input, nullptr) == Ok;
}

CandidateWindow::~CandidateWindow() {
  if (hwnd_) {
    DestroyWindow(hwnd_);
    hwnd_ = nullptr;
  }
  if (gdiplusStarted_) GdiplusShutdown(gdiplusToken_);
}

bool CandidateWindow::EnsureWindow() {
  if (hwnd_) return true;
  HINSTANCE instance = GetModuleHandleW(nullptr);
  WNDCLASSEXW wc = {};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = &CandidateWindow::WndProc;
  wc.hInstance = instance;
  wc.lpszClassName = kWindowClass;
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  RegisterClassExW(&wc); // 已注册时返回 0 且 GetLastError=ERROR_CLASS_ALREADY_EXISTS，可忽略

  hwnd_ = CreateWindowExW(
      WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
      kWindowClass, L"", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, instance,
      nullptr);
  return hwnd_ != nullptr;
}

LRESULT CALLBACK CandidateWindow::WndProc(HWND hwnd, UINT msg, WPARAM wParam,
                                          LPARAM lParam) {
  // 分层窗口的画面由 UpdateLayeredWindow 整体提交，这里不需要 WM_PAINT。
  if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE; // 点击也不抢焦点
  return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void CandidateWindow::Hide() {
  if (hwnd_) ShowWindow(hwnd_, SW_HIDE);
}

void CandidateWindow::Show(const RECT& caretRect, const std::wstring& pinyin,
                           const std::vector<std::wstring>& pageWords,
                           int selectedInPage, bool chinese, int pageIndex,
                           int pageCount) {
  try {
    if (!EnsureWindow() || !gdiplusStarted_) return;

    int width = 0, height = 0;
    Paint(pinyin, pageWords, selectedInPage, chinese, pageIndex, pageCount,
          &width, &height);
    if (width <= 0 || height <= 0) return;

    // 定位：默认在光标下方 6px；下方空间不足翻到上方；水平方向贴边收回。
    RECT anchor = caretRect;
    if (anchor.right <= anchor.left || anchor.bottom <= anchor.top) {
      POINT mouse = {};
      GetCursorPos(&mouse);
      anchor = {mouse.x, mouse.y, mouse.x + 2, mouse.y + 20};
    }
    HMONITOR monitor = MonitorFromRect(&anchor, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info = {};
    info.cbSize = sizeof(info);
    RECT work = {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    if (monitor && GetMonitorInfoW(monitor, &info)) work = info.rcWork;

    int x = anchor.left;
    int y = anchor.bottom + 6;
    if (y + height > work.bottom) y = anchor.top - height - 6; // 边缘翻转
    if (y < work.top) y = work.top;
    if (x + width > work.right) x = work.right - width;
    if (x < work.left) x = work.left;

    SetWindowPos(hwnd_, HWND_TOPMOST, x, y, width, height,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
  } catch (...) {
    Hide(); // 候选窗出任何问题都只是隐藏，绝不连累宿主
  }
}

void CandidateWindow::Paint(const std::wstring& pinyin,
                            const std::vector<std::wstring>& pageWords,
                            int selectedInPage, bool chinese, int pageIndex,
                            int pageCount, int* outWidth, int* outHeight) {
  const ThemeColors& theme = config_.theme;
  const float fontSize = config_.fontSize;
  const float numberSize = 11.0f;
  const float padX = 14.0f;
  const float itemGap = 8.0f;
  const float boxHeight = fontSize + 30.0f;      // 序号行 + 候选行 + 下划线
  const float chipHeight = 20.0f;                // 框外拼音胶囊
  const float statusWidth = 46.0f;               // 右侧状态胶囊
  const float dotsWidth = pageCount > 1 ? 34.0f : 0.0f;

  FontFamily yahei(L"Microsoft YaHei UI");
  const FontFamily* family =
      yahei.IsAvailable() ? &yahei : FontFamily::GenericSansSerif();
  Font wordFont(family, fontSize, FontStyleRegular, UnitPixel);
  Font wordFontBold(family, fontSize, FontStyleBold, UnitPixel);
  Font numberFont(family, numberSize, FontStyleRegular, UnitPixel);
  Font smallFont(family, 12.0f, FontStyleRegular, UnitPixel);
  StringFormat format;
  format.SetFormatFlags(StringFormatFlagsNoWrap);

  // 先量一遍每个候选的宽度，算出窗口总宽。
  // 用 1x1 位图做测量画布，避免依赖屏幕 DC。
  std::vector<float> wordWidths;
  float contentWidth = 0.0f;
  {
    Bitmap measureBmp(1, 1, PixelFormat32bppARGB);
    Graphics measure(&measureBmp);
    for (size_t i = 0; i < pageWords.size(); ++i) {
      RectF bounds;
      const Font& font =
          static_cast<int>(i) == selectedInPage ? wordFontBold : wordFont;
      measure.MeasureString(pageWords[i].c_str(), -1, &font, PointF(0, 0),
                            &format, &bounds);
      float w = bounds.Width + 16.0f; // 序号悬排占位 + 左右留白
      wordWidths.push_back(w);
      contentWidth += w + (i + 1 < pageWords.size() ? itemGap : 0.0f);
    }
    if (pageWords.empty()) contentWidth = 64.0f;
  }

  const int width = static_cast<int>(std::ceil(
      padX * 2 + contentWidth + 10.0f + statusWidth + dotsWidth));
  const int height = static_cast<int>(std::ceil(chipHeight + 4.0f + boxHeight));
  *outWidth = width;
  *outHeight = height;

  // 画到 32 位 ARGB 位图，再用 UpdateLayeredWindow 整体提交（带透明度）。
  Bitmap bitmap(width, height, PixelFormat32bppARGB);
  Graphics graphics(&bitmap);
  graphics.SetSmoothingMode(SmoothingModeAntiAlias);
  graphics.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
  graphics.Clear(Color(0, 0, 0, 0));

  // 框外拼音胶囊（左上）
  if (!pinyin.empty()) {
    RectF measureBounds;
    graphics.MeasureString(pinyin.c_str(), -1, &smallFont, PointF(0, 0),
                           &format, &measureBounds);
    RectF chip(2.0f, 0.0f, measureBounds.Width + 16.0f, chipHeight);
    GraphicsPath chipPath;
    AddRoundedRect(chipPath, chip, chipHeight / 2.0f);
    SolidBrush chipBrush(ToColor(theme.bg));
    graphics.FillPath(&chipBrush, &chipPath);
    Pen chipPen(ToColor(theme.border));
    graphics.DrawPath(&chipPen, &chipPath);
    SolidBrush chipText(ToColor(theme.muted));
    graphics.DrawString(pinyin.c_str(), -1, &smallFont,
                        PointF(chip.X + 8.0f, chip.Y + 2.0f), &format,
                        &chipText);
  }

  // 候选框本体
  const float boxY = chipHeight + 4.0f;
  RectF box(0.5f, boxY + 0.5f, width - 1.0f, boxHeight - 1.0f);
  GraphicsPath boxPath;
  AddRoundedRect(boxPath, box, config_.cornerRadius);
  SolidBrush bgBrush(ToColor(theme.bg));
  graphics.FillPath(&bgBrush, &boxPath);
  Pen borderPen(ToColor(theme.border));
  graphics.DrawPath(&borderPen, &boxPath);

  // 候选横排
  float x = padX;
  if (pageWords.empty()) {
    SolidBrush mutedBrush(ToColor(theme.muted));
    graphics.DrawString(L"无候选", -1, &wordFont,
                        PointF(x, boxY + 12.0f), &format, &mutedBrush);
  }
  for (size_t i = 0; i < pageWords.size(); ++i) {
    const bool selected = static_cast<int>(i) == selectedInPage;
    // 序号：小字悬在候选左上角，不与文字同行
    wchar_t number[2] = {static_cast<wchar_t>(L'1' + static_cast<int>(i)), L'\0'};
    SolidBrush numberBrush(ToColor(selected ? theme.accent : theme.muted));
    graphics.DrawString(number, -1, &numberFont, PointF(x, boxY + 4.0f),
                        &format, &numberBrush);
    // 候选词：选中加粗提亮，其余次要色
    const Font& font = selected ? wordFontBold : wordFont;
    SolidBrush wordBrush(ToColor(selected ? theme.text : theme.muted));
    const float wordX = x + 8.0f;
    const float wordY = boxY + 10.0f;
    graphics.DrawString(pageWords[i].c_str(), -1, &font, PointF(wordX, wordY),
                        &format, &wordBrush);
    // 选中短横线：3px、与文字等宽、无色块
    if (selected) {
      RectF bounds;
      graphics.MeasureString(pageWords[i].c_str(), -1, &font, PointF(0, 0),
                             &format, &bounds);
      RectF line(wordX, boxY + boxHeight - 7.0f, bounds.Width, 3.0f);
      GraphicsPath linePath;
      AddRoundedRect(linePath, line, 1.5f);
      SolidBrush lineBrush(ToColor(theme.accent));
      graphics.FillPath(&lineBrush, &linePath);
    }
    x += wordWidths[i] + itemGap;
  }

  // 页码圆点（多页时）
  if (pageCount > 1) {
    float dotX = width - padX - statusWidth - dotsWidth + 4.0f;
    const float dotY = boxY + boxHeight / 2.0f - 2.0f;
    for (int d = 0; d < std::min(pageCount, 6); ++d) {
      SolidBrush dotBrush(
          ToColor(d == pageIndex ? theme.accent : theme.muted,
                  d == pageIndex ? 255 : 100));
      graphics.FillEllipse(&dotBrush, dotX, dotY, 4.0f, 4.0f);
      dotX += 8.0f;
    }
  }

  // 右侧状态胶囊「● 中 / 英」
  {
    RectF pill(width - padX - statusWidth, boxY + boxHeight / 2.0f - 11.0f,
               statusWidth, 22.0f);
    GraphicsPath pillPath;
    AddRoundedRect(pillPath, pill, 11.0f);
    SolidBrush pillBrush(ToColor(theme.hover));
    graphics.FillPath(&pillBrush, &pillPath);
    SolidBrush dotBrush(ToColor(theme.accent));
    graphics.FillEllipse(&dotBrush, pill.X + 9.0f, pill.Y + 8.0f, 6.0f, 6.0f);
    SolidBrush statusBrush(ToColor(theme.text));
    graphics.DrawString(chinese ? L"中" : L"英", -1, &smallFont,
                        PointF(pill.X + 20.0f, pill.Y + 3.0f), &format,
                        &statusBrush);
  }

  // 提交到分层窗口
  HDC screenDc = GetDC(nullptr);
  HDC memDc = CreateCompatibleDC(screenDc);
  BITMAPINFO bmi = {};
  bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bmi.bmiHeader.biWidth = width;
  bmi.bmiHeader.biHeight = -height; // 自上而下
  bmi.bmiHeader.biPlanes = 1;
  bmi.bmiHeader.biBitCount = 32;
  bmi.bmiHeader.biCompression = BI_RGB;
  void* bits = nullptr;
  HBITMAP dib = CreateDIBSection(memDc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (dib && bits) {
    BitmapData data = {};
    Rect lockRect(0, 0, width, height);
    if (bitmap.LockBits(&lockRect, ImageLockModeRead, PixelFormat32bppARGB,
                        &data) == Ok) {
      const BYTE* src = static_cast<const BYTE*>(data.Scan0);
      BYTE* dst = static_cast<BYTE*>(bits);
      for (int row = 0; row < height; ++row) {
        memcpy(dst + row * width * 4, src + row * data.Stride, width * 4);
      }
      bitmap.UnlockBits(&data);
    }
    HGDIOBJ old = SelectObject(memDc, dib);
    POINT srcPos = {0, 0};
    SIZE size = {width, height};
    BLENDFUNCTION blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(hwnd_, screenDc, nullptr, &size, memDc, &srcPos, 0,
                        &blend, ULW_ALPHA);
    SelectObject(memDc, old);
    DeleteObject(dib);
  }
  DeleteDC(memDc);
  ReleaseDC(nullptr, screenDc);
}

} // namespace yan

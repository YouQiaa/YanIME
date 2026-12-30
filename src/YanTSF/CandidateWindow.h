#pragma once
// 砚 Yan 输入法 —— 候选窗（原创实现，MIT）
// Win32 分层窗口 + GDI+ 绘制：深色圆角底、候选横排、序号小字悬左上角、
// 选中词加粗提亮 + 底部 3px 产品色短横线（无色块）、右侧状态胶囊。
// 窗口 WS_EX_NOACTIVATE，永远不抢宿主应用的焦点。

#include <windows.h>

#include <string>
#include <vector>

#include "YanConfig.h"

namespace yan {

class CandidateWindow {
 public:
  CandidateWindow();
  ~CandidateWindow();

  CandidateWindow(const CandidateWindow&) = delete;
  CandidateWindow& operator=(const CandidateWindow&) = delete;

  void SetConfig(const Config& config) { config_ = config; }

  // 显示一页候选。caretRect 为光标在屏幕上的矩形（可为空矩形，此时退回鼠标位置）。
  // pinyin 显示在框外左上方的小胶囊里；chinese 决定状态胶囊是「中」还是「英」。
  void Show(const RECT& caretRect, const std::wstring& pinyin,
            const std::vector<std::wstring>& pageWords, int selectedInPage,
            bool chinese, int pageIndex, int pageCount);
  void Hide();
  bool IsVisible() const { return hwnd_ != nullptr && IsWindowVisible(hwnd_); }

 private:
  bool EnsureWindow();
  void Paint(const std::wstring& pinyin,
             const std::vector<std::wstring>& pageWords, int selectedInPage,
             bool chinese, int pageIndex, int pageCount, int* outWidth,
             int* outHeight);
  static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam,
                                  LPARAM lParam);

  HWND hwnd_ = nullptr;
  Config config_;
  ULONG_PTR gdiplusToken_ = 0;
  bool gdiplusStarted_ = false;
};

} // namespace yan

#pragma once
// 砚 Yan 输入法 —— Windows TSF 文本服务（原创实现，MIT）
//
// 本文件只使用 Windows SDK 公开的 TSF COM 接口（msctf.h），
// 未参考或复制任何现有输入法的源码。
//
// 结构一览：
//   YanTextService  —— 输入法本体，实现四个 TSF 接口：
//     ITfTextInputProcessorEx  激活/停用（系统切换到本输入法时调用）
//     ITfKeyEventSink          按键拦截（决定哪些键吃掉、哪些放行）
//     ITfCompositionSink       组合被宿主终止时的通知
//     ITfThreadMgrEventSink    焦点变化通知（切窗口时收起候选窗）
//   候选窗与配置在 CandidateWindow / YanConfig，拼音引擎在 ../YanEngine。

#include <windows.h>
#include <msctf.h>

#include <string>
#include <vector>

#include "../YanEngine/YanEngine.h"
#include "CandidateWindow.h"
#include "YanConfig.h"

namespace yan {

// 本项目自生成的 GUID（2026-12-30 生成，全局唯一，勿改：改了等于换一个输入法）
extern const CLSID CLSID_YanTextService; // {3B6BFB54-46A0-4F6B-9704-E958713BEF26}
extern const GUID GUID_YanProfile;       // {C09F8F50-4AAD-42CC-9D18-CF307CC9CAAA}

class YanTextService final : public ITfTextInputProcessorEx,
                             public ITfKeyEventSink,
                             public ITfCompositionSink,
                             public ITfThreadMgrEventSink {
 public:
  YanTextService();
  ~YanTextService();

  // IUnknown
  STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override;
  STDMETHODIMP_(ULONG) AddRef() override;
  STDMETHODIMP_(ULONG) Release() override;

  // ITfTextInputProcessor / Ex：系统激活、停用本输入法
  STDMETHODIMP Activate(ITfThreadMgr* threadMgr, TfClientId clientId) override;
  STDMETHODIMP Deactivate() override;
  STDMETHODIMP ActivateEx(ITfThreadMgr* threadMgr, TfClientId clientId,
                          DWORD flags) override;

  // ITfKeyEventSink：按键事件。OnTest* 只回答「吃不吃这个键」，不产生副作用；
  // OnKeyDown/OnKeyUp 才真正处理。两者共用同一套判定逻辑，保证一致。
  STDMETHODIMP OnSetFocus(BOOL foreground) override;
  STDMETHODIMP OnTestKeyDown(ITfContext* context, WPARAM wParam, LPARAM lParam,
                             BOOL* eaten) override;
  STDMETHODIMP OnTestKeyUp(ITfContext* context, WPARAM wParam, LPARAM lParam,
                           BOOL* eaten) override;
  STDMETHODIMP OnKeyDown(ITfContext* context, WPARAM wParam, LPARAM lParam,
                         BOOL* eaten) override;
  STDMETHODIMP OnKeyUp(ITfContext* context, WPARAM wParam, LPARAM lParam,
                       BOOL* eaten) override;
  STDMETHODIMP OnPreservedKey(ITfContext* context, REFGUID guid,
                              BOOL* eaten) override;

  // ITfCompositionSink：宿主主动结束组合（如用户点到别处）
  STDMETHODIMP OnCompositionTerminated(TfEditCookie editCookie,
                                       ITfComposition* composition) override;

  // ITfThreadMgrEventSink：文档/焦点变化
  STDMETHODIMP OnInitDocumentMgr(ITfDocumentMgr* docMgr) override;
  STDMETHODIMP OnUninitDocumentMgr(ITfDocumentMgr* docMgr) override;
  STDMETHODIMP OnSetFocus(ITfDocumentMgr* docMgrFocus,
                          ITfDocumentMgr* docMgrPrevFocus) override;
  STDMETHODIMP OnPushContext(ITfContext* context) override;
  STDMETHODIMP OnPopContext(ITfContext* context) override;

 private:
  enum class KeyAction {
    None,          // 放行给宿主应用
    AppendLetter,  // 字母进入组合
    Backspace,     // 删一个拼音字母
    Cancel,        // Esc 取消组合
    CommitRaw,     // 回车上屏拼音原文
    CommitSelected,// 空格选当前候选
    CommitDigit,   // 数字选词
    MoveSelection, // ←→ 移动选中
    Page,          // ↑↓ / - = 翻页
    Punctuation,   // 中文标点上屏
  };

  KeyAction DecideKey(WPARAM wParam) const;
  void ExecuteKey(ITfContext* context, WPARAM wParam, KeyAction action);
  void RefreshCandidates();
  void ShowCandidateWindow();
  void ResetCompositionState();

  // 以下三个都在 EditSession 里调用（拿到 TfEditCookie 才能改文档）。
  bool EnsureComposition(TfEditCookie cookie, ITfContext* context);
  void SetCompositionText(TfEditCookie cookie, ITfContext* context,
                          const std::wstring& text);
  void EndCompositionWithText(TfEditCookie cookie, ITfContext* context,
                              const std::wstring& text);
  void UpdateCaretRect(TfEditCookie cookie, ITfContext* context,
                       ITfRange* range);
  // 同步执行一个编辑会话；失败只返回 false，绝不抛异常进宿主。
  template <typename Fn>
  bool RunEditSession(ITfContext* context, Fn&& fn);

  LONG refCount_ = 1;
  ITfThreadMgr* threadMgr_ = nullptr;
  TfClientId clientId_ = TF_CLIENTID_NULL;
  DWORD threadMgrSinkCookie_ = TF_INVALID_COOKIE;
  ITfComposition* composition_ = nullptr;

  bool chinese_ = true;      // 中/英状态，Shift 切换
  bool shiftAlone_ = false;  // Shift 是否单独按下（用于中英切换判定）
  std::wstring composing_;   // 正在输入的拼音
  std::vector<Candidate> candidates_;
  int selected_ = 0;         // 全局选中下标
  static constexpr int kPageSize = 5;

  Engine engine_;
  bool engineLoaded_ = false;
  Config config_;
  std::wstring dllDir_;
  CandidateWindow window_;
  RECT caretRect_ = {};
};

} // namespace yan

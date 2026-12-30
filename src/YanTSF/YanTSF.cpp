// 砚 Yan 输入法 —— TSF 文本服务实现（原创，MIT）
// 异常边界：所有 COM 入口 try/catch，任何内部错误都退化为「放行按键」，
// 绝不让宿主进程因为输入法崩溃。

#include "YanTSF.h"

#include <algorithm>
#include <functional>
#include <new>

namespace yan {

// {3B6BFB54-46A0-4F6B-9704-E958713BEF26}
const CLSID CLSID_YanTextService = {
    0x3b6bfb54, 0x46a0, 0x4f6b, {0x97, 0x04, 0xe9, 0x58, 0x71, 0x3b, 0xef, 0x26}};
// {C09F8F50-4AAD-42CC-9D18-CF307CC9CAAA}
const GUID GUID_YanProfile = {
    0xc09f8f50, 0x4aad, 0x42cc, {0x9d, 0x18, 0xcf, 0x30, 0x7c, 0xc9, 0xca, 0xaa}};

LONG g_objectCount = 0; // 存活的 COM 对象数，DllCanUnloadNow 依据
LONG g_lockCount = 0;   // 类工厂 LockServer 计数

namespace {

template <typename T>
void SafeRelease(T*& ptr) {
  if (ptr) {
    ptr->Release();
    ptr = nullptr;
  }
}

// 编辑会话：TSF 规定改文档必须在 ITfEditSession::DoEditSession 里、
// 凭 TfEditCookie 进行。这里用 std::function 把具体动作传进来。
class EditSession final : public ITfEditSession {
 public:
  explicit EditSession(std::function<void(TfEditCookie)> fn)
      : fn_(std::move(fn)) {}

  STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (riid == IID_IUnknown || riid == IID_ITfEditSession) {
      *ppv = static_cast<ITfEditSession*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  STDMETHODIMP_(ULONG) AddRef() override {
    return static_cast<ULONG>(InterlockedIncrement(&refCount_));
  }
  STDMETHODIMP_(ULONG) Release() override {
    LONG count = InterlockedDecrement(&refCount_);
    if (count == 0) delete this;
    return static_cast<ULONG>(count);
  }
  STDMETHODIMP DoEditSession(TfEditCookie cookie) override {
    try {
      fn_(cookie);
    } catch (...) {
      // 编辑失败只丢弃本次输入，不连累宿主。
    }
    return S_OK;
  }

 private:
  LONG refCount_ = 1;
  std::function<void(TfEditCookie)> fn_;
};

} // namespace

template <typename Fn>
bool YanTextService::RunEditSession(ITfContext* context, Fn&& fn) {
  if (!context) return false;
  auto* session = new (std::nothrow) EditSession(
      [fn = std::forward<Fn>(fn)](TfEditCookie cookie) mutable { fn(cookie); });
  if (!session) return false;
  HRESULT sessionResult = E_FAIL;
  HRESULT hr = context->RequestEditSession(
      clientId_, session, TF_ES_SYNC | TF_ES_READWRITE, &sessionResult);
  session->Release();
  return SUCCEEDED(hr) && SUCCEEDED(sessionResult);
}

// ---------------------------------------------------------------- 构造/引用计数

YanTextService::YanTextService() { InterlockedIncrement(&g_objectCount); }

YanTextService::~YanTextService() {
  window_.Hide();
  SafeRelease(composition_);
  SafeRelease(threadMgr_);
  InterlockedDecrement(&g_objectCount);
}

STDMETHODIMP YanTextService::QueryInterface(REFIID riid, void** ppv) {
  if (!ppv) return E_POINTER;
  *ppv = nullptr;
  if (riid == IID_IUnknown) {
    *ppv = static_cast<ITfTextInputProcessorEx*>(this);
  } else if (riid == IID_ITfTextInputProcessor) {
    *ppv = static_cast<ITfTextInputProcessor*>(this);
  } else if (riid == IID_ITfTextInputProcessorEx) {
    *ppv = static_cast<ITfTextInputProcessorEx*>(this);
  } else if (riid == IID_ITfKeyEventSink) {
    *ppv = static_cast<ITfKeyEventSink*>(this);
  } else if (riid == IID_ITfCompositionSink) {
    *ppv = static_cast<ITfCompositionSink*>(this);
  } else if (riid == IID_ITfThreadMgrEventSink) {
    *ppv = static_cast<ITfThreadMgrEventSink*>(this);
  } else {
    return E_NOINTERFACE;
  }
  AddRef();
  return S_OK;
}

STDMETHODIMP_(ULONG) YanTextService::AddRef() {
  return static_cast<ULONG>(InterlockedIncrement(&refCount_));
}

STDMETHODIMP_(ULONG) YanTextService::Release() {
  LONG count = InterlockedDecrement(&refCount_);
  if (count == 0) delete this;
  return static_cast<ULONG>(count);
}

// ---------------------------------------------------------------- 激活/停用

STDMETHODIMP YanTextService::Activate(ITfThreadMgr* threadMgr,
                                      TfClientId clientId) {
  return ActivateEx(threadMgr, clientId, 0);
}

STDMETHODIMP YanTextService::ActivateEx(ITfThreadMgr* threadMgr,
                                        TfClientId clientId, DWORD /*flags*/) {
  try {
    threadMgr_ = threadMgr;
    if (threadMgr_) threadMgr_->AddRef();
    clientId_ = clientId;

    dllDir_ = GetDllDirectory();
    config_ = LoadConfig(dllDir_);
    window_.SetConfig(config_);
    if (!engineLoaded_) {
      // 字典加载失败不算错误：候选为空，拼音仍可回车上屏。
      try {
        engineLoaded_ = engine_.LoadDictionary(dllDir_ + L"yan_dict.tsv");
      } catch (...) {
        engineLoaded_ = false;
      }
    }

    // 注册按键事件：之后宿主的每次按键先问我们吃不吃。
    ITfKeystrokeMgr* keystrokeMgr = nullptr;
    if (threadMgr_ &&
        SUCCEEDED(threadMgr_->QueryInterface(IID_ITfKeystrokeMgr,
                                             reinterpret_cast<void**>(&keystrokeMgr)))) {
      keystrokeMgr->AdviseKeyEventSink(clientId_, static_cast<ITfKeyEventSink*>(this),
                                       TRUE);
      keystrokeMgr->Release();
    }
    // 注册线程管理事件：切窗口时收起候选窗。
    ITfSource* source = nullptr;
    if (threadMgr_ &&
        SUCCEEDED(threadMgr_->QueryInterface(IID_ITfSource,
                                             reinterpret_cast<void**>(&source)))) {
      source->AdviseSink(IID_ITfThreadMgrEventSink,
                         static_cast<ITfThreadMgrEventSink*>(this),
                         &threadMgrSinkCookie_);
      source->Release();
    }
    return S_OK;
  } catch (...) {
    return E_FAIL;
  }
}

STDMETHODIMP YanTextService::Deactivate() {
  try {
    window_.Hide();
    ResetCompositionState();
    if (threadMgr_) {
      ITfKeystrokeMgr* keystrokeMgr = nullptr;
      if (SUCCEEDED(threadMgr_->QueryInterface(
              IID_ITfKeystrokeMgr, reinterpret_cast<void**>(&keystrokeMgr)))) {
        keystrokeMgr->UnadviseKeyEventSink(clientId_);
        keystrokeMgr->Release();
      }
      if (threadMgrSinkCookie_ != TF_INVALID_COOKIE) {
        ITfSource* source = nullptr;
        if (SUCCEEDED(threadMgr_->QueryInterface(
                IID_ITfSource, reinterpret_cast<void**>(&source)))) {
          source->UnadviseSink(threadMgrSinkCookie_);
          source->Release();
        }
        threadMgrSinkCookie_ = TF_INVALID_COOKIE;
      }
    }
    SafeRelease(threadMgr_);
    clientId_ = TF_CLIENTID_NULL;
    return S_OK;
  } catch (...) {
    return E_FAIL;
  }
}

void YanTextService::ResetCompositionState() {
  composing_.clear();
  candidates_.clear();
  selected_ = 0;
  SafeRelease(composition_);
}

// ---------------------------------------------------------------- 按键判定

YanTextService::KeyAction YanTextService::DecideKey(WPARAM wParam) const {
  // Ctrl/Alt 组合键一律放行，不干扰宿主快捷键。
  if (GetKeyState(VK_CONTROL) < 0 || GetKeyState(VK_MENU) < 0) {
    return KeyAction::None;
  }
  const bool letter = wParam >= 'A' && wParam <= 'Z';
  if (!chinese_) return KeyAction::None; // 英文模式直通

  if (composing_.empty()) {
    if (letter) return KeyAction::AppendLetter;
    switch (wParam) {
      case VK_OEM_COMMA:
      case VK_OEM_PERIOD:
      case VK_OEM_1: // ; :
      case VK_OEM_2: // / ?
      case VK_OEM_7: // ' "
        return KeyAction::Punctuation;
      default:
        return KeyAction::None;
    }
  }

  // 组合中
  if (letter) return KeyAction::AppendLetter;
  if (wParam >= '0' && wParam <= '9') return KeyAction::CommitDigit;
  switch (wParam) {
    case VK_SPACE: return KeyAction::CommitSelected;
    case VK_BACK: return KeyAction::Backspace;
    case VK_ESCAPE: return KeyAction::Cancel;
    case VK_RETURN: return KeyAction::CommitRaw;
    case VK_LEFT:
    case VK_RIGHT: return KeyAction::MoveSelection;
    case VK_UP:
    case VK_DOWN:
    case VK_PRIOR:
    case VK_NEXT:
    case VK_OEM_MINUS:
    case VK_OEM_PLUS: return KeyAction::Page;
    case VK_OEM_COMMA:
    case VK_OEM_PERIOD:
    case VK_OEM_1:
    case VK_OEM_2:
    case VK_OEM_7: return KeyAction::Punctuation;
    default: return KeyAction::None;
  }
}

STDMETHODIMP YanTextService::OnSetFocus(BOOL /*foreground*/) { return S_OK; }

STDMETHODIMP YanTextService::OnTestKeyDown(ITfContext* /*context*/,
                                           WPARAM wParam, LPARAM /*lParam*/,
                                           BOOL* eaten) {
  if (!eaten) return E_POINTER;
  try {
    *eaten = DecideKey(wParam) != KeyAction::None ? TRUE : FALSE;
  } catch (...) {
    *eaten = FALSE;
  }
  return S_OK;
}

STDMETHODIMP YanTextService::OnTestKeyUp(ITfContext* /*context*/,
                                         WPARAM /*wParam*/, LPARAM /*lParam*/,
                                         BOOL* eaten) {
  if (!eaten) return E_POINTER;
  *eaten = FALSE; // 抬键不拦截，Shift 切换在 OnKeyUp 里观察即可
  return S_OK;
}

STDMETHODIMP YanTextService::OnKeyDown(ITfContext* context, WPARAM wParam,
                                       LPARAM /*lParam*/, BOOL* eaten) {
  if (!eaten) return E_POINTER;
  *eaten = FALSE;
  try {
    if (wParam == VK_SHIFT || wParam == VK_LSHIFT || wParam == VK_RSHIFT) {
      shiftAlone_ = true;
      return S_OK;
    }
    shiftAlone_ = false;
    KeyAction action = DecideKey(wParam);
    if (action == KeyAction::None) return S_OK;
    *eaten = TRUE;
    ExecuteKey(context, wParam, action);
  } catch (...) {
    *eaten = FALSE; // 出错退化为英文直通
    window_.Hide();
  }
  return S_OK;
}

STDMETHODIMP YanTextService::OnKeyUp(ITfContext* context, WPARAM wParam,
                                     LPARAM /*lParam*/, BOOL* eaten) {
  if (!eaten) return E_POINTER;
  *eaten = FALSE;
  try {
    if ((wParam == VK_SHIFT || wParam == VK_LSHIFT || wParam == VK_RSHIFT) &&
        shiftAlone_) {
      shiftAlone_ = false;
      if (chinese_ && !composing_.empty()) {
        // 切英文前先把拼音原文上屏，不丢字。
        std::wstring raw = composing_;
        composing_.clear();
        candidates_.clear();
        RunEditSession(context, [&](TfEditCookie cookie) {
          EndCompositionWithText(cookie, context, raw);
        });
      }
      chinese_ = !chinese_;
      window_.Hide();
    }
  } catch (...) {
    window_.Hide();
  }
  return S_OK;
}

STDMETHODIMP YanTextService::OnPreservedKey(ITfContext* /*context*/,
                                            REFGUID /*guid*/, BOOL* eaten) {
  if (!eaten) return E_POINTER;
  *eaten = FALSE; // 本版不注册保留键
  return S_OK;
}

// ---------------------------------------------------------------- 按键执行

void YanTextService::RefreshCandidates() {
  candidates_.clear();
  selected_ = 0;
  if (composing_.empty() || !engineLoaded_) return;
  try {
    candidates_ = engine_.Query(composing_, 45);
  } catch (...) {
    candidates_.clear();
  }
}

void YanTextService::ShowCandidateWindow() {
  if (composing_.empty()) {
    window_.Hide();
    return;
  }
  int pageCount = candidates_.empty()
                      ? 1
                      : static_cast<int>((candidates_.size() + kPageSize - 1) /
                                         kPageSize);
  int page = selected_ / kPageSize;
  std::vector<std::wstring> words;
  for (int i = page * kPageSize;
       i < std::min(static_cast<int>(candidates_.size()), (page + 1) * kPageSize);
       ++i) {
    words.push_back(candidates_[i].word);
  }
  window_.Show(caretRect_, composing_, words, selected_ - page * kPageSize,
               chinese_, page, pageCount);
}

void YanTextService::ExecuteKey(ITfContext* context, WPARAM wParam,
                                KeyAction action) {
  switch (action) {
    case KeyAction::AppendLetter: {
      if (composing_.size() >= 32) return; // 拼音串上限，防异常长输入
      composing_.push_back(
          static_cast<wchar_t>(L'a' + static_cast<int>(wParam - 'A')));
      RefreshCandidates();
      std::wstring text = composing_;
      RunEditSession(context, [&](TfEditCookie cookie) {
        if (EnsureComposition(cookie, context)) {
          SetCompositionText(cookie, context, text);
        }
      });
      ShowCandidateWindow();
      break;
    }
    case KeyAction::Backspace: {
      if (!composing_.empty()) composing_.pop_back();
      RefreshCandidates();
      if (composing_.empty()) {
        RunEditSession(context, [&](TfEditCookie cookie) {
          EndCompositionWithText(cookie, context, L"");
        });
        window_.Hide();
      } else {
        std::wstring text = composing_;
        RunEditSession(context, [&](TfEditCookie cookie) {
          SetCompositionText(cookie, context, text);
        });
        ShowCandidateWindow();
      }
      break;
    }
    case KeyAction::Cancel: {
      composing_.clear();
      candidates_.clear();
      RunEditSession(context, [&](TfEditCookie cookie) {
        EndCompositionWithText(cookie, context, L"");
      });
      window_.Hide();
      break;
    }
    case KeyAction::CommitRaw: {
      std::wstring raw = composing_;
      composing_.clear();
      candidates_.clear();
      RunEditSession(context, [&](TfEditCookie cookie) {
        EndCompositionWithText(cookie, context, raw);
      });
      window_.Hide();
      break;
    }
    case KeyAction::CommitSelected:
    case KeyAction::CommitDigit: {
      int index = selected_;
      if (action == KeyAction::CommitDigit) {
        int digit = static_cast<int>(wParam - '0');
        int inPage = digit == 0 ? 9 : digit - 1;
        index = (selected_ / kPageSize) * kPageSize + inPage;
      }
      if (index < 0 || index >= static_cast<int>(candidates_.size())) {
        // 无候选时空格/数字把拼音原文上屏，不吞键。
        std::wstring raw = composing_;
        composing_.clear();
        candidates_.clear();
        RunEditSession(context, [&](TfEditCookie cookie) {
          EndCompositionWithText(cookie, context, raw);
        });
        window_.Hide();
        break;
      }
      Candidate chosen = candidates_[index];
      int consumed = std::clamp(chosen.consumed, 0,
                                static_cast<int>(composing_.size()));
      std::wstring remaining = composing_.substr(consumed);
      composing_ = remaining;
      try {
        if (engineLoaded_) engine_.Learn(chosen.word);
      } catch (...) {
      }
      RunEditSession(context, [&](TfEditCookie cookie) {
        EndCompositionWithText(cookie, context, chosen.word);
        if (!remaining.empty() && EnsureComposition(cookie, context)) {
          SetCompositionText(cookie, context, remaining);
        }
      });
      RefreshCandidates();
      ShowCandidateWindow();
      break;
    }
    case KeyAction::MoveSelection: {
      if (!candidates_.empty()) {
        int delta = wParam == VK_LEFT ? -1 : 1;
        selected_ = std::clamp(selected_ + delta, 0,
                               static_cast<int>(candidates_.size()) - 1);
      }
      ShowCandidateWindow();
      break;
    }
    case KeyAction::Page: {
      if (!candidates_.empty()) {
        int pageCount = static_cast<int>(
            (candidates_.size() + kPageSize - 1) / kPageSize);
        int page = selected_ / kPageSize;
        bool forward = wParam == VK_DOWN || wParam == VK_NEXT ||
                       wParam == VK_OEM_PLUS;
        page = std::clamp(page + (forward ? 1 : -1), 0, pageCount - 1);
        selected_ = page * kPageSize;
      }
      ShowCandidateWindow();
      break;
    }
    case KeyAction::Punctuation: {
      const wchar_t* punct = L"";
      bool shift = GetKeyState(VK_SHIFT) < 0;
      switch (wParam) {
        case VK_OEM_COMMA: punct = L"，"; break;
        case VK_OEM_PERIOD: punct = L"。"; break;
        case VK_OEM_1: punct = shift ? L"：" : L"；"; break;
        case VK_OEM_2: punct = shift ? L"？" : L"、"; break;
        case VK_OEM_7: punct = shift ? L"“" : L"‘"; break;
        default: break;
      }
      std::wstring text;
      if (!candidates_.empty() && selected_ < static_cast<int>(candidates_.size())) {
        text = candidates_[selected_].word; // 先上屏当前候选，再带标点
      } else {
        text = composing_;
      }
      text += punct;
      composing_.clear();
      candidates_.clear();
      RunEditSession(context, [&](TfEditCookie cookie) {
        EndCompositionWithText(cookie, context, text);
      });
      window_.Hide();
      break;
    }
    case KeyAction::None:
      break;
  }
}

// ---------------------------------------------------------------- 组合文本操作
// 以下函数只能在 EditSession 内调用（需要 TfEditCookie）。

bool YanTextService::EnsureComposition(TfEditCookie cookie,
                                       ITfContext* context) {
  if (composition_) return true;
  TF_SELECTION selection = {};
  ULONG fetched = 0;
  if (FAILED(context->GetSelection(cookie, TF_DEFAULT_SELECTION, 1, &selection,
                                   &fetched)) ||
      fetched == 0 || !selection.range) {
    return false;
  }
  ITfContextComposition* contextComposition = nullptr;
  HRESULT hr = context->QueryInterface(
      IID_ITfContextComposition,
      reinterpret_cast<void**>(&contextComposition));
  if (SUCCEEDED(hr) && contextComposition) {
    hr = contextComposition->StartComposition(
        cookie, selection.range, static_cast<ITfCompositionSink*>(this),
        &composition_);
    contextComposition->Release();
  }
  selection.range->Release();
  return SUCCEEDED(hr) && composition_ != nullptr;
}

void YanTextService::SetCompositionText(TfEditCookie cookie,
                                        ITfContext* context,
                                        const std::wstring& text) {
  if (!composition_) return;
  ITfRange* range = nullptr;
  if (FAILED(composition_->GetRange(&range)) || !range) return;
  range->SetText(cookie, 0, text.c_str(), static_cast<LONG>(text.size()));
  // 光标折叠到组合末尾，并记录屏幕位置给候选窗定位。
  ITfRange* caret = nullptr;
  if (SUCCEEDED(range->Clone(&caret)) && caret) {
    caret->Collapse(cookie, TF_ANCHOR_END);
    TF_SELECTION selection = {caret, {TF_AE_NONE, FALSE}};
    context->SetSelection(cookie, 1, &selection);
    UpdateCaretRect(cookie, context, caret);
    caret->Release();
  } else {
    UpdateCaretRect(cookie, context, range);
  }
  range->Release();
}

void YanTextService::EndCompositionWithText(TfEditCookie cookie,
                                            ITfContext* context,
                                            const std::wstring& text) {
  if (composition_) {
    ITfRange* range = nullptr;
    if (SUCCEEDED(composition_->GetRange(&range)) && range) {
      range->SetText(cookie, 0, text.c_str(), static_cast<LONG>(text.size()));
      ITfRange* caret = nullptr;
      if (SUCCEEDED(range->Clone(&caret)) && caret) {
        caret->Collapse(cookie, TF_ANCHOR_END);
        TF_SELECTION selection = {caret, {TF_AE_NONE, FALSE}};
        context->SetSelection(cookie, 1, &selection);
        UpdateCaretRect(cookie, context, caret);
        caret->Release();
      }
      range->Release();
    }
    composition_->EndComposition(cookie);
    SafeRelease(composition_);
    return;
  }
  // 没有组合时（标点直上屏）：写到当前选区，替换选中内容。
  TF_SELECTION selection = {};
  ULONG fetched = 0;
  if (SUCCEEDED(context->GetSelection(cookie, TF_DEFAULT_SELECTION, 1,
                                      &selection, &fetched)) &&
      fetched > 0 && selection.range) {
    selection.range->SetText(cookie, 0, text.c_str(),
                             static_cast<LONG>(text.size()));
    selection.range->Collapse(cookie, TF_ANCHOR_END);
    TF_SELECTION caretSelection = {selection.range, {TF_AE_NONE, FALSE}};
    context->SetSelection(cookie, 1, &caretSelection);
    UpdateCaretRect(cookie, context, selection.range);
    selection.range->Release();
  }
}

void YanTextService::UpdateCaretRect(TfEditCookie cookie, ITfContext* context,
                                     ITfRange* range) {
  ITfContextView* view = nullptr;
  if (FAILED(context->GetActiveView(&view)) || !view) return;
  RECT rect = {};
  BOOL clipped = FALSE;
  if (SUCCEEDED(view->GetTextExt(cookie, range, &rect, &clipped)) &&
      rect.right > rect.left && rect.bottom > rect.top) {
    caretRect_ = rect;
  }
  // 拿不到就保留旧值；候选窗那边还有鼠标位置兜底。
  view->Release();
}

// ---------------------------------------------------------------- 其他 Sink

STDMETHODIMP YanTextService::OnCompositionTerminated(
    TfEditCookie /*cookie*/, ITfComposition* composition) {
  try {
    if (composition_ == composition) {
      SafeRelease(composition_);
      composing_.clear();
      candidates_.clear();
      window_.Hide();
    }
  } catch (...) {
  }
  return S_OK;
}

STDMETHODIMP YanTextService::OnInitDocumentMgr(ITfDocumentMgr*) { return S_OK; }
STDMETHODIMP YanTextService::OnUninitDocumentMgr(ITfDocumentMgr*) { return S_OK; }

STDMETHODIMP YanTextService::OnSetFocus(ITfDocumentMgr* docMgrFocus,
                                        ITfDocumentMgr* /*docMgrPrevFocus*/) {
  try {
    if (!docMgrFocus) {
      // 焦点离开：收起候选窗，丢弃未完成的组合状态（文档里的组合由宿主处理）。
      window_.Hide();
      ResetCompositionState();
    }
  } catch (...) {
  }
  return S_OK;
}

STDMETHODIMP YanTextService::OnPushContext(ITfContext*) { return S_OK; }
STDMETHODIMP YanTextService::OnPopContext(ITfContext*) { return S_OK; }

} // namespace yan

// ---------------------------------------------------------------- 类工厂

namespace {

class ClassFactory final : public IClassFactory {
 public:
  STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (riid == IID_IUnknown || riid == IID_IClassFactory) {
      *ppv = static_cast<IClassFactory*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  STDMETHODIMP_(ULONG) AddRef() override {
    return static_cast<ULONG>(InterlockedIncrement(&refCount_));
  }
  STDMETHODIMP_(ULONG) Release() override {
    LONG count = InterlockedDecrement(&refCount_);
    if (count == 0) delete this;
    return static_cast<ULONG>(count);
  }
  STDMETHODIMP CreateInstance(IUnknown* outer, REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (outer) return CLASS_E_NOAGGREGATION;
    auto* service = new (std::nothrow) yan::YanTextService();
    if (!service) return E_OUTOFMEMORY;
    HRESULT hr = service->QueryInterface(riid, ppv);
    service->Release();
    return hr;
  }
  STDMETHODIMP LockServer(BOOL lock) override {
    if (lock) {
      InterlockedIncrement(&yan::g_lockCount);
    } else {
      InterlockedDecrement(&yan::g_lockCount);
    }
    return S_OK;
  }

 private:
  LONG refCount_ = 1;
};

bool SetRegistryString(HKEY root, const std::wstring& subKey,
                       const wchar_t* valueName, const std::wstring& value) {
  HKEY key = nullptr;
  if (RegCreateKeyExW(root, subKey.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE,
                      KEY_WRITE, nullptr, &key, nullptr) != ERROR_SUCCESS) {
    return false;
  }
  LSTATUS status = RegSetValueExW(
      key, valueName, 0, REG_SZ,
      reinterpret_cast<const BYTE*>(value.c_str()),
      static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
  RegCloseKey(key);
  return status == ERROR_SUCCESS;
}

std::wstring GuidToString(REFGUID guid) {
  wchar_t buffer[64] = {};
  StringFromGUID2(guid, buffer, 64);
  return buffer;
}

std::wstring DllPath() {
  wchar_t path[MAX_PATH] = {};
  HMODULE module = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                              GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(&DllPath), &module)) {
    return L"";
  }
  DWORD len = GetModuleFileNameW(module, path, MAX_PATH);
  return len > 0 && len < MAX_PATH ? std::wstring(path, len) : L"";
}

} // namespace

// ---------------------------------------------------------------- DLL 导出

extern "C" {

STDAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, void** ppv) {
  if (!ppv) return E_POINTER;
  *ppv = nullptr;
  if (rclsid != yan::CLSID_YanTextService) return CLASS_E_CLASSNOTAVAILABLE;
  auto* factory = new (std::nothrow) ClassFactory();
  if (!factory) return E_OUTOFMEMORY;
  HRESULT hr = factory->QueryInterface(riid, ppv);
  factory->Release();
  return hr;
}

STDAPI DllCanUnloadNow() {
  return yan::g_objectCount == 0 && yan::g_lockCount == 0 ? S_OK : S_FALSE;
}

// regsvr32 YanTSF.dll 时调用：写 COM 注册表 + 向 TSF 注册输入法配置。
STDAPI DllRegisterServer() {
  try {
    std::wstring dll = DllPath();
    if (dll.empty()) return E_FAIL;
    std::wstring clsidKey =
        L"CLSID\\" + GuidToString(yan::CLSID_YanTextService);
    if (!SetRegistryString(HKEY_CLASSES_ROOT, clsidKey, nullptr, L"砚 Yan")) {
      return E_FAIL;
    }
    if (!SetRegistryString(HKEY_CLASSES_ROOT, clsidKey + L"\\InprocServer32",
                           nullptr, dll) ||
        !SetRegistryString(HKEY_CLASSES_ROOT, clsidKey + L"\\InprocServer32",
                           L"ThreadingModel", L"Apartment")) {
      return E_FAIL;
    }

    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool needUninit = SUCCEEDED(hr);

    ITfInputProcessorProfileMgr* profileMgr = nullptr;
    hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr,
                          CLSCTX_INPROC_SERVER,
                          IID_ITfInputProcessorProfileMgr,
                          reinterpret_cast<void**>(&profileMgr));
    if (SUCCEEDED(hr) && profileMgr) {
      const wchar_t* desc = L"砚 Yan";
      // 图标路径留空（后续品牌化时指向 DLL 内资源）；语言 zh-CN (0x0804)。
      // RegisterProfile 共 12 个参数：…图标文件/长度/索引、替代 HKL、
      // 首选布局（须为 0）、是否默认启用、标志。
      hr = profileMgr->RegisterProfile(
          yan::CLSID_YanTextService, 0x0804, yan::GUID_YanProfile, desc,
          static_cast<ULONG>(wcslen(desc)), nullptr, 0, 0, nullptr, 0, TRUE,
          0);
      profileMgr->Release();
    }

    if (SUCCEEDED(hr)) {
      ITfCategoryMgr* categoryMgr = nullptr;
      if (SUCCEEDED(CoCreateInstance(CLSID_TF_CategoryMgr, nullptr,
                                     CLSCTX_INPROC_SERVER, IID_ITfCategoryMgr,
                                     reinterpret_cast<void**>(&categoryMgr))) &&
          categoryMgr) {
        // 声明自己是键盘输入法；沉浸式支持让它出现在 Win8+ 的输入法列表里。
        categoryMgr->RegisterCategory(yan::CLSID_YanTextService,
                                      GUID_TFCAT_TIP_KEYBOARD,
                                      yan::CLSID_YanTextService);
        categoryMgr->RegisterCategory(yan::CLSID_YanTextService,
                                      GUID_TFCAT_TIPCAP_IMMERSIVESUPPORT,
                                      yan::CLSID_YanTextService);
        categoryMgr->Release();
      }
    }

    if (needUninit) CoUninitialize();
    return hr;
  } catch (...) {
    return E_FAIL;
  }
}

STDAPI DllUnregisterServer() {
  try {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool needUninit = SUCCEEDED(hr);

    ITfCategoryMgr* categoryMgr = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_TF_CategoryMgr, nullptr,
                                   CLSCTX_INPROC_SERVER, IID_ITfCategoryMgr,
                                   reinterpret_cast<void**>(&categoryMgr))) &&
        categoryMgr) {
      categoryMgr->UnregisterCategory(yan::CLSID_YanTextService,
                                      GUID_TFCAT_TIP_KEYBOARD,
                                      yan::CLSID_YanTextService);
      categoryMgr->UnregisterCategory(yan::CLSID_YanTextService,
                                      GUID_TFCAT_TIPCAP_IMMERSIVESUPPORT,
                                      yan::CLSID_YanTextService);
      categoryMgr->Release();
    }

    ITfInputProcessorProfileMgr* profileMgr = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr,
                                   CLSCTX_INPROC_SERVER,
                                   IID_ITfInputProcessorProfileMgr,
                                   reinterpret_cast<void**>(&profileMgr))) &&
        profileMgr) {
      profileMgr->UnregisterProfile(yan::CLSID_YanTextService, 0x0804,
                                    yan::GUID_YanProfile, 0);
      profileMgr->Release();
    }

    if (needUninit) CoUninitialize();

    std::wstring clsidKey =
        L"CLSID\\" + GuidToString(yan::CLSID_YanTextService);
    RegDeleteTreeW(HKEY_CLASSES_ROOT, clsidKey.c_str());
    return S_OK;
  } catch (...) {
    return E_FAIL;
  }
}

BOOL WINAPI DllMain(HINSTANCE /*instance*/, DWORD reason, LPVOID /*reserved*/) {
  // 不在 DllMain 里做任何重活（加载引擎、起 GDI+ 都在 Activate 时做），
  // 避免加载器锁死锁。
  (void)reason;
  return TRUE;
}

} // extern "C"

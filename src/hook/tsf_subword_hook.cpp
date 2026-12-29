#include "tsf_subword_hook.h"
#include "hook_state.h"
#include "saeot_hook_api.h"
#include "../common/saeot_ide_bridge.h"
#include "../common/saeot_process_probe.h"

#include <msctf.h>
#include <algorithm>
#include <atomic>
#include <cstring>

namespace saeot::hook {

namespace {

using FnDefWindowProcW = LRESULT(WINAPI*)(HWND, UINT, WPARAM, LPARAM);
using FnTfGetThreadMgr = HRESULT(WINAPI*)(ITfThreadMgr** pptim);

FnDefWindowProcW  g_origDefWindowProcW   = nullptr;
void*             g_targetDefWindowProcW = nullptr;
std::atomic<bool> g_tsfHookInstalled{ false };
std::atomic<bool> g_ownsDefProcHook{ false };
UINT              g_wmTsfQuery = 0;

// Dynamic Win32 TlsAlloc slot (NEVER uses C++ thread_local / static PE .tls!) storing
// per-thread (TfClientId + 1) once ITfThreadMgr::ActivateEx succeeds on that UI thread.
DWORD g_tsfClientTlsSlot = TLS_OUT_OF_INDEXES;

class ReadOnlyTsfLineSession final : public ITfEditSession {
public:
    ReadOnlyTsfLineSession(ITfContext* ctx, SaeotTsfReadIpc* ipc) noexcept
        : m_ctx(ctx), m_ipc(ipc) {}

    STDMETHODIMP QueryInterface(REFIID riid, void** ppvObj) override {
        if (!ppvObj) return E_INVALIDARG;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfEditSession)) {
            *ppvObj = static_cast<ITfEditSession*>(this);
            AddRef();
            return S_OK;
        }
        *ppvObj = nullptr;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override  { return static_cast<ULONG>(InterlockedIncrement(&m_ref)); }
    STDMETHODIMP_(ULONG) Release() override { return static_cast<ULONG>(InterlockedDecrement(&m_ref)); }

    STDMETHODIMP DoEditSession(TfEditCookie ec) override {
        if (!m_ctx || !m_ipc) return E_FAIL;

        TF_SELECTION sel{};
        ULONG fetched = 0;
        if (FAILED(m_ctx->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &sel, &fetched)) || fetched == 0 || !sel.range) {
            return E_FAIL;
        }

        ITfRange* selRange = sel.range;
        HRESULT hrRes = E_FAIL;

        wchar_t selBuf[2048]{};
        ULONG selRead = 0;
        bool hasSelLen = false;
        if (SUCCEEDED(selRange->GetText(ec, 0, selBuf, _countof(selBuf) - 1u, &selRead))) {
            hasSelLen = true;
        }

        ITfRange* preRange  = nullptr;
        ITfRange* postRange = nullptr;
        if (SUCCEEDED(selRange->Clone(&preRange)) && preRange &&
            SUCCEEDED(selRange->Clone(&postRange)) && postRange)
        {
            preRange->Collapse(ec, TF_ANCHOR_START);
            LONG shiftedPre = 0;
            preRange->ShiftStart(ec, -512, &shiftedPre, nullptr);

            postRange->Collapse(ec, TF_ANCHOR_END);
            LONG shiftedPost = 0;
            postRange->ShiftEnd(ec, 512, &shiftedPost, nullptr);

            wchar_t preBuf[520]{};
            ULONG preRead = 0;
            preRange->GetText(ec, 0, preBuf, 512u, &preRead);

            wchar_t postBuf[520]{};
            ULONG postRead = 0;
            postRange->GetText(ec, 0, postBuf, 512u, &postRead);

            if (hasSelLen || preRead > 0 || postRead > 0) {
                size_t linePreStart = 0;
                for (size_t i = preRead; i > 0; --i) {
                    if (preBuf[i - 1u] == L'\n' || preBuf[i - 1u] == L'\r') {
                        linePreStart = i;
                        break;
                    }
                }
                const size_t preKeep = (preRead > linePreStart) ? (preRead - linePreStart) : 0u;

                size_t postKeep = postRead;
                for (size_t i = 0; i < postRead; ++i) {
                    if (postBuf[i] == L'\n' || postBuf[i] == L'\r') {
                        postKeep = i;
                        break;
                    }
                }

                const size_t maxBuf = _countof(m_ipc->text) - 1u;
                size_t outLen = 0;
                const size_t copyPre = std::min<size_t>(preKeep, maxBuf);
                if (copyPre > 0) {
                    std::wmemcpy(m_ipc->text, preBuf + linePreStart, copyPre);
                    outLen += copyPre;
                }
                const size_t selStartIdx = outLen;
                const size_t copySel = std::min<size_t>(selRead, maxBuf - outLen);
                if (copySel > 0) {
                    std::wmemcpy(m_ipc->text + outLen, selBuf, copySel);
                    outLen += copySel;
                }
                const size_t selEndIdx = outLen;
                const size_t copyPost = std::min<size_t>(postKeep, maxBuf - outLen);
                if (copyPost > 0) {
                    std::wmemcpy(m_ipc->text + outLen, postBuf, copyPost);
                    outLen += copyPost;
                }
                m_ipc->text[outLen] = L'\0';
                m_ipc->textLen      = static_cast<uint32_t>(outLen);
                m_ipc->selStart     = static_cast<uint32_t>(selStartIdx);
                m_ipc->selEnd       = static_cast<uint32_t>(selEndIdx);
                m_ipc->resultOk     = 1;
                hrRes = S_OK;
            }
        }

        if (preRange)  preRange->Release();
        if (postRange) postRange->Release();
        selRange->Release();
        return hrRes;
    }

private:
    volatile LONG    m_ref = 1;
    ITfContext*      m_ctx = nullptr;
    SaeotTsfReadIpc* m_ipc = nullptr;
};

void ExecuteTsfReadOnUiThread(LONG reqSeq) noexcept {
    HMODULE hMsctf = GetModuleHandleW(L"msctf.dll");
    if (!hMsctf) return;
    auto pGetThreadMgr = reinterpret_cast<FnTfGetThreadMgr>(GetProcAddress(hMsctf, "TF_GetThreadMgr"));
    if (!pGetThreadMgr) return;

    SaeotTsfReadIpc* ipc = nullptr;
    HANDLE hMap = CreateOrOpenTsfReadIpcMapping(/*createIfMissing=*/false, &ipc);
    if (!hMap || !ipc) return;

    if (ipc->magic == kTsfReadIpcMagic &&
        ipc->targetPid == static_cast<LONG>(GetCurrentProcessId()) &&
        ipc->requestSeq == reqSeq)
    {
        ipc->resultOk   = 0;
        ipc->isPassword = 0;
        ipc->textLen    = 0;
        ipc->selStart   = 0;
        ipc->selEnd     = 0;
        ipc->text[0]    = L'\0';

        ITfThreadMgr* pTm = nullptr;
        if (SUCCEEDED(pGetThreadMgr(&pTm)) && pTm) {
            TfClientId cid = TF_CLIENTID_NULL;
            if (g_tsfClientTlsSlot != TLS_OUT_OF_INDEXES) {
                uintptr_t raw = reinterpret_cast<uintptr_t>(TlsGetValue(g_tsfClientTlsSlot));
                if (raw != 0) cid = static_cast<TfClientId>(raw - 1u);
            }
            if (cid == TF_CLIENTID_NULL) {
                ITfThreadMgrEx* pTmEx = nullptr;
                if (SUCCEEDED(pTm->QueryInterface(IID_PPV_ARGS(&pTmEx))) && pTmEx) {
                    pTmEx->ActivateEx(&cid, TF_TMAE_NOACTIVATEKEYBOARDLAYOUT);
                    pTmEx->Release();
                } else {
                    pTm->Activate(&cid);
                }
                if (cid != TF_CLIENTID_NULL && g_tsfClientTlsSlot != TLS_OUT_OF_INDEXES) {
                    TlsSetValue(g_tsfClientTlsSlot, reinterpret_cast<LPVOID>(static_cast<uintptr_t>(cid) + 1u));
                }
            }

            if (cid != TF_CLIENTID_NULL) {
                ITfDocumentMgr* pDim = nullptr;
                if (SUCCEEDED(pTm->GetFocus(&pDim)) && pDim) {
                    ITfContext* pCtx = nullptr;
                    if (SUCCEEDED(pDim->GetTop(&pCtx)) && pCtx) {
                        ReadOnlyTsfLineSession session(pCtx, ipc);
                        HRESULT hrSess = E_FAIL;
                        pCtx->RequestEditSession(cid, &session, TF_ES_SYNC | TF_ES_READ, &hrSess);
                        pCtx->Release();
                    }
                    pDim->Release();
                }
            }
            pTm->Release();
        }
        InterlockedExchange(&ipc->responseSeq, reqSeq);
    }

    CloseTsfReadIpcMapping(hMap, ipc);
}

void ExecuteTsfReadSehSafe(LONG reqSeq) noexcept {
    __try {
        ExecuteTsfReadOnUiThread(reqSeq);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        // Never allow a TSF query to disturb the host editor!
    }
}

LRESULT WINAPI Hook_TsfDefWindowProcW(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    if (IsHookProcessTerminating()) {
        return g_origDefWindowProcW(hwnd, uMsg, wParam, lParam);
    }
    if (HandleTsfSubwordQueryMessage(uMsg, wParam)) {
        return 1;
    }
    return g_origDefWindowProcW(hwnd, uMsg, wParam, lParam);
}

} // namespace

bool HandleTsfSubwordQueryMessage(UINT msg, WPARAM wParam) noexcept {
    if (g_wmTsfQuery == 0 || msg != g_wmTsfQuery) return false;
    if (!g_tsfHookInstalled.load(std::memory_order_acquire)) return false;
    LastErrorGuard errGuard;
    ExecuteTsfReadSehSafe(static_cast<LONG>(wParam));
    return true;
}

bool InstallTsfSubwordHook(bool titlebarDefProcHookActive) {
    if (g_tsfHookInstalled.load(std::memory_order_acquire)) return true;

    const std::wstring procLower = GetCurrentProcessNameLower();
    if (!IsElectronOrMonacoProcessName(procLower)) {
        return false;
    }

    g_wmTsfQuery = RegisterWindowMessageW(kTsfReadQueryMessageName);
    if (g_wmTsfQuery == 0) return false;

    if (g_tsfClientTlsSlot == TLS_OUT_OF_INDEXES) {
        g_tsfClientTlsSlot = TlsAlloc();
    }

    if (!titlebarDefProcHookActive) {
        HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
        if (!hUser32) return false;
        g_targetDefWindowProcW = reinterpret_cast<void*>(GetProcAddress(hUser32, "DefWindowProcW"));
        if (!g_targetDefWindowProcW) return false;
        if (MH_CreateHook(g_targetDefWindowProcW, reinterpret_cast<void*>(&Hook_TsfDefWindowProcW),
                          reinterpret_cast<void**>(&g_origDefWindowProcW)) != MH_OK) {
            g_targetDefWindowProcW = nullptr;
            return false;
        }
        MH_QueueEnableHook(g_targetDefWindowProcW);
        g_ownsDefProcHook.store(true, std::memory_order_release);
    }

    g_tsfHookInstalled.store(true, std::memory_order_release);
    return true;
}

void UninstallTsfSubwordHook() {
    if (!g_tsfHookInstalled.exchange(false, std::memory_order_acq_rel)) return;
    if (g_ownsDefProcHook.exchange(false, std::memory_order_acq_rel) && g_targetDefWindowProcW) {
        MH_DisableHook(g_targetDefWindowProcW);
        MH_RemoveHook(g_targetDefWindowProcW);
        g_targetDefWindowProcW = nullptr;
        g_origDefWindowProcW   = nullptr;
    }
    if (g_tsfClientTlsSlot != TLS_OUT_OF_INDEXES) {
        TlsFree(g_tsfClientTlsSlot);
        g_tsfClientTlsSlot = TLS_OUT_OF_INDEXES;
    }
}

bool IsTsfSubwordHookInstalled() noexcept {
    return g_tsfHookInstalled.load(std::memory_order_acquire);
}

} // namespace saeot::hook

// The only code that changes files: moving desktop items to the Recycle Bin, deleting them, and
// bringing recycled ones back. Uses the Shell's IFileOperation, the same engine Explorer uses, with
// its UI turned off. The app checks each item first; this does exactly what it is told and no more.

#undef WIN32_LEAN_AND_MEAN

#include "api.h"

#include <windows.h>
#include <shobjidl.h>
#include <shlobj.h>

#include <string>

namespace {

struct ComScope {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ~ComScope() { if (SUCCEEDED(hr)) CoUninitialize(); }
};

typedef void(__stdcall* RdDeleteCb)(int index, int hr, const wchar_t* recycledPath);

// Hears, item by item, what the operation did, and where a recycled item ended up.
struct Sink : IFileOperationProgressSink {
    LONG refs = 1;
    RdDeleteCb cb = nullptr;
    int current = -1;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (riid == IID_IUnknown || riid == __uuidof(IFileOperationProgressSink)) { *ppv = this; AddRef(); return S_OK; }
        *ppv = nullptr; return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override { LONG r = InterlockedDecrement(&refs); if (!r) delete this; return r; }
    HRESULT STDMETHODCALLTYPE StartOperations() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE FinishOperations(HRESULT) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PreRenameItem(DWORD, IShellItem*, LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PostRenameItem(DWORD, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PreMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PostMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PreCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PostCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PreDeleteItem(DWORD, IShellItem*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PostDeleteItem(DWORD, IShellItem*, HRESULT hr, IShellItem* created) override {
        std::wstring where;
        if (created) {
            wchar_t* s = nullptr;
            if (SUCCEEDED(created->GetDisplayName(SIGDN_FILESYSPATH, &s)) && s) { where = s; CoTaskMemFree(s); }
        }
        if (cb) cb(current, int(hr), where.c_str());
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE PreNewItem(DWORD, IShellItem*, LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PostNewItem(DWORD, IShellItem*, LPCWSTR, LPCWSTR, DWORD, HRESULT, IShellItem*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE UpdateProgress(UINT, UINT) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE ResetTimer() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PauseTimer() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE ResumeTimer() override { return S_OK; }
};

constexpr DWORD kQuiet = FOF_NO_UI | FOFX_EARLYFAILURE;

}

// Deletes one item: to the Recycle Bin when recycle is set, otherwise for good. One item per
// operation, so a refusal on one never stops the rest, and the callback knows which it was.
// Reports the outcome through cb: an HRESULT, and the item's path in the Recycle Bin if it went there.
RD_API int rd_delete_item(int index, const wchar_t* path, int recycle, RdDeleteCb cb) {
    if (!path || !*path) return 0;
    ComScope com;
    IFileOperation* op = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&op)))) return 0;
    // Never a permanent delete in disguise: when an item can't be recycled (too big, a drive with no
    // Recycle Bin), the Shell would delete it outright if confirmations were off. So recycling keeps
    // them on, with FOF_WANTNUKEWARNING, and Windows asks the user first. Ordinary recycling stays
    // silent unless the user turned on Recycle Bin confirmations themselves.
    DWORD flags = recycle
        ? (FOF_SILENT | FOF_NOERRORUI | FOF_NOCONFIRMMKDIR | FOF_ALLOWUNDO | FOF_WANTNUKEWARNING | FOFX_RECYCLEONDELETE | FOFX_EARLYFAILURE)
        : kQuiet;
    op->SetOperationFlags(flags);
    IShellItem* item = nullptr;
    HRESULT hr = SHCreateItemFromParsingName(path, nullptr, IID_PPV_ARGS(&item));
    int ok = 0;
    if (SUCCEEDED(hr)) {
        Sink* sink = new Sink();
        sink->cb = cb; sink->current = index;
        hr = op->DeleteItem(item, sink);
        if (SUCCEEDED(hr)) hr = op->PerformOperations();
        BOOL aborted = FALSE;
        op->GetAnyOperationsAborted(&aborted);
        ok = SUCCEEDED(hr) && !aborted;
        sink->Release();
        item->Release();
    }
    op->Release();
    return ok;
}

// Brings a recycled item back: moves it from the Recycle Bin to its folder, under its old name.
RD_API int rd_restore_item(const wchar_t* recycledPath, const wchar_t* folder, const wchar_t* name) {
    if (!recycledPath || !folder || !name) return 0;
    ComScope com;
    IFileOperation* op = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&op)))) return 0;
    op->SetOperationFlags(kQuiet);
    IShellItem* src = nullptr;
    IShellItem* dst = nullptr;
    int ok = 0;
    if (SUCCEEDED(SHCreateItemFromParsingName(recycledPath, nullptr, IID_PPV_ARGS(&src))) &&
        SUCCEEDED(SHCreateItemFromParsingName(folder, nullptr, IID_PPV_ARGS(&dst)))) {
        HRESULT hr = op->MoveItem(src, dst, name, nullptr);
        if (SUCCEEDED(hr)) hr = op->PerformOperations();
        BOOL aborted = FALSE;
        op->GetAnyOperationsAborted(&aborted);
        ok = SUCCEEDED(hr) && !aborted;
    }
    if (src) src->Release();
    if (dst) dst->Release();
    op->Release();
    return ok;
}

// What's on the real desktop, and where: read through the Shell's documented automation objects
// (ShellWindows, the desktop's top-level browser, its active view), never Explorer's memory.
// Also the icon pictures, and moving icons for Tidy up. Nothing here changes a file.

// The Shell automation headers need the OLE declarations that WIN32_LEAN_AND_MEAN leaves out.
#undef WIN32_LEAN_AND_MEAN

#include "api.h"

#include <windows.h>
#include <shlobj.h>
#include <exdisp.h>
#include <shlguid.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <commoncontrols.h>
#include <shlwapi.h>

#include <string>
#include <vector>

#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shlwapi.lib")

namespace {

template <class T>
struct Com {
    T* p = nullptr;
    Com() = default;
    Com(const Com&) = delete;
    Com& operator=(const Com&) = delete;
    ~Com() { if (p) p->Release(); }
    T** operator&() { return &p; }
    T* operator->() const { return p; }
};

// Initializes COM for the calling thread when it has not been, and undoes only what it did.
struct ComScope {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ~ComScope() { if (SUCCEEDED(hr)) CoUninitialize(); }
};

HRESULT DesktopFolderView(IFolderView2** view) {
    Com<IShellWindows> windows;
    HRESULT hr = CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&windows));
    if (FAILED(hr)) return hr;
    VARIANT location{};
    location.vt = VT_I4;
    location.lVal = CSIDL_DESKTOP;
    VARIANT root{};
    long hwnd = 0;
    Com<IDispatch> dispatch;
    hr = windows->FindWindowSW(&location, &root, SWC_DESKTOP, &hwnd, SWFO_NEEDDISPATCH, &dispatch);
    if (hr != S_OK) return FAILED(hr) ? hr : E_FAIL;
    Com<IServiceProvider> provider;
    if (FAILED(hr = dispatch->QueryInterface(IID_PPV_ARGS(&provider)))) return hr;
    Com<IShellBrowser> browser;
    if (FAILED(hr = provider->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&browser)))) return hr;
    Com<IShellView> shellView;
    if (FAILED(hr = browser->QueryActiveShellView(&shellView))) return hr;
    return shellView->QueryInterface(IID_PPV_ARGS(view));
}

// The list view that draws the icons: item positions are in its client coordinates.
HWND DesktopListView() {
    HWND found = nullptr;
    EnumWindows([](HWND top, LPARAM p) -> BOOL {
        if (HWND def = FindWindowExW(top, nullptr, L"SHELLDLL_DefView", nullptr)) {
            if (HWND lv = FindWindowExW(def, nullptr, L"SysListView32", nullptr)) { *reinterpret_cast<HWND*>(p) = lv; return FALSE; }
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&found));
    return found;
}

std::wstring ItemName(IFolderView2* view, PCITEMID_CHILD child, SHGDNF how) {
    Com<IShellFolder> folder;
    if (FAILED(view->GetFolder(IID_PPV_ARGS(&folder)))) return {};
    STRRET sr{};
    if (FAILED(folder->GetDisplayNameOf(child, how, &sr))) return {};
    wchar_t* s = nullptr;
    if (FAILED(StrRetToStrW(&sr, child, &s)) || !s) return {};
    std::wstring out = s;
    CoTaskMemFree(s);
    return out;
}

// A DIB section a picture can be drawn into, read back as premultiplied BGRA, top row first.
struct Dib {
    HDC dc = nullptr;
    HBITMAP bmp = nullptr, old = nullptr;
    uint32_t* bits = nullptr;
    int w = 0, h = 0;
    Dib(int w_, int h_) : w(w_), h(h_) {
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;
        bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
        dc = CreateCompatibleDC(nullptr);
        bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, reinterpret_cast<void**>(&bits), nullptr, 0);
        if (bmp) old = static_cast<HBITMAP>(SelectObject(dc, bmp));
    }
    ~Dib() { if (old) SelectObject(dc, old); if (bmp) DeleteObject(bmp); if (dc) DeleteDC(dc); }
};

// Copies an HBITMAP from the Shell, keeping its alpha. A picture with no alpha at all is opaque.
bool CopyBitmap(HBITMAP src, uint32_t* out, int cap, int* w, int* h) {
    BITMAP bm{};
    if (!GetObjectW(src, sizeof bm, &bm) || bm.bmWidth <= 0 || bm.bmHeight <= 0 || bm.bmWidth * bm.bmHeight > cap) return false;
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = bm.bmWidth; bi.bmiHeader.biHeight = -bm.bmHeight;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    HDC dc = GetDC(nullptr);
    int lines = GetDIBits(dc, src, 0, bm.bmHeight, out, &bi, DIB_RGB_COLORS);
    ReleaseDC(nullptr, dc);
    if (lines != bm.bmHeight) return false;
    int n = bm.bmWidth * bm.bmHeight;
    bool anyAlpha = false;
    for (int i = 0; i < n && !anyAlpha; ++i) anyAlpha = (out[i] >> 24) != 0;
    if (!anyAlpha) for (int i = 0; i < n; ++i) out[i] |= 0xff000000u;
    *w = bm.bmWidth; *h = bm.bmHeight;
    return true;
}

}

// Reports every item on the desktop: its parsing path (a file path, or ::{GUID} for things like
// This PC), the name Explorer shows, and its position. info gets the spacing, icon size, the list
// view's screen origin and the view's folder flags.
RD_API int rd_desktop_read(RdDesktopItemCb cb, int* info) {
    if (!cb || !info) return -1;
    ComScope com;
    Com<IFolderView2> view;
    if (FAILED(DesktopFolderView(&view))) return -1;
    int count = 0;
    POINT spacing{};
    FOLDERVIEWMODE mode{};
    int iconSize = 0;
    DWORD flags = 0;
    if (FAILED(view->ItemCount(SVGIO_ALLVIEW, &count)) || FAILED(view->GetSpacing(&spacing)) ||
        FAILED(view->GetViewModeAndIconSize(&mode, &iconSize)))
        return -1;
    view->GetCurrentFolderFlags(&flags);
    POINT origin{};
    if (HWND lv = DesktopListView()) ClientToScreen(lv, &origin);
    info[0] = spacing.x; info[1] = spacing.y; info[2] = iconSize;
    info[3] = origin.x; info[4] = origin.y; info[5] = int(flags);
    int reported = 0;
    for (int i = 0; i < count; ++i) {
        PITEMID_CHILD item = nullptr;
        if (FAILED(view->Item(i, &item))) continue;
        POINT pos{};
        if (SUCCEEDED(view->GetItemPosition(item, &pos))) {
            std::wstring path = ItemName(view.p, item, SHGDN_FORPARSING);
            std::wstring name = ItemName(view.p, item, SHGDN_NORMAL);
            cb(path.c_str(), name.c_str(), pos.x, pos.y);
            ++reported;
        }
        CoTaskMemFree(item);
    }
    return reported;
}

// Explorer's own folder flags for the desktop: FWF_AUTOARRANGE (1) and FWF_SNAPTOGRID (4) matter to Tidy up.
RD_API int rd_desktop_flags() {
    ComScope com;
    Com<IFolderView2> view;
    if (FAILED(DesktopFolderView(&view))) return -1;
    DWORD flags = 0;
    if (FAILED(view->GetCurrentFolderFlags(&flags))) return -1;
    return int(flags);
}

// Moves icons, by parsing path, to positions in the list view's client coordinates. Only the icons
// move: no file is touched. Returns how many were placed.
RD_API int rd_desktop_set_positions(const wchar_t* const* paths, const int* xy, int n) {
    if (!paths || !xy || n < 0) return -1;
    ComScope com;
    Com<IFolderView2> view;
    if (FAILED(DesktopFolderView(&view))) return -1;
    int count = 0;
    if (FAILED(view->ItemCount(SVGIO_ALLVIEW, &count))) return -1;
    std::vector<PITEMID_CHILD> items;
    std::vector<POINT> points;
    for (int i = 0; i < count; ++i) {
        PITEMID_CHILD item = nullptr;
        if (FAILED(view->Item(i, &item))) continue;
        std::wstring path = ItemName(view.p, item, SHGDN_FORPARSING);
        int match = -1;
        for (int k = 0; k < n; ++k) if (paths[k] && _wcsicmp(paths[k], path.c_str()) == 0) { match = k; break; }
        if (match < 0) { CoTaskMemFree(item); continue; }
        items.push_back(item);
        points.push_back(POINT{ xy[match * 2], xy[match * 2 + 1] });
    }
    int placed = 0;
    if (!items.empty()) {
        HRESULT hr = view->SelectAndPositionItems(UINT(items.size()), const_cast<PCUITEMID_CHILD*>(items.data()), points.data(), SVSI_POSITIONITEM);
        if (SUCCEEDED(hr)) placed = int(items.size());
        view->SelectItem(-1, SVSI_DESELECTOTHERS);
    }
    for (PITEMID_CHILD it : items) CoTaskMemFree(it);
    return placed;
}

// The picture Explorer would show for a real item: a thumbnail if it has one, else its icon.
RD_API int rd_shell_image(const wchar_t* path, int size, int iconOnly, uint32_t* out, int cap, int* w, int* h) {
    if (!path || !out || !w || !h || size <= 0) return 0;
    ComScope com;
    Com<IShellItemImageFactory> factory;
    if (FAILED(SHCreateItemFromParsingName(path, nullptr, IID_PPV_ARGS(&factory)))) return 0;
    HBITMAP bmp = nullptr;
    SIIGBF f = SIIGBF_BIGGERSIZEOK | (iconOnly ? SIIGBF_ICONONLY : SIIGBF_RESIZETOFIT);
    if (FAILED(factory->GetImage(SIZE{ size, size }, f, &bmp)) || !bmp) return 0;
    bool ok = CopyBitmap(bmp, out, cap, w, h);
    DeleteObject(bmp);
    return ok ? 1 : 0;
}

// The icon for a kind of file that doesn't exist, from its name alone: used for the sample mess.
RD_API int rd_type_icon(const wchar_t* name, int isFolder, int size, uint32_t* out) {
    if (!name || !out || size <= 0) return 0;
    ComScope com;
    SHFILEINFOW fi{};
    DWORD attr = isFolder ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
    if (!SHGetFileInfoW(name, attr, &fi, sizeof fi, SHGFI_SYSICONINDEX | SHGFI_USEFILEATTRIBUTES)) return 0;
    Com<IImageList> list;
    if (FAILED(SHGetImageList(size > 48 ? SHIL_JUMBO : SHIL_EXTRALARGE, IID_PPV_ARGS(&list)))) return 0;
    HICON icon = nullptr;
    if (FAILED(list->GetIcon(fi.iIcon, ILD_TRANSPARENT, &icon)) || !icon) return 0;
    Dib dib(size, size);
    bool ok = false;
    if (dib.bits) {
        std::memset(dib.bits, 0, size_t(size) * size * 4);
        ok = DrawIconEx(dib.dc, 0, 0, icon, size, size, 0, nullptr, DI_NORMAL) != 0;
        GdiFlush();
        if (ok) std::memcpy(out, dib.bits, size_t(size) * size * 4);
    }
    DestroyIcon(icon);
    return ok ? 1 : 0;
}

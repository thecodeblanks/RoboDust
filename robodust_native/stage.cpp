// The floor: a full-screen window just above the desktop's own icons and below every other window.
// It shows the wallpaper and the moving pictures of the icons, so the real ones beneath it never move.
// Plays the part of StageView in App.swift from RoboDust for macOS by Raufan (github.com/muhraufan/robodust, MIT).

#include "api.h"
#include "audio.h"
#include "cat.h"
#include "renderer.h"
#include "sim.h"

#include <windows.h>
#include <windowsx.h>
#include <dcomp.h>
#include <dwmapi.h>
#include <dxgi1_2.h>

#include <condition_variable>
#include <cstring>
#include <mutex>
#include <thread>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dcomp.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "xaudio2.lib")

namespace {

struct Stage {
    // Set up by rd_start, owned by the stage thread afterwards.
    RdStart cfg{};
    std::vector<DesktopEntry> entries;
    std::vector<V3> colors;
    std::vector<bool> protectedFlags;
    Image wall, logo;
    std::vector<Image> icons, labels;

    std::thread thread;
    std::mutex m;                       // guards sim, and everything the app reads
    std::condition_variable readyCv;
    bool ready = false, ok = false;
    std::atomic<bool> quit{ false };

    HWND hwnd = nullptr, host = nullptr, zAbove = nullptr, zBelow = nullptr;
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<IDXGISwapChain1> swap;
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<IDCompositionDevice> dcomp;
    ComPtr<IDCompositionTarget> target;
    ComPtr<IDCompositionVisual> visual;
    Renderer renderer;
    std::unique_ptr<Sim> sim;
    Synth synth;

    // Pointer.
    Item* grabbed = nullptr;
    V2 lastDrag, dragVel;
    bool finished = false;
    float fade = 1;

    V2 toPts(int x, int y) const { return V2(float(x) / cfg.scale, float(y) / cfg.scale); }
};

Stage* g_stage = nullptr;
std::mutex g_api;                       // one run at a time

HWND FindDesktopHost() {
    HWND progman = FindWindowW(L"Progman", nullptr);
    if (!progman) return nullptr;
    DWORD_PTR r;
    SendMessageTimeoutW(progman, 0x052C, 0, 0, SMTO_NORMAL, 1000, &r);
    HWND host = nullptr;
    EnumWindows([](HWND top, LPARAM p) -> BOOL {
        if (FindWindowExW(top, nullptr, L"SHELLDLL_DefView", nullptr)) *reinterpret_cast<HWND*>(p) = top;
        return TRUE;
    }, reinterpret_cast<LPARAM>(&host));
    return host ? host : progman;
}

// Other programs' windows, for the cat to hide under. Only their outlines, in stage points.
std::vector<RectF> VisibleWindows(Stage* s) {
    struct Ctx { Stage* s; std::vector<RectF> out; } c{ s, {} };
    EnumWindows([](HWND w, LPARAM p) -> BOOL {
        Ctx& c = *reinterpret_cast<Ctx*>(p);
        if (w == c.s->hwnd || !IsWindowVisible(w) || IsIconic(w)) return TRUE;
        LONG_PTR ex = GetWindowLongPtrW(w, GWL_EXSTYLE), st = GetWindowLongPtrW(w, GWL_STYLE);
        if ((ex & WS_EX_TOOLWINDOW) || !(st & WS_CAPTION)) return TRUE;
        int cloaked = 0;
        DwmGetWindowAttribute(w, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
        if (cloaked) return TRUE;
        RECT r;
        if (FAILED(DwmGetWindowAttribute(w, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof r))) GetWindowRect(w, &r);
        const RdStart& g = c.s->cfg;
        V2 a = c.s->toPts(r.left - g.monX, r.top - g.monY), b = c.s->toPts(r.right - g.monX, r.bottom - g.monY);
        c.out.push_back({ a.x, a.y, b.x, b.y });
        return TRUE;
    }, reinterpret_cast<LPARAM>(&c));
    return c.out;
}

void PlaceAboveDesktop(Stage* s) {
    if (!s->host) return;
    if (GetWindow(s->hwnd, GW_HWNDPREV) != s->zAbove || GetWindow(s->hwnd, GW_HWNDNEXT) != s->zBelow) {
        SetWindowPos(s->hwnd, s->host, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        s->zAbove = GetWindow(s->hwnd, GW_HWNDPREV);
        s->zBelow = GetWindow(s->hwnd, GW_HWNDNEXT);
    }
}

LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    Stage* s = g_stage;
    switch (msg) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_NCHITTEST: return HTCLIENT;
    case WM_SETCURSOR: SetCursor(LoadCursorW(nullptr, IDC_ARROW)); return TRUE;
    case WM_LBUTTONDOWN:
        if (s) {
            SetCapture(h);
            // The keyboard (Esc, Space) stays with the control panel.
            if (s->cfg.panel) SetForegroundWindow(static_cast<HWND>(s->cfg.panel));
            std::lock_guard<std::mutex> g(s->m);
            Sim* sim = s->sim.get();
            if (!sim) return 0;
            V2 p = s->toPts(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            if (sim->cat && sim->cat->hit(p, *sim)) { sim->cat->pickUp(*sim); return 0; }
            if (sim->hitRobot(p)) { sim->pickUp(); sim->picked = true; return 0; }
            if (Item* it = sim->hitItem(p); it && !it->icon.ingesting) {
                s->grabbed = it; it->grabbed = true; s->lastDrag = p; s->dragVel = V2(0, 0);
            }
        }
        return 0;
    case WM_MOUSEMOVE:
        if (s && (wp & MK_LBUTTON)) {
            std::lock_guard<std::mutex> g(s->m);
            Sim* sim = s->sim.get();
            if (!sim) return 0;
            V2 p = s->toPts(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            if (sim->cat && sim->cat->picked) { sim->cat->dragTo(p, *sim); return 0; }
            if (sim->picked) { sim->dragRobotTo(p); return 0; }
            if (Item* it = s->grabbed) {
                it->icon.pos = p;
                s->dragVel = s->dragVel * 0.6f + (p - s->lastDrag) * 60 * 0.4f;
                s->lastDrag = p;
            }
        }
        return 0;
    case WM_LBUTTONUP:
    case WM_CAPTURECHANGED:
        if (s) {
            if (msg == WM_LBUTTONUP) ReleaseCapture();
            std::lock_guard<std::mutex> g(s->m);
            Sim* sim = s->sim.get();
            if (!sim) return 0;
            if (sim->cat) sim->cat->drop(*sim);
            if (sim->picked) sim->dropRobot();
            if (Item* it = s->grabbed) {
                it->grabbed = false; it->icon.vel = s->dragVel; it->icon.angV = s->dragVel.x * 0.006f; s->grabbed = nullptr;
            }
        }
        return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: ValidateRect(h, nullptr); return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

bool InitGraphics(Stage* s) {
    const RdStart& c = s->cfg;
    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels, 2, D3D11_SDK_VERSION, &s->dev, nullptr, &s->ctx)) &&
        FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, levels, 2, D3D11_SDK_VERSION, &s->dev, nullptr, &s->ctx)))
        return false;
    ComPtr<IDXGIDevice> dxgiDev;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory2> factory;
    if (FAILED(s->dev.As(&dxgiDev)) || FAILED(dxgiDev->GetAdapter(&adapter)) || FAILED(adapter->GetParent(IID_PPV_ARGS(&factory)))) return false;
    DXGI_SWAP_CHAIN_DESC1 sd{};
    sd.Width = c.monW; sd.Height = c.monH;
    sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = 2;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    sd.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
    if (FAILED(factory->CreateSwapChainForComposition(s->dev.Get(), &sd, nullptr, &s->swap))) return false;
    ComPtr<ID3D11Texture2D> back;
    if (FAILED(s->swap->GetBuffer(0, IID_PPV_ARGS(&back))) || FAILED(s->dev->CreateRenderTargetView(back.Get(), nullptr, &s->rtv))) return false;
    if (FAILED(DCompositionCreateDevice(dxgiDev.Get(), IID_PPV_ARGS(&s->dcomp)))) return false;
    if (FAILED(s->dcomp->CreateTargetForHwnd(s->hwnd, FALSE, &s->target))) return false;
    if (FAILED(s->dcomp->CreateVisual(&s->visual))) return false;
    s->visual->SetContent(s->swap.Get());
    s->target->SetRoot(s->visual.Get());
    s->dcomp->Commit();
    return true;
}

bool InitRun(Stage* s) {
    const RdStart& c = s->cfg;
    V2 size = s->toPts(c.monW, c.monH);
    if (!s->renderer.init(s->dev.Get(), s->ctx.Get(), size)) return false;
    s->renderer.setWallpaper(s->wall);
    s->renderer.setLogo(s->logo);
    s->renderer.setSprites(s->icons, s->labels);
    // Free the copies: the GPU has them now.
    s->wall = {}; s->logo = {}; s->icons.clear(); s->icons.shrink_to_fit(); s->labels.clear(); s->labels.shrink_to_fit();

    V2 visMin = s->toPts(c.workX - c.monX, c.workY - c.monY);
    V2 visMax = s->toPts(c.workX - c.monX + c.workW, c.workY - c.monY + c.workH);
    auto sim = std::make_unique<Sim>(size, V2(0, visMin.y), V2(size.x, visMax.y), s->entries, c.labelOffset);
    for (size_t i = 0; i < sim->items.size(); ++i) {
        sim->items[i].color = s->colors[i];
        sim->items[i].isProtected = s->protectedFlags[i];
    }
    sim->mode = CleanMode(c.mode);
    sim->skipFinalClick = false;     // the app handles it, so that it goes through the real file action
    sim->realRun = c.realRun != 0;
    if (c.catMood == -2) sim->cat = CatActor::random();
    else if (c.catMood >= 0 && c.catMood < int(CatActor::Mood::count)) sim->cat = CatActor::pick(CatActor::Mood(c.catMood));
    g_catWindows = [s] { return VisibleWindows(s); };
    s->synth.muted = c.muted != 0;
    s->synth.startLive();
    sim->audio = &s->synth;
    s->sim = std::move(sim);
    return true;
}

void Run(Stage* s) {
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    WNDCLASSEXW wc{ sizeof wc };
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"RoboDustOverlay";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassExW(&wc);
    const RdStart& c = s->cfg;
    s->hwnd = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"RoboDustOverlay", L"RoboDust",
                              WS_POPUP, c.monX, c.monY, c.monW, c.monH, nullptr, nullptr, wc.hInstance, nullptr);
    bool good = s->hwnd && InitGraphics(s) && InitRun(s);
    if (good) {
        s->host = FindDesktopHost();
        // First frame drawn before the window shows, so there's no flash of nothing.
        {
            std::lock_guard<std::mutex> g(s->m);
            s->renderer.encode(*s->sim, s->rtv.Get(), c.monW, c.monH, 0, 1);
        }
        s->swap->Present(0, 0);
        s->dcomp->Commit();
        ShowWindow(s->hwnd, SW_SHOWNOACTIVATE);
        PlaceAboveDesktop(s);
    }
    {
        std::lock_guard<std::mutex> g(s->m);
        s->ready = true; s->ok = good;
    }
    s->readyCv.notify_all();

    LARGE_INTEGER freq, last, now;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&last);
    float acc = 0;
    while (good && !s->quit) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        if (s->quit) break;
        QueryPerformanceCounter(&now);
        float dt = float(double(now.QuadPart - last.QuadPart) / double(freq.QuadPart));
        last = now;
        if (dt > 0.05f) dt = 0.05f;
        acc += dt;
        const float hstep = 1.0f / 120;

        POINT cur;
        GetCursorPos(&cur);
        bool onTop = WindowFromPoint(cur) == s->hwnd;
        {
            std::lock_guard<std::mutex> g(s->m);
            Sim& sim = *s->sim;
            if (onTop && !sim.picked) sim.mouse = s->toPts(cur.x - c.monX, cur.y - c.monY); else sim.mouse.reset();
            sim.lift += ((sim.picked ? 1.0f : 0.0f) - sim.lift) * std::min(1.0f, dt * 11);
            int steps = 0;
            while (acc >= hstep && steps < 8) { sim.step(hstep); acc -= hstep; ++steps; }
            if (steps == 8) acc = 0;
            // The overlay fades to reveal the real desktop, which now matches it.
            if (sim.phase == Phase::finished && !s->finished) {
                s->fade -= dt / 0.3f;
                if (s->fade <= 0) { s->fade = 0; s->finished = true; s->synth.setMotor(0, 0); s->synth.setRoar(0); }
            }
            s->renderer.encode(sim, s->rtv.Get(), c.monW, c.monH, dt, s->fade);
        }
        if (FAILED(s->swap->Present(1, 0))) Sleep(16);
        PlaceAboveDesktop(s);
    }

    s->synth.stopLive();
    g_catWindows = nullptr;
    {
        std::lock_guard<std::mutex> g(s->m);
        s->sim.reset();
    }
    if (s->ctx) { s->ctx->ClearState(); s->ctx->Flush(); }
    s->visual.Reset(); s->target.Reset(); s->dcomp.Reset();
    s->rtv.Reset(); s->swap.Reset();
    if (s->hwnd) DestroyWindow(s->hwnd);
    s->hwnd = nullptr;
    CoUninitialize();
}

Image CopyImage(const uint32_t* px, int w, int h) {
    Image img;
    if (!px || w <= 0 || h <= 0) return img;
    img.w = w; img.h = h;
    img.px.assign(px, px + size_t(w) * h);
    return img;
}

void StopLocked() {
    if (!g_stage) return;
    g_stage->quit = true;
    if (g_stage->thread.joinable()) g_stage->thread.join();
    delete g_stage;
    g_stage = nullptr;
}

template <class F> void WithSim(F f) {
    std::lock_guard<std::mutex> a(g_api);
    if (!g_stage) return;
    std::lock_guard<std::mutex> g(g_stage->m);
    if (g_stage->sim) f(*g_stage->sim, *g_stage);
}

}

// MARK: - Exports

RD_API int rd_start(const RdStart* cfg) {
    std::lock_guard<std::mutex> a(g_api);
    StopLocked();
    if (!cfg || cfg->monW <= 0 || cfg->monH <= 0 || cfg->scale <= 0 || cfg->count < 0) return 0;
    auto* s = new Stage();
    s->cfg = *cfg;
    for (int i = 0; i < cfg->count; ++i) {
        const RdEntry& e = cfg->entries[i];
        DesktopEntry d;
        d.center = V2(e.cx, e.cy);
        d.bytes = e.bytes;
        d.kind = Kind(std::clamp(e.kind, 0, int(Kind::count) - 1));
        s->entries.push_back(d);
        s->colors.push_back(V3{ e.r, e.g, e.b });
        s->protectedFlags.push_back(e.isProtected != 0);
        if (cfg->icons) s->icons.push_back(CopyImage(cfg->icons + size_t(i) * cfg->iconW * cfg->iconH, cfg->iconW, cfg->iconH));
        if (cfg->labels) s->labels.push_back(CopyImage(cfg->labels + size_t(i) * cfg->labelW * cfg->labelH, cfg->labelW, cfg->labelH));
    }
    s->wall = CopyImage(cfg->wall, cfg->wallW, cfg->wallH);
    s->logo = CopyImage(cfg->logo, cfg->logoW, cfg->logoH);
    s->cfg.entries = nullptr; s->cfg.wall = s->cfg.icons = s->cfg.labels = s->cfg.logo = nullptr;
    g_stage = s;
    s->thread = std::thread(Run, s);
    std::unique_lock<std::mutex> lk(s->m);
    s->readyCv.wait(lk, [s] { return s->ready; });
    bool ok = s->ok;
    lk.unlock();
    if (!ok) StopLocked();
    return ok ? 1 : 0;
}

RD_API void rd_stop() {
    std::lock_guard<std::mutex> a(g_api);
    StopLocked();
}

RD_API void rd_set_meow(int which, const int16_t* pcm, int count) {
    if (which < 0 || which > 3 || !pcm || count <= 0) return;
    std::vector<float> f(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) f[i] = float(pcm[i]) / 32768.0f;
    Synth::meows[which] = std::move(f);
}

RD_API void rd_set_muted(int muted) { WithSim([&](Sim&, Stage& s) { s.synth.muted = muted != 0; }); }
RD_API void rd_toggle_pause() { WithSim([](Sim& sim, Stage&) { sim.paused = !sim.paused; }); }
RD_API void rd_put_back() { WithSim([](Sim& sim, Stage&) { sim.putBack(); }); }
RD_API void rd_discard(int mode) { WithSim([&](Sim& sim, Stage&) { sim.discard(CleanMode(mode)); }); }
RD_API void rd_send_home() {
    WithSim([](Sim& sim, Stage&) { if (sim.phase == Phase::cleaning || sim.phase == Phase::hunting) sim.goDock(false); });
}
RD_API void rd_finish_after_action(const int* idx, int n) {
    std::vector<int> v;
    for (int i = 0; i < n && idx; ++i) v.push_back(idx[i]);
    WithSim([&](Sim& sim, Stage&) { sim.finishAfterAction(v); });
}

RD_API int rd_get_state(RdState* out) {
    if (!out) return 0;
    std::memset(out, 0, sizeof *out);
    int got = 0;
    WithSim([&](Sim& sim, Stage& s) {
        out->phase = int(sim.phase);
        out->paused = sim.paused;
        out->discarded = sim.discarded ? int(*sim.discarded) : -1;
        out->doneFired = sim.doneFired;
        out->finished = s.finished;
        out->itemCount = int(sim.items.size());
        out->battery = sim.battery;
        out->bin = float(sim.binCount) / float(std::max(sim.binCapacity, 1));
        out->collected = sim.collected;
        out->binCount = sim.binCount;
        out->collectedBytes = sim.collectedBytes;
        out->runTime = sim.runTime;
        out->mode = int(sim.mode);
        strncpy_s(out->status, sim.status.c_str(), _TRUNCATE);
        got = 1;
    });
    return got;
}

RD_API int rd_get_items(RdItemState* out, int cap) {
    int n = 0;
    WithSim([&](Sim& sim, Stage&) {
        for (const Item& it : sim.items) {
            if (n >= cap || !out) break;
            out[n++] = RdItemState{ it.inDock, it.isProtected, it.home.x, it.home.y, it.rest.x, it.rest.y };
        }
    });
    return n;
}

RD_API int rd_get_map(RdMap* m, float* trail, int trailCap, RdMapItem* items, int itemCap) {
    if (!m) return 0;
    std::memset(m, 0, sizeof *m);
    int got = 0;
    WithSim([&](Sim& sim, Stage&) {
        m->w = sim.size.x; m->h = sim.size.y; m->R = sim.R;
        m->robotX = sim.pos.x; m->robotY = sim.pos.y; m->heading = sim.heading;
        m->dockX = sim.dockPos.x; m->dockY = sim.dockPos.y;
        int tc = 0;
        if (trail) {
            size_t from = sim.trail.size() > size_t(trailCap) ? sim.trail.size() - size_t(trailCap) : 0;
            for (size_t i = from; i < sim.trail.size(); ++i) { trail[tc * 2] = sim.trail[i].x; trail[tc * 2 + 1] = sim.trail[i].y; ++tc; }
        }
        m->trailCount = tc;
        int ic = 0;
        if (items) {
            for (const Item& it : sim.items) {
                if (ic >= itemCap) break;
                if (it.seen && it.onFloor()) items[ic++] = RdMapItem{ it.icon.pos.x, it.icon.pos.y, int(it.entry.kind) };
            }
        }
        m->itemCount = ic;
        got = 1;
    });
    return got;
}

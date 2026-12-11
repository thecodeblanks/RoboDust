// A port of Renderer.swift from RoboDust for macOS by Raufan (github.com/muhraufan/robodust, MIT).

#include "renderer.h"
#include "cat.h"
#include <cstring>

#include "bgVS.h"
#include "bgFS.h"
#include "stampVS.h"
#include "stampFS.h"
#include "fadeVS.h"
#include "fadeFS.h"
#include "spriteVS.h"
#include "spriteFS.h"
#include "spriteShadowVS.h"
#include "spriteShadowFS.h"
#include "partVS.h"
#include "partFS.h"
#include "robotVS.h"
#include "robotFS.h"
#include "brushVS.h"
#include "brushFS.h"
#include "shadowVS.h"
#include "shadowFS.h"
#include "dockVS.h"
#include "dockFS.h"
#include "lidarVS.h"
#include "lidarFS.h"
#include "coverVS.h"
#include "coverFS.h"
#include "catVS.h"
#include "catFS.h"

namespace {
struct Globals { V2 viewport; float time, pad = 0; };
struct SpriteGPU {
    V2 center, half_;
    V2 intake; float angle, scale;
    float alpha; uint32_t slice; float pull, agit;
    V4 tint;
    V2 shadowOffset; float shadowAlpha, pad = 0;
};
static_assert(sizeof(SpriteGPU) == 80, "Sprite layout");
struct PartGPU { V2 pos; float size, ang; V4 color; float chip, pad0 = 0, pad1 = 0, pad2 = 0; };
static_assert(sizeof(PartGPU) == 48, "Part layout");
struct SpriteBase { uint32_t base, gridN, p0 = 0, p1 = 0; };
struct StampU { V2 center, half_; float angle, dir, pad0 = 0, pad1 = 0; };
struct FadeU { float amount, p0 = 0, p1 = 0, p2 = 0; };
struct RobotU {
    V2 center; float radius, heading;
    float lidar, bumper, binFill, ledPulse;
    V4 led;
    float alpha, shakeX, shakeY, lift;
};
struct BrushU { V2 center; float radius, angle, speed, alpha, sign_, pad = 0; };
struct ShadowU { V2 center; float radius, strength; V2 offset; float blur, kind; V2 halfBox; float angle, pad = 0; };
struct DockU { V2 center; float radius, alpha, bag, glow, ledPulse, pad0 = 0; V4 led; V2 quadCenter, quadHalf; };
struct LidarU { V2 center; float radius, angle, alpha, p0 = 0, p1 = 0, p2 = 0; };

constexpr int kGridN = 14;
constexpr int kMaxSprites = 4096;
constexpr int kMaxParts = 2600;

template <size_t NV, size_t NP>
bool makeProg(ID3D11Device* d, const BYTE (&vs)[NV], const BYTE (&ps)[NP], ComPtr<ID3D11VertexShader>& v, ComPtr<ID3D11PixelShader>& p) {
    return SUCCEEDED(d->CreateVertexShader(vs, NV, nullptr, &v)) && SUCCEEDED(d->CreatePixelShader(ps, NP, nullptr, &p));
}
}

#define PROG(name, member) if (!makeProg(dev.Get(), g_##name##VS, g_##name##FS, member.vs, member.ps)) return false

bool Renderer::init(ID3D11Device* d, ID3D11DeviceContext* c, V2 size) {
    dev = d; ctx = c; sizePts = size;
    PROG(bg, pBg); PROG(stamp, pStamp); PROG(fade, pFade); PROG(sprite, pSprite); PROG(spriteShadow, pSpriteShadow);
    PROG(part, pPart); PROG(robot, pRobot); PROG(brush, pBrush); PROG(shadow, pShadow); PROG(dock, pDock);
    PROG(lidar, pLidar); PROG(cover, pCover); PROG(cat, pCat);

    D3D11_BUFFER_DESC bd{};
    bd.Usage = D3D11_USAGE_DYNAMIC; bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER; bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    bd.ByteWidth = 16;
    if (FAILED(dev->CreateBuffer(&bd, nullptr, &cbGlobals))) return false;
    bd.ByteWidth = 512;
    if (FAILED(dev->CreateBuffer(&bd, nullptr, &cbObj))) return false;

    auto structured = [&](UINT stride, UINT count, ComPtr<ID3D11Buffer>& buf, ComPtr<ID3D11ShaderResourceView>& srv) {
        D3D11_BUFFER_DESC sd{};
        sd.Usage = D3D11_USAGE_DYNAMIC; sd.BindFlags = D3D11_BIND_SHADER_RESOURCE; sd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        sd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED; sd.StructureByteStride = stride; sd.ByteWidth = stride * count;
        if (FAILED(dev->CreateBuffer(&sd, nullptr, &buf))) return false;
        D3D11_SHADER_RESOURCE_VIEW_DESC vd{};
        vd.Format = DXGI_FORMAT_UNKNOWN; vd.ViewDimension = D3D11_SRV_DIMENSION_BUFFER; vd.Buffer.NumElements = count;
        return SUCCEEDED(dev->CreateShaderResourceView(buf.Get(), &vd, &srv));
    };
    if (!structured(sizeof(SpriteGPU), kMaxSprites, spriteBuf, spriteSrv)) return false;
    if (!structured(sizeof(PartGPU), kMaxParts, partBuf, partSrv)) return false;

    // Freshly vacuumed lanes, in points.
    trackW = std::max(1, int(size.x)); trackH = std::max(1, int(size.y));
    D3D11_TEXTURE2D_DESC td{};
    td.Width = trackW; td.Height = trackH; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM; td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(dev->CreateTexture2D(&td, nullptr, &track))) return false;
    if (FAILED(dev->CreateRenderTargetView(track.Get(), nullptr, &trackRtv))) return false;
    if (FAILED(dev->CreateShaderResourceView(track.Get(), nullptr, &trackSrv))) return false;

    auto blend = [&](D3D11_BLEND src, D3D11_BLEND dst, D3D11_BLEND_OP op, UINT8 mask, bool on, ComPtr<ID3D11BlendState>& out) {
        D3D11_BLEND_DESC b{};
        auto& t = b.RenderTarget[0];
        t.BlendEnable = on; t.SrcBlend = src; t.DestBlend = dst; t.BlendOp = op;
        t.SrcBlendAlpha = src; t.DestBlendAlpha = dst; t.BlendOpAlpha = op;
        t.RenderTargetWriteMask = mask;
        return SUCCEEDED(dev->CreateBlendState(&b, &out));
    };
    if (!blend(D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD, D3D11_COLOR_WRITE_ENABLE_ALL, true, bsPremul)) return false;
    if (!blend(D3D11_BLEND_ONE, D3D11_BLEND_ZERO, D3D11_BLEND_OP_ADD, D3D11_COLOR_WRITE_ENABLE_ALL, false, bsOpaque)) return false;
    if (!blend(D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_OP_REV_SUBTRACT, D3D11_COLOR_WRITE_ENABLE_RED, true, bsFade)) return false;
    if (!blend(D3D11_BLEND_ZERO, D3D11_BLEND_BLEND_FACTOR, D3D11_BLEND_OP_ADD, D3D11_COLOR_WRITE_ENABLE_ALL, true, bsCover)) return false;

    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID; rd.CullMode = D3D11_CULL_NONE; rd.DepthClipEnable = TRUE;
    if (FAILED(dev->CreateRasterizerState(&rd, &rs))) return false;

    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX; sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
    if (FAILED(dev->CreateSamplerState(&sd, &sLinear))) return false;
    sd.Filter = D3D11_FILTER_ANISOTROPIC; sd.MaxAnisotropy = 4;
    if (FAILED(dev->CreateSamplerState(&sd, &sMip))) return false;

    clearTrack();
    return true;
}

void Renderer::clearTrack() {
    const float c[4] = { 0, 0.5f, 0, 0 };
    ctx->ClearRenderTargetView(trackRtv.Get(), c);
    lastStamp.reset();
}

ComPtr<ID3D11ShaderResourceView> Renderer::texture(const Image& img) {
    ComPtr<ID3D11ShaderResourceView> srv;
    if (img.w <= 0 || img.h <= 0 || img.px.size() < size_t(img.w) * img.h) return srv;
    D3D11_TEXTURE2D_DESC td{};
    td.Width = img.w; td.Height = img.h; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM; td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_IMMUTABLE;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA sd{ img.px.data(), UINT(img.w * 4), 0 };
    ComPtr<ID3D11Texture2D> t;
    if (FAILED(dev->CreateTexture2D(&td, &sd, &t))) return srv;
    dev->CreateShaderResourceView(t.Get(), nullptr, &srv);
    return srv;
}

ComPtr<ID3D11ShaderResourceView> Renderer::arrayTexture(const std::vector<Image>& imgs) {
    ComPtr<ID3D11ShaderResourceView> srv;
    if (imgs.empty()) return srv;
    int w = imgs[0].w, h = imgs[0].h;
    if (w <= 0 || h <= 0) return srv;
    UINT n = UINT(std::min<size_t>(imgs.size(), D3D11_REQ_TEXTURE2D_ARRAY_AXIS_DIMENSION));
    D3D11_TEXTURE2D_DESC td{};
    td.Width = w; td.Height = h; td.MipLevels = 0; td.ArraySize = n;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM; td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    td.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    ComPtr<ID3D11Texture2D> t;
    if (FAILED(dev->CreateTexture2D(&td, nullptr, &t))) return srv;
    t->GetDesc(&td);
    for (UINT i = 0; i < n; ++i) {
        const Image& img = imgs[i];
        if (img.w != w || img.h != h || img.px.size() < size_t(w) * h) continue;
        ctx->UpdateSubresource(t.Get(), D3D11CalcSubresource(0, i, td.MipLevels), nullptr, img.px.data(), UINT(w * 4), 0);
    }
    if (FAILED(dev->CreateShaderResourceView(t.Get(), nullptr, &srv))) return srv;
    ctx->GenerateMips(srv.Get());
    return srv;
}

void Renderer::setWallpaper(const Image& img) { wallSrv = texture(img); }
void Renderer::setLogo(const Image& img) { logoSrv = texture(img); }
void Renderer::setSprites(const std::vector<Image>& icons, const std::vector<Image>& labels) {
    iconSrv = arrayTexture(icons);
    labelSrv = arrayTexture(labels);
}

template <class T> void Renderer::obj(const T& u) {
    static_assert(sizeof(T) <= 512, "cbuffer too big");
    D3D11_MAPPED_SUBRESOURCE m;
    if (SUCCEEDED(ctx->Map(cbObj.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
        std::memcpy(m.pData, &u, sizeof(T));
        ctx->Unmap(cbObj.Get(), 0);
    }
}

void Renderer::globals(float time) {
    Globals g{ sizePts, time };
    D3D11_MAPPED_SUBRESOURCE m;
    if (SUCCEEDED(ctx->Map(cbGlobals.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
        std::memcpy(m.pData, &g, sizeof g);
        ctx->Unmap(cbGlobals.Get(), 0);
    }
}

void Renderer::quad(const Prog& p, ID3D11BlendState* bs) {
    ctx->VSSetShader(p.vs.Get(), nullptr, 0);
    ctx->PSSetShader(p.ps.Get(), nullptr, 0);
    ctx->OMSetBlendState(bs ? bs : bsPremul.Get(), nullptr, 0xffffffff);
    ctx->Draw(6, 0);
}

// MARK: - Frame

void Renderer::encode(Sim& sim, ID3D11RenderTargetView* rtv, int pxW, int pxH, float dt, float fade) {
    ID3D11Buffer* cbs[2] = { cbObj.Get(), cbGlobals.Get() };
    ctx->VSSetConstantBuffers(0, 2, cbs);
    ctx->PSSetConstantBuffers(0, 2, cbs);
    ID3D11SamplerState* ss[2] = { sLinear.Get(), sMip.Get() };
    ctx->PSSetSamplers(0, 2, ss);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->IASetInputLayout(nullptr);
    ctx->RSSetState(rs.Get());
    globals(sim.t);

    stampTrack(sim, dt);

    // Assemble sprite instances: labels first, then icons, things being eaten on top.
    std::vector<SpriteGPU> ground, groundLabels, top, topLabels, late;
    ground.reserve(sim.items.size()); groundLabels.reserve(sim.items.size());
    V2 intake = sim.intake();
    const V2 iconHalf(32, 32), labelHalf(62, 17);
    // Funnels in up close. From far away it shrinks and zips over, or it would smear across the screen.
    float funnelReach = sim.R * 2.2f;
    struct Funnel { float pull, scale; bool near_; };
    auto funnel = [&](const Body& b) -> Funnel {
        if (!b.ingesting) return { 0, 1, true };
        bool n = (intake - b.pos).len() < funnelReach;
        return n ? Funnel{ b.pull, 1, true } : Funnel{ 0, 1 - b.pull * 0.55f, false };
    };
    for (const Item& it : sim.items) {
        uint32_t i = uint32_t(it.index);
        bool flying = it.flight != Flight::none && it.flightDelay <= 0;
        if (it.flight != Flight::none && it.flightDelay > 0 && it.flight != Flight::toBag) {
            if (it.inDock) continue;
        }
        if (it.inBin || (it.inDock && !flying)) continue;
        V2 far_ = intake + V2(0, 100000);

        if (!it.icon.gone || flying) {
            float a = it.icon.agit;
            float wob = flying ? 0 : a * 0.13f * std::sin(sim.t * (17 + std::fmod(it.icon.seed, 7.0f)) + it.icon.seed);
            V2 jitter = flying ? V2(0, 0) : V2(std::sin(sim.t * 33 + it.icon.seed), std::cos(sim.t * 29 + it.icon.seed * 2)) * (a * a * 1.6f);
            float squash = 1 + it.land * 0.12f * std::sin(it.land * 6);
            Funnel f = funnel(it.icon);
            float scale = (flying ? it.flightScale : 1 + a * 0.05f) * squash * f.scale;
            float lift = flying ? std::sin(it.flightT * kPi) : a;
            V4 tint{};
            if (it.ping > 0) tint = { 0.45f, 0.95f, 1, it.ping * 0.55f };
            SpriteGPU inst{ it.icon.pos + jitter, iconHalf, flying ? far_ : intake, it.icon.ang + wob, scale, 1, i,
                            f.pull, flying || !f.near_ ? 0 : a, tint, V2(2, 3) + V2(5, 9) * lift, 0.34f * std::max(lift, 0.0f) };
            if (flying && it.flight == Flight::toBag) late.push_back(inst);
            else if (flying || it.icon.ingesting) top.push_back(inst);
            else ground.push_back(inst);
        }
        bool labelVisible = !it.label.gone || flying;
        if (labelVisible && it.flight != Flight::toBag) {
            bool attached = it.labelAttached;
            V2 lpos = attached ? it.icon.pos + V2(0, sim.labelOffset * (flying ? it.flightScale : 1)).rotated(it.icon.ang) : it.label.pos;
            float lang = attached ? it.icon.ang : it.label.ang;
            Funnel f = attached ? Funnel{ 0, 1, true } : funnel(it.label);
            float scale = (attached && flying ? it.flightScale : 1) * f.scale;
            float a = !f.near_ ? 0 : (attached ? it.icon.agit * 0.6f : it.label.agit);
            V4 tint{};
            if (it.ping > 0) tint = { 0.55f, 0.97f, 1, it.ping * 0.7f };
            SpriteGPU inst{ lpos, labelHalf, flying ? far_ : intake, lang, scale, 1, i, f.pull, flying ? 0 : a, tint, V2(0, 0), 0 };
            if (flying || it.label.ingesting) topLabels.push_back(inst); else groundLabels.push_back(inst);
        }
    }
    // Only lifted icons cast a shadow, so the resting ones match Explorer's look exactly.
    std::vector<SpriteGPU> lifted, flat;
    for (const SpriteGPU& s : ground) (s.shadowAlpha > 0.015f ? lifted : flat).push_back(s);

    struct Range { uint32_t base, count; ID3D11ShaderResourceView* tex; bool shadows; };
    std::vector<Range> ranges;
    std::vector<SpriteGPU> all;
    auto add = [&](const std::vector<SpriteGPU>& list, ID3D11ShaderResourceView* tex, bool shadows) {
        if (list.empty() || !tex || all.size() + list.size() > size_t(kMaxSprites)) { ranges.push_back({ 0, 0, nullptr, false }); return; }
        ranges.push_back({ uint32_t(all.size()), uint32_t(list.size()), tex, shadows });
        all.insert(all.end(), list.begin(), list.end());
    };
    add(groundLabels, labelSrv.Get(), false);
    add(flat, iconSrv.Get(), false);
    add(lifted, iconSrv.Get(), true);
    add(topLabels, labelSrv.Get(), false);
    add(top, iconSrv.Get(), true);
    add(late, iconSrv.Get(), false);
    if (!all.empty()) {
        D3D11_MAPPED_SUBRESOURCE m;
        if (SUCCEEDED(ctx->Map(spriteBuf.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
            std::memcpy(m.pData, all.data(), all.size() * sizeof(SpriteGPU));
            ctx->Unmap(spriteBuf.Get(), 0);
        }
    }

    D3D11_VIEWPORT vp{ 0, 0, float(pxW), float(pxH), 0, 1 };
    ctx->RSSetViewports(1, &vp);
    ctx->OMSetRenderTargets(1, &rtv, nullptr);

    // Wallpaper.
    ID3D11ShaderResourceView* bgTex[2] = { wallSrv.Get(), trackSrv.Get() };
    ctx->PSSetShaderResources(0, 2, bgTex);
    quad(pBg, bsOpaque.Get());
    ID3D11ShaderResourceView* none[2] = { nullptr, nullptr };
    ctx->PSSetShaderResources(0, 2, none);

    auto draw = [&](const Range& r) {
        if (r.count == 0) return;
        obj(SpriteBase{ r.base, kGridN });
        ID3D11ShaderResourceView* sb = spriteSrv.Get();
        ctx->VSSetShaderResources(1, 1, &sb);
        ctx->PSSetShaderResources(0, 1, &r.tex);
        ctx->OMSetBlendState(bsPremul.Get(), nullptr, 0xffffffff);
        if (r.shadows) {
            ctx->VSSetShader(pSpriteShadow.vs.Get(), nullptr, 0);
            ctx->PSSetShader(pSpriteShadow.ps.Get(), nullptr, 0);
            ctx->DrawInstanced(kGridN * kGridN * 6, r.count, 0, 0);
        }
        ctx->VSSetShader(pSprite.vs.Get(), nullptr, 0);
        ctx->PSSetShader(pSprite.ps.Get(), nullptr, 0);
        ctx->DrawInstanced(kGridN * kGridN * 6, r.count, 0, 0);
    };
    for (int k = 0; k < 5; ++k) draw(ranges[k]);

    // Lidar sweep sits on the floor, under the robot.
    if (sim.scanActive > 0.01f) {
        obj(LidarU{ sim.pos, std::max(sizePts.x, sizePts.y) * 0.85f, -kPi / 2 + sim.scanSweep, sim.scanActive });
        quad(pLidar);
    }

    drawDock(sim);
    drawParticles(sim);
    drawCat(sim, false);
    drawRobot(sim);
    drawCat(sim, true);
    draw(ranges[5]);

    // The end of a run: the picture fades to show the real desktop beneath.
    if (fade < 0.999f) {
        float k = clampf(fade, 0, 1);
        const float f[4] = { k, k, k, k };
        ctx->VSSetShader(pCover.vs.Get(), nullptr, 0);
        ctx->PSSetShader(pCover.ps.Get(), nullptr, 0);
        ctx->OMSetBlendState(bsCover.Get(), f, 0xffffffff);
        ctx->Draw(6, 0);
    }
    ctx->PSSetShaderResources(0, 2, none);
    ctx->VSSetShaderResources(0, 2, none);
}

void Renderer::drawDock(Sim& sim) {
    float drop = sim.dockDrop;
    float bounce = 1 - std::pow(1 - drop, 3.0f);
    float scale = 1 + (1 - bounce) * 0.55f;
    float alpha = sim.dockAlpha * smooth(0, 0.35f, drop);
    float shakeK = sim.phase == Phase::dropping ? sim.shake : 0;
    V2 shakeOff = V2(std::sin(sim.t * 70), std::cos(sim.t * 61)) * (shakeK * 3);
    V2 center = sim.dockPos + shakeOff;
    float R = sim.R * scale;
    V2 towerC = center + V2(0, R * 1.04f);
    float height = 1 - bounce;
    obj(ShadowU{ towerC, R * 0.3f, 0.44f * alpha * (1 - height * 0.6f), V2(5, 8) + V2(40, 70) * height, 20 + height * 40, 1,
                 V2(R * 1.3f, R * 1.02f), 0 });
    quad(pShadow);
    DockU u{ center, R, alpha, sim.bagFill, sim.bagGlow, sim.ledPulse, 0, V4{ sim.led.x, sim.led.y, sim.led.z, 1 }, center, V2(R * 1.36f, R * 2.14f) };
    obj(u);
    ID3D11ShaderResourceView* t = logoSrv.Get();
    ctx->PSSetShaderResources(0, 1, &t);
    quad(pDock);
}

void Renderer::drawParticles(Sim& sim) {
    if (sim.particles.empty()) return;
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(ctx->Map(partBuf.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return;
    PartGPU* p = static_cast<PartGPU*>(m.pData);
    UINT n = 0;
    for (const Particle& q : sim.particles) {
        if (n >= UINT(kMaxParts)) break;
        float k = clampf(q.life / q.maxLife, 0, 1);
        V4 c = q.color; c.w *= q.chip > 0.5f ? smooth(0, 0.3f, k) : std::sin(k * kPi);
        p[n++] = PartGPU{ q.pos, q.size, q.ang, c, q.chip };
    }
    ctx->Unmap(partBuf.Get(), 0);
    ID3D11ShaderResourceView* sb = partSrv.Get();
    ctx->VSSetShaderResources(1, 1, &sb);
    ctx->VSSetShader(pPart.vs.Get(), nullptr, 0);
    ctx->PSSetShader(pPart.ps.Get(), nullptr, 0);
    ctx->OMSetBlendState(bsPremul.Get(), nullptr, 0xffffffff);
    ctx->DrawInstanced(6, n, 0, 0);
}

void Renderer::drawRobot(Sim& sim) {
    float drop = sim.dockDrop;
    float bounce = 1 - std::pow(1 - drop, 3.0f);
    float dropScale = 1 + (1 - bounce) * 0.55f;
    float liftK = sim.lift;
    float scale = dropScale * (1 + liftK * 0.13f);
    float R = sim.R * scale;
    float alpha = sim.robotAlpha * smooth(0, 0.35f, drop);
    float height = (1 - bounce) + liftK * 0.9f;
    V2 shakeP = V2(std::sin(sim.t * 83), std::cos(sim.t * 71)) * (sim.shake * 2.6f);
    if (sim.picked) shakeP = V2(std::sin(sim.t * 19), std::cos(sim.t * 15)) * 1.2f;
    V2 pos = sim.pos;
    // Two-part shadow: a tight contact core and a wide soft one.
    struct S { V2 off; float blur, strength; } shadows[2] = {
        { V2(2, 3) + V2(26, 44) * height, 7 + 18 * height, 0.40f * (1 - height * 0.5f) },
        { V2(10, 16) + V2(34, 58) * height, 26 + 34 * height, 0.30f * (1 - height * 0.5f) },
    };
    for (const S& s : shadows) {
        obj(ShadowU{ pos, R * 0.985f, s.strength * alpha, s.off, s.blur, 0, V2(0, 0), 0 });
        quad(pShadow);
    }
    // Side brushes reach out from under the shell.
    auto [l, r] = sim.brushCenters();
    std::pair<V2, float> brushes[2] = { { l, 1.0f }, { r, -1.0f } };
    for (auto& [c, sign] : brushes) {
        obj(BrushU{ pos + (c - pos) * scale + shakeP, R * 0.56f, sim.brushAngle, sim.brushSpeed, alpha, sign });
        quad(pBrush);
    }
    RobotU u{ pos, R, sim.heading, sim.lidarAngle, sim.bumper, float(sim.binCount) / float(std::max(sim.binCapacity, 1)), sim.ledPulse,
              V4{ sim.led.x, sim.led.y, sim.led.z, 1 }, alpha, shakeP.x, shakeP.y, liftK };
    obj(u);
    ID3D11ShaderResourceView* t = logoSrv.Get();
    ctx->PSSetShaderResources(0, 1, &t);
    quad(pRobot);
}

void Renderer::drawCat(Sim& sim, bool above) {
    CatActor* c = sim.cat.get();
    if (!c || c->isGone() || c->above() != above) return;
    CatU u = c->pose(sim.t, sim).uniforms(c->coat, sim.t);
    u.alpha = sim.robotAlpha;
    obj(u);
    quad(pCat);
}

void Renderer::stampTrack(Sim& sim, float dt) {
    D3D11_VIEWPORT vp{ 0, 0, float(trackW), float(trackH), 0, 1 };
    ctx->RSSetViewports(1, &vp);
    ID3D11RenderTargetView* rt = trackRtv.Get();
    ctx->OMSetRenderTargets(1, &rt, nullptr);
    // Very slow fade of the nap, so a run stays visible and then relaxes.
    fadeAcc += dt;
    if (fadeAcc > 0.28f) {
        fadeAcc = 0;
        obj(FadeU{ 1.0f / 255 });
        quad(pFade, bsFade.Get());
    }
    if (sim.suctionOn() && std::abs(sim.v) > 8 && !sim.picked) {
        // Pattern follows travel direction so opposite passes read as lighter and darker lanes.
        V2 dv = sim.fwd();
        float dir = 0.5f + 0.5f * (std::abs(dv.x) > std::abs(dv.y) ? (dv.x > 0 ? 1.0f : -1.0f) : (dv.y > 0 ? 0.5f : -0.5f));
        V2 from = lastStamp ? *lastStamp : sim.pos;
        float segLen = (sim.pos - from).len();
        obj(StampU{ (from + sim.pos) * 0.5f - sim.fwd() * (sim.R * 0.2f), V2(segLen * 0.5f + 8, sim.R * 0.86f), sim.heading, dir });
        quad(pStamp, bsOpaque.Get());
    }
    lastStamp = sim.pos;
    ID3D11RenderTargetView* nullRt = nullptr;
    ctx->OMSetRenderTargets(1, &nullRt, nullptr);
}

#pragma once
// Draws a Sim with Direct3D 11. A port of Renderer.swift from RoboDust for macOS by Raufan
// (github.com/muhraufan/robodust, MIT). Shaders work in points; the target is in pixels.

#include <d3d11.h>
#include <wrl/client.h>
#include <vector>
#include "sim.h"

using Microsoft::WRL::ComPtr;

struct Image {
    int w = 0, h = 0;
    std::vector<uint32_t> px;   // premultiplied BGRA, top row first
};

class Renderer {
public:
    bool init(ID3D11Device* dev, ID3D11DeviceContext* ctx, V2 sizePts);
    void setWallpaper(const Image& img);
    void setLogo(const Image& img);
    // One icon and one label per item, all icons the same size, all labels the same size.
    void setSprites(const std::vector<Image>& icons, const std::vector<Image>& labels);
    void clearTrack();
    // Draws a frame into rtv, which is pxW x pxH pixels. fade 1 = fully shown, 0 = gone.
    void encode(Sim& sim, ID3D11RenderTargetView* rtv, int pxW, int pxH, float dt, float fade);

private:
    struct Prog { ComPtr<ID3D11VertexShader> vs; ComPtr<ID3D11PixelShader> ps; };
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    V2 sizePts;
    int trackW = 0, trackH = 0;

    Prog pBg, pStamp, pFade, pSprite, pSpriteShadow, pPart, pRobot, pBrush, pShadow, pDock, pLidar, pCover, pCat;
    ComPtr<ID3D11Buffer> cbGlobals, cbObj;
    ComPtr<ID3D11Buffer> spriteBuf, partBuf;
    ComPtr<ID3D11ShaderResourceView> spriteSrv, partSrv;
    ComPtr<ID3D11Texture2D> track;
    ComPtr<ID3D11RenderTargetView> trackRtv;
    ComPtr<ID3D11ShaderResourceView> trackSrv, wallSrv, logoSrv, iconSrv, labelSrv;
    ComPtr<ID3D11BlendState> bsPremul, bsOpaque, bsFade, bsCover;
    ComPtr<ID3D11RasterizerState> rs;
    ComPtr<ID3D11SamplerState> sLinear, sMip;
    float fadeAcc = 0;
    std::optional<V2> lastStamp;

    template <class T> void obj(const T& u);
    void globals(float time);
    void quad(const Prog& p, ID3D11BlendState* bs = nullptr);
    ComPtr<ID3D11ShaderResourceView> texture(const Image& img);
    ComPtr<ID3D11ShaderResourceView> arrayTexture(const std::vector<Image>& imgs);
    void stampTrack(Sim& sim, float dt);
    void drawDock(Sim& sim);
    void drawParticles(Sim& sim);
    void drawRobot(Sim& sim);
    void drawCat(Sim& sim, bool above);
};

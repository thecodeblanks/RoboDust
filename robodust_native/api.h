#pragma once
// The surface robodust_native.dll offers the C# app. Every struct here is mirrored in RoboDust/Native.cs.

#include <cstdint>

#define RD_API extern "C" __declspec(dllexport)

struct RdEntry {
    float cx, cy;          // icon centre, points, relative to the monitor's top-left
    int64_t bytes;
    int kind;              // Kind
    int isProtected;
    float r, g, b;         // the icon's average colour, for the dust it sheds
};

struct RdStart {
    int monX, monY, monW, monH;        // pixels, virtual-screen coordinates
    int workX, workY, workW, workH;    // pixels: the monitor without the taskbar
    float scale;                       // pixels per point
    int mode;                          // CleanMode
    int catMood;                       // -1 none, -2 random, 0..5 a given mood
    int muted;
    int realRun;
    float labelOffset;
    void* panel;                       // HWND that clicks on the floor hand the keyboard back to
    const RdEntry* entries; int count;
    const uint32_t* wall; int wallW, wallH;          // premultiplied BGRA
    const uint32_t* icons; int iconW, iconH;         // count images, back to back
    const uint32_t* labels; int labelW, labelH;
    const uint32_t* logo; int logoW, logoH;
};

struct RdState {
    int phase;
    int paused;
    int discarded;        // -1 none, else CleanMode
    int doneFired;
    int finished;         // the run is over and the floor has faded away
    int itemCount;
    float battery, bin;
    int collected;
    int binCount;
    int64_t collectedBytes;
    float runTime;
    int mode;
    char status[128];     // UTF-8
};

struct RdItemState {
    int inDock, isProtected;
    float homeX, homeY, restX, restY;
};

struct RdMap {
    float w, h, R;
    float robotX, robotY, heading;
    float dockX, dockY;
    int trailCount, itemCount;
};

struct RdMapItem { float x, y; int kind; };

typedef void(__stdcall* RdDesktopItemCb)(const wchar_t* path, const wchar_t* name, int x, int y);

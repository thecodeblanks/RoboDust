#pragma once
// Small 2D vector maths, the same helpers the macOS sources use (Items.swift).

#include <cmath>
#include <cstdint>
#include <algorithm>

constexpr float kPi = 3.14159265358979f;

struct V2 {
    float x = 0, y = 0;
    V2() = default;
    constexpr V2(float x_, float y_) : x(x_), y(y_) {}
    V2 operator+(V2 o) const { return { x + o.x, y + o.y }; }
    V2 operator-(V2 o) const { return { x - o.x, y - o.y }; }
    V2 operator-() const { return { -x, -y }; }
    V2 operator*(float k) const { return { x * k, y * k }; }
    V2 operator/(float k) const { return { x / k, y / k }; }
    V2& operator+=(V2 o) { x += o.x; y += o.y; return *this; }
    V2& operator-=(V2 o) { x -= o.x; y -= o.y; return *this; }
    V2& operator*=(float k) { x *= k; y *= k; return *this; }
    bool operator==(V2 o) const { return x == o.x && y == o.y; }
    bool operator!=(V2 o) const { return !(*this == o); }
    float len() const { return std::sqrt(x * x + y * y); }
    V2 unit() const { float l = len(); return l > 1e-5f ? V2(x / l, y / l) : V2(0, 0); }
    V2 perp() const { return { -y, x }; }
    float dot(V2 o) const { return x * o.x + y * o.y; }
    V2 rotated(float a) const { float c = std::cos(a), s = std::sin(a); return { c * x - s * y, s * x + c * y }; }
};
inline V2 operator*(float k, V2 v) { return v * k; }

struct V3 { float x = 0, y = 0, z = 0; };
struct V4 { float x = 0, y = 0, z = 0, w = 0; };

inline float clampf(float v, float a, float b) { return std::min(std::max(v, a), b); }
inline float smooth(float a, float b, float x) { float t = clampf((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t); }
inline float wrapAngle(float a) {
    float x = a;
    while (x > kPi) x -= 2 * kPi;
    while (x < -kPi) x += 2 * kPi;
    return x;
}

// xorshift, seeded like SeededRNG in the original, so a run plays out the same way.
struct SeededRNG {
    uint64_t s;
    explicit SeededRNG(uint64_t seed) : s((seed * 0x9E3779B97F4A7C15ull) | 1) {}
    uint64_t next() { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return s; }
    // Uniform in [0, 1].
    float unit() { return float(next() >> 40) / float(1ull << 24); }
};

// Unseeded randomness for the parts that are only for show (the cat, sounds).
float frand(float a, float b);
bool coin();

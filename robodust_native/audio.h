#pragma once
// Everything you hear is synthesised here, except the cat's meows, which are a real cat.
// A port of Audio.swift from RoboDust for macOS by Raufan (github.com/muhraufan/robodust, MIT),
// playing through XAudio2.

#include "sim.h"
#include <atomic>
#include <mutex>
#include <vector>

struct IXAudio2;
struct IXAudio2MasteringVoice;
struct IXAudio2SourceVoice;

class Synth : public SimAudio {
public:
    struct Voice { int kind; float t = 0, dur, f0, f1, amp, delay = 0, lp = 0, lp2 = 0, a = 0, b = 0, c = 0, d = 0; };

    static std::vector<float> meows[4];   // 48 kHz mono, set by the app before a run

    std::atomic<bool> muted{ false };

    ~Synth() override;
    bool startLive();
    void stopLive();

    void setMotor(float level, float load) override { motorTarget = level; loadTarget = load; }
    void setRoar(float level) override { roarTarget = level; }
    void ingest(float mass) override;
    void tick() override;
    void chirp(std::initializer_list<Note> notes) override;
    void thud(float amount) override;
    void setPurr(float level) override { purrTarget = level; }
    void hiss(float seconds) override;
    void growl(float seconds) override;
    void meow(int which, float rate, float amp) override;
    void swat() override;

    void render(int frames, float* interleavedStereo);

private:
    std::mutex lock;
    std::vector<Voice> pending;
    std::atomic<float> motorTarget{ 0 }, loadTarget{ 0 }, roarTarget{ 0 }, purrTarget{ 0 };
    const float master = 0.55f;
    const float sampleRate = 48000;

    // Audio-thread state.
    std::vector<Voice> voices;
    float motor = 0, load = 0, roar = 0;
    float phase = 0, phase2 = 0, phase3 = 0;
    float lpA = 0, lpB = 0, lpC = 0, hp = 0;
    float flutter = 0;
    float purr = 0, purrPhase = 0, purrBreath = 0, purrLP = 0;
    uint32_t noise = 0x12345;

    IXAudio2* xa = nullptr;
    IXAudio2MasteringVoice* masterVoice = nullptr;
    IXAudio2SourceVoice* source = nullptr;
    struct Feeder;
    Feeder* feeder = nullptr;

    void enqueue(std::initializer_list<Voice> v);
    void enqueue(const std::vector<Voice>& v);
    float white() {
        noise ^= noise << 13; noise ^= noise >> 17; noise ^= noise << 5;
        return float(int32_t(noise)) / 2147483648.0f;
    }
};

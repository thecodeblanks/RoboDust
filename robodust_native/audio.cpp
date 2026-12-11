// A port of Audio.swift from RoboDust for macOS by Raufan (github.com/muhraufan/robodust, MIT).

#include "audio.h"
#include <windows.h>
#include <xaudio2.h>

std::vector<float> Synth::meows[4];

namespace {
constexpr int kFrames = 480;     // 10 ms
constexpr int kBuffers = 4;
}

// Keeps a few short buffers queued, refilling each one as XAudio2 finishes playing it.
struct Synth::Feeder : IXAudio2VoiceCallback {
    Synth* synth;
    float bufs[kBuffers][kFrames * 2];
    int next = 0;
    std::atomic<bool> running{ true };
    explicit Feeder(Synth* s) : synth(s) {}
    void submit() {
        if (!running || !synth->source) return;
        float* b = bufs[next];
        next = (next + 1) % kBuffers;
        synth->render(kFrames, b);
        XAUDIO2_BUFFER xb{};
        xb.AudioBytes = sizeof(float) * kFrames * 2;
        xb.pAudioData = reinterpret_cast<const BYTE*>(b);
        synth->source->SubmitSourceBuffer(&xb);
    }
    void STDMETHODCALLTYPE OnBufferEnd(void*) override { submit(); }
    void STDMETHODCALLTYPE OnVoiceProcessingPassStart(UINT32) override {}
    void STDMETHODCALLTYPE OnVoiceProcessingPassEnd() override {}
    void STDMETHODCALLTYPE OnStreamEnd() override {}
    void STDMETHODCALLTYPE OnBufferStart(void*) override {}
    void STDMETHODCALLTYPE OnLoopEnd(void*) override {}
    void STDMETHODCALLTYPE OnVoiceError(void*, HRESULT) override {}
};

Synth::~Synth() { stopLive(); }

bool Synth::startLive() {
    if (xa) return true;
    if (FAILED(XAudio2Create(&xa, 0, XAUDIO2_DEFAULT_PROCESSOR))) { xa = nullptr; return false; }
    if (FAILED(xa->CreateMasteringVoice(&masterVoice))) { stopLive(); return false; }
    WAVEFORMATEX fmt{};
    fmt.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
    fmt.nChannels = 2;
    fmt.nSamplesPerSec = 48000;
    fmt.wBitsPerSample = 32;
    fmt.nBlockAlign = fmt.nChannels * fmt.wBitsPerSample / 8;
    fmt.nAvgBytesPerSec = fmt.nSamplesPerSec * fmt.nBlockAlign;
    feeder = new Feeder(this);
    if (FAILED(xa->CreateSourceVoice(&source, &fmt, 0, XAUDIO2_DEFAULT_FREQ_RATIO, feeder))) { stopLive(); return false; }
    for (int i = 0; i < kBuffers - 1; ++i) feeder->submit();
    source->Start();
    return true;
}

void Synth::stopLive() {
    if (feeder) feeder->running = false;
    if (source) { source->Stop(); source->FlushSourceBuffers(); source->DestroyVoice(); source = nullptr; }
    if (masterVoice) { masterVoice->DestroyVoice(); masterVoice = nullptr; }
    if (xa) { xa->Release(); xa = nullptr; }
    delete feeder; feeder = nullptr;
    std::lock_guard<std::mutex> g(lock);
    pending.clear();
    voices.clear();
    motor = load = roar = purr = 0;
}

void Synth::enqueue(std::initializer_list<Voice> v) {
    std::lock_guard<std::mutex> g(lock);
    pending.insert(pending.end(), v.begin(), v.end());
}
void Synth::enqueue(const std::vector<Voice>& v) {
    std::lock_guard<std::mutex> g(lock);
    pending.insert(pending.end(), v.begin(), v.end());
}

static Synth::Voice V(int kind, float dur, float f0, float f1, float amp, float delay = 0) {
    Synth::Voice v{};
    v.kind = kind; v.dur = dur; v.f0 = f0; v.f1 = f1; v.amp = amp; v.delay = delay;
    return v;
}

void Synth::ingest(float mass) {
    float k = clampf((mass - 1) / 5, 0, 1);
    std::vector<Voice> v = { V(1, 0.1f + 0.55f * k, 3200 - 2200 * k, 500 - 200 * k, 0.30f + 0.28f * k) };
    // Debris rattling up the tube.
    int rattles = 2 + int(k * 7);
    for (int i = 0; i < rattles; ++i) v.push_back(V(2, 0.03f, frand(900, 3400), 0, 0.10f, 0.05f + float(i) * frand(0.03f, 0.07f)));
    enqueue(v);
}
void Synth::tick() { enqueue({ V(2, 0.025f, frand(1500, 3800), 0, 0.09f) }); }
void Synth::chirp(std::initializer_list<Note> notes) {
    float at = 0;
    std::vector<Voice> v;
    for (const Note& n : notes) { v.push_back(V(0, n.dur + 0.12f, n.freq, n.freq, 0.15f, at)); at += n.dur; }
    enqueue(v);
}
void Synth::thud(float a) { enqueue({ V(3, 0.26f, 118, 46, 0.85f * a), V(1, 0.09f, 1400, 300, 0.26f * a) }); }
void Synth::hiss(float seconds) { enqueue({ V(4, seconds, 0, 0, 0.62f) }); }
void Synth::growl(float seconds) { enqueue({ V(5, seconds, 82, 0, 0.42f) }); }
void Synth::meow(int which, float rate, float amp) {
    if (which < 0 || which > 3 || meows[which].empty()) return;
    enqueue({ V(6, float(meows[which].size()) / sampleRate / rate, rate, float(which), amp) });
}
void Synth::swat() {
    // A soft paw on hard plastic: a low pat with a small click on top.
    enqueue({ V(3, 0.1f, 210, 90, 0.5f), V(1, 0.045f, 3000, 900, 0.2f), V(2, 0.018f, frand(1500, 2300), 0, 0.1f) });
}

void Synth::render(int frames, float* out) {
    if (lock.try_lock()) {
        if (!pending.empty()) { voices.insert(voices.end(), pending.begin(), pending.end()); pending.clear(); }
        if (voices.size() > 40) voices.erase(voices.begin(), voices.begin() + (voices.size() - 40));
        lock.unlock();
    }
    const float dt = 1 / sampleRate;
    const float twoPi = 2 * kPi;
    const float mT = motorTarget, lT = loadTarget, rT = roarTarget, pT = purrTarget;
    for (int i = 0; i < frames; ++i) {
        motor += (mT - motor) * 0.00006f * 6;
        load += (lT - load) * 0.0004f;
        roar += (rT - roar) * 0.00012f;

        // Suction motor: a whine that sags when a heavy file jams the tube.
        float m = motor;
        flutter += dt * 7.1f;
        float drift = 1 + 0.006f * std::sin(flutter * twoPi);
        float f = (96 + 34 * m - 26 * load) * drift;
        phase += f * dt; if (phase > 1) phase -= 1;
        phase2 += f * 2.02f * dt; if (phase2 > 1) phase2 -= 1;
        phase3 += f * 5.97f * dt; if (phase3 > 1) phase3 -= 1;
        float hum = std::sin(phase * twoPi) * 0.40f + std::sin(phase2 * twoPi) * 0.26f + std::sin(phase3 * twoPi) * 0.06f;

        // Moving air: filtered noise, brighter when flowing freely, duller under load.
        float n = white();
        float cutA = 0.035f + 0.07f * m - 0.05f * load;
        lpA += (n - lpA) * std::max(cutA, 0.005f);
        lpB += (lpA - lpB) * 0.5f;
        float air = lpB * 1.6f;

        // Self-empty blower: a much bigger, lower, rising rush.
        lpC += (n - lpC) * (0.03f + 0.10f * roar);
        float roarS = lpC * 2.6f * roar + std::sin(phase * twoPi * 0.5f) * 0.25f * roar;

        float s = (hum * 0.14f + air * 0.42f) * m + roarS * 0.62f;

        // Purring: a soft rattle about 25 times a second, a little faster breathing out.
        purr += (pT - purr) * 0.0002f;
        if (purr > 0.002f) {
            purrBreath += dt / 2.5f; if (purrBreath > 1) purrBreath -= 1;
            bool outB = purrBreath < 0.58f;
            purrPhase += (outB ? 27.0f : 23.0f) * dt; if (purrPhase > 1) purrPhase -= 1;
            float pulse = std::pow(std::max(0.0f, std::sin(purrPhase * twoPi)), 3.0f);
            purrLP += (n * pulse - purrLP) * 0.075f;
            float breath = std::sin(purrBreath * twoPi * (outB ? 0.86f : 1.2f)) * 0.5f + 0.5f;
            s += (purrLP * 2.4f + std::sin(purrPhase * twoPi * 3) * pulse * 0.1f) * purr * (0.5f + 0.5f * breath) * 0.6f;
        }

        size_t j = 0;
        while (j < voices.size()) {
            Voice& v = voices[j];
            if (v.delay > 0) { v.delay -= dt; ++j; continue; }
            float p = v.t / v.dur;
            float q = 1 - std::min(p, 1.0f);
            switch (v.kind) {
            case 0: { // chime
                float env = std::min(1.0f, v.t * 180) * std::pow(q, 2.2f);
                s += std::sin(v.t * v.f0 * twoPi) * env * v.amp;
                s += std::sin(v.t * v.f0 * 2 * twoPi) * env * v.amp * 0.14f;
                break;
            }
            case 1: { // gulp: a noise burst closing down
                float cf = v.f0 + (v.f1 - v.f0) * p;
                float c = std::min(0.9f, cf * twoPi / sampleRate);
                v.lp += (n - v.lp) * c;
                float env = std::min(1.0f, v.t * 90) * std::pow(q, 1.5f);
                s += v.lp * env * v.amp * 1.6f;
                break;
            }
            case 2: { // tick: debris against plastic
                float env = std::pow(q, 3.0f);
                s += std::sin(v.t * v.f0 * twoPi) * env * v.amp;
                break;
            }
            case 3: { // thud
                float ff = v.f1 + (v.f0 - v.f1) * std::pow(q, 3.0f);
                v.lp += ff * dt;
                s += std::sin(v.lp * twoPi) * std::pow(q, 2.0f) * v.amp;
                break;
            }
            case 4: { // hiss: air through teeth, with a spit at the start
                v.lp += (n - v.lp) * 0.62f;
                v.lp2 += (v.lp - v.lp2) * 0.2f;
                float t = v.t;
                float spit = t < 0.04f ? 1.7f : 1.0f;
                float env = std::min(1.0f, t * 50) * std::pow(q, 0.55f) * (1 + 0.22f * std::sin(t * 37 * twoPi));
                s += (v.lp - v.lp2) * env * spit * v.amp * 1.8f;
                break;
            }
            case 5: { // growl: a low, uneven buzz
                v.a += v.f0 * (1 + 0.5f * p) * (1 + n * 0.28f) * dt;
                if (v.a > 1) v.a -= 1;
                float buzz = std::pow(1 - v.a, 4.0f) * 2 - 0.4f;
                v.lp += (buzz - v.lp) * 0.09f;
                float flut = 0.72f + 0.28f * std::sin(v.t * 13 * twoPi);
                float env = std::min(1.0f, v.t * 5) * std::min(1.0f, (1 - p) * 8);
                s += v.lp * flut * env * v.amp * 2;
                break;
            }
            case 6: { // meow: a recording, played a little faster or slower to change its pitch
                const std::vector<float>& mw = meows[int(v.f1)];
                float at = v.a;
                size_t k = size_t(at);
                if (k + 1 < mw.size()) s += (mw[k] + (mw[k + 1] - mw[k]) * (at - float(k))) * v.amp * 2;
                v.a += v.f0;
                break;
            }
            default: break;
            }
            v.t += dt;
            if (v.t >= v.dur) voices.erase(voices.begin() + j); else ++j;
        }
        float g = muted ? 0 : master;
        float o = std::tanh(s * 1.1f) * g;
        out[i * 2] = o; out[i * 2 + 1] = o;
    }
}

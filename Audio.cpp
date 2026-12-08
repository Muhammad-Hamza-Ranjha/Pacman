#include "Audio.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <mmsystem.h>
#include <cmath>
#include <vector>

#pragma comment(lib, "winmm.lib")

namespace {

constexpr int SAMPLE_RATE = 22050;
constexpr double TWO_PI = 6.283185307179586;

struct Voice {
    HWAVEOUT h = nullptr;
    WAVEHDR hdr = {};
    std::vector<short> data;
    bool ok = false;
    bool loop = false;
};

Voice g_voices[static_cast<int>(Sfx::Count)];
bool g_muted = false;
bool g_inited = false;
Sfx g_ambient = Sfx::Count;  // currently looping background sound (Count = none)

// Appends a tone sweeping from f0 to f1 Hz. shape: 0 square, 1 triangle.
void Tone(std::vector<short>& out, double f0, double f1, double dur, double vol, int shape = 0, bool fade = true) {
    const int n = static_cast<int>(dur * SAMPLE_RATE);
    double phase = 0.0;
    for (int i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / n;
        const double f = f0 + (f1 - f0) * t;
        phase += TWO_PI * f / SAMPLE_RATE;
        if (phase > TWO_PI) phase -= TWO_PI;
        double s;
        if (shape == 0) s = phase < 3.14159265 ? 1.0 : -1.0;
        else s = 2.0 / 3.14159265 * std::asin(std::sin(phase));
        // short attack/release to avoid clicks
        double env = 1.0;
        const int edge = SAMPLE_RATE / 200;
        if (!fade) env = 1.0;
        else if (i < edge) env = static_cast<double>(i) / edge;
        else if (n - i < edge * 3) env = static_cast<double>(n - i) / (edge * 3);
        out.push_back(static_cast<short>(s * env * vol * 32767.0));
    }
}

void Silence(std::vector<short>& out, double dur) {
    out.insert(out.end(), static_cast<size_t>(dur * SAMPLE_RATE), 0);
}

std::vector<short> Build(Sfx s) {
    std::vector<short> d;
    switch (s) {
    case Sfx::Start: {
        const double notes[][2] = {
            { 494, 0.11 }, { 988, 0.11 }, { 740, 0.11 }, { 622, 0.11 },
            { 988, 0.07 }, { 740, 0.18 }, { 622, 0.22 },
            { 523, 0.11 }, { 1047, 0.11 }, { 784, 0.11 }, { 659, 0.11 },
            { 1047, 0.07 }, { 784, 0.18 }, { 659, 0.22 },
            { 587, 0.11 }, { 1175, 0.11 }, { 880, 0.11 }, { 740, 0.11 },
            { 1175, 0.07 }, { 880, 0.18 }, { 740, 0.30 } };
        for (const auto& n : notes) { Tone(d, n[0], n[0], n[1], 0.22); Silence(d, 0.015); }
        break;
    }
    case Sfx::ChompA: Tone(d, 300, 600, 0.09, 0.25, 1); break;
    case Sfx::ChompB: Tone(d, 600, 300, 0.09, 0.25, 1); break;
    case Sfx::EatGhost: Tone(d, 200, 1400, 0.30, 0.25); break;
    case Sfx::EatFruit:
        Tone(d, 880, 880, 0.07, 0.25);
        Tone(d, 1320, 1320, 0.07, 0.25);
        Tone(d, 1760, 1760, 0.12, 0.25);
        break;
    case Sfx::Death:
        for (int i = 0; i < 5; ++i) Tone(d, 900 - i * 120, 250 - i * 25, 0.25, 0.25, 1);
        Tone(d, 300, 80, 0.2, 0.25, 1);
        break;
    case Sfx::ExtraLife:
        for (double f : { 523.0, 659.0, 784.0, 1047.0, 1319.0 }) Tone(d, f, f, 0.08, 0.22);
        break;
    case Sfx::Siren1: case Sfx::Siren2: case Sfx::Siren3: case Sfx::Siren4: {
        // wailing siren: sweep up then down; higher and faster as the level empties
        const int tier = static_cast<int>(s) - static_cast<int>(Sfx::Siren1);
        const double lo = 330 + tier * 50, hi = 520 + tier * 70, half = 0.30 - tier * 0.05;
        Tone(d, lo, hi, half, 0.10, 1, false);
        Tone(d, hi, lo, half, 0.10, 1, false);
        break;
    }
    case Sfx::Frightened:
        for (int i = 0; i < 2; ++i) {  // fast warble while ghosts are blue
            Tone(d, 220, 330, 0.07, 0.10, 0, false);
            Tone(d, 330, 220, 0.07, 0.10, 0, false);
        }
        break;
    case Sfx::Eyes:
        for (int i = 0; i < 2; ++i) Tone(d, 1400, 500, 0.10, 0.10, 1, false);  // ghost eyes racing home
        break;
    default: break;
    }
    return d;
}

}  // namespace

namespace Audio {

void Init() {
    if (g_inited) return;
    g_inited = true;
    WAVEFORMATEX fmt = {};
    fmt.wFormatTag = WAVE_FORMAT_PCM;
    fmt.nChannels = 1;
    fmt.nSamplesPerSec = SAMPLE_RATE;
    fmt.wBitsPerSample = 16;
    fmt.nBlockAlign = fmt.nChannels * fmt.wBitsPerSample / 8;
    fmt.nAvgBytesPerSec = fmt.nSamplesPerSec * fmt.nBlockAlign;

    for (int i = 0; i < static_cast<int>(Sfx::Count); ++i) {
        Voice& v = g_voices[i];
        v.data = Build(static_cast<Sfx>(i));
        if (v.data.empty()) continue;
        if (waveOutOpen(&v.h, WAVE_MAPPER, &fmt, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) continue;
        v.hdr.lpData = reinterpret_cast<LPSTR>(v.data.data());
        v.hdr.dwBufferLength = static_cast<DWORD>(v.data.size() * sizeof(short));
        if (waveOutPrepareHeader(v.h, &v.hdr, sizeof(WAVEHDR)) != MMSYSERR_NOERROR) {
            waveOutClose(v.h);
            v.h = nullptr;
            continue;
        }
        v.loop = (i >= static_cast<int>(Sfx::Siren1));
        v.ok = true;
    }
}

void Shutdown() {
    if (!g_inited) return;
    for (auto& v : g_voices) {
        if (!v.ok) continue;
        waveOutReset(v.h);
        waveOutUnprepareHeader(v.h, &v.hdr, sizeof(WAVEHDR));
        waveOutClose(v.h);
        v.ok = false;
    }
    g_inited = false;
    g_ambient = Sfx::Count;
}

void Play(Sfx s) {
    if (g_muted) return;
    if (!g_inited) Init();
    Voice& v = g_voices[static_cast<int>(s)];
    if (!v.ok) return;
    waveOutReset(v.h);  // stop it if still playing, then restart from the beginning
    v.hdr.dwFlags &= ~(WHDR_BEGINLOOP | WHDR_ENDLOOP);
    v.hdr.dwLoops = 0;
    waveOutWrite(v.h, &v.hdr, sizeof(WAVEHDR));
}

void SetAmbient(Sfx s) {
    if (g_muted || !g_inited) s = Sfx::Count;
    if (s == g_ambient) return;
    if (g_ambient != Sfx::Count) {
        Voice& old = g_voices[static_cast<int>(g_ambient)];
        if (old.ok) waveOutReset(old.h);
    }
    g_ambient = s;
    if (s == Sfx::Count) return;
    Voice& v = g_voices[static_cast<int>(s)];
    if (!v.ok || !v.loop) return;
    waveOutReset(v.h);
    v.hdr.dwFlags |= WHDR_BEGINLOOP | WHDR_ENDLOOP;
    v.hdr.dwLoops = 1000000;  // effectively forever; stopped with waveOutReset
    waveOutWrite(v.h, &v.hdr, sizeof(WAVEHDR));
}

void ToggleMute() {
    g_muted = !g_muted;
    if (g_muted)
        for (auto& v : g_voices)
            if (v.ok) waveOutReset(v.h);
    g_ambient = Sfx::Count;  // lets SetAmbient restart the loop after unmuting
}

bool IsMuted() { return g_muted; }

}  // namespace Audio

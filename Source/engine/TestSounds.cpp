#include "TestSounds.h"
#include <algorithm>
#include <cmath>

namespace bfa
{
namespace
{
constexpr float twoPi = 6.28318530718f;
inline float noise (uint32_t& s) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float) (int32_t) s * (1.0f / 2147483648.0f); }
inline float wrap (float p) { return p - std::floor (p); }
inline float saw (float p) { return 2.f * p - 1.f; }
inline float mtof (float n) { return 440.f * std::pow (2.f, (n - 69.f) / 12.f); }
// inviluppo ADSR in secondi
inline float adsr (float t, float a, float d, float s) { if (t < a) return t / a; t -= a; return s + (1.f - s) * std::exp (-t / std::max (0.001f, d)); }
}

void TestSounds::prepare (double sampleRate)
{
    sr = sampleRate;
    for (auto& v : voices) v = Voice();
    gain.fill (1.f); chanVol.fill (100.f / 127.f); expr.fill (1.f); sustain.fill (false); bend.fill (0.f);
    // posizione nello spazio di ogni parte
    const float p[NumOutParts] = { 0.62f, 0.5f, 0.5f, 0.35f, 0.66f, 0.5f, 0.42f, 0.58f, 0.5f, 0.5f };
    for (int i = 0; i < NumOutParts; ++i) pan[(size_t) i] = p[i];
}

TestSounds::Kind TestSounds::kindFor (int part) const noexcept
{
    switch (part)
    {
        case Drum: case Perc: return Kind::Drum;
        case Bass: return Kind::Bass;
        case Acc1: return Kind::EPiano;
        case Acc2: return Kind::Pluck;
        case Pad: return Kind::Pad;
        case Phr1: return Kind::Lead;
        case Phr2: return Kind::Flute;
        case Right: return Kind::EPiano;
        default: return Kind::Organ;
    }
}

void TestSounds::noteOn (int part, int note, int vel) noexcept
{
    const Kind k = kindFor (part);
    if (k == Kind::Drum && (note == 42 || note == 44))      // charleston chiuso: chiude l'aperto
        for (auto& v : voices) if (v.active && v.part == part && v.note == 46 && ! v.released) { v.released = true; v.relLevel = v.env; v.relT = 0; }
    Voice* free = nullptr;
    for (auto& v : voices) if (! v.active) { free = &v; break; }
    if (free == nullptr)
    {
        free = &voices[0];
        for (auto& v : voices) if (v.age < free->age) free = &v;    // ruba la più vecchia
    }
    Voice& v = *free;
    v = Voice();
    v.active = true; v.part = part; v.note = note; v.kind = k;
    v.vel = vel / 127.f;
    v.freq = mtof ((float) note);
    v.seed = 0x9e3779b9u ^ (uint32_t) (note * 7919 + part * 104729 + (int) clock);
    v.age = ++clock;
}

void TestSounds::noteOff (int part, int note) noexcept
{
    for (auto& v : voices)
        if (v.active && v.part == part && v.note == note && ! v.released && v.kind != Kind::Drum)
        {
            if (sustain[(size_t) part]) { v.relT = -1; continue; }   // segnata: si spegne al rilascio del pedale
            v.released = true; v.relLevel = v.env; v.relT = 0;
        }
}

void TestSounds::handle (int part, const uint8_t* b, int size) noexcept
{
    if (part < 0 || part >= NumOutParts || size < 1) return;
    const int hi = b[0] & 0xf0;
    if (hi == 0x90 && size >= 3 && b[2] > 0) noteOn (part, b[1], b[2]);
    else if ((hi == 0x80 || hi == 0x90) && size >= 3) noteOff (part, b[1]);
    else if (hi == 0xb0 && size >= 3)
    {
        switch (b[1])
        {
            case 7: chanVol[(size_t) part] = b[2] / 127.f; break;
            case 10: pan[(size_t) part] = b[2] / 127.f; break;
            case 11: expr[(size_t) part] = b[2] / 127.f; break;
            case 64:
                sustain[(size_t) part] = b[2] >= 64;
                if (! sustain[(size_t) part])
                    for (auto& v : voices)
                        if (v.active && v.part == part && v.relT < 0) { v.released = true; v.relLevel = v.env; v.relT = 0; }
                break;
            case 120: case 123:
                for (auto& v : voices) if (v.active && v.part == part) { v.released = true; v.relLevel = v.env; v.relT = 0; }
                break;
            default: break;
        }
    }
    else if (hi == 0xe0 && size >= 3) bend[(size_t) part] = ((b[2] << 7 | b[1]) - 8192) / 8192.f;
}

void TestSounds::panic() noexcept
{
    for (auto& v : voices) v.active = false;
    sustain.fill (false);
    bend.fill (0.f);
}

float TestSounds::drum (Voice& v) noexcept
{
    const float t = v.t, dt = 1.f / (float) sr;
    float out = 0;
    auto hpNoise = [&] { const float n = noise (v.seed); const float h = n - v.prevIn + 0.6f * v.hp; v.prevIn = n; v.hp = h; return h; };
    auto sine = [&] (float f) { v.ph1 = wrap (v.ph1 + f * dt); return std::sin (twoPi * v.ph1); };
    switch (v.note)
    {
        case 35: case 36: out = sine (48.f + 110.f * std::exp (-t * 30.f)) * std::exp (-t * 6.f) * 1.3f + noise (v.seed) * std::exp (-t * 300.f) * 0.3f; break;
        case 37: out = (sine (820.f) * 0.5f + hpNoise() * 0.6f) * std::exp (-t * 45.f); break;
        case 38: case 40: out = sine (185.f) * std::exp (-t * 22.f) * 0.6f + hpNoise() * std::exp (-t * 13.f) * 0.75f; break;
        case 39:
        {
            const float burst = std::exp (-std::fmod (t, 0.011f) * 300.f) * (t < 0.033f ? 1.f : 0.f) + std::exp (-t * 14.f) * (t >= 0.033f ? 1.f : 0.f);
            out = hpNoise() * burst * 0.7f; break;
        }
        case 42: case 44: out = hpNoise() * std::exp (-t * 50.f) * 0.38f; break;
        case 46: out = hpNoise() * std::exp (-t * 5.f) * 0.32f; break;
        case 41: case 43: case 45: case 47: case 48: case 50:
        {
            const float f0 = 70.f + (v.note - 41) * 14.f;
            out = sine (f0 * (1.f + 0.5f * std::exp (-t * 20.f))) * std::exp (-t * 6.f); break;
        }
        case 49: case 52: case 55: case 57: out = hpNoise() * std::exp (-t * 1.6f) * 0.32f; break;
        case 51: case 53: case 59: out = (hpNoise() * 0.18f + std::sin (twoPi * wrap (v.ph2 += 3240.f * dt)) * 0.06f) * std::exp (-t * 1.3f); break;
        case 54: out = hpNoise() * std::exp (-t * 12.f) * 0.32f; break;
        case 56: out = ((wrap (v.ph1 += 540.f * dt) < 0.5f ? 1.f : -1.f) + (wrap (v.ph2 += 800.f * dt) < 0.5f ? 1.f : -1.f)) * std::exp (-t * 9.f) * 0.12f; break;
        case 69: case 70: case 82: out = hpNoise() * std::exp (-t * 25.f) * 0.3f; break;
        case 75: case 76: case 77: out = sine (v.note == 75 ? 2500.f : 1600.f) * std::exp (-t * 30.f) * 0.5f; break;
        default: out = sine (std::min (v.freq * 2.f, 1200.f)) * std::exp (-t * 14.f) * 0.5f; break;
    }
    if (t > 3.f) v.active = false;
    return out;
}

float TestSounds::tone (Voice& v) noexcept
{
    const float dt = 1.f / (float) sr;
    const float f = v.freq * std::pow (2.f, bend[(size_t) v.part] * 2.f / 12.f);
    const float t = v.t;
    float amp = 0, x = 0, cutoff = 4000;
    v.ph1 = wrap (v.ph1 + f * dt);
    switch (v.kind)
    {
        case Kind::Bass:
            v.ph2 = wrap (v.ph2 + f * 0.5f * dt);
            x = saw (v.ph1) * 0.6f + std::sin (twoPi * v.ph2) * 0.5f;
            amp = adsr (t, 0.003f, 0.35f, 0.55f);
            cutoff = 220.f + 1400.f * v.vel * std::exp (-t * 7.f);
            break;
        case Kind::EPiano:
        {
            const float idx = 1.4f * std::exp (-t * 3.f) * (0.5f + v.vel);
            v.ph2 = wrap (v.ph2 + f * dt);
            x = std::sin (twoPi * v.ph1 + idx * std::sin (twoPi * v.ph2)) * 0.6f;
            amp = adsr (t, 0.002f, 1.1f, 0.12f);
            cutoff = 6000;
            break;
        }
        case Kind::Pluck:
            x = saw (v.ph1) * 0.45f;
            amp = adsr (t, 0.001f, 0.35f, 0.f);
            cutoff = 400.f + 2600.f * std::exp (-t * 5.f);
            break;
        case Kind::Pad:
            v.ph2 = wrap (v.ph2 + f * 1.006f * dt);
            v.ph3 = wrap (v.ph3 + f * 0.994f * dt);
            x = (saw (v.ph1) + saw (v.ph2) + saw (v.ph3)) * 0.18f;
            amp = adsr (t, 0.35f, 0.8f, 0.8f);
            cutoff = 1500;
            break;
        case Kind::Lead:
            x = (v.ph1 < 0.3f ? 1.f : -1.f) * 0.3f;
            amp = adsr (t, 0.008f, 0.3f, 0.65f);
            cutoff = 2800;
            break;
        case Kind::Flute:
            v.ph2 = wrap (v.ph2 + f * 3.f * dt);
            x = (std::sin (twoPi * v.ph1) + 0.12f * std::sin (twoPi * v.ph2) + 0.03f * noise (v.seed)) * 0.5f;
            amp = adsr (t, 0.05f, 0.4f, 0.8f);
            cutoff = 5000;
            break;
        case Kind::Organ:
        default:
            x = (std::sin (twoPi * v.ph1) + 0.5f * std::sin (twoPi * wrap (v.ph1 * 2.f)) + 0.3f * std::sin (twoPi * wrap (v.ph1 * 3.f))
                 + 0.2f * std::sin (twoPi * wrap (v.ph1 * 4.f))) * 0.3f;
            amp = adsr (t, 0.005f, 1.f, 1.f);
            cutoff = 7000;
            break;
    }
    if ((clock + (uint32_t) v.note) % 16 == 0 || v.coef <= 0.f)
        v.coef = 1.f - std::exp (-twoPi * std::min (cutoff, (float) sr * 0.45f) * dt);
    v.lp1 += v.coef * (x - v.lp1);
    v.lp2 += v.coef * (v.lp1 - v.lp2);
    v.env = amp;
    if (v.released)
    {
        const float rel = v.kind == Kind::Pad ? 0.7f : v.kind == Kind::Organ ? 0.05f : v.kind == Kind::Bass ? 0.08f : 0.3f;
        v.relT += dt;
        amp = v.relLevel * std::exp (-v.relT / (rel * 0.3f));
        if (v.relT > rel * 2.f) v.active = false;
    }
    if (t > 30.f) v.active = false;
    return v.lp2 * amp * (0.35f + 0.65f * v.vel);
}

void TestSounds::render (float* L, float* R, int n) noexcept
{
    const float dt = 1.f / (float) sr;
    for (int i = 0; i < n; ++i)
    {
        ++clock;
        float l = 0, r = 0;
        for (auto& v : voices)
        {
            if (! v.active) continue;
            const float s = v.kind == Kind::Drum ? drum (v) * (0.4f + 0.6f * v.vel) : tone (v);
            v.t += dt;
            const size_t p = (size_t) v.part;
            const float g = s * gain[p] * chanVol[p] * expr[p];
            float pn = pan[p];
            if (v.kind == Kind::Drum) pn = std::clamp (pn + ((v.note % 7) - 3) * 0.05f, 0.f, 1.f);
            l += g * std::sqrt (1.f - pn);
            r += g * std::sqrt (pn);
        }
        L[i] += std::tanh (l * master);
        R[i] += std::tanh (r * master);
    }
}
}

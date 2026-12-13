#include "AudioPlayer.h"

#include <rubberband/RubberBandStretcher.h>

#include <algorithm>
#include <cmath>

namespace bfa
{
using RubberBand::RubberBandStretcher;

AudioPlayer::AudioPlayer() = default;
AudioPlayer::~AudioPlayer() = default;

void AudioPlayer::prepare (double rate, int maxBlock)
{
    hostRate = rate > 0 ? rate : 44100;
    chunk = std::max (256, std::min (4096, maxBlock));
    // R2 ("faster"): in tempo reale costa poco anche sui Mac Intel. Canali insieme per non spostare l'immagine stereo;
    // PitchHighConsistency permette di cambiare tonalità mentre suona senza scatti.
    const auto opts = RubberBandStretcher::OptionProcessRealTime | RubberBandStretcher::OptionEngineFaster
                    | RubberBandStretcher::OptionPitchHighConsistency | RubberBandStretcher::OptionChannelsTogether;
    rb = std::make_unique<RubberBandStretcher> ((size_t) hostRate, 2, opts, 1.0, 1.0);
    rb->setMaxProcessSize ((size_t) chunk);
    inL.assign ((size_t) chunk, 0.f); inR.assign ((size_t) chunk, 0.f);
    outBufL.assign ((size_t) chunk, 0.f); outBufR.assign ((size_t) chunk, 0.f);
    stop();
}

void AudioPlayer::setClip (const AudioClip* c) noexcept
{
    if (c == cl) return;
    stop();
    cl = c;
}

void AudioPlayer::play() noexcept
{
    if (cl == nullptr || cl->frames() == 0) return;
    if (isPlaying) { isPaused = false; return; }
    isPlaying = true;
    isPaused = false;
    stretch = usedStretch = false;
    srcPos = 0;
    clipPos = 0;
    lastGain = 0.f;   // parte da zero e sale nel primo blocco
}

void AudioPlayer::pause() noexcept
{
    if (isPlaying) isPaused = ! isPaused;
}

void AudioPlayer::stop() noexcept
{
    isPlaying = isPaused = stretch = false;
    srcPos = 0;
    clipPos = 0;
    toDrop = 0;
}

void AudioPlayer::rewind() noexcept
{
    const bool was = isPlaying, wasPaused = isPaused;
    stop();
    if (was) { play(); isPaused = wasPaused; }
}

void AudioPlayer::finish() noexcept
{
    stop();
    ++ends;
}

void AudioPlayer::startStretch (double ratio, double pitch) noexcept
{
    if (rb == nullptr) return;
    rb->reset();
    rb->setTimeRatio (ratio);
    rb->setPitchScale (pitch);
    lastRatio = ratio;
    lastPitch = pitch;
    // Rubber Band vuole un po' di silenzio davanti e restituisce un ritardo fisso da scartare:
    // così il primo campione che esce corrisponde alla posizione del brano da cui riprendiamo.
    std::fill (inL.begin(), inL.end(), 0.f);
    std::fill (inR.begin(), inR.end(), 0.f);
    const float* ins[2] = { inL.data(), inR.data() };
    for (size_t pad = rb->getPreferredStartPad(); pad > 0;)
    {
        const size_t k = std::min (pad, (size_t) chunk);
        rb->process (ins, k, false);
        pad -= k;
    }
    toDrop = (int) rb->getStartDelay();
    srcPos = (size_t) clipPos;
    stretch = true;
    usedStretch = true;
}

void AudioPlayer::run (float* outL, float* outR, int n, double speed, int transpose, float gain) noexcept
{
    if (cl == nullptr || ! isPlaying || isPaused || n <= 0) return;
    const size_t len = cl->frames();
    const double rateRatio = hostRate / cl->sampleRate;
    speed = std::clamp (speed, 0.25, 2.0);
    // il file a 44,1 kHz su una scheda a 48 kHz: più campioni in uscita (ratio) e la stessa altezza,
    // quindi la tonalità va riportata giù dello stesso rapporto
    const double ratio = rateRatio / speed, pitch = std::pow (2.0, transpose / 12.0) / rateRatio;
    const bool need = std::abs (speed - 1.0) > 1e-4 || transpose != 0 || std::abs (rateRatio - 1.0) > 1e-9;
    // senza cambi il brano esce com'è; al primo cambio si passa a Rubber Band fino allo stop
    if (need && ! stretch) startStretch (ratio, pitch);
    if (stretch && rb != nullptr)
    {
        if (ratio != lastRatio) { rb->setTimeRatio (ratio); lastRatio = ratio; }
        if (pitch != lastPitch) { rb->setPitchScale (pitch); lastPitch = pitch; }
    }

    const float g0 = lastGain < 0 ? gain : lastGain;
    const float dg = (gain - g0) / (float) n;
    lastGain = gain;
    auto mix = [&] (const float* l, const float* r, int at, int k)
    {
        for (int i = 0; i < k; ++i)
        {
            const float g = g0 + dg * (float) (at + i);
            outL[at + i] += l[i] * g;
            outR[at + i] += r[i] * g;
        }
    };

    if (! stretch)
    {
        const int k = (int) std::min ((size_t) n, len - std::min (len, srcPos));
        if (k > 0) mix (cl->left.data() + srcPos, cl->right.data() + srcPos, 0, k);
        srcPos += (size_t) n;
        clipPos += n;
        if (srcPos >= len) finish();
        return;
    }

    float* outs[2] = { outBufL.data(), outBufR.data() };
    const float* ins[2] = { inL.data(), inR.data() };
    int done = 0, guard = 0;
    while (done < n && ++guard < 256)
    {
        const int avail = rb->available();
        if (avail > 0)
        {
            if (toDrop > 0)
            {
                const int d = std::min ({ avail, toDrop, chunk });
                rb->retrieve (outs, (size_t) d);
                toDrop -= d;
                continue;
            }
            const int k = std::min ({ avail, n - done, chunk });
            rb->retrieve (outs, (size_t) k);
            mix (outBufL.data(), outBufR.data(), done, k);
            done += k;
            clipPos += k / ratio;
            continue;
        }
        size_t req = rb->getSamplesRequired();
        req = std::clamp (req, (size_t) 1, (size_t) chunk);
        for (size_t i = 0; i < req; ++i)
        {
            const size_t p = srcPos + i;
            inL[i] = p < len ? cl->left[p] : 0.f;
            inR[i] = p < len ? cl->right[p] : 0.f;
        }
        srcPos += req;
        rb->process (ins, req, false);
    }
    if (clipPos >= (double) len) finish();
}

}

// See pad_player.h.
#include "pad_player.h"

#include <algorithm>
#include <cmath>

namespace cd {

void PadPlayer::hit(int pad, float vel)
{
    if (pad < 0 || pad >= NPADS) return;
    hits_[pad].store(1 + (int)std::lround(std::max(0.0f, std::min(1.0f, vel)) * 126.0f));
}

void PadPlayer::allOff()
{
    for (int i = 0; i < NPADS; ++i)
    {
        if (v_[i].on) v_[i].releasing = true;
        v_[i].waiting = v_[i].held = false;
    }
}

// CHOKE: this pad starts, the others fade out in 5 ms (one that has not sounded yet, in the same chord, just goes)
void PadPlayer::chokeOthers(int pad)
{
    for (int k = 0; k < NPADS; ++k)
    {
        if (k == pad) continue;
        Voice &v = v_[k];
        v.held = v.waiting = false;
        if (v.on && v.pos <= 0) v.on = false;
        else if (v.on) v.releasing = true;
    }
}

int PadPlayer::startFrame(const Voice &v, int from, double sr, const Clock &clk) const
{
    if (!clk.valid || !clk.playing) return from;   // the transport stopped while it waited: now
    const double sf = (v.startPpq - clk.ppq) / (clk.bpm / 60.0 / sr);
    return sf > 1e9 ? 1000000000 : std::max(from, (int)std::ceil(sf));
}

// a hit at frame `offset`: now, or (quantize, transport running) on the next beat / bar. startAt: set to offset when the voice starts now
// (the caller renders from there).
void PadPlayer::hitAt(int pad, float vel, int offset, bool screen, const Clock &clk, double ppqPerFrame, int *startAt)
{
    Voice &v = v_[pad];
    const int m = modeOf(pad);
    if (screen && m != PAD_ONESHOT && v.held && (v.on || v.waiting))
    {   // a second tap on a latched HOLD / LOOP pad stops it
        v.held = false;
        v.waiting = false;
        if (v.on) v.releasing = true;
        return;
    }
    v.held = screen ? m != PAD_ONESHOT : true;
    v.vel = vel;
    const int q = quantize.load(std::memory_order_relaxed);
    if (q != Q_OFF && clk.valid && clk.playing && ppqPerFrame > 0)
    {
        const double grid = q == Q_BAR ? 4.0 : 1.0;
        const double at = clk.ppq + offset * ppqPerFrame;
        v.startPpq = std::ceil(at / grid - 1e-4) * grid;
        v.waiting = true;
        if (choke.load(std::memory_order_relaxed))   // the last pad hit gets the beat; what sounds goes on until then
            for (int k = 0; k < NPADS; ++k) if (k != pad && v_[k].waiting) v_[k].waiting = v_[k].held = false;
        return;
    }
    if (choke.load(std::memory_order_relaxed)) chokeOthers(pad);
    v.waiting = false;
    v.ramp = v.on && !v.releasing ? 0.0f : 1.0f;   // cutting a sounding pad short: a 2 ms ramp, no click
    v.on = true;
    v.releasing = false;
    v.env = 1.0f;
    v.pos = 0;
    *startAt = offset;
}

void PadPlayer::render(int pad, float *L, float *R, int from, int to, double sr, const Clock &clk)
{
    Voice &v = v_[pad];
    const PadBuffer *b = bank_.current[pad];
    if (!b || b->frames() < 2) { v.on = v.waiting = false; return; }
    int i = from;
    if (v.waiting)
    {
        i = startFrame(v, from, sr, clk);
        if (i >= to) return;
        v.waiting = false;
        v.ramp = v.on && !v.releasing ? 0.0f : 1.0f;
        v.on = true;
        v.releasing = false;
        v.env = 1.0f;
        v.pos = 0;
    }
    if (!v.on) return;
    double rate = 44100.0 / sr;
    if (lock.load(std::memory_order_relaxed) && clk.valid && clk.bpm > 0 && b->bpm > 0)
        rate *= std::max(0.5, std::min(2.0, clk.bpm / b->bpm));
    const size_t frames = b->frames();
    const float *lr = b->lr.data();
    const float g = gain.load(std::memory_order_relaxed) * v.vel;
    const float relStep = (float)(1.0 / (0.005 * sr)), rampStep = (float)(1.0 / (0.002 * sr));
    const bool loop = modeOf(pad) == PAD_LOOP;
    for (; i < to; ++i)
    {
        if (v.releasing)
        {
            v.env -= relStep;
            if (v.env <= 0) { v.on = false; break; }
        }
        if (v.ramp < 1.0f) v.ramp = std::min(1.0f, v.ramp + rampStep);
        const size_t k = (size_t)v.pos;
        const float f = (float)(v.pos - (double)k);
        const size_t k1 = k + 1 < frames ? k + 1 : (loop ? 0 : k);
        const float a = g * v.env * v.ramp;
        L[i] += a * (lr[k * 2] + (lr[k1 * 2] - lr[k * 2]) * f);
        R[i] += a * (lr[k * 2 + 1] + (lr[k1 * 2 + 1] - lr[k * 2 + 1]) * f);
        v.pos += rate;
        if (v.pos >= (double)frames)
        {
            if (loop && v.held) v.pos -= (double)frames;
            else { v.on = false; break; }
        }
    }
}

// the key (or the finger) lifts: HOLD and LOOP pads stop, a ONE SHOT plays out
void PadPlayer::releaseAt(int pad)
{
    Voice &v = v_[pad];
    v.held = false;
    if (modeOf(pad) != PAD_ONESHOT)
    {
        v.waiting = false;
        if (v.on) v.releasing = true;
    }
}

void PadPlayer::process(float *L, float *R, int n, double sr, const Clock &clk, const Event *ev, int nev)
{
    if (sr <= 0) return;
    const double ppf = clk.bpm > 0 ? clk.bpm / 60.0 / sr : 0.0;
    for (int p = 0; p < NPADS; ++p)
    {
        if (bank_.adopt(p))
        {
            nAdopt.fetch_add(1, std::memory_order_relaxed);   // new audio for this pad (an edit): a pad that was sounding starts again on the new cut, so you hear the edit
            Voice &v = v_[p];
            if (v.on || v.waiting) { v.waiting = false; v.on = true; v.releasing = false; v.env = 1.0f; v.ramp = 0.0f; v.pos = 0; }
        }
        if (const int h = hits_[p].exchange(0))
        {
            int at = -1;
            nHits.fetch_add(1, std::memory_order_relaxed);
            hitAt(p, (float)(h - 1) / 126.0f, 0, true, clk, ppf, &at);
        }
    }
    // render up to each event, apply it, go on: a hit lands on its own frame
    int cur = 0;
    for (int e = 0; e <= nev; ++e)
    {
        const int upto = e < nev ? std::max(cur, std::min(n, ev[e].offset)) : n;
        while (cur < upto)
        {
            int stop = upto;
            if (choke.load(std::memory_order_relaxed))
                for (int p = 0; p < NPADS; ++p)   // stop where a waiting pad starts, so that it cuts the others on that frame
                    if (v_[p].waiting && bank_.current[p])
                    {
                        const int f = startFrame(v_[p], cur, sr, clk);
                        if (f <= cur) { chokeOthers(p); break; }
                        stop = std::min(stop, f);
                    }
            for (int p = 0; p < NPADS; ++p) render(p, L, R, cur, stop, sr, clk);
            cur = stop;
        }
        if (e == nev) break;
        const Event &x = ev[e];
        if (x.pad < 0 || x.pad >= NPADS) continue;
        (x.on ? nOn : nOff).fetch_add(1, std::memory_order_relaxed);
        if (x.on)
        {
            int at = -1;
            hitAt(x.pad, x.vel, x.offset, false, clk, ppf, &at);
        }
        else releaseAt(x.pad);
    }
    for (int p = 0; p < NPADS; ++p) playing_[p].store(v_[p].on || v_[p].waiting, std::memory_order_relaxed);
}

} // namespace cd

// See export.h.
#include "export.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace cd {
namespace {

void put16(std::vector<uint8_t> &b, uint32_t v) { b.push_back((uint8_t)v); b.push_back((uint8_t)(v >> 8)); }
void put32(std::vector<uint8_t> &b, uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back((uint8_t)(v >> (8 * i))); }
void tag(std::vector<uint8_t> &b, const char *t) { b.insert(b.end(), t, t + 4); }

bool finish(const std::string &path, const std::vector<uint8_t> &head, const std::vector<uint8_t> &data, std::string *err)
{
    const std::string tmp = path + ".tmp";
    FILE *f = std::fopen(tmp.c_str(), "wb");
    if (!f) { if (err) *err = "cannot write " + tmp; return false; }
    bool ok = std::fwrite(head.data(), 1, head.size(), f) == head.size();
    if (ok && !data.empty()) ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
    ok = std::fclose(f) == 0 && ok;
    if (ok) ok = std::rename(tmp.c_str(), path.c_str()) == 0;
    if (!ok) { std::remove(tmp.c_str()); if (err) *err = "cannot write " + path; }
    return ok;
}

std::string xml_escape(const std::string &s)
{
    std::string o;
    for (char c : s)
    {
        switch (c)
        {
        case '&': o += "&amp;"; break;
        case '<': o += "&lt;"; break;
        case '>': o += "&gt;"; break;
        case '"': o += "&quot;"; break;
        default: o += c;
        }
    }
    return o;
}

} // namespace

void atem_key(int key, std::string &note, std::string &scale)
{
    static const char *const NOTES[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    if (key < 0 || key >= 24) { note.clear(); scale.clear(); return; }
    note = NOTES[key % 12];
    scale = key < 12 ? "Major" : "Natural Minor";
}

bool write_wav(const std::string &path, const float *frames, size_t nframes, const WavInfo &w, std::string *err)
{
    if (!frames || nframes < 2 || (w.channels != 1 && w.channels != 2) || (w.bits != 16 && w.bits != 24) || w.sr <= 0)
    {
        if (err) *err = "nothing to write";
        return false;
    }
    const uint32_t bps = (uint32_t)w.bits / 8, align = bps * (uint32_t)w.channels;
    const uint32_t end = (uint32_t)nframes - 1;   // the MPC's own full-length end (exclusive end, last frame not played)
    std::vector<uint8_t> h;
    tag(h, "RIFF"); put32(h, 0); tag(h, "WAVE");   // size patched below
    // fmt: plain PCM, 16 bytes
    tag(h, "fmt "); put32(h, 16);
    put16(h, 1); put16(h, (uint32_t)w.channels); put32(h, (uint32_t)w.sr); put32(h, (uint32_t)w.sr * align); put16(h, align); put16(h, (uint32_t)w.bits);
    // atem: region, bars and key (JSON, size even, pad NUL counted in it)
    {
        std::string note, scale;
        atem_key(w.key, note, scale);
        char buf[1024];
        int n = std::snprintf(buf, sizeof buf,
            "{\n    \"version\": 1,\n    \"value0\": {\n        \"defaultSlice\": {\n"
            "            \"Start\": 0,\n            \"End\": %u,\n            \"LoopStart\": 0,\n            \"LoopMode\": %d,\n"
            "            \"PulsePosition\": 0,\n            \"LoopCrossfadeLength\": 0,\n            \"LoopCrossfadeType\": 0,\n"
            "            \"TailLength\": 0.0,\n            \"TailLoopPosition\": 0.5,\n            \"NumLoopRepeats\": 0\n        },\n"
            "        \"numBars\": %d,\n        \"Num slices\": 0\n    }",
            end, w.loop ? 1 : 0, w.bars > 0 ? w.bars : 2);
        std::string js(buf, (size_t)std::max(0, n));
        if (!note.empty()) js += ",\n    \"value1\": {\n        \"version\": 1,\n        \"note\": \"" + note + "\",\n        \"scale\": \"" + scale + "\"\n    }";
        js += "\n}";
        if (js.size() % 2) js += '\0';
        tag(h, "atem"); put32(h, (uint32_t)js.size());
        h.insert(h.end(), js.begin(), js.end());
    }
    // smpl: one forward loop record over the whole sample, and the Akai extension (version 3, 34 bytes): 94 bytes
    {
        tag(h, "smpl"); put32(h, 36 + 24 + 34);
        put32(h, 0x01000047u); put32(h, 0x5Eu); put32(h, (uint32_t)(1000000000u / (uint32_t)w.sr)); put32(h, 60);
        put32(h, 0); put32(h, 25); put32(h, 0); put32(h, 1); put32(h, 0);
        put32(h, 0); put32(h, 0); put32(h, 0); put32(h, end); put32(h, 0); put32(h, 0);     // loop: id, forward, 0..end, fraction, repeats
        h.push_back(3); h.push_back(0); h.push_back(60); h.push_back(0); h.push_back(0); h.push_back(0);   // version, type, root, semi, fine, looptune
        put16(h, w.loop ? 2 : 0); put16(h, 0);                                                   // looptype, splitN
        put16(h, 0); put16(h, 0); put16(h, end & 0xFFFF); put16(h, end >> 16);                  // playfrom, playto
        put16(h, 0); put32(h, 0); put16(h, 0);                                                    // tempo (ignored), crossfade, curve
        float tl = 0.0f, tp = 0.5f;
        uint32_t u;
        std::memcpy(&u, &tl, 4); put32(h, u);
        std::memcpy(&u, &tp, 4); put32(h, u);
    }
    // meta: tempo x 1000 (left out for "no tempo": 0 would read as 20 bpm)
    if (w.bpm > 0)
    {
        tag(h, "meta"); put32(h, 4);
        put32(h, (uint32_t)std::lround(std::max(20.0, std::min(999.0, w.bpm)) * 1000.0));
    }
    // data, last
    std::vector<uint8_t> d;
    const size_t ns = nframes * (size_t)w.channels;
    d.reserve(ns * bps + 1);
    for (size_t i = 0; i < ns; ++i)
    {
        const float v = std::max(-1.0f, std::min(1.0f, frames[i]));
        if (w.bits == 16)
        {
            const int32_t x = (int32_t)std::lround(v * 32767.0f);
            put16(d, (uint32_t)(uint16_t)(int16_t)x);
        }
        else
        {
            const int32_t x = (int32_t)std::lround(v * 8388607.0f);
            d.push_back((uint8_t)x); d.push_back((uint8_t)(x >> 8)); d.push_back((uint8_t)(x >> 16));
        }
    }
    tag(h, "data"); put32(h, (uint32_t)d.size());
    const bool pad = d.size() % 2 != 0;   // the standard pad byte after an odd data chunk (it is last, so the MPC never reads past it)
    if (pad) d.push_back(0);
    const uint32_t riff = (uint32_t)(h.size() + d.size() - 8);
    for (int i = 0; i < 4; ++i) h[4 + (size_t)i] = (uint8_t)(riff >> (8 * i));
    return finish(path, h, d, err);
}

size_t tidy_edges(std::vector<float> &f, int ch, int sr)
{
    if (ch < 1 || sr <= 0) return 0;
    size_t n = f.size() / (size_t)ch;
    if (n < 16) return 0;
    auto mid = [&](size_t i) { float s = 0; for (int c = 0; c < ch; ++c) s += f[i * (size_t)ch + (size_t)c]; return s; };
    // nearest zero crossing of the mid signal within 1 ms after the start (moving later keeps the attack's timing; earlier would
    // pull in the end of the bar before)
    size_t drop = 0;
    const size_t lim = std::min(n / 4, (size_t)(sr / 1000));
    for (size_t i = 0; i + 1 < lim; ++i)
    {
        const float a = mid(i), b = mid(i + 1);
        if (a == 0.0f || (a < 0) != (b < 0)) { drop = (a == 0.0f || std::fabs(a) <= std::fabs(b)) ? i : i + 1; break; }
    }
    if (drop) { f.erase(f.begin(), f.begin() + (long)(drop * (size_t)ch)); n -= drop; }
    const size_t fin = std::min(n / 4, (size_t)(sr / 1000)), fout = std::min(n / 4, (size_t)(sr * 3 / 1000));
    for (size_t i = 0; i < fin; ++i)
        for (int c = 0; c < ch; ++c) f[i * (size_t)ch + (size_t)c] *= (float)i / (float)fin;
    for (size_t i = 0; i < fout; ++i)
        for (int c = 0; c < ch; ++c) f[(n - 1 - i) * (size_t)ch + (size_t)c] *= (float)i / (float)fout;
    return drop;
}

bool write_xpm(const std::string &path, const std::string &program, const std::vector<std::string> &samples, std::string *err)
{
    // the MPC's fast paths read `<Program type="` and a line of exactly four spaces + <ProgramName> as text (legacy-xml-programs.md)
    std::string x = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n\n<MPCVObject>\n  <Program type=\"Drum\">\n";
    x += "    <ProgramName>" + xml_escape(program) + "</ProgramName>\n    <Instruments>\n";
    for (size_t i = 0; i < samples.size() && i < 128; ++i)
    {
        if (samples[i].empty()) continue;
        x += "      <Instrument number=\"" + std::to_string(i + 1) + "\">\n";
        x += "        <LowNote>0</LowNote>\n        <HighNote>127</HighNote>\n        <Layers>\n          <Layer number=\"1\">\n";
        x += "            <Active>True</Active>\n            <VelStart>0</VelStart>\n            <VelEnd>127</VelEnd>\n";
        x += "            <SampleName>" + xml_escape(samples[i]) + "</SampleName>\n            <SampleFile></SampleFile>\n";   // name first
        x += "          </Layer>\n        </Layers>\n      </Instrument>\n";
    }
    x += "    </Instruments>\n  </Program>\n</MPCVObject>\n";
    return finish(path, std::vector<uint8_t>(x.begin(), x.end()), {}, err);
}

std::string safe_name(const std::string &s, size_t max)
{
    std::string o;
    bool space = false;
    for (unsigned char c : s)
    {
        if (std::isalnum(c) || c == '_' || c == '-' || c == '#') { if (space && !o.empty()) o += ' '; o += (char)c; space = false; }
        else space = true;   // anything else (punctuation, accents, '/') becomes one space
        if (o.size() >= max) break;
    }
    while (!o.empty() && o.back() == ' ') o.pop_back();
    return o.substr(0, max);
}

} // namespace cd

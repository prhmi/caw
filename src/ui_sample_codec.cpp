#include "app_shared.h"
#include "wav_writer.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <random>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

// src/ui_sample_codec.cpp - the SAMPLE CODEC window of a sample clip (right-click > Decode / encode).
//
// DECODE turns the clip's audio file into plain text; you edit the text however you like; ENCODE
// turns the text back into sound and the clip plays the result. There is no "right" edit: change
// numbers, delete, copy or shuffle lines, type over characters - and listen to what comes out.
//
//   Partials  one line per analysis frame:  @<time>  <freq>:<amp>  <freq>:<amp> ...
//             (the strongest peaks of a Hann FFT). Encode = an additive oscillator bank: partial k
//             of a frame glides to partial k of the next frame. Retune, mute, add partials, stretch time.
//   Slices    one line per slice of the file:  <src s>  <len s>  <speed>  <gain>  <rev>
//             Encode = the slices are played one after another in LINE ORDER (short fades, no
//             clicks). Reorder, repeat, reverse, change speed - a text sequencer of the file.
//   Text      every sample of the mono mix is ONE character ('!' = -1, 'O' = 0, '~' = +1).
//             Encode reads the characters back (databending). Type words, paste text, copy blocks.
//
// The original file is never changed: every encode writes <name>.cawcodec<N>.wav next to it, and
// the clip points to that file (Ctrl+Z on the project returns to the previous file).

namespace {

struct Codec {
    int clipId = 0;
    bool open = true, focusNext = false;
    int mode = 0;                 // 0 partials, 1 slices, 2 text
    float hopMs = 20.f;           // partials: frame step
    int peaks = 12;               // partials: peaks per frame
    float sliceSec = 0.125f;      // slices: slice length
    std::string text, status;
    int decodedMode = -1;         // the mode the text was decoded with (-1 = nothing decoded)
    int sr = 48000, ch = 2;
    double srcDur = 0.0;
    std::vector<float> src;       // the decoded file (interleaved) - Slices reads it again on encode
    int textStride = 1;           // text: samples per character
    // play bar: find / replace and the randomizers
    std::string find, repl;
    int repeat = 4;               // Repeat: how many copies
    float jitter = 10.f;          // Numbers: +/- percent
    bool wholeText = false;       // false = content lines only (comment lines starting with # stay)
    // history: every change of the text (decode, encode, each tool, typing) - click one to go back
    struct Step { std::string label, text; int mode; };
    std::vector<Step> history;
    int historyAt = -1;           // the step the text now shows
    bool typing = false;          // a typing burst is one history step
};
std::vector<std::unique_ptr<Codec>> g_codecs;

// ------------------------------------------------------------------ helpers
void fft(std::vector<std::complex<double>>& a) {   // in place, radix 2, size = power of two
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double ang = -2.0 * 3.14159265358979323846 / (double)len;
        const std::complex<double> wl(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len) {
            std::complex<double> w(1.0, 0.0);
            for (size_t k = 0; k < len / 2; ++k) {
                const std::complex<double> u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v; a[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}
std::vector<float> monoOf(const Codec& c) {
    const size_t F = c.src.size() / (size_t)std::max(1, c.ch);
    std::vector<float> m(F, 0.f);
    for (size_t f = 0; f < F; ++f) {
        float s = 0.f;
        for (int k = 0; k < c.ch; ++k) s += c.src[f * (size_t)c.ch + (size_t)k];
        m[f] = s / (float)c.ch;
    }
    return m;
}
bool contentLine(const std::string& l) {
    for (char ch : l) { if (ch == ' ' || ch == '\t' || ch == '\r') continue; return ch != '#'; }
    return false;
}
std::vector<std::string> lines(const std::string& t) {
    std::vector<std::string> out; std::istringstream in(t); std::string l;
    while (std::getline(in, l)) out.push_back(l);
    return out;
}
char fmtBuf[256];

// ------------------------------------------------------------------ decode
void decodePartials(Codec& c) {
    const std::vector<float> m = monoOf(c);
    const int N = 4096;
    const int hop = std::max(32, (int)std::lround(c.hopMs / 1000.0 * c.sr));
    std::vector<double> win(N);
    double wsum = 0.0;
    for (int i = 0; i < N; ++i) { win[i] = 0.5 - 0.5 * std::cos(2.0 * 3.14159265358979 * i / (N - 1)); wsum += win[i]; }
    std::string out =
        "# CAW sample codec - PARTIALS\n"
        "# one line per frame:  @<time s>  <freq Hz>:<amp>  ...   (amp 0..1, the strongest peaks)\n"
        "# partial k glides to partial k of the next frame. Edit anything: retune (x2 = octave),\n"
        "# delete partials, add your own, change the times. Lines starting with # are ignored.\n";
    std::snprintf(fmtBuf, sizeof fmtBuf, "# file %.3f s, %d Hz, frame step %.1f ms, %d peaks\n", c.srcDur, c.sr, c.hopMs, c.peaks);
    out += fmtBuf;
    std::vector<std::complex<double>> buf(N);
    std::vector<double> mag(N / 2);
    for (size_t pos = 0; pos < m.size(); pos += (size_t)hop) {
        for (int i = 0; i < N; ++i) {
            const long long at = (long long)pos + i - N / 2;
            const double v = at >= 0 && at < (long long)m.size() ? m[(size_t)at] : 0.0;
            buf[(size_t)i] = std::complex<double>(v * win[(size_t)i], 0.0);
        }
        fft(buf);
        for (int k = 0; k < N / 2; ++k) mag[(size_t)k] = std::abs(buf[(size_t)k]);
        struct Pk { double f, a; };
        std::vector<Pk> pk;
        for (int k = 2; k < N / 2 - 1; ++k) {
            if (mag[k] <= mag[k - 1] || mag[k] < mag[k + 1]) continue;
            const double a = mag[k] * 2.0 / wsum;
            if (a < 0.0005) continue;
            const double l = std::log(mag[k - 1] + 1e-12), cc = std::log(mag[k] + 1e-12), r = std::log(mag[k + 1] + 1e-12);
            const double d = 0.5 * (l - r) / (l - 2.0 * cc + r + 1e-12);
            pk.push_back({(k + std::max(-0.5, std::min(0.5, d))) * c.sr / (double)N, a});
        }
        std::sort(pk.begin(), pk.end(), [](const Pk& x, const Pk& y) { return x.a > y.a; });
        if ((int)pk.size() > c.peaks) pk.resize((size_t)c.peaks);
        std::sort(pk.begin(), pk.end(), [](const Pk& x, const Pk& y) { return x.f < y.f; });
        std::snprintf(fmtBuf, sizeof fmtBuf, "@%.3f", (double)pos / c.sr);
        out += fmtBuf;
        for (const Pk& p : pk) { std::snprintf(fmtBuf, sizeof fmtBuf, "  %.1f:%.4f", p.f, p.a); out += fmtBuf; }
        out += '\n';
    }
    c.text = std::move(out);
}

void decodeSlices(Codec& c) {
    const double len = std::max(0.005, (double)c.sliceSec);
    std::string out =
        "# CAW sample codec - SLICES\n"
        "# one line per slice, played one after another in LINE ORDER:\n"
        "#   <src s>  <len s>  <speed>  <gain>  <rev>\n"
        "# src/len = which part of the file, speed 2 = an octave up and half as long, rev 1 = backwards.\n"
        "# Move, copy, delete or shuffle lines; everything after # on a line is a comment.\n";
    const size_t F = c.src.size() / (size_t)std::max(1, c.ch);
    int idx = 0;
    for (double t = 0.0; t < c.srcDur - 1e-6; t += len, ++idx) {
        const double l = std::min(len, c.srcDur - t);
        const size_t a = (size_t)(t * c.sr), b = std::min(F, (size_t)((t + l) * c.sr));
        double acc = 0.0;
        for (size_t f = a; f < b; ++f) for (int k = 0; k < c.ch; ++k) { const double v = c.src[f * (size_t)c.ch + (size_t)k]; acc += v * v; }
        const double rms = b > a ? std::sqrt(acc / (double)((b - a) * (size_t)c.ch)) : 0.0;
        std::snprintf(fmtBuf, sizeof fmtBuf, "%.4f  %.4f  1.00  1.00  0    # %03d  %5.1f dB\n", t, l, idx, 20.0 * std::log10(rms + 1e-9));
        out += fmtBuf;
    }
    c.text = std::move(out);
}

void decodeText(Codec& c) {
    const std::vector<float> m = monoOf(c);
    const size_t maxChars = 600000;   // keeps the text box responsive
    c.textStride = (int)std::max<size_t>(1, (m.size() + maxChars - 1) / maxChars);
    std::string out =
        "# CAW sample codec - TEXT\n"
        "# every character is one sample of the mono mix:  '!' = -1   'O' = 0   '~' = +1\n"
        "# (printable ASCII from ! to ~). Type, paste, copy or delete characters; spaces and\n"
        "# line breaks are skipped. Letters around 'O' are quiet, far from it are loud.\n";
    std::snprintf(fmtBuf, sizeof fmtBuf, "# stride %d (one character = %d sample%s at %d Hz)\n", c.textStride, c.textStride, c.textStride == 1 ? "" : "s", c.sr);
    out += fmtBuf;
    out.reserve(out.size() + m.size() / (size_t)c.textStride * 130 / 128 + 16);
    int col = 0;
    for (size_t i = 0; i < m.size(); i += (size_t)c.textStride) {
        double s = 0.0; int n = 0;
        for (int k = 0; k < c.textStride && i + (size_t)k < m.size(); ++k, ++n) s += m[i + (size_t)k];
        const double v = std::max(-1.0, std::min(1.0, n ? s / n : 0.0));
        out += (char)('!' + (int)std::lround((v + 1.0) * 0.5 * 93.0));
        if (++col == 128) { out += '\n'; col = 0; }
    }
    out += '\n';
    c.text = std::move(out);
}

bool decode(Codec& c) {
    Clip* clip = findClip(c.clipId);
    if (!clip) return false;
    std::string err;
    const cawaudio::AudioHandle data = audioClipData(*clip, err);
    if (!data || data->samples.empty()) { c.status = "Could not read the file" + (err.empty() ? std::string() : ": " + err); return false; }
    c.src = data->samples; c.ch = std::max(1, data->channels); c.sr = std::max(8000, data->sr);
    c.srcDur = (double)(c.src.size() / (size_t)c.ch) / c.sr;
    if (c.mode == 0) decodePartials(c); else if (c.mode == 1) decodeSlices(c); else decodeText(c);
    c.decodedMode = c.mode;
    std::snprintf(fmtBuf, sizeof fmtBuf, "Decoded %.2f s into %zu lines.", c.srcDur, (size_t)std::count(c.text.begin(), c.text.end(), '\n'));
    c.status = fmtBuf;
    return true;
}

// ------------------------------------------------------------------ encode
bool encodePartials(const Codec& c, std::vector<float>& out, int& outCh, std::string& err) {
    struct Fr { double t; std::vector<std::pair<double, double>> p; };
    std::vector<Fr> fr;
    for (const std::string& l : lines(c.text)) {
        if (!contentLine(l)) continue;
        const size_t at = l.find('@');
        if (at == std::string::npos) continue;
        std::istringstream in(l.substr(at + 1));
        Fr f; if (!(in >> f.t) || !std::isfinite(f.t) || f.t < 0) continue;
        std::string tok;
        while (in >> tok) {
            if (tok[0] == '#') break;
            const size_t colon = tok.find(':');
            if (colon == std::string::npos) continue;
            const double hz = std::atof(tok.substr(0, colon).c_str()), a = std::atof(tok.substr(colon + 1).c_str());
            if (std::isfinite(hz) && std::isfinite(a) && hz > 0 && hz < c.sr * 0.5) f.p.push_back({hz, std::max(0.0, std::min(1.0, a))});
            if (f.p.size() >= 64) break;
        }
        fr.push_back(std::move(f));
    }
    if (fr.empty()) { err = "no frame lines (@time freq:amp ...) found"; return false; }
    std::stable_sort(fr.begin(), fr.end(), [](const Fr& a, const Fr& b) { return a.t < b.t; });
    const double step = fr.size() > 1 ? std::max(0.001, (fr.back().t - fr.front().t) / (fr.size() - 1)) : c.hopMs / 1000.0;
    const double total = std::min(600.0, fr.back().t + step);
    const size_t F = (size_t)(total * c.sr);
    out.assign(F * 2, 0.f); outCh = 2;
    std::vector<double> phase(64, 0.0);
    size_t seg = 0;
    for (size_t n = 0; n < F; ++n) {
        const double t = (double)n / c.sr;
        while (seg + 1 < fr.size() && fr[seg + 1].t <= t) ++seg;
        const Fr& a = fr[seg];
        const Fr& b = seg + 1 < fr.size() ? fr[seg + 1] : fr[seg];
        const double span = b.t - a.t;
        const double x = span > 1e-9 ? std::max(0.0, std::min(1.0, (t - a.t) / span)) : 0.0;
        const size_t K = std::max(a.p.size(), b.p.size());
        double s = 0.0;
        for (size_t k = 0; k < K; ++k) {
            const bool ina = k < a.p.size(), inb = k < b.p.size() && &a != &b;
            const double f0 = ina ? a.p[k].first : b.p[k].first, f1 = inb ? b.p[k].first : f0;
            const double a0 = ina ? a.p[k].second : 0.0, a1 = inb ? b.p[k].second : (&a == &b ? a0 * (1.0 - x) : 0.0);
            const double hz = f0 + (f1 - f0) * x, amp = a0 + (a1 - a0) * x;
            phase[k] += 2.0 * 3.14159265358979 * hz / c.sr;
            if (phase[k] > 6.283185307179586) phase[k] -= 6.283185307179586;
            s += amp * std::sin(phase[k]);
        }
        out[n * 2] = out[n * 2 + 1] = (float)s;
    }
    return true;
}

bool encodeSlices(const Codec& c, std::vector<float>& out, int& outCh, std::string& err) {
    if (c.src.empty()) { err = "decode first (the slices read the original file)"; return false; }
    const size_t F = c.src.size() / (size_t)c.ch;
    outCh = c.ch; out.clear();
    int used = 0;
    for (const std::string& l : lines(c.text)) {
        if (!contentLine(l)) continue;
        std::istringstream in(l.substr(0, l.find('#')));
        double st = 0, len = 0, speed = 1, gain = 1; int rev = 0;
        if (!(in >> st >> len)) continue;
        in >> speed >> gain >> rev;
        if (!std::isfinite(st) || !std::isfinite(len) || len <= 0) continue;
        speed = std::isfinite(speed) ? std::max(0.05, std::min(16.0, std::fabs(speed))) : 1.0;
        gain = std::isfinite(gain) ? std::max(0.0, std::min(8.0, gain)) : 1.0;
        const double a = std::max(0.0, st) * c.sr, srcFrames = std::min(len * c.sr, (double)F - a);
        if (srcFrames < 2) continue;
        const size_t outFrames = (size_t)(srcFrames / speed);
        const size_t fade = std::min<size_t>(outFrames / 2, (size_t)(0.004 * c.sr));
        const size_t base = out.size() / (size_t)outCh;
        if ((base + outFrames) > (size_t)c.sr * 600) { err = "the result would be longer than 10 minutes"; return false; }
        out.resize((base + outFrames) * (size_t)outCh, 0.f);
        for (size_t i = 0; i < outFrames; ++i) {
            double p = (double)i * speed;
            if (rev) p = srcFrames - 1.0 - p;
            const double pos = a + std::max(0.0, std::min(srcFrames - 1.0, p));
            const size_t i0 = std::min(F - 1, (size_t)pos), i1 = std::min(F - 1, i0 + 1);
            const double fr = pos - (double)i0;
            double g = gain;
            if (fade > 0) { if (i < fade) g *= (double)i / fade; else if (i + fade > outFrames) g *= (double)(outFrames - i) / fade; }
            for (int k = 0; k < outCh; ++k) {
                const double v = c.src[i0 * (size_t)c.ch + (size_t)k] * (1.0 - fr) + c.src[i1 * (size_t)c.ch + (size_t)k] * fr;
                out[(base + i) * (size_t)outCh + (size_t)k] = (float)(v * g);
            }
        }
        ++used;
    }
    if (!used) { err = "no slice lines (<src> <len> [speed gain rev]) found"; return false; }
    return true;
}

bool encodeText(const Codec& c, std::vector<float>& out, int& outCh, std::string& err) {
    std::vector<float> v;
    int stride = c.textStride;
    for (const std::string& l : lines(c.text)) {
        if (!contentLine(l)) {
            const size_t s = l.find("# stride ");
            if (s != std::string::npos) stride = std::max(1, std::atoi(l.c_str() + s + 9));
            continue;
        }
        for (char ch : l) if (ch >= '!' && ch <= '~') v.push_back((float)((ch - '!') / 93.0 * 2.0 - 1.0));
    }
    if (v.size() < 2) { err = "no characters to encode"; return false; }
    // centre: typed text has an offset (letters sit above 'O'); remove the DC so it stays audible
    double mean = 0.0; for (float s : v) mean += s; mean /= (double)v.size();
    const size_t F = std::min((size_t)c.sr * 600, v.size() * (size_t)stride);
    out.assign(F * 2, 0.f); outCh = 2;
    for (size_t n = 0; n < F; ++n) {
        const double p = (double)n / stride;
        const size_t i0 = std::min(v.size() - 1, (size_t)p), i1 = std::min(v.size() - 1, i0 + 1);
        const double fr = p - (double)i0;
        const float s = (float)(v[i0] * (1.0 - fr) + v[i1] * fr - mean);
        out[n * 2] = out[n * 2 + 1] = s;
    }
    return true;
}

void encode(Codec& c) {
    Clip* clip = findClip(c.clipId);
    if (!clip) return;
    if (c.decodedMode < 0) { c.status = "Decode first."; return; }
    std::vector<float> out; int outCh = 2; std::string err;
    const bool ok = c.decodedMode == 0 ? encodePartials(c, out, outCh, err)
                  : c.decodedMode == 1 ? encodeSlices(c, out, outCh, err) : encodeText(c, out, outCh, err);
    if (!ok) { c.status = "Encode failed: " + err; return; }
    float peak = 0.f; for (float s : out) peak = std::max(peak, std::fabs(s));
    if (peak > 0.99f) { const float g = 0.99f / peak; for (float& s : out) s *= g; }   // never clip the file
    namespace fs = std::filesystem;
    const fs::path origin = fs::u8path(clip->audioFile);
    std::string stem = origin.stem().u8string();
    const size_t cut = stem.find(".cawcodec");
    if (cut != std::string::npos) stem = stem.substr(0, cut);   // re-encoding a result: number the same base name
    std::string dir = origin.parent_path().u8string(); if (dir.empty()) dir = ".";
    std::string target; int n = 1; std::error_code ec;
    do { target = dir + "/" + stem + ".cawcodec" + std::to_string(n++) + ".wav"; } while (fs::exists(fs::u8path(target), ec) && n < 10000);
    CawWavWriter w;
    const size_t frames = out.size() / (size_t)outCh;
    if (!w.open(target, c.sr, outCh, 2, err) || !w.write(out.data(), frames, 1.0, 1.f, err) || !w.finish(err)) {
        c.status = "Could not write " + target + ": " + err; return;
    }
    historyFlush();
    const double dur = (double)frames / c.sr;
    clip->audioFile = target;
    clip->audioSegs.clear();
    clip->audioSegs.push_back({0.0, dur});
    clip->dur = std::max(0.05, dur * std::max(0.05, (double)clip->audioRate));
    clip->audioGainPts.clear();
    cawaudio::forgetAudio(target);
    audioKillClipVoices(clip->id);
    g_audioVoiceSig.clear();
    std::snprintf(fmtBuf, sizeof fmtBuf, "Encoded %.2f s -> ", dur);
    c.status = fmtBuf + target;
    logLine("[caw] Sample codec: " + c.status);
}

// line tools for any mode: they move whole content lines (comments stay where they are)
void shuffleLines(Codec& c, bool reverse) {
    std::vector<std::string> all = lines(c.text), body;
    std::vector<size_t> at;
    for (size_t i = 0; i < all.size(); ++i) if (contentLine(all[i])) { at.push_back(i); body.push_back(all[i]); }
    if (body.size() < 2) return;
    if (reverse) std::reverse(body.begin(), body.end());
    else { std::mt19937 rng(std::random_device{}()); std::shuffle(body.begin(), body.end(), rng); }
    // partials keep their times in place (the frame order is the time): swap only the content after @t
    if (c.decodedMode == 0) {
        for (size_t i = 0; i < at.size(); ++i) {
            const std::string& orig = all[at[i]];
            const size_t sp = orig.find_first_of(" \t", orig.find('@'));
            const size_t sp2 = body[i].find_first_of(" \t", body[i].find('@'));
            all[at[i]] = orig.substr(0, sp == std::string::npos ? orig.size() : sp) + (sp2 == std::string::npos ? std::string() : body[i].substr(sp2));
        }
    } else for (size_t i = 0; i < at.size(); ++i) all[at[i]] = body[i];
    std::string t; for (const std::string& l : all) { t += l; t += '\n'; }
    c.text = std::move(t);
}

// ---------------------------------------------------------------- history
void remember(Codec& c, const std::string& label) {
    if (c.historyAt >= 0 && c.historyAt < (int)c.history.size() && c.history[(size_t)c.historyAt].text == c.text) return;
    if (c.historyAt + 1 < (int)c.history.size()) c.history.resize((size_t)c.historyAt + 1);   // a new change after going back: the later steps go
    c.history.push_back({label, c.text, c.decodedMode});
    if (c.history.size() > 100) c.history.erase(c.history.begin());
    c.historyAt = (int)c.history.size() - 1;
}

// ---------------------------------------------------------------- the play bar (text tools)
std::mt19937& rng() { static std::mt19937 r(std::random_device{}()); return r; }

// Applies f to the editable part of the text: every content line (or the whole text).
template<class F> void editText(Codec& c, F&& f) {
    if (c.wholeText) { f(c.text); return; }
    std::string out; std::istringstream in(c.text); std::string l; bool first = true;
    std::string body;             // content lines are edited as ONE block, so tools can move things between lines
    std::vector<std::pair<bool, std::string>> parts;   // (content?, line)
    while (std::getline(in, l)) parts.push_back({contentLine(l), l});
    for (auto& p : parts) if (p.first) { body += p.second; body += '\n'; }
    f(body);
    std::vector<std::string> nl; { std::istringstream b(body); while (std::getline(b, l)) nl.push_back(l); }
    size_t k = 0;
    for (auto& p : parts) {
        if (!first) out += '\n';
        first = false;
        if (p.first) { if (k < nl.size()) out += nl[k++]; }
        else out += p.second;
    }
    while (k < nl.size()) { out += '\n'; out += nl[k++]; }   // a tool made more lines than there were
    out += '\n';
    c.text = std::move(out);
}
size_t countOf(const std::string& t, const std::string& f) {
    if (f.empty()) return 0; size_t n = 0;
    for (size_t p = t.find(f); p != std::string::npos; p = t.find(f, p + f.size())) ++n;
    return n;
}
// a random position that is not inside a line break
size_t randomPos(const std::string& t) {
    if (t.empty()) return 0;
    std::uniform_int_distribution<size_t> d(0, t.size());
    for (int tries = 0; tries < 20; ++tries) { size_t p = d(rng()); if (p == 0 || t[p - 1] != '\n' || p == t.size()) return p; }
    return t.size();
}
void replaceAll(std::string& t, const std::string& f, const std::string& r) {
    if (f.empty()) return;
    std::string o; size_t a = 0;
    for (size_t p = t.find(f); p != std::string::npos; p = t.find(f, a)) { o.append(t, a, p - a); o += r; a = p + f.size(); }
    o.append(t, a, std::string::npos); t = std::move(o);
}
// take every occurrence out and put each one back at a random place
void scatter(std::string& t, const std::string& f) {
    const size_t n = countOf(t, f); if (!n) return;
    replaceAll(t, f, "");
    for (size_t k = 0; k < n; ++k) t.insert(randomPos(t), f);
}
void repeatAt(std::string& t, const std::string& f, int times) {
    if (f.empty()) return;
    for (int k = 0; k < times; ++k) t.insert(randomPos(t), f);
}
// shuffle the characters inside each line (line breaks stay); with f: only the characters of f move
void shuffleChars(std::string& t, const std::string& only) {
    std::string out; std::istringstream in(t); std::string l;
    while (std::getline(in, l)) {
        std::vector<size_t> at;
        for (size_t i = 0; i < l.size(); ++i) {
            const char ch = l[i];
            if (ch == ' ' || ch == '\t' || ch == '\r') continue;
            if (!only.empty() && only.find(ch) == std::string::npos) continue;
            at.push_back(i);
        }
        std::string chars; for (size_t i : at) chars += l[i];
        std::shuffle(chars.begin(), chars.end(), rng());
        for (size_t k = 0; k < at.size(); ++k) l[at[k]] = chars[k];
        out += l; out += '\n';
    }
    t = std::move(out);
}
// every number in the text moves by +/- pct percent
void jitterNumbers(std::string& t, float pct) {
    static const std::regex num(R"([-+]?\d*\.?\d+(?:[eE][-+]?\d+)?)");
    std::string out; auto it = std::sregex_iterator(t.begin(), t.end(), num); size_t a = 0;
    std::uniform_real_distribution<double> d(-pct / 100.0, pct / 100.0);
    for (; it != std::sregex_iterator(); ++it) {
        const auto& m = *it;
        out.append(t, a, (size_t)m.position() - a);
        const std::string s = m.str();
        const double v = std::atof(s.c_str()) * (1.0 + d(rng()));
        const size_t dot = s.find('.');
        const int dec = dot == std::string::npos ? 0 : (int)(s.size() - dot - 1);
        char b[64]; std::snprintf(b, sizeof b, "%.*f", std::min(6, dec), dec == 0 ? std::round(v) : v);
        out += b; a = (size_t)(m.position() + m.length());
    }
    out.append(t, a, std::string::npos); t = std::move(out);
}
// every digit becomes a random digit (the format stays, the values change wildly)
void randomDigits(std::string& t) { std::uniform_int_distribution<int> d(0, 9); for (char& ch : t) if (ch >= '0' && ch <= '9') ch = (char)('0' + d(rng())); }
// copies of random lines, inserted at random places
void repeatLines(std::string& t, int times) {
    std::vector<std::string> ls; { std::istringstream in(t); std::string l; while (std::getline(in, l)) ls.push_back(l); }
    if (ls.empty()) return;
    std::uniform_int_distribution<size_t> d(0, ls.size() - 1);
    for (int k = 0; k < times; ++k) { const std::string l = ls[d(rng())]; ls.insert(ls.begin() + (std::ptrdiff_t)d(rng()), l); }
    t.clear(); for (auto& l : ls) { t += l; t += '\n'; }
}

void drawPlayBar(Codec& c) {
    auto tool = [&](const char* label, const char* tip, auto&& f) {
        const bool hit = ImGui::Button(label);
        if (ImGui::IsItemHovered()) helpTip("%s", tip);
        if (hit) { remember(c, "before " + std::string(label)); editText(c, f); remember(c, label); }
        ImGui::SameLine();
    };
    ImGui::SetNextItemWidth(S(150)); inputStrHint("##codec_find", "find (text, letters, numbers)", c.find);
    ImGui::SameLine(); ImGui::SetNextItemWidth(S(150)); inputStrHint("##codec_repl", "replace with", c.repl);
    ImGui::SameLine();
    if (!c.find.empty()) { ImGui::TextDisabled("%zu found", countOf(c.text, c.find)); ImGui::SameLine(); }
    tool("Replace all", "Replace every match of the find text.", [&](std::string& t) { replaceAll(t, c.find, c.repl); });
    tool("Scatter", "Take every match out and put each one back at a random position.", [&](std::string& t) { scatter(t, c.find); });
    ImGui::SetNextItemWidth(S(46)); ImGui::InputInt("##codec_rep", &c.repeat, 0, 0); c.repeat = std::max(1, std::min(500, c.repeat)); ImGui::SameLine();
    tool("Repeat", "Insert the find text (or the replace text, if find is empty) this many times at random positions.",
         [&](std::string& t) { repeatAt(t, c.find.empty() ? c.repl : c.find, c.repeat); });
    ImGui::Checkbox("whole text", &c.wholeText);
    if (ImGui::IsItemHovered()) helpTip("%s", "Off: the tools change only the content lines (the # comment lines stay). On: everything.");
    // randomizers, by section
    ImGui::TextDisabled("Letters"); ImGui::SameLine();
    tool("Shuffle letters", "Every line keeps its length, its characters change place (with a find text: only those characters move).",
         [&](std::string& t) { shuffleChars(t, c.find); });
    ImGui::TextDisabled(" Numbers"); ImGui::SameLine();
    ImGui::SetNextItemWidth(S(90)); ImGui::SliderFloat("##codec_jit", &c.jitter, 1.f, 100.f, "+/-%.0f%%"); ImGui::SameLine();
    tool("Jitter numbers", "Every number moves by up to this many percent (frequencies, levels, times, slice values).", [&](std::string& t) { jitterNumbers(t, c.jitter); });
    tool("Random digits", "Every digit becomes a random digit: the format stays, the values jump.", [&](std::string& t) { randomDigits(t); });
    ImGui::TextDisabled(" Lines"); ImGui::SameLine();
    if (ImGui::Button("Shuffle lines")) { remember(c, "before Shuffle lines"); shuffleLines(c, false); remember(c, "Shuffle lines"); }
    if (ImGui::IsItemHovered()) helpTip("%s", "Lines change order (partials keep their times).");
    ImGui::SameLine();
    if (ImGui::Button("Reverse lines")) { remember(c, "before Reverse lines"); shuffleLines(c, true); remember(c, "Reverse lines"); }
    ImGui::SameLine();
    tool("Repeat lines", "Copies of random lines, inserted at random places (repeat count above).", [&](std::string& t) { repeatLines(t, c.repeat); });
    ImGui::NewLine();
}

}  // namespace

void openSampleCodec(int clipId) {
    for (auto& up : g_codecs) if (up->clipId == clipId) { up->open = true; up->focusNext = true; return; }
    auto c = std::make_unique<Codec>();
    c->clipId = clipId; c->focusNext = true;
    if (decode(*c)) { remember(*c, std::string("Decode ") + (c->mode == 0 ? "partials" : c->mode == 1 ? "slices" : "text")); g_codecs.push_back(std::move(c)); }
    else logLine("[caw] Sample codec: " + c->status);
}

void drawSampleCodecs() {
    for (size_t i = 0; i < g_codecs.size();) {
        Codec& c = *g_codecs[i];
        Clip* clip = findClip(c.clipId);
        if (!clip || !c.open) { g_codecs.erase(g_codecs.begin() + (std::ptrdiff_t)i); continue; }
        const std::string title = "Sample Codec - " + clip->name + "###sample_codec_" + std::to_string(c.clipId);
        ImGui::SetNextWindowSize(ImVec2(S(900), S(620)), ImGuiCond_FirstUseEver);
        if (c.focusNext) { ImGui::SetNextWindowFocus(); c.focusNext = false; }
        bool open = true;
        if (ImGui::Begin(title.c_str(), &open, ImGuiWindowFlags_NoCollapse)) {
            const char* modes[] = {"Partials (frequencies)", "Slices (sequence)", "Text (one char = one sample)"};
            {   // the mode list opens from a "+" (no arrow)
                const std::string lbl = std::string("+  ") + modes[c.mode] + "##codec_mode_btn";
                if (ImGui::Button(lbl.c_str(), ImVec2(S(240), 0))) ImGui::OpenPopup("codec_mode_pop");
                if (ImGui::IsItemHovered()) helpTip("%s", "How the sound is written as text. Partials: the frequencies and levels of each moment. Slices: the file as a list of pieces, played in line order. Text: every sample is a character.");
                if (ImGui::BeginPopup("codec_mode_pop")) {
                    for (int k = 0; k < 3; ++k) if (ImGui::Selectable((std::string("+  ") + modes[k]).c_str(), c.mode == k)) c.mode = k;
                    ImGui::EndPopup();
                }
            }
            ImGui::SameLine();
            if (c.mode == 0) {
                ImGui::SetNextItemWidth(S(110)); ImGui::SliderFloat("step ms", &c.hopMs, 5.f, 200.f, "%.0f");
                ImGui::SameLine(); ImGui::SetNextItemWidth(S(110)); ImGui::SliderInt("peaks", &c.peaks, 1, 64);
            } else if (c.mode == 1) {
                ImGui::SetNextItemWidth(S(140)); ImGui::SliderFloat("slice s", &c.sliceSec, 0.01f, 2.f, "%.3f", ImGuiSliderFlags_Logarithmic);
            } else ImGui::TextDisabled("(long files are averaged: see 'stride' in the text)");
            if (ImGui::Button("Decode")) { remember(c, "before Decode"); if (decode(c)) remember(c, std::string("Decode ") + (c.mode == 0 ? "partials" : c.mode == 1 ? "slices" : "text")); }
            if (ImGui::IsItemHovered()) helpTip("%s", "Read the clip's current file and write it as text (replaces the text below).");
            ImGui::SameLine();
            if (ImGui::Button("Encode -> clip")) { encode(c); remember(c, "Encode -> clip"); }
            if (ImGui::IsItemHovered()) helpTip("%s", "Turn the text back into sound: a new WAV next to the file (the original is kept). The clip plays it right away.");
            ImGui::SameLine(0, S(20));
            ImGui::TextDisabled("%s", c.status.c_str());
            drawPlayBar(c);
            if (c.decodedMode >= 0 && c.decodedMode != c.mode)
                ImGui::TextColored(ImVec4(0.95f, 0.7f, 0.3f, 1.f), "The text below is in %s format - press Decode to switch.", modes[c.decodedMode]);
            const float histW = S(200);
            inputMulti("##codec_text", c.text, ImVec2(ImGui::GetContentRegionAvail().x - histW - S(8), -1.f), ImGuiInputTextFlags_AllowTabInput);
            if (ImGui::IsItemActivated() && !c.typing) { c.typing = true; }
            if (ImGui::IsItemDeactivated() && c.typing) { c.typing = false; remember(c, "Typing"); }
            ImGui::SameLine();
            ImGui::BeginChild("##codec_history", ImVec2(histW, -1.f), true);
            ImGui::TextDisabled("History");
            for (int k = (int)c.history.size() - 1; k >= 0; --k) {
                const auto& h = c.history[(size_t)k];
                if (h.label.rfind("before ", 0) == 0) continue;   // the "before" snapshots are kept for undo, not listed
                char row[160]; std::snprintf(row, sizeof row, "%2d  %s##h%d", k + 1, h.label.c_str(), k);
                if (ImGui::Selectable(row, k == c.historyAt)) {
                    c.text = h.text; c.decodedMode = h.mode; c.historyAt = k;
                    c.status = "Back to step " + std::to_string(k + 1) + " - press Encode to hear it.";
                }
            }
            if (c.history.empty()) ImGui::TextDisabled("(nothing yet)");
            ImGui::EndChild();
        }
        ImGui::End();
        if (!open) c.open = false;
        ++i;
    }
}

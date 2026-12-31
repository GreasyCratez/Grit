// gr_edit.h - the sample editor (cut and shape the loaded sample), the waveform display behind it, and the file
// browser's folder listing. Worker thread only: everything here may allocate.
// SPDX-License-Identifier: MIT
//
// Edits work on the selection, which is the sample page's Start .. End. The original file is never changed: the
// first edit of a sample is kept as "<name> E1.wav" in "Grit Samples", and later edits go on in that file
// (recordings, "Rec 001" and so on, are edited in place: they are Grit's own).
#pragma once
#include "gr_math.h"
#include "gr_store.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>
#if !defined(_WIN32)
#include <dirent.h>
#endif

namespace gr {

enum EditOp { kEdTrim = 0, kEdCut, kEdSilence, kEdNormalize, kEdReverse, kEdFadeIn, kEdFadeOut, kEdGain, kNumEditOps };

struct Selection { int start = 0, end = 0; };      // frames, start < end

// the selection for Start / End given in thousandths, at least 16 frames long
inline Selection selectionOf(int frames, int startPm, int endPm)
{
    Selection s;
    s.start = (int)((double)startPm * 0.001 * (double)frames);
    s.end = (int)((double)endPm * 0.001 * (double)frames);
    if (s.end > frames) s.end = frames;
    if (s.start > frames - 16) s.start = frames - 16;
    if (s.start < 0) s.start = 0;
    if (s.end < s.start + 16) s.end = std::min(frames, s.start + 16);
    return s;
}

// move a position to the nearest zero crossing within `reach` frames (stays put if there is none)
inline int snapZero(const std::vector<float>& x, int pos, int reach)
{
    const int n = (int)x.size();
    if (pos <= 0 || pos >= n) return clampv(pos, 0, n);
    for (int d = 0; d <= reach; ++d)
        for (int sgn = -1; sgn <= 1; sgn += 2)
        {
            const int i = pos + sgn * d;
            if (i < 1 || i >= n) continue;
            if ((x[(size_t)i - 1] <= 0.0f && x[(size_t)i] > 0.0f) || (x[(size_t)i - 1] >= 0.0f && x[(size_t)i] < 0.0f)) return i;
        }
    return pos;
}

// Apply one edit. fadePct: fade length as a percentage of the selection; gainDb: for kEdGain. Returns a short text
// for the status window; `changed` says whether anything was done.
inline std::string applyEdit(SampleSrc& s, int op, Selection sel, bool zeroSnap, int fadePct, float gainDb, bool& changed)
{
    std::vector<float>& x = s.mono;
    const int n = (int)x.size();
    changed = false;
    if (n < 32) return "Nothing to edit";
    if (zeroSnap && op != kEdNormalize)
    {
        const int reach = (int)(s.rate / 50.0f);
        if (sel.start > 0) sel.start = snapZero(x, sel.start, reach);
        if (sel.end < n) sel.end = snapZero(x, sel.end, reach);
    }
    sel.start = clampv(sel.start, 0, n - 16);
    sel.end = clampv(sel.end, sel.start + 16, n);
    const int len = sel.end - sel.start;
    char buf[64];
    const double sec = 1.0 / (double)s.rate;
    switch (op)
    {
        case kEdTrim:
        {
            if (sel.start == 0 && sel.end == n) return "Trim: Start / End are the ends";
            std::vector<float> y(x.begin() + sel.start, x.begin() + sel.end);
            // a few samples of fade at each end, so a cut that is not on a crossing does not click
            const int f = zeroSnap ? 0 : std::min(24, len / 8);
            for (int i = 0; i < f; ++i) { y[(size_t)i] *= (float)i / (float)f; y[(size_t)(len - 1 - i)] *= (float)i / (float)f; }
            x.swap(y);
            std::snprintf(buf, sizeof(buf), "Trimmed to %.2f s", (double)len * sec);
            break;
        }
        case kEdCut:
        {
            if (n - len < 64) return "Cut: nothing would be left";
            std::vector<float> y;
            y.reserve((size_t)(n - len));
            y.insert(y.end(), x.begin(), x.begin() + sel.start);
            y.insert(y.end(), x.begin() + sel.end, x.end());
            // blend across the join
            const int f = std::min(32, std::min(sel.start, n - sel.end));
            for (int i = 0; i < f; ++i)
            {
                const float t = ((float)i + 0.5f) / (float)f;
                const size_t k = (size_t)(sel.start - f + i);
                y[k] = y[k] * (1.0f - t) + x[(size_t)(sel.end - f + i)] * t;
            }
            x.swap(y);
            std::snprintf(buf, sizeof(buf), "Cut %.2f s, %.2f s left", (double)len * sec, (double)(n - len) * sec);
            break;
        }
        case kEdSilence:
        {
            const int f = std::min(24, len / 4);
            for (int i = 0; i < len; ++i)
            {
                float g = 0.0f;
                if (i < f) g = 1.0f - (float)(i + 1) / (float)f;
                else if (i >= len - f) g = (float)(i - (len - f) + 1) / (float)f;
                x[(size_t)(sel.start + i)] *= g;
            }
            std::snprintf(buf, sizeof(buf), "Silenced %.2f s", (double)len * sec);
            break;
        }
        case kEdNormalize:
        {
            float pk = 0.0f;
            double dc = 0.0;
            for (float v : x) { pk = std::fmax(pk, std::fabs(v)); dc += v; }
            dc /= (double)n;
            if (pk < 1e-5f) return "Normalize: only silence";
            pk = 0.0f;
            for (float& v : x) { v -= (float)dc; pk = std::fmax(pk, std::fabs(v)); }
            const float g = 0.89f / pk;
            for (float& v : x) v *= g;
            std::snprintf(buf, sizeof(buf), "Normalized (%+.1f dB)", 20.0 * std::log10((double)g));
            break;
        }
        case kEdReverse:
            std::reverse(x.begin() + sel.start, x.begin() + sel.end);
            std::snprintf(buf, sizeof(buf), "Reversed %.2f s", (double)len * sec);
            break;
        case kEdFadeIn:
        case kEdFadeOut:
        {
            const int f = clampv((int)((double)len * (double)clampv(fadePct, 1, 100) * 0.01), 8, len);
            for (int i = 0; i < f; ++i)
            {
                const float t = ((float)i + 0.5f) / (float)f;
                const float g = 0.5f - 0.5f * std::cos(kPi * t);             // raised cosine
                if (op == kEdFadeIn) x[(size_t)(sel.start + i)] *= g;
                else x[(size_t)(sel.end - 1 - i)] *= g;
            }
            std::snprintf(buf, sizeof(buf), "%s %.2f s", op == kEdFadeIn ? "Fade in" : "Fade out", (double)f * sec);
            break;
        }
        case kEdGain:
        {
            if (gainDb == 0.0f) return "Gain is at 0 dB";
            const float g = std::pow(10.0f, gainDb / 20.0f);
            bool clipped = false;
            for (int i = 0; i < len; ++i)
            {
                float v = x[(size_t)(sel.start + i)] * g;
                if (v > 1.0f) { v = 1.0f; clipped = true; }
                if (v < -1.0f) { v = -1.0f; clipped = true; }
                x[(size_t)(sel.start + i)] = v;
            }
            std::snprintf(buf, sizeof(buf), clipped ? "Gain %+.0f dB (clipped)" : "Gain %+.0f dB", (double)gainDb);
            break;
        }
        default:
            return "";
    }
    changed = true;
    return buf;
}

// Is this a file the editor may write over? (its own edit copies and Grit's recordings)
inline bool isEditFile(const std::string& name)
{
    auto digitsAfter = [&](size_t from) {
        if (from >= name.size()) return false;
        for (size_t i = from; i < name.size(); ++i) if (name[i] < '0' || name[i] > '9') return false;
        return true;
    };
    if (name.rfind("Rec ", 0) == 0 && digitsAfter(4)) return true;
    const size_t k = name.rfind(" E");
    return k != std::string::npos && k > 0 && digitsAfter(k + 2);
}

// ---------------------------------------------------------------------------------------------------------------
// The waveform display: kWaveCols columns, each a level 0..levels-1 (+ levels outside the selection, + 2 levels
// on the column where the loop starts).
// ---------------------------------------------------------------------------------------------------------------
struct WaveView
{
    int zoom = 0;            // 0..5: 1x .. 32x
    int focus = 0;           // frame the view is centred on when zoomed in
    int start = 0, end = 0;  // the selection, frames
    int loopStart = -1;      // frame, or -1 for none
};

inline void waveColumns(const std::vector<float>& x, const WaveView& v, int cols, int levels, int* out)
{
    const int n = (int)x.size();
    if (n < 2) { for (int c = 0; c < cols; ++c) out[c] = levels; return; }
    const int span = std::max(cols, n >> clampv(v.zoom, 0, 5));
    int v0 = clampv(v.focus - span / 2, 0, std::max(0, n - span));
    if (v.zoom == 0) v0 = 0;
    for (int c = 0; c < cols; ++c)
    {
        const int a = v0 + (int)((int64_t)c * span / cols), b = std::max(a + 1, v0 + (int)((int64_t)(c + 1) * span / cols));
        float pk = 0.0f;
        // long columns are read in strides: a display does not need every sample
        const int stride = std::max(1, (b - a) / 256);
        for (int i = a; i < b && i < n; i += stride) { const float m = std::fabs(x[(size_t)i]); if (m > pk) pk = m; }
        int lv = (int)(std::pow(std::fmin(pk, 1.0f), 0.6f) * (float)(levels - 1) + 0.5f);
        if (pk > 0.002f && lv < 1) lv = 1;
        const int mid = (a + b) / 2;
        int shade = (mid >= v.start && mid < v.end) ? 0 : 1;
        if (v.loopStart >= a && v.loopStart < b) shade = 2;
        out[c] = lv + shade * levels;
    }
}

// ---------------------------------------------------------------------------------------------------------------
// The browser: folders first, then WAV files, by name.
// ---------------------------------------------------------------------------------------------------------------
struct BrowseEntry
{
    std::string name, path;
    bool dir = false;
};

inline std::vector<BrowseEntry> listFolder(const std::string& dir)
{
    std::vector<BrowseEntry> out;
    DIR* d = opendir(dir.c_str());
    if (!d) return out;
    while (dirent* e = readdir(d))
    {
        std::string n = e->d_name;
        if (n.empty() || n[0] == '.') continue;
        BrowseEntry b;
        b.name = n;
        b.path = dir + "/" + n;
        bool isDir = e->d_type == DT_DIR;
        if (e->d_type == DT_UNKNOWN || e->d_type == DT_LNK)
        {
            if (DIR* t = opendir(b.path.c_str())) { closedir(t); isDir = true; }
        }
        b.dir = isDir;
        if (!isDir && !endsWithCI(n, ".wav")) continue;
        out.push_back(b);
        if (out.size() >= 2000) break;
    }
    closedir(d);
    std::sort(out.begin(), out.end(), [](const BrowseEntry& a, const BrowseEntry& b) {
        if (a.dir != b.dir) return a.dir;
        return lowerOf(a.name) < lowerOf(b.name);
    });
    if (out.size() > 1000) out.resize(1000);
    return out;
}

// the places the browser starts from: "Grit Samples" and the drive of the plugin, then every other drive
inline std::vector<BrowseEntry> listPlaces(const std::string& pluginFolder)
{
    std::vector<BrowseEntry> out;
    const std::string drive = driveOf(pluginFolder);
    auto add = [&](const std::string& name, const std::string& path) {
        for (auto& o : out) if (o.path == path) return;
        if (DIR* t = opendir(path.c_str())) closedir(t); else return;
        BrowseEntry b;
        b.name = name; b.path = path; b.dir = true;
        out.push_back(b);
    };
    add("Grit Samples", drive + "/Grit Samples");
    add("Banks", pluginFolder + "/Content/Banks");
    add(baseName(drive), drive);
#if !defined(_WIN32)
    if (DIR* d = opendir("/media"))
    {
        std::vector<std::string> names;
        while (dirent* e = readdir(d))
        {
            std::string n = e->d_name;
            if (!n.empty() && n[0] != '.') names.push_back(n);
        }
        closedir(d);
        std::sort(names.begin(), names.end());
        for (auto& n : names) add(n, "/media/" + n);
    }
#else
    for (const auto& p : winfs::allPlaces()) add(p.first, p.second);
#endif
    return out;
}

// a name cut to fit a display line: the start and the end of it
inline std::string fitText(const std::string& s, size_t maxLen)
{
    if (s.size() <= maxLen) return s;
    const size_t tail = maxLen / 3;
    return s.substr(0, maxLen - tail - 2) + ".." + s.substr(s.size() - tail);
}

} // namespace gr

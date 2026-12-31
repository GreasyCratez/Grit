// gr_store.h - files for Grit: finding samples, reading and writing WAV, folders. Worker thread only.
// SPDX-License-Identifier: MIT
//
// File access uses only fopen/fread/fwrite/opendir/readdir/mkdir (no stat: its arm32 ABI broke DualBank).
#pragma once
#include "gc_banks.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#if !defined(_WIN32)
#include <dirent.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#else
#include "win_files.h"
#endif

namespace gr {
#if defined(_WIN32)
using namespace winfs;
#endif

constexpr int kMaxSampleFrames = 1 << 20;        // 23.8 s at 44.1 kHz; longer files are cut
constexpr int kMaxSamples = 256;                 // entries in the sample list

struct SampleEntry
{
    std::string path, name;
    bool factory = false;
    bool operator==(const SampleEntry& o) const { return path == o.path; }
};

struct SampleSrc                                  // a loaded sample: mono float at its own rate
{
    std::vector<float> mono;
    float rate = 44100.0f;
    std::string name, path;
};

inline std::string lowerOf(std::string s) { for (auto& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a'); return s; }
inline bool endsWithCI(const std::string& s, const char* suf)
{
    const size_t n = std::strlen(suf);
    return s.size() >= n && lowerOf(s.substr(s.size() - n)) == suf;
}
inline std::string baseName(const std::string& p)
{
    const size_t k = p.find_last_of('/');
    return k == std::string::npos ? p : p.substr(k + 1);
}
inline std::string stem(const std::string& p)
{
    std::string b = baseName(p);
    const size_t k = b.find_last_of('.');
    return k == std::string::npos ? b : b.substr(0, k);
}

// The drive a plugin folder sits on: <drive>/VST2 Plugins/<plugin folder>
inline std::string driveOf(const std::string& pluginFolder)
{
#if defined(_WIN32)
    (void)pluginFolder;
    return winfs::documents();                                       // Program Files cannot be written
#else
    std::string drive = pluginFolder;
    for (int up = 0; up < 2; ++up) { size_t k = drive.find_last_of('/'); if (k != std::string::npos && k > 0) drive.resize(k); }
    return drive;
#endif
}

inline bool makeDir(const std::string& p)
{
    if (mkdir(p.c_str(), 0775) == 0) return true;
    if (DIR* d = opendir(p.c_str())) { closedir(d); return true; }
    return false;
}

inline void listWavs(const std::string& dir, bool factory, std::vector<SampleEntry>& out)
{
    DIR* d = opendir(dir.c_str());
    if (!d) return;
    std::vector<SampleEntry> found;
    while (dirent* e = readdir(d))
    {
        std::string n = e->d_name;
        if (n.empty() || n[0] == '.' || !endsWithCI(n, ".wav")) continue;
        SampleEntry s;
        s.path = dir + "/" + n;
        s.name = stem(n);
        s.factory = factory;
        found.push_back(s);
        if (found.size() >= 1024) break;
    }
    closedir(d);
    std::sort(found.begin(), found.end(), [](const SampleEntry& a, const SampleEntry& b) { return lowerOf(a.name) < lowerOf(b.name); });
    for (auto& s : found)
    {
        if ((int)out.size() >= kMaxSamples) break;
        bool dup = false;
        for (auto& o : out) if (o.path == s.path) dup = true;
        if (!dup) out.push_back(s);
    }
}

// The sample list: the built-in samples first (their order never changes, so programs can name them by number),
// then "Grit Samples" on the plugin's drive, then "Grit Samples" on every other drive, then the Banks folder.
inline std::vector<SampleEntry> scanSamples(const std::string& pluginFolder)
{
    std::vector<SampleEntry> out;
    listWavs(pluginFolder + "/Content/Samples", true, out);
    const std::string drive = driveOf(pluginFolder);
    listWavs(drive + "/Grit Samples", false, out);
#if !defined(_WIN32)
    if (DIR* d = opendir("/media"))
    {
        std::vector<std::string> drives;
        while (dirent* e = readdir(d))
        {
            std::string n = e->d_name;
            if (n.empty() || n[0] == '.') continue;
            drives.push_back("/media/" + n);
        }
        closedir(d);
        std::sort(drives.begin(), drives.end());
        for (auto& dr : drives) if (dr != drive) listWavs(dr + "/Grit Samples", false, out);
    }
#else
    for (const auto& p : winfs::homePlaces()) if (p.second != drive) listWavs(p.second + "/Grit Samples", false, out);
#endif
    // the Banks folder's files last (room is kept for them), so that a project finds one again and nothing is copied
    gcbanks::Shelf banks(gcbanks::wav);
    banks.look(pluginFolder);
    if ((int)out.size() > kMaxSamples - banks.count()) out.resize((size_t)(kMaxSamples - banks.count()));
    for (int i = 1; i <= banks.count(); ++i)
    {
        SampleEntry s;
        s.path = banks.path(i);
        s.name = stem(s.path);
        out.push_back(s);
    }
    return out;
}

// Read a WAV (PCM 8/16/24/32 or float32, any channel count) as mono, at most maxFrames frames. Rates above
// 48 kHz are halved (averaging pairs) until they are not.
inline bool loadWavMono(const std::string& path, SampleSrc& out, int maxFrames = kMaxSampleFrames)
{
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    uint8_t h[12];
    auto u16 = [](const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); };
    auto u32 = [&](const uint8_t* p) { return u16(p) | (u16(p + 2) << 16); };
    bool ok = std::fread(h, 1, 12, f) == 12 && std::memcmp(h, "RIFF", 4) == 0 && std::memcmp(h + 8, "WAVE", 4) == 0;
    uint32_t format = 0, channels = 0, rate = 0, bits = 0, dataLen = 0;
    bool haveData = false;
    while (ok && !haveData)
    {
        uint8_t ch[8];
        if (std::fread(ch, 1, 8, f) != 8) break;
        const uint32_t len = u32(ch + 4);
        if (std::memcmp(ch, "fmt ", 4) == 0 && len >= 16)
        {
            uint8_t fm[40] = {0};
            const size_t want = len < 40 ? len : 40;
            if (std::fread(fm, 1, want, f) != want) break;
            format = u16(fm); channels = u16(fm + 2); rate = u32(fm + 4); bits = u16(fm + 14);
            if (format == 0xFFFE && len >= 26) format = u16(fm + 24);
            if (len + (len & 1u) > want) std::fseek(f, (long)(len + (len & 1u) - want), SEEK_CUR);
        }
        else if (std::memcmp(ch, "data", 4) == 0) { dataLen = len; haveData = true; }
        else if (std::fseek(f, (long)(len + (len & 1u)), SEEK_CUR) != 0) break;
    }
    const bool isFloat = format == 3 && bits == 32;
    if (!haveData || channels < 1 || channels > 16 || rate < 1000 || rate > 400000 ||
        !(isFloat || (format == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32))))
    {
        std::fclose(f);
        return false;
    }
    int halvings = 0;
    while ((rate >> halvings) > 48000u) ++halvings;
    const size_t bytes = bits / 8, block = bytes * channels;
    size_t frames = dataLen / block;
    const size_t cap = (size_t)maxFrames << halvings;
    if (frames > cap) frames = cap;
    std::vector<float> mono;
    mono.reserve(frames);
    std::vector<uint8_t> buf(block * 4096);
    size_t done = 0;
    const float chGain = 1.0f / (float)channels;
    while (done < frames)
    {
        const size_t want = std::min<size_t>(4096, frames - done);
        const size_t got = std::fread(buf.data(), block, want, f);
        if (got == 0) break;
        const uint8_t* s = buf.data();
        for (size_t i = 0; i < got; ++i)
        {
            float acc = 0.0f;
            for (uint32_t c = 0; c < channels; ++c, s += bytes)
            {
                float v;
                if (isFloat) { uint32_t u = u32(s); std::memcpy(&v, &u, 4); if (!(v == v) || v > 8.0f || v < -8.0f) v = 0.0f; }
                else if (bits == 8) v = (float)((int)s[0] - 128) / 128.0f;
                else if (bits == 16) v = (float)(int16_t)(s[0] | (s[1] << 8)) / 32768.0f;
                else if (bits == 24) v = (float)((int32_t)(((uint32_t)s[0] << 8) | ((uint32_t)s[1] << 16) | ((uint32_t)s[2] << 24)) >> 8) / 8388608.0f;
                else v = (float)(int32_t)u32(s) / 2147483648.0f;
                acc += v;
            }
            mono.push_back(acc * chGain);
        }
        done += got;
    }
    std::fclose(f);
    for (int k = 0; k < halvings; ++k)
    {
        const size_t n = mono.size() / 2;
        for (size_t i = 0; i < n; ++i) mono[i] = 0.5f * (mono[2 * i] + mono[2 * i + 1]);
        mono.resize(n);
    }
    if (mono.size() < 2) return false;
    out.mono.swap(mono);
    out.rate = (float)(rate >> halvings);
    out.path = path;
    out.name = stem(path);
    return true;
}

inline bool writeWav16(const std::string& path, const float* mono, int frames, int rate)
{
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    auto p32 = [&](uint32_t v) { uint8_t b[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)}; std::fwrite(b, 1, 4, f); };
    auto p16 = [&](uint32_t v) { uint8_t b[2] = {(uint8_t)v, (uint8_t)(v >> 8)}; std::fwrite(b, 1, 2, f); };
    const uint32_t bytes = (uint32_t)frames * 2u;
    std::fwrite("RIFF", 1, 4, f); p32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f);
    p32(16); p16(1); p16(1); p32((uint32_t)rate); p32((uint32_t)rate * 2u); p16(2); p16(16);
    std::fwrite("data", 1, 4, f); p32(bytes);
    std::vector<uint8_t> buf((size_t)frames * 2);
    for (int i = 0; i < frames; ++i)
    {
        float v = mono[i];
        v = v < -1.0f ? -1.0f : (v > 1.0f ? 1.0f : v);
        const int s = (int)std::lround(v * 32767.0f);
        buf[(size_t)i * 2] = (uint8_t)(s & 255); buf[(size_t)i * 2 + 1] = (uint8_t)((s >> 8) & 255);
    }
    const bool ok = std::fwrite(buf.data(), 1, buf.size(), f) == buf.size();
    return std::fclose(f) == 0 && ok;
}

inline bool fileExists(const std::string& p)
{
    if (std::FILE* f = std::fopen(p.c_str(), "rb")) { std::fclose(f); return true; }
    return false;
}

// erases one file, never a folder (unlink refuses those; std::remove would take an empty one)
inline bool eraseFile(const std::string& p)
{
#if defined(_WIN32)
    return ::DeleteFileA(p.c_str()) != 0;
#else
    return ::unlink(p.c_str()) == 0;
#endif
}

} // namespace gr

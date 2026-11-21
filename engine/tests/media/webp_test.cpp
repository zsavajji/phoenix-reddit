// webp_to_png: fixtures (lossy, lossless + alpha, animated, big) decoded and checked with a PNG
// reader of our own (inflate, CRCs) and, when present, ffprobe; then hostile inputs.
#include <webp/decode.h>
#include <zlib.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <cstdlib>
#include <fstream>
#include <random>
#include <sstream>
#include <sys/stat.h>

#include "check.h"
#include "media/webp.h"

using namespace phx;

namespace {
struct Png {
    bool ok = false;
    int w = 0, h = 0, channels = 0;
    std::vector<uint8_t> px;  // w * h * channels
};

uint32_t rd32(const std::string &s, size_t at) {
    return (uint32_t(uint8_t(s[at])) << 24) | (uint32_t(uint8_t(s[at + 1])) << 16) | (uint32_t(uint8_t(s[at + 2])) << 8) | uint8_t(s[at + 3]);
}

std::string slurp(const std::string &p) {
    std::ifstream in(p, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

void spit(const std::string &p, const std::string &s) { std::ofstream(p, std::ios::binary) << s; }

bool exists(const std::string &p) {
    struct stat st;
    return ::stat(p.c_str(), &st) == 0;
}

// Signature, IHDR first, every CRC, IDATs then IEND last, inflate, filter 0 on every row.
Png read_png(const std::string &path) {
    Png r;
    const std::string s = slurp(path);
    if (s.size() < 8 + 25 + 12 || s.compare(0, 8, "\x89PNG\r\n\x1a\n") != 0) return r;
    size_t at = 8;
    std::string idat;
    bool seen_ihdr = false, seen_iend = false;
    int depth = 0, type = 0;
    while (at + 12 <= s.size() && !seen_iend) {
        const uint32_t n = rd32(s, at);
        if (at + 12 + size_t(n) > s.size()) return r;
        const std::string kind = s.substr(at + 4, 4);
        const uLong crc = crc32(crc32(0, nullptr, 0), reinterpret_cast<const Bytef *>(s.data() + at + 4), uInt(n + 4));
        if (uint32_t(crc) != rd32(s, at + 8 + n)) return r;
        if (!seen_ihdr) {
            if (kind != "IHDR" || n != 13) return r;
            r.w = int(rd32(s, at + 8));
            r.h = int(rd32(s, at + 12));
            depth = uint8_t(s[at + 16]);
            type = uint8_t(s[at + 17]);
            if (s[at + 18] || s[at + 19] || s[at + 20]) return r;
            seen_ihdr = true;
        } else if (kind == "IDAT") idat.append(s, at + 8, n);
        else if (kind == "IEND") seen_iend = (n == 0);
        else return r;
        at += 12 + n;
    }
    if (!seen_iend || at != s.size() || depth != 8 || (type != 2 && type != 6) || r.w <= 0 || r.h <= 0) return r;
    r.channels = type == 6 ? 4 : 3;
    const size_t stride = size_t(r.w) * r.channels, want = (stride + 1) * r.h;
    std::vector<uint8_t> raw(want + 1);
    uLongf got = uLongf(raw.size());
    // uncompress fails with Z_BUF_ERROR on one byte more than expected: that is the size check
    if (uncompress(raw.data(), &got, reinterpret_cast<const Bytef *>(idat.data()), uLong(idat.size())) != Z_OK || got != want) return r;
    r.px.resize(stride * r.h);
    for (int y = 0; y < r.h; y++) {
        if (raw[y * (stride + 1)] != 0) return r;
        std::copy(raw.begin() + y * (stride + 1) + 1, raw.begin() + (y + 1) * (stride + 1), r.px.begin() + y * stride);
    }
    r.ok = true;
    return r;
}

std::string probe(const std::string &png) {  // "w,h,pix_fmt" by ffprobe, or ""
    const char *ff = "/opt/homebrew/bin/ffprobe";
    if (!exists(ff)) return "";
    const std::string out = png + ".probe";
    std::system((std::string(ff) + " -v error -select_streams v:0 -show_entries stream=width,height,pix_fmt -of csv=p=0 '" + png +
                 "' > '" + out + "' 2>/dev/null").c_str());
    std::string s = slurp(out);
    std::remove(out.c_str());
    while (!s.empty() && (s.back() == '\n' || s.back() == ' ')) s.pop_back();
    return s.empty() ? "ffprobe failed" : s;
}

double ms_since(std::chrono::steady_clock::time_point t) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
}
}  // namespace

int main() {
    char tmpl[] = "/tmp/phx_webp_XXXXXX";
    const std::string root = mkdtemp(tmpl);
    const std::string fx = std::string(PHX_FIXTURES) + "/media/";
    const std::string out = root + "/o.png", tmp = out + ".tmp";
    std::string err;

    struct Case { const char *file; bool alpha; };
    for (const Case &c : {Case{"lossy.webp", false}, Case{"alpha_lossless.webp", true}}) {
        const std::string src = slurp(fx + c.file);
        CHECK(!src.empty());
        CHECK(webp_to_png(fx + c.file, out, 2048, err));
        const Png p = read_png(out);
        CHECK(p.ok);
        CHECK_EQ(p.channels, c.alpha ? 4 : 3);
        int w = 0, h = 0;
        uint8_t *ref = c.alpha ? WebPDecodeRGBA(reinterpret_cast<const uint8_t *>(src.data()), src.size(), &w, &h)
                               : WebPDecodeRGB(reinterpret_cast<const uint8_t *>(src.data()), src.size(), &w, &h);
        CHECK(ref != nullptr);
        CHECK(w == p.w && h == p.h);
        CHECK(ref && p.ok && p.px.size() == size_t(w) * h * p.channels && std::memcmp(ref, p.px.data(), p.px.size()) == 0);
        if (c.alpha && p.ok) {  // alpha kept: not all opaque
            bool translucent = false;
            for (size_t i = 3; i < p.px.size(); i += 4) translucent |= p.px[i] != 255;
            CHECK(translucent);
        }
        WebPFree(ref);
        const std::string pr = probe(out);
        if (!pr.empty()) CHECK_EQ(pr, std::to_string(p.w) + "," + std::to_string(p.h) + (c.alpha ? ",rgba" : ",rgb24"));
        CHECK(!exists(tmp));
    }
    {   // animated: the first frame (64x48, here the whole canvas), as libwebp decodes that frame
        const std::string src = slurp(fx + "anim.webp");
        CHECK(webp_to_png(fx + "anim.webp", out, 2048, err));
        const Png p = read_png(out);
        CHECK(p.ok);
        CHECK(p.w == 64 && p.h == 48);
        const std::string pr = probe(out);
        if (!pr.empty()) CHECK(pr.rfind("64,48,", 0) == 0);
        // the frame is a plain still picture inside the RIFF: ANMF payload after its 16 bytes of header
        const size_t anmf = src.find("ANMF");
        CHECK(anmf != std::string::npos);
        const uint32_t flen = uint32_t(uint8_t(src[anmf + 4])) | uint32_t(uint8_t(src[anmf + 5])) << 8 | uint32_t(uint8_t(src[anmf + 6])) << 16;
        const std::string payload = src.substr(anmf + 8 + 16, flen - 16);
        int w = 0, h = 0;
        uint8_t *ref = WebPDecodeRGBA(reinterpret_cast<const uint8_t *>(payload.data()), payload.size(), &w, &h);
        CHECK(ref != nullptr);
        if (ref && p.ok) {
            CHECK(w == p.w && h == p.h);
            bool same = true;
            for (int i = 0; i < w * h; i++)
                for (int k = 0; k < 3; k++) same &= ref[i * 4 + k] == p.px[size_t(i) * p.channels + k];
            CHECK(same);
        }
        WebPFree(ref);
    }
    {   // 3000 x 2000: scaled while decoding to 2048 on the longer side
        const auto t0 = std::chrono::steady_clock::now();
        CHECK(webp_to_png(fx + "big.webp", out, 2048, err));
        std::printf("big.webp -> PNG: %.0f ms\n", ms_since(t0));
        const Png p = read_png(out);
        CHECK(p.ok);
        CHECK_EQ(p.w, 2048);
        CHECK_EQ(p.h, 1365);  // 2000 * 2048 / 3000 = 1365.3
        std::printf("decoded %d x %d x %d = %zu bytes\n", p.w, p.h, p.channels, p.px.size());
        const std::string pr = probe(out);
        if (!pr.empty()) CHECK_EQ(pr, "2048,1365,rgb24");
        // a smaller max_side, and none needed
        CHECK(webp_to_png(fx + "big.webp", out, 300, err));
        const Png q = read_png(out);
        CHECK(q.ok && q.w == 300 && q.h == 200);
        CHECK(webp_to_png(fx + "lossy.webp", out, 2048, err));
        const Png r = read_png(out);
        CHECK(r.ok && r.w == 160 && r.h == 120);
    }

    // hostile input
    const auto t0 = std::chrono::steady_clock::now();
    const std::string in = root + "/in.webp";
    int accepted = 0, refused = 0;
    auto hostile = [&](const std::string &bytes) {
        spit(in, bytes);
        std::remove(out.c_str());
        err.clear();
        const bool ok = webp_to_png(in, out, 2048, err);
        if (ok) {
            accepted++;
            CHECK(read_png(out).ok);
        } else {
            refused++;
            CHECK(!err.empty());
            CHECK(!exists(out));
        }
        CHECK(!exists(tmp));
    };
    const std::string lossy = slurp(fx + "lossy.webp"), alpha = slurp(fx + "alpha_lossless.webp"), anim = slurp(fx + "anim.webp");
    for (size_t n = 0; n < lossy.size(); n++) hostile(lossy.substr(0, n));
    for (size_t n = 0; n < alpha.size(); n++) hostile(alpha.substr(0, n));
    for (size_t n = 0; n < anim.size(); n += 3) hostile(anim.substr(0, n));
    std::mt19937 rng(20241121);
    for (int i = 0; i < 4000; i++) {
        const std::string &base = i % 3 == 0 ? lossy : i % 3 == 1 ? alpha : anim;
        std::string s = base;
        const int flips = 1 + int(rng() % 3);
        for (int k = 0; k < flips; k++) s[rng() % s.size()] ^= char(1u << (rng() % 8));
        hostile(s);
    }
    hostile("");
    hostile(std::string("\xFF\xD8\xFF\xE0", 4) + std::string(200, 'x'));  // a JPEG renamed
    hostile("RIFF\x04\0\0\0WEBP");
    {   // a canvas over 16384: VP8X header claiming 16385 x 1
        std::string s = lossy.substr(0, 12) + "VP8X";
        s += std::string("\x0A\0\0\0", 4) + std::string("\0\0\0\0", 4) + std::string("\x00\x40\x00\x00\x00\x00", 6);
        hostile(s);
        CHECK(!webp_to_png(in, out, 2048, err));
    }
    CHECK(!webp_to_png(root + "/missing.webp", out, 2048, err));
    CHECK(!exists(out));
    const double ms = ms_since(t0);
    std::printf("hostile: %d accepted, %d refused, %.0f ms\n", accepted, refused, ms);
    CHECK(refused > 1000);
    CHECK(ms < 120000);

    std::system(("rm -rf " + root).c_str());
    return check_done();
}

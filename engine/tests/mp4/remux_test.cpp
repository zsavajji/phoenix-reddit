// Inputs are made at run time with ffmpeg (lavfi testsrc2 + sine, H.264 Main with B-frames, AAC),
// as separate fragmented files like v.redd.it's. v.redd.it's layout (ftyp moov sidx (moof mdat)...,
// 4 s fragments starting on keyframes, default-base-is-moof, no mfra) comes from
//   ffmpeg ... -g 120 -keyint_min 120 -sc_threshold 0 -movflags +dash+global_sidx+skip_trailer
//          -frag_duration 4000000 out.mp4
// (+delay_moov adds the audio-priming edit list v.redd.it has; +frag_keyframe+empty_moov+
// default_base_moof gives the plainer layout without sidx). Other fragment encodings (explicit
// base offsets, several traf per moof and trun per traf, largesize, trex defaults, a late start)
// are written by synth() below from ffprobe's packet list.
//
// The output must read back in ffmpeg exactly as the inputs do: same packets, sizes, hashes,
// durations, dts and pts (framemd5 with -copyts, same timebases).
#include "check.h"
#include "mp4/remux.h"

#include <sys/resource.h>
#include <unistd.h>

#include <chrono>
#include <cstdarg>
#include <cstring>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace phx::mp4;
using Bytes = std::vector<uint8_t>;

namespace {

std::string q(const std::string &s) {
    std::string o = "'";
    for (char c : s) o += c == '\'' ? std::string("'\\''") : std::string(1, c);
    return o + "'";
}

std::string fmt(const char *f, ...) __attribute__((format(printf, 1, 2)));
std::string fmt(const char *f, ...) {
    char b[1024];
    va_list ap;
    va_start(ap, f);
    std::vsnprintf(b, sizeof b, f, ap);
    va_end(ap);
    return b;
}

std::string run(const std::string &cmd, int *status = nullptr) {
    std::string out;
    FILE *p = popen(cmd.c_str(), "r");
    if (!p) return out;
    char buf[65536];
    for (size_t n; (n = fread(buf, 1, sizeof buf, p)) > 0;) out.append(buf, n);
    int st = pclose(p);
    if (status) *status = st;
    return out;
}

bool have_ffmpeg() {
    return std::system("command -v ffmpeg >/dev/null 2>&1 && command -v ffprobe >/dev/null 2>&1") == 0;
}

bool ffmpeg(const std::string &args) {
    int st = 0;
    std::string o = run("ffmpeg -nostdin -y -v error " + args + " 2>&1", &st);
    if (st != 0 || !o.empty()) std::fprintf(stderr, "ffmpeg %s\n%s\n", args.c_str(), o.c_str());
    return st == 0;
}

Bytes read_file(const std::string &p) {
    std::ifstream f(p, std::ios::binary);
    return Bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

void write_file(const std::string &p, const uint8_t *b, size_t n) {
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    f.write(reinterpret_cast<const char *>(b), std::streamsize(n));
}
void write_file(const std::string &p, const Bytes &b) { write_file(p, b.data(), b.size()); }

uint32_t be32(const uint8_t *p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

uint32_t fc(const char *s) { return be32(reinterpret_cast<const uint8_t *>(s)); }

struct Box {
    uint32_t type;
    uint64_t off, size;
};

std::vector<Box> top_boxes(const Bytes &b) {
    std::vector<Box> v;
    for (uint64_t off = 0; off + 8 <= b.size();) {
        uint64_t size = be32(&b[off]), hdr = 8;
        if (size == 1 && off + 16 <= b.size()) size = uint64_t(be32(&b[off + 8])) << 32 | be32(&b[off + 12]), hdr = 16;
        if (size == 0) size = b.size() - off;
        if (size < hdr || size > b.size() - off) break;
        v.push_back({be32(&b[off + 4]), off, size});
        off += size;
    }
    return v;
}

size_t find(const Bytes &b, const char *s, size_t from = 0) {
    for (size_t i = from; i + 4 <= b.size(); ++i)
        if (!std::memcmp(&b[i], s, 4)) return i;
    return std::string::npos;
}

// ---- ffmpeg's reading of a file: framemd5 -----------------------------------------------------

struct Pkt {
    int64_t dts, pts, dur, size;
    std::string hash, side;
};
struct Md5 {
    std::map<int, std::vector<std::string>> hdr;   // #extradata, #tb, #codec_id, #dimensions...
    std::map<int, std::vector<Pkt>> pk;
    std::map<int, double> tb;
};

Md5 framemd5(const std::string &inputs) {
    Md5 m;
    std::istringstream in(run("ffmpeg -nostdin -v error -copyts " + inputs + " -c copy -f framemd5 -"));
    for (std::string line; std::getline(in, line);) {
        if (line.empty()) continue;
        if (line[0] == '#') {
            size_t sp = line.find(' ');
            if (sp == std::string::npos || line[sp - 1] == ':') continue;   // #version: 2 ...
            int k = std::atoi(line.c_str() + sp + 1);
            m.hdr[k].push_back(line);
            int num, den;
            if (line.rfind("#tb ", 0) == 0 && std::sscanf(line.c_str() + sp, " %*d: %d/%d", &num, &den) == 2)
                m.tb[k] = double(num) / den;
            continue;
        }
        std::vector<std::string> f;
        std::stringstream ss(line);
        for (std::string x; std::getline(ss, x, ',');) {
            size_t a = x.find_first_not_of(' ');
            f.push_back(a == std::string::npos ? "" : x.substr(a));
        }
        if (f.size() < 6) continue;
        Pkt p{std::stoll(f[1]), std::stoll(f[2]), std::stoll(f[3]), std::stoll(f[4]), f[5], ""};
        for (size_t i = 6; i < f.size(); ++i) p.side += f[i] + ",";
        m.pk[std::stoi(f[0])].push_back(p);
    }
    return m;
}

// "" if `out` reads like `in`. Stream 0 may be shifted earlier by one constant <= max_shift (the
// ctts v0 shift of a source with negative composition offsets, which ffmpeg reads one frame late).
// Side data may differ on the last packet only: ffmpeg trims the last AAC frame of a progressive
// file to its stts duration, which it does not do for a fragmented one.
std::string compare(const Md5 &in, const Md5 &out, int64_t max_shift, int64_t *shift_seen = nullptr) {
    if (in.pk.empty()) return "ffmpeg read no packets from the inputs";
    if (in.pk.size() != out.pk.size()) return fmt("%zu streams in, %zu out", in.pk.size(), out.pk.size());
    for (const auto &[k, a] : in.pk) {
        auto it = out.pk.find(k);
        if (it == out.pk.end()) return fmt("stream %d missing", k);
        const auto &b = it->second;
        if (in.hdr.at(k) != out.hdr.at(k)) {
            std::string s = fmt("stream %d header:", k);
            for (auto &l : in.hdr.at(k)) s += "\n  in  " + l;
            for (auto &l : out.hdr.at(k)) s += "\n  out " + l;
            return s;
        }
        if (a.size() != b.size()) return fmt("stream %d: %zu packets in, %zu out", k, a.size(), b.size());
        int64_t shift = a[0].pts - b[0].pts;
        if (shift < 0 || shift > (k == 0 ? max_shift : 0)) return fmt("stream %d shifted by %lld", k, (long long)shift);
        if (k == 0 && shift_seen) *shift_seen = shift;
        for (size_t i = 0; i < a.size(); ++i) {
            const Pkt &x = a[i], &y = b[i];
            if (x.size != y.size || x.hash != y.hash || x.dur != y.dur || x.pts - y.pts != shift ||
                x.dts - y.dts != shift || (i + 1 < a.size() && x.side != y.side))
                return fmt("stream %d packet %zu: in dts=%lld pts=%lld dur=%lld size=%lld %s %s / out dts=%lld "
                           "pts=%lld dur=%lld size=%lld %s %s", k, i, (long long)x.dts, (long long)x.pts,
                           (long long)x.dur, (long long)x.size, x.hash.c_str(), x.side.c_str(), (long long)y.dts,
                           (long long)y.pts, (long long)y.dur, (long long)y.size, y.hash.c_str(), y.side.c_str());
        }
    }
    return "";
}

std::string probe(const std::string &file, const std::string &what) {
    std::string o = run("ffprobe -v error " + what + " -of csv=p=0 " + q(file));
    while (!o.empty() && (o.back() == '\n' || o.back() == ',')) o.pop_back();
    return o;
}

// ---- writing fragments of our own -------------------------------------------------------------

struct W {
    Bytes b;
    void u32(uint32_t v) { for (int i = 24; i >= 0; i -= 8) b.push_back(uint8_t(v >> i)); }
    void u64(uint64_t v) { u32(uint32_t(v >> 32)); u32(uint32_t(v)); }
    void put32(size_t at, uint32_t v) { for (int i = 0; i < 4; ++i) b[at + i] = uint8_t(v >> (24 - 8 * i)); }
    void put64(size_t at, uint64_t v) { put32(at, uint32_t(v >> 32)); put32(at + 4, uint32_t(v)); }
    size_t open(const char *t, bool large = false) {
        size_t at = b.size();
        u32(large ? 1 : 0);
        u32(fc(t));
        if (large) u64(0);
        return at;
    }
    size_t full(const char *t, int version, uint32_t flags) {
        size_t at = open(t);
        u32(uint32_t(version) << 24 | flags);
        return at;
    }
    void close(size_t at) {
        if (be32(&b[at]) == 1) put64(at + 8, b.size() - at);
        else put32(at, uint32_t(b.size() - at));
    }
};

struct P {   // one packet as ffprobe sees it
    uint64_t pos;
    uint32_t size, dur;
    int64_t dts;
    int32_t cts;
    bool key;
};

std::vector<P> packets(const std::string &file) {
    std::vector<P> v;
    std::istringstream in(run("ffprobe -v error -select_streams 0 -show_entries packet=dts,pts,duration,size,pos,flags "
                              "-of compact=p=0 " + q(file)));
    for (std::string line; std::getline(in, line);) {
        std::map<std::string, std::string> kv;
        std::stringstream ss(line);
        for (std::string x; std::getline(ss, x, '|');)
            if (size_t e = x.find('='); e != std::string::npos) kv[x.substr(0, e)] = x.substr(e + 1);
        if (kv.size() < 6) continue;
        int64_t dts = std::stoll(kv["dts"]);
        v.push_back({std::stoull(kv["pos"]), uint32_t(std::stoul(kv["size"])), uint32_t(std::stoul(kv["duration"])),
                     dts, int32_t(std::stoll(kv["pts"]) - dts), kv["flags"][0] == 'K'});
    }
    return v;
}

enum Style {
    kExplicit,   // tfhd base-data-offset (absolute), trun v1 with every per-sample field, no data offset
    kSplit,      // two traf per moof, two trun per traf; implicit bases; tfdt v0 then none
    kLarge,      // 64-bit box sizes for moof and mdat, the last mdat sized 0 ("to the end")
    kTrex,       // defaults only in trex, first-sample-flags, trun v1
};

uint32_t sflags(const P &p) { return p.key ? 0x02000000 : 0x01010000; }

// One trun over p[a, b); fields equal to the given defaults are left out.
void trun(W &m, const std::vector<P> &p, size_t a, size_t b, int version, bool offset, std::vector<size_t> *rel,
          uint32_t rel_value, const uint32_t *ddur, const uint32_t *dflags, bool all) {
    bool pd = all || !ddur, pf = all || !dflags, ff = false, pc = all;
    for (size_t i = a; i < b; ++i) {
        if (ddur && p[i].dur != *ddur) pd = true;
        if (p[i].cts) pc = true;
        if (dflags && i > a && sflags(p[i]) != *dflags) pf = true;
    }
    if (!pf && dflags && a < b && sflags(p[a]) != *dflags) ff = true;
    uint32_t f = (offset ? 1 : 0) | (ff ? 4 : 0) | (pd ? 0x100 : 0) | 0x200 | (pf ? 0x400 : 0) | (pc ? 0x800 : 0);
    size_t box = m.full("trun", version, f);
    m.u32(uint32_t(b - a));
    if (offset) {
        if (rel) rel->push_back(m.b.size());
        m.u32(rel_value);
    }
    if (ff) m.u32(sflags(p[a]));
    for (size_t i = a; i < b; ++i) {
        if (pd) m.u32(p[i].dur);
        m.u32(p[i].size);
        if (pf) m.u32(sflags(p[i]));
        if (pc) m.u32(uint32_t(p[i].cts));
    }
    m.close(box);
}

// The file `orig` (ftyp + moov kept) with its samples re-fragmented in `st`, `per` samples per
// moof, every decode time moved by `shift`.
Bytes synth(const Bytes &orig, const std::vector<P> &p, Style st, bool video, size_t per, int64_t shift = 0) {
    Bytes out;
    for (const Box &bx : top_boxes(orig))
        if (bx.type == fc("ftyp") || bx.type == fc("moov"))
            out.insert(out.end(), orig.begin() + long(bx.off), orig.begin() + long(bx.off + bx.size));
    const uint32_t tdur = p[0].dur, tflags = video ? 0x01010000 : 0x02000000;
    if (st == kTrex) {
        size_t t = find(out, "trex");
        W w;
        w.b = out;
        w.put32(t + 12, 1);
        w.put32(t + 16, tdur);
        w.put32(t + 20, 0);
        w.put32(t + 24, tflags);
        out = w.b;
    }
    uint32_t seq = 1;
    for (size_t f0 = 0; f0 < p.size(); f0 += per) {
        size_t f1 = std::min(p.size(), f0 + per);
        bool last = f1 == p.size();
        W m;
        std::vector<size_t> rel;      // data_offset fields relative to the moof
        size_t abs = 0;               // tfhd base_data_offset field
        uint64_t tfdt = uint64_t(p[f0].dts + shift);
        size_t moof = m.open("moof", st == kLarge);
        size_t mfhd = m.full("mfhd", 0, 0);
        m.u32(seq++);
        m.close(mfhd);
        auto tfhd = [&](uint32_t flags, const uint32_t *dur, const uint32_t *fl) {
            size_t b = m.full("tfhd", 0, flags);
            m.u32(1);
            if (flags & 1) abs = m.b.size(), m.u64(0);
            if (flags & 2) m.u32(1);
            if (flags & 8) m.u32(*dur);
            if (flags & 0x20) m.u32(*fl);
            m.close(b);
        };
        auto tfdt_box = [&](int v) {
            size_t b = m.full("tfdt", v, 0);
            if (v) m.u64(tfdt); else m.u32(uint32_t(tfdt));
            m.close(b);
        };
        if (st == kSplit) {
            size_t h = f0 + (f1 - f0) / 2, q1 = f0 + (h - f0) / 2, q2 = h + (f1 - h) / 2;
            uint32_t da = p[f0].dur, db = p[h < f1 ? h : f0].dur;
            size_t traf = m.open("traf");
            tfhd(0x20000 | 0x8 | 0x20, &da, &tflags);
            tfdt_box(0);
            trun(m, p, f0, q1, 0, true, &rel, 0, &da, &tflags, false);
            trun(m, p, q1, h, 0, false, nullptr, 0, &da, &tflags, false);   // continues after the first
            m.close(traf);
            traf = m.open("traf");
            tfhd(0x8, &db, nullptr);   // base: the end of the previous traf's data
            trun(m, p, h, q2, 0, true, nullptr, 0, &db, nullptr, false);
            trun(m, p, q2, f1, 0, false, nullptr, 0, &db, nullptr, false);
            m.close(traf);
        } else {
            size_t traf = m.open("traf");
            uint32_t d = p[f0].dur;
            if (st == kExplicit) {
                tfhd(0x1 | 0x2, nullptr, nullptr);
                tfdt_box(1);
                trun(m, p, f0, f1, 1, false, nullptr, 0, nullptr, nullptr, true);
            } else if (st == kLarge) {
                tfhd(0x20000 | 0x8 | 0x20, &d, &tflags);
                tfdt_box(1);
                trun(m, p, f0, f1, 0, true, &rel, 0, &d, &tflags, false);
            } else {
                tfhd(0x20000, nullptr, nullptr);
                tfdt_box(1);
                trun(m, p, f0, f1, 1, true, &rel, 0, &tdur, &tflags, false);
            }
            m.close(traf);
        }
        m.close(moof);
        uint64_t hdr = st == kLarge && !last ? 16 : 8, moof_size = m.b.size();
        for (size_t at : rel) m.put32(at, uint32_t(moof_size + hdr));
        if (abs) m.put64(abs, out.size() + moof_size + hdr);
        out.insert(out.end(), m.b.begin(), m.b.end());
        uint64_t payload = 0;
        for (size_t i = f0; i < f1; ++i) payload += p[i].size;
        W h;
        if (st == kLarge && last) h.u32(0), h.u32(fc("mdat"));
        else if (st == kLarge) h.u32(1), h.u32(fc("mdat")), h.u64(payload + 16);
        else h.u32(uint32_t(payload + 8)), h.u32(fc("mdat"));
        out.insert(out.end(), h.b.begin(), h.b.end());
        for (size_t i = f0; i < f1; ++i)
            out.insert(out.end(), orig.begin() + long(p[i].pos), orig.begin() + long(p[i].pos + p[i].size));
    }
    return out;
}

// ---- the check --------------------------------------------------------------------------------

struct Opts {
    std::string ref_v, ref_a;    // what the output must read like (default: the inputs)
    int64_t max_shift = 0;       // see compare()
};

// Remuxes v (+ a) into dir/tag.mp4 and checks the result against the inputs. True if all passed.
bool verify(const std::string &dir, const std::string &tag, const std::string &v, const std::string &a,
            Opts o = {}) {
    int before = phx_check::failures();
    if (o.ref_v.empty()) o.ref_v = v, o.ref_a = a;
    std::string out = dir + "/" + tag + ".mp4";
    RemuxInfo info;
    std::string err;
    bool ok = remux(v, a, out, info, err);
    CHECK(ok);
    if (!ok) {
        std::fprintf(stderr, "%s: remux failed: %s\n", tag.c_str(), err.c_str());
        return false;
    }
    CHECK(!fs::exists(out + ".tmp"));
    Bytes ob = read_file(out);
    CHECK_EQ(info.bytes, uint64_t(ob.size()));
    std::vector<Box> boxes = top_boxes(ob);
    std::string order;
    for (const Box &b : boxes) order += std::string(reinterpret_cast<const char *>(&ob[b.off + 4]), 4) + " ";
    CHECK_EQ(order, std::string("ftyp moov mdat "));
    CHECK_EQ(info.has_audio, !a.empty());

    // What a player shows: coded size, width scaled by the pixel aspect.
    int w = 0, h = 0, sn = 1, sd = 1;
    std::sscanf(probe(o.ref_v, "-select_streams v:0 -show_entries stream=width,height,sample_aspect_ratio").c_str(),
                "%d,%d,%d:%d", &w, &h, &sn, &sd);
    if (sn > 0 && sd > 0 && sn != sd) w = int((int64_t(w) * sn + sd / 2) / sd);
    CHECK_EQ(info.width, w);
    CHECK_EQ(info.height, h);

    std::string in_args = "-i " + q(o.ref_v) + (o.ref_a.empty() ? " -map 0" : " -i " + q(o.ref_a) + " -map 0 -map 1");
    Md5 mi = framemd5(in_args), mo = framemd5("-i " + q(out) + " -map 0");
    std::string d = compare(mi, mo, o.max_shift);
    if (!d.empty()) std::fprintf(stderr, "%s: %s\n", tag.c_str(), d.c_str());
    CHECK_EQ(d, std::string());

    // Container duration: within one video frame of the inputs' (last end - first start >= 0).
    double end = 0, start = 1e30, frame = 0;
    for (const auto &[k, pk] : mi.pk) {
        double tb = mi.tb[k];
        for (const Pkt &p : pk) end = std::max(end, (p.pts + p.dur) * tb), start = std::min(start, p.pts * tb);
        if (k == 0 && !pk.empty()) frame = pk[0].dur * tb;
    }
    // RemuxInfo has the movie's end (mvhd): ffprobe's start + duration, as the presentation
    // starts at the first frame's pts when there is no edit list.
    double expect = end - std::max(start, 0.0), got = 0, got_start = 0;
    std::sscanf(probe(out, "-show_entries format=start_time,duration").c_str(), "%lf,%lf", &got_start, &got);
    CHECK(got > 0);
    CHECK(std::fabs(got - expect) <= frame + 1e-3);
    CHECK(std::fabs(info.duration_s - (got_start + got)) <= frame + 1e-3);
    if (std::fabs(got - expect) > frame + 1e-3 || std::fabs(info.duration_s - (got_start + got)) > frame + 1e-3)
        std::fprintf(stderr, "%s: ffprobe start %f duration %f, inputs %f, RemuxInfo %f\n", tag.c_str(), got_start,
                     got, expect, info.duration_s);

    std::string nb = probe(out, "-show_entries stream=nb_frames");
    std::string want = std::to_string(mi.pk[0].size()) + (a.empty() ? "" : "\n" + std::to_string(mi.pk[1].size()));
    CHECK_EQ(nb, want);
    // stss: the same keyframes.
    CHECK_EQ(probe(out, "-select_streams 0 -show_entries packet=flags"), probe(o.ref_v, "-select_streams 0 -show_entries packet=flags"));
    // Decodes without a word from ffmpeg.
    CHECK_EQ(run("ffmpeg -nostdin -v error -i " + q(out) + " -f null - 2>&1"), std::string());
    bool pass = phx_check::failures() == before;
    std::printf("%-14s %s  %dx%d %.3fs %llu bytes\n", tag.c_str(), pass ? "ok" : "FAILED", info.width, info.height,
                info.duration_s, (unsigned long long)info.bytes);
    return pass;
}

std::string make_tmpdir() {
    const char *t = std::getenv("TMPDIR");
    std::string tmpl = std::string(t && *t ? t : "/tmp") + "/phx-mp4-XXXXXX";
    std::vector<char> b(tmpl.begin(), tmpl.end());
    b.push_back(0);
    return mkdtemp(b.data()) ? std::string(b.data()) : std::string();
}

const char *kVideo = "-f lavfi -i testsrc2=size=%dx%d:rate=%d -t %g -c:v libx264 -preset veryfast -profile:v main "
                     "-bf 2 -g %d -keyint_min %d -sc_threshold 0 -pix_fmt yuv420p %s";
const char *kAudio = "-f lavfi -i sine=frequency=440:sample_rate=48000 -t %g -c:a aac -b:a 64k %s";
std::string dash(const char *more = "") {
    return std::string("-movflags +dash+global_sidx+skip_trailer") + more + " -frag_duration 4000000";
}
const char *kFrag = "-movflags +frag_keyframe+empty_moov+default_base_moof";

bool err_has(const std::string &v, const std::string &a, const std::string &dir, const std::string &want) {
    RemuxInfo i;
    std::string e;
    bool ok = remux(v, a, dir + "/err.mp4", i, e);
    if (ok || e.find(want) == std::string::npos) {
        std::fprintf(stderr, "expected an error with \"%s\", got %s \"%s\"\n", want.c_str(), ok ? "success" : "", e.c_str());
        return false;
    }
    return !fs::exists(dir + "/err.mp4.tmp") && !fs::exists(dir + "/err.mp4");
}

}  // namespace

#ifndef PHX_REMUX_TEST_NO_MAIN
int main() {
    {   // without ffmpeg
        RemuxInfo i;
        std::string e;
        CHECK(!remux("/nonexistent/v.mp4", "", "/nonexistent/o.mp4", i, e));
        CHECK(e.find("cannot open") != std::string::npos);
        CHECK(!is_fragmented("/nonexistent/v.mp4"));
    }
    if (!have_ffmpeg()) {
        std::printf("skipped: no ffmpeg\n");
        return check_done();
    }
    std::string dir = make_tmpdir();
    CHECK(!dir.empty());
    if (dir.empty()) return check_done();
    auto path = [&](const char *n) { return dir + "/" + n; };
    auto gen = [&](const std::string &args, const char *name) {
        bool ok = ffmpeg(args + " " + q(path(name)));
        CHECK(ok);
        return ok;
    };

    // v.redd.it's layout, 9 s, 270x220 (its DASH_220 for landscape).
    std::string d0 = dash(), dm = dash("+delay_moov"), neg = dash("+negative_cts_offsets");
    bool ok = gen(fmt(kVideo, 270, 220, 30, 9.0, 120, 120, d0.c_str()), "v1.mp4") && gen(fmt(kAudio, 9.0, d0.c_str()), "a1.mp4");
    // The plainer fragmented layout, 1 s (one fragment): also the base for the hostile inputs.
    ok = gen(fmt(kVideo, 320, 240, 30, 1.0, 30, 30, kFrag), "v2.mp4") && gen(fmt(kAudio, 1.0, kFrag), "a2.mp4") && ok;
    // Edit lists in the sources (B-frame delay, AAC priming as v.redd.it has), 25 fps, 25 s.
    ok = gen(fmt(kVideo, 640, 360, 25, 25.0, 100, 100, dm.c_str()), "v3.mp4") && gen(fmt(kAudio, 25.0, dm.c_str()), "a3.mp4") && ok;
    // Negative composition offsets (trun v1).
    ok = gen(fmt(kVideo, 270, 220, 30, 9.0, 120, 120, neg.c_str()), "v5.mp4") && ok;
    // Non-square pixels: a player shows it 427 wide.
    ok = gen(fmt(kVideo, 320, 240, 30, 2.0, 30, 30, (std::string("-vf setsar=4/3 ") + kFrag).c_str()), "v6.mp4") && ok;
    if (!ok) return check_done();

    verify(dir, "vreddit", path("v1.mp4"), path("a1.mp4"));
    verify(dir, "short", path("v2.mp4"), path("a2.mp4"));
    verify(dir, "editlists", path("v3.mp4"), path("a3.mp4"));
    verify(dir, "video_only", path("v1.mp4"), "");
    {
        Opts o;
        o.max_shift = 512;   // one frame at 30 fps, timescale 15360
        verify(dir, "signed_cts", path("v5.mp4"), path("a1.mp4"), o);
    }
    verify(dir, "anamorphic", path("v6.mp4"), "");

    // The same samples in other fragment encodings: the output must read like the originals.
    Bytes ov = read_file(path("v1.mp4")), oa = read_file(path("a1.mp4"));
    std::vector<P> pv = packets(path("v1.mp4")), pa = packets(path("a1.mp4"));
    CHECK(pv.size() == 270 && pa.size() == 423);
    CHECK(pv.size() > 2 && pv[1].cts != 0);   // there are B-frames
    const char *names[] = {"explicit", "split", "largesize", "trex"};
    for (int st = kExplicit; st <= kTrex; ++st) {
        std::string sv = dir + "/s_" + names[st] + "_v.mp4", sa = dir + "/s_" + names[st] + "_a.mp4";
        write_file(sv, synth(ov, pv, Style(st), true, 37));
        write_file(sa, synth(oa, pa, Style(st), false, 50));
        Opts o;
        o.ref_v = path("v1.mp4");
        o.ref_a = path("a1.mp4");
        verify(dir, std::string("synth_") + names[st], sv, sa, o);
    }
    // Audio whose first tfdt is half a second in: an empty edit keeps it there.
    write_file(path("late_a.mp4"), synth(oa, pa, kTrex, false, 50, 24000));
    Md5 late = framemd5("-i " + q(path("late_a.mp4")) + " -map 0");
    CHECK(!late.pk[0].empty() && late.pk[0][0].dts == 24000);
    verify(dir, "late_audio", path("v1.mp4"), path("late_a.mp4"));

    // ---- what is refused ----
    CHECK(is_fragmented(path("v1.mp4")));
    CHECK(is_fragmented(path("a2.mp4")));
    CHECK(ffmpeg("-i " + q(path("v1.mp4")) + " -c copy " + q(path("prog.mp4"))));
    CHECK(!is_fragmented(path("prog.mp4")));
    {
        RemuxInfo i;
        std::string e;
        CHECK(!remux(path("prog.mp4"), path("a1.mp4"), path("o.mp4"), i, e));
        CHECK_EQ(e, std::string("not fragmented"));
    }
    CHECK(err_has(path("v1.mp4"), path("prog.mp4"), dir, "audio: not fragmented"));
    CHECK(ffmpeg("-i " + q(path("v1.mp4")) + " -i " + q(path("a1.mp4")) + " -map 0 -map 1 -c copy " + kFrag + " " + q(path("two.mp4"))));
    CHECK(err_has(path("two.mp4"), "", dir, "more than one track"));
    CHECK(err_has(path("a1.mp4"), "", dir, "video: track is soun, not vide"));
    CHECK(err_has(path("v1.mp4"), path("v2.mp4"), dir, "audio: track is vide, not soun"));
    {
        Bytes b = ov;
        size_t at = find(b, "avc1", find(b, "stsd"));
        std::memcpy(&b[at], "encv", 4);
        write_file(path("enc.mp4"), b);
        CHECK(err_has(path("enc.mp4"), "", dir, "encrypted"));
        b = ov;
        at = find(b, "url ");
        b[at + 7] = 0;   // flags: not self-contained
        write_file(path("dref.mp4"), b);
        CHECK(err_has(path("dref.mp4"), "", dir, "external data reference"));
        b = ov;
        at = find(b, "trun");
        std::memset(&b[at + 8], 0xFF, 4);   // sample_count
        write_file(path("count.mp4"), b);
        CHECK(err_has(path("count.mp4"), "", dir, "video:"));
        write_file(path("junk.mp4"), reinterpret_cast<const uint8_t *>("<html>Too Many Requests</html>"), 30);
        CHECK(err_has(path("junk.mp4"), "", dir, "video:"));
        CHECK(!is_fragmented(path("junk.mp4")));
        write_file(path("empty.mp4"), Bytes());
        CHECK(err_has(path("empty.mp4"), "", dir, "no moov"));
    }

    // ---- every truncation and many corruptions of a small input: clean, quick, bounded ----
    Bytes sv = read_file(path("v2.mp4")), sa = read_file(path("a2.mp4"));
    std::string tv = path("t_v.mp4"), ta = path("t_a.mp4"), to = path("t_out.mp4");
    double worst = 0;
    int calls = 0, accepted = 0;
    auto attempt = [&](const std::string &v, const std::string &a) {
        auto t0 = std::chrono::steady_clock::now();
        RemuxInfo i;
        std::string e;
        bool r = remux(v, a, to, i, e);
        worst = std::max(worst, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
        ++calls;
        accepted += r;
        if (!r) CHECK(!e.empty());
        CHECK(!fs::exists(to + ".tmp"));
        return r;
    };
    auto lengths = [](size_t n) {
        std::vector<size_t> v;
        for (size_t i = 0; i < n && i < 2000; ++i) v.push_back(i);
        for (size_t i = 2000; i < n; i += 97) v.push_back(i);
        return v;
    };
    for (size_t n : lengths(sv.size())) {
        write_file(tv, sv.data(), n);
        attempt(tv, path("a2.mp4"));
    }
    for (size_t n : lengths(sa.size())) {
        write_file(ta, sa.data(), n);
        attempt(path("v2.mp4"), ta);
    }
    CHECK(attempt(path("v2.mp4"), path("a2.mp4")));
    uint32_t seed = 12345;
    auto rnd = [&] { return seed = seed * 1103515245u + 12345u, seed >> 8; };
    for (int file = 0; file < 2; ++file) {
        const Bytes &src = file ? sa : sv;
        std::vector<std::pair<uint64_t, uint64_t>> spans;   // moov and moof boxes
        for (const Box &b : top_boxes(src))
            if (b.type == fc("moov") || b.type == fc("moof")) spans.push_back({b.off, b.size});
        uint64_t total = 0;
        for (auto &s : spans) total += s.second;
        for (int k = 0; k < (file ? 150 : 350); ++k) {
            uint64_t at = rnd() % total;
            for (auto &s : spans) {
                if (at < s.second) {
                    at += s.first;
                    break;
                }
                at -= s.second;
            }
            Bytes c = src;
            c[at] ^= uint8_t(rnd() | 1);
            if (k % 3 == 0) c[at] = 0xFF;
            write_file(file ? ta : tv, c);
            if (file) attempt(path("v2.mp4"), ta);
            else attempt(tv, path("a2.mp4"));
        }
    }
    struct rusage ru;
    getrusage(RUSAGE_SELF, &ru);
#ifdef __APPLE__
    double rss_mb = double(ru.ru_maxrss) / (1 << 20);
#else
    double rss_mb = double(ru.ru_maxrss) / 1024;
#endif
    std::printf("hostile inputs: %d remuxes, %d accepted, slowest %.3f s, peak RSS %.0f MB\n", calls, accepted, worst, rss_mb);
    CHECK(worst < 2.0);
    CHECK(rss_mb < 1024);

    if (!std::getenv("PHX_KEEP")) fs::remove_all(dir);
    return check_done();
}
#endif

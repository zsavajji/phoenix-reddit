#include "media/webp.h"

#include <webp/decode.h>
#include <webp/demux.h>
#include <zlib.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "media/thumbs.h"  // kMaxPictureBytes

namespace phx {
namespace {

constexpr int kMaxCanvasSide = 16384;
constexpr uint64_t kMaxCanvasPixels = 1u << 26;    // 64 Mpx: a lossless decode holds 4 bytes of each
constexpr uint64_t kMaxDecodedBytes = 64u << 20;

struct File {
    FILE *f;
    ~File() { if (f) std::fclose(f); }
};

bool read_file(const std::string &path, std::vector<uint8_t> &out, std::string &err) {
    File in{std::fopen(path.c_str(), "rb")};
    if (!in.f) return err = "cannot open", false;
    if (std::fseek(in.f, 0, SEEK_END) != 0) return err = "cannot read", false;
    const long n = std::ftell(in.f);
    if (n < 0 || size_t(n) > kMaxPictureBytes) return err = "too large", false;
    std::rewind(in.f);
    out.resize(size_t(n));
    if (std::fread(out.data(), 1, out.size(), in.f) != out.size()) return err = "cannot read", false;
    return true;
}

void be32(uint8_t *p, uint32_t v) {
    p[0] = uint8_t(v >> 24), p[1] = uint8_t(v >> 16), p[2] = uint8_t(v >> 8), p[3] = uint8_t(v);
}

// One PNG chunk: length, type, data, CRC of type + data.
bool put_chunk(FILE *f, const char *type, const uint8_t *data, size_t n) {
    uint8_t head[8];
    be32(head, uint32_t(n));
    std::memcpy(head + 4, type, 4);
    uint8_t crc[4];
    uLong c = crc32(0, head + 4, 4);
    if (n) c = crc32(c, data, uInt(n));
    be32(crc, uint32_t(c));
    return std::fwrite(head, 1, 8, f) == 8 && (n == 0 || std::fwrite(data, 1, n, f) == n) && std::fwrite(crc, 1, 4, f) == 4;
}

// 8-bit RGB or RGBA, filter 0, zlib level 1. The rows go through deflate one by one.
bool write_png(const std::string &path, const uint8_t *px, int w, int h, int channels) {
    File out{std::fopen(path.c_str(), "wb")};
    if (!out.f) return false;
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    uint8_t ihdr[13];
    be32(ihdr, uint32_t(w));
    be32(ihdr + 4, uint32_t(h));
    ihdr[8] = 8;
    ihdr[9] = channels == 4 ? 6 : 2;
    ihdr[10] = ihdr[11] = ihdr[12] = 0;
    if (std::fwrite(sig, 1, 8, out.f) != 8 || !put_chunk(out.f, "IHDR", ihdr, 13)) return false;

    z_stream z;
    std::memset(&z, 0, sizeof z);
    if (deflateInit(&z, 1) != Z_OK) return false;
    const size_t stride = size_t(w) * channels;
    std::vector<uint8_t> row(1 + stride, 0), buf(32768);
    bool ok = true;
    // Feeds `in` (flush: Z_NO_FLUSH, or Z_FINISH after the last row) and writes what comes out.
    auto feed = [&](const uint8_t *in, size_t n, int flush) {
        z.next_in = const_cast<uint8_t *>(in);
        z.avail_in = uInt(n);
        int r;
        do {
            z.next_out = buf.data();
            z.avail_out = uInt(buf.size());
            r = deflate(&z, flush);
            if (r != Z_OK && r != Z_STREAM_END && !(r == Z_BUF_ERROR && flush != Z_FINISH)) return false;
            const size_t got = buf.size() - z.avail_out;
            if (got && !put_chunk(out.f, "IDAT", buf.data(), got)) return false;
        } while (z.avail_out == 0 || (flush == Z_FINISH && r != Z_STREAM_END));
        return true;
    };
    for (int y = 0; ok && y < h; y++) {
        std::memcpy(row.data() + 1, px + size_t(y) * stride, stride);
        ok = feed(row.data(), row.size(), Z_NO_FLUSH);
    }
    ok = ok && feed(nullptr, 0, Z_FINISH);
    deflateEnd(&z);
    ok = ok && put_chunk(out.f, "IEND", nullptr, 0);
    const bool closed = std::fclose(out.f) == 0;
    out.f = nullptr;
    return ok && closed;
}

bool decode_and_write(const std::string &png_path, const std::string &tmp, const uint8_t *data, size_t size,
                      int max_side, std::string &err) {
    WebPBitstreamFeatures feat;
    if (WebPGetFeatures(data, size, &feat) != VP8_STATUS_OK) return err = "not a WebP", false;
    if (feat.width <= 0 || feat.height <= 0 || feat.width > kMaxCanvasSide || feat.height > kMaxCanvasSide ||
        uint64_t(feat.width) * feat.height > kMaxCanvasPixels)
        return err = "canvas too large", false;

    // An animation: the first frame's own bitstream, decoded at its own size (ponytail: not
    // composed on the canvas; a first frame is nearly always the whole canvas).
    WebPDemuxer *demux = nullptr;
    WebPIterator iter;
    std::memset(&iter, 0, sizeof iter);
    bool iter_ok = false;
    struct Cleanup {
        WebPDemuxer *&d; WebPIterator &it; bool &ok;
        ~Cleanup() { if (ok) WebPDemuxReleaseIterator(&it); if (d) WebPDemuxDelete(d); }
    } cleanup{demux, iter, iter_ok};
    if (feat.has_animation) {
        const WebPData whole = {data, size};
        demux = WebPDemux(&whole);
        if (!demux) return err = "bad animation", false;
        iter_ok = WebPDemuxGetFrame(demux, 1, &iter) != 0;
        if (!iter_ok || !iter.fragment.bytes || iter.fragment.size == 0) return err = "no frame", false;
        data = iter.fragment.bytes;
        size = iter.fragment.size;
        if (WebPGetFeatures(data, size, &feat) != VP8_STATUS_OK) return err = "bad frame", false;
        if (feat.width <= 0 || feat.height <= 0 || feat.width > kMaxCanvasSide || feat.height > kMaxCanvasSide ||
            uint64_t(feat.width) * feat.height > kMaxCanvasPixels)
            return err = "canvas too large", false;
    }

    int w = feat.width, h = feat.height;
    WebPDecoderConfig cfg;
    if (!WebPInitDecoderConfig(&cfg)) return err = "libwebp version", false;
    if (max_side > 0 && (w > max_side || h > max_side)) {
        if (w >= h) {
            h = int(std::max<int64_t>(1, (int64_t(h) * max_side + w / 2) / w));
            w = max_side;
        } else {
            w = int(std::max<int64_t>(1, (int64_t(w) * max_side + h / 2) / h));
            h = max_side;
        }
        cfg.options.use_scaling = 1;
        cfg.options.scaled_width = w;
        cfg.options.scaled_height = h;
    }
    const int channels = feat.has_alpha ? 4 : 3;
    const uint64_t bytes = uint64_t(w) * h * channels;
    if (bytes > kMaxDecodedBytes) return err = "decoded picture too large", false;

    std::vector<uint8_t> px(static_cast<size_t>(bytes));
    cfg.output.colorspace = channels == 4 ? MODE_RGBA : MODE_RGB;
    cfg.output.is_external_memory = 1;
    cfg.output.width = w;
    cfg.output.height = h;
    cfg.output.u.RGBA.rgba = px.data();
    cfg.output.u.RGBA.stride = w * channels;
    cfg.output.u.RGBA.size = px.size();
    const VP8StatusCode st = WebPDecode(data, size, &cfg);
    WebPFreeDecBuffer(&cfg.output);
    if (st != VP8_STATUS_OK) return err = "decode failed (" + std::to_string(int(st)) + ")", false;

    if (!write_png(tmp, px.data(), w, h, channels)) return err = "cannot write the PNG", false;
    if (std::rename(tmp.c_str(), png_path.c_str()) != 0) return err = "cannot write the PNG", false;
    return true;
}

}  // namespace

bool is_webp(std::string_view h) {
    return h.size() >= 12 && h.compare(0, 4, "RIFF") == 0 && h.compare(8, 4, "WEBP") == 0;
}

bool webp_to_png(const std::string &webp_path, const std::string &png_path, int max_side, std::string &err) {
    const std::string tmp = png_path + ".tmp";
    try {
        std::vector<uint8_t> in;
        if (!read_file(webp_path, in, err)) return false;
        if (decode_and_write(png_path, tmp, in.data(), in.size(), max_side, err)) return true;
    } catch (...) {
        err = "out of memory";
    }
    std::remove(tmp.c_str());
    return false;
}

}  // namespace phx

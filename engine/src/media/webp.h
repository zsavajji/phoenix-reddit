// WebP pictures for a phone that decodes none: libwebp's decoder (engine/third_party/libwebp)
// turns the file into a PNG of our own writing.
#pragma once
#include <string>
#include <string_view>

namespace phx {

// "RIFF" size "WEBP" in the first 12 bytes.
bool is_webp(std::string_view head);

// A WebP file (lossy, lossless, with alpha, or animated: its first frame) → a PNG file.
// Pictures larger than max_side on either side are scaled down while decoding (libwebp's
// own scaler: WebPDecoderConfig options.use_scaling), keeping the aspect ratio.
// Never throws; false + err on anything that is not a decodable WebP. Writes via tmp + rename.
// An animation comes out at its first frame's own size (not composed on the canvas).
bool webp_to_png(const std::string &webp_path, const std::string &png_path, int max_side, std::string &err);

}  // namespace phx

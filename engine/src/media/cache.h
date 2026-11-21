// The media cache: one folder of pictures and videos, named by the SHA-256 of the key, trimmed
// to a byte cap (least recently used first). Thread-safe.
#pragma once
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <string_view>

namespace phx {

// ".jpg" ".png" ".gif" for what the phone can show; "" for anything else (WebP, AVIF, HTML...).
std::string sniff_picture(std::string_view head);

class Cache {
public:
    // `dir` is <data>/cache; `cap_file` is <data>/cache.json. Makes the folder, drops *.part
    // files, trims.
    Cache(std::string dir, std::string cap_file);

    // The 32 hex digits a key's files start with.
    static std::string hash(const std::string &key);

    // The cached file for `key` (touched: it is now the most recently used), or "".
    std::string find(const std::string &key);
    // A path for a download in progress; `part` distinguishes several files of one job.
    std::string part_path(const std::string &key, const std::string &part = "") const;
    // Where the finished file goes.
    std::string final_path(const std::string &key, const std::string &ext) const;
    // Renames `tmp` to final_path(key, ext), then trims (never the new file). "" on failure.
    std::string commit(const std::string &key, const std::string &ext, const std::string &tmp);
    // Called after a file was written straight to final_path (the remux does tmp + rename itself).
    void added(const std::string &final_file);

    // Files of a key in use by a running job are never trimmed or cleared.
    void hold(const std::string &key);
    void release(const std::string &key);

    uint64_t bytes() const;  // pictures and videos, not *.part
    int cap_mb() const;
    bool set_cap_mb(int mb);  // 128, 256, 512 or 1024: saved, then trims; false for another value
    void clear();
    void trim();

private:
    void trim_locked(const std::string &keep);
    std::string dir_, cap_file_;
    mutable std::mutex m_;
    int cap_mb_ = 256;
    std::map<std::string, int> held_;  // hash -> count
};

}  // namespace phx

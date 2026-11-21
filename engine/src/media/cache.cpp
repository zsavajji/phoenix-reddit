#include "media/cache.h"

#include <dirent.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <sstream>
#include <vector>

#include "util/json.h"
#include "util/log.h"
#include "util/sha256.h"

namespace phx {
namespace {

constexpr const char *kExts[] = {".jpg", ".png", ".gif", ".mp4"};

bool has_suffix(const std::string &s, const std::string &suf) {
    return s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
}

// Sets the mtime to now (utimes with null times).
void touch(const std::string &p) { ::utimes(p.c_str(), nullptr); }

struct Entry {
    std::string path, name;
    uint64_t size;
    time_t mtime;  // seconds: QNX's struct stat has no timespec
};

std::vector<Entry> list_files(const std::string &dir, bool parts) {
    std::vector<Entry> out;
    if (DIR *d = ::opendir(dir.c_str())) {
        while (dirent *e = ::readdir(d)) {
            const std::string n = e->d_name;
            if (n.empty() || n[0] == '.') continue;
            if ((has_suffix(n, ".part") || has_suffix(n, ".tmp")) != parts) continue;  // .tmp: the remux's own
            const std::string p = dir + "/" + n;
            struct stat st;
            if (::stat(p.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) continue;
            out.push_back({p, n, uint64_t(st.st_size), st.st_mtime});
        }
        ::closedir(d);
    }
    return out;
}

}  // namespace

std::string sniff_picture(std::string_view h) {
    auto is = [&](size_t at, std::string_view s) { return h.size() >= at + s.size() && h.compare(at, s.size(), s) == 0; };
    if (is(0, "\xFF\xD8\xFF")) return ".jpg";
    if (is(0, "\x89PNG\r\n\x1a\n")) return ".png";
    if (is(0, "GIF87a") || is(0, "GIF89a")) return ".gif";
    return "";  // RIFF....WEBP, ....ftyp (AVIF, HEIC), HTML, anything else
}

std::string Cache::hash(const std::string &key) { return sha256_hex(key).substr(0, 32); }

Cache::Cache(std::string dir, std::string cap_file) : dir_(std::move(dir)), cap_file_(std::move(cap_file)) {
    for (size_t i = 1; i <= dir_.size(); i++)
        if (i == dir_.size() || dir_[i] == '/') ::mkdir(dir_.substr(0, i).c_str(), 0700);
    std::ifstream in(cap_file_);
    std::stringstream ss;
    ss << in.rdbuf();
    JsonDoc doc;
    std::string err;
    if (JsonDoc::parse(ss.str(), doc, err)) {
        const int mb = int(doc.root()["cap_mb"].i64());
        if (mb == 128 || mb == 256 || mb == 512 || mb == 1024) cap_mb_ = mb;
    }
    for (const Entry &e : list_files(dir_, true)) std::remove(e.path.c_str());
    trim();
}

std::string Cache::find(const std::string &key) {
    const std::string base = dir_ + "/" + hash(key);
    for (const char *ext : kExts) {
        struct stat st;
        if (::stat((base + ext).c_str(), &st) == 0 && S_ISREG(st.st_mode)) {
            touch(base + ext);
            return base + ext;
        }
    }
    return "";
}

std::string Cache::part_path(const std::string &key, const std::string &part) const {
    return dir_ + "/" + hash(key) + (part.empty() ? "" : "." + part) + ".part";
}

std::string Cache::final_path(const std::string &key, const std::string &ext) const {
    return dir_ + "/" + hash(key) + ext;
}

std::string Cache::commit(const std::string &key, const std::string &ext, const std::string &tmp) {
    const std::string fin = final_path(key, ext);
    if (std::rename(tmp.c_str(), fin.c_str()) != 0) {
        log_warn("cache: cannot rename " + tmp + " to " + fin);
        std::remove(tmp.c_str());
        return "";
    }
    added(fin);
    return fin;
}

void Cache::added(const std::string &final_file) {
    std::lock_guard<std::mutex> lk(m_);
    trim_locked(final_file.substr(final_file.rfind('/') + 1));
}

void Cache::hold(const std::string &key) {
    std::lock_guard<std::mutex> lk(m_);
    held_[hash(key)]++;
}

void Cache::release(const std::string &key) {
    std::lock_guard<std::mutex> lk(m_);
    const auto it = held_.find(hash(key));
    if (it != held_.end() && --it->second <= 0) held_.erase(it);
}

uint64_t Cache::bytes() const {
    std::lock_guard<std::mutex> lk(m_);
    uint64_t n = 0;
    for (const Entry &e : list_files(dir_, false)) n += e.size;
    return n;
}

int Cache::cap_mb() const {
    std::lock_guard<std::mutex> lk(m_);
    return cap_mb_;
}

bool Cache::set_cap_mb(int mb) {
    if (mb != 128 && mb != 256 && mb != 512 && mb != 1024) return false;
    std::lock_guard<std::mutex> lk(m_);
    cap_mb_ = mb;
    const std::string tmp = cap_file_ + ".tmp";
    {
        std::ofstream out(tmp, std::ios::trunc);
        out << JsonOut().num("cap_mb", mb).object() << "\n";
    }
    if (std::rename(tmp.c_str(), cap_file_.c_str()) != 0) {
        log_warn("cache: cannot write " + cap_file_);
        std::remove(tmp.c_str());
    }
    trim_locked("");
    return true;
}

void Cache::clear() {
    std::lock_guard<std::mutex> lk(m_);
    for (const Entry &e : list_files(dir_, false))
        if (!held_.count(e.name.substr(0, 32))) std::remove(e.path.c_str());
}

void Cache::trim() {
    std::lock_guard<std::mutex> lk(m_);
    trim_locked("");
}

void Cache::trim_locked(const std::string &keep) {
    std::vector<Entry> files = list_files(dir_, false);
    uint64_t total = 0;
    for (const Entry &e : files) total += e.size;
    const uint64_t cap = uint64_t(cap_mb_) << 20;
    if (total <= cap) return;
    std::sort(files.begin(), files.end(), [](const Entry &a, const Entry &b) {
        return a.mtime != b.mtime ? a.mtime < b.mtime : a.name < b.name;
    });
    for (const Entry &e : files) {
        if (total <= cap) break;
        if (e.name == keep || held_.count(e.name.substr(0, 32))) continue;
        if (std::remove(e.path.c_str()) == 0) total -= e.size;
    }
}

}  // namespace phx

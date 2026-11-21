// The cache: names, extensions from the content, LRU trim to the cap, touch, in-use, *.part, cap file.
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#include <cstdlib>
#include <fstream>
#include <sstream>

#include "check.h"
#include "media/cache.h"
#include "util/sha256.h"

using namespace phx;

namespace {
bool exists(const std::string &p) {
    struct stat st;
    return ::stat(p.c_str(), &st) == 0;
}
void write(const std::string &p, size_t n) { std::ofstream(p, std::ios::binary) << std::string(n, 'x'); }
void age(const std::string &p, int seconds_ago) {  // mtime in the past
    timeval t[2];
    t[0].tv_sec = t[1].tv_sec = time(nullptr) - seconds_ago;
    t[0].tv_usec = t[1].tv_usec = 0;
    ::utimes(p.c_str(), t);
}
std::string slurp(const std::string &p) {
    std::ifstream in(p);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}
}  // namespace

int main() {
    // sniffing
    CHECK_EQ(sniff_picture("\xFF\xD8\xFF\xE0JFIF....."), ".jpg");
    CHECK_EQ(sniff_picture("\x89PNG\r\n\x1a\n...."), ".png");
    CHECK_EQ(sniff_picture("GIF89a......"), ".gif");
    CHECK_EQ(sniff_picture("GIF87a......"), ".gif");
    CHECK_EQ(sniff_picture(std::string("RIFF\x10\0\0\0WEBPVP8 ", 16)), "");
    CHECK_EQ(sniff_picture(std::string("\0\0\0\x1c" "ftypavif....", 16)), "");
    CHECK_EQ(sniff_picture(std::string("\0\0\0\x18" "ftypheic....", 16)), "");
    CHECK_EQ(sniff_picture("<!DOCTYPE html><html>"), "");
    CHECK_EQ(sniff_picture(""), "");
    CHECK_EQ(sniff_picture("\xFF\xD8"), "");

    // naming: the first 32 hex digits of the SHA-256 of the key
    const std::string key = "https://i.redd.it/a.jpg";
    CHECK_EQ(Cache::hash(key), sha256_hex(key).substr(0, 32));
    CHECK_EQ(Cache::hash(key).size(), size_t(32));

    char tmpl[] = "/tmp/phx_cache_XXXXXX";
    const std::string root = mkdtemp(tmpl);
    const std::string dir = root + "/data/cache", capf = root + "/data/cache.json";
    {
        write(dir + "x", 0);  // nothing to do with the cache
        Cache c(dir, capf);  // makes the folders
        CHECK(exists(dir));
        CHECK_EQ(c.cap_mb(), 256);
        CHECK_EQ(c.bytes(), uint64_t(0));
        CHECK_EQ(c.find(key), "");

        // commit + find + extension from the caller
        const std::string tmp = c.part_path(key);
        CHECK_EQ(tmp, dir + "/" + Cache::hash(key) + ".part");
        write(tmp, 100);
        const std::string fin = c.commit(key, ".jpg", tmp);
        CHECK_EQ(fin, dir + "/" + Cache::hash(key) + ".jpg");
        CHECK(!exists(tmp));
        CHECK_EQ(c.find(key), fin);
        CHECK_EQ(c.bytes(), uint64_t(100));
        // a video's key carries the height
        CHECK(Cache::hash(key + "|480") != Cache::hash(key + "|720"));
        CHECK_EQ(c.part_path("k", "video"), dir + "/" + Cache::hash("k") + ".video.part");
        // a hit touches the file
        age(fin, 1000);
        struct stat a, b;
        ::stat(fin.c_str(), &a);
        c.find(key);
        ::stat(fin.c_str(), &b);
        CHECK(b.st_mtime > a.st_mtime + 500);
    }
    {   // cap, persisted, and bad values
        Cache c(dir, capf);
        CHECK(!c.set_cap_mb(100));
        CHECK_EQ(c.cap_mb(), 256);
        CHECK(c.set_cap_mb(128));
        CHECK_EQ(c.cap_mb(), 128);
        CHECK(slurp(capf).find("128") != std::string::npos);
    }
    {
        Cache c(dir, capf);
        CHECK_EQ(c.cap_mb(), 128);  // read back
        // *.part removed at start
    }
    write(dir + "/abc.part", 10);
    write(dir + "/abc.video.part", 10);
    {
        Cache c(dir, capf);
        CHECK(!exists(dir + "/abc.part"));
        CHECK(!exists(dir + "/abc.video.part"));
        c.clear();
        CHECK_EQ(c.bytes(), uint64_t(0));
    }
    {   // trim: least recently used first; the cap is 128 MB; sparse files keep this fast
        Cache c(dir, capf);
        auto big = [&](const std::string &k, const std::string &ext, int ago) {
            const std::string p = c.final_path(k, ext);
            std::ofstream(p).close();
            CHECK_EQ(::truncate(p.c_str(), 60 << 20), 0);
            age(p, ago);
            return p;
        };
        const std::string oldest = big("a", ".mp4", 300), mid = big("b", ".jpg", 200), newest = big("c", ".png", 100);
        c.trim();  // 180 MB > 128: the oldest goes, 120 MB is left
        CHECK(!exists(oldest));
        CHECK(exists(mid));
        CHECK(exists(newest));
        // a touch on `mid` makes `newest` the least recently used
        CHECK_EQ(c.find("b"), mid);
        age(newest, 50);  // but older than the touched mid
        // add a new one: commit trims, and never drops the file just added
        const std::string tmp = c.part_path("d");
        std::ofstream(tmp).close();
        ::truncate(tmp.c_str(), 60 << 20);
        const std::string d = c.commit("d", ".mp4", tmp);
        CHECK(exists(d));
        CHECK(!exists(newest));  // 180 MB again: the least recently used is out
        CHECK(exists(mid));
        // in use: never trimmed, never cleared
        const std::string e = big("e", ".mp4", 400);
        c.hold("e");
        c.trim();
        CHECK(exists(e));
        c.clear();
        CHECK(exists(e));
        CHECK(!exists(d));
        c.release("e");
        c.clear();
        CHECK(!exists(e));
        // one file bigger than the cap stays when it is the one just added
        const std::string huge = c.part_path("h");
        std::ofstream(huge).close();
        ::truncate(huge.c_str(), 200 << 20);
        const std::string h = c.commit("h", ".mp4", huge);
        CHECK(exists(h));
        c.clear();
    }
    std::system(("rm -rf " + root).c_str());
    return check_done();
}

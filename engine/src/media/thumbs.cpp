#include "media/thumbs.h"

#include <cstdio>

#include "media/resolve.h"
#include "media/webp.h"
#include "net/http.h"
#include "util/log.h"

namespace phx {

Thumbs::Thumbs(Cache &cache, Done done, int threads) : cache_(cache), done_(std::move(done)) {
    for (int i = 0; i < threads; i++) threads_.emplace_back([this] { run(); });
}

Thumbs::~Thumbs() {
    cancel_ = true;
    {
        std::lock_guard<std::mutex> lk(m_);
        quit_ = true;
    }
    cv_.notify_all();
    for (std::thread &t : threads_) t.join();
}

std::map<std::string, std::string> Thumbs::request(const std::vector<std::string> &urls, bool front) {
    std::map<std::string, std::string> have;
    std::vector<std::string> fresh;
    for (size_t i = 0; i < urls.size() && i < kMaxThumbUrls; i++) {
        const std::string &u = urls[i];
        if (u.rfind("http://", 0) != 0 && u.rfind("https://", 0) != 0) continue;
        if (have.count(u)) continue;
        if (std::string f = cache_.find(u); !f.empty()) {
            have[u] = f;
            continue;
        }
        fresh.push_back(u);
    }
    if (fresh.empty()) return have;
    {
        std::lock_guard<std::mutex> lk(m_);
        std::vector<std::string> add;
        for (const std::string &u : fresh) {
            const bool is_new = pending_.insert(u).second;
            if (is_new) add.push_back(u);
            else if (front) {
                // Already waiting? Then pull it forward; in flight is already as far forward as can be.
                for (auto it = queue_.begin(); it != queue_.end(); ++it)
                    if (*it == u) {
                        queue_.erase(it);
                        add.push_back(u);
                        break;
                    }
            }
        }
        if (front) queue_.insert(queue_.begin(), add.begin(), add.end());
        else queue_.insert(queue_.end(), add.begin(), add.end());
    }
    cv_.notify_all();
    return have;
}

void Thumbs::run() {
    Http http;  // this thread's own: its connections stay alive
    std::unique_lock<std::mutex> lk(m_);
    while (!quit_) {
        if (queue_.empty()) {
            cv_.wait(lk);
            continue;
        }
        const std::string url = std::move(queue_.front());
        queue_.pop_front();
        lk.unlock();
        std::string error;
        const std::string file = fetch(http, url, error);
        const bool cancelled = cancel_.load();
        lk.lock();
        pending_.erase(url);
        if (cancelled) continue;
        lk.unlock();
        done_(url, file, error);
        lk.lock();
    }
}

std::string Thumbs::fetch(Http &http, const std::string &url, std::string &error) {
    std::string buf, ext;
    bool sniffed = false, own_abort = false;
    HttpRequest req;
    req.url = url;
    // WebP is what Reddit's preview host sends to clients that accept it; the phone decodes none,
    // so it is not asked for, and converted to PNG only when a host gives no choice.
    req.headers = {{"User-Agent", kBrowserUA}, {"Accept", "image/jpeg,image/png,image/gif;q=0.9,*/*;q=0.1"}};
    req.timeout_s = 15;
    req.cancel = &cancel_;
    req.on_data = [&](const uint8_t *p, size_t n) {
        buf.append(reinterpret_cast<const char *>(p), n);
        if (buf.size() > kMaxPictureBytes) return own_abort = true, false;
        if (!sniffed && buf.size() >= 12) {
            sniffed = true;
            ext = sniff_picture(buf);
            if (ext.empty() && is_webp(buf)) ext = ".webp";  // converted below
            if (ext.empty()) return own_abort = true, false;  // AVIF, HTML: not worth the rest
        }
        return true;
    };
    const HttpResponse r = http.send(req);
    if (cancel_) return "";
    if (r.status == 404 || r.status == 410 || r.status == 403) {
        error = "not_found";
    } else if (own_abort) {
        error = "unsupported";
    } else if (!r.error.empty() || r.status < 200 || r.status >= 300) {
        error = "network";
    } else {
        if (!sniffed) ext = sniff_picture(buf);  // under 12 bytes: no WebP
        if (ext.empty()) error = "unsupported";
    }
    if (!error.empty()) {
        log_warn("thumbs: " + url + ": " + error + (r.error.empty() ? " (status " + std::to_string(r.status) + ")" : " " + r.error));
        return "";
    }
    std::string tmp = cache_.part_path(url);
    FILE *f = std::fopen(tmp.c_str(), "wb");
    const bool ok = f && std::fwrite(buf.data(), 1, buf.size(), f) == buf.size();
    if (f && std::fclose(f) != 0) {
        std::remove(tmp.c_str());
        error = "network";
        return "";
    }
    if (ok && ext == ".webp") {  // on this fetch thread; the PNG is what the cache keeps
        const std::string png = cache_.part_path(url, "png");
        std::string why;
        const bool conv = webp_to_png(tmp, png, 2048, why);
        std::remove(tmp.c_str());
        if (!conv) {
            log_warn("thumbs: " + url + ": unsupported (webp: " + why + ")");
            error = "unsupported";
            return "";
        }
        tmp = png;
        ext = ".png";
    }
    std::string file = ok ? cache_.commit(url, ext, tmp) : "";
    if (file.empty()) {
        std::remove(tmp.c_str());
        error = "network";
    }
    return file;
}

}  // namespace phx

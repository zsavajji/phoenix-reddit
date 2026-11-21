#include "core/dispatcher.h"

#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <exception>
#include <thread>
#include <vector>

#include "util/log.h"

namespace phx {
namespace {
constexpr size_t kMaxLine = 1 << 20;
}

Dispatcher::Dispatcher(int in_fd, int out_fd, int workers)
    : in_fd_(in_fd), out_fd_(out_fd), nworkers_(workers < 1 ? 1 : workers) {
    if (::pipe(wake_) == 0)
        for (int fd : wake_) ::fcntl(fd, F_SETFD, FD_CLOEXEC);
}

Dispatcher::~Dispatcher() {
    for (int fd : wake_)
        if (fd >= 0) ::close(fd);
}

void Dispatcher::on(std::string cmd, Handler h) { handlers_[std::move(cmd)] = std::move(h); }

void Dispatcher::stop() {
    if (stopped_.exchange(true)) return;
    if (wake_[1] >= 0) {
        const char c = 1;
        ssize_t n;
        do n = ::write(wake_[1], &c, 1); while (n < 0 && errno == EINTR);
    }
    q_cv_.notify_all();
}

void Dispatcher::write_line(const std::string &line) {
    std::string out = line;
    out += '\n';
    std::lock_guard<std::mutex> lock(out_mutex_);
    size_t off = 0;
    while (off < out.size()) {
        const ssize_t n = ::write(out_fd_, out.data() + off, out.size() - off);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) {
            log_error(std::string("write failed, stopping: ") + std::strerror(errno));
            stop();
            return;
        }
        off += size_t(n);
    }
}

void Dispatcher::emit(std::string_view ev, std::string_view fields) {
    std::string s = "{\"ev\":" + json_quote(ev);
    if (!fields.empty()) s += "," + std::string(fields);
    write_line(s + "}");
}

void Dispatcher::reply(const std::string &id, bool has_id, const Reply &r) {
    std::string s = "{";
    if (has_id) s += "\"@\":" + json_quote(id) + ",";
    if (r.ok) {
        s += "\"ok\":true";
        if (!r.result.empty()) s += ",\"result\":" + r.result;
    } else {
        s += "\"ok\":false,\"error\":" + JsonOut().str("code", r.code).str("message", r.message).object();
    }
    write_line(s + "}");
}

void Dispatcher::handle_line(std::string_view line) {
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    if (line.find_first_not_of(" \t") == std::string_view::npos) return;
    Job job;
    std::string err;
    if (!JsonDoc::parse(line, job.doc, err) || !job.doc.root().is_object()) {
        reply("", false, Reply::error("bad_request", "invalid JSON: " + err));
        return;
    }
    const Json root = job.doc.root();
    if (root["@"].is_string()) {
        job.has_id = true;
        job.id = root["@"].string();
    }
    if (!root["cmd"].is_string() || root["cmd"].str().empty()) {
        reply(job.id, job.has_id, Reply::error("bad_request", "no cmd"));
        return;
    }
    job.cmd = root["cmd"].string();
    {
        std::lock_guard<std::mutex> lock(q_mutex_);
        queue_.push_back(std::move(job));
    }
    q_cv_.notify_one();
}

void Dispatcher::worker() {
    Http http;
    for (;;) {
        Job job;
        {
            std::unique_lock<std::mutex> lock(q_mutex_);
            q_cv_.wait(lock, [&] { return stopped_ || eof_ || !queue_.empty(); });
            if (stopped_ || queue_.empty()) return;  // stop discards the queue; EOF drains it
            job = std::move(queue_.front());
            queue_.pop_front();
        }
        Reply r;
        const auto it = handlers_.find(job.cmd);
        if (it == handlers_.end()) {
            r = Reply::error("unknown", "no such command: " + job.cmd);
        } else {
            try {
                r = it->second(job.doc.root(), http);
            } catch (const std::exception &e) {
                r = Reply::error("internal", e.what());
            } catch (...) {
                r = Reply::error("internal", "unknown exception");
            }
        }
        if (job.has_id) reply(job.id, true, r);
    }
}

void Dispatcher::run() {
    std::vector<std::thread> pool;
    for (int i = 0; i < nworkers_; i++) pool.emplace_back([this] { worker(); });

    std::string buf;
    bool skipping = false;  // inside an over-long line: drop bytes up to the next newline
    char chunk[16384];
    while (!stopped_) {
        pollfd fds[2] = {{in_fd_, POLLIN, 0}, {wake_[0], POLLIN, 0}};
        if (::poll(fds, 2, -1) < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (stopped_) break;
        if (!(fds[0].revents & (POLLIN | POLLHUP | POLLERR))) continue;
        const ssize_t n = ::read(in_fd_, chunk, sizeof chunk);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) {  // EOF (a last line without newline still counts)
            if (!skipping && !buf.empty()) handle_line(buf);
            break;
        }
        for (ssize_t i = 0; i < n;) {
            const char *nl = static_cast<const char *>(std::memchr(chunk + i, '\n', size_t(n - i)));
            const size_t len = nl ? size_t(nl - (chunk + i)) : size_t(n - i);
            if (!skipping) {
                if (buf.size() + len > kMaxLine) {
                    reply("", false, Reply::error("bad_request", "line over 1 MiB"));
                    buf.clear();
                    skipping = true;
                } else {
                    buf.append(chunk + i, len);
                }
            }
            if (!nl) break;
            if (!skipping) handle_line(buf);
            buf.clear();
            skipping = false;
            i += ptrdiff_t(len) + 1;
        }
    }
    {
        std::lock_guard<std::mutex> lock(q_mutex_);
        eof_ = true;
    }
    q_cv_.notify_all();
    for (auto &t : pool) t.join();
}

}  // namespace phx

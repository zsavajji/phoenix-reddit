// A loopback HTTP server for the Reddit tests: one thread per connection, Connection: close.
// Unlike the media tests' server it reads the body and records every request whole.
#pragma once
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace reddit_test {

struct Req {
    std::string method, target, path, query, head, body;  // target = path?query
    std::string header(const std::string &name) const {   // case-insensitive name, "" if absent
        std::string h = head, n = name + ":";
        for (char &c : h) c = char(std::tolower((unsigned char)c));
        for (char &c : n) c = char(std::tolower((unsigned char)c));
        const size_t p = h.find("\r\n" + n);
        if (p == std::string::npos) return "";
        size_t s = p + 2 + n.size();
        while (s < head.size() && head[s] == ' ') s++;
        return head.substr(s, head.find("\r\n", s) - s);
    }
};

struct Resp {
    int status = 200;
    std::string body;
    std::string headers;  // "Name: value\r\n" lines
};

class Server {
public:
    using Handler = std::function<Resp(const Req &)>;
    explicit Server(Handler h) : handler_(std::move(h)) {
        ::signal(SIGPIPE, SIG_IGN);
        fd_ = ::socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        ::bind(fd_, reinterpret_cast<sockaddr *>(&a), sizeof a);
        ::listen(fd_, 64);
        socklen_t n = sizeof a;
        ::getsockname(fd_, reinterpret_cast<sockaddr *>(&a), &n);
        port = ntohs(a.sin_port);
        acceptor_ = std::thread([this] {
            while (!stop_) {
                pollfd p{fd_, POLLIN, 0};
                if (::poll(&p, 1, 20) <= 0) continue;
                const int c = ::accept(fd_, nullptr, nullptr);
                if (c < 0) continue;
                std::lock_guard<std::mutex> lk(m_);
                conns_.emplace_back([this, c] { serve(c); });
            }
        });
    }
    ~Server() {
        stop_ = true;
        acceptor_.join();
        for (std::thread &t : conns_) t.join();
        ::close(fd_);
    }
    std::string url() const { return "http://127.0.0.1:" + std::to_string(port); }
    void set(Handler h) {
        std::lock_guard<std::mutex> lk(m_);
        handler_ = std::move(h);
    }
    std::vector<Req> requests() {
        std::lock_guard<std::mutex> lk(m_);
        return log_;
    }
    Req last() {
        std::lock_guard<std::mutex> lk(m_);
        return log_.empty() ? Req{} : log_.back();
    }
    size_t count(const std::string &path) {  // requests to exactly this path
        std::lock_guard<std::mutex> lk(m_);
        size_t n = 0;
        for (const Req &r : log_) n += r.path == path;
        return n;
    }
    void clear() {
        std::lock_guard<std::mutex> lk(m_);
        log_.clear();
    }
    int port = 0;

private:
    void serve(int c) {
        Req r;
        std::string buf;
        char chunk[8192];
        size_t end;
        while ((end = buf.find("\r\n\r\n")) == std::string::npos) {
            const ssize_t n = ::recv(c, chunk, sizeof chunk, 0);
            if (n <= 0) return (void)::close(c);
            buf.append(chunk, size_t(n));
        }
        r.head = buf.substr(0, end + 2);
        r.body = buf.substr(end + 4);
        const std::string line = r.head.substr(0, r.head.find("\r\n"));
        const size_t s1 = line.find(' '), s2 = line.find(' ', s1 + 1);
        r.method = line.substr(0, s1);
        r.target = line.substr(s1 + 1, s2 - s1 - 1);
        const size_t q = r.target.find('?');
        r.path = r.target.substr(0, q);
        r.query = q == std::string::npos ? "" : r.target.substr(q + 1);
        const size_t want = size_t(std::atol(r.header("Content-Length").c_str()));
        while (r.body.size() < want) {
            const ssize_t n = ::recv(c, chunk, sizeof chunk, 0);
            if (n <= 0) break;
            r.body.append(chunk, size_t(n));
        }
        Handler h;
        {
            std::lock_guard<std::mutex> lk(m_);
            log_.push_back(r);
            h = handler_;
        }
        const Resp out = h(r);
        const std::string text = "HTTP/1.1 " + std::to_string(out.status) + " X\r\nConnection: close\r\nContent-Type: application/json\r\n" +
                                 out.headers + "Content-Length: " + std::to_string(out.body.size()) + "\r\n\r\n" + out.body;
        for (size_t off = 0; off < text.size();) {
            const ssize_t n = ::send(c, text.data() + off, text.size() - off, 0);
            if (n <= 0) break;
            off += size_t(n);
        }
        ::close(c);
    }
    Handler handler_;
    int fd_ = -1;
    std::atomic<bool> stop_{false};
    std::thread acceptor_;
    std::mutex m_;
    std::vector<std::thread> conns_;
    std::vector<Req> log_;
};

inline bool wait_for(const std::function<bool()> &pred, int ms = 5000) {
    for (int i = 0; i < ms / 5; i++) {
        if (pred()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return pred();
}

}  // namespace reddit_test

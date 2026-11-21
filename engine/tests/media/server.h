// A tiny HTTP server on loopback for the media tests: one thread per connection, Connection: close.
#pragma once
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <signal.h>

#include <atomic>
#include <chrono>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace media_test {

struct Req {
    int fd = -1;
    std::string method, path;  // path with the query
    std::string raw;           // the whole request head
    std::string header(const std::string &name) const {  // case-sensitive on `name`, "" if absent
        const size_t p = raw.find("\r\n" + name + ": ");
        if (p == std::string::npos) return "";
        const size_t s = p + 4 + name.size(), e = raw.find("\r\n", s);
        return raw.substr(s, e - s);
    }
};

inline void send_all(int fd, const std::string &s) {
    for (size_t off = 0; off < s.size();) {
        const ssize_t n = ::send(fd, s.data() + off, s.size() - off, 0);
        if (n <= 0) return;
        off += size_t(n);
    }
}

// A whole answer. HEAD gets the headers (with the real Content-Length) and no body.
inline void reply(const Req &r, int status, const std::string &body, const std::string &extra = "") {
    std::string head = "HTTP/1.1 " + std::to_string(status) + " X\r\nConnection: close\r\n" + extra +
                       "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n";
    send_all(r.fd, r.method == "HEAD" ? head : head + body);
}

class Server {
public:
    using Handler = std::function<void(Server &, const Req &)>;
    explicit Server(Handler h) : handler_(std::move(h)) {
        ::signal(SIGPIPE, SIG_IGN);
        fd_ = ::socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        ::bind(fd_, reinterpret_cast<sockaddr *>(&a), sizeof a);
        ::listen(fd_, 16);
        socklen_t n = sizeof a;
        ::getsockname(fd_, reinterpret_cast<sockaddr *>(&a), &n);
        port = ntohs(a.sin_port);
        acceptor_ = std::thread([this] {
            while (!stop) {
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
        stop = true;
        acceptor_.join();
        for (std::thread &t : conns_) t.join();
        ::close(fd_);
    }
    std::string url(const std::string &path = "") const { return "http://127.0.0.1:" + std::to_string(port) + path; }
    int port = 0;
    std::atomic<bool> stop{false};
    std::atomic<int> hits{0};
    std::mutex log_m;
    std::vector<std::string> log;  // "METHOD path" of every request, in order

private:
    void serve(int c) {
        Req r;
        r.fd = c;
        char buf[4096];
        while (r.raw.find("\r\n\r\n") == std::string::npos) {
            const ssize_t n = ::recv(c, buf, sizeof buf, 0);
            if (n <= 0) {
                ::close(c);
                return;
            }
            r.raw.append(buf, size_t(n));
        }
        const std::string line = r.raw.substr(0, r.raw.find("\r\n"));
        const size_t s1 = line.find(' '), s2 = line.find(' ', s1 + 1);
        r.method = line.substr(0, s1);
        r.path = line.substr(s1 + 1, s2 - s1 - 1);
        {
            std::lock_guard<std::mutex> lk(log_m);
            log.push_back(r.method + " " + r.path);
        }
        if (r.method != "HEAD") hits++;
        handler_(*this, r);
        ::close(c);
    }
    Handler handler_;
    int fd_ = -1;
    std::thread acceptor_;
    std::mutex m_;
    std::vector<std::thread> conns_;
};

// Waits until pred() holds, at most `ms`.
inline bool wait_for(const std::function<bool()> &pred, int ms = 5000) {
    for (int i = 0; i < ms / 5; i++) {
        if (pred()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return pred();
}

}  // namespace media_test

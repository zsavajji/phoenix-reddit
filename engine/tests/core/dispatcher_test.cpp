// Drives a Dispatcher through two pipes: what a client would write and read.
#include <signal.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

#include "check.h"
#include "core/dispatcher.h"

using namespace phx;
using namespace std::chrono_literals;

namespace {
struct Rig {
    int to_engine[2], from_engine[2];
    Dispatcher d;
    std::thread runner;
    std::string pending;
    Rig() : d((pipe(to_engine), pipe(from_engine), to_engine[0]), from_engine[1], 4) {}
    void start() { runner = std::thread([this] { d.run(); }); }
    void send(const std::string &s) { CHECK(::write(to_engine[1], s.data(), s.size()) == ssize_t(s.size())); }
    void eof() { ::close(to_engine[1]); }
    std::string line() {  // one reply line, "" at EOF
        for (;;) {
            if (auto p = pending.find('\n'); p != std::string::npos) {
                std::string l = pending.substr(0, p);
                pending.erase(0, p + 1);
                return l;
            }
            char b[4096];
            const ssize_t n = ::read(from_engine[0], b, sizeof b);
            if (n <= 0) return "";
            pending.append(b, size_t(n));
        }
    }
    void finish() {  // EOF, join, and the output pipe reads EOF too
        eof();
        runner.join();
        ::close(from_engine[1]);
    }
};
}  // namespace

int main() {
    ::signal(SIGPIPE, SIG_IGN);
    {
        Rig r;
        r.d.on("echo", [](Json q, Http &) {
            Reply x;
            x.result = JsonOut().str("v", q["v"].str()).object();
            return x;
        });
        r.d.on("nores", [](Json, Http &) { return Reply(); });
        r.d.on("fail", [](Json, Http &) { return Reply::error("nope", "it failed"); });
        r.d.on("boom", [](Json, Http &) -> Reply { throw std::runtime_error("kaput"); });
        r.d.on("noid_probe", [](Json, Http &) { return Reply(); });
        std::mutex m;
        std::condition_variable cv;
        bool fast_done = false, overtaken = false;
        r.d.on("slow", [&](Json, Http &) {
            std::unique_lock<std::mutex> l(m);
            overtaken = cv.wait_for(l, 5s, [&] { return fast_done; });  // "fast" ran while this one waited
            return Reply();
        });
        r.d.on("fast", [&](Json, Http &) {
            { std::lock_guard<std::mutex> l(m); fast_done = true; }
            cv.notify_all();
            return Reply();
        });
        r.start();

        r.send("{\"@\":\"1\",\"cmd\":\"echo\",\"v\":\"h\\\"i\"}\n");
        CHECK_EQ(r.line(), std::string("{\"@\":\"1\",\"ok\":true,\"result\":{\"v\":\"h\\\"i\"}}"));
        r.send("{\"@\":\"2\",\"cmd\":\"nores\"}\n");
        CHECK_EQ(r.line(), std::string("{\"@\":\"2\",\"ok\":true}"));
        r.send("{\"@\":\"3\",\"cmd\":\"fail\"}\n");
        CHECK_EQ(r.line(), std::string("{\"@\":\"3\",\"ok\":false,\"error\":{\"code\":\"nope\",\"message\":\"it failed\"}}"));
        r.send("{\"@\":\"4\",\"cmd\":\"nothing\"}\n");
        CHECK(r.line().find("\"code\":\"unknown\"") != std::string::npos);
        r.send("not json\n");
        std::string l = r.line();
        CHECK(l.find("\"code\":\"bad_request\"") != std::string::npos);
        CHECK(l.find("\"ok\":false") != std::string::npos);
        r.send("{\"@\":\"5\"}\n");
        CHECK_EQ(r.line().substr(0, 15), std::string("{\"@\":\"5\",\"ok\":f"));
        r.send("{\"@\":\"6\",\"cmd\":\"boom\"}\n");
        CHECK_EQ(r.line(), std::string("{\"@\":\"6\",\"ok\":false,\"error\":{\"code\":\"internal\",\"message\":\"kaput\"}}"));

        // A request without "@" runs and gets no reply: the next line is the next request's.
        r.send("{\"cmd\":\"noid_probe\"}\n{\"@\":\"7\",\"cmd\":\"nores\"}\n");
        CHECK_EQ(r.line(), std::string("{\"@\":\"7\",\"ok\":true}"));

        // Over-long line (2 MiB, in one write from a thread so the pipe can drain), then a good one.
        std::thread w([&] {
            std::string big = "{\"@\":\"x\",\"cmd\":\"echo\",\"v\":\"" + std::string(2 << 20, 'a') + "\"}\n";
            r.send(big);
            r.send("{\"@\":\"8\",\"cmd\":\"nores\"}\n");
        });
        l = r.line();
        CHECK(l.find("\"code\":\"bad_request\"") != std::string::npos);
        CHECK_EQ(r.line(), std::string("{\"@\":\"8\",\"ok\":true}"));
        w.join();

        // Out of order: slow was sent first and does not hold fast back. Which of the two replies
        // is written first is a race between their workers once fast has run, so either order.
        r.send("{\"@\":\"slow\",\"cmd\":\"slow\"}\n{\"@\":\"fast\",\"cmd\":\"fast\"}\n");
        {
            const std::string a = r.line(), b = r.line();
            const std::string fast = "{\"@\":\"fast\",\"ok\":true}", slow = "{\"@\":\"slow\",\"ok\":true}";
            CHECK((a == fast && b == slow) || (a == slow && b == fast));
            std::lock_guard<std::mutex> l(m);
            CHECK(overtaken);
        }

        // emit from another thread while requests run: every line stays whole.
        std::thread em([&] { for (int i = 0; i < 50; i++) r.d.emit("tick", "\"i\":" + std::to_string(i)); });
        for (int i = 0; i < 50; i++) r.send("{\"@\":\"e" + std::to_string(i) + "\",\"cmd\":\"nores\"}\n");
        int ticks = 0, oks = 0;
        for (int i = 0; i < 100; i++) {
            l = r.line();
            if (l.rfind("{\"ev\":\"tick\",\"i\":", 0) == 0 && l.back() == '}') ticks++;
            else if (l.rfind("{\"@\":\"e", 0) == 0 && l.find("\"ok\":true}") != std::string::npos) oks++;
        }
        em.join();
        CHECK_EQ(ticks, 50);
        CHECK_EQ(oks, 50);

        r.finish();  // EOF ends run()
        CHECK_EQ(r.line(), std::string());
    }
    {  // stop() from inside a handler ends run(); the handler's own reply still goes out
        Rig r;
        r.d.on("quit", [&](Json, Http &) { r.d.stop(); return Reply(); });
        r.start();
        r.send("{\"@\":\"q\",\"cmd\":\"quit\"}\n");
        CHECK_EQ(r.line(), std::string("{\"@\":\"q\",\"ok\":true}"));
        r.runner.join();  // returns without EOF on the input
        ::close(r.to_engine[1]);
    }
    {  // stop() from outside wakes an idle reader
        Rig r;
        r.start();
        std::this_thread::sleep_for(50ms);
        r.d.stop();
        r.runner.join();
        ::close(r.to_engine[1]);
    }
    {  // a failed write (reader gone) stops the dispatcher
        Rig r;
        r.d.on("nores", [](Json, Http &) { return Reply(); });
        r.start();
        ::close(r.from_engine[0]);
        r.send("{\"@\":\"1\",\"cmd\":\"nores\"}\n");
        r.runner.join();
        ::close(r.to_engine[1]);
    }
    return check_done();
}

// The real Dispatcher with the Reddit commands, over pipes. Includes the .cpp files it needs
// (dispatcher, reddit_commands and the setup page's server) so that the test needs no core library.
#pragma once
#include <fcntl.h>
#include <unistd.h>

#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../../src/core/dispatcher.cpp"
#include "../../src/core/reddit_commands.cpp"
#include "../../src/setup/server.cpp"
#include "server.h"

namespace reddit_test {

class Engine {
public:
    explicit Engine(const std::string &data) {
        int in[2], out[2];
        if (::pipe(in) || ::pipe(out)) std::abort();
        in_w_ = in[1];
        out_r_ = out[0];
        d_ = std::make_unique<phx::Dispatcher>(in[0], out[1]);
        owner_ = phx::register_reddit_commands(*d_, data);
        run_ = std::thread([this, out1 = out[1]] {
            d_->run();
            owner_.reset();  // like main(): after run() returns
            ::close(out1);
        });
        reader_ = std::thread([this] {
            std::string buf;
            char c[65536];
            for (;;) {
                const ssize_t n = ::read(out_r_, c, sizeof c);
                if (n <= 0) break;
                buf.append(c, size_t(n));
                size_t nl;
                while ((nl = buf.find('\n')) != std::string::npos) {
                    std::lock_guard<std::mutex> lk(m_);
                    lines_.push_back(buf.substr(0, nl));
                    buf.erase(0, nl + 1);
                }
            }
        });
    }
    ~Engine() {
        ::close(in_w_);
        run_.join();
        reader_.join();
    }
    void send(const std::string &line) {
        const std::string s = line + "\n";
        if (::write(in_w_, s.data(), s.size()) < 0) std::abort();
    }
    std::string wait_line(const std::vector<std::string> &needles, size_t from = 0, int ms = 20000) {
        std::string found;
        wait_for([&] {
            std::lock_guard<std::mutex> lk(m_);
            for (size_t i = from; i < lines_.size(); i++) {
                bool all = true;
                for (const std::string &n : needles) all = all && lines_[i].find(n) != std::string::npos;
                if (all) {
                    found = lines_[i];
                    return true;
                }
            }
            return false;
        }, ms);
        return found;
    }
    // Sends {"@":"<n>","cmd":<cmd>,<fields>} and waits for its reply.
    std::string ask(const std::string &cmd, const std::string &fields = "", int ms = 20000) {
        const std::string id = std::to_string(++next_);
        send("{\"@\":\"" + id + "\",\"cmd\":\"" + cmd + "\"" + (fields.empty() ? "" : "," + fields) + "}");
        return wait_line({"{\"@\":\"" + id + "\","}, 0, ms);
    }
    size_t mark() {
        std::lock_guard<std::mutex> lk(m_);
        return lines_.size();
    }

private:
    int in_w_ = -1, out_r_ = -1;
    int next_ = 0;
    std::unique_ptr<phx::Dispatcher> d_;
    std::shared_ptr<void> owner_;
    std::thread run_, reader_;
    std::mutex m_;
    std::vector<std::string> lines_;
};

}  // namespace reddit_test

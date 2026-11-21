// The NDJSON loop: one request per line on in_fd, one reply or event per line on out_fd.
// Framing: see the brief / docs; ids ("@") are strings. Nothing else may write to out_fd.
#pragma once
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <string_view>

#include "net/http.h"
#include "util/json.h"

namespace phx {

struct Reply {
    bool ok = true;
    std::string result;  // a JSON object's text, or ""
    std::string code, message;
    static Reply error(std::string code, std::string message) {
        Reply r;
        r.ok = false;
        r.code = std::move(code);
        r.message = std::move(message);
        return r;
    }
};

class Dispatcher {
public:
    using Handler = std::function<Reply(Json request, Http &http)>;  // Json valid during the call
    Dispatcher(int in_fd, int out_fd, int workers = 4);
    ~Dispatcher();
    void on(std::string cmd, Handler h);                      // register before run()
    void emit(std::string_view ev, std::string_view fields);  // {"ev":"<ev>",<fields>}; any thread
    // Reads lines until EOF on in_fd or stop(); on EOF queued requests still run, on stop() only
    // the running ones finish. Then joins the workers.
    void run();
    void stop();  // any thread, also from inside a handler

private:
    struct Job {
        JsonDoc doc;
        std::string id, cmd;
        bool has_id = false;
    };
    void worker();
    void handle_line(std::string_view line);
    void write_line(const std::string &line);
    void reply(const std::string &id, bool has_id, const Reply &r);

    int in_fd_, out_fd_, nworkers_;
    int wake_[2] = {-1, -1};  // self-pipe: stop() wakes the reader's poll
    std::map<std::string, Handler> handlers_;
    std::mutex out_mutex_;
    std::mutex q_mutex_;
    std::condition_variable q_cv_;
    std::deque<Job> queue_;
    bool eof_ = false;  // guarded by q_mutex_
    std::atomic<bool> stopped_{false};
};

}  // namespace phx

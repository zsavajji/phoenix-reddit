// The sign-in page's HTTP server: a tiny HTTP/1.1 server on plain POSIX sockets. It knows nothing
// about Reddit; everything goes through the hooks. One connection at a time, on the accept thread
// (a hook may block for seconds: it calls Reddit). See docs/protocol.md, "The setup page".
#pragma once
#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

namespace phx::setup {

struct Hooks {
    std::function<std::string()> client_id;                                  // the API key now, or ""
    std::function<std::string(const std::string &id)> set_client_id;         // "" on success, else a message to show
    std::function<std::string()> authorize_url;                              // Reddit's authorize url, "" when there is no key
    std::function<std::string(const std::string &state, const std::string &code)> finish;  // "" on success, else a message
    std::function<std::string()> signed_in_as;                               // the account's name, or ""
};

class Server {
public:
    explicit Server(Hooks hooks);
    ~Server();  // stop()
    Server(const Server &) = delete;
    Server &operator=(const Server &) = delete;

    bool start(int port, std::string &err);  // binds 0.0.0.0:port (SO_REUSEADDR), starts the accept thread
    void stop();                             // closes the listener and any connection, joins; idempotent. Waits for a hook that is running.
    bool running() const { return running_; }
    int port() const { return port_; }       // the bound port (start(0, …) picks one)

private:
    void loop();
    void serve(int fd);

    Hooks hooks_;
    std::atomic<bool> running_{false}, stop_{false};
    std::atomic<int> port_{0};
    int listen_fd_ = -1;
    std::mutex m_;  // guards conn_fd_
    int conn_fd_ = -1;
    std::thread thread_;
};

// The first IPv4 address of an interface that is up and not loopback ("192.168.1.20"), or "".
std::string lan_address();

}  // namespace phx::setup

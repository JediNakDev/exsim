#ifndef EXSIM_SERVER_ADMIN_ADMIN_SOCKET_HPP
#define EXSIM_SERVER_ADMIN_ADMIN_SOCKET_HPP

// Runtime admin commands (core_admin.hpp) over a Unix domain socket, opened
// when the config's [exchange] section sets `admin_socket = PATH`:
//
//   echo 'phase AAPL halted' | nc -U PATH
//
// One command per connection: the client sends one line, gets the reply lines
// (the last is "OK" or "ERR <message>"), and the exchange closes the
// connection. End of input ends the reply; a body line may start with any
// symbol, including "ERR".
// The socket file is mode 0600, so only its owner can connect. That is the
// only access control, which is why there is no TCP admin port.
//
// Everything runs on the reactor thread through ServerRuntime's one watched
// fd: the listener until a client connects, then that client until its line
// is complete. Other clients wait in the listen backlog. Reads never block
// the loop; the reply is a short blocking write.

#include "net/socket.hpp"
#include "server/runtime/server_runtime.hpp"

#include <string>

namespace exsim::server {

class AdminSocket {
public:
    AdminSocket() = default;
    AdminSocket(const AdminSocket&) = delete;
    AdminSocket& operator=(const AdminSocket&) = delete;
    // Removes the socket file open() created. It does not touch the runtime:
    // declare the AdminSocket before the runtime, so the runtime and its
    // poller are gone first.
    ~AdminSocket();

    // Creates the socket file; an existing path is refused and left alone.
    // Call it before runtime.start(), so a taken path fails before a
    // listener opens, the journal is truncated or a feed packet goes out.
    // Returns "" or an error message.
    [[nodiscard]] std::string open(std::string path);
    // After runtime.start(): answers commands from now on. Returns "" or an error message.
    [[nodiscard]] std::string start(ServerRuntime& runtime);

private:
    static void on_readable(void* context) noexcept;
    void read_command() noexcept;
    void reply_and_close(std::string_view reply) noexcept;
    void watch(int fd) noexcept;

    ServerRuntime* runtime_ = nullptr;
    std::string path_;
    net::Socket listener_;
    net::Socket client_;
    std::string command_;
};

}  // namespace exsim::server

#endif

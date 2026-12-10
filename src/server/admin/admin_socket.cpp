#include "server/admin/admin_socket.hpp"

#include "server/admin/core_admin.hpp"

#include <poll.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <string_view>
#include <utility>

namespace exsim::server {

AdminSocket::~AdminSocket() {
    if (listener_.is_open()) ::unlink(path_.c_str());
}

std::string AdminSocket::open(std::string path) {
    if (const net::ErrorCode error = net::open_unix_listener(path, 8, listener_); error != 0) {
        return "admin socket " + path + ": " + std::strerror(error) +
               (error == EADDRINUSE ? " (remove the file if no exchange is using it)" : "");
    }
    path_ = std::move(path);
    return {};
}

std::string AdminSocket::start(ServerRuntime& runtime) {
    runtime_ = &runtime;
    if (const net::ErrorCode error = runtime.watch_readable_fd(listener_.fd(), on_readable, this); error != 0)
        return "admin socket " + path_ + ": " + std::strerror(error);
    return {};
}

void AdminSocket::on_readable(void* context) noexcept {
    auto& self = *static_cast<AdminSocket*>(context);
    if (self.client_.is_open()) {
        self.read_command();
        return;
    }
    net::Ipv4Endpoint unused;
    // EAGAIN, or a client that already left: wait for the next one.
    if (net::accept_connection(self.listener_.fd(), self.client_, unused) != 0) return;
    self.watch(self.client_.fd());
}

// One recv per readable event, like every other socket on the level-triggered poller.
void AdminSocket::read_command() noexcept {
    char buffer[512];
    const ssize_t count = net::receive_some(client_.fd(), buffer, sizeof buffer);
    if (count < 0 && net::is_would_block(errno)) return;
    if (count < 0 || (count == 0 && command_.empty())) {  // an error, or the client left without a command
        reply_and_close({});
        return;
    }
    command_.append(buffer, static_cast<std::size_t>(count));
    const std::size_t newline = command_.find('\n');
    // End of input also ends the line, for a client that sends no newline.
    const std::size_t length = newline == std::string::npos ? command_.size() : newline;
    if (newline == std::string::npos && count > 0) return;  // the rest of the line is still coming
    command_.resize(length);
    if (command_.ends_with('\r')) command_.pop_back();
    std::string reply;
    try {
        CoreAdmin(runtime_->core()).execute_line(command_, reply);
    } catch (...) {
        reply_and_close("ERR internal error\n");
        return;
    }
    reply_and_close(reply);
}

// A reply is a few KB to a local client, so a blocking wait is simpler than a write queue.
void AdminSocket::reply_and_close(std::string_view reply) noexcept {
    while (!reply.empty()) {
        const ssize_t sent = net::send_some(client_.fd(), reply.data(), reply.size());
        if (sent > 0) {
            reply.remove_prefix(static_cast<std::size_t>(sent));
            continue;
        }
        if (sent < 0 && !net::is_would_block(errno)) break;
        pollfd event{client_.fd(), POLLOUT, 0};
        (void)::poll(&event, 1, -1);
    }
    // Linux resets the peer when a socket closes with unread input, and the
    // client would lose the reply. Discard what it sent past its line (bounded:
    // this is the reactor thread), so it reads the reply to end of input.
    char unread[4096];
    for (int attempt = 0; attempt < 16 && net::receive_some(client_.fd(), unread, sizeof unread) > 0; ++attempt) {}
    watch(listener_.fd());  // replaces the client's registration before its fd closes
    client_.close();
    command_.clear();
}

void AdminSocket::watch(int fd) noexcept {
    if (const net::ErrorCode error = runtime_->watch_readable_fd(fd, on_readable, this); error != 0) {
        // Nothing is watched now: admin commands stop, trading goes on.
        std::fprintf(stderr, "admin socket %s stopped: %s\n", path_.c_str(), std::strerror(error));
    }
}

}  // namespace exsim::server
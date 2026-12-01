#pragma once

#include <connection.hpp>
#include <cstddef>
#include <cstdint>
#include <fcntl.h>
#include <logging.hpp>
#include <netinet/in.h>
#include <protocol.hpp>
#include <sys/poll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#include <vector>

static inline void fd_set_nb(int fd) {
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
}

static inline Conn* handle_accept(int fd) {
    sockaddr_in client_addr{};
    socklen_t addrlen = sizeof(client_addr);
    int connfd =
        accept(fd, reinterpret_cast<sockaddr*>(&client_addr), &addrlen);

    if (connfd < 0) {
        return nullptr;
    }

    // set new connection to non block
    fd_set_nb(connfd);

    Conn* conn = new Conn{};
    conn->fd = connfd;
    conn->want_read =
        true; // we want the application server to read the request
    return conn;
}

static inline void prepare_poll(const std::vector<Conn*>& fd2conn,
                                std::vector<pollfd>& poll_args) {
    for (Conn* conn : fd2conn) {
        if (!conn) {
            continue;
        }

        pollfd conn_pfd = {conn->fd, POLLERR, 0};

        if (conn->want_read) {
            conn_pfd.events |= POLLIN;
        }
        if (conn->want_write) {
            conn_pfd.events |= POLLOUT;
        }

        poll_args.push_back(conn_pfd);
    }
}

static inline void handle_listen(std::vector<Conn*>& fd2conn,
                                 std::vector<pollfd>& poll_args) {
    // accept treated as readiness notification for POLLIN
    if (poll_args[0].revents & POLLIN) {
        if (Conn* conn = handle_accept(poll_args[0].fd)) {
            if (fd2conn.size() <= static_cast<std::size_t>(conn->fd)) {
                fd2conn.resize(conn->fd + 1);
            }
            // key directly to the fd's index
            fd2conn[conn->fd] = conn;
        }
    }
}

static inline void handle_connections(std::vector<Conn*>& fd2conn,
                                      std::vector<pollfd>& poll_args) {
    for (std::size_t i = 1; i < poll_args.size(); i++) {
        std::uint32_t ready = poll_args[i].revents;
        Conn* conn = fd2conn[poll_args[i].fd];
        if (ready & POLLIN) {
            // handle the read
            assert(conn->want_read);
            handle_read(conn);
        }
        if (ready & POLLOUT) {
            // handle the write;
            assert(conn->want_write);
            handle_write(conn);
        }

        if ((ready & (POLLERR | POLLHUP | POLLNVAL)) || conn->want_close) {
            close(conn->fd);
            fd2conn[conn->fd] = nullptr;
            delete conn;
        }
    }
}

inline void loop(int fd) {
    std::vector<Conn*> fd2conn;    // fd -> conn
    std::vector<pollfd> poll_args; // event loop

    while (true) {
        poll_args.clear();

        pollfd pfd{fd, POLLIN, 0}; // our actual server fd thats listening
        poll_args.push_back(pfd);

        // rest are the connection sockets
        prepare_poll(fd2conn, poll_args);
        // now call poll() since all poll_args are filled
        int rv =
            poll(poll_args.data(), static_cast<nfds_t>(poll_args.size()), -1);

        if (rv < 0 && errno == EINTR) {
            continue; // not error
        }
        if (rv < 0) {
            die("poll");
        }

        handle_listen(fd2conn, poll_args);
        handle_connections(fd2conn, poll_args);
    }
}
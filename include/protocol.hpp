#pragma once

#include <algorithm>
#include <array>
#include <cassert>
#include <cerrno>
#include <cstring>
#include <string_view>
#include <connection.hpp>
#include <cstdint>
#include <logging.hpp>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#include <vector>

inline constexpr std::size_t K_MAX_MSG = 32u << 20;

inline std::int32_t read_full(int fd, std::uint8_t* buf, std::size_t n) {
    while (n > 0) {
        ssize_t rv = read(fd, buf, n);
        if (rv <= 0) {
            return -1; // error or unexpected EOF
        }
        assert(static_cast<std::size_t>(rv) <= n);
        n -= static_cast<size_t>(rv);
        buf += rv;
    }

    return 0;
}

inline int32_t write_all(int fd, const std::uint8_t* buf, std::size_t n) {
    while (n > 0) {
        ssize_t rv = write(fd, buf, n);
        if (rv <= 0) {
            return -1;
        }

        assert(static_cast<std::size_t>(rv) <= n);
        n -= static_cast<std::size_t>(rv);
        buf += rv;
    }

    return 0;
}

static inline void buf_append(std::vector<std::uint8_t>& buf,
                              const std::uint8_t* data, std::size_t len) {
    buf.insert(buf.end(), data, data + len);
}

static inline void buf_consume(std::vector<std::uint8_t>& buf, std::size_t n) {
    buf.erase(buf.begin(), buf.begin() + n);
}

inline bool try_one_request(Conn* conn) {
    // Try to parse the accumulated buffer
    if (conn->incoming.size() < 4) {
        return false; // still need to read because we dont even have the 4
                      // bytes needed to parse length
    }

    std::uint32_t len = 0;
    std::memcpy(&len, conn->incoming.data(), 4);
    if (len > K_MAX_MSG) { // proto err
        conn->want_close = true;
        return false;
    }

    // parse the message body
    if (4 + len > conn->incoming.size()) {
        return false; // still want to read but we dont have the whole
                      // string yet
    }

    const std::uint8_t* request = conn->incoming.data() + 4;

    std::cout << "client says: len:" << len << " data:"
              << std::string_view(reinterpret_cast<const char*>(request),
                                  std::min<std::size_t>(len, 100))
              << '\n';

    buf_append(conn->outgoing, reinterpret_cast<const std::uint8_t*>(&len), 4);
    buf_append(conn->outgoing, request, len);

    buf_consume(conn->incoming, 4 + len);
    return true;
}

inline void handle_write(Conn* conn) {
    assert(conn->outgoing.size() > 0);
    ssize_t rv = write(conn->fd, &conn->outgoing[0], conn->outgoing.size());
    if (rv < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
        return; // not ready
    }

    if (rv < 0) {
        msg("write() error");
        conn->want_close = true;
        return;
    }

    // remove written data from outgoing
    buf_consume(conn->outgoing, static_cast<std::size_t>(rv));

    // update readiness
    if (conn->outgoing.size() == 0) { // we wrote all the data
        conn->want_read = true;
        conn->want_write = false;
    }
}

inline void handle_read(Conn* conn) {
    // Do non blocking read
    std::array<std::uint8_t, 64 * 1024> buf{};
    ssize_t rv = read(conn->fd, buf.data(),
                      buf.size()); // try to read as much as possible
    if (rv < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
        return;
    }
    if (rv < 0) {
        msg("read() error");
        conn->want_close = true;
        return;
    }

    if (rv == 0) {
        if (conn->incoming.size() == 0) {
            msg("client closed");
        } else {
            msg("unexpected EOF");
        }
        conn->want_close = true;
        return;
    }

    // append the fetched data from buf into the connection's incoming buffer
    // try to parse the accumulated buffer
    // process parsed message
    // remove message from Conn::incoming
    buf_append(conn->incoming, buf.data(), static_cast<std::size_t>(rv));

    while (try_one_request(conn)) {
    }

    if (conn->outgoing.size() > 0) {
        conn->want_read = false;
        conn->want_write = true;
        // socket is likely ready to write in req/res protocol
        //  try to write it without waiting
        return handle_write(conn);
    }
}

inline std::int32_t send_req(int fd, const std::uint8_t* text,
                             std::size_t len) {
    if (len > K_MAX_MSG) {
        return -1;
    }

    std::vector<uint8_t> wbuf;
    buf_append(wbuf, (const uint8_t*)&len, 4);
    buf_append(wbuf, text, len);
    return write_all(fd, wbuf.data(), wbuf.size());
}

inline std::int32_t read_res(int fd) {
    std::vector<uint8_t> rbuf;
    rbuf.resize(4);
    errno = 0;
    int32_t err = read_full(fd, &rbuf[0], 4);
    if (err) {
        if (errno == 0) {
            msg("EOF");
        } else {
            msg("read() error");
        }
        return err;
    }

    std::uint32_t len = 0;
    std::memcpy(&len, rbuf.data(), 4);
    if (len > K_MAX_MSG) {
        msg("too long");
        return -1;
    }

    // reply body
    rbuf.resize(4 + len);
    err = read_full(fd, rbuf.data() + 4, len);
    if (err) {
        msg("read() error");
        return err;
    }

    std::cout << "len:" << len << " data:"
              << std::string_view(reinterpret_cast<const char*>(rbuf.data() + 4),
                                  std::min<std::size_t>(len, 100))
              << std::endl;
    return 0;
}
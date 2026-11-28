#pragma once

#include <array>
#include <cstdint>
#include <logging.hpp>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

const std::size_t K_MAX_MSG = 4096;

inline std::int32_t read_full(int fd, char* buf, std::size_t n) {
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

inline int32_t write_all(int fd, const char* buf, std::size_t n) {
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

inline std::int32_t one_request(int connfd) {
    std::array<char, 4 + K_MAX_MSG> rbuf{};
    errno = 0;

    std::int32_t err = read_full(connfd, rbuf.data(), 4);
    if (err) {
        msg(errno == 0 ? "EOF" : "read() error");
        return err;
    }

    std::uint32_t len{0};
    std::memcpy(&len, rbuf.data(), 4);

    if (len > K_MAX_MSG) {
        msg("too long");
        return -1;
    }

    // request body
    err = read_full(connfd, rbuf.data() + 4, len);
    if (err) {
        msg("read() error");
        return err;
    }

    std::cout << "client says: " << len << " "
              << std::string_view{rbuf.data() + 4, len} << std::endl;

    const std::array<char, 6> reply{"world"};

    std::array<char, 4 + sizeof(reply)> wbuf{};
    len = sizeof(reply);
    memcpy(wbuf.data(), &len, 4);
    memcpy(wbuf.data() + 4, reply.data(), len);
    return write_all(connfd, wbuf.data(), 4 + len);
}

inline std::int32_t query(int fd, const std::string& text) {
    std::uint32_t len = static_cast<std::uint32_t>(text.size());
    if (len > K_MAX_MSG) {
        return -1;
    }

    std::array<char, 4 + K_MAX_MSG> wbuf{};
    memcpy(wbuf.data(), &len, 4);
    memcpy(wbuf.data() + 4, text.data(), len);

    if (std::int32_t err = write_all(fd, wbuf.data(), 4 + len)) {
        return err;
    }

    std::array<char, 4 + K_MAX_MSG> rbuf{};
    errno = 0;

    std::int32_t err = read_full(fd, rbuf.data(), 4);
    if (err) {
        msg(errno == 0 ? "EOF" : "read() error");
    }

    memcpy(&len, rbuf.data(), 4);
    if (len > K_MAX_MSG) {
        msg("too long");
        return -1;
    }

    err = read_full(fd, rbuf.data() + 4, len);
    if (err) {
        msg("read() error");
        return err;
    }

    std::cout << "server says: " << len << " " << rbuf.data() + 4 << std::endl;
    return 0;
}
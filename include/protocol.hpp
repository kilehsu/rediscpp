#pragma once

#include <algorithm>
#include <array>
#include <cassert>
#include <cerrno>
#include <connection.hpp>
#include <cstdint>
#include <cstring>
#include <functional>
#include <hashtable.hpp>
#include <logging.hpp>
#include <netinet/in.h>
#include <parser.hpp>
#include <string>
#include <string_view>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#include <utility>
#include <vector>

inline constexpr std::size_t K_MAX_MSG = 4096;

inline HMap db;

struct Entry {
    HNode node;
    std::string key;
    std::string val;
};

struct Response {
    std::uint32_t status = 0;
    std::vector<std::uint8_t> data;
};

enum ResponseCode : std::uint32_t { // Optional: specify underlying type
                                    // (e.g.,
                                    // uint32_t for network protocols)
    RES_OK = 0,
    RES_ERR = 1, // error
    RES_NX = 2,  // key not found
};

inline bool entry_eq(HNode* lhs, HNode* rhs) {
    const Entry* left = container_of(lhs, Entry, node);
    const Entry* right = container_of(rhs, Entry, node);
    return left->key == right->key;
}

inline void do_get(std::vector<std::string>& cmd, Response& out) {
    Entry key;
    key.key.swap(cmd[1]);
    key.node.hcode = std::hash<std::string>{}(key.key);

    HNode* node = hm_lookup(&db, &key.node, &entry_eq);
    if (!node) {
        out.status = RES_NX;
        return;
    }

    const std::string& val = container_of(node, Entry, node)->val;
    assert(val.size() <= K_MAX_MSG);
    out.data.assign(val.begin(), val.end());
}

inline void do_set(std::vector<std::string>& cmd) {
    Entry key{};
    key.key.swap(cmd[1]);
    key.node.hcode = std::hash<std::string>{}(key.key);

    HNode* node = hm_lookup(&db, &key.node, &entry_eq);
    if (node) {
        container_of(node, Entry, node)->val.swap(cmd[2]);
        return;
    }

    Entry* stored = new Entry{key.node, std::move(key.key), std::move(cmd[2])};
    hm_insert(&db, &stored->node);
}

inline void do_erase(std::vector<std::string>& cmd) {
    Entry key;
    key.key.swap(cmd[1]);
    key.node.hcode = std::hash<std::string>{}(key.key);

    HNode* node = hm_delete(&db, &key.node, &entry_eq);
    if (node) {
        delete container_of(node, Entry, node);
    }
}

inline void make_response(const Response& resp, std::vector<std::uint8_t>& out);

inline void do_request(std::vector<std::string>& cmd, Response& out) {
    if (cmd.size() == 2 && cmd[0] == "get") {
        do_get(cmd, out);
    } else if (cmd.size() == 3 && cmd[0] == "set") {
        do_set(cmd);
    } else if (cmd.size() == 2 && cmd[0] == "del") {
        do_erase(cmd);
    } else {
        out.status = ResponseCode::RES_ERR;
    }
}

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

    std::vector<std::string> cmd;
    if (parse_req(request, len, cmd) < 0) {
        conn->want_close = true;
        return false;
    }
    Response resp{};
    do_request(cmd, resp);
    make_response(resp, conn->outgoing);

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

inline std::int32_t send_req(int fd, const std::vector<std::string>& cmd) {
    std::uint32_t len = 4; // account for the nstr
    for (const std::string& s : cmd) {
        len +=
            (4 + s.size()); // account for 4 to store str_len then string itself
    }
    if (len > K_MAX_MSG) {
        return -1;
    }

    std::array<char, 4 + K_MAX_MSG> wbuf{};
    std::memcpy(wbuf.data(), &len, 4);
    std::uint32_t nstr = cmd.size();
    std::memcpy(wbuf.data() + 4, &nstr, 4);

    std::size_t cur = 8;
    for (const std::string& s : cmd) {
        std::uint32_t s_len = static_cast<std::uint32_t>(s.size());
        std::memcpy(wbuf.data() + cur, &s_len, 4);
        std::memcpy(wbuf.data() + cur + 4, s.data(), s.size());
        cur += (4 + s.size());
    }

    return write_all(fd, reinterpret_cast<const std::uint8_t*>(wbuf.data()),
                     4 + len); // 4 + len to account for the intial len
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
    if (len < 4) {
        msg("too short");
        return -1;
    }

    // reply body
    rbuf.resize(4 + len);
    err = read_full(fd, rbuf.data() + 4, len);
    if (err) {
        msg("read() error");
        return err;
    }
    std::uint32_t response_code = 0;
    std::memcpy(&response_code, rbuf.data() + 4, 4);

    if (response_code > 0) {
        std::cout << "error status code: " << response_code << std::endl;
        return response_code;
    }

    std::cout << "success! code: " << response_code << " len: " << len
              << " data: "
              << std::string_view(
                     reinterpret_cast<const char*>(rbuf.data() + 4),
                     std::min<std::size_t>(len, 100))
              << std::endl;
    return 0;
}

inline void make_response(const Response& resp,
                          std::vector<std::uint8_t>& out) {
    std::uint32_t resp_len = 4 + static_cast<std::uint32_t>(resp.data.size());
    buf_append(out, reinterpret_cast<const std::uint8_t*>(&resp_len), 4);
    buf_append(out, reinterpret_cast<const std::uint8_t*>(&resp.status), 4);
    buf_append(out, reinterpret_cast<const std::uint8_t*>(resp.data.data()),
               resp.data.size());
}

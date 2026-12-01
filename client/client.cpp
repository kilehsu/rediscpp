#include <logging.hpp>
#include <netinet/in.h>
#include <protocol.hpp>
#include <string_view>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

int main() {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        die("socket()");
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(1234);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    int rv =
        connect(fd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr));

    if (rv) {
        die("connect()");
    }

    // multiple pipelined requests
    std::vector<std::string> query_list = {
        "hello1",
        "hello2",
        "hello3",
        // a large message requires multiple event loop iterations
        std::string(K_MAX_MSG, 'z'),
        "hello5",
    };
    for (const std::string& s : query_list) {
        int32_t err = send_req(fd, (uint8_t*)s.data(), s.size());
        if (err) {
            goto L_DONE;
        }
    }
    for (size_t i = 0; i < query_list.size(); ++i) {
        int32_t err = read_res(fd);
        if (err) {
            goto L_DONE;
        }
    }

L_DONE:
    close(fd);
    return 0;
}
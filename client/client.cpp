#include <array>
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

    for (int i = 0; i < 5; i++) {
        query(fd, "hello1");
    }

    return 0;
}
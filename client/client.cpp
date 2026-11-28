#include <array>
#include <logging.hpp>
#include <netinet/in.h>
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

    std::array<char, 6> msg{"hello"};
    write(fd, msg.data(), msg.size());

    std::array<char, 64> rbuf{};
    ssize_t n = read(fd, rbuf.data(), sizeof(rbuf) - 1);

    if (n < 0) {
        die("read");
    }

    std::cout << "server says: " << rbuf.data() << std::endl;

    return 0;
}
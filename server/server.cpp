#include <array>
#include <event_loop.hpp>
#include <logging.hpp>
#include <netinet/in.h>
#include <protocol.hpp>
#include <string_view>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

static void do_something(int connfd) {
    std::array<char, 64> rbuf{}; // read buffer
    ssize_t n = read(connfd, rbuf.data(), sizeof(rbuf) - 1);

    if (n < 0) {
        msg("read() error");
        return;
    }

    std::cout << "client says: " << rbuf.data() << std::endl;

    constexpr std::array<char, 6> wbuf{"world"};
    write(connfd, wbuf.data(), wbuf.size());
}

int main() {
    int fd =
        socket(AF_INET, SOCK_STREAM, 0); // AFINET is IPv4 SOCK_STREAM is for
                                         // TCP (SOCK_DGRAM would be for UDP)

    int val = 1;

    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &val,
               sizeof(val)); // set SO_REUSEADDR option to 1

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(1234); // converts to big endian
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    int rv = bind(fd, reinterpret_cast<const sockaddr*>(&addr),
                  sizeof(addr)); // bind the socket to an IP address

    if (rv) {
        die("bind()");
    }

    rv = listen(fd, SOMAXCONN);

    if (rv < 0) {
        die("listen()");
    }

    fd_set_nb(fd);
    loop(fd);

    return 0;
}
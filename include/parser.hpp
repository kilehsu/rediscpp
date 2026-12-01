#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

constexpr std::uint32_t K_MAX_ARGS = 4096;

static inline bool read_u32(const std::uint8_t*& cur, const std::uint8_t* end,
                            std::uint32_t& out) {
    if (cur + 4 > end) {
        return false;
    }
    std::memcpy(&out, cur, 4); // copy the data
    cur += 4;                  // increment our cur ptr in data
    return true;
}

static inline bool read_str(const std::uint8_t*& cur, const std::uint8_t* end,
                            std::size_t n, std::string& out) {
    if (cur + n > end) {
        return false;
    }

    out.assign(cur, cur + n);
    cur += n;
    return true;
}

inline std::int32_t parse_req(const std::uint8_t* data, std::size_t size,
                              std::vector<std::string>& out) {
    const std::uint8_t* end = data + size;
    std::uint32_t nstr = 0;
    if (!read_u32(data, end, nstr)) {
        return -1;
    }
    if (nstr > K_MAX_ARGS) {
        return -1;
    }

    while (out.size() < nstr) {
        std::uint32_t len = 0;
        if (!read_u32(data, end, len)) {
            return -1;
        }
        out.push_back(std::string{});
        if (!read_str(data, end, len, out.back())) {
            return -1;
        }
    }
    if (data != end) {
        return -1;
    }

    return 0;
}

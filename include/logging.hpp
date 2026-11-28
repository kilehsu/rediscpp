#pragma once

#include <cstdlib>
#include <iostream>
#include <string_view>

[[noreturn]]
inline void die(const std::string_view msg) {
    int err = errno;
    std::cerr << err << " msg: " << msg << std::endl;
    std::abort();
}

inline void msg(const std::string_view msg) {
    std::cerr << "msg: " << msg << std::endl;
}
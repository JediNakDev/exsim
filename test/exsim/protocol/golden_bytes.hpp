#ifndef TEST_EXSIM_PROTOCOL_GOLDEN_BYTES_HPP
#define TEST_EXSIM_PROTOCOL_GOLDEN_BYTES_HPP

// Shared by the ITCH and OUCH codec tests. Each message type checks its framing,
// then decodes all-zero, all-0xFF and 100 random byte patterns, checks every
// field against the bytes, and re-encodes.

#include "test/framework/test.hpp"

#include <cstddef>
#include <cstdint>
#include <random>
#include <string_view>

// Encoded size and type byte; every truncation is incomplete, one byte more is
// the wrong length, a short output buffer encodes nothing, '?' is an unknown type.
template <typename M, std::size_t N>
void check_framing(char type) {
    M m{}, d{};
    char b[N + 1]{};
    using Status = decltype(decode(b, N, d));
    CHECK_EQ(encode(m, b, sizeof b), N);
    CHECK_EQ(b[0], type);
    CHECK_EQ(decode(b, N, d), Status::ok);
    for (std::size_t i = 0; i < N; ++i) CHECK_EQ(decode(b, i, d), Status::incomplete);
    CHECK_EQ(decode(b, N + 1, d), Status::invalid_length);
    CHECK_EQ(encode(m, b, N - 1), 0U);
    b[0] = '?';
    CHECK_EQ(decode(b, N, d), Status::invalid_type);
}

template <std::size_t N>
void fill_golden(char (&gold)[N], unsigned run, std::mt19937& rng) {
    for (char& c : gold) c = static_cast<char>(run == 0 ? 0 : run == 1 ? 255 : rng() % 256);
}

inline std::uint64_t read_be(const char* p, unsigned n) {
    std::uint64_t v = 0;
    for (unsigned i = 0; i < n; ++i) v = v << 8 | static_cast<unsigned char>(p[i]);
    return v;
}

template <typename M, std::size_t N>
void check_reencode(const M& m, const char (&gold)[N]) {
    char result[N];
    CHECK_EQ(encode(m, result, N), N);
    CHECK_EQ(std::string_view(result, N), std::string_view(gold, N));
}

#endif

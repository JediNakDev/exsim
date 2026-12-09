// SequencedStore: appended messages read back by sequence number for replay.

#include "gateway/sequenced_store.hpp"
#include "test/framework/test.hpp"

#include <string>
#include <string_view>

using exsim::gateway::SequencedStore;

namespace {
std::span<const char> bytes(std::string_view s) { return {s.data(), s.size()}; }
std::string_view str(std::span<const char> s) { return {s.data(), s.size()}; }
}  // namespace

TEST_CASE(append_and_get) {
    SequencedStore st(4, 64);
    CHECK_EQ(st.next_seq(), 1u);
    CHECK(st.append(bytes("hello"), 7));
    CHECK(st.append(bytes(""), 8));
    CHECK(st.append(bytes("world!"), 9));
    CHECK_EQ(st.last_seq(), 3u);
    CHECK(str(st.get(1).bytes) == "hello");
    CHECK_EQ(st.get(1).meta, 7u);
    CHECK(st.get(2).bytes.empty());
    CHECK_EQ(st.get(2).meta, 8u);
    CHECK(str(st.get(3).bytes) == "world!");
    CHECK(st.get(0).bytes.empty());
    CHECK(st.get(4).bytes.empty());
    CHECK_EQ(st.bytes_used(), 11u);
}

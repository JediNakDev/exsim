#ifndef TEST_EXSIM_PROTOCOL_FIX44_DECODE_HPP
#define TEST_EXSIM_PROTOCOL_FIX44_DECODE_HPP
#include "test/exsim/protocol/fix44_client_codec.hpp"

namespace exsim::protocol::fix44 {
template <std::size_t N>
Status decode(const Parser<N>& p, Reject& m) noexcept {
    if (p.get(35) != "3") return Status::invalid_type;
    if (!p.has(49) || !p.has(56) || !p.has(34) || !p.has(52)) return Status::missing_field;
    std::uint64_t header_value;
    if (!p.get_uint(34, header_value) || !p.get_timestamp(52, header_value)) return Status::invalid_field;
    if (!p.has(45)) return Status::missing_field;
    {
        if (!p.get_uint(45, m.reference_sequence)) return Status::invalid_field;
    }
    if (!p.has(371)) return Status::missing_field;
    {
        if (!p.get_uint(371, m.reference_tag)) return Status::invalid_field;
    }
    if (!p.has(372)) return Status::missing_field;
    {
        m.reference_type.borrow(p.get(372));
        if (m.reference_type.view().empty()) return Status::invalid_field;
    }
    if (!p.has(373)) return Status::missing_field;
    {
        if (!p.get_uint(373, m.reason)) return Status::invalid_field;
    }
    if (!p.has(58)) return Status::missing_field;
    {
        m.text.borrow(p.get(58));
        if (m.text.view().empty()) return Status::invalid_field;
    }
    return Status::ok;
}
inline Status decode(const char* p, std::size_t n, Reject& m) noexcept {
    Parser<> parser;
    auto s = parser.parse(p, n);
    return s == Status::ok ? decode(parser, m) : s;
}
template <std::size_t N>
Status decode(const Parser<N>& p, ExecutionReport& m) noexcept {
    if (p.get(35) != "8") return Status::invalid_type;
    if (!p.has(49) || !p.has(56) || !p.has(34) || !p.has(52)) return Status::missing_field;
    std::uint64_t header_value;
    if (!p.get_uint(34, header_value) || !p.get_timestamp(52, header_value)) return Status::invalid_field;
    if (!p.has(37)) return Status::missing_field;
    {
        m.order_id.borrow(p.get(37));
        if (m.order_id.view().empty()) return Status::invalid_field;
    }
    if (!p.has(11)) return Status::missing_field;
    {
        m.client_order_id.borrow(p.get(11));
        if (m.client_order_id.view().empty()) return Status::invalid_field;
    }
    m.has_original_client_order_id = p.has(41);
    if (m.has_original_client_order_id) {
        m.original_client_order_id.borrow(p.get(41));
        if (m.original_client_order_id.view().empty()) return Status::invalid_field;
    }
    if (!p.has(17)) return Status::missing_field;
    {
        m.execution_id.borrow(p.get(17));
        if (m.execution_id.view().empty()) return Status::invalid_field;
    }
    if (!p.has(150)) return Status::missing_field;
    {
        if (!p.get_char(150, m.execution_type) ||
            std::string_view("0458FC").find(m.execution_type) == std::string_view::npos)
            return Status::invalid_field;
    }
    if (!p.has(39)) return Status::missing_field;
    {
        if (!p.get_char(39, m.order_status) ||
            std::string_view("01248C").find(m.order_status) == std::string_view::npos)
            return Status::invalid_field;
    }
    if (!p.has(55)) return Status::missing_field;
    {
        m.symbol.borrow(p.get(55));
        if (m.symbol.view().empty()) return Status::invalid_field;
    }
    if (!p.has(54)) return Status::missing_field;
    {
        char c;
        if (!p.get_char(54, c)) return Status::invalid_field;
        switch (c) {
            case '1': m.side = Side::BUY; break;
            case '2': m.side = Side::SELL; break;
            default: return Status::invalid_field;
        }
    }
    if (!p.has(38)) return Status::missing_field;
    {
        std::uint64_t value;
        if (!p.get_uint(38, value) || value > UINT32_MAX) return Status::invalid_field;
        m.quantity = static_cast<Quantity>(value);
    }
    m.has_price = p.has(44);
    if (m.has_price) {
        if (!p.get_price(44, m.price)) return Status::invalid_field;
    }
    if (!p.has(32)) return Status::missing_field;
    {
        std::uint64_t value;
        if (!p.get_uint(32, value) || value > UINT32_MAX) return Status::invalid_field;
        m.last_quantity = static_cast<Quantity>(value);
    }
    if (!p.has(31)) return Status::missing_field;
    {
        if (!p.get_price(31, m.last_price)) return Status::invalid_field;
    }
    if (!p.has(151)) return Status::missing_field;
    {
        std::uint64_t value;
        if (!p.get_uint(151, value) || value > UINT32_MAX) return Status::invalid_field;
        m.leaves_quantity = static_cast<Quantity>(value);
    }
    if (!p.has(14)) return Status::missing_field;
    {
        std::uint64_t value;
        if (!p.get_uint(14, value) || value > UINT32_MAX) return Status::invalid_field;
        m.cumulative_quantity = static_cast<Quantity>(value);
    }
    if (!p.has(6)) return Status::missing_field;
    {
        if (!p.get_price(6, m.average_price)) return Status::invalid_field;
    }
    m.has_reject_reason = p.has(103);
    if (m.has_reject_reason) {
        if (!p.get_uint(103, m.reject_reason)) return Status::invalid_field;
    }
    m.has_text = p.has(58);
    if (m.has_text) {
        m.text.borrow(p.get(58));
        if (m.text.view().empty()) return Status::invalid_field;
    }
    if (!p.has(60)) return Status::missing_field;
    {
        if (!p.get_timestamp(60, m.transact_time)) return Status::invalid_field;
    }
    return Status::ok;
}
inline Status decode(const char* p, std::size_t n, ExecutionReport& m) noexcept {
    Parser<> parser;
    auto s = parser.parse(p, n);
    return s == Status::ok ? decode(parser, m) : s;
}
template <std::size_t N>
Status decode(const Parser<N>& p, OrderCancelReject& m) noexcept {
    if (p.get(35) != "9") return Status::invalid_type;
    if (!p.has(49) || !p.has(56) || !p.has(34) || !p.has(52)) return Status::missing_field;
    std::uint64_t header_value;
    if (!p.get_uint(34, header_value) || !p.get_timestamp(52, header_value)) return Status::invalid_field;
    if (!p.has(37)) return Status::missing_field;
    {
        m.order_id.borrow(p.get(37));
        if (m.order_id.view().empty()) return Status::invalid_field;
    }
    if (!p.has(11)) return Status::missing_field;
    {
        m.client_order_id.borrow(p.get(11));
        if (m.client_order_id.view().empty()) return Status::invalid_field;
    }
    if (!p.has(41)) return Status::missing_field;
    {
        m.original_client_order_id.borrow(p.get(41));
        if (m.original_client_order_id.view().empty()) return Status::invalid_field;
    }
    if (!p.has(39)) return Status::missing_field;
    {
        if (!p.get_char(39, m.order_status) ||
            std::string_view("01248C").find(m.order_status) == std::string_view::npos)
            return Status::invalid_field;
    }
    if (!p.has(434)) return Status::missing_field;
    {
        if (!p.get_char(434, m.response_to) || std::string_view("12").find(m.response_to) == std::string_view::npos)
            return Status::invalid_field;
    }
    if (!p.has(102)) return Status::missing_field;
    {
        if (!p.get_uint(102, m.reason)) return Status::invalid_field;
    }
    m.has_text = p.has(58);
    if (m.has_text) {
        m.text.borrow(p.get(58));
        if (m.text.view().empty()) return Status::invalid_field;
    }
    return Status::ok;
}
inline Status decode(const char* p, std::size_t n, OrderCancelReject& m) noexcept {
    Parser<> parser;
    auto s = parser.parse(p, n);
    return s == Status::ok ? decode(parser, m) : s;
}
template <std::size_t N>
Status decode(const Parser<N>& p, OrderMassCancelReport& m) noexcept {
    if (p.get(35) != "r") return Status::invalid_type;
    if (!p.has(49) || !p.has(56) || !p.has(34) || !p.has(52)) return Status::missing_field;
    std::uint64_t header_value;
    if (!p.get_uint(34, header_value) || !p.get_timestamp(52, header_value)) return Status::invalid_field;
    if (!p.has(11)) return Status::missing_field;
    {
        m.client_order_id.borrow(p.get(11));
        if (m.client_order_id.view().empty()) return Status::invalid_field;
    }
    if (!p.has(37)) return Status::missing_field;
    {
        m.order_id.borrow(p.get(37));
        if (m.order_id.view().empty()) return Status::invalid_field;
    }
    if (!p.has(530)) return Status::missing_field;
    {
        if (!p.get_char(530, m.request_type) ||
            std::string_view("1234567").find(m.request_type) == std::string_view::npos)
            return Status::invalid_field;
    }
    if (!p.has(531)) return Status::missing_field;
    {
        if (!p.get_char(531, m.response) || std::string_view("01234567").find(m.response) == std::string_view::npos)
            return Status::invalid_field;
    }
    m.has_reject_reason = p.has(532);
    if (m.has_reject_reason) {
        if (!p.get_uint(532, m.reject_reason)) return Status::invalid_field;
    }
    if (!p.has(533)) return Status::missing_field;
    {
        if (!p.get_uint(533, m.total_affected_orders)) return Status::invalid_field;
    }
    return Status::ok;
}
inline Status decode(const char* p, std::size_t n, OrderMassCancelReport& m) noexcept {
    Parser<> parser;
    auto s = parser.parse(p, n);
    return s == Status::ok ? decode(parser, m) : s;
}
template <std::size_t N>
Status decode(const Parser<N>& p, BusinessMessageReject& m) noexcept {
    if (p.get(35) != "j") return Status::invalid_type;
    if (!p.has(49) || !p.has(56) || !p.has(34) || !p.has(52)) return Status::missing_field;
    std::uint64_t header_value;
    if (!p.get_uint(34, header_value) || !p.get_timestamp(52, header_value)) return Status::invalid_field;
    m.has_reference_sequence = p.has(45);
    if (m.has_reference_sequence) {
        if (!p.get_uint(45, m.reference_sequence)) return Status::invalid_field;
    }
    if (!p.has(372)) return Status::missing_field;
    {
        m.reference_type.borrow(p.get(372));
        if (m.reference_type.view().empty()) return Status::invalid_field;
    }
    m.has_business_reject_reference_id = p.has(379);
    if (m.has_business_reject_reference_id) {
        m.business_reject_reference_id.borrow(p.get(379));
        if (m.business_reject_reference_id.view().empty()) return Status::invalid_field;
    }
    if (!p.has(380)) return Status::missing_field;
    {
        if (!p.get_uint(380, m.reason)) return Status::invalid_field;
    }
    m.has_text = p.has(58);
    if (m.has_text) {
        m.text.borrow(p.get(58));
        if (m.text.view().empty()) return Status::invalid_field;
    }
    return Status::ok;
}
inline Status decode(const char* p, std::size_t n, BusinessMessageReject& m) noexcept {
    Parser<> parser;
    auto s = parser.parse(p, n);
    return s == Status::ok ? decode(parser, m) : s;
}
}  // namespace exsim::protocol::fix44

#endif  // TEST_EXSIM_PROTOCOL_FIX44_DECODE_HPP

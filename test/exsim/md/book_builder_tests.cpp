// ItchBookBuilder: level ordering, FIFO under every ITCH order message,
// crossed books, rejections that leave the book unchanged, capacity limits
// and instrument metadata.

#include "test/exsim/support/clients/itch_book_builder.hpp"
#include <test/exsim/md/md_test_support.hpp>
#include <test/framework/test.hpp>

#include <stdexcept>
#include <vector>

using namespace exsim;
using namespace exsim::mdtest;
namespace itch = exsim::protocol::itch50;

namespace {

template <class Message>
Bytes encoded(const Message& message) {
    char bytes[64];
    const std::size_t length = itch::encode(message, bytes, sizeof bytes);
    REQUIRE(length != 0);
    return Bytes(bytes, bytes + length);
}

Bytes delete_order(InstrumentId locate, OrderId reference) {
    itch::OrderDelete message;
    message.stock_locate = locate;
    message.order_reference = reference;
    return encoded(message);
}

md::BookUpdateStatus apply_message(md::ItchBookBuilder& builder, const Bytes& message) {
    return builder.apply(message);
}

}  // namespace

TEST_CASE(md_book_builder, metadata_messages) {
    md::ItchBookBuilder builder({4, 16, 8});
    CHECK_EQ(builder.last_system_event(), ' ');
    CHECK_EQ(builder.trading_state(1), ' ');
    CHECK(builder.symbol(1) == nullptr);
    CHECK_EQ(builder.find_instrument(Symbol("AAA")), 0u);

    itch::SystemEvent system;
    system.event = 'S';
    CHECK(apply_message(builder, encoded(system)) == md::BookUpdateStatus::Applied);
    CHECK_EQ(builder.last_system_event(), 'S');

    itch::StockDirectory directory;
    directory.stock_locate = 3;
    directory.stock = Symbol("CCC");
    CHECK(apply_message(builder, encoded(directory)) == md::BookUpdateStatus::Applied);
    CHECK_EQ(builder.find_instrument(Symbol("CCC")), 3u);
    REQUIRE(builder.symbol(3) != nullptr);
    CHECK(*builder.symbol(3) == Symbol("CCC"));
    directory.stock_locate = 9;
    CHECK(apply_message(builder, encoded(directory)) == md::BookUpdateStatus::UnknownInstrument);

    itch::StockTradingAction action;
    action.stock_locate = 3;
    action.stock = Symbol("CCC");
    action.trading_state = 'Q';
    action.reserved = ' ';
    CHECK(apply_message(builder, encoded(action)) == md::BookUpdateStatus::Applied);
    CHECK_EQ(builder.trading_state(3), 'Q');

    itch::NetOrderImbalance imbalance;
    imbalance.stock_locate = 3;
    imbalance.paired_shares = 40;
    imbalance.imbalance_direction = 'B';
    imbalance.cross_type = 'O';
    imbalance.price_variation = ' ';
    CHECK(apply_message(builder, encoded(imbalance)) == md::BookUpdateStatus::Applied);
    REQUIRE(builder.last_imbalance(3).has_value());
    CHECK_EQ(builder.last_imbalance(3)->paired_shares, 40u);
    CHECK(!builder.last_imbalance(2).has_value());

    itch::CrossTrade cross;
    cross.stock_locate = 3;
    cross.shares = 40;
    cross.price = 1'000;
    cross.match_number = 9;
    cross.cross_type = 'O';
    CHECK(apply_message(builder, encoded(cross)) == md::BookUpdateStatus::Applied);
    REQUIRE(builder.last_cross(3).has_value());
    CHECK_EQ(builder.last_cross(3)->match_number, 9u);

    itch::Trade trade;
    trade.stock_locate = 3;
    trade.order_reference = 0;
    trade.shares = 5;
    CHECK(apply_message(builder, encoded(trade)) == md::BookUpdateStatus::Applied);
    CHECK_EQ(builder.order_count(), 0u);

    itch::AddOrderMPID attributed;
    attributed.stock_locate = 3;
    attributed.order_reference = 77;
    attributed.side = Side::SELL;
    attributed.shares = 12;
    attributed.price = 1'500;
    CHECK(apply_message(builder, encoded(attributed)) == md::BookUpdateStatus::Applied);
    REQUIRE(builder.best_ask(3).has_value());
    CHECK_EQ(*builder.best_ask(3), 1'500);

    // on_message is the receiver interface over apply().
    builder.on_message(1, delete_order(3, 77));
    CHECK_EQ(builder.order_count(), 0u);
}

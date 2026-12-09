// Guard FIX credential field sizes.

#include "md/itch_publisher.hpp"
#include "server/config.hpp"
#include "../../framework/test.hpp"

#include <string>

using namespace exsim;
using namespace exsim::server;

namespace {
const char* kMinimalWithSmallPayload = R"(
[market_data]
port = 16000

[instrument AAPL]
tick_size = 0.01
min_price = 0.01
max_price = 1000
reference_price = 150.25

[user ALICE]
password = pw
session_id = 1

[market_data]
max_payload = 64
)";
}

TEST_CASE(server_config_review, fix_credentials_must_fit_gateway_fields) {
    for (const auto username_length : {64u, 65u}) {
        for (const auto password_length : {64u, 65u}) {
            ServerConfig config;
            std::string error;
            const auto text =
                std::string(kMinimalWithSmallPayload).substr(0, std::string(kMinimalWithSmallPayload).find("[user")) +
                "[user " + std::string(username_length, 'U') +
                "]\nprotocol=fix44\nsession_id=1\npassword=" + std::string(password_length, 'P') + "\n";
            CHECK_EQ(parse_config(text, config, error), username_length == 64 && password_length == 64);
            if (username_length > 64 || password_length > 64) CHECK(error.find("FIX") != std::string::npos);
        }
    }
}

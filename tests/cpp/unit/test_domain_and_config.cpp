#include <catch2/catch_test_macros.hpp>
#include "auctionlab/core/config.hpp"
#include "auctionlab/core/enums.hpp"
#include "auctionlab/core/error_codes.hpp"
#include "auctionlab/instruments/instrument.hpp"
#include "auctionlab/orders/order.hpp"

using namespace auctionlab;

TEST_CASE("Order state transitions", "[domain][order]") {
    Order ord;
    REQUIRE(ord.state == OrderState::CREATED);
    REQUIRE(ord.transition_to(OrderState::VALIDATING) == ErrorCode::OK);
    REQUIRE(ord.transition_to(OrderState::ACCEPTED) == ErrorCode::OK);
    REQUIRE(ord.transition_to(OrderState::ACTIVE) == ErrorCode::OK);
    REQUIRE(ord.transition_to(OrderState::LOCKED) == ErrorCode::OK);
    REQUIRE(ord.locked);
    REQUIRE(ord.transition_to(OrderState::CANCELLED) == ErrorCode::INVALID_STATE_TRANSITION);
    REQUIRE(ord.transition_to(OrderState::FILLED) == ErrorCode::OK);
    REQUIRE(ord.is_terminal());
    REQUIRE(ord.transition_to(OrderState::ACTIVE) == ErrorCode::INVALID_STATE_TRANSITION);
}

TEST_CASE("Instrument tick alignment and validation", "[domain][instrument]") {
    auto ticks = Instrument::price_to_ticks(1500.05, 0.05);
    REQUIRE(ticks.has_value());
    REQUIRE(*ticks == 30001);

    auto bad = Instrument::price_to_ticks(1500.03, 0.05);
    REQUIRE_FALSE(bad.has_value());

    Instrument inst;
    inst.id = 1001;
    inst.symbol = "RELIANCE";
    inst.tick_size_value = 0.05;
    inst.tick_size_ticks = 1;
    inst.lot_size = 1;
    inst.previous_close_ticks = 30000;
    inst.adjusted_base_ticks = 30000;
    inst.lower_price_band_ticks = 27000;
    inst.upper_price_band_ticks = 33000;
    REQUIRE(inst.is_valid());
    REQUIRE(inst.is_within_price_band(30000));
    REQUIRE_FALSE(inst.is_within_price_band(26999));
}

TEST_CASE("Load rulesets and default simulation config", "[config]") {
    auto eq = load_ruleset_yaml("specifications/rules/nse_equity_preopen_v1.yaml");
    REQUIRE(eq.rule_id == "nse_equity_preopen");
    REQUIRE(eq.segment == MarketSegment::EQUITY);

    auto deriv = load_ruleset_yaml("specifications/rules/nse_equity_derivatives_preopen_v1.yaml");
    REQUIRE(deriv.rule_id == "nse_equity_derivatives_preopen");
    REQUIRE(deriv.segment == MarketSegment::EQUITY_DERIVATIVES);

    auto sim = load_simulation_config_yaml("configs/simulation/default.yaml");
    REQUIRE(sim.name == "reliance_preopen_test");
    REQUIRE(sim.seed == 20261130);
    REQUIRE(sim.instruments.size() == 1);
    REQUIRE(sim.instruments[0].symbol == "RELIANCE");
    REQUIRE(sim.instruments[0].previous_close_ticks == 30000);
}

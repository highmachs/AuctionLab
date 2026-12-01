#include <catch2/catch_test_macros.hpp>
#include "auctionlab/core/types.hpp"

TEST_CASE("Foundation types and version", "[foundation]") {
    REQUIRE(std::string(auctionlab::kEngineVersion) == "1.0.0");
}

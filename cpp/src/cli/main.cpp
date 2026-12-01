#include <CLI/CLI.hpp>
#include <iostream>
#include "auctionlab/core/types.hpp"

int main(int argc, char** argv) {
    CLI::App app{"AuctionLab - Deterministic NSE Pre-Open Call-Auction Simulator"};
    app.set_version_flag("--version", auctionlab::kEngineVersion);
    CLI11_PARSE(app, argc, argv);
    std::cout << "AuctionLab CLI v" << auctionlab::kEngineVersion << "\n";
    return 0;
}

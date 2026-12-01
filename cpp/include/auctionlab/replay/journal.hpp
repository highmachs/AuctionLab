#pragma once

#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>
#include "auctionlab/events/event.hpp"

namespace auctionlab {

class Journal {
public:
    void append(EventEnvelope env) {
        entries_.push_back(std::move(env));
    }

    const std::vector<EventEnvelope>& entries() const noexcept { return entries_; }
    size_t size() const noexcept { return entries_.size(); }
    void clear() noexcept { entries_.clear(); }

    void write_jsonl(const std::string& path) const {
        std::ofstream out(path, std::ios::out | std::ios::trunc);
        if (!out.is_open()) {
            throw std::runtime_error("Failed to open journal file for writing: " + path);
        }
        for (const auto& e : entries_) {
            out << e.to_json().dump() << "\n";
        }
    }

private:
    std::vector<EventEnvelope> entries_;
};

}  // namespace auctionlab

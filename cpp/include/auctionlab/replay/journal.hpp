#pragma once

#include <fstream>
#include <map>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <vector>
#include "auctionlab/core/enums.hpp"
#include "auctionlab/core/types.hpp"
#include "auctionlab/events/event.hpp"
#include "auctionlab/orders/order.hpp"

namespace auctionlab {

struct CheckpointState {
    SessionPhase phase{SessionPhase::PRE_OPEN_START};
    SequenceNumber last_sequence{0};
    TimestampNs last_timestamp_ns{-1};
    size_t total_events{0};
    size_t accepted_events{0};
    size_t rejected_events{0};
    size_t orders_submitted{0};
    size_t orders_modified{0};
    size_t orders_cancelled{0};
    size_t market_orders_locked{0};
    std::map<InstrumentId, std::vector<Order>> books;
    std::string state_hash;

    nlohmann::json to_json() const {
        nlohmann::json books_json = nlohmann::json::object();
        for (const auto& [inst_id, orders] : books) {
            nlohmann::json arr = nlohmann::json::array();
            for (const auto& ord : orders) {
                arr.push_back(ord.to_json());
            }
            books_json[std::to_string(inst_id)] = std::move(arr);
        }
        return nlohmann::json{
            {"phase", std::string(to_string(phase))},
            {"last_sequence", last_sequence},
            {"last_timestamp_ns", last_timestamp_ns},
            {"total_events", total_events},
            {"accepted_events", accepted_events},
            {"rejected_events", rejected_events},
            {"orders_submitted", orders_submitted},
            {"orders_modified", orders_modified},
            {"orders_cancelled", orders_cancelled},
            {"market_orders_locked", market_orders_locked},
            {"books", std::move(books_json)},
            {"state_hash", state_hash}
        };
    }

    static CheckpointState from_json(const nlohmann::json& j) {
        CheckpointState cp;
        auto ph = parse_session_phase(j.at("phase").get<std::string>());
        if (!ph) {
            throw std::runtime_error("Invalid session phase in checkpoint");
        }
        cp.phase = *ph;
        cp.last_sequence = j.at("last_sequence").get<SequenceNumber>();
        cp.last_timestamp_ns = j.at("last_timestamp_ns").get<TimestampNs>();
        cp.total_events = j.value("total_events", size_t{0});
        cp.accepted_events = j.value("accepted_events", size_t{0});
        cp.rejected_events = j.value("rejected_events", size_t{0});
        cp.orders_submitted = j.value("orders_submitted", size_t{0});
        cp.orders_modified = j.value("orders_modified", size_t{0});
        cp.orders_cancelled = j.value("orders_cancelled", size_t{0});
        cp.market_orders_locked = j.value("market_orders_locked", size_t{0});
        cp.state_hash = j.value("state_hash", std::string{});

        if (j.contains("books") && j.at("books").is_object()) {
            for (auto it = j.at("books").begin(); it != j.at("books").end(); ++it) {
                InstrumentId inst_id = static_cast<InstrumentId>(std::stoull(it.key()));
                std::vector<Order> orders;
                orders.reserve(it.value().size());
                for (const auto& oj : it.value()) {
                    orders.push_back(Order::from_json(oj));
                }
                cp.books.emplace(inst_id, std::move(orders));
            }
        }
        return cp;
    }

    void save_to_file(const std::string& path) const {
        std::ofstream out(path, std::ios::out | std::ios::trunc);
        if (!out.is_open()) {
            throw std::runtime_error("Failed to open checkpoint file for writing: " + path);
        }
        out << to_json().dump(2) << "\n";
    }

    static CheckpointState load_from_file(const std::string& path) {
        std::ifstream in(path);
        if (!in.is_open()) {
            throw std::runtime_error("Failed to open checkpoint file for reading: " + path);
        }
        nlohmann::json j;
        in >> j;
        return from_json(j);
    }
};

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

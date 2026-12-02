#pragma once

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <limits>
#include <vector>
#include "auctionlab/core/types.hpp"
#include "auctionlab/orders/order.hpp"

namespace auctionlab {

inline constexpr uint32_t kInvalidSlot = std::numeric_limits<uint32_t>::max();

struct OrderSlot {
    Order order;
    uint32_t prev_idx{kInvalidSlot};
    uint32_t next_idx{kInvalidSlot};
};

class OrderPool {
public:
    explicit OrderPool(size_t initial_capacity = 65536) {
        slots_.reserve(initial_capacity);
    }

    uint32_t allocate(Order&& ord) {
        const uint32_t idx = static_cast<uint32_t>(slots_.size());
        slots_.push_back(OrderSlot{std::move(ord), kInvalidSlot, kInvalidSlot});
        return idx;
    }

    OrderSlot& slot(uint32_t idx) noexcept { return slots_[idx]; }
    const OrderSlot& slot(uint32_t idx) const noexcept { return slots_[idx]; }
    const std::vector<OrderSlot>& slots() const noexcept { return slots_; }
    size_t size() const noexcept { return slots_.size(); }
    void reserve(size_t capacity) { slots_.reserve(capacity); }
    void clear() noexcept { slots_.clear(); }

private:
    std::vector<OrderSlot> slots_;
};

// Open-addressed flat hash map (OrderId -> OrderPool slot index) with zero per-node heap allocations.
class FlatOrderIndex {
public:
    explicit FlatOrderIndex(size_t initial_capacity = 131072) {
        size_t cap = 16;
        while (cap < initial_capacity) cap <<= 1;
        entries_.assign(cap, Entry{0, kInvalidSlot});
        mask_ = cap - 1;
    }

    void insert(OrderId key, uint32_t slot_idx) {
        if ((count_ + 1) * 10 >= entries_.size() * 7) {
            rehash(entries_.size() * 2);
        }
        size_t idx = hash_key(key) & mask_;
        while (entries_[idx].slot_idx != kInvalidSlot) {
            if (entries_[idx].key == key) {
                entries_[idx].slot_idx = slot_idx;
                return;
            }
            idx = (idx + 1) & mask_;
        }
        entries_[idx] = Entry{key, slot_idx};
        ++count_;
    }

    uint32_t find(OrderId key) const noexcept {
        size_t idx = hash_key(key) & mask_;
        while (entries_[idx].slot_idx != kInvalidSlot) {
            if (entries_[idx].key == key) {
                return entries_[idx].slot_idx;
            }
            idx = (idx + 1) & mask_;
        }
        return kInvalidSlot;
    }

    size_t size() const noexcept { return count_; }

    void clear() noexcept {
        std::fill(entries_.begin(), entries_.end(), Entry{0, kInvalidSlot});
        count_ = 0;
    }

private:
    struct Entry {
        OrderId key{0};
        uint32_t slot_idx{kInvalidSlot};
    };

    static size_t hash_key(OrderId k) noexcept {
        k ^= k >> 33;
        k *= 0xff51afd7ed558ccdULL;
        k ^= k >> 33;
        k *= 0xc4ceb9fe1a85ec53ULL;
        k ^= k >> 33;
        return static_cast<size_t>(k);
    }

    void rehash(size_t new_cap) {
        std::vector<Entry> old = std::move(entries_);
        entries_.assign(new_cap, Entry{0, kInvalidSlot});
        mask_ = new_cap - 1;
        count_ = 0;
        for (const auto& e : old) {
            if (e.slot_idx != kInvalidSlot) {
                size_t idx = hash_key(e.key) & mask_;
                while (entries_[idx].slot_idx != kInvalidSlot) {
                    idx = (idx + 1) & mask_;
                }
                entries_[idx] = e;
                ++count_;
            }
        }
    }

    std::vector<Entry> entries_;
    size_t mask_{0};
    size_t count_{0};
};

class IntrusiveOrderQueue {
public:
    class const_iterator {
    public:
        using iterator_category = std::forward_iterator_tag;
        using value_type = OrderId;
        using difference_type = std::ptrdiff_t;
        using pointer = const OrderId*;
        using reference = OrderId;

        const_iterator() = default;
        const_iterator(const OrderPool* pool, uint32_t idx) : pool_(pool), idx_(idx) {}

        OrderId operator*() const noexcept { return pool_->slot(idx_).order.order_id; }

        const_iterator& operator++() noexcept {
            idx_ = pool_->slot(idx_).next_idx;
            return *this;
        }

        const_iterator operator++(int) noexcept {
            const_iterator tmp = *this;
            ++(*this);
            return tmp;
        }

        bool operator==(const const_iterator& other) const noexcept {
            return idx_ == other.idx_;
        }
        bool operator!=(const const_iterator& other) const noexcept {
            return idx_ != other.idx_;
        }

    private:
        const OrderPool* pool_{nullptr};
        uint32_t idx_{kInvalidSlot};
    };

    explicit IntrusiveOrderQueue(OrderPool* pool = nullptr) : pool_(pool) {}

    void bind(OrderPool* pool) noexcept { pool_ = pool; }

    void push_back(uint32_t slot_idx) noexcept {
        OrderSlot& s = pool_->slot(slot_idx);
        s.prev_idx = tail_;
        s.next_idx = kInvalidSlot;
        if (tail_ != kInvalidSlot) {
            pool_->slot(tail_).next_idx = slot_idx;
        } else {
            head_ = slot_idx;
        }
        tail_ = slot_idx;
        ++count_;
    }

    void erase(uint32_t slot_idx) noexcept {
        OrderSlot& s = pool_->slot(slot_idx);
        if (s.prev_idx != kInvalidSlot) {
            pool_->slot(s.prev_idx).next_idx = s.next_idx;
        } else {
            head_ = s.next_idx;
        }
        if (s.next_idx != kInvalidSlot) {
            pool_->slot(s.next_idx).prev_idx = s.prev_idx;
        } else {
            tail_ = s.prev_idx;
        }
        s.prev_idx = kInvalidSlot;
        s.next_idx = kInvalidSlot;
        --count_;
    }

    bool empty() const noexcept { return count_ == 0; }
    size_t size() const noexcept { return count_; }
    OrderId front() const noexcept { return pool_->slot(head_).order.order_id; }
    OrderId back() const noexcept { return pool_->slot(tail_).order.order_id; }

    const_iterator begin() const noexcept { return const_iterator(pool_, head_); }
    const_iterator end() const noexcept { return const_iterator(pool_, kInvalidSlot); }

private:
    OrderPool* pool_{nullptr};
    uint32_t head_{kInvalidSlot};
    uint32_t tail_{kInvalidSlot};
    size_t count_{0};
};

}  // namespace auctionlab

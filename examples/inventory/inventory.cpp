#include "inventory.hpp"

#include <limits>
#include <stdexcept>

namespace inventory {

void Stock::receive(const std::string& sku, int quantity) {
    if (quantity <= 0) {
        throw std::invalid_argument("quantity must be positive, not " + std::to_string(quantity));
    }
    int& count = items_[sku];
    if (quantity > std::numeric_limits<int>::max() - count) {
        throw std::length_error("count would overflow");
    }
    count += quantity;
}

bool Stock::release(const std::string& sku, int quantity) {
    if (quantity <= 0) {
        throw std::invalid_argument("quantity must be positive, not " + std::to_string(quantity));
    }
    const auto found = items_.find(sku);
    if (found == items_.end() || found->second < quantity) {
        return false;
    }
    found->second -= quantity;
    return true;
}

int Stock::count(const std::string& sku) const {
    const auto found = items_.find(sku);
    return found == items_.end() ? 0 : found->second;
}

std::map<std::string, int> Stock::items() const {
    return items_;
}

}

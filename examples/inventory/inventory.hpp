#pragma once

#include <map>
#include <string>

namespace inventory {

class Stock {
public:

    void receive(const std::string& sku, int quantity);

    bool release(const std::string& sku, int quantity);

    int count(const std::string& sku) const;

    std::map<std::string, int> items() const;

private:
    std::map<std::string, int> items_;
};

}

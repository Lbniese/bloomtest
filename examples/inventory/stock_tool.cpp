#include "inventory.hpp"

#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

namespace {

int usage() {
    std::cerr << "usage: stock_tool <file> count <sku>\n";
    return 64;
}

int report(inventory::Stock& stock, const std::string& sku) {

    std::cout << "{\"sku\": \"" << sku << "\", \"count\": " << stock.count(sku) << "}\n";
    return stock.items().count(sku) == 0 ? 2 : 0;
}

}

int main(int argc, char** argv) {
    if (argc != 4 || std::string(argv[2]) != "count") {
        return usage();
    }
    std::ifstream file(argv[1]);
    if (!file) {
        std::cerr << "stock_tool: cannot read " << argv[1] << "\n";
        return 66;
    }
    inventory::Stock stock;
    std::string line;
    int line_number = 0;
    while (std::getline(file, line)) {
        ++line_number;
        std::istringstream fields(line);
        std::string sku;
        int quantity = 0;
        if (!(fields >> sku >> quantity)) {
            std::cerr << "stock_tool: " << argv[1] << ":" << line_number << ": expected \"sku quantity\"\n";
            return 65;
        }
        try {
            stock.receive(sku, quantity);
        } catch (const std::exception& error) {
            std::cerr << "stock_tool: " << argv[1] << ":" << line_number << ": " << error.what() << "\n";
            return 65;
        }
    }
    return report(stock, argv[3]);
}

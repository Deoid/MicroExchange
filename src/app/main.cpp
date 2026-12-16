#include "microexchange/core/types.hpp"

#include <iostream>

int main() {
    std::cout << "MicroExchange node v" << microexchange::core::version_string()
              << " (integer paise/ticks core ready)\n";
    return 0;
}

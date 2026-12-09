#include <iostream>
#include <string>
#include "rb01.hpp"

using namespace payment_gateway;

void check(const std::string& name, const std::string& actual,
           const std::string& expected, int& failures) {
    if (actual != expected) {
        std::cerr << "[FAIL] " << name
                  << " -> expected: \"" << expected
                  << "\", got: \"" << actual << "\"\n";
        ++failures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

int main() {
    int failures = 0;

    // 1. Tarjetas válidas y expiradas (año actual: 2026)
    check("Valid card (future year)",
          Rb01::valid_expdate("0615", "2806"), "", failures);
    check("Expired card (past year)",
          Rb01::valid_expdate("0615", "2506"), "54", failures);

    // 2. Límites de mes de expiración
    check("Boundary: same month (valid)",
          Rb01::valid_expdate("0630", "2606"), "", failures);
    check("Boundary: month after expiration (expired)",
          Rb01::valid_expdate("0701", "2606"), "54", failures);
    check("Boundary: Dec into Jan (expired)",
          Rb01::valid_expdate("0101", "2512"), "54", failures);
    check("Boundary: Dec into Jan (valid)",
          Rb01::valid_expdate("1231", "2701"), "", failures);

    // 3. Fechas inválidas (DE 13)
    check("Invalid date: month 13",
          Rb01::valid_expdate("1301", "2806"), "30", failures);
    check("Invalid date: day 32",
          Rb01::valid_expdate("0132", "2806"), "30", failures);
    check("Invalid date: 31 April",
          Rb01::valid_expdate("0431", "2806"), "30", failures);
    check("Invalid date: 29 Feb in non-leap year (2026)",
          Rb01::valid_expdate("0229", "2806"), "30", failures);

    // 4. Formatos inválidos o vacíos (DE 13 y DE 14)
    check("Missing DE 13",
          Rb01::valid_expdate("", "2806"), "30", failures);
    check("Missing DE 14",
          Rb01::valid_expdate("0615", ""), "30", failures);
    check("Invalid DE 14 month (13)",
          Rb01::valid_expdate("0615", "2813"), "30", failures);
    check("Invalid DE 14 non-digits",
          Rb01::valid_expdate("0615", "28AB"), "30", failures);

    if (failures > 0) {
        std::cerr << "\nTotal failures: " << failures << "\n";
        return 1;
    }

    std::cout << "\nAll RB-01 unit tests passed!\n";
    return 0;
}
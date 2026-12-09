#pragma once
#include <string>

namespace payment_gateway {

class Rb01 {
public:
    static std::string valid_expdate(std::string date, std::string expdate);
};

} // namespace payment_gateway
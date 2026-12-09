#include "rb01.hpp"
#include <ctime>
#include <stdexcept>
#include <string>

namespace payment_gateway {
namespace {
std::string transaction_date(const std::string& mmdd) {
    if (mmdd.size() != 4 || mmdd.find_first_not_of("0123456789") != std::string::npos)
        throw std::runtime_error("invalid transaction date");
    const int mm = std::stoi(mmdd.substr(0, 2)), dd = std::stoi(mmdd.substr(2, 2));
    if (mm < 1 || mm > 12 || dd < 1 || dd > 31)
        throw std::runtime_error("invalid transaction date");
    std::time_t current = std::time(nullptr);
    std::tm now{}; gmtime_r(&current, &now);
    std::tm candidate = now;
    candidate.tm_mon = mm - 1; candidate.tm_mday = dd;
    candidate.tm_hour = 12; candidate.tm_min = 0; candidate.tm_sec = 0;
    candidate.tm_isdst = 0;
    std::time_t timestamp = timegm(&candidate);
    if (timestamp > current + 15552000) candidate.tm_year -= 1;
    else if (timestamp < current - 15552000) candidate.tm_year += 1;
    candidate.tm_hour = 12;
    timestamp = timegm(&candidate);
    std::tm checked{}; gmtime_r(&timestamp, &checked);
    if (checked.tm_mon != mm - 1 || checked.tm_mday != dd)
        throw std::runtime_error("date not valid");
    char result[11]; std::strftime(result, sizeof(result), "%Y-%m-%d", &checked);
    return result;
}
} // namespace

std::string Rb01::valid_expdate(std::string date, std::string expdate) {
    if (expdate.size() != 4 || expdate.find_first_not_of("0123456789") != std::string::npos)
        return "30";

    std::string tx_date;
    try { tx_date = transaction_date(date); } catch (...) { return "30"; }

    int txMonth  = std::stoi(tx_date.substr(5, 2));
    int txYear   = std::stoi(tx_date.substr(0, 4)) % 100;
    int expYear  = std::stoi(expdate.substr(0, 2));
    int expMonth = std::stoi(expdate.substr(2, 2));

    if (expMonth < 1 || expMonth > 12 || expYear < 0 || expYear > 99) return "30";
    return (expYear * 100 + expMonth) >= (txYear * 100 + txMonth) ? "" : "54";
}

} // namespace payment_gateway
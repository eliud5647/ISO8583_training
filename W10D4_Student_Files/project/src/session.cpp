#include "session.hpp"
#include "logger.hpp"
#include "iso8583_parser.hpp"
#include "database.hpp"
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unistd.h>


namespace payment_gateway {
    
std::string utc_now() {
    std::time_t now = std::time(nullptr);
    std::tm utc{};
    gmtime_r(&now, &utc);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &utc);
    return buf;
}

bool is_all_digits(const std::string& s) {
    return !s.empty() && std::all_of(s.begin(), s.end(), [](unsigned char c) {
        return std::isdigit(c);
    });
}

std::string trim_right(std::string s) {
    auto pos = s.find_last_not_of(' ');
    return (pos == std::string::npos) ? "" : s.substr(0, pos + 1);
}

std::string format_de13(const std::string& de13) {
    int month = std::stoi(de13.substr(0, 2));
    int day   = std::stoi(de13.substr(2, 2));

    std::time_t now = std::time(nullptr);
    std::tm utc{};
    gmtime_r(&now, &utc);

    int year = utc.tm_year + 1900;
    int cur_month = utc.tm_mon + 1;

    if (month - cur_month > 6) {
        year -= 1; // Hoy es enero y llegó una transacción de diciembre
    } else if (cur_month - month > 6) {
        year += 1; // Hoy es diciembre y llegó una transacción de enero
    }

    char buf[16];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d", year, month, day);
    return buf;
}

bool is_valid_request_mti(std::string_view mti) {
    return mti == "0100" || mti == "0200" || mti == "0220" || mti == "0420";
}

bool is_valid_response_mti(std::string_view mti) {
    return mti == "0110" || mti == "0210" || mti == "0230" || mti == "0430";
}

bool is_valid_mti(std::string_view mti) {
    return is_valid_request_mti(mti) || is_valid_response_mti(mti);
}

void Session::observe_frames(std::string& pending,const char* data,std::size_t size,const char* direction) {
    constexpr std::size_t header_size=2;
    constexpr std::size_t max_frame_size=65535;
    pending.append(data,size);
    static const Iso8583Parser parser{};
    while(pending.size()>=header_size) {
        const auto b0=static_cast<unsigned char>(pending[0]);
        const auto b1=static_cast<unsigned char>(pending[1]);
        const std::size_t length=(static_cast<std::size_t>(b0)<<8U)|b1;
        if(length==0 || length>max_frame_size){log(std::string(direction)+" invalid frame length");pending.clear();return;}
        if(pending.size()-header_size<length)return;
        const std::string payload=pending.substr(header_size,length);
        try {
            const auto message=parser.parse(payload);
            // DAY 4 TODO: persist request/response business data here.
            // Read ISO8583_DB_PATH (same file across workers), own a per-work
            // Database, and correlate by STAN + RRN + transaction_date
            // Never block forwarding on SQLite failure or log sensitive fields.

            try{
                
                if(is_valid_mti(message.mti)){
                    Database db(std::getenv("ISO8583_DB_PATH"));
                    if(is_valid_request_mti(message.mti)){
                        if (!message.present[11] || !message.present[13] || !message.present[37]) {
                            throw std::runtime_error("Missing correlation fields in response (DE11/DE13/DE37)");
                        }
                        
                        auto tx = db.begin_transaction();
                        auto st = db.prepare(
                        "INSERT INTO transactions (stan, rrn, transaction_date, merchant_ref, operation, amount_minor, currency, created_at) "
                        "VALUES (:stan, :rrn, :day, :merc, :op, :amt, :curr, :now)");
                        if(!is_all_digits(message.fields[11]) || !is_all_digits(message.fields[4]) || 
                        !is_all_digits(message.fields[13]) || !is_all_digits(message.fields[49])){
                            throw std::runtime_error("invalid stan");
                        }
                        st.bind(":stan", message.fields[11]);
                        st.bind(":rrn", message.fields[37]);
                        st.bind(":day", format_de13(message.fields[13]));
                        st.bind(":merc", trim_right(message.fields[42]));
                        std::string operation;
                        if (message.mti == "0100") {
                            operation = "AUTHORIZATION";
                        } else if (message.mti == "0200") {
                            operation = "FINANCIAL";
                        } else if (message.mti == "0220") {
                            operation = "ADVICE";
                        } else if (message.mti == "0420") {
                            operation = "REVERSAL";
                        } else {
                            
                        }
                        st.bind(":op", operation);
                        st.bind(":amt", std::stoll(message.fields[4]));
                        st.bind(":curr", message.fields[49]);
                        st.bind(":now",utc_now());
                        st.step();
                        tx.commit();
                    }else{
                       if (!message.present[11] || !message.present[13] || !message.present[37] || !message.present[39]) {
                            throw std::runtime_error("Missing correlation fields in response (DE11/DE13/DE37/DE39)");
                        }
                        std::string status;
                        if(message.fields[39] == "00"){
                            status = "APPROVED";
                        }else{
                            status= "DECLINED";
                        }
                        auto tx = db.begin_transaction();
                        auto st = db.prepare(
                            "UPDATE transactions "
                            "SET status = :status, outcome_code = :code, completed_at = :now "
                            "WHERE stan = :stan AND rrn = :rrn AND transaction_date = :day AND status = 'PENDING'"
                        );

                        st.bind(":status", status);
                        if (!message.fields[39].empty()) {
                            st.bind(":code", message.fields[39]);
                        } else {
                            st.bind_null(2);
                        }
                        st.bind(":now", utc_now());
                        st.bind(":stan", message.fields[11]);
                        st.bind(":rrn", message.fields[37]);
                        st.bind(":day", format_de13(message.fields[13]));

                        st.step();
                        int updated = db.changes();
                        tx.commit();

                        if (updated == 0) {
                            
                        }
                    }


                }
            }catch(...){
                
            }

            const auto count=std::count(message.present.begin(),message.present.end(),true);
            log(std::string(direction)+" ISO8583 MTI="+message.mti+" fields="+std::to_string(count));
        } catch(const ParseError& error) {log(std::string(direction)+" unparsed ISO8583 frame: "+error.what());}
        pending.erase(0,header_size+length);
    }
}
Session::Session(asio::io_context& io,tcp::endpoint destination)
    : client_(io),authorizer_(io),destination_(destination) {}
tcp::socket& Session::client(){return client_;}
void Session::start() {
    boost::system::error_code error;
    authorizer_.connect(destination_,error);
    if(error){log("Authorizer connection failed: "+error.message());stop();return;}
    read_client();read_authorizer();
}
void Session::read_client() {
    auto self=shared_from_this();
    client_.async_read_some(asio::buffer(to_authorizer_),[self](const boost::system::error_code& error,std::size_t bytes){
        if(self->stopped_)return;
        if(error==asio::error::eof){self->client_eof_=true;self->half_close(self->authorizer_);self->finish_if_done();}
        else if(error){self->stop();}
        else {
            self->observe_frames(self->pending_requests_,self->to_authorizer_.data(),bytes,"request");
            asio::async_write(self->authorizer_,asio::buffer(self->to_authorizer_.data(),bytes),[self](const boost::system::error_code& write_error,std::size_t){
                if(write_error)self->stop();
                else if(!self->stopped_)self->read_client();
            });
        }
    });
}
void Session::read_authorizer() {
    auto self=shared_from_this();
    authorizer_.async_read_some(asio::buffer(to_client_),[self](const boost::system::error_code& error,std::size_t bytes){
        if(self->stopped_)return;
        if(error==asio::error::eof){self->authorizer_eof_=true;self->half_close(self->client_);self->finish_if_done();}
        else if(error){self->stop();}
        else {
            self->observe_frames(self->pending_responses_,self->to_client_.data(),bytes,"response");
            asio::async_write(self->client_,asio::buffer(self->to_client_.data(),bytes),[self](const boost::system::error_code& write_error,std::size_t){
                if(write_error)self->stop();
                else if(!self->stopped_)self->read_authorizer();
            });
        }
    });
}
void Session::half_close(tcp::socket& socket) {
    boost::system::error_code ignored;
    socket.shutdown(tcp::socket::shutdown_send,ignored);
}
void Session::finish_if_done(){if(client_eof_ && authorizer_eof_)stop();}
void Session::stop(){
    if(stopped_)return;
    stopped_=true;
    boost::system::error_code ignored;
    client_.close(ignored);
    authorizer_.close(ignored);
}
void serve_client(tcp::socket::native_handle_type fd,tcp::endpoint destination){
    try {
        asio::io_context io;
        auto session=std::make_shared<Session>(io,destination);
        boost::system::error_code error;
        session->client().assign(tcp::v4(),fd,error);
        if(error){::close(fd);throw std::runtime_error("Socket assignment: "+error.message());}
        session->start();io.run();
    }catch(const std::exception& error){log(std::string("Session failure: ")+error.what());}
}

}
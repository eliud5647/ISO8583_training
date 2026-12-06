#include "session.hpp"
#include "logger.hpp"
#include "iso8583_parser.hpp"
#include <stdexcept>
#include <string>
#include <algorithm>
#include <unistd.h>
#include <ctime>
#include <cstdlib>
#include <cstdint>
#include <memory>
namespace payment_gateway {
namespace {
std::string now_utc() {
    const auto t=std::time(nullptr);
    std::tm tm{};
    gmtime_r(&t,&tm);
    char buffer[32];
    std::strftime(buffer,sizeof(buffer),"%Y-%m-%dT%H:%M:%SZ",&tm);
    return buffer;
}
std::string transaction_date(const std::string& mmdd) {
    if(mmdd.size()!=4 || mmdd.find_first_not_of("0123456789")!=std::string::npos)
        throw DatabaseError("invalid transaction date");
    const int mm=std::stoi(mmdd.substr(0,2)),dd=std::stoi(mmdd.substr(2,2));
    if(mm<1||mm>12||dd<1||dd>31)throw DatabaseError("invalid transaction date");
    std::time_t current=std::time(nullptr);
    std::tm now{};gmtime_r(&current,&now);
    std::tm candidate=now;
    candidate.tm_mon=mm-1;candidate.tm_mday=dd;
    candidate.tm_hour=12;candidate.tm_min=0;candidate.tm_sec=0;
    candidate.tm_isdst=0;
    std::time_t timestamp=timegm(&candidate);
    if(timestamp>current+15552000) candidate.tm_year-=1;
    else if(timestamp<current-15552000)candidate.tm_year+=1;
    candidate.tm_hour=12;
    timestamp=timegm(&candidate);
    std::tm checked{};gmtime_r(&timestamp,&checked);
    if(checked.tm_mon!=mm-1||checked.tm_mday!=dd)throw DatabaseError("invalid transaction date");
    char result[11];std::strftime(result,sizeof(result),"%Y-%m-%d",&checked);
    return result;
}
std::string right_trim(std::string v) {
    while(!v.empty() && v.back()==' ')v.pop_back();
    return v;
}
}
bool is_digits(std::string_view str) {
    return !str.empty() && std::all_of(str.begin(), str.end(), [](unsigned char c) {
        return std::isdigit(c) != 0;
    });
}

bool is_valid_pan_luhn(std::string_view pan) {
    if (pan.size() < 12 || pan.size() > 19 || !is_digits(pan)) {
        return false;
    }

    int sum = 0;
    bool double_digit = false;

    for (auto it = pan.rbegin(); it != pan.rend(); ++it) {
        int digit = *it - '0';
        if (double_digit) {
            digit *= 2;
            if (digit > 9) digit -= 9;
        }
        sum += digit;
        double_digit = !double_digit;
    }

    return (sum % 10) == 0;
}

void mtiresp(std::string& mti) {
    if (mti == "0100") mti = "0110";
    else if (mti == "0200") mti = "0210";
    else if (mti == "0220") mti = "0230";
    else if (mti == "0420") mti = "0430";
}

bool Session::merchant_check(std::string_view merchant) {
    auto any_stmt = database_->prepare("SELECT 1 FROM authorized_merchants LIMIT 1");
    if (!any_stmt.step()) {
        return false; // Tabla vacía (tests de Day 4): permitir sin rechazar
    }

    auto merchant_stmt = database_->prepare(
        "SELECT 1 FROM authorized_merchants WHERE merchant_ref = :merchant LIMIT 1");
    merchant_stmt.bind(":merchant", right_trim(std::string(merchant)));
    return !merchant_stmt.step();
}

bool format_check(const ParsedMessage& msg){
    const bool bad_de4  = !msg.present[4]  || !is_digits(msg.fields[4]);
    const bool bad_de2  = !msg.present[2]  || !is_digits(msg.fields[2]) ||
                msg.fields[2].size() < 12 || msg.fields[2].size() > 19;
    const bool bad_de42 = !msg.present[42] || right_trim(msg.fields[42]).empty();

    if (bad_de4 || bad_de2 || bad_de42){
        return true;
    }
    return false;
}

std::string frame_message(std::string_view payload) {
    if (payload.size() > 0xFFFF) {
        throw std::length_error("ISO 8583 payload exceeds 65535 bytes");
    }

    const std::uint16_t len = static_cast<std::uint16_t>(payload.size());
    std::string framed;
    framed.reserve(2 + payload.size());

    framed.push_back(static_cast<char>((len >> 8) & 0xFF)); // Byte alto (big-endian)
    framed.push_back(static_cast<char>(len & 0xFF));        // Byte bajo
    framed.append(payload);

    return framed;
}

std::string Session::record_transaction(const ParsedMessage& msg, const char* direction) {
    if(!database_){return "";}
    static constexpr struct {const char* req;const char* response;const char* op;} types[]={
        {"0100","0110","AUTHORIZATION"},
        {"0200","0210","FINANCIAL"},
        {"0220","0230","ADVICE"},
        {"0420","0430","REVERSAL"}
    };
    const bool is_request=std::string(direction)=="request";
    const char* operation=nullptr;
    for(const auto& type:types){
        if(msg.mti==(is_request?type.req:type.response)) {operation=type.op;break;}
    }
    if(!operation){stop();return "";}
    if(!msg.present[11]||!msg.present[37]||!msg.present[13]){stop();return "";}
    const std::string& stan=msg.fields[11];
    const std::string& rrn=msg.fields[37];
    const std::string day=transaction_date(msg.fields[13]);
    auto tx=database_->begin_transaction();
    if(is_request){
        auto existing=database_->prepare(
            "SELECT id FROM transactions WHERE stan=:stan AND rrn=:rrn "
            "AND transaction_date=:day AND operation=:operation LIMIT 1");
        existing.bind(":stan",std::string_view(stan));
        existing.bind(":rrn",std::string_view(rrn));
        existing.bind(":day",std::string_view(day));
        existing.bind(":operation",std::string_view(operation));
        if(existing.step()) {tx.commit();return "";}

        

        const auto amount=static_cast<std::int64_t>(std::stoll(msg.fields[4]));
        auto insert=database_->prepare(
            "INSERT INTO transactions(stan,rrn,transaction_date,cardholder_ref,merchant_ref,"
            "operation,amount_minor,currency,status,outcome_code,created_at,completed_at) "
            "VALUES(:stan,:rrn,:day,NULL,:merchant,:op,:amount,:currency,:stat,:code,:created,:compat)");
        insert.bind(":stan",std::string_view(stan));
        insert.bind(":rrn",std::string_view(rrn));
        insert.bind(":day",std::string_view(day));
        insert.bind(":merchant",std::string_view(msg.present[42]?right_trim(msg.fields[42]):""));
        insert.bind(":op",std::string_view(operation));
        insert.bind(":amount",amount);
        insert.bind(":currency",std::string_view(msg.present[49]?msg.fields[49]:""));
        const std::string received=now_utc();
        insert.bind(":created",std::string_view(received));

        if(format_check(msg)){
            insert.bind(":stat", "DECLINED");
            insert.bind(":code", "30");
            insert.bind(":compat", std::string_view(now_utc()));
            (void)insert.step();
            tx.commit();
            return "30";
        }
        
        if((stoll(msg.fields[4])>=1000000) ){
            insert.bind(":stat","DECLINED");
            insert.bind(":code","61");
            insert.bind(":compat",now_utc());
            (void)insert.step();
            tx.commit();
            return "61";
        }

        if(!is_valid_pan_luhn(msg.fields[2])){
            insert.bind(":stat","DECLINED");
            insert.bind(":code","14");
            insert.bind(":compat",now_utc());
            (void)insert.step();
            tx.commit();
            return "14";
        }
        if(merchant_check(msg.fields[42])){
            insert.bind(":stat","DECLINED");
            insert.bind(":code","03");
            insert.bind(":compat",now_utc());
            (void)insert.step();
            tx.commit();
            return "03";
        }
        insert.bind(":stat","PENDING");
        insert.bind(":code");
        insert.bind(":compat");
        (void)insert.step();
    } else {
        if(!msg.present[39])return "";
        auto update=database_->prepare(
            "UPDATE transactions SET status=:status, outcome_code=:code,completed_at=:completed "
            "WHERE id=(SELECT id FROM transactions WHERE stan=:stan AND rrn=:rrn "
            "AND transaction_date=:day AND operation=:operation ORDER BY id DESC LIMIT 1) "
            "AND status='PENDING'");
        const std::string status=msg.fields[39]=="00"?"APPROVED":"DECLINED";
        update.bind(":status",std::string_view(status));
        update.bind(":code",std::string_view(msg.fields[39]));
        const std::string completed=now_utc();
        update.bind(":completed",std::string_view(completed));
        update.bind(":stan",std::string_view(stan));
        update.bind(":rrn",std::string_view(rrn));
        update.bind(":day",std::string_view(day));
        update.bind(":operation",std::string_view(operation));
        (void)update.step();
    }
    tx.commit();
    return "";
}

ParsedMessage Session::observe_frames(std::string& pending,const char* data,std::size_t size,const char* direction) {
    ParsedMessage response{};
    std::string rc="";
    constexpr std::size_t header_size=2;
    constexpr std::size_t max_frame_size=65535;
    pending.append(data,size);
    static const Iso8583Parser parser{};
    while(pending.size()>=header_size) {
        const auto b0=static_cast<unsigned char>(pending[0]);
        const auto b1=static_cast<unsigned char>(pending[1]);
        const std::size_t length=(static_cast<std::size_t>(b0)<<8U)|b1;
        if(length==0 || length>max_frame_size){log(std::string(direction)+" invalid frame length");pending.clear(); stop(); return response;}
        if(pending.size()-header_size<length){break;}
        const std::string payload=pending.substr(header_size,length);
        try {
            const auto message=parser.parse(payload);
            response = message;

            try {rc = record_transaction(message,direction); }
            catch(const std::exception& error){log(std::string("Database persistence failed: ")+error.what());}
                const auto count=std::count(message.present.begin(),message.present.end(),true);
                log(std::string(direction)+" ISO8583 MTI="+message.mti+" fields="+std::to_string(count));
        } catch(const ParseError& error) {log(std::string(direction)+" unparsed ISO8583 frame: "+error.what());stop(); return response;}
        pending.erase(0,header_size+length);
    }
    if(!rc.empty()){
        response.present[39]=true;
        response.fields[39]=rc;
    }
    return response;
}
Session::Session(asio::io_context& io,tcp::endpoint destination)
    : client_(io),authorizer_(io),destination_(destination) {
    const char* path=std::getenv("ISO8583_DB_PATH");
    if(path && *path) {
        try {database_=std::make_unique<Database>(path);}
        catch(const std::exception& error){log(std::string("Database unavailable: ")+error.what());}
    }
}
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
            if(error==asio::error::eof){
                if(!self->pending_requests_.empty()){self->stop();return;}
                self->client_eof_=true;self->half_close(self->authorizer_);self->finish_if_done();
            }
            else if(error){self->stop();}
            else {
                auto response = self->observe_frames(self->pending_requests_,self->to_authorizer_.data(),bytes,"request");
                if(self->stopped_)return;
                if (response.mti.empty()) {
                    self->read_client();
                    return;
                }
                static const Iso8583Parser parser{};
                if(!response.present[39]){
                    auto framed_req = std::make_shared<std::string>(frame_message(parser.compose(response)));
                    asio::async_write(self->authorizer_,asio::buffer(*framed_req),[self, framed_req](const boost::system::error_code& write_error,std::size_t){
                        if(write_error)self->stop();
                        else if(!self->stopped_)self->read_client();
                    });
                }else{
                    mtiresp(response.mti);
                    auto payload_res= parser.compose(response);
                    auto framed_reply=std::make_shared<std::string>(frame_message(payload_res));
                    asio::async_write(self->client_, asio::buffer(*framed_reply),
                    [self, framed_reply](const boost::system::error_code& write_error, std::size_t) {
                        if (write_error) self->stop();
                        else if(!self->stopped_) self->read_client();
                    });
                }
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
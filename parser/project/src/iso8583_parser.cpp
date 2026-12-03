#include "iso8583_parser.hpp"
#include <algorithm>
#include <utility>
#include <vector>

bool is_all_digits(const std::string& s) {
    return !s.empty() && std::all_of(s.begin(), s.end(), [](unsigned char c) {
        return std::isdigit(c);
    });
}

static uint8_t hex_to_nibble(char c) {
    if (c >= '0' && c <= '9') return static_cast<uint8_t>(c - '0');
    if (c >= 'A' && c <= 'F') return static_cast<uint8_t>(c - 'A' + 10);
    if (c >= 'a' && c <= 'f') return static_cast<uint8_t>(c - 'a' + 10);
    throw payment_gateway::ParseError("Invalid hex character in bitmap");
}

namespace payment_gateway {

Iso8583Parser::Iso8583Parser(FieldTable fields)
    : fields_(std::move(fields)) {}

Iso8583Parser::FieldTable Iso8583Parser::nibss_fields() {
    FieldTable table{};
    table[2]   = {FieldFormat::llvar,  19};  // Primary Account Number (LLVAR n..19)
    table[3]   = {FieldFormat::fixed,   6};  // Processing Code (an 6)
    table[4]   = {FieldFormat::fixed,  12};  // Amount, Transaction (n 12)
    table[7]   = {FieldFormat::fixed,  10};  // Transmission Date and Time (MMDDhhmmss, n 10)
    table[11]  = {FieldFormat::fixed,   6};  // System Trace Audit Number (n6)
    table[12]  = {FieldFormat::fixed,   6};  // Time, Local Transaction (Hhmmss, n6)
    table[13]  = {FieldFormat::fixed,   4};  // Date, Local Transaction (MMDD, n4)
    table[14]  = {FieldFormat::fixed,   4};  // Date, Expiration (YYMM, n4)
    table[18]  = {FieldFormat::fixed,   4};  // Merchant Type (n4)
    table[22]  = {FieldFormat::fixed,   3};  // POS Entry Mode (N3)
    table[25]  = {FieldFormat::fixed,   2};  // POS Condition Code (n2)
    table[32]  = {FieldFormat::llvar,  11};  // Acquiring Institution ID Code (LLVAR an..11)
    table[35]  = {FieldFormat::llvar,  37};  // Track 2 Data (LLVAR z..37)
    table[37]  = {FieldFormat::fixed,  12};  // Retrieval Reference Number (an 12)
    table[39]  = {FieldFormat::fixed,   2};  // Response Code (an 2)
    table[41]  = {FieldFormat::fixed,   8};  // Card Acceptor Terminal ID (ans 8)
    table[42]  = {FieldFormat::fixed,  15};  // Card Acceptor ID Code (ans 15)
    table[49]  = {FieldFormat::fixed,   3};  // Currency Code, Transaction (n3)
    table[55]  = {FieldFormat::lllvar, 510}; // ICC System Related Data (LLLVAR ANS..510)
    table[123] = {FieldFormat::lllvar, 15};  // POS Data Code (LLLVAR an15)

    // TODO 4: Describe the supported NIBSS Data Elements.
    // Example syntax (check the specification before entering a DE):
    // table[3] = {FieldFormat::fixed, 6};
    // For FIXED, 'maximum' is the exact field width.
    // For LLVAR/LLLVAR, 'maximum' is the largest allowed data length.

    return table;
}

std::string Iso8583Parser::parse_fixed(const std::string& wire,
                                       std::size_t& offset,
                                       std::size_t length) {
    // TODO 1: Check the remaining bytes, extract and advance the offset.
    // Secure coding hint: check 'offset > wire.size()' FIRST. Then compare
    // 'length > wire.size() - offset' to avoid addition overflow.
    if (offset > wire.size() || length > wire.size() - offset) {
        throw ParseError("truncated field");
    }
    auto value = wire.substr(offset, length);
    offset += length;
    return value;
    (void)wire;
    (void)offset;
    (void)length;
    throw ParseError("TODO: parse_fixed");
}

std::string Iso8583Parser::parse_llvar(const std::string& wire,
                                       std::size_t& offset,
                                       std::size_t maximum) {
    // TODO 2: Read and validate a TWO-digit decimal length prefix.
    // Reject non-digits, oversized lengths and truncated values.
    if (offset > wire.size() || 2 > wire.size() - offset) {
        throw ParseError("truncated field");
    }
    auto prefix_str = wire.substr(offset, 2);
    if (prefix_str.length()!=2 || !is_all_digits(prefix_str) ){
        throw ParseError("prefix parsing error");
    }
    size_t prefix_int=std::stoul(prefix_str);
    offset += 2;
    if (prefix_int>maximum){
        throw ParseError("Prefix lenght exceed maximum");
    }
    if (offset > wire.size() || prefix_int > wire.size() - offset) {
        throw ParseError("truncated field");
    }
    auto value = wire.substr(offset, prefix_int);
    offset += prefix_int;

    return value;
}

std::string Iso8583Parser::parse_lllvar(const std::string& wire,
                                        std::size_t& offset,
                                        std::size_t maximum) {
    // TODO 2: Same operation, with a THREE-digit decimal length prefix.
    // Consider sharing a private helper with parse_llvar.

    if (offset > wire.size() || 3 > wire.size() - offset) {
        throw ParseError("truncated field");
    }
    auto prefix_str = wire.substr(offset, 3);
    if (prefix_str.length()!=3 || !is_all_digits(prefix_str) ){
        throw ParseError("prefix parsing error");
    }
    size_t prefix_int=std::stoul(prefix_str);
    offset += 3;
    if (prefix_int>maximum){
        throw ParseError("Prefix length exceed maximum");
    }
    if (offset > wire.size() || prefix_int > wire.size() - offset) {
        throw ParseError("truncated field");
    }
    auto value = wire.substr(offset, prefix_int);
    offset += prefix_int;
    return value;
    
}

Iso8583Parser::PresenceMap Iso8583Parser::parse_bitmaps(
    const std::string& wire, std::size_t& offset) {
    // TODO 3: Decode primary and optional secondary ASCII-hex bitmaps.
    // Validate hex characters and guard every read against truncation.
    Iso8583Parser::PresenceMap fields;
    fields[0]=false;
    uint8_t nib;

    if (offset > wire.size() || 16 > wire.size() - offset) {
        throw ParseError("truncated bitmap");
    }
    size_t counter=1;
    for(size_t i=0;i<16;i++){

        nib=hex_to_nibble(wire[offset+i]);
        for(int j=0;j<4;j++){
            if(nib<<j&8){
                fields[counter]=true;
            }else{ fields[counter]=false;}
            counter++;   
        }
        
    }
    offset+=16;
    if(fields[1]==false){
        std::fill(fields.begin() + 65, fields.begin() + 129, false);
        return fields;
    }
    if (offset > wire.size() || 16 > wire.size() - offset) {
        throw ParseError("truncated bitmap");
    }

    for(size_t i=0;i<16;i++){

        nib=hex_to_nibble(wire[offset+i]);
        for(int j=0;j<4;j++){
            if(nib<<j&8){
                fields[counter]=true;
            }else{ fields[counter]=false;}
            counter++;   
        }
        
    }
    fields[1]=false;
    offset+=16;
    return fields;

}

ParsedMessage Iso8583Parser::parse(const std::string& payload) const {
    size_t offset=4;
    std::string wire=payload;
    ParsedMessage message;
    PresenceMap field_prece;
    std::array<std::string, 129> Data_elem;

    // TODO 5:
    // 1. Extract exactly four bytes of MTI.
    if (4 > payload.size()) {
        throw ParseError("truncated MTI");
    }
    std::string mti=payload.substr(0,4);
    if(!is_all_digits(mti)){
        throw ParseError("invalid MTI");
    }

    message.mti=mti;
    // 2. Decode bitmap(s).
    field_prece=parse_bitmaps(wire,offset);
    message.present=field_prece;
    // 3. For each present DE, look up fields_[de].
    // 4. Dispatch to FIXED, LLVAR or LLLVAR.
    for(size_t i=2;i<129;i++){
        if(field_prece[i]){
            switch(fields_[i].format){
                case FieldFormat::unused:
                    throw ParseError("field not used");
                break;
                case FieldFormat::fixed:
                    Data_elem[i]=parse_fixed(wire,offset,fields_[i].maximum);
                break;
                case FieldFormat::llvar:
                    Data_elem[i]=parse_llvar(wire,offset,fields_[i].maximum);
                break;
                case FieldFormat::lllvar:
                    Data_elem[i]=parse_lllvar(wire,offset,fields_[i].maximum);
                break;

                default:
                    throw ParseError("format error");
                break;

            }
        }
    }
    message.fields=Data_elem;
    if (offset != payload.size()) {
        throw ParseError("extra bytes after last field");
    }

    // 5. Reject unsupported DEs and extra bytes after the last field.
    // 6. Return only a complete ParsedMessage.
    return message;

}

} // namespace payment_gateway

#pragma once
#include <cstddef>
#include <cstdint>

static constexpr size_t DNS_BUF = 1232;
static constexpr uint32_t BLOCK_TTL = 60;
enum : uint16_t { QT_A = 1, QT_NS = 2, QT_SOA = 6, QT_AAAA = 28, QT_OPT = 41 };
enum : uint8_t { RC_NOERROR = 0, RC_FORMERR = 1, RC_SERVFAIL = 2, RC_NXDOMAIN = 3, RC_REFUSED = 5 };

struct Question {
    char name[254];      // normalizado: minúsculas, sem ponto final; "" = raiz
    uint8_t name_len;
    uint16_t qtype;
    uint16_t qclass;
    uint16_t end;        // offset logo após QCLASS
};

enum class ParseResult { Ok, Drop, FormErr };

ParseResult parse_query(const uint8_t* p, size_t n, Question& q);
size_t build_blocked(const uint8_t* query, const Question& q, uint8_t* out, size_t cap);
size_t build_rewrite(const uint8_t* query, const Question& q, uint32_t ipv4_be, uint8_t* out, size_t cap);
size_t build_rcode(const uint8_t* query, const Question& q, uint8_t rcode, uint8_t* out, size_t cap);
size_t build_header_only(const uint8_t* query, uint8_t rcode, uint8_t* out, size_t cap);  // FORMERR sem pergunta

uint16_t get_id(const uint8_t* p);
void set_id(uint8_t* p, uint16_t id);
uint8_t get_rcode(const uint8_t* p);
bool get_tc(const uint8_t* p);
bool response_matches(const uint8_t* p, size_t n, const Question& q);
uint32_t min_ttl(const uint8_t* p, size_t n, bool* ok);
void age_ttls(uint8_t* p, size_t n, uint32_t elapsed_s);

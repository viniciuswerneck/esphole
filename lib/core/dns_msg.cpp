#include "dns_msg.h"
#include <cstring>

static inline uint16_t rd16(const uint8_t* p) { return (uint16_t)((p[0] << 8) | p[1]); }
static inline uint32_t rd32(const uint8_t* p) { return ((uint32_t)rd16(p) << 16) | rd16(p + 2); }
static inline void wr16(uint8_t* p, uint16_t v) { p[0] = v >> 8; p[1] = v & 0xFF; }
static inline void wr32(uint8_t* p, uint32_t v) { wr16(p, v >> 16); wr16(p + 2, v & 0xFFFF); }

uint16_t get_id(const uint8_t* p) { return rd16(p); }
void set_id(uint8_t* p, uint16_t id) { wr16(p, id); }
uint8_t get_rcode(const uint8_t* p) { return p[3] & 0x0F; }
bool get_tc(const uint8_t* p) { return p[2] & 0x02; }

// Lê um nome sem compressão a partir de `off`. Grava normalizado em out (pode ser nullptr).
// Retorna o offset após o terminador, ou 0 se inválido.
static size_t read_plain_name(const uint8_t* p, size_t n, size_t off, char* out, uint8_t* out_len) {
    size_t len = 0;
    while (true) {
        if (off >= n) return 0;
        uint8_t l = p[off++];
        if (l == 0) break;
        if (l > 63) return 0;                       // compressão (0xC0) ou bits reservados
        if (off + l > n) return 0;
        if (len + (len ? 1 : 0) + l > 253) return 0;
        if (len) { if (out) out[len] = '.'; len++; }
        for (uint8_t i = 0; i < l; i++) {
            uint8_t c = p[off + i];
            if (c == 0 || c == '.') return 0;
            if (c >= 'A' && c <= 'Z') c += 32;
            if (out) out[len] = (char)c;
            len++;
        }
        off += l;
    }
    if (out) out[len] = 0;
    if (out_len) *out_len = (uint8_t)len;
    return off;
}

// Pula um nome em seção de recurso (aceita ponteiro de compressão no fim). 0 se inválido.
static size_t skip_name(const uint8_t* p, size_t n, size_t off) {
    for (int guard = 0; guard < 128; guard++) {
        if (off >= n) return 0;
        uint8_t l = p[off];
        if (l == 0) return off + 1;
        if ((l & 0xC0) == 0xC0) return off + 2 <= n ? off + 2 : 0;
        if (l > 63) return 0;
        off += 1 + l;
    }
    return 0;
}

ParseResult parse_query(const uint8_t* p, size_t n, Question& q) {
    if (!p || n < 12 || n > DNS_BUF) return ParseResult::Drop;
    if (p[2] & 0x80) return ParseResult::Drop;                 // é resposta
    size_t end = read_plain_name(p, n, 12, q.name, &q.name_len);
    if (!end || end + 4 > n) return ParseResult::Drop;
    q.qtype = rd16(p + end);
    q.qclass = rd16(p + end + 2);
    q.end = (uint16_t)(end + 4);
    uint8_t opcode = (p[2] >> 3) & 0x0F;
    if (opcode != 0 || rd16(p + 4) != 1 || rd16(p + 6) != 0 || rd16(p + 8) != 0 || rd16(p + 10) > 1)
        return ParseResult::FormErr;
    return ParseResult::Ok;
}

static size_t start_reply(const uint8_t* query, const Question& q, uint8_t rcode, uint16_t ancount, uint8_t* out, size_t cap) {
    if (q.end > cap) return 0;
    memcpy(out, query, q.end);
    out[2] = (uint8_t)(0x80 | (query[2] & 0x01));             // QR=1, OPCODE=0, AA=0, TC=0, RD copiado
    out[3] = (uint8_t)(0x80 | (rcode & 0x0F));                 // RA=1
    wr16(out + 4, 1); wr16(out + 6, ancount); wr16(out + 8, 0); wr16(out + 10, 0);
    return q.end;
}

static size_t add_answer(uint8_t* out, size_t pos, size_t cap, uint16_t type, const uint8_t* rdata, uint16_t rdlen) {
    if (pos + 12 + rdlen > cap) return 0;
    uint8_t* a = out + pos;
    wr16(a, 0xC00C); wr16(a + 2, type); wr16(a + 4, 1); wr32(a + 6, BLOCK_TTL); wr16(a + 10, rdlen);
    memcpy(a + 12, rdata, rdlen);
    return pos + 12 + rdlen;
}

size_t build_blocked(const uint8_t* query, const Question& q, uint8_t* out, size_t cap) {
    static const uint8_t zeros[16] = {0};
    bool a = q.qtype == QT_A, aaaa = q.qtype == QT_AAAA;
    size_t pos = start_reply(query, q, RC_NOERROR, (a || aaaa) ? 1 : 0, out, cap);
    if (!pos || !(a || aaaa)) return pos;
    return add_answer(out, pos, cap, q.qtype, zeros, a ? 4 : 16);
}

size_t build_rewrite(const uint8_t* query, const Question& q, uint32_t ipv4_be, uint8_t* out, size_t cap) {
    bool a = q.qtype == QT_A;
    size_t pos = start_reply(query, q, RC_NOERROR, a ? 1 : 0, out, cap);
    if (!pos || !a) return pos;
    uint8_t ip[4];
    memcpy(ip, &ipv4_be, 4);
    return add_answer(out, pos, cap, QT_A, ip, 4);
}

size_t build_rcode(const uint8_t* query, const Question& q, uint8_t rcode, uint8_t* out, size_t cap) {
    return start_reply(query, q, rcode, 0, out, cap);
}

size_t build_header_only(const uint8_t* query, uint8_t rcode, uint8_t* out, size_t cap) {
    if (cap < 12) return 0;
    memcpy(out, query, 2);
    out[2] = (uint8_t)(0x80 | (query[2] & 0x79));             // QR=1, opcode e RD copiados
    out[3] = (uint8_t)(0x80 | (rcode & 0x0F));
    memset(out + 4, 0, 8);
    return 12;
}

bool response_matches(const uint8_t* p, size_t n, const Question& q) {
    if (!p || n < 12 || !(p[2] & 0x80) || rd16(p + 4) != 1) return false;
    char name[254];
    uint8_t len = 0;
    size_t end = read_plain_name(p, n, 12, name, &len);
    if (!end || end + 4 > n) return false;
    return len == q.name_len && memcmp(name, q.name, len) == 0 && rd16(p + end) == q.qtype && rd16(p + end + 2) == q.qclass;
}

// Percorre os registros; cb(ptr_registro_ttl, type, rdata, rdlen, secao). Retorna false se malformado.
template <class F>
static bool walk_records(const uint8_t* p, size_t n, F cb) {
    if (n < 12) return false;
    size_t off = 12;
    for (uint16_t i = 0, qd = rd16(p + 4); i < qd; i++) {
        off = skip_name(p, n, off);
        if (!off || off + 4 > n) return false;
        off += 4;
    }
    uint16_t counts[3] = {rd16(p + 6), rd16(p + 8), rd16(p + 10)};
    for (int s = 0; s < 3; s++) {
        for (uint16_t i = 0; i < counts[s]; i++) {
            off = skip_name(p, n, off);
            if (!off || off + 10 > n) return false;
            uint16_t type = rd16(p + off), rdlen = rd16(p + off + 8);
            if (off + 10 + rdlen > n) return false;
            cb(off + 4, type, off + 10, rdlen, s);
            off += 10 + rdlen;
        }
    }
    return true;
}

uint32_t min_ttl(const uint8_t* p, size_t n, bool* ok) {
    uint32_t best = UINT32_MAX;
    bool nx = n >= 12 && get_rcode(p) == RC_NXDOMAIN;
    bool good = walk_records(p, n, [&](size_t ttl_off, uint16_t type, size_t rd_off, uint16_t rdlen, int sec) {
        if (sec == 2 || type == QT_OPT) return;
        uint32_t ttl = rd32(p + ttl_off);
        if (type == QT_SOA && sec == 1 && rdlen >= 20) {
            uint32_t minimum = rd32(p + rd_off + rdlen - 4);
            if (minimum < ttl) ttl = minimum;
        } else if (nx) {
            return;
        }
        if (ttl < best) best = ttl;
    });
    if (!good || best == UINT32_MAX) { if (ok) *ok = false; return 0; }
    if (ok) *ok = true;
    return best;
}

void age_ttls(uint8_t* p, size_t n, uint32_t elapsed_s) {
    walk_records(p, n, [&](size_t ttl_off, uint16_t type, size_t, uint16_t, int) {
        if (type == QT_OPT) return;
        uint32_t ttl = rd32(p + ttl_off);
        wr32(p + ttl_off, ttl > elapsed_s ? ttl - elapsed_s : 0);
    });
}

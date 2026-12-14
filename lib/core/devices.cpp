#include "devices.h"
#include <cstring>

static constexpr uint32_t MAGIC = 0x31564544;   // "DEV1"

Device* DeviceTable::by_ip(uint32_t ip) {
    for (int i = 0; i < n_; i++) if (dev_[i].ip == ip) return &dev_[i];
    return nullptr;
}
const Device* DeviceTable::by_ip(uint32_t ip) const {
    for (int i = 0; i < n_; i++) if (dev_[i].ip == ip) return &dev_[i];
    return nullptr;
}

// Entrada livre; com a tabela cheia, reaproveita a do aparelho visto há mais tempo.
Device* DeviceTable::slot(uint32_t now) {
    Device* d;
    if (n_ < MAX) d = &dev_[n_++];
    else {
        d = &dev_[0];
        for (int i = 1; i < MAX; i++) if (dev_[i].last_seen < d->last_seen) d = &dev_[i];
    }
    memset(d, 0, sizeof *d);
    d->mac_checked = now;
    return d;
}

void DeviceTable::record(uint32_t ip, const uint8_t* mac, bool blocked, uint32_t now, uint32_t day) {
    Device* d = nullptr;
    if (mac) {
        for (int i = 0; i < n_ && !d; i++) if (dev_[i].has_mac && memcmp(dev_[i].mac, mac, 6) == 0) d = &dev_[i];
        if (!d) {   // sem linha com este MAC: adota a linha só com IP, ou abre outra
            Device* old = by_ip(ip);
            d = (old && !old->has_mac) ? old : slot(now);
            memcpy(d->mac, mac, 6);
            d->has_mac = true;
        }
        d->mac_checked = now;
        // O IP agora é deste aparelho: tira de quem o tinha antes (o roteador reaproveita IPs).
        // Uma linha só com IP era este mesmo aparelho antes de o MAC aparecer: junta e apaga.
        for (int i = 0; i < n_; i++) {
            Device& o = dev_[i];
            if (&o == d || o.ip != ip) continue;
            if (o.has_mac) { o.ip = 0; continue; }
            if (o.day == d->day) { d->q_today += o.q_today; d->b_today += o.b_today; }
            else if (o.day > d->day) { d->day = o.day; d->q_today = o.q_today; d->b_today = o.b_today; }
            Device* last = &dev_[--n_];
            if (d == last) d = &o;   // a linha do aparelho muda de lugar
            o = *last;
            i--;
        }
    } else {
        d = by_ip(ip);
        if (!d) d = slot(now);
    }
    d->ip = ip;
    if (day > d->day) { d->day = day; d->q_today = d->b_today = 0; }   // dia só avança: reinício não zera
    d->q_today++;
    if (blocked) d->b_today++;
    d->last_seen = now;
}

bool DeviceTable::needs_mac(uint32_t ip, uint32_t now) const {
    const Device* d = by_ip(ip);
    if (!d) return true;
    return now - d->mac_checked >= (d->has_mac ? MAC_REFRESH_S : MAC_RETRY_S);
}

void DeviceTable::mac_lookup_failed(uint32_t ip, uint32_t now) {
    if (Device* d = by_ip(ip)) d->mac_checked = now;
}

int DeviceTable::sorted(Device* out, int max, uint32_t day) const {
    int k = 0;
    for (int i = 0; i < n_; i++) {   // inserção ordenada, mantendo só os max primeiros
        Device d = dev_[i];
        if (d.day < day) d.q_today = d.b_today = 0;
        int j = k < max ? k++ : max;
        while (j > 0 && out[j - 1].q_today < d.q_today) { if (j < max) out[j] = out[j - 1]; j--; }
        if (j < max) out[j] = d;
    }
    return k;
}

size_t DeviceTable::saved_size() { return sizeof(uint32_t) * 2 + sizeof(dev_); }

size_t DeviceTable::save(uint8_t* out, size_t cap) const {
    if (cap < saved_size()) return 0;
    uint32_t hdr[2] = {MAGIC, (uint32_t)n_};
    memcpy(out, hdr, sizeof hdr);
    memcpy(out + sizeof hdr, dev_, sizeof dev_);
    return saved_size();
}

bool DeviceTable::load(const uint8_t* in, size_t n) {
    uint32_t hdr[2];
    if (n == saved_size()) memcpy(hdr, in, sizeof hdr);
    if (n != saved_size() || hdr[0] != MAGIC || hdr[1] > (uint32_t)MAX) {
        memset(dev_, 0, sizeof dev_);
        n_ = 0;
        return false;
    }
    memcpy(dev_, in + sizeof hdr, sizeof dev_);
    n_ = (int)hdr[1];
    return true;
}

uint32_t local_day(uint32_t unix_s) { return unix_s < 3 * 3600 ? 0 : (unix_s - 3 * 3600) / 86400; }

void mac_to_hex(const uint8_t mac[6], char out[13]) {
    static const char H[] = "0123456789abcdef";
    for (int i = 0; i < 6; i++) { out[2 * i] = H[mac[i] >> 4]; out[2 * i + 1] = H[mac[i] & 15]; }
    out[12] = 0;
}

size_t sanitize_device_name(const char* name, char* out, size_t cap) {
    size_t k = 0;
    const char* p = name;
    for (; *p && k < 24 && k + 1 < cap; p++) {
        unsigned char c = (unsigned char)*p;
        if (c < 0x20 || c == 0x7F || c == '"' || c == '\\' || c == '<' || c == '>') continue;
        out[k++] = (char)c;
    }
    // Cortou no meio de um caractere UTF-8 (acentos): tira o pedaço que ficou.
    if (((unsigned char)*p & 0xC0) == 0x80) {
        while (k && ((unsigned char)out[k - 1] & 0xC0) == 0x80) k--;
        if (k && (unsigned char)out[k - 1] >= 0xC0) k--;
    }
    out[k] = 0;
    return k;
}

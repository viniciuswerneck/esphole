#include "screens.h"
#include <cstdio>
#include <cstring>
#include "screen_math.h"

// ---------- ícones ----------

static const char* const ICON_SHIELD[16] = {   // escudo com check: protegido
    "......####......", "...##########...", ".##############.", ".##############.",
    ".##############.", ".##########..##.", ".#########..###.", ".########..####.",
    ".##..###..#####.", "..##..#..#####..", "..###...######..", "...##########...",
    "....########....", ".....######.....", "......####......", ".......##.......",
};
static const char* const ICON_PAUSE[16] = {
    "................", "................", "...####..####...", "...####..####...",
    "...####..####...", "...####..####...", "...####..####...", "...####..####...",
    "...####..####...", "...####..####...", "...####..####...", "...####..####...",
    "...####..####...", "...####..####...", "................", "................",
};
static const char* const ICON_WARN[16] = {   // triângulo com "!"
    "................", ".......##.......", "......####......", "......####......",
    ".....######.....", ".....##..##.....", "....###..###....", "....###..###....",
    "...####..####...", "...####..####...", "..############..", "..#####..#####..",
    ".######..######.", ".##############.", "################", "................",
};
static const char* const ICON_WAIT[16] = {   // ampulheta
    ".##############.", ".##############.", "..#..........#..", "..##........##..",
    "...##......##...", "....##....##....", ".....##..##.....", "......####......",
    "......####......", ".....##..##.....", "....##....##....", "...##......##...",
    "..##..####..##..", "..#.########.#..", ".##############.", ".##############.",
};
static const char* const ICON_BLOCK[8] = {   // círculo cortado: bloqueado
    "..####..", ".#....#.", "#.#....#", "#..#...#", "#...#..#", "#....#.#", ".#....#.", "..####..",
};

// ---------- peças comuns ----------

static void title(Canvas& c, const char* t) { c.text(0, TITLE_Y, t); }

// Título à esquerda e um texto à direita na faixa amarela; o da direita some se não couber.
static void title_right(Canvas& c, const char* t, const char* r) {
    title(c, t);
    if (c.text_width(t) + 6 + c.text_width(r) <= OLED_W) c.right(TITLE_Y, r);
}

// Sinal do Wi-Fi: 4 barras crescentes; apagada vira um ponto na base.
static void wifi_bars(Canvas& c, int x, int y_bottom, int rssi) {
    int n = rssi_bars(rssi);
    for (int i = 0; i < 4; i++) {
        int h = 2 + i * 2;
        if (i < n) c.fill_rect(x + i * 4, y_bottom - h + 1, 3, h);
        else c.pixel(x + i * 4 + 1, y_bottom);
    }
}

// Linha de texto que nunca passa da largura disponível.
static void line(Canvas& c, int x, int y, const char* s, int scale = 1) {
    char buf[64];
    fit_text(buf, sizeof buf, s, OLED_W - x, scale);
    c.text(x, y, buf, scale);
}

// ---------- telas ----------

void draw_status(Canvas& c, const StatusModel& m) {
    c.text(0, TITLE_Y, "ESP Hole");
    wifi_bars(c, 113, TITLE_Y + 6, m.rssi);
    c.begin_content();

    const char* const* icon = m.kind == StatusKind::Ok       ? ICON_SHIELD
                              : m.kind == StatusKind::Paused ? ICON_PAUSE
                              : m.kind == StatusKind::Wait   ? ICON_WAIT
                                                             : ICON_WARN;
    c.art(0, 19, icon, 16);
    constexpr int TX = 22;
    if (c.text_width(m.status, 2) <= OLED_W - TX) c.text(TX, 20, m.status, 2);
    else line(c, TX, 23, m.status);   // não cabe grande: fonte normal, centrado no ícone
    line(c, TX, 38, m.detail);

    c.dotted_hline(0, OLED_W - 1, 49);
    c.art(0, 55, ICON_BLOCK, 8);
    char pct[8], l[32];
    snprintf(pct, sizeof pct, "%u%%", (unsigned)percent(m.day_blocked, m.day_queries));
    int px = OLED_W - c.text_width(pct);
    snprintf(l, sizeof l, "%u bloqueados", (unsigned)m.day_blocked);
    if (11 + c.text_width(l) > px - 4) snprintf(l, sizeof l, "%u bloq", (unsigned)m.day_blocked);
    c.text(11, 56, l);
    c.text(px, 56, pct);
}

void draw_chart(Canvas& c, const ChartModel& m) {
    char r[24];
    snprintf(r, sizeof r, "%u%% bloq", (unsigned)percent(m.day_blocked, m.day_queries));
    title_right(c, "24 horas", r);
    c.begin_content();

    int n = m.hours < 0 ? 0 : (m.hours > 24 ? 24 : m.hours);
    constexpr int TOP = 18, BASE = 52, H = BASE - TOP;   // barras em 18..51, eixo na 52
    uint8_t hq[24], hb[24];
    uint32_t mx = 0;
    for (int i = 0; i < n; i++) if (m.queries[i] > mx) mx = m.queries[i];
    bar_heights_scaled(m.queries, n, H, mx, hq);
    bar_heights_scaled(m.blocked, n, H, mx, hb);
    int x0 = (OLED_W - (n * 5 - 1)) / 2;
    for (int i = 0; i < n; i++) {
        int x = x0 + i * 5;
        if (hq[i]) {   // contorno = consultas
            int top = BASE - hq[i];
            c.hline(x, x + 3, top);
            c.vline(x, top, BASE - 1);
            c.vline(x + 3, top, BASE - 1);
        }
        uint8_t b = hb[i] > hq[i] ? hq[i] : hb[i];
        if (b) c.fill_rect(x, BASE - b, 4, b);   // cheio = bloqueadas
    }
    c.hline(0, OLED_W - 1, BASE);
    for (int i = n - 1; i >= 0; i -= 6) c.pixel(x0 + i * 5 + 1, BASE + 1);   // marca a cada 6 h, a partir de agora
    if (!mx) c.center(30, "sem dados ainda");

    char left[32], right[24];
    snprintf(left, sizeof left, "%u consultas", (unsigned)m.day_queries);
    snprintf(right, sizeof right, "%u/s", (unsigned)m.qps);
    if (c.text_width(left) + 6 + c.text_width(right) > OLED_W) snprintf(left, sizeof left, "%u", (unsigned)m.day_queries);
    c.text(0, 56, left);
    if (c.text_width(left) + 6 + c.text_width(right) <= OLED_W) c.right(56, right);
}

// Quebra o nome em linhas de até 21 caracteres, preferindo cortar logo depois de um ponto.
static int wrap_domain(const char* s, int* start, int* len, int max_lines) {
    constexpr int PER = 21;
    int n = 0, total = (int)strlen(s), pos = 0;
    while (pos < total && n < max_lines) {
        int take = total - pos < PER ? total - pos : PER;
        if (pos + take < total)
            for (int k = take; k > PER / 2; k--)
                if (s[pos + k - 1] == '.') { take = k; break; }
        start[n] = pos;
        len[n] = take;
        n++;
        pos += take;
    }
    return n;
}

void draw_last_blocked(Canvas& c, const char* name, uint32_t day_blocked, uint32_t now_ms) {
    title(c, "Bloqueado");
    c.art(OLED_W - 8, TITLE_Y - 1, ICON_BLOCK, 8);
    c.begin_content();
    if (!name || !name[0]) {
        c.center(29, "nenhum ainda");
    } else {
        int st[16], ln[16];
        int n = wrap_domain(name, st, ln, 16);
        int first = 0;
        if (n > 3) {   // rola uma linha a cada 1,5 s e para um pouco no fim
            int steps = n - 3 + 2;
            first = (int)((now_ms / 1500) % (uint32_t)steps);
            if (first > n - 3) first = n - 3;
        }
        int shown = n < 3 ? n : 3;
        int y0 = 19 + (3 - shown) * 5;   // nomes curtos ficam centrados
        for (int i = 0; i < shown; i++) {
            char part[22];
            snprintf(part, sizeof part, "%.*s", ln[first + i], name + st[first + i]);
            c.text(0, y0 + i * 10, part);
        }
    }
    c.dotted_hline(0, OLED_W - 1, 49);
    char l[32];
    snprintf(l, sizeof l, "%u bloqueios em 24h", (unsigned)day_blocked);
    if (c.text_width(l) > OLED_W) snprintf(l, sizeof l, "%u em 24h", (unsigned)day_blocked);
    c.text(0, 56, l);
}

void draw_system(Canvas& c, const SystemModel& m) {
    char v[24], l[48];
    snprintf(v, sizeof v, "v%s", m.version);
    title_right(c, "Sistema", v);
    c.begin_content();
    snprintf(l, sizeof l, "IP %s", m.ip);
    line(c, 0, 18, l);
    snprintf(l, sizeof l, "Ligado %ud %02uh%02um", (unsigned)(m.uptime_s / 86400), (unsigned)(m.uptime_s / 3600 % 24),
             (unsigned)(m.uptime_s / 60 % 60));
    line(c, 0, 27, l);
    snprintf(l, sizeof l, "Memoria livre %u KB", (unsigned)m.heap_kb);
    line(c, 0, 36, l);
    if (m.rssi) snprintf(l, sizeof l, "Sinal %d dBm", m.rssi);
    else snprintf(l, sizeof l, "Sinal: sem Wi-Fi");
    line(c, 0, 45, l);
    snprintf(l, sizeof l, "Reinicio: %s", m.reset_reason);
    line(c, 0, 54, l);
}

void draw_setup(Canvas& c, const char* ssid, const char* pass) {
    title(c, "Configurar Wi-Fi");
    c.begin_content();
    char l[64];
    line(c, 0, 19, "Conecte na rede:");
    line(c, 0, 29, ssid);
    snprintf(l, sizeof l, "Senha: %s", pass);
    line(c, 0, 41, l);
    line(c, 0, 54, "Abra 192.168.4.1");
}

void draw_countdown(Canvas& c, int seconds) {
    title(c, "Resetar Wi-Fi");
    c.begin_content();
    char n[8];
    snprintf(n, sizeof n, "%d", seconds < 0 ? 0 : (seconds > 999 ? 999 : seconds));
    c.center(20, n, 3);
    c.center(54, "solte para cancelar");
}

void draw_toast(Canvas& c, const char* msg) {
    title(c, "ESP Hole");
    c.begin_content();
    if (c.text_width(msg, 2) <= OLED_W) { c.center(33, msg, 2); return; }
    char buf[32];
    fit_text(buf, sizeof buf, msg, OLED_W);
    c.center(37, buf);
}

void draw_splash(Canvas& c) {
    c.center(0, "ESP Hole", 2);
    c.begin_content();
    c.center(36, "iniciando...");
}

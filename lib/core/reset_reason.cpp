#include "reset_reason.h"

// Valores do esp_reset_reason_t (ESP-IDF 5.x). No ESP32 clássico o botão EN e o
// reset pelo adaptador USB-serial também aparecem como POWERON.
const char* reset_reason_text(int code) {
    switch (code) {
        case 1: return "energia ou botao EN";
        case 2: return "pino de reset externo";
        case 3: return "reinicio pelo software";
        case 4: return "travamento (panic)";
        case 5: case 6: case 7: return "watchdog";
        case 8: return "saida do deep sleep";
        case 9: return "queda de tensao";
        default: return "desconhecido";
    }
}

bool reset_reason_is_problem(int code) { return code == 4 || code == 5 || code == 6 || code == 7 || code == 9; }

const char* reset_reason_short(int code) {
    switch (code) {
        case 1: return "energia";
        case 2: return "pino reset";
        case 3: return "software";
        case 4: return "travamento";
        case 5: case 6: case 7: return "watchdog";
        case 8: return "deep sleep";
        case 9: return "tensao";
        default: return "?";
    }
}

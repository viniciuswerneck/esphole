#pragma once

// Motivo do último reinício (código do esp_reset_reason_t) em texto curto, sem acentos,
// para o painel e o OLED. Sem dependência do IDF para poder testar no PC.
const char* reset_reason_text(int code);
// true para reinícios que indicam problema (travamento, watchdog, queda de tensão).
bool reset_reason_is_problem(int code);
// Versão curta (até 11 caracteres) para a tela de sistema do OLED.
const char* reset_reason_short(int code);

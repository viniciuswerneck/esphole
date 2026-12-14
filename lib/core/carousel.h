#pragma once
#include <cstdint>

// Carrossel das telas do OLED (status, gráfico, último bloqueado). Testável no PC.
// A tela 0 é a de status: é ela que mostra "Pausado, volta em …".
struct Carousel {
    int screen = 0;
    uint32_t changed_ms = 0;
    bool paused = false;
};

// Chamado a cada volta da tarefa do OLED. Quando a pausa começa ou acaba (painel, botão ou fim
// automático), vai direto para a tela de status e devolve true, para o display acender.
// Enquanto pausado, a rotação para na tela de status.
bool carousel_tick(Carousel& c, uint32_t now_ms, bool paused, uint32_t rotate_ms, int count);
// Clique: próxima tela, reiniciando o intervalo de rotação.
void carousel_next(Carousel& c, uint32_t now_ms, int count);

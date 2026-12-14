/* desenhos.h - ilustrações da máquina de pelúcia para o OLED */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "jogo.h"

// Pelúcia 8x8 (urso, coelho ou gato) centrada em (cx, cy)
void desenho_pelucia_mini(int cx, int cy, tipo_pelucia_t tipo, bool cor);

// Garra vista de cima (mira + zona de pegada) e vista de lado (abertura 0..100)
void desenho_garra_topo(int cx, int cy, int raio_zona, uint32_t quadro);
void desenho_garra_lado(int x, int y, int abertura);

// Monte de pelúcias no fundo da máquina (vista de lado)
void desenho_monte(int x, int y, int largura);

// Peças do "fliperama" (telas de standby, abertura, resultado, desligada)
void desenho_pelucia_grande(int cx, int cy, tipo_pelucia_t tipo, int escala);
void desenho_moeda(int cx, int cy, int r);
void desenho_power(int cx, int cy, int r);                 // símbolo de liga/desliga
void desenho_lampadas(int x, int y, int largura, int altura, uint32_t quadro);
void desenho_maquina_frente(int x, int y, bool acesa, uint32_t quadro);   // ~48x53
void desenho_confete(uint32_t quadro);

// Barra de progresso em blocos (estilo fliperama)
void desenho_barra(int x, int y, int largura, int altura, int pct);

// Ícones pequenos
void icone_vento(int x, int y);      // 7x8 (sopro)
void icone_trofeu(int x, int y);     // 7x8 (recorde)
void icone_raio(int x, int y);       // 6x8 (turbo)

/* telas.h - desenha a tela certa para o estado atual do bebedouro */
#pragma once

#include <stdint.h>
#include "bebedouro.h"

void tela_abertura(uint32_t quadro);                                  // animação de boot
void telas_desenhar(const dados_compartilhados_t *s, uint32_t quadro); // limpa o buffer e desenha

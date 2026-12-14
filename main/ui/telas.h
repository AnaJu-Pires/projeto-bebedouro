/* telas.h - desenha a tela certa para o estado atual da máquina de pelúcia */
#pragma once

#include <stdint.h>
#include "maquina.h"

void tela_abertura(uint32_t quadro);                                  // animação de boot
void telas_desenhar(const dados_compartilhados_t *s, uint32_t quadro); // limpa o buffer e desenha

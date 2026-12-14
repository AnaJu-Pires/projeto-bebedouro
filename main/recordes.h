/*
 * recordes.h - placar guardado na NVS (memória flash que não apaga ao desligar)
 *
 * Namespace "pelucia", chave "placar": a struct recordes_t inteira gravada como blob.
 * Só a task_jogo chama estas funções (no começo e no fim de cada partida).
 */
#pragma once

#include "esp_err.h"
#include "maquina.h"

esp_err_t recordes_carregar(recordes_t *r);       // sem nada gravado: devolve tudo zerado
esp_err_t recordes_salvar(const recordes_t *r);
esp_err_t recordes_zerar(recordes_t *r);

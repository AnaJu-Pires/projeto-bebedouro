/*
 * recordes.c - placar da máquina gravado na NVS (memória flash não volátil)
 *
 * A NVS funciona como um dicionário: dentro do namespace "pelucia" fica a chave
 * "placar" com a struct recordes_t inteira gravada como um bloco de bytes (blob).
 * Assim partidas, prêmios e recorde continuam salvos depois de desligar a placa.
 */
#include <string.h>
#include "recordes.h"
#include "nvs.h"

#define NVS_NAMESPACE  "pelucia"
#define NVS_CHAVE      "placar"

// Lê o placar. Na primeira vez o namespace ainda não existe: o placar fica zerado.
// Se o tamanho gravado não bater (versão antiga da struct), também zera.
esp_err_t recordes_carregar(recordes_t *r)
{
    memset(r, 0, sizeof(*r));
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READONLY, &nvs);
    if (err != ESP_OK) return err;              // primeira vez: namespace ainda não existe

    size_t tamanho = sizeof(*r);
    err = nvs_get_blob(nvs, NVS_CHAVE, r, &tamanho);
    if (err != ESP_OK || tamanho != sizeof(*r)) {
        memset(r, 0, sizeof(*r));               // nada gravado ou formato antigo
    }
    nvs_close(nvs);
    return err;
}

// Grava o placar: abre para escrita, grava o blob e faz o commit (sem commit nada vai para a flash)
esp_err_t recordes_salvar(const recordes_t *r)
{
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs);
    if (err != ESP_OK) return err;
    err = nvs_set_blob(nvs, NVS_CHAVE, r, sizeof(*r));
    if (err == ESP_OK) err = nvs_commit(nvs);   // sem commit nada vai para a flash
    nvs_close(nvs);
    return err;
}

// Zera o placar e grava (comando ZERAR)
esp_err_t recordes_zerar(recordes_t *r)
{
    memset(r, 0, sizeof(*r));
    return recordes_salvar(r);
}

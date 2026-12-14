/* recordes.c - placar da máquina na NVS */
#include <string.h>
#include "recordes.h"
#include "nvs.h"

#define NVS_NAMESPACE  "pelucia"
#define NVS_CHAVE      "placar"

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

esp_err_t recordes_zerar(recordes_t *r)
{
    memset(r, 0, sizeof(*r));
    return recordes_salvar(r);
}

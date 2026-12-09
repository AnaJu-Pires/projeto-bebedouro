# Componente só de cabeçalho: mapa de pinos da placa
idf_component_register(INCLUDE_DIRS "include"
                       REQUIRES esp_driver_gpio)

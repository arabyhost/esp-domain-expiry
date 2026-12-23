idf_component_register(SRCS "src/domain_expiry.c" "src/rdap.c"
                       INCLUDE_DIRS "include"
                       PRIV_INCLUDE_DIRS "src"
                       PRIV_REQUIRES esp_http_client mbedtls)

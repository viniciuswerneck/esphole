#include "sdcard.h"

#include <dirent.h>
#include <sys/stat.h>
#include "driver/gpio.h"
#include "driver/sdspi_host.h"
#include "driver/spi_common.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"

static const char* TAG = "sd";

#ifndef SDCARD_PIN_MOSI
#define SDCARD_PIN_MOSI GPIO_NUM_23
#endif
#ifndef SDCARD_PIN_MISO
#define SDCARD_PIN_MISO GPIO_NUM_19
#endif
#ifndef SDCARD_PIN_CLK
#define SDCARD_PIN_CLK  GPIO_NUM_18
#endif
#ifndef SDCARD_PIN_CS
#define SDCARD_PIN_CS   GPIO_NUM_5
#endif

static constexpr const char* MOUNT_POINT = "/sdcard";
static sdmmc_card_t* s_card = nullptr;
static bool s_mounted = false;
static bool s_bus_init = false;

static void log_card_info() {
    if (!s_card) return;
    sdmmc_card_print_info(stdout, s_card);
}

bool sdcard_start() {
    if (s_mounted) return true;

    esp_vfs_fat_sdmmc_mount_config_t mount_cfg = {};
    mount_cfg.format_if_mount_failed = false;
    mount_cfg.max_files = 5;
    mount_cfg.allocation_unit_size = 16 * 1024;

    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    // VSPI/SPI3 no ESP32 clássico; mantém DMA habilitado.
    host.slot = SPI3_HOST;

    spi_bus_config_t bus_cfg = {};
    bus_cfg.mosi_io_num = SDCARD_PIN_MOSI;
    bus_cfg.miso_io_num = SDCARD_PIN_MISO;
    bus_cfg.sclk_io_num = SDCARD_PIN_CLK;
    bus_cfg.quadwp_io_num = -1;
    bus_cfg.quadhd_io_num = -1;
    bus_cfg.max_transfer_sz = 4096;

    if (!s_bus_init) {
        esp_err_t err = spi_bus_initialize((spi_host_device_t)host.slot, &bus_cfg, SPI_DMA_CH_AUTO);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "spi_bus_initialize falhou: %s (MOSI=%d MISO=%d CLK=%d CS=%d)",
                     esp_err_to_name(err), (int)SDCARD_PIN_MOSI, (int)SDCARD_PIN_MISO,
                     (int)SDCARD_PIN_CLK, (int)SDCARD_PIN_CS);
            return false;
        }
        s_bus_init = true;
    }

    sdspi_device_config_t slot_cfg = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot_cfg.gpio_cs = SDCARD_PIN_CS;
    slot_cfg.host_id = (spi_host_device_t)host.slot;

    ESP_LOGI(TAG, "montando SD (SDSPI) em %s ... MOSI=%d MISO=%d CLK=%d CS=%d",
             MOUNT_POINT, (int)SDCARD_PIN_MOSI, (int)SDCARD_PIN_MISO,
             (int)SDCARD_PIN_CLK, (int)SDCARD_PIN_CS);

    esp_err_t err = esp_vfs_fat_sdspi_mount(MOUNT_POINT, &host, &slot_cfg, &mount_cfg, &s_card);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "falha ao montar SD: %s (0x%x)", esp_err_to_name(err), (unsigned)err);
        ESP_LOGE(TAG, "verifique: cartao inserido, alimentacao 3V3/5V do modulo, fios MOSI/MISO/CLK/CS e GND comum");
        s_card = nullptr;
        s_mounted = false;
        // Sem cartão o barramento não tem uso: devolve a memória do SPI/DMA.
        spi_bus_free((spi_host_device_t)host.slot);
        s_bus_init = false;
        return false;
    }

    s_mounted = true;
    ESP_LOGI(TAG, "SD montado em %s", MOUNT_POINT);
    log_card_info();

    // Prova rápida: lista a raiz (poucas entradas) para confirmar leitura.
    DIR* dir = opendir(MOUNT_POINT);
    if (dir) {
        int n = 0;
        for (struct dirent* de = readdir(dir); de && n < 10; de = readdir(dir), ++n) {
            ESP_LOGI(TAG, "  /%s%s", de->d_name, de->d_type == DT_DIR ? "/" : "");
        }
        closedir(dir);
        if (n == 0) ESP_LOGI(TAG, "  (raiz vazia)");
    } else {
        ESP_LOGW(TAG, "nao consegui abrir a raiz do SD para listar");
    }
    return true;
}

SdStatus sdcard_status() {
    SdStatus st;
    st.mounted = s_mounted;
    if (!s_mounted || !s_card) return st;

    FATFS* fs = nullptr;
    DWORD fre_clust = 0;
    if (f_getfree("0:", &fre_clust, &fs) == FR_OK && fs) {
        uint64_t total = (uint64_t)(fs->n_fatent - 2) * fs->csize * fs->ssize;
        uint64_t freeb = (uint64_t)fre_clust * fs->csize * fs->ssize;
        st.total_bytes = total;
        st.free_bytes = freeb;
    } else {
        // Fallback pelo tamanho do cartão.
        st.total_bytes = (uint64_t)s_card->csd.capacity * s_card->csd.sector_size;
        st.free_bytes = 0;
    }
    return st;
}

bool sdcard_mounted() { return s_mounted; }

void sdcard_stop() {
    if (!s_mounted) return;
    esp_vfs_fat_sdcard_unmount(MOUNT_POINT, s_card);
    s_card = nullptr;
    s_mounted = false;
    if (s_bus_init) {
        spi_bus_free(SPI3_HOST);
        s_bus_init = false;
    }
    ESP_LOGI(TAG, "SD desmontado");
}

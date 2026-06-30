#include <stdio.h>
#include <string.h>
#include <sys/unistd.h>
#include <sys/stat.h>
#include "esp_log.h"
#include "esp_err.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_camera.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"
#include "driver/spi_common.h"


#include <stdlib.h>
#include "driver/i2s_pdm.h"
#include "driver/gpio.h" // Added for GPIO control

// Modern ESP-SR v2 Framework Headers
#include "esp_wn_iface.h"
#include "esp_wn_models.h"
#include "esp_mn_iface.h"
#include "esp_mn_models.h"
#include "esp_afe_sr_iface.h"
#include "esp_afe_sr_models.h"
#include "esp_mn_speech_commands.h"
#include "model_path.h"



static const char *CAM_TAG = "main";
static const char *TAG = "voice_control";

#define MOUNT_POINT "/sdcard"

// --- Camera Pin Definitions for Seeed Studio XIAO ESP32S3 Sense ---
#define PWDN_GPIO_NUM    -1
#define RESET_GPIO_NUM   -1
#define XCLK_GPIO_NUM    10
#define SIOD_GPIO_NUM    40
#define SIOC_GPIO_NUM    39

#define Y9_GPIO_NUM      48
#define Y8_GPIO_NUM      11
#define Y7_GPIO_NUM      12
#define Y6_GPIO_NUM      14
#define Y5_GPIO_NUM      16
#define Y4_GPIO_NUM      18
#define Y3_GPIO_NUM      17
#define Y2_GPIO_NUM      15
#define VSYNC_GPIO_NUM   38
#define HREF_GPIO_NUM    47
#define PCLK_GPIO_NUM    13

// --- MicroSD Card SPI Pin Definitions ---
#define PIN_NUM_MISO     8
#define PIN_NUM_MOSI     9
#define PIN_NUM_CLK      7
#define PIN_NUM_CS       21

// XIAO ESP32S3 Hardware Pinout Configurations
#define I2S_MIC_CLK      GPIO_NUM_42
#define I2S_MIC_DATA     GPIO_NUM_41
#define CAMERA_SHUTTER_LED GPIO_NUM_21  // Onboard User LED


// State Flags
static bool camera_sign = false;
static bool sd_sign = false;
static int imageCount = 1;

// Global SD card handle
static sdmmc_card_t *card = NULL;

// Helper function to write a file to the SD card
esp_err_t write_file(const char *path, const uint8_t *data, size_t len) {
    ESP_LOGI(CAM_TAG, "Writing file: %s", path);
    FILE *f = fopen(path, "wb");
    if (f == NULL) {
        ESP_LOGE(CAM_TAG, "Failed to open file for writing");
        return ESP_FAIL;
    }
    size_t written = fwrite(data, 1, len, f);
    fclose(f);

    if (written != len) {
        ESP_LOGE(CAM_TAG, "Failed to write complete file contents");
        return ESP_FAIL;
    }
    return ESP_OK;
}

// Function to take and save a photo
void photo_save(const char *file_name) {
    // Acquire a frame from the camera
    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) {
        ESP_LOGE(CAM_TAG, "Failed to get camera frame buffer");
        return;
    }

    // Construct full file path
    char full_path[64];
    snprintf(full_path, sizeof(full_path), "%s/%s", MOUNT_POINT, file_name);

    // Write buffer to file
    esp_err_t err = write_file(full_path, fb->buf, fb->len);
    
    // Always return the frame buffer to the driver
    esp_camera_fb_return(fb);

    if (err == ESP_OK) {
        ESP_LOGI(CAM_TAG, "Photo saved to file");
    }
}

// Initialization function
void init_hardware(void) {
    // 1. Camera Configuration
    camera_config_t config = {
        .pin_pwdn = PWDN_GPIO_NUM,
        .pin_reset = RESET_GPIO_NUM,
        .pin_xclk = XCLK_GPIO_NUM,
        .pin_sscb_sda = SIOD_GPIO_NUM,
        .pin_sscb_scl = SIOC_GPIO_NUM,
        .pin_d7 = Y9_GPIO_NUM,
        .pin_d6 = Y8_GPIO_NUM,
        .pin_d5 = Y7_GPIO_NUM,
        .pin_d4 = Y6_GPIO_NUM,
        .pin_d3 = Y5_GPIO_NUM,
        .pin_d2 = Y4_GPIO_NUM,
        .pin_d1 = Y3_GPIO_NUM,
        .pin_d0 = Y2_GPIO_NUM,
        .pin_vsync = VSYNC_GPIO_NUM,
        .pin_href = HREF_GPIO_NUM,
        .pin_pclk = PCLK_GPIO_NUM,
        
        .xclk_freq_hz = 20000000,
        .ledc_timer = LEDC_TIMER_0,
        .ledc_channel = LEDC_CHANNEL_0,
        .pixel_format = PIXFORMAT_JPEG,
        .frame_size = FRAMESIZE_UXGA, // 1600x1200
        .jpeg_quality = 10,
        .fb_count = 2,
        .grab_mode = CAMERA_GRAB_LATEST
    };

    // Camera Init
    esp_err_t err = esp_camera_init(&config);
    if (err != ESP_OK) {
        ESP_LOGE(CAM_TAG, "Camera init failed with error 0x%x", err);
        return;
    }
    camera_sign = true;

    // 2. MicroSD Card SPI Initialization
    ESP_LOGI(CAM_TAG, "Initializing SD card");

    esp_vfs_fat_sdmmc_mount_config_t mount_config = {
        .format_if_mount_failed = false,
        .max_files = 5,
        .allocation_unit_size = 16 * 1024
    };

    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    
    spi_bus_config_t bus_cfg = {
        .mosi_io_num = PIN_NUM_MOSI,
        .miso_io_num = PIN_NUM_MISO,
        .sclk_io_num = PIN_NUM_CLK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 4000,
    };

    // Initialize SPI bus
    err = spi_bus_initialize(host.slot, &bus_cfg, SPI_DMA_CH_AUTO);
    if (err != ESP_OK) {
        ESP_LOGE(CAM_TAG, "Failed to initialize SPI bus.");
        return;
    }
    // Configure SPI slot for SD Card CS
    sdspi_device_config_t slot_config = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot_config.gpio_cs = PIN_NUM_CS;
    slot_config.host_id = host.slot;

    // Mount FAT Filesystem on SD card via SPI
    err = esp_vfs_fat_sdspi_mount(MOUNT_POINT, &host, &slot_config, &mount_config, &card);
    if (err != ESP_OK) {
        ESP_LOGE(CAM_TAG, "Card Mount Failed. Error: 0x%x", err);
        return;
    }

    // Log SD Card details
    // Official ESP-IDF helper to print SD card details safely
    sdmmc_card_print_info(stdout, card);
    sd_sign = true;

        ESP_LOGI(TAG, "Initializing Voice Recognition & GPIO System...");

    // Initialize GPIO 21 as an output pin
    gpio_reset_pin(CAMERA_SHUTTER_LED);
    gpio_set_direction(CAMERA_SHUTTER_LED, GPIO_MODE_OUTPUT);
    gpio_set_level(CAMERA_SHUTTER_LED, 1); // Start with LED off (High)

    

}

void on_photo_command_detected(void)
{
    ESP_LOGW(TAG, "========================================");
    ESP_LOGW(TAG, "===> EVENT TRIGGERED: Take a Photo! <===");
    ESP_LOGW(TAG, "========================================");

    // --- Imitate Camera Shutter with GPIO 21 ---
    // Note: The onboard LED on the XIAO is active-low (0 = ON, 1 = OFF)
    gpio_set_level(CAMERA_SHUTTER_LED, 0); // Flash ON
    vTaskDelay(pdMS_TO_TICKS(150));        // Shutter speed delay
    gpio_set_level(CAMERA_SHUTTER_LED, 1); // Flash OFF

    // 💡 PLACE YOUR FUTURE CAMERA / SD-CARD CODE HERE:
    // e.g., camera_fb_t *fb = esp_camera_fb_get();
    //       save_to_sdcard(fb);

    if (camera_sign && sd_sign) {
        char fileName[32];
        snprintf(fileName, sizeof(fileName), "picture_%d.jpg", imageCount);
        
        photo_save(fileName);
        imageCount++;
    } else {
        ESP_LOGW(CAM_TAG, "Camera or SD card not initialized correctly.");
    }
    return;
}



// The main loop task replacing Arduino's loop()
void app_main(void) {
    // Call the setup configurations
    init_hardware();

    // 1. Initialize the Flash Model Partition
    srmodel_list_t *models = esp_srmodel_init("model");
    if (!models) {
        ESP_LOGE(TAG, "Failed to load models from partition!");
        return;
    }

    // 2. Generate the Audio Front-End Configuration dynamically via API
    afe_config_t *afe_config = afe_config_init("M", models, AFE_TYPE_SR, AFE_MODE_LOW_COST);
    afe_config->wakenet_init = false; // Intentionally false for continuous keyword trigger
    afe_config->aec_init = false;                 
    afe_config->memory_alloc_mode = AFE_MEMORY_ALLOC_MORE_PSRAM;

    // 3. Obtain AFE Handle and Instance
    esp_afe_sr_iface_t *afe_handle = esp_afe_handle_from_config(afe_config);
    esp_afe_sr_data_t *afe_data = afe_handle->create_from_config(afe_config);

    // 4. Set up Modern I2S Channel for the PDM Mic
    i2s_chan_handle_t rx_chan;
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    i2s_new_channel(&chan_cfg, NULL, &rx_chan);

    i2s_pdm_rx_config_t pdm_rx_cfg = {
        .clk_cfg = I2S_PDM_RX_CLK_DEFAULT_CONFIG(16000), 
        .slot_cfg = I2S_PDM_RX_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .clk = I2S_MIC_CLK,
            .din = I2S_MIC_DATA,
            .invert_flags = { .clk_inv = false }
        }
    };
    i2s_channel_init_pdm_rx_mode(rx_chan, &pdm_rx_cfg);
    i2s_channel_enable(rx_chan);

    // 5. Setup MultiNet English Engine safely
    char *mn_name = esp_srmodel_filter(models, ESP_MN_PREFIX, "en");
    if (mn_name == NULL) {
        mn_name = "multinet8_en";
    }

    esp_mn_iface_t *multinet = (esp_mn_iface_t *)esp_mn_handle_from_name(mn_name);
    model_iface_data_t *model_data = multinet->create(mn_name, 6000);

    // 6. Register local Phrase Maps
    esp_mn_commands_alloc(multinet, model_data);
    esp_mn_commands_add(1, "take a photo");
    esp_mn_commands_update(multinet, model_data); 

    ESP_LOGI(TAG, "System Ready! Speak clearly: \"Take a photo\"");

    int audio_chunksize = afe_handle->get_feed_chunksize(afe_data);
    int16_t *buffer = malloc(audio_chunksize * sizeof(int16_t));

    while (1) {
        size_t bytes_read = 0;
        i2s_channel_read(rx_chan, buffer, audio_chunksize * sizeof(int16_t), &bytes_read, portMAX_DELAY);

        // Feed Audio Stream pipeline data 
        afe_handle->feed(afe_data, buffer);

        // Parse processed results
        afe_fetch_result_t *res = afe_handle->fetch(afe_data);
        if (!res || res->ret_value == ESP_FAIL) continue;

        // Directly verify audio stream against MultiNet command registry
        esp_mn_state_t mn_state = multinet->detect(model_data, res->data);
        
        if (mn_state == ESP_MN_STATE_DETECTED) {
            esp_mn_results_t *mn_results = multinet->get_results(model_data);
            for (int i = 0; i < mn_results->num; i++) {
                if (mn_results->command_id[i] == 1) {
                    // Execute the dedicated camera hook function
                    on_photo_command_detected();
                    ESP_LOGI(TAG, "System Ready! Speak clearly: \"Take a photo\"");
                }
            }
        }
    }

    /* 
    // Loop logic running inside a dedicated FreeRTOS task environment
    while (1) {
        // Equivalent to 1 minute (60,000 milliseconds) delay
        vTaskDelay(pdMS_TO_TICKS(60000));

        
    }
    */
}

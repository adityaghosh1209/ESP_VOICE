#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/i2s_pdm.h"
#include "driver/gpio.h" // Added for GPIO control
#include "esp_log.h"

// Modern ESP-SR v2 Framework Headers
#include "esp_wn_iface.h"
#include "esp_wn_models.h"
#include "esp_mn_iface.h"
#include "esp_mn_models.h"
#include "esp_afe_sr_iface.h"
#include "esp_afe_sr_models.h"
#include "esp_mn_speech_commands.h"
#include "model_path.h"

static const char *TAG = "voice_control";

// XIAO ESP32S3 Hardware Pinout Configurations
#define I2S_MIC_CLK      GPIO_NUM_42
#define I2S_MIC_DATA     GPIO_NUM_41
#define CAMERA_SHUTTER_LED GPIO_NUM_21  // Onboard User LED

/**
 * FUTURE APPLICATIONS OPENING / HOOK
 * This function fires instantly whenever the "take a photo" command is validated.
 */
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
}

void app_main(void)
{
    ESP_LOGI(TAG, "Initializing Voice Recognition & GPIO System...");

    // Initialize GPIO 21 as an output pin
    gpio_reset_pin(CAMERA_SHUTTER_LED);
    gpio_set_direction(CAMERA_SHUTTER_LED, GPIO_MODE_OUTPUT);
    gpio_set_level(CAMERA_SHUTTER_LED, 1); // Start with LED off (High)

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
                }
            }
        }
    }
}

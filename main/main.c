#include <stdio.h>
#include <string.h>
#include <dirent.h> // Feature 2: Directory entry parsing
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
#include "driver/i2s_pdm.h"
#include "driver/gpio.h"

// Networking & Server Includes (Feature 1)
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "nvs_flash.h"
#include "esp_http_server.h"

#include "esp_wn_iface.h"
#include "esp_wn_models.h"
#include "esp_mn_iface.h"
#include "esp_mn_models.h"
#include "esp_afe_sr_iface.h"
#include "esp_afe_sr_models.h"
#include "esp_mn_speech_commands.h"
#include "model_path.h"

// --- Wi-Fi Settings ---
#define WIFI_SSID "aditya" // Edit this
#define WIFI_PASS "Ad@Sa@Av!23" // Edit this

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
#define CAMERA_SHUTTER_LED GPIO_NUM_21  

// State Flags
static bool camera_sign = false;
static bool sd_sign = false;
static int imageCount = 1;
static sdmmc_card_t *card = NULL;

// ==============================================================
// Feature 2: Persistent SD Card File Numbering 
// ==============================================================
void init_image_count(void) {
    DIR *dir = opendir(MOUNT_POINT);
    if (!dir) {
        ESP_LOGE(TAG, "Failed to open directory /sdcard");
        return;
    }
    
    struct dirent *entry;
    int max_num = 0;
    // Iterate over files to find the highest number in "picture_X.jpg"
    while ((entry = readdir(dir)) != NULL) {
        int num;
        if (sscanf(entry->d_name, "picture_%d.jpg", &num) == 1) {
            if (num > max_num) {
                max_num = num;
            }
        }
    }
    closedir(dir);
    imageCount = max_num + 1;
    ESP_LOGI(TAG, "Persistent Index Loaded. Next photo will be picture_%d.jpg", imageCount);
}

// ==============================================================
// Feature 1: HTTP File Server Definitions
// ==============================================================
esp_err_t download_get_handler(httpd_req_t *req) {
    // Dynamically allocate buffers from heap instead of task stack to prevent overflow
    char *filepath = malloc(600);
    if (!filepath) {
        ESP_LOGE(TAG, "Failed to allocate memory for filepath");
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    
    // Serve HTML hyperlinked list if root is requested
    if (strcmp(req->uri, "/") == 0) {
        httpd_resp_set_type(req, "text/html");
        httpd_resp_sendstr_chunk(req, "<html><body><h2>XIAO SD Card Gallery</h2><ul>");
        
        DIR *dir = opendir(MOUNT_POINT);
        if (dir) {
            struct dirent *entry;
            char *html_link = malloc(600);
            if (html_link) {
                while ((entry = readdir(dir)) != NULL) {
                    if (strstr(entry->d_name, ".jpg")) {
                        snprintf(html_link, 600, "<li><a href=\"/%s\">%s</a></li>", entry->d_name, entry->d_name);
                        httpd_resp_sendstr_chunk(req, html_link);
                    }
                }
                free(html_link);
            }
            closedir(dir);
        }
        httpd_resp_sendstr_chunk(req, "</ul></body></html>");
        httpd_resp_sendstr_chunk(req, NULL); // Mark end of response stream
        free(filepath);
        return ESP_OK;
    }

    // Attempt to download a specific file
    snprintf(filepath, 600, "%s%s", MOUNT_POINT, req->uri);
    FILE *fd = fopen(filepath, "rb");
    free(filepath); // Can free now as it's no longer needed after fopen
    
    if (!fd) {
        httpd_resp_send_404(req);
        return ESP_FAIL;
    }
    
    httpd_resp_set_type(req, "image/jpeg");
    char chunk[1024];
    size_t chunksize;
    while ((chunksize = fread(chunk, 1, sizeof(chunk), fd)) > 0) {
        httpd_resp_send_chunk(req, chunk, chunksize);
    }
    fclose(fd);
    httpd_resp_send_chunk(req, NULL, 0);
    return ESP_OK;
}
void start_webserver(void) {
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.uri_match_fn = httpd_uri_match_wildcard; // Allow wildcard matching for files
    
    // Bump stack size up from the default 4096 to absorb networking overhead comfortably
    config.stack_size = 8192; 

    httpd_handle_t server = NULL;
    if (httpd_start(&server, &config) == ESP_OK) {
        httpd_uri_t uri_get = {
            .uri      = "/*", 
            .method   = HTTP_GET,
            .handler  = download_get_handler,
            .user_ctx = NULL
        };
        httpd_register_uri_handler(server, &uri_get);
        ESP_LOGI(TAG, "Webserver started securely with 8KB stack footprint.");
    }
}

void wifi_init_sta(void) {
    esp_netif_init();
    esp_event_loop_create_default();
    esp_netif_create_default_wifi_sta();
    
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    esp_wifi_init(&cfg);
    
    wifi_config_t wifi_config = {
        .sta = {
            .ssid = WIFI_SSID,
            .password = WIFI_PASS,
        },
    };
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_config(WIFI_IF_STA, &wifi_config);
    esp_wifi_start();
    esp_wifi_connect();
    ESP_LOGI(TAG, "Wi-Fi initialization requested.");
}

// ==============================================================
// Existing Helper & Hardware Initializations
// ==============================================================
esp_err_t write_file(const char *path, const uint8_t *data, size_t len) {
    FILE *f = fopen(path, "wb");
    if (f == NULL) return ESP_FAIL;
    size_t written = fwrite(data, 1, len, f);
    fclose(f);
    return (written != len) ? ESP_FAIL : ESP_OK;
}

void photo_save(const char *file_name) {
    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) return;

    char full_path[64];
    snprintf(full_path, sizeof(full_path), "%s/%s", MOUNT_POINT, file_name);

    if (write_file(full_path, fb->buf, fb->len) == ESP_OK) {
        ESP_LOGI(CAM_TAG, "Photo saved: %s", full_path);
    }
    esp_camera_fb_return(fb);
}

void init_hardware(void) {
    camera_config_t config = {
        .pin_pwdn = PWDN_GPIO_NUM, .pin_reset = RESET_GPIO_NUM, .pin_xclk = XCLK_GPIO_NUM,
        .pin_sscb_sda = SIOD_GPIO_NUM, .pin_sscb_scl = SIOC_GPIO_NUM, .pin_d7 = Y9_GPIO_NUM,
        .pin_d6 = Y8_GPIO_NUM, .pin_d5 = Y7_GPIO_NUM, .pin_d4 = Y6_GPIO_NUM, .pin_d3 = Y5_GPIO_NUM,
        .pin_d2 = Y4_GPIO_NUM, .pin_d1 = Y3_GPIO_NUM, .pin_d0 = Y2_GPIO_NUM, .pin_vsync = VSYNC_GPIO_NUM,
        .pin_href = HREF_GPIO_NUM, .pin_pclk = PCLK_GPIO_NUM,
        .xclk_freq_hz = 20000000, .ledc_timer = LEDC_TIMER_0, .ledc_channel = LEDC_CHANNEL_0,
        .pixel_format = PIXFORMAT_JPEG, .frame_size = FRAMESIZE_UXGA, 
        .jpeg_quality = 10, .fb_count = 2, .grab_mode = CAMERA_GRAB_LATEST
    };

    if (esp_camera_init(&config) == ESP_OK) camera_sign = true;

    esp_vfs_fat_sdmmc_mount_config_t mount_config = {
        .format_if_mount_failed = false, .max_files = 5, .allocation_unit_size = 16 * 1024
    };
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    spi_bus_config_t bus_cfg = {
        .mosi_io_num = PIN_NUM_MOSI, .miso_io_num = PIN_NUM_MISO,
        .sclk_io_num = PIN_NUM_CLK, .quadwp_io_num = -1, .quadhd_io_num = -1, .max_transfer_sz = 4000,
    };
    
    spi_bus_initialize(host.slot, &bus_cfg, SPI_DMA_CH_AUTO);
    sdspi_device_config_t slot_config = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot_config.gpio_cs = PIN_NUM_CS;
    slot_config.host_id = host.slot;

    if (esp_vfs_fat_sdspi_mount(MOUNT_POINT, &host, &slot_config, &mount_config, &card) == ESP_OK) {
        sd_sign = true;
    }

    gpio_reset_pin(CAMERA_SHUTTER_LED);
    gpio_set_direction(CAMERA_SHUTTER_LED, GPIO_MODE_OUTPUT);
    gpio_set_level(CAMERA_SHUTTER_LED, 1);
}

void on_photo_command_detected(void) {
    gpio_set_level(CAMERA_SHUTTER_LED, 0); 
    vTaskDelay(pdMS_TO_TICKS(150));        
    gpio_set_level(CAMERA_SHUTTER_LED, 1); 

    if (camera_sign && sd_sign) {
        char fileName[32];
        snprintf(fileName, sizeof(fileName), "picture_%d.jpg", imageCount);
        photo_save(fileName);
        imageCount++;
    }
}

void app_main(void) {
    // 1. Initialize NVS Flash
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }
    
    // 2. Start Networking and Hardware
    wifi_init_sta();
    init_hardware();
    
    // 3. Check SD Card for File Numbering
    if (sd_sign) init_image_count();
    
    // 4. Start Web Server
    start_webserver();

    // ==========================================
    // ESP-SR initialization (CRITICAL ORDER)
    // ==========================================

    // A. Initialize the Flash Model Partition
    srmodel_list_t *models = esp_srmodel_init("model");
    
    // B. Setup Audio Front-End Configuration
    afe_config_t *afe_config = afe_config_init("M", models, AFE_TYPE_SR, AFE_MODE_LOW_COST);
    afe_config->wakenet_init = true; // MUST be true for Wake Word activation ("Hi ESP")
    afe_config->aec_init = false;                 
    afe_config->memory_alloc_mode = AFE_MEMORY_ALLOC_MORE_PSRAM;

    // C. Declare and Obtain AFE handles (Prepend const to satisfy compiler warning fixes)
    const esp_afe_sr_iface_t *afe_handle = esp_afe_handle_from_config(afe_config);
    esp_afe_sr_data_t *afe_data = afe_handle->create_from_config(afe_config);

    // D. Initialize the Microphone I2S Receiver Channel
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

    // E. Initialize MultiNet Command Parser Model
    char *mn_name = esp_srmodel_filter(models, ESP_MN_PREFIX, "en");
    if (mn_name == NULL) mn_name = "multinet8_en";

    esp_mn_iface_t *multinet = (esp_mn_iface_t *)esp_mn_handle_from_name(mn_name);
    model_iface_data_t *model_data = multinet->create(mn_name, 6000);
    esp_mn_commands_alloc(multinet, model_data);
    esp_mn_commands_add(1, "take a photo");
    esp_mn_commands_update(multinet, model_data); 

    // F. Allocate Runtime Audio Streaming Buffers
    int audio_chunksize = afe_handle->get_feed_chunksize(afe_data);
    int16_t *buffer = malloc(audio_chunksize * sizeof(int16_t));
    if (buffer == NULL) {
        ESP_LOGE(TAG, "Failed to allocate audio buffer memory!");
        return;
    }

    // G. Loop State Tracking Engine Variables
    typedef enum {
        SR_STATE_WAKE_WAITING,
        SR_STATE_COMMAND_LISTENING
    } sr_loop_state_t;

    sr_loop_state_t system_state = SR_STATE_WAKE_WAITING;

    ESP_LOGI(TAG, "System Ready! Wake up with 'Hi ESP'");

    // ==========================================
    // Continuous Recognition State Loop
    // ==========================================
    while (1) {
        size_t bytes_read = 0;
        // Read raw audio from PDM Microphone array
        i2s_channel_read(rx_chan, buffer, audio_chunksize * sizeof(int16_t), &bytes_read, portMAX_DELAY);
        
        // Pass to raw Acoustic Front End algorithm processing pipeline
        afe_handle->feed(afe_data, buffer);
        
        // Extract isolated clean single frame parsing results
        afe_fetch_result_t *res = afe_handle->fetch(afe_data);
        if (!res || res->ret_value == ESP_FAIL) continue;

        // STATE 1: System is sleeping/waiting for "Hi ESP"
        if (system_state == SR_STATE_WAKE_WAITING) {
            if (res->wake_word_index > 0) {
                ESP_LOGW(TAG, "==== 'Hi ESP' Detected! Listening for 'Take a photo' ====");
                system_state = SR_STATE_COMMAND_LISTENING;
            }
        }
        // STATE 2: System woke up and is expecting standard command mapping parameters
        else if (system_state == SR_STATE_COMMAND_LISTENING) {
            esp_mn_state_t mn_state = multinet->detect(model_data, res->data);
            
            if (mn_state == ESP_MN_STATE_DETECTED) {
                esp_mn_results_t *mn_results = multinet->get_results(model_data);
                for (int i = 0; i < mn_results->num; i++) {
                    if (mn_results->command_id[i] == 1) { // 1 == "take a photo"
                        ESP_LOGI(TAG, "Command Recognized: Taking Photo...");
                        on_photo_command_detected();
                        
                        // Clean up inference tracking to turn off listening mode and go to sleep
                        ESP_LOGI(TAG, "Photo Saved. Resetting framework. Wake me up with 'Hi ESP'...");
                        multinet->clean(model_data); 
                        afe_handle->reset_buffer(afe_data); 
                        
                        system_state = SR_STATE_WAKE_WAITING; 
                        break;
                    }
                }
            } 
            // Fall back to sleep structure automatically if command execution phrase window times out
            else if (mn_state == ESP_MN_STATE_TIMEOUT) {
                ESP_LOGW(TAG, "Command listening timed out. Resetting back to sleep state...");
                multinet->clean(model_data);
                afe_handle->reset_buffer(afe_data);
                system_state = SR_STATE_WAKE_WAITING;
            }
        }
    }
    
    free(buffer);
}

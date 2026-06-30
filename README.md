# ESP32-S3 Voice-Controlled Camera System

A voice-activated smart camera project built for the **Seeed Studio XIAO ESP32S3 Sense** using the **ESP-IDF framework**, **ESP-SR speech recognition**, **ESP32 Camera Driver**, and **MicroSD storage**.

The system continuously listens for speech commands and automatically captures and stores photos on a MicroSD card when a predefined voice command is detected.

---

# Features

- Voice-triggered image capture
- ESP-SR speech recognition integration
- ESP32 camera support with JPEG image capture
- Automatic image saving to MicroSD card
- GPIO shutter LED flash effect
- PSRAM optimized configuration
- Continuous keyword detection
- FAT filesystem support for SD card storage
- Designed for Seeed Studio XIAO ESP32S3 Sense

---

# Hardware Requirements

## Supported Board

- Seeed Studio XIAO ESP32S3 Sense

## Required Components

- ESP32-S3 Sense board
- OV2640 camera module
- MicroSD card
- I2S microphone
- USB-C cable
- ESP-IDF development environment

---

# Project Structure

```text
.
├── main.c
├── CMakeLists.txt
├── idf_component.yml
├── partitions.csv
├── sdkconfig
├── dependencies.lock
└── README.md
```

---

# Dependencies

Defined in `idf_component.yml`

```yaml
dependencies:
  espressif/esp-sr:
    version: "^2.1.4"
  espressif/esp32-camera:
    version: "^2.0.4"
```

Main required ESP-IDF components:

- esp-sr
- esp32-camera
- fatfs
- sdmmc
- esp_driver_i2s
- esp_psram
- esp_timer

---

# Camera Configuration

The project uses the OV2640 camera with the following configuration:

| Setting | Value |
|---|---|
| Pixel Format | JPEG |
| Resolution | UXGA (1600x1200) |
| JPEG Quality | 10 |
| Frame Buffers | 2 |
| Grab Mode | CAMERA_GRAB_LATEST |

---

# SD Card Configuration

The SD card is initialized using SPI mode.

## SPI Pin Mapping

| Signal | GPIO |
|---|---|
| MISO | GPIO 8 |
| MOSI | GPIO 9 |
| CLK | GPIO 7 |
| CS | GPIO 21 |

Mount point:

```c
#define MOUNT_POINT "/sdcard"
```

Captured images are saved as:

```text
picture_1.jpg
picture_2.jpg
picture_3.jpg
```

---

# Voice Recognition System

The project uses the ESP-SR framework for speech recognition.

## Features

- Continuous voice monitoring
- MultiNet speech command detection
- Audio Front-End (AFE) processing
- PSRAM memory optimization
- Low-cost AFE mode

## Configuration Highlights

```c
afe_config->wakenet_init = false;
afe_config->aec_init = false;
afe_config->memory_alloc_mode = AFE_MEMORY_ALLOC_MORE_PSRAM;
```

---

# GPIO Shutter Indicator

GPIO 21 is used as a shutter flash indicator LED.

Behavior:

- LED flashes when a photo command is detected
- Active-low configuration
- Simulates a camera shutter effect

---

# Partition Table

Defined in `partitions.csv`

| Partition | Type | Size |
|---|---|---|
| nvs | data | 0x6000 |
| phy_init | data | 0x1000 |
| factory | app | 2500K |
| model | spiffs | 5200K |

The `model` partition stores ESP-SR speech recognition models.

---

# Build Instructions

## 1. Install ESP-IDF

Install ESP-IDF from:

[visit site for version 5.5.4](https://docs.espressif.com/projects/esp-idf/en/v5.5.4/esp32/get-started/index.html#)
Please donot install other versions of espidf, multiple files get misplaced

---

## 2. Clone the Project

```bash
git clone <repository-url>
cd <project-folder>
```

---

## 3. Configure ESP-IDF

```bash
idf.py set-target esp32s3
```

---

## 4. Build the Project

```bash
idf.py build
```

---

## 5. Flash Firmware

```bash
idf.py -p PORT flash
```

Replace `PORT` with your serial port.

Example:

```bash
idf.py -p COM3 flash
```

or

```bash
idf.py -p /dev/ttyUSB0 flash
```

---

## 6. Monitor Serial Output

```bash
idf.py monitor
```

---

# Runtime Workflow

1. ESP32 initializes camera
2. SD card filesystem mounts
3. Speech recognition models load
4. System continuously listens for commands
5. Voice command detected
6. LED flashes
7. Photo captured
8. Image saved to SD card

---

# File Saving Logic

Photos are saved using:

```c
photo_save(fileName);
```

Internal helper:

```c
write_file(path, data, len);
```

---

# Important Notes

- PSRAM is strongly recommended
- Ensure SD card is FAT32 formatted
- Camera initialization must succeed before capture
- Speech models require sufficient partition space
- GPIO 21 is active-low for onboard LED operation

---

# Change Log / Change Stats

## Added

- ESP32 camera initialization
- Voice recognition support
- SD card SPI mounting
- FAT filesystem integration
- Automatic image saving
- GPIO shutter flash effect
- Speech model loading
- Dynamic image filename generation

## Updated

- Migrated to ESP-SR v2 framework
- Optimized AFE memory allocation for PSRAM
- Added safer SD card write handling
- Improved camera frame handling
- Enhanced logging messages

## Fixed

- Camera frame buffer return handling
- SD card mount validation
- GPIO initialization consistency
- File write completion checks

---

# Troubleshooting

## Camera Init Failed

Check:

- Camera cable connection
- Correct GPIO mapping
- Sufficient power supply

---

## SD Card Mount Failed

Check:

- SPI wiring
- FAT32 formatting
- SD card compatibility

---

## Voice Recognition Not Working

Check:

- I2S microphone wiring
- Speech model partition size
- ESP-SR dependencies installed

---

# Future Improvements

- Add live video streaming
- Wi-Fi image upload
- Telegram or cloud integration
- Face detection
- Motion detection
- Deep sleep optimization
- Timestamped image naming

---

# License

This project is intended for educational and development purposes.

---

# Author

Developed using ESP-IDF and Espressif ESP-SR libraries.

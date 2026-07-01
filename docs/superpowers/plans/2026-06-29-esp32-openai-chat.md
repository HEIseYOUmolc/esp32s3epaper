# ESP32 OpenAI Chat Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build a minimal ESP-IDF project that connects an ESP32-class board to Wi-Fi and sends one text prompt to OpenAI using `espressif/openai` v1.1.0.

**Architecture:** The project uses ESP-IDF component manager to fetch `espressif/openai`. The main app owns startup, Wi-Fi connection through `protocol_examples_common`, OpenAI client setup, one ChatCompletion request, response logging, and cleanup.

**Tech Stack:** ESP-IDF C, CMake, ESP-IDF component manager, `espressif/openai^1.1.0`, `protocol_examples_common`, Wi-Fi station mode.

---

### Task 1: Project Skeleton

**Files:**
- Create: `CMakeLists.txt`
- Create: `main/CMakeLists.txt`
- Create: `main/idf_component.yml`

- [ ] **Step 1: Add top-level CMake project**

```cmake
cmake_minimum_required(VERSION 3.16)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(esp32_openai_chat)
```

- [ ] **Step 2: Add main component registration**

```cmake
idf_component_register(SRCS "main.c"
                       INCLUDE_DIRS "."
                       REQUIRES openai protocol_examples_common esp_netif esp_event nvs_flash esp_wifi)
```

- [ ] **Step 3: Add component dependency manifest**

```yaml
dependencies:
  espressif/openai: "^1.1.0"
  protocol_examples_common:
    path: ${IDF_PATH}/examples/common_components/protocol_examples_common
```

### Task 2: Configuration And App Code

**Files:**
- Create: `main/Kconfig.projbuild`
- Create: `main/main.c`
- Create: `sdkconfig.defaults`

- [ ] **Step 1: Add project menuconfig options**

```text
menu "ESP32 OpenAI Chat Example"

    config OPENAI_CHAT_API_KEY
        string "OpenAI API key"
        default ""

    config OPENAI_CHAT_MODEL
        string "OpenAI chat model"
        default "gpt-4o-mini"

    config OPENAI_CHAT_SYSTEM_PROMPT
        string "System prompt"
        default "You are a concise assistant running from an ESP32."

    config OPENAI_CHAT_USER_PROMPT
        string "User prompt"
        default "Say hello from ESP32 in one short sentence."

    config OPENAI_CHAT_MAX_TOKENS
        int "Maximum response tokens"
        default 128
        range 1 2048

endmenu
```

- [ ] **Step 2: Add minimal chat program**

```c
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "OpenAI.h"
#include "esp_err.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "nvs_flash.h"
#include "protocol_examples_common.h"

static const char *TAG = "openai_chat";

static esp_err_t init_nvs(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    return ret;
}

static void log_string_response(OpenAI_StringResponse_t *result)
{
    if (result == NULL) {
        ESP_LOGE(TAG, "OpenAI request returned NULL");
        return;
    }

    uint32_t len = result->getLen(result);
    if (len > 0) {
        ESP_LOGI(TAG, "Received %" PRIu32 " message(s), tokens: %" PRIu32, len, result->getUsage(result));
        for (uint32_t i = 0; i < len; ++i) {
            ESP_LOGI(TAG, "Message[%" PRIu32 "]: %s", i, result->getData(result, i));
        }
        return;
    }

    char *error = result->getError(result);
    if (error != NULL) {
        ESP_LOGE(TAG, "OpenAI error: %s", error);
    } else {
        ESP_LOGE(TAG, "OpenAI returned no message and no error");
    }
}

void app_main(void)
{
    const char *api_key = CONFIG_OPENAI_CHAT_API_KEY;
    if (api_key == NULL || strlen(api_key) == 0) {
        ESP_LOGE(TAG, "OpenAI API key is empty. Run `idf.py menuconfig` and set it under ESP32 OpenAI Chat Example.");
        return;
    }

    ESP_ERROR_CHECK(init_nvs());
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    ESP_ERROR_CHECK(example_connect());

    ESP_LOGI(TAG, "Wi-Fi connected. Sending prompt to OpenAI model: %s", CONFIG_OPENAI_CHAT_MODEL);

    OpenAI_t *openai = OpenAICreate(api_key);
    if (openai == NULL) {
        ESP_LOGE(TAG, "Failed to create OpenAI client");
        return;
    }

    OpenAI_ChatCompletion_t *chat = openai->chatCreate(openai);
    if (chat == NULL) {
        ESP_LOGE(TAG, "Failed to create chat completion client");
        OpenAIDelete(openai);
        return;
    }

    chat->setModel(chat, CONFIG_OPENAI_CHAT_MODEL);
    chat->setSystem(chat, CONFIG_OPENAI_CHAT_SYSTEM_PROMPT);
    chat->setMaxTokens(chat, CONFIG_OPENAI_CHAT_MAX_TOKENS);
    chat->setTemperature(chat, 0.2f);
    chat->setUser(chat, "esp32-openai-chat");

    ESP_LOGI(TAG, "Prompt: %s", CONFIG_OPENAI_CHAT_USER_PROMPT);
    OpenAI_StringResponse_t *result = chat->message(chat, CONFIG_OPENAI_CHAT_USER_PROMPT, false);
    log_string_response(result);

    if (result != NULL) {
        result->deleteResponse(result);
    }
    openai->chatDelete(chat);
    OpenAIDelete(openai);

    ESP_LOGI(TAG, "Done");
}
```

- [ ] **Step 3: Add defaults for a simple Wi-Fi station build**

```text
CONFIG_ENABLE_CHAT_COMPLETION=y
CONFIG_ENABLE_COMPLETION=n
CONFIG_ENABLE_EDIT=n
CONFIG_ENABLE_IMAGE_GENERATION=n
CONFIG_ENABLE_IMAGE_VARIATION=n
CONFIG_ENABLE_IMAGE_EDIT=n
CONFIG_ENABLE_AUDIO_TRANSCRIPTION=n
CONFIG_ENABLE_AUDIO_TRANSLATION=n
CONFIG_ENABLE_AUDIO_SPEECH=n
CONFIG_ENABLE_EMBEDDING=n
CONFIG_ENABLE_MODERATION=n
CONFIG_EXAMPLE_CONNECT_WIFI=y
CONFIG_EXAMPLE_WIFI_SSID=""
CONFIG_EXAMPLE_WIFI_PASSWORD=""
```

### Task 3: Verification And Documentation

**Files:**
- Create: `README.md`

- [ ] **Step 1: Add usage documentation**

```markdown
# ESP32 OpenAI Chat

Minimal ESP-IDF example using `espressif/openai` v1.1.0 to send one ChatCompletion prompt.

## Configure

```powershell
idf.py set-target esp32s3
idf.py menuconfig
```

Set these values:

- `Example Connection Configuration` > Wi-Fi SSID and password
- `ESP32 OpenAI Chat Example` > OpenAI API key
- Optional: model, system prompt, user prompt, max tokens

## Build And Flash

```powershell
idf.py build
idf.py -p COMx flash monitor
```

Replace `COMx` with the board serial port.
```

- [ ] **Step 2: Run build**

Run: `idf.py set-target esp32s3`

Expected: target configured without errors.

Run: `idf.py build`

Expected: firmware builds without errors.

# ESP32-S3 小智 AI 助手 — Agent Guide

## 项目简介

基于 ESP-IDF v6.0.1 的 ESP32-S3 工程，使用 `espressif/esp_xiaozhi` 组件连接 [xiaozhi.me](https://xiaozhi.me) 服务，实现双向语音流式 AI 对话（ASR + LLM + TTS）。

## 支持的开发板

| 板名 | 芯片 | 外设 |
|---|---|---|
| `waveshare_esp32s3_epaper_3_97` | ESP32-S3 N16R8 | 800×480 e-Paper (SPI) |
| `zhengchen_1_54tft_wifi` | ESP32-S3 | ST7789 240×240 LCD (SPI), I2S 音频输出/输入, LEDC 背光, ADC 电池, 充电检测, 按键×3 |

外设定义在 `components/<board>/board_peripherals.yaml`，通过 Board Manager 管理。

## 构建 & 烧录

```powershell
# 设置目标芯片（首次或切换芯片后）：
idf.py set-target esp32s3

# 选择开发板并生成 Board Manager 配置：
idf.py bmgr -b zhengchen_1_54tft_wifi
# 或
idf.py bmgr -b waveshare_esp32s3_epaper_3_97

# 构建：
idf.py build

# 烧录并监视串口：
idf.py -p COMx flash monitor

# 切换板子后务必重新配置：
idf.py reconfigure; idf.py bmgr -b <board>

# 构建状态混乱时：
idf.py fullclean; idf.py build
```

## 当前主流程 (`main/main.c`)

```c
void app_main(void)
{
    ESP_ERROR_CHECK(esp_board_manager_init());
    ESP_ERROR_CHECK(app_network_start_and_wait());
    lvgl_test_page_show();
}
```

- `esp_board_manager_init()` — 初始化 Board Manager（SPI/I2S/GPIO 等外设资源）
- `app_network_start_and_wait()` — 启动 Wi-Fi，无凭据时进入配网模式，联网成功后返回
- `lvgl_test_page_show()` — 初始化 ST7789 LCD + LVGL，显示测试 UI（zhengchen 板）

## 配网模式 (`menuconfig` → `App Provisioning`)

| 模式 | 说明 |
|---|---|
| **Web HTTP SoftAP**（默认） | 启动 SoftAP `PROV_XXXXXX`，访问 `http://192.168.4.1/` 网页配网 |
| **SoftAP Provisioning** | 官方 `network_provisioning` SoftAP，PoP `abcd1234` |
| **BLE Provisioning** | 官方 `network_provisioning` BLE，需 Bluedroid + BLE 4.2 API |

Web 配网页面包含 Wi-Fi 扫描列表（信号格 + 锁图标）。

## 架构

### 组件结构

| 组件 | 角色 |
|---|---|---|
| `app_network/` | Wi-Fi 初始化、3 种配网后端、事件循环 |
| `app_display/` | e-Paper 测试 + ST7789 LCD 驱动 + LVGL 9.5 UI |
| `epaper_port/` | EPD 驱动（Board Manager 资源绑定） |
| `epaper_lib/` | Waveshare GUI_Paint、字体、BMP |
| `waveshare_esp32s3_epaper_3_97/` | Board Manager 板级定义（e-Paper） |
| `zhengchen_1_54tft_wifi/` | Board Manager 板级定义（LCD + I2S 音频 + 电池） |
| `gen_bmgr_codes/` | Board Manager 自动生成的配置代码（gitignored） |

### XiaoZhi 核心组件

`espressif/esp_xiaozhi` v0.1.1 来自 managed_components，提供：

- **双向语音流**：WebSocket / MQTT + UDP 双协议（服务器同时支持时优先 MQTT）
- **音频编码**：OPUS
- **MCP 集成**：设备端 MCP 工具（扬声器、LED、舵机、GPIO 等）
- **设备信息 & OTA**：自动获取服务器配置，支持固件升级

## XiaoZhi API 速查

### 初始化流程

```c
#include "esp_xiaozhi_chat.h"
#include "esp_xiaozhi_info.h"

// 1. 获取服务器配置
esp_xiaozhi_chat_info_t info = {0};
ESP_ERROR_CHECK(esp_xiaozhi_chat_get_info(&info));
// info.has_mqtt_config / info.has_websocket_config 决定传输协议
esp_xiaozhi_chat_free_info(&info);

// 2. 创建 MCP 引擎（可选，用于设备控制）
esp_mcp_t *mcp = NULL;
esp_mcp_create(&mcp);
// 添加工具: esp_mcp_tool_create() / esp_mcp_tool_add_property() / esp_mcp_add_tool()

// 3. 配置并初始化聊天
esp_xiaozhi_chat_config_t config = ESP_XIAOZHI_CHAT_DEFAULT_CONFIG();
config.audio_callback = my_audio_cb;     // 接收 TTS 音频
config.event_callback = my_event_cb;     // 接收聊天事件
config.mcp_engine = mcp;
config.has_mqtt_config = info.has_mqtt_config;        // 优先 MQTT
config.has_websocket_config = info.has_websocket_config;

esp_xiaozhi_chat_handle_t chat;
ESP_ERROR_CHECK(esp_xiaozhi_chat_init(&config, &chat));

// 4. 注册 ESP 事件
esp_event_handler_register(ESP_XIAOZHI_CHAT_EVENTS, ESP_EVENT_ANY_ID,
                            my_event_handler, NULL);

// 5. 启动会话
ESP_ERROR_CHECK(esp_xiaozhi_chat_start(chat));

// 6. 打开音频通道（唤醒后触发）
esp_xiaozhi_chat_open_audio_channel(chat, NULL, NULL, 0);

// 7. 发送音频 / 唤醒词
esp_xiaozhi_chat_send_audio_data(chat, data, len);
esp_xiaozhi_chat_send_wake_word(chat, "你好小智");
esp_xiaozhi_chat_send_start_listening(chat, 0);

// 停止/销毁
esp_xiaozhi_chat_stop(chat);
esp_xiaozhi_chat_deinit(chat);
```

### 事件回调

**`config.event_callback` 回调事件：**

| 事件 | event_data 类型 | 说明 |
|---|---|---|
| `CHAT_SPEECH_STARTED` | — | TTS 开始播放（兼容旧版，推荐用 `CHAT_TTS_STATE`） |
| `CHAT_SPEECH_STOPPED` | — | TTS 停止播放 |
| `CHAT_TTS_STATE` | `esp_xiaozhi_chat_tts_state_t *` | TTS 状态（start/stop/sentence_start；text 在 sentence_start 时有效） |
| `CHAT_TEXT` | `esp_xiaozhi_chat_text_data_t *` | STT/TTS 文本 |
| `CHAT_EMOJI` | `const char *` | LLM 情感标签 |
| `CHAT_SYSTEM_CMD` | `const char *` | 系统命令（如 `"reboot"`），应用决定是否执行 |
| `CHAT_ERROR` | `esp_xiaozhi_chat_error_info_t *` | 传输/协议错误 |

**ESP 事件系统事件（`esp_event_handler_register`）：**

| 事件 ID | 说明 |
|---|---|
| `ESP_XIAOZHI_CHAT_EVENT_CONNECTED` | 已连接到服务器 |
| `ESP_XIAOZHI_CHAT_EVENT_DISCONNECTED` | 已断开连接 |
| `ESP_XIAOZHI_CHAT_EVENT_AUDIO_CHANNEL_OPENED` | 音频通道已打开 |
| `ESP_XIAOZHI_CHAT_EVENT_AUDIO_CHANNEL_CLOSED` | 音频通道已关闭 |

### 音频通道参数

```c
esp_xiaozhi_chat_audio_t audio = {
    .format = NULL,        // NULL = "opus"
    .sample_rate = 0,      // 0 = 16000
    .channels = 0,         // 0 = 1
    .frame_duration = 0,   // 0 = 60ms
};
```

## zhengchen 开发板 I2S 音频引脚

| 信号 | GPIO |
|---|---|
| I2S BCLK (out) | 15 |
| I2S WS (out) | 16 |
| I2S DOUT (扬声器) | 7 |
| I2S BCLK (in) | 5 |
| I2S WS (in) | 4 |
| I2S DIN (麦克风) | 6 |

- 音频输出：24kHz, 16-bit, 立体声
- 音频输入：16kHz, 16-bit, 单声道
- 物理层：I2S STD 模式

## Board Manager

- Board Manager 初始化后自动配置 SPI/I2S/GPIO/ADC/LEDC 等外设
- 组件通过 `epaper_port_attach_bmgr()` 等方式绑定 Board Manager 资源
- 组件不需要自行调用 `spi_bus_initialize()` / `gpio_config()` / `i2s_driver_install()`
- 生成的代码在 `components/gen_bmgr_codes/`（gitignored）

## LCD + LVGL (zhengchen_1_54tft_wifi)

ST7789 240×240 RGB565 驱动 + LVGL 9.5 UI，集成在 `app_display` 组件中。

### 文件布局

```
app_display/
  lcd_port.c / lcd_port.h      ← LCD 硬件初始化 (BMGR + esp_lcd)
  lv_conf.h                     ← LVGL 配置
  lvgl/
    lvgl_test_page.c / .h       ← LVGL 测试 UI
  idf_component.yml             ← lvgl/lvgl + esp_lvgl_port 依赖
```

### API

| 文件 | 函数 | 说明 |
|---|---|---|
| `lcd_port.h` | `lcd_test_run()` | LCD 硬件自检（彩条+渐变→色轮→色块）|
| `lvgl_test_page.h` | `lvgl_test_page_show()` | LVGL 初始化 + 测试 UI 展示 |

### LCD 初始化流程 (`lcd_port.c`)

1. `esp_board_manager_init()` → BMGR 初始化
2. `esp_board_periph_ref_handle("spi_lcd")` → 获取 SPI 总线句柄
3. `esp_lcd_new_panel_io_spi()` + `esp_lcd_new_panel_st7789()` → 创建面板
4. 背光 GPIO20 直控 (`gpio_set_level`)
5. `lcd_test_run()` 结束前 `lcd_deinit()` 释放资源

### LVGL 初始化流程 (`lvgl_test_page.c`)

1. `lcd_port.c` 的 `lcd_init()` 完成 LCD 面板初始化
2. `esp_lvgl_port_init()` → LVGL 核心 + display buffer 分配（PSRAM）
3. 注册 flush callback → `esp_lcd_panel_draw_bitmap()` (swap_bytes = false，因为 `LV_COLOR_16_SWAP=1`)
4. UI 构建：Flex 列布局 → header label → 动画 arc → 颜色循环按钮
5. `lv_task_handler()` 轮询（在 FreeRTOS task 中）

### LCD 引脚映射

| 信号 | GPIO | 来源 |
|---|---|---|
| SPI MOSI | 41 | `spi_lcd` peripheral |
| SPI SCLK | 42 | `spi_lcd` peripheral |
| CS | 21 | `gpio_lcd_cs` |
| DC | 40 | `gpio_lcd_dc` |
| RST | 45 | `gpio_lcd_res` |
| 背光 | 20 | `ledc_backlight` |

### LV_conf 关键设置

- `LV_COLOR_DEPTH 16` + `LV_COLOR_16_SWAP 1`
- `LV_FONT_MONTSERRAT_16 1`
- 33+ 未用 widget 全部显式 = 0（默认值为 1 当使用 lv_conf.h 时）
- `LV_USE_ANIMIMG` 是别名宏，实际宏为 `LV_USE_ANIMIMG`（注意拼写）
- 通过 `sdkconfig.defaults` 禁用 examples/demos：`CONFIG_LV_BUILD_EXAMPLES=n`、`CONFIG_LV_BUILD_DEMOS=n`

### 注意事项

- `LV_CONF_PATH` 在根 `CMakeLists.txt` 通过 `add_compile_definitions()` 全局设置，`lvgl__lvgl` managed component 自动继承
- `esp_lvgl_port` 处理 draw buffer 分配 + LVGL tick + flush callback，不需要自定义 flush
- PSRAM（Octal 80MHz）已在 `sdkconfig.defaults` 中启用，用于 LVGL framebuffer

## ESP-IDF 注意事项

- **ESP-IDF v6.0.1** — target `esp32s3`
- **PSRAM**：N16R8 模组使用 Octal 模式（`CONFIG_SPIRAM_MODE_OCT=y`），不是 Quad
- **Flash**：16MB，大 app 分区（`CONFIG_PARTITION_TABLE_SINGLE_APP_LARGE=y`）
- **Wi-Fi 重连**：失败时清除凭据重新进入配网，不无限重启
- **XiaoZhi Kconfig**：在 `menuconfig` → `Xiaozhi Assistant` 中配置 OTA URL、音频缓冲区、任务栈等

## Git

- 提交 `sdkconfig.defaults` 和 `sdkconfig.defaults.board`
- 忽略 `build/`, `managed_components/`, `dependencies.lock`, `sdkconfig`, `sdkconfig.old`, `*.swp`, `__pycache__/`

## 常见问题

### `components/gen_bmgr_codes/` 不存在或为空

运行 `idf.py bmgr -b <board>` 生成 Board Manager 配置代码。

### 切换板子后构建报错

```powershell
idf.py fullclean
idf.py reconfigure
idf.py bmgr -b <new_board>
idf.py build
```

### BLE 配网报 `undefined reference to esp_ble_gap_config_adv_data`

需要启用 Bluedroid + BLE 4.2。在 menuconfig 中：
- `Component config → Bluetooth → Bluedroid Options` 确保 `BT_BLE_42_FEATURES_SUPPORTED=y`
- `App Provisioning` 选择 `ESP Network Provisioning BLE`

### `PSRAM chip not connected`

N16R8 模组必须使用 Octal PSRAM 模式，不能是 Quad。

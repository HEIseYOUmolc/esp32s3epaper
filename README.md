# ESP32-S3 ePaper OpenAI Chat

这是一个基于 ESP-IDF v6.0.1 的 ESP32-S3 工程。当前工程重点已经从最初的 OpenAI 联网示例，扩展为：

- Wi-Fi 配网与联网
- ESP Board Manager 板级资源管理
- Waveshare ESP32-S3-ePaper-3.97 板级配置
- e-Paper 官方驱动接入
- e-Paper 图片循环显示测试
- ST7789 LCD 驱动（Board Manager + esp_lcd）
- LVGL 9.5 集成（esp_lvgl_port）

当前默认流程是：初始化 Board Manager，连接网络，然后通过 LVGL 在 ST7789 LCD 上显示 UI 测试页面。

## 当前状态

- 目标芯片：`esp32s3`
- ESP-IDF：v6.0.1
- 开发板：Waveshare ESP32-S3-ePaper-3.97
- Flash：16 MB
- PSRAM：Octal PSRAM，适配 N16R8 模组
- 默认联网方式：自定义 Web HTTP SoftAP 配网
- 可选联网方式：官方 `network_provisioning` SoftAP / BLE
- 当前显示测试：`lvgl_test_page_show()`（LVGL UI on ST7789 LCD）
- Board Manager 组件：`espressif/esp_board_manager` v0.6.0
- e-Paper 驱动来源：官方 e-Paper 组件代码，已改为通过 Board Manager 获取 SPI/GPIO 资源

当前 `main/main.c` 大致流程：

```c
ESP_ERROR_CHECK(esp_board_manager_init());
ESP_ERROR_CHECK(app_network_start_and_wait());
lvgl_test_page_show();
```

## 组件依赖

`main/idf_component.yml` 管理外部组件下载：

```yaml
dependencies:
  espressif/openai: ^1.1.0
  espressif/network_provisioning: ^1.2.4
  espressif/qrcode: ^0.2.0
  espressif/mdns: ^1.11.2
  espressif/esp_board_manager: ^0.6.0
```

ESP-IDF v6 不再提供旧的 `json` 组件名，但 `espressif/openai` v1.1.0 仍依赖它。本工程保留了一个本地兼容组件：

```text
components/json/
```

它的作用是把旧组件名 `json` 转接到 `espressif/cjson`。

## 当前文件结构

```text
esp32_openai_chat/
  CMakeLists.txt
  README.md
  sdkconfig.defaults

  main/
    CMakeLists.txt
    idf_component.yml
    Kconfig.projbuild
    main.c

  components/
    app_network/
      CMakeLists.txt
      include/app_network.h
      include/web_prov.h
      include/esp_network_prov.h
      app_network.c
      web_prov.c
      esp_network_prov.c

    app_display/
      CMakeLists.txt
      idf_component.yml
      include/epaper_display.h
      include/epaper_test.h
      include/lcd_port.h
      epaper_display.c
      epaper_test.c
      lcd_port.c
      lv_conf.h
      lvgl/lvgl_test_page.h
      lvgl/lvgl_test_page.c

    epaper_lib/
      Fonts/
      GUI_Paint.*
      ...

    epaper_port/
      CMakeLists.txt
      epaper_port.*
      epaper_bsp.*
      ImageData.*

    waveshare_esp32s3_epaper_3_97/
      boards/waveshare_esp32s3_epaper_3_97/
        board_info.yaml
        board_peripherals.yaml
        board_devices.yaml
        sdkconfig.defaults.board

    json/
```

`main` 现在只负责应用流程，网络和显示已经拆成组件：

- `components/app_network`：联网、Web 配网、官方 SoftAP/BLE 配网
- `components/app_display`：e-Paper 显示测试封装 + ST7789 LCD 驱动 + LVGL UI
- `components/epaper_port`：官方 e-Paper 驱动适配层
- `components/epaper_lib`：官方绘图、字体、图像辅助代码
- `components/waveshare_esp32s3_epaper_3_97`：Board Manager 板级配置

## CMake 组织方式

`main/CMakeLists.txt` 保持很薄：

```cmake
idf_component_register(
     SRCS "main.c"
     INCLUDE_DIRS "."
     PRIV_REQUIRES
          esp_board_manager
          app_network
          app_display
)
```

`app_network` 自己声明网络相关依赖：

```cmake
idf_component_register(
    SRCS ${srcs}
    INCLUDE_DIRS "include"
    PRIV_REQUIRES
        network_provisioning
        qrcode
        esp_wifi
        esp_event
        esp_netif
        esp_http_server
        nvs_flash
        protocomm
)
```

`app_display` 自己声明显示相关依赖：

```cmake
idf_component_register(
    SRCS ${srcs}
    INCLUDE_DIRS "include" "lvgl"
    PRIV_REQUIRES 
        esp_board_manager
        epaper_port
        epaper_lib
        heap
        esp_lcd
        driver
        lvgl
        esp_lvgl_port
)
```

注意：`esp_board_manager_init()` 可以放在 `main` 里统一调用，但如果某个组件内部 include 或调用了 `esp_board_manager` API，该组件自己的 `CMakeLists.txt` 仍然需要声明 `esp_board_manager` 依赖。

## Board Manager 配置

当前板级配置目录：

```text
components/waveshare_esp32s3_epaper_3_97/boards/waveshare_esp32s3_epaper_3_97/
```

e-Paper 相关外设在 `board_peripherals.yaml` 中定义：

```yaml
spi_epaper:
  spi_port: SPI3_HOST
  mosi_io_num: 12
  sclk_io_num: 11
  max_transfer_sz: 4092

gpio_epaper_busy: GPIO3
gpio_epaper_rst:  GPIO46
gpio_epaper_dc:   GPIO9
gpio_epaper_cs:   GPIO10
```

串口中如果看到：

```text
PERIPH_SPI: SPI-2 peripheral initialized successfully
```

这是正常的。`SPI3_HOST` 在 ESP-IDF 枚举里通常对应数值 `2`，日志里打印的是内部编号，不代表配置变成了 `SPI2_HOST`。

生成 Board Manager 配置：

```powershell
idf.py bmgr -b waveshare_esp32s3_epaper_3_97
```

生成结果主要位于：

```text
components/gen_bmgr_codes/
```

## ST7789 LCD + LVGL

`app_display` 组件包含 ST7789 LCD 驱动和 LVGL 9.5 集成：

| 文件 | 职责 |
|---|---|
| `lcd_port.c` / `lcd_port.h` | LCD 初始化/反初始化（BMGR SPI + ST7789 + 背光 GPIO20） |
| `lcd_port.h` 定义 `LCD_WIDTH` / `LCD_HEIGHT` (240×240) |
| `lvgl/lvgl_test_page.c` / `h` | LVGL 测试 UI（Flex 布局 + 动态 arc + 按钮动画） |
| `lv_conf.h` | LVGL 配置（16bit color, Montserrat 16, 典型 widget 启用） |

依赖通过 `app_display/idf_component.yml` 声明：

```yaml
dependencies:
  lvgl/lvgl: "^9.5.0"
  espressif/esp_lvgl_port: "^2.8.0~1"
```

`LV_CONF_PATH` 在根 `CMakeLists.txt` 中通过 `add_compile_definition` 全局设置，使 `lvgl__lvgl` managed component 能找到 `lv_conf.h`。

当前默认入口：`main/main.c` → `lvgl_test_page_show()`。

## e-Paper 显示

`components/epaper_port` 已经改为通过 Board Manager 获取硬件资源：

```text
spi_epaper
gpio_epaper_busy
gpio_epaper_rst
gpio_epaper_dc
gpio_epaper_cs
```

也就是说，`epaper_port` 不再自己调用：

```c
spi_bus_initialize()
gpio_config()
```

而是通过：

```c
epaper_port_attach_bmgr();
```

绑定 Board Manager 已经初始化好的 SPI/GPIO。

应用层推荐只调用 `app_display` 暴露的测试接口：

```c
epaper_test_cycle_images(1, 3000);
epaper_test_show_text("HELLO", "ESP32-S3", "READY");
```

### 官方显示接口区别

- `EPD_Display()`：普通全屏刷新，稳定但闪烁明显
- `EPD_Display_Base()`：全屏刷新，并作为后续局刷/快刷的基准图
- `EPD_Display_Fast()`：快速全屏刷新，速度更快但残影可能更明显
- `EPD_Display_Fast_Base()`：快速全屏刷新，并设置基准图
- `EPD_Display_OneShot()`：一次性写完整帧，适合验证 SPI 传输
- `EPD_Display_Partial()`：局部刷新，适合时间、电量、状态图标
- `EPD_Display_4Gray()`：4 灰阶刷新，数据格式和普通 1bit 黑白图不同

e-Paper 全刷时页面闪几下是正常现象，这是墨水屏刷新波形导致的。后续如果要减少闪烁，可以尝试快速刷新或局部刷新。

## 中文显示状态

当前显示链路主要支持：

- 英文 ASCII
- 数字和常见符号
- `ImageData.c` 中的位图

中文还没有完整打通。后续要显示中文有三种路线：

- 固定中文内容转成图片或点阵数组
- 只嵌入项目需要的中文字库子集
- 接完整中文字库，但会明显增加 Flash 占用

## 配网模式

### Web HTTP SoftAP

默认方式。设备启动 SoftAP，名称类似：

```text
PROV_F0B424
```

连接该热点后打开：

```text
http://192.168.4.1/
```

网页会显示附近 Wi-Fi，点击后自动填入 Wi-Fi 名称。密码输入框位于 Wi-Fi 名称下方。信号强度用 Wi-Fi 格数显示，加密网络显示锁图标，开放网络不显示锁。

提交后页面会显示连接成功或失败。失败时会在 3 秒后跳回配置页。

### 官方 SoftAP Provisioning

使用 `espressif/network_provisioning` 的 SoftAP 配网模式。

可使用：

- ESP Provisioning App
- ESP SoftAP Provisioning App
- `esp_prov.py`

默认 PoP：

```text
abcd1234
```

### 官方 BLE Provisioning

使用 `espressif/network_provisioning` 的 BLE 配网模式。

需要启用 Bluedroid BLE 和 BLE 4.2（关闭BLE5.0） 相关选项。`network_provisioning` 依赖 `protocomm` 的 legacy BLE advertising API，例如：

```c
esp_ble_gap_config_adv_data()
esp_ble_gap_start_advertising()
```

只开启 BLE 5.0 不能替代这些 API。

## 构建

设置目标芯片：

```powershell
idf.py set-target esp32s3
```

生成 Board Manager 配置：

```powershell
idf.py bmgr -b waveshare_esp32s3_epaper_3_97
```

构建、烧录、监视：

```powershell
idf.py build
idf.py -p COMx flash monitor
```

如果切换了配网模式、蓝牙配置、Board Manager 配置，建议重新配置：

```powershell
idf.py reconfigure
```

如果构建状态混乱：

```powershell
idf.py fullclean
idf.py build
```

## Git 忽略策略

建议忽略：

```gitignore
build/
managed_components/
dependencies.lock
sdkconfig
sdkconfig.old
sdkconfig.*.old
```

说明：

- `build/` 是构建输出，不提交
- `managed_components/` 是组件管理器下载结果，不提交
- `dependencies.lock` 可忽略，让别人重新解析组件版本
- `sdkconfig` 是本地 menuconfig 生成配置，快速开发阶段可以不提交
- `sdkconfig.defaults` 建议提交，用来提供项目默认配置
- `sdkconfig.defaults.board` 建议提交，用来提供板级默认配置

如果希望团队内换行符统一，可以增加 `.gitattributes`，让 C/CMake/YAML/Markdown 保持 LF。

## 最近更新

### 2026-07-04

- 集成 LVGL 9.5 + `esp_lvgl_port`，LVGL 代码位于 `app_display/lvgl/` 子目录
- 创建 `lvgl/lvgl_test_page.c/h`：Flex 布局、动画 arc、颜色循环按钮
- 创建 `app_display/lv_conf.h`：LVGL 9 配置，显式禁用所有未用 widget
- 创建 `app_display/idf_component.yml`：声明 `lvgl/lvgl` 和 `espressif/esp_lvgl_port` 依赖
- 创建 `lcd_port.c/h`：ST7789 驱动（BMGR SPI + esp_lcd），替代旧的 `lcd_test.c/h`
- 删除 8×16 bitmap 软件字体渲染（`lcd_test_show_text` / `draw_char` / `draw_string`），改为 LVGL 字体引擎
- 根 `CMakeLists.txt` 添加 `LV_CONF_PATH` 全局编译定义
- `sdkconfig.defaults` 添加 `CONFIG_LV_BUILD_EXAMPLES=n`、`CONFIG_LV_BUILD_DEMOS=n`，清理遗留 `CONFIG_ENABLE_*` 和 `AUTO_CONFIG_DEVICE_AND_PERIPHERAL`
- 移除 `lcd_display.c/h`（不必要的 HAL 包装层）

### 2026-07-01

- 将网络代码从 `main/network` 拆到 `components/app_network`
- 将显示代码从 `main/display` 拆到 `components/app_display`
- 简化 `main/CMakeLists.txt`，让 `main` 只依赖 `app_network`、`app_display` 和 `esp_board_manager`
- 增加 Waveshare ESP32-S3-ePaper-3.97 的 Board Manager 板级配置
- 配置 e-Paper SPI/GPIO 资源：
  - `SPI3_HOST`
  - MOSI GPIO12
  - SCLK GPIO11
  - CS GPIO10
  - DC GPIO9
  - RST GPIO46
  - BUSY GPIO3
- 将官方 e-Paper port 改为通过 Board Manager 获取 SPI/GPIO
- 增加 `epaper_test_cycle_images()`，循环测试 `ImageData.c` 中的官方图片
- 修复 e-Paper 大帧 SPI 发送超过单次传输上限的问题
- 梳理 `EPD_Display*` 官方接口区别
- 给 `app_display` 相关函数补充中文注释
- 说明 `SPI3_HOST` 日志显示为 `SPI-2` 的原因
- 整理 Git 上传流程和 `dependencies.lock`、`sdkconfig.defaults` 的提交策略

### 2026-06-30

- 创建 ESP32 OpenAI Chat 工程
- 添加 `espressif/openai` v1.1.0
- 添加本地 `components/json` 兼容 ESP-IDF v6 的旧 `json` 组件名
- 添加 `espressif/network_provisioning` v1.2.4
- 添加 `espressif/qrcode` v0.2.0
- 添加 `espressif/mdns` v1.11.2
- 实现三种配网方式：
  - 自定义 Web HTTP SoftAP
  - 官方 SoftAP Provisioning
  - 官方 BLE Provisioning
- Web 配网页面增加 Wi-Fi 扫描列表、信号格、锁图标、连接结果反馈
- 连接失败后清除旧 Wi-Fi 凭据并重新进入配网，避免无限重启
- 设置 16 MB Flash 和大 app 分区，解决固件体积溢出问题

## 常见问题

### `Failed to resolve component 'json' required by component 'espressif__openai'`

`espressif/openai` v1.1.0 仍依赖旧组件名 `json`。ESP-IDF v6 使用的是 `espressif/cjson`。本工程通过 `components/json` 做兼容。

### `cjson/cJSON.h: No such file or directory`

不要在 `components/json/include` 里手写假的 `cJSON.h`。它可能遮蔽真实的 `cjson/cJSON.h` include 路径。

### App partition is too small

固件超过默认 1 MB app 分区。使用 16 MB Flash 和大 app 分区：

```text
CONFIG_ESPTOOLPY_FLASHSIZE_16MB=y
CONFIG_PARTITION_TABLE_SINGLE_APP_LARGE=y
```

### `undefined reference to esp_ble_gap_config_adv_data`

BLE 配网使用 legacy BLE advertising API，需要启用 Bluedroid BLE 和 BLE 4.2 功能。

### `PSRAM chip is not connected, or wrong PSRAM line mode`

Waveshare ESP32-S3-ePaper-3.97 使用 N16R8 模组时，PSRAM 应配置为 Octal，而不是 Quad。

### `failed to load RF calibration data (0x1102)`

通常不是错误。常见于首次启动、擦除 Flash、NVS 清空或分区变化后，系统会重新做 RF 校准并保存。

### Ninja `.ninja_lock` 或 `.ninja_log` permission denied

通常是另一个构建进程、编辑器任务、杀毒软件或中断的 build 占用了构建目录。关闭其他构建任务后重试，必要时执行 `idf.py fullclean`。

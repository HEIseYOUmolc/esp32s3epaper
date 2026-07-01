# ESP32 OpenAI Chat

ESP-IDF example for ESP32-S3. The project connects the board to Wi-Fi, then uses `espressif/openai` v1.1.0 to send one ChatCompletion request.

## Current State

- Target: `esp32s3`
- ESP-IDF: tested with v6.0.1
- Current app entry: Wi-Fi provisioning followed by an ESP Board Manager bring-up test
- Default provisioning mode: Web HTTP SoftAP
- Optional provisioning modes: official `network_provisioning` SoftAP and BLE
- Flash config: 16 MB flash, large single factory app partition
- OpenAI component: `espressif/openai` v1.1.0

## Component Dependencies

`main/idf_component.yml` pulls these registry components:

```yaml
dependencies:
  espressif/openai: ^1.1.0
  espressif/network_provisioning: ^1.2.4
  espressif/qrcode: ^0.2.0
  espressif/mdns: ^1.11.2
  espressif/esp_board_manager: ^0.6.0
```

ESP-IDF v6 no longer provides the old `json` component name expected by `espressif/openai` v1.1.0. This project keeps a small local compatibility component:

- `components/json/CMakeLists.txt`: forwards to `cjson`
- `components/json/idf_component.yml`: depends on `espressif/cjson`

Do not add a local `cJSON.h` wrapper in `components/json/include`; that can shadow the real `cjson/cJSON.h` include path and break compilation.

## File Layout

- `main/main.c`: application entry point
- `main/openai_chat.c`: OpenAI ChatCompletion request flow
- `main/network/app_network.c`: NVS, Wi-Fi station, provisioning mode selection, reconnect handling
- `main/network/web_prov.c`: custom SoftAP web form, Wi-Fi scan list, result page
- `main/network/esp_network_prov.c`: wrapper for official `espressif/network_provisioning` SoftAP/BLE modes
- `main/mdns/mdns_test.c`: mDNS test service published after Wi-Fi is ready
- `main/display/epaper_test.c`: ESP Board Manager initialization and device-handle probing
- `components/json`: compatibility component for `espressif/openai`
- `sdkconfig.defaults`: project defaults for flash size, partition table, OpenAI feature flags, and provisioning defaults

## ESP Board Manager Test

The current `app_main()` runs Wi-Fi first, then starts the Board Manager test:

```c
ESP_ERROR_CHECK(app_network_start_and_wait());
ESP_ERROR_CHECK(epaper_test_run());
```

`epaper_test_run()` now calls `esp_board_manager_init()` and probes common device names:

- `display_epaper`
- `display_lcd`
- `lcd_touch`
- `lcd_brightness`
- `fs_sdcard`

`esp_board_manager` requires generated board configuration before a real device handle can exist. After the component is downloaded, set the extra action path and generate board-manager config:

```powershell
$env:IDF_EXTRA_ACTIONS_PATH="managed_components/espressif__esp_board_manager"
idf.py gen-bmgr-config -l
idf.py gen-bmgr-config -b <board_name_or_index>
```

The command generates board files under:

```text
components/gen_bmgr_codes/
```

For the Waveshare ESP32-S3 ePaper 3.97 board, first check whether it appears in `idf.py gen-bmgr-config -l`. If it is not listed, a custom Board Manager board definition must be added before e-Paper refresh can be driven through this component.

This update intentionally removes the previous local `boards` component path because it conflicted with ESP-IDF's early component-requirements scan when `CONFIG_BOARD_TARGET_PATH` was not ready.

At this stage the test verifies that Board Manager can initialize and expose configured device handles. The actual Waveshare e-Paper clear/test-pattern flow should be added after the board config exists and the correct e-Paper device name/config format is confirmed.

## Configure

```powershell
idf.py set-target esp32s3
idf.py menuconfig
```

Set:

- `ESP32 OpenAI Chat Example` > `OpenAI API key`
- `ESP32 OpenAI Chat Example` > model, prompts, token limit if needed
- `App Provisioning` > `Provisioning mode`
- `App Provisioning` > service prefix, SoftAP password if needed, PoP

Default provisioning values:

```text
CONFIG_APP_NETWORK_MODE_WEB_HTTP=y
CONFIG_APP_PROV_SERVICE_PREFIX="PROV_"
CONFIG_APP_PROV_SERVICE_KEY=""
CONFIG_APP_PROV_POP="abcd1234"
CONFIG_APP_PROV_RESET_ON_BOOT=n
CONFIG_APP_PROV_CONNECTION_ATTEMPTS=5
```

## Provisioning Modes

### Web HTTP SoftAP

Default mode. The device starts a SoftAP named `PROV_xxxxxx`, where the suffix comes from the device MAC address.

Connect a phone or computer to the SoftAP, then open:

```text
http://192.168.4.1/
```

The page scans nearby Wi-Fi networks and shows them under the Wi-Fi name field. Selecting one fills the Wi-Fi name input. Password is entered below the Wi-Fi name. Signal strength is shown as Wi-Fi bars, secured networks show a lock icon, and open networks show no lock.

After submit, the page shows success or failure. On failure, it redirects back to the setup page after 3 seconds.

### Official SoftAP Provisioning

Uses `espressif/network_provisioning` over SoftAP.

Use:

- ESP Provisioning / ESP SoftAP Provisioning app
- or the component's `esp_prov.py` tool

The firmware prints a QR payload and serial QR code. The PoP is:

```text
abcd1234
```

### Official BLE Provisioning

Uses `espressif/network_provisioning` over BLE.

Use:

- ESP Provisioning / ESP BLE Provisioning app
- or the component's `esp_prov.py` tool

Important BLE settings:

```text
CONFIG_APP_NETWORK_MODE_PROV_BLE=y
CONFIG_BT_ENABLED=y
CONFIG_BT_BLUEDROID_ENABLED=y
CONFIG_BT_BLE_ENABLED=y
CONFIG_BT_GATTS_ENABLE=y
CONFIG_BT_BLE_42_FEATURES_SUPPORTED=y
```

`network_provisioning` uses `protocomm` legacy BLE advertising APIs such as `esp_ble_gap_config_adv_data()` and `esp_ble_gap_start_advertising()`. BLE 5.0 support alone does not replace this legacy advertising path, so BLE 4.2 features must stay enabled.

## Build And Flash

```powershell
idf.py build
idf.py -p COMx flash monitor
```

Replace `COMx` with the board serial port.

If switching between Web/SoftAP/BLE modes or after major config changes:

```powershell
idf.py reconfigure
```

When using `esp_board_manager`, generate the board config before building:

```powershell
$env:IDF_EXTRA_ACTIONS_PATH="managed_components/espressif__esp_board_manager"
idf.py gen-bmgr-config -l
idf.py gen-bmgr-config -b <board_name_or_index>
idf.py build
```

If stale build state causes confusing link/config errors:

```powershell
idf.py fullclean
idf.py build
```

## mDNS Test

After Wi-Fi is ready, the app starts mDNS with this hostname:

```text
esp32.local
```

It also publishes a test TCP service:

```text
_esp32-openai._tcp.local
port: 3333
instance: ESP32 OpenAI Chat mDNS Test
```

The service is only for discovery testing; the firmware does not currently open a TCP server on port 3333.

Test from a computer on the same LAN:

```powershell
ping esp32.local
```

On macOS or Windows with Bonjour installed:

```powershell
dns-sd -B _esp32-openai._tcp local
dns-sd -L "ESP32 OpenAI Chat mDNS Test" _esp32-openai._tcp local
```

Expected serial log:

```text
I mdns_test: mDNS hostname: esp32.local
I mdns_test: mDNS service: _esp32-openai._tcp.local port 3333
```

## 2026-06-30 Development Notes

Today's project work:

- Pulled the OpenAI example into an ESP-IDF project structure.
- Added `espressif/openai` v1.1.0 and local `components/json` compatibility for ESP-IDF v6.
- Added `espressif/network_provisioning` v1.2.4 and `espressif/qrcode` v0.2.0.
- Added `espressif/mdns` v1.11.2 and a small mDNS test service published as `esp32.local`.
- Implemented three provisioning paths:
  - custom Web HTTP SoftAP
  - official SoftAP provisioning
  - official BLE provisioning
- Refactored networking code into `main/network/`.
- Added Chinese comments to networking source files.
- Added Wi-Fi disconnect reason logging.
- Changed saved Wi-Fi credential failure handling: clear stale credentials and re-enter provisioning instead of rebooting through `ESP_ERROR_CHECK`.
- Added Web HTTP provisioning UI with nearby Wi-Fi list, password field, signal bars, lock icon for secured APs, and success/failure result page.
- Set flash defaults to 16 MB and large single app partition to avoid image overflow.
- Restored the full project after a temporary minimal official provisioning test.

## Troubleshooting

### `Failed to resolve component 'json' required by component 'espressif__openai'`

`espressif/openai` v1.1.0 still depends on the old component name `json`. ESP-IDF v6 uses the registry component `espressif/cjson`.

This project solves it with `components/json`, which forwards to `espressif/cjson`.

### `cjson/cJSON.h: No such file or directory`

Do not create a fake local `cJSON.h` that includes `cjson/cJSON.h` from the same local `json` component. That can shadow the real include path. The compatibility component should only express the dependency.

### App partition is too small

Use a larger partition table and correct flash size. This project defaults to:

```text
CONFIG_ESPTOOLPY_FLASHSIZE_16MB=y
CONFIG_PARTITION_TABLE_SINGLE_APP_LARGE=y
CONFIG_PARTITION_TABLE_FILENAME="partitions_singleapp_large.csv"
```

### `Detected size(16384k) larger than the size in the binary image header(2048k)`

The board has 16 MB flash, but the binary was configured for 2 MB. Set flash size to 16 MB in `menuconfig` or keep the `sdkconfig.defaults` values above.

### `undefined reference to esp_ble_gap_config_adv_data` or `esp_ble_gap_start_advertising`

`protocomm` BLE support was compiled, but the Bluedroid legacy BLE advertising implementation was not linked in.

Enable Bluedroid BLE and BLE 4.2 features:

```text
CONFIG_BT_ENABLED=y
CONFIG_BT_BLUEDROID_ENABLED=y
CONFIG_BT_BLE_ENABLED=y
CONFIG_BT_GATTS_ENABLE=y
CONFIG_BT_BLE_42_FEATURES_SUPPORTED=y
```

BLE 5.0 support can exist, but it does not replace the legacy advertising API used by `network_provisioning`.

### Ninja `.ninja_lock` or `.ninja_log` permission denied

This is a build directory lock/permission issue, not a C source issue.

Common causes:

- another `idf.py build` or `ninja` is still running
- VS Code ESP-IDF task is building in the background
- previous build was interrupted
- antivirus or indexer temporarily locked the build directory
- build directory was created from a different privilege level

Close other build tasks, then remove the lock/log or run `idf.py fullclean`.

### `failed to load RF calibration data (0x1102), falling back to full calibration`

Usually harmless. It means old RF calibration data was missing or invalid, so Wi-Fi/BLE performs full calibration and saves new data. This often happens after erase-flash, NVS cleanup, partition changes, or first boot.

### ESP Provisioning app reports offline or cannot get device version

This usually happens before Wi-Fi credentials are sent. Check:

- Use ESP Provisioning / ESP SoftAP Provisioning / ESP BLE Provisioning, not RainMaker unless the firmware is a RainMaker node.
- For SoftAP provisioning, make sure the phone stays connected to `PROV_xxxxxx`.
- On iOS, allow Local Network permission for the app.
- Disable VPN/proxy/cellular fallback during testing if the app cannot access the device.

For official SoftAP provisioning, the device endpoint is expected under:

```text
http://192.168.4.1/proto-ver
```

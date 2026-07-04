#include <stdint.h>
#include "esp_log.h"
#include "esp_mcp_engine.h"
#include "esp_mcp_tool.h"
#include "esp_mcp_property.h"
#include "app_mcp.h"

/* 日志标签 */
static const char *TAG = "app_mcp";

/* MCP 引擎全局实例 */
static esp_mcp_t *s_mcp = NULL;

/**
 * 扬声器音量设置工具回调
 *
 * MCP tool: device.speaker.set_volume
 * 参数: volume (int, 0-100)
 * AI 通过此工具控制设备扬声器音量
 *
 * TODO: 关联到 app_audio 的实际音量控制
 */
static esp_mcp_value_t cb_set_volume(const esp_mcp_property_list_t *props)
{
    int vol = esp_mcp_property_list_get_property_int(props, "volume");
    ESP_LOGI(TAG, "设置扬声器音量: %d", vol);
    /* TODO: 调用音频驱动设置实际音量 */
    return esp_mcp_value_create_int(vol);
}

/**
 * LED 亮度设置工具回调
 *
 * MCP tool: device.led.set_brightness
 * 参数: brightness (int, 0-100)
 * AI 通过此工具控制板载 LED 亮度（GPIO38）
 *
 * TODO: 实现 GPIO38 PWM 亮度控制
 */
static esp_mcp_value_t cb_set_led(const esp_mcp_property_list_t *props)
{
    int brightness = esp_mcp_property_list_get_property_int(props, "brightness");
    ESP_LOGI(TAG, "设置 LED 亮度: %d", brightness);
    /* TODO: LEDC PWM 初始化 + 占空比设置 */
    return esp_mcp_value_create_int(brightness);
}

/**
 * 初始化 MCP 引擎
 *
 * 创建 MCP 实例并注册设备控制工具集。
 * 当前注册的工具：
 *   - device.speaker.set_volume : 音量控制 (0-100)
 *   - device.led.set_brightness : LED 亮度控制 (0-100)
 *
 * 后续可在此扩展更多工具（屏幕亮度、GPIO 控制等）。
 *
 * @return ESP_OK 成功
 */
esp_err_t app_mcp_init(void)
{
    /* 创建 MCP 引擎实例 */
    ESP_ERROR_CHECK(esp_mcp_create(&s_mcp));

    /* 注册扬声器音量控制工具 */
    esp_mcp_tool_t *vol_tool = esp_mcp_tool_create(
        "device.speaker.set_volume",
        "设置扬声器音量 (0-100)",
        cb_set_volume);
    if (vol_tool) {
        esp_mcp_property_t *vol_prop = esp_mcp_property_create_with_range("volume", 0, 100);
        if (vol_prop) {
            esp_mcp_tool_add_property(vol_tool, vol_prop);
        }
        esp_mcp_add_tool(s_mcp, vol_tool);
    }

    /* 注册 LED 亮度控制工具 */
    esp_mcp_tool_t *led_tool = esp_mcp_tool_create(
        "device.led.set_brightness",
        "设置 LED 亮度 (0-100)",
        cb_set_led);
    if (led_tool) {
        esp_mcp_property_t *led_prop = esp_mcp_property_create_with_range("brightness", 0, 100);
        if (led_prop) {
            esp_mcp_tool_add_property(led_tool, led_prop);
        }
        esp_mcp_add_tool(s_mcp, led_tool);
    }

    ESP_LOGI(TAG, "MCP 引擎初始化完成（已注册 %d 个工具）", 2);
    return ESP_OK;
}

/**
 * 获取 MCP 引擎全局实例
 * 用于传递给 esp_xiaozhi_chat_config_t 的 mcp_engine 字段
 */
esp_mcp_t *app_mcp_get_engine(void)
{
    return s_mcp;
}

#pragma once

#include "esp_err.h"
#include "esp_mcp_engine.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 获取 MCP 引擎全局实例
 * 用于传递给 esp_xiaozhi_chat_config_t.mcp_engine
 */
esp_mcp_t *app_mcp_get_engine(void);

/**
 * 初始化 MCP 引擎
 * 创建 MCP 实例并注册所有设备控制工具
 */
esp_err_t app_mcp_init(void);

#ifdef __cplusplus
}
#endif

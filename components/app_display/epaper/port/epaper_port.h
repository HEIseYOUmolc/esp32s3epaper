#ifndef EPAPER_DRIVER_H
#define EPAPER_DRIVER_H

#include "esp_err.h"
#include "GUI_BMPfile.h"
#include "GUI_Paint.h"
#include "ImageData.h"


/**
 * GPIO config
**/
#define EPD_SCLK_PIN    11
#define EPD_MOSI_PIN    12

#define EPD_CS_PIN      10

#define EPD_DC_PIN      9

#define EPD_RST_PIN     46
#define EPD_BUSY_PIN    3



// Display resolution
#define EPD_WIDTH               800
#define EPD_HEIGHT              480
#define EPD_SIZE_MONO           48000
#define EPD_SIZE_4GRAY          96000

// Refresh mode
#define Partial_refresh         0
#define Global_refresh          1

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 从 ESP Board Manager 获取 e-Paper 所需的 SPI/GPIO 资源。
 *
 * 调用前需要先执行 esp_board_manager_init()。该函数不会初始化 SPI 总线，
 * 也不会重新配置 GPIO，只会在 Board Manager 已初始化的 SPI 总线上添加
 * e-Paper SPI device，并记录 RST/DC/CS/BUSY 引脚。
 */
esp_err_t epaper_port_attach_bmgr(void);

/**
 * @brief 兼容官方示例的初始化入口。
 *
 * 当前工程中它等价于 epaper_port_attach_bmgr()，不再直接初始化 SPI/GPIO。
 */
void epaper_port_init(void);

void EPD_Init(void);
void EPD_Init_Fast(void);
void EPD_Init_Partial(void);
void EPD_Init_4GRAY(void);
void EPD_Clear(void);
void EPD_Clear_Black(void);
void EPD_Display(const UBYTE *Image);
void EPD_Display_Base(const UBYTE *Image);
void EPD_Display_Fast(const UBYTE *Image);
void EPD_Display_Fast_Base(const UBYTE *Image);
void EPD_Display_OneShot(const UBYTE *Image);
void EPD_Display_Partial(const UBYTE *Image, UWORD Xstart, UWORD Ystart, UWORD Xend, UWORD Yend);
void EPD_Display_4Gray(const UBYTE *Image);
void EPD_Sleep(void);

#ifdef __cplusplus
}
#endif



#endif // !EPAPER_PORT_H

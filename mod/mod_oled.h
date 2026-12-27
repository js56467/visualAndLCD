#ifndef __OLED_H
#define __OLED_H



typedef struct {
    uint8_t width;          // 字符宽度（像素），任意值
    uint8_t height;         // 字符高度（像素），必须是 8 的倍数：8/16/24...
    const uint8_t *data;    // 字库数据
} OLED_Font;

typedef struct typFNT_GB16 {
    unsigned char Index[2];   // ② char → unsigned char，避免 0xFF 变 -1
    unsigned char Msk[32];
} typFNT_GB16;                // 顺便加个 typedef 名，用起来方便


#define OLED_ADDR     0x3C        // 7位地址，SA0=1 时改 0x3D
#define OLED_ADDR8    (OLED_ADDR << 1)   // HAL 需要的 8 位地址
#define OLED_CMD      0x00        // 控制字节：命令
#define OLED_DAT      0x40        // 控制字节：数据
#define OLED_WIDTH  128
#define OLED_HEIGHT 64
#define OLED_PAGES  (OLED_HEIGHT / 8)   // 8




/* 驱动层函数（SSD1306 128×64，I2C1 PB8=SCL/PB9=SDA，地址 0x3C） */
/* 把显存镜像 OLED_FrameBuf 整屏刷到 OLED（逐页 I2C 写 128 字节） */
void OLED_Refresh(void);
/* 上电初始化：等待、配置显示参数、清屏、开显示。
 * I2C1 外设由 CubeMX 的 MX_I2C1_Init() 配置，本函数不管外设初始化。
 * 内部有 HAL_Delay，需在调度器启动后调用。 */
void OLED_Init(void);
/* 清空显存镜像并立即刷屏 */
void OLED_Clear(void);
/* 在 (x,page) 写一个 ASCII 字符到显存，不自动刷屏。
 * 参数：x/page 坐标；ch 字符；font 字库 */
void OLED_ShowChar(uint8_t x, uint8_t page, uint8_t ch, const OLED_Font *font);
/* 在 (x,page) 写 ASCII 字符串到显存，不自动刷屏（多行写完再统一调 OLED_Refresh）。
 * 参数：x/page 坐标；s 字符串；font 字库 */
void OLED_ShowStringNoRefresh(uint8_t x, uint8_t page, const char *s, const OLED_Font *font);
/* 在 (x,page) 写 ASCII 字符串到显存并自动刷屏一次。
 * 参数：x/page 坐标；s 字符串；font 字库 */
void OLED_ShowString(uint8_t x, uint8_t page, const char *s, const OLED_Font *font);
/* 在 (x,page) 显示有符号整数十进制，自动刷屏。
 * 参数：x/page 坐标；num 整数；font 字库 */
void OLED_ShowNum(uint8_t x, uint8_t page, int32_t num, const OLED_Font *font);
/* 在 (x,page) 显示一个 16×16 汉字（page 取偶数 0/2/4/6），只写显存不自动刷屏。
 * 参数：x/page 坐标；cn 指向 GBK 内码 2 字节；hz 字库数组；count 汉字个数 */
void OLED_ShowChinese(uint8_t x, uint8_t page, const char *cn,
                      const typFNT_GB16 *hz, uint16_t count);
/* 显示一串 GBK 字符串（每个汉字 2 字节、列步进 16），写完自动刷屏。
 * 参数：x/page 坐标；s GBK 字符串；hz 字库数组；count 汉字个数 */
void OLED_ShowChineseStr(uint8_t x, uint8_t page, const char *s,
                         const typFNT_GB16 *hz, uint16_t count);
#endif

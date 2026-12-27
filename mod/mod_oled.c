#include <stdio.h>
#include "main.h"
#include "i2c.h"
#include "mod_oled.h"
#include "mod_oled_font.h"

/* ============================================================
 * mod_oled.c  ---  SSD1306 128x64 OLED 驱动层
 *
 * 接口：I2C1（SCL=PB8、SDA=PB9），7 位地址 0x3C（SA0=0），
 * HAL 需要 8 位地址 0x78（OLED_ADDR8）。I2C1 外设由 CubeMX 的
 * MX_I2C1_Init() 初始化，本文件不再初始化 I2C 外设。
 *
 * 架构：先在内存镜像 OLED_FrameBuf[8 页][128 列] 上画内容，
 * 最后调用 OLED_Refresh() 一次性按页刷到屏幕；
 * 不要在绘图函数逐次刷屏，否则 I2C 慢且容易闪。
 * 字体：font_8x16 是 8x16 的 ASCII 字库（指针可传 &font_8x16），
 * 16x16 汉字字库由调用方（如 GB_16 数组）传入。
 * ============================================================ */

/* 显存镜像：OLED 按“页”组织，每页 8 行像素 × 128 列，
 * 一个字节对应同一列里的 8 个纵向像素，bit0 在上、bit7 在下 */
uint8_t OLED_FrameBuf[OLED_PAGES][OLED_WIDTH];  // 显存镜像

/* 8×16 ASCII 字库对象，外部用 &font_8x16 传给显示函数 */
const OLED_Font font_8x16 = {8, 16, OLED_ASCLL_8x16Mo};

/* 发一条 OLED 命令（控制字节 0x00）。
 * 参数：cmd  命令字节；返回：无 */
void OLED_WriteCmd(uint8_t cmd) {
    uint8_t buf[2] = {OLED_CMD, cmd};
    HAL_I2C_Master_Transmit(&hi2c1, OLED_ADDR8, buf, 2, 100);
}

/* 发一个 OLED 数据字节（控制字节 0x40）。
 * 参数：dat  数据字节；返回：无 */
void OLED_WriteData(uint8_t dat) {
    uint8_t buf[2] = {OLED_DAT, dat};
    HAL_I2C_Master_Transmit(&hi2c1, OLED_ADDR8, buf, 2, 100);
}

/* 连续写一页数据：0x40 + N 个数据，一次 I2C 事务发完。
 * 参数：dat  数据缓冲（长度至少 len）；
 *       len  字节数，最大 128（内部静态缓冲 129 字节）；
 * 返回：无 */
void OLED_WriteDataBuf(uint8_t *dat, uint16_t len) {
    static uint8_t buf[129];
    buf[0] = OLED_DAT;
    memcpy(&buf[1], dat, len);
    HAL_I2C_Master_Transmit(&hi2c1, OLED_ADDR8, buf, len + 1, 200);
}


// 清空显存镜像并立即刷屏（全屏熄灭）
void OLED_Clear(void) {
    memset(OLED_FrameBuf, 0x00, sizeof(OLED_FrameBuf));  // 清显存
    OLED_Refresh();                                      // 刷上屏
}

void OLED_Fill(void) {              // 全屏点亮
    uint8_t one[128];
    memset(one, 0xFF, sizeof(one));
    for (uint8_t page = 0; page < 8; page++) {
        OLED_WriteCmd(0xB0 + page);
        OLED_WriteCmd(0x00);
        OLED_WriteCmd(0x10);
        OLED_WriteDataBuf(one, 128);
    }
}

// 其它常用：OLED_WriteCmd(0xAF) 开 / (0xAE) 关 / (0xA7) 反显 / (0xA6) 正常
// 对比度：OLED_WriteCmd(0x81); OLED_WriteCmd(亮度 0~255);

void OLED_Init(void) {
    HAL_Delay(100);            // 上电等 RES# 释放（高）

    OLED_WriteCmd(0xAE);        // ① 关显示（先关，配完再开）

    OLED_WriteCmd(0xD5);        // 时钟分频 / 振荡频率
    OLED_WriteCmd(0x80);        //    推荐 0x80

    OLED_WriteCmd(0xA8);        // 多路复用比 MUX
    OLED_WriteCmd(0x3F);        //    1/64 duty（128x64 固定 0x3F）

    OLED_WriteCmd(0xD3);        // 显示偏移
    OLED_WriteCmd(0x00);        //    0

    OLED_WriteCmd(0x40);        // 显示起始行 = 第 0 行

    OLED_WriteCmd(0x8D);        // ★ 电荷泵设置（本版本手册必须！）
    OLED_WriteCmd(0x14);        //    ★ 使能内部电荷泵

    OLED_WriteCmd(0x20);        // 内存寻址模式
    OLED_WriteCmd(0x02);        //    页寻址模式（00=水平, 01=垂直, 10=页）

    OLED_WriteCmd(0xA1);        // 段重映射（列127→SEG0，左右镜像）
    OLED_WriteCmd(0xC8);        // COM 扫描方向（从下往上）

    OLED_WriteCmd(0xDA);        // COM 引脚硬件配置
    OLED_WriteCmd(0x12);        //    128x64 常用 0x12（手册流程图写 0x02，也可）

    OLED_WriteCmd(0x81);        // 对比度
    OLED_WriteCmd(0x7F);        //    0x7F 默认，0xCF 更亮

    OLED_WriteCmd(0xD9);        // 预充电周期
    OLED_WriteCmd(0x22);        //    默认 0x22（0xF1 也常用）

    OLED_WriteCmd(0xDB);        // VCOMH 反偏压
    OLED_WriteCmd(0x30);        //    ~0.83*VCC（0x20 默认 / 0x40 也常用）

    OLED_WriteCmd(0xA4);        // 整体显示 OFF（输出跟随 RAM，正常要这个）
    OLED_WriteCmd(0xA6);        // 正常显示（0xA7 反显）

    OLED_Clear();               // 清屏

    OLED_WriteCmd(0xAF);        // ② 开显示
}

// 把整块显存刷到 OLED（页寻址，逐页写 128 字节）
// 每页流程：0xB0+page 选页 -> 0x00/0x10 列地址归零 -> 一次 I2C 事务写 128 字节显存
void OLED_Refresh(void) {
    for (uint8_t page = 0; page < OLED_PAGES; page++) {
        OLED_WriteCmd(0xB0 + page);
        OLED_WriteCmd(0x00);
        OLED_WriteCmd(0x10);
        OLED_WriteDataBuf(OLED_FrameBuf[page], OLED_WIDTH);
    }
}



/* 在 (x, page) 显示一个字符（只改显存，不刷屏，需要立即看到要再调 OLED_Refresh()）。
 * 参数：x    列坐标 0~127；
 *       page 页坐标 0~7（每页 8 行，8x16 字库占 2 页）；
 *       ch   可打印 ASCII 字符（字库从 0x20 空格开始存）；
 *       font 字库指针，可传 &font_8x16。
 * 返回：无 */
void OLED_ShowChar(uint8_t x, uint8_t page, uint8_t ch, const OLED_Font *font) {
    uint8_t pages = font->height / 8;                 // 占几页
    const uint8_t *glyph =
        font->data + (ch - ' ') * (font->width * pages);  // 定位到该字符
    for (uint8_t pg = 0; pg < pages; pg++)
        for (uint8_t col = 0; col < font->width; col++)
            OLED_FrameBuf[page + pg][x + col] = glyph[pg * font->width + col];
}



/* 在 (x, page) 开始显示一串 ASCII 字符串，只写显存不刷屏。
 * 参数：x    起始列 0~127；
 *       page 起始页 0~7；
 *       s    以 '\0' 结尾的 ASCII 字符串；
 *       font 字库指针；
 * 返回：无。
 * 要一次写多行时用它，最后统一调一次 OLED_Refresh()，
 * 避免每行都刷一遍整屏（100kHz I2C 一次整屏刷新约 100ms）。 */
void OLED_ShowStringNoRefresh(uint8_t x, uint8_t page, const char *s, const OLED_Font *font) {
    while (*s) { OLED_ShowChar(x, page, (uint8_t)*s++, font); x += font->width; }
}

/* 在 (x, page) 开始显示一串 ASCII 字符串（按字符宽度右移），写完自动刷屏一次。
 * 参数：x    起始列 0~127；
 *       page 起始页 0~7；
 *       s    以 '\0' 结尾的 ASCII 字符串；
 *       font 字库指针；
 * 返回：无 */
void OLED_ShowString(uint8_t x, uint8_t page, const char *s, const OLED_Font *font) {
    OLED_ShowStringNoRefresh(x, page, s, font);
	OLED_Refresh();
}



/* 在 (x, page) 显示一个有符号十进制整数（sprintf 转字符串后经 OLED_ShowString，
 * 会自动刷屏）。
 * 参数：x    起始列 0~127；
 *       page 起始页 0~7；
 *       num  要显示的有符号整数；
 *       font 字库指针；
 * 返回：无 */
void OLED_ShowNum(uint8_t x, uint8_t page, int32_t num, const OLED_Font *font) {
    char buf[12];
    sprintf(buf, "%d", num);
    OLED_ShowString(x, page, buf, font);
	//   OLED_Refresh在全部显示完成以后再刷速度更快
	//OLED_Refresh();
}


/* 显示一个 16×16 汉字（只改显存，不自动刷屏）。
 * 参数：x    列坐标 0~127；
 *       page 页坐标，填偶数 0/2/4/6（占 2 页）；
 *       cn   指向汉字 GBK 内码的 2 个字节；
 *       hz   汉字字库数组首地址；
 *       count 字库里的汉字个数；
 * 返回：无 */
void OLED_ShowChinese(uint8_t x, uint8_t page, const char *cn,
                      const typFNT_GB16 *hz, uint16_t count)
{
    for (uint16_t i = 0; i < count; i++) {
        // 逐个比对 2 字节 GBK 内码
        if (hz[i].Index[0] == (uint8_t)cn[0] &&
            hz[i].Index[1] == (uint8_t)cn[1])
        {
            // 找到：写 16×16 = 2 页 × 16 列
            for (uint8_t pg = 0; pg < 2; pg++)
                for (uint8_t col = 0; col < 16; col++)
                    OLED_FrameBuf[page + pg][x + col] = hz[i].Msk[pg * 16 + col];
            return;
        }
    }
	OLED_Refresh();
}

/* 显示一串汉字（GBK 编码，每个汉字 2 字节，列号每次 +16），写完自动刷屏。
 * 参数：x    起始列 0~127；
 *       page 起始页（偶数 0/2/4/6）；
 *       s    GBK 字符串；
 *       hz   汉字字库数组首地址；
 *       count 字库里的汉字个数；
 * 返回：无 */
void OLED_ShowChineseStr(uint8_t x, uint8_t page, const char *s,
                         const typFNT_GB16 *hz, uint16_t count)
{
    while (*s) {
        OLED_ShowChinese(x, page, s, hz, count);
        s += 2;    // GBK 一个汉字 2 字节
        x += 16;   // 16×16 一个汉字宽 16 像素
    }
	OLED_Refresh();
}

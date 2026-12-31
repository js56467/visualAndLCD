#include <stdio.h>
#include "mod_camera.h"
#include "mod_st7789.h"
#include "mod_vision.h"

/* 帧缓冲里的像素是"高字节在前"的大端 RGB565（推屏时 bsp_st7789_write_raw
 * 就是按内存字节顺序原样发给 ST7789 的，屏上颜色正确）。而 Cortex-M4 是小端，
 * 把这块内存直接当 uint16_t 读会得到高、低字节颠倒的颜色——天花板在屏上
 * 是浅青蓝，视觉层却读成 (247,138,165) 的"橙红"，于是满天乱框。
 * 所以视觉层读像素时必须先做一次字节交换还原成真正的 RGB565。
 * 参数：raw 按小端读出的 16 位原始值；返回：真实的 RGB565 像素值。 */
static uint16_t vis_pix(uint16_t raw)
{
    return (uint16_t)((raw >> 8) | (raw << 8));
}

/* ------------------------------------------------------------
 * RGB565 拆成 8 位分量。
 * 写成内联展开而不是函数，因为这个循环要跑 43200 次，
 * 函数调用开销会明显拖慢帧率。
 * 参数：p  RGB565 像素值（16 位）；
 * 返回：8 位 R/G/B 分量（0~255）。
 * ------------------------------------------------------------ */
static uint8_t vis_r8(uint16_t p)
{
    uint8_t v = (uint8_t)((p >> 11) & 0x1FU);
    return (uint8_t)((v << 3) | (v >> 2));
}

/* 参数：p RGB565 像素值；返回：8 位 G 分量（0~255） */
static uint8_t vis_g8(uint16_t p)
{
    uint8_t v = (uint8_t)((p >> 5) & 0x3FU);
    return (uint8_t)((v << 2) | (v >> 4));
}

/* 参数：p RGB565 像素值；返回：8 位 B 分量（0~255） */
static uint8_t vis_b8(uint16_t p)
{
    uint8_t v = (uint8_t)(p & 0x1FU);
    return (uint8_t)((v << 3) | (v >> 2));
}

/* 红色判定（阈值见 mod_vision.h）：够亮且 R 明显大于 G、B。
 * 参数：p RGB565 像素值；返回：1 = 红色，0 = 不是。 */
static uint8_t vis_is_red(uint16_t p)
{
    uint8_t r8 = vis_r8(p);

    if (r8 <= (uint8_t)VIS_R_MIN)
    {
        return 0U;
    }
    if (((uint16_t)r8 <= ((uint16_t)vis_g8(p) + (uint16_t)VIS_RG_DIFF)) ||
        ((uint16_t)r8 <= ((uint16_t)vis_b8(p) + (uint16_t)VIS_RB_DIFF)))
    {
        return 0U;
    }
    return 1U;
}

/* ------------------------------------------------------------
 * 连通块（最大红色区域）统计用的数据结构。
 *
 * 做法：逐行把红色像素分成若干"段"（run），下一行与上一行
 * 有重叠（8 连通，含对角相邻）的段归为同一块；块在整幅画面
 * 中累计像素数、坐标和、颜色和、外接矩形，最后取像素最多的
 * 那一块。这样把黑色物体放到镜头前，挡住/露出的背景假红色
 * 像素只会影响外围小块，最大目标块的重心基本不动。
 *
 * 内存：VIS_MAX_COMP 个块表 + 两行段表，约 12KB 静态区。
 * 每行最多 CAM_W/2 段（1010 交替时 120 段），活动块数峰值
 * 不超过 两倍的每行段数，256 项足够。
 * ------------------------------------------------------------ */
#define VIS_MAX_RUNS   (((uint16_t)CAM_W + 1U) / 2U + 2U)
#define VIS_MAX_COMP   256U

typedef struct
{
    uint32_t sum_x;
    uint32_t sum_y;
    uint32_t sum_r;
    uint32_t sum_g;
    uint32_t sum_b;
    uint32_t count;
    uint16_t min_x;
    uint16_t max_x;
    uint16_t min_y;
    uint16_t max_y;
    uint16_t parent;    /* 0xFFFF = 根；并入别的块时指向根 */
    uint8_t  active;    /* 1 = 仍在跟踪；0 = 空闲/已结束 */
    uint8_t  seen;      /* 本行是否有像素并入 */
} vis_comp_t;

typedef struct
{
    uint16_t x0;
    uint16_t x1;
    uint16_t comp;      /* 所属块下标，0xFFFF = 未定 */
    uint16_t sr;        /* 本段红色像素 R 之和（最长 240 像素 × 255 < 65535） */
    uint16_t sg;        /* 本段红色像素 G 之和 */
    uint16_t sb;        /* 本段红色像素 B 之和 */
} vis_run_t;

static vis_comp_t s_comp[VIS_MAX_COMP];
static vis_run_t  s_prev[VIS_MAX_RUNS];
static vis_run_t  s_cur[VIS_MAX_RUNS];

/* 找块表里的根（并查集）。
 * 参数：i 块下标；返回：根下标。 */
static uint16_t vis_find_root(uint16_t i)
{
    uint16_t guard = 0U;

    while ((s_comp[i].parent != 0xFFFFU) && (guard < VIS_MAX_COMP))
    {
        i = s_comp[i].parent;
        guard++;
    }
    return i;
}

/* 把块 b 并入块 a，保留 a 的槽位，b 的槽位变空壳等待回收。
 * 参数：a, b 两个块下标；返回：合并后的根下标。 */
static uint16_t vis_merge(uint16_t a, uint16_t b)
{
    uint16_t ra = vis_find_root(a);
    uint16_t rb = vis_find_root(b);

    if (ra == rb)
    {
        return ra;
    }

    s_comp[ra].sum_x += s_comp[rb].sum_x;
    s_comp[ra].sum_y += s_comp[rb].sum_y;
    s_comp[ra].sum_r += s_comp[rb].sum_r;
    s_comp[ra].sum_g += s_comp[rb].sum_g;
    s_comp[ra].sum_b += s_comp[rb].sum_b;
    s_comp[ra].count += s_comp[rb].count;
    if (s_comp[rb].min_x < s_comp[ra].min_x) { s_comp[ra].min_x = s_comp[rb].min_x; }
    if (s_comp[rb].max_x > s_comp[ra].max_x) { s_comp[ra].max_x = s_comp[rb].max_x; }
    if (s_comp[rb].min_y < s_comp[ra].min_y) { s_comp[ra].min_y = s_comp[rb].min_y; }
    if (s_comp[rb].max_y > s_comp[ra].max_y) { s_comp[ra].max_y = s_comp[rb].max_y; }
    if (s_comp[rb].seen != 0U) { s_comp[ra].seen = 1U; }

    s_comp[rb].sum_x = 0U;
    s_comp[rb].sum_y = 0U;
    s_comp[rb].sum_r = 0U;
    s_comp[rb].sum_g = 0U;
    s_comp[rb].sum_b = 0U;
    s_comp[rb].count = 0U;
    s_comp[rb].active = 0U;
    s_comp[rb].parent = ra;
    return ra;
}

/* 申请一个空闲块槽位并初始化。
 * 参数：无；返回：槽位下标，0xFFFF = 表满（理论上不会发生）。 */
static uint16_t vis_alloc(void)
{
    uint16_t i;

    for (i = 0U; i < VIS_MAX_COMP; i++)
    {
        if ((s_comp[i].active == 0U) && (s_comp[i].parent == 0xFFFFU))
        {
            s_comp[i].sum_x = 0U;
            s_comp[i].sum_y = 0U;
            s_comp[i].sum_r = 0U;
            s_comp[i].sum_g = 0U;
            s_comp[i].sum_b = 0U;
            s_comp[i].count = 0U;
            s_comp[i].min_x = 0xFFFFU;
            s_comp[i].max_x = 0U;
            s_comp[i].min_y = 0xFFFFU;
            s_comp[i].max_y = 0U;
            s_comp[i].parent = 0xFFFFU;
            s_comp[i].active = 1U;
            s_comp[i].seen = 0U;
            return i;
        }
    }
    return 0xFFFFU;
}

/* 在最新一帧里找红色目标（最大红色连通块），统计重心、外接矩形、平均颜色。
 * 参数：fx, fy          最大块重心（帧坐标）
 *       bx, by, bw, bh  外接矩形（帧坐标，宽高）
 *       px              最大块像素数
 *       total           整帧红色像素总数
 *       avg_r/g/b       最大块平均 RGB
 *       指针传 NULL 表示不想要该输出。
 * 返回：0 = 找到了（px >= VIS_MIN_PIXELS）；1 = 帧缓冲未准备好；
 *       2 = 没找到或最大块太小（此时 total/px 仍有效）。
 * 注意：坐标是帧坐标 0..CAM_W-1 / 0..CAM_H-1，上屏要加 CAM_POS_X/CAM_POS_Y。 */
uint8_t mod_vision_find_red(uint16_t *fx, uint16_t *fy,
                            uint16_t *bx, uint16_t *by,
                            uint16_t *bw, uint16_t *bh,
                            uint32_t *px, uint32_t *total_out,
                            uint8_t *avg_r, uint8_t *avg_g, uint8_t *avg_b)
{
    const uint16_t *frame;
    uint16_t nprev = 0U;
    uint16_t y;
    uint16_t i;
    /* 最大块的结果单独拷出来，因为块槽位之后会被复用 */
    vis_comp_t best;
    uint8_t have_best = 0U;
    uint32_t total = 0U;

    /* 先把所有输出清零，没找到时调用方看到的都是 0 */
    if (fx != NULL)      { *fx = 0U; }
    if (fy != NULL)      { *fy = 0U; }
    if (bx != NULL)      { *bx = 0U; }
    if (by != NULL)      { *by = 0U; }
    if (bw != NULL)      { *bw = 0U; }
    if (bh != NULL)      { *bh = 0U; }
    if (px != NULL)      { *px = 0U; }
    if (total_out != NULL) { *total_out = 0U; }
    if (avg_r != NULL)   { *avg_r = 0U; }
    if (avg_g != NULL)   { *avg_g = 0U; }
    if (avg_b != NULL)   { *avg_b = 0U; }

    frame = mod_camera_frame();
    if (frame == NULL)
    {
        return 1U;
    }

    best.sum_x = 0U;
    best.sum_y = 0U;
    best.sum_r = 0U;
    best.sum_g = 0U;
    best.sum_b = 0U;
    best.count = 0U;
    best.min_x = 0xFFFFU;
    best.max_x = 0U;
    best.min_y = 0xFFFFU;
    best.max_y = 0U;
    best.parent = 0xFFFFU;
    best.active = 0U;
    best.seen = 0U;

    /* 清空块表 */
    for (i = 0U; i < VIS_MAX_COMP; i++)
    {
        s_comp[i].active = 0U;
        s_comp[i].parent = 0xFFFFU;
        s_comp[i].count = 0U;
    }

    for (y = 0U; y < (uint16_t)CAM_H; y++)
    {
        const uint16_t *row = &frame[(uint32_t)y * (uint32_t)CAM_W];
        uint16_t nruns = 0U;
        uint16_t x = 0U;

        /* 1) 扫出本行所有红色段，同时统计段内颜色和；
         *    连续红像素不足 VIS_RUN_MIN 个的短段直接丢弃（滤小噪点） */
        while ((x < (uint16_t)CAM_W) && (nruns < (uint16_t)VIS_MAX_RUNS))
        {
            uint16_t x0;
            uint16_t sr = 0U;
            uint16_t sg = 0U;
            uint16_t sb = 0U;

            if (vis_is_red(vis_pix(row[x])) == 0U)
            {
                x++;
                continue;
            }
            x0 = x;
            while ((x < (uint16_t)CAM_W) && (vis_is_red(vis_pix(row[x])) != 0U))
            {
                uint16_t p = vis_pix(row[x]);
                sr = (uint16_t)(sr + (uint16_t)vis_r8(p));
                sg = (uint16_t)(sg + (uint16_t)vis_g8(p));
                sb = (uint16_t)(sb + (uint16_t)vis_b8(p));
                x++;
            }
            total += (uint32_t)(uint16_t)(x - x0);

            /* 连续红像素不够 VIS_RUN_MIN 个：当噪声丢弃，不建段 */
            if ((uint16_t)(x - x0) < (uint16_t)VIS_RUN_MIN)
            {
                continue;
            }
            s_cur[nruns].x0 = x0;
            s_cur[nruns].x1 = (uint16_t)(x - 1U);
            s_cur[nruns].comp = 0xFFFFU;
            s_cur[nruns].sr = sr;
            s_cur[nruns].sg = sg;
            s_cur[nruns].sb = sb;
            nruns++;
        }

        /* 2) 本行开始：所有活动根块标记"未出现" */
        for (i = 0U; i < VIS_MAX_COMP; i++)
        {
            if ((s_comp[i].active != 0U) && (s_comp[i].parent == 0xFFFFU))
            {
                s_comp[i].seen = 0U;
            }
        }

        /* 3) 本行每个段，和上一行的段做重叠匹配 */
        for (i = 0U; i < nruns; i++)
        {
            uint16_t comp = 0xFFFFU;
            uint16_t p;
            uint16_t len;

            for (p = 0U; p < nprev; p++)
            {
                uint16_t c;
                if (s_prev[p].comp == 0xFFFFU)
                {
                    continue;
                }
                /* 8 连通：允许对角相邻，段区间 ±1 判断 */
                if ((s_prev[p].x0 <= (uint16_t)(s_cur[i].x1 + 1U)) &&
                    (s_cur[i].x0 <= (uint16_t)(s_prev[p].x1 + 1U)))
                {
                    c = vis_find_root(s_prev[p].comp);
                    if (comp == 0xFFFFU)
                    {
                        comp = c;
                    }
                    else if (comp != c)
                    {
                        comp = vis_merge(comp, c);
                    }
                }
            }

            if (comp == 0xFFFFU)
            {
                comp = vis_alloc();
            }
            if (comp == 0xFFFFU)
            {
                continue;
            }

            s_cur[i].comp = comp;
            len = (uint16_t)(s_cur[i].x1 - s_cur[i].x0 + 1U);

            s_comp[comp].sum_x += (uint32_t)(uint16_t)(s_cur[i].x0 + s_cur[i].x1) * (uint32_t)len / 2U;
            s_comp[comp].sum_y += (uint32_t)y * (uint32_t)len;
            s_comp[comp].sum_r += (uint32_t)s_cur[i].sr;
            s_comp[comp].sum_g += (uint32_t)s_cur[i].sg;
            s_comp[comp].sum_b += (uint32_t)s_cur[i].sb;
            s_comp[comp].count += len;
            s_comp[comp].seen = 1U;
            if (s_cur[i].x0 < s_comp[comp].min_x) { s_comp[comp].min_x = s_cur[i].x0; }
            if (s_cur[i].x1 > s_comp[comp].max_x) { s_comp[comp].max_x = s_cur[i].x1; }
            if (y < s_comp[comp].min_y) { s_comp[comp].min_y = y; }
            if (y > s_comp[comp].max_y) { s_comp[comp].max_y = y; }
        }

        /* 4) 行末收尾：本行没出现的活动块结束，比一比谁最大 */
        for (i = 0U; i < VIS_MAX_COMP; i++)
        {
            if ((s_comp[i].active != 0U) && (s_comp[i].parent == 0xFFFFU))
            {
                if (s_comp[i].seen == 0U)
                {
                    if (s_comp[i].count > 0U)
                    {
                        if ((have_best == 0U) || (s_comp[i].count > best.count))
                        {
                            best = s_comp[i];
                            best.parent = 0xFFFFU;
                            best.active = 0U;
                            have_best = 1U;
                        }
                    }
                    s_comp[i].active = 0U;
                }
            }
        }

        /* 5) 本行 run 的 comp 可能已被合并，先规整到根，再存为上一行 */
        for (i = 0U; i < nruns; i++)
        {
            if (s_cur[i].comp != 0xFFFFU)
            {
                s_cur[i].comp = vis_find_root(s_cur[i].comp);
            }
        }
        for (i = 0U; i < nruns; i++)
        {
            s_prev[i] = s_cur[i];
        }
        nprev = nruns;

        /* 6) 回收被合并的空壳槽位 */
        for (i = 0U; i < VIS_MAX_COMP; i++)
        {
            if (s_comp[i].parent != 0xFFFFU)
            {
                s_comp[i].sum_x = 0U;
                s_comp[i].sum_y = 0U;
                s_comp[i].sum_r = 0U;
                s_comp[i].sum_g = 0U;
                s_comp[i].sum_b = 0U;
                s_comp[i].count = 0U;
                s_comp[i].active = 0U;
                s_comp[i].parent = 0xFFFFU;
            }
        }
    }

    /* 最后一行之后还没收尾的块 */
    for (i = 0U; i < VIS_MAX_COMP; i++)
    {
        if ((s_comp[i].active != 0U) && (s_comp[i].parent == 0xFFFFU))
        {
            if (s_comp[i].count > 0U)
            {
                if ((have_best == 0U) || (s_comp[i].count > best.count))
                {
                    best = s_comp[i];
                    best.parent = 0xFFFFU;
                    best.active = 0U;
                    have_best = 1U;
                }
            }
            s_comp[i].active = 0U;
        }
    }

    if (total_out != NULL) { *total_out = total; }
    if (px != NULL)        { *px = (have_best != 0U) ? best.count : 0U; }

    if ((have_best == 0U) || (best.count < (uint32_t)VIS_MIN_PIXELS))
    {
        return 2U;
    }

    if (fx != NULL)    { *fx = (uint16_t)(best.sum_x / best.count); }
    if (fy != NULL)    { *fy = (uint16_t)(best.sum_y / best.count); }
    if (bx != NULL)    { *bx = best.min_x; }
    if (by != NULL)    { *by = best.min_y; }
    if (bw != NULL)    { *bw = (uint16_t)(best.max_x - best.min_x + 1U); }
    if (bh != NULL)    { *bh = (uint16_t)(best.max_y - best.min_y + 1U); }
    if (avg_r != NULL) { *avg_r = (uint8_t)(best.sum_r / best.count); }
    if (avg_g != NULL) { *avg_g = (uint8_t)(best.sum_g / best.count); }
    if (avg_b != NULL) { *avg_b = (uint8_t)(best.sum_b / best.count); }

    return 0U;
}

/* 在屏上画一个 1 像素宽的矩形框（4 条细线拼出）。
 * 参数：x0, y0  屏幕坐标左上角（调用方自己加 CAM_POS_X/CAM_POS_Y 偏移）；
 *       bw, bh  矩形宽高（像素，过小时退化成 3×3 小方块）；
 *       color   RGB565 颜色（如 ST7789_GREEN）；
 * 返回：无 */
void mod_vision_draw_box(uint16_t x0, uint16_t y0,
                         uint16_t bw, uint16_t bh, uint16_t color)
{
    if ((bw == 0U) || (bh == 0U))
    {
        return;
    }

    /* 太小的框退化成一个小方块，避免画线时坐标相减溢出 */
    if ((bw < 3U) || (bh < 3U))
    {
        mod_st7789_fill_rect(x0, y0, 3U, 3U, color);
        return;
    }

    mod_st7789_fill_rect(x0,                     y0,                     bw, 1U, color);
    mod_st7789_fill_rect(x0, (uint16_t)(y0 + bh - 1U), bw, 1U, color);
    mod_st7789_fill_rect(x0,                     y0, 1U, bh, color);
    mod_st7789_fill_rect((uint16_t)(x0 + bw - 1U), y0, 1U, bh, color);
}

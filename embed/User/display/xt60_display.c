#include "xt60_display.h"

#include "driver_st7789_interface.h"

#include "ch32v20x.h"
#include <rtthread.h>
#include <stdlib.h>
#include <string.h>

#define XT60_LCD_RST_PIN             GPIO_Pin_4
#define XT60_LCD_SCL_PIN             GPIO_Pin_5
#define XT60_LCD_RS_PIN              GPIO_Pin_6
#define XT60_LCD_SDA_PIN             GPIO_Pin_7
#define XT60_LCD_CS_PIN              GPIO_Pin_1

#define XT60_LCD_WIDTH               320
#define XT60_LCD_HEIGHT              172
#define XT60_LCD_X_OFFSET            0
#define XT60_LCD_Y_OFFSET            34
#define XT60_LCD_REFRESH_MS          1U
#define XT60_LCD_PANEL_FRAME_RATE    ST7789_FRAME_RATE_119_HZ
#define XT60_LCD_PANEL_INVERSION     ST7789_INVERSION_SELECTION_DOT
#define XT60_LCD_ACCESS_0           (ST7789_ORDER_PAGE_TOP_TO_BOTTOM | \
                                     ST7789_ORDER_COLUMN_RIGHT_TO_LEFT | \
                                     ST7789_ORDER_PAGE_COLUMN_REVERSE | \
                                     ST7789_ORDER_LINE_TOP_TO_BOTTOM | \
                                     ST7789_ORDER_COLOR_RGB | \
                                     ST7789_ORDER_REFRESH_LEFT_TO_RIGHT)
#define XT60_LCD_ACCESS_180         (ST7789_ORDER_PAGE_BOTTOM_TO_TOP | \
                                     ST7789_ORDER_COLUMN_LEFT_TO_RIGHT | \
                                     ST7789_ORDER_PAGE_COLUMN_REVERSE | \
                                     ST7789_ORDER_LINE_BOTTOM_TO_TOP | \
                                     ST7789_ORDER_COLOR_RGB | \
                                     ST7789_ORDER_REFRESH_RIGHT_TO_LEFT)

#define XT60_UI_BG_COLOR             0x0000
#define XT60_UI_TEXT_COLOR           0xFFFF
#define XT60_UI_MUTED_COLOR          0xC618
#define XT60_UI_LABEL_U_BG           0xF500
#define XT60_UI_LABEL_I_BG           0x0510
#define XT60_UI_LABEL_P_BG           0xA815
#define XT60_UI_VALUE_U_COLOR        0xFE60
#define XT60_UI_VALUE_I_COLOR        0x07FF
#define XT60_UI_VALUE_P_COLOR        0xF81F
#define XT60_UI_AUX_BG               0x3186
#define XT60_UI_AUX_U_BG             0xB400
#define XT60_UI_AUX_I_BG             0x0410
#define XT60_UI_AUX_P_BG             0x8010
#define XT60_UI_RUN_BG               0x03E0
#define XT60_UI_OFF_BG               0x7800
#define XT60_UI_ERR_BG               0xA800
#define XT60_UI_FLASH_RED            0xF800
#define XT60_UI_FLASH_GREEN          0x07E0
#define XT60_UI_FLASH_YELLOW         0xFFE0

#define XT60_ROW_HEIGHT              40
#define XT60_ROW_GAP                 2
#define XT60_CMD_TOP                 (XT60_ROW_HEIGHT * 3 + XT60_ROW_GAP * 2 + 2)
#define XT60_CMD_HEIGHT              (XT60_LCD_HEIGHT - XT60_CMD_TOP)
#define XT60_CMD_BAR_HEIGHT          34
#define XT60_CMD_BAR_TOP             (XT60_CMD_TOP + ((XT60_CMD_HEIGHT - XT60_CMD_BAR_HEIGHT) / 2))
#define XT60_CMD_VISIBLE_CHARS       22
#define XT60_LABEL_WIDTH             38
#define XT60_WARN_MARK_LEFT          (XT60_EXTRA_LEFT - 6)
#define XT60_VALUE_LEFT              50
#define XT60_VALUE_WIDTH             124
#define XT60_EXTRA_LEFT              184
#define XT60_EXTRA_LABEL_LEFT        192
#define XT60_EXTRA_VALUE_LEFT        238
#define XT60_EXTRA_LABEL_WIDTH       40

typedef struct
{
    GPIO_TypeDef *port;
    rt_uint16_t pin;
} xt60_diag_pin_t;

typedef struct
{
    rt_bool_t valid;
    uint16_t label_bg;
    uint16_t value_color;
    uint16_t extra_label_bg;
    uint16_t extra_value_color;
    uint8_t value_font;
    uint8_t warning_marked;
    char label_text[8];
    char value_text[16];
    char extra_label[8];
    char extra_value[16];
} xt60_display_row_cache_t;

typedef struct
{
    rt_bool_t valid;
    uint16_t bg_color;
    uint16_t text_color;
    uint16_t status_color;
    char text[XT60_CMD_VISIBLE_CHARS + 2];
} xt60_display_cmd_cache_t;

static const xt60_diag_pin_t g_lcd_diag_pins[] =
{
    {GPIOA, XT60_LCD_RST_PIN},
    {GPIOA, XT60_LCD_SCL_PIN},
    {GPIOA, XT60_LCD_RS_PIN},
    {GPIOA, XT60_LCD_SDA_PIN},
    {GPIOB, XT60_LCD_CS_PIN},
};

static st7789_handle_t g_lcd;
static rt_bool_t g_lcd_ready = RT_FALSE;
static rt_bool_t g_force_redraw = RT_TRUE;
static rt_bool_t g_flash_visible = RT_FALSE;
static rt_bool_t g_frame_ready = RT_FALSE;
static xt60_display_flash_t g_flash_kind = XT60_DISPLAY_FLASH_NONE;
static rt_tick_t g_flash_deadline_tick = 0;
static rt_tick_t g_next_refresh_tick = 0;
static uint8_t g_lcd_access = XT60_LCD_ACCESS_0;
static xt60_display_row_cache_t g_row_cache[3];
static xt60_display_cmd_cache_t g_cmd_cache;

static void xt60_display_invalidate_cache(void)
{
    memset(g_row_cache, 0, sizeof(g_row_cache));
    memset(&g_cmd_cache, 0, sizeof(g_cmd_cache));
}

static int xt60_display_apply_access(uint8_t access)
{
    if (st7789_set_memory_data_access_control(&g_lcd, access) != 0)
    {
        return -1;
    }

    g_lcd_access = access;
    g_force_redraw = RT_TRUE;
    g_frame_ready = RT_FALSE;
    xt60_display_invalidate_cache();
    return 0;
}

static rt_tick_t xt60_display_ms_to_tick(uint32_t ms)
{
    rt_tick_t tick;

    tick = (rt_tick_t)(((uint64_t)ms * RT_TICK_PER_SECOND + 999U) / 1000U);
    if (tick == 0)
    {
        tick = 1;
    }

    return tick;
}

static uint16_t xt60_display_flash_color(xt60_display_flash_t flash)
{
    if (flash == XT60_DISPLAY_FLASH_RED)
    {
        return XT60_UI_FLASH_RED;
    }
    if (flash == XT60_DISPLAY_FLASH_GREEN)
    {
        return XT60_UI_FLASH_GREEN;
    }
    if (flash == XT60_DISPLAY_FLASH_YELLOW)
    {
        return XT60_UI_FLASH_YELLOW;
    }

    return XT60_UI_BG_COLOR;
}

static const char *xt60_display_error_text(xt60_display_error_t error)
{
    if (error == XT60_DISPLAY_ERROR_UV)
    {
        return "UV";
    }
    if (error == XT60_DISPLAY_ERROR_OC)
    {
        return "OC";
    }
    if (error == XT60_DISPLAY_ERROR_OP)
    {
        return "OP";
    }

    return "OK";
}

static void xt60_display_format4(char *text, rt_size_t text_size, float value)
{
    char temp[16];
    float abs_value;

    if ((text == RT_NULL) || (text_size == 0U))
    {
        return;
    }

    abs_value = (value < 0.0f) ? -value : value;

    if (abs_value >= 99.95f)
    {
        int rounded = (value >= 0.0f) ? (int)(value + 0.5f) : (int)(value - 0.5f);
        rt_snprintf(temp, sizeof(temp), "%d", rounded);
    }
    else if (abs_value >= 9.995f)
    {
        int scaled = (value >= 0.0f) ? (int)(value * 10.0f + 0.5f) : (int)(value * 10.0f - 0.5f);
        int abs_scaled = (scaled < 0) ? -scaled : scaled;
        rt_snprintf(temp, sizeof(temp), "%s%d.%01d",
                    (scaled < 0) ? "-" : "",
                    abs_scaled / 10,
                    abs_scaled % 10);
    }
    else
    {
        int scaled = (value >= 0.0f) ? (int)(value * 100.0f + 0.5f) : (int)(value * 100.0f - 0.5f);
        int abs_scaled = (scaled < 0) ? -scaled : scaled;
        rt_snprintf(temp, sizeof(temp), "%s%d.%02d",
                    (scaled < 0) ? "-" : "",
                    abs_scaled / 100,
                    abs_scaled % 100);
    }

    rt_snprintf(text, text_size, "%4s", temp);
}

static void xt60_display_format_disabled(char *text, rt_size_t text_size)
{
    if ((text == RT_NULL) || (text_size == 0U))
    {
        return;
    }

    rt_snprintf(text, text_size, "%4s", "-.--");
}

static void xt60_display_fill_rect(uint16_t left, uint16_t top, uint16_t width, uint16_t height, uint16_t color)
{
    uint16_t right;
    uint16_t bottom;

    if ((width < 2U) || (height < 2U))
    {
        return;
    }

    right = left + width - 1U;
    bottom = top + height - 1U;
    (void)st7789_fill_rect(&g_lcd, left, top, right, bottom, color);
}

static void xt60_display_fill_round_rect(uint16_t left,
                                         uint16_t top,
                                         uint16_t width,
                                         uint16_t height,
                                         uint16_t color)
{
    if ((width < 8U) || (height < 10U))
    {
        xt60_display_fill_rect(left, top, width, height, color);
        return;
    }

    xt60_display_fill_rect(left + 2U, top, width - 4U, 2U, color);
    xt60_display_fill_rect(left + 1U, top + 2U, width - 2U, 2U, color);
    xt60_display_fill_rect(left, top + 4U, width, height - 8U, color);
    xt60_display_fill_rect(left + 1U, top + height - 4U, width - 2U, 2U, color);
    xt60_display_fill_rect(left + 2U, top + height - 2U, width - 4U, 2U, color);
}

static void xt60_display_write(uint16_t x, uint16_t y, const char *text, st7789_font_t font, uint16_t color)
{
    if ((text == RT_NULL) || (*text == '\0'))
    {
        return;
    }

    (void)st7789_write_string(&g_lcd, x, y, (char *)text, (uint16_t)strlen(text), color, font);
}

static void xt60_display_draw_status_dot(uint16_t x, uint16_t y, uint16_t color)
{
    xt60_display_fill_rect(x + 3U, y, 6U, 2U, color);
    xt60_display_fill_rect(x + 1U, y + 2U, 10U, 2U, color);
    xt60_display_fill_rect(x, y + 4U, 12U, 4U, color);
    xt60_display_fill_rect(x + 1U, y + 8U, 10U, 2U, color);
    xt60_display_fill_rect(x + 3U, y + 10U, 6U, 2U, color);
}

static void xt60_display_draw_static_frame(void)
{
    xt60_display_fill_rect(0, 0, XT60_LCD_WIDTH, XT60_LCD_HEIGHT, XT60_UI_BG_COLOR);

    xt60_display_fill_rect(0, XT60_ROW_HEIGHT, XT60_LCD_WIDTH, 2, XT60_UI_MUTED_COLOR);
    xt60_display_fill_rect(0, XT60_ROW_HEIGHT * 2 + XT60_ROW_GAP, XT60_LCD_WIDTH, 2, XT60_UI_MUTED_COLOR);
    xt60_display_fill_rect(0, XT60_ROW_HEIGHT * 3 + XT60_ROW_GAP * 2, XT60_LCD_WIDTH, 2, XT60_UI_MUTED_COLOR);
}

static void xt60_display_draw_row(uint16_t top,
                                  xt60_display_row_cache_t *cache,
                                  uint16_t label_bg,
                                  const char *label_text,
                                  rt_bool_t warning_marked,
                                  st7789_font_t value_font,
                                  uint16_t value_color,
                                  const char *value_text,
                                  const char *extra_label,
                                  uint16_t extra_label_bg,
                                  const char *extra_value,
                                  uint16_t extra_value_color)
{
    if ((cache == RT_NULL) ||
        (!cache->valid) ||
        (cache->label_bg != label_bg) ||
        (strcmp(cache->label_text, label_text) != 0))
    {
        xt60_display_fill_round_rect(6, top + 9, XT60_LABEL_WIDTH, 20, label_bg);
        xt60_display_write(9, top + 11, label_text, ST7789_FONT_16, XT60_UI_TEXT_COLOR);
        if (cache != RT_NULL)
        {
            cache->label_bg = label_bg;
            rt_snprintf(cache->label_text, sizeof(cache->label_text), "%s", label_text);
        }
    }

    if ((cache == RT_NULL) ||
        (!cache->valid) ||
        (cache->value_font != (uint8_t)value_font) ||
        (cache->value_color != value_color) ||
        (strcmp(cache->value_text, value_text) != 0))
    {
        xt60_display_fill_rect(XT60_VALUE_LEFT, top + 5, XT60_VALUE_WIDTH, 28, XT60_UI_BG_COLOR);
        xt60_display_write(XT60_VALUE_LEFT + 2U, top + ((value_font == ST7789_FONT_24) ? 7U : 11U),
                           value_text, value_font, value_color);
        if (cache != RT_NULL)
        {
            cache->value_font = (uint8_t)value_font;
            cache->value_color = value_color;
            rt_snprintf(cache->value_text, sizeof(cache->value_text), "%s", value_text);
        }
    }

    if ((cache == RT_NULL) ||
        (!cache->valid) ||
        (cache->extra_label_bg != extra_label_bg) ||
        (strcmp(cache->extra_label, extra_label) != 0))
    {
        xt60_display_fill_rect(XT60_EXTRA_LEFT, top + 2, XT60_LCD_WIDTH - XT60_EXTRA_LEFT, 34, XT60_UI_BG_COLOR);
        xt60_display_fill_round_rect(XT60_EXTRA_LABEL_LEFT, top + 9, XT60_EXTRA_LABEL_WIDTH, 20, extra_label_bg);
        xt60_display_write(XT60_EXTRA_LABEL_LEFT + 2U, top + 11, extra_label, ST7789_FONT_16, XT60_UI_TEXT_COLOR);
        if (cache != RT_NULL)
        {
            cache->extra_label_bg = extra_label_bg;
            rt_snprintf(cache->extra_label, sizeof(cache->extra_label), "%s", extra_label);
        }
    }

    if ((cache == RT_NULL) ||
        (!cache->valid) ||
        (cache->extra_value_color != extra_value_color) ||
        (strcmp(cache->extra_value, extra_value) != 0))
    {
        xt60_display_fill_rect(XT60_EXTRA_VALUE_LEFT - 2U, top + 5,
                               XT60_LCD_WIDTH - XT60_EXTRA_VALUE_LEFT, 24, XT60_UI_BG_COLOR);
        xt60_display_write(XT60_EXTRA_VALUE_LEFT, top + 9, extra_value, ST7789_FONT_24, extra_value_color);
        if (cache != RT_NULL)
        {
            cache->extra_value_color = extra_value_color;
            rt_snprintf(cache->extra_value, sizeof(cache->extra_value), "%s", extra_value);
        }
    }

    if ((cache == RT_NULL) ||
        (!cache->valid) ||
        (cache->warning_marked != (uint8_t)warning_marked))
    {
        xt60_display_fill_rect(XT60_WARN_MARK_LEFT, top + 6, 14, 26, XT60_UI_BG_COLOR);
        if (warning_marked)
        {
            xt60_display_write(XT60_WARN_MARK_LEFT, top + 7, "!", ST7789_FONT_24, XT60_UI_FLASH_YELLOW);
        }
        if (cache != RT_NULL)
        {
            cache->warning_marked = (uint8_t)warning_marked;
        }
    }

    if (cache != RT_NULL)
    {
        cache->valid = RT_TRUE;
    }
}

static void xt60_display_draw_ui(const xt60_display_view_t *view)
{
    char voltage_text[16];
    char current_text[16];
    char power_text[16];
    char aux1_label[8];
    char aux1_text[16];
    char aux2_label[8];
    char aux2_text[16];
    char aux3_label[8];
    char aux3_text[16];
    char cmd_text[XT60_CMD_VISIBLE_CHARS + 2];
    rt_size_t cmd_len;
    const char *cmd_src;
    uint16_t status_color;
    uint16_t cmd_bg_color;
    uint16_t cmd_text_color;
    uint16_t aux3_bg;
    uint16_t aux1_bg;
    uint16_t aux1_value_color;
    uint16_t aux3_value_color;
    uint32_t minutes;
    uint32_t seconds;

    xt60_display_format4(voltage_text, sizeof(voltage_text), view->voltage_v);
    if (view->uv_enable)
    {
        xt60_display_format4(&voltage_text[5], sizeof(voltage_text) - 5U, view->uv_threshold_v);
    }
    else
    {
        xt60_display_format_disabled(&voltage_text[5], sizeof(voltage_text) - 5U);
    }
    voltage_text[4] = '|';

    if (view->oc_enable)
    {
        xt60_display_format4(current_text, sizeof(current_text), view->oc_threshold_a);
    }
    else
    {
        xt60_display_format_disabled(current_text, sizeof(current_text));
    }
    xt60_display_format4(&current_text[5], sizeof(current_text) - 5U, view->current_a);
    current_text[4] = '|';

    if (view->op_enable)
    {
        xt60_display_format4(power_text, sizeof(power_text), view->op_threshold_w);
    }
    else
    {
        xt60_display_format_disabled(power_text, sizeof(power_text));
    }
    xt60_display_format4(&power_text[5], sizeof(power_text) - 5U, view->power_w);
    power_text[4] = '|';

    if (view->record_enable)
    {
        rt_snprintf(aux1_label, sizeof(aux1_label), "minV");
        if (view->min_voltage_v > 100.0f)
        {
            rt_snprintf(aux1_text, sizeof(aux1_text), "--.-");
        }
        else
        {
            xt60_display_format4(aux1_text, sizeof(aux1_text), view->min_voltage_v);
        }
        aux1_bg = XT60_UI_AUX_U_BG;
        aux1_value_color = XT60_UI_VALUE_U_COLOR;
        rt_snprintf(aux2_label, sizeof(aux2_label), "maxA");
        xt60_display_format4(aux2_text, sizeof(aux2_text), view->max_current_a);
        rt_snprintf(aux3_label, sizeof(aux3_label), "maxW");
        xt60_display_format4(aux3_text, sizeof(aux3_text), view->max_power_w);
        aux3_bg = XT60_UI_AUX_P_BG;
        aux3_value_color = XT60_UI_VALUE_P_COLOR;
    }
    else
    {
        rt_snprintf(aux1_label, sizeof(aux1_label), "mAh");
        rt_snprintf(aux1_text, sizeof(aux1_text), "%lu", (unsigned long)view->consumption_mah);
        aux1_bg = XT60_UI_AUX_BG;
        aux1_value_color = XT60_UI_VALUE_U_COLOR;

        minutes = view->runtime_ms / 60000U;
        seconds = (view->runtime_ms / 1000U) % 60U;
        rt_snprintf(aux2_label, sizeof(aux2_label), "tim");
        rt_snprintf(aux2_text, sizeof(aux2_text), "%02lu:%02lu",
                    (unsigned long)minutes,
                    (unsigned long)seconds);

        if (view->error != XT60_DISPLAY_ERROR_NONE)
        {
            rt_snprintf(aux3_label, sizeof(aux3_label), "%s", xt60_display_error_text(view->error));
            aux3_text[0] = '\0';
            aux3_bg = XT60_UI_ERR_BG;
        }
        else if (view->output_on)
        {
            rt_snprintf(aux3_label, sizeof(aux3_label), "ON");
            aux3_text[0] = '\0';
            aux3_bg = XT60_UI_RUN_BG;
        }
        else
        {
            rt_snprintf(aux3_label, sizeof(aux3_label), "OFF");
            aux3_text[0] = '\0';
            aux3_bg = XT60_UI_OFF_BG;
        }

        aux3_value_color = XT60_UI_MUTED_COLOR;
    }

    if (view->error != XT60_DISPLAY_ERROR_NONE)
    {
        status_color = XT60_UI_FLASH_YELLOW;
    }
    else if (view->output_on)
    {
        status_color = XT60_UI_FLASH_GREEN;
    }
    else
    {
        status_color = XT60_UI_FLASH_RED;
    }

    cmd_bg_color = XT60_UI_BG_COLOR;
    cmd_text_color = XT60_UI_TEXT_COLOR;
    if (view->cmd_style == XT60_DISPLAY_CMD_SUCCESS)
    {
        cmd_bg_color = XT60_UI_FLASH_GREEN;
        cmd_text_color = XT60_UI_BG_COLOR;
        status_color = XT60_UI_BG_COLOR;
    }
    else if (view->cmd_style == XT60_DISPLAY_CMD_ERROR)
    {
        cmd_bg_color = XT60_UI_FLASH_RED;
        status_color = XT60_UI_TEXT_COLOR;
    }
    else if (view->cmd_style == XT60_DISPLAY_CMD_WAIT)
    {
        cmd_bg_color = XT60_UI_FLASH_YELLOW;
        cmd_text_color = XT60_UI_BG_COLOR;
        status_color = XT60_UI_BG_COLOR;
    }

    cmd_len = strlen(view->cmd_text);
    cmd_src = view->cmd_text;
    if (cmd_len > XT60_CMD_VISIBLE_CHARS)
    {
        cmd_src = &view->cmd_text[cmd_len - XT60_CMD_VISIBLE_CHARS];
    }
    rt_snprintf(cmd_text, sizeof(cmd_text), "%s_", cmd_src);

    if (!g_frame_ready)
    {
        xt60_display_draw_static_frame();
        g_frame_ready = RT_TRUE;
    }

    xt60_display_draw_row(0, &g_row_cache[0],
                          XT60_UI_LABEL_U_BG, "U/V",
                          (view->error == XT60_DISPLAY_ERROR_UV),
                          ST7789_FONT_24,
                          XT60_UI_VALUE_U_COLOR, voltage_text,
                          aux1_label, aux1_bg,
                          aux1_text, aux1_value_color);
    xt60_display_draw_row(XT60_ROW_HEIGHT + XT60_ROW_GAP, &g_row_cache[1],
                          XT60_UI_LABEL_I_BG, "I/A",
                          (view->error == XT60_DISPLAY_ERROR_OC),
                          ST7789_FONT_24,
                          XT60_UI_VALUE_I_COLOR, current_text,
                          aux2_label, view->record_enable ? XT60_UI_AUX_I_BG : XT60_UI_AUX_BG,
                          aux2_text, XT60_UI_VALUE_I_COLOR);
    xt60_display_draw_row(XT60_ROW_HEIGHT * 2 + XT60_ROW_GAP * 2, &g_row_cache[2],
                          XT60_UI_LABEL_P_BG, "P/W",
                          (view->error == XT60_DISPLAY_ERROR_OP),
                          ST7789_FONT_24,
                          XT60_UI_VALUE_P_COLOR, power_text,
                          aux3_label, aux3_bg,
                          aux3_text, aux3_value_color);

    if ((!g_cmd_cache.valid) ||
        (g_cmd_cache.bg_color != cmd_bg_color) ||
        (g_cmd_cache.text_color != cmd_text_color) ||
        (g_cmd_cache.status_color != status_color) ||
        (strcmp(g_cmd_cache.text, cmd_text) != 0))
    {
        xt60_display_fill_rect(0, XT60_CMD_TOP, XT60_LCD_WIDTH, XT60_CMD_HEIGHT, XT60_UI_BG_COLOR);
        xt60_display_fill_rect(0, XT60_CMD_BAR_TOP, XT60_LCD_WIDTH, XT60_CMD_BAR_HEIGHT, cmd_bg_color);
        xt60_display_draw_status_dot(10, XT60_CMD_BAR_TOP + 11, status_color);
        xt60_display_write(28, XT60_CMD_BAR_TOP + 5, ">", ST7789_FONT_24, cmd_text_color);
        xt60_display_write(52, XT60_CMD_BAR_TOP + 5, cmd_text, ST7789_FONT_24, cmd_text_color);
        g_cmd_cache.valid = RT_TRUE;
        g_cmd_cache.bg_color = cmd_bg_color;
        g_cmd_cache.text_color = cmd_text_color;
        g_cmd_cache.status_color = status_color;
        rt_snprintf(g_cmd_cache.text, sizeof(g_cmd_cache.text), "%s", cmd_text);
    }
}

static int xt60_display_should_refresh(rt_tick_t now, const xt60_display_view_t *view)
{
    (void)view;
    if (g_force_redraw)
    {
        return 1;
    }

    if ((rt_int32_t)(now - g_next_refresh_tick) >= 0)
    {
        g_next_refresh_tick = now + xt60_display_ms_to_tick(XT60_LCD_REFRESH_MS);
        return 1;
    }

    return 0;
}

static void xt60_display_diag_gpio_init(void)
{
    GPIO_InitTypeDef gpio = {0};
    rt_size_t i;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_GPIOB, ENABLE);

    gpio.GPIO_Mode = GPIO_Mode_Out_PP;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;

    for (i = 0; i < sizeof(g_lcd_diag_pins) / sizeof(g_lcd_diag_pins[0]); i++)
    {
        gpio.GPIO_Pin = g_lcd_diag_pins[i].pin;
        GPIO_Init(g_lcd_diag_pins[i].port, &gpio);
        GPIO_WriteBit(g_lcd_diag_pins[i].port, g_lcd_diag_pins[i].pin, Bit_RESET);
    }
}

int xt60_display_init(void)
{
    DRIVER_ST7789_LINK_INIT(&g_lcd, st7789_handle_t);
    DRIVER_ST7789_LINK_SPI_INIT(&g_lcd, st7789_interface_spi_init);
    DRIVER_ST7789_LINK_SPI_DEINIT(&g_lcd, st7789_interface_spi_deinit);
    DRIVER_ST7789_LINK_SPI_WRITE_COMMAND(&g_lcd, st7789_interface_spi_write_cmd);
    DRIVER_ST7789_LINK_COMMAND_DATA_GPIO_INIT(&g_lcd, st7789_interface_cmd_data_gpio_init);
    DRIVER_ST7789_LINK_COMMAND_DATA_GPIO_DEINIT(&g_lcd, st7789_interface_cmd_data_gpio_deinit);
    DRIVER_ST7789_LINK_COMMAND_DATA_GPIO_WRITE(&g_lcd, st7789_interface_cmd_data_gpio_write);
    DRIVER_ST7789_LINK_RESET_GPIO_INIT(&g_lcd, st7789_interface_reset_gpio_init);
    DRIVER_ST7789_LINK_RESET_GPIO_DEINIT(&g_lcd, st7789_interface_reset_gpio_deinit);
    DRIVER_ST7789_LINK_RESET_GPIO_WRITE(&g_lcd, st7789_interface_reset_gpio_write);
    DRIVER_ST7789_LINK_DELAY_MS(&g_lcd, st7789_interface_delay_ms);
    DRIVER_ST7789_LINK_DEBUG_PRINT(&g_lcd, st7789_interface_debug_print);

    if (st7789_init(&g_lcd) != 0)
    {
        return -1;
    }
    if (st7789_set_column(&g_lcd, XT60_LCD_WIDTH) != 0)
    {
        return -1;
    }
    if (st7789_set_row(&g_lcd, XT60_LCD_HEIGHT) != 0)
    {
        return -1;
    }

    g_lcd.x_offset = XT60_LCD_X_OFFSET;
    g_lcd.y_offset = XT60_LCD_Y_OFFSET;

    if (st7789_sleep_out(&g_lcd) != 0)
    {
        return -1;
    }
    if (st7789_idle_mode_off(&g_lcd) != 0)
    {
        return -1;
    }
    if (st7789_normal_display_mode_on(&g_lcd) != 0)
    {
        return -1;
    }
    if (st7789_display_inversion_on(&g_lcd) != 0)
    {
        return -1;
    }
    if (st7789_set_frame_rate(&g_lcd,
                              XT60_LCD_PANEL_INVERSION,
                              XT60_LCD_PANEL_FRAME_RATE) != 0)
    {
        return -1;
    }
    if (st7789_set_gamma(&g_lcd, ST7789_GAMMA_CURVE_1) != 0)
    {
        return -1;
    }
    if (xt60_display_apply_access(g_lcd_access) != 0)
    {
        return -1;
    }
    if (st7789_set_interface_pixel_format(&g_lcd,
                                          ST7789_RGB_INTERFACE_COLOR_FORMAT_262K,
                                          ST7789_CONTROL_INTERFACE_COLOR_FORMAT_16_BIT) != 0)
    {
        return -1;
    }
    if (st7789_display_on(&g_lcd) != 0)
    {
        return -1;
    }

    g_lcd_ready = RT_TRUE;
    g_force_redraw = RT_TRUE;
    g_flash_visible = RT_FALSE;
    g_frame_ready = RT_FALSE;
    g_flash_kind = XT60_DISPLAY_FLASH_NONE;
    xt60_display_invalidate_cache();
    g_next_refresh_tick = rt_tick_get();

    return 0;
}

int xt60_display_set_rotated(uint8_t rotated)
{
    uint8_t access;

    access = rotated ? XT60_LCD_ACCESS_180 : XT60_LCD_ACCESS_0;
    if (!g_lcd_ready)
    {
        g_lcd_access = access;
        return 0;
    }

    return xt60_display_apply_access(access);
}

uint8_t xt60_display_is_rotated(void)
{
    return (g_lcd_access == XT60_LCD_ACCESS_180) ? 1U : 0U;
}

int xt60_display_rotate_next(void)
{
    return xt60_display_set_rotated(xt60_display_is_rotated() ? 0U : 1U);
}

void xt60_display_request_flash(xt60_display_flash_t flash, uint32_t duration_ms)
{
    if (!g_lcd_ready)
    {
        return;
    }

    if (flash == XT60_DISPLAY_FLASH_NONE)
    {
        g_flash_kind = XT60_DISPLAY_FLASH_NONE;
        g_flash_visible = RT_FALSE;
        g_force_redraw = RT_TRUE;
        g_frame_ready = RT_FALSE;
        xt60_display_invalidate_cache();
        return;
    }

    g_flash_kind = flash;
    g_flash_deadline_tick = rt_tick_get() + xt60_display_ms_to_tick(duration_ms);
    g_flash_visible = RT_FALSE;
}

void xt60_display_render(const xt60_display_view_t *view)
{
    rt_tick_t now;

    if ((!g_lcd_ready) || (view == RT_NULL))
    {
        return;
    }

    now = rt_tick_get();

    if ((g_flash_kind != XT60_DISPLAY_FLASH_NONE) &&
        ((rt_int32_t)(now - g_flash_deadline_tick) < 0))
    {
        if (!g_flash_visible)
        {
            xt60_display_fill_rect(0, 0, XT60_LCD_WIDTH, XT60_LCD_HEIGHT,
                                   xt60_display_flash_color(g_flash_kind));
            g_flash_visible = RT_TRUE;
        }

        return;
    }

    if (g_flash_kind != XT60_DISPLAY_FLASH_NONE)
    {
        g_flash_kind = XT60_DISPLAY_FLASH_NONE;
        g_flash_visible = RT_FALSE;
        g_force_redraw = RT_TRUE;
        g_frame_ready = RT_FALSE;
        xt60_display_invalidate_cache();
    }

    if (!xt60_display_should_refresh(now, view))
    {
        return;
    }

    xt60_display_draw_ui(view);
    g_force_redraw = RT_FALSE;
}

void xt60_display_run_pin_diag(void)
{
    rt_size_t index = 0;

    xt60_display_diag_gpio_init();

    rt_kprintf("\r\nXT60 LCD pin diagnostic boot\r\n");
    rt_kprintf("pattern: each pin outputs 14ms low, 6ms high in sequence\r\n");
    rt_kprintf("pins: PA4(RST), PA5(SCL), PA6(RS), PA7(SDA), PB1(CS)\r\n");

    while (1)
    {
        const xt60_diag_pin_t *pin = &g_lcd_diag_pins[index];

        GPIO_WriteBit(pin->port, pin->pin, Bit_RESET);
        rt_thread_mdelay(14);

        GPIO_WriteBit(pin->port, pin->pin, Bit_SET);
        rt_thread_mdelay(6);

        GPIO_WriteBit(pin->port, pin->pin, Bit_RESET);

        index++;
        if (index >= (sizeof(g_lcd_diag_pins) / sizeof(g_lcd_diag_pins[0])))
        {
            index = 0;
        }
    }
}

#include "app/xt60_app.h"

#include "ADC/xt60_adc.h"
#include "ch32v20x.h"
#include "config.h"
#include "USB/xt60_usb_keyboard.h"
#include "display/xt60_display.h"
#include "flash/xt60_flash.h"
#include "protocol/xt60_protocol.h"
#include "shell/xt60_shell.h"

#include <rtthread.h>
#include <rthw.h>

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#define XT60_OUT_EN_PIN              GPIO_Pin_3  /* PA3 GPO */

#define XT60_INPUT_POLL_MS           5
#define XT60_SAMPLE_PERIOD_MS        10
#define XT60_DISPLAY_PERIOD_MS       40

#define XT60_CMD_FEEDBACK_MS         1600U
#define XT60_PROTECT_MIN_DELAY_MS    20U

#if XT60_ENABLE_LOG
#define XT60_LOG(...)                rt_kprintf(__VA_ARGS__)
#else
#define XT60_LOG(...)                ((void)0)
#endif

typedef enum
{
    XT60_ERR_NONE = 0,
    XT60_ERR_UV,
    XT60_ERR_OC,
    XT60_ERR_OP,
} xt60_error_t;

typedef struct
{
    rt_bool_t uv_enable;
    float uv_threshold;
    rt_uint16_t uv_detect_ms;

    rt_bool_t oc_enable;
    float oc_threshold;
    rt_uint16_t oc_detect_ms;

    rt_bool_t op_enable;
    float op_threshold;
    rt_uint16_t op_detect_ms;

    rt_bool_t record_enable;

    char bind_up[16];
    char bind_down[16];
    char bind_tog[16];
} xt60_config_t;

typedef struct
{
    float voltage_v;
    float current_a;
    float power_w;

    float min_voltage_v;
    float max_current_a;
    float max_power_w;

    float consumption_mah;
    rt_uint32_t runtime_ms;

    rt_bool_t output_on;
    xt60_error_t error;

    rt_uint16_t uv_bad_ms;
    rt_uint16_t oc_bad_ms;
    rt_uint16_t op_bad_ms;
} xt60_state_t;

static xt60_config_t g_cfg;
static xt60_state_t g_state;
static struct rt_mutex *g_lock = RT_NULL;
static xt60_display_cmd_style_t g_cmd_feedback_style = XT60_DISPLAY_CMD_NORMAL;
static char g_cmd_feedback_text[XT60_PROTOCOL_LINE_MAX];
static rt_tick_t g_cmd_feedback_deadline = 0;
static rt_tick_t g_last_sample_tick = 0;

static void display_request_flash(xt60_display_flash_t flash);
static void display_render_snapshot(void);
static void process_input_events(void);
static int config_load_persist_locked(void);
static int config_save_persist_locked(void);
static int xt60_handle_mouse_event_locked(const xt60_input_event_t *event);
static int xt60_input_event_to_token(const xt60_input_event_t *event, char *buf, rt_size_t size);

static unsigned char ascii_tolower(unsigned char c)
{
    if ((c >= 'A') && (c <= 'Z'))
    {
        return (unsigned char)(c - 'A' + 'a');
    }

    return c;
}

static int str_ieq(const char *a, const char *b)
{
    unsigned char ca;
    unsigned char cb;

    if ((a == RT_NULL) || (b == RT_NULL))
    {
        return 0;
    }

    while (*a && *b)
    {
        ca = ascii_tolower((unsigned char)*a);
        cb = ascii_tolower((unsigned char)*b);
        if (ca != cb)
        {
            return 0;
        }
        a++;
        b++;
    }

    return (*a == '\0') && (*b == '\0');
}

static rt_uint16_t xt60_protection_required_ms(float value, float threshold, rt_uint16_t base_detect_ms)
{
    float scaled_ms;

    if ((threshold <= 0.0f) || (base_detect_ms == 0U))
    {
        return 0U;
    }

    if (value <= threshold)
    {
        return base_detect_ms;
    }

    scaled_ms = ((float)base_detect_ms * threshold) / value;
    if (scaled_ms < (float)XT60_PROTECT_MIN_DELAY_MS)
    {
        scaled_ms = (float)XT60_PROTECT_MIN_DELAY_MS;
    }
    if (scaled_ms > (float)base_detect_ms)
    {
        scaled_ms = (float)base_detect_ms;
    }

    return (rt_uint16_t)(scaled_ms + 0.5f);
}

static int config_load_persist_locked(void)
{
    xt60_flash_config_t persist;

    if (xt60_flash_load_config(&persist) != 0)
    {
        return -1;
    }

    g_cfg.uv_enable = persist.uv_enable;
    g_cfg.oc_enable = persist.oc_enable;
    g_cfg.op_enable = persist.op_enable;
    g_cfg.record_enable = persist.record_enable;
    g_cfg.uv_threshold = persist.uv_threshold;
    g_cfg.oc_threshold = persist.oc_threshold;
    g_cfg.op_threshold = persist.op_threshold;
    g_cfg.uv_detect_ms = persist.uv_detect_ms;
    g_cfg.oc_detect_ms = persist.oc_detect_ms;
    g_cfg.op_detect_ms = persist.op_detect_ms;
    (void)xt60_display_set_rotated(persist.display_rotated ? 1U : 0U);

    return 0;
}

static int config_save_persist_locked(void)
{
    xt60_flash_config_t persist;

    memset(&persist, 0, sizeof(persist));
    persist.uv_enable = g_cfg.uv_enable;
    persist.oc_enable = g_cfg.oc_enable;
    persist.op_enable = g_cfg.op_enable;
    persist.record_enable = g_cfg.record_enable;
    persist.display_rotated = xt60_display_is_rotated() ? RT_TRUE : RT_FALSE;
    persist.uv_threshold = g_cfg.uv_threshold;
    persist.oc_threshold = g_cfg.oc_threshold;
    persist.op_threshold = g_cfg.op_threshold;
    persist.uv_detect_ms = g_cfg.uv_detect_ms;
    persist.oc_detect_ms = g_cfg.oc_detect_ms;
    persist.op_detect_ms = g_cfg.op_detect_ms;

    return xt60_flash_save_config(&persist);
}

static const char *error_to_str(xt60_error_t err)
{
    if (err == XT60_ERR_UV)
    {
        return "UV";
    }
    if (err == XT60_ERR_OC)
    {
        return "OC";
    }
    if (err == XT60_ERR_OP)
    {
        return "OP";
    }

    return "NONE";
}

static void record_clear_locked(void)
{
    g_state.min_voltage_v = 999.0f;
    g_state.max_current_a = 0.0f;
    g_state.max_power_w = 0.0f;
}

static void config_load_defaults_locked(void)
{
    g_cfg.uv_enable = XT60_DEFAULT_UV_ENABLE;
    g_cfg.uv_threshold = XT60_DEFAULT_UV_THRESHOLD;
    g_cfg.uv_detect_ms = XT60_DEFAULT_UV_DT_MS;

    g_cfg.oc_enable = XT60_DEFAULT_OC_ENABLE;
    g_cfg.oc_threshold = XT60_DEFAULT_OC_THRESHOLD;
    g_cfg.oc_detect_ms = XT60_DEFAULT_OC_DT_MS;

    g_cfg.op_enable = XT60_DEFAULT_OP_ENABLE;
    g_cfg.op_threshold = XT60_DEFAULT_OP_THRESHOLD;
    g_cfg.op_detect_ms = XT60_DEFAULT_OP_DT_MS;

    g_cfg.record_enable = XT60_DEFAULT_RECORD_ENABLE;
    (void)xt60_display_set_rotated(XT60_DEFAULT_DISPLAY_ROTATED);

    rt_snprintf(g_cfg.bind_up, sizeof(g_cfg.bind_up), "%s", XT60_DEFAULT_BIND_UP);
    rt_snprintf(g_cfg.bind_down, sizeof(g_cfg.bind_down), "%s", XT60_DEFAULT_BIND_DOWN);
    rt_snprintf(g_cfg.bind_tog, sizeof(g_cfg.bind_tog), "%s", XT60_DEFAULT_BIND_TOG);
}

static void state_init_locked(void)
{
    memset(&g_state, 0, sizeof(g_state));
    record_clear_locked();
    g_state.output_on = RT_FALSE;
    g_state.error = XT60_ERR_NONE;
}

static void output_write_locked(rt_bool_t on)
{
    GPIO_WriteBit(GPIOA, XT60_OUT_EN_PIN, on ? Bit_SET : Bit_RESET);
    g_state.output_on = on ? RT_TRUE : RT_FALSE;
}

static void trigger_protection_locked(xt60_error_t err, float value)
{
    if ((err == XT60_ERR_NONE) || (g_state.error != XT60_ERR_NONE))
    {
        return;
    }

    g_state.error = err;
    output_write_locked(RT_FALSE);
    display_request_flash(XT60_DISPLAY_FLASH_YELLOW);
#if XT60_ENABLE_LOG
    {
        int scaled = (int)(value * 100.0f);
        XT60_LOG("[PROTECT] %s trip, value=%d.%02d, output OFF\r\n",
                 error_to_str(err),
                 scaled / 100,
                 abs(scaled % 100));
    }
#else
    (void)value;
#endif
}

static void hardware_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA, ENABLE);

    gpio.GPIO_Pin = XT60_OUT_EN_PIN;
    gpio.GPIO_Mode = GPIO_Mode_Out_PP;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOA, &gpio);
    GPIO_WriteBit(GPIOA, XT60_OUT_EN_PIN, Bit_RESET);
}

static xt60_display_error_t display_error_from_state(xt60_error_t err)
{
    if (err == XT60_ERR_UV)
    {
        return XT60_DISPLAY_ERROR_UV;
    }
    if (err == XT60_ERR_OC)
    {
        return XT60_DISPLAY_ERROR_OC;
    }
    if (err == XT60_ERR_OP)
    {
        return XT60_DISPLAY_ERROR_OP;
    }

    return XT60_DISPLAY_ERROR_NONE;
}

static void display_request_flash(xt60_display_flash_t flash)
{
    xt60_display_request_flash(flash, 1000U);
}

static rt_tick_t xt60_ms_to_tick(uint32_t ms)
{
    rt_tick_t tick;

    tick = (rt_tick_t)(((uint64_t)ms * RT_TICK_PER_SECOND + 999U) / 1000U);
    if (tick == 0)
    {
        tick = 1U;
    }

    return tick;
}

static uint32_t xt60_tick_to_ms(rt_tick_t tick)
{
    if (tick == 0)
    {
        return 0U;
    }

    return (uint32_t)(((uint64_t)tick * 1000U) / RT_TICK_PER_SECOND);
}

static void cmd_feedback_clear_locked(void)
{
    g_cmd_feedback_style = XT60_DISPLAY_CMD_NORMAL;
    g_cmd_feedback_text[0] = '\0';
    g_cmd_feedback_deadline = 0;
}

static void cmd_feedback_show_locked(const char *text, xt60_display_cmd_style_t style, rt_tick_t deadline)
{
    if (text == RT_NULL)
    {
        cmd_feedback_clear_locked();
        return;
    }

    rt_snprintf(g_cmd_feedback_text, sizeof(g_cmd_feedback_text), "%s", text);
    g_cmd_feedback_style = style;
    g_cmd_feedback_deadline = deadline;
}

static void cmd_feedback_show_timed_locked(const char *text, xt60_display_cmd_style_t style)
{
    cmd_feedback_show_locked(text, style, rt_tick_get() + xt60_ms_to_tick(XT60_CMD_FEEDBACK_MS));
}

static int xt60_input_event_to_token(const xt60_input_event_t *event, char *buf, rt_size_t size)
{
    if ((event == RT_NULL) || (buf == RT_NULL) || (size == 0U))
    {
        return 0;
    }

    if (event->source == XT60_INPUT_SOURCE_KEYBOARD)
    {
        return xt60_protocol_keycode_to_token(event->keycode, event->modifiers, buf, size);
    }

    if ((event->source == XT60_INPUT_SOURCE_MOUSE) && (event->type == XT60_INPUT_MOUSE_BUTTON_PRESS))
    {
        if (event->keycode == 0x01U)
        {
            rt_snprintf(buf, size, "%s", "leftButton");
            return 1;
        }
        if (event->keycode == 0x02U)
        {
            rt_snprintf(buf, size, "%s", "rightButton");
            return 1;
        }
        if (event->keycode == 0x04U)
        {
            rt_snprintf(buf, size, "%s", "middleButton");
            return 1;
        }

        return 0;
    }

    if ((event->source == XT60_INPUT_SOURCE_MOUSE) && (event->type == XT60_INPUT_MOUSE_WHEEL))
    {
        if (event->value > 0)
        {
            rt_snprintf(buf, size, "%s", "wheelUp");
            return 1;
        }
        if (event->value < 0)
        {
            rt_snprintf(buf, size, "%s", "wheelDown");
            return 1;
        }
    }

    return 0;
}

static void display_render_snapshot(void)
{
    xt60_display_view_t view;
    rt_tick_t now;

    memset(&view, 0, sizeof(view));
    xt60_protocol_get_line(view.cmd_text, sizeof(view.cmd_text));

    rt_mutex_take(g_lock, RT_WAITING_FOREVER);
    now = rt_tick_get();
    if ((g_cmd_feedback_deadline != 0) && ((rt_int32_t)(now - g_cmd_feedback_deadline) >= 0))
    {
        cmd_feedback_clear_locked();
    }

    view.voltage_v = g_state.voltage_v;
    view.current_a = g_state.current_a;
    view.power_w = g_state.power_w;
    view.uv_threshold_v = g_cfg.uv_threshold;
    view.oc_threshold_a = g_cfg.oc_threshold;
    view.op_threshold_w = g_cfg.op_threshold;
    view.min_voltage_v = g_state.min_voltage_v;
    view.max_current_a = g_state.max_current_a;
    view.max_power_w = g_state.max_power_w;
    view.consumption_mah = (uint32_t)(g_state.consumption_mah + 0.5f);
    view.runtime_ms = g_state.runtime_ms;
    view.uv_enable = g_cfg.uv_enable ? 1U : 0U;
    view.oc_enable = g_cfg.oc_enable ? 1U : 0U;
    view.op_enable = g_cfg.op_enable ? 1U : 0U;
    view.record_enable = g_cfg.record_enable ? 1U : 0U;
    view.output_on = g_state.output_on ? 1U : 0U;
    view.error = display_error_from_state(g_state.error);
    if (view.cmd_text[0] == '\0')
    {
        view.cmd_style = g_cmd_feedback_style;
        rt_snprintf(view.cmd_text, sizeof(view.cmd_text), "%s", g_cmd_feedback_text);
    }
    rt_mutex_release(g_lock);

    xt60_display_render(&view);
}

static int xt60_handle_input_locked(const char *token)
{
    if (token == RT_NULL)
    {
        return 0;
    }

    if (str_ieq(token, "leftButton"))
    {
        if (!g_state.output_on)
        {
            output_write_locked(RT_TRUE);
            g_state.error = XT60_ERR_NONE;
            record_clear_locked();
            display_request_flash(XT60_DISPLAY_FLASH_GREEN);
            XT60_LOG("[EVENT] output ON (green flash 1s)\r\n");
        }
        return 1;
    }

    if (str_ieq(token, "rightButton"))
    {
        if (g_state.output_on)
        {
            output_write_locked(RT_FALSE);
            display_request_flash(XT60_DISPLAY_FLASH_RED);
            XT60_LOG("[EVENT] output OFF (red flash 1s)\r\n");
        }
        return 1;
    }

    if (str_ieq(token, "middleButton"))
    {
        if (g_state.output_on)
        {
            output_write_locked(RT_FALSE);
            display_request_flash(XT60_DISPLAY_FLASH_RED);
            XT60_LOG("[EVENT] output OFF (red flash 1s)\r\n");
        }
        else
        {
            output_write_locked(RT_TRUE);
            g_state.error = XT60_ERR_NONE;
            record_clear_locked();
            display_request_flash(XT60_DISPLAY_FLASH_GREEN);
            XT60_LOG("[EVENT] output ON (green flash 1s)\r\n");
        }
        return 1;
    }

    if (str_ieq(token, g_cfg.bind_up) || str_ieq(token, "PageUP"))
    {
        if (!g_state.output_on)
        {
            output_write_locked(RT_TRUE);
            g_state.error = XT60_ERR_NONE;
            record_clear_locked();
            display_request_flash(XT60_DISPLAY_FLASH_GREEN);
            XT60_LOG("[EVENT] output ON (green flash 1s)\r\n");
        }
        return 1;
    }

    if (str_ieq(token, g_cfg.bind_down) || str_ieq(token, "PageDOWN"))
    {
        if (g_state.output_on)
        {
            output_write_locked(RT_FALSE);
            display_request_flash(XT60_DISPLAY_FLASH_RED);
            XT60_LOG("[EVENT] output OFF (red flash 1s)\r\n");
        }
        return 1;
    }

    if (str_ieq(token, g_cfg.bind_tog))
    {
        if (g_state.output_on)
        {
            output_write_locked(RT_FALSE);
            display_request_flash(XT60_DISPLAY_FLASH_RED);
            XT60_LOG("[EVENT] output OFF (red flash 1s)\r\n");
        }
        else
        {
            output_write_locked(RT_TRUE);
            g_state.error = XT60_ERR_NONE;
            record_clear_locked();
            display_request_flash(XT60_DISPLAY_FLASH_GREEN);
            XT60_LOG("[EVENT] output ON (green flash 1s)\r\n");
        }
        return 1;
    }

    return 0;
}

static int xt60_handle_mouse_event_locked(const xt60_input_event_t *event)
{
    if ((event == RT_NULL) || (event->source != XT60_INPUT_SOURCE_MOUSE))
    {
        return 0;
    }

    if (event->type != XT60_INPUT_MOUSE_BUTTON_PRESS)
    {
        return 0;
    }

    if (event->keycode == 0x01U)
    {
        if (!g_state.output_on)
        {
            output_write_locked(RT_TRUE);
            g_state.error = XT60_ERR_NONE;
            record_clear_locked();
            display_request_flash(XT60_DISPLAY_FLASH_GREEN);
            XT60_LOG("[EVENT] mouse left -> output ON (green flash 1s)\r\n");
        }
        return 1;
    }

    if (event->keycode == 0x02U)
    {
        if (g_state.output_on)
        {
            output_write_locked(RT_FALSE);
            display_request_flash(XT60_DISPLAY_FLASH_RED);
            XT60_LOG("[EVENT] mouse right -> output OFF (red flash 1s)\r\n");
        }
        return 1;
    }

    if (event->keycode == 0x04U)
    {
        if (g_state.output_on)
        {
            output_write_locked(RT_FALSE);
            display_request_flash(XT60_DISPLAY_FLASH_RED);
            XT60_LOG("[EVENT] mouse middle -> output OFF (red flash 1s)\r\n");
        }
        else
        {
            output_write_locked(RT_TRUE);
            g_state.error = XT60_ERR_NONE;
            record_clear_locked();
            display_request_flash(XT60_DISPLAY_FLASH_GREEN);
            XT60_LOG("[EVENT] mouse middle -> output ON (green flash 1s)\r\n");
        }
        return 1;
    }

    return 0;
}

void xt60_submit_input_token(const char *token)
{
    if ((token == RT_NULL) || (g_lock == RT_NULL))
    {
        return;
    }

    rt_mutex_take(g_lock, RT_WAITING_FOREVER);
    (void)xt60_handle_input_locked(token);
    rt_mutex_release(g_lock);
}

static void process_input_events(void)
{
    xt60_input_event_t event;
    xt60_protocol_action_t action;
    int bind_rc = 0;
    rt_bool_t not_found;

    while (xt60_usb_keyboard_recv_event(&event, 0) == RT_EOK)
    {
        if (event.source == XT60_INPUT_SOURCE_MOUSE)
        {
            rt_mutex_take(g_lock, RT_WAITING_FOREVER);
            bind_rc = xt60_handle_mouse_event_locked(&event);
            rt_mutex_release(g_lock);
            (void)bind_rc;
            continue;
        }

        switch (event.type)
        {
        case XT60_INPUT_KEY_PRESS:
        case XT60_INPUT_MOUSE_BUTTON_PRESS:
        case XT60_INPUT_MOUSE_WHEEL:
            if (xt60_input_event_to_token(&event, action.text, sizeof(action.text)) != 0)
            {
                if ((str_ieq(action.text, "ArrowLeft") ||
                     str_ieq(action.text, "ArrowRight") ||
                     str_ieq(action.text, "PageUP") ||
                     str_ieq(action.text, "PageDOWN")) &&
                    xt60_protocol_has_line())
                {
                    break;
                }

                rt_mutex_take(g_lock, RT_WAITING_FOREVER);
                bind_rc = xt60_handle_input_locked(action.text);
                rt_mutex_release(g_lock);
                if (bind_rc != 0)
                {
                    break;
                }
            }

            xt60_protocol_submit_keycode(event.keycode, event.modifiers, &action);
            if (action.line_changed && (action.type != XT60_PROTOCOL_ACTION_EXEC_COMMAND))
            {
                rt_mutex_take(g_lock, RT_WAITING_FOREVER);
                cmd_feedback_clear_locked();
                rt_mutex_release(g_lock);
            }

            if (action.type == XT60_PROTOCOL_ACTION_TRIGGER_TOKEN)
            {
                xt60_submit_input_token(action.text);
            }
            else if (action.type == XT60_PROTOCOL_ACTION_EXEC_COMMAND)
            {
                int cmd_rc;

                rt_mutex_take(g_lock, RT_WAITING_FOREVER);
                cmd_feedback_clear_locked();
                rt_mutex_release(g_lock);

                not_found = RT_FALSE;
                cmd_rc = xt60_shell_execute_command_line(action.text, &not_found);
                if (not_found)
                {
                    rt_mutex_take(g_lock, RT_WAITING_FOREVER);
                    cmd_feedback_show_timed_locked("Command not found", XT60_DISPLAY_CMD_ERROR);
                    rt_mutex_release(g_lock);
                }
                else if (cmd_rc == 0)
                {
                    rt_mutex_take(g_lock, RT_WAITING_FOREVER);
                    cmd_feedback_show_timed_locked("OK", XT60_DISPLAY_CMD_SUCCESS);
                    rt_mutex_release(g_lock);
                }
            }
            break;

        case XT60_INPUT_USB_CONNECT:
            XT60_LOG("usb: %s ready\r\n",
                     (event.source == XT60_INPUT_SOURCE_MOUSE) ? "mouse" : "keyboard");
            break;

        case XT60_INPUT_USB_DISCONNECT:
            if (event.source == XT60_INPUT_SOURCE_KEYBOARD)
            {
                xt60_protocol_on_usb_disconnect();
            }
            XT60_LOG("usb: %s removed\r\n",
                     (event.source == XT60_INPUT_SOURCE_MOUSE) ? "mouse" : "keyboard");
            break;

        case XT60_INPUT_KEY_RELEASE:
        case XT60_INPUT_MOUSE_BUTTON_RELEASE:
        default:
            break;
        }
    }
}

static void sample_and_update(void)
{
    xt60_adc_sample_t sample = {0};
    rt_tick_t now_tick;
    uint32_t elapsed_ms;

    xt60_adc_read(&sample);
    now_tick = rt_tick_get();

    if (g_last_sample_tick == 0)
    {
        elapsed_ms = XT60_SAMPLE_PERIOD_MS;
    }
    else
    {
        elapsed_ms = xt60_tick_to_ms(now_tick - g_last_sample_tick);
        if (elapsed_ms == 0U)
        {
            elapsed_ms = 1U;
        }
    }
    g_last_sample_tick = now_tick;

    rt_mutex_take(g_lock, RT_WAITING_FOREVER);

    g_state.voltage_v = sample.voltage_v;

    if (g_state.output_on)
    {
        g_state.current_a = sample.current_a;
        g_state.power_w = sample.power_w;
        g_state.runtime_ms += elapsed_ms;
        g_state.consumption_mah += (sample.current_a * (float)elapsed_ms) / 3600.0f;

        if (g_cfg.record_enable)
        {
            if (sample.voltage_v < g_state.min_voltage_v)
            {
                g_state.min_voltage_v = sample.voltage_v;
            }
            if (sample.current_a > g_state.max_current_a)
            {
                g_state.max_current_a = sample.current_a;
            }
            if (sample.power_w > g_state.max_power_w)
            {
                g_state.max_power_w = sample.power_w;
            }
        }

        if ((g_cfg.uv_enable) && (sample.voltage_v < g_cfg.uv_threshold))
        {
            g_state.uv_bad_ms += (rt_uint16_t)elapsed_ms;
            if (g_state.uv_bad_ms >= g_cfg.uv_detect_ms)
            {
                trigger_protection_locked(XT60_ERR_UV, sample.voltage_v);
                XT60_LOG("[UI] yellow flash 1s\r\n");
            }
        }
        else
        {
            g_state.uv_bad_ms = 0;
        }

        if ((g_cfg.oc_enable) && (sample.current_a > g_cfg.oc_threshold))
        {
            rt_uint16_t required_ms = xt60_protection_required_ms(sample.current_a,
                                                                  g_cfg.oc_threshold,
                                                                  g_cfg.oc_detect_ms);
            g_state.oc_bad_ms += (rt_uint16_t)elapsed_ms;
            if (g_state.oc_bad_ms >= required_ms)
            {
                trigger_protection_locked(XT60_ERR_OC, sample.current_a);
                XT60_LOG("[UI] yellow flash 1s\r\n");
            }
        }
        else
        {
            g_state.oc_bad_ms = 0;
        }

        if ((g_cfg.op_enable) && (sample.power_w > g_cfg.op_threshold))
        {
            rt_uint16_t required_ms = xt60_protection_required_ms(sample.power_w,
                                                                  g_cfg.op_threshold,
                                                                  g_cfg.op_detect_ms);
            g_state.op_bad_ms += (rt_uint16_t)elapsed_ms;
            if (g_state.op_bad_ms >= required_ms)
            {
                trigger_protection_locked(XT60_ERR_OP, sample.power_w);
                XT60_LOG("[UI] yellow flash 1s\r\n");
            }
        }
        else
        {
            g_state.op_bad_ms = 0;
        }
    }
    else
    {
        g_state.current_a = 0.0f;
        g_state.power_w = 0.0f;
        g_state.uv_bad_ms = 0;
        g_state.oc_bad_ms = 0;
        g_state.op_bad_ms = 0;
    }

    rt_mutex_release(g_lock);
}

int xt60_app_power_command(xt60_switch_t sw)
{
    if ((sw != XT60_SWITCH_ON) && (sw != XT60_SWITCH_OFF) && (sw != XT60_SWITCH_TOG))
    {
        return -1;
    }

    rt_mutex_take(g_lock, RT_WAITING_FOREVER);

    if (sw == XT60_SWITCH_ON)
    {
        if (!g_state.output_on)
        {
            output_write_locked(RT_TRUE);
            g_state.error = XT60_ERR_NONE;
            record_clear_locked();
            display_request_flash(XT60_DISPLAY_FLASH_GREEN);
            rt_kprintf("[EVENT] output ON (green flash 1s)\r\n");
        }
    }
    else if (sw == XT60_SWITCH_OFF)
    {
        if (g_state.output_on)
        {
            output_write_locked(RT_FALSE);
            display_request_flash(XT60_DISPLAY_FLASH_RED);
            rt_kprintf("[EVENT] output OFF (red flash 1s)\r\n");
        }
    }
    else
    {
        if (g_state.output_on)
        {
            output_write_locked(RT_FALSE);
            display_request_flash(XT60_DISPLAY_FLASH_RED);
        }
        else
        {
            output_write_locked(RT_TRUE);
            g_state.error = XT60_ERR_NONE;
            record_clear_locked();
            display_request_flash(XT60_DISPLAY_FLASH_GREEN);
        }
    }

    rt_mutex_release(g_lock);
    return 0;
}

int xt60_app_set_uv_command(xt60_switch_t sw, float value, rt_bool_t use_value)
{
    int rc = 0;

    rt_mutex_take(g_lock, RT_WAITING_FOREVER);

    if (sw == XT60_SWITCH_ON)
    {
        g_cfg.uv_enable = RT_TRUE;
    }
    else if (sw == XT60_SWITCH_OFF)
    {
        g_cfg.uv_enable = RT_FALSE;
    }
    else if (sw == XT60_SWITCH_TOG)
    {
        g_cfg.uv_enable = g_cfg.uv_enable ? RT_FALSE : RT_TRUE;
    }
    else if (use_value && (value > 0.0f))
    {
        g_cfg.uv_threshold = value;
        g_cfg.uv_enable = RT_TRUE;
    }
    else
    {
        rc = -1;
    }

    if (rc == 0)
    {
        rc = config_save_persist_locked();
    }
    rt_mutex_release(g_lock);

    return rc;
}

int xt60_app_set_oc_command(xt60_switch_t sw, float value, rt_bool_t use_value)
{
    int rc = 0;

    rt_mutex_take(g_lock, RT_WAITING_FOREVER);

    if (sw == XT60_SWITCH_ON)
    {
        g_cfg.oc_enable = RT_TRUE;
    }
    else if (sw == XT60_SWITCH_OFF)
    {
        g_cfg.oc_enable = RT_FALSE;
    }
    else if (sw == XT60_SWITCH_TOG)
    {
        g_cfg.oc_enable = g_cfg.oc_enable ? RT_FALSE : RT_TRUE;
    }
    else if (use_value && (value > 0.0f))
    {
        g_cfg.oc_threshold = value;
        g_cfg.oc_enable = RT_TRUE;
    }
    else
    {
        rc = -1;
    }

    if (rc == 0)
    {
        rc = config_save_persist_locked();
    }
    rt_mutex_release(g_lock);

    return rc;
}

int xt60_app_set_op_command(xt60_switch_t sw, float value, rt_bool_t use_value)
{
    int rc = 0;

    rt_mutex_take(g_lock, RT_WAITING_FOREVER);

    if (sw == XT60_SWITCH_ON)
    {
        g_cfg.op_enable = RT_TRUE;
    }
    else if (sw == XT60_SWITCH_OFF)
    {
        g_cfg.op_enable = RT_FALSE;
    }
    else if (sw == XT60_SWITCH_TOG)
    {
        g_cfg.op_enable = g_cfg.op_enable ? RT_FALSE : RT_TRUE;
    }
    else if (use_value && (value > 0.0f))
    {
        g_cfg.op_threshold = value;
        g_cfg.op_enable = RT_TRUE;
    }
    else
    {
        rc = -1;
    }

    if (rc == 0)
    {
        rc = config_save_persist_locked();
    }
    rt_mutex_release(g_lock);

    return rc;
}

int xt60_app_record_command(const char *action)
{
    int rc = 0;

    if (action == RT_NULL)
    {
        return -1;
    }

    rt_mutex_take(g_lock, RT_WAITING_FOREVER);

    if (str_ieq(action, "on"))
    {
        g_cfg.record_enable = RT_TRUE;
        record_clear_locked();
        rc = config_save_persist_locked();
    }
    else if (str_ieq(action, "off"))
    {
        g_cfg.record_enable = RT_FALSE;
        rc = config_save_persist_locked();
    }
    else if (str_ieq(action, "tog"))
    {
        g_cfg.record_enable = g_cfg.record_enable ? RT_FALSE : RT_TRUE;
        if (g_cfg.record_enable)
        {
            record_clear_locked();
        }
        rc = config_save_persist_locked();
    }
    else if (str_ieq(action, "clear"))
    {
        record_clear_locked();
    }
    else
    {
        rc = -1;
    }

    rt_mutex_release(g_lock);

    return rc;
}

int xt60_app_rotate_command(void)
{
    int rc;

    rt_mutex_take(g_lock, RT_WAITING_FOREVER);
    rc = xt60_display_rotate_next();
    rt_mutex_release(g_lock);
    if (rc != 0)
    {
        rt_kprintf("rotate failed\r\n");
        return -1;
    }

    rt_mutex_take(g_lock, RT_WAITING_FOREVER);
    rc = config_save_persist_locked();
    rt_mutex_release(g_lock);
    if (rc != 0)
    {
        rt_kprintf("rotate save failed\r\n");
        return -1;
    }

    rt_kprintf("rotate ok\r\n");
    return 0;
}

int xt60_app_reset_command(void)
{
    rt_mutex_take(g_lock, RT_WAITING_FOREVER);
    config_load_defaults_locked();
    state_init_locked();
    output_write_locked(RT_FALSE);
    (void)config_save_persist_locked();
    rt_mutex_release(g_lock);

    rt_kprintf("reset done: config restored to defaults\r\n");
    return 0;
}

int xt60_app_run(void)
{
    rt_tick_t next_sample_tick;
    rt_tick_t next_display_tick;

    SystemCoreClockUpdate();

    g_lock = rt_mutex_create("xt60", RT_IPC_FLAG_PRIO);
    if (g_lock == RT_NULL)
    {
        XT60_LOG("fatal: create mutex failed\r\n");
        while (1)
        {
            rt_thread_mdelay(1000);
        }
    }

    rt_mutex_take(g_lock, RT_WAITING_FOREVER);
    config_load_defaults_locked();
    (void)config_load_persist_locked();
    state_init_locked();
    rt_mutex_release(g_lock);

    xt60_protocol_init();
    hardware_init();
    xt60_adc_init();
    xt60_usb_keyboard_init();

    if (xt60_display_init() == 0)
    {
        XT60_LOG("lcd: display init ok\r\n");
    }
    else
    {
        XT60_LOG("lcd: display init failed\r\n");
    }

    XT60_LOG("\r\nXT60 Tools boot\r\n");
    XT60_LOG("MCU: CH32V20x, SysClk: %dHz, ChipID: %08x\r\n",
             SystemCoreClock, DBGMCU_GetCHIPID());
    XT60_LOG("pins: PA1(V), PA2(I), PA3(OUT_EN), PA4/5/6/7 + PB1(LCD), PB6/7(USB host)\r\n");
    XT60_LOG("cmd: power, set-uv/set-oc/set-op, record, rotate, reset\r\n");

    next_sample_tick = rt_tick_get();
    next_display_tick = next_sample_tick;

    while (1)
    {
        rt_tick_t now_tick = rt_tick_get();

        process_input_events();
        if ((rt_int32_t)(now_tick - next_sample_tick) >= 0)
        {
            sample_and_update();
            next_sample_tick = now_tick + xt60_ms_to_tick(XT60_SAMPLE_PERIOD_MS);
        }
        if ((rt_int32_t)(now_tick - next_display_tick) >= 0)
        {
            display_render_snapshot();
            next_display_tick = now_tick + xt60_ms_to_tick(XT60_DISPLAY_PERIOD_MS);
        }

        rt_thread_mdelay(XT60_INPUT_POLL_MS);
    }
}

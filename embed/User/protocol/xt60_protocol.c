#include "protocol/xt60_protocol.h"

#include <string.h>

#define XT60_HID_KEY_A                 0x04U
#define XT60_HID_KEY_Z                 0x1DU
#define XT60_HID_KEY_1                 0x1EU
#define XT60_HID_KEY_9                 0x26U
#define XT60_HID_KEY_0                 0x27U
#define XT60_HID_KEY_ENTER             0x28U
#define XT60_HID_KEY_ESCAPE            0x29U
#define XT60_HID_KEY_BACKSPACE         0x2AU
#define XT60_HID_KEY_TAB               0x2BU
#define XT60_HID_KEY_SPACE             0x2CU
#define XT60_HID_KEY_MINUS             0x2DU
#define XT60_HID_KEY_EQUAL             0x2EU
#define XT60_HID_KEY_C                 0x06U
#define XT60_HID_KEY_DOT               0x37U
#define XT60_HID_KEY_SLASH             0x38U
#define XT60_HID_KEY_PAGEUP            0x4BU
#define XT60_HID_KEY_PAGEDOWN          0x4EU
#define XT60_HID_KEY_RIGHT             0x4FU
#define XT60_HID_KEY_LEFT              0x50U
#define XT60_HID_KEY_DOWN              0x51U
#define XT60_HID_KEY_UP                0x52U

#define XT60_HID_MOD_LCTRL             0x01U
#define XT60_HID_MOD_LSHIFT            0x02U
#define XT60_HID_MOD_RCTRL             0x10U
#define XT60_HID_MOD_RSHIFT            0x20U

static char g_line[XT60_PROTOCOL_LINE_MAX];
static rt_size_t g_line_len;

static void xt60_protocol_reset_action(xt60_protocol_action_t *action)
{
    if (action == RT_NULL)
    {
        return;
    }

    memset(action, 0, sizeof(*action));
}

static void xt60_protocol_clear_line(void)
{
    memset(g_line, 0, sizeof(g_line));
    g_line_len = 0U;
}

static void xt60_protocol_emit_text(xt60_protocol_action_t *action,
                                    xt60_protocol_action_type_t type,
                                    const char *text)
{
    if ((action == RT_NULL) || (text == RT_NULL))
    {
        return;
    }

    action->type = type;
    rt_snprintf(action->text, sizeof(action->text), "%s", text);
}

static int xt60_protocol_emit_token(char *buf, rt_size_t size, const char *text)
{
    if ((buf == RT_NULL) || (size == 0U) || (text == RT_NULL))
    {
        return 0;
    }

    rt_snprintf(buf, size, "%s", text);
    return 1;
}

static rt_bool_t xt60_protocol_append_char(char c)
{
    if (g_line_len >= (sizeof(g_line) - 1U))
    {
        return RT_FALSE;
    }

    g_line[g_line_len++] = c;
    g_line[g_line_len] = '\0';
    return RT_TRUE;
}

static int xt60_protocol_keycode_to_char(rt_uint8_t keycode, rt_uint8_t modifiers, char *out)
{
    rt_bool_t shift;

    if (out == RT_NULL)
    {
        return 0;
    }

    shift = ((modifiers & (XT60_HID_MOD_LSHIFT | XT60_HID_MOD_RSHIFT)) != 0U) ? RT_TRUE : RT_FALSE;

    if ((keycode >= XT60_HID_KEY_A) && (keycode <= XT60_HID_KEY_Z))
    {
        *out = (char)((shift ? 'A' : 'a') + (keycode - XT60_HID_KEY_A));
        return 1;
    }

    if ((keycode >= XT60_HID_KEY_1) && (keycode <= XT60_HID_KEY_9))
    {
        static const char shifted_digits[] = "!@#$%^&*(";

        if (shift)
        {
            *out = shifted_digits[keycode - XT60_HID_KEY_1];
        }
        else
        {
            *out = (char)('1' + (keycode - XT60_HID_KEY_1));
        }
        return 1;
    }

    if (keycode == XT60_HID_KEY_0)
    {
        *out = shift ? ')' : '0';
        return 1;
    }

    if (keycode == XT60_HID_KEY_SPACE)
    {
        *out = ' ';
        return 1;
    }

    if (keycode == XT60_HID_KEY_MINUS)
    {
        *out = shift ? '_' : '-';
        return 1;
    }

    if (keycode == XT60_HID_KEY_EQUAL)
    {
        *out = shift ? '+' : '=';
        return 1;
    }

    if (keycode == XT60_HID_KEY_DOT)
    {
        *out = shift ? '>' : '.';
        return 1;
    }

    if (keycode == XT60_HID_KEY_SLASH)
    {
        *out = shift ? '?' : '/';
        return 1;
    }

    return 0;
}

int xt60_protocol_keycode_to_token(rt_uint8_t keycode, rt_uint8_t modifiers, char *buf, rt_size_t size)
{
    char ch;

    (void)modifiers;

    if ((buf == RT_NULL) || (size == 0U))
    {
        return 0;
    }

    if (keycode == XT60_HID_KEY_UP)
    {
        return xt60_protocol_emit_token(buf, size, "ArrowUP");
    }

    if (keycode == XT60_HID_KEY_DOWN)
    {
        return xt60_protocol_emit_token(buf, size, "ArrowDown");
    }

    if (keycode == XT60_HID_KEY_LEFT)
    {
        return xt60_protocol_emit_token(buf, size, "ArrowLeft");
    }

    if (keycode == XT60_HID_KEY_RIGHT)
    {
        return xt60_protocol_emit_token(buf, size, "ArrowRight");
    }

    if (keycode == XT60_HID_KEY_PAGEUP)
    {
        return xt60_protocol_emit_token(buf, size, "PageUP");
    }

    if (keycode == XT60_HID_KEY_PAGEDOWN)
    {
        return xt60_protocol_emit_token(buf, size, "PageDOWN");
    }

    if (keycode == XT60_HID_KEY_TAB)
    {
        return xt60_protocol_emit_token(buf, size, "tab");
    }

    if (keycode == XT60_HID_KEY_ENTER)
    {
        return xt60_protocol_emit_token(buf, size, "enter");
    }

    if (keycode == XT60_HID_KEY_SPACE)
    {
        return xt60_protocol_emit_token(buf, size, "space");
    }

    if (keycode == XT60_HID_KEY_ESCAPE)
    {
        return xt60_protocol_emit_token(buf, size, "escape");
    }

    if (keycode == XT60_HID_KEY_BACKSPACE)
    {
        return xt60_protocol_emit_token(buf, size, "backspace");
    }

    if (xt60_protocol_keycode_to_char(keycode, 0U, &ch) != 0)
    {
        buf[0] = ch;
        buf[1] = '\0';
        return 1;
    }

    return 0;
}

void xt60_protocol_init(void)
{
    xt60_protocol_clear_line();
}

void xt60_protocol_on_usb_disconnect(void)
{
    xt60_protocol_clear_line();
}

void xt60_protocol_submit_keycode(rt_uint8_t keycode, rt_uint8_t modifiers, xt60_protocol_action_t *action)
{
    char ch;
    rt_bool_t ctrl;

    xt60_protocol_reset_action(action);
    ctrl = ((modifiers & (XT60_HID_MOD_LCTRL | XT60_HID_MOD_RCTRL)) != 0U) ? RT_TRUE : RT_FALSE;

    if (ctrl && (keycode == XT60_HID_KEY_C))
    {
        if (g_line_len != 0U)
        {
            xt60_protocol_clear_line();
            if (action != RT_NULL)
            {
                action->line_changed = 1U;
            }
        }
        return;
    }

    if (keycode == XT60_HID_KEY_UP)
    {
        xt60_protocol_emit_text(action, XT60_PROTOCOL_ACTION_TRIGGER_TOKEN, "ArrowUP");
        return;
    }

    if (keycode == XT60_HID_KEY_DOWN)
    {
        xt60_protocol_emit_text(action, XT60_PROTOCOL_ACTION_TRIGGER_TOKEN, "ArrowDown");
        return;
    }

    if (keycode == XT60_HID_KEY_TAB)
    {
        xt60_protocol_emit_text(action, XT60_PROTOCOL_ACTION_TRIGGER_TOKEN, "tab");
        return;
    }

    if (keycode == XT60_HID_KEY_ENTER)
    {
        if (g_line_len != 0U)
        {
            xt60_protocol_emit_text(action, XT60_PROTOCOL_ACTION_EXEC_COMMAND, g_line);
            xt60_protocol_clear_line();
            action->line_changed = 1U;
        }
        return;
    }

    if (keycode == XT60_HID_KEY_ESCAPE)
    {
        if (g_line_len != 0U)
        {
            xt60_protocol_clear_line();
            if (action != RT_NULL)
            {
                action->line_changed = 1U;
            }
        }
        return;
    }

    if (keycode == XT60_HID_KEY_BACKSPACE)
    {
        if (g_line_len != 0U)
        {
            g_line_len--;
            g_line[g_line_len] = '\0';
            if (action != RT_NULL)
            {
                action->line_changed = 1U;
            }
        }
        return;
    }

    if (ctrl)
    {
        return;
    }

    if (xt60_protocol_keycode_to_char(keycode, modifiers, &ch) != 0)
    {
        if (xt60_protocol_append_char(ch) != RT_FALSE)
        {
            if (action != RT_NULL)
            {
                action->line_changed = 1U;
            }
        }
    }
}

void xt60_protocol_get_line(char *buf, rt_size_t size)
{
    if ((buf == RT_NULL) || (size == 0U))
    {
        return;
    }

    rt_snprintf(buf, size, "%s", g_line);
}

rt_bool_t xt60_protocol_has_line(void)
{
    return (g_line_len != 0U) ? RT_TRUE : RT_FALSE;
}

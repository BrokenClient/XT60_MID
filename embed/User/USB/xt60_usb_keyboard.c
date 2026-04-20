#include "USB/xt60_usb_keyboard.h"

#include "USB/xt60_usb_host.h"

#include "rtthread.h"

#include <string.h>

#define XT60_USB_DEBUG_LOG_ENABLE               0

#define XT60_USB_KBD_ADDR                      0x02U
#define XT60_USB_KBD_CFG_BUF_SIZE              512U
#define XT60_USB_KBD_REPORT_SIZE               8U
#define XT60_USB_HID_INTF_MAX                  2U
#define XT60_USB_INPUT_MQ_DEPTH                16U
#define XT60_USB_THREAD_STACK_SIZE             1024U
#define XT60_USB_THREAD_PRIORITY               10U
#define XT60_USB_THREAD_TICK                   10U
#define XT60_USB_IDLE_POLL_MS                  10U
#define XT60_USB_ACTIVE_POLL_MS                2U
#define XT60_USB_ENUM_RETRY_MAX                5U
#define XT60_USB_ENUM_RETRY_DELAY_MS           250U

#if XT60_USB_DEBUG_LOG_ENABLE
#define XT60_USB_DEBUG_LOG(...)                rt_kprintf(__VA_ARGS__)
#else
#define XT60_USB_DEBUG_LOG(...)                ((void)0)
#endif

#define XT60_USB_DESC_TYPE_CONFIG              0x02U
#define XT60_USB_DESC_TYPE_INTERFACE           0x04U
#define XT60_USB_DESC_TYPE_ENDPOINT            0x05U

#define XT60_USB_TRANSFER_TYPE_INTERRUPT       0x03U
#define XT60_USB_CLASS_HID                     0x03U
#define XT60_USB_SUBCLASS_BOOT                 0x01U
#define XT60_USB_PROTOCOL_KEYBOARD             0x01U
#define XT60_USB_PROTOCOL_MOUSE                0x02U
#define XT60_USB_MOUSE_REPORT_SIZE             4U
#define XT60_USB_MOUSE_BUTTON_LEFT             0x01U
#define XT60_USB_MOUSE_BUTTON_RIGHT            0x02U
#define XT60_USB_MOUSE_BUTTON_MIDDLE           0x04U

typedef struct
{
    uint8_t intf_num;
    uint8_t in_ep;
    uint8_t in_toggle;
    uint8_t in_interval;
    xt60_input_source_t source;
    uint8_t report_size;
    uint8_t prev_report[XT60_USB_KBD_REPORT_SIZE];
    uint8_t ready;
} xt60_usb_hid_interface_t;

typedef struct
{
    uint8_t root_status;
    uint8_t speed;
    uint8_t ep0_size;
    uint8_t address;
    uint8_t cfg_value;
    uint8_t ready;
    uint8_t interface_count;
    xt60_usb_hid_interface_t interfaces[XT60_USB_HID_INTF_MAX];
    rt_tick_t next_enum_tick;
} xt60_usb_keyboard_t;

static xt60_usb_keyboard_t g_usb_keyboard;
static uint8_t g_cfg_buf[XT60_USB_KBD_CFG_BUF_SIZE];
static uint8_t g_report_buf[XT60_USB_KBD_REPORT_SIZE];
static struct rt_messagequeue g_usb_input_mq;
static uint8_t g_usb_input_mq_pool[XT60_USB_INPUT_MQ_DEPTH * sizeof(xt60_input_event_t)];
static struct rt_thread g_usb_thread;
ALIGN(RT_ALIGN_SIZE)
static rt_uint8_t g_usb_thread_stack[XT60_USB_THREAD_STACK_SIZE];

static void xt60_usb_keyboard_send_event(xt60_input_event_type_t type,
                                         xt60_input_source_t source,
                                         uint8_t keycode,
                                         uint8_t modifiers,
                                         rt_int8_t value)
{
    xt60_input_event_t event;

    event.type = type;
    event.source = source;
    event.keycode = keycode;
    event.modifiers = modifiers;
    event.value = value;
    event.timestamp = rt_tick_get();
    (void)rt_mq_send(&g_usb_input_mq, &event, sizeof(event));
}

static void xt60_usb_keyboard_reset_state(void)
{
    memset(&g_usb_keyboard, 0, sizeof(g_usb_keyboard));
}

static int xt60_usb_keyboard_report_has_key(const uint8_t *report, uint8_t key)
{
    uint8_t i;

    for (i = 2U; i < XT60_USB_KBD_REPORT_SIZE; i++)
    {
        if (report[i] == key)
        {
            return 1;
        }
    }

    return 0;
}

static void xt60_usb_keyboard_emit_report_diff(xt60_usb_hid_interface_t *intf, const uint8_t *report, uint16_t len)
{
    uint8_t i;

    if ((intf == RT_NULL) || (len < XT60_USB_KBD_REPORT_SIZE))
    {
        return;
    }

    for (i = 2U; i < XT60_USB_KBD_REPORT_SIZE; i++)
    {
        if ((intf->prev_report[i] == 0U) ||
            xt60_usb_keyboard_report_has_key(report, intf->prev_report[i]))
        {
            continue;
        }

        xt60_usb_keyboard_send_event(XT60_INPUT_KEY_RELEASE,
                                     XT60_INPUT_SOURCE_KEYBOARD,
                                     intf->prev_report[i],
                                     intf->prev_report[0],
                                     0);
    }

    for (i = 2U; i < XT60_USB_KBD_REPORT_SIZE; i++)
    {
        if ((report[i] == 0U) || xt60_usb_keyboard_report_has_key(intf->prev_report, report[i]))
        {
            continue;
        }

        xt60_usb_keyboard_send_event(XT60_INPUT_KEY_PRESS,
                                     XT60_INPUT_SOURCE_KEYBOARD,
                                     report[i],
                                     report[0],
                                     0);
    }

    memcpy(intf->prev_report, report, XT60_USB_KBD_REPORT_SIZE);
}

static uint16_t xt60_usb_mouse_normalize_report(const uint8_t *report,
                                                uint16_t len,
                                                uint8_t normalized[XT60_USB_MOUSE_REPORT_SIZE])
{
    uint16_t offset = 0U;

    if ((report == RT_NULL) || (normalized == RT_NULL))
    {
        return 0U;
    }

    memset(normalized, 0, XT60_USB_MOUSE_REPORT_SIZE);

    if (len == 0U)
    {
        return 0U;
    }

    /* Some mice prepend a report ID byte. For mouse reports longer than the
     * boot-format 4 bytes, treat the first byte as report ID and normalize the
     * remaining payload to [buttons, x, y, wheel]. */
    if (len > XT60_USB_MOUSE_REPORT_SIZE)
    {
        offset = 1U;
    }

    if (len <= offset)
    {
        return 0U;
    }

    normalized[0] = report[offset];
    if ((offset + 1U) < len)
    {
        normalized[1] = report[offset + 1U];
    }
    if ((offset + 2U) < len)
    {
        normalized[2] = report[offset + 2U];
    }
    if ((offset + 3U) < len)
    {
        normalized[3] = report[offset + 3U];
    }

    return (uint16_t)(len - offset);
}

static void xt60_usb_mouse_emit_report_diff(xt60_usb_hid_interface_t *intf, const uint8_t *report, uint16_t len)
{
    static const uint8_t button_masks[] =
    {
        XT60_USB_MOUSE_BUTTON_LEFT,
        XT60_USB_MOUSE_BUTTON_RIGHT,
        XT60_USB_MOUSE_BUTTON_MIDDLE,
    };
    uint8_t normalized[XT60_USB_MOUSE_REPORT_SIZE];
    uint8_t prev_buttons;
    uint8_t buttons;
    uint8_t i;
    rt_int8_t wheel = 0;

    if ((intf == RT_NULL) || (xt60_usb_mouse_normalize_report(report, len, normalized) < 3U))
    {
        return;
    }

    buttons = normalized[0];
    prev_buttons = intf->prev_report[0];

    for (i = 0; i < sizeof(button_masks) / sizeof(button_masks[0]); i++)
    {
        if ((prev_buttons & button_masks[i]) == (buttons & button_masks[i]))
        {
            continue;
        }

        xt60_usb_keyboard_send_event((buttons & button_masks[i]) ? XT60_INPUT_MOUSE_BUTTON_PRESS : XT60_INPUT_MOUSE_BUTTON_RELEASE,
                                     XT60_INPUT_SOURCE_MOUSE,
                                     button_masks[i],
                                     0U,
                                     0);
    }

    if (normalized[3] != 0)
    {
        wheel = (rt_int8_t)normalized[3];
        xt60_usb_keyboard_send_event(XT60_INPUT_MOUSE_WHEEL,
                                     XT60_INPUT_SOURCE_MOUSE,
                                     0U,
                                     0U,
                                     wheel);
    }

    memset(intf->prev_report, 0, sizeof(intf->prev_report));
    memcpy(intf->prev_report, normalized, XT60_USB_MOUSE_REPORT_SIZE);
}

static int xt60_usb_keyboard_parse_config(uint16_t total_length)
{
    uint16_t i = 0U;
    int current_index = -1;

    while ((i + 1U) < total_length)
    {
        uint8_t len = g_cfg_buf[i];
        uint8_t type = g_cfg_buf[i + 1U];

        if ((len == 0U) || ((uint16_t)(i + len) > total_length))
        {
            return -1;
        }

        if ((type == XT60_USB_DESC_TYPE_CONFIG) && (len >= 9U))
        {
            g_usb_keyboard.cfg_value = g_cfg_buf[i + 5U];
        }
        else if ((type == XT60_USB_DESC_TYPE_INTERFACE) && (len >= 9U))
        {
            current_index = -1;
            if ((g_cfg_buf[i + 5U] == XT60_USB_CLASS_HID) &&
                (g_cfg_buf[i + 6U] == XT60_USB_SUBCLASS_BOOT) &&
                ((g_cfg_buf[i + 7U] == XT60_USB_PROTOCOL_KEYBOARD) ||
                 (g_cfg_buf[i + 7U] == XT60_USB_PROTOCOL_MOUSE)) &&
                (g_usb_keyboard.interface_count < XT60_USB_HID_INTF_MAX))
            {
                xt60_usb_hid_interface_t *intf = &g_usb_keyboard.interfaces[g_usb_keyboard.interface_count];

                memset(intf, 0, sizeof(*intf));
                intf->intf_num = g_cfg_buf[i + 2U];
                intf->source = (g_cfg_buf[i + 7U] == XT60_USB_PROTOCOL_KEYBOARD) ?
                               XT60_INPUT_SOURCE_KEYBOARD : XT60_INPUT_SOURCE_MOUSE;
                intf->report_size = (intf->source == XT60_INPUT_SOURCE_KEYBOARD) ?
                                    XT60_USB_KBD_REPORT_SIZE : XT60_USB_MOUSE_REPORT_SIZE;
                current_index = (int)g_usb_keyboard.interface_count;
                g_usb_keyboard.interface_count++;
            }
        }
        else if ((current_index >= 0) && (type == XT60_USB_DESC_TYPE_ENDPOINT) && (len >= 7U))
        {
            if (((g_cfg_buf[i + 3U] & 0x03U) == XT60_USB_TRANSFER_TYPE_INTERRUPT) &&
                ((g_cfg_buf[i + 2U] & 0x80U) != 0U))
            {
                xt60_usb_hid_interface_t *intf = &g_usb_keyboard.interfaces[current_index];

                intf->in_ep = g_cfg_buf[i + 2U] & 0x0FU;
                intf->in_interval = g_cfg_buf[i + 6U];
                if (intf->in_interval == 0U)
                {
                    intf->in_interval = 1U;
                }
                intf->ready = 1U;
                current_index = -1;
            }
        }

        i = (uint16_t)(i + len);
    }

    return (g_usb_keyboard.interface_count != 0U) ? 0 : -1;
}

static int xt60_usb_keyboard_enumerate(void)
{
    uint8_t status;
    uint8_t stable_count;
    uint8_t retry;
    uint16_t i;
    uint16_t cfg_len = 0U;

    for (retry = 0U; retry < XT60_USB_ENUM_RETRY_MAX; retry++)
    {
        rt_thread_mdelay(100);
        rt_thread_mdelay((rt_int32_t)(8U << retry));

        xt60_usb_host_reset_root_port(0U);
        stable_count = 0U;
        for (i = 0U; i < 100U; i++)
        {
            if (xt60_usb_host_enable_root_port(&g_usb_keyboard.speed) == XT60_USB_ERR_SUCCESS)
            {
                stable_count++;
                if (stable_count > 6U)
                {
                    break;
                }
                i = 0U;
            }
            rt_thread_mdelay(1);
        }

        if (i >= 100U)
        {
            XT60_USB_DEBUG_LOG("usb: enum retry %u enable failed\r\n", (unsigned)(retry + 1U));
            if (xt60_usb_host_is_root_port_attached() == 0U)
            {
                return -1;
            }
            continue;
        }

        status = xt60_usb_host_get_device_descriptor(&g_usb_keyboard.ep0_size, g_cfg_buf);
        if (status != XT60_USB_ERR_SUCCESS)
        {
            XT60_USB_DEBUG_LOG("usb: enum retry %u dev desc err=%02x\r\n", (unsigned)(retry + 1U), status);
            if (xt60_usb_host_is_root_port_attached() == 0U)
            {
                return -1;
            }
            continue;
        }

        g_usb_keyboard.address = XT60_USB_KBD_ADDR;
        status = xt60_usb_host_set_usb_address(g_usb_keyboard.ep0_size, g_usb_keyboard.address);
        if (status != XT60_USB_ERR_SUCCESS)
        {
            XT60_USB_DEBUG_LOG("usb: enum retry %u set addr err=%02x\r\n", (unsigned)(retry + 1U), status);
            if (xt60_usb_host_is_root_port_attached() == 0U)
            {
                return -1;
            }
            continue;
        }

        xt60_usb_host_set_self_addr(g_usb_keyboard.address);
        xt60_usb_host_set_self_speed(g_usb_keyboard.speed);
        rt_thread_mdelay(5);

        status = xt60_usb_host_get_config_descriptor(g_usb_keyboard.ep0_size, g_cfg_buf, sizeof(g_cfg_buf), &cfg_len);
        if (status != XT60_USB_ERR_SUCCESS)
        {
            XT60_USB_DEBUG_LOG("usb: enum retry %u cfg desc err=%02x size=%u\r\n",
                               (unsigned)(retry + 1U),
                               status,
                               (unsigned)sizeof(g_cfg_buf));
            if (xt60_usb_host_is_root_port_attached() == 0U)
            {
                return -1;
            }
            continue;
        }

        if (xt60_usb_keyboard_parse_config(cfg_len) != 0)
        {
            XT60_USB_DEBUG_LOG("usb: enum retry %u parse cfg failed len=%u\r\n",
                               (unsigned)(retry + 1U),
                               (unsigned)cfg_len);
            if (xt60_usb_host_is_root_port_attached() == 0U)
            {
                return -1;
            }
            continue;
        }

        status = xt60_usb_host_set_usb_config(g_usb_keyboard.ep0_size, g_usb_keyboard.cfg_value);
        if (status != XT60_USB_ERR_SUCCESS)
        {
            XT60_USB_DEBUG_LOG("usb: enum retry %u set cfg err=%02x\r\n", (unsigned)(retry + 1U), status);
            if (xt60_usb_host_is_root_port_attached() == 0U)
            {
                return -1;
            }
            continue;
        }

        g_usb_keyboard.ready = 1U;
        g_usb_keyboard.next_enum_tick = 0U;
        for (i = 0U; i < g_usb_keyboard.interface_count; i++)
        {
            xt60_usb_hid_interface_t *intf = &g_usb_keyboard.interfaces[i];

            if (!intf->ready)
            {
                continue;
            }

            xt60_usb_host_hid_set_protocol(g_usb_keyboard.ep0_size, intf->intf_num, 0U);
            xt60_usb_host_hid_set_idle(g_usb_keyboard.ep0_size, intf->intf_num, 0U, 0U);
            memset(intf->prev_report, 0, sizeof(intf->prev_report));
            XT60_USB_DEBUG_LOG("usb: %s enum ok ep=%u intf=%u interval=%u\r\n",
                               (intf->source == XT60_INPUT_SOURCE_MOUSE) ? "mouse" : "keyboard",
                               intf->in_ep,
                               intf->intf_num,
                               intf->in_interval);
        }
        return 0;
    }

    return -1;
}

static void xt60_usb_keyboard_thread_entry(void *parameter)
{
    xt60_usb_hid_interface_t *intf;
    uint8_t port_status;
    uint16_t len;
    uint8_t status;
    uint8_t idx;
    rt_tick_t now;

    (void)parameter;

    xt60_usb_keyboard_reset_state();
    xt60_usb_host_init();
    XT60_USB_DEBUG_LOG("usb: host init done\r\n");

    while (1)
    {
        now = rt_tick_get();
        port_status = xt60_usb_host_check_root_port_status(g_usb_keyboard.root_status);
        if ((port_status == XT60_USB_ROOT_DEV_CONNECTED) ||
            ((g_usb_keyboard.ready == 0U) &&
             (xt60_usb_host_is_root_port_attached() != 0U) &&
             ((g_usb_keyboard.root_status == XT60_USB_ROOT_DEV_DISCONNECT) ||
              (g_usb_keyboard.root_status == XT60_USB_ROOT_DEV_FAILED)) &&
             ((g_usb_keyboard.next_enum_tick == 0U) ||
              ((rt_int32_t)(now - g_usb_keyboard.next_enum_tick) >= 0))))
        {
            g_usb_keyboard.root_status = XT60_USB_ROOT_DEV_CONNECTED;
            if (xt60_usb_keyboard_enumerate() == 0)
            {
                g_usb_keyboard.root_status = XT60_USB_ROOT_DEV_SUCCESS;
                for (idx = 0U; idx < g_usb_keyboard.interface_count; idx++)
                {
                    intf = &g_usb_keyboard.interfaces[idx];
                    if (!intf->ready)
                    {
                        continue;
                    }

                    xt60_usb_keyboard_send_event(XT60_INPUT_USB_CONNECT,
                                                 intf->source,
                                                 0U,
                                                 0U,
                                                 0);
                }
            }
            else
            {
                g_usb_keyboard.root_status = XT60_USB_ROOT_DEV_FAILED;
                g_usb_keyboard.ready = 0U;
                g_usb_keyboard.next_enum_tick = now + rt_tick_from_millisecond(XT60_USB_ENUM_RETRY_DELAY_MS);
                XT60_USB_DEBUG_LOG("usb: keyboard enum failed, retry later\r\n");
            }
            rt_thread_mdelay(XT60_USB_IDLE_POLL_MS);
            continue;
        }

        if (port_status == XT60_USB_ROOT_DEV_DISCONNECT)
        {
            if (g_usb_keyboard.root_status != XT60_USB_ROOT_DEV_DISCONNECT)
            {
                for (idx = 0U; idx < g_usb_keyboard.interface_count; idx++)
                {
                    intf = &g_usb_keyboard.interfaces[idx];
                    if (!intf->ready)
                    {
                        continue;
                    }

                    xt60_usb_keyboard_send_event(XT60_INPUT_USB_DISCONNECT,
                                                 intf->source,
                                                 0U,
                                                 0U,
                                                 0);
                }
            }
            xt60_usb_keyboard_reset_state();
            rt_thread_mdelay(XT60_USB_IDLE_POLL_MS);
            continue;
        }

        if (g_usb_keyboard.ready != 0U)
        {
            xt60_usb_host_set_self_addr(g_usb_keyboard.address);
            xt60_usb_host_set_self_speed(g_usb_keyboard.speed);

            for (idx = 0U; idx < g_usb_keyboard.interface_count; idx++)
            {
                intf = &g_usb_keyboard.interfaces[idx];
                if (!intf->ready)
                {
                    continue;
                }

                len = 0U;
                status = xt60_usb_host_get_endp_data(intf->in_ep, &intf->in_toggle, g_report_buf, &len);
                if (status == XT60_USB_ERR_SUCCESS)
                {
                    if (intf->source == XT60_INPUT_SOURCE_MOUSE)
                    {
                        xt60_usb_mouse_emit_report_diff(intf, g_report_buf, len);
                    }
                    else
                    {
                        xt60_usb_keyboard_emit_report_diff(intf, g_report_buf, len);
                    }
                }
                else if (status == XT60_USB_ERR_DISCONNECT)
                {
                    for (idx = 0U; idx < g_usb_keyboard.interface_count; idx++)
                    {
                        intf = &g_usb_keyboard.interfaces[idx];
                        if (!intf->ready)
                        {
                            continue;
                        }

                        xt60_usb_keyboard_send_event(XT60_INPUT_USB_DISCONNECT,
                                                     intf->source,
                                                     0U,
                                                     0U,
                                                     0);
                    }
                    xt60_usb_keyboard_reset_state();
                    break;
                }
                else if (status == (USB_PID_STALL | XT60_USB_ERR_TRANSFER))
                {
                    xt60_usb_host_clear_endp_stall(g_usb_keyboard.ep0_size, (uint8_t)(intf->in_ep | 0x80U));
                    intf->in_toggle = 0U;
                }
            }

            rt_thread_mdelay(XT60_USB_ACTIVE_POLL_MS);
        }
        else
        {
            rt_thread_mdelay(XT60_USB_IDLE_POLL_MS);
        }
    }
}

void xt60_usb_keyboard_init(void)
{
    rt_err_t err;

    err = rt_mq_init(&g_usb_input_mq,
                     "usb_in",
                     g_usb_input_mq_pool,
                     sizeof(xt60_input_event_t),
                     sizeof(g_usb_input_mq_pool),
                     RT_IPC_FLAG_FIFO);
    if (err != RT_EOK)
    {
        XT60_USB_DEBUG_LOG("usb: mq init failed %d\r\n", err);
        return;
    }

    err = rt_thread_init(&g_usb_thread,
                         "usb",
                         xt60_usb_keyboard_thread_entry,
                         RT_NULL,
                         g_usb_thread_stack,
                         sizeof(g_usb_thread_stack),
                         XT60_USB_THREAD_PRIORITY,
                         XT60_USB_THREAD_TICK);
    if (err == RT_EOK)
    {
        rt_thread_startup(&g_usb_thread);
    }
    else
    {
        XT60_USB_DEBUG_LOG("usb: thread init failed %d\r\n", err);
    }
}

rt_err_t xt60_usb_keyboard_recv_event(xt60_input_event_t *event, rt_int32_t timeout)
{
    if (event == RT_NULL)
    {
        return -RT_ERROR;
    }

    return rt_mq_recv(&g_usb_input_mq, event, sizeof(*event), timeout);
}

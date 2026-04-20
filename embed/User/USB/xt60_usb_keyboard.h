#ifndef XT60_USB_KEYBOARD_H
#define XT60_USB_KEYBOARD_H

#include "rtthread.h"

typedef enum
{
    XT60_INPUT_KEY_PRESS = 0,
    XT60_INPUT_KEY_RELEASE,
    XT60_INPUT_MOUSE_BUTTON_PRESS,
    XT60_INPUT_MOUSE_BUTTON_RELEASE,
    XT60_INPUT_MOUSE_WHEEL,
    XT60_INPUT_USB_CONNECT,
    XT60_INPUT_USB_DISCONNECT,
} xt60_input_event_type_t;

typedef enum
{
    XT60_INPUT_SOURCE_NONE = 0,
    XT60_INPUT_SOURCE_KEYBOARD,
    XT60_INPUT_SOURCE_MOUSE,
} xt60_input_source_t;

typedef struct
{
    xt60_input_event_type_t type;
    xt60_input_source_t source;
    rt_uint8_t keycode;
    rt_uint8_t modifiers;
    rt_int8_t value;
    rt_tick_t timestamp;
} xt60_input_event_t;

void xt60_usb_keyboard_init(void);
rt_err_t xt60_usb_keyboard_recv_event(xt60_input_event_t *event, rt_int32_t timeout);

#endif

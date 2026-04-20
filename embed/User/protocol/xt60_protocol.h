#ifndef XT60_PROTOCOL_H
#define XT60_PROTOCOL_H

#include <rtthread.h>

#ifdef __cplusplus
extern "C" {
#endif

#define XT60_PROTOCOL_LINE_MAX 48

typedef enum
{
    XT60_PROTOCOL_ACTION_NONE = 0,
    XT60_PROTOCOL_ACTION_TRIGGER_TOKEN,
    XT60_PROTOCOL_ACTION_EXEC_COMMAND,
} xt60_protocol_action_type_t;

typedef struct
{
    xt60_protocol_action_type_t type;
    char text[XT60_PROTOCOL_LINE_MAX];
    rt_uint8_t line_changed;
} xt60_protocol_action_t;

void xt60_protocol_init(void);
void xt60_protocol_on_usb_disconnect(void);
int xt60_protocol_keycode_to_token(rt_uint8_t keycode, rt_uint8_t modifiers, char *buf, rt_size_t size);
void xt60_protocol_submit_keycode(rt_uint8_t keycode, rt_uint8_t modifiers, xt60_protocol_action_t *action);
void xt60_protocol_get_line(char *buf, rt_size_t size);
rt_bool_t xt60_protocol_has_line(void);

#ifdef __cplusplus
}
#endif

#endif

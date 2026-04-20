#ifndef XT60_APP_H
#define XT60_APP_H

#include <rtthread.h>

#define XT60_LCD_PIN_DIAG_MODE       0
#define XT60_UART_DIAG_MODE          0
#define XT60_ENABLE_SHELL            1
#define XT60_ENABLE_LOG              1

typedef enum
{
    XT60_SWITCH_INVALID = 0,
    XT60_SWITCH_ON,
    XT60_SWITCH_OFF,
    XT60_SWITCH_TOG,
} xt60_switch_t;

int xt60_app_run(void);
void xt60_submit_input_token(const char *token);

int xt60_app_power_command(xt60_switch_t sw);
int xt60_app_set_uv_command(xt60_switch_t sw, float value, rt_bool_t use_value);
int xt60_app_set_oc_command(xt60_switch_t sw, float value, rt_bool_t use_value);
int xt60_app_set_op_command(xt60_switch_t sw, float value, rt_bool_t use_value);
int xt60_app_record_command(const char *action);
int xt60_app_rotate_command(void);
int xt60_app_reset_command(void);

#endif

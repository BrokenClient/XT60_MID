#ifndef XT60_DISPLAY_H
#define XT60_DISPLAY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum
{
    XT60_DISPLAY_ERROR_NONE = 0,
    XT60_DISPLAY_ERROR_UV,
    XT60_DISPLAY_ERROR_OC,
    XT60_DISPLAY_ERROR_OP,
} xt60_display_error_t;

typedef enum
{
    XT60_DISPLAY_FLASH_NONE = 0,
    XT60_DISPLAY_FLASH_RED,
    XT60_DISPLAY_FLASH_GREEN,
    XT60_DISPLAY_FLASH_YELLOW,
} xt60_display_flash_t;

typedef enum
{
    XT60_DISPLAY_CMD_NORMAL = 0,
    XT60_DISPLAY_CMD_SUCCESS,
    XT60_DISPLAY_CMD_ERROR,
    XT60_DISPLAY_CMD_WAIT,
} xt60_display_cmd_style_t;

typedef struct
{
    float voltage_v;
    float current_a;
    float power_w;
    float uv_threshold_v;
    float oc_threshold_a;
    float op_threshold_w;

    float min_voltage_v;
    float max_current_a;
    float max_power_w;

    uint32_t consumption_mah;
    uint32_t runtime_ms;

    uint8_t uv_enable;
    uint8_t oc_enable;
    uint8_t op_enable;
    uint8_t record_enable;
    uint8_t output_on;
    xt60_display_error_t error;
    xt60_display_cmd_style_t cmd_style;
    char cmd_text[48];
} xt60_display_view_t;

int xt60_display_init(void);
void xt60_display_render(const xt60_display_view_t *view);
void xt60_display_request_flash(xt60_display_flash_t flash, uint32_t duration_ms);
int xt60_display_set_rotated(uint8_t rotated);
uint8_t xt60_display_is_rotated(void);
int xt60_display_rotate_next(void);
void xt60_display_run_pin_diag(void);

#ifdef __cplusplus
}
#endif

#endif

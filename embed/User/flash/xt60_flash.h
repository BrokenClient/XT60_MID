#ifndef XT60_FLASH_H
#define XT60_FLASH_H

#include <rtthread.h>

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
    rt_bool_t display_rotated;
} xt60_flash_config_t;

int xt60_flash_load_config(xt60_flash_config_t *cfg);
int xt60_flash_save_config(const xt60_flash_config_t *cfg);

#endif

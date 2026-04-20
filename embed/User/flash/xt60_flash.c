#include "flash/xt60_flash.h"

#include "ch32v20x.h"

#include <rthw.h>
#include <string.h>

#define XT60_CONFIG_FLASH_ADDR       0x0800FF00UL
#define XT60_CONFIG_FLASH_PAGE_WORDS 64U
#define XT60_CONFIG_MAGIC            0x58435430UL
#define XT60_CONFIG_VERSION          0x0001U

typedef struct
{
    uint32_t magic;
    uint16_t version;
    uint16_t flags;
    uint16_t uv_threshold_centi;
    uint16_t oc_threshold_centi;
    uint16_t op_threshold_centi;
    uint16_t uv_detect_ms;
    uint16_t oc_detect_ms;
    uint16_t op_detect_ms;
    uint16_t checksum;
    uint16_t reserved;
} xt60_persist_config_t;

static uint16_t xt60_flash_float_to_centi(float value)
{
    if (value <= 0.0f)
    {
        return 0U;
    }

    if (value >= 655.35f)
    {
        return 65535U;
    }

    return (uint16_t)(value * 100.0f + 0.5f);
}

static float xt60_flash_centi_to_float(uint16_t value)
{
    return (float)value / 100.0f;
}

static uint16_t xt60_flash_checksum(const xt60_persist_config_t *persist)
{
    const uint16_t *words = (const uint16_t *)persist;
    uint32_t sum = 0U;
    rt_size_t i;
    rt_size_t count;

    if (persist == RT_NULL)
    {
        return 0U;
    }

    count = (sizeof(*persist) / sizeof(uint16_t)) - 2U;
    for (i = 0; i < count; i++)
    {
        sum += words[i];
    }

    return (uint16_t)(0xFFFFU - (sum & 0xFFFFU));
}

static void xt60_flash_export_config(const xt60_flash_config_t *cfg, xt60_persist_config_t *persist)
{
    if ((cfg == RT_NULL) || (persist == RT_NULL))
    {
        return;
    }

    memset(persist, 0, sizeof(*persist));
    persist->magic = XT60_CONFIG_MAGIC;
    persist->version = XT60_CONFIG_VERSION;
    persist->uv_threshold_centi = xt60_flash_float_to_centi(cfg->uv_threshold);
    persist->oc_threshold_centi = xt60_flash_float_to_centi(cfg->oc_threshold);
    persist->op_threshold_centi = xt60_flash_float_to_centi(cfg->op_threshold);
    persist->uv_detect_ms = cfg->uv_detect_ms;
    persist->oc_detect_ms = cfg->oc_detect_ms;
    persist->op_detect_ms = cfg->op_detect_ms;
    if (cfg->uv_enable)
    {
        persist->flags |= 0x01U;
    }
    if (cfg->oc_enable)
    {
        persist->flags |= 0x02U;
    }
    if (cfg->op_enable)
    {
        persist->flags |= 0x04U;
    }
    if (cfg->record_enable)
    {
        persist->flags |= 0x08U;
    }
    if (cfg->display_rotated)
    {
        persist->flags |= 0x10U;
    }
    persist->checksum = xt60_flash_checksum(persist);
}

static int xt60_flash_import_config(const xt60_persist_config_t *persist, xt60_flash_config_t *cfg)
{
    if ((persist == RT_NULL) || (cfg == RT_NULL))
    {
        return -1;
    }

    if ((persist->magic != XT60_CONFIG_MAGIC) ||
        (persist->version != XT60_CONFIG_VERSION))
    {
        return -1;
    }

    if (persist->checksum != xt60_flash_checksum(persist))
    {
        return -1;
    }

    if ((persist->uv_threshold_centi == 0U) ||
        (persist->oc_threshold_centi == 0U) ||
        (persist->op_threshold_centi == 0U) ||
        (persist->uv_detect_ms == 0U) ||
        (persist->oc_detect_ms == 0U) ||
        (persist->op_detect_ms == 0U))
    {
        return -1;
    }

    cfg->uv_enable = (persist->flags & 0x01U) ? RT_TRUE : RT_FALSE;
    cfg->oc_enable = (persist->flags & 0x02U) ? RT_TRUE : RT_FALSE;
    cfg->op_enable = (persist->flags & 0x04U) ? RT_TRUE : RT_FALSE;
    cfg->record_enable = (persist->flags & 0x08U) ? RT_TRUE : RT_FALSE;
    cfg->display_rotated = (persist->flags & 0x10U) ? RT_TRUE : RT_FALSE;
    cfg->uv_threshold = xt60_flash_centi_to_float(persist->uv_threshold_centi);
    cfg->oc_threshold = xt60_flash_centi_to_float(persist->oc_threshold_centi);
    cfg->op_threshold = xt60_flash_centi_to_float(persist->op_threshold_centi);
    cfg->uv_detect_ms = persist->uv_detect_ms;
    cfg->oc_detect_ms = persist->oc_detect_ms;
    cfg->op_detect_ms = persist->op_detect_ms;

    return 0;
}

int xt60_flash_load_config(xt60_flash_config_t *cfg)
{
    return xt60_flash_import_config((const xt60_persist_config_t *)XT60_CONFIG_FLASH_ADDR, cfg);
}

int xt60_flash_save_config(const xt60_flash_config_t *cfg)
{
    xt60_persist_config_t persist;
    uint32_t page_words[XT60_CONFIG_FLASH_PAGE_WORDS];
    rt_base_t level;
    xt60_flash_config_t verify_cfg;

    if (cfg == RT_NULL)
    {
        return -1;
    }

    xt60_flash_export_config(cfg, &persist);
    memset(page_words, 0xFF, sizeof(page_words));
    memcpy(page_words, &persist, sizeof(persist));

    level = rt_hw_interrupt_disable();
    FLASH_Unlock_Fast();
    FLASH_ErasePage_Fast(XT60_CONFIG_FLASH_ADDR);
    FLASH_ProgramPage_Fast(XT60_CONFIG_FLASH_ADDR, page_words);
    FLASH_Lock_Fast();
    rt_hw_interrupt_enable(level);

    if (memcmp((const void *)XT60_CONFIG_FLASH_ADDR, &persist, sizeof(persist)) != 0)
    {
        return -1;
    }

    return xt60_flash_import_config((const xt60_persist_config_t *)XT60_CONFIG_FLASH_ADDR, &verify_cfg);
}

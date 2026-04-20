#include "driver_st7789_interface.h"

#include "ch32v20x.h"
#include <rtthread.h>

#include <stdarg.h>
#include <stdio.h>

#define ST7789_RST_PIN    GPIO_Pin_4
#define ST7789_SCK_PIN    GPIO_Pin_5
#define ST7789_DC_PIN     GPIO_Pin_6
#define ST7789_MOSI_PIN   GPIO_Pin_7
#define ST7789_CS_PIN     GPIO_Pin_1
#define ST7789_SPI_DMA_CH DMA1_Channel3
#define ST7789_SPI_DMA_TC DMA1_FLAG_TC3
#define ST7789_SPI_DMA_GL DMA1_FLAG_GL3

static void st7789_interface_gpio_clock_enable(void)
{
    RCC_AHBPeriphClockCmd(RCC_AHBPeriph_DMA1, ENABLE);
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA |
                           RCC_APB2Periph_GPIOB |
                           RCC_APB2Periph_AFIO |
                           RCC_APB2Periph_SPI1,
                           ENABLE);
}

static void st7789_interface_write_cs(BitAction value)
{
    GPIO_WriteBit(GPIOB, ST7789_CS_PIN, value);
}

static void st7789_interface_spi_wait_idle(void)
{
    while (SPI_I2S_GetFlagStatus(SPI1, SPI_I2S_FLAG_TXE) == RESET)
    {
    }
    while (SPI_I2S_GetFlagStatus(SPI1, SPI_I2S_FLAG_BSY) != RESET)
    {
    }
}

uint8_t st7789_interface_spi_init(void)
{
    DMA_InitTypeDef dma = {0};
    GPIO_InitTypeDef gpio = {0};
    SPI_InitTypeDef spi = {0};

    st7789_interface_gpio_clock_enable();

    gpio.GPIO_Pin = ST7789_SCK_PIN | ST7789_MOSI_PIN;
    gpio.GPIO_Mode = GPIO_Mode_AF_PP;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOA, &gpio);

    gpio.GPIO_Pin = ST7789_CS_PIN;
    gpio.GPIO_Mode = GPIO_Mode_Out_PP;
    GPIO_Init(GPIOB, &gpio);
    st7789_interface_write_cs(Bit_SET);

    SPI_I2S_DeInit(SPI1);
    spi.SPI_Direction = SPI_Direction_1Line_Tx;
    spi.SPI_Mode = SPI_Mode_Master;
    spi.SPI_DataSize = SPI_DataSize_8b;
    spi.SPI_CPOL = SPI_CPOL_Low;
    spi.SPI_CPHA = SPI_CPHA_1Edge;
    spi.SPI_NSS = SPI_NSS_Soft;
    spi.SPI_BaudRatePrescaler = SPI_BaudRatePrescaler_2;
    spi.SPI_FirstBit = SPI_FirstBit_MSB;
    spi.SPI_CRCPolynomial = 7;
    SPI_Init(SPI1, &spi);
    SPI_NSSInternalSoftwareConfig(SPI1, SPI_NSSInternalSoft_Set);
    SPI_Cmd(SPI1, ENABLE);

    DMA_DeInit(ST7789_SPI_DMA_CH);
    dma.DMA_PeripheralBaseAddr = (uint32_t)&SPI1->DATAR;
    dma.DMA_MemoryBaseAddr = 0U;
    dma.DMA_DIR = DMA_DIR_PeripheralDST;
    dma.DMA_BufferSize = 0U;
    dma.DMA_PeripheralInc = DMA_PeripheralInc_Disable;
    dma.DMA_MemoryInc = DMA_MemoryInc_Enable;
    dma.DMA_PeripheralDataSize = DMA_PeripheralDataSize_Byte;
    dma.DMA_MemoryDataSize = DMA_MemoryDataSize_Byte;
    dma.DMA_Mode = DMA_Mode_Normal;
    dma.DMA_Priority = DMA_Priority_VeryHigh;
    dma.DMA_M2M = DMA_M2M_Disable;
    DMA_Init(ST7789_SPI_DMA_CH, &dma);
    DMA_Cmd(ST7789_SPI_DMA_CH, DISABLE);
    SPI_I2S_DMACmd(SPI1, SPI_I2S_DMAReq_Tx, DISABLE);

    return 0;
}

uint8_t st7789_interface_spi_deinit(void)
{
    SPI_I2S_DMACmd(SPI1, SPI_I2S_DMAReq_Tx, DISABLE);
    DMA_Cmd(ST7789_SPI_DMA_CH, DISABLE);
    SPI_Cmd(SPI1, DISABLE);
    st7789_interface_write_cs(Bit_SET);

    return 0;
}

uint8_t st7789_interface_spi_write_cmd(uint8_t *buf, uint16_t len)
{
    if ((buf == RT_NULL) || (len == 0))
    {
        return 1;
    }

    st7789_interface_spi_wait_idle();
    st7789_interface_write_cs(Bit_RESET);
    DMA_Cmd(ST7789_SPI_DMA_CH, DISABLE);
    DMA_ClearFlag(ST7789_SPI_DMA_GL);
    ST7789_SPI_DMA_CH->MADDR = (uint32_t)buf;
    DMA_SetCurrDataCounter(ST7789_SPI_DMA_CH, len);
    SPI_I2S_DMACmd(SPI1, SPI_I2S_DMAReq_Tx, ENABLE);
    DMA_Cmd(ST7789_SPI_DMA_CH, ENABLE);

    while (DMA_GetFlagStatus(ST7789_SPI_DMA_TC) == RESET)
    {
    }

    DMA_Cmd(ST7789_SPI_DMA_CH, DISABLE);
    SPI_I2S_DMACmd(SPI1, SPI_I2S_DMAReq_Tx, DISABLE);
    DMA_ClearFlag(ST7789_SPI_DMA_GL);
    st7789_interface_spi_wait_idle();

    st7789_interface_write_cs(Bit_SET);

    return 0;
}

void st7789_interface_delay_ms(uint32_t ms)
{
    rt_thread_mdelay(ms);
}

void st7789_interface_debug_print(const char *const fmt, ...)
{
    va_list args;
    char buffer[128];

    va_start(args, fmt);
    vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);

    rt_kprintf("%s", buffer);
}

uint8_t st7789_interface_cmd_data_gpio_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    st7789_interface_gpio_clock_enable();

    gpio.GPIO_Pin = ST7789_DC_PIN;
    gpio.GPIO_Mode = GPIO_Mode_Out_PP;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOA, &gpio);
    GPIO_WriteBit(GPIOA, ST7789_DC_PIN, Bit_SET);

    return 0;
}

uint8_t st7789_interface_cmd_data_gpio_deinit(void)
{
    return 0;
}

uint8_t st7789_interface_cmd_data_gpio_write(uint8_t value)
{
    GPIO_WriteBit(GPIOA, ST7789_DC_PIN, value ? Bit_SET : Bit_RESET);

    return 0;
}

uint8_t st7789_interface_reset_gpio_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    st7789_interface_gpio_clock_enable();

    gpio.GPIO_Pin = ST7789_RST_PIN;
    gpio.GPIO_Mode = GPIO_Mode_Out_PP;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOA, &gpio);
    GPIO_WriteBit(GPIOA, ST7789_RST_PIN, Bit_SET);

    return 0;
}

uint8_t st7789_interface_reset_gpio_deinit(void)
{
    return 0;
}

uint8_t st7789_interface_reset_gpio_write(uint8_t value)
{
    GPIO_WriteBit(GPIOA, ST7789_RST_PIN, value ? Bit_SET : Bit_RESET);

    return 0;
}

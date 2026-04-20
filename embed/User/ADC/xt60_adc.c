#include "ADC/xt60_adc.h"

#include "ch32v20x.h"
#include "config.h"
#include <rtthread.h>

/* Pin mapping from hardware/pinout.md */
#define XT60_VOL_ADC_PIN             GPIO_Pin_1  /* PA1 ADC_IN1 */
#define XT60_CUR_ADC_PIN             GPIO_Pin_2  /* PA2 ADC_IN2 */

#define XT60_ADC_DMA_CHANNEL         DMA1_Channel1
#define XT60_ADC_DMA_SAMPLES         2U

/* ADC-to-physical conversion. Tune these by board calibration if needed. */
#define XT60_ADC_MAX_RAW             4095.0f
#define XT60_VOLTAGE_DIV_RATIO       ((XT60_VOLTAGE_SAMPLE_R_UP_OHM + XT60_VOLTAGE_SAMPLE_R_DOWN_OHM) / XT60_VOLTAGE_SAMPLE_R_UP_OHM)
#define XT60_CURRENT_GAIN_A_PER_V    (1.0f / (XT60_CURRENT_SHUNT_OHM * XT60_CURRENT_AMP_GAIN))
#define XT60_CURRENT_FILTER_TAPS     32U

static volatile rt_uint16_t g_adc_dma_buf[XT60_ADC_DMA_SAMPLES];
static rt_uint16_t g_current_filter_buf[XT60_CURRENT_FILTER_TAPS];
static rt_uint32_t g_current_filter_sum = 0U;
static rt_uint8_t g_current_filter_index = 0U;
static rt_uint8_t g_current_filter_count = 0U;

static float raw_to_adc_voltage(rt_uint16_t raw)
{
    return ((float)raw / XT60_ADC_MAX_RAW) * XT60_ADC_REF_V;
}

static float raw_to_voltage(rt_uint16_t raw)
{
    float v_adc = raw_to_adc_voltage(raw);

    return v_adc * XT60_VOLTAGE_DIV_RATIO;
}

static float raw_to_current(rt_uint16_t raw)
{
    float v_adc = raw_to_adc_voltage(raw);
    float current = v_adc * XT60_CURRENT_GAIN_A_PER_V;

    if (current < XT60_CURRENT_DEAD_BAND_A)
    {
        return 0.0f;
    }

    return current;
}

static rt_uint16_t xt60_adc_current_filter_push(rt_uint16_t raw)
{
    if (g_current_filter_count < XT60_CURRENT_FILTER_TAPS)
    {
        g_current_filter_buf[g_current_filter_index] = raw;
        g_current_filter_sum += raw;
        g_current_filter_count++;
    }
    else
    {
        g_current_filter_sum -= g_current_filter_buf[g_current_filter_index];
        g_current_filter_buf[g_current_filter_index] = raw;
        g_current_filter_sum += raw;
    }

    g_current_filter_index++;
    if (g_current_filter_index >= XT60_CURRENT_FILTER_TAPS)
    {
        g_current_filter_index = 0U;
    }

    return (rt_uint16_t)((g_current_filter_sum + (g_current_filter_count / 2U)) / g_current_filter_count);
}
void xt60_adc_init(void)
{
    GPIO_InitTypeDef gpio = {0};
    ADC_InitTypeDef adc = {0};
    DMA_InitTypeDef dma = {0};

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_ADC1, ENABLE);
    RCC_AHBPeriphClockCmd(RCC_AHBPeriph_DMA1, ENABLE);

    gpio.GPIO_Pin = XT60_VOL_ADC_PIN | XT60_CUR_ADC_PIN;
    gpio.GPIO_Mode = GPIO_Mode_AIN;
    GPIO_Init(GPIOA, &gpio);

    RCC_ADCCLKConfig(RCC_PCLK2_Div8);

    DMA_DeInit(XT60_ADC_DMA_CHANNEL);
    dma.DMA_PeripheralBaseAddr = (uint32_t)&ADC1->RDATAR;
    dma.DMA_MemoryBaseAddr = (uint32_t)g_adc_dma_buf;
    dma.DMA_DIR = DMA_DIR_PeripheralSRC;
    dma.DMA_BufferSize = XT60_ADC_DMA_SAMPLES;
    dma.DMA_PeripheralInc = DMA_PeripheralInc_Disable;
    dma.DMA_MemoryInc = DMA_MemoryInc_Enable;
    dma.DMA_PeripheralDataSize = DMA_PeripheralDataSize_HalfWord;
    dma.DMA_MemoryDataSize = DMA_MemoryDataSize_HalfWord;
    dma.DMA_Mode = DMA_Mode_Circular;
    dma.DMA_Priority = DMA_Priority_VeryHigh;
    dma.DMA_M2M = DMA_M2M_Disable;
    DMA_Init(XT60_ADC_DMA_CHANNEL, &dma);

    ADC_DeInit(ADC1);
    adc.ADC_Mode = ADC_Mode_Independent;
    adc.ADC_ScanConvMode = ENABLE;
    adc.ADC_ContinuousConvMode = ENABLE;
    adc.ADC_ExternalTrigConv = ADC_ExternalTrigConv_None;
    adc.ADC_DataAlign = ADC_DataAlign_Right;
    adc.ADC_NbrOfChannel = XT60_ADC_DMA_SAMPLES;
    adc.ADC_OutputBuffer = ADC_OutputBuffer_Disable;
    adc.ADC_Pga = ADC_Pga_1;
    ADC_Init(ADC1, &adc);
    ADC_RegularChannelConfig(ADC1, ADC_Channel_1, 1, ADC_SampleTime_239Cycles5);
    ADC_RegularChannelConfig(ADC1, ADC_Channel_2, 2, ADC_SampleTime_239Cycles5);
    ADC_DMACmd(ADC1, ENABLE);
    ADC_Cmd(ADC1, ENABLE);

    ADC_ResetCalibration(ADC1);
    while (ADC_GetResetCalibrationStatus(ADC1))
    {
    }
    ADC_StartCalibration(ADC1);
    while (ADC_GetCalibrationStatus(ADC1))
    {
    }

    DMA_Cmd(XT60_ADC_DMA_CHANNEL, ENABLE);
    ADC_SoftwareStartConvCmd(ADC1, ENABLE);
}

void xt60_adc_read(xt60_adc_sample_t *sample)
{
    rt_uint16_t raw_v;
    rt_uint16_t raw_i;

    if (sample == RT_NULL)
    {
        return;
    }

    raw_v = g_adc_dma_buf[0];
    raw_i = xt60_adc_current_filter_push(g_adc_dma_buf[1]);

    sample->voltage_v = raw_to_voltage(raw_v);
    sample->current_a = raw_to_current(raw_i);
    sample->power_w = sample->voltage_v * sample->current_a;
}

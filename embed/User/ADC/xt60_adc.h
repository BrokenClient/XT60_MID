#ifndef XT60_ADC_H
#define XT60_ADC_H

#include <rtthread.h>

typedef struct
{
    float voltage_v;
    float current_a;
    float power_w;
} xt60_adc_sample_t;

void xt60_adc_init(void);
void xt60_adc_read(xt60_adc_sample_t *sample);

#endif

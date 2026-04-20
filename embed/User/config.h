/**
 * @author: BC
 * @date: 26/03/14
 * @lastEditTime: 26/04/19
 * @description: 
 * @note: 
 * @version: 0.1.0
 */
#ifndef XT60_CONFIG_H
#define XT60_CONFIG_H

#define XT60_DEFAULT_BIND_UP          "ArrowUP"
#define XT60_DEFAULT_BIND_DOWN        "ArrowDown"
#define XT60_DEFAULT_BIND_TOG         "tab"

#define XT60_DEFAULT_UV_ENABLE        1
#define XT60_DEFAULT_UV_THRESHOLD     10.8f
#define XT60_DEFAULT_UV_DT_MS         200

#define XT60_DEFAULT_OC_ENABLE        0
#define XT60_DEFAULT_OC_THRESHOLD     10.0f
#define XT60_DEFAULT_OC_DT_MS         200

#define XT60_DEFAULT_OP_ENABLE        0
#define XT60_DEFAULT_OP_THRESHOLD     120.0f
#define XT60_DEFAULT_OP_DT_MS         200

#define XT60_DEFAULT_RECORD_ENABLE    0
#define XT60_DEFAULT_DISPLAY_ROTATED  1

#define XT60_ADC_REF_V                3.0f

#define XT60_VOLTAGE_SAMPLE_R_UP_OHM   10000.0f
#define XT60_VOLTAGE_SAMPLE_R_DOWN_OHM 49900.0f

#define XT60_CURRENT_SHUNT_OHM        0.016f
#define XT60_CURRENT_AMP_GAIN         20.0f
#define XT60_CURRENT_DEAD_BAND_A      0.03f

#endif

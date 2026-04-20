/********************************** (C) COPYRIGHT *******************************
 * File Name          : main.c
 * Description        : XT60 tools entrypoint.
 *******************************************************************************/
#include "ch32v20x.h"
#include "app/xt60_app.h"
#include "display/xt60_display.h"
#include "test/uart_diag_test.h"

int main(void)
{
    SystemCoreClockUpdate();

#if XT60_LCD_PIN_DIAG_MODE
    xt60_display_run_pin_diag();
    return 0;
#elif XT60_UART_DIAG_MODE
    xt60_uart_diag_run();
    return 0;
#else
    return xt60_app_run();
#endif
}

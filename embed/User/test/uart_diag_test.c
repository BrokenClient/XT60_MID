#include "uart_diag_test.h"

#include "ch32v20x.h"
#include <rtthread.h>

static void xt60_uart_diag_gpio_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_USART1 | RCC_APB2Periph_GPIOA, ENABLE);

    gpio.GPIO_Pin = GPIO_Pin_9;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    gpio.GPIO_Mode = GPIO_Mode_AF_PP;
    GPIO_Init(GPIOA, &gpio);

    gpio.GPIO_Pin = GPIO_Pin_10;
    gpio.GPIO_Mode = GPIO_Mode_IN_FLOATING;
    GPIO_Init(GPIOA, &gpio);
}

static void xt60_uart_diag_usart_init(void)
{
    USART_InitTypeDef usart = {0};

    xt60_uart_diag_gpio_init();
    USART_DeInit(USART1);

    usart.USART_BaudRate = 115200;
    usart.USART_WordLength = USART_WordLength_8b;
    usart.USART_StopBits = USART_StopBits_1;
    usart.USART_Parity = USART_Parity_No;
    usart.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
    usart.USART_Mode = USART_Mode_Tx | USART_Mode_Rx;
    USART_Init(USART1, &usart);
    USART_Cmd(USART1, ENABLE);
}

static void xt60_uart_diag_putc(char c)
{
    while (USART_GetFlagStatus(USART1, USART_FLAG_TXE) == RESET)
    {
    }

    USART_SendData(USART1, (uint16_t)c);
}

static void xt60_uart_diag_write(const char *text)
{
    if (text == RT_NULL)
    {
        return;
    }

    while (*text != '\0')
    {
        if (*text == '\n')
        {
            xt60_uart_diag_putc('\r');
        }

        xt60_uart_diag_putc(*text);
        text++;
    }

    while (USART_GetFlagStatus(USART1, USART_FLAG_TC) == RESET)
    {
    }
}

void xt60_uart_diag_run(void)
{
    uint32_t counter = 0;
    char line[64];

    xt60_uart_diag_usart_init();
    rt_thread_mdelay(50);
    xt60_uart_diag_write("\n[UART_DIAG] USART1 raw test start\n");
    xt60_uart_diag_write("[UART_DIAG] pins: PA9=TX, PA10=RX, baud=115200 8N1\n");

    while (1)
    {
        rt_snprintf(line, sizeof(line), "[UART_DIAG] tick=%lu\n", (unsigned long)counter++);
        xt60_uart_diag_write(line);
        rt_thread_mdelay(500);
    }
}

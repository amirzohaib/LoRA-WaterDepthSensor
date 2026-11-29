#include "main.h"
#include "driver_usart.h"

uint8_t pdata;

void Error_Handler(void)
{
    for (;;)
    {
    }
}

int main(void)
{
    static const uint8_t message[] = "FLASH TEST OK - STM32 is running\r\n";

    HAL_Init();
    SystemClock_Config();
    UsartInit(9600);

    for (;;)
    {
        if (HAL_UART_Transmit(&husart, (uint8_t *)message,
                              sizeof(message) - 1U, 1000U) != HAL_OK)
        {
            Error_Handler();
        }
        HAL_Delay(1000U);
    }
}

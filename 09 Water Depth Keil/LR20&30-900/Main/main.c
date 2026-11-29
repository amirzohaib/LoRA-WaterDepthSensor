#include <stdio.h>
#include <stdbool.h>
#include <string.h>

#include "main.h"
#include "driver_usart.h"
#include "driver_spi.h"
#include "driver_timer.h"
#include "driver_key.h"
#include "UserConfig.h"
#include "sx126x.h"

uint8_t DataLen = 0;
uint8_t pdata = 0;

#if defined(WATER_DEPTH_MASTER)
static uint32_t lastSendTime;

static void WaterLevelAdcInit(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_ADC1_CLK_ENABLE();

    gpio.Pin = GPIO_PIN_0;
    gpio.Mode = GPIO_MODE_ANALOG;
    HAL_GPIO_Init(GPIOB, &gpio);

    RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_ADCPRE) | RCC_CFGR_ADCPRE_DIV6;

    ADC1->CR1 = 0;
    ADC1->CR2 = ADC_CR2_ADON | ADC_CR2_EXTSEL | ADC_CR2_EXTTRIG;
    ADC1->SMPR2 = (ADC1->SMPR2 & ~(7UL << 24)) | (7UL << 24);
    ADC1->SQR1 = 0;
    ADC1->SQR3 = 8;

    HAL_Delay(1);
    ADC1->CR2 |= ADC_CR2_RSTCAL;
    while ((ADC1->CR2 & ADC_CR2_RSTCAL) != 0)
    {
    }
    ADC1->CR2 |= ADC_CR2_CAL;
    while ((ADC1->CR2 & ADC_CR2_CAL) != 0)
    {
    }
}

static bool ReadWaterLevelAdc(uint16_t *result)
{
    uint32_t total = 0;

    for (uint8_t sample = 0; sample < 16; ++sample)
    {
        ADC1->SR = 0;
        ADC1->CR2 |= ADC_CR2_SWSTART;
        uint32_t conversionStart = HAL_GetTick();
        while ((ADC1->SR & ADC_SR_EOC) == 0)
        {
            if ((uint32_t)(HAL_GetTick() - conversionStart) >= 100U)
            {
                return false;
            }
        }
        total += (uint16_t)ADC1->DR;
        HAL_Delay(5);
    }

    *result = (uint16_t)(total / 16);
    return true;
}

static uint32_t AdcToMillivolts(uint16_t adc)
{
    return ((uint32_t)adc * ADC_REFERENCE_MV + ADC_MAX_COUNTS / 2)
           / ADC_MAX_COUNTS;
}

static uint32_t MillivoltsToDepthMm(uint32_t millivolts)
{
    uint32_t voltageSpan =
        SENSOR_FULL_SCALE_OUTPUT_MV - SENSOR_ZERO_OUTPUT_MV;

    if (millivolts <= SENSOR_ZERO_OUTPUT_MV)
    {
        return 0;
    }
    if (millivolts >= SENSOR_FULL_SCALE_OUTPUT_MV)
    {
        return SENSOR_RANGE_MM;
    }

    return ((millivolts - SENSOR_ZERO_OUTPUT_MV) * SENSOR_RANGE_MM
            + voltageSpan / 2) / voltageSpan;
}

static void SendWaterDepth(void)
{
    uint16_t adc;
    if (!ReadWaterLevelAdc(&adc))
    {
        printf("Error: ADC conversion timed out\r\n");
        return;
    }

    uint32_t millivolts = AdcToMillivolts(adc);
    uint32_t depthMm = MillivoltsToDepthMm(millivolts);
    char frame[20];
    int length = snprintf(frame, sizeof(frame), "D=%lu\n",
                          (unsigned long)depthMm);

    if (length <= 0 || (size_t)length >= sizeof(frame))
    {
        printf("Error: could not format depth frame\r\n");
        return;
    }

    if (!LoraDataSend((uint8_t *)frame, (uint8_t)length))
    {
        printf("Error: LoRa transmission could not be started\r\n");
        return;
    }
    printf("Started depth TX: %lu mm; ADC=%u, input=%lu mV\r\n",
           (unsigned long)depthMm, adc, (unsigned long)millivolts);
}
#endif

static void ConsoleWrite(const char *message)
{
    uint16_t length = (uint16_t)strlen(message);
    if (HAL_UART_Transmit(&husart, (uint8_t *)message, length, 1000) != HAL_OK)
    {
        Error_Handler();
    }
}

static void EarlyConsoleInit(void)
{
    uint32_t pinConfig;

    RCC->APB2ENR |= RCC_APB2ENR_IOPAEN | RCC_APB2ENR_USART1EN;
    pinConfig = GPIOA->CRH;
    pinConfig &= ~(0x0FU << 4);
    pinConfig |= (0x0BU << 4);
    GPIOA->CRH = pinConfig;

    USART1->CR1 = 0;
    USART1->CR2 = 0;
    USART1->CR3 = 0;
    USART1->BRR = 833U;
    USART1->CR1 = USART_CR1_TE | USART_CR1_UE;
}

static bool EarlyConsoleWrite(const char *message)
{
    while (*message != '\0')
    {
        volatile uint32_t timeout = 1000000U;
        while ((USART1->SR & USART_SR_TXE) == 0U && timeout > 0U)
        {
            --timeout;
        }
        if (timeout == 0U)
        {
            return false;
        }
        USART1->DR = (uint8_t)*message++;
    }

    volatile uint32_t timeout = 1000000U;
    while ((USART1->SR & USART_SR_TC) == 0U && timeout > 0U)
    {
        --timeout;
    }
    return timeout != 0U;
}

void EarlyResetConsoleMarker(void)
{
    EarlyConsoleInit();
    (void)EarlyConsoleWrite("[RESET] reset handler reached; C runtime not started\r\n");
}

void EarlyFaultMarker(const char *message)
{
    (void)EarlyConsoleWrite(message);
}

static void EarlyFaultHex(const char *label, uint32_t value)
{
    static const char digits[] = "0123456789ABCDEF";
    char message[32];
    uint8_t index = 0;
    uint8_t nibble;

    while (label[index] != '\0' && index < 12U)
    {
        message[index] = label[index];
        ++index;
    }

    message[index++] = ':';
    message[index++] = ' ';
    message[index++] = '0';
    message[index++] = 'x';
    for (nibble = 0; nibble < 8U; ++nibble)
    {
        uint8_t shift = (uint8_t)(28U - 4U * nibble);
        message[index++] = digits[(value >> shift) & 0x0FU];
    }
    message[index++] = '\r';
    message[index++] = '\n';
    message[index] = '\0';
    (void)EarlyConsoleWrite(message);
}

void HardFaultReport(uint32_t *stackFrame)
{
    EarlyFaultMarker("[FAULT] HardFault details\r\n");
    EarlyFaultHex("CFSR", SCB->CFSR);
    EarlyFaultHex("HFSR", SCB->HFSR);
    EarlyFaultHex("DFSR", SCB->DFSR);
    EarlyFaultHex("MMFAR", SCB->MMFAR);
    EarlyFaultHex("BFAR", SCB->BFAR);

    if (stackFrame != NULL)
    {
        EarlyFaultHex("Stacked PC", stackFrame[6]);
        EarlyFaultHex("Stacked LR", stackFrame[5]);
        EarlyFaultHex("Stacked xPSR", stackFrame[7]);
    }

    for (;;)
    {
    }
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart == &husart)
    {
        pdata = 0;
        if (HAL_UART_Receive_IT(&husart, &pdata, sizeof(pdata)) != HAL_OK)
        {
            Error_Handler();
        }
    }
}

int main(void)
{
    EarlyConsoleInit();
    (void)EarlyConsoleWrite("[EARLY] entered main; reset-clock UART active\r\n");

    HAL_Init();
    SystemClock_Config();

    UsartInit(9600);
    ConsoleWrite("[BOOT] HAL and system clock initialized\r\n");
    ConsoleWrite("\r\n[BOOT] UART initialized\r\n");
    TimerInit();
    ConsoleWrite("[BOOT] timer initialized\r\n");
    SPI_Init();
    ConsoleWrite("[BOOT] SPI initialized\r\n");
    gpio_init();
    ConsoleWrite("[BOOT] radio GPIO initialized\r\n");
    ConsoleWrite(HAL_GPIO_ReadPin(LCC68_BUSY_PORT, LCC68_BUSY_PIN) == GPIO_PIN_SET
                     ? "[BOOT] radio BUSY pin is HIGH before reset\r\n"
                     : "[BOOT] radio BUSY pin is LOW before reset\r\n");

    ConsoleWrite("[BOOT] initializing LoRa radio\r\n");
    if (!LoraInit())
    {
        ConsoleWrite("[BOOT] radio initialization failed; halted\r\n");
        for (;;)
        {
            HAL_Delay(1000U);
        }
    }
    ConsoleWrite("[BOOT] LoRa radio initialized\r\n");
    DIO1_Init();
    ConsoleWrite("[BOOT] radio interrupt initialized\r\n");

    printf("\r\nLR30 water-depth firmware\r\n");
    printf("LoRa frequency: %lu Hz\r\n", (unsigned long)LORA_FRE);

#if defined(WATER_DEPTH_MASTER)
    WaterLevelAdcInit();
    printf("Role: water-depth sender; ADC input: PB0 / ADC1_IN8\r\n");
    lastSendTime = HAL_GetTick() - SEND_INTERVAL_MS;
#else
    printf("Role: water-depth receiver; waiting for readings\r\n");
#endif

    for (;;)
    {
        DX_Lora_RadioIrqProcess();

#if defined(WATER_DEPTH_MASTER)
        if ((uint32_t)(HAL_GetTick() - lastSendTime) >= SEND_INTERVAL_MS)
        {
            lastSendTime = HAL_GetTick();
            SendWaterDepth();
        }
#endif
    }
}

void Error_Handler(void)
{
    __disable_irq();
    for (;;)
    {
    }
}

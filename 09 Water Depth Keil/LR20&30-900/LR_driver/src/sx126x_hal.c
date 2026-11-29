#include <sx126x_hal.h>
#include "driver_usart.h"
#include "driver_spi.h"
#include "driver_key.h"
#include "driver_timer.h"
#include "driver_gpio.h"
#include "UserConfig.h"
#include "stm32f1xx_hal_gpio.h"
#include "sx126x.h"

#define SX126X_BUSY_TIMEOUT_MS 1000U

static bool WaitUntilRadioReady(const char *timeoutMessage)
{
    uint32_t start = HAL_GetTick();

    while (sx126x_get_busy() != 0)
    {
        if ((uint32_t)(HAL_GetTick() - start) >= SX126X_BUSY_TIMEOUT_MS)
        {
            Usart_DebugWrite(timeoutMessage);
            Usart_DebugStatus("RADIO BUSY pin (1=high)",
                              (uint32_t)sx126x_get_busy());
            return false;
        }
    }

    return true;
}

sx126x_hal_status_t sx126x_hal_write(const void *context, const uint8_t *command, const uint16_t command_length,const uint8_t *data, const uint16_t data_length)
{
    HAL_StatusTypeDef spiStatus;

    if (!WaitUntilRadioReady("[RADIO] BUSY timeout before SPI write\r\n"))
    {
        return SX126X_HAL_STATUS_ERROR;
    }

    HAL_GPIO_WritePin(LCC68_NSS_PORT, LCC68_NSS_PIN, GPIO_PIN_RESET);
    if (command_length > 0)
    {
        spiStatus = SPI_WriteBytes((uint8_t *)command, command_length);
        if (spiStatus != HAL_OK)
        {
            HAL_GPIO_WritePin(LCC68_NSS_PORT, LCC68_NSS_PIN, GPIO_PIN_SET);
            Usart_DebugStatus("[RADIO] SPI command write", (uint32_t)spiStatus);
            return SX126X_HAL_STATUS_ERROR;
        }
    }

    if (!WaitUntilRadioReady("[RADIO] BUSY timeout after SPI command\r\n"))
    {
        HAL_GPIO_WritePin(LCC68_NSS_PORT, LCC68_NSS_PIN, GPIO_PIN_SET);
        return SX126X_HAL_STATUS_ERROR;
    }

    if (data_length > 0)
    {
        spiStatus = SPI_WriteBytes((uint8_t *)data, data_length);
        if (spiStatus != HAL_OK)
        {
            HAL_GPIO_WritePin(LCC68_NSS_PORT, LCC68_NSS_PIN, GPIO_PIN_SET);
            Usart_DebugStatus("[RADIO] SPI data write", (uint32_t)spiStatus);
            return SX126X_HAL_STATUS_ERROR;
        }
    }

    HAL_GPIO_WritePin(LCC68_NSS_PORT, LCC68_NSS_PIN, GPIO_PIN_SET);
    return SX126X_HAL_STATUS_OK;
}

sx126x_hal_status_t sx126x_hal_read(const void *context, const uint8_t *command, const uint16_t command_length,uint8_t *data, const uint16_t data_length)
{
    HAL_StatusTypeDef spiStatus;

    if (!WaitUntilRadioReady("[RADIO] BUSY timeout before SPI read\r\n"))
    {
        return SX126X_HAL_STATUS_ERROR;
    }

    HAL_GPIO_WritePin(LCC68_NSS_PORT, LCC68_NSS_PIN, GPIO_PIN_RESET);
    if (command_length > 0)
    {
        spiStatus = SPI_WriteBytes((uint8_t *)command, command_length);
        if (spiStatus != HAL_OK)
        {
            HAL_GPIO_WritePin(LCC68_NSS_PORT, LCC68_NSS_PIN, GPIO_PIN_SET);
            Usart_DebugStatus("[RADIO] SPI read command", (uint32_t)spiStatus);
            return SX126X_HAL_STATUS_ERROR;
        }
    }

    if (!WaitUntilRadioReady("[RADIO] BUSY timeout after read command\r\n"))
    {
        HAL_GPIO_WritePin(LCC68_NSS_PORT, LCC68_NSS_PIN, GPIO_PIN_SET);
        return SX126X_HAL_STATUS_ERROR;
    }

    if (data_length > 0)
    {
        spiStatus = SPI_ReadBytes(data, data_length);
        if (spiStatus != HAL_OK)
        {
            HAL_GPIO_WritePin(LCC68_NSS_PORT, LCC68_NSS_PIN, GPIO_PIN_SET);
            Usart_DebugStatus("[RADIO] SPI data read", (uint32_t)spiStatus);
            return SX126X_HAL_STATUS_ERROR;
        }
    }

    HAL_GPIO_WritePin(LCC68_NSS_PORT, LCC68_NSS_PIN, GPIO_PIN_SET);
    return SX126X_HAL_STATUS_OK;
}

sx126x_hal_status_t sx126x_hal_reset(const void *context)
{
    Usart_DebugWrite("[RADIO] pulsing reset pin\r\n");
    HAL_GPIO_WritePin(LCC68_NRST_PORT, LCC68_NRST_PIN, GPIO_PIN_SET);
    ms_timer_delay(20);
    HAL_GPIO_WritePin(LCC68_NRST_PORT, LCC68_NRST_PIN, GPIO_PIN_RESET);
    ms_timer_delay(50);
    HAL_GPIO_WritePin(LCC68_NRST_PORT, LCC68_NRST_PIN, GPIO_PIN_SET);
    ms_timer_delay(20);
    if (!WaitUntilRadioReady("[RADIO] BUSY timeout after reset\r\n"))
    {
        return SX126X_HAL_STATUS_ERROR;
    }

    Usart_DebugWrite("[RADIO] reset complete; BUSY is low\r\n");
    return SX126X_HAL_STATUS_OK;
}

sx126x_hal_status_t sx126x_hal_wakeup(const void* context)
{
    uint8_t data[] = {0xC0, 0x00};
    HAL_StatusTypeDef spiStatus;

    Usart_DebugWrite("[RADIO] wakeup: waiting for BUSY low\r\n");
    if (!WaitUntilRadioReady("[RADIO] BUSY timeout before wakeup\r\n"))
    {
        return SX126X_HAL_STATUS_ERROR;
    }

    HAL_GPIO_WritePin(LCC68_NSS_PORT, LCC68_NSS_PIN, GPIO_PIN_RESET);
    spiStatus = SPI_WriteBytes(data, sizeof(data));
    HAL_GPIO_WritePin(LCC68_NSS_PORT, LCC68_NSS_PIN, GPIO_PIN_SET);
    if (spiStatus != HAL_OK)
    {
        Usart_DebugStatus("[RADIO] SPI wakeup", (uint32_t)spiStatus);
        return SX126X_HAL_STATUS_ERROR;
    }

    Usart_DebugWrite("[RADIO] wakeup command sent\r\n");
    return SX126X_HAL_STATUS_OK;
}

int sx126x_get_busy(void)
{
	return HAL_GPIO_ReadPin(LCC68_BUSY_PORT,LCC68_BUSY_PIN);
}



#include "UserConfig.h"
#include "driver_gpio.h"
#include "driver_key.h"
#include "driver_spi.h"
#include "driver_timer.h"
#include "driver_usart.h"
#include "main.h"
#include "sx126x.h"
#include "sx126x_hal.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static volatile uint8_t g_lora_test_rxs;
static volatile uint8_t g_lora_tx_done;

volatile uint8_t IrqFired = false;
sx126x_rx_buffer_status_t offset = {0};
sx126x_pkt_status_lora_t RadioPktStatus;
sx126x_irq_mask_t radioFlag = 0;

static volatile RadioOperatingModes_t OperatingMode;
void LoraOpenRXMode(uint8_t Timerout);

void gpio_init(void) {

  // 定义GPIO的结构体变量
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  // 使能LED的GPIO对应的时钟
  __HAL_RCC_GPIOA_CLK_ENABLE();

  GPIO_InitStruct.Pin = LCC68_BUSY_PIN;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;

  // 初始化引脚配置
  HAL_GPIO_Init(LCC68_BUSY_PORT, &GPIO_InitStruct);
  ms_timer_delay(20);

  GPIO_InitStruct.Pin =
      LCC68_NRST_PIN | LCC68_RXEN_PIN | LCC68_TXEN_PIN; // 选择LED的引脚
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;           // 设置为推挽输出模式
  GPIO_InitStruct.Pull = GPIO_PULLUP;                   // 默认上拉
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;         // 引脚输出速度设置为慢

  // 初始化引脚配置
  HAL_GPIO_Init(LCC68_NRST_PORT, &GPIO_InitStruct);
  HAL_GPIO_WritePin(LCC68_NRST_PORT, LCC68_NRST_PIN, GPIO_PIN_SET);
  HAL_GPIO_WritePin(LCC68_NRST_PORT, LCC68_RXEN_PIN, GPIO_PIN_SET);
  HAL_GPIO_WritePin(LCC68_NRST_PORT, LCC68_TXEN_PIN, GPIO_PIN_SET);

  ms_timer_delay(20);
}

void SetTxHz(uint16_t HZ) { sx126x_set_rf_freq(NULL, HZ * 1000000); }

RadioOperatingModes_t sx1262GetOperatingMode(void) { return OperatingMode; }

void sx1262SetOperatingMode(RadioOperatingModes_t mode) {
  OperatingMode = mode;
}

void RxEn(void) {

  HAL_GPIO_WritePin(LCC68_RXEN_PORT, LCC68_RXEN_PIN, GPIO_PIN_SET);
  HAL_GPIO_WritePin(LCC68_TXEN_PORT, LCC68_TXEN_PIN, GPIO_PIN_RESET);
}
void TxEn(void) {

  HAL_GPIO_WritePin(LCC68_RXEN_PORT, LCC68_RXEN_PIN, GPIO_PIN_RESET);
  HAL_GPIO_WritePin(LCC68_TXEN_PORT, LCC68_TXEN_PIN, GPIO_PIN_SET);
}

static bool RadioInitStep(const char *name, sx126x_status_t status) {
  Usart_DebugStatus(name, (uint32_t)status);
  return status == SX126X_STATUS_OK;
}

bool LoraInit(void) {
  sx126x_chip_status_t chipStatus = {0};

  g_lora_test_rxs = false;
  g_lora_tx_done = true;

  Usart_DebugWrite("[RADIO] starting SX126x initialization\r\n");
  if (!RadioInitStep("[RADIO] reset", sx126x_reset(NULL))) {
    return false;
  }
  if (!RadioInitStep("[RADIO] wakeup", sx126x_wakeup(NULL))) {
    return false;
  }
  if (!RadioInitStep("[RADIO] get status after wakeup",
                     sx126x_get_status(NULL, &chipStatus))) {
    return false;
  }
  Usart_DebugNumber("[RADIO] chip mode code", (uint32_t)chipStatus.chip_mode);
  Usart_DebugNumber("[RADIO] previous command status code",
                    (uint32_t)chipStatus.cmd_status);

  if (!RadioInitStep("[RADIO] standby RC",
                     sx126x_set_standby(NULL, SX126X_STANDBY_CFG_RC))) {
    return false;
  }
  if (!RadioInitStep("[RADIO] standby XOSC",
                     sx126x_set_standby(NULL, SX126X_STANDBY_CFG_XOSC))) {
    return false;
  }
  if (!RadioInitStep("[RADIO] regulator DCDC",
                     sx126x_set_reg_mode(NULL, SX126X_REG_MODE_DCDC))) {
    return false;
  }
  if (!RadioInitStep("[RADIO] buffer base address",
                     sx126x_set_buffer_base_address(NULL, 0x00, 0x00))) {
    return false;
  }
  if (!RadioInitStep("[RADIO] packet type LoRa",
                     sx126x_set_pkt_type(NULL, SX126X_PKT_TYPE_LORA))) {
    return false;
  }
  if (!RadioInitStep("[RADIO] LoRa sync word",
                     sx126x_set_lora_sync_word(NULL, LORA_SYNC_WORD))) {
    return false;
  }
  if (!RadioInitStep("[RADIO] crystal trim",
                     sx126x_set_trimming_capacitor_values(NULL, 0x04, 0x2F))) {
    return false;
  }

  sx126x_mod_params_lora_t params;
  params.bw = SX126X_LORA_BW_125;
  params.sf = SX126X_LORA_SF9;
  params.cr = SX126X_LORA_CR_4_6;
  params.ldro = 0x00;
  if (!RadioInitStep("[RADIO] LoRa modulation",
                     sx126x_set_lora_mod_params(NULL, &params))) {
    return false;
  }

  sx126x_pkt_params_lora_t params2;
  params2.crc_is_on = 0;
  params2.invert_iq_is_on = 0;
  params2.pld_len_in_bytes = 0xff;
  params2.header_type = SX126X_LORA_PKT_EXPLICIT;
  params2.preamble_len_in_symb = LORA_PREAMBLE_LENGTH;
  if (!RadioInitStep("[RADIO] LoRa packet parameters",
                     sx126x_set_lora_pkt_params(NULL, &params2))) {
    return false;
  }

  sx126x_pa_cfg_params_t params3;
  params3.pa_duty_cycle = 0x04;
  params3.hp_max = 0x07;
  params3.device_sel = 0x00;
  params3.pa_lut = 0x01;
  if (!RadioInitStep("[RADIO] PA configuration",
                     sx126x_set_pa_cfg(NULL, &params3))) {
    return false;
  }
  if (!RadioInitStep(
          "[RADIO] DIO IRQ routing",
          sx126x_set_dio_irq_params(
              NULL,
              SX126X_IRQ_RX_DONE | SX126X_IRQ_TX_DONE,
              SX126X_IRQ_RX_DONE | SX126X_IRQ_TX_DONE,
              SX126X_IRQ_NONE, SX126X_IRQ_NONE))) {
    return false;
  }
  if (!RadioInitStep("[RADIO] clear IRQ status",
                     sx126x_clear_irq_status(NULL, SX126X_IRQ_ALL))) {
    return false;
  }
  if (!RadioInitStep("[RADIO] TX power",
                     sx126x_set_tx_params(NULL, 22, SX126X_RAMP_3400_US))) {
    return false;
  }
  if (!RadioInitStep("[RADIO] RF frequency",
                     sx126x_set_rf_freq(NULL, LORA_FRE))) {
    return false;
  }

#if TEST
  g_lora_test_rxs = true;
  TxEn();
#else
  Usart_DebugWrite("[RADIO] entering continuous receive mode\r\n");
  if (!RadioInitStep("[RADIO] start RX",
                     sx126x_set_rx(NULL, LORA_SX126x_SYMBOL_TIMEOUT))) {
    return false;
  }
  sx1262SetOperatingMode(MODE_RX);
  RxEn();
#endif

  Usart_DebugWrite("[RADIO] initialization complete\r\n");
  return true;
}

static sx126x_status_t SetLoraPacketParams(uint8_t size) {
  sx126x_pkt_params_lora_t params2;
  params2.crc_is_on = 0;
  params2.invert_iq_is_on = 0;
  params2.pld_len_in_bytes = size;
  params2.header_type = SX126X_LORA_PKT_EXPLICIT;
  params2.preamble_len_in_symb = LORA_PREAMBLE_LENGTH;
  return sx126x_set_lora_pkt_params(NULL, &params2);
}

static void ResumeRxAfterTxFailure(void) {
  g_lora_tx_done = true;
  g_lora_test_rxs = true;
  LoraOpenRXMode(LORA_SX126x_SYMBOL_TIMEOUT);
}

bool LoraDataSend(uint8_t *data, uint8_t len) {
  sx126x_status_t status;

  if (data == NULL || len == 0U) {
    Usart_DebugWrite("[RADIO] refusing empty TX payload\r\n");
    return false;
  }

  status = sx126x_set_standby(NULL, SX126X_STANDBY_CFG_RC);
  if (status != SX126X_STATUS_OK) {
    Usart_DebugStatus("[RADIO] TX standby", (uint32_t)status);
    ResumeRxAfterTxFailure();
    return false;
  }
  sx1262SetOperatingMode(MODE_STDBY_RC);

  status = SetLoraPacketParams(len);
  if (status != SX126X_STATUS_OK) {
    Usart_DebugStatus("[RADIO] TX packet parameters", (uint32_t)status);
    ResumeRxAfterTxFailure();
    return false;
  }

  status = sx126x_write_buffer(NULL, 0x00, data, len);
  if (status != SX126X_STATUS_OK) {
    Usart_DebugStatus("[RADIO] TX buffer write", (uint32_t)status);
    ResumeRxAfterTxFailure();
    return false;
  }

  printf("[RADIO] TX len=%u data=", (unsigned int)len);
  for (uint8_t i = 0; i < len; ++i) {
    printf("%02X ", (unsigned int)data[i]);
  }
  printf("\r\n");

  TxEn();
  g_lora_tx_done = false;
  g_lora_test_rxs = false;
  status = sx126x_set_tx(NULL, 6000U);
  if (status != SX126X_STATUS_OK) {
    Usart_DebugStatus("[RADIO] start TX", (uint32_t)status);
    ResumeRxAfterTxFailure();
    return false;
  }
  sx1262SetOperatingMode(MODE_TX);
  return true;
}

void LoraOpenRXMode(uint8_t Timerout) {
  g_lora_test_rxs = true;
  sx126x_set_rx(NULL, Timerout);
  sx1262SetOperatingMode(MODE_RX);
  RxEn();
}

// 以下为接收，发送处理
void OnTxDone(void) {
  g_lora_tx_done = true;
  g_lora_test_rxs = true;

  Usart_DebugWrite("[RADIO] TX complete\r\n");
  LoraOpenRXMode(LORA_SX126x_SYMBOL_TIMEOUT);
}

static void ReportInvalidDepthPacket(const uint8_t *payload, uint16_t size,
                                     int16_t rssi, int8_t snr) {
  uint16_t dumpLength = size;
  if (dumpLength > 24U) {
    dumpLength = 24U;
  }

  printf("[RX] invalid depth packet: len=%u RSSI=%d SNR=%d IRQ=0x%04X ptr=%u "
         "data=",
         (unsigned int)size, (int)rssi, (int)snr, (unsigned int)radioFlag,
         (unsigned int)offset.buffer_start_pointer);
  for (uint16_t i = 0; i < dumpLength; ++i) {
    printf("%02X ", (unsigned int)payload[i]);
  }
  if (dumpLength < size) {
    printf("...");
  }
  printf("\r\n");
}

static bool TryRecoverDepthFrame(uint8_t *payload, uint8_t capacity,
                                 uint8_t *length) {
  uint16_t bytesToBufferEnd =
      256U - (uint16_t)offset.buffer_start_pointer;
  uint8_t firstLength = capacity;

  if ((uint16_t)firstLength > bytesToBufferEnd) {
    firstLength = (uint8_t)bytesToBufferEnd;
  }
  if (sx126x_read_buffer(NULL, offset.buffer_start_pointer, payload,
                         firstLength) != SX126X_STATUS_OK) {
    Usart_DebugWrite("[RX] failed reading FIFO for zero-length recovery\r\n");
    return false;
  }
  if (firstLength < capacity &&
      sx126x_read_buffer(NULL, 0, &payload[firstLength],
                         (uint8_t)(capacity - firstLength)) !=
          SX126X_STATUS_OK) {
    Usart_DebugWrite("[RX] failed reading wrapped FIFO data\r\n");
    return false;
  }

  if (capacity < 3U || payload[0] != 'D' || payload[1] != '=') {
    return false;
  }
  for (uint8_t i = 2; i < capacity; ++i) {
    if (payload[i] == '\n') {
      *length = (uint8_t)(i + 1U);
      return true;
    }
  }
  return false;
}

static void ReportEmptyRxBufferProbe(void) {
  uint8_t probe[8] = {0};
  uint16_t readable = 256U - (uint16_t)offset.buffer_start_pointer;
  uint8_t probeLength = sizeof(probe);

  if ((uint16_t)probeLength > readable) {
    probeLength = (uint8_t)readable;
  }

  if (sx126x_read_buffer(NULL, offset.buffer_start_pointer, probe,
                         probeLength) != SX126X_STATUS_OK) {
    Usart_DebugWrite("[RX] empty-payload buffer probe failed\r\n");
    return;
  }

  printf("[RX] zero-length buffer probe: ptr=%u data=",
         (unsigned int)offset.buffer_start_pointer);
  for (uint8_t i = 0; i < probeLength; ++i) {
    printf("%02X ", (unsigned int)probe[i]);
  }
  printf("\r\n");
}

void OnRxDone(uint8_t *payload, uint16_t size, int16_t rssi, int8_t snr) {
  g_lora_tx_done = true;
  g_lora_test_rxs = true;
#if defined(WATER_DEPTH_SLAVE)
  char frame[20];
  uint32_t depthMm = 0;
  uint16_t valueStart = 2;
  uint16_t valueEnd = size;
  bool valid = size < sizeof(frame);

  if (valid) {
    memcpy(frame, payload, size);
    frame[size] = '\0';

    if (valueEnd > 0 && frame[valueEnd - 1] == '\n') {
      --valueEnd;
    }
    if (valueEnd > 0 && frame[valueEnd - 1] == '\r') {
      --valueEnd;
    }

    valid = valueEnd > valueStart && frame[0] == 'D' && frame[1] == '=';

    for (uint16_t i = valueStart; valid && i < valueEnd; ++i) {
      uint8_t digit = (uint8_t)(frame[i] - '0');
        // digit must be 0‑9; SENSOR_RANGE_MM is 10000, so the
        // "digit > SENSOR_RANGE_MM" test is always false and can be omitted.
        if (digit > 9 ||
            depthMm > (SENSOR_RANGE_MM - digit) / 10U) {
            valid = false;
            break;
        }
      depthMm = depthMm * 10U + digit;
    }
  }

  if (valid) {
    printf("DEPTH_MM=%lu\r\n", (unsigned long)depthMm);
    printf("Water depth: %lu mm (%lu.%03lu m)\r\n", (unsigned long)depthMm,
           (unsigned long)(depthMm / 1000U), (unsigned long)(depthMm % 1000U));
  } else {
    ReportInvalidDepthPacket(payload, size, rssi, snr);
  }
#endif
  LoraOpenRXMode(LORA_SX126x_SYMBOL_TIMEOUT);
}

void RxError(void) {
  g_lora_tx_done = true;
  g_lora_test_rxs = true;
  Usart_DebugWrite("[RADIO] CRC error; restarting RX\r\n");
  LoraOpenRXMode(LORA_SX126x_SYMBOL_TIMEOUT);
}

void CadDone(bool channelActivityDetected) {

  g_lora_test_rxs = true;
  g_lora_tx_done = true;
}

void RxTimeout(void) {
  g_lora_tx_done = true;
  g_lora_test_rxs = true;
  LoraOpenRXMode(LORA_SX126x_SYMBOL_TIMEOUT);
}

void TxTimeout(void) {
  g_lora_tx_done = true;
  g_lora_test_rxs = true;
  LoraOpenRXMode(LORA_SX126x_SYMBOL_TIMEOUT);
}

uint8_t radioRxbuff[255] = {0};
void Hz_set(char *data, uint8_t len) {
  uint32_t num = strtol(data, NULL, 10);

  printf("==>%d\r\n", num * 1000000);
  SetTxHz(num);
}

void Data_Processing(void) {

  if (!queueIsEmpty(pUart1RxQueue) && g_lora_tx_done == true &&
      g_lora_test_rxs == true) {
#if !TEST
    uint8_t mydata[SIZE_DATA] = {0};
    uint8_t len = queueDequeue(pUart1RxQueue, &mydata);
    // 发送数据
    if (!LoraDataSend(&mydata[0], len)) {
      Usart_DebugWrite("[RADIO] queued UART payload was not sent\r\n");
    }
#else
    uint8_t mydata[SIZE_DATA] = {0};
    uint8_t len = queueDequeue(pUart1RxQueue, &mydata);
    Hz_set((char *)mydata, len);
#endif
  }
}

void DX_Lora_RadioIrqProcess(void) {

  if (IrqFired == true) {
    __disable_irq();
    IrqFired = false;
    __enable_irq();

    radioFlag = SX126X_IRQ_NONE;
    sx126x_status_t irqStatus =
        sx126x_get_and_clear_irq_status(NULL, &radioFlag);
    if (irqStatus != SX126X_STATUS_OK) {
      Usart_DebugStatus("[RADIO] IRQ status read", (uint32_t)irqStatus);
      LoraOpenRXMode(LORA_SX126x_SYMBOL_TIMEOUT);
      return;
    }
    if (radioFlag == SX126X_IRQ_NONE) {
      return;
    }

    if ((radioFlag & SX126X_IRQ_TX_DONE) == SX126X_IRQ_TX_DONE) {
      sx126x_set_standby(NULL, SX126X_STANDBY_CFG_RC);
      OnTxDone();
    }
    if ((radioFlag & SX126X_IRQ_CRC_ERROR) == SX126X_IRQ_CRC_ERROR) {
      sx126x_set_standby(NULL, SX126X_STANDBY_CFG_RC);
      RxError();
      return;
    }

    if ((radioFlag & SX126X_IRQ_RX_DONE) == SX126X_IRQ_RX_DONE) {
      sx126x_status_t status = sx126x_set_standby(NULL, SX126X_STANDBY_CFG_RC);
      if (status != SX126X_STATUS_OK) {
        Usart_DebugStatus("[RADIO] RX standby", (uint32_t)status);
        LoraOpenRXMode(LORA_SX126x_SYMBOL_TIMEOUT);
        return;
      }
      sx1262SetOperatingMode(MODE_STDBY_RC);

      status = sx126x_get_rx_buffer_status(NULL, &offset);
      if (status != SX126X_STATUS_OK) {
        Usart_DebugStatus("[RADIO] RX buffer status", (uint32_t)status);
        LoraOpenRXMode(LORA_SX126x_SYMBOL_TIMEOUT);
        return;
      }

      if (offset.pld_len_in_bytes == 0U) {
        uint8_t recoveredPayload[20] = {0};
        uint8_t recoveredLength = 0;

        if (TryRecoverDepthFrame(recoveredPayload,
                                 sizeof(recoveredPayload), &recoveredLength)) {
          status = sx126x_get_lora_pkt_status(NULL, &RadioPktStatus);
          if (status != SX126X_STATUS_OK) {
            Usart_DebugStatus("[RADIO] recovered RX packet status",
                              (uint32_t)status);
            LoraOpenRXMode(LORA_SX126x_SYMBOL_TIMEOUT);
            return;
          }

          printf("[RADIO] recovered depth frame from FIFO: len=%u\r\n",
                 (unsigned int)recoveredLength);
          OnRxDone(recoveredPayload, recoveredLength,
                   RadioPktStatus.rssi_pkt_in_dbm,
                   RadioPktStatus.snr_pkt_in_db);
          return;
        }

        Usart_DebugWrite(
            "[RADIO] RX_DONE with no recoverable depth frame; restarting RX\r\n");
        ReportEmptyRxBufferProbe();
        LoraOpenRXMode(LORA_SX126x_SYMBOL_TIMEOUT);
        return;
      }

      status = sx126x_read_buffer(NULL, offset.buffer_start_pointer,
                                  radioRxbuff, offset.pld_len_in_bytes);
      if (status != SX126X_STATUS_OK) {
        Usart_DebugStatus("[RADIO] RX buffer read", (uint32_t)status);
        LoraOpenRXMode(LORA_SX126x_SYMBOL_TIMEOUT);
        return;
      }

      status = sx126x_get_lora_pkt_status(NULL, &RadioPktStatus);
      if (status != SX126X_STATUS_OK) {
        Usart_DebugStatus("[RADIO] RX packet status", (uint32_t)status);
        LoraOpenRXMode(LORA_SX126x_SYMBOL_TIMEOUT);
        return;
      }

      // For non‑zero payloads we keep the previous empty‑buffer probe for
      // diagnostics (it is still useful when the length is >0 but the radio
      // reports a zero‑length buffer internally).
      OnRxDone(&radioRxbuff[0], offset.pld_len_in_bytes,
               RadioPktStatus.rssi_pkt_in_dbm, RadioPktStatus.snr_pkt_in_db);
      memset(radioRxbuff, 0, 255);
    }

    if ((radioFlag & SX126X_IRQ_CAD_DONE) == SX126X_IRQ_CAD_DONE) {
      sx126x_set_standby(NULL, SX126X_STANDBY_CFG_RC);
      CadDone((radioFlag & SX126X_IRQ_CAD_DETECTED) == SX126X_IRQ_CAD_DETECTED);
    }

    if ((radioFlag & SX126X_IRQ_TIMEOUT) == SX126X_IRQ_TIMEOUT) {
      sx126x_set_standby(NULL, SX126X_STANDBY_CFG_RC);
      if (sx1262GetOperatingMode() == MODE_TX) {
        TxTimeout();

      } else if (sx1262GetOperatingMode() == MODE_RX) {
        RxTimeout();
      }
    }

    if ((radioFlag & SX126X_IRQ_PREAMBLE_DETECTED) ==
        SX126X_IRQ_PREAMBLE_DETECTED) {
      //__NOP( );
    }

    if ((radioFlag & SX126X_IRQ_SYNC_WORD_VALID) ==
        SX126X_IRQ_SYNC_WORD_VALID) {
      //__NOP( );
    }

    if ((radioFlag & SX126X_IRQ_HEADER_VALID) == SX126X_IRQ_HEADER_VALID) {
      //__NOP( );
    }

    if ((radioFlag & SX126X_IRQ_HEADER_ERROR) == SX126X_IRQ_HEADER_ERROR) {
      RxTimeout();
    }
  }
}

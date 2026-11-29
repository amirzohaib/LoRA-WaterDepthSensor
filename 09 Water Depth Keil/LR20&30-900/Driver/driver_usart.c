#include "main.h"
#include "driver_usart.h"
/*
 * ����ȫ�ֱ���
*/
UART_HandleTypeDef husart;

/*
 *  ��������void UsartInit(uint32_t baudrate)
 *  ���������baudrate-���ڲ�����
 *  �����������
 *  ����ֵ����
 *  �������ã���ʼ��USART�Ĳ����ʣ��շ�ѡ����Ч����λ��
*/
void UsartInit(uint32_t baudrate)
{
    husart.Instance         = USARTx;                  // ѡ��USART1
    husart.Init.BaudRate    = baudrate;                // ���ò�����
    husart.Init.WordLength  = USART_WORDLENGTH_8B;     // ����������ЧλΪ8bit
    husart.Init.StopBits    = USART_STOPBITS_1;        // ����һλֹͣλ
    husart.Init.Parity      = USART_PARITY_NONE;       // ����У��λ
    husart.Init.Mode        = USART_MODE_TX_RX;        // ���տɷ�
    husart.Init.HwFlowCtl   = UART_HWCONTROL_NONE;
    
    // ʹ�ÿ⺯����ʼ��USART1�Ĳ���
    if (HAL_UART_Init(&husart) != HAL_OK)
    {
        Error_Handler();
    }
    
    HAL_UART_Receive_IT(&husart,&pdata, sizeof(pdata));
}

/*
 *  ��������void HAL_USART_MspInit(USART_HandleTypeDef* husart)
 *  ���������husart-USART���
 *  �����������
 *  ����ֵ����
 *  �������ã�ʹ��USART1��ʱ�ӣ�ʹ������ʱ�ӣ����������ŵĸ��ù���
*/
void HAL_UART_MspInit(UART_HandleTypeDef* husart)
{
    // ����GPIO�ṹ�����
    GPIO_InitTypeDef GPIO_InitStruct = {0};
    if(husart->Instance==USARTx)
    {
        // ʹ��USART1��ʱ��
        USARTx_CLK_EN();
        
        // ʹ��USART1������������ŵ�ʱ��
        USARTx_GPIO_CLK_EN();
        
        /**USART1 GPIO Configuration   
        PA9      ------> USART1_TX
        PA10     ------> USART1_RX
        */
        GPIO_InitStruct.Pin = USARTx_TX_PIN;            // ѡ��USART1��TX����
        GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;         // ����Ϊ�������칦��
        GPIO_InitStruct.Pull = GPIO_PULLUP;
        GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;   // ���ŷ�ת���ʿ�
        HAL_GPIO_Init(USARTx_PORT, &GPIO_InitStruct);   // ��ʼ��TX����

        GPIO_InitStruct.Pin = USARTx_RX_PIN;            // ѡ��RX����
        GPIO_InitStruct.Mode = GPIO_MODE_AF_INPUT;      // ����Ϊ����
        HAL_GPIO_Init(USARTx_PORT, &GPIO_InitStruct);   // ��ʼ��RX����

        /*��ռ���ȼ�0�������ȼ�1*/
        HAL_NVIC_SetPriority(USART1_IRQn ,0,1);
        HAL_NVIC_EnableIRQ(USART1_IRQn); /*ʹ��USART1�ж�ͨ��*/
        
    }
}

/*
 *  ��������void HAL_USART_MspDeInit(USART_HandleTypeDef* husart)
 *  ���������husart-USART���
 *  �����������
 *  ����ֵ����
 *  �������ã�ʧ��USART1��ʱ�ӣ�ʧ������ʱ�ӣ�����RX/TX��������ΪĬ��״̬
*/
void HAL_UART_MspDeInit(UART_HandleTypeDef* husart)
{
    if(husart->Instance==USARTx)
    {
        USARTx_CLK_DIS();

        /**USART1 GPIO Configuration    
        PA9      ------> USART1_TX
        PA10     ------> USART1_RX
        */
        HAL_GPIO_DeInit(USARTx_PORT, USARTx_TX_PIN | USARTx_RX_PIN);
    }
} 


void Usart_SendString(uint8_t *str)
{
    unsigned int k=0;
    do {
        HAL_UART_Transmit(&husart,(uint8_t *)(str + k) ,1,1000);
        k++;
    } while (*(str + k)!='\0');
}

void Usart_DebugWrite(const char *text)
{
    uint16_t length = 0;
    while (text[length] != '\0' && length < 255U)
    {
        ++length;
    }

    if (HAL_UART_Transmit(&husart, (uint8_t *)text, length, 1000U) != HAL_OK)
    {
        Error_Handler();
    }
}

void Usart_DebugStatus(const char *operation, uint32_t status)
{
    static const char digits[] = "0123456789ABCDEF";
    char message[64];
    char hex[8];
    uint16_t length = 0;
    uint8_t hexLength = 0;
    uint32_t value = status;

    while (operation[length] != '\0' && length < sizeof(message) - 24U)
    {
        message[length] = operation[length];
        ++length;
    }
    message[length++] = ':';
    message[length++] = ' ';

    if (status == 0U)
    {
        message[length++] = 'O';
        message[length++] = 'K';
    }
    else
    {
        message[length++] = 'F';
        message[length++] = 'A';
        message[length++] = 'I';
        message[length++] = 'L';
        message[length++] = ' ';
        message[length++] = '0';
        message[length++] = 'x';

        do
        {
            hex[hexLength++] = digits[value & 0x0FU];
            value >>= 4;
        } while (value != 0U);

        while (hexLength > 0U)
        {
            message[length++] = hex[--hexLength];
        }
    }

    message[length++] = '\r';
    message[length++] = '\n';
    message[length] = '\0';
    Usart_DebugWrite(message);
}

void Usart_DebugNumber(const char *label, uint32_t value)
{
    char message[64];
    char digits[10];
    uint16_t length = 0;
    uint8_t digitCount = 0;

    while (label[length] != '\0' && length < sizeof(message) - 13U)
    {
        message[length] = label[length];
        ++length;
    }

    message[length++] = ':';
    message[length++] = ' ';
    do
    {
        digits[digitCount++] = (char)('0' + (value % 10U));
        value /= 10U;
    } while (value != 0U);

    while (digitCount > 0U)
    {
        message[length++] = digits[--digitCount];
    }

    message[length++] = '\r';
    message[length++] = '\n';
    message[length] = '\0';
    Usart_DebugWrite(message);
}


/*****************************************************
*function:	д�ַ��ļ�����
*param1:	������ַ�
*param2:	�ļ�ָ��
*return:	����ַ���ASCII��
******************************************************/
int fputc(int ch, FILE *f)
{
	HAL_UART_Transmit(&husart, (uint8_t*)&ch, 1, 10);
	return ch;
}

/*****************************************************
*function:	���ַ��ļ�����
*param1:	�ļ�ָ��
*return:	��ȡ�ַ���ASCII��
******************************************************/
int fgetc(FILE *f)
{
    uint8_t ch = 0;
    HAL_UART_Receive(&husart, (uint8_t*)&ch, 1, 10);
    return (int)ch;
}


/*
 * �������´��룬����Ҫ�ڹ��������й�ѡUse MicroLIB
*/

#if defined(__CC_ARM) && !defined(__clang__)
#pragma import(__use_no_semihosting)

struct __FILE
{
    int a;
};

FILE __stdout;
FILE __stdin;

void _sys_exit(int x)
{
}
#endif

#if defined(__ARMCC_VERSION)
#include <rt_sys.h>
#include <string.h>

FILEHANDLE _sys_open(const char *name, int openmode)
{
    (void)openmode;

    if (strcmp(name, __stdin_name) == 0)
    {
        return 0;
    }
    if (strcmp(name, __stdout_name) == 0)
    {
        return 1;
    }
    if (strcmp(name, __stderr_name) == 0)
    {
        return 2;
    }
    return -1;
}

int _sys_close(FILEHANDLE handle)
{
    return (handle >= 0 && handle <= 2) ? 0 : -1;
}

int _sys_write(FILEHANDLE handle, const unsigned char *buffer, unsigned length, int mode)
{
    unsigned remaining = length;
    (void)mode;

    if (handle != 1 && handle != 2)
    {
        return (int)length;
    }

    while (remaining > 0U)
    {
        uint16_t chunk = (remaining > 0xFFFFU) ? 0xFFFFU : (uint16_t)remaining;
        if (HAL_UART_Transmit(&husart, (uint8_t *)buffer, chunk, 1000U) != HAL_OK)
        {
            return (int)remaining;
        }
        buffer += chunk;
        remaining -= chunk;
    }

    return 0;
}

int _sys_read(FILEHANDLE handle, unsigned char *buffer, unsigned length, int mode)
{
    (void)handle;
    (void)buffer;
    (void)mode;
    return (int)length;
}

int _sys_istty(FILEHANDLE handle)
{
    return (handle >= 0 && handle <= 2) ? 1 : 0;
}

int _sys_seek(FILEHANDLE handle, long position)
{
    (void)handle;
    (void)position;
    return -1;
}

int _sys_ensure(FILEHANDLE handle)
{
    (void)handle;
    return 0;
}

long _sys_flen(FILEHANDLE handle)
{
    (void)handle;
    return -1L;
}

int _sys_tmpnam2(char *name, int signature, unsigned maxLength)
{
    (void)name;
    (void)signature;
    (void)maxLength;
    return -1;
}

char *_sys_command_string(char *command, int length)
{
    if (length > 0)
    {
        command[0] = '\0';
    }
    return command;
}

void _ttywrch(int ch)
{
    uint8_t character = (uint8_t)ch;
    (void)HAL_UART_Transmit(&husart, &character, 1U, 1000U);
}

void _sys_exit(int returnCode)
{
    (void)returnCode;
    for (;;)
    {
    }
}
#endif

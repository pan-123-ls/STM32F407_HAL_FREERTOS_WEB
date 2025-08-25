#ifndef _LM75A_H
#define _LM75A_H

#include "main.h"
#include "i2c.h"
#include "usart.h"
#include <stdio.h>


#define LM75A_ADDR         0x9e  // 7位地址
#define LM75A_TEMP_REG     0x00         // 温度寄存器地址
#define I2C_TIMEOUT        100          // 超时时间(ms)

float LM75A_ReadTemperature(void);

#endif



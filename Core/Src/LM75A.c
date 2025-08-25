#include "LM75A.h"


float LM75A_ReadTemperature(void) {
    uint8_t tempData[2] = {0};
    int16_t tempRaw = 0;
    

    HAL_StatusTypeDef status = HAL_I2C_Mem_Read(&hi2c1, LM75A_ADDR, LM75A_TEMP_REG,
                                              I2C_MEMADD_SIZE_8BIT, tempData, 2, I2C_TIMEOUT);
    
    if(status != HAL_OK) {

        printf("I2C Error: %d\r\n", status);
        return -100.0f;
    }
    

    tempRaw = (tempData[0] << 8) | tempData[1];
    tempRaw = tempRaw >> 5;
    

    if(tempRaw & 0x0400) {  
        tempRaw |= 0xF800;   
    }
    
    return tempRaw * 0.125f;
}




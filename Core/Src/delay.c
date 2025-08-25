#include "delay.h"
#include "tim.h"

void delay_us(uint32_t us) {
    uint32_t start = __HAL_TIM_GET_COUNTER(&htim6); // 获取当前计数器值
    uint32_t elapsed;
    while (us > 0) {
        uint32_t current = __HAL_TIM_GET_COUNTER(&htim6);
        // 计算经过的时间（处理计数器溢出）
        if (current >= start) {
            elapsed = current - start;
        } else {
            elapsed = (0x10000 - start) + current; // 溢出补偿
        }
        // 检查是否达到延时时间
        if (elapsed >= us) break;
        us -= elapsed;     // 更新剩余延时时间
        start = current;   // 重置起始点
    }
}

// 毫秒级延时函数
void delay_ms(uint32_t ms) {
    delay_us(ms * 1000);  // 调用微秒级延时
}



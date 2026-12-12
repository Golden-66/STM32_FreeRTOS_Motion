#pragma once
#include "motion.hpp"
#include "FreeRTOS.h"
#include "task.h"

namespace board {
void setup();
void start(TaskHandle_t sensor_task);
void enable_data_ready(bool enable);
bool probe();
bool read(motion::Sample& sample);
void text(const char* value);
void number(int32_t value);
void led(bool active);
}

#pragma once

#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

struct ZoneState
{
  int level[3] = {};
  uint32_t revision = 0;
};

struct ActionVector
{
  int level[3];
};

struct TaskQueues
{
  QueueHandle_t zoneState;
  QueueHandle_t actions;
};

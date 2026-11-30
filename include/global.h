#pragma once

#include <stdint.h>

struct ZoneState
{
  int level[3] = {};
  uint32_t revision = 0;
};

#pragma once
#include <stdint.h>
#include <stdbool.h>
bool     qmkIsOn(void);
bool     qmkIsPassthrough(void);
uint16_t qmkGetKeycode(uint8_t usage);

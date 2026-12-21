/*
CanFrame.h - one CAN frame, standard (11-bit) or extended (29-bit) ID.

This file is part of AntBmsToCan which is released under GNU GENERAL PUBLIC LICENSE.
See file LICENSE or go to https://choosealicense.com/licenses/gpl-3.0/ for full license details.
*/
#pragma once

#include <stdint.h>

struct CanFrame
{
    uint32_t id;
    bool extended;      // 29-bit ID
    uint8_t len;
    uint8_t data[8];
};

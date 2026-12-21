// Host shim: ModbusRtu.h declares a HardwareSerial member; the simulator never uses it.
#pragma once
#include <Arduino.h>
class HardwareSerial
{
public:
	explicit HardwareSerial(int) {}
};

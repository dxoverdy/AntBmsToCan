# Modbus TCP register map

AntBmsToCan runs a Modbus TCP server on port **502** (`src/ModbusTcp.cpp`): every BMS reading, what the
inverter is being told, the CAN and BMS counters, the frames on the bus, and every setting.  Up to 4
clients at once, any unit id.  A Home Assistant package using it is in
[`homeassistant/antbmstocan.yaml`](../homeassistant/antbmstocan.yaml).

**It can't disturb the battery side.**  Answers are built from a copy of the latest readings in memory -
a request never waits for the BMS or the CAN bus - and the server runs in the main loop, at a lower
priority than the battery task.  (MQTT was removed in v3 because its reconnects could block.)

Conventions: 16-bit registers; **32-bit values are two registers, high word first**; signed values
are two's complement (int16); "0.1 s" ages read 65535 when it has never happened.

## Input registers (function 04): live readings

### BMS, 0-61

| Reg | Content | Unit / type |
|---|---|---|
| 0 | Map version (1) | |
| 1 | BMS data fresh (1) or missing / stale (0) | |
| 2 | Age of the BMS data | s (65535 = none yet) |
| 3 | Test battery on (1) | |
| 4 | Pack voltage | 0.1 V |
| 5 | Current, **positive = charging** (after the *Current sign* setting) | 0.1 A, int16 |
| 6 | Power, positive = charging | W, int16 |
| 7 | SOC | % |
| 8 | Capacity remaining | 0.1 Ah |
| 9 | Capacity (BMS setting) | 0.1 Ah |
| 10-11 | Cycled capacity | Ah, uint32 |
| 12-13 | BMS uptime | s, uint32 |
| 14 | MOSFET temperature | C, int16 |
| 15 | Balancer temperature | C, int16 |
| 16-19 | Cell sensors 1-4 (-40 = not connected) | C, int16 |
| 20 | Charge MOSFET status code (1 = on; others: see the ANT list in src/AntBms.cpp) | |
| 21 | Discharge MOSFET status code | |
| 22 | Balancer status code (0 off, 4 balancing) | |
| 23 | Highest cell | mV |
| 24 | Highest cell number | |
| 25 | Lowest cell | mV |
| 26 | Lowest cell number | |
| 27 | Difference | mV |
| 28 | Average cell | mV |
| 29 | Cell count | |
| 30-61 | Cells 1-32 (0 beyond the cell count) | mV |

Registers 4-61 are 0 until the first valid frame.

### CAN, 100-145

| Reg | Content | Unit / type |
|---|---|---|
| 100 | Inverter mode: 0 ME3000 Pylon, 1 ME3000 General Lithium, 2 SMILE5 | |
| 101 | Bit rate | kbit/s |
| 102 | Extended (29-bit) IDs | 0/1 |
| 103 | Sending state: 0 starting, 1 CAN fault, 2 stopped (enable pin), 3 waiting for BMS, 4 sending, 5 BMS stale, 6 paused, 7 listening only, 8 BMS stale - telling the inverter nothing is allowed (29-bit modes, 7 cycles) | |
| 104 | Frames sent in the last cycle | |
| 105 | Frames in the last cycle | |
| 106 | Age of the last cycle | 0.1 s |
| 107 | Age of the last frame from the inverter | 0.1 s |
| 108 | Current sent to the inverter | 0.1 A, int16 |
| 109 | Temperature sent (Pylon modes) | 0.1 C, int16 |
| 110 | Charging allowed | 0/1 |
| 111 | Discharging allowed | 0/1 |
| 112 | Charge power limit sent (29-bit modes) | W |
| 113 | Discharge power limit sent (29-bit modes) | W |
| 114 | Modules sent (29-bit modes) | |
| 115 / 116 / 117 | Transmit / receive error counters; MCP2515 error flags (EFLG), or TWAI state (0 running, 1 stopped, 2 bus-off, 3 recovering) | |
| 118-119 | CAN cycles fully sent | uint32 |
| 120-121 | CAN cycles with a failed frame | uint32 |
| 122-123 | Frames sent | uint32 |
| 124-125 | Frames failed | uint32 |
| 126-127 | Cycles skipped (BMS stale) | uint32 |
| 128-129 | MCP2515 re-initialisations | uint32 |
| 130-131 | Frames received | uint32 |
| 132-133 | BMS frames valid | uint32 |
| 134-135 | BMS frames with a bad checksum | uint32 |
| 136-137 | BMS frames with the wrong cell count | uint32 |
| 138-139 | BMS frames incomplete | uint32 |
| 140-141 | Bytes discarded hunting for a frame | uint32 |
| 142 | Battery task: longest single pass | ms |
| 143 | CAN paused (Debugging) | 0/1 |
| 144 | CAN controller in use: 0 MCP2515, 1 ESP32 TWAI (with the setting on Auto, the one it found) | |
| 145 | Listening only (Debugging) | 0/1 |

Counters start from zero at each restart, or when reset (holding register 100, the panel, the web).

### System, 200-208

| Reg | Content | Unit |
|---|---|---|
| 200-201 | Uptime | s, uint32 |
| 202-203 | Starts since first flash | uint32 |
| 204 | Crashes / watchdog restarts since first flash | |
| 205 | Free memory | KB |
| 206 | WiFi signal | dBm, int16 |
| 207 | Modbus clients connected | |
| 208 | Firmware version (v3.0.0 = 300) | |

### CAN frames sent in the last cycle, 300-363

Eight slots of 8 registers, in sending order (unused slots are 0):

| Offset | Content |
|---|---|
| +0, +1 | ID (uint32) |
| +2 | high byte: length; bit 0: extended ID; bit 1: sent OK |
| +3 ... +6 | data bytes 0-1, 2-3, 4-5, 6-7 (first byte in the high half) |
| +7 | 0 |

### CAN frames received, 399-639

Register 399 is how many IDs have been seen (up to 24).  Then 24 slots of 10 registers from 400,
lowest ID first:

| Offset | Content |
|---|---|
| +0, +1 | ID (uint32) |
| +2 | high byte: length; bit 0: extended ID |
| +3, +4 | Times received (uint32) |
| +5 | Age of the latest | 0.1 s |
| +6 ... +9 | data bytes 0-1, 2-3, 4-5, 6-7 of the latest |

## Holding registers (functions 03, 06, 16): settings

**Register N = setting N** in [settings.md](settings.md) (the `Reg` column), in raw units - e.g. register 7
is *Cells*, register 10 *Charge A* in 0.1 A (400 = 40.0 A).  Reading 0-40 in one request is fine.
Settings added after v3.0 go on the end (39 *Controller*, 40 *Listen only*), so addresses never move.

Writing needs **Device -> Modbus writes** on (the default).  Every value is checked against the same
range as the panel; an out-of-range value gets exception 03 (illegal data value), an unknown register
exception 02, and with writes off every write gets exception 01.  A multi-register write (function 16)
is checked completely before anything changes: all or nothing.  Settings written over Modbus are saved
to flash just like panel changes (except the Debugging ones, which are never saved), and the log says
`Setting cells: 22 -> 16 (modbus)`.

**Take care:** the panel asks "are you sure?" before changing what the inverter is told; Modbus can't.
Writing register 0 changes the inverter mode - and the bit rate - immediately.

| Reg | Extra |
|---|---|
| 100 | Write 1 to reset the BMS and CAN counters (reads 0) |

## Trying it from a computer

```sh
pip install pymodbus   # or any Modbus tool
python3 - <<'EOF'
from pymodbus.client import ModbusTcpClient
c = ModbusTcpClient("AntBmsToCan.local")
r = c.read_input_registers(0, count=30)
print("SOC", r.registers[7], "%  voltage", r.registers[4] / 10, "V")
print("cells", c.read_input_registers(30, count=22).registers)
EOF
```

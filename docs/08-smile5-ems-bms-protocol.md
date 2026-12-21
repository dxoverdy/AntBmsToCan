# 8. AlphaESS SMILE5 (EMS board) ↔ battery BMS CAN protocol

## 8.1 Transport

* **CAN1 @ 0x40006400**, one standard ST SPL bxCAN driver.
* **Bit rate = 500 kbit/s**: `CAN_Init` called with Prescaler 6, BS1=6 (7 tq),
  BS2=3 (4 tq) → 12 tq/bit (BTR = `0x00360005` built at `0x0800C314`);
  clock tree: HSE×9 PLL, APB1 = HCLK/2 = 36 MHz (RCC init at `0x08002320`,
  PPRE1=100b at `0x0800224A`, FLASH latency 2).
* **29-bit extended IDs**, DLC 8.
* Acceptance filter = accept-all (id high/low/mask = 0, 32-bit, bank 1, set at
  `0x0800C19C`); ID filtering is done in software in the receive dispatcher.
* Extended-ID transmit wrapper: `0x08039030(id, ext=1, data1, data6)` builds the
  msg struct at `0x200052B8` (`{u8 ext; u32 id; u8 dlc; u8 data[8]; ...}`) and
  sends it via `0x08038248` (retry loop).
* The full `0x0CF200A0` frame is built in `0x0800B8E0` (buffer `0x200052B8`).
* Receive: frames are queued and processed by the **BMS-task**
  `AppTask_BMS_Comm_Handle` at **`0x0800A898`**, which calls the dispatcher
  **`0x080098C8(id, data)`** for every received frame.

## 8.2 Frames sent by the EMS (inverter side → battery)

| ID (29-bit) | Payload | Where | Meaning / notes |
|-------------|---------|-------|-----------------|
| `0x0CF200A0` | `FF 05 02 00 01 03 01 04` | built at `0x0800B8E0` | The "request/announce" frame. **Identical** payload to what the SOFAR sends in its "General Lithium" mode. In the SMILE5 the EMS sends this frame **when it receives a `0x0CF200A0`** (handler at `0x08009A10` → `0x0800B8E0`). |
| `0x0CF200C0` | `00 AA 00 00 00 00 1E 00` (`data[1]=0xAA, data[6]=0x1E`) | `0x0800AC14` (via `0x08039030`) | Wake/handshake frame, state 1 of the BMS-task state machine |
| `0x0CF200C0` | `00 55 00 00 00 00 1E 00` (`data[1]=0x55, data[6]=0x1E`) | `0x0800AC54` | Second handshake step (state 3) |
| `0x0CF200C0` | `00 C0 …` variant | `0x08033ED0` (other task) | Third observed variant of the same frame |

So the EMS→BMS traffic is the **same two IDs as the SOFAR "General Lithium"
protocol** (`0x0CF200A0` request + the `0x0CF200C0` handshake that SOFAR does
not use). Timeouts in the handshake state machine: retry at 1 800 000 ms (30
min) for state 2, 180 000 ms (3 min) for state 3 (`0x1B7740`, `0x2BF20`
constants at `0x0800AC30`/`0x0800AC40`).

## 8.3 Frames accepted from the battery (BMS → inverter)

Dispatcher `0x080098C8`; offsets are into the runtime BMS struct at
`0x20005098` (the "BMS data" area). Multi-byte values are **big-endian**
(`rev16` = byte swap).

| ID (29-bit) | Dispatcher | Payload decode (data[0..7]) |
|-------------|-----------|-----------------------------|
| `0x0CF100C0` | `0x08009A16` | `data[0]` → +0x01 (flags); BE16 d[1..2] → +0x02; BE16 d[3..4] → +0x04; d[5] → +0x06; d[6] → +0x07; d[7] → +0x08 |
| `0x181F17F3` | `0x08009AD4` | d[0] → +0x37; **temp A = d[1]−40 → u16 at +0x38**; d[2] → +0x3A; d[3] → +0x3B; **temp B = d[4]−40 → u16 at +0x3C**; d[5] → +0x3E |
| `0x18F212F3` | `0x08009962` | **SOC = d[0]<<2** (0.1 % units; i.e. 0.4 % per count) → +0x22; BE16 d[1..2]<<1 → +0x24; **(BE16 d[3..4] − 0x7D00)×10** → +0x28; BE16 d[5..6] → +0x2C; **state d[7] → +0x2E** |
| `0x18F214F3` | `0x08009BC8` | d[0..6] copied to +0x70..+0x76; (d[7]&3) → +0x77; (d[7]>>3) → +0x78 |
| `0x0CF200A0` | `0x080099DA` | payload ignored → triggers the `0x0CF200A0` reply (see 8.2) + bookkeeping |
| `0x181E17F3` | `0x0800991E` | d[0] → +0x2F; BE16 d[1..2] → +0x30; d[3] → +0x32; d[4] → +0x33; BE16 d[5..6] → +0x34; d[7] → +0x36 |
| `0x185717F3` | `0x08009A7E` | d[0] → +0x19 (status used by handshake); `(BE16 d[4..5]<<16)|(d[6]<<8)|d[7]` → 32-bit +0x1C |
| `0x18F215F4` | `0x08009C08` | d[0..7] copied to +0x79..+0x80 |
| `0x18F216F3` | `0x08009B08` | `(BE16 d[2..3]<<16)|(d[4]<<8)|d[5]` → +0x3C+4*d[1]; d[0] → +0x99+d[1]; d[7] → +0x87+d[1] |
| `0x18F225F3` | `0x08009AB0` | d[0] → +0x20, d[1] → +0x21, timestamp → +0x64 |
| `0x18F30001` | `0x08009B46` | loop i<[+7]: `data[i]<<2` → u16 at +0x58+2i |
| `0x18F30002` | `0x08009B74` | loop i<[+7]: `(data[i]−0x7F)×0x32` → u16 at +0x64+2i |
| `0x18F30004` | `0x08009BA6` | BE16 d[6..7] → u16 at +0x8C+2*d[0] |
| other | — | ignored |

Every accepted frame also runs the bookkeeping at the top of each branch:
increment the counter at `0x20000144`; when it exceeds 2 it is reset, the
"BMS data valid" byte at `0x20005098` is set to 1, and GPIOE pin 8
(`0x40011800`) is toggled (`0x080121D0`).

## 8.4 Timing / periodic behaviour

* BMS task loop (`0x0800A898`): 1 s and 10 s tick blocks
  (`0x3E8`/`0x2710` ms comparisons at `0x0800A8B0`/`0x0800A8CC`).
* 1 s tick → `0x08009760`: uses the **state byte** `0x20005098+0x2E`
  (from `0x18F212F3` d[7]):
  * state `3` or `0x0D` → charge voltage limit **54.00 V** (`0x1518`)
  * otherwise → **57.60 V** (`0x1680`)
  * also computes 45.00 V (`0x1194`) for the discharge limit.
  (The SOFAR "General Lithium" handler uses exactly the same rule: 54.0 V
  for states 3/0xD, 57.6 V otherwise.)
* 10 s tick → `0x080098B0` / `0x08009750` (BMS data aggregation / alarm
  handling).
* The `0x0CF200C0` handshake runs in the BMS task with the long timeouts in
  8.2; the state machine is driven by `0x20005098+0x19` (from `0x185717F3`).

## 8.5 Relationship to the SOFAR "General Lithium" protocol (important)

The SMILE5's BMS protocol is **the same protocol family as SOFAR's
"4. General Lithium" selection** (doc `03-general-lithium-protocol.md`):

| item | SOFAR "General Lithium" | AlphaESS SMILE5 EMS |
|------|-------------------------|---------------------|
| frame | 29-bit extended | 29-bit extended |
| baud rate | 250 kbit/s (Sofar) | **500 kbit/s** (AlphaESS) |
| TX request | `0x0CF200A0` `FF 05 02 00 01 03 01 04` | **identical** |
| RX `0x0CF100C0` | flags + two BE16 limit words | identical field layout |
| RX `0x181F17F3` | temp = d[4]−40 | temp A d[1]−40, temp B d[4]−40 |
| RX `0x18F212F3` | SOC = d[0]×0.4 %; (d3..4−32000)×10; state d[7]→54/57.6 V | **identical formulas** |
| RX `0x18F214F3` | alarm bits (bit5 of several bytes) | raw bytes stored |
| extra | — | `0x0CF200C0` handshake, `0x181E17F3`, `0x185717F3`, `0x18F215F4`, `0x18F216F3`, `0x18F225F3`, `0x18F30001/2/4` |

So the "29-bit probe/response" protocol in the SOFAR is the AlphaESS battery
protocol — i.e. an AlphaESS SMILE-BAT / M4856-P pack is a "General Lithium"
style battery for the SOFAR. (SOFAR's own "5. Alpha. ESS" entry is a different,
Pylontech-like battery: see doc 02 and 04.)

## 8.6 Remaining open points

* Which side of the `0x0CF200A0` exchange is the initiator in a real
  SMILE5+battery pair (the EMS only sends it in reaction to receiving it; the
  BMS presumably sends it periodically). A CAN sniff of a real system in this
  mode would settle the exact period and the `0x0CF200C0` handshake role.
* Field names for the extra IDs (`0x181E17F3` etc.) are listed by position and
  scaling only; their high-level meaning is not labelled.
* `0x0CF200C0` payloads (AA/55/C0) are the handshake; the exact trigger for
  the C0 variant is in another task (`0x08033E…`).

## Note (AntBmsToCan, Dec 2026 cross-check)

Re-disassembled since this was written (details in `inverter-modes.md`):

* Cut voltages by type code (0x080097A2-0x08009818): 3, 13, 30, 33, 35 -> charge 54.00 V, discharge
  45.00 V; 2, 16, 24, 27, 34 -> 57.60 V / **48.00 V**; any other code sets no cut voltages and both power
  limits are zeroed (0x0800AAE2).
* `0x0CF100C0` d1-2 / d3-4 are watts: current (0.1 A) = W x 1000 / V (0.01 V) at 0x0800AA7A.  Flags:
  bits 7-6 / 5-4 = 00 is "not allowed" (clears the charge request, 0x0800A9F2); 11 keeps the old state.
* Module count: the BMS task keeps 6 module slots (0x0800AA18) and the `0x18F30001` loop reads one byte
  per module with no bound (0x08009B6C), so never send more than 6.  1 module caps the limits (50 A for
  16, 24, 33, 34 at 0x0800AB4A; 90 A for 27, 30, 35; x 0.8 for 3, 13).
* "Data valid" after 3 accepted frames; 10 s with no frame wipes all battery data (0x0800A92C ->
  memset at 0x080098B0).
* The `0x0CF200C0` AA / 55 / C0 frames are its "CloseMOS" / "ForcedWork" recovery commands (console
  strings at 0x08033F7C-0x08033FA4), not a start-up handshake.  AA needs `0x185717F3` d0 = 02,
  `0x18F214F3` d6 bits 4-3 = 01, and an internal reading (0x20003BA0+6 >= 4700 or +0x10 plus +0x12 >= 500).
* The EMS never starts the `0x0CF200A0` exchange; it only answers one.
* CAN_Init: Prescaler 6, SJW 1, BS1 7, BS2 4 (66.7 % sample point), ABOM on, automatic retransmit on.


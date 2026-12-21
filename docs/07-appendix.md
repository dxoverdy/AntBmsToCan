# 7. Appendix

## A. Baud rate is 250 kbit/s for battery type 3 (function `0x1AB64`)

```
0x01ab66: bl #0x1ae28                 ; install default BMS callbacks
0x01ab6c: ldr r1,=0x2007ede8
0x01ab6e: strh r0,[r1,#0x1c]
0x01ab70: mov r0,r1
0x01ab72: ldrh r0,[r0]                ; battery type
0x01ab74: cmp r0,#3
0x01ab76: bne #0x1ab82
0x01ab78: ldr r1,=0x3d090             ; 250000
0x01ab7a: ldr r0,=0x40048000          ; CAN2
0x01ab7c: bl #0x1ad28                 ; CAN_Init
0x01ab80: b #0x1ab8a
0x01ab82: ldr r1,=0x7a120             ; 500000
0x01ab84: ldr r0,=0x40048000
0x01ab86: bl #0x1ad28
```

## B. RX dispatch (callback `0x50BA0`, installed at `0x1AE40`)

```
0x050ba4: ldr r0,=0x2007eed0
0x050ba6: ldrb r0,[r0,#0x14]          ; "busy" flag
0x050ba8: cbnz r0,#0x50bea
0x050baa: ldr r0,=0x2007ede8
0x050bac: ldrh r0,[r0]                ; battery type
0x050bae: cmp r0,#7
0x050bb0: blt #0x50bb8                ; else return
0x050bb8: ldr r0,=0x2007ede8
0x050bba: ldrh r0,[r0]
0x050bbc: ldr r1,=0x614ec
0x050bbe: ldrh.w r0,[r1,r0,lsl #1]    ; handler index
0x050bc2: movw r1,#0xffff
0x050bc6: cmp r0,r1
0x050bc8: bne #0x50bcc                ; 0xffff = unused
0x050bd0: ldr r0,=0x2007ede8
0x050bd2: ldrh r0,[r0]
0x050bd4: ldr r1,=0x614ec
0x050bd6: ldrh.w r1,[r1,r0,lsl #1]
0x050bda: ldr r0,=0x2007eed0
0x050bdc: adds r0,#0x24               ; handler table = ctx+0x24
0x050bde: ldr.w r4,[r0,r1,lsl #2]
0x050be2: add r0,sp,#0x10
0x050be4: ldm r0,{r0,r1,r2,r3}        ; message words
0x050be6: blx r4                      ; -> 0x50340 / 0x50c74 / 0x50030 / 0x5118c / 0x51668 / 0x50ab0
```

The ctx at `0x2007EED0` is filled at `0x1AE28..0x1AE5E` with

```
ctx+0x18 = 0x3cdc1 (tx templates)   ctx+0x1c = 0x4ab29 (tx probe)
ctx+0x20 = 0x50ba1 (rx dispatcher)
ctx+0x24 = 0x50341   ctx+0x28 = 0x50c75   ctx+0x2c = 0x50c75
ctx+0x30 = 0x50031   ctx+0x34 = 0x5118d   ctx+0x38 = 0x51669
ctx+0x3c = 0x50ab1
```

## C. Alpha.ESS handler (`0x5118C`), `0x351` branch at `0x511EE`

```
0x0511ee: ldrb.w r1,[sp,#0x14]        ; data[0]
0x0511f2: ldrb.w r0,[sp,#0x15]        ; data[1]
0x0511f6: orr.w r0,r1,r0,lsl #8       ; CVL u16 (0.1 V)
0x0511fa: ldr r1,=0x2007eeb8
0x0511fc: strh r0,[r1,#4]
0x051202: cmp.w r0,#0x12c             ; >= 300 (30.0 V) ?
0x05120c: cmp.w r0,#0x26c             ; <= 620 (62.0 V) ?
0x051212: movs r5,#1                  ; else "frame invalid"
...
0x05126e..0x051292: clamp CVL to 0x1cc..0x24d (46.0..58.9 V)
0x051298: strh r0,[r1,#6]             ; -> 0x2007EDE8+0x06
0x05129e..0x0512ce: clamp DVL to 0x1c2..0x208 (45.0..52.0 V) -> [ede8+0x0C]
0x0512d8..0x0512f8: CVL+10 -> clamp 0x1d6..0x251 (47.0..59.3 V) -> [ede8+0x0A]
0x051300..0x05131c: r0 = CCL*10, r1 = DCL*10 ; bl #0x33e38
```

`0x356` branch (`0x51356`) – voltage `/10`, current `×10`, temperature `/10`;
`0x355` (`0x51322`); `0x359` (`0x51606`): `data[5]=='P' && data[6]=='N'`;
`0x35E` (`0x514CE`): `"PYLO"` + `data[4]=='N'`; `0x35A` (`0x513E4`) alarm bits;
`0x35F` (`0x51498`); `0x30F` (`0x51568`); `0x71C` (`0x5162C`).

## D. General Lithium handler (`0x50030`) – ID arithmetic at the entry

```
0x050036: ldr r1,=0xf30eff40
0x050038: ldr r0,[sp,#0x14]           ; received ID
0x05003a: add r0,r1                   ; ID - 0x0CF100C0
0x05003c: cbz r0,#0x50056             ; == 0x0CF100C0
0x05003e: ldr r1,=0xf4d1e8cd
0x050040: add r0,r1
0x050042: cmp r0,#0
0x050044: beq #0x50144                ; == 0x181F17F3
0x050046: ldr r1,=0xff2d0500
0x050048: add r0,r1
0x05004a: cmp r0,#0
0x05004c: beq #0x50146                ; == 0x18F212F3
0x05004e: cmp.w r0,#0x200
0x050052: bne #0x50148                ; -> 0x50304 default/unhandled
0x050054: b #0x50260                  ; == 0x18F214F3
```

## E. TX frame records (`0x614FC`…`0x6153F`) and descriptors (`0x61544`)

```
0x614fc: 05 03 00 00 00 00 00 00 00 00 00 00   {0x305, all zeros}
0x61508: 1f 07 00 00 00 00 00 00 00 00 00 00   {0x71F, all zeros}
0x61514: 05 03 00 00 00 01 02 03 04 05 06 07   {0x305, 00..07}
0x61520: a0 00 f2 0c ff 05 02 00 01 03 01 04   {0x0CF200A0 ext, FF 05 02 00 01 03 01 04}

0x61544: {ptr=0x6152c, count=2, rtr=0, delay=10}   type 0
         {ptr=0x614fc, count=2, rtr=0, delay=10}   type 1
         {ptr=0x614fc, count=2, rtr=0, delay=10}   type 2
         {ptr=0x61520, count=1, rtr=1, delay=10}   type 3  (0x0CF200A0)   <- "rtr" = extended-ID flag (TFI bit 31), not RTR
         {ptr=0x6152c, count=2, rtr=0, delay=10}   type 4
         {ptr=0x6152c, count=2, rtr=0, delay=10}   type 5
         {ptr=0x6152c, count=2, rtr=0, delay=10}   type 6
```

(`0x6152c` is the pair `{0x305 zeros, 0x71F zeros}`.)

# Battery limits in plain English: who stops what, and when

This page is for whoever looks after the battery.  It needs no software knowledge.  The numbers are for
the 22-cell LTO pack on the SOFAR ME3000SP, with AntBmsToCan's settings as they've been since 2023.
Where a number is one of the ANT BMS's own settings, there's a blank: fill it in from the BMS.

## Three boxes, three jobs

**The ANT BMS is the battery's guard.**  It watches every cell, every second.  If anything goes outside
its limits (a cell too high or too low, too much current, too hot or too cold), it opens its switches
(MOSFETs) and cuts the charging, the discharging or both.  It is the last line of defence, like a fuse or
a trip switch.  It doesn't talk to the inverter: its only link is to its own display, and AntBmsToCan
listens in on that.

**The inverter is the charger, and the user of the battery.**  It decides how much current goes in or
comes out, moment by moment: charging from the solar, feeding the house.  It knows nothing about the
battery except what it's told.

**AntBmsToCan is the interpreter.**  Once a second it tells the inverter, in the inverter's own language,
what the BMS can see (charge level, voltage, current, temperature) and the limits to keep within.  It makes
no decisions of its own.  If the BMS goes quiet, AntBmsToCan stops talking, and the inverter treats the
battery as gone and stops using it.  Going quiet is the safe way to fail.

## How charging slows down near full (the "taper")

The inverter charges in two stages:

1. **Steady current.**  It pushes in current up to the limit it's been told (40 A), and the battery
   voltage climbs as the cells fill.
2. **Steady voltage.**  When the battery reaches the charge voltage it's been told (57.5 V on the
   ME3000SP), it holds the voltage there instead.  The cells are now close to that voltage themselves,
   so less and less current flows in.  The current fades away on its own as the battery fills.

Think of a tyre on a compressor set to 35 psi: air rushes in at first, slows as the tyre gets near 35, and
stops when it gets there.  Nobody turns the compressor down.  That fading current is the taper you see
near full.  It's the inverter doing it, by holding its voltage limit.  The BMS doesn't taper anything.  It
only ever switches off, and on a normal day it never needs to.

## Why the limits sit inside each other

If the inverter's limits were the same as the BMS's, then on an ordinary day it would be the **BMS** that
stopped the charge, by tripping its switches.  To the inverter that looks like the battery has vanished.
It raises a battery fault, may stop supplying the house (or the backup circuit), and everything waits for
the BMS to recover.  That's the "the BMS will knock off, and that will knock off the inverter" problem.

So the limits are nested, like the layers of an onion:

- the **cell maker's absolute limits** on the outside (never go there);
- inside them, the **BMS's cut-offs** (the safety net);
- inside those, the **everyday limits AntBmsToCan gives the inverter** (where it actually stops).

On a normal day only the innermost limits ever act, and gently.  The BMS only steps in when something has
gone wrong, which is exactly when you want it to.

There's one more reason for the gap.  **The inverter only sees the whole pack's voltage; the BMS sees every
cell.**  If the cells drift out of step, one cell can reach the BMS's cut-off while the pack as a whole
still looks fine.  For example, at 57.0 V the cells average 2.591 V, but one could be at 2.75 V and others
lower.  The gap between the everyday per-cell figure and the BMS's per-cell cut-off is the room the cells
have to be out of step.  The BMS's balancer keeps them together.  **If the BMS ever trips near the top of a
charge while the pack voltage looks normal, a cell is running ahead.**  That's a balance problem, not a
settings problem.

## The ladder: every voltage limit, from full to empty

| Limit | Per cell | Whole pack (x 22) | Who acts | What happens |
|---|---|---|---|---|
| Cell maker's absolute maximum | about 2.8 V (typical for LTO; check the cells' data sheet) | about 61.6 V | nobody, ever | damage |
| **BMS cell over-voltage cut-off** | ______ | - | ANT BMS | opens the charge switch; charging stops dead and the inverter may fault |
| ME3000SP's own over-voltage alarm | - | 58.5 V | inverter | its firmware keeps a figure 1.0 V above the charge limit, most likely its over-voltage alarm |
| **Charge limit sent to the inverter** (*Charge V/cell*) | 2.618 V | 57.596 V, sent as **57.5 V** (tenths, rounded down) | inverter | holds the voltage there: the taper |
| SMILE5 / ME3000 "General Lithium" (fixed inside the inverter) | 2.618 V | 57.6 V | inverter | the same; these inverters use their own figure |
| Nominal ("half full", the label voltage) | about 2.3-2.4 V | about 51-53 V | - | - |
| SMILE5's discharge floor (fixed inside it, for the M4856-P type it's told) | 2.182 V | **48.0 V** | inverter | stops discharging |
| **ME3000SP's discharge floor** (today's set-up) | 2.045 V | **45.0 V** | inverter | stops discharging |
| ME3000 "General Lithium" floor | 2.023 V | 44.5 V | inverter | stops discharging |
| Discharge limit sent (*Disch V/cell*) | 1.950 V | 42.9 V | (see below) | - |
| **BMS cell under-voltage cut-off** | ______ | - | ANT BMS | opens the discharge switch; the inverter loses the battery and faults |
| Cell maker's absolute minimum | about 1.5 V (typical for LTO) | about 33 V | nobody, ever | damage |

Three things the table shows:

- **The inverter won't go below 45.0 V, whatever it's told.**  AntBmsToCan sends 42.9 V, but the
  ME3000SP's firmware raises anything under 45.0 V to 45.0 V.  So it stops discharging at 2.045 V per
  cell, a little earlier than 1.950 V would.  That costs the last few percent at the empty end, and
  gives a wider margin above the BMS's cut-off.  A SMILE5 would stop higher still, at 48.0 V (2.182 V a
  cell), because that's what it uses for the AlphaESS battery type it is told it has - it would leave
  more of the bottom of this pack unused.
- **In practice the inverter usually stops on charge level (SOC) first**, using its own "minimum SOC" or
  "depth of discharge" setting and the SOC AntBmsToCan passes on from the BMS.  The voltage floor is the
  fallback.
- On the SMILE5 and "General Lithium", the inverter uses its own fixed 57.6 V and floor (48.0 V / 44.5 V) and has no way to
  be told otherwise.  AntBmsToCan's *Charge V/cell* and *Disch V/cell* only come into play there if
  they're **tighter** than the inverter's own.  Then AntBmsToCan refuses charge (or discharge) at that
  point as a backstop.  For this pack they never are, so it never does.

## Current limits

| Limit | Charge | Discharge | Who acts |
|---|---|---|---|
| Cell maker's maximum (continuous) | ______ | ______ | nobody, ever |
| **BMS over-current cut-off** | ______ | ______ | ANT BMS (opens its switch) |
| The inverter's own rating | ME3000SP: 3 kW, about 60 A at 50 V | the same | inverter |
| **Limit sent to the inverter** (*Charge A*, *Discharge A*) | **40 A** | **40 A** | inverter: never goes above it |

Whichever is lowest wins, and it should always be the one sent to the inverter, comfortably under the
BMS's cut-off.

## Is it luck that the pack lands on 57.6 V?

No.  Most home-battery inverters are built for "48 V" batteries.  The usual 48 V battery is 16 lithium
iron phosphate (LFP) cells: 16 x 3.2 V = 51.2 V nominal, and full at 16 x 3.6 V = **57.6 V**.  (A 48 V
lead-acid bank of 24 cells charges to 24 x 2.4 V = 57.6 V too.)  So 57.6 V is the industry's "full" for
48 V, and inverters are designed around a window of roughly 45-58 V.

A battery of any other chemistry has to pick a number of cells that fits that window.  LTO cells sit at
about 2.3-2.4 V, so:

| LTO cells in series | Nominal (2.35 V each) | Each cell at 57.6 V (full) | Each cell at 45.0 V (empty) | Verdict |
|---|---|---|---|---|
| 20 | 47.0 V | 2.880 V | 2.250 V | over LTO's maximum at full, and wastes the empty end |
| 21 | 49.4 V | 2.743 V | 2.143 V | too close to the cell's maximum |
| **22** | **51.7 V** | **2.618 V** | **2.045 V** | **the sweet spot: looks like a standard 48 V battery** |
| 23 | 54.1 V | 2.504 V | 1.957 V | safe, but never gets properly full |
| 24 | 56.4 V | 2.400 V | 1.875 V | only charges to half way |

So 22 cells is the count that makes an LTO pack look to the inverter like any standard 48 V battery, and
2.618 V per cell is chosen to land exactly on 57.6 V.  LTO cells are usually rated to 2.7-2.8 V, so
stopping at 2.618 V leaves a little capacity unused at the top, in exchange for a gentler life.

## When something goes wrong

| What happens | What follows |
|---|---|
| The pack reaches the charge limit | Normal: the inverter holds the voltage and the current tapers off. |
| The charge level reaches the inverter's minimum | Normal: the inverter stops discharging. |
| One cell runs high (or low) | The BMS opens its switch.  The inverter sees charging (or discharging) stop and may raise a battery fault until the BMS releases.  Check the cell balance. |
| The BMS stops talking (cable off, BMS off) | After 10 seconds (*Stale after*) AntBmsToCan stops sending, so the inverter sees "no battery messages" and stops using the battery, rather than acting on old numbers.  (On the SMILE5 and "General Lithium" it first spends 7 seconds telling the inverter "no charging, no discharging", because those inverters would otherwise carry on with the last limits for a while.) |
| AntBmsToCan itself stops | The same: no messages, so the inverter stops using the battery.  AntBmsToCan restarts itself if its battery side hangs (watchdog, 8 s). |

**Flags from BMS** (a setting, off by default): when on, the moment the BMS opens its charge (or
discharge) switch, AntBmsToCan also tells the inverter "no charging" (or "no discharging"), so the
inverter stops neatly instead of running into a dead battery.  It only works in the SMILE5 and General
Lithium modes.  It does nothing on the ME3000SP as set up today (battery type PYLON): the message it
changes is one that inverter doesn't read.  Worth turning on in those other modes once you've watched
what the BMS reports for a while.

## Where to change things

*Charge V/cell*, *Disch V/cell*, *Charge A* and *Discharge A* are on the front panel (Menu -> Battery)
and the web panel.  Each one asks you to confirm before it changes, because the inverter acts on it.
Rules of thumb:

- *Charge V/cell* a little **below** the BMS's cell over-voltage cut-off, with room for the cells being
  out of step.
- *Disch V/cell* a little **above** the BMS's cell under-voltage cut-off.  The ME3000SP won't use anything
  below 45.0 V (2.045 V a cell) anyway.
- *Charge A* and *Discharge A* comfortably **below** the BMS's over-current cut-offs.

## The BMS's own settings (fill in)

| ANT BMS setting | Value | Released at |
|---|---|---|
| Cell over-voltage protection | | |
| Cell under-voltage protection | | |
| Pack over-voltage protection | | |
| Pack under-voltage protection | | |
| Charge over-current protection | | |
| Discharge over-current protection | | |
| Charge over-temperature / under-temperature | | |
| Discharge over-temperature / under-temperature | | |
| Balancing starts at (voltage, difference) | | |

For the technical detail behind this page (which device limits what, and the frames themselves), see
[inverter-modes.md](inverter-modes.md#who-limits-what).

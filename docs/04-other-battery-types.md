# 4. Other battery types (context / completeness)

All the other menu types share the Pylontech 11-bit / 500 kbit/s transport and
differ only in which message IDs their handler understands and in the extra
fields they decode. They are not documented in full here; this table is what
was verified while looking at the dispatch code.

| code | menu item | handler | accepted RX IDs | TX frames |
|------|-----------|---------|-----------------|-----------|
| 0 | 1. PYLON | `0x50340` | `0x30F, 0x351, 0x355, 0x356, 0x359, 0x35A, 0x35E, 0x35F, 0x71C` | `0x305`, `0x71F` (zeros) |
| 1 | 2. DARFON → later "PYLON-AH" | `0x50C74` | `0x351, 0x355, 0x356, 0x359, 0x35A, 0x35E, 0x71C` | `0x305`, `0x71F` (zeros) |
| 2 | 3. DEFAULT (LEAD-ACID) | `0x50C74` | same as code 1 | `0x305`, `0x71F` |
| 3 | **4. General Lithium** | `0x50030` | `0x0CF100C0, 0x181F17F3, 0x18F212F3, 0x18F214F3` (29-bit, 250 kbit/s) | `0x0CF200A0` |
| 4 | **5. Alpha. ESS** | `0x5118C` | `0x30F, 0x351, 0x355, 0x356, 0x359, 0x35A, 0x35E, 0x35F, 0x71C` | `0x305`, `0x71F` |
| 5 | 6. SOLTARO / renamed type | `0x51668` | `0x351, 0x355, 0x356, 0x359, 0x35C, 0x35E, 0x370, 0x371, 0x373, 0x380, 0x381, 0x71C` | `0x305`, `0x71F` |
| 6 | internal | `0x50AB0` | `0x359, 0x35E, 0x71C` – only brand detection from `0x35E` (`"PYLON"` / `"AM…"` / other) | `0x305`, `0x71F` |

Notes:

* `0x351`, `0x355`, `0x356` in these handlers are the standard Pylontech
  definitions (CVL/CCL/DCL/DVL; SOC/SOH; V/I/T). The handlers for 0, 4 and 5 do
  the same range checks/clamps for `0x351` that are described in doc 02.
* `0x35A`, `0x35F`, `0x30F`, `0x71C` are Sofar extensions; `0x370/0x380` etc.
  are used only by the type-5 handler.
* The v3.40 firmware contains the strings `PYLON`, `PYLON-AH`, `WECO`, `AMASS`,
  `Alpha.ESS`, `General Lithium`, `LG Smart`, `DEFAULT` (no `DARFON`,
  `SOLTARO` any more). Release-note V2.90 says: "match LG battery, delete Naxin
  and DARFON battery types, adjust battery display order". So the *names* of
  items 1, 2, 5, 6 changed over firmware versions; the type *codes* and the
  protocol handlers belonging to them stayed the same. (General Lithium is
  always code 3, Alpha.ESS always code 4.)
* The "Pylon family" runtime logic (e.g. "if SOC stays below 95 % for 30 days
  force a full charge", at `0x24232`) special-cases **type 1 and type 4**,
  which is consistent with Alpha.ESS being a Pylontech-OEM style battery.

## Which type should a DIY bridge pick on the ME3000SP?

* **Pylontech ("1. PYLON")** if the bridge can emit the clean Pylontech set
  (this is what `AntBmsToCan` does and what is proven on the ME3000SP).
* **"5. Alpha.ESS"** behaves the same on the wire for the standard frames
  (0x351/0x355/0x356/0x359/0x35E), plus the Sofar extras are optional.
* **"4. General Lithium"** only if you want to emulate SOFAR's own 29-bit
  protocol – not recommended for a new bridge (proprietary encodings).

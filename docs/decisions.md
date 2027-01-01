# Decisions of the Copper and Code fork

Decisions taken in this fork, newest first, each with its date and its reason. This file is the
fork's own: QEMU and lcgamboa/qemu have none like it, and QEMU's manual (the `.rst` files of this
folder) does not include it.

## 2027-01-01: no CPU timer match is lost at a change of the ESP32's clock

The first of the three corrections below could lose a match. The function read the virtual time
twice: CCOUNT went on from the first reading, the timers from the second, a little later. CCOUNT
could then pass a CCOMPARE whose timer had not fired yet, and the next change of clock took the
match for one 2^32 cycles away, 18 s at 240 MHz. A change of speed is two changes of clock, so a
match that fell due during it was lost about once in 50,000 times.

The function now reads the time once, and the timer itself says on which side of CCOUNT its match is:
one that CCOUNT has just passed is due now.

**With two cores,** one can change the clock while the other writes its CCOMPARE or reads its CCOUNT:

- the writes of CCOMPARE and CCOUNT take the QEMU lock, which a change of clock holds already;
- a read of CCOUNT does not, because programs read it all the time: it is taken again if the clock
  changed under it (a `seqlock`), or CCOUNT could be seen to go back.

Measured with two programs. One core, a match due during most of the changes: none lost, early or
raised twice in 1,000,000. Two cores, one changing the speed all the time: none in 1,000,000 matches,
and CCOUNT never goes back. Found by trying the library of the release workflow, before any release,
and in the review.

## 2027-01-01: three corrections to what the merge of lcgamboa/qemu brought

Found in the review of the merge below.

- **A change of the ESP32's clock is not a CCOMPARE match.** lcgamboa/qemu now sets the CPU timers
  again when the clock changes, and raised at once every one whose match was in the past: 300
  interrupts nobody asked for in 300 changes. Now only a match still to come moves with the clock. A
  timer that has fired waits for the next write to CCOMPARE or CCOUNT, as it did before.
- **The length of the RTC memory's CRC is in words less one**, as the ROM's `calc_rtc_memory_crc`
  says: the last word of the 8 KB was left out.
- **`qemu_picsimlab_enable_spi_cs_events` holds for the C3 too**, whose SPI2 has chip selects now.

## 2026-12-31: lcgamboa/qemu merged up to `1d913c12dc`, and what is done otherwise

The branch now contains lcgamboa's `picsimlab-esp32` at
`1d913c12dcc73f03b511d803592183382d818fd9` (2026-12-10), 20 commits after the previous merge base,
`fac9a4689b` (2026-11-22). What it brings to Velxio's boards: GPIO32 and GPIO33 of the ESP32 as
outputs, its deep sleep woken by the timer or by a pad, and the SPI2 of the ESP32-C3 for programs
that poll it, as arduino-esp32 does. The four conflicts were two additions at the same place, and
both are kept.

**The host takes the QEMU lock, not `qemu_picsimlab_set_pin` and `qemu_picsimlab_set_apin`.**
lcgamboa/qemu now takes the big QEMU lock inside them, for PICSimLab, which does not. Velxio's
worker does, and calls them in places where it holds a lock of its own that its callbacks ask for
under the QEMU lock: the two threads then wait for each other. Tried with that version: a running
ESP32 stopped for good after 0.2 s of attaching and detaching a keypad or an IR receiver, and a
board that starts with a keypad waited 5 s. Without it, 40,000 rounds and 0.3 s. A later merge must
leave those lines out again, or the worker must change first.

**The flash boot watchdog of the ESP32 stays off after a reset.** The model did not arm it
at power-on, where the flag came too late, but did at the digital resets that followed, with 26M
ticks, 0.3 s, which a boot in QEMU can exceed. The first wake-up from deep sleep ended in a
`TG0WDT_SYS_RESET` and lost the RTC memory, 10 times out of 10. The watchdogs a program starts are
not touched.

Also: a transaction of the C3's SPI2 is cut at the 64 bytes of its buffer. Its length register has
18 bits, and the model read and wrote past the buffer.

## 2026-12-08: release `velxio-2026.12.08`; a sentence added to the notes of the November releases

`velxio-2026.12.08` is the first release whose archive carries Espressif's notices for the ROM
images (the entry below). A tag is not moved here, so the archive was tried before the tag
existed: the release workflow was run by hand on the default branch, which builds the archive and
publishes nothing, and its archive was checked (the five `ESP32-ROMS*` files are in it, the four
images match `ESP32-ROMS.sha256`, Velxio's `scripts/fetch-prebuilt.sh` copies them next to the
images). The tag was made on the same commit, and the published archive passed the same checks.

The archives of the four releases of November (`velxio-2026.11.26`, `velxio-2026.11.27`,
`velxio-2026.11.27b`, `velxio-2026.11.27c`) have the four images and no notice file: each was
downloaded and listed on this date. Those releases, their tags and their archives stay as they
are. On the owner's word, one sentence was added to the notes of each, below the text the workflow
wrote and without changing it: it says that the archive does not carry the notices and points to
`velxio-2026.12.08`. One sentence was added the same way to the notes of `velxio-2026.12.08`,
saying what the `ESP32-ROMS*` files are. The reason: who reaches an old release learns what its
archive lacks and where the archive that has it is.

The notes the workflow writes for a release are not changed: a later release will not mention the
`ESP32-ROMS*` files in its notes unless the sentence is added by hand.

## 2026-12-08: the release archive carries Espressif's notices for the ROM images

The archive of a release has four ESP32 boot ROM images, copied from `pc-bios/`. It said of them
only "the ESP32 ROMs are Espressif's". Now it carries, next to them:

- `ESP32-ROMS.txt`: whose the images are, where they come from, and what Espressif states of the
  copyright of these ROMs and of the licence it gives for them as ELF files, quoted in full with
  its source;
- `ESP32-ROMS-Apache-2.0.txt`: the licence that statement names;
- `ESP32-ROMS-THIRD-PARTY.txt` and `ESP32-ROMS-COPYING.NEWLIB.txt`: the third-party software
  Espressif lists inside its ROMs, with the licence texts;
- `ESP32-ROMS.sha256`: the checksums of the four images.

The texts are in `.github/workflows/scripts/velxio-roms/` and `velxio-package.sh` copies them.

What was found, and what was not:

- espressif/qemu, where the images come from, states no copyright and no licence for them.
- Espressif states both for the same ROMs in espressif/esp-rom-elfs: its copyright, and the Apache
  License 2.0 for "the ELF files in this repository".
- Three of the four images hold, byte for byte, the code and data of those ELF files (over 99.3 %
  of each image; nearly all the rest is zero). The fourth, `esp32-v3-rom-app.bin`, differs from
  the first in 102 bytes; where those lie in stretches of 16 bytes or more (five stretches, 32 of
  the bytes), no published ELF file has them. The other 70 were not looked for.
- Nothing says in so many words that the licence of the ELF files covers the images of
  espressif/qemu, nor the 102 bytes. `ESP32-ROMS.txt` says what was compared and with which
  result, and leaves that conclusion to the reader.

The images stay in the archive: the owner's decision, on the same day. Taking them out of it
would not take them out of what is distributed, since they are in `pc-bios/` of this repository,
as in every fork of espressif/qemu, and in the Docker image of the Velxio fork, which is built
from the archive's files. And it would stop every ESP32, ESP32-S3 and ESP32-C3 board of Velxio
until it took the same files from elsewhere: each machine looks for its image next to the library
and exits without it. Espressif's own archive of QEMU (release `esp-develop-9.2.2-20261109`)
ships the same four files, with the same SHA-256.

The files sit flat in the archive, next to the images, and not in a folder: Velxio's
`scripts/fetch-prebuilt.sh` copies the files of the archive's top directory one by one.

`velxio-package.sh` checks the four images against `ESP32-ROMS.sha256` and stops when one differs:
the texts were written for these images, and a new image wants its licence read again.

No licence file of QEMU was changed.

## 2026-12-08: the fork's note at the top of README.md, upstream's text whole below it

GitHub shows `README.md` as the page of this repository (it has a `README.rst` too, QEMU's own).
`README.md` was upstream's, word for word, so nothing said what this fork is. The note comes
first; a divider follows, and upstream's `README.md` unchanged. To check (it prints nothing when
the two are the same; `fac9a4689b` is in the history of this branch, and a shallow clone that
stops short of it has to fetch it first):

```bash
n=$(grep -n '^> `fac9a4689b`)\.$' README.md | cut -d: -f1)
tail -n +$((n + 2)) README.md | cmp - <(git show fac9a4689b:README.md)
```

When upstream is merged again, put its `README.md` below the divider as it is, and update the
commit that the note and the divider name.

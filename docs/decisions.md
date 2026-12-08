# Decisions of the Copper and Code fork

Decisions taken in this fork, newest first, each with its date and its reason. This file is the
fork's own: QEMU and lcgamboa/qemu have none like it, and QEMU's manual (the `.rst` files of this
folder) does not include it.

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

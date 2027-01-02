/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * before.h: an update of a macOS that is there already: what Apple's installer has fetched, and whether the macOS from before is still on the drive. Only reads */
#ifndef BEFORE_H
#define BEFORE_H
#include "apfs.h"
/* Whether planckBoot can start the macOS of the volume group that `volume` names (boot-volume); whatever else is missing, macos() says. 1: its system volume is on this drive, and the local policy in force, by the numbers in `bank`, lies beside it. 2: no policy for these numbers is there, as behind "Erase All Content and Settings",
 * but its volume Preboot names the approval that it last started with. 0: not so, as on a new drive with the settings of an old one. `block`: 4096 bytes, aligned */
int before_there(struct apfs *a, struct disk d, u8 *block, const u8 *bank, const char *volume);
/* The build and the version of the macOS that waits on the installer's volume `name`. 1: the build is known; 0: it is not said there. `version`: "" if that is not said. `room`: 64 KiB, aligned to 4096 */
int before_fetched(struct apfs *a, struct disk d, u8 *block, const char *name, u8 *room, char build[16], char version[16]);
/* The long version (boot.h, manifest_text()) of the macOS of the volume group that `volume` names, out of the approval that its local policy names; the proposed policy first, if `bank` says that it counts, as macos() does. Its length; 0: not known, and macos() says why.
 * Nothing is verified here: macos() does that with the same files. `room`: 1 MiB, aligned to 4096 */
int before_version(struct apfs *a, struct disk d, u8 *block, const u8 *bank, const char *volume, u8 *room, char version[32]);
/* Without a local policy. Apple's eraser removes those of every macOS; a real Mac then goes through Recovery, is activated and gets a new one there, which a board cannot. What else a policy would say is on the volume Preboot, which has to be mounted in `a`:
 * which approval counts, the 96 letters of /<group>/boot/active, and the fingerprint of the cryptexes' approval: the one for this very machine, which has its number in the name (`id`: unique-chip-id), as macOS takes it, else the one for its kind (`kind`: target-sub-type of the tree). Both are what a policy in force has as nsih and spih. 1: there, 0: not. `block`: 4096 bytes; `room`: 1 MiB, both aligned to 4096 */
int before_active(struct apfs *a, const char group[37], u8 *block, u8 nsih[48]);
int before_cryptexes(struct apfs *a, const char group[37], const char *kind, u64 id, u8 *room, u8 spih[48]);
#endif

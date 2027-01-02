/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * boot.h: what the installed macOS has to be told at its start, from Apple's own files. No drive, no tree: only bytes in, bytes out */
#ifndef BOOT_H
#define BOOT_H
#include "disk.h"
#define ROOT_HASH 208u                  /* the kernel's file system wants exactly this: version 2, 0, kind of hash 1, its size 32, then room for three hashes (blocks of 4, 8, 16 KiB) of 64 bytes each */

/* The volume group in the settings' boot-volume, "<kind>:<container>:<group>", as text and as the 16 bytes of a volume's superblock. 0: right */
int boot_group(const char *setting, char text[37], u8 bytes[16]);
/* Whether somebody has chosen another macOS than the usual one: 1, `once` (alt-boot-volume, which Apple's start page writes after a plain click) names another volume group than `usual` (boot-volume). `group`: that one's */
int boot_other(const char *usual, const char *once, u8 group[16]);
/* Which of the seven numbers in boop-storage-nonces names the local policy in force: 3, the proposed one, while boop-storage-misc begins with 2, else 1.
 * AppleVPBootPolicy: 0, 1, 4 are the remote, local, recovery policy's in force, 2, 3, 5 the proposed ones */
int boot_policy_slot(const u8 *misc, int size);
/* boop-storage-misc, as AppleVPBootPolicy reads it: if it is not there, it is 24 zeros, and none of the numbers is being changed. Apple's "Erase All Content and Settings" leaves it out. How many bytes there are, -1: more than 24 */
int boot_policy_state(const u8 *bank, u8 misc[24]);
/* The manifest (IM4M) in an IMG4 file, with its own head: where it begins, and its size. 0: right */
int img4_manifest(const u8 *b, u32 size, u32 *at, u32 *length);
/* The approval that hangs on a file which is to be started. 1: there is one, as img4_manifest() says; 0: the file is a bare IM4P and has none; -1: it is an IMG4 file without a whole approval, or neither of the two */
int img4_approval(const u8 *b, u32 size, u32 *at, u32 *length);
/* A property of a manifest. OCTET STRING: exactly `width` bytes; INTEGER and BOOLEAN: a number of `width` bytes, as the kernel's extensions read it. 1: found; 0: not there; -1: of another form, or two that differ */
int manifest_value(const u8 *m, u32 size, const char *tag, u8 *to, u32 width);
const u8 *manifest_object(const u8 *m, u32 size, const char *type, u32 *length);      /* the properties of the first object of that name, for manifest_value(); 0: none */
int policy_value(const u8 *m, u32 size, const char *tag, u8 *to, u32 width);          /* as manifest_value(), of a local policy without its certificates */
/* A text among the properties of the machine in a manifest ("MANP"), such as "love", the long version of the macOS that it was given for: 26.3.91.0.0,0. Its length; 0: not there; -1: of another form, longer than `room` with the zero, or two that differ */
int manifest_text(const u8 *m, u32 size, const char *tag, char *to, u32 room);
/* The build of a long version: 26.3.91.0.0,0 is 26C91. 0: right; -1: not such a version, or one of a beta (its fourth number is not 0), of which this is not known */
int boot_build(const char *version, char to[16]);
/* Where a local policy lies on the volume iSCPreboot, by its number of 16 bytes. The path's length */
u32 boot_policy_path(const char group[37], const u8 number[16], char to[160]);
/* The contents of root_hash.img4 ("isys") or base_system_root_hash.img4 ("csys"), if the approval names just this file. 0: right; -1: not such a file; -2: another one than the approval names */
int root_hash(const u8 *file, u32 size, const char *type, const u8 *ticket, u32 ticket_size, u8 to[ROOT_HASH]);
/* Whether the approval names just this file: the IM4P in it, of this type, by its SHA-384. 0: right; -1: not such a file; -2: another one than the approval names */
int approved(const u8 *file, u32 size, const char *type, const u8 *ticket, u32 ticket_size);
/* A list of programs that count as Apple's (a trust cache's module, version 2), as strict as the kernel, which panics over a wrong one: version, u8 uuid[16], number, then for each program 20 bytes of its fingerprint and 4 of kind, in rising order. Answers the number; 0: not such a list */
u32 trust_module(const u8 *m, u64 size);
/* The flags of System Integrity Protection (lp-sip0) that macOS gets: `now`, the tree's, without the one that lets root write to protected folders. With that one a program that was changed after it was signed still starts. Only if the image has a list of
 * our own (`ours`), and only once PitayaSetup has written, as `done`, the number of the job that the image has (`job`; 0: none): it installs into such folders, and a new number opens them again */
u32 boot_protection(u32 now, u32 ours, u32 job, const char *done);
u32 boot_job(const char *done);                                                /* the number in `done`; 0: none */
/* The name of a setting that belongs to one macOS: `name` and the first 8 letters of its volume group, as the settings are the machine's and there may be more than one macOS on it. At most 21 letters and the zero.
 * pitaya-setup-...: there PitayaSetup writes that number */
void boot_named(const char *name, const char *group, char to[22]);
/* Whether this start of macOS has a login in text in place of the desktop: the setting pitaya-text-... is "1". `can`: whether this start can give it. The setting is taken out of the bank in any case, which the kernel gets and saves: macOS sets it anew when
 * the login is there, so one that saves and does not come so far has its desktop at the next start. 1: a login in text; 0: nobody asks for it; -1: asked for, and not given */
int boot_text(u8 *bank, const char *group, int can);
/* What such a start takes of the kernel's arguments: the keyboard for the console, the kernel's text, and all of it on the monitor. As one piece behind what is there, the owner's own too, as the last of two equal ones counts. `line`: 1024 bytes with the zero.
 * 1: there is room for all of it; `add`: it stands there now */
int boot_text_words(u8 *line, int add);
/* com.apple.os.update-<the first hash>: the snapshot that macOS starts from. 85 bytes with the zero */
void root_snapshot(const u8 blob[ROOT_HASH], char to[85]);
void upper_hex(const u8 *from, u32 bytes, char *to);                            /* and a zero */
#endif

/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * before.c: see before.h */
#include "before.h"
#include "boot.h"
#include "nvme.h"
#include "settings.h"
#include "stage.h"

int before_fetched(struct apfs *a, struct disk d, u8 *block, const char *name, u8 *room, char build[16], char version[16])
{
    u64 start; struct apfs_file f; int found = 0; build[0] = version[0] = 0;
    for (u32 i = 0; !found && (start = gpt_find(d, gpt_apfs, i, block)); i++) found = !apfs_open(a, d, start) && !apfs_mount(a, name, 0);
    if (!found || apfs_find(a, "/Info.plist", &f) || !f.size || f.size > 0x10000 || apfs_read(a, &f, 0, room, f.size)) return 0;
    if (stage_string(room, f.size, "ProductVersion", version, 16) < 1) version[0] = 0;
    if (stage_string(room, f.size, "Build", build, 16) < 1) build[0] = 0;
    return build[0] != 0;
}

static u32 whole(struct apfs *a, const char *path, u8 *room) { struct apfs_file f; return apfs_find(a, path, &f) || !f.size || f.size > 0x100000 - BLOCK || apfs_read(a, &f, 0, room, f.size) ? 0 : f.size; }
static u32 joined(char *to, u32 n, const char *more) { while (*more) to[n++] = *more++; to[n] = 0; return n; }
int before_active(struct apfs *a, const char group[37], u8 *block, u8 nsih[48])
{
    char path[64]; struct apfs_file f; (void)joined(path, joined(path, joined(path, 0, "/"), group), "/boot/active");
    if (apfs_find(a, path, &f) || f.size < 96 || f.size > 97 || apfs_read(a, &f, 0, block, f.size) || (f.size == 97 && block[96] != '\n')) return 0;
    for (u32 i = 0; i < 96; i++) { const u8 c = block[i]; const int v = c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; if (v < 0) return 0; nsih[i / 2] = i % 2 ? nsih[i / 2] << 4 | v : v; }
    return 1;
}
int before_cryptexes(struct apfs *a, const char group[37], const char *kind, u64 id, u8 *room, u8 spih[48])
{
    char path[128]; u32 n = joined(path, joined(path, joined(path, 0, "/"), group), "/cryptex1/current/apticket."), k = 0;
    for (; kind[k] && k < 24; k++) { const char c = kind[k]; path[n++] = c >= 'A' && c <= 'Z' ? c | 32 : c; if (!((c >= '0' && c <= '9') || ((c | 32) >= 'a' && (c | 32) <= 'z'))) return 0; }
    if (!k || kind[k]) return 0;
    u32 size = 0; for (int way = 0; way < 3 && !size; way++) {                  /* the number with 16 digits; without zeros in front, if it has any; no number */
        u32 m = n; int digits = 16; while (way == 1 && digits > 1 && !(id >> (4 * digits - 4))) digits--;
        if (way == 1 && digits == 16) continue;
        if (way < 2) { path[m++] = '.'; while (digits--) path[m++] = "0123456789ABCDEF"[id >> 4 * digits & 15]; }
        (void)joined(path, m, ".im4m"); size = whole(a, path, room);
    }
    if (!size) return 0;
    sha384(room, size, spih); return 1;
}
/* The approval of the macOS in `group`: the path of its file, by its fingerprint */
static void approval(char path[256], const char group[37], const u8 nsih[48])
{
    u32 n = joined(path, joined(path, joined(path, 0, "/"), group), "/boot/"); upper_hex(nsih, 48, path + n); (void)joined(path, n + 96, "/System/Library/Caches/apticket.der");
}
static int preboot(struct apfs *a, struct disk d, u8 *block, const u8 id[16])
{
    u64 start; int found = 0; for (u32 i = 0; !found && (start = gpt_find(d, gpt_apfs, i, block)); i++) found = !apfs_open(a, d, start) && !apfs_look(a, 0, APFS_SYSTEM, id);
    return found && !apfs_mount(a, 0, APFS_PREBOOT);
}
int before_there(struct apfs *a, struct disk d, u8 *block, const u8 *bank, const char *volume)
{
    char group[37], path[256]; u8 id[16], numbers[112], nsih[48]; u64 start; struct apfs_file f; int found = 0;
    if (boot_group(volume, group, id)) return 0;
    for (u32 i = 0; !found && (start = gpt_find(d, gpt_apfs, i, block)); i++) found = !apfs_open(a, d, start) && !apfs_look(a, 0, APFS_SYSTEM, id);
    if (!found || !(start = gpt_find(d, gpt_isc, 0, block)) || apfs_open(a, d, start) || apfs_mount(a, "iSCPreboot", APFS_PREBOOT)) return 0;
    if (settings_bytes(bank, "boop-storage-nonces", numbers, sizeof numbers) == sizeof numbers) {
        (void)boot_policy_path(group, numbers + 16, path); const int r = apfs_find(a, path, &f); if (!r) return f.size != 0;      /* number 1: the one in force (boot_policy_slot()) */
        if (r != APFS_NOT_FOUND) return 0;
    }
    if (!preboot(a, d, block, id) || !before_active(a, group, block, nsih)) return 0;
    approval(path, group, nsih); return !apfs_find(a, path, &f) && f.size ? 2 : 0;
}
int before_version(struct apfs *a, struct disk d, u8 *block, const u8 *bank, const char *volume, u8 *room, char version[32])
{
    char group[37], path[256]; u8 id[16], numbers[112], misc[24], nsih[48]; u64 start; u32 size = 0, at, length;
    if (boot_group(volume, group, id)) return 0;
    if (!(start = gpt_find(d, gpt_isc, 0, block)) || apfs_open(a, d, start) || apfs_mount(a, "iSCPreboot", APFS_PREBOOT)) return 0;
    const int known = settings_bytes(bank, "boop-storage-nonces", numbers, sizeof numbers) == sizeof numbers; int r = APFS_NOT_FOUND; struct apfs_file f;
    for (int slot = boot_policy_slot(misc, boot_policy_state(bank, misc)); known; slot = 1) { (void)boot_policy_path(group, numbers + 16 * slot, path); r = apfs_find(a, path, &f); size = r ? 0 : whole(a, path, room); if (r != APFS_NOT_FOUND || slot == 1) break; }
    if (r != APFS_NOT_FOUND && (!size || img4_manifest(room, size, &at, &length) || policy_value(room + at, length, "nsih", nsih, 48) != 1)) return 0;
    if (!preboot(a, d, block, id) || (r == APFS_NOT_FOUND && !before_active(a, group, block, nsih))) return 0;
    approval(path, group, nsih); size = whole(a, path, room); const int n = size ? manifest_text(room, size, "love", version, 32) : 0; return n > 0 ? n : 0;
}

/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * stage.c: see stage.h. The kernel keeps the settings in a ring of 16 banks and only ever writes the next one, so the bank from before a failed second stage is still there: it is handed on again, and nothing has to be put back.
 * What Apple's tools leave behind in the settings:
 *   boot-command = upgrade                                     the installer's first part is done, or its second one was cut off in its last seconds, where Apple wants it again
 *   ota-outcome = initial_monitor, initial_engine, ..._failure, back_to_original_os, without that command     the second stage has begun and did not end
 *   one-time-boot-command = post-upgrade, or boop-storage-misc begins with 2 after a success      the policy is only proposed: the first start after the installation
 *   boop-storage-misc begins with 1, and a volume is named     macOS
 *   boop-storage-misc is not there or begins with 0, its seven numbers (boop-storage-nonces) and boot-volume are there, and no word of an installation      macOS, behind "Erase All Content and Settings", which clears the settings and
 *                                                              puts only these back, or behind an update that was given up (stage_back()). In the first start after that AppleVPBootPolicy saves boop-storage-misc again: zeros, and a counter of the local policy behind them.
 *                                                              An installation has it before it has the numbers, and there it begins with 2
 *   the same, but it begins with 2      macOS, and an update of it was still being prepared: nothing of macOS itself has been changed yet. In a first installation no boot-volume is there
 *   boot-volume alone: neither boop-storage-misc nor the numbers      macOS, behind "Erase All Content and Settings" on a board: Apple's eraser puts the numbers back only in a virtual machine. But before it wipes the settings it has the policies given up
 *                                                              (boop-storage-misc: 1 1 1; the number 0 becomes number 6, by which a policy that is there still counts; 0, 2 and 3 are new), and the kernel saves at each of these steps. So an older bank has
 *                                                              both as they belong together, and they go back from there, for Recovery's policy and for those to come: the eraser has removed macOS's own (before_there()). If they are overwritten, macOS starts all the same.
 *                                                              Cut off before boot-volume is back: that as well, if that 1 in the third byte says that an eraser was at work
 *   boot-command = recover-system                              nothing: the kernel did not find its drive for a minute, says so and restarts. Recovery would not find it either, so the same start is tried again
 *   boot-command = recover                                     Recovery, once: one.c takes the command out of what the kernel gets and saves
 *   recovery-boot-mode = ignition-failure or another word      Recovery, once, as on a Mac: macOS could not start and asks for it. An installation whose second stage waits or did not end goes first
 *   anything else                                              the first part of the installation never ended, or never began */
#include "settings.h"
#include "stage.h"

static int is(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static void get(const u8 *bank, const char *name, char *to, u32 room) { if (settings_text(bank, name, to, room) < 0) to[0] = 0; }
/* macOS saves the word with a zero behind it, so as bytes */
static int asks(const u8 *bank, char word[24])
{
    u8 b[64]; const int n = settings_bytes(bank, "recovery-boot-mode", b, sizeof b); int k = 0;
    for (int i = 0; i < n && b[i] && k < 23; i++) word[k++] = (b[i] >= 'a' && b[i] <= 'z') || b[i] == '-' ? b[i] : '?';
    word[k] = 0; return k > 0;
}
static int policy(const u8 *bank) { u8 misc[24]; const int n = settings_bytes(bank, "boop-storage-misc", misc, sizeof misc); return n > 0 ? misc[0] : 0; }

/* The newest whole bank of those in `left`, which loses it; its number, -1: none; -2: the chip does not read */
static int take(int (*read)(u32, u8 *, u32), u32 *left, const u32 *age, u8 *bank, u32 *generation)
{
    while (*left) {
        u32 best = 32; for (u32 i = 0; i < SETTINGS_BANKS; i++) if ((*left >> i & 1) && (best == 32 || age[i] >= age[best])) best = i;
        *left &= ~(1u << best); const int r = settings_bank(read, best, bank, generation);
        if (r) return r < 0 ? r : (int)best;
    }
    return -1;
}

int stage_choose(int (*read)(u32, u8 *, u32), u8 *bank, u8 *spare, struct stage *s)
{
    u32 age[SETTINGS_BANKS], left = 0, other; char command[32], once[32], outcome[40], result[32], mine[64], theirs[64]; int n, k = 0;
    *s = (struct stage){ .kind = STAGE_RECOVERY, .why = "" };
    for (u32 i = 0; i < SETTINGS_BANKS; i++) {                                  /* first only what looks like the head of a bank; whether it is whole, take() sees */
        u8 h[32]; int fine = 0;
        for (int again = 0; again < 3 && !fine; again++) { if (read(SETTINGS_FIRST + i * SETTINGS_BANK, h, 32)) return -2; fine = h[0] == 0x5a && h[4] == '2' && h[5] == 'n' && h[6] == 'v'; if (!fine && h[0] == 0xff && h[1] == 0xff) break; }
        age[i] = le32(h + 20); if (fine) left |= 1u << i;
    }
    if ((n = take(read, &left, age, bank, &s->generation)) == -2) return -2;
    if (n < 0) {
        /* No whole bank. A blank chip is all ff. One bank alone that is neither: the very first save was cut off, and the kernel writes over it. More than that is something else, which is not ours to write over */
        u32 used = 0;
        for (u32 i = 0; i < SETTINGS_BANKS; i++) { if (read(SETTINGS_FIRST + i * SETTINGS_BANK, spare, SETTINGS_BANK)) return -2; int blank = 1; for (u32 b = 0; b < SETTINGS_BANK; b++) blank &= spare[b] == 0xff; used += !blank; }
        if (used > 1) return -1;
        settings_fresh(bank); s->fresh = 1; s->generation = 0; s->why = used ? "the first save of the settings was cut off" : "no settings in the chip: a new machine"; return 0;
    }
    s->newest = s->from = n; get(bank, STAGE_NOTE, s->mark, sizeof s->mark); get(bank, "boot-volume", s->boot, sizeof s->boot); get(bank, "alt-boot-volume", s->alt, sizeof s->alt);
    get(bank, "boot-command", command, sizeof command); get(bank, "one-time-boot-command", once, sizeof once); get(bank, "ota-outcome", outcome, sizeof outcome); get(bank, "ota-result", result, sizeof result);
    const int slot = policy(bank);
    if (is(command, "upgrade")) { s->update = 1; s->kind = STAGE_UPDATE; s->why = "the installer's first part is done"; return 0; }
    if (is(command, "recover")) { s->kind = STAGE_RECOVERY; s->why = "the settings ask for it (boot-command = recover)"; return 0; }
    if (is(outcome, "initial_monitor") || is(outcome, "initial_engine") || is(outcome, "initial_engine_failure") || is(outcome, "initial_engine_no_return") || is(outcome, "back_to_original_os")) {
        /* Again, with the settings from before it: the newest older bank of the same installation that still says so. Each attempt leaves one bank with initial_monitor */
        s->update = 1; s->reverted = is(outcome, "back_to_original_os"); get(bank, "ota-uuid", mine, sizeof mine); s->failed = is(outcome, "initial_monitor");
        while ((k = take(read, &left, age, spare, &other)) >= 0) {
            get(spare, "ota-uuid", theirs, sizeof theirs); if (!mine[0] || !is(mine, theirs)) break;
            get(spare, "boot-command", command, sizeof command); get(spare, "ota-outcome", outcome, sizeof outcome);
            if (is(command, "upgrade")) { for (u32 i = 0; i < SETTINGS_BANK; i++) bank[i] = spare[i]; s->from = k; s->kind = STAGE_UPDATE; if (!s->failed) s->failed = 1; s->why = "the second part of the installation did not end"; return 0; }
            s->failed += is(outcome, "initial_monitor");
        }
        if (k == -2) return -2;
        s->why = "the second part of the installation did not end, and the settings to repeat it are gone"; return 0;
    }
    if (asks(bank, s->asked)) { s->kind = STAGE_RECOVERY; s->why = "macOS asks for it (recovery-boot-mode)"; return 0; }
    if (is(once, "post-upgrade")) { s->kind = STAGE_FIRST; s->why = "the installation is done"; return 0; }
    if (slot == 2 && (is(outcome, "initial_engine_fail_forward") || is(outcome, "initial_engine_success") || is(outcome, "success"))) {
        /* The word is taken out of the settings by the start itself, so a bank like this one means that such a start did not end. Not so after fail_forward: there the second stage was cut off in its last seconds */
        s->kind = STAGE_FIRST; s->why = "the first start after the installation did not end";
        if (is(outcome, "initial_engine_fail_forward")) {                       /* there the volume is not named yet; its group is, as target-uuid (the same in two installations) */
            char group[37]; get(bank, "target-uuid", group, sizeof group);
            if (!s->boot[0] && !s->alt[0] && group[0]) { s->alt[0] = s->alt[1] = ':'; for (u32 i = 0; i < 37; i++) s->alt[2 + i] = group[i]; }
            s->why = "the second part of the installation was cut off in its last seconds, behind Apple's point of no return"; return 0;
        }
        s->failed = 1;
        while ((k = take(read, &left, age, spare, &other)) >= 0) { get(spare, "one-time-boot-command", once, sizeof once); get(spare, "ota-outcome", outcome, sizeof outcome); if (once[0] || policy(spare) != 2 || !is(outcome, "success")) break; s->failed++; }
        return k == -2 ? -2 : 0;
    }
    if (slot == 1 && (s->boot[0] || s->alt[0])) { s->kind = STAGE_MACOS; s->why = "macOS is installed"; return 0; }
    u8 numbers[112], misc[24] = { 0 }; const int known = !settings_there(bank, "boop-storage-misc") || (settings_bytes(bank, "boop-storage-misc", misc, sizeof misc) == sizeof misc && (!misc[0] || misc[0] == 2));
    if (s->boot[0] && known && settings_bytes(bank, "boop-storage-nonces", numbers, sizeof numbers) == sizeof numbers
        && (!settings_there(bank, "boot-command") || is(command, "recover-system")) && !settings_there(bank, "one-time-boot-command") && !settings_there(bank, "ota-outcome")) {
        s->kind = STAGE_MACOS; s->quiet = misc[0] ? 2 : 1; s->why = misc[0] ? "macOS is installed, and an update of it was still being prepared" : "macOS is installed (its settings were erased, or an update was given up)";
        if (misc[0]) s->alt[0] = 0;                                             /* the update's own, and not somebody's choice */
        return 0;
    }
    if (known && misc[0] != 2 && !settings_there(bank, "boop-storage-nonces") && !s->alt[0] && (!settings_there(bank, "boot-command") || is(command, "recover-system")) && !settings_there(bank, "one-time-boot-command") && !settings_there(bank, "ota-outcome")) {
        while (!settings_there(bank, "boop-storage-misc") && (k = take(read, &left, age, spare, &other)) >= 0) {
            char volume[128]; get(spare, "boot-volume", volume, sizeof volume); if (s->boot[0] && volume[0] && !is(volume, s->boot)) break;      /* from before this macOS */
            const int state = settings_bytes(spare, "boop-storage-misc", misc, sizeof misc); if (!settings_there(spare, "boop-storage-nonces") && !settings_there(spare, "boop-storage-misc")) continue;        /* wiped, too */
            if (!volume[0] || settings_bytes(spare, "boop-storage-nonces", numbers, sizeof numbers) != sizeof numbers || (!s->boot[0] && (state != sizeof misc || misc[2] != 1))) break;
            if (settings_take(bank, spare, "boop-storage-nonces") || (state == sizeof misc && misc[0] == 1 && settings_take(bank, spare, "boop-storage-misc")) || (!s->boot[0] && settings_take(bank, spare, "boot-volume"))) break;
            for (u32 i = 0; i < sizeof volume; i++) s->boot[i] = volume[i];
            s->kind = STAGE_MACOS; s->quiet = 1; s->wiped = k + 1; s->why = "macOS is installed (it was erased, and the numbers of its policy with it: they are back from an older save)"; return 0;
        }
        if (k == -2) return -2;
        if (s->boot[0]) { s->kind = STAGE_MACOS; s->quiet = 1; s->why = "macOS is installed (it was erased, and the numbers of its policy are gone)"; return 0; }       /* AppleVPBootPolicy makes new ones */
    }
    s->why = "the first part of the installation did not end"; return 0;
}

int stage_back(u8 *bank)
{
    static const char *const words[] = { "boot-command", "one-time-boot-command", "recovery-boot-mode", "alt-boot-volume", "boop-storage-misc", "target-uuid", "update-volume", "ota-uuid", "ota-outcome", "ota-snapshot-update", "ota-retry-enabled", "ota-reboot-retry-zone", "upgrade-retry" };
    char volume[128]; u8 numbers[112]; for (u32 i = 0; i < sizeof words / sizeof *words; i++) (void)settings_drop(bank, words[i]);
    get(bank, "boot-volume", volume, sizeof volume); return volume[0] && settings_bytes(bank, "boop-storage-nonces", numbers, sizeof numbers) == sizeof numbers;
}
int stage_way(const struct stage *s, int found, int able, int old)
{
    if (!s->update) return s->kind;
    if (old && (s->kind != STAGE_UPDATE || s->reverted || !found || !able)) return STAGE_MACOS;
    return s->kind != STAGE_UPDATE || !found ? STAGE_RECOVERY : able ? STAGE_UPDATE : STAGE_STOP;
}

int stage_trial(const struct stage *s, int start, int once) { return s->kind == STAGE_MACOS && start == STAGE_MACOS && !s->update && s->quiet != 2 && !once; }

static const char letters[] = "RUFM";
static int letter(char c) { for (int i = 0; i < 4; i++) if (letters[i] == c) return i; return -1; }
static u32 number(const char **p) { u32 v = 0, n = 0; if (**p == ' ') ++*p; for (; **p >= '0' && **p <= '9' && n < 4; ++*p, n++) v = v * 10 + (**p - '0'); return n ? v : 0; }
static char *decimal(char *to, u32 v) { char t[10]; int n = 0; do t[n++] = '0' + v % 10; while (v /= 10); while (n) *to++ = t[--n]; return to; }

static u32 crc(const u8 *b, u32 n) { u32 c = ~0u; while (n--) { c ^= *b++; for (int i = 0; i < 8; i++) c = c >> 1 ^ (c & 1 ? 0xedb88320 : 0); } return ~c; }
static const char magic[] = "PISTART2";
void stage_record(const struct stage_past *now, u32 count, u32 generation, u32 image, struct stage_record *r)
{
    for (int i = 0; i < 8; i++) r->magic[i] = magic[i];
    r->count = count; r->generation = generation; r->image = image; r->meant = now->meant; r->started = now->started; r->times = now->times; r->dead = now->dead; r->sum = crc((const u8 *)r, sizeof *r - 4);
}
int stage_recall(const struct stage_record *r, u32 count, u32 generation, u32 image, struct stage_past *p)
{
    for (int i = 0; i < 8; i++) if (r->magic[i] != (u8)magic[i]) return 0;
    if (r->sum != crc((const u8 *)r, sizeof *r - 4) || r->meant > STAGE_MACOS || r->started > STAGE_MACOS || !count || r->count + 1 != count || r->image != image) return 0;
    *p = (struct stage_past){ r->meant, r->started, r->times + 1, r->generation == generation ? r->dead + 1 : 0 }; return 1;
}

void stage_read_note(const char *mark, u32 count, u32 image, struct stage_past *p)
{
    *p = (struct stage_past){ -1, -1, 0, 0 }; const int meant = mark[0] ? letter(mark[0]) : -1, started = meant < 0 ? -1 : letter(mark[1]); if (started < 0) return;
    const char *q = mark + 2; const u32 a = number(&q), b = number(&q); u32 its = 0; int n = 0; if (*q != ' ') return;
    for (q++; n < 8; n++, q++) { const int c = *q >= '0' && *q <= '9' ? *q - '0' : *q >= 'a' && *q <= 'f' ? *q - 'a' + 10 : -1; if (c < 0) return; its = its << 4 | c; }
    if (*q || its != image || !a || a > b || b >= count) return;       /* the last: the power was off since then */
    *p = (struct stage_past){ meant, started, count - a, count - b - 1 };
}
int stage_next(const struct stage_past *p) { return p->meant >= 0 && p->dead < 2; }
void stage_note(const struct stage_past *now, u32 count, u32 image, char note[32])
{
    char *q = note; note[0] = 0; if (!count) return;
    *q++ = letters[now->meant]; *q++ = letters[now->started]; *q++ = ' '; q = decimal(q, now->times < count ? count - now->times : 1); *q++ = ' '; q = decimal(q, count); *q++ = ' '; for (int i = 28; i >= 0; i -= 4) *q++ = "0123456789abcdef"[image >> i & 15]; *q = 0;
}

int stage_limit(const struct stage_past *p, int wanted, u32 failed, int old, u32 *came, struct stage_past *now)
{
    const int before = p->meant == wanted, instead = before && p->started != wanted && wanted == STAGE_UPDATE; int start = wanted; *came = failed; *now = (struct stage_past){ wanted, wanted, before ? p->times : 0, p->meant < 0 ? 0 : p->dead };
    if (now->dead > *came) *came = now->dead;
    if (instead && old && p->started == STAGE_MACOS && now->times < STAGE_OLD) start = STAGE_MACOS;      /* it saved nothing, else the settings would not speak of the update any more */
    else if (wanted == STAGE_RECOVERY || instead) { start = STAGE_RECOVERY; if (now->times > *came) *came = now->times; if (now->times >= STAGE_RECOVERIES) start = STAGE_STOP; }
    else {
        if (wanted != STAGE_MACOS && now->times > *came) *came = now->times;    /* a macOS that is started often is no failure */
        if (*came >= STAGE_MOST && wanted == STAGE_UPDATE) { start = old ? STAGE_MACOS : STAGE_RECOVERY; now->times = 0; }       /* once a macOS is there, only boot-command = recover leads to Recovery */
    }
    if (now->dead >= STAGE_DEAD || (wanted == STAGE_FIRST && now->times >= STAGE_DEAD)) start = STAGE_STOP;       /* by the starts since the power came on, so that switching it off and on is a new try */
    if (start != STAGE_STOP) now->started = start;
    return start;
}

int stage_config(const u8 *t, u32 size)
{
    static const char *const known[] = { "settings=chip", "settings=partition" }; int found = 0; u32 at = 0;
    if (size >= 3 && t[0] == 0xef && t[1] == 0xbb && t[2] == 0xbf) at = 3;
    while (at < size) {
        u32 e = at; while (e < size && t[e] != '\n' && t[e] != '\r') e++;
        u32 last = e; while (last > at && (t[last - 1] == ' ' || t[last - 1] == '\t')) last--;
        if (last > at && t[at] != '#') {
            int which = 0; for (int i = 0; i < 2; i++) { u32 k = 0; while (known[i][k] && at + k < last && t[at + k] == (u8)known[i][k]) k++; if (!known[i][k] && at + k == last) which = i + 1; }
            if (!which || found) return -1;
            found = which;
        }
        at = e + 1;
    }
    return found ? found : -1;
}

static u32 behind(const u8 *t, u32 size, u32 at, const char *word)              /* the place behind the next `word`, 0: none */
{
    u32 n = 0; while (word[n]) n++;
    for (; size >= n && at <= size - n; at++) { u32 k = 0; while (k < n && t[at + k] == (u8)word[k]) k++; if (k == n) return at + n; }
    return 0;
}
int stage_string(const u8 *t, u32 size, const char *name, char *to, u32 room)
{
    for (u32 at = 0; (at = behind(t, size, at, "<key>"));) {
        u32 k = 0; while (name[k] && at + k < size && t[at + k] == (u8)name[k]) k++;
        if (name[k] || at + k >= size || t[at + k] != '<') continue;
        const u32 end = behind(t, size, at + k, "</key>"); u32 v = end; if (!end) return -1;
        while (v < size && (t[v] == ' ' || t[v] == '\n' || t[v] == '\r' || t[v] == '\t')) v++;
        const u32 from = behind(t, size, v, "<string>"); if (!from || from != v + 8) return -1;
        for (k = 0; from + k < size && t[from + k] != '<'; k++) { if (k + 1 >= room) return -1; to[k] = t[from + k]; }
        to[k] = 0; return from + k < size ? (int)k : -1;
    }
    return -1;
}

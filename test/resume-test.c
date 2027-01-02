/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * resume-test, for native.sh: resume() of one.c as it is (RESUME_PARTS), with made-up answers of hibernate() and of the drive: when does a start go on, and when may nothing start from this drive any more */
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
#include "../hibernate.h"
#include "../nvme.h"
#define SCRATCH_ROOM 0x20000ul
#define SCRATCH_AT 0xc0000000ul
#define WAIT 1
#define PULL "pull"
#define RD(r) 0ul
struct scratch { struct nvme nvme; u8 bank[16]; };
static struct scratch scratch_; static struct { struct scratch *s; u64 end, top, reading; u32 lost; int card, marked; u8 seed[256]; } my = { .s = &scratch_ };
static jmp_buf out; enum { RETURNS, STOPS, GOES_ON }; static char said[4096]; static int asked, answer, reads_fail, writes_fail; static u32 kernel_level; static const char *setting, *arguments, *given;
static void puts_(const char *s) { strncat(said, s, sizeof said - strlen(said) - 1); } static void hex(const char *n, u64 v) { (void)v; puts_(n); }
static void screen_say(const char *s) { puts_(s); } static void screen_words(void) {} static void rest(u32 us) { (void)us; } static void shown(u32 n) { (void)n; }
static u64 clock_us(void) { return 0; } static int drive_end(void) { return 1; } static void drive_off(void) {} static int drive_begin(void) { return 1; } static void generator_ready(void) {} static void quiet(void) {}
static int failed(const char *what, const char *why) { puts_(what); puts_(": "); puts_(why); return 0; }
static __attribute__((noreturn)) void stop(const char *advice) { puts_(advice); longjmp(out, STOPS); }
static __attribute__((noreturn)) void leave_at(u64 entry, u64 x0, u64 el2) { (void)entry; (void)x0; (void)el2; longjmp(out, GOES_ON); }
static int word(const char *line, const char *w) { return strstr(line, w) != 0; }
static int settings_text(const u8 *bank, const char *name, char *text, u32 room) { (void)bank; (void)room; const char *v = !strcmp(name, "boot-image") ? setting : arguments; if (!v) return -1; strcpy(text, v); return (int)strlen(v); }
int hibernate_unwanted(const u8 *line) { return strstr((const char *)line, "boot-image=0") != 0; }
void hibernate_lay(const struct hibernate *h) { (void)h; }
int nvme_used(void *n, u64 byte, const void *from) { (void)n; (void)byte; (void)from; return writes_fail ? -1 : 0; }
int hibernate(struct hibernate *h, const char *where, const char *other)
{
    (void)where; asked++; given = other; h->why = "why"; my.lost = 1; if (reads_fail) return HIBERNATE_STAYS;            /* the first block does not read: as hibernate.c, before anything is marked */
    if (!h->write) return HIBERNATE_STAYS;
    if (answer != HIBERNATE_NONE && h->write(0, 4096, 0)) return HIBERNATE_STAYS;
    return answer == HIBERNATE_READY && other ? HIBERNATE_REFUSED : answer;
}
static int says = 1; static int image_says(u64 args, int which, const char *name) { (void)args; return says && which == 2 && !strcmp(name, "pitaya-session"); }
#include RESUME_PARTS
static int bad; static u8 args[2048];
static void is(const char *what, int want)
{
    struct disk d = { 0, 0 }; said[0] = 0; asked = 0; given = 0; my.lost = 0; my.marked = 0; *(u64 *)(args + 16) = 0x43000000;
    int got = setjmp(out); if (!got) { resume(d, (u64)args, strstr(what, "Recovery") ? "this start is for something else" : 0, 1); got = RETURNS; }
    if (got != want || (got == RETURNS && my.lost)) { bad = 1; printf("WRONG: %s: %d, not %d | %s\n", what, got, want, said); }
}
int main(void)
{
    my.end = 0x100000000; my.top = 0x60000000; arguments = 0; setting = 0;
    is("no session", RETURNS); if (asked) { bad = 1; puts("WRONG: asked without the setting"); }
    /* an image that was not made for it: the drive is not even asked, whatever the setting says */
    says = 0; setting = "1000:0"; answer = HIBERNATE_READY; is("a good one, and the image takes none", RETURNS); reads_fail = writes_fail = 1; is("the drive does not read, and the image takes none", RETURNS); reads_fail = writes_fail = 0;
    if (asked || my.marked) { bad = 1; puts("WRONG: the drive was asked for an image that takes none"); }
    says = 1; is("a good one", GOES_ON); answer = HIBERNATE_NONE; is("one that is used", RETURNS); answer = HIBERNATE_REFUSED; is("a damaged one, marked", RETURNS);
    answer = HIBERNATE_READY; is("a good one, and Recovery starts", RETURNS);
    arguments = "boot-image=0"; is("a good one that nobody wants", RETURNS); arguments = 0;
    /* whether it waits is not known, or it waits and cannot be marked: nothing may start, whatever this start is for */
    reads_fail = 1; is("the first block does not read", STOPS); is("the first block does not read, and Recovery starts", STOPS); arguments = "boot-image=0"; is("the first block does not read, and nobody wants it", STOPS); arguments = 0; reads_fail = 0;
    is("it reads the next time", GOES_ON);
    writes_fail = 1; is("the mark is not taken", STOPS); is("the mark is not taken, and Recovery starts", STOPS); writes_fail = 0;
    my.card = 1; reads_fail = 1; is("an SD card, which has none", RETURNS); if (asked) { bad = 1; puts("WRONG: an SD card was asked"); }
    if (!bad) puts("fine");
    return bad;
}

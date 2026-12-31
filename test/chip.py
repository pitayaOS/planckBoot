#!/usr/bin/env python3
# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
"""chip.py <new folder> [name]...: made-up images of the flash chip, 16 MiB each, with the settings as the kernel and Apple's installer leave them; without a name, all. chip.py list: what there is.
The settings begin at 0x700000: 16 banks of 0x10000 bytes. The kernel never changes a bank, it writes the next one, with a number that is higher by one, and behind the last bank comes the first again. So a chip is made here as an installation makes it: one save after the other.
Which settings mean what stands at the head of stage.c. All values are made up: there is no such volume, no such number and no such machine."""
import hashlib, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); sys.dont_write_bytecode = True; import nvram
SIZE, FIRST, BANK, BANKS = 1 << 24, 0x700000, 0x10000, 16
GROUP, OTHER_GROUP, CONTAINER = "11111111-2222-4333-8444-555555555555", "99999999-8888-4777-A666-555555555555", "EF57347C-0000-AA11-AA11-00306543ECAC:AAAAAAAA-BBBB-4CCC-8DDD-EEEEEEEEEEEE"
VOLUME, OTHER_VOLUME = f"{CONTAINER}:{GROUP}", f"{CONTAINER}:{OTHER_GROUP}"
INSTALLATION, OTHER_INSTALLATION = "12345678-1234-4123-8123-123456789ABC", "87654321-4321-4321-8321-CBA987654321"
NUMBERS = b"".join(hashlib.md5(b"number %d" % i).digest() for i in range(7))      # seven of 16 bytes
SYSTEM = {"boot-volume", "alt-boot-volume", "boop-storage-nonces", "boop-storage-misc", "com.apple.System.boot-nonce"}      # these stand in 2system, the others in 2common
def misc(state): return bytes([state]) + bytes(23)                                # boop-storage-misc: 1, the policy is in force; 2, it is only proposed

class Chip:
    def __init__(self, generation=0): self.data, self.at, self.generation, self.now = bytearray(b"\xff" * SIZE), 0, generation, {}
    def place(self, back=0): return FIRST + (self.at - back) % BANKS * BANK       # of the newest bank, or of one before it
    def save(self, times=1, **changes):
        """The next bank: what was there, with these changes. None: the variable goes away. An underscore stands for a dash"""
        for name, value in changes.items():
            name = name.replace("_", "-"); self.now.pop(name, None)
            if value is not None: self.now[name] = value if isinstance(value, bytes) else value.encode()
        for _ in range(times):
            self.at = (self.at + 1) % BANKS; self.generation += 1; self.write(self.place(), self.contents()); assert nvram.intact(self.bank()) == self.generation
        return self
    def contents(self): return nvram.bank({k: v for k, v in self.now.items() if k not in SYSTEM}, {k: v for k, v in self.now.items() if k in SYSTEM}, BANK, self.generation)
    def bank(self, back=0): return bytes(self.data[self.place(back):self.place(back) + BANK])
    def write(self, at, b): self.data[at:at + len(b)] = b
    def spoil(self, at, back=0): self.data[self.place(back) + at] ^= 0x10; return self

# ---- what happens to the settings, step by step ----
def recovery(c): return c.save(language="en").save(volume=b"\x40", bytes_of_all_kinds=b"\0\0\0one\xff\xff=two\0").save(boot_args="-v made=up")
def first_part(c, installation=INSTALLATION, group=GROUP):                         # the installer in Recovery, from its beginning to its restart
    c.save(network="made up"); return c.save(ota_uuid=installation, target_uuid=group, ota_outcome=None, one_time_boot_command=None, boot_volume=None, alt_boot_volume=None, boop_storage_nonces=NUMBERS, boop_storage_misc=misc(0))
def ready(c, **k): return first_part(c, **k).save(boot_command="upgrade", **{"com.apple.System.boot-nonce": "0x0123456789abcdef"})
def begun(c): return c.save(boot_command=None, ota_outcome="initial_monitor")      # the first save of the second stage; begun again, it leaves one more bank like this, as planckBoot hands on the settings from before it
def proposed(c, outcome, **k): return c.save(boot_command=None, ota_outcome=outcome, boop_storage_misc=misc(2), **k)
def done(c): return proposed(begun(ready(recovery(c))), "success", alt_boot_volume=VOLUME, one_time_boot_command="post-upgrade", target_uuid=None)
def tried(c): return c.save(one_time_boot_command=None)                            # the first start has taken the word out, and did not end
def installed(c): return tried(done(c)).save(ota_outcome=None, ota_uuid=None, alt_boot_volume=None, boot_volume=VOLUME, boop_storage_misc=misc(1))

def cut(c, bytes_=900): c.write(c.place() + bytes_, b"\xff" * (BANK - bytes_)); return c      # the power went while this bank was written
def foreign(c, *banks):
    for i in banks: c.write(FIRST + i * BANK, b"some other firmware's data. " * 2000)
    return c
def each(c, change):
    for i in range(BANKS): change(c, i)
    return c
def twins(c): c.generation -= 1; return c.save(boot_command="recover")              # two banks with one number: the one behind counts, as for the kernel
def old_kernel(c): c.write(c.place(), c.contents()[:4] + b"1nvram" + c.contents()[10:]); return c

# name: (the kind of start; how many attempts have failed, or "fresh" for settings without a variable; how many banks behind the newest the kernel's contents come from; why, as a word that stands for one reason; how it is made)
R, U, F, M = "RECOVERY", "UPDATE", "FIRST", "MACOS"; C = Chip; base = lambda: recovery(C()); step = lambda: ready(base())
CHIPS = {
    "blank": (R, "fresh", 0, "blank", lambda: C()),
    "first-save-cut-off": (R, "fresh", 0, "cut", lambda: cut(C().save(a="b"))),
    "first-save-cut-off-in-its-head": (R, "fresh", 0, "cut", lambda: cut(C().save(a="b"), 7)),
    "one-bank-of-something-else": (R, "fresh", 0, "cut", lambda: foreign(C(), 9)),
    "something-else": ("ERROR -1", None, 0, None, lambda: foreign(C(), 0, 1)),
    "something-else-far-apart": ("ERROR -1", None, 0, None, lambda: foreign(C(), 2, 15)),
    "zeros": ("ERROR -1", None, 0, None, lambda: each(C(), lambda c, i: c.write(FIRST + i * BANK, bytes(BANK)))),
    "every-bank-damaged": ("ERROR -1", None, 0, None, lambda: each(base().save(16), lambda c, i: c.spoil(5000, i))),
    "all-of-an-older-form": ("ERROR -1", None, 0, None, lambda: each(base().save(16), lambda c, i: old_kernel(c.save()))),

    "recovery-has-saved": (R, 0, 0, "unfinished", base),
    "first-part-cut-off": (R, 0, 0, "unfinished", lambda: first_part(base())),
    "ready-for-the-second-stage": (U, 0, 0, "ready", step),
    "second-stage-asks-for-another-turn": (U, 0, 0, "ready", lambda: begun(step()).save(boot_command="upgrade", ota_outcome="initial_engine_failure")),
    "upgrade-goes-before-all-others": (U, 0, 0, "ready", lambda: done(C()).save(boot_command="upgrade")),

    "second-stage-cut-off": (U, 1, 1, "again", lambda: begun(step())),
    "second-stage-cut-off-twice": (U, 2, 2, "again", lambda: begun(begun(step()))),
    "second-stage-cut-off-three-times": (U, 3, 3, "again", lambda: begun(begun(begun(step())))),
    "attempts-with-more-saves-between": (U, 2, 4, "again", lambda: begun(begun(step()).save(ota_outcome="initial_engine")).save(ota_outcome="initial_engine")),
    "engine-begun": (U, 1, 1, "again", lambda: step().save(boot_command=None, ota_outcome="initial_engine")),
    "engine-failed": (U, 1, 2, "again", lambda: begun(step()).save(ota_outcome="initial_engine_failure")),
    "engine-did-not-return": (U, 1, 2, "again", lambda: begun(step()).save(ota_outcome="initial_engine_no_return")),
    "back-to-the-original-system": (U, 1, 2, "again", lambda: begun(step()).save(ota_outcome="back_to_original_os")),
    "monitor-with-nothing-older": (R, 1, 0, "gone", lambda: C().save(ota_uuid=INSTALLATION, ota_outcome="initial_monitor")),
    "monitor-and-the-ring-has-gone-round": (R, 16, 0, "gone", lambda: begun(step()).save(20)),
    "monitor-just-before-that": (U, 15, 15, "again", lambda: begun(step()).save(14)),
    "monitor-of-another-installation": (R, 1, 0, "gone", lambda: begun(step().save(ota_uuid=OTHER_INSTALLATION, boot_command=None))),
    "monitor-of-no-installation": (R, 1, 0, "gone", lambda: begun(step().save(ota_uuid=None))),
    "monitor-and-the-older-bank-is-damaged": (R, 1, 0, "gone", lambda: begun(step()).spoil(40000, 1)),
    "an-unknown-outcome": (R, 0, 0, "unfinished", lambda: begun(step()).save(ota_outcome="initial_monitors")),

    "installation-done": (F, 0, 0, "done", lambda: done(C())),
    "first-start-cut-off": (F, 1, 0, "first-again", lambda: tried(done(C()))),
    "first-start-cut-off-twice": (F, 2, 0, "first-again", lambda: tried(done(C())).save()),
    "first-start-cut-off-five-times": (F, 5, 0, "first-again", lambda: tried(done(C())).save(4)),
    "nothing-but-first-starts": (F, 16, 0, "first-again", lambda: tried(done(C())).save(30)),
    "first-start-of-an-update-cut-off": (F, 1, 0, "first-again", lambda: installed(C()).save(ota_outcome="success").save(boop_storage_misc=misc(2))),
    "first-start-after-an-engine-success": (F, 1, 0, "first-again", lambda: proposed(begun(step()), "initial_engine_success", alt_boot_volume=VOLUME)),
    "the-same-and-then-a-success": (F, 1, 0, "first-again", lambda: proposed(begun(step()), "initial_engine_success", alt_boot_volume=VOLUME).save(ota_outcome="success")),
    "cut-off-in-the-last-seconds": (F, 0, 0, "forward", lambda: proposed(begun(step()), "initial_engine_fail_forward")),
    "the-same-with-its-volume": (F, 0, 0, "forward", lambda: proposed(begun(step()), "initial_engine_fail_forward", alt_boot_volume=OTHER_VOLUME)),
    "the-same-with-its-volume-by-the-other-name": (F, 0, 0, "forward", lambda: proposed(begun(step()), "initial_engine_fail_forward", boot_volume=OTHER_VOLUME)),
    "the-same-without-a-group": (F, 0, 0, "forward", lambda: proposed(begun(step()), "initial_engine_fail_forward", target_uuid=None)),
    "proposed-but-not-a-success": (R, 0, 0, "unfinished", lambda: proposed(step(), "none")),

    "macos": (M, 0, 0, "macos", lambda: installed(C())),
    "macos-with-only-the-other-volume": (M, 0, 0, "macos", lambda: installed(C()).save(boot_volume=None, alt_boot_volume=VOLUME)),
    "macos-for-a-long-time": (M, 0, 0, "macos", lambda: installed(C()).save(57)),
    "macos-without-a-volume": (R, 0, 0, "unfinished", lambda: installed(C()).save(boot_volume=None)),
    "macos-policy-of-another-state": (R, 0, 0, "unfinished", lambda: installed(C()).save(boop_storage_misc=misc(3))),
    "recover": (R, 0, 0, "asked", lambda: installed(C()).save(boot_command="recover")),
    "recover-in-the-middle-of-an-installation": (R, 0, 0, "asked", lambda: begun(step()).save(boot_command="recover")),
    "macos-asks-for-recovery": (R, 0, 0, "macos asks", lambda: installed(C()).save(recovery_boot_mode=b"ignition-failure\0")),
    "macos-asks-without-a-zero": (R, 0, 0, "macos asks", lambda: installed(C()).save(recovery_boot_mode="unused")),
    "the-first-start-asks-for-recovery": (R, 0, 0, "macos asks", lambda: done(C()).save(recovery_boot_mode=b"ignition-failure\0")),
    "an-empty-word-asks-for-nothing": (M, 0, 0, "macos", lambda: installed(C()).save(recovery_boot_mode=b"\0")),
    "nobody-asks-any-more": (M, 0, 0, "macos", lambda: installed(C()).save(recovery_boot_mode=b"ignition-failure\0").save(recovery_boot_mode=None)),
    "a-waiting-second-stage-goes-first": (U, 0, 0, None, lambda: step().save(recovery_boot_mode=b"ignition-failure\0")),
    "a-second-stage-that-did-not-end-goes-first": (U, 2, 2, None, lambda: begun(step()).save(recovery_boot_mode=b"ignition-failure\0")),
    "another-word-for-the-start": (M, 0, 0, "macos", lambda: installed(C()).save(boot_command="recovery")),
    "installed-again-over-a-macos": (U, 1, 1, "again", lambda: begun(ready(installed(C()), installation=OTHER_INSTALLATION, group=OTHER_GROUP))),

    "the-newest-bank-is-damaged": (M, 0, 0, "macos", lambda: installed(C()).save(boot_command="recover").spoil(30000)),
    "its-head-is-damaged": (M, 0, 0, "macos", lambda: installed(C()).save(boot_command="recover").spoil(5)),
    "its-sum-is-damaged": (M, 0, 0, "macos", lambda: installed(C()).save(boot_command="recover").spoil(17)),
    "the-newest-save-was-cut-off": (M, 0, 0, "macos", lambda: cut(installed(C()).save(boot_command="recover"))),
    "the-two-newest-are-damaged": (M, 0, 0, "macos", lambda: installed(C()).save(2, boot_command="recover").spoil(100).spoil(65535, 1)),
    "two-banks-with-one-number": (R, 0, 0, "asked", lambda: twins(installed(C()))),
    "very-high-numbers": (R, 0, 0, "asked", lambda: installed(C(0x7FFFFFF6)).save(boot_command="recover")),
}
def make(name): return CHIPS[name][4]()

if __name__ == "__main__":
    if len(sys.argv) < 2: sys.exit(__doc__)
    if sys.argv[1:] == ["list"]: print("\n".join(f"{n}: {kind}" for n, (kind, *_) in CHIPS.items())); sys.exit()
    os.mkdir(sys.argv[1])
    for n in sys.argv[2:] or CHIPS: open(f"{sys.argv[1]}/{n}", "wb").write(make(n).data)

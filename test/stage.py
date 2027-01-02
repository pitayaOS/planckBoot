#!/usr/bin/env python3
# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
"""stage.py: the choice of the stage (stage.c) and the settings (settings.c), on chips that chip.py makes up: every kind of state that an installation goes through; each of its banks as if it had been the last one written; damaged states, and a chip that stops reading; the end of repeated failure, over made-up series of starts; planck.txt; a property list."""
import collections, os, re, struct, sys, zlib
sys.dont_write_bytecode = True; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); import chip, nvram
from common import HERE, T, all_of, build, check, check_all, end, run
program = build("stage-test", "stage-test.c", "../stage.c", "../settings.c")
def test(*words, **env): return run(program, *words, **env)
FORM = re.compile(r'(?P<kind>[A-Z]+) newest (?P<newest>\d+) generation (?P<generation>\d+) from (?P<source>\d+) (?P<whose>fresh|kept) failed (?P<failed>\d+) whole (?P<whole>\d) boot "(?P<boot>.*)" alt "(?P<alt>.*)" note "(?P<note>.*)": (?P<why>.*)')
def state(image, generation=0, *out, **env): t = test("state", image, generation, *out, **env); m = FORM.fullmatch(t); return m.groupdict() if m else collections.defaultdict(str, kind=t)

def expect(v, older):
    """The rule of stage.c, written a second time and in another way: over the variables of the newest bank and of those before it, newest first. Answers the kind, the failed attempts and which older bank the kernel gets (0: the newest)"""
    text = lambda d, k: d.get(k, b"").decode("latin1"); out, misc = text(v, "ota-outcome"), v.get("boop-storage-misc", b"")
    misc = misc[0] if 0 < len(misc) <= 24 else 0
    if text(v, "boot-command") == "upgrade": return "UPDATE", 0, 0
    if text(v, "boot-command") == "recover": return "RECOVERY", None, 0
    if out == "back_to_original_os" or out.startswith("initial_") and out[8:] in ("monitor", "engine", "engine_failure", "engine_no_return"):
        mine = [v]
        for k, d in enumerate(older):
            if "ota-uuid" not in v or d.get("ota-uuid") != v["ota-uuid"]: break
            if text(d, "boot-command") == "upgrade": return "UPDATE", max(1, sum(text(x, "ota-outcome") == "initial_monitor" for x in mine)), k + 1
            mine.append(d)
        return "RECOVERY", None, 0
    if v.get("recovery-boot-mode", b"").split(b"\0")[0]: return "RECOVERY", None, 0
    if text(v, "one-time-boot-command") == "post-upgrade": return "FIRST", 0, 0
    if misc == 2 and out in ("initial_engine_fail_forward", "initial_engine_success", "success"):
        n = 0
        for d in [v] + older:
            if text(d, "ota-outcome") != "success" or d.get("one-time-boot-command") or d.get("boop-storage-misc", b"\0")[0] != 2: break
            n += 1
        return "FIRST", 0 if out.endswith("forward") else max(n, 1), 0
    if ("boop-storage-misc" not in v or len(v["boop-storage-misc"]) == 24 and misc in (0, 2)) and not {"one-time-boot-command", "ota-outcome"} & set(v) and text(v, "boot-command") in (("", "recover-system") if "boot-command" in v and v["boot-command"] else ("",)) and v.get("boot-command", b"x") != b"" and v.get("boot-volume") and len(v.get("boop-storage-nonces", b"")) == 112: return "MACOS", 0, 0
    if misc == 1 and ("boot-volume" in v or "alt-boot-volume" in v): return "MACOS", 0, 0
    return ("MACOS", 0, 0) if returned(v, older) or (v.get("boot-volume") and bare(v, 1)) else ("RECOVERY", None, 0)
def bare(v, state=0): return (state and len(m := v.get("boop-storage-misc", bytes(24))) == 24 and m[0] in (0, 1) or "boop-storage-misc" not in v) and not {"boop-storage-nonces", "alt-boot-volume", "one-time-boot-command", "ota-outcome"} & set(v) and v.get("boot-command", b"recover-system") == b"recover-system"
def returned(v, older):
    """What goes back into the newest bank from an older one, if Apple's eraser has wiped it: {} if that is not so"""
    if not bare(v): return {}
    for d in older:
        if v.get("boot-volume") and d.get("boot-volume", v["boot-volume"]) != v["boot-volume"]: return {}
        if {"boop-storage-misc", "boop-storage-nonces"} & set(d):
            state, good = d.get("boop-storage-misc", b""), len(d.get("boop-storage-nonces", b"")) == 112 and d.get("boot-volume"); marked = len(state) == 24 and state[2] == 1
            return {k: d[k] for k in ["boop-storage-nonces", "boot-volume"] + ["boop-storage-misc"] * (len(state) == 24 and state[0] == 1)} if good and (v.get("boot-volume") or marked) else {}
    return {}

def given(file, bank, more):
    """Whether the kernel gets that bank as it is; or, if something goes back into it, all that is in it and that, in the part where the kernel looks for it"""
    b = open(file, "rb").read(); was = nvram.variables(bank); system = next((k for k in was if k.endswith("system")), None)
    return b == bank if not more else nvram.intact(b) == nvram.intact(bank) and nvram.variables(b) == {k: {**v, **(more if k == system else {})} for k, v in was.items()}
# ---- each made-up chip ----
def look(name):
    """All that is asked of one chip: rows for check(), rows for check_all(), and the reason that stage.c gives"""
    kind, failed, back, _, _ = chip.CHIPS[name]; c = chip.make(name); image, out = f"{T}/{name}", f"{T}/{name}.bank"; open(image, "wb").write(c.data); w = state(image, 0, out); rest = {"cuts": [], "reads": [], "wire": []}; n, noticed, same = test("reads", image).split()
    if failed is None: rows = [(w["kind"], kind)]
    elif failed == "fresh": rows = [([w[k] for k in ("kind", "whose", "newest", "generation", "whole")], [kind, "fresh", "0", "0", "1"]), (open(out, "rb").read() == nvram.bank({}, {}, generation=0), True)]
    else:
        flat = lambda b: {k: v for p in nvram.variables(b).values() for k, v in p.items()}; banks = [bytes(c.data[chip.FIRST + i * chip.BANK:][:chip.BANK]) for i in range(chip.BANKS)]
        good = sorted(((g, i) for i, b in enumerate(banks) if (g := nvram.intact(b)) is not None), reverse=True); g, newest = good[0]; now = flat(banks[newest]); source = (c.at - back) % chip.BANKS if back else newest
        boot, alt, group = (now.get(k, b"").decode() for k in ("boot-volume", "alt-boot-volume", "target-uuid")); alt = f"::{group}" if chip.CHIPS[name][3] == "forward" and group and not boot and not alt else alt
        back_in = returned(now, [flat(banks[j]) for _, j in good[1:]]) if kind == "MACOS" else {}; boot = back_in.get("boot-volume", boot.encode()).decode()
        rows = [([w[k] for k in ("kind", "whose", "failed", "newest", "generation", "source", "whole", "boot", "alt")], [kind, "kept", str(failed), str(newest), str(g), str(source), "1", boot, alt]), (given(out, banks[source], back_in), True)]
        for k, (g, i) in enumerate(good):                   # each bank as the last one that was written before the power went
            if k and good[k - 1][0] == g: continue          # two with one number go together
            x = state(image, g, out); kind_, failed_, back_ = expect(flat(banks[i]), [flat(banks[j]) for _, j in good[k + 1:]]); source = good[k + back_][1]
            rest["cuts"].append((f"{name}, generation {g}", [x["kind"], x["newest"], x["source"], x["whole"], given(out, banks[source], returned(flat(banks[i]), [flat(banks[j]) for _, j in good[k + 1:]]) if kind_ == "MACOS" else {})] + [x["failed"]] * (failed_ is not None), [kind_, str(i), str(source), "1", True] + [str(failed_)] * (failed_ is not None)))
    rest["reads"].append((name, noticed, n))
    if type(failed) is int: rest["wire"].append((name, same, n))      # a chip without a whole bank is read only once to see whether it is blank
    os.unlink(image); return rows, rest, w["why"]
names = list(chip.CHIPS); looked = all_of(look, names); why = {}
for n, (rows, _, reason) in zip(names, looked): check(n.replace("-", " "), [r[0] for r in rows], [r[1] for r in rows]); chip.CHIPS[n][3] and why.setdefault(chip.CHIPS[n][3], set()).add(reason)
check(f"{len(why)} kinds of reasons, each with words of its own", [len(w) for w in why.values()] + [len(set().union(*why.values()))], [1] * len(why) + [len(why)]); check("a reason is always given", "" not in set().union(*why.values()))
together = lambda k: [r for _, rest, _ in looked for r in rest[k]]
check_all("each bank as the last one that was written", together("cuts")); check_all("each read that fails is noticed", together("reads")); check_all("a wrong byte on the way, once, at each read, changes nothing", together("wire"))

def state_of(n): image = f"{T}/of-{n}"; open(image, "wb").write(chip.make(n).data); return state(image)
# ---- what the kernel of each stage is given: a word that asks for one start is gone, all else is there ----
if os.environ.get("STORE") != "partition":
    source = lambda n: open(f"{HERE}/../{n}").read(); one = source("one.c"); i = one.index("static void contents("); open(T + "/contents.h", "w").write(re.search(r"static int same_text.*\n", source("fetch.c"))[0] + one[i:one.index("\n}\n", i) + 3])
    program_ = build("contents-test", "contents-test.c", "../stage.c", "../settings.c", f'-DCONTENTS_PARTS="{T}/contents.h"'); flat = lambda b: {k: v for p in nvram.variables(b).values() for k, v in p.items()}
    why_wiped = state_of("wiped")["why"]
    def older_of(n): b = chip.make(n).data; g = sorted(((nvram.intact(x), x) for i in range(chip.BANKS) if nvram.intact(x := bytes(b[chip.FIRST + i * chip.BANK:][:chip.BANK])) is not None), reverse=True); return [flat(x) for _, x in g[1:]]
    def handed(n, stage):
        image = f"{T}/handed-{n}"; open(image, "wb").write(chip.make(n).data); s = state(image); out = f"{image}.bank"; said = run(program_, image, stage, out); b = open(out, "rb").read() if os.path.exists(out) else b""
        was = flat(bytes(chip.make(n).data[chip.FIRST + int(s["source"]) * chip.BANK:][:chip.BANK])); now = flat(b) if b and nvram.intact(b) is not None else None
        if s["why"] == why_wiped: was = {**was, **returned(was, older_of(n))}
        return said or (now is not None and sorted(set(was) - set(now)), now is not None and all(was.get(k) == v for k, v in now.items()))
    check("Recovery, once: neither word comes back", [handed(n, 0) for n in ("macos-asks-for-recovery", "recover", "macos")], [(["recovery-boot-mode"], True), (["boot-command"], True), ([], True)])
    check("macOS, while an update was being prepared, gets its settings without the update; else all of them", [handed(n, 3) for n in ("an-update-is-being-prepared", "erased-and-started-once", "erased", "macos", "the-kernel-did-not-find-its-drive")], [(["boop-storage-misc"], True), ([], True), ([], True), ([], True), (["boot-command"], True)])
    check("an erased macOS gets its settings and the numbers that were wiped; macOS in Recovery's place, without the word that asks for that", [handed(n, 3) for n in ("wiped", "wiped-and-the-kernel-did-not-find-its-drive", "recover", "macos-asks-for-recovery")], [([], True), (["boot-command"], True), (["boot-command"], True), (["recovery-boot-mode"], True)])
    def series(n):
        """Three starts, one behind the other: what the kernel gets, it saves; then a few more saves; then the same again"""
        c, kinds = chip.make(n), []
        for turn in range(3):
            image = f"{T}/series-{n}"; open(image, "wb").write(c.data); out = image + ".bank"; kinds.append(state(image)["kind"]); run(program_, image, 3, out); c.now = flat(open(out, "rb").read()); c.save(3)
        return n, kinds + [c.now.get("boop-storage-misc", b"-")[:3], len(c.now.get("boop-storage-nonces", b""))], ["MACOS"] * 3 + [b"\1\1\1", 112]
    check_all("an erased macOS starts again and again, and its numbers stay", [series(n) for n in ("wiped", "wiped-before-boot-volume-was-back", "wiped-and-saved-ten-times-since")])
    check("a second stage that goes first hands on no word that asks for Recovery, and its own", [handed(n, 1) for n in ("a-waiting-second-stage-goes-first", "a-second-stage-that-did-not-end-goes-first", "ready-for-the-second-stage")], [(["recovery-boot-mode"], True), ([], True), ([], True)])

# ---- the way back from an update to the macOS from before it ----
WORDS = {"boot-command", "one-time-boot-command", "recovery-boot-mode", "alt-boot-volume", "boop-storage-misc", "target-uuid", "update-volume", "ota-uuid", "ota-outcome", "ota-snapshot-update", "ota-retry-enabled", "ota-reboot-retry-zone", "upgrade-retry"}
def back(n):
    c = chip.make(n); image, out = f"{T}/back-{n}", f"{T}/back-{n}.bank"; open(image, "wb").write(c.data); said = test("back", image, out)
    if said == "none": return n, True, True
    flat_ = lambda b: {k: v for p in nvram.variables(b).values() for k, v in p.items()}; banks = [bytes(c.data[chip.FIRST + i * chip.BANK:][:chip.BANK]) for i in range(chip.BANKS)]; was = flat_(max((g, i, b) for i, b in enumerate(banks) if (g := nvram.intact(b)) is not None)[2])
    update, given_up, names_one, whole = said.split(); b = open(out, "rb").read(); now = flat_(b); good = bool(was.get("boot-volume")) and len(was.get("boop-storage-nonces", b"")) == 112; starts = good or (bool(was.get("boot-volume")) and "boop-storage-nonces" not in was); word = lambda k: was.get(k, b"").decode("latin1")
    under_way = word("boot-command") == "upgrade" or (word("boot-command") != "recover" and word("ota-outcome") in ("initial_monitor", "initial_engine", "initial_engine_failure", "initial_engine_no_return", "back_to_original_os"))
    later = chip.Chip(); later.data[chip.FIRST:chip.FIRST + chip.BANK] = b; open(image, "wb").write(later.data); first = state(image)["kind"]     # the next start, when the kernel has saved it
    again = chip.Chip(); again.now = dict(now); chip.started(again); open(image, "wb").write(again.data)           # and the one after it, when Apple's driver has saved boop-storage-misc again
    return n, (now == {k: v for k, v in was.items() if k not in WORDS}, names_one, whole, first == "MACOS", state(image)["kind"] == "MACOS", update, given_up), (True, str(int(good)), "1", starts, starts, str(int(under_way)), str(int(under_way and word("boot-command") != "upgrade" and word("ota-outcome") == "back_to_original_os")))
check_all("the way back from each made-up state: only the words of an update are gone, and the next two starts are macOS if one is named", all_of(back, names))
rows = [("MACOS", 3, 0, 0), ("RECOVERY", 0, 0, 0), ("FIRST", 2, 0, 0)]; check_all("nothing is under way: what the settings say, whatever the drive has", [((k, f, a, o), test("way", n, u, r, f, a, o), k) for k, n, u, r in rows for f in (0, 1) for a in (0, 1) for o in (0, 1)])
way = lambda kind, reverted, found, able, old: test("way", kind, 1, reverted, found, able, old)
check_all("an update that can go on does so", [((r, o), way(1, r, 1, 1, o), want) for r, o, want in ((0, 0, "UPDATE"), (0, 1, "UPDATE"), (1, 0, "UPDATE"), (1, 1, "MACOS"))])
check_all("one that cannot: back to the macOS from before it", [(a, way(*a, 1), "MACOS") for a in ((1, 0, 1, 0), (1, 1, 1, 0), (1, 0, 0, 1), (1, 0, 0, 0), (0, 0, 0, 1), (0, 1, 0, 1))])
check_all("there is none: as in a first installation", [(a, way(*a, 0), want) for a, want in (((1, 0, 1, 0), "STOP"), ((1, 1, 1, 0), "STOP"), ((1, 0, 0, 1), "RECOVERY"), ((1, 0, 0, 0), "RECOVERY"), ((0, 0, 0, 1), "RECOVERY"))])

# ---- a start on trial: an ordinary macOS, and nothing else ----
def tried(n):
    image = f"{T}/trial-{n}"; c = chip.make(n); open(image, "wb").write(c.data); k = chip.CHIPS[n]; plain = k[0] == "MACOS" and k[3] != "prepared"
    return n, [test("trial", image, s, o) for s, o in ((3, 0), (3, 1), (0, 0), (1, 0), (2, 0))], [str(int(plain)), "0", "0", "0", "0"]
check_all("a start on trial goes on only as an ordinary macOS", all_of(tried, [n for n in names if not chip.CHIPS[n][0].startswith("ERROR")]))

# ---- damaged chips: any answer but a bad access, or settings that are not whole ----
some = ("ready-for-the-second-stage", "attempts-with-more-saves-between", "first-start-cut-off-twice", "macos-for-a-long-time")
for n in some: open(f"{T}/{n}", "wb").write(chip.make(n).data)
def harm(seed): w = state(f"{T}/{some[seed % 4]}", HARM=seed); return seed, "no bad access" if w["kind"] in ("ERROR -1", "ERROR -2") or w["whole"] == "1" else dict(w), "no bad access"
check_all("damaged settings: no bad access, and what is handed on is whole", all_of(harm, range(1, 401)))

# ---- settings without a variable, and some put in ----
note = test("note"); f = T + "/f"; read = lambda: open(f, "rb").read(); test("fresh", f); check("fresh settings, as nvram.py makes them", read() == nvram.bank({}, {}, generation=0)); test("fresh", f, "a=1", f"{note}=RR 1 1", "a=22")
check("two put in, one of them twice", read() == nvram.bank({note: b"RR 1 1", "a": b"22"}, {}, generation=0)); room = 0x10000 - 32 - 0x4000 - 16 - len("a=") - 2; test("fresh", f, "a=" + "x" * room); check("one that just fits", read() == nvram.bank({"a": b"x" * room}, {}, generation=0))
check("one that is too long by a letter", test("fresh", f, "a=" + "x" * (room + 1)), "no room"); c = chip.make("macos").save(**{note: "MM 3 9"}); open(f, "wb").write(c.data); check("the note of a start is found again", state(f)["note"], "MM 3 9")

# ---- repeated failure ----
R, U, F, M = range(4)
def limit(mark, count, wanted, failed=0, generation=1, record="-", new="", **env):
    """With the number of macos.img behind each note that is one, and without it in the answer"""
    r = test("limit", mark + " 1234abcd" * bool(re.fullmatch(r"[RUFM]{2} \d+ \d+", mark)), count, wanted, failed, generation, record, *([new] if new else []), **env); return re.sub(r' [0-9a-f]{8}"', '"', r)
rows = [(("", 1, R), 'RECOVERY "RR 1 1" 0'), (("RR 1 1", 2, U), 'UPDATE "UU 2 2" 0'), (("UU 2 2", 3, F), 'FIRST "FF 3 3" 0'), (("FF 3 3", 4, M), 'MACOS "MM 4 4" 0'), (("MM 4 40", 41, M), 'MACOS "MM 4 41" 0'), (("MM 4 40", 1, M), 'MACOS "MM 1 1" 0'), (("", 0, U, 2), 'UPDATE "" 2'), (("", 0, U, 3), 'RECOVERY "" 3'),
    (("rubbish", 3, U), 'UPDATE "UU 3 3" 0'), (("UU 2 3 4", 5, U), 'UPDATE "UU 5 5" 0'), (("UU 9 3", 5, U), 'UPDATE "UU 5 5" 0'), (("UU", 5, U), 'UPDATE "UU 5 5" 0'), (("UX 1 2", 5, U), 'UPDATE "UU 5 5" 0'), (("UU 1 12345", 5, U), 'UPDATE "UU 5 5" 0'), (("UU -1 3", 5, U), 'UPDATE "UU 5 5" 0'), (("UU 1:3", 5, U), 'UPDATE "UU 5 5" 0'), (("RR 1 11", 12, R), 'RECOVERY "RR 1 12" 11'), (("RR 1 12", 13, R), 'STOP "" 12'), (("", 90, R), 'RECOVERY "RR 90 90" 0'),
    (("UU 1 3", 4, U), 'RECOVERY "UR 4 4" 3'), (("UR 4 4", 5, U), 'RECOVERY "UR 4 5" 1'), (("UR 1 12", 13, U), 'STOP "" 12'), (("UR 4 4", 5, R), 'RECOVERY "RR 5 5" 0'), (("FR 4 4", 5, F), 'FIRST "FF 4 5" 1'), (("FF 1 5", 6, F, 5), 'FIRST "FF 1 6" 5'), (("FF 1 6", 7, F, 6), 'STOP "" 6'), (("", 0, F, 9), 'FIRST "" 9'), (("MM 1 3", 9, M), 'MACOS "MM 1 9" 5'), (("MM 1 3", 10, M), 'STOP "" 6')]
check_all("one start, by the note of an earlier one", [(a, limit(*a), want) for a, want in rows])
def series(name, wanted, saves, n, mark="", count=0, power=(), memory=True, env={}):
    """n starts, one behind the other; saves: whether each kernel lives until it saves the settings; memory: whether the record outlives a reset. A letter for each"""
    out, generation, record, new = [], 7, f"{T}/record {name}", f"{T}/new {name}"
    for k in range(n):
        if k in power: count = 0; os.path.exists(record) and os.unlink(record)
        count = (count + 1) % 256; w = limit(mark, count, wanted, 0, generation, record if memory else "-", new, **env); kind = w.split()[0]; out.append(kind[0] if kind != "STOP" else "x")
        if kind == "STOP": break
        os.replace(new, record)
        if saves: mark = w.split('"')[1]; generation += 2
    return "".join(out)
rows = [("Recovery dies at once, on a blank chip", R, False, 30, "RRRRRRx", {}), ("the same without a memory: nothing remembers it", R, False, 30, "R" * 30, {"memory": False})]
for memory in (True, False):
    row = lambda what, wanted, saves, n, want, **k: rows.append((f"{what} (the memory {'outlives' if memory else 'does not outlive'} a reset)", wanted, saves, n, want, {"memory": memory, **k})); U1, U2 = {"mark": "RR 1 1", "count": 1}, {"mark": "UU 2 2", "count": 2}
    row("second stage, dies before it saves", U, False, 30, "UUURRRx", **U1); row("second stage, dies after it has saved", U, True, 40, "UUU" + "R" * 12 + "x", **U1); row("first start, the same", F, True, 40, "FFFFFFx", **U2)
    row("macOS, 300 good starts", M, True, 300, "M" * 300); row("macOS dies before it saves", M, False, 30, "MMMMMMx", mark="MM 3 3", count=3); row("Recovery restarts itself for ever", R, True, 40, "R" * 12 + "x")
    row("the power off in between begins anew", U, True, 6, "UUUUUU", power=(2, 4), **U1); row("the first start after a hundred of another system", R, True, 5, "RRRRR", count=100)
for (name, _, _, _, want, _), have in zip(rows, all_of(lambda r: series(*r[:4], **r[5]), rows)): check(name, have, want)
OLD = {"memory": True, "mark": "MM 1 1", "count": 1, "env": {"OLD": "1"}}
check("an update that always dies, and the macOS from before it does not start either: three times, twice, then Recovery", series("old dies", U, False, 30, **OLD), "UUUMMRx"); check("without a memory the firmware's count tells: three times, three times, then it stops", series("old dies, no memory", U, False, 8, **{**OLD, "memory": False}), "UUUMMMx")
check("an update that saves each time and comes to nothing", series("old, saves", U, True, 9, **OLD), "UUUMMRRRR"); check("the same, by attempts that the settings tell of", [limit("", 5, U, k, OLD="1").split()[0] for k in range(5)], ["UPDATE"] * 3 + ["MACOS"] * 2)
check("only an update leads back: not Recovery, not the first start", [limit("", 5, k, 3, OLD="1").split()[0] for k in (R, F, M)], ["RECOVERY", "FIRST", "MACOS"])
def chosen(how):
    """Somebody has chosen B in the 40th start, in place of A, the usual one. How each start after it comes about: + a restart, 2 one that the firmware counts twice, 3 with another system in between, | the power was off; and s, its kernel saves the settings, or n. Which of the two starts"""
    mark, count, choice, out = "MM 4 40", 40, True, ""
    for by, saves in how.split():
        count = 1 if by == "|" else count + (1 if by == "+" else int(by)); out += "B" if choice and test("next", mark + " 1234abcd", count) == "1" else "A"
        if saves == "s": mark = limit(mark, count, M).split('"')[1]; choice = False
    return out
check_all("a macOS that was chosen: once, twice at most if it saves nothing, never after the power was off", [(h, chosen(h), want) for h, want in (("+s +s", "BA"), ("2s +s", "BA"), ("2s 2s 2s", "BAA"), ("+n +n +n +n", "BBAA"), ("2n +n +n", "BAA"), ("2n 2n", "BA"), ("+n +s +s", "BBA"), ("|n |n |n", "AAA"), ("+n |n |n", "BAA"), ("+n |s +s", "BAA"), ("+n +n |n +n", "BBAA"), ("3n +n", "AA"), ("3s +s", "AA"))])
check_all("and without a note that can be read", [(m, test("next", m, 41), "0") for m in ("", "rubbish", "MM 4 40", "MM 4 40 1234abce", "MM 4 41 1234abcd", "MM 4 99 1234abcd")]); check("no count of the firmware", test("next", "MM 4 40 1234abcd", 0), "0")
check("another macos.img begins to count anew: by the note, and by the record", (limit("MM 1 1", 9, M), limit("MM 1 1", 9, M, IMAGE="1234abce"), limit("", 5, M, 0, 9, "-", T + "/i"), limit("", 6, M, 0, 9, T + "/i"), limit("", 6, M, 0, 9, T + "/i", IMAGE="0")), ('STOP "" 7', 'MACOS "MM 9 9" 0', 'MACOS "MM 5 5" 0', 'MACOS "MM 5 6" 1', 'MACOS "MM 6 6" 0'))
check("notes without that number, or with half of one, as an older planckBoot leaves them", [test("limit", m, 9, M, 0, 1, "-").split()[-1] for m in ("MM 1 1 ", "MM 1 1 1234abc", "MM 1 1 1234abcd1", "MM 1 1 1234ABCD", "MM 1 1  1234abcd", "MM 1 1:1234abcd", "MM 1 1 1234abcd")], ["0"] * 6 + ["7"])
check("no count of the firmware: the settings' own story", "".join(limit("", 0, U, k)[0] for k in range(5)), "UUURR"); limit("", 5, U, 0, 9, "-", T + "/r"); check("the record of the start before", limit("", 6, U, 0, 9, T + "/r"), 'UPDATE "UU 5 6" 1')
check("a record from before another save", limit("", 6, U, 0, 10, T + "/r"), 'UPDATE "UU 5 6" 1'); check("a record of an earlier start", limit("", 7, U, 0, 9, T + "/r"), 'UPDATE "UU 7 7" 0'); check("a record, but no count", limit("", 0, U, 0, 9, T + "/r"), 'UPDATE "" 0'); d = open(T + "/r", "rb").read()
def bent(i): open(f"{T}/s{i}", "wb").write(d[:i] + bytes([d[i] ^ 4]) + d[i + 1:]); return f"byte {i}", limit("", 6, U, 0, 9, f"{T}/s{i}"), 'UPDATE "UU 6 6" 0'
check_all("a damaged record is none", all_of(bent, range(len(d))))
def sealed(at, v): b = d[:at] + struct.pack("<I", v) + d[at + 4:-4]; open(T + "/s", "wb").write(b + struct.pack("<I", zlib.crc32(b))); return limit("", 6, U, 0, 9, T + "/s")
check_all("a whole record of a kind that does not exist", [(at, sealed(at, v), want) for at, v, want in ((20, U, 'UPDATE "UU 5 6" 1'), (20, 4, 'UPDATE "UU 6 6" 0'), (24, 4, 'UPDATE "UU 6 6" 0'), (24, 0xFFFFFFFF, 'UPDATE "UU 6 6" 0'))])

# ---- planck.txt, and a property list ----
rows = [("settings=chip", 1), ("# a word\n\nsettings=chip \r\n", 1), ("\ufeffsettings=chip\n", 1), ("settings=partition\n", 2), ("settings=partition\t \n#", 2), ("", -1), ("\n\n", -1), ("# nothing\n", -1), ("#settings=chip\n", -1), ("settings=chip\nsettings=chip\n", -1), ("settings=chip\nsettings=partition\n", -1), ("settings=chips\n", -1), ("settings=chi\n", -1), (" settings=chip\n", -1), ("settings=chip\nother=1\n", -1), ("s", -1), ("\udcefsettings=chip", -1), ("\udcef\udcbbsettings=chip", -1), ("\ufeff", -1)]
check_all("planck.txt", [(t, test("config", t), str(want)) for t, want in rows])
plist = """<?xml version="1.0" encoding="UTF-8"?>\n<plist version="1.0"><dict>\n\t<key>BuildNumber</key>\n\t<string>no</string>\n\t<key>Size</key>\n\t<integer>7</integer>\n\t<key>Build</key>\r\n\t <string>99Z999</string>\n\t<key>Long</key><string>0123456789abcdef</string>\n\t<key>Empty</key><string></string>\n\t<key>Last</key><string>cut off"""
open(T + "/plist", "w").write(plist); rows = [("Build", 16, "6 99Z999"), ("Build", 7, "6 99Z999"), ("Build", 6, "-1 "), ("Buil", 16, "-1 "), ("BuildNumber", 16, "2 no"), ("Size", 16, "-1 "), ("Long", 16, "-1 "), ("Long", 17, "16 0123456789abcdef"), ("Empty", 16, "0 "), ("Last", 16, "-1 "), ("None", 16, "-1 ")]
check_all("a text in a property list", [(k, test("string", T + "/plist", k, room), want) for k, room, want in rows])
def shorter(n): open(f"{T}/plist{n}", "w").write(plist[:n]); r = test("string", f"{T}/plist{n}", "Long", 32); return n, r, "16 0123456789abcdef" if n > plist.index("abcdef<") + 6 else "-1 "
check_all("the same list, cut off after each letter", all_of(shorter, range(len(plist)))); end()

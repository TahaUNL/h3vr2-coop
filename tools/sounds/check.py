"""Tests of what tools/sounds says about sounds that only their own player should hear. Needs nothing of the game: python tools/sounds/check.py"""
import copy
import importlib.util
import pathlib
import sys

sys.dont_write_bytecode = True
HERE = pathlib.Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("sounds", HERE / "__main__.py")
sounds = importlib.util.module_from_spec(spec)
spec.loader.exec_module(sounds)

SHOT, PAIN, HORN, CLICK, ENEMY, FAR = "event:/mine/shot", "event:/mine/pain", "event:/horn", "event:/click", "event:/enemy/shot", "event:/enemy/revolver"


def event(number, name, letters, held=False):
    return {"id": (number, 0, 0, 1), "name": name, "letters": letters, "held": held, "fields": ["A.b"], "map": letters}


def bank(number, place=True, ends=True):
    return {"id": (number, 0, 0, 1), "place": place, "ends": ends}


EVENTS = [event(1, SHOT, "S"), event(2, PAIN, "L"), event(3, HORN, "R", held=True), event(4, CLICK, "R"), event(5, ENEMY, "S")]
BANKS = {SHOT: bank(1, False, False), PAIN: bank(2, False, False), HORN: bank(3), CLICK: bank(4), ENEMY: bank(5), FAR: bank(6)}


def line(number, pattern, stand_in, intensity=-1):
    return {"number": number, "event": pattern, "stand_in": stand_in, "intensity": intensity, "used": False}


LINES = [line(1, "event:/mine/sh*", ENEMY), line(2, "event:/mine/*", "")]
bad = 0


def run(change=lambda events, banks, lines: None):
    events, banks, lines = copy.deepcopy(EVENTS), copy.deepcopy(BANKS), copy.deepcopy(LINES)
    change(events, banks, lines)
    try:
        sounds.stand_in(events, banks, lines)
        return events, ""
    except SystemExit as e:
        return events, str(e)


def expect(what, right, said=""):
    global bad
    print(f'[ {"PASS" if right else "FAIL"} ] {what}{"" if right else ": " + said}')
    bad += not right


def refused(what, part, change):
    _, said = run(change)
    expect(what, part in said, said or "nothing is said")


events, said = run()
expect("a shot is heard as that of an enemy, pain not at all, and all else as it is",
       not said and [e.get("others", "itself") for e in events] == [ENEMY, "", "itself", "itself", "itself"], said)

refused("a new build of the game in which a click has lost its place", f"no line in others.txt for what only its own player should hear: {CLICK}",
        lambda events, banks, lines: banks[CLICK].update(place=False))
refused("one that is told and never gets weaker", CLICK, lambda events, banks, lines: banks[CLICK].update(ends=False))
events, said = run(lambda events, banks, lines: banks[ENEMY].update(ends=True) or banks.update({"event:/x": bank(9, True, False)}) or events.append(event(9, "event:/x", "L")))
expect("a menu that never gets weaker is nobody else's business", not said, said)
refused("a line too many", "others.txt:3: event:/theirs/* fits nothing", lambda events, banks, lines: lines.append(line(3, "event:/theirs/*", "")))
refused("a line that another one before it makes idle", "others.txt:3: event:/mine/pain fits nothing", lambda events, banks, lines: lines.append(line(3, PAIN, "")))
refused("what stands in has no end", f"others.txt:1: {ENEMY} has no end either", lambda events, banks, lines: banks[ENEMY].update(ends=False))
refused("what stands in has no place", f"others.txt:1: {FAR} has no place either",
        lambda events, banks, lines: banks[FAR].update(place=False) or lines[0].update(stand_in=FAR))
refused("what stands in is not in the banks", "the banks do not have event:/nowhere", lambda events, banks, lines: lines[0].update(stand_in="event:/nowhere"))
refused("the content plays what the banks do not have", f"the banks do not have {HORN}", lambda events, banks, lines: banks.pop(HORN))
refused("a long one without a place", f"{HORN} goes on until it is ended", lambda events, banks, lines: banks[HORN].update(place=False) or lines.append(line(3, HORN, ENEMY)))

events, said = run(lambda events, banks, lines: lines[0].update(stand_in=FAR, intensity=0.5))
extra = events[-1]
expect("a shot that no gun of the content has gets a row of its own",
       not said and extra["name"] == FAR and extra["id"] == (6, 0, 0, 1) and extra["letters"] == "S" and events[0]["others"] == FAR and events[0]["intensity"] == 0.5, said)

sounds.read_others()  # the real one can be read
print(f'SOUNDS CHECK {"FAILED: " + str(bad) if bad else "OK"}')
sys.exit(1 if bad else 0)

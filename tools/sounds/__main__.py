"""Makes src/gen/sound_table.hpp: which kind of sound each event of the game is, and what others hear instead of those that are made for the
ears of the game's own player only.

    python tools/sounds                    reads ../local/re/maps/10-sounds.tsv and ../local/re/out/sound-015/events-all.tsv
    python tools/sounds --compare          and says where roles.txt decides otherwise than the map
    python tools/sounds --content <file>   and looks into content.sqlite for events that the table does not have
    python tools/sounds/check.py           tests of this tool itself

The input comes from the owner's own copy of the game. Neither it nor the result belongs into the repository. It is two tables with tabs.
The first has one row for each event of FMOD that the content of the game uses (--input), with these columns:
    data1 to data4   its GUID as four words, in hexadecimal
    fmod_path        its name, "event:/Sfx/UI/ui_Fail"
    content_fields   the fields that play it, "Class.field", with commas between them
    handle_kept      1: the game keeps hold of the sound after it has begun
    code             a letter that --compare holds against roles.txt; it decides nothing
The second has one row for each event of the sound banks, also of those that the content does not use (--banks):
    path             its name
    guid             the four words of its GUID, in hexadecimal, with blanks between them
    has_a_place      "yes": all of it goes through a spatializer. Else it is heard as if it were made in the own hand
    max              metres from which on nobody hears it, or "never"
"""
import argparse
import csv
import fnmatch
import json
import pathlib
import re
import sqlite3
import sys

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent.parent

ROLES = {
    "R": "kHandling", "B": "kBlow", "C": "kClash", "H": "kMind", "M": "kWorked", "W": "kLevel",
    "E": "kFigure", "S": "kShot", "I": "kImpact", "X": "kBlast", "L": "kPrivate",
}


TOLD = "RBCHM"  # the letters of what is told (docs/SOUND.md, section 1)


def lines_of(name):
    for number, line in enumerate((HERE / name).read_text(encoding="utf-8").splitlines(), 1):
        words = line.split("#")[0].split()
        if words:
            yield number, words


def fail(text):
    sys.exit(f"SOUNDS FAILED | {text}")


class Rules:
    """roles.txt"""

    def __init__(self):
        self.rules = []
        for number, words in lines_of("roles.txt"):
            if set(words[0]) - set(ROLES) or len(words) not in (2, 3):
                fail(f"roles.txt:{number}: letters, a field, and perhaps an event")
            self.rules.append((number, words[0], words[1], words[2] if len(words) == 3 else "*"))
        self.used = set()

    def letters(self, field, event):
        for number, letters, field_pattern, event_pattern in self.rules:
            if fnmatch.fnmatchcase(field, field_pattern) and fnmatch.fnmatchcase(event, event_pattern):
                self.used.add(number)
                return letters
        return ""

    def unused(self):
        return [f"roles.txt:{n}: {f} {e}" for n, _, f, e in self.rules if n not in self.used]


def read_events(path):
    """One dict per event: id (four words), name, fields, held, letter (of the map)."""
    if not path.exists():
        fail(f"{path} is not there")
    with path.open(encoding="utf-8", newline="") as file:
        rows = list(csv.DictReader(file, delimiter="\t"))
    events = []
    for row in rows:
        events.append({
            "id": tuple(int(row[f"data{i}"], 16) for i in range(1, 5)),
            "name": row["fmod_path"].strip(),
            "fields": [f.strip() for f in row["content_fields"].split(",") if f.strip()],
            "held": row["handle_kept"].strip() == "1",
            "map": row["code"].strip(),
        })
    return events


def read_banks(path):
    """name -> id, whether it has a place, whether it ends somewhere"""
    if not path.exists():
        fail(f"{path} is not there")
    with path.open(encoding="utf-8", newline="") as file:
        rows = list(csv.DictReader(file, delimiter="\t"))
    return {row["path"].strip(): {
        "id": tuple(int(word, 16) for word in row["guid"].split()),
        "place": row["has_a_place"].strip() == "yes",
        "ends": row["max"].strip() not in ("", "never"),
    } for row in rows}


def read_others(name="others.txt"):
    lines = []
    for number, words in lines_of(name):
        if len(words) not in (2, 3) or (len(words) == 3 and not re.fullmatch(r"0?\.\d+|1", words[2])):
            fail(f"{name}:{number}: an event, what the others hear, and perhaps an intensity")
        lines.append({"number": number, "event": words[0], "stand_in": "" if words[1] == "-" else words[1],
                      "intensity": float(words[2]) if len(words) == 3 else -1, "used": False})
    return lines


def stand_in(events, banks, lines):
    """What nobody else must hear as it is, because the game has made it for the ears of its own player: it has no place, or it is told and never
    gets weaker. Each such event needs a line of others.txt, and what stands in for it a place and an end. The events of the content that have
    changed with a new build of the game are found here, and not by a player who hears a friend in his own hand."""
    names = {e["name"]: e for e in events}
    missing = [e["name"] for e in events if e["name"] not in banks]
    if missing:
        fail("the banks do not have " + ", ".join(missing))
    homeless = []
    for event in list(events):
        bank = banks[event["name"]]
        told = set(event["letters"]) & set(TOLD)
        if bank["place"] and (bank["ends"] or not told):
            continue
        line = next((l for l in lines if fnmatch.fnmatchcase(event["name"], l["event"])), None)
        if not line:
            homeless.append(event["name"])
            continue
        line["used"] = True
        event["others"] = line["stand_in"]
        event["intensity"] = line["intensity"]
        if event["held"]:
            fail(f'{event["name"]} goes on until it is ended: only for short ones something else can be heard')
        if not line["stand_in"] or line["stand_in"] in names:
            continue
        # One that no gun of the content has: it belongs to the shot, like all of these.
        if line["stand_in"] not in banks:
            fail(f'others.txt:{line["number"]}: the banks do not have {line["stand_in"]}')
        extra = {"id": banks[line["stand_in"]]["id"], "name": line["stand_in"], "fields": [], "held": False, "map": "S", "letters": "S"}
        events.append(extra)
        names[extra["name"]] = extra
    if homeless:
        fail("no line in others.txt for what only its own player should hear: " + ", ".join(sorted(homeless)))
    for line in lines:
        if not line["used"]:
            fail(f'others.txt:{line["number"]}: {line["event"]} fits nothing')
        bank = banks.get(line["stand_in"])
        if line["stand_in"] and not (bank["place"] and bank["ends"]):
            fail(f'others.txt:{line["number"]}: {line["stand_in"]} has no {"end" if bank["place"] else "place"} either')


def decide(events, rules):
    short = {words[0] for _, words in lines_of("short.txt")}
    missing = []
    for event in events:
        letters = set()
        for field in event["fields"]:
            of_field = rules.letters(field, event["name"])
            letters.update(of_field)
            if not of_field:
                missing.append(f'{field} ({event["name"]})')
        if not event["fields"]:
            missing.append(f'no field plays {event["name"]}')
        event["letters"] = "".join(l for l in ROLES if l in letters)
        event["held"] = event["held"] and not short & set(event["fields"])
    if missing:
        fail("no rule for " + ", ".join(sorted(set(missing))))
    if rules.unused():
        fail("rules that fit nothing: " + "; ".join(rules.unused()))
    known = {f for e in events for f in e["fields"]}
    if short - known:
        fail(f"short.txt: unknown {', '.join(short - known)}")


def check(events):
    ids = [e["id"] for e in events]
    if len(set(ids)) != len(ids):
        fail("an event is there twice")
    names = [e["name"] for e in events]
    if len(set(names)) != len(names):
        fail("two events have one name")
    if len(events) >= 1023:
        fail("too many events for the ten bits of a message")
    for e in events:
        if not re.fullmatch(r"event:/[\w /.\-]+", e["name"]):
            fail(f'strange name: {e["name"]!r}')


def write(events, path):
    out = [
        "// Made by tools/sounds from the owner's own copy of the game. Not for the repository.",
        "#pragma once",
        "",
        '#include "game/sound/table.hpp"',
        "",
        "namespace coop::sound {",
        "",
        "inline constexpr Row kGameSounds[] = {",
    ]
    events = sorted(events, key=lambda e: e["id"])
    place = {e["name"]: i for i, e in enumerate(events)}
    for e in events:
        words = ", ".join(f"0x{w:08x}" for w in e["id"])
        roles = " | ".join(ROLES[l] for l in e["letters"])
        others = ""
        if "others" in e:
            others = f', {place[e["others"]] if e["others"] else "kNothing"}'
            if e["intensity"] >= 0:
                others += f', {e["intensity"]:g}f'
        out.append(f'    {{{{{{{words}}}}}, {roles}, {str(e["held"]).lower()}, "{e["name"]}"{others}}},')
    out += ["};", "", "}  // namespace coop::sound", ""]
    text = "\n".join(out)
    path.parent.mkdir(parents=True, exist_ok=True)
    if not path.exists() or path.read_text(encoding="utf-8") != text:
        path.write_text(text, encoding="utf-8", newline="\n")


def compare(events):
    """What roles.txt decides against what the map proposes, by letters."""
    for e in events:
        if set(e["letters"]) != set(e["map"]):
            print(f'  {e["map"]:>4} -> {e["letters"]:<4} {e["name"]}   {", ".join(e["fields"][:4])}')


def compare_with_content(events, path):
    """Every event that a component or an asset of the game refers to has to be in the table."""
    known = {e["id"] for e in events}
    base = sqlite3.connect(f"file:{path.as_posix()}?mode=ro", uri=True)
    found, strange = set(), {}

    def look(value, cls, field):
        if isinstance(value, dict):
            guid = value.get("Guid")
            if isinstance(guid, dict) and "Data1" in guid:
                event = tuple(guid[f"Data{i}"] & 0xFFFFFFFF for i in range(1, 5))
                if any(event):
                    found.add(event)
                    if event not in known:
                        strange.setdefault(event, set()).add(f"{cls}.{field}")
            for key, inner in value.items():
                look(inner, cls, f"{field}.{key}" if field else key)
        elif isinstance(value, list):
            for inner in value:
                look(inner, cls, field + "[]")

    for cls, text in base.execute("select cls, json from mb where json like '%\"Data1\"%'"):
        look(json.loads(text), cls, "")
    print(f"  the content refers to {len(found)} events; not in the table: {len(strange)}")
    for event, places in sorted(strange.items()):
        print("    " + " ".join(f"{w:08x}" for w in event), ", ".join(sorted(places)[:4]))
    never = known - found
    if never:
        print(f"  {len(never)} events of the table are not referred to")
    return not strange


def main():
    options = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    options.add_argument("--input", type=pathlib.Path, default=ROOT / "../local/re/maps/10-sounds.tsv")
    options.add_argument("--banks", type=pathlib.Path, default=ROOT / "../local/re/out/sound-015/events-all.tsv")
    options.add_argument("--output", type=pathlib.Path, default=ROOT / "src/gen/sound_table.hpp")
    options.add_argument("--compare", action="store_true")
    options.add_argument("--content", type=pathlib.Path)
    given = options.parse_args()

    events = read_events(given.input)
    decide(events, Rules())
    stand_in(events, read_banks(given.banks), read_others())
    check(events)
    write(events, given.output)
    if given.compare:
        compare(events)
    if given.content and not compare_with_content(events, given.content):
        fail("the content has events without a class")
    told = sum(1 for e in events if set(e["letters"]) & set(TOLD))
    print(f'SOUNDS OK | {len(events)} events, {told} of them can be told, {sum(e["held"] for e in events)} go on until they are ended, '
          f'{sum("others" in e for e in events)} are for the ears of their own player only')


if __name__ == "__main__":
    main()

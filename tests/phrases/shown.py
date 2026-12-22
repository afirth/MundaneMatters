"""Looks for the texts the player sees (notices, popups, lines spoken for them, the Promises Book) and wants a
translation in each language file that has a "shown" part. Texts passed on through several functions may escape it. Usage: shown.py <repo root>"""
import json
import re
import sys
from pathlib import Path

root = Path(sys.argv[1])
STRING = r'"((?:\\.|[^"\\\n])*)"'
# Built from pieces, so not found as written: how they come out, or why they need no entry.
BUILT = {
    "Sit {} for {} hour{}": ["Sit {} for half an hour", "Sit {} for 1 hour", "Sit {} for {} hours"],
    "{} sleeps in that bed now{}.": ["{} sleeps in that bed now.", "{} sleeps in that bed now, with you."],
    "come and see them{}": ["come and see them", "come and see them {}"],
    "to meet {}{}": ["to meet again", "to meet again, {}", "to meet at {}", "to meet at {}, {}"],
    "{}{} (they keep it for you)": ["{} (they keep it for you)", "{} (equipped)"],
    " declined (": ["{} declined ({})"],
    "Leads you to ": ["Leads you to {}"], "Shows you ": ["Shows you {}"],
    "Yes, lead the way to ": ["Yes, lead the way to {}."], "Please, take me to ": ["Please, take me to {}."],
    "Say this? (": ["Say this? ({})"],
    " Their work, shop or a quest they're part of may stop while they live with you.":
        ["Where will {} live? Their work, shop or a quest they're part of may stop while they live with you."],
    "Bed": ["Bed upstairs", "Bed downstairs", "Bed on this floor"],
    "Double bed": ["Double bed upstairs", "Double bed downstairs", "Double bed on this floor"],
}
# The self-test is for the developer.
SKIP = {"upstairs", "downstairs", "on this floor", "", " ", ".", ")", ": ", ", ", ", with you", "{}: {}", "{} {}", "{} gold", "\\\"", "half an", "s", " (equipped)", "again", "at ", "share", "player_floor", "packed", "Mundane Matters {}"}


def call(text, start):
    """The arguments of a call, from its opening bracket, up to the matching one outside strings."""
    depth, i = 0, start
    while True:
        if text[i] == '"':
            i = re.compile(STRING).match(text, i).end()
            continue
        depth += (text[i] in "({") - (text[i] in ")}")
        i += 1
        if depth == 0:
            return text[start:i]


def body(text, name):
    m = re.search(r"^(\t+)[^\n;=]*\b" + name + r"\([^\n;]*\)[^\n;]*\n\1\{\n(.*?)^\1\}\n", text, re.M | re.S)
    if not m:
        raise SystemExit(f"{name} not found")
    return m.group(2)


def strings(code):
    code = re.sub(r"\s//[^\n]*", "", code)
    code = re.sub(r'"\s*\n\s*"', "", code)  # one literal over several lines
    code = re.sub(r'(?:==|ConfigBool\(|ConfigFloat\(|Lookup\w*\()\s*' + STRING, "", code)
    return re.findall(STRING, code)


found = {}
for file in sorted((root / "src").glob("*.cpp")):
    text = file.read_text(encoding="utf-8")
    text = re.sub(r"^\s*//[^\n]*", "", text, flags=re.M)
    where = lambda at: f"{file.name}:{text.count(chr(10), 0, at) + 1}"
    for m in re.finditer(r"\b(?:Game::Notify|DebugNotify|Game::Pick|Game::Say|Confirm::Tip|Confirm::Check|NoteMissing|ConfirmMove|offer\.pick\.push_back|pick\.push_back)(?=\()", text):
        args = call(text, m.end())
        if m.group(0) == "Confirm::Tip":
            args = args.split(",", 1)[1]
        for s in strings(args):
            found.setdefault(s, where(m.start()))
    for m in re.finditer(r"\boffer\.(?:title|npc|detail|hint|acceptLabel|declineLabel|altLabel|chosenText) =\s*([^;]*);", text):
        for s in strings(m.group(1)):
            found.setdefault(s, where(m.start()))
    # Put together from variables first.
    for m in re.finditer(r"\b(?:s\.where|p\.what|p\.name|label|note|why|detail|std::string where) \+?=\s*([^;]*);|\blost\.push_back(\([^;]*);|\bDecline\(npc,([^;]*);", text):
        code = m.group(1) or m.group(2) or m.group(3)
        if m.group(3):
            code = code[code.rindex(","):] if "?" not in code else code[code.rindex("inn.empty()"):]
        for s in strings(code):
            found.setdefault(s, where(m.start()))
for name, functions in {"Pledges": ["WhatOf", "DueText"], "Loans": ["Span"], "Rest": ["RelationName"], "Promises": ["Describe"], "Ledger": ["TheirPromises"]}.items():
    text = (root / "src" / f"{name}.cpp").read_text(encoding="utf-8")
    for f in functions:
        for s in strings("\n".join(re.findall(r"(?:return|note =|what =|push_back|\?|:)[^;]*;", body(text, f)))):
            found.setdefault(s, f"{name}.cpp {f}")

# Found beside the texts, but only for the AI, the log or a comparison.
INTERNAL = {"bench", "stool", "friend", "what", "...", "more", "player woke", "the player never slept", "the player left", "no home", "too far", " or ", ",", "place",
            "{}For {}'s own: {}. Has {} gold to spend.", " - the NPC's home is right here, so \\\"let's go inside\\\" means it"}

missing = 0
for path in sorted((root / "data/SKSE/Plugins/MundaneMatters/lang").glob("*.json")):
    shown = json.loads(path.read_text(encoding="utf-8")).get("shown")
    if shown is None:
        continue
    keys = {k.replace("\n", "\\n").replace('"', '\\"') for k in shown}
    for s, at in found.items():
        if s in SKIP or s in INTERNAL or "{player}" in s or "self-test" in s or s == ", {} unreached":
            continue
        for want in BUILT.get(s, [s]):
            if want not in keys:
                print(f"NOT TRANSLATED ({path.name}): \"{want}\" ({at})")
                missing += 1
    for k, v in shown.items():
        gaps = k.count("{}")
        used = len(re.findall(r"\{\d?\}", v))
        if used > gaps or any(int(n) >= gaps for n in re.findall(r"\{(\d)\}", v)):
            print(f"MORE GAPS THAN THE ENGLISH ({path.name}): {k}")
            missing += 1
        elif used < gaps:
            print(f"LEAVES SOMETHING OUT ({path.name}): {k}")
            missing += 1
        if "{} {}" in k:
            print(f"NO WAY TO TELL WHERE THE FIRST PIECE ENDS: {k}")
            missing += 1
print(f"{len(found)} shown texts, " + (f"{missing} FAILED" if missing else "ALL OK"))
sys.exit(1 if missing else 0)

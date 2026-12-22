"""Cuts the plugin's word checks out of src/ as they are, so the test runs the real ones without the game.
Also collects every English sentence in the plugin (self-test, prompt, word lists): none may be changed.
(Comments and the prompt's line about German hold German examples and are left out.)
Usage: checks.py <repo root> <output header> <output sentences>"""
import re
import sys
from pathlib import Path

root, out, sentences = (Path(a) for a in sys.argv[1:4])
src = root / "src"


def read(name):
    return (src / name).read_text(encoding="utf-8").replace("\r\n", "\n")


def function(text, name):
    """One function's definition, by its name: from its first line to the brace on the same indent."""
    m = re.search(r"^(\t+)[^\n;=]*\b" + name + r"\([^\n;]*\)\n\1\{\n.*?^\1\}\n", text, re.M | re.S)
    if not m:
        raise SystemExit(f"{name} not found")
    return m.group(0)


def between(text, start, end):
    a = text.index(start)
    return text[a:text.index(end, a)]


FILES = {
    "Services": ["Padded", "HasAny", "Statements", "InsideWords", "VisitWords", "Leaving", "PlayerAsksCompany", "NpcOffersCompany",
                 "MeetWords", "IsStopWords"],
    "MoveIn": ["Padded", "HasAny", "PlayerAsks", "NpcAsks", "MoveOutWords", "BedWords"],
    "Pledges": ["StatesAmount", "RepaysDebt", "IsFarewell", "IsRough", "Hedged", "UnsureIn", "Commits", "Unsure", "Spaced", "HasPhrase",
                "StrongCommit", "Oath", "JointPlan", "Departing", "SaysVisit", "Withdraws", "AsksAboutPromises"],
    "Promises": ["Stem", "Tokens", "ScoreWords", "InEnglish", "Score", "UnnamedGiftWords", "Said"],
    "Ledger": ["BedrollHereWords", "BedrollPickUpWords", "DueFromHint"],
    "Trade": ["AsksPrice"],
    "VanillaLines": ["Threatens"],
}
parts = ["// Cut from src/ by checks.py; not a file to edit.\n"]
for name, functions in FILES.items():
    text = read(name + ".cpp")
    parts.append(f"namespace MundaneMatters::{name}\n{{\n")
    if name == "Promises":
        parts.append(between(text, "\t\tconst std::unordered_set<std::string> kFiller{", "\t\tstd::string Stem("))
    parts += [function(text, f) + "\n" for f in functions]
    parts.append("}\n")
text = read("TurnPipeline.cpp")
parts.append("namespace MundaneMatters::TurnPipeline\n{\n")
parts.append(between(text, "\t\tconst std::unordered_set<std::string> kPromiseWords{", "\t\t// Words from food and ingredient names"))
parts.append("\t\tconst std::unordered_set<std::string>& ItemWords();\n")
parts.append(between(text, "\t\t// Letters outside English", "\t\tvoid RunGift("))
parts.append("}\n")
parts.append("namespace MundaneMatters::Gestures\n{\n")
text = read("Gestures.cpp")
parts.append(between(text, "\t\tstruct Rule", "\tnamespace\n\t{\n\t\tvoid StandUp").replace("\t}\n\n\tstd::vector<Act> Read(", "\tstd::vector<Act> Read("))
parts.append("}\n")
out.write_text("".join(parts), encoding="utf-8")

english = set()
prompts = root / "data/SKSE/Plugins/SkyrimNet/external/mundanematters.core/prompts"
for file in [*(f for f in src.glob("*.cpp") if f.name != "Phrases.cpp"), root / "tools/logic_check.py", *prompts.rglob("*.prompt")]:
    for m in re.finditer(r'"((?:\\.|[^"\\\n])+)"', re.sub(r"\s//.*|(?m:^Lines may be in German.*$)", "", file.read_text(encoding="utf-8"))):
        line = m.group(1).replace('\\"', '"')
        if "\\" not in line:
            english.add(line)
sentences.write_text("\n".join(sorted(english)), encoding="utf-8")

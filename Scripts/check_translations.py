#!/usr/bin/env python3
"""Every German UI string must have an English entry (WLSettings.cpp, `English()`).

UI texts are written in German and wrapped in T(TEXT("...")) or WLSettings::Format(TEXT("..."), ...); the
German text is the key of the English table. A missing key silently shows German in the English UI, so
this check fails on every literal without an entry. Strings that read the same in both languages are
listed in SAME. Run by Scripts/check.sh; by hand:
  python3 -I Scripts/check_translations.py            (exit 1 and a list when keys are missing)
  python3 -I Scripts/check_translations.py --unused   (also lists table keys no literal uses; some are
                                                       reached through variables, so that list is a hint)
"""
import glob
import os
import re
import sys

# Windows encodes redirected output in the locale code page (cp1252); a German UI string with a character
# it does not know would stop the check with UnicodeEncodeError instead of listing it (PLAN 12.3)
if hasattr(sys.stdout, "reconfigure"):
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SOURCE = os.path.join(ROOT, "Source", "Wattlands")
LITERAL = r'"((?:[^"\\]|\\.)*)"'
KEY = re.compile(r'\{\s*TEXT\(' + LITERAL + r'\)\s*,\s*TEXT\(')
USE = re.compile(r'\b(?:T|Format)\(\s*TEXT\(' + LITERAL + r'\)')
# Identical in English: names, numbers and placeholders only
SAME = {"Start", "Wattlands", "Level {0}", "{0}: {1} min", "{0} · auto",
        # bot names seed the bot's bike, look and physics (WLBike.cpp): translated, a run in English would
        # ride different bots than one in German
        "Fahrer {0}", "Gegenverkehr {0}"}


def scan(source=SOURCE):
    with open(os.path.join(source, "WLSettings.cpp"), encoding="utf-8") as f:
        keys = set(KEY.findall(f.read()))
    used = {}
    for path in sorted(glob.glob(os.path.join(source, "**", "*.cpp"), recursive=True)
                       + glob.glob(os.path.join(source, "**", "*.h"), recursive=True)):
        if os.sep + "Tests" + os.sep in path:
            continue  # tests feed the translator German on purpose
        with open(path, encoding="utf-8") as f:
            text = f.read()
        for m in USE.finditer(text):
            line = text.count("\n", 0, m.start()) + 1
            used.setdefault(m.group(1), "%s:%d" % (os.path.relpath(path, ROOT), line))
    missing = sorted((where, s) for s, where in used.items()
                     if s not in keys and s not in SAME and re.search(r"[a-zäöüß]", s))
    return keys, used, missing


def main(argv):
    keys, used, missing = scan()
    for where, s in missing:
        print("%s: no English entry for %r" % (where, s))
    if "--unused" in argv:
        for s in sorted(keys - set(used)):
            print("unused key (maybe reached through a variable): %r" % s)
    print("translations: %d keys, %d literals, %d missing" % (len(keys), len(used), len(missing)))
    return 1 if missing else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))

"""Refresh embedded launcher translations from the upstream string catalog."""
import json
import re
from pathlib import Path

root = Path(__file__).resolve().parent
catalog = json.loads((root.parent / "Tinycast/Resources/Localizable.xcstrings").read_text("utf-8"))["strings"]
labels = {s for p in (root / "src").glob("*.cpp")
          for s in re.findall(r'L"([^"\\\n]+)"', p.read_text("utf-8")) if len(s) > 1}
labels.update(f"Set Volume to {level}%" for level in (0, 25, 50, 75, 100))
names = {key.lower(): key for key in catalog}
aliases = {
    "Search settings…": "Search Settings", "Search events…": "Search your schedule…",
    "Search assigned shortcuts…": "Search shortcuts…", "Switch windows…": "Search open windows…",
    "Search menu items…": "Search menu bar items…", "Search conversations…": "Search chats…",
    "Search actions…": "Search for actions…", "Search Menu Items": "Search Menu Bar Items",
    "Switch room or layout…": "Search layouts…", "Custom shell commands": "Custom Commands",
    "Search Emoji": "Search Emoji & Symbols", "Show widgets": "Widgets", "Launch at sign-in": "Launch at Login",
}
folder = root / "i18n"
extras = [line.split("|") for line in (folder / "windows.txt").read_text("utf-8").splitlines()]
for index, lang in enumerate("de es fr ja ko pt ru zh-Hans".split(), 1):
    strings = {}
    for label in labels:
        key = aliases.get(label, label if label in catalog else names.get(label.lower(), label))
        value = catalog.get(key, {}).get("localizations", {}).get(lang, {}).get("stringUnit", {}).get("value")
        if not value or value == label or any(c in value for c in "\r\n\t"):
            continue
        # Percentage presets use literal numbers, not formatted string arguments.
        if "%" in value and not (label.startswith("Set Volume to ") and re.search(r"\d\s?%", value)):
            continue
        strings[label] = value
    for row in extras:
        assert len(row) == 9, row
        strings[row[0]] = row[index]
    assert len({strings.get(k, k) for k in ("Sleep", "Hibernate", "Sleep Displays")}) == 3, lang
    (folder / (lang + ".tsv")).write_bytes("".join(f"{k}\t{v}\n" for k, v in sorted(strings.items())).encode())
    print(lang, len(strings))

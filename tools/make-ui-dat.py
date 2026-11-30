"""Packs the SC4MP UI scripts in `ui`, their images in `ui/images` and the advice script into `sc4mp-dll-ui.dat`, which goes in the Plugins folder with `sc4mp.dll`.

The game reads UI scripts (type 0) from any DBPF file in Plugins, so the DLL can create windows from them by group and instance (see `ChatPanel.cpp`). The files are stored uncompressed, which SimCity 4 reads fine.
The scripts use the images as `image={46a006b0,<instance>}`, like the game's own UI images and the launcher's `sc4mp-ui.dat`. The images are drawn by `make-ui-images.py`.

Usage: python tools/make-ui-dat.py [output.dat]
"""

import re
import struct
import sys
import time
from pathlib import Path

# File name in `ui` -> (group, instance). These must match the keys in the DLL's source.
UI_FILES = {
	"ChatPanel.ui": (0xC0E6A1C5, 0x1A9F3B21),
	"GuardDialog.ui": (0xC0E6A1C5, 0x5D2C7E43),
	"AlertDialog.ui": (0xC0E6A1C5, 0x5D2C7E44),
	"AutosaveDialog.ui": (0xC0E6A1C5, 0x5D2C7E45),
	"ClaimDialog.ui": (0xC0E6A1C5, 0x5D2C7E46),
}

UI_TYPE = 0x00000000

# File name in `ui/images` -> instance. They're PNGs in the game's UI image group. The instances are random, so they
# don't clash with the game's, the launcher's (0x14416302, 0x14416312, 0x14416314, 0xEA7F0EAE) or other plugins' images.
# The panel frames and most buttons are the game's own images, which the scripts use by their keys, so they aren't here.
IMAGE_FILES = {
	"chat-field.png": 0xF9C0707C,
	"chat-field-typing.png": 0x62225A7B,
	"chat-minimize.png": 0x391B92E8,
	"chat-chip.png": 0x3B71C9C9,
	"chat-count.png": 0x4D2E7A26,
	"chat-hint.png": 0x4D2E7A27,
	"status-tip.png": 0x5C3B8E21,
	"autosave-notice.png": 0x6A4F1D93,
	"status-saved.png": 0xEB0C124A,
	"status-saving.png": 0x8ED6ED86,
	"status-failed.png": 0x8E5FC42E,
	"status-not-saved.png": 0xCA21110A,
	"status-connected.png": 0xBD4F44DD,
	"status-disconnected.png": 0xBEF3434A,
	"status-guest.png": 0x71DB29A5,
	"meltdown.png": 0x37A814C6,	# the nuclear meltdown advice's picture (sc4://image/46a006b0/37a814c6_Meltdown.png in ui/NeighborAdvice.lua): the game's own meltdown, from a screenshot (112 by 84, beside the text), not drawn by make-ui-images.py
}

IMAGE_TYPE = 0x856DDBAC
IMAGE_GROUP = 0x46A006B0

# File name in `ui` -> instance. They're Lua scripts in the game's advice group, which the game runs when it starts if they begin
# with a package signature. The instance is random, so it doesn't clash with the game's or other plugins' scripts.
LUA_FILES = {
	"NeighborAdvice.lua": 0x77044A79,
}

LUA_TYPE = 0xCA63E2A3
LUA_GROUP = 0x4A5E8EF6

# The scripts' texts, `[[text@<instance> <text>]]`, also go in the game's text database, in its advice texts' group, since the game
# looks them up there and shows an error for those it can't find. The instances are random, so they don't clash with the game's.
LTEXT_TYPE = 0x2026960B
LTEXT_GROUP = 0x6A231EA4


def make_dbpf(entries):
	"""Returns a DBPF 1.0 file with index version 7.0, like the ones UIEditor and the Reader write. `entries` is a list of (type, group, instance, data)."""

	header_size = 96
	body = b""
	index = b""
	for type_id, group, instance, data in entries:
		index += struct.pack("<5I", type_id, group, instance, header_size + len(body), len(data))
		body += data

	now = int(time.time())
	header = b"DBPF" + struct.pack("<2I", 1, 0) + bytes(12)
	header += struct.pack("<9I", now, now, 7, len(entries), header_size + len(body), len(index), 0, 0, 0)
	header += struct.pack("<I", 0) + bytes(32)	# index minor version
	assert len(header) == header_size

	return header + body + index


def main():
	root = Path(__file__).resolve().parent.parent
	output = Path(sys.argv[1]) if len(sys.argv) > 1 else root / "sc4mp-dll-ui.dat"

	entries = []
	for name, (group, instance) in UI_FILES.items():
		# The game wants Windows line endings, like the scripts it ships with
		text = (root / "ui" / name).read_text(encoding="utf-8").replace("\r\n", "\n").replace("\n", "\r\n")
		entries.append((UI_TYPE, group, instance, text.encode("utf-8")))

	for name, instance in IMAGE_FILES.items():
		entries.append((IMAGE_TYPE, IMAGE_GROUP, instance, (root / "ui" / "images" / name).read_bytes()))

	for name, instance in LUA_FILES.items():
		text = (root / "ui" / name).read_text(encoding="utf-8").replace("\r\n", "\n").replace("\n", "\r\n")
		entries.append((LUA_TYPE, LUA_GROUP, instance, text.encode("utf-8")))

		# The game's text format: the length in characters, 0x1000, then UTF-16
		for text_instance, string in re.findall(r"\[\[text@([0-9a-fA-F]{8}) (.*?)\]\]", text, re.DOTALL):
			entries.append((LTEXT_TYPE, LTEXT_GROUP, int(text_instance, 16), struct.pack("<2H", len(string), 0x1000) + string.encode("utf-16-le")))

	output.write_bytes(make_dbpf(entries))
	print(f"Wrote {output}")


if __name__ == "__main__":
	main()

#!/usr/bin/env python3
#
# Writes src/keyboard/htmlcode.h from src/keyboard/HTMLCSSKB.html.
#
# The web keyboard is not served from the file system: WebKB.cpp sends a byte
# array that is compiled into the firmware. Every change to the HTML therefore
# has to be turned into that array again:
#
#     make webkb          regenerate htmlcode.h
#     make checkwebkb     fail when the two are out of sync (runs in "make test")
#
# The layout of the array (12 bytes per line, const, wrapped in the Config.h
# guard) is the one the rest of the project expects.

import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HTML = os.path.join(ROOT, "src", "keyboard", "HTMLCSSKB.html")
HEADER = os.path.join(ROOT, "src", "keyboard", "htmlcode.h")


def render(data):
    lines = [
        '#include "../Config.h"',
        "#ifdef USE_WEB_KEYBOARD",
        "",
        "const unsigned char HTMLCSSKB_html[] = {",
    ]
    for i in range(0, len(data), 12):
        lines.append("    " + " ".join("0x%02x," % b for b in data[i:i + 12]))
    lines += [
        "};",
        "unsigned int HTMLCSSKB_html_len = %d;" % len(data),
        "",
        "#endif",
    ]
    return "\n".join(lines) + "\n"


def main():
    check = "--check" in sys.argv[1:]

    with open(HTML, "rb") as f:
        data = f.read()
    header = render(data)
    old = None
    if os.path.exists(HEADER):
        with open(HEADER) as f:
            old = f.read()

    if check:
        if old != header:
            sys.stderr.write(
                "htmlcode.h does not match HTMLCSSKB.html, run \"make webkb\"\n"
            )
            return 1
        print("checkwebkb: htmlcode.h matches HTMLCSSKB.html (%d bytes)" % len(data))
        return 0

    if old == header:
        print("webkb: htmlcode.h is up to date (%d bytes)" % len(data))
        return 0
    with open(HEADER, "w") as f:
        f.write(header)
    print("webkb: htmlcode.h written (%d bytes)" % len(data))
    return 0


if __name__ == "__main__":
    sys.exit(main())

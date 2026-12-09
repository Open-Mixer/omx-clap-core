#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
"""The supplement bundle, rendered from its declaration (lv2/supplements/supplements.json):

    lv2-supplements.py <supplements.json> <out dir>     write <out dir>/<bundle>/manifest.ttl
    lv2-supplements.py --check <supplements.json> <bundle dir>   exit 1 unless the bundle's manifest is what it renders

The bundle is data only: a manifest naming the plugins it supplements and no plugin of its own, so omx-clap-host takes
it as one of each plugin's data bundles (src/lv2_locate.h: a manifest that names the URI and never says the word
"binary"), and a host that loads every bundle reads it with the plugin. Each declared path property becomes an
lv2:Parameter of range atom:Path (or atom:String), with its symbol, its label and, for a path, the family's file types
(mod:fileTypes, which Zynthian's file controller filters by), listed in the plugin's patch:writable (and patch:readable
when declared readable)."""
import itertools
import json
import os
import sys

HEADER = """# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
# Rendered by tools/lv2-supplements.py from lv2/supplements/supplements.json: change the declaration, never this file.
# What these plugins do and their own Turtle does not say, read with their bundles by any LV2 host.
@prefix atom:  <http://lv2plug.in/ns/ext/atom#> .
@prefix lv2:   <http://lv2plug.in/ns/lv2core#> .
@prefix mod:   <http://moddevices.com/ns/mod#> .
@prefix patch: <http://lv2plug.in/ns/ext/patch#> .
@prefix rdfs:  <http://www.w3.org/2000/01/rdf-schema#> .
"""


def fill(template, values, base):
    """`template` with each {s} the next of `values` counted from 0, each {n} from 1 (in order of appearance)

    PRE: `template` is a string with no more {s} and {n} than `values` has integers.
    POST: the string with every {s} and {n} replaced, `template` and `values` unchanged."""
    assert template.count("{s}") + template.count("{n}") <= len(values), "fill: fewer values than placeholders"
    out, k = template, 0
    while "{s}" in out or "{n}" in out:
        i, j = out.find("{s}"), out.find("{n}")
        at = min(x for x in (i, j) if x >= 0)
        out = out[:at] + str(values[k] + (base if out[at:at + 3] == "{n}" else 0)) + out[at + 3:]
        k += 1
    return out


def turtle_string(s):
    """`s` as a Turtle string literal.

    PRE: `s` holds no double quote, backslash, newline or carriage return (refused by SystemExit).
    POST: `s` between double quotes."""
    if any(c in s for c in '"\\\n\r'):
        raise SystemExit("lv2-supplements: a label holds a character Turtle would need escaped: %r" % s)
    return '"%s"' % s


def render(decl):
    """The bundle's manifest.ttl, rendered from the declaration.

    PRE: `decl` is the parsed declaration, a dict with its "families"; a range other than Path or String, a label
    Turtle would need escaped, or a manifest saying "binary" is refused by SystemExit.
    POST: the manifest text, every declared property an lv2:Parameter listed in its plugin's patch:writable (and
    patch:readable when declared readable)."""
    assert isinstance(decl, dict) and "families" in decl, "render: the declaration names no families"
    lines = [HEADER]
    for fam in decl["families"]:
        lines.append("\n# %s, read on %s\n" % (fam["name"], fam["read_on"]))
        for pl in fam["plugins"]:
            props = []
            for prop in pl["properties"]:
                for values in itertools.product(*[range(n) for n in prop.get("sets", [])]):
                    pid = fill(prop["id"], values, 0)
                    props.append((fam["property"].format(uri=pl["uri"], id=pid), pid, fill(prop["label"], values, 1), prop))
            for verb, which in (("writable", props), ("readable", [x for x in props if x[3].get("readable")])):
                if which:
                    lines.append("<%s> patch:%s\n    %s .\n" % (pl["uri"], verb, " ,\n    ".join("<%s>" % x[0] for x in which)))
            for uri, pid, label, prop in props:
                if prop.get("range", "Path") == "Path":
                    tail = "rdfs:range atom:Path ; mod:fileTypes %s" % turtle_string(fam["file_types"])
                elif prop["range"] == "String":
                    tail = "rdfs:range atom:String"
                else:
                    raise SystemExit("lv2-supplements: %s: a range is Path or String, not %r" % (uri, prop["range"]))
                lines.append("<%s> a lv2:Parameter ; lv2:symbol %s ; rdfs:label %s ; %s .\n"
                             % (uri, turtle_string(pid), turtle_string(label), tail))
    text = "".join(lines)
    # a data bundle never says the word: omx-clap-host would read it as a plugin's own bundle (src/lv2_locate.c)
    if "binary" in text:
        raise SystemExit("lv2-supplements: the rendered manifest says 'binary': omx-clap-host would not take it as data")
    return text


def main(argv):
    """The command line the module docstring gives.

    PRE: none (any other argument list prints the usage).
    POST: 0 with the manifest written or found current; 1 when --check finds it is not; 2 with the usage printed."""
    if len(argv) == 4 and argv[1] == "--check":
        decl = json.load(open(argv[2]))
        path = os.path.join(argv[3], "manifest.ttl")
        have = open(path).read() if os.path.exists(path) else None
        if have != render(decl):
            print("lv2-supplements: %s is not what %s renders: run tools/lv2-supplements.py" % (path, argv[2]), file=sys.stderr)
            return 1
        print("lv2-supplements: %s is current" % path)
        return 0
    if len(argv) != 3:
        print(__doc__, file=sys.stderr)
        return 2
    decl = json.load(open(argv[1]))
    out = os.path.join(argv[2], decl["bundle"])
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(out, "manifest.ttl"), "w") as f:
        f.write(render(decl))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))

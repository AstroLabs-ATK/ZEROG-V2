#!/usr/bin/env python3
# Turns pro3_probe.json (WebHID recording) into a C header of raw reports for the decoder test.
import json, sys
j = json.load(open(sys.argv[1]))
extra = json.load(open(sys.argv[2])) if len(sys.argv) > 2 else None   # an earlier recording, names prefixed run1/
def arr(b): return ", ".join(str(x) for x in b)
print("// generated from pro3_probe.json: do not edit")
print("struct ProbeReport { const char *name; unsigned char id; unsigned char data[31]; };")
print("static const ProbeReport kProbe[] = {")
print('    { "neutral", %d, { %s } },' % (j["neutral"]["id"], arr(j["neutral"]["bytes"])))
for k, c in j["controls"].items():
    assert len(c["bytes"]) == 31 and c["reportId"] == 4, k
    print('    { "%s", %d, { %s } },' % (k.replace('"', ''), c["reportId"], arr(c["bytes"])))
if extra:
    for k, c in extra["controls"].items():
        assert len(c["bytes"]) == 31 and c["reportId"] == 4, k
        print('    { "run1/%s", %d, { %s } },' % (k.replace('"', ''), c["reportId"], arr(c["bytes"])))
print("};")

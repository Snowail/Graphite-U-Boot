#!/bin/sh
# SPDX-License-Identifier: GPL-2.0+
# Execute the production v1 policy/parser/stream state machine on synthetic
# NAND/UBI metadata. No real device, flash calls or network.
set -eu
root=$(CDPATH= cd -- "$(dirname "$0")/../.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
mkdir -p "$tmp/include/net" "$tmp/include/linux"
cp "$root"/include/net/httpd-json.h "$root"/include/net/httpd-jsmn.h "$tmp/include/net/"
printf '#include <stdio.h>\n#include <stdarg.h>\n' >"$tmp/include/vsprintf.h"
printf 'static inline int hex_to_bin(char c) {if(c>='"'"'0'"'"'&&c<='"'"'9'"'"')return c-'"'"'0'"'"'; if(c>='"'"'a'"'"'&&c<='"'"'f'"'"')return c-'"'"'a'"'"'+10;if(c>='"'"'A'"'"'&&c<='"'"'F'"'"')return c-'"'"'A'"'"'+10;return -1;}\n' >"$tmp/include/hexdump.h"
printf '#include <ctype.h>\n' >"$tmp/include/linux/ctype.h"
cc -std=gnu11 -O2 -Wno-deprecated-declarations -I"$tmp/include" "$root/test/graphite-recovery/policy.c" -lcrypto -o "$tmp/policy"
"$tmp/policy"
"$root/test/graphite-recovery/durable.sh"
# Check that every destructive control is outside the default safe view.
python3 - "$root/net/lwip/httpd-page.html" <<'PY'
from html.parser import HTMLParser
import sys
class Check(HTMLParser):
    def __init__(self):
        super().__init__()
        self.zone = None
        self.ids = {}
    def handle_starttag(self, tag, attrs):
        a = dict(attrs)
        if tag == 'section':
            self.zone = a.get('id')
        if a.get('id'):
            assert a['id'] not in self.ids, a['id']
            self.ids[a['id']] = self.zone
    def handle_endtag(self, tag):
        if tag == 'section':
            self.zone = None
c=Check()
c.feed(open(sys.argv[1]).read())
for x in ('flashButton','bl2Button','ubootButton','rebuildButton','boardDataList','writeButton','allFlashButton','scrubButton'):
    assert c.ids[x] == 'advanced',(x,c.ids[x])
for x in ('reviewFirst','reviewUpgrade','goBackup'):
    assert c.ids[x] == 'flash',(x,c.ids[x])
assert c.ids['safeBackupButton']=='backup'
print('PASS: embedded default safe/preflight versus advanced action placement')
PY

#!/usr/bin/env python3
"""Pack the standard MD three-component FIP; no key or device I/O."""
import argparse,hashlib,struct
from pathlib import Path
UUIDS=[bytes.fromhex(x) for x in ('47d4086d4cfe98469b952950cbbd5a00','d6d0eea7fcead54b97829934f234b6e4','74f94f85a8044f218572be03a2a41101')]
PHY_SHA='bc239d2258605e5fa188415eeb1b5c2a19563b3e86d817db3a8ace111ef10ec1'
def pack(bl31,bl33,phy):
    assert all((bl31,bl33,phy)) and len(phy)==147456 and hashlib.sha256(phy).hexdigest()==PHY_SHA
    out=bytearray(1024);struct.pack_into('<IIQ',out,0,0xaa640001,0x12345678,0)
    for i,data in enumerate((bl31,bl33,phy)):
        out.extend(bytes((-len(out))%1024))
        off=len(out);struct.pack_into('<16sQQQ',out,16+i*40,UUIDS[i],off,len(data),0)
        out.extend(data)
    assert 4*126976<len(out)<=5*126976 and len(out)<=1048576
    struct.pack_into('<16sQQQ',out,136,bytes(16),len(out),0,0)
    return bytes(out)
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('bl31',type=Path);p.add_argument('bl33',type=Path);p.add_argument('phy',type=Path);p.add_argument('output',type=Path);a=p.parse_args()
    a.output.write_bytes(pack(a.bl31.read_bytes(),a.bl33.read_bytes(),a.phy.read_bytes()))

"""Offline independent check of the exact helper's eight-PEB raw PHY prefix.

This does not emulate NAND or write a device. Actual production C fallback is
independently tested by the U-Boot bootstrap-phy.sh host fixture.
"""
import argparse,hashlib,struct,zlib
from pathlib import Path

PEB=0x20000
PAGE=0x800
DATA=0x1000
LEB=PEB-DATA
PHY_UUID=bytes.fromhex("74f94f85a8044f218572be03a2a41101")
PHY_SHA="bc239d2258605e5fa188415eeb1b5c2a19563b3e86d817db3a8ace111ef10ec1"
def digest(data):return hashlib.sha256(data).hexdigest()
def be32(data,off):return struct.unpack_from(">I",data,off)[0]
def be64(data,off):return struct.unpack_from(">Q",data,off)[0]
def le32(data,off):return struct.unpack_from("<I",data,off)[0]
def le64(data,off):return struct.unpack_from("<Q",data,off)[0]
def erased(data):return all(c==255 for c in data)
def crc(data):return zlib.crc32(data)^0xffffffff
def checked(condition,why):
    if not condition:raise ValueError(why)
def crc_header(data):return len(data)>=4 and be32(data,len(data)-4)==crc(data[:-4])
def parse(raw, fip, wanted_bootstrap, wanted_fip):
    checked(len(raw)==8*PEB and digest(raw)==wanted_bootstrap,"bootstrap exact size/hash")
    checked(4*LEB<len(fip)<=5*LEB and digest(fip)==wanted_fip,"FIP exact size/hash and five LEB")
    tables=[];payload=[]
    for i in range(8):
        p=raw[i*PEB:(i+1)*PEB]
        ec=p[:64]
        checked(be32(ec,0)==0x55424923 and ec[4]==1 and ec[5:8]==(b"EOF" if i==7 else bytes([255])*3)
                and be64(ec,8)==0 and be32(ec,16)==PAGE and be32(ec,20)==DATA
                and be32(ec,24)==0x47524150 and erased(ec[28:60])
                and crc_header(ec) and erased(p[64:PAGE]),f"EC header {i}")
        if i==7:
            checked(erased(p[64:]),"EOF/erased eighth PEB")
            continue
        v=p[PAGE:PAGE+64];d=p[DATA:]
        layout=i<2
        checked(be32(v,0)==0x55424921 and v[4]==1 and v[5]==(1 if layout else 2)
                and v[6]==0 and v[7]==(5 if layout else 0)
                and be32(v,8)==(0x7fffefff if layout else 0)
                and be32(v,12)==(i if layout else i-2)
                and erased(v[16:20]) and be32(v,28)==0 and erased(v[36:40])
                and be64(v,40)==i+1 and erased(v[48:60]) and crc_header(v)
                and erased(p[PAGE+64:DATA]),f"VID header {i}")
        n=be32(v,20)
        if layout:
            checked(n==be32(v,24)==be32(v,32)==0,f"layout fields {i}")
            table=d[:128*172]
            checked(erased(d[len(table):]),f"layout padding {i}")
            for j in range(128):
                row=table[j*172:(j+1)*172]
                checked(crc_header(row),f"VTBL crc {i}/{j}")
                if j==0:
                    expected=bytearray(168)
                    struct.pack_into(">III",expected,0,5,1,0)
                    expected[12]=2
                    struct.pack_into(">H",expected,14,3)
                    expected[16:19]=b"fip"
                    checked(row[:-4]==expected,f"VTBL exact fip {i}")
                else:checked(not any(row[:-4]),f"VTBL nonempty other {i}/{j}")
            tables.append(table)
        else:
            checked(0<n<=LEB and (i==6 or n==LEB) and be32(v,24)==5
                    and be32(v,32)==crc(d[:n]) and erased(d[n:]),f"static FIP payload {i}")
            payload.append(d[:n])
    checked(len(tables)==2 and tables[0]==tables[1],"duplicate VTBL not identical")
    checked(len(payload)==5 and b"".join(payload)==fip,"reconstructed FIP differs from signed artifact")
    checked(le32(fip,0)==0xaa640001,"FIP signature")
    last=0;first=None;offset=None
    for pos in range(16,16+8*40,40):
        uuid=fip[pos:pos+16];off=le64(fip,pos+16);size=le64(fip,pos+24)
        if uuid==bytes(16):
            checked(size==0 and off==len(fip) and first is not None and first>=pos+40
                    and offset is not None,"FIP terminator and expected PHY component")
            break
        checked(size>0 and off>=last and off+size<=len(fip),"FIP bounds/order")
        if first is None:first=off
        last=off+size
        if uuid==PHY_UUID:
            checked(offset is None and size==0x24000,"unique PHY component length")
            offset=off
    else:raise ValueError("no FIP terminator")
    phy=fip[offset:offset+0x24000]
    checked(digest(phy)==PHY_SHA,"pinned standalone PHY firmware digest")
    return {"first_eight_pebs":True,"ec_headers":8,"vid_headers":7,"vtbl_records":256,
            "fip_payloads":5,"phy_pinned":True,"phy_component_bytes":len(phy),
            "phy_sha256":PHY_SHA,"bootstrap_sha256":wanted_bootstrap,"fip_sha256":wanted_fip,
            "device_access":False,"writes_enabled":False}

if __name__=="__main__":
    import json
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--bootstrap",type=Path,required=True);p.add_argument("--fip",type=Path,required=True)
    p.add_argument("--bootstrap-sha256",required=True);p.add_argument("--fip-sha256",required=True)
    a=p.parse_args()
    print(json.dumps(parse(a.bootstrap.read_bytes(),a.fip.read_bytes(),a.bootstrap_sha256,a.fip_sha256),indent=2))

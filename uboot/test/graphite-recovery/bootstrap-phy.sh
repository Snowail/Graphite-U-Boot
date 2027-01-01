#!/bin/sh
# Host regression uses real driver functions with mock read-only MTD/UBI.
set -eu
test "$#" = 2
root=$(cd "$(dirname "$0")/../.." && pwd)
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
python3 - "$root/drivers/net/phy/airoha/air_en8811.c" "$tmp/test.c" <<'PY'
import pathlib,sys
s=pathlib.Path(sys.argv[1]).read_text()
source=s[s.index('#define GRAPHITE_BOOTSTRAP_PEB'):s.index('\n#endif\n\nstatic int en8811h_read_fw')]
mock=r'''
#include <assert.h>
#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <openssl/sha.h>
#include <zlib.h>
typedef uint8_t u8; typedef uint64_t u64;
#define get_unaligned_be16(p) ((uint16_t)((p)[0]<<8|(p)[1]))
static uint32_t get_unaligned_be32(const u8 *p) { return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3]; }
static u64 get_unaligned_be64(const u8 *p) { return (u64)get_unaligned_be32(p)<<32|get_unaligned_be32(p+4); }
static uint32_t get_unaligned_le32(const u8 *p) { return (uint32_t)p[3]<<24|(uint32_t)p[2]<<16|(uint32_t)p[1]<<8|p[0]; }
static u64 get_unaligned_le64(const u8 *p) { return (u64)get_unaligned_le32(p+4)<<32|get_unaligned_le32(p); }
static void put_be32(u8 *p,uint32_t n) { p[0]=n>>24;p[1]=n>>16;p[2]=n>>8;p[3]=n; }
static uint32_t crc32_no_comp(uint32_t n,const u8 *p,size_t l) {return crc32(n^0xffffffffU,p,l)^0xffffffffU;}
#define CHUNKSZ_SHA256 65536
static void sha256_csum_wd(const u8 *p,size_t n,u8 *d,unsigned chunk){(void)chunk;SHA256(p,n,d);}
#define IS_ERR(p) ((p)==NULL)
#define PTR_ERR(p) (-ENOENT)
struct mtd_info {struct mtd_info *parent;u64 size,offset;unsigned erasesize,writesize,oobsize;};
static struct mtd_info parent={NULL,0x10000000,0,0x20000,0x800,128};
static struct mtd_info part={&parent,0xffe0000,0x20000,0x20000,0x800,128};
static unsigned char bootstrap[8*0x20000], regular[1024*1024];
static size_t regular_size;
static int raw_reads,attach_ok,short_read,bad_peb,unknown_board,variant,mtd_failure,ubi_partial;
static void *ubi_devices[1];
static int ofnode_root(void){return 0;}
static const char *ofnode_read_string(int n,const char *p){(void)n;(void)p;return unknown_board?"other,board":"nokia,xg-040g-md-ubi";}
static bool ofnode_read_bool(int n,const char *p){(void)n;(void)p;return variant;}
static int mtd_probe_devices(void){return mtd_failure;}
static struct mtd_info *get_mtd_device_nm(const char *n){assert(!strcmp(n,"ubi"));return &part;}
static bool mtd_is_partition(struct mtd_info *m){return m->parent!=NULL;}
static void put_mtd_device(struct mtd_info *m){assert(m==&part);}
static void *malloc_cache_aligned(size_t n){return malloc(n);}
static int mtd_block_isbad(struct mtd_info *m,u64 off){assert(m==&part);return bad_peb==(int)(off/0x20000)+1;}
static int mtd_read(struct mtd_info *m,u64 off,size_t n,size_t *read,u8 *out){
 assert(m==&part&&n==0x20000&&off+n<=sizeof(bootstrap));
 raw_reads++;memcpy(out,bootstrap+off,n);*read=short_read?n-1:n;return 0;
}
static int ubi_part(const char *n,const char *x){assert(!strcmp(n,"ubi"));assert(x==NULL);ubi_devices[0]=(attach_ok||ubi_partial)?&part:NULL;return attach_ok?0:-EINVAL;}
static int ubi_volume_get_size(const char *n,size_t *used,void *reserved){assert(!strcmp(n,"fip")&&reserved==NULL);*used=regular_size;return 0;}
static int ubi_volume_read_quiet(const char *n,void *d,u64 off,size_t l){assert(!strcmp(n,"fip"));if(off+l>regular_size)return -EINVAL;memcpy(d,regular+off,l);return 0;}
'''
test=r'''
static void read_file(const char *path,void *out,size_t len){FILE *f=fopen(path,"rb");assert(f);assert(fread(out,1,len,f)==len);assert(fgetc(f)==EOF);fclose(f);}
static int check(void){u8 out[0x24000];size_t length=0;int r=graphite_en8811_fip_fw(out,sizeof(out),&length);if(!r)assert(length==sizeof(out));return r;}
static void reseal_payload(int i){u8 *p=bootstrap+i*0x20000,*v=p+0x800;size_t len=get_unaligned_be32(v+20);put_be32(v+32,crc32_no_comp(0xffffffffU,p+0x1000,len));put_be32(v+60,crc32_no_comp(0xffffffffU,v,60));}
int main(int argc,char **argv){
 assert(argc==3);read_file(argv[1],bootstrap,sizeof(bootstrap));
 FILE *fp=fopen(argv[2],"rb");assert(fp);regular_size=fread(regular,1,sizeof(regular),fp);assert(feof(fp));fclose(fp);
 assert(!check()&&raw_reads==8);
 attach_ok=1;raw_reads=0;assert(!check()&&!raw_reads);
 regular[0]^=1;assert(check()&&!raw_reads);regular[0]^=1;
 attach_ok=0;ubi_partial=1;assert(check()&&!raw_reads);ubi_partial=0;
 unknown_board=1;assert(check()&&!raw_reads);unknown_board=0;
 variant=1;assert(check()&&!raw_reads);variant=0;
 part.offset+=1;assert(check()&&!raw_reads);part.offset-=1;
 bad_peb=2;assert(check());bad_peb=0;
 short_read=1;assert(check());short_read=0;
 bootstrap[60]^=1;assert(check());bootstrap[60]^=1;
 /* Wrong image sequence with a valid recomputed EC CRC must fail. */
 put_be32(bootstrap+24,0x722a43ddU);
 put_be32(bootstrap+60,crc32_no_comp(0xffffffffU,bootstrap,60));assert(check());
 put_be32(bootstrap+24,0x47524150U);
 put_be32(bootstrap+60,crc32_no_comp(0xffffffffU,bootstrap,60));
 /* Recomputed valid CRC on a noncanonical VTBL entry still fails. */
 u8 *table=bootstrap+0x1000;
 put_be32(table,6);put_be32(table+168,crc32_no_comp(0xffffffffU,table,168));
 assert(check());put_be32(table,5);put_be32(table+168,crc32_no_comp(0xffffffffU,table,168));
 bootstrap[0x20000+0x1000+12]^=1;assert(check());bootstrap[0x20000+0x1000+12]^=1;
 bootstrap[7*0x20000+5]^=1;assert(check());bootstrap[7*0x20000+5]^=1;
 /* Forge internally valid CRCs while modifying the pinned firmware byte. */
 size_t phyoff;assert(!graphite_fip_phy_offset(regular,regular_size,0x24000,&phyoff));
 int i=2+phyoff/0x1f000;size_t at=i*0x20000+0x1000+phyoff%0x1f000;
 bootstrap[at]^=1;reseal_payload(i);assert(check()==-EKEYREJECTED);
 bootstrap[at]^=1;reseal_payload(i);assert(!check());
 puts("PASS actual attach-vs-raw strict bootstrap PHY, corrupted and re-CRC payload rejected");
 return 0;
}
'''
pathlib.Path(sys.argv[2]).write_text(mock+source+test)
PY
cc -Wall -Wextra -Werror "$tmp/test.c" -o "$tmp/test" -lcrypto -lz
"$tmp/test" "$1" "$2"

/* SPDX-License-Identifier: GPL-2.0+ */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>
#include <openssl/sha.h>
#include "../../arch/arm/mach-airoha/graphite-durable.c"
static struct mtd_info whole={"nand",268435456,0,131072,2048,128,NULL};
static struct mtd_info part={"ubi",268304384,131072,131072,2048,128,&whole};
static struct ubi_volume vols[]={
 {"bosa",UBI_DYNAMIC_VOLUME,2,3,MD_LEB,MD_BOARD_CAP},
 {"ri",UBI_DYNAMIC_VOLUME,3,3,MD_LEB,MD_BOARD_CAP},
 {"fit",UBI_DYNAMIC_VOLUME,4,2,MD_LEB,MD_LEB*2},
 {"fip",UBI_STATIC_VOLUME,0,9,MD_LEB,4096},
 {"provisioning",UBI_DYNAMIC_VOLUME,127,2,MD_LEB,GRAPHITE_DURABLE_CAP}
};
static struct ubi_device device={0,MD_LEB,128,&part,{0}};
struct ubi_device *ubi_devices[]={&device};
static unsigned char b[MD_BOARD_CAP],ri[MD_BOARD_CAP],fit[MD_LEB*2],fip[4096],pending[GRAPHITE_DURABLE_CAP];
static unsigned char *data[]={b,ri,fit,fip,pending};
static int writes,interrupt,corrupt;
static int index_by_name(const char*n)
{
 for(int i=0;i<5;i++)if(!strcmp(n,vols[i].name))return i;
 return -1;
}
int ubi_volume_read_quiet(char*n,char*dst,long long off,size_t len)
{
 int i=index_by_name(n);assert(i>=0&&device.volumes[vols[i].vol_id]);
 assert(off>=0&&off+len<=vols[i].used_bytes);
 if(vols[i].upd_marker)return -EIO;
 memcpy(dst,data[i]+off,len);return 0;
}
int ubi_volume_write(char*n,void*src,long long off,size_t len)
{
 assert(!strcmp(n,PNAME)&&!off&&len<=RECORD_MAX);
 writes++;
 memset(pending,255,sizeof(pending));memcpy(pending,src,len);
 if(interrupt){vols[4].upd_marker=1;return -EIO;}
 if(corrupt)pending[len-2]^=1;
 return 0;
}
static void reset(void)
{
 memset(device.volumes,0,sizeof(device.volumes));
 for(int i=0;i<5;i++){device.volumes[vols[i].vol_id]=&vols[i];vols[i].upd_marker=vols[i].corrupted=0;}
 memset(b,255,sizeof(b));memset(b,3,MD_BOARD_BYTES);
 memset(ri,255,sizeof(ri));memset(ri,4,MD_BOARD_BYTES);
 memset(fit,255,sizeof(fit));memset(fit,5,MD_LEB+4096);
 memset(fip,6,sizeof(fip));memset(pending,255,sizeof(pending));
 writes=interrupt=corrupt=0;device.ro_mode=0;
}
static struct graphite_durable request(void)
{
 struct graphite_durable r={0};
 char bh[65],bf[65],rh[65],rf[65],token[65],tx[33];
 memset(r.layout,'a',64);memset(r.session,'b',32);
 memset(token,'c',64);token[64]=0;memset(tx,'d',32);tx[32]=0;
 hash(b,MD_BOARD_BYTES,bh);hash(b,sizeof(b),bf);
 hash(ri,MD_BOARD_BYTES,rh);hash(ri,sizeof(ri),rf);
 snprintf(r.capsule,sizeof(r.capsule),"%s:%s:%s:%s:%s:%s",token,tx,bh,bf,rh,rf);
 r.fit_bytes=MD_LEB+4096;r.fip_bytes=sizeof(fip);
 hash(fit,r.fit_bytes,r.fit_sha);hash(fip,r.fip_bytes,r.fip_sha);
 return r;
}
int main(void)
{
 struct graphite_durable r;struct graphite_durable_ack ack, reboot;char marker[65],expected[65];
 reset();r=request();
 assert(!strcmp(graphite_durable_state(),"empty")&&!graphite_durable_rebuild_guard());
 assert(graphite_durable_digest(marker)&&!writes);
 assert(!graphite_durable_store_checked(&r,&ack)&&writes==1);
 assert(graphite_handoff_hex(ack.digest,64)&&!strcmp(ack.session,r.session)&&!strcmp(ack.layout,r.layout));
 assert(!graphite_durable_receipt(&reboot)&&!memcmp(&ack,&reboot,sizeof(ack))&&writes==1);
 assert(!strcmp(graphite_durable_state(),"blocked")&&graphite_durable_rebuild_guard());
 assert(!graphite_durable_digest(marker));strcpy(expected,marker);assert(!strcmp(ack.digest,marker));
 assert(!graphite_durable_digest(marker)&&!strcmp(expected,marker)&&writes==1); // reboot
 assert(graphite_durable_store(&r)&&writes==1); // no duplicate update
 fit[0]^=1;assert(graphite_durable_digest(marker));fit[0]^=1;
 fip[0]^=1;assert(graphite_durable_digest(marker));fip[0]^=1;
 b[MD_BOARD_BYTES]^=1;assert(graphite_durable_digest(marker));b[MD_BOARD_BYTES]^=1;
 pending[GRAPHITE_DURABLE_CAP-1]=0;assert(graphite_durable_digest(marker));
 reset();r=request();r.fit_sha[0]='f';assert(graphite_durable_store(&r)&&!writes);
 reset();r=request();r.capsule[64]='f';assert(graphite_durable_store(&r)&&!writes);
 reset();r=request();fit[sizeof(fit)-1]=0;assert(graphite_durable_store(&r)&&!writes);
 reset();r=request();device.volumes[127]=NULL;
 assert(!strcmp(graphite_durable_state(),"absent")&&!graphite_durable_rebuild_guard());
 assert(graphite_durable_store(&r)&&!writes);
 reset();r=request();pending[0]=42;
 assert(graphite_durable_store(&r)&&!writes&&pending[0]==42&&graphite_durable_rebuild_guard());
 reset();r=request();interrupt=1;
 memset(&ack,42,sizeof(ack));
 assert(graphite_durable_store_checked(&r,&ack)&&writes==1&&graphite_durable_digest(marker)&&graphite_durable_rebuild_guard());
 assert(!ack.digest[0]&&!ack.session[0]&&!ack.layout[0]);
 assert(graphite_durable_receipt(&reboot)&&!reboot.digest[0]&&!reboot.session[0]&&!reboot.layout[0]);
 assert(graphite_durable_store(&r)&&writes==1);
 reset();r=request();corrupt=1;
 assert(graphite_durable_store(&r)&&writes==1&&graphite_durable_digest(marker));
 reset();r=request();vols[4].reserved_pebs=3;
 assert(graphite_durable_store(&r)&&!writes&&graphite_durable_rebuild_guard());vols[4].reserved_pebs=2;
 reset();r=request();device.ro_mode=1;
 assert(graphite_durable_store(&r)&&!writes&&graphite_durable_rebuild_guard());
 reset();r=request();assert(!graphite_durable_store(&r));
 memset(pending,255,sizeof(pending)); // verified Linux receipt has cleared pending
 assert(graphite_durable_digest(marker)&&!graphite_durable_rebuild_guard());
 puts("PASS actual durable record parser, independent volume hashes/tail, repeat boot, unknown-data preservation, interrupted/corrupt writes, stale FIT/FIP, clear");
 return 0;
}

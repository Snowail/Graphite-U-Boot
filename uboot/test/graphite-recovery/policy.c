/* SPDX-License-Identifier: GPL-2.0+ */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include <errno.h>
#include <ctype.h>
#include <openssl/sha.h>
#define ARRAY_SIZE(a) (sizeof(a)/sizeof((a)[0]))
#define min_t(t,a,b) ((t)(a)<(t)(b)?(t)(a):(t)(b))
#define CONFIG_IS_ENABLED(x) 1
#define IS_ENABLED(x) 1
#define SHA256_SUM_LEN 32
#define simple_strtoull strtoull
typedef uint32_t u32;
typedef uint64_t u64;
typedef unsigned long ulong;
typedef SHA256_CTX sha256_context;
#define sha256_starts SHA256_Init
#define sha256_update SHA256_Update
#define sha256_finish(c,b) SHA256_Final(b,c)
static unsigned long get_timer(int a) { return 1; }
static unsigned long timer_get_us(void) { return 2; }
static unsigned long get_ticks(void) { return 3; }
static void schedule(void) {}
static size_t strlcpy(char *dst,const char *src,size_t n)
{
    size_t len=strlen(src);
    if(n){size_t l=len<n-1?len:n-1; memcpy(dst,src,l);dst[l]=0;}
    return len;
}
#include <net/httpd-json.h>
#include "../../include/net/graphite-recovery.h"
#include "../../include/net/graphite-handoff.h"
#define HTTPD_STORAGE_NAME_LEN 128
#define HTTPD_STORAGE_MTD 1
#define HTTPD_STORAGE_UBI 2
#define HTTP_STORAGE_MTD 1
#define HTTP_STORAGE_UBI 2
#define HTTP_STORAGE_OP_READ 1
#define HTTPD_BOARD_DATA_MAX 4
#define HTTPD_DOWNLOAD_SEGMENT 4194304
#define HTTPD_UBI_PART "ubi"
#define HTTPD_FIRMWARE_VOLUME "fit"
#define HTTPD_DATA_VOLUME "rootfs_data"
#define HTTPD_STAGING_VOLUME "fit.new"
#define UBI_DYNAMIC_VOLUME 3
#define UBI_STATIC_VOLUME 4
enum {HTTP_JOB_NONE,HTTP_JOB_STORAGE,HTTP_JOB_FIRMWARE,HTTP_JOB_ACTION};
struct http_storage_request {
 int kind,operation;char target[128],partition[128];size_t size;bool dynamic;
};
struct mtd_info {
 const char *name;u64 size,offset;unsigned writesize,erasesize,oobsize;struct mtd_info *parent;
};
static struct mtd_info mtds[4]={
 {"nand",0x10000000,0,2048,0x20000,64,NULL},
 {"bl2",0x20000,0,2048,0x20000,64,&mtds[0]},
 {"ubi",0xffe0000,0x20000,2048,0x20000,64,&mtds[0]},
 {"other",0x10000000,0,2048,0x20000,64,NULL}
};
static unsigned mtd_count=3;
#define mtd_for_each_device(m) for(m=mtds;m<mtds+mtd_count;m++)
#define mtd_is_partition(m) ((m)->parent)
#define mtd_uses_pages(m) true
#define get_mtd_device_nm(n) (!strcmp(n,"nand")?&mtds[0]:NULL)
#define IS_ERR(p) (!(p))
#define put_mtd_device(p) (void)(p)
static bool storage_name_valid(const char *s){return s&&*s;}
struct ubi_volume{
 const char *name;int vol_type,vol_id,reserved_pebs,usable_leb_size;
 long long used_bytes;bool corrupted,upd_marker,updating,changing_leb;
};
static struct ubi_volume vols[]={
 {"fip",4,0,9,126976,1048576,0,0,0,0},
 {"ubootenv",3,1,1,126976,126976,0,0,0,0},
 {"ubootenv2",3,2,1,126976,126976,0,0,0,0},
 {"fit",3,3,300,126976,300LL*126976,0,0,0,0},
 {"rootfs_data",3,4,20,126976,20LL*126976,0,0,0,0},
 {"bosa",3,5,3,126976,380928,0,0,0,0},
 {"ri",3,6,3,126976,380928,0,0,0,0},
 {"fit.new",3,7,3,126976,380928,0,0,0,0},
};
struct ubi_device{int vtbl_slots,ro_mode,avail_pebs,leb_size,bad_peb_count;struct mtd_info*mtd;struct ubi_volume*volumes[8];};
static struct ubi_device u={8,0,0,126976,0,&mtds[2],{&vols[0],&vols[1],&vols[2],&vols[3],&vols[4],&vols[5],&vols[6],NULL}};
static struct ubi_device *ubi_devices[]={&u};
static const char *board="nokia,xg-040g-md-ubi", *variant=NULL;
#define ofnode_root() 0
static const char *ofnode_read_string(int n,const char*k){
 if(!strcmp(k,"compatible"))return board;
 if(!strcmp(k,"ponwrt,variant"))return variant;
 return "Fixture MD";
}
static bool of_machine_is_compatible(const char*s){return !strcmp(s,"airoha,an7581");}
static bool bad_declaration;
static int board_data_config(unsigned i,struct http_storage_request*r){
 if(i>=2)return -ENOENT;
 memset(r,0,sizeof(*r));r->kind=HTTP_STORAGE_UBI;r->size=bad_declaration?1:0x40000;r->dynamic=true;
 strcpy(r->target,i?"ri":"bosa");return 0;
}
static struct http_storage_request storage_request;
static int job_kind, job_result;
static unsigned int task_id=10,upload_id=1,downloads;
static bool backup_ready,flash_all_upload_ready;
static struct {void *connection;}post_state;
static char storage_buf[2048],action_buf[32];
static unsigned first_install_stage;
static char first_install_capsule[GRAPHITE_HANDOFF_LEN+1];
static struct graphite_durable first_install_durable;
static struct graphite_durable_ack v1_handoff_ack, mock_ack;
static const char *v1_handoff_state="none";
static char v1_handoff_boot_layout[65], v1_handoff_boot_session[33];
static u32 v1_handoff_task;
static bool mock_ack_valid;
int graphite_durable_receipt(struct graphite_durable_ack *ack) {
 memset(ack,0,sizeof(*ack));
 if (!mock_ack_valid) return -EINVAL;
 *ack=mock_ack;return 0;
}
static const char *v1_provisioning_state="unavailable", *mock_provisioning="absent";
static unsigned opaque_clear;
void graphite_handoff_clear(void){opaque_clear++;}
const char *graphite_durable_state(void){return mock_provisioning;}
static size_t buffer_size;
static ulong buffer_addr;
static ulong loadaddr,filesize;
static int validate_result;
static bool upload_region_valid(ulong a,size_t n){return a==(ulong)buffer_addr&&n==buffer_size;}
#define map_sysmem(a,n) ((void*)(a))
#define unmap_sysmem(a) (void)(a)
static int validate_firmware_fit_mode(ulong a,size_t n,bool strict){assert(strict);return validate_result;}
static void env_set_hex(const char*k,ulong x){if(!strcmp(k,"loadaddr"))loadaddr=x;else filesize=x;}
static ulong env_get_ulong(const char*k,int base,int fallback){return !strcmp(k,"loadaddr")?loadaddr:filesize;}
static bool http_busy(void){return backup_ready;}
static const char *job_state_name(void){return "done";}
static const char *version_string="Fixture";
static const char *phase="done";
struct fs_file{int unused;};
static char reply_body[32768];
static int fs_json(struct fs_file*f,int code,const char*body,bool reply){strlcpy(reply_body,body,sizeof(reply_body));return code;}
static int open_download(struct fs_file*f,const char*n,bool v){assert(v);return 200;}
static char v1_session[33],v1_layout_id[65],v1_backup_layout[65];
static char v1_layout[32768],v1_reason[128],v1_preflight_hash[65];
static char v1_backup_hash[65],v1_upload_hash[65];
static char v1_whole_name[HTTPD_STORAGE_NAME_LEN];
static bool v1_layout_ok,v1_ubi_ok,v1_backup_active,v1_upgrade_job;
static u32 v1_backup_id,v1_preflight_id,v1_preflight_upload,v1_sequence;
static size_t v1_backup_total,v1_backup_done,v1_upload_size;
static unsigned int v1_free_pebs,v1_overlay_pebs,v1_leb_size;
static sha256_context v1_backup_sha, v1_upload_sha;
#include "../../net/lwip/httpd-graphite.inc"

static void common(const char *op,const char *suffix){
 snprintf(storage_buf,sizeof(storage_buf),
  "{\"operation\":\"%s\",\"session_id\":\"%s\",\"board\":\"%s\",\"layout_id\":\"%s\"%s}",
  op,v1_session,board,v1_layout_id,suffix?suffix:"");
}
static void startbackup(void){
 common("backup",NULL);assert(v1_parse(false)==0);assert(job_kind==HTTP_JOB_STORAGE);
 task_id++;assert(v1_backup_active&&v1_backup_id==task_id);
 assert(storage_request.size==mtds[0].size&&storage_request.operation==HTTP_STORAGE_OP_READ);
}
static void finishbackup(void){
 static unsigned char block[1024*1024];char expected[65];sha256_context h;
 sha256_starts(&h);
 for(size_t n=0;n<v1_backup_total;n+=sizeof(block)){
  memset(block,n/sizeof(block),sizeof(block));
  assert(v1_stream_chunk(n,(const char*)block,sizeof(block)));
  sha256_update(&h,block,sizeof(block));v1_stream_close(true,n+sizeof(block));
 }
 v1_hash_finish(&h,expected);
 assert(v1_backup_id==task_id&&!v1_backup_active&&!strcmp(expected,v1_backup_hash));
}
static void gate(const char *first,const char*extra){
 char s[1024];snprintf(s,sizeof(s),",\"backup_id\":%u,\"backup_sha256\":\"%s\",\"backup_saved\":1,\"acknowledge\":\"%s\"%s",
 v1_backup_id,v1_backup_hash,first?"erase-ubi-including-fip":"erase-rootfs-data",extra?extra:"");
 common(first?"first-install-rebuild":"system-upgrade",s);
}
static void upgrade(bool execute,const char*extra){
 char s[400];int n=snprintf(s,sizeof(s),",\"upload_id\":%u,\"upload_sha256\":\"%s\",\"target_variant\":\"standard\"",upload_id,v1_upload_hash);
 if(execute)n+=snprintf(s+n,sizeof(s)-n,",\"preflight_id\":%u",v1_preflight_id);
 if(extra)strcat(s,extra);
 gate(NULL,s);
}
int main(void){
 char original[65];static char image[2097152];
 struct fs_file f;
 v1_reset();v1_refresh_layout();
 assert(v1_layout_ok&&v1_ubi_ok&&!strcmp(v1_reason,"existing-ubi"));
 assert(strstr(v1_layout,"\"variant_known\":false")&&strstr(v1_layout,"380928"));
 assert(v1_response(&f,"device")==200&&strstr(reply_body,"\"individual_identity_verified\":false"));
 assert(v1_response(&f,"status")==200&&!strstr(reply_body,"output"));
 assert(v1_response(&f,"capabilities")==200&&strstr(reply_body,"\"board_backup\":\"catalog-v1\""));
 strcpy(original,v1_layout_id);
 assert(graphite_board_find(board)&&!graphite_board_find("airoha,an7581"));
 assert(graphite_partition(graphite_board_find(board),0x10000000,0x20000,0xffe0000));
 assert(!graphite_partition(graphite_board_find(board),0x10000000,0x20000,0xe6e0000));
 assert(graphite_standard_profile(board,"OpenWrt nokia_xg-040g-md-ubi"));
 assert(!graphite_standard_profile(board,"OpenWrt nokia_xg-040g-md-ubi-usb-sfp"));
 assert(!graphite_standard_profile(board,"OpenWrt nokia_xg-040g-tf-ubi"));
 assert(graphite_geometry(0x10000000,2048,0x20000,0,0x20000,0x20000,0xffe0000));
 assert(!graphite_geometry(0x10000000,2048,0x20000,0,0x20000,0x40000,0xffe0000));
 assert(!graphite_space(21ULL*126976,126976,0,20));
 assert(graphite_space(20ULL*126976,126976,0,20));
 board="airoha,an7581";v1_refresh_layout();assert(!v1_layout_ok);
 common("backup",NULL);assert(v1_parse(false)!=0);
 board="nokia,xg-040g-md-ubi";variant="usb-sfp";v1_refresh_layout();assert(!v1_layout_ok);
 variant=NULL;bad_declaration=true;v1_refresh_layout();assert(!v1_layout_ok);
 bad_declaration=false;mtd_count=4;v1_refresh_layout();assert(!v1_layout_ok);
 mtd_count=3;mtds[2].offset=0x40000;v1_refresh_layout();assert(!v1_layout_ok);
 mtds[2].offset=0x20000;ubi_devices[0]=NULL;v1_refresh_layout();assert(v1_layout_ok&&!v1_ubi_ok);
 assert(v1_response(&f,"capabilities")==200&&!strstr(reply_body,"\"board_backup\""));
 common("backup",",\"raw_path\":\"/dev/mtd0\"");assert(v1_parse(false)!=0);
 common("backup",",\"operation\":\"backup\"");assert(v1_parse(false)!=0);
 common("backup",NULL);storage_buf[12]=' ';assert(v1_parse(false)!=0);
 ubi_devices[0]=&u;v1_refresh_layout();assert(!strcmp(original,v1_layout_id));
 startbackup();assert(!v1_stream_chunk(1,"x",1));assert(!v1_backup_id);
 startbackup();assert(v1_stream_chunk(0,"x",1));v1_stream_close(false,1);assert(!v1_backup_id);
 startbackup();finishbackup();assert(v1_response(&f,"status")==200&&strstr(reply_body,v1_backup_hash));
 gate("first",",\"original_board_data_saved\":0");assert(v1_parse(true)!=0);
 gate("first",",\"original_board_data_saved\":1");assert(v1_parse(true)==0&&!v1_preflight_id);
 gate("first",",\"original_board_data_saved\":1");assert(v1_parse(false)!=0);
 buffer_addr=(ulong)image;buffer_size=sizeof(image);v1_upload_size=buffer_size;v1_hash(image,buffer_size,v1_upload_hash);
 gate(NULL,",\"upload_id\":1");assert(v1_parse(true)!=0);
 upgrade(false,",\"bogus\":1");assert(v1_parse(true)!=0);
 validate_result=1;upgrade(false,NULL);assert(v1_parse(true)!=0);validate_result=0;
 upgrade(false,NULL);assert(v1_parse(true)==0&&v1_preflight_id);
 upgrade(true,",\"preflight_id\":0");assert(v1_parse(false)!=0&&!v1_preflight_id);
 upgrade(false,NULL);assert(v1_parse(true)==0&&v1_preflight_id);
 upgrade(true,NULL);assert(v1_parse(false)==0&&v1_upgrade_job&&job_kind==HTTP_JOB_FIRMWARE&&!v1_preflight_id);
 assert(v1_verify_queued_upgrade()==0);
 image[1]=1;assert(v1_verify_queued_upgrade()!=0);image[1]=0;
 u.volumes[7]=&vols[7];assert(v1_verify_queued_upgrade()!=0&&!v1_backup_id&&!v1_ubi_ok);
 u.volumes[7]=NULL;v1_upgrade_job=false;v1_refresh_layout();
 vols[5].upd_marker=true;v1_refresh_layout();assert(!v1_ubi_ok);
 vols[5].upd_marker=false;vols[6].vol_type=UBI_STATIC_VOLUME;v1_refresh_layout();assert(!v1_ubi_ok);
 vols[6].vol_type=UBI_DYNAMIC_VOLUME;u.ro_mode=1;v1_refresh_layout();assert(!v1_ubi_ok);
 u.ro_mode=0;v1_refresh_layout();assert(v1_ubi_ok);
 startbackup();finishbackup();v1_invalidate();assert(!v1_backup_id);
 /* A signed-controller v2 nomination accepts only complete stage5 with
  * empty exact provisioning, bounded size/digests and same current session. */
 char token[GRAPHITE_HANDOFF_LEN+1], hex[65], suffix[1000];
 memset(token,'a',GRAPHITE_HANDOFF_LEN);token[GRAPHITE_HANDOFF_LEN]=0;
 token[64]=token[97]=token[162]=token[227]=token[292]=':';
 memset(hex,'b',64);hex[64]=0;
 snprintf(suffix,sizeof(suffix),",\"handoff\":\"%s\",\"fit_bytes\":37343533,\"fit_sha256\":\"%s\",\"fip_bytes\":372736,\"fip_sha256\":\"%s\"",token,hex,hex);
 u.volumes[4]=NULL;
 mock_provisioning="empty";first_install_stage=4;
 v1_refresh_layout();common("first-install-handoff-persist-boot",suffix);assert(v1_parse(false)!=0);
 first_install_stage=5;common("first-install-handoff-persist-boot",suffix);assert(v1_parse(true)!=0);
 common("first-install-handoff-persist-boot",suffix);assert(v1_parse(false)==0&&job_kind==HTTP_JOB_ACTION&&!strcmp(action_buf,"handoff-persist"));
 assert(first_install_durable.fit_bytes==37343533&&first_install_durable.fip_bytes==372736&&!strcmp(first_install_durable.capsule,token));
 mock_provisioning="blocked";v1_refresh_layout();assert(!v1_upgrade_eligible());
 assert(strstr(v1_layout,"\"provisioning_state\":\"blocked\"")&&strstr(v1_layout,"\"system_upgrade_ready\":false"));
 common("first-install-handoff-persist-boot",suffix);assert(v1_parse(false)!=0);
 mock_provisioning="absent";v1_refresh_layout();common("first-install-handoff-persist-boot",suffix);assert(v1_parse(false)!=0);
 assert(v1_response(&f,"capabilities")==200&&strstr(reply_body,"durable-v2")&&strstr(reply_body,"volatile-v1")&&strstr(reply_body,"explicit-v1"));

 /* New explicit two-phase nomination: first reply is queue-only, and the
  * verified acknowledgment retains the original session/layout and task. */
 mock_provisioning="empty";first_install_stage=5;v1_refresh_layout();
 common("first-install-handoff-persist",suffix);assert(v1_parse(true)!=0);
 common("first-install-handoff-persist",suffix);assert(v1_parse(false)==0&&
   !strcmp(action_buf,"handoff-persist-only")&&!strcmp(v1_handoff_state,"queued"));
 assert(v1_handoff_task==task_id+1&&!v1_handoff_ack.digest[0]);
 assert(!strcmp(v1_handoff_ack.session,v1_session)&&!strcmp(v1_handoff_ack.layout,v1_layout_id));
 task_id++;
 assert(v1_response(&f,"reply")==200&&strstr(reply_body,"\"handoff_commit\":{\"state\":\"queued\""));
 assert(strstr(reply_body,"\"record_sha256\":\"\""));
 common("first-install-handoff-persist",suffix);assert(v1_parse(false)!=0);

 strcpy(mock_ack.digest,hex);strcpy(mock_ack.session,v1_handoff_ack.session);
 strcpy(mock_ack.layout,v1_handoff_ack.layout);
 mock_provisioning="blocked";v1_refresh_layout();
 v1_handoff_ack=mock_ack;v1_handoff_state="persisted";
 assert(v1_response(&f,"status")==200&&strstr(reply_body,"\"handoff_commit\":{\"state\":\"persisted\""));
 assert(strstr(reply_body,hex)&&strstr(reply_body,mock_ack.layout));
 snprintf(suffix,sizeof(suffix),",\"record_sha256\":\"%s\"",hex);
 common("first-install-handoff-boot-persisted",suffix);assert(v1_parse(true)!=0);
 common("first-install-handoff-boot-persisted",suffix);assert(v1_parse(false)==0&&!strcmp(action_buf,"handoff-boot-persisted"));
 assert(!strcmp(v1_handoff_boot_session,v1_session)&&!strcmp(v1_handoff_boot_layout,v1_layout_id));
 common("first-install-handoff-boot-persisted",",\"record_sha256\":\"bad\"");assert(v1_parse(false)!=0);
 v1_reset();v1_refresh_layout();assert(!strcmp(v1_handoff_state,"none")&&!v1_handoff_ack.digest[0]);
 mock_ack_valid=false;v1_handoff_recover();
 assert(!strcmp(v1_handoff_state,"unverified")&&!v1_handoff_ack.digest[0]);
 common("first-install-handoff-boot-persisted",suffix);assert(v1_parse(false)!=0);
 v1_reset();v1_refresh_layout();mock_ack_valid=true;v1_handoff_recover();
 assert(!strcmp(v1_handoff_state,"persisted")&&v1_handoff_task==0&&
  !strcmp(v1_handoff_ack.session,mock_ack.session)&&!strcmp(v1_handoff_ack.digest,hex));
 assert(strcmp(v1_handoff_ack.session,v1_session));
 common("first-install-handoff-boot-persisted",suffix);assert(v1_parse(false)==0);
 puts("PASS: explicit two-phase queue/verified ack, wrong digest and reboot-only read evidence");
 puts("PASS: actual v1 policy/schema, physical stream SHA receipt, board/layout/variant, first-install review, one-shot upgrade, staging/drift/tamper and failure gates");
 return 0;
}

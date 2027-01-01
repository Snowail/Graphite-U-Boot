// SPDX-License-Identifier: GPL-2.0+
/* Standard Nokia MD only. The controller's bearer proves continuity to the
 * controller; the on-flash SHA is an integrity checksum, not a secret/MAC.
 * No persistent key, credential, identity, or arbitrary fs data is stored. */
#include <linux/errno.h>
#include <linux/kernel.h>
#include <malloc.h>
#include <memalign.h>
#include <net/graphite-handoff.h>
#include <u-boot/schedule.h>
#include <u-boot/sha256.h>
#include <ubi_uboot.h>

#define MD_LEB 126976U
#define MD_BOARD_BYTES 262144U
#define MD_BOARD_CAP (3U * MD_LEB)
#define RECORD_MAX 1024U
#define MAGIC "GRAPHITE-MD-HANDOFF-V2\n"
#define PNAME "provisioning"
#define P_ID 127

static void hash_end(sha256_context *ctx, char out[65])
{
	unsigned char digest[SHA256_SUM_LEN];
	unsigned int i;
	sha256_finish(ctx, digest);
	for (i = 0; i < sizeof(digest); i++)
		snprintf(out + i * 2, 3, "%02x", digest[i]);
}

static void hash(const void *data, size_t len, char out[65])
{
	sha256_context ctx;
	sha256_starts(&ctx);
	sha256_update(&ctx, data, len);
	hash_end(&ctx, out);
}

static bool erased(const unsigned char *data, size_t len)
{
	while (len--)
		if (*data++ != 0xff)
			return false;
	return true;
}

static struct ubi_device *md_ubi(void)
{
	struct ubi_device *u = ubi_devices[0];
	struct mtd_info *m;
	if (!u || u->ro_mode || u->leb_size != MD_LEB ||
	    !(m = u->mtd) || !mtd_is_partition(m) ||
	    strcmp(m->name, "ubi") || m->offset != 131072 ||
	    m->size != 268304384 || m->erasesize != 131072 ||
	    m->writesize != 2048 || m->oobsize != 128 ||
	    !m->parent || m->parent->size != 268435456)
		return NULL;
	return u;
}

static struct ubi_volume *named(struct ubi_device *u, const char *name)
{
	struct ubi_volume *v, *found = NULL;
	int i;
	if (!u)
		return NULL;
	for (i = 0; i < u->vtbl_slots; i++) {
		v = u->volumes[i];
		if (!v || strcmp(v->name, name))
			continue;
		if (found)
			return NULL;
		found = v;
	}
	return found;
}

static bool healthy(struct ubi_volume *v, bool dyn, unsigned int n)
{
	return v && v->vol_type == (dyn ? UBI_DYNAMIC_VOLUME : UBI_STATIC_VOLUME) &&
	       v->reserved_pebs == n && v->usable_leb_size == MD_LEB &&
	       !v->corrupted && !v->upd_marker && !v->updating && !v->changing_leb;
}

static struct ubi_volume *provision(void)
{
	struct ubi_volume *v = named(md_ubi(), PNAME);
	if (!healthy(v, true, 2) || v->vol_id != P_ID ||
	    v->used_bytes != GRAPHITE_DURABLE_CAP)
		return NULL;
	return v;
}

static bool request_ok(const struct graphite_durable *r)
{
	return graphite_handoff_hex(r->layout, 64) && graphite_handoff_hex(r->session, 32) &&
	       graphite_handoff_valid(r->capsule) &&
	       graphite_handoff_hex(r->fit_sha, 64) && graphite_handoff_hex(r->fip_sha, 64) &&
	       r->fit_bytes && r->fit_bytes <= GRAPHITE_DURABLE_FIT_MAX &&
	       r->fip_bytes && r->fip_bytes <= GRAPHITE_DURABLE_FIP_MAX;
}

/* Exact canonical record bytes, with no terminating NUL on flash. */
static int encode(const struct graphite_durable *r, char *buf)
{
	char digest[65];
	int len, n;
	if (!request_ok(r))
		return -EINVAL;
	len = snprintf(buf, RECORD_MAX, MAGIC
		       "layout=%s\nsession=%s\ntoken=%.64s\ntransaction=%.32s\n"
		       "bosa=%.64s\nbosa_full=%.64s\nri=%.64s\nri_full=%.64s\n"
		       "fit_bytes=%u\nfit=%s\nfip_bytes=%u\nfip=%s\n",
		       r->layout, r->session, r->capsule, r->capsule + 65,
		       r->capsule + 98, r->capsule + 163, r->capsule + 228,
		       r->capsule + 293, r->fit_bytes, r->fit_sha,
		       r->fip_bytes, r->fip_sha);
	if (len <= 0 || len >= RECORD_MAX - 73)
		return -EINVAL;
	hash(buf, len, digest);
	n = snprintf(buf + len, RECORD_MAX - len, "sha256=%s\n", digest);
	return n == 72 ? len + n : -EINVAL;
}

/* Received record is parsed as exact ordered ASCII fields and then
 * canonicalized. Trailing bytes must all be erased, not just a prefix. */
static bool field(const char **p, const char *key, char *out, size_t n)
{
	size_t k = strlen(key);
	if (strncmp(*p, key, k) || (*p)[k+n] != '\n')
		return false;
	memcpy(out, *p + k, n);
	out[n] = 0;
	if (!graphite_handoff_hex(out, n))
		return false;
	*p += k + n + 1;
	return true;
}

static bool number(const char **p, const char *key, unsigned int *value)
{
	size_t k = strlen(key);
	const char *s = *p + k;
	unsigned int n = 0, i = 0;
	if (strncmp(*p, key, k) || *s < '1' || *s > '9')
		return false;
	while (*s >= '0' && *s <= '9') {
		if (++i > 9)
			return false;
		n = n * 10 + *s++ - '0';
	}
	if (*s != '\n')
		return false;
	*value = n;
	*p = s + 1;
	return true;
}

static int decode(const unsigned char *raw, struct graphite_durable *r,
		  char digest[65])
{
	/* Bound parser to record area with an extra guard for fixed fields. */
	char text[RECORD_MAX + 128] = {0};
	char canonical[RECORD_MAX], token[65], tx[33], b[65], bf[65], ri[65], rf[65];
	const char *p = text + strlen(MAGIC);
	int n;
	memcpy(text, raw, RECORD_MAX);
	if (strncmp(text, MAGIC, strlen(MAGIC)) ||
	    !field(&p, "layout=", r->layout, 64) ||
	    !field(&p, "session=", r->session, 32) ||
	    !field(&p, "token=", token, 64) ||
	    !field(&p, "transaction=", tx, 32) ||
	    !field(&p, "bosa=", b, 64) ||
	    !field(&p, "bosa_full=", bf, 64) ||
	    !field(&p, "ri=", ri, 64) ||
	    !field(&p, "ri_full=", rf, 64) ||
	    !number(&p, "fit_bytes=", &r->fit_bytes) ||
	    !field(&p, "fit=", r->fit_sha, 64) ||
	    !number(&p, "fip_bytes=", &r->fip_bytes) ||
	    !field(&p, "fip=", r->fip_sha, 64) ||
	    !field(&p, "sha256=", digest, 64))
		return -EINVAL;
	snprintf(r->capsule, sizeof(r->capsule), "%s:%s:%s:%s:%s:%s",
		 token, tx, b, bf, ri, rf);
	n = encode(r, canonical);
	if (n <= 0 || n != p - text || memcmp(canonical, raw, n) ||
	    !erased(raw + n, GRAPHITE_DURABLE_CAP - n))
		return -EINVAL;
	return 0;
}

static bool same_digest(const char actual[65], const char *wanted)
{
	return !memcmp(actual, wanted, 64);
}

/* Stream fixed-volume readbacks without changing RAM upload metadata. */
static int verify_volume(struct ubi_device *u, char *name, bool dyn,
			 unsigned int pebs, size_t logical, size_t full,
			 const char *sha, const char *sha_full)
{
	struct ubi_volume *v = named(u, name);
	sha256_context a, b;
	char ah[65], bh[65];
	unsigned char *buf;
	size_t off = 0, chunk, prefix;
	int ret = -EINVAL;

	if (!healthy(v, dyn, pebs) || !logical || logical > full ||
	    v->used_bytes != full)
		return ret;
	buf = malloc_cache_aligned(65536);
	if (!buf)
		return -ENOMEM;
	sha256_starts(&a);
	sha256_starts(&b);
	while (off < full) {
		chunk = min_t(size_t, 65536, full - off);
		if (ubi_volume_read_quiet(name, (char *)buf, off, chunk))
			goto out;
		prefix = off < logical ? min_t(size_t, chunk, logical - off) : 0;
		sha256_update(&a, buf, prefix);
		sha256_update(&b, buf, chunk);
		if (!erased(buf + prefix, chunk - prefix))
			goto out;
		off += chunk;
		schedule();
	}
	hash_end(&a, ah);
	hash_end(&b, bh);
	if (same_digest(ah, sha) && (!sha_full || same_digest(bh, sha_full)))
		ret = 0;
out:
	memset(buf, 0, 65536);
	free(buf);
	return ret;
}

static int verify_payload(const struct graphite_durable *r)
{
	struct ubi_device *u = md_ubi();
	unsigned int fp = DIV_ROUND_UP(r->fit_bytes, MD_LEB);
	if (!u || !request_ok(r) ||
	    verify_volume(u, "bosa", true, 3, MD_BOARD_BYTES, MD_BOARD_CAP,
			  r->capsule + 98, r->capsule + 163) ||
	    verify_volume(u, "ri", true, 3, MD_BOARD_BYTES, MD_BOARD_CAP,
			  r->capsule + 228, r->capsule + 293) ||
	    verify_volume(u, "fit", true, fp, r->fit_bytes,
			  fp * MD_LEB, r->fit_sha, NULL) ||
	    verify_volume(u, "fip", false, 9, r->fip_bytes,
			  r->fip_bytes, r->fip_sha, NULL))
		return -EINVAL;
	return 0;
}

static unsigned char *read_provision(void)
{
	unsigned char *data;
	if (!provision())
		return NULL;
	data = malloc_cache_aligned(GRAPHITE_DURABLE_CAP);
	if (data && ubi_volume_read_quiet(PNAME, (char *)data, 0,
					 GRAPHITE_DURABLE_CAP)) {
		free(data);
		data = NULL;
	}
	return data;
}

const char *graphite_durable_state(void)
{
	struct ubi_device *u = ubi_devices[0];
	unsigned char *data;
	bool found = false;
	int i;
	/* Absence is distinct from corrupt/unrecognized content. */
	if (!u)
		return "unavailable";
	for (i = 0; i < u->vtbl_slots; i++)
		if (u->volumes[i] && !strcmp(u->volumes[i]->name, PNAME))
			found = true;
	if (!found)
		return "absent";
	data = read_provision();
	if (!data)
		return "blocked";
	if (!erased(data, GRAPHITE_DURABLE_CAP)) {
		free(data);
		return "blocked";
	}
	free(data);
	return "empty";
}

int graphite_durable_rebuild_guard(void)
{
	const char *s = graphite_durable_state();
	return !strcmp(s, "blocked") ? -EPERM : 0;
}

int graphite_durable_store_checked(const struct graphite_durable *request,
                                   struct graphite_durable_ack *ack)
{
	char record[RECORD_MAX];
	unsigned char *data;
	int n, ret = -EPERM;

	if (ack)
		memset(ack, 0, sizeof(*ack));
	n = encode(request, record);
	if (n <= 0 || !provision())
		return ret;
	data = read_provision();
	if (!data || !erased(data, GRAPHITE_DURABLE_CAP))
		goto out;
	/* No write until independent complete reads match controller hashes. */
	if (verify_payload(request))
		goto out;
	if (ubi_volume_write(PNAME, record, 0, n))
		goto out;
	if (!provision() ||
	    ubi_volume_read_quiet(PNAME, (char *)data, 0, GRAPHITE_DURABLE_CAP) ||
	    memcmp(data, record, n) ||
	    !erased(data + n, GRAPHITE_DURABLE_CAP - n))
		goto out;
	/* No acknowledgment until complete readback and erased tail match.
	 * The final canonical field is exactly 64 hex bytes plus LF. */
	if (ack) {
		memcpy(ack->digest, record + n - 65, 64);
		memcpy(ack->session, request->session, sizeof(ack->session));
		memcpy(ack->layout, request->layout, sizeof(ack->layout));
	}
	ret = 0;
out:
	memset(record, 0, sizeof(record));
	if (data) {
		memset(data, 0, GRAPHITE_DURABLE_CAP);
		free(data);
	}
	return ret;
}

int graphite_durable_store(const struct graphite_durable *request)
{
	return graphite_durable_store_checked(request, NULL);
}

/* Also works after power loss in a different recovery session. Read-only:
 * recheck canonical record, erased tail and complete FIT/FIP/board data. */
int graphite_durable_receipt(struct graphite_durable_ack *ack)
{
	struct graphite_durable r;
	unsigned char *data = read_provision();
	int ret = -EINVAL;

	memset(ack, 0, sizeof(*ack));
	memset(&r, 0, sizeof(r));
	if (data && !decode(data, &r, ack->digest) && !verify_payload(&r)) {
		memcpy(ack->session, r.session, sizeof(ack->session));
		memcpy(ack->layout, r.layout, sizeof(ack->layout));
		ret = 0;
	}
	memset(&r, 0, sizeof(r));
	if (data) {
		memset(data, 0, GRAPHITE_DURABLE_CAP);
		free(data);
	}
	if (ret)
		memset(ack, 0, sizeof(*ack));
	return ret;
}

int graphite_durable_digest(char digest[65])
{
	struct graphite_durable_ack ack;
	int ret = graphite_durable_receipt(&ack);
	memcpy(digest, ack.digest, sizeof(ack.digest));
	memset(&ack, 0, sizeof(ack));
	return ret;
}

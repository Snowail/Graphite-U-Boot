/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * Graphite v1 recovery API, included by httpd.c to share its single-job
 * transport. GETs only serve a cached description; they never attach UBI.
 */

static void v1_hash_finish(sha256_context *ctx, char out[65])
{
	unsigned char digest[SHA256_SUM_LEN];
	unsigned int i;

	sha256_finish(ctx, digest);
	for (i = 0; i < sizeof(digest); i++)
		snprintf(out + i * 2, 3, "%02x", digest[i]);
}

static void v1_hash(const void *p, size_t n, char out[65])
{
	sha256_context ctx;

	sha256_starts(&ctx);
	while (n) {
		size_t chunk = min_t(size_t, n, 65536);

		sha256_update(&ctx, p, chunk);
		p = (const char *)p + chunk;
		n -= chunk;
		schedule();
	}
	v1_hash_finish(&ctx, out);
}

static void v1_invalidate_preflight(void)
{
	v1_preflight_id = 0;
	v1_preflight_upload = 0;
	v1_preflight_hash[0] = 0;
}

static void v1_invalidate(void)
{
	v1_backup_active = false;
	v1_backup_hash[0] = 0;
	v1_backup_id = 0;
	v1_backup_total = v1_backup_done = 0;
	v1_backup_layout[0] = 0;
	v1_invalidate_preflight();
}

static bool v1_stream_chunk(size_t offset, const char *data, size_t len)
{
	if (!v1_backup_active || !graphite_range(v1_backup_total, v1_backup_done,
					       offset, len, HTTPD_DOWNLOAD_SEGMENT)) {
		v1_invalidate();
		return false;
	}
	sha256_update(&v1_backup_sha, (const unsigned char *)data, len);
	v1_backup_done += len;
	return true;
}

static void v1_stream_close(bool complete, size_t end)
{
	if (!complete || v1_backup_done != end) {
		v1_invalidate();
	} else if (v1_backup_active && v1_backup_done == v1_backup_total) {
		v1_hash_finish(&v1_backup_sha, v1_backup_hash);
		v1_backup_active = false;
	}
}

static void v1_reset(void)
{
	/* Not an authentication token. The receipt is valid only in this
	 * in-memory HTTP session; its validity never survives a reboot. */
	v1_sequence++;
	snprintf(v1_session, sizeof(v1_session), "%08x%08x%08x%08x",
		 (u32)get_timer(0), (u32)timer_get_us(), (u32)get_ticks(),
		 v1_sequence);
	v1_invalidate();
	v1_upgrade_job = false;
	first_install_stage = 0;
	memset(first_install_capsule, 0, sizeof(first_install_capsule));
	memset(&first_install_durable, 0, sizeof(first_install_durable));
	memset(&v1_handoff_ack, 0, sizeof(v1_handoff_ack));
	memset(v1_handoff_boot_layout, 0, sizeof(v1_handoff_boot_layout));
	memset(v1_handoff_boot_session, 0, sizeof(v1_handoff_boot_session));
	v1_handoff_task = 0;
	v1_handoff_state = "none";
	if (IS_ENABLED(CONFIG_AIROHA_PONWRT_OC_PROFILE))
		graphite_handoff_clear();
	v1_upload_hash[0] = 0;
	v1_upload_size = 0;
}

static u32 v1_next_id(void)
{
	if (!++v1_sequence)
		v1_sequence++;
	return v1_sequence;
}

static struct ubi_volume *v1_volume(struct ubi_device *ubi, const char *name)
{
	int i;

	if (!ubi)
		return NULL;
	for (i = 0; i < ubi->vtbl_slots; i++)
		if (ubi->volumes[i] && !strcmp(ubi->volumes[i]->name, name))
			return ubi->volumes[i];
	return NULL;
}

static bool v1_volume_ok(struct ubi_volume *vol, bool dynamic,
			 unsigned long long min_capacity, bool require_data)
{
	unsigned long long capacity;

	if (!vol || vol->reserved_pebs <= 0 || vol->usable_leb_size <= 0 ||
	    vol->used_bytes < 0 || vol->corrupted || vol->upd_marker ||
	    vol->updating || vol->changing_leb ||
	    vol->vol_type != (dynamic ? UBI_DYNAMIC_VOLUME : UBI_STATIC_VOLUME))
		return false;
	capacity = (unsigned long long)vol->reserved_pebs * vol->usable_leb_size;
	return capacity >= min_capacity &&
	       (unsigned long long)vol->used_bytes <= capacity &&
	       (!require_data || vol->used_bytes);
}

static void v1_volume_json(struct http_json *j, struct ubi_volume *v)
{
	if (!v) {
		json_printf(j, "null");
		return;
	}
	json_printf(j, "{\"type\":\"%s\",\"id\":%d,\"reserved_pebs\":%d,"
		    "\"usable_leb_size\":%d,\"used_bytes\":%lld,\"corrupted\":%s,"
		    "\"update_marker\":%s,\"updating\":%s}",
		    v->vol_type == UBI_DYNAMIC_VOLUME ? "dynamic" :
		    v->vol_type == UBI_STATIC_VOLUME ? "static" : "unknown",
		    v->vol_id, v->reserved_pebs, v->usable_leb_size, v->used_bytes,
		    v->corrupted ? "true" : "false", v->upd_marker ? "true" : "false",
		    v->updating || v->changing_leb ? "true" : "false");
}

static bool v1_declarations(const struct graphite_board *board)
{
	struct http_storage_request r;
	unsigned int i, count = board->pair ? 2 : 1;
	bool bosa = false, ri = false, factory = false;

	for (i = 0; i < count; i++) {
		if (board_data_config(i, &r) || r.kind != HTTP_STORAGE_UBI ||
		    r.size != board->board_size || r.dynamic != board->dynamic)
			return false;
		if (!strcmp(r.target, "bosa")) {
			if (bosa) return false;
			bosa = true;
		} else if (!strcmp(r.target, "ri")) {
			if (ri) return false;
			ri = true;
		} else if (!strcmp(r.target, "factory")) {
			if (factory) return false;
			factory = true;
		} else {
			return false;
		}
	}

	return board_data_config(count, &r) == -ENOENT &&
	       (board->pair ? bosa && ri && !factory : factory && !bosa && !ri);
}

static void v1_refresh_layout(void)
{
	const char *board_name = ofnode_read_string(ofnode_root(), "compatible");
	const char *variant = ofnode_read_string(ofnode_root(), "ponwrt,variant");
	const struct graphite_board *board = graphite_board_find(board_name);
	struct mtd_info *mtd, *whole = NULL, *bl2 = NULL, *part = NULL;
	struct ubi_device *ubi = NULL, *attached = CONFIG_IS_ENABLED(CMD_UBI) ? ubi_devices[0] : NULL;
	struct ubi_volume *fip, *env1, *env2, *fit, *overlay, *stage;
	struct http_json j = { v1_layout, sizeof(v1_layout), 0, false };
	struct http_storage_request decl;
	char previous[65];
	unsigned int nand_count = 0, bl2_count = 0, part_count = 0, i;
	bool healthy = true, declarations = false, known_variant = !variant ||
			!strcmp(variant, "standard");

	strlcpy(previous, v1_layout_id, sizeof(previous));
	v1_layout_ok = v1_ubi_ok = false;
	v1_whole_name[0] = 0;
	v1_free_pebs = v1_overlay_pebs = v1_leb_size = 0;
	if (CONFIG_IS_ENABLED(MTD)) {
		mtd_for_each_device(mtd) {
			if (!mtd_is_partition(mtd) && mtd_uses_pages(mtd)) {
				whole = mtd;
				nand_count++;
			}
			if (!strcmp(mtd->name, "bl2")) {
				bl2 = mtd;
				bl2_count++;
			}
			if (!strcmp(mtd->name, HTTPD_UBI_PART)) {
				part = mtd;
				part_count++;
			}
		}
	}
	if (board && of_machine_is_compatible(board->soc))
		declarations = v1_declarations(board);
	if (!board || !known_variant ||
	    !of_machine_is_compatible(board->soc) || !declarations)
		strlcpy(v1_reason, "unknown-board-or-variant", sizeof(v1_reason));
	else if (nand_count != 1 || bl2_count != 1 || part_count != 1 ||
		 !whole || !bl2 || !part ||
		 !storage_name_valid(whole->name) || whole->size > SIZE_MAX ||
		 !whole->oobsize || bl2->parent != whole || part->parent != whole ||
		 bl2->erasesize != whole->erasesize ||
		 part->erasesize != whole->erasesize ||
		 bl2->writesize != whole->writesize ||
		 !graphite_partition(board, whole->size, bl2->size, part->size) ||
		 part->writesize != whole->writesize ||
		 !graphite_geometry(whole->size, whole->writesize, whole->erasesize,
				   bl2->offset, bl2->size, part->offset, part->size))
		strlcpy(v1_reason, "unknown-nand-layout", sizeof(v1_reason));
	else {
		v1_layout_ok = true;
		strlcpy(v1_whole_name, whole->name, sizeof(v1_whole_name));
		if (attached && attached->mtd == part)
			ubi = attached;
		if (!ubi)
			strlcpy(v1_reason, "ubi-not-attached-or-different", sizeof(v1_reason));
	}

	v1_provisioning_state = "unavailable";
	if (IS_ENABLED(CONFIG_AIROHA_PONWRT_OC_PROFILE) && ubi && board_name &&
	    !strcmp(board_name, "nokia,xg-040g-md-ubi"))
		v1_provisioning_state = graphite_durable_state();
	fip = v1_volume(ubi, "fip");
	env1 = v1_volume(ubi, "ubootenv");
	env2 = v1_volume(ubi, "ubootenv2");
	fit = v1_volume(ubi, HTTPD_FIRMWARE_VOLUME);
	overlay = v1_volume(ubi, HTTPD_DATA_VOLUME);
	stage = v1_volume(ubi, HTTPD_STAGING_VOLUME);
	if (ubi && v1_layout_ok) {
		healthy = !ubi->ro_mode && ubi->leb_size > 0 && ubi->avail_pebs >= 0 &&
			  v1_volume_ok(fip, false, 0x100000, true) &&
			  v1_volume_ok(env1, true, 0x1f000, false) &&
			  v1_volume_ok(env2, true, 0x1f000, false) &&
			  v1_volume_ok(fit, true, 1, true) && !stage &&
			  (!overlay || v1_volume_ok(overlay, true, 1, false));
		for (i = 0; i < (board->pair ? 2 : 1); i++) {
			struct ubi_volume *v;

			if (board_data_config(i, &decl)) {
				healthy = false;
				break;
			}
			v = v1_volume(ubi, decl.target);
			if (!v1_volume_ok(v, decl.dynamic, decl.size, false))
				healthy = false;
		}
		v1_ubi_ok = healthy;
		if (healthy) {
			v1_free_pebs = ubi->avail_pebs;
			v1_overlay_pebs = overlay ? overlay->reserved_pebs : 0;
			v1_leb_size = ubi->leb_size;
		}
		strlcpy(v1_reason, healthy ? "existing-ubi" :
			"ubi-layout-not-ready", sizeof(v1_reason));
	}

	/* Only known declaration names and geometry, no raw serial/MAC/env or
	 * private board-data bytes. Never display arbitrary UBI volume names. */
	json_printf(&j, "{\"board\":");
	json_string(&j, board_name);
	json_printf(&j, ",\"soc\":");
	json_string(&j, board ? board->soc : "unknown");
	json_printf(&j, ",\"variant\":");
	json_string(&j, variant ? variant : "unspecified");
	json_printf(&j, ",\"variant_known\":%s", variant && known_variant ? "true" : "false");
	json_printf(&j, ",\"supported\":%s,\"reason\":",
		    v1_layout_ok ? "true" : "false");
	json_string(&j, v1_reason);
	json_printf(&j, ",\"nand\":");
	if (nand_count == 1 && whole && storage_name_valid(whole->name)) {
		json_printf(&j, "{\"bytes\":%llu,\"page\":%u,\"erase\":%u,\"oob\":%u,"
			    "\"format\":\"physical-main-no-oob\",\"packed\":\"legacy-only\","
			    "\"bad_blocks\":\"ff-filled\"}",
			    (unsigned long long)whole->size, whole->writesize,
			    whole->erasesize, whole->oobsize);
	} else
		json_printf(&j, "null");
	json_printf(&j, ",\"bl2\":");
	if (bl2_count == 1 && bl2)
		json_printf(&j, "{\"offset\":%llu,\"size\":%llu}",
			    (unsigned long long)bl2->offset, (unsigned long long)bl2->size);
	else
		json_printf(&j, "null");
	json_printf(&j, ",\"ubi\":");
	if (part_count == 1 && part)
		json_printf(&j, "{\"offset\":%llu,\"size\":%llu,\"attached\":%s,"
			    "\"read_only\":%s,\"leb_size\":%d,\"free_pebs\":%d,"
			    "\"rootfs_data_pebs\":%u,\"bad_pebs\":%d}",
			    (unsigned long long)part->offset, (unsigned long long)part->size,
			    ubi ? "true" : "false", ubi && ubi->ro_mode ? "true" : "false",
			    ubi ? ubi->leb_size : 0, ubi ? ubi->avail_pebs : 0,
			    v1_overlay_pebs, ubi ? ubi->bad_peb_count : 0);
	else
		json_printf(&j, "null");

	json_printf(&j, ",\"board_data\":[");
	for (i = 0; declarations && i < HTTPD_BOARD_DATA_MAX; i++) {
		if (board_data_config(i, &decl))
			break;
		if (i)
			json_printf(&j, ",");
		json_printf(&j, "{\"name\":"); json_string(&j, decl.target);
		json_printf(&j, ",\"declared_size\":%zu,\"declared_type\":\"%s\",\"actual\":",
			    decl.size, decl.dynamic ? "dynamic" : "static");
		v1_volume_json(&j, v1_volume(ubi, decl.target));
		json_printf(&j, "}");
	}
	json_printf(&j, "],\"volumes\":{\"fip\":"); v1_volume_json(&j, fip);
	json_printf(&j, ",\"ubootenv\":"); v1_volume_json(&j, env1);
	json_printf(&j, ",\"ubootenv2\":"); v1_volume_json(&j, env2);
	json_printf(&j, ",\"fit\":"); v1_volume_json(&j, fit);
	json_printf(&j, ",\"rootfs_data\":"); v1_volume_json(&j, overlay);
	json_printf(&j, ",\"fit.new\":"); v1_volume_json(&j, stage);
	json_printf(&j, "},\"provisioning_state\":\"%s\"", v1_provisioning_state);
	json_printf(&j, ",\"system_upgrade_ready\":%s,"
		    "\"first_install_execute\":false}",
		    v1_ubi_ok && strcmp(v1_provisioning_state, "blocked") ? "true" : "false");
	if (j.overflow) {
		strlcpy(v1_layout, "null", sizeof(v1_layout));
		v1_layout_ok = v1_ubi_ok = false;
	}
	v1_hash(v1_layout, strlen(v1_layout), v1_layout_id);
	if (previous[0] && strcmp(previous, v1_layout_id))
		v1_invalidate();
}

/* At recovery startup only (not every GET): a previous boot's record may
 * remain. Its original session/layout are on flash; RAM task IDs do not
 * survive. Do not treat a blank or unverified record as a resume grant. */
static void v1_handoff_recover(void)
{
	struct graphite_durable_ack ack;

	if (!IS_ENABLED(CONFIG_AIROHA_PONWRT_OC_PROFILE) ||
	    !v1_ubi_ok || strcmp(v1_provisioning_state, "blocked"))
		return;
	if (graphite_durable_receipt(&ack)) {
		v1_handoff_state = "unverified";
		return;
	}
	v1_handoff_ack = ack;
	v1_handoff_state = "persisted";
	v1_handoff_task = 0;
	memset(&ack, 0, sizeof(ack));
	puts("Graphite durable handoff: existing persistent record and images verified; waiting explicit boot.\n");
}

/* Exact flat object schema: reject duplicate/unknown keys, missing comma or
 * colon, nondecimal/overflow integer, escapes, and nested values. */
static const char *v1_skip_space(const char *p)
{
	while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
		p++;
	return p;
}

static bool v1_schema(struct http_json_request *r, const char * const *keys,
		      unsigned int count)
{
	const char *p = v1_skip_space(r->body);
	unsigned int i, k, seen = 0;

	if (r->count != 1 + 2 * count || *p++ != '{')
		return false;
	for (i = 1; i < r->count; i += 2) {
		jsmntok_t *key = &r->tokens[i], *value = &r->tokens[i + 1];

		p = v1_skip_space(p);
		if (i > 1) {
			if (*p++ != ',') return false;
			p = v1_skip_space(p);
		}
		if (*p++ != '"' || p != r->body + key->start)
			return false;
		for (k = 0; k < count; k++)
			if (key->end - key->start == strlen(keys[k]) &&
			    !memcmp(p, keys[k], strlen(keys[k])))
				break;
		if (k == count || (seen & (1U << k)))
			return false;
		seen |= 1U << k;
		p = r->body + key->end;
		if (*p++ != '"') return false;
		p = v1_skip_space(p);
		if (*p++ != ':') return false;
		p = v1_skip_space(p);
		if (value->type == JSMN_STRING && *p++ != '"')
			return false;
		if (p != r->body + value->start)
			return false;
		p = r->body + value->end;
		if (value->type == JSMN_STRING && *p++ != '"')
			return false;
	}
	p = v1_skip_space(p);
	return *p++ == '}' && !*v1_skip_space(p);
}

static bool v1_text_eq(struct http_json_request *r, const char *key, const char *s)
{
	const jsmntok_t *t = json_field(r, key);

	return s && t && t->type == JSMN_STRING &&
	       t->end - t->start == strlen(s) &&
	       !memcmp(r->body + t->start, s, strlen(s));
}

static bool v1_uint_eq(struct http_json_request *r, const char *key, u64 number)
{
	const jsmntok_t *t = json_field(r, key);
	char decimal[32];
	int len = snprintf(decimal, sizeof(decimal), "%llu",
			   (unsigned long long)number);

	return t && t->type == JSMN_PRIMITIVE &&
	       t->end - t->start == len && !memcmp(r->body + t->start, decimal, len);
}

static bool v1_common(struct http_json_request *r)
{
	return v1_layout_ok &&
	       v1_text_eq(r, "session_id", v1_session) &&
	       v1_text_eq(r, "board", ofnode_read_string(ofnode_root(), "compatible")) &&
	       v1_text_eq(r, "layout_id", v1_layout_id);
}

static bool v1_receipt(struct http_json_request *r)
{
	return v1_backup_id && !v1_backup_active && v1_backup_hash[0] &&
	       v1_backup_done == v1_backup_total &&
	       !strcmp(v1_backup_layout, v1_layout_id) &&
	       v1_uint_eq(r, "backup_id", v1_backup_id) &&
	       v1_text_eq(r, "backup_sha256", v1_backup_hash) &&
	       v1_uint_eq(r, "backup_saved", 1);
}

static bool v1_upload_current(void)
{
	char digest[65];
	void *image;

	if (!v1_upload_hash[0] || !buffer_size || buffer_size != v1_upload_size ||
	    flash_all_upload_ready || !upload_region_valid(buffer_addr, buffer_size))
		return false;
	image = map_sysmem(buffer_addr, buffer_size);
	v1_hash(image, buffer_size, digest);
	unmap_sysmem(image);
	return !strcmp(digest, v1_upload_hash);
}

static bool v1_upgrade_eligible(void)
{
	return v1_ubi_ok && strcmp(v1_provisioning_state, "blocked") &&
	       v1_upload_current() &&
	       graphite_space(buffer_size, v1_leb_size, v1_free_pebs, v1_overlay_pebs);
}

static int v1_verify_queued_upgrade(void)
{
	/* Last check immediately before the first destructive call. */
	v1_refresh_layout();
	if (!v1_backup_id || strcmp(v1_backup_layout, v1_layout_id) ||
	    v1_preflight_upload != upload_id ||
	    strcmp(v1_preflight_hash, v1_upload_hash) ||
	    !v1_upgrade_eligible() ||
	    env_get_ulong("loadaddr", 16, 0) != buffer_addr ||
	    env_get_ulong("filesize", 16, 0) != buffer_size)
		return -EINVAL;
	return 0;
}

#define V1_BASE "operation", "session_id", "board", "layout_id"
#define V1_BACKUP "backup_id", "backup_sha256", "backup_saved", "acknowledge"

static int v1_parse(bool preflight)
{
	static const char * const backup_keys[] = { V1_BASE };
    static const char * const handoff_keys[] = { V1_BASE, "handoff" };
    static const char * const durable_keys[] = { V1_BASE, "handoff",
        "fit_bytes", "fit_sha256", "fip_bytes", "fip_sha256" };
    static const char * const boot_persisted_keys[] = { V1_BASE, "record_sha256" };
	static const char * const first_keys[] = { V1_BASE, V1_BACKUP,
						    "original_board_data_saved" };
	static const char * const review_keys[] = { V1_BASE, V1_BACKUP,
						     "upload_id", "upload_sha256", "target_variant" };
	static const char * const upgrade_keys[] = { V1_BASE, V1_BACKUP,
						      "upload_id", "upload_sha256", "target_variant", "preflight_id" };
	struct http_json_request r;
	struct mtd_info *mtd;
	int ret = -EINVAL;
	u32 old_preflight = v1_preflight_id;

	v1_refresh_layout();
	if (json_request_init(&r, storage_buf) || !v1_common(&r))
		goto reject;
	if (v1_text_eq(&r, "operation", "first-install-handoff-boot-persisted")) {
		if (preflight || !IS_ENABLED(CONFIG_AIROHA_PONWRT_OC_PROFILE) ||
		    !v1_ubi_ok || strcmp(v1_provisioning_state, "blocked") ||
		    strcmp(v1_handoff_state, "persisted") ||
		    !v1_text_eq(&r, "board", "nokia,xg-040g-md-ubi") ||
		    !v1_schema(&r, boot_persisted_keys, ARRAY_SIZE(boot_persisted_keys)) ||
		    !graphite_handoff_hex(v1_handoff_ack.digest, 64) ||
		    !v1_text_eq(&r, "record_sha256", v1_handoff_ack.digest))
			goto reject;
		strlcpy(v1_handoff_boot_session, v1_session, sizeof(v1_handoff_boot_session));
		strlcpy(v1_handoff_boot_layout, v1_layout_id, sizeof(v1_handoff_boot_layout));
		strlcpy(action_buf, "handoff-boot-persisted", sizeof(action_buf));
		job_kind = HTTP_JOB_ACTION;
		return 0;
	}
	if (v1_text_eq(&r, "operation", "first-install-handoff-persist-boot") ||
	    v1_text_eq(&r, "operation", "first-install-handoff-persist")) {
		bool only = v1_text_eq(&r, "operation", "first-install-handoff-persist");
		u64 fit, fip;
		struct graphite_durable *d = &first_install_durable;
		memset(d, 0, sizeof(*d));
		if (preflight || !IS_ENABLED(CONFIG_AIROHA_PONWRT_OC_PROFILE) ||
		    first_install_stage != 5 || !v1_ubi_ok || v1_overlay_pebs ||
		    (only && (strcmp(v1_handoff_state, "none") || task_id == 0xffffffffU)) ||
		    strcmp(v1_provisioning_state, "empty") ||
		    !v1_text_eq(&r, "board", "nokia,xg-040g-md-ubi") ||
		    !v1_schema(&r, durable_keys, ARRAY_SIZE(durable_keys)) ||
		    json_text(&r, "handoff", d->capsule, sizeof(d->capsule)) ||
		    !graphite_handoff_valid(d->capsule) ||
		    !v1_text_eq(&r, "handoff", d->capsule) ||
		    json_uint(&r, "fit_bytes", &fit) || !fit ||
		    fit > GRAPHITE_DURABLE_FIT_MAX ||
		    !v1_uint_eq(&r, "fit_bytes", fit) ||
		    json_uint(&r, "fip_bytes", &fip) || !fip ||
		    fip > GRAPHITE_DURABLE_FIP_MAX ||
		    !v1_uint_eq(&r, "fip_bytes", fip) ||
		    json_text(&r, "fit_sha256", d->fit_sha, sizeof(d->fit_sha)) ||
		    json_text(&r, "fip_sha256", d->fip_sha, sizeof(d->fip_sha)) ||
		    !v1_text_eq(&r, "fit_sha256", d->fit_sha) ||
		    !v1_text_eq(&r, "fip_sha256", d->fip_sha) ||
		    !graphite_handoff_hex(d->fit_sha, 64) ||
		    !graphite_handoff_hex(d->fip_sha, 64)) {
			memset(d, 0, sizeof(*d));
			goto reject;
		}
		d->fit_bytes = fit;
		d->fip_bytes = fip;
		strlcpy(d->layout, v1_layout_id, sizeof(d->layout));
		strlcpy(d->session, v1_session, sizeof(d->session));
		if (only) {
			/* httpd_post_finished assigns exactly this task ID after the
			 * parser returns. The HTTP reply only acknowledges queueing. */
			v1_handoff_task = task_id + 1;
			v1_handoff_state = "queued";
			memset(&v1_handoff_ack, 0, sizeof(v1_handoff_ack));
			strlcpy(v1_handoff_ack.session, v1_session, sizeof(v1_handoff_ack.session));
			strlcpy(v1_handoff_ack.layout, v1_layout_id, sizeof(v1_handoff_ack.layout));
			strlcpy(action_buf, "handoff-persist-only", sizeof(action_buf));
		} else {
			strlcpy(action_buf, "handoff-persist", sizeof(action_buf));
		}
		job_kind = HTTP_JOB_ACTION;
		return 0;
	}
	if (v1_text_eq(&r, "operation", "first-install-handoff-boot")) {
        if (preflight || !IS_ENABLED(CONFIG_AIROHA_PONWRT_OC_PROFILE) ||
            first_install_stage != 5 || !v1_ubi_ok || v1_overlay_pebs ||
            !v1_text_eq(&r, "board", "nokia,xg-040g-md-ubi") ||
            !v1_schema(&r, handoff_keys, ARRAY_SIZE(handoff_keys)) ||
            json_text(&r, "handoff", first_install_capsule,
                      sizeof(first_install_capsule)) ||
            !graphite_handoff_valid(first_install_capsule)) {
            memset(first_install_capsule, 0, sizeof(first_install_capsule));
            goto reject;
        }
        strlcpy(action_buf, "handoff-boot", sizeof(action_buf));
        job_kind = HTTP_JOB_ACTION;
        return 0;
    }
	if (v1_text_eq(&r, "operation", "backup")) {
		if (preflight || !v1_schema(&r, backup_keys, ARRAY_SIZE(backup_keys)))
			goto reject;
		mtd = get_mtd_device_nm(v1_whole_name);
		if (IS_ERR(mtd))
			goto reject;
		if (!mtd->size || mtd->size > SIZE_MAX || mtd_is_partition(mtd)) {
			put_mtd_device(mtd);
			goto reject;
		}
		v1_invalidate();
		memset(&storage_request, 0, sizeof(storage_request));
		storage_request.kind = HTTP_STORAGE_MTD;
		storage_request.operation = HTTP_STORAGE_OP_READ;
		storage_request.size = mtd->size;
		strlcpy(storage_request.target, mtd->name, sizeof(storage_request.target));
		put_mtd_device(mtd);
		v1_backup_total = storage_request.size;
		v1_backup_id = task_id + 1;
		if (!v1_backup_id)
			goto reject;
		v1_backup_active = true;
		strlcpy(v1_backup_layout, v1_layout_id, sizeof(v1_backup_layout));
		sha256_starts(&v1_backup_sha);
		job_kind = HTTP_JOB_STORAGE;
		return 0;
	}
	if (!v1_receipt(&r))
		goto reject;
	if (preflight && v1_text_eq(&r, "operation", "first-install-rebuild")) {
		if (!strcmp(v1_provisioning_state, "blocked"))
			goto reject;
		if (!v1_schema(&r, first_keys, ARRAY_SIZE(first_keys)) ||
		    !v1_text_eq(&r, "acknowledge", "erase-ubi-including-fip") ||
		    !v1_uint_eq(&r, "original_board_data_saved", 1))
			goto reject;
		v1_invalidate_preflight();
		/* No queued job and no execution token. */
		return 0;
	}
	if (!v1_text_eq(&r, "operation", "system-upgrade") ||
	    !(preflight ? v1_schema(&r, review_keys, ARRAY_SIZE(review_keys)) :
	      v1_schema(&r, upgrade_keys, ARRAY_SIZE(upgrade_keys))) ||
	    !v1_text_eq(&r, "acknowledge", "erase-rootfs-data") ||
	    !v1_text_eq(&r, "target_variant", "standard") ||
	    !v1_uint_eq(&r, "upload_id", upload_id) ||
	    !v1_text_eq(&r, "upload_sha256", v1_upload_hash) ||
	    !v1_upgrade_eligible())
		goto reject;
	if (preflight) {
		if (validate_firmware_fit_mode(buffer_addr, buffer_size, true))
			goto reject;
		v1_preflight_id = v1_next_id();
		v1_preflight_upload = upload_id;
		strlcpy(v1_preflight_hash, v1_upload_hash, sizeof(v1_preflight_hash));
		return 0;
	}
	if (!old_preflight || old_preflight != v1_preflight_id ||
	    !v1_uint_eq(&r, "preflight_id", old_preflight) ||
	    v1_preflight_upload != upload_id ||
	    strcmp(v1_preflight_hash, v1_upload_hash))
		goto reject;

	/* Consume the one-shot token now. Snapshot retained for last check
	 * at queued execution. No legacy command/partition selectors. */
	v1_preflight_id = 0;
	env_set_hex("loadaddr", buffer_addr);
	env_set_hex("filesize", buffer_size);
	v1_upgrade_job = true;
	job_kind = HTTP_JOB_FIRMWARE;
	return 0;
reject:
	v1_invalidate_preflight();
	return ret;
}
#undef V1_BASE
#undef V1_BACKUP

static int v1_response(struct fs_file *file, const char *name)
{
	char body[8192];
	struct http_json j = { body, sizeof(body), 0, false };
	bool layout = !strcmp(name, "layout"), device = !strcmp(name, "device");
	bool preflight = !strcmp(name, "preflight") || !strcmp(name, "preflight-reply");
	bool status = !strcmp(name, "status") || !strcmp(name, "reply");
	bool reply = !strcmp(name, "reply");

	if (!strncmp(name, "download/", 9))
		return open_download(file, name + 9, true);
	if (!strcmp(name, "error"))
		return fs_json(file, 400, "{\"api\":1,\"error\":\"preflight-or-request-rejected\"}", false);
	if (!strcmp(name, "capabilities")) {
		const char *board = ofnode_read_string(ofnode_root(), "compatible");
		bool catalog = v1_ubi_ok && board &&
			       !strcmp(board, "nokia,xg-040g-md-ubi");

		/* Read-only metadata. Never infer unit identity from the layout. */
		json_printf(&j, "{\"api\":1,\"backup\":\"physical-main-no-oob\","
			    "\"backup_segment_max\":4194304,\"system_upgrade\":true,"
			    "\"first_install\":\"preflight-only\",\"legacy_advanced\":true,"
			    "%s%s\"authentication\":\"none-isolated-recovery-network-only\"}",
			    catalog ? "\"board_backup\":\"catalog-v1\"," : "",
                    IS_ENABLED(CONFIG_AIROHA_PONWRT_OC_PROFILE) && board &&
                    !strcmp(board, "nokia,xg-040g-md-ubi") ?
                    "\"first_install_handoff\":\"durable-v2\",\"first_install_handoff_volatile\":\"volatile-v1\",\"first_install_handoff_persist\":\"explicit-v1\"," : "");
		return fs_json(file, 200, body, false);
	}
	if (!(layout || device || preflight || status))
		return fs_json(file, 404, "{\"api\":1,\"error\":\"unknown-api\"}", false);
	json_printf(&j, "{\"api\":1,\"session_id\":"); json_string(&j, v1_session);
	json_printf(&j, ",\"board\":"); json_string(&j, ofnode_read_string(ofnode_root(), "compatible"));
	json_printf(&j, ",\"layout_id\":"); json_string(&j, v1_layout_id);
	json_printf(&j, ",\"busy\":%s", http_busy() ? "true" : "false");
	if (layout || device) {
		json_printf(&j, ",\"layout\":%s", v1_layout);
		if (device) {
			json_printf(&j, ",\"model\":"); json_string(&j, ofnode_read_string(ofnode_root(), "model"));
			json_printf(&j, ",\"version\":"); json_string(&j, version_string);
			json_printf(&j, ",\"identity_source\":\"compiled-control-dt\","
				    "\"individual_identity_verified\":false");
		}
	}
	if (status || preflight) {
		json_printf(&j, ",\"id\":%u,\"state\":", task_id);
		json_string(&j, post_state.connection ? "receiving" :
			    downloads ? "downloading" : job_state_name());
		json_printf(&j, ",\"phase\":"); json_string(&j, phase);
		json_printf(&j, ",\"code\":%d,\"download_id\":%u,\"download_size\":%zu,"
			    "\"backup_id\":%u,\"backup_sha256\":", job_result,
			    v1_backup_active && backup_ready ? task_id : 0,
			    v1_backup_active ? v1_backup_total : 0,
			    v1_backup_hash[0] ? v1_backup_id : 0);
		json_string(&j, v1_backup_hash);
		json_printf(&j, ",\"backup_size\":%zu,\"backup_streamed\":%zu,"
			    "\"upload_id\":%u,\"upload_size\":%zu,\"upload_sha256\":",
			    v1_backup_hash[0] ? v1_backup_total : 0, v1_backup_done,
			    upload_id, v1_upload_size);
		json_string(&j, v1_upload_hash);
		json_printf(&j, ",\"preflight_id\":%u", v1_preflight_id);
		if (IS_ENABLED(CONFIG_AIROHA_PONWRT_OC_PROFILE) &&
		    ofnode_read_string(ofnode_root(), "compatible") &&
		    !strcmp(ofnode_read_string(ofnode_root(), "compatible"),
			    "nokia,xg-040g-md-ubi")) {
			json_printf(&j, ",\"handoff_commit\":{\"state\":");
			json_string(&j, v1_handoff_state);
			json_printf(&j, ",\"task_id\":%u,\"origin_session\":", v1_handoff_task);
			json_string(&j, v1_handoff_ack.session);
			json_printf(&j, ",\"origin_layout\":");
			json_string(&j, v1_handoff_ack.layout);
			json_printf(&j, ",\"record_sha256\":");
			json_string(&j, !strcmp(v1_handoff_state, "persisted") ?
			            v1_handoff_ack.digest : "");
			json_printf(&j, "}");
		}
	}
	if (preflight) {
		json_printf(&j, ",\"backup_supported\":%s,\"system_upgrade_ready\":%s,"
			    "\"first_install_execute\":false,\"reason\":",
			    v1_layout_ok ? "true" : "false",
			    v1_ubi_ok && strcmp(v1_provisioning_state, "blocked") ? "true" : "false");
		json_string(&j, v1_reason);
		json_printf(&j, ",\"system_upgrade_acknowledge\":\"erase-rootfs-data\","
			    "\"first_install_acknowledge\":\"erase-ubi-including-fip\","
			    "\"first_install_review_only\":true,"
			    "\"staging_free_pebs\":%u,\"rootfs_data_pebs\":%u,\"leb_size\":%u",
			    v1_free_pebs, v1_overlay_pebs, v1_leb_size);
	}
	json_printf(&j, "}");
	return fs_json(file, j.overflow ? 500 : 200,
		       j.overflow ? "{\"api\":1,\"error\":\"response-too-large\"}" : body, reply);
}

/* SPDX-License-Identifier: GPL-2.0+ */
#ifndef __GRAPHITE_HANDOFF_H
#define __GRAPHITE_HANDOFF_H
#define GRAPHITE_HANDOFF_LEN 357
static inline int graphite_handoff_valid(const char *value)
{
    unsigned int i;
    if (!value) return 0;
    for (i = 0; i < GRAPHITE_HANDOFF_LEN; i++) {
        char c = value[i];
        if (i == 64 || i == 97 || i == 162 || i == 227 || i == 292) {
            if (c != ':') return 0;
        } else if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
            return 0;
        }
    }
    return value[GRAPHITE_HANDOFF_LEN] == 0;
}
static inline int graphite_handoff_hex(const char *value, unsigned int n)
{
    unsigned int i;
    for (i = 0; i < n; i++) {
        char c = value[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
            return 0;
    }
    return value[n] == 0;
}
#define GRAPHITE_DURABLE_CAP 253952
#define GRAPHITE_DURABLE_FIT_MAX (128U * 1024U * 1024U)
#define GRAPHITE_DURABLE_FIP_MAX (1024U * 1024U)

struct graphite_durable {
    char layout[65], session[33], capsule[GRAPHITE_HANDOFF_LEN + 1];
    char fit_sha[65], fip_sha[65];
    unsigned int fit_bytes, fip_bytes;
};

/* Non-secret commit evidence from the exact full-volume verified record.
 * The record checksum binds the bearer but never exposes bearer bytes. */
struct graphite_durable_ack {
    char digest[65], session[33], layout[65];
};

int graphite_durable_store_checked(const struct graphite_durable *request,
                                   struct graphite_durable_ack *ack);
int graphite_durable_receipt(struct graphite_durable_ack *ack);
int graphite_durable_store(const struct graphite_durable *request);
int graphite_durable_digest(char digest[65]);
/* Refuse to erase or reuse any extant nonempty provisioning volume. */
int graphite_durable_rebuild_guard(void);
const char *graphite_durable_state(void);

int graphite_handoff_arm(const char *value);
void graphite_handoff_clear(void);
#endif

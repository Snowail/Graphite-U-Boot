// SPDX-License-Identifier: GPL-2.0+
#ifndef PONWRT_OC_PROFILE_H
#define PONWRT_OC_PROFILE_H
/* No hardware I/O. One boot attempt, stock boot in every state.
 * Wire format: v1:pending:1250:0123... (32 lower-case hex nonce).
 * v1:inflight is durable before a candidate is exposed. Inflight and
 * confirmed are intentionally never automatically replayed.
 */
#define PONWRT_PROFILE_LEN 52
#define PONWRT_PROFILE_NONCE 32
#define PONWRT_PROFILE_KEY "ponwrt_oc_profile"
struct ponwrt_profile {
	unsigned int mhz;
	char nonce[PONWRT_PROFILE_NONCE + 1];
};
static inline int ponwrt_profile_parse(const char *s,
				       struct ponwrt_profile *out)
{
	const char *prefix = "v1:pending:";
	unsigned int i, mhz = 0;
	if (!s || !out)
		return 0;
	for (i = 0; prefix[i]; i++)
		if (s[i] != prefix[i])
			return 0;
	s += i;
	for (i = 0; i < 4; i++) {
		if (s[i] < '0' || s[i] > '9')
			return 0;
		mhz = mhz * 10 + (s[i] - '0');
	}
	if (s[4] != ':' || mhz < 1050 || mhz > 1600 || mhz % 50)
		return 0;
	s += 5;
	for (i = 0; i < PONWRT_PROFILE_NONCE; i++) {
		if (!((s[i] >= '0' && s[i] <= '9') ||
		      (s[i] >= 'a' && s[i] <= 'f')))
			return 0;
		out->nonce[i] = s[i];
	}
	if (s[i])
		return 0;
	out->nonce[i] = '\0';
	out->mhz = mhz;
	return 1;
}
/* Callback must only succeed after its durable redundant-environment save.
 * Inflight marker is never retried automatically. The notification cannot
 * enable clocks by itself; the Linux runtime must revalidate and obtain
 * separate explicit authorization.
 */
typedef int (*ponwrt_profile_consume_fn)(const struct ponwrt_profile *, void *);
static inline int ponwrt_profile_prepare(const char *state,
					 struct ponwrt_profile *out,
					 ponwrt_profile_consume_fn consume,
					 void *ctx)
{
	if (!ponwrt_profile_parse(state, out) || !consume || consume(out, ctx))
		return 0;
	return 1;
}
#endif

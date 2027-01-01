# Graphite U-Boot 1.0.0

Corresponding source and offline reproduction recipes for the Graphite U-Boot standard Nokia XG-040G-MD (AN7581, standard UBI layout) candidate.

Start with [source, licensing and build instructions](graphite-release/README.md). The independently licensed external inputs are recorded in [the required input manifest](graphite-release/TF-A-upstream-opaque-object-SHA256SUMS). The vendor objects and all Graphite FIP, BL2 and UBI installation artifacts are excluded.

Hardware verification covers the exact standard-MD FIP through its existing first-stage preloader: LAN1 recovery and normal Linux boot. First-install BL2/preloader and other device variants are not qualified by these results. This source repository is not an installation bundle.

The source tree was extracted from the qualified corresponding-source archive with SHA-256:
`3c2284740c5fa0d2106d9920012327dfc31e71a2a02e9a3e3800948a80ea751c`.

Upstream license notices remain in the source trees: [U-Boot](uboot/Licenses/README), [TF-A](uboot/tf-a/docs/license.rst), [Mbed TLS](mbedtls/LICENSE), and [standalone PHY firmware](graphite-release/LICENSE.airoha).

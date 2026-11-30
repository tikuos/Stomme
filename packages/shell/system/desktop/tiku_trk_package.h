/*
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 * tiku_trk_package.h - a product's installed manifest and descriptor provider.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef TIKU_TRK_PACKAGE_H
#define TIKU_TRK_PACKAGE_H
#include "tiku_app.h"
#include "tiku_manifest.h"

/** A change in generation asks the shell to enumerate manifests again. */
unsigned tiku_trk_package_generation(void);
/** Copy the indexed manifest. Return one for a row, zero at the end. */
int tiku_trk_package_manifest(unsigned index, tiku_manifest_t *out);
/** Pin the image for one desktop instance. Return NULL when unavailable. */
const tiku_app_descriptor_t *tiku_trk_package_open(const char *id);
#if TIKU_SHELL_PACKAGE_PROCESSES
/** Start an installed app with an independent window session, or raise its existing window. */
int tiku_trk_package_launch(const char *id, const char *path);
#endif
/** Release after startup fails or after the last callback returns. */
void tiku_trk_package_close(const tiku_app_descriptor_t *descriptor);
#endif

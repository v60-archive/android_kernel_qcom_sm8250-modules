/* SPDX-License-Identifier: GPL-2.0-only */
/* one synx session, shared by all CVP instances */
#ifndef _MSM_CVP_SYNX_H_
#define _MSM_CVP_SYNX_H_

#include <linux/types.h>
#include <synx_api.h>

int cvp_synx_get(void);
void cvp_synx_put(void);
int cvp_synx_import(s32 synx_obj, u32 secure_key, s32 *new_synx_obj);
int cvp_synx_wait(s32 synx_obj, u64 timeout_ms);
int cvp_synx_signal(s32 synx_obj, u32 status);
int cvp_synx_release(s32 synx_obj);

#endif

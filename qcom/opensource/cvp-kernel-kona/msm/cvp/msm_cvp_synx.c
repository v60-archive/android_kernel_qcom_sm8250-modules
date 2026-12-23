// SPDX-License-Identifier: GPL-2.0-only
#include <linux/mutex.h>
#include "msm_cvp_debug.h"
#include "msm_cvp_synx.h"

static DEFINE_MUTEX(cvp_synx_lock);
static struct synx_session cvp_synx_session;
static unsigned int cvp_synx_users;

int cvp_synx_get(void)
{
	struct synx_initialization_params params = { .name = "msm_cvp" };
	int rc = 0;

	mutex_lock(&cvp_synx_lock);
	if (!cvp_synx_users) {
		rc = synx_initialize(&cvp_synx_session, &params);
		if (rc)
			dprintk(CVP_ERR, "%s: synx_initialize %d\n",
				__func__, rc);
	}
	if (!rc)
		cvp_synx_users++;
	mutex_unlock(&cvp_synx_lock);
	return rc;
}

void cvp_synx_put(void)
{
	mutex_lock(&cvp_synx_lock);
	if (cvp_synx_users && !--cvp_synx_users)
		synx_uninitialize(cvp_synx_session);
	mutex_unlock(&cvp_synx_lock);
}

int cvp_synx_import(s32 synx_obj, u32 secure_key, s32 *new_synx_obj)
{
	struct synx_import_params params = {
		.h_synx = synx_obj,
		.secure_key = secure_key,
		.new_h_synx = new_synx_obj,
	};

	return synx_import(cvp_synx_session, &params);
}

int cvp_synx_wait(s32 synx_obj, u64 timeout_ms)
{
	return synx_wait(cvp_synx_session, synx_obj, timeout_ms);
}

int cvp_synx_signal(s32 synx_obj, u32 status)
{
	return synx_signal(cvp_synx_session, synx_obj, status);
}

int cvp_synx_release(s32 synx_obj)
{
	return synx_release(cvp_synx_session, synx_obj);
}

// SPDX-License-Identifier: GPL-2.0-only
/*
 * msm-bus handle API on top of the interconnect framework. The path of a bus
 * node is the interconnect of the device with the same name (the node's label).
 */

#include <linux/err.h>
#include <linux/interconnect.h>
#include <linux/slab.h>

#include "msm_cvp_debug.h"
#include "msm_cvp_bus_icc.h"

struct msm_bus_client_handle {
	struct icc_path *path;
};

struct msm_bus_client_handle *msm_bus_scale_register(struct device *dev,
		const char *name)
{
	struct msm_bus_client_handle *cl;

	cl = kzalloc(sizeof(*cl), GFP_KERNEL);
	if (!cl)
		return ERR_PTR(-ENOMEM);

	cl->path = of_icc_get(dev, name);
	if (IS_ERR_OR_NULL(cl->path)) {
		long rc = cl->path ? PTR_ERR(cl->path) : -ENODEV;

		dprintk(CVP_ERR, "%s: of_icc_get failed %ld\n", name, rc);
		kfree(cl);
		return ERR_PTR(rc);
	}

	return cl;
}

/* ab and ib are in bytes per second */
int msm_bus_scale_update_bw(struct msm_bus_client_handle *cl, u64 ab, u64 ib)
{
	if (IS_ERR_OR_NULL(cl))
		return -EINVAL;

	return icc_set_bw(cl->path, Bps_to_icc(ab), Bps_to_icc(ib));
}

void msm_bus_scale_unregister(struct msm_bus_client_handle *cl)
{
	if (IS_ERR_OR_NULL(cl))
		return;

	icc_put(cl->path);
	kfree(cl);
}

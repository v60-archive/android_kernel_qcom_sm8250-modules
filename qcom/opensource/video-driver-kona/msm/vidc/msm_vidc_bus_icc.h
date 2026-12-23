/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _MSM_VIDC_BUS_ICC_H_
#define _MSM_VIDC_BUS_ICC_H_

#include <linux/types.h>

struct device;
struct msm_bus_client_handle;

struct msm_bus_client_handle *msm_bus_scale_register(struct device *dev,
		const char *name);
void msm_bus_scale_unregister(struct msm_bus_client_handle *cl);
int msm_bus_scale_update_bw(struct msm_bus_client_handle *cl, u64 ab, u64 ib);

#endif

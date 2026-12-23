/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * The part of the msm-bus client API that cam_cpas uses, implemented in
 * drivers/cam_cpas/cam_msm_bus_icc.c. The <linux/msm-bus.h> of the kernel has
 * only stubs that drop the votes.
 */

#ifndef _CAM_MSM_BUS_H_
#define _CAM_MSM_BUS_H_

#include <linux/types.h>
#include <linux/platform_device.h>

struct msm_bus_vectors {
	int src; /* Master */
	int dst; /* Slave */
	uint64_t ab; /* Arbitrated bandwidth */
	uint64_t ib; /* Instantaneous bandwidth */
};

struct msm_bus_paths {
	int num_paths;
	struct msm_bus_vectors *vectors;
};

struct msm_bus_scale_pdata {
	struct msm_bus_paths *usecase;
	int num_usecases;
	const char *name;
	unsigned int active_only;
	struct device *dev;
};

struct msm_bus_scale_pdata *msm_bus_pdata_from_node(
		struct platform_device *pdev, struct device_node *of_node);
uint32_t msm_bus_scale_register_client(struct msm_bus_scale_pdata *pdata);
int msm_bus_scale_client_update_request(uint32_t cl, unsigned int index);
void msm_bus_scale_unregister_client(uint32_t cl);

#endif /*_CAM_MSM_BUS_H_*/

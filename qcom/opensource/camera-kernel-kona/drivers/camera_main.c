// SPDX-License-Identifier: GPL-2.0-only
/*
 * Runs the init functions of the sub-drivers in the order they were linked in
 * when the driver was built into the kernel. cam_req_mgr_late_init() creates
 * the subdev nodes once and later subdevs are rejected.
 */

#include <linux/device.h>
#include <linux/module.h>
#include <linux/kernel.h>

struct camera_initcall {
	const char *name;
	int (*init)(void);
	void (*exit)(void);
};

#define CAM_INITCALL(i, e) { #i, i, e }

#ifdef CONFIG_MACH_LGE
extern int lge_regulator_mode_change_init(void);
extern void lge_regulator_mode_change_exit(void);
extern int camera_class_init(void);
extern void camera_class_exit(void);
#endif
extern int cam_req_mgr_init(void);
extern void cam_req_mgr_exit(void);
extern int cam_sync_init(void);
extern void cam_sync_exit(void);
extern int cam_smmu_init_module(void);
extern void cam_smmu_exit_module(void);
extern int cam_cpas_dev_init_module(void);
extern void cam_cpas_dev_exit_module(void);
extern int cam_cdm_intf_init_module(void);
extern void cam_cdm_intf_exit_module(void);
extern int cam_hw_cdm_init_module(void);
extern void cam_hw_cdm_exit_module(void);
extern int cam_ife_csid17x_init_module(void);
extern void cam_ife_csid17x_exit_module(void);
extern int cam_ife_csid_lite_init_module(void);
extern void cam_ife_csid_lite_exit_module(void);
extern int cam_vfe_init_module(void);
extern void cam_vfe_exit_module(void);
extern int cam_isp_dev_init_module(void);
extern void cam_isp_dev_exit_module(void);
extern int cam_res_mgr_init(void);
extern void cam_res_mgr_exit(void);
extern int cam_cci_init_module(void);
extern void cam_cci_exit_module(void);
extern int cam_csiphy_init_module(void);
extern void cam_csiphy_exit_module(void);
extern int cam_actuator_driver_init(void);
extern void cam_actuator_driver_exit(void);
extern int cam_sensor_driver_init(void);
extern void cam_sensor_driver_exit(void);
extern int cam_eeprom_driver_init(void);
extern void cam_eeprom_driver_exit(void);
extern int cam_ois_driver_init(void);
extern void cam_ois_driver_exit(void);
extern int cam_flash_init_module(void);
extern void cam_flash_exit_module(void);
extern int cam_a5_init_module(void);
extern void cam_a5_exit_module(void);
extern int cam_ipe_init_module(void);
extern void cam_ipe_exit_module(void);
extern int cam_bps_init_module(void);
extern void cam_bps_exit_module(void);
extern int cam_icp_init_module(void);
extern void cam_icp_exit_module(void);
extern int cam_jpeg_enc_init_module(void);
extern void cam_jpeg_enc_exit_module(void);
extern int cam_jpeg_dma_init_module(void);
extern void cam_jpeg_dma_exit_module(void);
extern int cam_jpeg_dev_init_module(void);
extern void cam_jpeg_dev_exit_module(void);
extern int cam_fd_hw_init_module(void);
extern void cam_fd_hw_exit_module(void);
extern int cam_fd_dev_init_module(void);
extern void cam_fd_dev_exit_module(void);
extern int cam_lrme_hw_init_module(void);
extern void cam_lrme_hw_exit_module(void);
extern int cam_lrme_dev_init_module(void);
extern void cam_lrme_dev_exit_module(void);
extern int cam_custom_hw_sub_module_init(void);
extern void cam_custom_hw_sub_module_exit(void);
extern int cam_custom_csid_driver_init(void);
extern void cam_custom_csid_driver_exit(void);
extern int cam_custom_dev_init_module(void);
extern void cam_custom_dev_exit_module(void);
extern int cam_req_mgr_late_init(void);
extern int cam_cci_late_init(void);

static const struct camera_initcall camera_initcalls[] = {
#ifdef CONFIG_MACH_LGE
	CAM_INITCALL(lge_regulator_mode_change_init,
		lge_regulator_mode_change_exit),
	CAM_INITCALL(camera_class_init, camera_class_exit),
#endif
	CAM_INITCALL(cam_req_mgr_init, cam_req_mgr_exit),
	CAM_INITCALL(cam_sync_init, cam_sync_exit),
	CAM_INITCALL(cam_smmu_init_module, cam_smmu_exit_module),
	CAM_INITCALL(cam_cpas_dev_init_module, cam_cpas_dev_exit_module),
	CAM_INITCALL(cam_cdm_intf_init_module, cam_cdm_intf_exit_module),
	CAM_INITCALL(cam_hw_cdm_init_module, cam_hw_cdm_exit_module),
	CAM_INITCALL(cam_ife_csid17x_init_module, cam_ife_csid17x_exit_module),
	CAM_INITCALL(cam_ife_csid_lite_init_module,
		cam_ife_csid_lite_exit_module),
	CAM_INITCALL(cam_vfe_init_module, cam_vfe_exit_module),
	CAM_INITCALL(cam_isp_dev_init_module, cam_isp_dev_exit_module),
	CAM_INITCALL(cam_res_mgr_init, cam_res_mgr_exit),
	CAM_INITCALL(cam_cci_init_module, cam_cci_exit_module),
	CAM_INITCALL(cam_csiphy_init_module, cam_csiphy_exit_module),
	CAM_INITCALL(cam_actuator_driver_init, cam_actuator_driver_exit),
	CAM_INITCALL(cam_sensor_driver_init, cam_sensor_driver_exit),
	CAM_INITCALL(cam_eeprom_driver_init, cam_eeprom_driver_exit),
	CAM_INITCALL(cam_ois_driver_init, cam_ois_driver_exit),
	CAM_INITCALL(cam_flash_init_module, cam_flash_exit_module),
	CAM_INITCALL(cam_a5_init_module, cam_a5_exit_module),
	CAM_INITCALL(cam_ipe_init_module, cam_ipe_exit_module),
	CAM_INITCALL(cam_bps_init_module, cam_bps_exit_module),
	CAM_INITCALL(cam_icp_init_module, cam_icp_exit_module),
	CAM_INITCALL(cam_jpeg_enc_init_module, cam_jpeg_enc_exit_module),
	CAM_INITCALL(cam_jpeg_dma_init_module, cam_jpeg_dma_exit_module),
	CAM_INITCALL(cam_jpeg_dev_init_module, cam_jpeg_dev_exit_module),
	CAM_INITCALL(cam_fd_hw_init_module, cam_fd_hw_exit_module),
	CAM_INITCALL(cam_fd_dev_init_module, cam_fd_dev_exit_module),
	CAM_INITCALL(cam_lrme_hw_init_module, cam_lrme_hw_exit_module),
	CAM_INITCALL(cam_lrme_dev_init_module, cam_lrme_dev_exit_module),
	CAM_INITCALL(cam_custom_hw_sub_module_init,
		cam_custom_hw_sub_module_exit),
	CAM_INITCALL(cam_custom_csid_driver_init, cam_custom_csid_driver_exit),
	CAM_INITCALL(cam_custom_dev_init_module, cam_custom_dev_exit_module),
};

static void camera_unwind(int n)
{
	while (--n >= 0)
		camera_initcalls[n].exit();
}

static int __init camera_init(void)
{
	int i, rc;

	for (i = 0; i < ARRAY_SIZE(camera_initcalls); i++) {
		rc = camera_initcalls[i].init();
		if (rc) {
			pr_err("camera: %s failed: %d\n",
				camera_initcalls[i].name, rc);
			camera_unwind(i);
			return rc;
		}
	}

	wait_for_device_probe();

	/* cam_cci_late_init() fails when the CCI subdev has no devnode */
	rc = cam_req_mgr_late_init();
	if (rc)
		pr_err("camera: cam_req_mgr_late_init failed: %d\n", rc);

	rc = cam_cci_late_init();
	if (rc)
		pr_info("camera: cam_cci_late_init: %d (no CCI devnode)\n", rc);

	return 0;
}

static void __exit camera_exit(void)
{
	camera_unwind(ARRAY_SIZE(camera_initcalls));
}

module_init(camera_init);
module_exit(camera_exit);
MODULE_DESCRIPTION("MSM Spectra camera driver");
MODULE_LICENSE("GPL v2");
MODULE_IMPORT_NS(DMA_BUF);

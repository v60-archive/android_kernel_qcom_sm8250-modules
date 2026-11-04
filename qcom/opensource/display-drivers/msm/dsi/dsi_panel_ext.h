/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _DSI_PANEL_EXT_H_
#define _DSI_PANEL_EXT_H_

#include "dsi_panel.h"

#if IS_ENABLED(CONFIG_MACH_LGE)
/* dsi_panel_get(), after panel_lock is initialised */
void dsi_panel_ext_init(struct dsi_panel *panel);
/* dsi_panel_put() */
void dsi_panel_ext_put(struct dsi_panel *panel);
/* dsi_panel_enable(), after the on-command; panel_lock held */
void dsi_panel_ext_enable_locked(struct dsi_panel *panel);
/* dsi_panel_disable(), before the off-command; panel_lock held */
void dsi_panel_ext_disable_locked(struct dsi_panel *panel);
/* dsi_panel_set_backlight(): DBV stays at 0x6A9 while LHBM is lit */
bool dsi_lhbm_blocks_bl(struct dsi_panel *panel);
#else
static inline void dsi_panel_ext_init(struct dsi_panel *panel) {}
static inline void dsi_panel_ext_put(struct dsi_panel *panel) {}
static inline void dsi_panel_ext_enable_locked(struct dsi_panel *panel) {}
static inline void dsi_panel_ext_disable_locked(struct dsi_panel *panel) {}
static inline bool dsi_lhbm_blocks_bl(struct dsi_panel *panel)
{
	return false;
}
#endif

#endif /* _DSI_PANEL_EXT_H_ */

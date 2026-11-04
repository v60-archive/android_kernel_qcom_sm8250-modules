// SPDX-License-Identifier: GPL-2.0-only
/*
 * Panel colour manager, IRC and fingerprint local HBM, driven by
 * command sets in the panel DT node, with their /sys/class/panel
 * nodes.
 */

#include <linux/delay.h>
#include <linux/device.h>
#include <linux/slab.h>
#include <linux/sysfs.h>
#include <video/mipi_display.h>

#include "dsi_panel.h"
#include "dsi_parser.h"
#include "dsi_panel_ext.h"

/*
 * Fingerprint local HBM (the circle under the UDFPS sensor).
 * The DCS payloads are the panel-level lge,mdss-dsi-fp-lhbm-*
 * command sets; the HAL writes /sys/class/panel/brightness/fp_lhbm.
 */
enum dsi_lhbm_state {
	DSI_LHBM_OFF = 0,
	DSI_LHBM_ON,
	DSI_LHBM_READY,
	DSI_LHBM_EXIT,
	DSI_LHBM_SM_OFF = 10,
	DSI_LHBM_SM_ON,
	DSI_LHBM_FORCED_OFF = 20,
	DSI_LHBM_FORCED_ON,
	DSI_LHBM_FORCED_READY,
	DSI_LHBM_FORCED_EXIT,
};

enum {
	DSI_LHBM_CMD_READY,
	DSI_LHBM_CMD_EXIT,
	DSI_LHBM_CMD_ON,
	DSI_LHBM_CMD_OFF,
	DSI_LHBM_CMD_MAX,
};

static struct {
	struct dsi_panel *panel;
	struct dsi_panel_cmd_set cmds[DSI_LHBM_CMD_MAX];
	int mode;
	int old_mode;
	bool ready;
	bool pending;
} dsi_lhbm;

static bool dsi_lhbm_is_on(int mode)
{
	return mode == DSI_LHBM_ON || mode == DSI_LHBM_SM_ON ||
		mode == DSI_LHBM_FORCED_ON;
}

static bool dsi_lhbm_is_off(int mode)
{
	return mode == DSI_LHBM_OFF || mode == DSI_LHBM_SM_OFF ||
		mode == DSI_LHBM_FORCED_OFF;
}


bool dsi_lhbm_blocks_bl(struct dsi_panel *panel)
{
	if (dsi_lhbm.panel != panel)
		return false;

	if (dsi_lhbm.mode == DSI_LHBM_READY ||
	    dsi_lhbm_is_on(dsi_lhbm.mode))
		return true;

	return dsi_lhbm_is_off(dsi_lhbm.mode) && dsi_lhbm.ready;
}

/* a panel-level "lge,..." command set from the panel DT node */
struct dsi_cmd_prop {
	const char *cmd;
	const char *state;
};

static int dsi_panel_ext_parse_cmd(struct dsi_panel_cmd_set *cmd,
			    const struct dsi_cmd_prop *prop,
			    struct dsi_parser_utils *utils)
{
	const char *data, *state;
	u32 length = 0, packet_count = 0;
	int rc;

	data = utils->get_property(utils->data, prop->cmd, &length);
	if (!data)
		return -ENOTSUPP;

	rc = dsi_panel_get_cmd_pkt_count(data, length, &packet_count);
	if (rc)
		return rc;

	rc = dsi_panel_alloc_cmd_packets(cmd, packet_count);
	if (rc)
		return rc;

	rc = dsi_panel_create_cmd_packets(data, length, packet_count,
					  cmd->cmds);
	if (rc) {
		kfree(cmd->cmds);
		cmd->cmds = NULL;
		cmd->count = 0;
		return rc;
	}

	state = utils->get_property(utils->data, prop->state, NULL);
	cmd->state = (state && !strcmp(state, "dsi_hs_mode")) ?
		DSI_CMD_SET_STATE_HS : DSI_CMD_SET_STATE_LP;
	return 0;
}

static void dsi_panel_ext_free_cmds(struct dsi_panel_cmd_set *cmds, int n)
{
	int i;

	for (i = 0; i < n; i++) {
		dsi_panel_destroy_cmd_packets(&cmds[i]);
		dsi_panel_dealloc_cmd_packets(&cmds[i]);
		cmds[i].cmds = NULL;
		cmds[i].count = 0;
	}
}

static int dsi_panel_ext_parse_cmds(struct dsi_panel_cmd_set *cmds,
			     const struct dsi_cmd_prop *props, int n,
			     struct dsi_parser_utils *utils)
{
	int i;

	for (i = 0; i < n; i++) {
		if (dsi_panel_ext_parse_cmd(&cmds[i], &props[i], utils)) {
			DSI_ERR("%s missing\n", props[i].cmd);
			dsi_panel_ext_free_cmds(cmds, i);
			return -EINVAL;
		}
	}
	return 0;
}

/* dsi_panel_tx_cmd_set() for a set outside the per-mode cmd_sets[] */
static int dsi_panel_ext_tx(struct dsi_panel *panel,
			    struct dsi_panel_cmd_set *set, const char *name)
{
	struct dsi_cmd_desc *cmds = set->cmds;
	ssize_t len;
	int i;

	for (i = 0; i < set->count; i++, cmds++) {
		cmds->ctrl_flags = 0;
		if (set->state == DSI_CMD_SET_STATE_LP)
			cmds->msg.flags |= MIPI_DSI_MSG_USE_LPM;

		len = dsi_host_transfer_sub(panel->host, cmds);
		if (len < 0) {
			DSI_ERR("%s failed, rc=%zd\n", name, len);
			return len;
		}
		if (cmds->post_wait_ms)
			usleep_range(cmds->post_wait_ms * 1000,
				     (cmds->post_wait_ms * 1000) + 10);
	}

	return 0;
}

/* payload of packet @pos of a parsed set */
static u8 *dsi_panel_ext_payload(struct dsi_panel_cmd_set *set, int pos,
				  int len)
{
	if (pos >= set->count || set->cmds[pos].msg.tx_len < len)
		return NULL;
	return (u8 *)set->cmds[pos].msg.tx_buf;
}

/*
 * Colour manager and IRC.  Everything ending in _locked runs
 * with panel->panel_lock held.  A request made while the panel
 * is off is kept and applied by dsi_cm_reapply_locked() in
 * dsi_panel_enable(), as the panel on-command resets the DDIC to natural.
 */
enum {
	DSI_CM_SCREEN_NATURAL = 0,
	DSI_CM_SCREEN_CINEMA = 1,
	DSI_CM_SCREEN_VIVID = 4,
	DSI_CM_SCREEN_CUSTOM = 10,
};

enum {
	DSI_CM_NATURAL,
	DSI_CM_VIVID,
	DSI_CM_CINEMA,
	DSI_CM_SAT,
	DSI_CM_HUE,
	DSI_CM_SHA,
	DSI_CM_SAT_DEFAULT,
	DSI_CM_HUE_DEFAULT,
	DSI_CM_WB_DEFAULT,
	DSI_CM_DG,
	DSI_CM_DISP_CTRL,
	DSI_CM_IRC,
	DSI_CM_ACE_TUNE,
	DSI_CM_ACE_RESTORE,
	DSI_CM_VE_ON,
	DSI_CM_VE_OFF,
	DSI_CM_DAYLIGHT_ON,
	DSI_CM_DAYLIGHT_OFF,
	DSI_CM_MAX,
};


static const struct dsi_cmd_prop dsi_cm_props[DSI_CM_MAX] = {
	[DSI_CM_NATURAL] = { "lge,mdss-dsi-cm-natural",
		"lge,mdss-dsi-cm-natural-state" },
	[DSI_CM_VIVID] = { "lge,mdss-dsi-cm-vivid",
		"lge,mdss-dsi-cm-vivid-state" },
	[DSI_CM_CINEMA] = { "lge,mdss-dsi-cm-cinema",
		"lge,mdss-dsi-cm-cinema-state" },
	[DSI_CM_SAT] = { "lge,mdss-dsi-saturation-command",
		"lge,mdss-dsi-saturation-command-state" },
	[DSI_CM_HUE] = { "lge,mdss-dsi-hue-command",
		"lge,mdss-dsi-hue-command-state" },
	[DSI_CM_SHA] = { "lge,mdss-dsi-sharpness-command",
		"lge,mdss-dsi-sharpness-command-state" },
	/* the _DEFAULT copies keep the DT payload; the ones above get patched */
	[DSI_CM_SAT_DEFAULT] = { "lge,mdss-dsi-saturation-command",
		"lge,mdss-dsi-saturation-command-state" },
	[DSI_CM_HUE_DEFAULT] = { "lge,mdss-dsi-hue-command",
		"lge,mdss-dsi-hue-command-state" },
	[DSI_CM_WB_DEFAULT] = { "lge,mdss-dsi-wb-default-command",
		"lge,mdss-dsi-wb-default-command-state" },
	[DSI_CM_DG] = { "lge,digital-gamma-cmds-dummy",
		"lge,digital-gamma-cmds-dummy-state" },
	[DSI_CM_DISP_CTRL] = { "lge,mdss-dsi-disp-ctrl-command-1",
		"lge,mdss-dsi-disp-ctrl-command-1-state" },
	[DSI_CM_IRC] = { "lge,mdss-dsi-irc-command",
		"lge,mdss-dsi-irc-command-state" },
	[DSI_CM_ACE_TUNE] = { "lge,mdss-dsi-ace-tune-command",
		"lge,mdss-dsi-ace-command-state" },
	[DSI_CM_ACE_RESTORE] = { "lge,mdss-dsi-ace-restore-command",
		"lge,mdss-dsi-ace-command-state" },
	[DSI_CM_VE_ON] = { "lge,mdss-dsi-ve-on-command",
		"lge,mdss-dsi-ve-on-command-state" },
	[DSI_CM_VE_OFF] = { "lge,mdss-dsi-ve-off-command",
		"lge,mdss-dsi-ve-off-command-state" },
	[DSI_CM_DAYLIGHT_ON] = { "lge,mdss-dsi-daylight-on-command",
		"lge,mdss-dsi-daylight-on-command-state" },
	[DSI_CM_DAYLIGHT_OFF] = { "lge,mdss-dsi-daylight-off-command",
		"lge,mdss-dsi-daylight-off-command-state" },
};

static struct {
	struct dsi_panel *panel;
	struct dsi_panel_cmd_set cmds[DSI_CM_MAX];
	bool use_irc, use_ace;
	int screen_mode;
	int sat, hue, sha, color_filter;	/* screen_tune */
	int preset, red, green, blue;		/* rgb_tune */
	int hdr_mode;
	int daylight;
	bool cm_status, dgc_status, sharp_status;
	bool irc_off;
	bool irc_req_off;	/* last irc_brighter request */
	bool ace_hdr, ve_hdr;
} dsi_cm;

static int dsi_cm_tx(struct dsi_panel *panel, int idx)
{
	return dsi_panel_ext_tx(panel, &dsi_cm.cmds[idx], dsi_cm_props[idx].cmd);
}


static void dsi_cm_disp_ctrl_locked(struct dsi_panel *panel)
{
	u8 *p = dsi_panel_ext_payload(&dsi_cm.cmds[DSI_CM_DISP_CTRL], 1, 2);

	if (!p)
		return;

	p[1] = (dsi_cm.cm_status << 2) | (dsi_cm.dgc_status << 7) |
		(dsi_cm.sharp_status << 6);
	dsi_cm_tx(panel, DSI_CM_DISP_CTRL);
}

/* SW43103 digital gamma steps */
#define DSI_CM_DG_PRESETS	35
static const int dsi_cm_rgb_preset[5][3] = {
	{12,  1, 23},
	{ 6,  1, 17},
	{ 0,  1, 11},
	{ 0,  7, 11},
	{ 0, 13, 11}
};

static const u8 dsi_cm_dg_ctrl1[DSI_CM_DG_PRESETS][3] = {
	[0 ... 13] = {0x03, 0x05, 0xAF},
	[14 ... 33] = {0x03, 0x05, 0xAB},
	[34] = {0x03, 0x05, 0x6B},
};

static const u8 dsi_cm_dg_ctrl2[DSI_CM_DG_PRESETS][9] = {
	{0x00, 0xFF, 0x94, 0x1F, 0xAE, 0x37, 0xAE, 0x1F, 0x94},
	{0x00, 0xFB, 0x94, 0x1E, 0xAD, 0x35, 0xAB, 0x1C, 0x90},
	{0x00, 0xF8, 0x94, 0x1E, 0xAC, 0x34, 0xAA, 0x1A, 0x8E},
	{0x00, 0xF5, 0x93, 0x1D, 0xAA, 0x31, 0xA8, 0x17, 0x8B},
	{0x00, 0xF2, 0x93, 0x1C, 0xA8, 0x30, 0xA5, 0x15, 0x88},
	{0x00, 0xF0, 0x93, 0x1C, 0xA8, 0x2F, 0xA4, 0x14, 0x87},
	{0x00, 0xEC, 0x92, 0x1A, 0xA6, 0x2D, 0xA1, 0x10, 0x83},
	{0x00, 0xE9, 0x92, 0x19, 0xA5, 0x2B, 0x9F, 0x0D, 0x80},
	{0x00, 0xE6, 0x90, 0x18, 0xA4, 0x2A, 0x9D, 0x0B, 0x7D},
	{0x00, 0xE3, 0x90, 0x17, 0xA3, 0x27, 0x9B, 0x09, 0x7A},
	{0x00, 0xE0, 0x90, 0x17, 0xA2, 0x26, 0x9A, 0x07, 0x78},
	{0x00, 0xDD, 0x8F, 0x16, 0x9F, 0x24, 0x97, 0x04, 0x75},
	{0x00, 0xDA, 0x8F, 0x15, 0x9E, 0x23, 0x95, 0x02, 0x72},
	{0x00, 0xD7, 0x8E, 0x14, 0x9D, 0x21, 0x93, 0x00, 0x70},
	{0x00, 0xD4, 0x8E, 0x14, 0x9C, 0x20, 0x91, 0xFE, 0x6D},
	{0x00, 0xD1, 0x8E, 0x13, 0x9B, 0x1D, 0x8F, 0xFB, 0x6A},
	{0x00, 0xCE, 0x8D, 0x11, 0x9A, 0x1C, 0x8D, 0xF8, 0x68},
	{0x00, 0xCB, 0x8D, 0x10, 0x99, 0x1A, 0x8B, 0xF6, 0x65},
	{0x00, 0xC9, 0x8D, 0x10, 0x98, 0x19, 0x8A, 0xF4, 0x63},
	{0x00, 0xC6, 0x8C, 0x0F, 0x96, 0x18, 0x87, 0xF2, 0x61},
	{0x00, 0xC3, 0x8C, 0x0E, 0x95, 0x16, 0x85, 0xF0, 0x5E},
	{0x00, 0xC0, 0x8C, 0x0E, 0x94, 0x15, 0x84, 0xEE, 0x5C},
	{0x00, 0xBD, 0x8B, 0x0D, 0x92, 0x12, 0x82, 0xEB, 0x59},
	{0x00, 0xBA, 0x8B, 0x0C, 0x91, 0x11, 0x80, 0xE9, 0x56},
	{0x00, 0xB6, 0x8A, 0x0B, 0x90, 0x0F, 0x7D, 0xE6, 0x53},
	{0x00, 0xB3, 0x8A, 0x0A, 0x8F, 0x0D, 0x7B, 0xE4, 0x50},
	{0x00, 0xB0, 0x89, 0x0A, 0x8E, 0x0C, 0x7A, 0xE2, 0x4D},
	{0x00, 0xAD, 0x88, 0x09, 0x8B, 0x0A, 0x77, 0xDF, 0x4A},
	{0x00, 0xAA, 0x88, 0x07, 0x8A, 0x09, 0x75, 0xDC, 0x47},
	{0x00, 0xA7, 0x87, 0x06, 0x89, 0x06, 0x73, 0xDA, 0x45},
	{0x00, 0xA4, 0x87, 0x06, 0x88, 0x05, 0x71, 0xD8, 0x42},
	{0x00, 0xA1, 0x87, 0x05, 0x87, 0x03, 0x6F, 0xD5, 0x3F},
	{0x00, 0x9E, 0x86, 0x04, 0x86, 0x02, 0x6D, 0xD3, 0x3D},
	{0x00, 0x9B, 0x86, 0x03, 0x85, 0x00, 0x6B, 0xD1, 0x3A},
	{0x00, 0x98, 0x86, 0x03, 0x83, 0xFF, 0x69, 0xCF, 0x38}
};


static void dsi_cm_custom_rgb_locked(struct dsi_panel *panel)
{
	struct dsi_panel_cmd_set *dg = &dsi_cm.cmds[DSI_CM_DG];
	const int *pre = dsi_cm_rgb_preset[dsi_cm.preset];
	u8 *ctl1 = dsi_panel_ext_payload(dg, 1, 11);
	u8 *ctl2 = dsi_panel_ext_payload(dg, 2, 28);
	int idx[3], c, i;

	if (!ctl1 || !ctl2)
		return;

	for (c = 0; c < 3; c++) {
		int step = 0;

		if (dsi_cm.screen_mode != DSI_CM_SCREEN_NATURAL)
			step = c == 0 ? dsi_cm.red :
				c == 1 ? dsi_cm.green : dsi_cm.blue;
		idx[c] = clamp(pre[c] + step, 0, DSI_CM_DG_PRESETS - 1);
		for (i = 0; i < 3; i++)
			ctl1[2 + 3 * c + i] = dsi_cm_dg_ctrl1[idx[c]][i];
		for (i = 0; i < 9; i++)
			ctl2[1 + 9 * c + i] = dsi_cm_dg_ctrl2[idx[c]][i];
	}

	dsi_cm_tx(panel, DSI_CM_DG);
}

/* SW43103 saturation, hue and sharpness steps */
static const u8 dsi_cm_sat_ctrl[5][12] = {
	{0x29, 0x21, 0x21, 0x2B, 0x28, 0x29, 0x2A, 0x2A, 0x2A, 0x21, 0x29, 0x27},
	{0x2F, 0x27, 0x27, 0x31, 0x2E, 0x2F, 0x30, 0x30, 0x30, 0x27, 0x2F, 0x2D},
	{0x35, 0x2D, 0x2D, 0x37, 0x34, 0x35, 0x36, 0x36, 0x36, 0x2D, 0x35, 0x33},
	{0x3B, 0x33, 0x33, 0x3D, 0x3A, 0x3B, 0x3C, 0x3C, 0x3C, 0x33, 0x3B, 0x39},
	{0x41, 0x39, 0x39, 0x43, 0x40, 0x41, 0x42, 0x42, 0x42, 0x39, 0x41, 0x3F}
};

static const u8 dsi_cm_hue_ctrl[5][12] = {
	{0x70, 0x4A, 0x6B, 0x85, 0x55, 0x60, 0x86, 0x80, 0x80, 0x80, 0x73, 0x62},
	{0x78, 0x52, 0x73, 0x8D, 0x5D, 0x68, 0x8E, 0x88, 0x88, 0x88, 0x7B, 0x6A},
	{0x80, 0x5A, 0x7B, 0x95, 0x65, 0x70, 0x96, 0x90, 0x90, 0x90, 0x83, 0x72},
	{0x88, 0x62, 0x83, 0x9D, 0x6D, 0x78, 0x9E, 0x98, 0x98, 0x98, 0x8B, 0x7A},
	{0x90, 0x6A, 0x8B, 0xA5, 0x75, 0x80, 0xA6, 0xA0, 0xA0, 0xA0, 0x93, 0x82}
};

static const u8 dsi_cm_sha_ctrl[5][11] = {
	{0x89, 0x01, 0x01, 0x88, 0x24, 0x68, 0x22, 0x20, 0x04, 0x00, 0x00},
	{0x89, 0x0F, 0x0F, 0x88, 0x24, 0x68, 0x22, 0x20, 0x04, 0x00, 0x00},
	{0x89, 0x1F, 0x1F, 0x88, 0x24, 0x68, 0x22, 0x20, 0x04, 0x00, 0x00},
	{0x89, 0x2F, 0x2F, 0x88, 0x24, 0x68, 0x22, 0x20, 0x04, 0x00, 0x00},
	{0x89, 0x2F, 0x3F, 0x88, 0x24, 0x68, 0x22, 0x20, 0x04, 0x00, 0x00}
};


static void dsi_cm_screen_tune_locked(struct dsi_panel *panel)
{
	u8 *sat = dsi_panel_ext_payload(&dsi_cm.cmds[DSI_CM_SAT], 1, 13);
	u8 *hue = dsi_panel_ext_payload(&dsi_cm.cmds[DSI_CM_HUE], 1, 13);
	u8 *sha = dsi_panel_ext_payload(&dsi_cm.cmds[DSI_CM_SHA], 1, 12);

	if (!sat || !hue || !sha)
		return;

	memcpy(sat + 1, dsi_cm_sat_ctrl[dsi_cm.sat], 12);
	memcpy(hue + 1, dsi_cm_hue_ctrl[dsi_cm.hue], 12);
	memcpy(sha + 1, dsi_cm_sha_ctrl[dsi_cm.sha], 11);

	dsi_cm_tx(panel, DSI_CM_SAT);
	dsi_cm_tx(panel, DSI_CM_HUE);
	dsi_cm_tx(panel, DSI_CM_SHA);
}


static void dsi_cm_screen_mode_locked(struct dsi_panel *panel)
{

	dsi_cm.dgc_status = true;
	dsi_cm.sharp_status = false;

	switch (dsi_cm.screen_mode) {
	case DSI_CM_SCREEN_NATURAL:
		dsi_cm_tx(panel, DSI_CM_NATURAL);
		dsi_cm_custom_rgb_locked(panel);
		break;
	case DSI_CM_SCREEN_VIVID:
		dsi_cm_tx(panel, DSI_CM_VIVID);
		break;
	case DSI_CM_SCREEN_CINEMA:
		dsi_cm_tx(panel, DSI_CM_CINEMA);
		break;
	case DSI_CM_SCREEN_CUSTOM:
		dsi_cm.sharp_status = true;
		dsi_cm_screen_tune_locked(panel);
		dsi_cm_custom_rgb_locked(panel);
		break;
	default:
		dsi_cm_tx(panel, DSI_CM_SAT_DEFAULT);
		dsi_cm_tx(panel, DSI_CM_HUE_DEFAULT);
		dsi_cm_tx(panel, DSI_CM_WB_DEFAULT);
		break;
	}

	dsi_cm_disp_ctrl_locked(panel);
}


static void dsi_cm_resend_bl_locked(struct dsi_panel *panel)
{
	if (panel->bl_config.bl_level)
		dsi_panel_set_backlight(panel, panel->bl_config.bl_level);
}


static void dsi_cm_irc_locked(struct dsi_panel *panel, bool hbm, bool off)
{
	u8 *p;

	if (dsi_cm.use_irc && dsi_cm.irc_off != off) {
		p = dsi_panel_ext_payload(&dsi_cm.cmds[DSI_CM_IRC], 1, 2);
		if (p) {
			p[1] = off ? 0x60 : 0x61;
			dsi_cm_tx(panel, DSI_CM_IRC);
		}
	}
	dsi_cm.irc_off = off;

	if (hbm && dsi_cm.use_ace) {
		if (off) {
			dsi_cm.ace_hdr = true;
			dsi_cm_tx(panel, DSI_CM_ACE_TUNE);
		} else {
			dsi_cm.ace_hdr = false;
			dsi_cm_tx(panel, DSI_CM_ACE_RESTORE);
			dsi_cm_screen_mode_locked(panel);
		}
	}
}


static void dsi_cm_hdr_mode_locked(struct dsi_panel *panel)
{
	bool hdr = dsi_cm.hdr_mode > 0;

	if (hdr) {
		dsi_cm.cm_status = false;
		dsi_cm.dgc_status = false;
	} else {
		dsi_cm.cm_status = true;
	}

	if (dsi_cm.use_irc)
		dsi_cm_irc_locked(panel, false, hdr);

	if (hdr)
		dsi_cm_disp_ctrl_locked(panel);
	else
		dsi_cm_screen_mode_locked(panel);

	dsi_cm_resend_bl_locked(panel);
}


static void dsi_cm_daylight_locked(struct dsi_panel *panel)
{
	dsi_cm_tx(panel, dsi_cm.daylight ? DSI_CM_DAYLIGHT_ON :
		     DSI_CM_DAYLIGHT_OFF);

	if (dsi_cm.use_irc)
		dsi_cm_irc_locked(panel, false, dsi_cm.hdr_mode > 0);

	dsi_cm_resend_bl_locked(panel);
}


static void dsi_cm_ve_locked(struct dsi_panel *panel)
{
	if (dsi_cm.ve_hdr || dsi_cm.ace_hdr) {
		dsi_cm_tx(panel, DSI_CM_VE_ON);
	} else {
		dsi_cm_tx(panel, DSI_CM_VE_OFF);
		dsi_cm_screen_mode_locked(panel);
	}

	dsi_cm_resend_bl_locked(panel);
}

/* colour state for whatever the panel shows when nothing else overrides */
static void dsi_cm_restore_locked(struct dsi_panel *panel)
{
	if (dsi_cm.panel != panel)
		return;

	if (dsi_cm.hdr_mode > 0)
		dsi_cm_disp_ctrl_locked(panel);
	else
		dsi_cm_screen_mode_locked(panel);
}

/*
 * dsi_panel_enable(): the on-command leaves the DDIC in natural mode with
 * IRC on; bring back the requested state.
 */
static void dsi_cm_reapply_locked(struct dsi_panel *panel)
{
	if (dsi_cm.panel != panel)
		return;

	dsi_cm.irc_off = false;
	dsi_cm.ace_hdr = false;

	if (dsi_cm.daylight)
		dsi_cm_tx(panel, DSI_CM_DAYLIGHT_ON);

	if (dsi_cm.hdr_mode > 0)
		dsi_cm_hdr_mode_locked(panel);
	else if (dsi_cm.screen_mode != DSI_CM_SCREEN_NATURAL ||
		 dsi_cm.preset != 2)
		dsi_cm_screen_mode_locked(panel);

	if (dsi_cm.ve_hdr)
		dsi_cm_ve_locked(panel);

	if (dsi_cm.irc_req_off)
		dsi_cm_irc_locked(panel, true, true);
}

/*
 * sysfs store handlers.  The state is always stored; the DCS go out only
 * while the panel is on (otherwise at the next dsi_panel_enable()).
 */
#define DSI_CM_OP(_name, _body)					\
static int dsi_cm_##_name(struct dsi_panel *panel, int v)		\
{									\
	if (dsi_cm.panel != panel)					\
		return -ENODEV;						\
									\
	mutex_lock(&panel->panel_lock);					\
	_body;								\
	mutex_unlock(&panel->panel_lock);				\
	return 0;							\
}

DSI_CM_OP(set_screen_mode, ({
	dsi_cm.screen_mode = v;
	if (panel->panel_initialized && dsi_cm.hdr_mode <= 0)
		dsi_cm_screen_mode_locked(panel);
}))

DSI_CM_OP(set_hdr_mode, ({
	dsi_cm.hdr_mode = v;
	if (panel->panel_initialized)
		dsi_cm_hdr_mode_locked(panel);
}))

DSI_CM_OP(set_irc_brighter, ({
	dsi_cm.irc_req_off = v == 1;
	if (panel->panel_initialized &&
	    (dsi_cm.use_irc || dsi_cm.use_ace))
		dsi_cm_irc_locked(panel, true, dsi_cm.irc_req_off);
}))

DSI_CM_OP(set_daylight_mode, ({
	dsi_cm.daylight = v;
	if (panel->panel_initialized)
		dsi_cm_daylight_locked(panel);
}))

DSI_CM_OP(set_video_enhancement, ({
	dsi_cm.ve_hdr = v > 0;
	if (panel->panel_initialized)
		dsi_cm_ve_locked(panel);
}))


static int dsi_cm_set_screen_tune(struct dsi_panel *panel, int sat,
				     int hue, int sha, int cf)
{
	if (dsi_cm.panel != panel)
		return -ENODEV;

	mutex_lock(&panel->panel_lock);
	dsi_cm.sat = clamp(abs(sat), 0, 4);
	dsi_cm.hue = clamp(abs(hue), 0, 4);
	dsi_cm.sha = clamp(abs(sha), 0, 4);
	dsi_cm.color_filter = abs(cf);
	if (panel->panel_initialized && dsi_cm.hdr_mode <= 0 &&
	    dsi_cm.screen_mode == DSI_CM_SCREEN_CUSTOM) {
		dsi_cm_screen_tune_locked(panel);
		dsi_cm.sharp_status = true;
		dsi_cm_disp_ctrl_locked(panel);
	}
	mutex_unlock(&panel->panel_lock);
	return 0;
}

static int dsi_cm_set_rgb_tune(struct dsi_panel *panel, int preset,
				  int red, int green, int blue)
{
	if (dsi_cm.panel != panel)
		return -ENODEV;

	mutex_lock(&panel->panel_lock);
	dsi_cm.preset = clamp(preset, 0, 4);
	dsi_cm.red = abs(red);
	dsi_cm.green = abs(green);
	dsi_cm.blue = abs(blue);
	if (panel->panel_initialized && dsi_cm.hdr_mode <= 0 &&
	    (dsi_cm.screen_mode == DSI_CM_SCREEN_NATURAL ||
	     dsi_cm.screen_mode == DSI_CM_SCREEN_CUSTOM)) {
		dsi_cm.cm_status = true;
		dsi_cm.dgc_status = true;
		dsi_cm_custom_rgb_locked(panel);
		dsi_cm_disp_ctrl_locked(panel);
	}
	mutex_unlock(&panel->panel_lock);
	return 0;
}

static void dsi_cm_init(struct dsi_panel *panel)
{
	struct dsi_parser_utils *utils = &panel->utils;

	if (dsi_cm.panel ||
	    !utils->read_bool(utils->data, "lge,use-color-manager-oled"))
		return;

	if (dsi_panel_ext_parse_cmds(dsi_cm.cmds, dsi_cm_props, DSI_CM_MAX,
			      utils))
		return;

	dsi_cm.use_irc = utils->read_bool(utils->data, "lge,use-irc-ctrl");
	dsi_cm.use_ace = utils->read_bool(utils->data, "lge,use-ace-ctrl");
	/* = panel on-command "53 84": natural, CM_EN | GM_EN */
	dsi_cm.screen_mode = DSI_CM_SCREEN_NATURAL;
	dsi_cm.preset = 2;
	dsi_cm.cm_status = true;
	dsi_cm.dgc_status = true;
	dsi_cm.panel = panel;
}

static const struct dsi_cmd_prop dsi_lhbm_props[DSI_LHBM_CMD_MAX] = {
	[DSI_LHBM_CMD_READY] = { "lge,mdss-dsi-fp-lhbm-ready-command",
		"lge,mdss-dsi-fp-lhbm-ready-command-state" },
	[DSI_LHBM_CMD_EXIT] = { "lge,mdss-dsi-fp-lhbm-exit-command",
		"lge,mdss-dsi-fp-lhbm-exit-command-state" },
	[DSI_LHBM_CMD_ON] = { "lge,mdss-dsi-fp-lhbm-on-command",
		"lge,mdss-dsi-fp-lhbm-on-command-state" },
	[DSI_LHBM_CMD_OFF] = { "lge,mdss-dsi-fp-lhbm-off-command",
		"lge,mdss-dsi-fp-lhbm-off-command-state" },
};

static int dsi_lhbm_tx(struct dsi_panel *panel, int idx)
{
	return dsi_panel_ext_tx(panel, &dsi_lhbm.cmds[idx],
			 dsi_lhbm_props[idx].cmd);
}


static void dsi_lhbm_apply_locked(struct dsi_panel *panel, int mode)
{
	dsi_lhbm.mode = mode;
	if (mode == dsi_lhbm.old_mode)
		return;

	if (mode == DSI_LHBM_READY) {
		dsi_lhbm.ready = true;
		dsi_lhbm_tx(panel, DSI_LHBM_CMD_READY);
	} else if (dsi_lhbm_is_on(mode)) {
		dsi_lhbm_tx(panel, DSI_LHBM_CMD_ON);
	} else if (dsi_lhbm_is_off(mode)) {
		dsi_lhbm_tx(panel, DSI_LHBM_CMD_OFF);
		if (!dsi_lhbm.ready)
			dsi_panel_set_backlight(panel, panel->bl_config.bl_level);
	} else if (mode == DSI_LHBM_EXIT ||
		   mode == DSI_LHBM_FORCED_EXIT) {
		dsi_lhbm.ready = false;
		dsi_panel_set_backlight(panel, panel->bl_config.bl_level);
		dsi_lhbm_tx(panel, DSI_LHBM_CMD_OFF);
		dsi_lhbm_tx(panel, DSI_LHBM_CMD_EXIT);
		/* READY/EXIT clobber 0x53 */
		dsi_cm_restore_locked(panel);
	} else {
		return;
	}

	dsi_lhbm.old_mode = mode;
}


static int dsi_lhbm_set(struct dsi_panel *panel, int mode)
{
	int retry;

	if (dsi_lhbm.panel != panel)
		return -ENODEV;

	for (retry = 0; ; retry++) {
		mutex_lock(&panel->panel_lock);
		if (panel->panel_initialized)
			break;

		dsi_lhbm.mode = mode;
		/* the panel is off: nothing is lit, disable already exited */
		if (!dsi_lhbm_is_on(mode) && mode != DSI_LHBM_READY) {
			dsi_lhbm.pending = false;
			mutex_unlock(&panel->panel_lock);
			return 0;
		}
		if (retry >= 40) {
			dsi_lhbm.pending = true;
			mutex_unlock(&panel->panel_lock);
			DSI_ERR("lhbm: panel off, mode %d deferred\n",
			       mode);
			return -EBUSY;
		}
		mutex_unlock(&panel->panel_lock);
		msleep(10);
	}

	dsi_lhbm.pending = false;
	dsi_lhbm_apply_locked(panel, mode);
	mutex_unlock(&panel->panel_lock);
	return 0;
}

static void dsi_lhbm_init(struct dsi_panel *panel)
{
	struct dsi_parser_utils *utils = &panel->utils;

	if (dsi_lhbm.panel ||
	    !utils->read_bool(utils->data, "lge,use-fp-lhbm"))
		return;

	if (dsi_panel_ext_parse_cmds(dsi_lhbm.cmds, dsi_lhbm_props,
			      DSI_LHBM_CMD_MAX, utils))
		return;

	dsi_lhbm.panel = panel;
	dsi_lhbm.mode = DSI_LHBM_EXIT;
	dsi_lhbm.old_mode = DSI_LHBM_EXIT;
}


/*
 * /sys/class/panel: img_tune/ holds the colour nodes, brightness/ the IRC
 * and LHBM ones.  Users: the LiveDisplay HAL (screen_mode,
 * hdr_mode, irc_brighter), the fingerprint HAL (fp_lhbm) and the chown/chmod
 * in the vendor init rc files, which run at init, after the panel probe.
 * The HAL registers IDisplayModes, IColorEnhancement and
 * ISunlightEnhancement only if their node exists, but the vendor VINTF
 * manifest declares all of them, so system_server waits forever without a
 * node.  The nodes are therefore created for a panel with these features
 * even if a command set is missing; stores then fail with -ENODEV.
 */
static struct class *dsi_panel_ext_class;
static struct device *ext_img_tune_dev;
static struct device *ext_brightness_dev;

#define DSI_PANEL_EXT_INT_ATTR(_name, _val, _set)			\
static ssize_t _name##_show(struct device *dev,				\
			    struct device_attribute *attr, char *buf)	\
{									\
	struct dsi_panel *panel = dev_get_drvdata(dev);			\
	int v;								\
									\
	mutex_lock(&panel->panel_lock);					\
	v = (_val);							\
	mutex_unlock(&panel->panel_lock);				\
	return sysfs_emit(buf, "%d\n", v);				\
}									\
static ssize_t _name##_store(struct device *dev,			\
			     struct device_attribute *attr,		\
			     const char *buf, size_t size)		\
{									\
	struct dsi_panel *panel = dev_get_drvdata(dev);			\
	int v, rc;							\
									\
	if (sscanf(buf, "%d", &v) != 1)					\
		return -EINVAL;						\
									\
	rc = _set(panel, v);						\
	return rc ? rc : size;						\
}									\
static DEVICE_ATTR(_name, 0664, _name##_show, _name##_store)

#define DSI_PANEL_EXT_QUAD_ATTR(_name, _a, _b, _c, _d, _set)		\
static ssize_t _name##_show(struct device *dev,				\
			    struct device_attribute *attr, char *buf)	\
{									\
	struct dsi_panel *panel = dev_get_drvdata(dev);			\
	int v[4];							\
									\
	mutex_lock(&panel->panel_lock);					\
	v[0] = (_a);							\
	v[1] = (_b);							\
	v[2] = (_c);							\
	v[3] = (_d);							\
	mutex_unlock(&panel->panel_lock);				\
	return sysfs_emit(buf, "%d %d %d %d \n", v[0], v[1], v[2], v[3]);\
}									\
static ssize_t _name##_store(struct device *dev,			\
			     struct device_attribute *attr,		\
			     const char *buf, size_t size)		\
{									\
	struct dsi_panel *panel = dev_get_drvdata(dev);			\
	int v[4], rc;							\
									\
	if (sscanf(buf, "%d %d %d %d", &v[0], &v[1], &v[2], &v[3]) != 4)\
		return -EINVAL;						\
									\
	rc = _set(panel, v[0], v[1], v[2], v[3]);			\
	return rc ? rc : size;						\
}									\
static DEVICE_ATTR(_name, 0664, _name##_show, _name##_store)

DSI_PANEL_EXT_INT_ATTR(screen_mode, dsi_cm.screen_mode,
		      dsi_cm_set_screen_mode);
DSI_PANEL_EXT_INT_ATTR(hdr_mode, dsi_cm.hdr_mode, dsi_cm_set_hdr_mode);
DSI_PANEL_EXT_INT_ATTR(daylight_mode, dsi_cm.daylight,
		      dsi_cm_set_daylight_mode);
DSI_PANEL_EXT_INT_ATTR(video_enhancement, dsi_cm.ve_hdr,
		      dsi_cm_set_video_enhancement);
DSI_PANEL_EXT_QUAD_ATTR(screen_tune, dsi_cm.sat, dsi_cm.hue,
		       dsi_cm.sha, dsi_cm.color_filter,
		       dsi_cm_set_screen_tune);
DSI_PANEL_EXT_QUAD_ATTR(rgb_tune, dsi_cm.preset, dsi_cm.red,
		       dsi_cm.green, dsi_cm.blue,
		       dsi_cm_set_rgb_tune);

DSI_PANEL_EXT_INT_ATTR(irc_brighter, dsi_cm.irc_off,
		      dsi_cm_set_irc_brighter);
DSI_PANEL_EXT_INT_ATTR(fp_lhbm, dsi_lhbm.mode, dsi_lhbm_set);

static ssize_t irc_support_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	return sysfs_emit(buf, "%d\n", dsi_cm.use_irc || dsi_cm.use_ace);
}
static DEVICE_ATTR_RO(irc_support);

static struct attribute *img_tune_attrs[] = {
	&dev_attr_screen_mode.attr,
	&dev_attr_screen_tune.attr,
	&dev_attr_rgb_tune.attr,
	&dev_attr_hdr_mode.attr,
	&dev_attr_daylight_mode.attr,
	&dev_attr_video_enhancement.attr,
	NULL,
};
ATTRIBUTE_GROUPS(img_tune);

static struct attribute *brightness_attrs[] = {
	&dev_attr_irc_brighter.attr,
	&dev_attr_irc_support.attr,
	&dev_attr_fp_lhbm.attr,
	NULL,
};
ATTRIBUTE_GROUPS(brightness);

static void dsi_panel_ext_sysfs_init(struct dsi_panel *panel)
{
	struct device *dev;

	if (ext_img_tune_dev || ext_brightness_dev)
		return;

	if (!dsi_panel_ext_class) {
		dsi_panel_ext_class = class_create(THIS_MODULE, "panel");
		if (IS_ERR(dsi_panel_ext_class)) {
			DSI_ERR("panel-ext: class_create failed %ld\n",
				PTR_ERR(dsi_panel_ext_class));
			dsi_panel_ext_class = NULL;
			return;
		}
	}

	dev = device_create_with_groups(dsi_panel_ext_class, NULL, 0, panel,
					img_tune_groups, "img_tune");
	if (IS_ERR(dev))
		DSI_ERR("panel-ext: img_tune failed %ld\n", PTR_ERR(dev));
	else
		ext_img_tune_dev = dev;

	dev = device_create_with_groups(dsi_panel_ext_class, NULL, 0, panel,
					brightness_groups, "brightness");
	if (IS_ERR(dev))
		DSI_ERR("panel-ext: brightness failed %ld\n", PTR_ERR(dev));
	else
		ext_brightness_dev = dev;
}

void dsi_panel_ext_init(struct dsi_panel *panel)
{
	struct dsi_parser_utils *utils = &panel->utils;

	if (!utils->read_bool(utils->data, "lge,use-color-manager-oled") &&
	    !utils->read_bool(utils->data, "lge,use-fp-lhbm"))
		return;

	dsi_cm_init(panel);
	dsi_lhbm_init(panel);
	dsi_panel_ext_sysfs_init(panel);
}

void dsi_panel_ext_put(struct dsi_panel *panel)
{
	if (ext_img_tune_dev && dev_get_drvdata(ext_img_tune_dev) == panel) {
		device_unregister(ext_img_tune_dev);
		ext_img_tune_dev = NULL;
	}
	if (ext_brightness_dev &&
	    dev_get_drvdata(ext_brightness_dev) == panel) {
		device_unregister(ext_brightness_dev);
		ext_brightness_dev = NULL;
	}

	if (dsi_cm.panel == panel) {
		dsi_panel_ext_free_cmds(dsi_cm.cmds, DSI_CM_MAX);
		memset(&dsi_cm, 0, sizeof(dsi_cm));
	}
	if (dsi_lhbm.panel == panel) {
		dsi_panel_ext_free_cmds(dsi_lhbm.cmds, DSI_LHBM_CMD_MAX);
		memset(&dsi_lhbm, 0, sizeof(dsi_lhbm));
	}
}

void dsi_panel_ext_enable_locked(struct dsi_panel *panel)
{

	dsi_cm_reapply_locked(panel);


	if (dsi_lhbm.panel == panel && dsi_lhbm.pending) {
		dsi_lhbm.pending = false;
		dsi_lhbm_apply_locked(panel, dsi_lhbm.mode);
	}
}

void dsi_panel_ext_disable_locked(struct dsi_panel *panel)
{

	if (dsi_lhbm.panel == panel &&
	    (dsi_lhbm.ready || dsi_lhbm_is_on(dsi_lhbm.old_mode)))
		dsi_lhbm_apply_locked(panel, DSI_LHBM_EXIT);
}

// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2019 MediaTek Inc.
 */

#include <linux/cpufreq.h>
#include "mtk_ppm_internal.h"

/* APIs */

int mt_ppm_register_client(enum ppm_client client,
	void (*limit)(struct ppm_client_req req))
{
	FUNC_ENTER(FUNC_LV_API);

	ppm_lock(&ppm_main_info.lock);

	/* init client */
	switch (client) {
	case PPM_CLIENT_DVFS:
		ppm_main_info.client_info[client].name = "DVFS";
		/* Replace DVFS callback fun with qos*/
		ppm_init_qos_request();
		break;
	case PPM_CLIENT_HOTPLUG:
		ppm_main_info.client_info[client].name = "HOTPLUG";
		break;
	default:
		ppm_main_info.client_info[client].name = "UNKNOWN";
		break;
	}
	ppm_main_info.client_info[client].client = client;
	ppm_main_info.client_info[client].limit_cb = limit;

	ppm_unlock(&ppm_main_info.lock);

	FUNC_EXIT(FUNC_LV_API);
	return 0;
}

void mt_ppm_unregister_client(enum ppm_client client,
	void (*limit)(struct ppm_client_req req))
{
	int i;

	if (client < 0 || client >= NR_PPM_CLIENTS || !limit)
		return;
	ppm_lock(&ppm_main_info.lock);
	if (ppm_main_info.client_info[client].limit_cb == limit) {
		ppm_main_info.client_info[client].limit_cb = NULL;
		if (client == PPM_CLIENT_DVFS) {
			for_each_ppm_clusters(i) {
				struct ppm_cluster_info *c = &ppm_main_info.cluster_info[i];

				if (c->min_freq_req && freq_qos_request_active(c->min_freq_req))
					freq_qos_remove_request(c->min_freq_req);
				if (c->max_freq_req && freq_qos_request_active(c->max_freq_req))
					freq_qos_remove_request(c->max_freq_req);
				kfree(c->min_freq_req);
				kfree(c->max_freq_req);
				c->min_freq_req = NULL;
				c->max_freq_req = NULL;
			}
		}
	}
	ppm_unlock(&ppm_main_info.lock);
}


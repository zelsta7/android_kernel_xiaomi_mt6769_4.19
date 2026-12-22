// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include "mtk_ppm_internal.h"

/* APIs */
void mt_ppm_set_dvfs_table(unsigned int cpu,
	struct cpufreq_frequency_table *tbl,
	unsigned int num, enum dvfs_table_type type)
{
	struct ppm_data *p = &ppm_main_info;
	int i, j;

	FUNC_ENTER(FUNC_LV_API);

	ppm_lock(&p->lock);
	if (!p->is_initialized)
		goto out;
	for_each_ppm_clusters(i) {
		if (p->cluster_info[i].cpu_id != cpu)
			continue;

		/* return if table is existed */
		if (p->cluster_info[i].dvfs_tbl)
			goto out;

		p->dvfs_tbl_type = type;
		p->cluster_info[i].dvfs_tbl = tbl;
		p->cluster_info[i].dvfs_opp_num = num;
		/* dump dvfs table */
		ppm_info("DVFS table type = %d\n", type);
		ppm_info("DVFS table of cluster %d:\n",
			p->cluster_info[i].cluster_id);
		for (j = 0; j < num; j++) {
			ppm_info("%d: %d KHz\n",
				j, p->cluster_info[i].dvfs_tbl[j].frequency);
		}

		goto out;
	}

	if (i == p->cluster_num)
		ppm_err("@%s: cpu_id(%d) not found!\n", __func__, cpu);

out:
	ppm_unlock(&p->lock);
	FUNC_EXIT(FUNC_LV_API);
}

int mt_ppm_register_client(enum ppm_client client,
	void (*limit)(struct ppm_client_req req))
{
	int ret = 0, i;

	FUNC_ENTER(FUNC_LV_API);

	if (client < 0 || client >= NR_PPM_CLIENTS || !limit) {
		ppm_err("invalid client value: %d\n", client);
		return -EINVAL;
	}

	ppm_lock(&ppm_main_info.lock);
	if (!ppm_main_info.is_initialized) {
		ret = -EPROBE_DEFER;
		goto out;
	}
	if (ppm_main_info.client_info[client].limit_cb &&
	    ppm_main_info.client_info[client].limit_cb != limit) {
		ret = -EBUSY;
		goto out;
	}

	/* init client */
	switch (client) {
	case PPM_CLIENT_DVFS:
		for_each_ppm_clusters(i) {
			if (!ppm_main_info.cluster_info[i].dvfs_tbl) {
				ret = -EPROBE_DEFER;
				goto out;
			}
		}
		/* Replace DVFS callback fun with qos*/
		ret = ppm_init_qos_request();
		if (ret < 0) {
			ppm_err("DVFS client QoS initialization failed: %d\n", ret);
			goto out;
		}
		ppm_main_info.client_info[client].name = "DVFS";
		/* Reapply pending limits, including after detach/reprobe. */
		for_each_ppm_clusters(i) {
			ppm_main_info.last_req.cpu_limit[i].min_cpufreq_idx = -1;
			ppm_main_info.last_req.cpu_limit[i].max_cpufreq_idx = -1;
		}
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

out:
	ppm_unlock(&ppm_main_info.lock);
	if (!ret)
		mt_ppm_main();

	FUNC_EXIT(FUNC_LV_API);
	return ret;
}

/*
 * All client invocations and QoS updates hold ppm_main_info.lock (including
 * the proc disable path). Taking it here drains callbacks before returning.
 * Call WITHOUT cpufreq policy/driver locks, BEFORE unregistering the driver:
 * the QoS objects hold policy references which policy destruction waits for.
 * Tables belong to the CPU driver's lifetime, not an individual probe attempt.
 */
void mt_ppm_unregister_client(enum ppm_client client,
	void (*limit)(struct ppm_client_req req))
{
	if (client < 0 || client >= NR_PPM_CLIENTS || !limit)
		return;

	ppm_lock(&ppm_main_info.lock);
	if (ppm_main_info.client_info[client].limit_cb == limit) {
		ppm_main_info.client_info[client].limit_cb = NULL;
		if (client == PPM_CLIENT_DVFS)
			ppm_remove_qos_request();
	}
	ppm_unlock(&ppm_main_info.lock);
}


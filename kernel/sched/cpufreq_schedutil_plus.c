// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2019 MediaTek Inc.
 */

static unsigned int get_next_freq(struct sugov_policy *sg_policy,
				  unsigned long util, unsigned long max)
{
	struct cpufreq_policy *policy = sg_policy->policy;
	int cpu = policy->cpu;
	unsigned int freq = arch_scale_freq_invariant() ?
				policy->cpuinfo.max_freq : policy->cur;
#if defined(CONFIG_MACH_MT6768) && defined(CONFIG_MTK_TINYSYS_SSPM_SUPPORT)
	struct cpufreq_frequency_table *table = READ_ONCE(policy->freq_table);
	unsigned int min_freq = READ_ONCE(policy->min);
	unsigned int max_freq = READ_ONCE(policy->max);
	unsigned int resolved;
#endif

	freq = mtk_map_util_freq(cpu, util);

	sg_policy->prev_cached_raw_freq = sg_policy->cached_raw_freq;
	sg_policy->cached_raw_freq = freq;
#if defined(CONFIG_MACH_MT6768) && defined(CONFIG_MTK_TINYSYS_SSPM_SUPPORT)
	/*
	 * MT6768 v2 builds its frequency tables before policy publication;
	 * frequencies stay fixed while hooks run (EEM changes voltages only).
	 * Keep this cache local to the locked nonlinear SSPM callback, never
	 * the generic worker. Bounds are keys even before limits notification.
	 * Cache the resolved candidate, not next_freq: a direction gate may
	 * have rejected it. Start/stop and force invalidate it explicitly.
	 */
	if (!sg_policy->need_freq_update && sg_policy->resolved_freq &&
	    sg_policy->resolved_raw_freq == freq &&
	    sg_policy->resolved_min == min_freq &&
	    sg_policy->resolved_max == max_freq &&
	    sg_policy->resolved_table == table) {
		resolved = sg_policy->resolved_freq;
		/* The selected .target driver only clamps/refreshes this cache. */
		if (cpufreq_driver_resolve_freq(policy, resolved) == resolved)
			return resolved;
		sugov_invalidate_freq_cache(sg_policy);
		return 0;
	}

	sugov_invalidate_freq_cache(sg_policy);
	resolved = sugov_resolve_freq(sg_policy, freq);
	if (resolved && table == READ_ONCE(policy->freq_table) &&
	    min_freq == READ_ONCE(policy->min) &&
	    max_freq == READ_ONCE(policy->max)) {
		sg_policy->resolved_table = table;
		sg_policy->resolved_raw_freq = freq;
		sg_policy->resolved_min = min_freq;
		sg_policy->resolved_max = max_freq;
		sg_policy->resolved_freq = resolved;
	}
	return resolved;
#else
	return sugov_resolve_freq(sg_policy, freq);
#endif
}

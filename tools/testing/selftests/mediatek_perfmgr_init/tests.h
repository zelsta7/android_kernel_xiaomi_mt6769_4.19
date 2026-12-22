/* SPDX-License-Identifier: GPL-2.0 */
static int checks;
#define CHECK(condition) do { assert(condition); checks++; } while (0)

static void read_topology(void)
{
	struct seq_file m;

	CHECK(perfmgr_glb_info_proc_show(&m, NULL) == 0);
	CHECK(perfmgr_topo_ctrl_proc_show(&m, NULL) == 0);
	CHECK(perfmgr_is_big_little_proc_show(&m, NULL) == 0);
	CHECK(perfmgr_nr_clusters_proc_show(&m, NULL) == 0);
	CHECK(perfmgr_cpus_per_cluster_proc_show(&m, NULL) == 0);
}

static void publication_check(const char *name)
{
	int i;

#ifdef CONFIG_MTK_FPSGO_V3
	if (!strcmp(name, "perf_ioctl")) {
		/* Proc-only transport is published before any boostctrl-owned state. */
		CHECK(!topo_proc_dir && !topo_cluster_info && !live_allocations);
		CHECK(!dram_calls);
		return;
	}
#endif

	/* Every topology file is readable immediately after proc_create. */
	CHECK(topo_cluster_num == clusters);
	CHECK(topo_cluster_info && calc_cpu_cap && calc_cpu_num);
	for (i = 0; i < clusters; i++) {
		CHECK(calc_cpu_num[i] > 0);
		CHECK(calc_cpu_cap[i] > 0);
	}
	read_topology();
}

static void removal_check(struct proc_dir_entry *entry)
{
	/* Model one final in-flight read while proc_remove drains each file. */
	if (entry->parent == topo_proc_dir && topo_proc_dir)
		read_topology();
}

static void assert_clean(void)
{
	CHECK(!live_nodes && !live_allocations);
	CHECK(!topo_proc_dir && !topo_cluster_info);
	CHECK(!calc_cpu_cap && !calc_cpu_num && !topo_cluster_num);
	CHECK(!perfmgr_legacy_root && !perfmgr_tchbst_user_root);
	CHECK(!perfmgr_cpu_ctrl_root);
	CHECK(!device_registered && !driver_registered);
	CHECK(device_references == 0);
}

static void reset(void)
{
	assert_clean();
	memset(nodes, 0, sizeof(nodes));
	proc_calls = proc_fail = 0;
	alloc_calls = alloc_fail = 0;
	device_error = driver_error = dram_error = dram_calls = 0;
	device_releases = 0;
	clusters = 2;
}

static void teardown_success(void)
{
	struct proc_dir_entry *root = perfmgr_legacy_root->parent;

	topo_ctrl_exit();
	proc_remove(root);
	perfmgr_legacy_root = NULL;
	perfmgr_tchbst_user_root = NULL;
	perfmgr_cpu_ctrl_root = NULL;
	platform_driver_unregister(&perfmgr_driver);
	platform_device_unregister(&perfmgr_device);
	assert_clean();
}

int main(void)
{
	int i, total_calls;

	reset();
	CHECK(init_boostctrl(NULL) == -EINVAL);
	CHECK(topo_ctrl_init(NULL) == -EINVAL);
	CHECK(proc_calls == 0 && alloc_calls == 0);
	CHECK(init_perfmgr() == 0);
	CHECK(dram_calls == 1);
	CHECK(topo_cluster_num == 2);
	CHECK(topo_cluster_info[0].cpus.bits == 0x3f);
	CHECK(topo_cluster_info[1].cpus.bits == 0xc0);
	CHECK(calc_cpu_num[0] == 6 && calc_cpu_num[1] == 2);
	CHECK(get_min_clstr_cap() == 0 && get_max_clstr_cap() == 1);
	total_calls = proc_calls;
	teardown_success();
	CHECK(device_releases == 1);

	for (i = 1; i <= total_calls; i++) {
		reset();
		proc_fail = i;
		CHECK(init_perfmgr() == -ENOMEM);
		assert_clean();
		CHECK(device_releases == 1);
	}
	for (i = 1; i <= 3; i++) {
		reset();
		alloc_fail = i;
		CHECK(init_perfmgr() == -ENOMEM);
		assert_clean();
		CHECK(device_releases == 1);
	}
	reset();
	device_error = -EBUSY;
	CHECK(init_perfmgr() == -EBUSY);
	assert_clean();
	CHECK(device_releases == 1);
	reset();
	driver_error = -EIO;
	CHECK(init_perfmgr() == -EIO);
	assert_clean();
	CHECK(device_releases == 1);
	reset();
	dram_error = -ENODEV;
	CHECK(init_perfmgr() == -ENODEV);
	assert_clean();
	reset();
	clusters = 0;
	CHECK(init_perfmgr() == -ENODEV);
	assert_clean();
	reset();
	cluster_ids[7] = 2;
	CHECK(init_perfmgr() == -EINVAL);
	assert_clean();
	cluster_ids[7] = 1;
	reset();
	clusters = 3;
	CHECK(init_perfmgr() == -EINVAL);
	assert_clean();

	/* An interleaved topology must not be silently compacted. */
	reset();
	for (i = 0; i < 8; i++)
		cluster_ids[i] = i % 2;
	CHECK(init_perfmgr() == 0);
	CHECK(topo_cluster_info[0].cpus.bits == 0x55);
	CHECK(topo_cluster_info[1].cpus.bits == 0xaa);
	CHECK(topo_cluster_info[0].cpu_id == 0);
	CHECK(topo_cluster_info[1].cpu_id == 1);
	CHECK(calc_cpu_num[0] == 4 && calc_cpu_num[1] == 4);
	teardown_success();
	printf("PASS: %d perfmgr/topology native-body checks (ASan/UBSan)\n", checks);
	return 0;
}

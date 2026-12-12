// SPDX-License-Identifier: GPL-2.0
/* Native CPU controls for the Selene FPSGO port. */
#include <linux/cpu.h>
#include <linux/cpufreq.h>
#include <linux/list.h>
#include <linux/mutex.h>
#include <linux/pm_qos.h>
#include <linux/sched.h>
#include <linux/sched/fpsgo.h>
#include <linux/sched/task.h>
#include <linux/slab.h>
#include <linux/topology.h>
#include <mt-plat/cpu_ctrl.h>
#include <mt-plat/eas_ctrl.h>
#include "fpsgo_native.h"

struct fpsgo_policy {
	struct list_head node;
	struct cpufreq_policy *policy;
	struct freq_qos_request min_req;
	struct freq_qos_request max_req;
	int cluster;
};

struct fpsgo_task_vote {
	struct list_head node;
	const void *owner;
	struct task_struct *task;
	unsigned int value;
};

static DEFINE_MUTEX(freq_lock);
static LIST_HEAD(policies);
static struct cpu_ctrl_data freq_votes[CPU_MAX_KIR][NR_CPUS];
static DEFINE_MUTEX(task_vote_lock);
static LIST_HEAD(task_votes);
static DEFINE_MUTEX(control_lock);
static int group_min[NR_CGROUP][EAS_UCLAMP_MAX_KIR];
static unsigned long group_idle[NR_CGROUP];
static int rate_votes[2][EAS_THRES_MAX_KIR] = {
	[0 ... 1] = { [0 ... EAS_THRES_MAX_KIR - 1] = -1 },
};
static int sync_votes[EAS_SYNC_FLAG_MAX_KIR] = {
	[0 ... EAS_SYNC_FLAG_MAX_KIR - 1] = -1,
};
static const char * const group_names[NR_CGROUP] = {
	[CGROUP_ROOT] = "",
	[CGROUP_FG] = "foreground",
	[CGROUP_BG] = "background",
	[CGROUP_TA] = "top-app",
	[CGROUP_RT] = "rt",
};

int update_eas_uclamp_min(int kicker, int group, int value)
{
	int i, requested = 0, ret;

	if (kicker < 0 || kicker >= EAS_UCLAMP_MAX_KIR ||
	    group < 0 || group >= NR_CGROUP || value < 0 || value > 100)
		return -EINVAL;
	mutex_lock(&control_lock);
	group_min[group][kicker] = value;
	for (i = 0; i < EAS_UCLAMP_MAX_KIR; i++)
		requested = max(requested, group_min[group][i]);
	ret = sched_fpsgo_set_group_min(group_names[group], requested * 1024 / 100);
	mutex_unlock(&control_lock);
	return ret;
}

int update_prefer_idle_value(int kicker, int group, int value)
{
	int ret;

	if (kicker < 0 || kicker >= EAS_PREFER_IDLE_MAX_KIR ||
	    group < 0 || group >= NR_CGROUP || (value != 0 && value != 1))
		return -EINVAL;
	mutex_lock(&control_lock);
	if (value)
		__set_bit(kicker, &group_idle[group]);
	else
		__clear_bit(kicker, &group_idle[group]);
	ret = sched_fpsgo_set_group_idle(group_names[group], !!group_idle[group]);
	mutex_unlock(&control_lock);
	return ret;
}

static int update_rate_limit(int kicker, int nsec, bool up)
{
	int i, requested = -1, ret;

	if (kicker < 0 || kicker >= EAS_THRES_MAX_KIR || nsec < -1)
		return -EINVAL;
	mutex_lock(&control_lock);
	rate_votes[up][kicker] = nsec;
	for (i = 0; i < EAS_THRES_MAX_KIR; i++)
		requested = max(requested, rate_votes[up][i]);
	ret = sched_fpsgo_set_rate_limit(up, requested);
	mutex_unlock(&control_lock);
	return ret;
}

int update_schedplus_down_throttle_ns(int kicker, int nsec)
{
	return update_rate_limit(kicker, nsec, false);
}

int update_schedplus_up_throttle_ns(int kicker, int nsec)
{
	return update_rate_limit(kicker, nsec, true);
}

int update_schedplus_sync_flag(int kicker, int enable)
{
	int i, ret, requested = -1;

	if (kicker < 0 || kicker >= EAS_SYNC_FLAG_MAX_KIR ||
	    enable < -1 || enable > 1)
		return -EINVAL;
	mutex_lock(&control_lock);
	sync_votes[kicker] = enable;
	for (i = 0; i < EAS_SYNC_FLAG_MAX_KIR; i++)
		requested = max(requested, sync_votes[i]);
	ret = sched_fpsgo_set_sync_hint(requested);
	mutex_unlock(&control_lock);
	return ret;
}

static void aggregate_freq(int cluster, int *floor, int *ceiling)
{
	int kicker, max_vote = -1;

	*floor = FREQ_QOS_MIN_DEFAULT_VALUE;
	for (kicker = 0; kicker < CPU_MAX_KIR; kicker++) {
		*floor = max(*floor, freq_votes[kicker][cluster].min);
		max_vote = max(max_vote, freq_votes[kicker][cluster].max);
	}
	/* Match donor performance arbitration; thermal requests remain separate. */
	*ceiling = max_vote < 0 ? FREQ_QOS_MAX_DEFAULT_VALUE :
		max(max_vote, *floor);
}

static int apply_freq(struct fpsgo_policy *entry)
{
	int floor, ceiling, ret;

	aggregate_freq(entry->cluster, &floor, &ceiling);
	ret = freq_qos_update_request(&entry->max_req, ceiling);
	if (ret < 0)
		return ret;
	ret = freq_qos_update_request(&entry->min_req, floor);
	return ret < 0 ? ret : 0;
}

static int attach_policy(struct cpufreq_policy *policy)
{
	struct fpsgo_policy *entry;
	int cpu, cluster = arch_cpu_cluster_id(policy->cpu);
	int floor, ceiling, ret;

	if (cluster < 0 || cluster >= NR_CPUS)
		return -EINVAL;
	for_each_cpu(cpu, policy->related_cpus)
		if (arch_cpu_cluster_id(cpu) != cluster)
			return -EINVAL;
	list_for_each_entry(entry, &policies, node)
		if (entry->policy == policy)
			return 0;

	entry = kzalloc(sizeof(*entry), GFP_KERNEL);
	if (!entry)
		return -ENOMEM;
	entry->policy = policy;
	entry->cluster = cluster;
	aggregate_freq(cluster, &floor, &ceiling);
	ret = freq_qos_add_request(&policy->constraints, &entry->max_req,
				 FREQ_QOS_MAX, ceiling);
	if (ret < 0)
		goto free_entry;
	ret = freq_qos_add_request(&policy->constraints, &entry->min_req,
				 FREQ_QOS_MIN, floor);
	if (ret < 0) {
		freq_qos_remove_request(&entry->max_req);
		goto free_entry;
	}
	list_add_tail(&entry->node, &policies);
	return 0;

free_entry:
	kfree(entry);
	return ret;
}

static void detach_policy(struct fpsgo_policy *entry)
{
	freq_qos_remove_request(&entry->min_req);
	freq_qos_remove_request(&entry->max_req);
	list_del(&entry->node);
	kfree(entry);
}

static int policy_notify(struct notifier_block *nb, unsigned long event,
			 void *data)
{
	struct cpufreq_policy *policy = data;
	struct fpsgo_policy *entry, *next;
	int ret = 0;

	mutex_lock(&freq_lock);
	if (event == CPUFREQ_CREATE_POLICY)
		ret = attach_policy(policy);
	else if (event == CPUFREQ_REMOVE_POLICY)
		list_for_each_entry_safe(entry, next, &policies, node)
			if (entry->policy == policy)
				detach_policy(entry);
	mutex_unlock(&freq_lock);
	return notifier_from_errno(ret);
}

static struct notifier_block policy_nb = {
	.notifier_call = policy_notify,
};

int update_userlimit_cpu_freq(int kicker, int num_cluster,
			     struct cpu_ctrl_data *limits)
{
	struct fpsgo_policy *entry;
	int cluster, ret = 0, err;

	if (kicker < 0 || kicker >= CPU_MAX_KIR || !limits ||
	    num_cluster <= 0 || num_cluster > NR_CPUS)
		return -EINVAL;
	for (cluster = 0; cluster < num_cluster; cluster++)
		if (limits[cluster].min < -1 || limits[cluster].max < -1)
			return -EINVAL;

	mutex_lock(&freq_lock);
	for (cluster = 0; cluster < num_cluster; cluster++)
		freq_votes[kicker][cluster] = limits[cluster];
	list_for_each_entry(entry, &policies, node) {
		err = apply_freq(entry);
		if (err && !ret)
			ret = err;
	}
	mutex_unlock(&freq_lock);
	return ret;
}

unsigned int mt_ppm_userlimit_freq_limit_by_others(unsigned int cluster)
{
	struct fpsgo_policy *entry;
	int index = 0, opp;
	unsigned int freq, cap;

	mutex_lock(&freq_lock);
	list_for_each_entry(entry, &policies, node) {
		if (entry->cluster != cluster)
			continue;
		cap = min_t(unsigned int, entry->policy->cpuinfo.max_freq,
			freq_qos_read_max_except(&entry->policy->constraints,
						 &entry->max_req));
		/* Other performance clients may impose their own ceiling. */
		for (opp = 0; opp < CPU_MAX_KIR; opp++)
			if (opp != CPU_KIR_FPSGO && freq_votes[opp][cluster].max > 0)
				cap = min_t(unsigned int, cap,
					    freq_votes[opp][cluster].max);
		for (index = 0; index < 15; index++) {
			freq = mt_cpufreq_get_freq_by_idx(cluster, index);
			if (freq && freq <= cap)
				break;
		}
		break;
	}
	mutex_unlock(&freq_lock);
	return index;
}

static unsigned int aggregate_task(struct task_struct *task)
{
	struct fpsgo_task_vote *vote;
	unsigned int value = 0;

	list_for_each_entry(vote, &task_votes, node)
		if (vote->task == task)
			value = max(value, vote->value);
	return value;
}

static void release_task_vote(struct fpsgo_task_vote *vote)
{
	list_del(&vote->node);
	sched_fpsgo_set_task_min(vote->task, aggregate_task(vote->task));
	put_task_struct(vote->task);
	kfree(vote);
}

int fpsgo_update_task_min(const void *owner, int pid, unsigned int value)
{
	struct fpsgo_task_vote *vote, *found = NULL;
	struct task_struct *task = NULL;
	unsigned int previous;
	bool added = false;
	int ret = 0;

	if (!owner || pid <= 0 || value > 1024)
		return -EINVAL;
	mutex_lock(&task_vote_lock);
	list_for_each_entry(vote, &task_votes, node)
		if (vote->owner == owner && task_pid_nr(vote->task) == pid) {
			found = vote;
			break;
		}

	if (!value) {
		if (found)
			release_task_vote(found);
		goto out;
	}
	rcu_read_lock();
	task = find_task_by_pid_ns(pid, &init_pid_ns);
	if (task)
		get_task_struct(task);
	rcu_read_unlock();
	if (!task) {
		if (found)
			release_task_vote(found);
		ret = -ESRCH;
		goto out;
	}
	if (found && found->task != task) {
		/* PID reuse: withdraw the old task's vote before tracking a new task. */
		release_task_vote(found);
		found = NULL;
	}
	if (!found) {
		found = kzalloc(sizeof(*found), GFP_KERNEL);
		if (!found) {
			ret = -ENOMEM;
			goto put_task;
		}
		found->owner = owner;
		found->task = task;
		get_task_struct(task);
		list_add_tail(&found->node, &task_votes);
		added = true;
	}
	previous = found->value;
	found->value = value;
	ret = sched_fpsgo_set_task_min(task, aggregate_task(task));
	if (ret) {
		found->value = previous;
		if (added)
			release_task_vote(found);
	}
put_task:
	put_task_struct(task);
out:
	mutex_unlock(&task_vote_lock);
	return ret;
}

void fpsgo_release_task_votes(const void *owner)
{
	struct fpsgo_task_vote *vote, *next;

	mutex_lock(&task_vote_lock);
	list_for_each_entry_safe(vote, next, &task_votes, node) {
		if (owner && vote->owner != owner)
			continue;
		release_task_vote(vote);
	}
	mutex_unlock(&task_vote_lock);
}

int fpsgo_native_init(void)
{
	struct cpufreq_policy *policy;
	int cpu, kicker, cluster, ret;

	for (kicker = 0; kicker < CPU_MAX_KIR; kicker++)
		for (cluster = 0; cluster < NR_CPUS; cluster++)
			freq_votes[kicker][cluster] =
				(struct cpu_ctrl_data) { .min = -1, .max = -1 };
	ret = cpufreq_register_notifier(&policy_nb, CPUFREQ_POLICY_NOTIFIER);
	if (ret)
		return ret;
	cpus_read_lock();
	for_each_possible_cpu(cpu) {
		policy = cpufreq_cpu_get(cpu);
		if (!policy)
			continue;
		mutex_lock(&freq_lock);
		ret = attach_policy(policy);
		mutex_unlock(&freq_lock);
		cpufreq_cpu_put(policy);
		if (ret)
			break;
	}
	cpus_read_unlock();
	if (ret)
		fpsgo_native_exit();
	return ret;
}

void fpsgo_native_exit(void)
{
	struct fpsgo_policy *entry, *next;

	cpufreq_unregister_notifier(&policy_nb, CPUFREQ_POLICY_NOTIFIER);
	mutex_lock(&freq_lock);
	list_for_each_entry_safe(entry, next, &policies, node)
		detach_policy(entry);
	mutex_unlock(&freq_lock);
	fpsgo_release_task_votes(NULL);
}

/* SPDX-License-Identifier: GPL-2.0 */
/* Native driver assertions; generated driver code includes this file last. */
static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

static struct cpufreq_frequency_table table_a[] = { {300}, {CPUFREQ_ENTRY_INVALID}, {900}, {600}, {CPUFREQ_TABLE_END} };
static struct cpufreq_frequency_table table_b[] = { {1000}, {2000}, {CPUFREQ_TABLE_END} };
static struct cpufreq_frequency_table table_empty[] = { {CPUFREQ_ENTRY_INVALID}, {CPUFREQ_TABLE_END} };
static cpumask_t mask_a = { .bits = 3 }, mask_b = { .bits = 12 };
static struct cpufreq_policy policy_a = { .freq_table = table_a, .related_cpus = &mask_a, .constraints.id = 0 };
static struct cpufreq_policy policy_b = { .freq_table = table_b, .related_cpus = &mask_b, .constraints.id = 1 };

static void reset_mock(void) {
    assert(!allocations_live && !qos_live && !policy_refs && !workqueue_live);
    assert(!registered_handles && !open_handles);
    allocation_calls = allocation_fail_at = qos_calls = qos_fail_at = qos_success = 0;
    proc_calls = proc_fail_at = proc_live = qhead = qtail = 0;
    fail_input = fail_wq = false;
    fail_copy = false;
    timer_callback_running = false; qos_update_hook = NULL;
    enable = 1; boost_up = 0; boost_down = 1; force_stop_boost = 0;
    boost_duration = TOUCH_TIMEOUT_MS; touch_boost_opp = TOUCH_DEFAULT_OPP;
    active_time = ACTIVE_TIME_DEFAULT_US; boost_active = false;
#ifdef CONFIG_MTK_FPSGO_V3
    time_to_last_touch = 600000; last_touch_time = 0; fstb_render_us = 0;
#endif
    memset(opp_count, 0, sizeof(opp_count));
    memset(opp_table, 0, sizeof(opp_table));
    memset(freq_req_added, 0, sizeof(freq_req_added));
    policy_num = 0; freq_min_request = NULL; touch_wq = NULL;
#ifdef FIXED_NATIVE
    touch_pending = false;
#endif
    mask_a.bits = 3; mask_b.bits = 12;
    memset(cpu_policies, 0, sizeof(cpu_policies));
    cpu_policies[0] = cpu_policies[1] = &policy_a;
    cpu_policies[2] = cpu_policies[3] = &policy_b;
    policy_a.freq_table = table_a; policy_b.freq_table = table_b;
    perfmgr_tchbst_user_root = &proc_dummy;
    duration_address = &boost_duration; mutate_duration = false; duration_reads = 0;
    now = 1234000000;
}
static void teardown(void) {
    tb_set_enable(0); hrtimer_cancel(&touch_timer); drain();
    destroy_workqueue(touch_wq); touch_wq = NULL;
    for (int i = 0; i < CLUSTER_MAX; i++) {
        if (freq_req_added[i]) { freq_qos_remove_request(&freq_min_request[i]); freq_req_added[i] = false; }
        kfree(opp_table[i]); opp_table[i] = NULL;
    }
    kfree(freq_min_request); freq_min_request = NULL; policy_num = 0;
    proc_live = 0;
    CHECK(!allocations_live && !qos_live && !policy_refs && !workqueue_live);
}
static void setup(void) { reset_mock(); CHECK(touch_boost_init() == 0); CHECK(policy_num == 2); }
static void event(int value) { touch_input_event(NULL, EV_KEY, BTN_TOUCH, value); }
static void expire(void) { CHECK(touch_timer.armed); now = touch_timer.at; touch_timer.armed = false; touch_timeout(&touch_timer); drain(); }
static ssize_t cmd(const char *s) { return perfmgr_usrtch_proc_write(NULL, s, strlen(s), NULL); }
static ssize_t stop(int value) { char b[32]; snprintf(b, sizeof(b), "%d", value); return perfmgr_force_stop_boost_proc_write(NULL, b, strlen(b), NULL); }

static void test_native_boost(void) {
    setup();
    CHECK(opp_count[0] == 3 && opp_count[1] == 2);
    CHECK(opp_table[0][0] == 900 && opp_table[0][1] == 600 && opp_table[0][2] == 300);
    CHECK(freq_req_added[0] && freq_req_added[1]);
    CHECK(freq_min_request[0].policy_id == 0 && freq_min_request[1].policy_id == 1);
    touch_input_event(NULL, 0, BTN_TOUCH, TOUCH_DOWN);
    event(TOUCH_UP); event(2); drain(); CHECK(!boost_active);
    event(TOUCH_DOWN); drain(); CHECK(boost_active && touch_timer.armed);
    CHECK(freq_min_request[0].value == 300 && freq_min_request[1].value == 1000);
    CHECK(touch_timer.at == boost_deadline);
    expire(); CHECK(!boost_active); CHECK(!freq_min_request[0].value && !freq_min_request[1].value);
    boost_up = 1; boost_down = 0;
    event(TOUCH_DOWN); drain(); CHECK(!boost_active);
    event(TOUCH_UP); drain(); CHECK(boost_active);
    expire(); teardown();
}
static void test_duration_race(void) {
    setup(); boost_duration = 2000; mutate_duration = true;
    event(TOUCH_DOWN); drain();
    CHECK(touch_timer.at == boost_deadline);
    CHECK(duration_reads == 1);
    expire(); CHECK(!boost_active); CHECK(!freq_min_request[0].value);
    teardown();
}
static void test_stop_and_disable(void) {
    setup(); event(TOUCH_DOWN); CHECK(stop(1) == 1); drain();
    CHECK(!boost_active && !touch_timer.armed && !freq_min_request[0].value);
    CHECK(force_stop_boost == 0 && enable == 1);
    event(TOUCH_DOWN); drain(); CHECK(boost_active);
    CHECK(stop(1) == 1); CHECK(!boost_active && !touch_timer.armed);
    event(TOUCH_DOWN); tb_set_enable(0); tb_set_enable(1); drain();
    CHECK(!boost_active && !touch_timer.armed);
    event(TOUCH_DOWN); drain(); CHECK(boost_active);
    now = touch_timer.at; touch_timer.armed = false; touch_timeout(&touch_timer);
    CHECK(stop(1) == 1); event(TOUCH_DOWN); drain(); CHECK(boost_active);
    CHECK(stop(2) == 1 && force_stop_boost == 2 && boost_active);
    expire(); teardown();
}
static void test_stale_timeout(void) {
    setup(); event(TOUCH_DOWN); drain();
    ktime_t old = boost_deadline;
    now = old; event(TOUCH_DOWN); touch_timer.armed = false; touch_timeout(&touch_timer);
    drain(); CHECK(boost_active && boost_deadline > old && touch_timer.armed);
    touch_timeout(&touch_timer); drain(); CHECK(boost_active); /* stale callback */
    expire(); CHECK(!boost_active);
    event(TOUCH_DOWN); drain(); now = boost_deadline;
    touch_timer.armed = false; touch_timeout(&touch_timer); event(TOUCH_DOWN);
    drain(); CHECK(boost_active && boost_deadline > now); expire(); teardown();
}
static void test_parser_and_units(void) {
    setup();
    CHECK(cmd("touch_opp^0") == 11); CHECK(boost_opp_cluster[0] == 0 && boost_opp_cluster[1] == 0);
    CHECK(cmd("cluster_opp^0^-2") > 0 && boost_opp_cluster[0] == -1);
    event(TOUCH_DOWN); drain(); CHECK(!freq_min_request[0].value && freq_min_request[1].value == 2000);
    CHECK(cmd("cluster_opp^0^-1") > 0 && boost_opp_cluster[0] == 0);
    CHECK(cmd("cluster_opp^1^15") > 0 && boost_opp_cluster[1] == 1);
    CHECK(cmd("touch_opp^15") > 0 && boost_opp_cluster[0] == 2 && boost_opp_cluster[1] == 1);
    CHECK(cmd("cluster_opp^0^-2 cluster_opp^1^-2") > 0);
    event(TOUCH_DOWN); drain(); CHECK(!boost_active && !touch_timer.armed);
    CHECK(!freq_min_request[0].value && !freq_min_request[1].value);
    CHECK(cmd("touch_opp^-1") == -EINVAL);
    CHECK(cmd("cluster_opp^-1^0") == -EINVAL);
    CHECK(cmd("cluster_opp^2^0") == -EINVAL);
    CHECK(cmd("cluster_opp^0^-3") == -EINVAL);
    CHECK(cmd("cluster_opp^0^16") == -EINVAL);
    CHECK(cmd("cluster_opp^0") == -EINVAL);
    CHECK(cmd("duration^-1") == -EINVAL);
    CHECK(cmd("duration^9223372036854775808") == -EINVAL);
    CHECK(cmd("duration^0") > 0 && boost_duration == 10);
    CHECK(cmd("duration^10000000") > 0 && boost_duration == 10);
    CHECK(cmd("duration^99999999") > 0 && boost_duration == 99);
    CHECK(cmd("duration^100000000") > 0 && boost_duration == 100);
    CHECK(cmd("duration^2000000000") > 0 && boost_duration == 2000);
    CHECK(cmd("duration^9223372036854775807") > 0 && boost_duration == 2000);
    CHECK(perfmgr_boost_duration_proc_write(NULL, "9", 1, NULL) == -EINVAL);
    CHECK(perfmgr_boost_duration_proc_write(NULL, "2001", 4, NULL) == -EINVAL);
    CHECK(perfmgr_boost_duration_proc_write(NULL, "10", 2, NULL) == 2 && boost_duration == 10);
    /* Compatibility storage/range only: these checks do not imply support. */
    CHECK(cmd("active_time^-1") > 0 && active_time == 0);
    CHECK(cmd("active_time^2147483647") > 0 && active_time == 1000000);
    CHECK(cmd("active_time^100000") > 0 && active_time == 100000);
    CHECK(cmd("active_time^2147483648") == -EINVAL);
    CHECK(cmd("enable^0") > 0 && !enable && !boost_active);
    CHECK(cmd("enable^1") > 0 && enable);
    CHECK(cmd("") == -EINVAL && cmd(" \n") == -EINVAL && cmd("bogus^2") == -EINVAL);
    CHECK(cmd("duration") == -EINVAL && cmd("touch_opp^") == -EINVAL);
    struct seq_file output = { 0 };
    CHECK(perfmgr_usrtch_proc_show(&output, NULL) == 0);
    CHECK(strstr(output.text, "duration(ns):\t10000000") != NULL);
    CHECK(strstr(output.text, "active_time(us):\t100000") != NULL);
    teardown();
}
static void test_input_connections(void) {
    reset_mock(); struct input_dev dev = { 0 };
    CHECK(!touch_input_match(&touch_input_handler, &dev));
    dev.evbit[EV_KEY / BITS_PER_ULONG] |= 1UL << (EV_KEY % BITS_PER_ULONG);
    CHECK(!touch_input_match(&touch_input_handler, &dev));
    dev.keybit[BTN_TOUCH / BITS_PER_ULONG] |= 1UL << (BTN_TOUCH % BITS_PER_ULONG);
    CHECK(touch_input_match(&touch_input_handler, &dev));
    allocation_fail_at = 1;
    CHECK(touch_input_connect(&touch_input_handler, &dev, touch_ids) == -ENOMEM);
    CHECK(!allocations_live && !registered_handles && !open_handles);
    allocation_fail_at = 0; fail_register_handle = true;
    CHECK(touch_input_connect(&touch_input_handler, &dev, touch_ids) == -EINVAL);
    CHECK(!allocations_live && !registered_handles && !open_handles);
    fail_register_handle = false; fail_open = true;
    CHECK(touch_input_connect(&touch_input_handler, &dev, touch_ids) == -EIO);
    CHECK(!allocations_live && !registered_handles && !open_handles);
    fail_open = false;
    CHECK(touch_input_connect(&touch_input_handler, &dev, touch_ids) == 0);
    CHECK(allocations_live == 1 && registered_handles == 1 && open_handles == 1);
    touch_input_disconnect(last_handle);
    CHECK(!allocations_live && !registered_handles && !open_handles);
}
#ifdef FIXED_NATIVE
static void touch_during_update(void) { event(TOUCH_DOWN); }
static void test_running_work_and_callback(void) {
    setup(); qos_update_hook = touch_during_update;
    event(TOUCH_DOWN); drain();
    CHECK(!qos_update_hook && !touch_pending && boost_active && touch_timer.armed);
    expire(); CHECK(!boost_active && !freq_min_request[0].value); teardown();
    for (int stop_kind = 0; stop_kind < 2; stop_kind++) {
        for (int order = 0; order < 2; order++) {
            setup(); event(TOUCH_DOWN); drain();
            timer_callback_running = true; touch_timer.armed = false;
            if (stop_kind) CHECK(stop(1) == 1);
            else CHECK(cmd("enable^0 enable^1") > 0);
            CHECK(!boost_active && !freq_min_request[0].value);
            if (order) { touch_timeout(&touch_timer); event(TOUCH_DOWN); }
            else { event(TOUCH_DOWN); touch_timeout(&touch_timer); }
            timer_callback_running = false; drain();
            CHECK(boost_active && touch_timer.armed);
            expire(); CHECK(!boost_active && !freq_min_request[0].value); teardown();
        }
    }
}
static void test_counted_input_rejection(void) {
    setup();
    const char *commands[] = { "enable^0", "touch_opp^0", "cluster_opp^0^-2",
                              "duration^10000000", "active_time^1" };
    for (size_t i = 0; i < ARRAY_SIZE(commands); i++) {
        char input[128];
        size_t n = strlen(commands[i]);
        memcpy(input, commands[i], n);
        memcpy(input + n, "\0bogus^9", 8);
        CHECK(perfmgr_usrtch_proc_write(NULL, input, n + 8, NULL) == -EINVAL);
        CHECK(enable == 1 && touch_boost_opp == 2 && boost_opp_cluster[0] == 2);
        CHECK(boost_duration == 100 && active_time == 100000);
        /* Selected vendor uses strlen/string length, not length + terminator. */
        CHECK(perfmgr_usrtch_proc_write(NULL, input, n + 1, NULL) == -EINVAL);
    }
    struct { ssize_t (*write)(struct file *, const char *, size_t, loff_t *); const char *value; } legacy[] = {
        { perfmgr_enable_proc_write, "0" },
        { perfmgr_boost_duration_proc_write, "10" },
        { perfmgr_boost_up_proc_write, "1" },
        { perfmgr_boost_down_proc_write, "0" },
        { perfmgr_force_stop_boost_proc_write, "1" },
        { perfmgr_boost_opp_cluster_0_proc_write, "0" },
        { perfmgr_boost_opp_cluster_1_proc_write, "0" },
        { perfmgr_boost_opp_cluster_2_proc_write, "0" },
    };
    for (size_t i = 0; i < ARRAY_SIZE(legacy); i++) {
        char input[32]; size_t n = strlen(legacy[i].value);
        memcpy(input, legacy[i].value, n); memcpy(input + n, "\0junk", 5);
        CHECK(legacy[i].write(NULL, input, n + 5, NULL) == -EINVAL);
        CHECK(legacy[i].write(NULL, input, n + 1, NULL) == -EINVAL);
    }
    CHECK(enable == 1 && boost_up == 0 && boost_down == 1 && force_stop_boost == 0);
    CHECK(boost_duration == 100 && boost_opp_cluster[0] == 2 && boost_opp_cluster[1] == 1);
    char page[4096]; memset(page, ' ', sizeof(page));
    CHECK(perfmgr_usrtch_proc_write(NULL, page, sizeof(page), NULL) == -EINVAL);
    fail_copy = true;
    CHECK(perfmgr_enable_proc_write(NULL, "0", 1, NULL) == -EFAULT);
    CHECK(cmd("enable^0") == -EINVAL);
    fail_copy = false;
    CHECK(enable == 1 && !boost_active);
    teardown();
}
static void test_transactional_batches(void) {
    setup(); event(TOUCH_DOWN); drain();
    const char *bad[] = {
        "enable^0 bogus^1", "touch_opp^0 cluster_opp^2^0",
        "cluster_opp^0^-2 duration^-1", "duration^10000000 bogus^2",
        "active_time^7 enable^", "enable^0 enable^1 touch_opp^16",
        "touch_opp^0 cluster_opp^0^-1 duration^9223372036854775808",
        "active_time^1 duration^10 cluster_opp^0^16"
    };
    ktime_t deadline = boost_deadline;
    for (size_t i = 0; i < ARRAY_SIZE(bad); i++) {
        CHECK(cmd(bad[i]) == -EINVAL);
        CHECK(enable == 1 && touch_boost_opp == 2 && boost_opp_cluster[0] == 2 && boost_opp_cluster[1] == 1);
        CHECK(boost_duration == 100 && active_time == 100000);
        CHECK(boost_active && touch_timer.armed && boost_deadline == deadline && touch_timer.at == deadline);
        CHECK(freq_min_request[0].value == 300 && freq_min_request[1].value == 1000);
    }
    event(TOUCH_DOWN);
    CHECK(cmd("enable^0 bogus^1") == -EINVAL && touch_pending);
    drain(); CHECK(boost_active);
    CHECK(cmd("touch_opp^0 cluster_opp^0^-2 cluster_opp^0^-1 duration^99999999 active_time^2147483647") > 0);
    CHECK(touch_boost_opp == 0 && boost_opp_cluster[0] == 0 && boost_opp_cluster[1] == 0);
    CHECK(boost_duration == 99 && active_time == 1000000);
    CHECK(boost_deadline == deadline && freq_min_request[0].value == 300);
    CHECK(cmd("cluster_opp^0^-2 touch_opp^15 cluster_opp^1^-2 duration^0 duration^2000000000 active_time^-1") > 0);
    CHECK(touch_boost_opp == 15 && boost_opp_cluster[0] == 2 && boost_opp_cluster[1] == -1);
    CHECK(boost_duration == 2000 && active_time == 0);
    event(TOUCH_DOWN); /* Old input must be discarded even when final enable=1. */
    CHECK(cmd("enable^0 enable^1") > 0);
    drain(); CHECK(enable == 1 && !touch_pending && !boost_active && !touch_timer.armed);
    CHECK(!freq_min_request[0].value && !freq_min_request[1].value);
    event(TOUCH_DOWN); drain(); CHECK(boost_active && freq_min_request[0].value == 300);
    CHECK(cmd("enable^-7 enable^0") > 0 && !enable && !boost_active && !touch_timer.armed);
    CHECK(cmd("enable^-7") > 0 && enable == 1);
    teardown();
}
static void verify_failure_cleanup(void) {
    CHECK(!allocations_live && !qos_live && !policy_refs && !workqueue_live && !proc_live);
    CHECK(!freq_min_request && !policy_num && !touch_wq);
    for (int i = 0; i < CLUSTER_MAX; i++) CHECK(!opp_table[i] && !opp_count[i] && !freq_req_added[i]);
}
static void test_init_failures(void) {
    for (int n = 1; n <= 3; n++) { reset_mock(); allocation_fail_at = n; CHECK(touch_boost_init() == -ENOMEM); verify_failure_cleanup(); }
    for (int n = 1; n <= 2; n++) { reset_mock(); qos_fail_at = n; CHECK(touch_boost_init() == -ENOMEM); verify_failure_cleanup(); }
    for (int n = 1; n <= 10; n++) { reset_mock(); proc_fail_at = n; CHECK(touch_boost_init() == -ENOMEM); verify_failure_cleanup(); }
    reset_mock(); fail_wq = true; CHECK(touch_boost_init() == -ENOMEM); verify_failure_cleanup();
    reset_mock(); fail_input = true; CHECK(touch_boost_init() == -ENOMEM); verify_failure_cleanup();
    reset_mock(); memset(cpu_policies, 0, sizeof(cpu_policies)); CHECK(touch_boost_init() == -ENODEV); verify_failure_cleanup();
    reset_mock(); perfmgr_tchbst_user_root = NULL; CHECK(touch_boost_init() == -ENOMEM); verify_failure_cleanup();
    reset_mock(); qos_success = 1; CHECK(touch_boost_init() == 0); CHECK(qos_live == 2 && freq_req_added[0] && freq_req_added[1]); teardown();
    reset_mock(); mask_a.bits = 9; mask_b.bits = 6;
    cpu_policies[0] = cpu_policies[3] = &policy_a; cpu_policies[1] = cpu_policies[2] = &policy_b;
    CHECK(touch_boost_init() == 0 && policy_num == 2);
    CHECK(freq_min_request[0].policy_id == 0 && freq_min_request[1].policy_id == 1); teardown();
    /* Missing/empty first or second policy must not compact cluster IDs. */
    for (int empty = 0; empty < 2; empty++) {
        for (int second = 0; second < 2; second++) {
            reset_mock();
            struct cpufreq_policy *bad = second ? &policy_b : &policy_a;
            bad->freq_table = empty ? table_empty : NULL;
            CHECK(touch_boost_init() == -EINVAL);
            CHECK(qos_calls == second); /* Second-policy failure unwinds policy0. */
            CHECK(proc_calls == 0); /* No writable controls were ever exposed. */
            verify_failure_cleanup();
            event(TOUCH_DOWN); drain();
            CHECK(!enable && !boost_active && !touch_timer.armed && !touch_pending);
            CHECK(!qos_live && !qhead && !qtail);
        }
    }
    reset_mock(); policy_a.freq_table = policy_b.freq_table = NULL;
    CHECK(touch_boost_init() == -EINVAL); verify_failure_cleanup();
    reset_mock(); cpu_count = 11;
    cpumask_t masks[11]; struct cpufreq_policy policies[11];
    for (int i = 0; i < 11; i++) {
        masks[i].bits = 1U << i;
        policies[i] = (struct cpufreq_policy) { .freq_table = table_a, .related_cpus = &masks[i], .constraints.id = i };
        cpu_policies[i] = &policies[i];
    }
    CHECK(touch_boost_init() == -E2BIG); verify_failure_cleanup(); cpu_count = 4;
}
static void test_event_stress(void) {
    setup(); unsigned int state = 1;
    for (int i = 0; i < 100000; i++) {
        state = state * 1664525U + 1013904223U;
        switch (state % 9) {
        case 0: event(TOUCH_DOWN); break;
        case 1: drain(); break;
        case 2: stop(1); break;
        case 3: tb_set_enable(0); break;
        case 4: tb_set_enable(1); break;
        case 5: now += 10000000; if (touch_timer.armed && now >= touch_timer.at) { touch_timer.armed = false; touch_timeout(&touch_timer); } break;
        case 6: boost_duration = 10 + (state % 1991); break;
        case 7: touch_timeout(&touch_timer); break;
        case 8: boost_up = state & 1; event(TOUCH_UP); break;
        }
        if (qtail > 900) drain();
    }
    drain(); if (touch_timer.armed) expire(); drain();
    CHECK(!boost_active && !freq_min_request[0].value && !freq_min_request[1].value);
    teardown();
}
#endif
#ifdef CONFIG_MTK_FPSGO_V3
static void test_fpsgo_transaction(void) {
    setup();
    CHECK(cmd("time_to_last_touch^123 active_time^456") > 0);
    CHECK(time_to_last_touch == 123 && active_time == 456);
    CHECK(cmd("time_to_last_touch^789 active_time^900 duration^-1") == -EINVAL);
    CHECK(time_to_last_touch == 123 && active_time == 456);
    CHECK(cmd("active_time^900 time_to_last_touch^-1") == -EINVAL);
    CHECK(time_to_last_touch == 123 && active_time == 456);
    CHECK(cmd("time_to_last_touch^2147483648") == -EINVAL);
    CHECK(time_to_last_touch == 123);
    char nul[] = "time_to_last_touch^1\0duration^10000000";
    CHECK(perfmgr_usrtch_proc_write(NULL, nul, sizeof(nul)-1, NULL) == -EINVAL);
    CHECK(time_to_last_touch == 123);
    CHECK(cmd("active_time^100000 time_to_last_touch^600000") > 0);
    fstb_render_us = ktime_to_us(now);
    event(TOUCH_DOWN); drain(); CHECK(!boost_active);
    CHECK(last_touch_time == now);
    now += 100000000; /* Exact us lookback boundary is not active. */
    event(TOUCH_DOWN); drain(); CHECK(boost_active);
    expire(); teardown();
}
#endif
int main(void) {
    test_native_boost(); test_duration_race(); test_stop_and_disable();
    test_stale_timeout(); test_parser_and_units(); test_input_connections();
#ifdef FIXED_NATIVE
    test_init_failures(); test_event_stress();
    test_running_work_and_callback();
    test_counted_input_rejection(); test_transactional_batches();
#endif
#ifdef CONFIG_MTK_FPSGO_V3
    test_fpsgo_transaction();
#endif
    printf("%d checks, %d failures; native C, deterministic mocked kernel APIs\n", checks, failures);
    return failures ? 1 : 0;
}

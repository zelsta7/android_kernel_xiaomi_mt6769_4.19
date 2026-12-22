/* SPDX-License-Identifier: GPL-2.0 */
/* Real pthread mutexes; native config paths, mocked non-threaded kernel services. */
static ssize_t batch(const char *s)
{
    return perfmgr_usrtch_proc_write(NULL, s, strlen(s), NULL);
}
static void *batch_writer(void *unused)
{
    (void)unused;
    for (int i = 0; i < 20000; i++) {
#ifdef CONFIG_MTK_FPSGO_V3
        const char *s = i & 1 ? "touch_opp^0 duration^10000000 active_time^111 time_to_last_touch^333" :
                               "touch_opp^15 duration^20000000 active_time^222 time_to_last_touch^444";
#else
        const char *s = i & 1 ? "touch_opp^0 duration^10000000 active_time^111" :
                               "touch_opp^15 duration^20000000 active_time^222";
#endif
        assert(batch(s) == (ssize_t)strlen(s));
        assert(batch("touch_opp^1 duration^-1") == -EINVAL);
#ifdef CONFIG_MTK_FPSGO_V3
        assert(batch("time_to_last_touch^999 active_time^888 duration^-1") == -EINVAL);
#endif
    }
    return NULL;
}
static void *legacy_writer(void *unused)
{
    (void)unused;
    for (int i = 0; i < 20000; i++) {
        assert(perfmgr_boost_duration_proc_write(NULL, "30", 2, NULL) == 2);
        assert(perfmgr_boost_up_proc_write(NULL, "1", 1, NULL) == 1);
        assert(perfmgr_boost_down_proc_write(NULL, "1", 1, NULL) == 1);
        assert(perfmgr_enable_proc_write(NULL, "1", 1, NULL) == 1);
        assert(perfmgr_force_stop_boost_proc_write(NULL, "2", 1, NULL) == 1);
        assert(perfmgr_boost_opp_cluster_1_proc_write(NULL, "0", 1, NULL) == 1);
    }
    return NULL;
}
static void *config_reader(void *unused)
{
    (void)unused;
    for (int i = 0; i < 20000; i++) {
        struct seq_file output = {0};
        assert(!perfmgr_usrtch_proc_show(&output, NULL));
        int common, first, active;
        unsigned long long ns;
        char *s = strstr(output.text, "touch_opp:\t"); assert(s);
        assert(sscanf(s, "touch_opp:\t%d", &common) == 1);
        s = strstr(output.text, "cluster_opp[0]:\t"); assert(s);
        assert(sscanf(s, "cluster_opp[0]:\t%d", &first) == 1);
        s = strstr(output.text, "duration(ns):\t"); assert(s);
        assert(sscanf(s, "duration(ns):\t%llu", &ns) == 1);
        s = strstr(output.text, "active_time(us):\t"); assert(s);
        assert(sscanf(s, "active_time(us):\t%d", &active) == 1);
        assert((common == 0 && first == 0 && active == 111 &&
                (ns == 10000000 || ns == 30000000)) ||
               (common == 15 && first == 2 && active == 222 &&
                 (ns == 20000000 || ns == 30000000)));
#ifdef CONFIG_MTK_FPSGO_V3
        int last_touch;
        s = strstr(output.text, "time_to_last_touch(ms):\t"); assert(s);
        assert(sscanf(s, "time_to_last_touch(ms):\t%d", &last_touch) == 1);
        assert(last_touch == (active == 111 ? 333 : 444));
#endif
    }
    return NULL;
}
int main(void)
{
    static unsigned int a[] = {900, 600, 300}, b[] = {2000, 1000};
    policy_num = 2; opp_count[0] = 3; opp_count[1] = 2;
    opp_table[0] = a; opp_table[1] = b;
#ifdef CONFIG_MTK_FPSGO_V3
    assert(batch("touch_opp^0 duration^10000000 active_time^111 time_to_last_touch^333") > 0);
#else
    assert(batch("touch_opp^0 duration^10000000 active_time^111") > 0);
#endif
    pthread_t threads[4];
    assert(!pthread_create(&threads[0], NULL, batch_writer, NULL));
    assert(!pthread_create(&threads[1], NULL, batch_writer, NULL));
    assert(!pthread_create(&threads[2], NULL, legacy_writer, NULL));
    assert(!pthread_create(&threads[3], NULL, config_reader, NULL));
    for (int i = 0; i < 4; i++) assert(!pthread_join(threads[i], NULL));
    puts("PASS native configuration serialization: 40,000 valid batches, 40,000 late-invalid batches, 120,000 legacy writes and 20,000 coherent readbacks across four pthreads");
    return 0;
}

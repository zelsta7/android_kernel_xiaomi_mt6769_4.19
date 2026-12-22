// SPDX-License-Identifier: GPL-2.0
#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

typedef uint32_t u32;
#define PAGE_SIZE 4096
#define CM_MGR_EMI_OPP 2
#define USE_CM_USER_MODE
#define pr_info(...) ((void)0)
static int kstrtoint(const char *s,int base,int *v) {
    char *e;errno=0;long n=strtol(s,&e,base);
    if(!*s || *e || errno || n>INT_MAX || n<INT_MIN) return -EINVAL;
    *v=n;return 0;
}
static int cm_mgr_enable=1,cm_mgr_opp_enable=1,cm_mgr_perf_force_enable;
static int cm_mgr_blank_status,dram_release,forced,status,firmware;
static int x_ratio_enable,cm_mgr_camera_enable,cm_mgr_idx=1;
static int cm_user_mode,cm_user_active=1,user_calls;
static u32 user_arg1,user_arg2;
static void cm_mgr_user_mode_set(u32 v) {cm_user_mode=v;}
static void cm_mgr_user_mode_cmd(int n,const char *s,u32 a,u32 b) {
    user_calls++;user_arg1=a;user_arg2=b;
}
#define CM_MGR_LP4 0
static u32 cpu_power_ratio_up_x[2],cpu_power_ratio_up_x_camera[2]={80,90};
static u32 cpu_power_ratio_up[2],cpu_power_ratio_down[2],vcore_power_ratio_up[2],vcore_power_ratio_down[2];
static u32 debounce_times_up_adb[2],debounce_times_down_adb[2];
static void cm_mgr_set_dram_level(int v) {if(v==-1) dram_release++;}
static void cm_mgr_perf_set_status(int v) {status=v;}
static void cm_mgr_perf_set_force_status(int v) {forced=v;}
static void cm_mgr_update_fw(void) {firmware++;}
/* PRODUCTION_C */
static ssize_t write_cmd(const char *s) {
    char b[PAGE_SIZE+1];size_t n=strlen(s);assert(n<=PAGE_SIZE);
    memcpy(b,s,n);return dbg_cm_mgr_do_write(b,n);
}
int main(void) {
    const char *bad[]={"", " ","cm_mgr_enable","cm_mgr_enable abc", "cm_mgr_enable 1junk",
        "cm_mgr_enable 2147483648","cm_mgr_enable 1 2 3","no_such_command 1",
        "cm_mgr_enable 1 2", "update 1", "0 1", "x_ratio_enable 1 2",
        "cpu_power_ratio_up 0","cpu_power_ratio_up -1 2","cpu_power_ratio_up 2 3",
        "cpu_power_ratio_up_x 0","update garbage","cm_mgr_enable^"};
    for(unsigned i=0;i<sizeof(bad)/sizeof(*bad);i++) {
        assert(write_cmd(bad[i])<0);assert(cm_mgr_enable==1 && !dram_release && !x_ratio_enable);
    }
    char embedded[]="cm_mgr_enable\0 0";
    assert(dbg_cm_mgr_do_write(embedded,sizeof(embedded)-1)==-EINVAL);
    char longcmd[70];memset(longcmd,'x',65);strcpy(longcmd+65," 1");assert(write_cmd(longcmd)<0);
    assert(write_cmd("cm_mgr_enable^1\n")>0);assert(!dram_release && cm_mgr_enable==1);
    assert(write_cmd("cm_mgr_enable 0")>0);assert(dram_release==1 && cm_mgr_enable==0);
    assert(write_cmd("cm_mgr_enable 1")>0);assert(dram_release==1);
    assert(write_cmd("cpu_power_ratio_up 1 100")>0);assert(cpu_power_ratio_up[1]==100);
    assert(write_cmd("cm_mgr_dram_level -1")>0);assert(dram_release==2);
    assert(write_cmd("cm_mgr_perf_set_status 2")>0);assert(status==1);
    assert(write_cmd("1")>0 && forced==1);assert(write_cmd("0")>0 && forced==0);
    assert(write_cmd("update")>0 && firmware==1);
#ifdef HAS_PLATFORM
    assert(write_cmd("cm_mgr_camera_enable 1")>0 && !cm_mgr_camera_enable);
    assert(write_cmd("x_ratio_enable 1")>0 && x_ratio_enable==1);
    assert(write_cmd("cm_mgr_camera_enable 1")>0 && cm_mgr_camera_enable==1);
    assert(cpu_power_ratio_up_x[0]==80 && cpu_power_ratio_up_x[1]==90);
    assert(write_cmd("cm_mgr_camera_enable 0")>0);
    assert(write_cmd("cpu_power_ratio_up_x 1 85")>0 && cpu_power_ratio_up_x[1]==85);
    assert(write_cmd("x_ratio_enable 0")>0 && !cpu_power_ratio_up_x[1]);
#else
    assert(write_cmd("x_ratio_enable 1")==-EINVAL);
#endif
    assert(write_cmd("cm_user_mode 1")>0);
    assert(write_cmd("firmware_private 5 -1")>0);
    assert(user_calls==1 && user_arg1==5 && user_arg2==UINT32_MAX);
    assert(write_cmd("cm_mgr_enable 0")>0);
    assert(cm_mgr_enable==1 && user_calls==2);
    assert(write_cmd("cm_user_mode 0")>0 && !cm_user_mode);
    puts("PASS CM: malformed/missing/overflow/index/trailing/NUL inputs rejected; enable remains a gate; force/update/platform commands preserved");
}

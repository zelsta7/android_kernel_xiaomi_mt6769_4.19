#!/usr/bin/env python3
"""Extract actual FocalTech proc handlers; host sanitizer tests, no device IO."""
import os
from pathlib import Path
import re
import shlex
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'drivers/input/touchscreen/mediatek/focaltech_touch_k19a/focaltech_test/focaltech_test.c'
text = (Path(sys.argv[1]) if len(sys.argv) > 1 else SOURCE).read_text()


def function(name):
    return re.search(r'^static ssize_t ' + name + r'\([^;]*?\)\n\{.*?^}',
                     text, re.M | re.S)[0]


harness = r'''
#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#define __user
#define FILE_NAME_LENGTH 128
#define PAGE_SIZE 4096
#define TEST_SHORT 2
#define TEST_OPEN 1
#define FTS_TEST_FUNC_ENTER() ((void)0)
#define FTS_TEST_FUNC_EXIT() ((void)0)
#define FTS_TEST_ERROR(...) ((void)0)
#define FTS_TEST_DBG(...) ((void)0)
#define FTS_TEST_INFO(...) ((void)0)
#define FTS_INFO(...) ((void)0)
#define FTS_ERROR(...) ((void)0)
#define scnprintf snprintf
struct file {};
struct input_dev { int mutex; };
struct fts_ts_data { struct input_dev *input_dev; };
static struct input_dev input;
static struct fts_ts_data data = { &input }, *fts_data = &data;
static int my_test_result, my_test_type, copies, hw, locked, fault;
static size_t destination_size;
static int copy_from_user(void *to, const void *from, size_t n) {
 copies++; assert(n<=6); if(fault) return 1; memcpy(to,from,n); return 0;
}
static int copy_to_user(void *to, const void *from, size_t n) {
 assert(n<=destination_size); if(fault) return 1; memcpy(to,from,n); return 0;
}
/* Explicit service double matching fs/libfs.c count/offset semantics. */
static ssize_t simple_read_from_buffer(void *to, size_t count, loff_t *ppos,
                                      const void *from, size_t available) {
 loff_t pos=*ppos;
 if(pos<0) return -EINVAL;
 if(pos>= (loff_t)available || !count) return 0;
 if(count>available-pos) count=available-pos;
 if(copy_to_user(to,(const char *)from+pos,count)) return -EFAULT;
 *ppos=pos+count; return count;
}
static int fts_wait_tp_to_valid(void) { hw++; return 0; }
static void mutex_lock(int *p) { (void)p;assert(!locked);locked=1; }
static void mutex_unlock(int *p) { (void)p;assert(locked);locked=0; }
static void fts_irq_disable(void) { assert(locked); hw++; }
static void fts_irq_enable(void) { assert(locked); hw++; }
static int fts_enter_test_environment(int enable) { (void)enable;assert(locked);hw++;return 0; }
static void fts_selftest_enry(char *name, int type) { (void)name;(void)type;assert(locked);hw++; }
'''
harness += function('fts_tp_selftest_write') + '\n' + function('fts_tp_selftest_read')
harness += r'''
int main(void) {
 char output[32],expected[32]; loff_t pos; ssize_t ret;
 const int results[]={0,1,2,INT_MIN,INT_MAX};
 const size_t counts[]={0,1,2,3,16,32};
 for(unsigned i=0;i<sizeof(results)/sizeof(results[0]);i++) {
  my_test_result=results[i];size_t length=snprintf(expected,sizeof(expected),"%d\n",my_test_result);
  for(unsigned j=0;j<sizeof(counts)/sizeof(counts[0]);j++) {
   memset(output,0xa5,sizeof(output));pos=0;destination_size=counts[j];
   ret=fts_tp_selftest_read(NULL,output,counts[j],&pos);
   size_t want=counts[j]<length ? counts[j] : length;
   assert(ret==(ssize_t)want && pos==(loff_t)want);
   assert(!memcmp(output,expected,want) && (unsigned char)output[want]==0xa5);
  }
  memset(output,0,sizeof(output)); pos=0;destination_size=1;
  for(size_t n=0;n<length;n++) assert(fts_tp_selftest_read(NULL,output+n,1,&pos)==1);
  assert(!strcmp(output,expected));assert(!fts_tp_selftest_read(NULL,output,1,&pos));
 }
 pos=-1;destination_size=32;assert(fts_tp_selftest_read(NULL,output,32,&pos)==-EINVAL);
 pos=0;fault=1;assert(fts_tp_selftest_read(NULL,output,32,&pos)==-EFAULT && !pos);fault=0;
 const size_t invalid[]={7,4096,(size_t)-1};
 for(unsigned i=0;i<sizeof(invalid)/sizeof(invalid[0]);i++) {
  copies=hw=0;my_test_result=2;
  assert(fts_tp_selftest_write(NULL,"bad",invalid[i],&pos)==-EINVAL);
  assert(!copies && !hw && my_test_result==2);
 }
 copies=hw=0;assert(!fts_tp_selftest_write(NULL,NULL,0,&pos));assert(!copies && !hw);
 fault=1;assert(fts_tp_selftest_write(NULL,"i2c",3,&pos)==-EFAULT);assert(!hw);fault=0;
 assert(fts_tp_selftest_write(NULL,"i2c\n",4,&pos)==4 && my_test_result==2);
 assert(fts_tp_selftest_write(NULL,"short\n",6,&pos)==6 && my_test_type==TEST_SHORT && !locked);
 assert(fts_tp_selftest_write(NULL,"open\n",5,&pos)==5 && my_test_type==TEST_OPEN && !locked);
 puts("PASS: bounded self-test writes, zero/partial reads, EOF, offsets, copy faults; hardware calls mocked");
}
'''
tmpdir = '/tmp/opencode' if Path('/tmp/opencode').is_dir() else None
with tempfile.TemporaryDirectory(prefix='focaltech-selftest-', dir=tmpdir) as tmp:
    c, binary = Path(tmp) / 'test.c', Path(tmp) / 'test'
    c.write_text(harness)
    subprocess.run(shlex.split(os.environ.get('CC', 'clang')) +
                   ['-O1', '-g', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                    '-Wframe-larger-than=1024', '-Werror=frame-larger-than', str(c), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)

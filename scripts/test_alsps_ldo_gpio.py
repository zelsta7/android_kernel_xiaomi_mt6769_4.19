#!/usr/bin/env python3
"""Host-test the actual ALSPS init body; does not validate board wiring."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = root / 'drivers/misc/mediatek/sensors-1.0/alsps/ldo_alsps.c'
text = source.read_text()
start = text.index('int alsps_ldo3_driver_init(void)')
end = text.index('\n}', start) + 2
body = text[start:end]
harness = r'''
#include <assert.h>
#include <errno.h>
#include <stddef.h>
#include <stdio.h>
#define ALSPS_LDO_NODE "mediatek,alsps_ldo_enable"
#define pr_err(...) ((void)0)
#define pr_debug(...) ((void)0)
struct device_node { int unused; } node;
enum of_gpio_flags { dummy };
static int present, gpio, request_error, output_error;
static int puts_count, requests, outputs, frees;
static struct device_node *of_find_compatible_node(void *a, void *b, const char *s)
{ return present ? &node : NULL; }
static int of_get_named_gpio_flags(struct device_node *n, const char *s,
                                   int i, enum of_gpio_flags *f)
{ assert(n); return gpio; }
static void of_node_put(struct device_node *n) { assert(n); puts_count++; }
static int gpio_is_valid(int n) { return n >= 0 && n < 256; }
static int gpio_request(int n, const char *s)
{ assert(gpio_is_valid(n)); requests++; return request_error; }
static int gpio_direction_output(int n, int v)
{ assert(gpio_is_valid(n) && v == 1); outputs++; return output_error; }
static void gpio_free(int n) { assert(gpio_is_valid(n)); frees++; }
'''
harness += body
harness += r'''
int main(void)
{
    int errors[] = {-ENOENT, -EINVAL, -517};
    assert(alsps_ldo3_driver_init() == -ENODEV);
    assert(!requests && !outputs && !puts_count);
    present = 1;
    for (unsigned i = 0; i < sizeof(errors) / sizeof(errors[0]); i++) {
        gpio = errors[i];
        assert(alsps_ldo3_driver_init() == errors[i]);
    }
    gpio = 999;
    assert(alsps_ldo3_driver_init() == -EINVAL);
    assert(!requests && !outputs && !frees && puts_count == 4);
    gpio = 12; request_error = -EBUSY;
    assert(alsps_ldo3_driver_init() == -EBUSY);
    assert(requests == 1 && !outputs && !frees);
    request_error = 0; output_error = -EIO;
    assert(alsps_ldo3_driver_init() == -EIO);
    assert(requests == 2 && outputs == 1 && frees == 1);
    output_error = 0;
    assert(alsps_ldo3_driver_init() == 0);
    assert(requests == 3 && outputs == 2 && frees == 1 && puts_count == 7);
    puts("PASS: actual ALSPS body: lookup errors, defer, ownership, cleanup, success");
}
'''
with tempfile.TemporaryDirectory(prefix='alsps-ldo-') as directory:
    path = Path(directory)
    (path / 'test.c').write_text(harness)
    subprocess.run(shlex.split(os.environ.get('CC', 'cc')) +
                   ['-std=gnu11', '-Wall', '-Wextra', '-Werror',
                    '-Wno-unused-parameter', str(path / 'test.c'),
                    '-o', str(path / 'test')], check=True)
    subprocess.run([str(path / 'test')], check=True)

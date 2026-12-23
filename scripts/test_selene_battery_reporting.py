#!/usr/bin/env python3
"""Compile actual reporting case bodies; no kernel build or device required."""
import os
from pathlib import Path
import re
import shlex
import subprocess
import sys
import tempfile


def main():
    default = (Path(__file__).resolve().parents[1] /
               "drivers/power/supply/mediatek/battery/mtk_battery.c")
    source = Path(sys.argv[1]) if len(sys.argv) > 1 else default
    text = source.read_text()
    helper = re.search(
        r"static int selene_charge_full_design_uah\(int battery_id\)\n"
        r"\{[^{}]*\n\}", text)
    assert helper, "missing shared Selene reporting helper"

    def cases(prop, count):
        found = re.findall(r"case POWER_SUPPLY_PROP_" + prop +
                           r":(.*?)\n\s*break;", text, re.S)
        assert len(found) == count, (prop, len(found))
        return found

    designs = cases("CHARGE_FULL_DESIGN", 2)
    counter = cases("CHARGE_COUNTER", 1)
    wrappers = []
    for name, body in zip(("bms_design", "battery_design", "counter"),
                          designs + counter):
        wrappers.append("static int " + name + "(void) {\n"
                        "struct { int intval; } result, *val = &result;\n" +
                        body + "\nreturn val->intval;\n}\n")
    harness = r'''
#include <assert.h>
#include <stdio.h>
static struct { int battery_id; int ui_soc; } gm;
'''
    harness += "#ifdef CONFIG_TARGET_PRODUCT_SELENE\n" + helper[0] + "\n#endif\n"
    harness += "".join(wrappers)
    harness += r'''
int main(void)
{
    const int ids[] = {0, 1, 2, 3, 4, 5, -1};
    const int soc[] = {0, 1, 39, 47, 100};
    const int counts_5ah[] = {0, 50000, 1950000, 2350000, 5000000};
    const int counts_6ah[] = {0, 60000, 2340000, 2820000, 6000000};
    const int counts_generic[] = {0, 50200, 1957800, 2359400, 5020000};
    unsigned int i, j;
    /* Keep all explicit oracle tables checked by the compiler in both modes. */
    (void)counts_5ah; (void)counts_6ah; (void)counts_generic;
    for (i = 0; i < sizeof(ids) / sizeof(ids[0]); i++) {
        gm.battery_id = ids[i];
        for (j = 0; j < sizeof(soc) / sizeof(soc[0]); j++) {
            int design, expected;
            gm.ui_soc = soc[j];
#ifdef CONFIG_TARGET_PRODUCT_SELENE
            design = i < 2 ? 5000000 : 6000000;
            expected = i < 2 ? counts_5ah[j] : counts_6ah[j];
#else
            design = 5020000;
            expected = counts_generic[j];
#endif
            assert(bms_design() == design);
            assert(battery_design() == design);
            assert(counter() == expected);
        }
    }
    puts("PASS: 7 IDs x 5 SOCs x 3 source reporting paths");
    return 0;
}
'''
    with tempfile.TemporaryDirectory(prefix="selene-reporting-") as tmp:
        c = Path(tmp) / "reporting.c"
        binary = Path(tmp) / "reporting"
        c.write_text(harness)
        for mode in ("Selene", "generic"):
            flags = ["-DCONFIG_TARGET_PRODUCT_SELENE"] if mode == "Selene" else []
            subprocess.run(shlex.split(os.environ.get("CC", "cc")) +
                           ["-std=c99", "-Wall", "-Wextra", "-Werror"] +
                           flags + [str(c), "-o", str(binary)], check=True)
            print(mode + ":", flush=True)
            subprocess.run([str(binary)], check=True)


if __name__ == "__main__":
    main()

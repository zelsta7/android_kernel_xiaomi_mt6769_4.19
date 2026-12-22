#!/usr/bin/env python3
"""Emit native type-contract LLVM text only; no objects, linker or kernel targets."""
import json
import pathlib
import subprocess

ROOT = pathlib.Path(__file__).resolve().parents[1]
OUT = ROOT / 'review-20261222/static-followup/estimator-cfi'
OUT.mkdir(exist_ok=True)
saved = json.loads((OUT.parent / 'syntax-only-with-parents.json').read_text())['results']
command = next(x['command'] for x in saved if x['unit'].endswith('/fbt/src/xgf.c'))
command = [x for x in command[:-1] if x != '-fsyntax-only']
fixture = '''#include "xgf.h"
/* Typed globals and indirect calls mirror the native ABI, not donor hashes. */
typeof(xgf_est_runtime_fp) contract_runtime = xgf_est_runtime;
typeof(fpsgo_xgf2ko_calculate_target_fps_fp) contract_target = fpsgo_xgf2ko_calculate_target_fps;
typeof(fpsgo_xgf2ko_do_recycle_fp) contract_recycle = fpsgo_xgf2ko_do_recycle;
typeof(xgff_est_runtime_fp) contract_xgff = xgff_est_runtime;
typeof(xgff_update_start_prev_index_fp) contract_prev = xgff_update_start_prev_index;
typeof(xgf_ema2_predict_fp) contract_predict = xgf_ema2_predict;
typeof(xgf_ema2_init_fp) contract_init = xgf_ema2_init;
int contract_call_runtime(int pid, struct xgf_render *r, unsigned long long *t, unsigned long long ts)
{ return contract_runtime(pid, r, t, ts); }
int contract_call_xgff(int pid, struct xgf_render *r, unsigned long long *t, unsigned long long ts)
{ return contract_xgff(pid, r, t, ts); }
int contract_call_target(int pid, unsigned long long id, int *margin, unsigned long long a, unsigned long long b)
{ return contract_target(pid, id, margin, a, b); }
void contract_call_recycle(int pid, unsigned long long ts) { contract_recycle(pid, ts); }
int contract_call_prev(struct xgf_render *r) { return contract_prev(r); }
long long contract_call_predict(struct xgf_ema2_predictor *p, long long t) { return contract_predict(p, t); }
void contract_call_init(struct xgf_ema2_predictor *p) { contract_init(p); }
'''
(OUT / 'native-contract.c').write_text(fixture)
cmd = [*command, '-S', '-emit-llvm', '-x', 'c', '-', '-o', str(OUT / 'native-contract.ll')]
r = subprocess.run(cmd, cwd=ROOT / 'out-ksu', input=fixture,
                   text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
(OUT / 'native-contract-command.json').write_text(json.dumps(dict(command=cmd, exit=r.returncode,
    output=r.stdout, scope='Native declarations/type checks and LLVM IR text only; no target objects/codegen/link'), indent=2)+'\n')
print(r.stdout, end='')
raise SystemExit(r.returncode)

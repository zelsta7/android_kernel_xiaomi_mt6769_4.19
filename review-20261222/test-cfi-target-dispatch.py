#!/usr/bin/env python3
"""Fail-closed model of actual linked checker instructions with ELF relocations.

Not native execution or a general AArch64 emulator. Unknown instructions,
relocations or control-flow fail, rather than assuming success.
"""
import hashlib
import importlib.util
import json
import pathlib
import re
import struct
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
ELF = pathlib.Path(sys.argv[1]).resolve()
LLVM = pathlib.Path('/home/adrish/toolchains/clang-r596125-extract/bin')
data = ELF.read_bytes()
assert data[:6] == b'\x7fELF\x02\x01'
header = struct.unpack_from('<16sHHIQQQIHHHHHH', data)
assert header[1] == 1 and header[2] == 183
sections = [struct.unpack_from('<IIQQQQIIQQ', data, header[6] + i * header[11])
            for i in range(header[12])]


def content(index):
    s = sections[index]
    return data[s[4]:s[4] + s[5]]


def string(buf, offset):
    return buf[offset:buf.index(0, offset)].decode()


names = {string(content(header[13]), s[0]): i for i, s in enumerate(sections)}
symindex = names['.symtab']
symstrings = content(sections[symindex][6])
symbols = []
for offset in range(0, sections[symindex][5], 24):
    name, info, other, section, value, size = struct.unpack_from('<IBBHQQ', content(symindex), offset)
    symbols.append(dict(name=string(symstrings, name), section=section, value=value, size=size))


def address(sym):
    assert 0 < sym['section'] < len(sections), sym
    return (sym['section'] << 20) + sym['value']


byname = {s['name']: s for s in symbols if s['name']}
checker = byname['__cfi_check']
assert checker['section'] == names['.text.__cfi_check']
relocations = {}
for offset in range(0, sections[names['.rela.text.__cfi_check']][5], 24):
    at, info, addend = struct.unpack_from('<QQq', content(names['.rela.text.__cfi_check']), offset)
    relocations[at] = (info & 0xffffffff, symbols[info >> 32], addend)
asm = subprocess.check_output([str(LLVM / 'llvm-objdump'), '-d', str(ELF)], text=True)
body = re.search(r'<__cfi_check>:\n(.*?)(?=\nDisassembly of section|\Z)', asm, re.S)[1]
instructions = {}
for line in body.splitlines():
    match = re.match(r'\s*([0-9a-f]+):\s+[0-9a-f]{8}\s+(.*?)(?:\s+//.*)?$', line)
    if match:
        instructions[int(match[1], 16)] = match[2].strip()
assert instructions
MASK = (1 << 64) - 1


def signed(value):
    return value if value < 1 << 63 else value - (1 << 64)


def execute(typeid, target):
    regs = dict(x0=typeid & MASK, x1=target, x2=0x1234)
    pc, flags = checker['value'], None

    def reg(name):
        return 0 if name == 'xzr' else regs.get(name, 0)

    for step in range(150):
        text = instructions[pc]
        mnemonic, *tail = text.split(None, 1)
        args = tail[0].split(', ') if tail else []
        nextpc = pc + 4
        reloc = relocations.get(pc)
        if reloc:
            kind, sym, addend = reloc
            if kind == 282:  # R_AARCH64_JUMP26
                assert sym['name'] == '__cfi_check_fail' and mnemonic == 'b'
                return False
            target_address = address(sym) + addend
            assert kind in (275, 277), reloc  # ADR_PREL_PG_HI21 / ADD_ABS_LO12_NC
            if kind == 275:
                assert mnemonic == 'adrp'
                regs[args[0]] = target_address & ~4095
            else:
                assert mnemonic == 'add'
                regs[args[0]] = reg(args[1]) + (target_address & 4095)
        elif mnemonic == 'ret':
            return True
        elif mnemonic in ('mov', 'movk'):
            value = int(args[1][1:], 0) if args[1].startswith('#') else reg(args[1])
            shift = int(args[2].split('#')[1], 0) if len(args) == 3 else 0
            regs[args[0]] = ((reg(args[0]) & ~(0xffff << shift)) | (value << shift)) if mnemonic == 'movk' else value
        elif mnemonic == 'cmp':
            flags = (reg(args[0]), int(args[1][1:], 0) if args[1].startswith('#') else reg(args[1]))
        elif mnemonic in ('add', 'sub'):
            value = int(args[2][1:], 0) if args[2].startswith('#') else reg(args[2])
            regs[args[0]] = (reg(args[1]) + (value if mnemonic == 'add' else -value)) & MASK
        elif mnemonic == 'ror':
            value, shift = reg(args[1]), int(args[2][1:], 0)
            regs[args[0]] = ((value >> shift) | (value << (64 - shift))) & MASK
        elif mnemonic == 'b' or mnemonic.startswith('b.'):
            branch = mnemonic == 'b'
            if not branch:
                a, b = flags
                conditions = {'b.eq': a == b, 'b.ne': a != b, 'b.gt': signed(a) > signed(b),
                              'b.le': signed(a) <= signed(b), 'b.lo': a < b, 'b.hs': a >= b}
                assert mnemonic in conditions, text
                branch = conditions[mnemonic]
            if branch:
                nextpc = int(args[0].split()[0], 16)
        else:
            raise AssertionError('unmodeled instruction: ' + text)
        pc = nextpc
    raise AssertionError('checker did not terminate')


sys.dont_write_bytecode = True
spec = importlib.util.spec_from_file_location('checker', ROOT / 'scripts/fpsgo-check-estimator.py')
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)
types = module.function_types((ROOT / 'review-20261222/static-followup/estimator-cfi/native-contract.ll').read_text())
contracts = {name: int(next(re.fullmatch(r'!\{i64 0, i64 (-?\d+)\}', t)[1] for t in types[name]
                      if re.fullmatch(r'!\{i64 0, i64 (-?\d+)\}', t))) & MASK for name in module.CALLBACKS}
cases = []
for caller, typeid in contracts.items():
    for target, other_type in contracts.items():
        accepted = execute(typeid, address(byname[target + '.cfi_jt']))
        assert accepted == (typeid == other_type), (caller, target, accepted)
        cases.append(dict(caller=caller, target=target, accepted=accepted))
    for target in [0, 1, MASK, address(byname['__cfi_check']), address(byname[caller]),
                   address(byname[caller + '.cfi_jt']) + 1,
                   address(byname[caller + '.cfi_jt']) + 2]:
        assert not execute(typeid, target), (caller, target)
        cases.append(dict(caller=caller, invalid_target=target, accepted=False))
for target in contracts:
    assert not execute(0, address(byname[target + '.cfi_jt']))
    cases.append(dict(invalid_type=0, target=target, accepted=False))
report = dict(scope='Exact generated AArch64 checker disassembly modeled with actual ELF relocations; not native execution/kernel runtime',
              elf=str(ELF), sha256=hashlib.sha256(data).hexdigest(), cases=cases,
              distinct_contracts=len(set(contracts.values())), final_kernel_verified=False)
ELF.with_suffix('.dispatch.json').write_text(json.dumps(report, indent=2) + '\n')
print('PASS:', len(cases), 'linked checker accept/reject cases;', report['distinct_contracts'], 'distinct callback types')

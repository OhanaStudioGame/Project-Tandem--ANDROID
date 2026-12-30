#!/usr/bin/env python3
import argparse
import concurrent.futures
import hashlib
import os
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
DISC = 'GM4P01'
DOL_SHA1 = 'f3bf225dd81cd9eb094fa9f8415f95f6bbcb9d10'
EXPORTS = ['tandem_game_abi', 'g_recomp_funcs', 'g_recomp_func_count', 'g_recomp_code_base', 'g_recomp_code_end',
           'orig_OSSaveContext', 'orig_getPerspAspect__6SystemFv', 'orig_getPerspAspectDiv2__6SystemFv',
           'orig_getPerspAspectDiv4__6SystemFv']


def run(*command):
    subprocess.run([str(c) for c in command], check=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('dol', type=pathlib.Path)
    parser.add_argument('output', type=pathlib.Path)
    parser.add_argument('--work', type=pathlib.Path, required=True)
    parser.add_argument('--host', action='store_true')
    parser.add_argument('--clang', default='clang')
    args = parser.parse_args()
    if hashlib.sha1(args.dol.read_bytes()).hexdigest() != DOL_SHA1:
        sys.exit('unsupported main.dol')
    runtime = ROOT / 'gcn-recomp' / 'runtime'
    abi = hashlib.sha256((runtime / 'recomp.h').read_bytes()).hexdigest()[:16]
    gen = args.work / 'gen'
    objects = args.work / ('host' if args.host else 'android')
    objects.mkdir(parents=True, exist_ok=True)
    run(sys.executable, ROOT / 'gcn-recomp/recomp/recomp.py', args.dol, ROOT / 'analysis/symbols.txt', gen, ROOT / 'recomp')
    stamp = gen / 'abi.c'
    text = f'__attribute__((used)) const char tandem_game_abi[] = "{DISC}-{abi}";\n'
    if not stamp.exists() or stamp.read_text() != text:
        stamp.write_text(text)
    flags = ['-O2', '-fPIC', '-fno-strict-aliasing', '-ffp-contract=off', '-w', '-fno-semantic-interposition',
             '-I', runtime, '-I', gen]
    if not args.host:
        flags = ['--target=aarch64-linux-android29', '-ffreestanding', '-fbuiltin', '-fno-stack-protector',
                 '-ffixed-x18', '-I', ROOT / 'tools/game-headers', *flags]
    newest = max(f.stat().st_mtime for f in [runtime / 'recomp.h', runtime / 'compat.h'])
    sources = [gen / name for name in re.findall(r'/(recomp_\w+\.c)', (gen / 'sources.cmake').read_text())] + [stamp]

    def compile_one(source):
        target = objects / (source.stem + '.o')
        if not target.exists() or target.stat().st_mtime < max(newest, source.stat().st_mtime):
            run(args.clang, *flags, '-c', source, '-o', target)
        return target

    with concurrent.futures.ThreadPoolExecutor(os.cpu_count()) as pool:
        files = list(pool.map(compile_one, sources))
    script = objects / 'exports.map'
    script.write_text('{ global: ' + ' '.join(f'{name};' for name in EXPORTS) + ' local: *; };\n')
    link = ['-shared', f'-Wl,--version-script={script}', '-Wl,-O2', '-Wl,-soname,libgame.so', '-s']
    if args.host:
        run(args.clang, *link, *files, '-lm', '-o', args.output)
    else:
        listing = subprocess.run(['nm', '-u', *map(str, files)], check=True, capture_output=True, text=True).stdout
        defined = subprocess.run(['nm', '--defined-only', '-g', *map(str, files)], check=True, capture_output=True,
                                 text=True).stdout
        missing = set(re.findall(r'\bU (\w+)', listing)) - set(re.findall(r' [A-Z] (\w+)', defined))
        system = {'libc.so': {'memcpy', 'memset', 'memmove', 'memcmp', 'strlen', '_setjmp', 'setjmp'},
                  'libm.so': {'fabs', 'fabsf', 'sqrt', 'sqrtf', 'fma', 'fmaf', 'nearbyint', 'floor', 'ceil', 'ldexp',
                              'copysign', 'rint', 'trunc'}}
        engine = missing - system['libc.so'] - system['libm.so']
        header = (runtime / 'recomp.h').read_text()
        data = {name for name in engine if re.search(rf'extern [^;(]*\b{name}\b', header)}
        libraries = []
        for name, symbols in {**system, 'libmkdd.so': engine}.items():
            needed = sorted(symbols & missing)
            source = objects / (name + '.c')
            source.write_text(''.join(f'char {s}[8];\n' if s in data else f'void {s}(void) {{}}\n' for s in needed))
            stub = objects / name
            run(args.clang, '--target=aarch64-linux-android29', '-ffreestanding', '-fno-builtin', '-w', '-shared', '-fPIC',
                '-nostdlib', '-fuse-ld=lld', f'-Wl,-soname,{name}', source, '-o', stub)
            libraries.append(stub)
        print('engine symbols:', ' '.join(sorted(engine)))
        run(args.clang, '--target=aarch64-linux-android29', '-nostdlib', '-fuse-ld=lld', '-Wl,-z,max-page-size=16384',
            '-Wl,--no-undefined', '-Wl,--hash-style=gnu', *link, *files, *libraries, '-o', args.output)
        with open(args.output, 'ab') as out:
            out.write(f'TANDEM:{DISC}-{abi}\n'.encode())
    print(args.output, args.output.stat().st_size)


if __name__ == '__main__':
    main()

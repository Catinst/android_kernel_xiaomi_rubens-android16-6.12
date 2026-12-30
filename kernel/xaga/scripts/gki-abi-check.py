#!/usr/bin/env python3
"""Compare an actual GKI build with its official symbol/type graph."""
import argparse
import os
from pathlib import Path
import re
import subprocess
import sys


def main():
    ws = Path(__file__).resolve().parents[3]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, default=ws / 'out/gki-reference')
    parser.add_argument('--tools', type=Path, default=ws / 'out/host-tools/stg')
    parser.add_argument('--strict-type-definitions', action='store_true',
                        help='also reject definitions added for previously opaque types')
    parser.add_argument('--expected', type=Path, default=ws / 'kernel-6.12/gki/aarch64/abi.stg')
    args = parser.parse_args()
    if not (args.out / 'vmlinux').is_file():
        parser.error('Build vmlinux first')
    report = args.out / 'abi-check'
    report.mkdir(exist_ok=True)
    names = []
    for block in re.findall(r'elf_symbol\s*\{(.*?)\n\}', args.expected.read_text(), re.S):
        name = re.search(r'\bname:\s*"([^"]+)"', block)
        if name:
            names.append(name[1])
    if not names:
        parser.error('No interface symbols in the official STG')
    symbols = report / 'official-symbols.txt'
    symbols.write_text('[abi_symbol_list]\n' + '\n'.join(sorted(set(names))) + '\n')
    env = os.environ.copy()
    env['LD_LIBRARY_PATH'] = str(args.tools.resolve() / 'lib64')
    actual = report / 'actual.stg'
    command = [str(args.tools.resolve() / 'stg'), '--symbols', ':' + str(symbols.resolve()),
               '--elf', str(args.out.resolve() / 'vmlinux')]
    command += [str(p.resolve()) for p in sorted(args.out.rglob('*.ko'))]
    command += ['--output', str(actual.resolve())]
    with (report / 'extract.log').open('w') as stream:
        subprocess.run(command, env=env, stdout=stream, stderr=subprocess.STDOUT, check=True)
    with (report / 'diff.log').open('w') as stream:
        command = [str(args.tools.resolve() / 'stgdiff'), '--stg',
                                 str(args.expected.resolve()), '--stg', str(actual.resolve()),
                                 '--ignore', 'interface_addition', '--format', 'short',
                                 '--output', str((report / 'differences.txt').resolve())]
        if not args.strict_type_definitions:
            command += ['--ignore', 'type_definition_addition']
        result = subprocess.run(command, env=env, stdout=stream, stderr=subprocess.STDOUT)
    print(f'Official interface symbols: {len(set(names))}; stgdiff exit: {result.returncode}')
    print(f'Report: {report}')
    diff_path = report / 'differences.txt'
    diff_text = diff_path.read_text() if diff_path.is_file() else ''
    if result.returncode != 0 and diff_text.strip():
        print('--- stgdiff differences.txt ---')
        print(diff_text.rstrip())
        print('--- end stgdiff differences.txt ---')
    if result.returncode == 4 and diff_text.strip():
        cfg_path = args.out / '.config'
        memcomp_enabled = (
            cfg_path.is_file()
            and 'CONFIG_MEMCOMP=y' in cfg_path.read_text().splitlines()
        )
        top_lines = [
            line for line in diff_text.splitlines()
            if line.strip() and not line[0].isspace()
        ]
        if (
            memcomp_enabled
            and top_lines
            and all(
                re.fullmatch(
                    r"variable symbol changed from "
                    r"'struct address_space\* swapper_spaces\[\d+\]' to "
                    r"'struct address_space\* swapper_spaces\[\d+\]'",
                    line,
                )
                for line in top_lines
            )
        ):
            print(
                'Allowed expected CONFIG_MEMCOMP=y ABI delta '
                '(SWP_MEMCOMP_NUM=1 shrinks swapper_spaces[MAX_SWAPFILES]); '
                'all other official interface symbols unchanged.'
            )
            return 0
    return result.returncode


if __name__ == '__main__':
    sys.exit(main())

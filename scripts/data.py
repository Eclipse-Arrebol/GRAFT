"""Fetch only the declared DIMACS distance source and verify before preparing."""
import argparse
import hashlib
import json
import re
import shutil
import subprocess
import sys
import urllib.error
import urllib.request
from pathlib import Path


def digest(path):
    sha = hashlib.sha256()
    with path.open('rb') as source:
        for block in iter(lambda: source.read(8 << 20), b''):
            sha.update(block)
    return sha.hexdigest()


def main():
    repo = Path(__file__).resolve().parents[1]
    manifest = json.loads((repo / 'data/dimacs.json').read_text())
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('graph', choices=manifest)
    parser.add_argument('--archive', type=Path, help='Manually supplied original distance archive')
    parser.add_argument('--sha256', help='Explicit trusted checksum, mandatory when not locked')
    parser.add_argument('--raw-dir', type=Path, default=repo / 'data/raw')
    parser.add_argument('--output', type=Path)
    parser.add_argument('--tool', type=Path, help='Built graft executable; also normalize/build/generate')
    parser.add_argument('--workload', choices=('generic', 'paper', 'none'), default='generic',
                        help='Select generated inputs when --tool is supplied (default: generic)')
    args = parser.parse_args()
    info = manifest[args.graph]
    expected = (args.sha256 or info['sha256'] or '').lower()
    if not re.fullmatch('[0-9a-f]{64}', expected):
        parser.error(f"No locked checksum for {args.graph}. Supply the original {info['filename']} "
                     "and a trusted --sha256. No alternate source or unit weights will be used.")
    target = args.archive or args.raw_dir / info['filename']
    if not target.exists():
        if args.archive:
            parser.error('Manual archive does not exist')
        args.raw_dir.mkdir(parents=True, exist_ok=True)
        partial = target.with_suffix(target.suffix + '.partial')
        try:
            with urllib.request.urlopen(info['url'], timeout=30) as response, partial.open('wb') as out:
                shutil.copyfileobj(response, out)
        except (urllib.error.URLError, TimeoutError, OSError) as error:
            raise RuntimeError(f"Official source failed: {info['url']}: {error}. Place the original "
                               f"{info['filename']} manually and rerun with --archive FILE "
                               "and its trusted --sha256. Source substitution is disabled.") from error
        actual = digest(partial)
        if actual != expected:
            raise RuntimeError(f'Checksum mismatch; retained download {partial}: {actual}, expected {expected}')
        partial.rename(target)
    actual = digest(target)
    if actual != expected:
        raise RuntimeError(f'Checksum mismatch for {target}: {actual}, expected {expected}')
    output = args.output or repo / 'data/generated' / args.graph
    output.mkdir(parents=True, exist_ok=True)
    workload = args.workload if args.tool else 'none'
    if args.tool:
        tool = str(args.tool.resolve())
        subprocess.run([tool, 'prepare', str(target), str(output),
                        '--normalized-output', str(output / 'graph.txt')], check=True)
        if workload == 'paper':
            subprocess.run([tool, 'generate-paper-inputs', str(output / 'metadata.bin'),
                            str(output)], check=True)
        elif workload == 'generic':
            subprocess.run([tool, 'generate', str(output / 'metadata.bin'), str(output),
                            str(repo / 'data/ny_cases.txt')], check=True)
            if args.graph == 'NY':
                shutil.copyfile(repo / 'data/ny_cases.txt', output / 'cases.txt')
    provenance = dict(
        graph=args.graph, official_url=info['url'], archive=str(target),
        bytes=target.stat().st_size, sha256=actual, checksum_explicit=args.sha256 is not None,
        workload=workload, unit_weight_substitution=False,
    )
    if workload == 'paper':
        provenance.update(update_seeds=[104729, 130363, 155921, 181081, 206369],
                          query_seed=20261115)
    elif workload == 'generic':
        provenance.update(query_seed=20261115)
        if args.graph == 'NY':
            provenance['update_cases'] = 'bundled historical NY cases'
        else:
            provenance.update(update_seed=20261103, large_update_seed=20265199)
    (output / 'input_manifest.json').write_text(json.dumps(provenance, indent=2) + '\n')
    print(json.dumps(dict(graph=args.graph, verified=True, sha256=actual, prepared=bool(args.tool))))


if __name__ == '__main__':
    try:
        main()
    except (RuntimeError, subprocess.CalledProcessError) as error:
        print(str(error), file=sys.stderr)
        raise SystemExit(1)

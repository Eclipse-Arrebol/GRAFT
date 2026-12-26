import subprocess
import sys
from pathlib import Path

# Caller supplies a persistent build-directory scratch path.
tool, output = Path(sys.argv[1]), Path(sys.argv[2])
output.mkdir(parents=True, exist_ok=True)
if len(sys.argv) > 3:
    legacy = sys.argv[3]
    assert subprocess.check_output([legacy, '--help']) == subprocess.check_output(
        [str(tool), '--help']
    )
source = output / 'tiny.gr'
source.write_text('c normalization fixture\np sp 4 6\na 1 2 9\na 2 1 3\na 2 3 4\na 3 1 5\na 4 4 2\na 3 2 7\n')
subprocess.run([str(tool), 'prepare', str(source), str(output / 'index'),
                '--normalized-output', str(output / 'normalized.graph')], check=True)
assert (output / 'normalized.graph').read_text() == '4 3\n0 1 3\n0 2 5\n1 2 4\n'
subprocess.run([str(tool), 'check', str(output / 'index/metadata.bin')], check=True)
subprocess.run([str(tool), '--wrapper-command', 'env', '--help'], check=True)

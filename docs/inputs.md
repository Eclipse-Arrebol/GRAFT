# Data and input formats

## DIMACS distance graphs

Use the distance archive from the [Ninth DIMACS Implementation Challenge](https://www.diag.uniroma1.it/~challenge9/download.shtml). These counts are for the original file header. The normalized undirected road counts depend on reciprocal arcs, parallel arcs, and self-loops. The paper's core counts also reflect peeling.

| Graph | Vertices | Input arcs |
| --- | ---: | ---: |
| NY | 264,346 | 733,846 |
| BAY | 321,270 | 800,172 |
| COL | 435,666 | 1,057,066 |
| FLA | 1,070,376 | 2,712,798 |
| CAL | 1,890,815 | 4,657,742 |
| E | 3,598,623 | 8,778,114 |
| W | 6,262,104 | 15,248,146 |
| CTR | 14,081,816 | 34,292,496 |
| USA | 23,947,347 | 58,333,344 |

[data/dimacs.json](../data/dimacs.json) pins compressed SHA-256 digests. The original release pinned NY, FLA, CAL, E, and W. For BAY, COL, CTR, and USA, the paper input archive matched the archived official payload against the Internet Archive's base32 SHA-1, verified gzip integrity, and scanned the graph records and weights. The SHA-256 values were computed from those compressed bytes. The manifest includes the recovery URLs and archive digests.

The data script fetches the official URL and checks SHA-256 before ingestion. If the endpoint fails, retrieve the same archive and pass `--archive FILE`. The archived URLs in the manifest are manual recovery sources. `--sha256` explicitly overrides the expected digest for a separately trusted archive. Paper comparisons use pinned distance inputs. Keep archives and generated artifacts outside Git.

## Graphs and updates

DIMACS uses a `p sp vertices arcs` header and `a u v weight` records. Endpoints are one-based and the parser requires positive weights below 99,999,999. Plaintext uses a `vertices roads` header followed by zero-based `u v weight` rows and positive weights below `INF`. GRAFT uses integer input distance units without rescaling. It keeps one undirected road per endpoint pair at the minimum input weight, drops self-loops, and retains isolated vertices.

A case file starts with the number of cases. Each case has a name and update count followed by four-column `u v new_weight restore_weight` rows. Endpoints are original zero-based IDs. All assignments must refer to existing roads. The last assignment to a road wins, including reversed endpoint order. Restoration entries should contain the pre-batch weights.

## Queries and metadata

Text queries start with a count followed by zero-based `source target` pairs. Generated `queries.bin` and `probes.bin` use a native unsigned 64-bit count followed by pairs of unsigned 32-bit IDs. The qualified Linux platform is little-endian.

`metadata.bin` stores the original graph, core separator metadata, and peeled forest. Its magic is `LGPUMD01`. `tree.structure` uses `STRCNT01`. Use serialized files as trusted local inputs and text files for portable interchange.

The C++ index cache readers also support the original materialized core and
peeled index formats. Their 64-bit magic values remain `0x53544c4750553031`
and `0x53544c5052553031` respectively. These caches use native binary layout on
the supported little-endian Linux platform.

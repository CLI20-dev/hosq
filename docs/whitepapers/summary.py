"""Print the reported medians and matched geometric ratios using Python 3.10+."""
import csv
from collections import defaultdict
from statistics import geometric_mean, median

COLUMNS = ('hosq_owned', 'hosq_jit_owned', 'hosq_borrow', 'simd_reuse_pad',
           'simd_reuse_unpad', 'yyjson')


def summarize(path):
    times = defaultdict(lambda: defaultdict(dict))
    with open(path, newline='') as raw:
        for row in csv.DictReader(raw):
            blocks = times[row['group'], row['case']][row['variant']]
            block = int(row['block'])
            assert block not in blocks
            blocks[block] = float(row['us_per_doc'])
    print(path, 'microseconds per document')
    print('group case', *COLUMNS)
    for key, variants in times.items():
        assert len(variants) == 8
        assert all(set(x) == set(range(15)) for x in variants.values())
        print(*key, *(round(median(variants[c].values()), 4) for c in COLUMNS))
    for groups in [('standard',), ('standard', 'profile')]:
        rows = [v for (g, _), v in times.items() if g in groups]
        if rows:
            assert len(rows) == len(groups) * 7
            print('relative to owned', len(rows),
                  *(round(geometric_mean(median(v[c].values()) /
                                         median(v['hosq_owned'].values())
                                         for v in rows), 4) for c in COLUMNS))


for filename in ['current.csv', 'fresh.csv', 'ablation.csv']:
    summarize(filename)

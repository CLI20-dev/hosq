"""Run from a temporary directory containing include/, json_dom/ and prebuilt comparator objects. See README."""
import csv, json, os, subprocess, sys
from pathlib import Path
sys.path.insert(0,'json_dom')
from run import measure
D=Path(os.environ['D'])
f=Path('hosq/format/json/reader.hh')
s=(Path('include')/f).read_text()
fixtures={'twitter':(D/'twitter.json').read_bytes()}
inputs = Path(os.environ.get('HOSQ_BENCH_READ_DIR') or Path(os.environ['ROOT']).parent / 'hosq-bench/build/bench/read')
for name in ['long-ascii','geonames','long-unicode']:
    fixtures[name] = (inputs / 'json' / name / 'input.json').read_bytes()
for n in [64,8192]:
    fixtures['rows'+str(n)]=json.dumps([dict(sensor=i,reading=i+7,minute=i%60,hour=i%24,source=i+100,epoch=i+1000) for i in range(n)],separators=(',',':')).encode()
with open('ablation.csv','w') as out:
    w=csv.writer(out,lineterminator='\n')
    w.writerow('group case bytes block loops variant us_per_doc'.split())
    for label,old,new in [('reference','',''),('no-index','kMinIndexedBytes = 65536','kMinIndexedBytes = 1ULL << 40'),('no-reuse','kMissLimit = 64','kMissLimit = 0'),('no-records','if (!cur_is_obj && nodes[cur_last].kind == DomKind::Object &&','if (false && !cur_is_obj && nodes[cur_last].kind == DomKind::Object &&')]:
        if old:
            assert s.count(old)==1
            path=Path(label)/f
            path.parent.mkdir(parents=True,exist_ok=True)
            path.write_text(s.replace(old,new))
            subprocess.run(['clang++','-std=c++23','-O3','-DNDEBUG','-mcpu=native','-DHOSQ_ENABLE_JSON_DOM_JIT=1','-I'+label,'-Iinclude','-iquote',str(D),'json_dom/compare.cc','simdjson.o','yyjson.o','-o',label+'.exe'],check=True)
        for name,data in fixtures.items():
            if label=='no-index' and len(data)<65536:continue
            if label=='no-records' and not name.startswith('rows'):continue
            if label=='no-reuse' and name!='twitter':continue
            stats=measure(Path('compare' if not old else label+'.exe').resolve(),name,data,w,label)
            print(label,name,stats['hosq_owned'],stats['hosq_jit_owned'],flush=True)
            out.flush()

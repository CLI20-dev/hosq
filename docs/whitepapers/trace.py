"""Untimed check of successful native rows. Run after experiment.py in the same working directory."""
import os, subprocess,json
from pathlib import Path
p=Path('hosq/format/json/detail/dom_row_jit.hh')
f=Path('trace')/p
f.parent.mkdir(exist_ok=True,parents=True)
s=(Path('include')/p).read_text()
needle='auto* next = run(wire, safe, nodes, index, base);'
assert s.count(needle)==1
f.write_text(s.replace(needle,needle+' if(next) ++::hits;'))
Path('hits.cc').write_text('''#include <iostream>
#include <iterator>
unsigned hits;
#include <hosq/format/json/reader.hh>
#include <hosq/hosq.hh>
int main(){
 std::string s{std::istreambuf_iterator<char>(std::cin),{}};
 hosq::Dom d;
 using R=hosq::json::Reader<hosq::json::ReaderOptions{.jit=true}>;
 if(hosq::parse<R>(d,std::string_view(s)))return 1;
 std::cout<<hits<<'\\n';
}''')
subprocess.run('clang++ -std=c++23 -O3 -DNDEBUG -mcpu=native -DHOSQ_ENABLE_JSON_DOM_JIT=1 -Itrace -Iinclude hits.cc -o hits'.split(),check=True)
for n in [64,8192,'twitter','geonames']:
    data=(json.dumps([dict(sensor=i,reading=i+7,minute=i%60,hour=i%24,source=i+100,epoch=i+1000) for i in range(n)],separators=(',',':')).encode() if isinstance(n,int) else (Path(os.environ['D'])/'twitter.json' if n=='twitter' else Path(os.environ['HOSQ_BENCH_READ_DIR'])/'json/geonames/input.json').read_bytes())
    print(n,subprocess.check_output(['./hits'],input=data).decode().strip())

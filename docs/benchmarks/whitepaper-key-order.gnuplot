# From docs/benchmarks: gnuplot whitepaper-key-order.gnuplot
# Source: fast-reader-2026-11-30.md, "Earlier ordered-prefix comparison on main".
set terminal svg size 720,225 font "DejaVu Sans,15" enhanced
set output 'whitepaper-key-order.svg'
set encoding utf8
set border 3
set tics nomirror
set lmargin at screen 0.13
set rmargin at screen 0.96
set bmargin at screen 0.26
set tmargin at screen 0.85
set yrange [0:500]
set xrange [-0.28:2.28]
set ylabel 'CPU µs / document'
set ytics 100
set grid ytics back lc rgb '#d5dddd'
set xtics ('Original' 0, 'Integer + skip changes' 1, 'Add ordered-key probe' 2)
set key outside top center horizontal samplen 2
$timings << EOD
0 367.5 429.5
1 299.4 371.0
2 237.9 391.6
EOD
plot $timings using 1:2 with linespoints pt 7 ps 1.0 lw 2 lc rgb '#205a66' title 'Fixed order', \
     $timings using 1:3 with linespoints dt 2 pt 5 ps 0.95 lw 2 lc rgb '#925228' title 'Shuffled keys'

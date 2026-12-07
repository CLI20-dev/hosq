# フォーマット別ベンチマーク比較

macOS arm64 · 512 レコード／文書 · 16 シード × 5 回 · 2026-12-07

[全98行の CSV](format-comparison-2026-12-07.csv)

## 7ケースを通した HOSQ と Glaze の比較

各ケースの「Glaze の時間 ÷ HOSQ の時間」を、7ケース均等の幾何平均でまとめた。1.00× を超えると HOSQ の所要時間が短い。

| 形式 | 型付き 読み取り | 型付き 書き込み | DOM / generic 読み取り | DOM / generic 書き込み |
|---|---:|---:|---:|---:|
| JSON | 1.52× | 1.24× | 0.95× | 0.29× |
| TOML | 1.47× | 1.70× | 0.98× | 0.19× |
| YAML | 2.21× | 3.23× | 4.88× | 0.46× |
| MessagePack | 1.04× | 2.14× | 1.07× | 0.55× |
| CBOR | 0.99× | 1.94× | 1.27× | 0.54× |
| BSON | 1.62× | 2.36× | — | — |
| FlexBuffers | — | — | — | — |

## ケース別の実測時間

単位は CPU 時間の中央値（µs／文書）。小さいほど高速。型付き同士、HOSQ DOM と Glaze generic をそれぞれ隣に並べた。— は未対応。

### mixed-types

#### 読み取り

| 形式 | HOSQ 型付き | Glaze 型付き | HOSQ DOM | Glaze generic | 参照ライブラリ |
|---|---:|---:|---:|---:|---:|
| JSON (nlohmann-json) | 100.3 | 158.7 | 404.2 | 572.3 | 976.7 |
| TOML (toml++) | 247.5 | 269.0 | 737.4 | 558.2 | 2,979 |
| YAML (rapidyaml) | 490.4 | 582.8 | 529.6 | 1,725 | 568.4 |
| MessagePack (msgpack-cxx) | 54.6 | 57.3 | 232.7 | 288.3 | 94.3 |
| CBOR (libcbor) | 57.4 | 57.2 | 225.2 | 344.4 | 498.4 |
| BSON (libbson) | 86.3 | 145.1 | 316.4 | — | 187.5 |
| FlexBuffers (flatbuffers) | 67.8 | — | 206.3 | — | 57.2 |

#### 書き込み

| 形式 | HOSQ 型付き | Glaze 型付き | HOSQ DOM | Glaze generic | 参照ライブラリ |
|---|---:|---:|---:|---:|---:|
| JSON (nlohmann-json) | 42.5 | 51.1 | 299.5 | 83.3 | 1,033 |
| TOML (toml++) | 61.5 | 65.7 | 388.1 | 100.4 | 1,951 |
| YAML (rapidyaml) | 67.1 | 117.2 | 366.9 | 190.5 | 1,851 |
| MessagePack (msgpack-cxx) | 15.6 | 39.6 | 133.8 | 68.2 | 32.2 |
| CBOR (libcbor) | 15.9 | 35.3 | 117.4 | 60.4 | 456.9 |
| BSON (libbson) | 17.4 | 53.3 | 186.0 | — | 150.8 |
| FlexBuffers (flatbuffers) | 112.5 | — | 206.4 | — | 225.9 |

### sparse-short

#### 読み取り

| 形式 | HOSQ 型付き | Glaze 型付き | HOSQ DOM | Glaze generic | 参照ライブラリ |
|---|---:|---:|---:|---:|---:|
| JSON (nlohmann-json) | 48.8 | 58.5 | 264.9 | 385.2 | 602.5 |
| TOML (toml++) | 185.4 | 158.4 | 475.0 | 390.9 | 1,707 |
| YAML (rapidyaml) | 338.2 | 316.0 | 369.2 | 893.4 | 357.2 |
| MessagePack (msgpack-cxx) | 34.0 | 38.2 | 182.9 | 206.3 | 76.0 |
| CBOR (libcbor) | 36.0 | 31.3 | 185.5 | 261.7 | 396.5 |
| BSON (libbson) | 60.4 | 57.2 | 237.6 | — | 145.6 |
| FlexBuffers (flatbuffers) | 49.9 | — | 164.9 | — | 49.4 |

#### 書き込み

| 形式 | HOSQ 型付き | Glaze 型付き | HOSQ DOM | Glaze generic | 参照ライブラリ |
|---|---:|---:|---:|---:|---:|
| JSON (nlohmann-json) | 18.6 | 28.2 | 208.6 | 56.6 | 854.1 |
| TOML (toml++) | 23.1 | 40.7 | 288.6 | 72.9 | 927.4 |
| YAML (rapidyaml) | 26.1 | 65.9 | 246.0 | 136.9 | 751.0 |
| MessagePack (msgpack-cxx) | 12.1 | 27.3 | 110.4 | 44.1 | 25.8 |
| CBOR (libcbor) | 12.9 | 23.3 | 96.3 | 41.1 | 368.1 |
| BSON (libbson) | 13.8 | 36.4 | 151.1 | — | 95.0 |
| FlexBuffers (flatbuffers) | 98.5 | — | 174.4 | — | 183.8 |

### long-mixed64

#### 読み取り

| 形式 | HOSQ 型付き | Glaze 型付き | HOSQ DOM | Glaze generic | 参照ライブラリ |
|---|---:|---:|---:|---:|---:|
| JSON (nlohmann-json) | 227.0 | 308.9 | 1,126 | 1,181 | 2,068 |
| TOML (toml++) | 620.9 | 646.4 | 1,455 | 1,310 | 6,365 |
| YAML (rapidyaml) | 1,032 | 1,405 | 1,193 | 4,337 | 1,475 |
| MessagePack (msgpack-cxx) | 83.1 | 104.4 | 478.3 | 649.3 | 184.4 |
| CBOR (libcbor) | 83.0 | 99.0 | 469.9 | 705.3 | 945.3 |
| BSON (libbson) | 98.8 | 477.1 | 707.9 | — | 416.4 |
| FlexBuffers (flatbuffers) | 83.2 | — | 410.7 | — | 89.0 |

#### 書き込み

| 形式 | HOSQ 型付き | Glaze 型付き | HOSQ DOM | Glaze generic | 参照ライブラリ |
|---|---:|---:|---:|---:|---:|
| JSON (nlohmann-json) | 104.6 | 121.0 | 676.9 | 207.8 | 1,483 |
| TOML (toml++) | 117.9 | 157.1 | 687.2 | 235.3 | 4,179 |
| YAML (rapidyaml) | 127.2 | 275.2 | 704.5 | 415.7 | 3,627 |
| MessagePack (msgpack-cxx) | 42.0 | 107.9 | 231.1 | 211.2 | 91.9 |
| CBOR (libcbor) | 39.6 | 85.4 | 241.5 | 164.9 | 957.6 |
| BSON (libbson) | 39.5 | 142.0 | 338.0 | — | 449.1 |
| FlexBuffers (flatbuffers) | 128.7 | — | 336.4 | — | 378.6 |

### escaped-text

#### 読み取り

| 形式 | HOSQ 型付き | Glaze 型付き | HOSQ DOM | Glaze generic | 参照ライブラリ |
|---|---:|---:|---:|---:|---:|
| JSON (nlohmann-json) | 216.3 | 272.7 | 605.4 | 680.7 | 1,257 |
| TOML (toml++) | 382.1 | 478.2 | 975.9 | 760.9 | 4,365 |
| YAML (rapidyaml) | 683.0 | 808.7 | 714.0 | 2,108 | 948.4 |
| MessagePack (msgpack-cxx) | 80.4 | 76.4 | 255.8 | 308.2 | 95.9 |
| CBOR (libcbor) | 84.0 | 76.7 | 247.8 | 365.8 | 572.6 |
| BSON (libbson) | 111.0 | 166.5 | 345.2 | — | 372.1 |
| FlexBuffers (flatbuffers) | 93.2 | — | 228.8 | — | 57.3 |

#### 書き込み

| 形式 | HOSQ 型付き | Glaze 型付き | HOSQ DOM | Glaze generic | 参照ライブラリ |
|---|---:|---:|---:|---:|---:|
| JSON (nlohmann-json) | 75.9 | 88.1 | 451.7 | 125.2 | 1,294 |
| TOML (toml++) | 93.9 | 132.6 | 455.9 | 162.1 | 2,215 |
| YAML (rapidyaml) | 102.1 | 185.4 | 505.7 | 259.6 | 2,021 |
| MessagePack (msgpack-cxx) | 30.5 | 43.5 | 148.5 | 73.2 | 36.2 |
| CBOR (libcbor) | 30.6 | 40.4 | 132.6 | 64.0 | 550.1 |
| BSON (libbson) | 31.1 | 58.9 | 198.9 | — | 154.1 |
| FlexBuffers (flatbuffers) | 126.3 | — | 221.1 | — | 239.3 |

### long-ascii

#### 読み取り

| 形式 | HOSQ 型付き | Glaze 型付き | HOSQ DOM | Glaze generic | 参照ライブラリ |
|---|---:|---:|---:|---:|---:|
| JSON (nlohmann-json) | 241.0 | 476.4 | 664.8 | 889.0 | 5,326 |
| TOML (toml++) | 387.6 | 1,008 | 957.7 | 1,280 | 25,000 |
| YAML (rapidyaml) | 697.1 | 4,716 | 744.3 | 8,466 | 2,598 |
| MessagePack (msgpack-cxx) | 121.3 | 122.2 | 378.6 | 357.0 | 155.9 |
| CBOR (libcbor) | 126.5 | 128.7 | 365.8 | 411.3 | 1,713 |
| BSON (libbson) | 157.6 | 217.5 | 475.0 | — | 3,648 |
| FlexBuffers (flatbuffers) | 130.0 | — | 356.8 | — | 56.9 |

#### 書き込み

| 形式 | HOSQ 型付き | Glaze 型付き | HOSQ DOM | Glaze generic | 参照ライブラリ |
|---|---:|---:|---:|---:|---:|
| JSON (nlohmann-json) | 124.1 | 140.7 | 476.1 | 174.3 | 5,457 |
| TOML (toml++) | 139.4 | 339.5 | 2,865 | 368.6 | 4,790 |
| YAML (rapidyaml) | 142.8 | 1,261 | 2,832 | 1,367 | 4,833 |
| MessagePack (msgpack-cxx) | 70.0 | 154.1 | 302.6 | 183.8 | 110.4 |
| CBOR (libcbor) | 70.0 | 149.9 | 281.8 | 177.0 | 1,742 |
| BSON (libbson) | 67.7 | 136.6 | 335.2 | — | 230.0 |
| FlexBuffers (flatbuffers) | 167.2 | — | 315.4 | — | 335.3 |

### long-escaped

#### 読み取り

| 形式 | HOSQ 型付き | Glaze 型付き | HOSQ DOM | Glaze generic | 参照ライブラリ |
|---|---:|---:|---:|---:|---:|
| JSON (nlohmann-json) | 505.4 | 630.0 | 2,689 | 1,041 | 5,688 |
| TOML (toml++) | 652.8 | 1,508 | 1,510 | 1,807 | 25,475 |
| YAML (rapidyaml) | 1,088 | 4,821 | 1,135 | 8,780 | 7,645 |
| MessagePack (msgpack-cxx) | 123.3 | 121.8 | 375.2 | 364.7 | 157.4 |
| CBOR (libcbor) | 125.8 | 128.5 | 365.8 | 411.1 | 1,705 |
| BSON (libbson) | 159.1 | 220.8 | 474.4 | — | 3,620 |
| FlexBuffers (flatbuffers) | 129.6 | — | 357.6 | — | 56.9 |

#### 書き込み

| 形式 | HOSQ 型付き | Glaze 型付き | HOSQ DOM | Glaze generic | 参照ライブラリ |
|---|---:|---:|---:|---:|---:|
| JSON (nlohmann-json) | 226.0 | 305.5 | 1,144 | 332.7 | 5,664 |
| TOML (toml++) | 234.7 | 434.7 | 6,303 | 475.4 | 4,921 |
| YAML (rapidyaml) | 240.2 | 677.1 | 2,945 | 759.9 | 4,899 |
| MessagePack (msgpack-cxx) | 69.0 | 155.2 | 300.9 | 185.4 | 111.4 |
| CBOR (libcbor) | 70.1 | 152.1 | 281.6 | 176.8 | 1,734 |
| BSON (libbson) | 67.1 | 136.1 | 333.0 | — | 232.9 |
| FlexBuffers (flatbuffers) | 168.1 | — | 314.6 | — | 337.1 |

### long-unicode

#### 読み取り

| 形式 | HOSQ 型付き | Glaze 型付き | HOSQ DOM | Glaze generic | 参照ライブラリ |
|---|---:|---:|---:|---:|---:|
| JSON (nlohmann-json) | 288.4 | 658.8 | 1,938 | 1,061 | 5,462 |
| TOML (toml++) | 501.4 | 1,010 | 1,051 | 1,290 | 18,850 |
| YAML (rapidyaml) | 1,001 | 4,735 | 931.5 | 8,218 | 2,592 |
| MessagePack (msgpack-cxx) | 129.8 | 122.9 | 478.4 | 359.8 | 157.2 |
| CBOR (libcbor) | 133.6 | 128.7 | 473.3 | 413.6 | 2,021 |
| BSON (libbson) | 166.2 | 222.4 | 687.9 | — | 2,482 |
| FlexBuffers (flatbuffers) | 139.2 | — | 466.9 | — | 56.5 |

#### 書き込み

| 形式 | HOSQ 型付き | Glaze 型付き | HOSQ DOM | Glaze generic | 参照ライブラリ |
|---|---:|---:|---:|---:|---:|
| JSON (nlohmann-json) | 118.7 | 140.7 | 665.2 | 178.0 | 4,926 |
| TOML (toml++) | 129.7 | 340.3 | 2,951 | 367.5 | 6,196 |
| YAML (rapidyaml) | 130.4 | 1,108 | 2,931 | 1,176 | 4,807 |
| MessagePack (msgpack-cxx) | 77.2 | 153.6 | 408.8 | 183.2 | 112.3 |
| CBOR (libcbor) | 77.7 | 151.8 | 390.0 | 174.6 | 2,022 |
| BSON (libbson) | 74.5 | 135.8 | 445.7 | — | 231.2 |
| FlexBuffers (flatbuffers) | 172.4 | — | 321.6 | — | 338.2 |

## 測定条件

同一形式・ケース・シードでは全系列に同じ入力を使用した。表は、同一バイト列の反復をまとめた中央値を求め、さらに異なる入力間で中央値を取った値。型付き writer は各型のフィールド順で出力する。

BSON と FlexBuffers の参照 reader は入力を検証してビューを取得する。ほかの参照 reader は文書ツリーを構築する。参照 writer はレコードから出力を構築し、JSON・TOML・YAML・CBOR では中間ツリーの作成時間も含む。

対象は dev の作業ツリー（HEAD `edfe158dd4fd` とケース別ベンチマークの未コミット変更）。比較対象は Glaze 9.1.0。

```sh
nix run .#bench-report -- ./build/bench-report --seeds 16 --repetitions 5 --min-time=0.01s
```

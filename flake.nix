{
  description = "hosq: a C++20-native command line parser";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixpkgs-unstable";
    nixpkgs-tidy.url = "github:NixOS/nixpkgs/nixos-26.11";
    flake-parts.url = "github:hercules-ci/flake-parts";
  };

  outputs =
    inputs@{
      flake-parts,
      ...
    }:
    flake-parts.lib.mkFlake { inherit inputs; } {
      systems = [
        "x86_64-linux"
        "aarch64-linux"
        "x86_64-darwin"
        "aarch64-darwin"
      ];

      perSystem =
        { pkgs, ... }:
        let
          version = builtins.replaceStrings [ "\n" ] [ "" ] (builtins.readFile ./VERSION);
          clangTools = pkgs.clang-tools.override { enableLibcxx = true; };
          # Use the released lint tools independently of the compiler used for benchmarks.
          lintTools =
            inputs.nixpkgs-tidy.legacyPackages.${pkgs.stdenv.hostPlatform.system}.llvmPackages_23.clang-tools;
          clangTidy = pkgs.linkFarm "hosq-clang-tidy" (
            map
              (name: {
                name = "bin/${name}";
                # Read standard-library includes from the compilation database.
                # The clang-tidy wrapper also injects its own C++ library on Linux.
                path = "${lintTools}/bin/${name}${pkgs.lib.optionalString (name == "clang-tidy") "-unwrapped"}";
              })
              [
                "clang-tidy"
                "run-clang-tidy"
              ]
          );
          gtest = pkgs.gtest.override { stdenv = pkgs.libcxxStdenv; };
          googleBenchmark = pkgs.gbenchmark.override {
            stdenv = pkgs.libcxxStdenv;
            inherit gtest;
          };
          developmentTools = [
            clangTidy
            pkgs.llvmPackages.libcxxClang
            clangTools
            pkgs.cmake
            pkgs.ninja
            pkgs.python3
            gtest
          ];
          corpusSources = builtins.fromJSON (builtins.readFile ./conformance/sources.json);
          jsonCorpus = pkgs.fetchFromGitHub {
            owner = "nst";
            repo = "JSONTestSuite";
            inherit (corpusSources."nst/JSONTestSuite") rev;
            hash = "sha256-s2yMgVWq2DwibAjOvLKhGDbEwXm4yke/g4mp7u565H4=";
          };
          msgpackCorpus = pkgs.fetchFromGitHub {
            owner = "kawanet";
            repo = "msgpack-test-suite";
            inherit (corpusSources."kawanet/msgpack-test-suite") rev;
            hash = "sha256-3pH5mVUlMPVSsN5fxDoOFfUp3SKnxCmru+RBVRn0goY=";
          };
          bsonCorpus = pkgs.fetchFromGitHub {
            owner = "mongodb";
            repo = "specifications";
            inherit (corpusSources."mongodb/specifications") rev;
            hash = "sha256-mO3zKZfSlqV6nUU48NKn7JfO1kkYmRqOLJVVcR6tELU=";
          };
          tomlCorpus = pkgs.fetchFromGitHub {
            owner = "toml-lang";
            repo = "toml-test";
            inherit (corpusSources."toml-lang/toml-test") rev;
            hash = "sha256-HwRAQ7FJXIDIHDtrjxn/wa8wHpSWCTVohz/ID7Nj+Jk=";
          };
          cborCorpus = pkgs.fetchFromGitHub {
            owner = "cbor";
            repo = "test-vectors";
            inherit (corpusSources."cbor/test-vectors") rev;
            hash = "sha256-TBeO0CDDZ2KbdBmkqLMDW4DS1zMAB41yS3Rv9a6HpHk=";
          };
          yamlCorpus = pkgs.fetchFromGitHub {
            owner = "yaml";
            repo = "yaml-test-suite";
            inherit (corpusSources."yaml/yaml-test-suite") rev;
            hash = "sha256-zXJy/dvbxkR47gWcfD4iN8mdr2gGR/L37KbcdYy3rAM=";
          };
          corpusEnvironment = {
            HOSQ_JSON_CORPUS = jsonCorpus;
            HOSQ_MSGPACK_CORPUS = msgpackCorpus;
            HOSQ_BSON_CORPUS = bsonCorpus;
            HOSQ_TOML_CORPUS = tomlCorpus;
            HOSQ_CBOR_CORPUS = cborCorpus;
            HOSQ_YAML_CORPUS = yamlCorpus;
            HOSQ_FLATBUFFERS_CORPUS = pkgs.flatbuffers.src;
          };
          yyjsonSrc = pkgs.fetchFromGitHub {
            owner = "ibireme";
            repo = "yyjson";
            rev = "0.12.0";
            hash = "sha256-1CYnEgUMUc7eqdkv6M/KyL/MdVQBMov9HgLCycF6++w=";
          };
          glazeSrc = pkgs.fetchFromGitHub {
            owner = "stephenberry";
            repo = "glaze";
            rev = "v8.3.0";
            hash = "sha256-fP68d+m8xsZpH9Alku/MGBKHu9gKNGowsW7mw3nMzgU=";
          };
          glazeFormatsSrc = pkgs.fetchFromGitHub {
            owner = "stephenberry";
            repo = "glaze";
            rev = "v9.1.0";
            hash = "sha256-eL6Y2frjqttrGQuRbovrQumZ1nvzHyOtBFZDy6Grcz8=";
          };
          benchJsonBins = pkgs.stdenvNoCC.mkDerivation {
            pname = "hosq-bench-json";
            inherit version;
            src = ./.;
            nativeBuildInputs = [
              pkgs.llvmPackages.libcxxClang
              pkgs.cmake
              pkgs.ninja
            ];
            buildInputs = [ googleBenchmark ];
            configurePhase = ''
              runHook preConfigure
              cmake -S bench/studies/comparison -B build -G Ninja \
                -DCMAKE_BUILD_TYPE=Release \
                -DYYJSON_SOURCE=${yyjsonSrc}/src/yyjson.c \
                -DGLAZE_SOURCE_DIR=${glazeSrc}
              runHook postConfigure
            '';
            buildPhase = ''
              runHook preBuild
              cmake --build build -j"$NIX_BUILD_CORES"
              runHook postBuild
            '';
            installPhase = ''
              runHook preInstall
              mkdir -p "$out/bin"
              cp build/hosq_bench_* "$out/bin/"
              runHook postInstall
            '';
          };
          benchJsonApp = pkgs.writeShellApplication {
            name = "hosq-bench-json";
            text = ''
              bin_dir="${benchJsonBins}/bin"
              all_cases=(
                typed_owned
                id_only
                partial_fields
                partial_fields_randomize
                partial_fields_pretty
                all_fields
                all_fields_randomize
                all_fields_pretty
                all_fields_randomize_pretty
                dom
                writer
              )
              cases=()
              gbench_args=()
              parsing_flags=0
              for arg in "$@"; do
                if [ "$parsing_flags" -eq 1 ]; then
                  gbench_args+=("$arg")
                elif [ "$arg" = "--" ]; then
                  parsing_flags=1
                elif [ "$arg" = "--list" ] || [ "$arg" = "-l" ]; then
                  printf '%s\n' "''${all_cases[@]}"
                  exit 0
                elif [[ "$arg" == --* ]]; then
                  gbench_args+=("$arg")
                else
                  cases+=("$arg")
                fi
              done
              if [ "''${#cases[@]}" -eq 0 ]; then
                cases=("''${all_cases[@]}")
              fi
              for name in "''${cases[@]}"; do
                exe="$bin_dir/hosq_bench_$name"
                if [ ! -x "$exe" ]; then
                  echo "Unknown benchmark case: $name" >&2
                  echo "Available: ''${all_cases[*]}" >&2
                  exit 2
                fi
                echo "=== $name ==="
                "$exe" "''${gbench_args[@]}"
              done
            '';
          };
          # Linux adapters use libc++. Link toml++ statically so the library
          # and its callers share the same exception type information.
          benchTomlplusplus =
            if pkgs.stdenv.hostPlatform.isLinux then
              (pkgs.tomlplusplus.override { stdenv = pkgs.libcxxStdenv; }).overrideAttrs (old: {
                mesonFlags = (old.mesonFlags or [ ]) ++ [ "-Ddefault_library=static" ];
              })
            else
              pkgs.tomlplusplus;
          benchRapidyaml = pkgs.rapidyaml.override { stdenv = pkgs.libcxxStdenv; };
          benchFlatbuffers = pkgs.flatbuffers.override { stdenv = pkgs.libcxxStdenv; };
          benchFormatBuild = pkgs.stdenvNoCC.mkDerivation {
            pname = "hosq-bench-formats";
            inherit version;
            src = ./.;
            nativeBuildInputs = [
              pkgs.llvmPackages.libcxxClang
              pkgs.cmake
              pkgs.ninja
              pkgs.pkg-config
              pkgs.python3
            ];
            buildInputs = [
              googleBenchmark
              benchTomlplusplus
              benchRapidyaml
              pkgs.msgpack-cxx
              pkgs.libcbor
              pkgs.nlohmann_json
              pkgs.mongoc
              benchFlatbuffers
            ];
            configurePhase = ''
              runHook preConfigure
              cmake -S bench -B build -G Ninja \
                -DCMAKE_BUILD_TYPE=Release \
                -DYYJSON_SOURCE=${yyjsonSrc}/src/yyjson.c \
                -DHOSQ_BENCH_READ_DIR="''${HOSQ_BENCH_READ_DIR:-}" \
                -DHOSQ_BENCH_GLAZE_INCLUDE=${glazeFormatsSrc}/include
              runHook postConfigure
            '';
            buildPhase = ''
              runHook preBuild
              cmake --build build -j"$NIX_BUILD_CORES"
              runHook postBuild
            '';
            installPhase = ''
              runHook preInstall
              mkdir -p "$out/bin"
              cp build/hosq_bench_* "$out/bin/"
              runHook postInstall
            '';
          };
          benchInputs = benchFormatBuild.overrideAttrs {
            pname = "hosq-bench-inputs";
            buildPhase = ''
              cmake --build build --target bench_inputs -j"$NIX_BUILD_CORES"
            '';
            installPhase = ''
              cp -R build/read "$out"
            '';
          };
          benchFormatsBins = benchFormatBuild.overrideAttrs {
            HOSQ_BENCH_READ_DIR = benchInputs;
          };
          benchFormatsApp = pkgs.writeShellApplication {
            name = "hosq-bench-formats";
            text = ''
              bin_dir="${benchFormatsBins}/bin"
              all_formats=(
                json
                toml
                yaml
                msgpack
                cbor
                bson
                flexbuffers
              )
              formats=()
              gbench_args=()
              parsing_flags=0
              for arg in "$@"; do
                if [ "$parsing_flags" -eq 1 ]; then
                  gbench_args+=("$arg")
                elif [ "$arg" = "--" ]; then
                  parsing_flags=1
                elif [ "$arg" = "--list" ] || [ "$arg" = "-l" ]; then
                  printf '%s\n' "''${all_formats[@]}"
                  exit 0
                elif [[ "$arg" == --* ]]; then
                  gbench_args+=("$arg")
                else
                  formats+=("$arg")
                fi
              done
              if [ "''${#formats[@]}" -eq 0 ]; then
                formats=("''${all_formats[@]}")
              fi
              for name in "''${formats[@]}"; do
                exe="$bin_dir/hosq_bench_$name"
                if [ ! -x "$exe" ]; then
                  echo "Unknown format benchmark: $name" >&2
                  echo "Available: ''${all_formats[*]}" >&2
                  exit 2
                fi
                echo "=== $name ==="
                "$exe" "''${gbench_args[@]}"
              done
            '';
          };
          conformancePython = pkgs.python3.withPackages (ps: [
            ps.cbor2
            ps.flatbuffers
            ps.msgpack
            ps.pymongo
            ps.pyyaml
          ]);
          formatter = pkgs.writeShellApplication {
            name = "hosq-fmt";
            runtimeInputs = [
              pkgs.findutils
              pkgs.git
              pkgs.nixfmt
              clangTools
            ];
            text = ''
              if [ "''${1:-}" = "--ci" ]; then
                shift
                git ls-files -z -- '*.nix' | xargs -0 -r nixfmt --check
                git ls-files -z -- \
                  '*.c' '*.cc' '*.cpp' '*.cxx' '*.h' '*.hh' '*.hpp' '*.hxx' \
                  ':(exclude)include/hosq/third_party/**' \
                  ':(exclude)bench/studies/comparison/results/**' \
                  | xargs -0 -r clang-format --dry-run --Werror
              else
                git ls-files -z -- '*.nix' | xargs -0 -r nixfmt
                git ls-files -z -- \
                  '*.c' '*.cc' '*.cpp' '*.cxx' '*.h' '*.hh' '*.hpp' '*.hxx' \
                  ':(exclude)include/hosq/third_party/**' \
                  ':(exclude)bench/studies/comparison/results/**' \
                  | xargs -0 -r clang-format -i
              fi
            '';
          };
        in
        {
          inherit formatter;

          devShells = rec {
            default = pkgs.mkShellNoCC {
              packages = developmentTools;
            };
            ci = default;
            bench = pkgs.mkShellNoCC {
              inputsFrom = [ benchFormatBuild ];
              YYJSON_SOURCE = "${yyjsonSrc}/src/yyjson.c";
              HOSQ_BENCH_GLAZE_INCLUDE = "${glazeFormatsSrc}/include";
            };
            performance = pkgs.mkShellNoCC {
              packages = [
                pkgs.llvmPackages.libcxxClang
                pkgs.cmake
                pkgs.ninja
                pkgs.python3
                googleBenchmark
              ];
            };
            conformance = pkgs.mkShellNoCC (
              corpusEnvironment
              // {
                packages = [ conformancePython ] ++ developmentTools;
              }
            );
          };

          checks.format-conformance =
            pkgs.runCommand "hosq-format-conformance"
              (
                corpusEnvironment
                // {
                  nativeBuildInputs = [
                    pkgs.llvmPackages.libcxxClang
                    clangTools
                    conformancePython
                  ];
                  src = ./.;
                }
              )
              ''
                clang++ -std=c++20 -O1 -I"$src/include" "$src/tests/support/toml_conformance.cpp" -o toml_conformance
                clang++ -std=c++20 -O1 -I"$src/include" "$src/tests/support/writer_interop.cpp" -o writer_interop
                clang++ -std=c++20 -O1 -I"$src/include" "$src/conformance/probe.cpp" -o hosq_probe
                mkdir matrix-runners
                for fmt in json toml msgpack bson cbor flexbuffers yaml; do
                  clang++ -std=c++20 -O0 -I"$src/include" "-DHOSQ_MATRIX_FORMAT=\"$fmt\"" "$src/conformance/matrix/matrix_runner.cpp" -o "matrix-runners/$fmt"
                done
                clang++ -std=c++20 -O2 -I"$src/include" "$src/tests/json_corpus/probe.cpp" -o json_probe
                python3 "$src/tests/json_corpus/check.py" ./json_probe ${jsonCorpus}/test_parsing
                python3 "$src/conformance/check_msgpack.py" ./hosq_probe ${msgpackCorpus}
                python3 "$src/conformance/check_bson.py" matrix-runners/bson ./hosq_probe ${bsonCorpus}
                python3 "$src/tests/support/check_toml_conformance.py" ./toml_conformance ${tomlCorpus}
                python3 "$src/tests/support/check_writer_interop.py" ./writer_interop
                python3 "$src/conformance/check_cbor.py" ./hosq_probe ${cborCorpus}
                python3 "$src/conformance/check_flexbuffers.py" ./hosq_probe ${pkgs.flatbuffers.src}
                python3 "$src/conformance/check_yaml.py" ./hosq_probe ${yamlCorpus}
                python3 "$src/conformance/check_matrix.py" matrix-runners
                touch "$out"
              '';

          packages.bench-json = benchJsonBins;
          packages.bench-inputs = benchInputs;
          packages.bench-formats = benchFormatsBins;

          apps.generate-cases = {
            type = "app";
            program = pkgs.lib.getExe (
              pkgs.writeShellApplication {
                name = "hosq-generate-cases";
                runtimeInputs = [
                  conformancePython
                  clangTools
                ];
                runtimeEnv = corpusEnvironment;
                text = ''
                  export PYTHONDONTWRITEBYTECODE=1
                  exec python3 conformance/gen_matrix.py "$@"
                '';
              }
            );
          };

          apps.build = {
            type = "app";
            program =
              let
                # clangd reads CMake's commands without executing the Nix compiler wrapper.
                includes = [
                  "${gtest.dev}/include"
                  "${pkgs.llvmPackages.libcxx.dev}/include/c++/v1"
                ]
                ++ pkgs.lib.optional pkgs.stdenv.isDarwin "${pkgs.apple-sdk.sdkroot}/usr/include"
                ++ [ "${pkgs.lib.getDev pkgs.stdenv.cc.libc}/include" ];
              in
              toString (
                pkgs.writeShellScript "build-hosq" ''
                  set -euo pipefail
                  nix develop --command cmake -S . -B build -G Ninja \
                    -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
                    -DCMAKE_CXX_FLAGS=-stdlib=libc++ \
                    -DCXX_HOSQ_ENABLE_TEST=ON \
                    ${pkgs.lib.optionalString pkgs.stdenv.isDarwin "-DCMAKE_OSX_SYSROOT=${pkgs.apple-sdk.sdkroot}"} \
                    "-DCMAKE_CXX_STANDARD_INCLUDE_DIRECTORIES=${pkgs.lib.concatStringsSep ";" includes}"
                  nix develop --command cmake --build build "$@"
                ''
              );
          };
          apps.bench-json = {
            type = "app";
            program = "${benchJsonApp}/bin/hosq-bench-json";
          };
          apps.bench-report = {
            type = "app";
            program = pkgs.lib.getExe (
              pkgs.writeShellApplication {
                name = "hosq-bench-report";
                runtimeInputs = [ (pkgs.python3.withPackages (ps: [ ps.matplotlib ])) ];
                text = ''
                  export MPLBACKEND=Agg
                  exec python3 ${./bench}/tools/report.py ${benchFormatsBins}/bin "$@"
                '';
              }
            );
          };
          apps.bench-formats = {
            type = "app";
            program = "${benchFormatsApp}/bin/hosq-bench-formats";
          };

          packages.default = pkgs.stdenvNoCC.mkDerivation {
            pname = "hosq";
            inherit version;
            src = ./.;
            nativeBuildInputs = [
              clangTidy
              pkgs.llvmPackages.libcxxClang
              clangTools
              pkgs.cmake
              pkgs.ninja
              pkgs.python3
            ];
            buildInputs = [ gtest ];
            cmakeFlags = [
              "-G Ninja"
              "-DCMAKE_BUILD_TYPE=Release"
              "-DCXX_HOSQ_ENABLE_TEST=ON"
              "-DCXX_HOSQ_ENABLE_CLANG_TIDY=ON"
              "-DCXX_HOSQ_ENABLE_SANITIZERS=OFF"
            ];
            doCheck = true;
            checkPhase = ''
              runHook preCheck
              ctest --output-on-failure
              runHook postCheck
            '';
          };
        };
    };
}

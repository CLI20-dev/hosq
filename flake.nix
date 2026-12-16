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
              packages = [
                pkgs.llvmPackages.libcxxClang
                pkgs.cmake
                pkgs.ninja
                pkgs.gnumake
                pkgs.pkg-config
                pkgs.curl
                pkgs.python3
              ]
              ++ pkgs.lib.optional pkgs.stdenv.isLinux pkgs.openssl.dev;
              HOSQ_BENCH_TOOLS = "1";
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

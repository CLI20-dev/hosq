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
          toolchain = inputs.nixpkgs-tidy.legacyPackages.${pkgs.stdenv.hostPlatform.system};
          llvm = toolchain.llvmPackages_23;
          clangTools = llvm.clang-tools.override { enableLibcxx = true; };
          clangTidy = pkgs.linkFarm "hosq-clang-tidy" (
            map
              (name: {
                name = "bin/${name}";
                # Read standard-library includes from the compilation database.
                # The clang-tidy wrapper also injects its own C++ library on Linux.
                path = "${clangTools}/bin/${name}${pkgs.lib.optionalString (name == "clang-tidy") "-unwrapped"}";
              })
              [
                "clang-tidy"
                "run-clang-tidy"
              ]
          );
          gtest = pkgs.gtest.override { stdenv = llvm.libcxxStdenv; };
          developmentTools = [
            clangTidy
            llvm.libcxxClang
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
          runCheck =
            name:
            pkgs.runCommand "hosq-${name}" {
              nativeBuildInputs = [
                llvm.libcxxClang
                conformancePython
              ];
              src = ./.;
            };
          probe = runCheck "conformance-probe" ''
            clang++ -std=c++20 -O1 -I"$src/include" "$src/conformance/probe.cpp" -o "$out"
          '';
          corpora = {
            json = ''
              clang++ -std=c++20 -O2 -I"$src/include" "$src/tests/json_corpus/probe.cpp" -o json_probe
              python3 "$src/tests/json_corpus/check.py" ./json_probe ${jsonCorpus}/test_parsing
            '';
            toml = ''
              clang++ -std=c++20 -O1 -I"$src/include" "$src/tests/support/toml_conformance.cpp" -o toml_conformance
              python3 "$src/tests/support/check_toml_conformance.py" ./toml_conformance ${tomlCorpus}
            '';
            msgpack = ''python3 "$src/conformance/check_msgpack.py" ${probe} ${msgpackCorpus}'';
            bson = ''python3 "$src/conformance/check_bson.py" ./runner ${probe} ${bsonCorpus}'';
            cbor = ''python3 "$src/conformance/check_cbor.py" ${probe} ${cborCorpus}'';
            flexbuffers = ''python3 "$src/conformance/check_flexbuffers.py" ${probe} ${pkgs.flatbuffers.src}'';
            yaml = ''python3 "$src/conformance/check_yaml.py" ${probe} ${yamlCorpus}'';
          };
          matrix =
            pkgs.runCommand "hosq-matrix"
              (
                corpusEnvironment
                // {
                  nativeBuildInputs = [
                    conformancePython
                    clangTools
                  ];
                  src = pkgs.lib.fileset.toSource {
                    root = ./.;
                    fileset = pkgs.lib.fileset.unions [
                      ./.clang-format
                      ./conformance
                    ];
                  };
                }
              )
              ''
                python3 "$src/conformance/gen_matrix.py" --output-dir "$out/generated"
              '';
          conformanceChecks =
            pkgs.lib.mapAttrs' (
              fmt: corpus:
              pkgs.lib.nameValuePair "conformance-${fmt}" (
                runCheck "conformance-${fmt}" ''
                  clang++ -std=c++20 -O0 -I"$src/include" -I${matrix} '-DHOSQ_MATRIX_FORMAT="${fmt}"' "$src/conformance/matrix/matrix_runner.cpp" -o runner
                  ${corpus}
                  python3 "$src/conformance/check_matrix.py" ./runner ${matrix}/generated --format ${fmt}
                  touch "$out"
                ''
              )
            ) corpora
            // {
              writer-interop = runCheck "writer-interop" ''
                clang++ -std=c++20 -O1 -I"$src/include" "$src/tests/support/writer_interop.cpp" -o writer_interop
                python3 "$src/tests/support/check_writer_interop.py" ./writer_interop
                touch "$out"
              '';
            };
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
                  | xargs -0 -r clang-format --dry-run --Werror
              else
                git ls-files -z -- '*.nix' | xargs -0 -r nixfmt
                git ls-files -z -- \
                  '*.c' '*.cc' '*.cpp' '*.cxx' '*.h' '*.hh' '*.hpp' '*.hxx' \
                  ':(exclude)include/hosq/third_party/**' \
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
            conformance = pkgs.mkShellNoCC (
              corpusEnvironment
              // {
                packages = [ conformancePython ] ++ developmentTools;
              }
            );
          };

          checks = conformanceChecks // {
            format-conformance = pkgs.runCommand "hosq-format-conformance" {
              checks = builtins.attrValues conformanceChecks;
            } "touch $out";
          };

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
                  "${llvm.libcxx.dev}/include/c++/v1"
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
              llvm.libcxxClang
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

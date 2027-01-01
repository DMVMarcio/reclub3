#!/bin/bash
# The compiler that goes with the Linux package: clang and lld of the pinned version, from LLVM's own source, for x86
# alone and with nothing asked of the player's system but the C library. LLVM's ready build of lld wants a libxml2 that
# newer distributions no longer have, and both are four times the size. About twenty minutes, once.
#   tools/linux/toolchain.sh <folder for the source and the build> <folder to put clang-20 and lld in>
set -e
version=20.1.8
work=$1 to=$2
mkdir -p "$work" "$to"
cd "$work"
source=llvm-project-$version.src
[ -f $source.tar.xz ] || curl -fL -o $source.tar.xz.part \
    https://github.com/llvm/llvm-project/releases/download/llvmorg-$version/$source.tar.xz
[ -f $source.tar.xz ] || mv $source.tar.xz.part $source.tar.xz
[ -d $source ] || tar -xf $source.tar.xz $source/{llvm,clang,lld,cmake,third-party,libunwind}
cmake -G Ninja -S $source/llvm -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
    -DLLVM_ENABLE_PROJECTS="clang;lld" -DLLVM_TARGETS_TO_BUILD=X86 -DLLVM_ENABLE_LIBCXX=ON -DLLVM_USE_LINKER=lld \
    -DCMAKE_EXE_LINKER_FLAGS="-static-libstdc++ -static-libgcc -Wl,-Bstatic -lc++abi -l:libunwind.a -Wl,-Bdynamic -Wl,--gc-sections -s" \
    -DLLVM_ENABLE_LIBXML2=OFF -DLLVM_ENABLE_ZLIB=OFF -DLLVM_ENABLE_ZSTD=OFF -DLLVM_ENABLE_LIBEDIT=OFF \
    -DLLVM_ENABLE_LIBPFM=OFF -DLLVM_ENABLE_BINDINGS=OFF -DLLVM_ENABLE_PLUGINS=OFF -DCLANG_PLUGIN_SUPPORT=OFF \
    -DLLVM_ENABLE_PIC=OFF -DLLVM_INCLUDE_TESTS=OFF -DLLVM_INCLUDE_BENCHMARKS=OFF -DLLVM_INCLUDE_EXAMPLES=OFF \
    -DLLVM_INCLUDE_DOCS=OFF -DCLANG_ENABLE_STATIC_ANALYZER=OFF -DCLANG_ENABLE_ARCMT=OFF -DCLANG_INCLUDE_TESTS=OFF
nice ninja -C build -j "${JOBS:-$(nproc)}" clang lld
cp build/bin/clang-20 build/bin/lld "$to/"

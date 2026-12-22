# The permuter's compiler image: the same old GCC cc1 builds as tools/gcc-*-psx, built
# from source for the build VM's own architecture, so nothing run per candidate goes
# through Rosetta. tools/scripts/permute.sh builds it on first use (see image.sh).
#
# Only the permuter uses it. diff_func.sh, make build and make check keep the reference
# x86 compilers. tools/scripts/cc1_equiv.sh proves the two emit identical output; run it
# after any change here or to a preset.
#
# Sources and patches are those of https://github.com/decompals/old-gcc (which builds the
# x86 binaries in tools/gcc-*-psx), pinned by commit. tools/gcc-2.7.2-cdk-psx predates that
# repo's later psx patches for cdk, so cdk takes its patches and target from the commit that
# added it (8685c47). The other differences from its Dockerfiles are what a 64-bit host needs:
#   - real.h reads the words of a floating constant as 32-bit, not as host `long`
#     and copies a CONST_DOUBLE field by field (without these float literals become zero);
#   - its patches/xm-darwin.h as the host description (LP64 host, 32-bit HOST_WIDE_INT,
#     matching the i386 reference);
#   - -fsigned-char, because plain char is unsigned on ARM and signed on the x86 the
#     compiler was written for;
#   - -fno-strict-aliasing -fwrapv for 1990s C under a modern optimiser;
#   - -static -no-pie, which keeps code and heap below 4 GB for the K&R code that
#     passes pointers through implicitly declared functions.

# The base is deliberately an arm64-only repository and a dated tag. Anything that puts
# arm64 content behind the local ubuntu:24.04 (pulling it for arm64, or using a base that
# shares its layers) makes the legacy builder pick arm64 for the project's amd64
# `docker build`, which breaks every `make` target.
FROM arm64v8/ubuntu:noble-20250127 AS build
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
    ca-certificates build-essential byacc curl patch

ENV OLD_GCC=cf70ec58bce58128732062bc9930045c82904cbb
ENV OLD_GCC_CDK=8685c478dfc362ec9661875ded0e50fb7b53e119
WORKDIR /work
RUN curl -fsSL "https://github.com/decompals/old-gcc/archive/$OLD_GCC.tar.gz" | tar xz \
    && mv "old-gcc-$OLD_GCC" old-gcc \
    && curl -fsSL "https://github.com/decompals/old-gcc/archive/$OLD_GCC_CDK.tar.gz" | tar xz \
    && mv "old-gcc-$OLD_GCC_CDK" old-gcc-cdk \
    && curl -fsSLo gcc-2.7.2.tar.gz https://ftp.gnu.org/old-gnu/gcc/gcc-2.7.2.tar.gz \
    && curl -fsSLo gcc-2.6.0.tar.gz http://www.nic.funet.fi/index/gnu/funet/historical-funet-gnu-area-from-early-1990s/gcc-2.6.0.tar.gz \
    && curl -fsSLo b18.tar.gz https://github.com/decompals/old-gcc/releases/download/0.14/b18.tar.gz \
    && printf '%s  %s\n' \
        7cd8bce5c3aeec59a72ecc2d3d5123864a817b14cdbd0680b1a969c3bccc5da5 gcc-2.7.2.tar.gz \
        678b217098c40ea23c14ff36c42c6e1c85a375b1d9fa235525f209c826525695 gcc-2.6.0.tar.gz \
        de4cba44576a4de3b6f750a5a3559fe9e91de1a75ccdf02d41bcf71f76114144 b18.tar.gz | sha256sum -c - \
    && tar xzf gcc-2.7.2.tar.gz && tar xzf gcc-2.6.0.tar.gz && tar xzf b18.tar.gz

COPY build-cc1.sh /work/
RUN ./build-cc1.sh gcc-2.6.0-psx /work/gcc-2.6.0
RUN ./build-cc1.sh gcc-2.7.2-psx /work/gcc-2.7.2
RUN ./build-cc1.sh gcc-2.7.2-cdk-psx /work/cdk-gcc-b18

FROM arm64v8/ubuntu:noble-20250127
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
    python3 python3-toml binutils-mips-linux-gnu cpp-mips-linux-gnu \
    && rm -rf /var/lib/apt/lists/*
COPY --from=build /opt/cc1 /opt/cc1
# NB: gears and the scripts locate the project by this directory name.
WORKDIR /xenogears-decomp

#!/bin/bash
# build-cc1.sh <preset> <source dir>: one native cc1 into /opt/cc1/<preset>/.
# Called by the Dockerfile; the patch list per preset is old-gcc's Dockerfile for it.
set -euo pipefail
preset=$1
P=/work/old-gcc/patches
cd "$2"

p() { patch -s -u -p1 "$1" -i "$P/$2"; }
target=mips-sony-psx
extra=

case $preset in
gcc-2.7.2-cdk-psx)
    patch -s -u -p1 Makefile.in -i /work/old-gcc-cdk/patches/Makefile-2.7.2-cdk.in.patch
    p obstack.h obstack-2.7.2-cdk.h.patch
    p config/mips/mips.h mipsel-2.7-cdk.patch
    target=mips-linux-gnu
    # It stamps the building compiler's version into every .s: say the reference's.
    sed -i '/compiled by GNU C version/s/__VERSION__/"9.4.0"/' toplev.c
    ;;
gcc-2.7.2-psx)
    sed -i 's/include <varargs\.h>/include <stdarg.h>/g' *.c
    p obstack.h obstack-2.7.2.h.patch
    p configure configure.patch
    p config.sub config.sub.patch
    p config/mips/mips.h mipsel-2.7.patch
    patch -s -u -p1 < "$P/psx-2.5.7.patch"
    ;;
gcc-2.6.0-psx)
    sed -i 's/include <varargs\.h>/include <stdarg.h>/g' *.c
    p obstack.h obstack-2.7.2.h.patch
    p sdbout.c sdbout-2.6.0.c.patch
    p collect2.c collect2-2.6.0.c.patch
    p cccp.c cccp-2.6.0.c.patch
    p gcc.c gcc-2.6.0.c.patch
    p cp/g++.c g++-2.6.0.c.patch
    p config/mips/mips.h mipsel-2.6.patch
    patch -s -u -p1 < "$P/psx-2.5.7.patch"
    ;;
*)
    echo "build-cc1: unknown preset $preset" >&2
    exit 2
    ;;
esac

# These releases predate aarch64: configure as the i386 reference does, then swap the
# host description it chose for the LP64 one.
disable="--disable-gprof --disable-gdb --disable-werror"
[ "$preset" = gcc-2.6.0-psx ] && disable=
# shellcheck disable=SC2086
./configure --target=$target --prefix=/opt/cross --with-endian-little --with-gnu-as $disable \
    --host=i386-pc-linux --build=i386-pc-linux >/dev/null
for h in config.h hconfig.h tconfig.h; do
    [ -e $h ] || continue
    rm -f $h
    cp "$P/xm-darwin.h" $h
done

[ "$preset" = gcc-2.6.0-psx ] && extra="-Dbsd4_4 -Dmips -DHAVE_STRERROR"

# A CONST_DOUBLE's two words are copied as if the fields were adjacent ints. They are
# rtunion slots, pointer-sized here, so copy them one by one.
perl -0pi -e '
    my $x = qr/\(\(?\w+\)?\)/;
    s/bcopy \(\(char \*\) &CONST_DOUBLE_LOW ($x),\s*\(char \*\) &u, sizeof u\)/(u.i[0] = CONST_DOUBLE_LOW $1, u.i[1] = CONST_DOUBLE_HIGH $1)/g;
    s/bcopy \(\(char \*\) &u, \(char \*\) &CONST_DOUBLE_LOW ($x), sizeof u\)/(CONST_DOUBLE_LOW $1 = u.i[0], CONST_DOUBLE_HIGH $1 = u.i[1])/g;
    s/bcopy \(\(char \*\) &CONST_DOUBLE_LOW ($x),\s*\(char \*\) &value->un\.du, sizeof value->un\.du\)/(value->un.du.i[0] = CONST_DOUBLE_LOW $1, value->un.du.i[1] = CONST_DOUBLE_HIGH $1)/g;
' real.h emit-rtl.c varasm.c
if grep -n 'bcopy.*CONST_DOUBLE_LOW' real.h emit-rtl.c varasm.c; then echo "build-cc1: CONST_DOUBLE copies not patched" >&2; exit 1; fi

# A float's or double's target words, read through `long *` for a 32-bit host.
sed -i -E 's/\*\(long \*\) &f;/*(unsigned int *) \&f;/; s/\(\(long \*\) &in\)/((unsigned int *) \&in)/' real.h
[ "$(grep -c '(unsigned int \*) &' real.h)" -ge 5 ] || { echo "build-cc1: real.h not patched" >&2; exit 1; }
# __eprintf (old assert support) is not in glibc; the archive supplies it if referenced.
cc -std=gnu89 -w -c "$P/eprintf-darwin.c" -o /tmp/eprintf.o
ar rcs /tmp/libeprintf.a /tmp/eprintf.o

# Serial make: the parallel yacc rules race on y.tab.h.
make cc1 \
    CFLAGS="-std=gnu89 -w -O2 -fno-strict-aliasing -fwrapv -fsigned-char -fcommon -fno-pie -U_FORTIFY_SOURCE $extra" \
    LDFLAGS="-static -no-pie" CLIB=/tmp/libeprintf.a >/tmp/make.log 2>&1 || { tail -40 /tmp/make.log; exit 1; }

printf 'double d(void) { return 256.0; }\n' >/tmp/f.c
# old-gcc's smoke tests, and the float constant above.
T=/work/old-gcc/tests
# (256.0 is high word 0x40700000; a 64-bit slip leaves zeros or a memory load of zeros.)
./cc1 -quiet -O2 -msoft-float /tmp/f.c -o /tmp/f.s && grep -qE 'li\.d[[:space:]].*2\.56000000000000000000e\+?0*2' /tmp/f.s
./cc1 -quiet -O2 "$T/little_endian.c" -o /tmp/t.s && grep -qE 'lbu[[:space:]]\$2,0\(\$4\)' /tmp/t.s
./cc1 -quiet -O2 "$T/section_attribute.c" -o /dev/null
[ "$preset" = gcc-2.6.0-psx ] || { ./cc1 -quiet -O2 "$T/host_wide_int.c" -o /tmp/t.s && grep -qE '# 0x80000000$' /tmp/t.s; }

install -D -s cc1 "/opt/cc1/$preset/cc1"

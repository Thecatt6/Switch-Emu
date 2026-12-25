LIBNL_MODE=manual (run 51694549719)
```
configure.ac:9: installing 'build-aux/install-sh'
configure.ac:9: installing 'build-aux/missing'
libtoolize: putting auxiliary files in AC_CONFIG_AUX_DIR, 'build-aux'.
libtoolize: copying file 'build-aux/ltmain.sh'
libtoolize: putting macros in AC_CONFIG_MACRO_DIRS, 'm4'.
libtoolize: copying file 'm4/libtool.m4'
libtoolize: copying file 'm4/ltoptions.m4'
libtoolize: copying file 'm4/ltsugar.m4'
libtoolize: copying file 'm4/ltversion.m4'
libtoolize: copying file 'm4/lt~obsolete.m4'
configure.ac:64: warning: AC_COMPILE_IFELSE was called before AC_USE_SYSTEM_EXTENSIONS
./lib/autoconf/specific.m4:364: AC_USE_SYSTEM_EXTENSIONS is expanded from...
configure.ac:64: the top level
configure.ac:45: installing 'build-aux/ar-lib'
configure.ac:45: installing 'build-aux/compile'
configure.ac:70: installing 'build-aux/config.guess'
configure.ac:70: installing 'build-aux/config.sub'
configure.ac:43: installing 'build-aux/install-sh'
configure.ac:43: installing 'build-aux/missing'
Makefile.am: installing 'build-aux/depcomp'
parallel-tests: installing 'build-aux/test-driver'
ork/Switch-Emu/Switch-Emu/libnl-libnl3_11_0/doc)
configure: running /bin/bash ./configure --disable-option-checking '--prefix=/home/runner/work/Switch-Emu/Switch-Emu/libnl-libnl3_11_0/out'  '--host=aarch64-linux-android' 'CC=aarch64-linux-android24-clang' '--enable-static' '--disable-shared' '--disable-cli' '--disable-pthreads' '--disable-docs' 'host_alias=aarch64-linux-android' --cache-file=/dev/null --srcdir=.
checking for a BSD-compatible install... /usr/bin/install -c
checking whether build environment is sane... yes
checking for aarch64-linux-android-strip... no
checking for strip... strip
checking for a race-free mkdir -p... /usr/bin/mkdir -p
checking for gawk... gawk
checking whether make sets $(MAKE)... yes
checking whether make supports nested variables... yes
checking whether make supports nested variables... (cached) yes
checking for a sed that does not truncate output... /usr/bin/sed
checking for grep that handles long lines and -e... /usr/bin/grep
checking for egrep... /usr/bin/grep -E
checking for python... yes
checking for doxygen... no
checking for dot... no
configure: WARNING: *** graphviz not found, disabling building of API reference
checking for asciidoc... no
configure: WARNING: *** asciidoc not found, disabling building of guides
checking for source-highlight... no
configure: WARNING: *** source-highlight not found, disabling building of guides
checking for mscgen... no
configure: WARNING: *** mscgen not found, get it at http://www.mcternan.me.uk/mscgen/
configure: WARNING: *** Disabling building of guides
checking for pygmentize... yes
configure: WARNING: *** Disabling API linking due to missing doxygen package
checking that generated files are newer than configure... done
configure: creating ./config.status
config.status: creating Doxyfile
config.status: creating Makefile

libnl 3.11.0 configuration:
    --enable-pthreads=no
    --enable-static=yes

    --enable-debug=yes
    --enable-cli=no

    check: no
    CXX: g++ (only used for tests)

orrkk((ccoonnsstt  cchhar* _Noanrn*u l_lN o_n_nsu)l;l
       _| _^s
);
      | ^
In file included from In file included from lib/cache_mngr.clib/addr.c::2924:
:
In file included from In file included from ./include/nl-default.h./include/nl-default.h::88:
:
./include/base/nl-base-utils.h./include/base/nl-base-utils.h::669669::1717::  error: error: use of undeclared identifier 'in_addr_t'use of undeclared identifier 'in_addr_t'

    669669 |  |                                 rreettuurrnn  ssiizzeeooff((iinn__aaddddrr__tt));;

            | |                               ^                              ^

In file included from In file included from lib/attr.clib/cache.c::646:
:
In file included from In file included from ./include/nl-default.h./include/nl-default.h::88:
:
./include/base/nl-base-utils.h./include/base/nl-base-utils.h::669669::1717::  error: error: use of undeclared identifier 'in_addr_t'use of undeclared identifier 'in_addr_t'

    669669 |  |                                 rreettuurrnn  ssiizzeeooff((iinn__aaddddrr__tt));;

            | |                               ^                              ^

./include/base/nl-base-utils.h./include/base/nl-base-utils.h::678678::22::  error: error: unknown type name 'in_addr_t'unknown type name 'in_addr_t'

    678678 |  |                 iinn__aaddddrr__tt  aaddddrr44;;

            | |         ^        ^

./include/base/nl-base-utils.h./include/base/nl-base-utils.h::678678::22::  error: error: unknown type name 'in_addr_t'unknown type name 'in_addr_t'

    678678 |  |                 iinn__aaddddrr__tt  aaddddrr44;;

            | |         ^        ^

8 errors generated.
8 errors generated.
8 errors generated.
make: *** [Makefile:4317: lib/libnl_3_la-addr.lo] Error 1
make: *** Waiting for unfinished jobs....
8 errors generated.
make: *** [Makefile:4338: lib/libnl_3_la-cache_mngr.lo] Error 1
make: *** [Makefile:4324: lib/libnl_3_la-attr.lo] Error 1
make: *** [Makefile:4331: lib/libnl_3_la-cache.lo] Error 1
PKG_CONFIG_PATH environment variable
Package 'libnl-3.0', required by 'virtual:world', not found
  CC  ../src/crypto/md5.c
Package libnl-3.0 was not found in the pkg-config search path.
Perhaps you should add the directory containing `libnl-3.0.pc'
to the PKG_CONFIG_PATH environment variable
Package 'libnl-3.0', required by 'virtual:world', not found
  CC  ../src/crypto/sha1-internal.c
  CC  ../src/crypto/md5-internal.c
Package libnl-3.0 was not found in the pkg-config search path.
Perhaps you should add the directory containing `libnl-3.0.pc'
to the PKG_CONFIG_PATH environment variable
Package 'libnl-3.0', required by 'virtual:world', not found
Package libnl-3.0 was not found in the pkg-config search path.
Perhaps you should add the directory containing `libnl-3.0.pc'
to the PKG_CONFIG_PATH environment variable
Package 'libnl-3.0', required by 'virtual:world', not found
  CC  ../src/tls/bignum.c
Package libnl-3.0 was not found in the pkg-config search path.
Perhaps you should add the directory containing `libnl-3.0.pc'
to the PKG_CONFIG_PATH environment variable
Package 'libnl-3.0', required by 'virtual:world', not found
  CC  ../src/crypto/md4-internal.c
Package libnl-3.0 was not found in the pkg-config search path.
Perhaps you should add the directory containing `libnl-3.0.pc'
to the PKG_CONFIG_PATH environment variable
Package 'libnl-3.0', required by 'virtual:world', not found
  CC  ../src/crypto/rc4.c
Package libnl-3.0 was not found in the pkg-config search path.
Perhaps you should add the directory containing `libnl-3.0.pc'
to the PKG_CONFIG_PATH environment variable
Package 'libnl-3.0', required by 'virtual:world', not found
  CC  ../src/crypto/sha256.c
Package libnl-3.0 was not found in the pkg-config search path.
Perhaps you should add the directory containing `libnl-3.0.pc'
to the PKG_CONFIG_PATH environment variable
Package 'libnl-3.0', required by 'virtual:world', not found
  CC  ../src/crypto/des-internal.c
  CC  ../src/crypto/sha256-prf.c
Package libnl-3.0 was not found in the pkg-config search path.
Perhaps you should add the directory containing `libnl-3.0.pc'
to the PKG_CONFIG_PATH environment variable
Package 'libnl-3.0', required by 'virtual:world', not found
Package libnl-3.0 was not found in the pkg-config search path.
Perhaps you should add the directory containing `libnl-3.0.pc'
to the PKG_CONFIG_PATH environment variable
Package 'libnl-3.0', required by 'virtual:world', not found
  CC  ../src/crypto/sha256-kdf.c
Package libnl-3.0 was not found in the pkg-config search path.
Perhaps you should add the directory containing `libnl-3.0.pc'
to the PKG_CONFIG_PATH environment variable
Package 'libnl-3.0', required by 'virtual:world', not found
  CC  ../src/crypto/sha256-internal.c
Package libnl-3.0 was not found in the pkg-config search path.
Perhaps you should add the directory containing `libnl-3.0.pc'
to the PKG_CONFIG_PATH environment variable
Package 'libnl-3.0', required by 'virtual:world', not found
  CC  ../src/crypto/sha384-internal.c
Package libnl-3.0 was not found in the pkg-config search path.
Perhaps you should add the directory containing `libnl-3.0.pc'
to the PKG_CONFIG_PATH environment variable
Package 'libnl-3.0', required by 'virtual:world', not found
  CC  ../src/crypto/sha512-internal.c
Package libnl-3.0 was not found in the pkg-config search path.
Perhaps you should add the directory containing `libnl-3.0.pc'
to the PKG_CONFIG_PATH environment variable
Package 'libnl-3.0', required by 'virtual:world', not found
  CC  ../src/utils/base64.c
  CC  ../src/crypto/random.c
Package libnl-3.0 was not found in the pkg-config search path.
Perhaps you should add the directory containing `libnl-3.0.pc'
to the PKG_CONFIG_PATH environment variable
Package 'libnl-3.0', required by 'virtual:world', not found
Package libnl-3.0 was not found in the pkg-config search path.
Perhaps you should add the directory containing `libnl-3.0.pc'
to the PKG_CONFIG_PATH environment variable
Package 'libnl-3.0', required by 'virtual:world', not found
  CC  ../src/tls/asn1.c
Package libnl-3.0 was not found in the pkg-config search path.
Perhaps you should add the directory containing `libnl-3.0.pc'
to the PKG_CONFIG_PATH environment variable
Package 'libnl-3.0', required by 'virtual:world', not found
  CC  ../src/ap/comeback_token.c
Package libnl-3.0 was not found in the pkg-config search path.
Perhaps you should add the directory containing `libnl-3.0.pc'
to the PKG_CONFIG_PATH environment variable
Package 'libnl-3.0', required by 'virtual:world', not found
  CC  ../src/ap/wmm.c
Package libnl-3.0 was not found in the pkg-config search path.
Perhaps you should add the directory containing `libnl-3.0.pc'
to the PKG_CONFIG_PATH environment variable
Package 'libnl-3.0', required by 'virtual:world', not found
  CC  ../src/pasn/pasn_responder.c
Package libnl-3.0 was not found in the pkg-config search path.
Perhaps you should add the directory containing `libnl-3.0.pc'
to the PKG_CONFIG_PATH environment variable
Package 'libnl-3.0', required by 'virtual:world', not found
  CC  ../src/ap/ap_list.c
Package libnl-3.0 was not found in the pkg-config search path.
Perhaps you should add the directory containing `libnl-3.0.pc'
to the PKG_CONFIG_PATH environment variable
Package 'libnl-3.0', required by 'virtual:world', not found
  CC  ../src/pasn/pasn_common.c
Package libnl-3.0 was not found in the pkg-config search path.
Perhaps you should add the directory containing `libnl-3.0.pc'
to the PKG_CONFIG_PATH environment variable
Package 'libnl-3.0', required by 'virtual:world', not found
  CC  ../src/ap/ieee802_11_ht.c
Package libnl-3.0 was not found in the pkg-config search path.
Perhaps you should add the directory containing `libnl-3.0.pc'
to the PKG_CONFIG_PATH environment variable
Package 'libnl-3.0', required by 'virtual:world', not found
  CC  ../src/ap/hw_features.c
  CC  ../src/drivers/driver_common.c
  CC  ../src/ap/dfs.c
  CC  ../src/ap/ieee802_11.c
  CC  ../src/ap/acs.c
  LD  hostapd
```

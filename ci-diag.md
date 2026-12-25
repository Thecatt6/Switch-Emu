LIBNL_MODE=manual (run 51693899731)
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

vm/prebuilt/linux-x86_64/bin/../sysroot/usr/include/arpa/inet.h:41:1: error: unknown type name 'in_addr_t'
   41 | in_addr_t inet_lnaof(struct in_addr __addr);
      | ^
/home/runner/work/Switch-Emu/Switch-Emu/android-ndk-r27c/toolchains/llvm/prebuilt/linux-x86_64/bin/../sysroot/usr/include/arpa/inet.h:42:30: error: unknown type name 'in_addr_t'
   42 | struct in_addr inet_makeaddr(in_addr_t __net, in_addr_t __host);
      |                              ^
/home/runner/work/Switch-Emu/Switch-Emu/android-ndk-r27c/toolchains/llvm/prebuilt/linux-x86_64/bin/../sysroot/usr/include/arpa/inet.h:42:47: error: unknown type name 'in_addr_t'
   42 | struct in_addr inet_makeaddr(in_addr_t __net, in_addr_t __host);
      |                                               ^
8 errors generated.
/home/runner/work/Switch-Emu/Switch-Emu/android-ndk-r27c/toolchains/llvm/prebuilt/linux-x86_64/bin/../sysroot/usr/include/arpa/inet.h:43:1: error: unknown type name 'in_addr_t'
   43 | in_addr_t inet_netof(struct in_addr __addr);
      | ^
8 errors generated.
/home/runner/work/Switch-Emu/Switch-Emu/android-ndk-r27c/toolchains/llvm/prebuilt/linux-x86_64/bin/../sysroot/usr/include/arpa/inet.h:44:1: error: unknown type name 'in_addr_t'
   44 | in_addr_t inet_network(const char* _Nonnull __s);
      | ^
In file included from lib/attr.c:6:
In file included from ./include/nl-default.h:8:
./include/base/nl-base-utils.h:669:17: error: use of undeclared identifier 'in_addr_t'
  669 |                 return sizeof(in_addr_t);
      |                               ^
./include/base/nl-base-utils.h:678:2: error: unknown type name 'in_addr_t'
  678 |         in_addr_t addr4;
      |         ^
make: *** [Makefile:4317: lib/libnl_3_la-addr.lo] Error 1
make: *** Waiting for unfinished jobs....
make: *** [Makefile:4338: lib/libnl_3_la-cache_mngr.lo] Error 1
8 errors generated.
make: *** [Makefile:4331: lib/libnl_3_la-cache.lo] Error 1
8 errors generated.
make: *** [Makefile:4324: lib/libnl_3_la-attr.lo] Error 1
nner/work/Switch-Emu/Switch-Emu/hostapd-2.11/build/hostapd/src/common/dpp_pkex.o:(dpp_pkex_rx_exchange_req)
>>> referenced by dpp_pkex.c:535 (../src/common/dpp_pkex.c:535)
>>>               /home/runner/work/Switch-Emu/Switch-Emu/hostapd-2.11/build/hostapd/src/common/dpp_pkex.o:(dpp_pkex_rx_exchange_req)
>>> referenced 3 more times

ld.lld: error: undefined symbol: crypto_ec_deinit
>>> referenced by dpp_pkex.c:157 (../src/common/dpp_pkex.c:157)
>>>               /home/runner/work/Switch-Emu/Switch-Emu/hostapd-2.11/build/hostapd/src/common/dpp_pkex.o:(dpp_pkex_init)
>>> referenced by dpp_pkex.c:574 (../src/common/dpp_pkex.c:574)
>>>               /home/runner/work/Switch-Emu/Switch-Emu/hostapd-2.11/build/hostapd/src/common/dpp_pkex.o:(dpp_pkex_rx_exchange_req)
>>> referenced by dpp_pkex.c:897 (../src/common/dpp_pkex.c:897)
>>>               /home/runner/work/Switch-Emu/Switch-Emu/hostapd-2.11/build/hostapd/src/common/dpp_pkex.o:(dpp_pkex_rx_exchange_resp)
>>> referenced 9 more times

ld.lld: error: undefined symbol: crypto_ec_point_from_bin
>>> referenced by dpp_pkex.c:450 (../src/common/dpp_pkex.c:450)
>>>               /home/runner/work/Switch-Emu/Switch-Emu/hostapd-2.11/build/hostapd/src/common/dpp_pkex.o:(dpp_pkex_rx_exchange_req)
>>> referenced by dpp_pkex.c:806 (../src/common/dpp_pkex.c:806)
>>>               /home/runner/work/Switch-Emu/Switch-Emu/hostapd-2.11/build/hostapd/src/common/dpp_pkex.o:(dpp_pkex_rx_exchange_resp)

ld.lld: error: undefined symbol: crypto_ec_point_is_at_infinity
>>> referenced by dpp_pkex.c:452 (../src/common/dpp_pkex.c:452)
>>>               /home/runner/work/Switch-Emu/Switch-Emu/hostapd-2.11/build/hostapd/src/common/dpp_pkex.o:(dpp_pkex_rx_exchange_req)
>>> referenced by dpp_pkex.c:456 (../src/common/dpp_pkex.c:456)
>>>               /home/runner/work/Switch-Emu/Switch-Emu/hostapd-2.11/build/hostapd/src/common/dpp_pkex.o:(dpp_pkex_rx_exchange_req)
>>> referenced by dpp_pkex.c:808 (../src/common/dpp_pkex.c:808)
>>>               /home/runner/work/Switch-Emu/Switch-Emu/hostapd-2.11/build/hostapd/src/common/dpp_pkex.o:(dpp_pkex_rx_exchange_resp)
>>> referenced 3 more times

ld.lld: error: undefined symbol: crypto_ec_point_is_on_curve
>>> referenced by dpp_pkex.c:453 (../src/common/dpp_pkex.c:453)
>>>               /home/runner/work/Switch-Emu/Switch-Emu/hostapd-2.11/build/hostapd/src/common/dpp_pkex.o:(dpp_pkex_rx_exchange_req)
>>> referenced by dpp_pkex.c:457 (../src/common/dpp_pkex.c:457)
>>>               /home/runner/work/Switch-Emu/Switch-Emu/hostapd-2.11/build/hostapd/src/common/dpp_pkex.o:(dpp_pkex_rx_exchange_req)
>>> referenced by dpp_pkex.c:809 (../src/common/dpp_pkex.c:809)
>>>               /home/runner/work/Switch-Emu/Switch-Emu/hostapd-2.11/build/hostapd/src/common/dpp_pkex.o:(dpp_pkex_rx_exchange_resp)
>>> referenced 1 more times

ld.lld: error: undefined symbol: crypto_ec_point_invert
>>> referenced by dpp_pkex.c:454 (../src/common/dpp_pkex.c:454)
>>>               /home/runner/work/Switch-Emu/Switch-Emu/hostapd-2.11/build/hostapd/src/common/dpp_pkex.o:(dpp_pkex_rx_exchange_req)
>>> referenced by dpp_pkex.c:810 (../src/common/dpp_pkex.c:810)
>>>               /home/runner/work/Switch-Emu/Switch-Emu/hostapd-2.11/build/hostapd/src/common/dpp_pkex.o:(dpp_pkex_rx_exchange_resp)
>>> referenced by dpp_crypto.c:2371 (../src/common/dpp_crypto.c:2371)
>>>               /home/runner/work/Switch-Emu/Switch-Emu/hostapd-2.11/build/hostapd/src/common/dpp_crypto.o:(dpp_decrypt_e_id)

ld.lld: error: undefined symbol: crypto_ec_prime_len
>>> referenced by dpp_pkex.c:497 (../src/common/dpp_pkex.c:497)
>>>               /home/runner/work/Switch-Emu/Switch-Emu/hostapd-2.11/build/hostapd/src/common/dpp_pkex.o:(dpp_pkex_rx_exchange_req)

ld.lld: error: undefined symbol: crypto_ec_key_set_pub
>>> referenced by dpp_pkex.c:496 (../src/common/dpp_pkex.c:496)
>>>               /home/runner/work/Switch-Emu/Switch-Emu/hostapd-2.11/build/hostapd/src/common/dpp_pkex.o:(dpp_pkex_rx_exchange_req)
>>> referenced by dpp_pkex.c:829 (../src/common/dpp_pkex.c:829)
>>>               /home/runner/work/Switch-Emu/Switch-Emu/hostapd-2.11/build/hostapd/src/common/dpp_pkex.o:(dpp_pkex_rx_exchange_resp)
>>> referenced by dpp_crypto.c:245 (../src/common/dpp_crypto.c:245)
>>>               /home/runner/work/Switch-Emu/Switch-Emu/hostapd-2.11/build/hostapd/src/common/dpp_crypto.o:(dpp_set_pubkey_point)
>>> referenced 4 more times

ld.lld: error: undefined symbol: crypto_ec_key_debug_print
>>> referenced by dpp_crypto.c:84 (../src/common/dpp_crypto.c:84)
>>>               /home/runner/work/Switch-Emu/Switch-Emu/hostapd-2.11/build/hostapd/src/common/dpp_crypto.o:(dpp_debug_print_key)
>>> referenced by dpp_crypto.c:84 (../src/common/dpp_crypto.c:84)
>>>               /home/runner/work/Switch-Emu/Switch-Emu/hostapd-2.11/build/hostapd/src/common/dpp_crypto.o:(dpp_gen_keypair)
>>> referenced by dpp_crypto.c:84 (../src/common/dpp_crypto.c:84)
>>>               /home/runner/work/Switch-Emu/Switch-Emu/hostapd-2.11/build/hostapd/src/common/dpp_crypto.o:(dpp_pkex_derive_Qi)
>>> referenced 4 more times

ld.lld: error: undefined symbol: crypto_ec_key_get_ecprivate_key
>>> referenced by dpp_backup.c:155 (../src/common/dpp_backup.c:155)
>>>               /home/runner/work/Switch-Emu/Switch-Emu/hostapd-2.11/build/hostapd/src/common/dpp_backup.o:(dpp_build_enveloped_data)
>>> referenced by dpp_crypto.c:86 (../src/common/dpp_crypto.c:86)
>>>               /home/runner/work/Switch-Emu/Switch-Emu/hostapd-2.11/build/hostapd/src/common/dpp_crypto.o:(dpp_debug_print_key)
>>> referenced by dpp_backup.c:46 (../src/common/dpp_backup.c:46)
>>>               /home/runner/work/Switch-Emu/Switch-Emu/hostapd-2.11/build/hostapd/src/common/dpp_backup.o:(dpp_build_enveloped_data)
>>> referenced 11 more times

ld.lld: error: too many errors emitted, stopping now (use --error-limit=0 to see all errors)
clang: error: linker command failed with exit code 1 (use -v to see invocation)
make: *** [Makefile:1310: hostapd] Error 1
```

LIBNL_MODE=manual (run 51693310616)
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

  | ^
/home/runner/work/Switch-Emu/Switch-Emu/android-ndk-r27c/toolchains/llvm/prebuilt/linux-x86_64/bin/../sysroot/usr/include/arpa/inet.h:43:1: error: unknown type name 'in_addr_t'
   43 | in_addr_t inet_netof(struct in_addr __addr);
      | ^
./include/base/nl-base-utils.h:678:2: error: unknown type name 'in_addr_t'
  678 |         in_addr_t addr4;
      |         ^
/home/runner/work/Switch-Emu/Switch-Emu/android-ndk-r27c/toolchains/llvm/prebuilt/linux-x86_64/bin/../sysroot/usr/include/arpa/inet.h:44:1: error: unknown type name 'in_addr_t'
   44 | in_addr_t inet_network(const char* _Nonnull __s);
      | ^
/home/runner/work/Switch-Emu/Switch-Emu/android-ndk-r27c/toolchains/llvm/prebuilt/linux-x86_64/bin/../sysroot/usr/include/arpa/inet.h:44:1: error: unknown type name 'in_addr_t'
   44 | in_addr_t inet_network(const char* _Nonnull __s);
      | ^
In file included from lib/addr.c:24:
In file included from ./include/nl-default.h:8:
./include/base/nl-base-utils.h:669:17: error: use of undeclared identifier 'in_addr_t'
  669 |                 return sizeof(in_addr_t);
      |                               ^
In file included from lib/cache.c:46:
In file included from ./include/nl-default.h:8:
./include/base/nl-base-utils.h:669:17: error: use of undeclared identifier 'in_addr_t'
  669 |                 return sizeof(in_addr_t);
      |                               ^
./include/base/nl-base-utils.h:678:2: error: unknown type name 'in_addr_t'
  678 |         in_addr_t addr4;
      |         ^
./include/base/nl-base-utils.h:678:2: error: unknown type name 'in_addr_t'
  678 |         in_addr_t addr4;
      |         ^
8 errors generated.
8 errors generated.
8 errors generated.
make: *** [Makefile:4338: lib/libnl_3_la-cache_mngr.lo] Error 1
make: *** Waiting for unfinished jobs....
make: *** [Makefile:4324: lib/libnl_3_la-attr.lo] Error 1
make: *** [Makefile:4317: lib/libnl_3_la-addr.lo] Error 1
8 errors generated.
make: *** [Makefile:4331: lib/libnl_3_la-cache.lo] Error 1
name[IFNAMSIZ];
      |             ^
In file included from ../src/drivers/driver_hostap.c:23:
../src/drivers/priv_netlink.h:39:9: warning: 'NLM_F_REQUEST' macro redefined [-Wmacro-redefined]
   39 | #define NLM_F_REQUEST 1
      |         ^
/home/runner/work/Switch-Emu/Switch-Emu/android-ndk-r27c/toolchains/llvm/prebuilt/linux-x86_64/bin/../sysroot/usr/include/linux/netlink.h:49:9: note: previous definition is here
   49 | #define NLM_F_REQUEST 0x01
      |         ^
In file included from ../src/drivers/driver_hostap.c:23:
../src/drivers/priv_netlink.h:48:9: warning: 'NLMSG_ALIGNTO' macro redefined [-Wmacro-redefined]
   48 | #define NLMSG_ALIGNTO 4
      |         ^
/home/runner/work/Switch-Emu/Switch-Emu/android-ndk-r27c/toolchains/llvm/prebuilt/linux-x86_64/bin/../sysroot/usr/include/linux/netlink.h:67:9: note: previous definition is here
   67 | #define NLMSG_ALIGNTO 4U
      |         ^
In file included from ../src/drivers/driver_hostap.c:23:
../src/drivers/priv_netlink.h:51:9: warning: 'NLMSG_LENGTH' macro redefined [-Wmacro-redefined]
   51 | #define NLMSG_LENGTH(len) ((len) + NLMSG_ALIGN(sizeof(struct nlmsghdr)))
      |         ^
/home/runner/work/Switch-Emu/Switch-Emu/android-ndk-r27c/toolchains/llvm/prebuilt/linux-x86_64/bin/../sysroot/usr/include/linux/netlink.h:70:9: note: previous definition is here
   70 | #define NLMSG_LENGTH(len) ((len) + NLMSG_HDRLEN)
      |         ^
In file included from ../src/drivers/driver_hostap.c:23:
../src/drivers/priv_netlink.h:53:9: warning: 'NLMSG_DATA' macro redefined [-Wmacro-redefined]
   53 | #define NLMSG_DATA(nlh) ((void*) (((char*) nlh) + NLMSG_LENGTH(0)))
      |         ^
/home/runner/work/Switch-Emu/Switch-Emu/android-ndk-r27c/toolchains/llvm/prebuilt/linux-x86_64/bin/../sysroot/usr/include/linux/netlink.h:72:9: note: previous definition is here
   72 | #define NLMSG_DATA(nlh) ((void *) (((char *) nlh) + NLMSG_HDRLEN))
      |         ^
In file included from ../src/drivers/driver_hostap.c:23:
../src/drivers/priv_netlink.h:54:9: warning: 'NLMSG_NEXT' macro redefined [-Wmacro-redefined]
   54 | #define NLMSG_NEXT(nlh,len) ((len) -= NLMSG_ALIGN((nlh)->nlmsg_len), \
      |         ^
/home/runner/work/Switch-Emu/Switch-Emu/android-ndk-r27c/toolchains/llvm/prebuilt/linux-x86_64/bin/../sysroot/usr/include/linux/netlink.h:73:9: note: previous definition is here
   73 | #define NLMSG_NEXT(nlh,len) ((len) -= NLMSG_ALIGN((nlh)->nlmsg_len), (struct nlmsghdr *) (((char *) (nlh)) + NLMSG_ALIGN((nlh)->nlmsg_len)))
      |         ^
In file included from ../src/drivers/driver_hostap.c:23:
../src/drivers/priv_netlink.h:57:9: warning: 'NLMSG_OK' macro redefined [-Wmacro-redefined]
   57 | #define NLMSG_OK(nlh,len) ((len) >= (int) sizeof(struct nlmsghdr) && \
      |         ^
/home/runner/work/Switch-Emu/Switch-Emu/android-ndk-r27c/toolchains/llvm/prebuilt/linux-x86_64/bin/../sysroot/usr/include/linux/netlink.h:74:9: note: previous definition is here
   74 | #define NLMSG_OK(nlh,len) ((len) >= (int) sizeof(struct nlmsghdr) && (nlh)->nlmsg_len >= sizeof(struct nlmsghdr) && (nlh)->nlmsg_len <= (len))
      |         ^
In file included from ../src/drivers/driver_hostap.c:23:
../src/drivers/priv_netlink.h:76:8: error: redefinition of 'sockaddr_nl'
   76 | struct sockaddr_nl
      |        ^
/home/runner/work/Switch-Emu/Switch-Emu/android-ndk-r27c/toolchains/llvm/prebuilt/linux-x86_64/bin/../sysroot/usr/include/linux/netlink.h:36:8: note: previous definition is here
   36 | struct sockaddr_nl {
      |        ^
In file included from ../src/drivers/driver_hostap.c:23:
../src/drivers/priv_netlink.h:84:8: error: redefinition of 'nlmsghdr'
   84 | struct nlmsghdr
      |        ^
/home/runner/work/Switch-Emu/Switch-Emu/android-ndk-r27c/toolchains/llvm/prebuilt/linux-x86_64/bin/../sysroot/usr/include/linux/netlink.h:42:8: note: previous definition is here
   42 | struct nlmsghdr {
      |        ^
../src/drivers/driver_hostap.c:218:15: error: variable has incomplete type 'struct ifreq'
  218 |         struct ifreq ifr;
      |                      ^
../src/drivers/driver_hostap.c:218:9: note: forward declaration of 'struct ifreq'
  218 |         struct ifreq ifr;
      |                ^
../src/drivers/driver_hostap.c:353:15: error: variable has incomplete type 'struct ifreq'
  353 |         struct ifreq ifr;
      |                      ^
../src/drivers/driver_hostap.c:353:9: note: forward declaration of 'struct ifreq'
  353 |         struct ifreq ifr;
      |                ^
../src/drivers/driver_hostap.c:385:17: error: no member named 'ifr_name' in 'struct iwreq'
  385 |         os_strlcpy(iwr.ifr_name, drv->iface, IFNAMSIZ);
      |                    ~~~ ^
../src/drivers/driver_hostap.c:502:17: error: no member named 'ifr_name' in 'struct iwreq'
  502 |         os_strlcpy(iwr.ifr_name, drv->iface, IFNAMSIZ);
      |                    ~~~ ^
../src/drivers/driver_hostap.c:560:17: error: no member named 'ifr_name' in 'struct iwreq'
  560 |         os_strlcpy(iwr.ifr_name, drv->iface, IFNAMSIZ);
      |                    ~~~ ^
../src/drivers/driver_hostap.c:921:17: error: no member named 'ifr_name' in 'struct iwreq'
  921 |         os_strlcpy(iwr.ifr_name, drv->iface, IFNAMSIZ);
      |                    ~~~ ^
../src/drivers/driver_hostap.c:1068:17: error: no member named 'ifr_name' in 'struct iwreq'
 1068 |         os_strlcpy(iwr.ifr_name, drv->iface, IFNAMSIZ);
      |                    ~~~ ^
6 warnings and 12 errors generated.
  CC  ../src/ap/ieee802_11_he.c
Package libnl-3.0 was not found in the pkg-config search path.
Perhaps you should add the directory containing `libnl-3.0.pc'
to the PKG_CONFIG_PATH environment variable
Package 'libnl-3.0', required by 'virtual:world', not found
make: *** [../src/build.rules:86: /home/runner/work/Switch-Emu/Switch-Emu/hostapd-2.11/build/hostapd/src/drivers/driver_hostap.o] Error 1
make: *** Waiting for unfinished jobs....
  CC  ../src/ap/ctrl_iface_ap.c
  CC  ctrl_iface.c
  CC  ../src/drivers/driver_nl80211.c
```

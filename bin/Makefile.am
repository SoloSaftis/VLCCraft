# Building vlccraft
#
if BUILD_VLC
if HAVE_OSX
bin_PROGRAMS = vlccraft-osx
noinst_PROGRAMS = vlccraft-osx-static
else
bin_PROGRAMS = vlccraft
noinst_PROGRAMS = vlccraft-static
endif
endif
EXTRA_DIST = vlc_win32_rc.rc.in
CLEANFILES = vlc_win32_rc.rc

SUFFIXES = .rc.in .rc

AM_CPPFLAGS = $(CPPFLAGS_vlc)
AM_CFLAGS = $(CFLAGS_vlc)
noinst_LTLIBRARIES =
if HAVE_DBUS
AM_CPPFLAGS += -DHAVE_DBUS
endif
if HAVE_EMSCRIPTEN
AM_CFLAGS += -sMAIN_MODULE=1
endif

#
# Main vlccraft executable
#
vlccraft_LDADD = ../lib/libvlc.la ../src/libvlccore.la
vlccraft_CPPFLAGS = $(AM_CPPFLAGS)
if !HAVE_WIN32
vlccraft_SOURCES = vlc.c override.c
vlccraft_LDADD += $(LIBDL)
else
vlccraft_SOURCES = winvlc.c
EXTRA_vlccraft_DEPENDENCIES = vlc_win32_rc.$(OBJEXT)
vlccraft_LDFLAGS = -mwindows -Wc,-static
vlccraft_LDADD += -lole32 vlc_win32_rc.$(OBJEXT)
libbreakpad_wrapper_la_SOURCES = breakpad.cpp
libbreakpad_wrapper_la_LIBADD = $(BREAKPAD_LIBS)
libbreakpad_wrapper_la_LDFLAGS = -static
libbreakpad_wrapper_la_CXXFLAGS = $(AM_CXXFLAGS) $(BREAKPAD_CFLAGS) -DBREAKPAD_URL=\"@BREAKPAD_URL@\"
if HAVE_BREAKPAD
noinst_LTLIBRARIES += libbreakpad_wrapper.la
vlccraft_LDADD += libbreakpad_wrapper.la -lstdc++ -lwininet
EXTRA_vlccraft_DEPENDENCIES += libbreakpad_wrapper.la
vlccraft_CPPFLAGS += -DHAVE_BREAKPAD
endif
endif

vlccraft_osx_SOURCES = darwinvlc.m
vlccraft_osx_CPPFLAGS = $(AM_CPPFLAGS)
vlccraft_osx_LDFLAGS = $(LDFLAGS_vlc) -Wl,-framework,CoreFoundation,-framework,Cocoa
vlccraft_osx_LDFLAGS += -Xlinker -rpath -Xlinker "$(libdir)"
if HAVE_BREAKPAD
vlccraft_osx_LDFLAGS += -Wl,-framework,Breakpad
vlccraft_osx_OBJCFLAGS = -F$(CONTRIB_DIR)/Frameworks
vlccraft_osx_CPPFLAGS += -DHAVE_BREAKPAD
endif
vlccraft_osx_LDADD = ../lib/libvlc.la

vlccraft_osx_static_SOURCES = $(vlccraft_osx_SOURCES)
vlccraft_osx_static_CPPFLAGS = $(vlccraft_osx_CPPFLAGS)
vlccraft_osx_static_OBJCFLAGS = $(AM_OBJCFLAGS) \
	-DTOP_BUILDDIR=\"$(abs_top_builddir)\" \
	-DTOP_SRCDIR=\"$(abs_top_srcdir)\" \
	$(NULL)
vlccraft_osx_static_LDFLAGS = $(vlccraft_osx_LDFLAGS) -static
vlccraft_osx_static_LDFLAGS += -Xlinker -rpath -Xlinker "@executable_path/../lib/.libs/"
vlccraft_osx_static_LDFLAGS += -Xlinker -rpath -Xlinker "@executable_path/../src/.libs/"
vlccraft_osx_static_LDFLAGS += -Xlinker -rpath -Xlinker "@executable_path/../Frameworks/"
vlccraft_osx_static_LDADD = $(vlccraft_osx_LDADD)
if HAVE_BREAKPAD
vlccraft_osx_static_LDFLAGS += -Wl,-framework,Breakpad
vlccraft_osx_static_OBJCFLAGS += -F$(CONTRIB_DIR)/Frameworks
endif


#
# Static (debug) vlccraft executable
#
vlccraft_static_SOURCES = $(vlccraft_SOURCES)
vlccraft_static_CFLAGS = $(AM_CFLAGS) \
	-DTOP_BUILDDIR=\"$(abs_top_builddir)\" \
	-DTOP_SRCDIR=\"$(abs_top_srcdir)\" \
	$(NULL)
vlccraft_static_CPPFLAGS = $(vlccraft_CPPFLAGS)
EXTRA_vlccraft_static_DEPENDENCIES = $(EXTRA_vlccraft_DEPENDENCIES)
vlccraft_static_LDADD = $(vlccraft_LDADD)
vlccraft_static_LDFLAGS = $(vlccraft_LDFLAGS) -no-install -static

#
# Root wrapper
#
if BUILD_VLC
if !HAVE_WIN32
if !HAVE_OS2
bin_PROGRAMS += vlccraft-wrapper
endif
endif
endif
vlccraft_wrapper_SOURCES = rootwrap.c
vlccraft_wrapper_LDADD = $(SOCKET_LIBS)

vlc_win32_rc.rc: $(top_builddir)/config.status vlc_win32_rc.rc.in
	cd "$(top_builddir)" && \
	$(SHELL) ./config.status --file="bin/$@"

vlc_win32_rc.$(OBJEXT): vlc_win32_rc.rc $(top_builddir)/extras/package/win32/vlccraft.exe.manifest
	$(WINDRES) --include-dir $(top_srcdir)/share/icons --include-dir $(top_builddir)/extras/package/win32 -i $< -o $@

#
# Plug-ins cache generator
#
if HAVE_DYNAMIC_PLUGINS
pkglibexec_PROGRAMS = vlc-cache-gen
endif
vlc_cache_gen_SOURCES = cachegen.c
vlc_cache_gen_LDADD = \
	$(GNUGETOPT_LIBS) \
	../compat/libcompat.la \
	../lib/libvlc.la ../src/libvlccore.la
if HAVE_WIN32
vlc_cache_gen_LDADD += vlc_win32_rc.$(OBJEXT)
vlc_cache_gen_LDFLAGS = -Wc,-static
EXTRA_vlc_cache_gen_DEPENDENCIES = vlc_win32_rc.$(OBJEXT)
endif

if HAVE_PARTIAL_LINKING
AM_CPPFLAGS += -DVLC_PARTIAL_LINKING -I $(builddir)/../modules/
if !HAVE_WIN32
vlccraft_SOURCES += vlc_static_modules.c
endif
vlccraft_osx_SOURCES += vlc_static_modules.c
vlccraft_LDADD += ../modules/libvlc_static_modules.la
vlccraft_osx_LDADD += ../modules/libvlc_static_modules.la
endif

#
# Plug-ins cache
#
if HAVE_DYNAMIC_PLUGINS
noinst_DATA = ../modules/plugins.dat
endif
MOSTLYCLEANFILES = $(noinst_DATA)

if HAVE_OSX
if BUILD_VLC
install-data-local:
	cd "$(DESTDIR)$(bindir)"; mv vlccraft-osx vlccraft

endif
endif

.PHONY: ../modules/plugins.dat

../modules/plugins.dat: vlc-cache-gen$(EXEEXT)
	$(AM_V_at)rm -f ../modules/plugins.dat
	$(AM_V_GEN)if test "$(build)" = "$(host)"; then \
		./vlc-cache-gen$(EXEEXT) `cd "../modules" ; pwd -P` ; \
	else \
		echo "Cross-compilation: cache generation skipped!" ; \
	fi

include preparser/Makefile.am

# LIBAACS
# Built as a DLL beside the player on Windows, where libbluray loads it by
# name. It contains no keys.

AACS_VERSION := 0.11.1
AACS_URL := $(VIDEOLAN)/libaacs/$(AACS_VERSION)/libaacs-$(AACS_VERSION).tar.bz2

ifdef BUILD_DISCS
ifdef HAVE_WIN32
ifndef HAVE_WINSTORE
PKGS += aacs
endif
endif
endif

DEPS_aacs = gcrypt $(DEPS_gcrypt)

$(TARBALLS)/libaacs-$(AACS_VERSION).tar.bz2:
	$(call download,$(AACS_URL))

.sum-aacs: libaacs-$(AACS_VERSION).tar.bz2

aacs: libaacs-$(AACS_VERSION).tar.bz2 .sum-aacs
	$(UNPACK)
	$(APPLY) $(SRC)/aacs/0001-mmc-stop-on-Windows-too-when-AACS-is-not-active.patch
	$(MOVE)

# The package has no separate compiler runtime libraries, so they are linked in.
AACS_CONF := --enable-shared --disable-static \
	--with-libgcrypt-prefix=$(PREFIX) --with-gpg-error-prefix=$(PREFIX)
AACS_MAKE := bin_PROGRAMS= LDFLAGS="$(LDFLAGS) -Wc,-static"

.aacs: aacs
	$(MAKEBUILDDIR)
	# The parser generator writes here before make creates the folder.
	mkdir -p $(BUILD_DIR)/src/file
	$(MAKECONFIGURE) $(AACS_CONF)
	+$(MAKEBUILD) $(AACS_MAKE)
	+$(MAKEBUILD) $(AACS_MAKE) install
	$(STRIP) -o $(PREFIX)/bin/libaacs.dll $(PREFIX)/bin/libaacs-0.dll
	touch $@

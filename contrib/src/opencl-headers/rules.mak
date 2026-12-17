# Only the Khronos declarations are needed. OpenCL is loaded from System32
# when the active D3D11 adapter exposes Intel subgroup matrix operations.
OPENCL_HEADERS_VERSION := 2025.06.13
OPENCL_HEADERS_URL := $(GITHUB)/KhronosGroup/OpenCL-Headers/archive/refs/tags/v$(OPENCL_HEADERS_VERSION).tar.gz

ifdef HAVE_WIN32
ifeq ($(ARCH),x86_64)
ifndef HAVE_WINSTORE
PKGS += opencl-headers
endif
endif
endif

$(TARBALLS)/OpenCL-Headers-$(OPENCL_HEADERS_VERSION).tar.gz:
	$(call download_pkg,$(OPENCL_HEADERS_URL),opencl-headers)

.sum-opencl-headers: OpenCL-Headers-$(OPENCL_HEADERS_VERSION).tar.gz

opencl-headers: OpenCL-Headers-$(OPENCL_HEADERS_VERSION).tar.gz .sum-opencl-headers
	$(UNPACK)
	$(MOVE)

.opencl-headers: opencl-headers
	mkdir -p $(PREFIX)/include/CL
	cp $</CL/*.h $(PREFIX)/include/CL/
	touch $@

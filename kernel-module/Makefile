# SPDX-License-Identifier: GPL-2.0
# nexmon_montx.ko - companion module for the Pixel 7 Pro BCM4389 Nexmon monitor mode.
#
# Out-of-tree kbuild. The module must be built against the running kernel's source
# tree and build output (CONFIG_MODVERSIONS=y, CONFIG_CFI_CLANG=y), e.g.
#
#   make -C <kernel-src> O=<kernel-out> M="$PWD" LLVM=1 LLVM_IAS=1 modules
#
# scripts/build_montx.sh wraps this invocation and runs the modversions / KCFI checks.

obj-m := nexmon_montx.o

KERNEL_SRC ?=
KERNEL_OUT ?=
THIS_DIR := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
KBUILD_ARGS := $(if $(KERNEL_SRC),-C $(KERNEL_SRC)) $(if $(KERNEL_OUT),O=$(KERNEL_OUT)) M=$(THIS_DIR) LLVM=1 LLVM_IAS=1

.PHONY: all clean

all:
	$(if $(KERNEL_SRC),,$(error set KERNEL_SRC=<kernel source tree> [KERNEL_OUT=<build output>]))
	$(MAKE) $(KBUILD_ARGS) modules

clean:
	$(if $(KERNEL_SRC),,$(error set KERNEL_SRC=<kernel source tree> [KERNEL_OUT=<build output>]))
	$(MAKE) $(KBUILD_ARGS) clean

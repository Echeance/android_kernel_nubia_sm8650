# SPDX-License-Identifier: GPL-2.0
#
# ZTE touchscreen framework (ztp) + Goodix THP driver, imported from the
# official ZTE NX779J (qvymir) kernel source drop (6.1.90). Builds zte_tpd.ko
# exactly like stock, but only with the THP backend.
#
ccflags-y += -I$(srctree)/drivers/vendor/common/touchscreen_v2/ztp/

zte_tpd-y := ztp_core.o ztp_report_algo.o ztp_state_change.o ztp_lineage.o
zte_tpd-$(CONFIG_TOUCHSCREEN_UFP_MAC) += ztp_ufp.o

zte_tpd-$(CONFIG_TOUCHSCREEN_GOODIX_BRL_THP) += \
	goodix_berlin_driver_THP/goodix_thp.o \
	goodix_berlin_driver_THP/goodix_thp_spi.o \
	goodix_berlin_driver_THP/goodix_common_interface.o

obj-$(CONFIG_ZTE_TOUCHSCREEN_V2) += zte_tpd.o

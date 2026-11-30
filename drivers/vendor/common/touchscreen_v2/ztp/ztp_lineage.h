/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _ZTP_LINEAGE_H_
#define _ZTP_LINEAGE_H_

enum {
	ZTP_LINEAGE_GESTURE_SINGLE = 0,
	ZTP_LINEAGE_GESTURE_DOUBLE,
	ZTP_LINEAGE_GESTURE_FOD,
	ZTP_LINEAGE_GESTURE_MAX,
};

int ztp_lineage_init(void);
void ztp_lineage_exit(void);
void ztp_lineage_report_gesture(int gesture);
void ztp_lineage_lcd_on(void);

#endif /* _ZTP_LINEAGE_H_ */

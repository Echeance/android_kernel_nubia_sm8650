// SPDX-License-Identifier: GPL-2.0
/*
 * LineageOS compatibility layer for the ZTE ztp touch framework (qvymir / NX779J).
 *
 * The nubia sm8650 common userspace (touch HAL, sensors HAL tap/udfps sensors,
 * TouchscreenRotation) was written for the RM9 Pro goodix_ts driver and expects:
 *   /sys/devices/platform/goodix_ts.0/rotation          (w)  display rotation 0..3
 *   /sys/devices/platform/goodix_ts.0/rate_boost        (rw) high touch polling rate
 *   /sys/devices/platform/goodix_ts.0/gesture/{double,single,fod}_en       (rw)
 *   /sys/devices/platform/goodix_ts.0/gesture/{double,single,fod}_pressed  (r, sysfs_notify)
 * On qvymir the touch runs in THP mode through zte_tpd (ztp core + goodix THP), which
 * only exposes /proc/touchscreen/... and reports gestures through uevents. This file
 * registers a "goodix_ts.0" platform device carrying the expected attributes and
 * forwards them to the ztp callbacks.
 *
 *   double_en -> wake_gesture (double tap)
 *   single_en -> single_aod   (single tap)
 *   fod_en    -> single_tap   (finger on the UDFPS area while the screen is off)
 *   rate_boost=1 -> tp_report_rate=4 (960 Hz, interpolated from 480 Hz) + play_game=1
 *                   (game mode is what makes the driver re-apply the rate after resume)
 *   rate_boost=0 -> play_game=0 (driver goes back to 240 Hz) + tp_report_rate=1
 *
 * Gesture arming vs. the THP suspend sequence:
 * The ZTE stack treats gestures as persistent settings: the IC enters gesture mode at
 * suspend only if a gesture was armed while the screen was on, and a change made while
 * suspended is only stored and applied at the next resume. The Lineage sensors HAL does
 * the opposite: SystemUI's DozeSensors enable the tap/udfps sensors ~200 ms after the
 * panel blanked (the touch is already powered off) and disable them again during the
 * wake-up, which overwrote the value stored for the next resume. Nothing was ever armed.
 * So the hardware arming is decoupled from the HAL requests:
 *   - an enable arms the gesture (applied at the next resume if it came in suspend);
 *   - a disable is never forwarded (wake-up teardown, one-shot sensors disabled by the
 *     HAL right after firing); gesture_en[] alone stops the reports;
 *   - at each screen-on, a gesture the HAL did not ask for during the last screen-off
 *     period is disarmed (user turned the setting off).
 * Limitation: after boot or after turning a setting on, the gesture works from the
 * second screen-off on.
 */

#include <linux/atomic.h>
#include <linux/delay.h>
#include <linux/kernel.h>
#include <linux/device.h>
#include <linux/mutex.h>
#include <linux/platform_device.h>
#include <linux/sysfs.h>
#include "ztp_common.h"
#include "ztp_lineage.h"

extern atomic_t current_lcd_state;

#define ZTP_LINEAGE_RATE_BOOST	4	/* tp_freq_960Hz */
#define ZTP_LINEAGE_RATE_NORMAL	1	/* tp_freq_240Hz (driver default) */

static struct platform_device *lineage_pdev;
/* LOW-19: gesture reports using lineage_pdev right now (exit() waits for them) */
static atomic_t lineage_reporters = ATOMIC_INIT(0);
static DEFINE_MUTEX(lineage_lock);

static bool gesture_en[ZTP_LINEAGE_GESTURE_MAX];
static bool gesture_armed[ZTP_LINEAGE_GESTURE_MAX];	/* arming requested to the backend */
static bool gesture_seen_off[ZTP_LINEAGE_GESTURE_MAX];	/* HAL enabled it since last screen-on */
static bool gesture_pressed[ZTP_LINEAGE_GESTURE_MAX];
static const char * const gesture_pressed_name[ZTP_LINEAGE_GESTURE_MAX] = {
	[ZTP_LINEAGE_GESTURE_SINGLE] = "single_pressed",
	[ZTP_LINEAGE_GESTURE_DOUBLE] = "double_pressed",
	[ZTP_LINEAGE_GESTURE_FOD] = "fod_pressed",
};
static bool rate_boost;
static int rotation;
/* LOW-17: written before the THP backend was attached (cdev->private NULL ~1 s after probe):
 * applied at the next screen-on instead of being lost. */
static bool rotation_pending;
static bool rate_boost_pending;

/* The THP backend fills cdev->private and the callbacks ~1 s after probe. */
static struct ztp_device *ztp_lineage_cdev(void)
{
	struct ztp_device *cdev = tpd_cdev;

	if (!cdev || !cdev->private)
		return NULL;
	return cdev;
}

static void ztp_lineage_apply_gesture(int gesture, bool enable)
{
	struct ztp_device *cdev = ztp_lineage_cdev();

	if (!cdev)
		return;

	switch (gesture) {
	case ZTP_LINEAGE_GESTURE_DOUBLE:
		if (cdev->wake_gesture)
			cdev->wake_gesture(cdev, enable ? 1 : 0);
		break;
	case ZTP_LINEAGE_GESTURE_SINGLE:
		if (cdev->set_singleaod)
			cdev->set_singleaod(cdev, enable ? 5 : 0);
		break;
	case ZTP_LINEAGE_GESTURE_FOD:
		if (cdev->set_singletap)
			cdev->set_singletap(cdev, enable ? 5 : 0);
		break;
	}
}

static void ztp_lineage_apply_rate_boost(bool enable)
{
	struct ztp_device *cdev = ztp_lineage_cdev();

	if (!cdev || !cdev->set_tp_report_rate || !cdev->set_play_game) {
		rate_boost_pending = true;
		return;
	}
	rate_boost_pending = false;

	if (enable) {
		cdev->set_tp_report_rate(cdev, ZTP_LINEAGE_RATE_BOOST);
		cdev->set_play_game(cdev, 1);
	} else {
		cdev->set_play_game(cdev, 0);
		cdev->set_tp_report_rate(cdev, ZTP_LINEAGE_RATE_NORMAL);
	}
}

void ztp_lineage_report_gesture(int gesture)
{
	struct platform_device *pdev;

	if (gesture < 0 || gesture >= ZTP_LINEAGE_GESTURE_MAX)
		return;

	/* LOW-19: announce the use, then take one snapshot (exit() clears it, then waits) */
	atomic_inc(&lineage_reporters);
	smp_mb__after_atomic();
	pdev = READ_ONCE(lineage_pdev);
	if (!pdev || !READ_ONCE(gesture_en[gesture])) {
		atomic_dec(&lineage_reporters);
		return;
	}

	WRITE_ONCE(gesture_pressed[gesture], true);
	sysfs_notify(&pdev->dev.kobj, "gesture", gesture_pressed_name[gesture]);
	atomic_dec(&lineage_reporters);
	pr_info("tpd_lineage: %s\n", gesture_pressed_name[gesture]);
}

/* ---- gesture/ group ---- */

static ssize_t gesture_en_show(int gesture, char *buf)
{
	return sysfs_emit(buf, "%d\n", READ_ONCE(gesture_en[gesture]) ? 1 : 0);
}

static ssize_t gesture_en_store(int gesture, const char *buf, size_t count)
{
	bool val;

	if (kstrtobool(buf, &val))
		return -EINVAL;

	mutex_lock(&lineage_lock);
	WRITE_ONCE(gesture_pressed[gesture], false);
	WRITE_ONCE(gesture_en[gesture], val);
	if (val) {
		if (atomic_read(&current_lcd_state) != SCREEN_ON)
			gesture_seen_off[gesture] = true;
		gesture_armed[gesture] = true;
		ztp_lineage_apply_gesture(gesture, true);
	}
	/*
	 * Disables are never forwarded: the HAL tears its doze sensors down at every wake-up,
	 * and the tap/udfps sensors are one-shot (the HAL disables them right after they fired,
	 * screen still off). gesture_en[] alone stops the reports; ztp_lineage_lcd_on() disarms
	 * a gesture that was not requested again during the screen-off period.
	 */
	mutex_unlock(&lineage_lock);

	return count;
}

/* Called by the ztp state machine when the panel turns on (before the HAL teardown). */
void ztp_lineage_lcd_on(void)
{
	int g;

	if (!lineage_pdev)
		return;

	mutex_lock(&lineage_lock);
	for (g = 0; g < ZTP_LINEAGE_GESTURE_MAX; g++) {
		if (gesture_armed[g] && !gesture_seen_off[g]) {
			gesture_armed[g] = false;
			ztp_lineage_apply_gesture(g, false);
			pr_info("tpd_lineage: %s disarmed (not requested while screen off)\n",
				gesture_pressed_name[g]);
		} else if (gesture_armed[g]) {
			/* re-assert: the backend may have been probed after the first request */
			ztp_lineage_apply_gesture(g, true);
		}
		gesture_seen_off[g] = false;
	}
	if (rotation_pending) {
		struct ztp_device *cdev = ztp_lineage_cdev();

		if (cdev && cdev->set_display_rotation) {
			rotation_pending = false;
			cdev->display_rotation = rotation;
			cdev->set_display_rotation(cdev, rotation);
			pr_info("tpd_lineage: pending rotation %d applied\n", rotation);
		}
	}
	/*
	 * Only a pending "on" is replayed: "off" is the driver default, and replaying it would
	 * override what init/the power HAL wrote to /proc/touchscreen meanwhile (480 Hz profile).
	 */
	if (rate_boost_pending && !rate_boost)
		rate_boost_pending = false;
	if (rate_boost_pending) {
		ztp_lineage_apply_rate_boost(true);
		if (!rate_boost_pending)
			pr_info("tpd_lineage: pending rate_boost applied\n");
	}
	mutex_unlock(&lineage_lock);
}

static ssize_t gesture_pressed_show(int gesture, char *buf)
{
	return sysfs_emit(buf, "%d\n", READ_ONCE(gesture_pressed[gesture]) ? 1 : 0);
}

#define ZTP_LINEAGE_GESTURE_ATTRS(_name, _id)					\
static ssize_t _name##_en_show(struct device *dev,				\
		struct device_attribute *attr, char *buf)			\
{										\
	return gesture_en_show(_id, buf);					\
}										\
static ssize_t _name##_en_store(struct device *dev,				\
		struct device_attribute *attr, const char *buf, size_t count)	\
{										\
	return gesture_en_store(_id, buf, count);				\
}										\
static ssize_t _name##_pressed_show(struct device *dev,			\
		struct device_attribute *attr, char *buf)			\
{										\
	return gesture_pressed_show(_id, buf);					\
}										\
static DEVICE_ATTR_RW(_name##_en);						\
static DEVICE_ATTR_RO(_name##_pressed)

ZTP_LINEAGE_GESTURE_ATTRS(single, ZTP_LINEAGE_GESTURE_SINGLE);
ZTP_LINEAGE_GESTURE_ATTRS(double, ZTP_LINEAGE_GESTURE_DOUBLE);
ZTP_LINEAGE_GESTURE_ATTRS(fod, ZTP_LINEAGE_GESTURE_FOD);

static struct attribute *gesture_attrs[] = {
	&dev_attr_single_en.attr,
	&dev_attr_single_pressed.attr,
	&dev_attr_double_en.attr,
	&dev_attr_double_pressed.attr,
	&dev_attr_fod_en.attr,
	&dev_attr_fod_pressed.attr,
	NULL,
};

static const struct attribute_group gesture_group = {
	.name = "gesture",
	.attrs = gesture_attrs,
};

/* ---- top level ---- */

static ssize_t rotation_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	return sysfs_emit(buf, "%d\n", READ_ONCE(rotation));
}

static ssize_t rotation_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	struct ztp_device *cdev;
	int val;

	if (kstrtoint(buf, 10, &val) || val < 0 || val > 3)
		return -EINVAL;

	mutex_lock(&lineage_lock);
	WRITE_ONCE(rotation, val);
	cdev = ztp_lineage_cdev();
	if (cdev && cdev->set_display_rotation) {
		rotation_pending = false;
		cdev->display_rotation = val;
		cdev->set_display_rotation(cdev, val);
	} else {
		rotation_pending = true;
	}
	mutex_unlock(&lineage_lock);

	return count;
}
static DEVICE_ATTR_RW(rotation);

static ssize_t rate_boost_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	return sysfs_emit(buf, "%d\n", READ_ONCE(rate_boost) ? 1 : 0);
}

static ssize_t rate_boost_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	bool val;

	if (kstrtobool(buf, &val))
		return -EINVAL;

	mutex_lock(&lineage_lock);
	WRITE_ONCE(rate_boost, val);
	ztp_lineage_apply_rate_boost(val);
	mutex_unlock(&lineage_lock);

	return count;
}
static DEVICE_ATTR_RW(rate_boost);

static struct attribute *lineage_attrs[] = {
	&dev_attr_rotation.attr,
	&dev_attr_rate_boost.attr,
	NULL,
};

static const struct attribute_group lineage_group = {
	.attrs = lineage_attrs,
};

static const struct attribute_group *lineage_groups[] = {
	&lineage_group,
	&gesture_group,
	NULL,
};

int ztp_lineage_init(void)
{
	struct platform_device *pdev;
	int ret;

	if (lineage_pdev)
		return 0;

	pdev = platform_device_alloc("goodix_ts", 0);
	if (!pdev)
		return -ENOMEM;

	/* groups are created before the KOBJ_ADD uevent, so ueventd can chown them */
	pdev->dev.groups = lineage_groups;

	ret = platform_device_add(pdev);
	if (ret) {
		pr_err("tpd_lineage: failed to add goodix_ts.0: %d\n", ret);
		platform_device_put(pdev);
		return ret;
	}

	lineage_pdev = pdev;
	pr_info("tpd_lineage: goodix_ts.0 compat interface registered\n");
	return 0;
}

void ztp_lineage_exit(void)
{
	struct platform_device *pdev = lineage_pdev;

	if (!pdev)
		return;

	/* LOW-19: hide it from the gesture reporter (IRQ thread), wait for reports in flight */
	WRITE_ONCE(lineage_pdev, NULL);
	smp_mb();
	while (atomic_read(&lineage_reporters))
		usleep_range(100, 200);
	platform_device_unregister(pdev);
}

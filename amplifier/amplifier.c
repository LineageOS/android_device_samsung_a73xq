/*
 * SPDX-FileCopyrightText: 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * Cirrus Logic CS35L41 support for the Galaxy A73 5G.
 *
 * Both amplifiers (cs35l40-bot: bottom speaker, cs35l40-rcv: earpiece) run
 * the speaker protection on their own DSP, so no VI feedback capture is
 * needed on the SoC side. The kernel (cirrus-cal) applies the speaker
 * calibration to the amplifier DSP whenever it boots, but it only knows the
 * factory values once userspace has written them to sysfs.
 *
 * On stock, audio.primary.lahaina.so calls libspeakercalibration's
 * sec_cal_set_result("amp=cirrus") on adev_open, which copies the factory
 * calibration from /efs/cirrus to /sys/class/cirrus/cirrus_cal, skipping any
 * value that reads "-1". This does the same.
 */

#define LOG_TAG "audio_amplifier_cs35l41"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <hardware/audio_amplifier.h>
#include <hardware/hardware.h>
#include <log/log.h>

#define CAL_BUF_SIZE 32

static const struct {
    const char* efs;
    const char* sysfs;
} kCalibrationPaths[] = {
        /* "_r" is the bottom speaker amp, no suffix the earpiece amp */
        {"/efs/cirrus/rdc_cal", "/sys/class/cirrus/cirrus_cal/rdc"},
        {"/efs/cirrus/rdc_cal_r", "/sys/class/cirrus/cirrus_cal/rdc_r"},
        {"/efs/cirrus/vsc_cal", "/sys/class/cirrus/cirrus_cal/vsc"},
        {"/efs/cirrus/vsc_cal_r", "/sys/class/cirrus/cirrus_cal/vsc_r"},
        {"/efs/cirrus/isc_cal", "/sys/class/cirrus/cirrus_cal/isc"},
        {"/efs/cirrus/isc_cal_r", "/sys/class/cirrus/cirrus_cal/isc_r"},
        {"/efs/cirrus/temp_cal", "/sys/class/cirrus/cirrus_cal/temp"},
};

static void restore_calibration(void) {
    for (size_t i = 0; i < sizeof(kCalibrationPaths) / sizeof(kCalibrationPaths[0]); i++) {
        const char* efs = kCalibrationPaths[i].efs;
        const char* sysfs = kCalibrationPaths[i].sysfs;
        char buf[CAL_BUF_SIZE] = {0};

        int fd = open(efs, O_RDONLY | O_CLOEXEC);
        if (fd < 0) {
            ALOGW("%s: failed to open %s: %s", __func__, efs, strerror(errno));
            continue;
        }
        ssize_t len = read(fd, buf, sizeof(buf) - 1);
        close(fd);
        if (len <= 0) {
            ALOGW("%s: failed to read %s", __func__, efs);
            continue;
        }

        if (!strncmp(buf, "-1", 2)) {
            ALOGD("%s: %s is not calibrated, skipping", __func__, efs);
            continue;
        }

        fd = open(sysfs, O_WRONLY | O_CLOEXEC);
        if (fd < 0) {
            ALOGE("%s: failed to open %s: %s", __func__, sysfs, strerror(errno));
            continue;
        }
        if (write(fd, buf, strlen(buf)) < 0) {
            ALOGE("%s: failed to write %s: %s", __func__, sysfs, strerror(errno));
        } else {
            ALOGD("%s: wrote %s from %s to %s", __func__, buf, efs, sysfs);
        }
        close(fd);
    }
}

static int amp_calibrate(amplifier_device_t* device __unused, void* adev __unused) {
    restore_calibration();

    return 0;
}

static int amp_dev_close(hw_device_t* device) {
    free(device);

    return 0;
}

static int amp_module_open(const hw_module_t* module, const char* name, hw_device_t** device) {
    amplifier_device_t* amp;

    if (strcmp(name, AMPLIFIER_HARDWARE_INTERFACE)) {
        ALOGE("%s: %s does not match amplifier hardware interface name", __func__, name);
        return -ENODEV;
    }

    amp = (amplifier_device_t*)calloc(1, sizeof(amplifier_device_t));
    if (!amp) return -ENOMEM;

    amp->common.tag = HARDWARE_DEVICE_TAG;
    amp->common.module = (hw_module_t*)module;
    amp->common.version = AMPLIFIER_DEVICE_API_VERSION_CURRENT;
    amp->common.close = amp_dev_close;

    amp->calibrate = amp_calibrate;

    *device = (hw_device_t*)amp;

    return 0;
}

static struct hw_module_methods_t hal_module_methods = {
        .open = amp_module_open,
};

amplifier_module_t HAL_MODULE_INFO_SYM = {
        .common =
                {
                        .tag = HARDWARE_MODULE_TAG,
                        .module_api_version = AMPLIFIER_MODULE_API_VERSION_0_1,
                        .hal_api_version = HARDWARE_HAL_API_VERSION,
                        .id = AMPLIFIER_HARDWARE_MODULE_ID,
                        .name = "CS35L41 audio amplifier HAL",
                        .author = "The LineageOS Project",
                        .methods = &hal_module_methods,
                },
};

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <pthread.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <sys/ioctl.h>

static int uinput_fd = -1;
static int phys_fd = -1;

static volatile int macro_active = 0;
static int delay_ms = 25;
static int trig_code = BTN_TL;   // 默认 L1 (310)
static int aim_code = BTN_TL2;   // 默认 L2 (312)
static int atk_code = BTN_EAST;  // 默认 B  (305)

static pthread_mutex_t uinput_lock = PTHREAD_MUTEX_INITIALIZER;

static void emit(int fd, int type, int code, int val) {
    struct input_event ie;
    memset(&ie, 0, sizeof(ie));
    ie.type = type;
    ie.code = code;
    ie.value = val;
    if (write(fd, &ie, sizeof(ie)) < 0) {
        // 忽略瞬时写入错误
    }
}

static void emit_sync(int fd) {
    emit(fd, EV_SYN, SYN_REPORT, 0);
}

// 后台线程：执行五郎速射宏（已将瞄准改为模拟量 ABS_Z + 数字键双发兼容）
static void* macro_thread(void* arg) {
    while (1) {
        if (macro_active) {
            pthread_mutex_lock(&uinput_lock);
            // 1. 按下瞄准：发送 ABS_Z 满值 255（部分设备/游戏认 255）
            if (aim_code == BTN_TL2) {
                emit(uinput_fd, EV_ABS, ABS_Z, 255);
                emit(uinput_fd, EV_KEY, BTN_TL2, 1);
            } else {
                emit(uinput_fd, EV_KEY, aim_code, 1);
            }
            emit_sync(uinput_fd);
            pthread_mutex_unlock(&uinput_lock);

            usleep(delay_ms * 1000);

            if (!macro_active) {
                pthread_mutex_lock(&uinput_lock);
                if (aim_code == BTN_TL2) {
                    emit(uinput_fd, EV_ABS, ABS_Z, 0);
                    emit(uinput_fd, EV_KEY, BTN_TL2, 0);
                } else {
                    emit(uinput_fd, EV_KEY, aim_code, 0);
                }
                emit_sync(uinput_fd);
                pthread_mutex_unlock(&uinput_lock);
                continue;
            }

            // 2. 松开瞄准并按下普攻射箭
            pthread_mutex_lock(&uinput_lock);
            if (aim_code == BTN_TL2) {
                emit(uinput_fd, EV_ABS, ABS_Z, 0);
                emit(uinput_fd, EV_KEY, BTN_TL2, 0);
            } else {
                emit(uinput_fd, EV_KEY, aim_code, 0);
            }
            emit(uinput_fd, EV_KEY, atk_code, 1);
            emit_sync(uinput_fd);
            pthread_mutex_unlock(&uinput_lock);

            usleep(delay_ms * 1000);

            // 3. 松开普攻
            pthread_mutex_lock(&uinput_lock);
            emit(uinput_fd, EV_KEY, atk_code, 0);
            emit_sync(uinput_fd);
            pthread_mutex_unlock(&uinput_lock);

            usleep(delay_ms * 1000);
        } else {
            usleep(5000); // 空闲时 5ms 轮询，低占用
        }
    }
    return NULL;
}

static int setup_uinput() {
    int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
    if (fd < 0) {
        perror("open /dev/uinput failed");
        return -1;
    }

    ioctl(fd, UI_SET_EVBIT, EV_KEY);
    ioctl(fd, UI_SET_EVBIT, EV_ABS);
    ioctl(fd, UI_SET_EVBIT, EV_SYN);

    // 注册常见 Xbox 360 手柄按键
    int keys[] = {
        BTN_A, BTN_B, BTN_X, BTN_Y,
        BTN_TL, BTN_TR, BTN_TL2, BTN_TR2,
        BTN_SELECT, BTN_START, BTN_MODE,
        BTN_THUMBL, BTN_THUMBR,
        BTN_DPAD_UP, BTN_DPAD_DOWN, BTN_DPAD_LEFT, BTN_DPAD_RIGHT
    };
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
        ioctl(fd, UI_SET_KEYBIT, keys[i]);
    }

    // 注册摇杆与扳机模拟轴
    int axes[] = {
        ABS_X, ABS_Y, ABS_RX, ABS_RY,
        ABS_Z, ABS_RZ, ABS_HAT0X, ABS_HAT0Y
    };
    for (size_t i = 0; i < sizeof(axes) / sizeof(axes[0]); i++) {
        ioctl(fd, UI_SET_ABSBIT, axes[i]);
    }

    struct uinput_setup usetup;
    memset(&usetup, 0, sizeof(usetup));
    usetup.id.bustype = BUS_USB;
    usetup.id.vendor  = 0x045e; // Microsoft
    usetup.id.product = 0x028e; // Xbox 360 pad
    usetup.id.version = 0x0110;
    strcpy(usetup.name, "Microsoft X-Box 360 pad");

    if (ioctl(fd, UI_DEV_SETUP, &usetup) < 0) {
        // 兼容旧内核的回退写入
        struct uinput_user_dev uud;
        memset(&uud, 0, sizeof(uud));
        snprintf(uud.name, UINPUT_MAX_NAME_SIZE, "Microsoft X-Box 360 pad");
        uud.id.bustype = BUS_USB;
        uud.id.vendor  = 0x045e;
        uud.id.product = 0x028e;
        uud.id.version = 0x0110;

        uud.absmin[ABS_X] = -32768; uud.absmax[ABS_X] = 32767;
        uud.absmin[ABS_Y] = -32768; uud.absmax[ABS_Y] = 32767;
        uud.absmin[ABS_RX] = -32768; uud.absmax[ABS_RX] = 32767;
        uud.absmin[ABS_RY] = -32768; uud.absmax[ABS_RY] = 32767;
        uud.absmin[ABS_Z] = 0; uud.absmax[ABS_Z] = 255;
        uud.absmin[ABS_RZ] = 0; uud.absmax[ABS_RZ] = 255;
        uud.absmin[ABS_HAT0X] = -1; uud.absmax[ABS_HAT0X] = 1;
        uud.absmin[ABS_HAT0Y] = -1; uud.absmax[ABS_HAT0Y] = 1;

        write(fd, &uud, sizeof(uud));
    } else {
        struct uinput_abs_setup abs_setup;
        int stick_axes[] = {ABS_X, ABS_Y, ABS_RX, ABS_RY};
        for (int i = 0; i < 4; i++) {
            memset(&abs_setup, 0, sizeof(abs_setup));
            abs_setup.code = stick_axes[i];
            abs_setup.absinfo.minimum = -32768;
            abs_setup.absinfo.maximum = 32767;
            ioctl(fd, UI_ABS_SETUP, &abs_setup);
        }
        int trig_axes[] = {ABS_Z, ABS_RZ};
        for (int i = 0; i < 2; i++) {
            memset(&abs_setup, 0, sizeof(abs_setup));
            abs_setup.code = trig_axes[i];
            abs_setup.absinfo.minimum = 0;
            abs_setup.absinfo.maximum = 255;
            ioctl(fd, UI_ABS_SETUP, &abs_setup);
        }
        int hat_axes[] = {ABS_HAT0X, ABS_HAT0Y};
        for (int i = 0; i < 2; i++) {
            memset(&abs_setup, 0, sizeof(abs_setup));
            abs_setup.code = hat_axes[i];
            abs_setup.absinfo.minimum = -1;
            abs_setup.absinfo.maximum = 1;
            ioctl(fd, UI_ABS_SETUP, &abs_setup);
        }
    }

    if (ioctl(fd, UI_DEV_CREATE) < 0) {
        perror("UI_DEV_CREATE failed");
        close(fd);
        return -1;
    }

    return fd;
}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <event_path> [delay_ms] [trig_code] [aim_code] [atk_code]\n", argv[0]);
        return 1;
    }

    const char* dev_path = argv[1];
    if (argc >= 3) delay_ms = atoi(argv[2]);
    if (argc >= 4) trig_code = atoi(argv[3]);
    if (argc >= 5) aim_code = atoi(argv[4]);
    if (argc >= 6) atk_code = atoi(argv[5]);
    if (delay_ms < 5) delay_ms = 5;

    uinput_fd = setup_uinput();
    if (uinput_fd < 0) return 1;

    phys_fd = open(dev_path, O_RDONLY);
    if (phys_fd < 0) {
        perror("open physical device failed");
        ioctl(uinput_fd, UI_DEV_DESTROY);
        close(uinput_fd);
        return 1;
    }

    // 独占物理手柄，避免原手柄和虚拟手柄同时触发双重输入
    ioctl(phys_fd, EVIOCGRAB, 1);

    pthread_t tid;
    pthread_create(&tid, NULL, macro_thread, NULL);

    struct input_event ie;
    while (read(phys_fd, &ie, sizeof(ie)) == sizeof(ie)) {
        if (ie.type == EV_KEY && ie.code == trig_code) {
            macro_active = (ie.value != 0);
            continue; // 拦截触发键本身
        }

        // 其他按键与摇杆原样透传
        pthread_mutex_lock(&uinput_lock);
        emit(uinput_fd, ie.type, ie.code, ie.value);
        pthread_mutex_unlock(&uinput_lock);
    }

    ioctl(phys_fd, EVIOCGRAB, 0);
    close(phys_fd);
    ioctl(uinput_fd, UI_DEV_DESTROY);
    close(uinput_fd);
    return 0;
}

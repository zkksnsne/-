#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <pthread.h>
#include <linux/input.h>
#include <linux/uinput.h>

static int g_trigger_btn = BTN_TL;   // 默认触发键：L1 (310)
static int g_aim_btn     = BTN_TL2;  // 默认瞄准键：L2 (312)
static int g_attack_btn  = BTN_B;    // 默认普攻键：B  (305)
static int g_delay_ms    = 25;       // 默认延迟：25ms

static int g_uinput_fd = -1;
static pthread_mutex_t g_write_lock = PTHREAD_MUTEX_INITIALIZER;
static volatile int g_macro_running = 0;

static void emit_event(int fd, int type, int code, int val) {
    struct input_event ie;
    memset(&ie, 0, sizeof(ie));
    ie.type = type;
    ie.code = code;
    ie.value = val;
    pthread_mutex_lock(&g_write_lock);
    write(fd, &ie, sizeof(ie));
    pthread_mutex_unlock(&g_write_lock);
}

static void emit_syn(int fd) {
    emit_event(fd, EV_SYN, SYN_REPORT, 0);
}

static void *macro_worker(void *arg) {
    (void)arg;
    int seq_codes[4] = { g_aim_btn, g_aim_btn, g_attack_btn, g_attack_btn };
    int seq_vals[4]  = { 1, 0, 1, 0 };

    while (g_macro_running) {
        for (int i = 0; i < 4 && g_macro_running; i++) {
            emit_event(g_uinput_fd, EV_KEY, seq_codes[i], seq_vals[i]);
            emit_syn(g_uinput_fd);
            if (g_delay_ms > 0) usleep(g_delay_ms * 1000);
        }
    }
    // 松开时确保两个键都复位，防止卡键
    emit_event(g_uinput_fd, EV_KEY, g_aim_btn, 0);
    emit_event(g_uinput_fd, EV_KEY, g_attack_btn, 0);
    emit_syn(g_uinput_fd);
    return NULL;
}

static int create_virtual_x360(void) {
    int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
    if (fd < 0) return -1;

    ioctl(fd, UI_SET_EVBIT, EV_KEY);
    ioctl(fd, UI_SET_EVBIT, EV_ABS);
    ioctl(fd, UI_SET_EVBIT, EV_SYN);

    int buttons[] = {
        BTN_A, BTN_B, BTN_X, BTN_Y,
        BTN_TL, BTN_TR, BTN_TL2, BTN_TR2,
        BTN_SELECT, BTN_START, BTN_MODE,
        BTN_THUMBL, BTN_THUMBR,
        BTN_DPAD_UP, BTN_DPAD_DOWN, BTN_DPAD_LEFT, BTN_DPAD_RIGHT
    };
    for (size_t i = 0; i < sizeof(buttons)/sizeof(buttons[0]); i++) {
        ioctl(fd, UI_SET_KEYBIT, buttons[i]);
    }

    struct uinput_abs_setup abs_setup;
    int axes[] = { ABS_X, ABS_Y, ABS_RX, ABS_RY, ABS_Z, ABS_RZ, ABS_HAT0X, ABS_HAT0Y };
    for (size_t i = 0; i < sizeof(axes)/sizeof(axes[0]); i++) {
        memset(&abs_setup, 0, sizeof(abs_setup));
        abs_setup.code = axes[i];
        if (axes[i] == ABS_Z || axes[i] == ABS_RZ) {
            abs_setup.absinfo.minimum = 0;
            abs_setup.absinfo.maximum = 255;
        } else if (axes[i] == ABS_HAT0X || axes[i] == ABS_HAT0Y) {
            abs_setup.absinfo.minimum = -1;
            abs_setup.absinfo.maximum = 1;
        } else {
            abs_setup.absinfo.minimum = -32768;
            abs_setup.absinfo.maximum = 32767;
        }
        ioctl(fd, UI_SET_ABSBIT, axes[i]);
        ioctl(fd, UI_ABS_SETUP, &abs_setup);
    }

    struct uinput_setup usetup;
    memset(&usetup, 0, sizeof(usetup));
    usetup.id.bustype = BUS_USB;
    usetup.id.vendor  = 0x045e;
    usetup.id.product = 0x028e;
    usetup.id.version = 0x0110;
    strcpy(usetup.name, "Microsoft X-Box 360 pad");

    if (ioctl(fd, UI_DEV_SETUP, &usetup) < 0 || ioctl(fd, UI_DEV_CREATE) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

int main(int argc, char *argv[]) {
    if (argc < 2) return 1;
    if (argc >= 3) {
        g_delay_ms = atoi(argv[2]);
        if (g_delay_ms < 10) g_delay_ms = 10;
    }
    if (argc >= 4) g_trigger_btn = atoi(argv[3]);
    if (argc >= 5) g_aim_btn     = atoi(argv[4]);
    if (argc >= 6) g_attack_btn  = atoi(argv[5]);

    int phys_fd = open(argv[1], O_RDONLY);
    if (phys_fd < 0) return 2;

    g_uinput_fd = create_virtual_x360();
    if (g_uinput_fd < 0) {
        close(phys_fd);
        return 3;
    }

    ioctl(phys_fd, EVIOCGRAB, 1);

    struct input_event ev;
    while (read(phys_fd, &ev, sizeof(ev)) == sizeof(ev)) {
        if (ev.type == EV_KEY && ev.code == g_trigger_btn) {
            if (ev.value == 1 && !g_macro_running) {
                g_macro_running = 1;
                pthread_t tid;
                if (pthread_create(&tid, NULL, macro_worker, NULL) == 0) {
                    pthread_detach(tid);
                } else {
                    g_macro_running = 0;
                }
            } else if (ev.value == 0) {
                g_macro_running = 0;
            }
            continue;
        }
        emit_event(g_uinput_fd, ev.type, ev.code, ev.value);
    }

    ioctl(phys_fd, EVIOCGRAB, 0);
    ioctl(g_uinput_fd, UI_DEV_DESTROY);
    close(g_uinput_fd);
    close(phys_fd);
    return 0;
}
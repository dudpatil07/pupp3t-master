/*
 * fprint-macro-direct: multi-finger macro pad without fprintd.
 *
 * Talks to the fingerprint reader directly through libfprint:
 * fp_device_identify_sync() is given the full gallery of enrolled prints
 * and returns the one FpPrint that matched, so we learn *which* finger
 * (by index/name) touched. The matched finger is looked up in the same
 * mappings.json the Qt app uses, and the action is fired:
 *
 *   "keys"    -> injected through /dev/uinput (this process creates a
 *                virtual keyboard and writes EV_KEY events itself)
 *   "text"    -> same virtual keyboard, one key event per character
 *   "click"   -> virtual mouse button through /dev/uinput
 *   "command" -> detached /bin/sh -c
 *
 * This needs exclusive access to the device, so fprintd must be stopped
 * and the daemon must run as root (or with CAP_SYS_ADMIN / udev rules):
 *
 *   sudo systemctl stop fprintd
 *   sudo ./build/fprint-macro-direct --config ~/.config/FprintMacroPad/mappings.json
 *
 * Remember fingerprint login will not work while this runs and fprintd is
 * stopped. Stop the daemon and restart fprintd to get it back:
 *
 *   sudo systemctl start fprintd
 *
 * Usage:
 *   fprint-macro-direct [--config <mappings.json>]
 *   fprint-macro-direct --list                    list enrolled prints, then exit
 *   fprint-macro-direct --simulate <finger-name>  fire an action, no finger needed
 */

#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <json-glib/json-glib.h>
#include <libfprint-2/fprint.h>
#include <linux/uinput.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <wait.h>

static volatile sig_atomic_t g_quit = 0;

static void on_signal(int sig)
{
    (void)sig;
    g_quit = 1;
}

/* ------------------------------------------------------------------ */
/* Finger names: index matches FpFinger, so index 7 = FP_FINGER_RIGHT_INDEX */
/* ------------------------------------------------------------------ */
static const char *finger_name(FpFinger finger)
{
    static const char *names[] = {
        "unknown",             /* FP_FINGER_UNKNOWN = 0 */
        "left-thumb",          /* 1 */
        "left-index-finger",   /* 2 */
        "left-middle-finger",  /* 3 */
        "left-ring-finger",    /* 4 */
        "left-little-finger",  /* 5 */
        "right-thumb",         /* 6 */
        "right-index-finger",  /* 7 */
        "right-middle-finger", /* 8 */
        "right-ring-finger",   /* 9 */
        "right-little-finger", /* 10 */
    };
    if (finger < 0 || (size_t)finger >= G_N_ELEMENTS(names))
        return "unknown";
    return names[finger];
}

/* ------------------------------------------------------------------ */
/* Key names -> Linux input codes (subset shared with the Qt injector) */
/* ------------------------------------------------------------------ */
struct keymap_entry {
    const char *name;
    int code;
};

static const struct keymap_entry keymap[] = {
    {"esc", KEY_ESC},       {"escape", KEY_ESC},
    {"1", KEY_1}, {"2", KEY_2}, {"3", KEY_3}, {"4", KEY_4}, {"5", KEY_5},
    {"6", KEY_6}, {"7", KEY_7}, {"8", KEY_8}, {"9", KEY_9}, {"0", KEY_0},
    {"minus", KEY_MINUS}, {"-", KEY_MINUS},
    {"equal", KEY_EQUAL}, {"=", KEY_EQUAL},
    {"backspace", KEY_BACKSPACE}, {"tab", KEY_TAB},
    {"q", KEY_Q}, {"w", KEY_W}, {"e", KEY_E}, {"r", KEY_R}, {"t", KEY_T},
    {"y", KEY_Y}, {"u", KEY_U}, {"i", KEY_I}, {"o", KEY_O}, {"p", KEY_P},
    {"[", KEY_LEFTBRACE}, {"]", KEY_RIGHTBRACE},
    {"enter", KEY_ENTER}, {"return", KEY_ENTER},
    {"ctrl", KEY_LEFTCTRL}, {"control", KEY_LEFTCTRL},
    {"a", KEY_A}, {"s", KEY_S}, {"d", KEY_D}, {"f", KEY_F}, {"g", KEY_G},
    {"h", KEY_H}, {"j", KEY_J}, {"k", KEY_K}, {"l", KEY_L},
    {";", KEY_SEMICOLON}, {"'", KEY_APOSTROPHE}, {"`", KEY_GRAVE},
    {"backslash", KEY_BACKSLASH}, {"\\", KEY_BACKSLASH},
    {"shift", KEY_LEFTSHIFT},
    {"z", KEY_Z}, {"x", KEY_X}, {"c", KEY_C}, {"v", KEY_V}, {"b", KEY_B},
    {"n", KEY_N}, {"m", KEY_M},
    {",", KEY_COMMA}, {".", KEY_DOT}, {"/", KEY_SLASH},
    {"alt", KEY_LEFTALT}, {"space", KEY_SPACE},
    {"f1", KEY_F1}, {"f2", KEY_F2}, {"f3", KEY_F3}, {"f4", KEY_F4},
    {"f5", KEY_F5}, {"f6", KEY_F6}, {"f7", KEY_F7}, {"f8", KEY_F8},
    {"f9", KEY_F9}, {"f10", KEY_F10}, {"f11", KEY_F11}, {"f12", KEY_F12},
    {"super", KEY_LEFTMETA}, {"meta", KEY_LEFTMETA}, {"win", KEY_LEFTMETA},
    {"home", KEY_HOME}, {"up", KEY_UP}, {"pageup", KEY_PAGEUP},
    {"left", KEY_LEFT}, {"right", KEY_RIGHT}, {"end", KEY_END},
    {"down", KEY_DOWN}, {"pagedown", KEY_PAGEDOWN},
    {"insert", KEY_INSERT}, {"delete", KEY_DELETE},
};

static int key_code_for(const char *name)
{
    for (size_t i = 0; i < G_N_ELEMENTS(keymap); i++) {
        if (strcmp(name, keymap[i].name) == 0)
            return keymap[i].code;
    }
    return -1;
}

/* ------------------------------------------------------------------ */
/* Config (mappings.json, json-glib)                                   */
/* ------------------------------------------------------------------ */
typedef struct {
    char *type;    /* "none" | "keys" | "text" | "command" | "click" */
    char *value;
    bool enabled;
} Action;

static JsonObject *g_fingers = NULL;

static bool load_config(const char *path)
{
    JsonParser *parser = json_parser_new();
    GError *error = NULL;
    if (!json_parser_load_from_file(parser, path, &error)) {
        g_printerr("cannot load config %s: %s\n", path, error->message);
        g_error_free(error);
        g_object_unref(parser);
        return false;
    }
    JsonNode *root = json_parser_get_root(parser);
    /* The parser (and its root node) intentionally live for the process. */
    JsonObject *obj = json_node_get_object(root);
    if (!json_object_has_member(obj, "fingers")) {
        g_printerr("config %s has no \"fingers\" object\n", path);
        return false;
    }
    g_fingers = json_object_get_object_member(obj, "fingers");
    return true;
}

static bool action_for(const char *finger, Action *out)
{
    memset(out, 0, sizeof(*out));
    out->type = (char *)"none";
    out->value = (char *)"";
    if (g_fingers == NULL || !json_object_has_member(g_fingers, finger))
        return false;
    JsonObject *obj = json_object_get_object_member(g_fingers, finger);
    if (json_object_has_member(obj, "type"))
        out->type = (char *)json_object_get_string_member(obj, "type");
    if (json_object_has_member(obj, "value"))
        out->value = (char *)json_object_get_string_member(obj, "value");
    if (json_object_has_member(obj, "enabled"))
        out->enabled = json_object_get_boolean_member(obj, "enabled");
    return true;
}

/* ------------------------------------------------------------------ */
/* /dev/uinput virtual keyboard + mouse                                */
/* ------------------------------------------------------------------ */
static int g_uinput_fd = -1;

static bool uinput_setup(void)
{
    int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
    if (fd < 0) {
        g_printerr("cannot open /dev/uinput: %s "
                   "(run as root, or add your user to the 'input' group)\n",
                   strerror(errno));
        return false;
    }
    if (ioctl(fd, UI_SET_EVBIT, EV_KEY) < 0)
        goto fail;
    for (size_t i = 0; i < G_N_ELEMENTS(keymap); i++)
        ioctl(fd, UI_SET_KEYBIT, keymap[i].code);
    ioctl(fd, UI_SET_KEYBIT, BTN_LEFT);
    ioctl(fd, UI_SET_KEYBIT, BTN_RIGHT);
    ioctl(fd, UI_SET_KEYBIT, BTN_MIDDLE);

    struct uinput_setup setup;
    memset(&setup, 0, sizeof(setup));
    snprintf(setup.name, sizeof(setup.name), "FprintMacroPad");
    setup.id.bustype = BUS_USB;
    setup.id.vendor = 0x1234;
    setup.id.product = 0x5678;
    setup.id.version = 1;
    if (ioctl(fd, UI_DEV_SETUP, &setup) < 0)
        goto fail;
    if (ioctl(fd, UI_DEV_CREATE) < 0)
        goto fail;
    g_uinput_fd = fd;
    return true;

fail:
    g_printerr("uinput setup failed: %s\n", strerror(errno));
    close(fd);
    return false;
}

static void emit_event(int code, int value)
{
    struct input_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = EV_KEY;
    ev.code = code;
    ev.value = value;
    if (write(g_uinput_fd, &ev, sizeof(ev)) < 0)
        g_printerr("uinput write failed: %s\n", strerror(errno));
    memset(&ev, 0, sizeof(ev));
    ev.type = EV_SYN;
    ev.code = SYN_REPORT;
    ev.value = 0;
    if (write(g_uinput_fd, &ev, sizeof(ev)) < 0)
        g_printerr("uinput write failed: %s\n", strerror(errno));
}

static bool inject_chord(const char *chord)
{
    char *copy = strdup(chord);
    int codes[G_N_ELEMENTS(keymap)];
    int n = 0;
    char *saveptr = NULL;
    char *tok = strtok_r(copy, "+", &saveptr);
    bool ok = true;
    while (tok && n < (int)G_N_ELEMENTS(codes)) {
        int code = key_code_for(tok);
        if (code < 0) {
            g_printerr("unknown key '%s' in chord '%s'\n", tok, chord);
            ok = false;
            break;
        }
        codes[n++] = code;
        tok = strtok_r(NULL, "+", &saveptr);
    }
    if (ok) {
        for (int i = 0; i < n; i++)
            emit_event(codes[i], 1);
        for (int i = n - 1; i >= 0; i--)
            emit_event(codes[i], 0);
    }
    free(copy);
    return ok;
}

static void inject_text(const char *text)
{
    for (const char *p = text; *p; p++) {
        char name[2] = {*p, '\0'};
        /* Shift is not synthesized for uppercase/punctuation on purpose:
         * keep the mapping honest and simple (lowercase/digits/space). */
        if (*p >= 'A' && *p <= 'Z')
            name[0] = *p - 'A' + 'a';
        int code = key_code_for(name);
        if (code < 0)
            continue;
        emit_event(code, 1);
        emit_event(code, 0);
    }
}

static void inject_click(const char *value)
{
    int button = BTN_LEFT;
    if (strcmp(value, "right") == 0)
        button = BTN_RIGHT;
    else if (strcmp(value, "middle") == 0)
        button = BTN_MIDDLE;
    emit_event(button, 1);
    emit_event(button, 0);
    if (strcmp(value, "double") == 0) {
        usleep(140000);
        emit_event(button, 1);
        emit_event(button, 0);
    }
}

static void run_command(const char *command)
{
    pid_t pid = fork();
    if (pid == 0) {
        execl("/bin/sh", "sh", "-c", command, (char *)NULL);
        _exit(127);
    }
    if (pid > 0) {
        int status;
        waitpid(pid, &status, WNOHANG); /* detached; do not block the loop */
    } else {
        g_printerr("fork failed: %s\n", strerror(errno));
    }
}

/* ------------------------------------------------------------------ */
static void dispatch(const char *finger)
{
    Action action;
    if (!action_for(finger, &action) || !action.enabled
        || strcmp(action.type, "none") == 0 || action.value[0] == '\0') {
        printf("matched %-22s -> no action configured\n", finger);
        fflush(stdout);
        return;
    }
    printf("matched %-22s -> %s '%s'\n", finger, action.type, action.value);
    fflush(stdout);
    if (strcmp(action.type, "keys") == 0)
        inject_chord(action.value);
    else if (strcmp(action.type, "text") == 0)
        inject_text(action.value);
    else if (strcmp(action.type, "click") == 0)
        inject_click(action.value);
    else if (strcmp(action.type, "command") == 0)
        run_command(action.value);
    else
        g_printerr("unknown action type '%s'\n", action.type);
}

static void usage(const char *argv0)
{
    printf("Usage:\n"
           "  %s [--config <mappings.json>]\n"
           "  %s --list\n"
           "  %s --simulate <finger-name>\n",
           argv0, argv0, argv0);
}

int main(int argc, char *argv[])
{
    const char *config_path = NULL;
    bool list_only = false;
    const char *simulate = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--config") == 0 && i + 1 < argc)
            config_path = argv[++i];
        else if (strcmp(argv[i], "--list") == 0)
            list_only = true;
        else if (strcmp(argv[i], "--simulate") == 0 && i + 1 < argc)
            simulate = argv[++i];
        else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            usage(argv[0]);
            return 0;
        } else {
            g_printerr("unknown argument '%s'\n", argv[i]);
            usage(argv[0]);
            return 2;
        }
    }
    if (config_path == NULL) {
        const char *home = getenv("HOME");
        static char fallback[512];
        snprintf(fallback, sizeof(fallback), "%s/.config/FprintMacroPad/mappings.json",
                 home ? home : ".");
        config_path = fallback;
    }
    if (!load_config(config_path))
        return 1;

    if (simulate != NULL) {
        Action a;
        bool needs_uinput = action_for(simulate, &a) && a.enabled
            && (strcmp(a.type, "keys") == 0 || strcmp(a.type, "text") == 0
                || strcmp(a.type, "click") == 0);
        if (needs_uinput && !uinput_setup())
            return 1;
        dispatch(simulate);
        return 0;
    }

    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    signal(SIGCHLD, SIG_IGN); /* auto-reap detached command children */

    FpContext *ctx = fp_context_new();
    fp_context_enumerate(ctx);
    GPtrArray *devices = fp_context_get_devices(ctx);
    if (devices == NULL || devices->len == 0) {
        g_printerr("no fingerprint devices found\n");
        return 1;
    }
    FpDevice *device = g_ptr_array_index(devices, 0);
    printf("device: %s (%s, driver %s)\n",
           fp_device_get_name(device), fp_device_get_device_id(device),
           fp_device_get_driver(device));

    GError *error = NULL;
    if (!fp_device_open_sync(device, NULL, &error)) {
        g_printerr("cannot open device: %s\n"
                   "hint: stop fprintd first (sudo systemctl stop fprintd) "
                   "and run this daemon as root\n",
                   error ? error->message : "unknown error");
        return 1;
    }

    GPtrArray *prints = fp_device_list_prints_sync(device, NULL, &error);
    if (prints == NULL) {
        g_printerr("cannot list enrolled prints: %s\n",
                   error ? error->message : "unknown error");
        return 1;
    }
    printf("enrolled prints (%u):\n", prints->len);
    for (guint i = 0; i < prints->len; i++) {
        FpPrint *print = g_ptr_array_index(prints, i);
        printf("  #%u: %s (user %s)\n", i,
               finger_name(fp_print_get_finger(print)),
               fp_print_get_username(print) ? fp_print_get_username(print) : "?");
        Action a;
        if (action_for(finger_name(fp_print_get_finger(print)), &a))
            printf("        -> %s '%s'%s\n", a.type, a.value, a.enabled ? "" : " (disabled)");
    }
    if (list_only)
        return 0;

    if (!uinput_setup())
        return 1;

    printf("listening. place a finger on the sensor (Ctrl-C stops; "
           "note fp_device_identify_sync blocks until the next placement)\n");
    fflush(stdout);

    while (!g_quit) {
        FpPrint *match = NULL;
        FpPrint *scanned = NULL;
        GError *id_error = NULL;
        gboolean ok = fp_device_identify_sync(device, prints, NULL, NULL, NULL,
                                              &match, &scanned, &id_error);
        if (!ok) {
            if (id_error != NULL) {
                if (g_error_matches(id_error, FP_DEVICE_RETRY, FP_DEVICE_RETRY_TOO_SHORT)) {
                    printf("  scan too short, try again\n");
                } else if (g_error_matches(id_error, FP_DEVICE_RETRY, FP_DEVICE_RETRY_CENTER_FINGER)) {
                    printf("  center the finger and try again\n");
                } else if (g_error_matches(id_error, FP_DEVICE_RETRY, FP_DEVICE_RETRY_REMOVE_FINGER)) {
                    printf("  scan unclear, lift and try again\n");
                } else if (g_error_matches(id_error, FP_DEVICE_RETRY, FP_DEVICE_RETRY_TOO_FAST)) {
                    printf("  scan too fast, try again\n");
                } else if (g_error_matches(id_error, FP_DEVICE_RETRY, FP_DEVICE_RETRY_GENERAL)) {
                    printf("  scan incomplete, try again\n");
                } else {
                    g_printerr("identify error: %s\n", id_error->message);
                }
                g_error_free(id_error);
                id_error = NULL;
            }
        } else if (match != NULL) {
            dispatch(finger_name(fp_print_get_finger(match)));
        } else {
            printf("  finger presented but matched no enrolled print\n");
        }
        fflush(stdout);
        if (match)
            g_object_unref(match);
        if (scanned)
            g_object_unref(scanned);
        if (id_error)
            g_error_free(id_error);
    }

    fp_device_close_sync(device, NULL, NULL);
    printf("stopped\n");
    return 0;
}

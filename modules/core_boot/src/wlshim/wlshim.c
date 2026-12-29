/*
 * Replacement for the VNDK v30 (Android 11) libhardware_legacy.so and libpower.so on NevaOS (Z Fold3).
 * Build with -DWLSHIM_NO_UEVENT and soname libpower.so for the libpower.so variant.
 *
 * The original takes wakelocks through the HIDL service android.system.suspend@1.0::ISystemSuspend.
 * The NevaOS system (Android 17) serves only the AIDL ISystemSuspend, so every acquire_wake_lock()
 * from a vendor process fails with "ISystemSuspend::getService() failed." and no wakelock is held.
 *
 * This library takes the same wakelocks through the kernel's /sys/power/wake_lock and
 * /sys/power/wake_unlock interface instead (CONFIG_PM_WAKELOCKS), which vendor domains such as rild
 * and hal_sensors_default are still allowed to use. The uevent_* functions are a port of AOSP's
 * hardware/libhardware_legacy/uevent.cpp with the same data layout, because the display composer
 * imports them from this library.
 *
 * Built without an NDK: plain declarations below, linked against the device's own libc.so and liblog.so.
 */

#define NULL ((void *)0)
typedef unsigned long size_t;
typedef long ssize_t;

/* ---- bionic declarations (arm64) ---- */
extern int *__errno(void);
#define errno (*__errno())
extern int getpid(void);
extern int open(const char *path, int flags, ...);
extern ssize_t write(int fd, const void *buf, size_t n);
extern int close(int fd);
extern size_t strlen(const char *s);
extern char *strdup(const char *s);
extern char *strerror(int err);
extern void *malloc(size_t n);
extern void free(void *p);
extern int socket(int domain, int type, int protocol);
extern int setsockopt(int fd, int level, int name, const void *val, unsigned int len);
extern int bind(int fd, const void *addr, unsigned int len);
extern ssize_t recvfrom(int fd, void *buf, size_t n, int flags, void *addr, void *addrlen);
struct pollfd { int fd; short events; short revents; };
extern int poll(struct pollfd *fds, unsigned long nfds, int timeout);
typedef struct { long long __private[5]; } pthread_mutex_t; /* 40 bytes on arm64 */
extern int pthread_mutex_lock(pthread_mutex_t *m);
extern int pthread_mutex_unlock(pthread_mutex_t *m);
extern int __android_log_print(int prio, const char *tag, const char *fmt, ...);

#define O_WRONLY 01
#define O_CLOEXEC 02000000
#define PF_NETLINK 16
#define SOCK_DGRAM 2
#define NETLINK_KOBJECT_UEVENT 15
#define SOL_SOCKET 1
#define SO_RCVBUFFORCE 33
#define POLLIN 1
#define ANDROID_LOG_INFO 4
#define ANDROID_LOG_ERROR 6

#define EXPORT __attribute__((visibility("default")))
#define LOG_TAG "power"

/* ---- wakelocks ---- */

static pthread_mutex_t g_wl_lock; /* zero-initialised == PTHREAD_MUTEX_INITIALIZER */
static int g_lock_fd = -2;        /* -2: not opened yet, -1: open failed */
static int g_unlock_fd = -2;

static void open_fds_locked(void) {
    if (g_lock_fd != -2) return;
    g_lock_fd = open("/sys/power/wake_lock", O_WRONLY | O_CLOEXEC);
    int err = errno;
    g_unlock_fd = open("/sys/power/wake_unlock", O_WRONLY | O_CLOEXEC);
    if (g_lock_fd < 0 || g_unlock_fd < 0) {
        __android_log_print(ANDROID_LOG_ERROR, LOG_TAG,
                            "wlshim: cannot open /sys/power/wake_lock (%s); wakelocks unavailable",
                            strerror(g_lock_fd < 0 ? err : errno));
        if (g_lock_fd >= 0) close(g_lock_fd);
        if (g_unlock_fd >= 0) close(g_unlock_fd);
        g_lock_fd = g_unlock_fd = -1;
    } else {
        __android_log_print(ANDROID_LOG_INFO, LOG_TAG, "wlshim: using /sys/power/wake_lock");
    }
}

static int write_name(int which_unlock, const char *id) {
    int ret = -1;
    if (id == NULL || id[0] == '\0') return -1;
    pthread_mutex_lock(&g_wl_lock);
    open_fds_locked();
    int fd = which_unlock ? g_unlock_fd : g_lock_fd;
    if (fd >= 0) {
        size_t len = strlen(id);
        if (write(fd, id, len) == (ssize_t)len) ret = 0;
    }
    pthread_mutex_unlock(&g_wl_lock);
    return ret;
}

/* Same contract as Android 11 libpower: 0 on success, -1 on failure. The lock type is ignored
 * (only PARTIAL_WAKE_LOCK exists). Kernel wakelocks are per name and not reference counted,
 * which matches the original's per-name map. */
EXPORT int acquire_wake_lock(int lock, const char *id) {
    (void)lock;
    return write_name(0, id);
}

/* Returns -1 when the name isn't held (the kernel rejects the write), like the original. */
EXPORT int release_wake_lock(const char *id) {
    return write_name(1, id);
}

/* android::wakelock::WakeLock(const std::string&) and its private WakeLockImpl. Nothing on the
 * vendor partition imports these, but the original exports them, so keep them. Both objects are a
 * single pointer: here, a heap copy of the lock name. std::string is libc++ (std::__1) layout. */
static const char *libcxx_string_cstr(const void *s) {
    const unsigned char *p = (const unsigned char *)s;
    if (p[0] & 1) return *(const char *const *)(p + 16); /* long mode: {cap|1, size, data} */
    return (const char *)(p + 1);                        /* short mode: {size<<1, chars...} */
}

static void wl_ctor(void **self, const void *name) {
    char *copy = strdup(libcxx_string_cstr(name));
    *self = copy;
    if (copy) acquire_wake_lock(1, copy);
}

static void wl_dtor(void **self) {
    char *copy = (char *)*self;
    if (copy) {
        release_wake_lock(copy);
        free(copy);
    }
    *self = NULL;
}

#define CTOR(sym) EXPORT void sym(void **self, const void *name) __asm__(#sym); \
                  void sym(void **self, const void *name) { wl_ctor(self, name); }
#define DTOR(sym) EXPORT void sym(void **self) __asm__(#sym); \
                  void sym(void **self) { wl_dtor(self); }
CTOR(_ZN7android8wakelock8WakeLockC1ERKNSt3__112basic_stringIcNS2_11char_traitsIcEENS2_9allocatorIcEEEE)
CTOR(_ZN7android8wakelock8WakeLockC2ERKNSt3__112basic_stringIcNS2_11char_traitsIcEENS2_9allocatorIcEEEE)
DTOR(_ZN7android8wakelock8WakeLockD1Ev)
DTOR(_ZN7android8wakelock8WakeLockD2Ev)
CTOR(_ZN7android8wakelock8WakeLock12WakeLockImplC1ERKNSt3__112basic_stringIcNS3_11char_traitsIcEENS3_9allocatorIcEEEE)
CTOR(_ZN7android8wakelock8WakeLock12WakeLockImplC2ERKNSt3__112basic_stringIcNS3_11char_traitsIcEENS3_9allocatorIcEEEE)
DTOR(_ZN7android8wakelock8WakeLock12WakeLockImplD1Ev)
DTOR(_ZN7android8wakelock8WakeLock12WakeLockImplD2Ev)

#ifndef WLSHIM_NO_UEVENT /* libpower.so has no uevent code */
/* ---- uevents (port of AOSP uevent.cpp; same exported data layout) ---- */

struct uevent_handler {
    void (*handler)(void *data, const char *msg, int msg_len);
    void *handler_data;
    struct uevent_handler *le_next;   /* LIST_ENTRY */
    struct uevent_handler **le_prev;
};

EXPORT pthread_mutex_t uevent_handler_list_lock;
EXPORT struct { struct uevent_handler *lh_first; } uevent_handler_list;

static int fd = -1;

struct sockaddr_nl { unsigned short nl_family; unsigned short nl_pad; unsigned int nl_pid; unsigned int nl_groups; };

EXPORT int uevent_init(void) {
    struct sockaddr_nl addr;
    int sz = 64 * 1024;
    int s;

    addr.nl_family = PF_NETLINK;
    addr.nl_pad = 0;
    addr.nl_pid = getpid();
    addr.nl_groups = 0xffffffff;

    s = socket(PF_NETLINK, SOCK_DGRAM, NETLINK_KOBJECT_UEVENT);
    if (s < 0) return 0;

    setsockopt(s, SOL_SOCKET, SO_RCVBUFFORCE, &sz, sizeof(sz));

    if (bind(s, &addr, sizeof(addr)) < 0) {
        close(s);
        return 0;
    }

    fd = s;
    return (fd > 0);
}

EXPORT int uevent_get_fd(void) {
    return fd;
}

EXPORT int uevent_next_event(char *buffer, int buffer_length) {
    while (1) {
        struct pollfd fds;
        int nr;

        fds.fd = fd;
        fds.events = POLLIN;
        fds.revents = 0;
        nr = poll(&fds, 1, -1);

        if (nr > 0 && (fds.revents & POLLIN)) {
            int count = (int)recvfrom(fd, buffer, (size_t)(long)buffer_length, 0, NULL, NULL);
            if (count > 0) {
                struct uevent_handler *h;
                pthread_mutex_lock(&uevent_handler_list_lock);
                for (h = uevent_handler_list.lh_first; h != NULL; h = h->le_next)
                    h->handler(h->handler_data, buffer, buffer_length);
                pthread_mutex_unlock(&uevent_handler_list_lock);
                return count;
            }
        }
    }
    return 0; /* won't get here */
}

EXPORT int uevent_add_native_handler(void (*handler)(void *data, const char *msg, int msg_len),
                                     void *handler_data) {
    struct uevent_handler *h = (struct uevent_handler *)malloc(sizeof(struct uevent_handler));
    if (h == NULL) return -1;
    h->handler = handler;
    h->handler_data = handler_data;

    pthread_mutex_lock(&uevent_handler_list_lock);
    /* LIST_INSERT_HEAD */
    if ((h->le_next = uevent_handler_list.lh_first) != NULL)
        uevent_handler_list.lh_first->le_prev = &h->le_next;
    uevent_handler_list.lh_first = h;
    h->le_prev = &uevent_handler_list.lh_first;
    pthread_mutex_unlock(&uevent_handler_list_lock);
    return 0;
}

EXPORT int uevent_remove_native_handler(void (*handler)(void *data, const char *msg, int msg_len)) {
    struct uevent_handler *h;
    int err = -1;

    pthread_mutex_lock(&uevent_handler_list_lock);
    for (h = uevent_handler_list.lh_first; h != NULL; h = h->le_next) {
        if (h->handler == handler) {
            /* LIST_REMOVE */
            if (h->le_next != NULL) h->le_next->le_prev = h->le_prev;
            *h->le_prev = h->le_next;
            free(h); /* AOSP leaks this; freeing is safe because the entry is unlinked */
            err = 0;
            break;
        }
    }
    pthread_mutex_unlock(&uevent_handler_list_lock);
    return err;
}
#endif /* WLSHIM_NO_UEVENT */

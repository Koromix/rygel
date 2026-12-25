// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Niels Martignène <niels.martignene@protonmail.com>

#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <inttypes.h>
#include <string.h>
#if defined(_WIN32)
    #define NOMINMAX
    #define WIN32_LEAN_AND_MEAN
    #include <windows.h>
    #include <ws2tcpip.h>
    #include <mswsock.h>
#else
    #include <unistd.h>
    #include <errno.h>
    #include <pthread.h>
    #include <sys/socket.h>
#endif
#include <node_api.h>
#include <uv.h>

#if defined(_WIN32)
    #define EXPORT __declspec(dllexport)
#else
    #define EXPORT __attribute__((visibility("default")))
#endif
#if defined(_M_IX86) || defined(__i386__)
    #if defined(_MSC_VER)
        #define FASTCALL __fastcall
        #define STDCALL __stdcall
    #else
        #define FASTCALL __attribute__((fastcall))
        #define STDCALL __attribute__((stdcall))
    #endif
#else
    #define FASTCALL
    #define STDCALL
#endif

typedef struct BFG {
    int8_t a;
    char _pad1[7]; short e;
    int64_t b;
    signed char c;
    const char *d;
    struct {
        float f;
        double g;
    } inner;
} BFG;

typedef struct Vec2 {
    double x;
    double y;
} Vec2;

typedef int STDCALL ApplyCallback(int a, int b, int c);
typedef int IntCallback(int x);
typedef float FloatCallback(int x);
typedef int VectorCallback(int len, Vec2 *vec);
typedef int SortCallback(const void *ptr1, const void *ptr2);
typedef int CharCallback(int idx, char c);
typedef struct StructCallbacks {
    IntCallback *first;
    IntCallback *second;
    IntCallback *third;
} StructCallbacks;
typedef void RepeatCallback(int *repeat, const char **str);
typedef void IdleCallback(void);

static IntCallback *indirect_cb;

static uv_loop_t *idle_loop;
static uv_async_t idle_async;

EXPORT void CallFree(void *ptr)
{
    free(ptr);
}

EXPORT int8_t GetMinusOne1(void)
{
    return -1;
}

EXPORT int CallJS(const char *str, int (*cb)(const char *str))
{
    char buf[64];
    snprintf(buf, sizeof(buf), "Hello %s!", str);
    return cb(buf);
}

EXPORT float CallRecursiveJS(int i, float (*func)(int i, const char *str, double d))
{
    float f = func(i, "Hello!", 42.0);
    return f;
}

EXPORT float CallFloatCallback(FloatCallback *func)
{
    return func(7);
}

EXPORT void IgnoreCallback(int x, IdleCallback *func)
{
    (void)x;
    (void)func;
}

EXPORT Vec2 CallHfaWithCallback(int x, IntCallback *func)
{
    func(x);

    Vec2 vec = { x + 0.5, x + 1.5 };
    return vec;
}

// Use many parameters to exercise a finalizing translator
EXPORT float CallRecursiveJSFixed(int i, int p1, int p2, int p3, int p4, int p5, int p6,
                                  int p7, int p8, int p9, int p10, int p11,
                                  float (*func)(int i, const char *str, double d))
{
    (void)p1; (void)p2; (void)p3; (void)p4; (void)p5; (void)p6;
    (void)p7; (void)p8; (void)p9; (void)p10; (void)p11;

    return func(i, "Hello!", 42.0);
}

EXPORT BFG ModifyBFG(int x, double y, const char *str, BFG (*func)(BFG bfg), BFG *p)
{
    BFG bfg;

    static char buf[64];
    snprintf(buf, sizeof(buf), "X/%s/X", str);

    bfg.a = x;
    bfg.b = x * 2;
    bfg.c = x - 27;
    bfg.d = buf;
    bfg.e = x * 27;
    bfg.inner.f = (float)y * x;
    bfg.inner.g = (double)y - x;
    *p = bfg;

    bfg = func(bfg);
    return bfg;
}

EXPORT void Recurse8(int i, void (*func)(int i, int v1, double v2, int v3, int v4, int v5, int v6, float v7, int v8))
{
    func(i, i, (double)(i * 2), i + 1, i * 2 + 1, 3 - i, 100 + i, (float)(i % 2), -i - 1);
}

EXPORT int ApplyStd(int a, int b, int c, ApplyCallback *func)
{
    int ret = func(a, b, c);
    return ret;
}

EXPORT int ApplyMany(int x, IntCallback **callbacks, int length)
{
    for (int i = 0; i < length; i++) {
        x = (callbacks[i])(x);
    }

    return x;
}

EXPORT int ApplyStruct(int x, StructCallbacks callbacks)
{
    x = callbacks.first(x);
    x = callbacks.second(x);
    x = callbacks.third(x);

    return x;
}

EXPORT void SetIndirect(IntCallback *cb)
{
    indirect_cb = cb;
}

EXPORT int CallIndirect(int x)
{
    return indirect_cb(x);
}

#if defined(_WIN32)

typedef struct CallContext {
    IntCallback *callback;
    int *ptr;
} CallContext;

static DWORD WINAPI CallThreadedFunc(void *udata)
{
    CallContext *ctx = (CallContext *)udata;
    *ctx->ptr = ctx->callback(*ctx->ptr);

    return 0;
}

EXPORT int CallThreaded(IntCallback *func, int x)
{
    CallContext ctx;

    ctx.callback = func ? func : indirect_cb;
    ctx.ptr = &x;

    HANDLE h = CreateThread(NULL, 0, CallThreadedFunc, &ctx, 0, NULL);
    if (!h) {
        perror("CreateThread");
        exit(1);
    }

    WaitForSingleObject(h, INFINITE);
    CloseHandle(h);

    return x;
}

#else

typedef struct CallContext {
    IntCallback *callback;
    int *ptr;
} CallContext;

static void *CallThreadedFunc(void *udata)
{
    CallContext *ctx = (CallContext *)udata;
    *ctx->ptr = ctx->callback(*ctx->ptr);

    return NULL;
}

EXPORT int CallThreaded(IntCallback *func, int x)
{
    CallContext ctx;

    ctx.callback = func ? func : indirect_cb;
    ctx.ptr = &x;

    pthread_t thread;
    if (pthread_create(&thread, NULL, CallThreadedFunc, &ctx)) {
        perror("pthread_create");
        exit(1);
    }

    pthread_join(thread, NULL);

    return x;
}

#endif

EXPORT int MakeVectors(int len, VectorCallback *func)
{
    Vec2 vectors[512];

    for (int i = 0; i < len; i++) {
        vectors[i].x = (double)i;
        vectors[i].y = (double)-i;
    }

    int ret = func(len, vectors);

    return ret;
}

EXPORT void MakeVectorsIndirect(int len, VectorCallback *func, Vec2 *out)
{
    Vec2 buf[128];
    func(len, buf);
    memcpy(out, buf, len * sizeof(*out));
}

EXPORT void CallQSort(void *base, size_t nmemb, size_t size, SortCallback *cb)
{
    qsort(base, nmemb, size, cb);
}

EXPORT int CallMeChar(CharCallback *func)
{
    int ret = 0;

    ret += func(0, 'a');
    ret += func(1, 'b');

    return ret;
}

EXPORT const char *FmtRepeat(RepeatCallback *cb)
{
    int repeat = 0;
    const char *str = "X";

    cb(&repeat, &str);

    int len = (int)strlen(str);
    int total = len * repeat + 1;
    char *copy = malloc(total);

    for (int i = 0, j = 0; i < repeat; i++, j += len) {
        memcpy(copy + j, str, len);
    }
    copy[total - 1] = 0;

    return copy;
}

static void RunIdle(uv_async_t *handle)
{
    IdleCallback *cb = (IdleCallback *)handle->data;
    cb();
}

EXPORT void SetIdle(napi_env env, IdleCallback *cb)
{
    if (!idle_loop) {
        napi_status status = napi_get_uv_event_loop(env, &idle_loop);
        assert(status == napi_ok);
    }

    if (cb) {
        int ret = uv_async_init(idle_loop, &idle_async, RunIdle);
        assert(!ret);

        uv_unref((uv_handle_t *)&idle_async);

        idle_async.data = cb;
    } else {
        uv_close((uv_handle_t *)&idle_async, NULL);
    }
}

EXPORT void TriggerIdle(void)
{
    int ret = uv_async_send(&idle_async);
    assert(!ret);
}

#if defined(_WIN32)

EXPORT void SocketPair(int pfd[2])
{
    SOCKET listener = INVALID_SOCKET;
    SOCKET client = INVALID_SOCKET;
    SOCKET peer = INVALID_SOCKET;

    struct sockaddr_in addr = {};
    socklen_t addr_len = sizeof(addr);

    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;

    listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listener == INVALID_SOCKET)
        abort();
    client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (client == INVALID_SOCKET)
        abort();

    if (bind(listener, (struct sockaddr *)&addr, sizeof(addr)) < 0)
        abort();
    if (getsockname(listener, (struct sockaddr *)&addr, &addr_len) < 0)
        abort();
    if (listen(listener, 1) < 0)
        abort();
    if (connect(client, (struct sockaddr *)&addr, sizeof(addr)) < 0)
        abort();

    peer = accept(listener, NULL, NULL);
    if (peer == INVALID_SOCKET)
        abort();

    closesocket(listener);
    pfd[0] = (int)client;
    pfd[1] = (int)peer;
}

EXPORT int ReadSocket(int fd, void *buf, int size)
{
    return recv((SOCKET)fd, (char *)buf, size, 0);
}

EXPORT void WriteSocket(int fd, const void *buf, int len)
{
    while (len) {
        int ret = send((SOCKET)fd, (const char *)buf, len, 0);
        assert(ret > 0);

        buf = (const unsigned char *)buf + ret;
        len -= ret;
    }
}

#else

EXPORT void SocketPair(int pfd[2])
{
    int ret = socketpair(AF_UNIX, SOCK_STREAM, 0, pfd);
    assert(ret == 0);
}

EXPORT int ReadSocket(int fd, void *buf, int size)
{
    return (int)recv(fd, buf, size, 0);
}

EXPORT void WriteSocket(int fd, const void *buf, int len)
{
    while (len) {
        int ret = (int)send(fd, buf, len, 0);
        assert(ret > 0);

        buf = (const unsigned char *)buf + ret;
        len -= ret;
    }
}

#endif

EXPORT size_t StringLength(const char *str)
{
    return strlen(str);
}

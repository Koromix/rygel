// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Niels Martignène <niels.martignene@protonmail.com>

#define _POSIX_C_SOURCE 200809L

#if defined(__FreeBSD__)
    // Work around for https://bugs.freebsd.org/bugzilla/show_bug.cgi?id=275328
    #define _XOPEN_SOURCE 700
#endif

#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <time.h>

#define EXPORT __attribute__((visibility("default")))

static pthread_t target;
static pthread_t sender;
static atomic_bool stop = false;
static volatile sig_atomic_t signals;

static void OnSignal(int number)
{
    (void)number;
    signals++;
}

static void *SendSignals(void *unused)
{
    (void)unused;

    while (!atomic_load_explicit(&stop, memory_order_relaxed)) {
        if (pthread_kill(target, SIGUSR2) != 0)
            break;

        const struct timespec delay = { 0, 20000 };
        nanosleep(&delay, NULL);
    }

    return NULL;
}

EXPORT bool StartInterrupt(void)
{
    struct sigaction action = { 0 };
    sigset_t set;

    action.sa_handler = OnSignal;
    sigemptyset(&action.sa_mask);
    action.sa_flags = SA_RESTART;

    if (sigaction(SIGUSR2, &action, NULL))
        return false;

    sigemptyset(&set);
    sigaddset(&set, SIGUSR2);

    if (pthread_sigmask(SIG_UNBLOCK, &set, NULL))
        return false;

    target = pthread_self();
    signals = 0;

    if (pthread_create(&sender, NULL, SendSignals, NULL))
        return false;

    return true;
}

EXPORT void StopInterrupt(void)
{
    sigset_t set;

    sigemptyset(&set);
    sigaddset(&set, SIGUSR2);

    pthread_sigmask(SIG_BLOCK, &set, NULL);
    atomic_store_explicit(&stop, true, memory_order_relaxed);
    pthread_join(sender, NULL);

    // Deliver any pending signal before returning
    pthread_sigmask(SIG_UNBLOCK, &set, NULL);
}

EXPORT int GetInterruptCount(void)
{
    return signals;
}

EXPORT int EchoInterrupt(size_t a, size_t b, size_t c)
{
    return a == 1 && b == 2 && c == 3;
}

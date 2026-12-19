/*********************************************************************
 *        _       _         _
 *  _ __ | |_  _ | |  __ _ | |__   ___
 * | '__|| __|(_)| | / _` || '_ \ / __|
 * | |   | |_  _ | || (_| || |_) |\__ \
 * |_|    \__|(_)|_| \__,_||_.__/ |___/
 *
 * www.rt-labs.com
 * Copyright 2026 rt-labs AB, Sweden.
 *
 * This software is licensed under the terms of the BSD 3-clause
 * license. See the file LICENSE distributed with this software for
 * full license information.
 ********************************************************************/

/*
 * macOS backend for the POSIX port. Differs from the Linux backend where
 * macOS lacks the corresponding POSIX APIs:
 *
 * - pthread_condattr_setclock is missing, so timed waits convert the
 *   absolute CLOCK_MONOTONIC deadline to a relative timeout and wait
 *   with pthread_cond_timedwait_relative_np.
 * - clock_nanosleep is missing, so sleeps use nanosleep. Note that macOS
 *   applies timer coalescing to threads without a realtime policy, so
 *   sleeps and timeouts may overshoot by a few percent.
 * - POSIX timers (timer_create) are missing, so timers use a GCD
 *   dispatch source on a private serial queue.
 * - pthread_setname_np can only name the calling thread, so threads
 *   name themselves from a start trampoline.
 */

#include "osal.h"
#include "osal_sys.h"
#include "osal_posix.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <limits.h>

#include <pthread.h>

#include <errno.h>
#include <unistd.h>

#define NSECS_PER_SEC (1 * 1000 * 1000 * 1000)

/* Max thread name length on macOS, including terminator */
#define THREAD_NAME_SIZE 64

typedef struct os_thread_start
{
   void (*entry) (void * arg);
   void * arg;
   char name[THREAD_NAME_SIZE];
} os_thread_start_t;

static void * os_thread_trampoline (void * arg)
{
   os_thread_start_t start = *(os_thread_start_t *)arg;

   free (arg);
   pthread_setname_np (start.name);
   start.entry (start.arg);
   return NULL;
}

os_thread_t * os_thread_create (
   const char * name,
   uint32_t priority,
   size_t stacksize,
   void (*entry) (void * arg),
   void * arg)
{
   int result;
   os_thread_t * thread;
   os_thread_start_t * start;
   pthread_attr_t attr;
   size_t pagesize = (size_t)sysconf (_SC_PAGESIZE);

   thread = malloc (sizeof (*thread));
   CC_ASSERT (thread != NULL);

   start = malloc (sizeof (*start));
   CC_ASSERT (start != NULL);
   start->entry = entry;
   start->arg   = arg;
   strlcpy (start->name, name, sizeof (start->name));

   /* macOS rejects stack sizes that are not a multiple of the page size */
   stacksize = PTHREAD_STACK_MIN + stacksize;
   stacksize = (stacksize + pagesize - 1) / pagesize * pagesize;

   pthread_attr_init (&attr);
   result = pthread_attr_setstacksize (&attr, stacksize);
   CC_ASSERT (result == 0);

   result = pthread_create (&thread->thread, &attr, os_thread_trampoline, start);
   CC_ASSERT (result == 0);

   pthread_attr_destroy (&attr);
   return thread;
}

void os_cond_init (pthread_cond_t * cond)
{
   pthread_cond_init (cond, NULL);
}

int os_cond_timedwait (
   pthread_cond_t * cond,
   pthread_mutex_t * mutex,
   const struct timespec * deadline)
{
   struct timespec now;
   struct timespec rel;

   clock_gettime (CLOCK_MONOTONIC, &now);
   rel.tv_sec  = deadline->tv_sec - now.tv_sec;
   rel.tv_nsec = deadline->tv_nsec - now.tv_nsec;
   if (rel.tv_nsec < 0)
   {
      rel.tv_sec--;
      rel.tv_nsec += NSECS_PER_SEC;
   }

   if (rel.tv_sec < 0 || (rel.tv_sec == 0 && rel.tv_nsec == 0))
   {
      return ETIMEDOUT;
   }

   return pthread_cond_timedwait_relative_np (cond, mutex, &rel);
}

void os_nanosleep (uint64_t nsec)
{
   struct timespec ts;
   struct timespec remain;

   ts.tv_sec  = nsec / NSECS_PER_SEC;
   ts.tv_nsec = nsec % NSECS_PER_SEC;
   while (nanosleep (&ts, &remain) != 0)
   {
      ts = remain;
   }
}

static void os_timer_disarm (os_timer_t * timer)
{
   dispatch_source_set_timer (timer->source, DISPATCH_TIME_FOREVER, 0, 0);
}

static void os_timer_handler (void * arg)
{
   os_timer_t * timer = arg;

   if (timer->oneshot)
   {
      os_timer_disarm (timer);
   }

   if (timer->fn)
      timer->fn (timer, timer->arg);
}

static void os_timer_noop (void * arg)
{
}

os_timer_t * os_timer_create (
   uint32_t us,
   void (*fn) (os_timer_t *, void * arg),
   void * arg,
   bool oneshot)
{
   os_timer_t * timer;
   dispatch_queue_attr_t attr;

   timer = (os_timer_t *)malloc (sizeof (*timer));
   CC_ASSERT (timer != NULL);

   timer->fn      = fn;
   timer->arg     = arg;
   timer->us      = us;
   timer->oneshot = oneshot;

   /* Callbacks run serially on a private high priority queue */
   attr = dispatch_queue_attr_make_with_qos_class (
      DISPATCH_QUEUE_SERIAL,
      QOS_CLASS_USER_INTERACTIVE,
      0);
   timer->queue = dispatch_queue_create ("os_timer", attr);
   CC_ASSERT (timer->queue != NULL);

   timer->source = dispatch_source_create (
      DISPATCH_SOURCE_TYPE_TIMER,
      0,
      DISPATCH_TIMER_STRICT,
      timer->queue);
   CC_ASSERT (timer->source != NULL);

   dispatch_set_context (timer->source, timer);
   dispatch_source_set_event_handler_f (timer->source, os_timer_handler);
   os_timer_disarm (timer);
   dispatch_activate (timer->source);

   return timer;
}

void os_timer_set (os_timer_t * timer, uint32_t us)
{
   timer->us = us;
}

void os_timer_start (os_timer_t * timer)
{
   uint64_t interval = (uint64_t)timer->us * 1000;

   dispatch_source_set_timer (
      timer->source,
      dispatch_time (DISPATCH_TIME_NOW, interval),
      (timer->oneshot) ? DISPATCH_TIME_FOREVER : interval,
      0);
}

void os_timer_stop (os_timer_t * timer)
{
   os_timer_disarm (timer);
}

void os_timer_destroy (os_timer_t * timer)
{
   dispatch_source_cancel (timer->source);

   /* Wait for any callback in progress to finish */
   dispatch_sync_f (timer->queue, NULL, os_timer_noop);

   dispatch_release (timer->source);
   dispatch_release (timer->queue);
   free (timer);
}

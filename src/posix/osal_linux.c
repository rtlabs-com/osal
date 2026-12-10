/*********************************************************************
 *        _       _         _
 *  _ __ | |_  _ | |  __ _ | |__   ___
 * | '__|| __|(_)| | / _` || '_ \ / __|
 * | |   | |_  _ | || (_| || |_) |\__ \
 * |_|    \__|(_)|_| \__,_||_.__/ |___/
 *
 * www.rt-labs.com
 * Copyright 2017 rt-labs AB, Sweden.
 *
 * This software is licensed under the terms of the BSD 3-clause
 * license. See the file LICENSE distributed with this software for
 * full license information.
 ********************************************************************/

/* Linux backend for the POSIX port */

#define _GNU_SOURCE /* For pthread_setname_mp() */

#include "osal.h"
#include "osal_sys.h"
#include "osal_posix.h"

#include <stdlib.h>
#include <time.h>
#include <signal.h>
#include <limits.h>

#include <pthread.h>

#include <unistd.h>

#include <sys/syscall.h>

/* Priority of timer callback thread (if USE_SCHED_FIFO is set) */
#define TIMER_PRIO 30

#define NSECS_PER_SEC (1 * 1000 * 1000 * 1000)

os_thread_t * os_thread_create (
   const char * name,
   uint32_t priority,
   size_t stacksize,
   void (*entry) (void * arg),
   void * arg)
{
   int result;
   os_thread_t * thread;
   pthread_attr_t attr;

   thread = malloc (sizeof (*thread));
   CC_ASSERT (thread != 0);

   pthread_attr_init (&attr);
   pthread_attr_setstacksize (&attr, PTHREAD_STACK_MIN + stacksize);

#if defined(USE_SCHED_FIFO)
   CC_STATIC_ASSERT (_POSIX_THREAD_PRIORITY_SCHEDULING > 0);
   struct sched_param param = {.sched_priority = priority};
   pthread_attr_setinheritsched (&attr, PTHREAD_EXPLICIT_SCHED);
   pthread_attr_setschedpolicy (&attr, SCHED_FIFO);
   pthread_attr_setschedparam (&attr, &param);
#endif

   result = pthread_create (&thread->thread, &attr, (void *)entry, arg);
   CC_ASSERT (result == 0);

   pthread_setname_np (thread->thread, name);
   return thread;
}

void os_cond_init (pthread_cond_t * cond)
{
   pthread_condattr_t cattr;

   pthread_condattr_init (&cattr);
   pthread_condattr_setclock (&cattr, CLOCK_MONOTONIC);
   pthread_cond_init (cond, &cattr);
}

int os_cond_timedwait (
   pthread_cond_t * cond,
   pthread_mutex_t * mutex,
   const struct timespec * deadline)
{
   return pthread_cond_timedwait (cond, mutex, deadline);
}

void os_nanosleep (uint64_t nsec)
{
   struct timespec ts;
   struct timespec remain;

   ts.tv_sec  = nsec / NSECS_PER_SEC;
   ts.tv_nsec = nsec % NSECS_PER_SEC;
   while (clock_nanosleep (CLOCK_MONOTONIC, 0, &ts, &remain) != 0)
   {
      ts = remain;
   }
}

static void os_timer_thread (void * arg)
{
   os_timer_t * timer = arg;
   sigset_t sigset;
   siginfo_t si;
   struct timespec tmo;

   timer->thread_id = (pid_t)syscall (SYS_gettid);

   /* Add SIGALRM */
   sigemptyset (&sigset);
   sigprocmask (SIG_BLOCK, &sigset, NULL);
   sigaddset (&sigset, SIGALRM);

   tmo.tv_sec  = 0;
   tmo.tv_nsec = 500 * 1000 * 1000;

   while (!timer->exit)
   {
      int sig = sigtimedwait (&sigset, &si, &tmo);
      if (sig == SIGALRM)
      {
         if (timer->fn)
            timer->fn (timer, timer->arg);
      }
   }
}

os_timer_t * os_timer_create (
   uint32_t us,
   void (*fn) (os_timer_t *, void * arg),
   void * arg,
   bool oneshot)
{
   os_timer_t * timer;
   struct sigevent sev;
   sigset_t sigset;
   int res;

   /* Block SIGALRM in calling thread */
   sigemptyset (&sigset);
   sigaddset (&sigset, SIGALRM);
   sigprocmask (SIG_BLOCK, &sigset, NULL);

   timer = (os_timer_t *)malloc (sizeof (*timer));
   CC_ASSERT (timer != NULL);

   timer->exit      = false;
   timer->thread_id = 0;
   timer->fn        = fn;
   timer->arg       = arg;
   timer->us        = us;
   timer->oneshot   = oneshot;

   /* Create timer thread */
   timer->thread =
      os_thread_create ("os_timer", TIMER_PRIO, 1024, os_timer_thread, timer);
   CC_ASSERT (timer->thread != NULL);


   /* Wait until timer thread sets its (kernel) thread id */
   do
   {
      sched_yield();
   } while (timer->thread_id == 0);

   /* Create timer */
   sev.sigev_notify            = SIGEV_THREAD_ID;
   sev.sigev_value.sival_ptr   = timer;
   sev._sigev_un._tid          = timer->thread_id;
   sev.sigev_signo             = SIGALRM;
   sev.sigev_notify_attributes = NULL;

   res = timer_create (CLOCK_MONOTONIC, &sev, &timer->timerid);
   CC_ASSERT (res != -1);

   return timer;
}

void os_timer_set (os_timer_t * timer, uint32_t us)
{
   timer->us = us;
}

void os_timer_start (os_timer_t * timer)
{
   struct itimerspec its;
   uint32_t sec = timer->us / (1000 * 1000);
   uint32_t us = timer->us - sec * 1000 * 1000;

   /* Start timer */
   its.it_value.tv_sec     = sec;
   its.it_value.tv_nsec    = 1000 * us;
   its.it_interval.tv_sec  = (timer->oneshot) ? 0 : its.it_value.tv_sec;
   its.it_interval.tv_nsec = (timer->oneshot) ? 0 : its.it_value.tv_nsec;
   timer_settime (timer->timerid, 0, &its, NULL);
}

void os_timer_stop (os_timer_t * timer)
{
   struct itimerspec its;

   /* Stop timer */
   its.it_value.tv_sec     = 0;
   its.it_value.tv_nsec    = 0;
   its.it_interval.tv_sec  = 0;
   its.it_interval.tv_nsec = 0;
   timer_settime (timer->timerid, 0, &its, NULL);
}

void os_timer_destroy (os_timer_t * timer)
{
   timer->exit = true;
   pthread_join (timer->thread->thread, NULL);
   timer_delete (timer->timerid);
   free (timer);
}

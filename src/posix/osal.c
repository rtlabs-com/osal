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

/*
 * Shared implementation for POSIX systems. Functionality that differs
 * between systems is implemented in a per-system backend, see
 * osal_posix.h.
 */

#include "osal.h"
#include "osal_sys.h"
#include "osal_posix.h"

#include <stdlib.h>
#include <time.h>

#include <pthread.h>

#include <errno.h>
#include <unistd.h>

#define NSECS_PER_SEC (1 * 1000 * 1000 * 1000)

void * os_malloc (size_t size)
{
   return malloc (size);
}

void os_free (void * ptr)
{
   free (ptr);
}

os_mutex_t * os_mutex_create (void)
{
   int result;
   os_mutex_t * mutex;
   pthread_mutexattr_t mattr;

   mutex = malloc (sizeof (os_mutex_t));
   CC_ASSERT (mutex != NULL);

#if !defined(__APPLE__)
   /* macOS accepts PTHREAD_PRIO_INHERIT but does not advertise it */
   CC_STATIC_ASSERT (_POSIX_THREAD_PRIO_INHERIT > 0);
#endif
   pthread_mutexattr_init (&mattr);
   pthread_mutexattr_setprotocol (&mattr, PTHREAD_PRIO_INHERIT);
   pthread_mutexattr_settype (&mattr, PTHREAD_MUTEX_RECURSIVE);

   result = pthread_mutex_init (&mutex->mutex, &mattr);
   CC_ASSERT (result == 0);

   return mutex;
}

void os_mutex_lock (os_mutex_t * mutex)
{
   pthread_mutex_lock (&mutex->mutex);
}

void os_mutex_unlock (os_mutex_t * mutex)
{
   pthread_mutex_unlock (&mutex->mutex);
}

void os_mutex_destroy (os_mutex_t * mutex)
{
   pthread_mutex_destroy (&mutex->mutex);
   free (mutex);
}

/* Compute absolute CLOCK_MONOTONIC deadline ms milliseconds from now */
static void os_deadline_from_ms (uint32_t ms, struct timespec * deadline)
{
   uint64_t nsec = (uint64_t)ms * 1000 * 1000;

   clock_gettime (CLOCK_MONOTONIC, deadline);
   nsec += deadline->tv_nsec;
   deadline->tv_sec += nsec / NSECS_PER_SEC;
   deadline->tv_nsec = nsec % NSECS_PER_SEC;
}

os_sem_t * os_sem_create (size_t count)
{
   os_sem_t * sem;
   pthread_mutexattr_t mattr;

   sem = malloc (sizeof (*sem));
   CC_ASSERT (sem != NULL);

   os_cond_init (&sem->cond);
   pthread_mutexattr_init (&mattr);
   pthread_mutexattr_setprotocol (&mattr, PTHREAD_PRIO_INHERIT);
   pthread_mutex_init (&sem->mutex, &mattr);
   sem->count = count;

   return sem;
}

bool os_sem_wait (os_sem_t * sem, uint32_t time)
{
   struct timespec ts;
   int error = 0;

   if (time != OS_WAIT_FOREVER)
   {
      os_deadline_from_ms (time, &ts);
   }

   pthread_mutex_lock (&sem->mutex);
   while (sem->count == 0)
   {
      if (time != OS_WAIT_FOREVER)
      {
         error = os_cond_timedwait (&sem->cond, &sem->mutex, &ts);
         CC_ASSERT (error != EINVAL);
         if (error)
         {
            goto timeout;
         }
      }
      else
      {
         error = pthread_cond_wait (&sem->cond, &sem->mutex);
         CC_ASSERT (error != EINVAL);
      }
   }

   sem->count--;

timeout:
   pthread_mutex_unlock (&sem->mutex);
   return (error != 0);
}

void os_sem_signal (os_sem_t * sem)
{
   pthread_mutex_lock (&sem->mutex);
   sem->count++;
   pthread_cond_signal (&sem->cond);
   pthread_mutex_unlock (&sem->mutex);
}

void os_sem_destroy (os_sem_t * sem)
{
   pthread_cond_destroy (&sem->cond);
   pthread_mutex_destroy (&sem->mutex);
   free (sem);
}

void os_usleep (uint32_t usec)
{
   os_nanosleep ((uint64_t)usec * 1000);
}

uint32_t os_get_current_time_us (void)
{
   struct timespec ts;

   clock_gettime (CLOCK_MONOTONIC, &ts);
   return ts.tv_sec * 1000 * 1000 + ts.tv_nsec / 1000;
}

os_tick_t os_tick_current (void)
{
   struct timespec ts;
   os_tick_t       tick;

   clock_gettime (CLOCK_MONOTONIC, &ts);
   tick = ts.tv_sec;
   tick *= NSECS_PER_SEC;
   tick += ts.tv_nsec;
   return tick;
}

os_tick_t os_tick_from_us (uint32_t us)
{
   return (os_tick_t)us * 1000;
}

void os_tick_sleep (os_tick_t tick)
{
   os_nanosleep (tick);
}

os_event_t * os_event_create (void)
{
   os_event_t * event;
   pthread_mutexattr_t mattr;

   event = (os_event_t *)malloc (sizeof (*event));
   CC_ASSERT (event != NULL);

   os_cond_init (&event->cond);
   pthread_mutexattr_init (&mattr);
   pthread_mutexattr_setprotocol (&mattr, PTHREAD_PRIO_INHERIT);
   pthread_mutex_init (&event->mutex, &mattr);
   event->flags = 0;

   return event;
}

bool os_event_wait (os_event_t * event, uint32_t mask, uint32_t * value, uint32_t time)
{
   struct timespec ts;
   int error = 0;

   if (time != OS_WAIT_FOREVER)
   {
      os_deadline_from_ms (time, &ts);
   }

   pthread_mutex_lock (&event->mutex);

   while ((event->flags & mask) == 0)
   {
      if (time != OS_WAIT_FOREVER)
      {
         error = os_cond_timedwait (&event->cond, &event->mutex, &ts);
         CC_ASSERT (error != EINVAL);
         if (error)
         {
            goto timeout;
         }
      }
      else
      {
         error = pthread_cond_wait (&event->cond, &event->mutex);
         CC_ASSERT (error != EINVAL);
      }
   }

timeout:
   *value = event->flags & mask;
   pthread_mutex_unlock (&event->mutex);
   return (error != 0);
}

void os_event_set (os_event_t * event, uint32_t value)
{
   pthread_mutex_lock (&event->mutex);
   event->flags |= value;
   pthread_cond_signal (&event->cond);
   pthread_mutex_unlock (&event->mutex);
}

void os_event_clr (os_event_t * event, uint32_t value)
{
   pthread_mutex_lock (&event->mutex);
   event->flags &= ~value;
   pthread_mutex_unlock (&event->mutex);
}

void os_event_destroy (os_event_t * event)
{
   pthread_cond_destroy (&event->cond);
   pthread_mutex_destroy (&event->mutex);
   free (event);
}

os_mbox_t * os_mbox_create (size_t size)
{
   os_mbox_t * mbox;
   pthread_mutexattr_t mattr;

   mbox = (os_mbox_t *)malloc (sizeof (*mbox) + size * sizeof (void *));
   CC_ASSERT (mbox != NULL);

   os_cond_init (&mbox->cond);
   pthread_mutexattr_init (&mattr);
   pthread_mutexattr_setprotocol (&mattr, PTHREAD_PRIO_INHERIT);
   pthread_mutex_init (&mbox->mutex, &mattr);

   mbox->r     = 0;
   mbox->w     = 0;
   mbox->count = 0;
   mbox->size  = size;

   return mbox;
}

bool os_mbox_fetch (os_mbox_t * mbox, void ** msg, uint32_t time)
{
   struct timespec ts;
   int error = 0;

   if (time != OS_WAIT_FOREVER)
   {
      os_deadline_from_ms (time, &ts);
   }

   pthread_mutex_lock (&mbox->mutex);

   while (mbox->count == 0)
   {
      if (time != OS_WAIT_FOREVER)
      {
         error = os_cond_timedwait (&mbox->cond, &mbox->mutex, &ts);
         CC_ASSERT (error != EINVAL);
         if (error)
         {
            goto timeout;
         }
      }
      else
      {
         error = pthread_cond_wait (&mbox->cond, &mbox->mutex);
         CC_ASSERT (error != EINVAL);
      }
   }

   *msg = mbox->msg[mbox->r++];
   if (mbox->r == mbox->size)
      mbox->r = 0;

   mbox->count--;

timeout:
   pthread_mutex_unlock (&mbox->mutex);
   pthread_cond_signal (&mbox->cond);

   return (error != 0);
}

bool os_mbox_post (os_mbox_t * mbox, void * msg, uint32_t time)
{
   struct timespec ts;
   int error = 0;

   if (time != OS_WAIT_FOREVER)
   {
      os_deadline_from_ms (time, &ts);
   }

   pthread_mutex_lock (&mbox->mutex);

   while (mbox->count == mbox->size)
   {
      if (time != OS_WAIT_FOREVER)
      {
         error = os_cond_timedwait (&mbox->cond, &mbox->mutex, &ts);
         CC_ASSERT (error != EINVAL);
         if (error)
         {
            goto timeout;
         }
      }
      else
      {
         error = pthread_cond_wait (&mbox->cond, &mbox->mutex);
         CC_ASSERT (error != EINVAL);
      }
   }

   mbox->msg[mbox->w++] = msg;
   if (mbox->w == mbox->size)
      mbox->w = 0;

   mbox->count++;

timeout:
   pthread_mutex_unlock (&mbox->mutex);
   pthread_cond_signal (&mbox->cond);

   return (error != 0);
}

void os_mbox_destroy (os_mbox_t * mbox)
{
   pthread_cond_destroy (&mbox->cond);
   pthread_mutex_destroy (&mbox->mutex);
   free (mbox);
}

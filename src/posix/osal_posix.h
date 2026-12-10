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

#ifndef OSAL_POSIX_H
#define OSAL_POSIX_H

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Interface between the shared POSIX implementation (osal.c) and the
 * per-system backend (osal_<system>.c). The backend also implements
 * os_thread_create and the os_timer API.
 */

#include <pthread.h>
#include <stdint.h>
#include <time.h>

/* Initialise a condition variable for use with os_cond_timedwait */
void os_cond_init (pthread_cond_t * cond);

/* Wait on cond until the absolute CLOCK_MONOTONIC deadline. Returns 0
 * if signalled (or woken spuriously), ETIMEDOUT if the deadline has
 * passed. */
int os_cond_timedwait (
   pthread_cond_t * cond,
   pthread_mutex_t * mutex,
   const struct timespec * deadline);

/* Sleep for at least nsec nanoseconds */
void os_nanosleep (uint64_t nsec);

#ifdef __cplusplus
}
#endif

#endif /* OSAL_POSIX_H */

# OSAL Zephyr backend

This backend implements osal on Zephyr kernel primitives (`k_thread`,
`k_mutex`, `k_sem`, `k_event`, `k_msgq`, `k_timer`).

osal does not ship a Zephyr `module.yml`. A separate glue module adds
osal to the build when `CONFIG_OSAL` is enabled, and loads this
directory's `Kconfig`. That file defines `CONFIG_OSAL` and selects the
kernel options the backend needs (`EVENTS`, `DYNAMIC_THREAD`,
`DYNAMIC_THREAD_ALLOC`, `THREAD_STACK_INFO`, `THREAD_NAME`). The backend
is chosen automatically when `ZEPHYR_BASE` is set (see
`cmake/Generic.cmake`).

## Application settings

```ini
CONFIG_HEAP_MEM_POOL_SIZE=<size>
CONFIG_MAIN_STACK_SIZE=<size>
CONFIG_LOG=y   # optional
```

- `HEAP_MEM_POOL_SIZE`: every osal object, including each thread stack
  created by `os_thread_create()`, comes from the Zephyr system heap
  (`k_malloc`). Size it for the stacks and objects your application
  creates.
- `MAIN_STACK_SIZE`: increase it if the application does real work, such
  as initialising p-net, on the main thread. A stack overflow corrupts
  memory instead of failing cleanly.
- `LOG`: enables `os_log()` output through Zephyr logging. Without it,
  log calls do nothing.

## Thread priorities

As on the other osal backends, a higher priority number means a more
important thread. The backend maps osal priority `p` to Zephyr priority
`CONFIG_NUM_PREEMPT_PRIORITIES - 1 - p`, so the usable range is
`0 .. CONFIG_NUM_PREEMPT_PRIORITIES - 1` (0 to 14 by default). Larger
values are clamped to the highest preemptive priority. All osal threads
are preemptive. Zephyr's main thread runs at Zephyr priority 0
(`CONFIG_MAIN_THREAD_PRIORITY`), which equals the highest osal priority.

## Timers

`os_timer_*` callbacks run in interrupt context (the Zephyr system clock
interrupt). Only call interrupt-safe functions from them, such as
`os_event_set()` or `os_sem_signal()`.

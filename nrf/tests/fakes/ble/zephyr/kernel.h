/* Hand-written fake of the few Zephyr names nrf/ble/hal_port_ble.c uses. */
#ifndef FAKE_ZEPHYR_KERNEL_H
#define FAKE_ZEPHYR_KERNEL_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <errno.h>
#include <sys/types.h>

#ifndef EALREADY
#define EALREADY 120
#endif
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))

#define CONFIG_BT_GATT_DYNAMIC_DB 1
#define CONFIG_BT_DEVICE_NAME_DYNAMIC 1
#define CONFIG_BT_DEVICE_NAME_MAX 29

struct k_spinlock { int unused; };
typedef int k_spinlock_key_t;
static inline k_spinlock_key_t k_spin_lock(struct k_spinlock *l) { (void)l; return 0; }
static inline void k_spin_unlock(struct k_spinlock *l, k_spinlock_key_t k) { (void)l; (void)k; }

struct k_work { void (*handler)(struct k_work *work); };
#define K_WORK_DEFINE(name, fn) static struct k_work name = { fn }
/* The fake runs work at once. */
static inline int k_work_submit(struct k_work *work) { work->handler(work); return 0; }
#endif

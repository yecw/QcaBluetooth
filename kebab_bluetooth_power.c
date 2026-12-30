/* Native Command-DB Bluetooth regulator discovery backend.
 * In the 16K kebab XNU tree this block is compiled at the end of
 * bsd/dev/kebab_rpmh.c. The parser lives in kebab_bt_power_impl.h.
 */
#if defined(KEBAB)
#include <sys/types.h>
#include <sys/errno.h>
#include <sys/systm.h>
#include <sys/proc_internal.h>
#include <kern/debug.h>
#include <machine/machine_routines.h>
#include "kebab_bluetooth.h"
#include "kebab_bt_power_impl.h"
extern vm_offset_t ml_io_map(vm_offset_t, vm_size_t);
extern uint32_t kebab_rpmh_read32(vm_offset_t, uint32_t);
extern void kebab_spmi_bus_lock(void);
extern void kebab_spmi_bus_unlock(void);

/* Bluetooth resource discovery is read-only and separate from the existing
 * touch rail encoder. No new resource is added to that write whitelist. */
extern int get_preemption_level(void);
static vm_offset_t kbp_native_db;
static int
kbp_native_read32(void *context, uint32_t offset, uint32_t *value)
{
 (void)context;
 if (!value || (offset & 3u) || offset > KBP_DB_SIZE - 4u) return EINVAL;
 if (!kbp_native_db) {
  kbp_native_db = ml_io_map(KBP_DB_PA, KBP_DB_SIZE);
  if (!kbp_native_db) return ENOMEM;
 }
 *value = kebab_rpmh_read32(kbp_native_db, offset);
 return 0;
}
void
kebab_bluetooth_power_report(void)
{
 if (panic_active() || ml_at_interrupt_context() || get_preemption_level() ||
     !ml_get_interrupts_enabled()) {
  printf("KEBAB BTPWR: end error=%d unsafe-context; no register access\n", EBUSY);
  return;
 }
 if (__atomic_load_n(&initproc, __ATOMIC_ACQUIRE) == PROC_NULL) {
  printf("KEBAB BTPWR: end error=%d BSD startup incomplete; no register access\n", EAGAIN);
  return;
 }
 const struct kbp_io io = { kbp_native_read32, NULL };
 struct kbp_result result;
 struct kbp_conflict conflict;
 kebab_spmi_bus_lock();
 int error = kbp_discover(&io, KBP_DB_SIZE, &result, &conflict);
 kebab_spmi_bus_unlock();
 printf("KEBAB BTPWR: cmd-db=%08x+%x version=%u standalone=%u error=%d\n",
     KBP_DB_PA, KBP_DB_SIZE, result.version, result.standalone, error);
 if (error == EEXIST)
  printf("KEBAB BTPWR: duplicate resource-index=%u table=%u entry=%u offset=%x first=%08x second=%08x\n",
      conflict.resource, conflict.slave_table, conflict.entry, conflict.offset,
      conflict.first_address, conflict.second_address);
 if (!error) for (unsigned i = 0; i < KBP_RESOURCE_COUNT; ++i)
  printf("KEBAB BTPWR: resource=%s address=%08x slave-version=%04x aux-bytes=%u matches=%u\n",
      kbp_names[i], result.resources[i].address,
      result.resources[i].slave_version, result.resources[i].auxiliary_length,
      result.resources[i].matches);
 printf("KEBAB BTPWR: end error=%d read-only; board binding and rail ownership not established\n", error);
}
#endif

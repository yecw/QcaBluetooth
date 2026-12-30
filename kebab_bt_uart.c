/* Explicit SE6 internal loopback; controller reset/power/pins untouched. */
#if defined(KEBAB)
#include <sys/types.h>
#include <sys/errno.h>
#include <sys/systm.h>
#include <sys/proc_internal.h>
#include <kern/debug.h>
#include <kern/clock.h>
#include <libkern/libkern.h>
#include <machine/machine_routines.h>
#include "kebab_geni.h"
#include "kebab_bluetooth.h"
#include "kebab_bt_uart_impl.h"
extern vm_offset_t ml_io_map(vm_offset_t,vm_size_t);
extern int get_preemption_level(void);
static struct { vm_offset_t se,pll,root,vote;bool dead;struct kbu_owner owner;unsigned default_writes; } kbu_native;
/* Fixed, cache-line-contained last-transaction record. A NoC failure can
 * remove USB before its TX ring drains. Crashdump recovery reads only this
 * named record and the console ring after verifying the loaded image header;
 * it never needs a full RAM dump or key-bearing memory. */
static volatile struct {
 uint64_t sequence,completed,mapped_address;
 uint32_t space,offset,value,write,phase,frames,tx,rx;
 int32_t error;
} kbu_trace __attribute__((aligned(64)));
_Static_assert(sizeof(kbu_trace)==64,"last-MMIO trace must fit one cache line");
static void
kbu_trace_publish(void)
{
 /* SM8250's qualified data cache line is64 bytes, this record is64 aligned. */
 __asm__ volatile("dc cvac, %0" :: "r"(&kbu_trace) : "memory");
 __asm__ volatile("dsb sy" ::: "memory");
}
static void
kbu_trace_begin(void *ctx,enum kbu_space space,uint32_t off,uint32_t value,bool write)
{
 const struct kbu_result *out=(const struct kbu_result *)ctx;
 ++kbu_trace.sequence;kbu_trace.mapped_address=0;kbu_trace.space=space;kbu_trace.offset=off;kbu_trace.value=value;kbu_trace.write=write;kbu_trace.error=0;
 kbu_trace.phase=out?out->phase:0;kbu_trace.frames=out?out->frames:0;kbu_trace.tx=out?out->tx:0;kbu_trace.rx=out?out->rx:0;
 kbu_trace_publish();
}
static void
kbu_trace_end(int error,uint32_t value)
{
 kbu_trace.error=error;kbu_trace.value=value;kbu_trace.completed=kbu_trace.sequence;kbu_trace_publish();
}

/* All mappings and I/O require the shared GENI transaction mutex. The
 * bounded explicit bootstrap test holds it through restore. No automatic
 * background poller/long-lived receive path or userspace API is published. */
static int
kbu_native_address(enum kbu_space space,uint32_t off,bool write,vm_offset_t *address)
{
 if(!kbu_allowed(space,off,write))return EINVAL;
 vm_offset_t *map;uint32_t pa,base,size;
 if(space==KBU_SE){map=&kbu_native.se;pa=0x00998000;base=0;size=0x4000;}
 else if(off<0x1000){map=&kbu_native.pll;pa=0x00100000;base=0;size=0x1000;}
 else if(off==0x52018||off==0x52008){map=&kbu_native.vote;pa=0x00152000;base=0x52000;size=0x1000;}
 else {map=&kbu_native.root;pa=0x00117000;base=0x17000;size=0x1000;}
 if(off<base||off-base>size-4)return EINVAL;
 if(!*map)*map=ml_io_map(pa,size);if(!*map)return ENOMEM;
 *address=*map+off-base;return 0;
}
static int
kbu_native_read(void *ctx,enum kbu_space space,uint32_t off,uint32_t *v)
{
 if(!v)return EINVAL;kbu_trace_begin(ctx,space,off,0,false);vm_offset_t addr;int e=kbu_native_address(space,off,false,&addr);if(e){kbu_trace_end(e,0);return e;}kbu_trace.mapped_address=addr;kbu_trace_publish();
 __asm__ volatile("dsb sy" ::: "memory");*v=*(volatile uint32_t *)addr;
 __asm__ volatile("dsb sy" ::: "memory");kbu_trace_end(0,*v);return 0;
}
static int
kbu_native_write(void *ctx,enum kbu_space space,uint32_t off,uint32_t v)
{
 kbu_trace_begin(ctx,space,off,v,true);
 /* Refuse an accidental repeat as a real error, never synthesize a write. */
 if(space==KBU_SE&&off==0x20&&kbu_native.default_writes){kbu_trace_end(EALREADY,v);return EALREADY;}
 vm_offset_t addr;int e=kbu_native_address(space,off,true,&addr);if(e){kbu_trace_end(e,v);return e;}kbu_trace.mapped_address=addr;kbu_trace_publish();
 __asm__ volatile("dsb sy" ::: "memory");*(volatile uint32_t *)addr=v;
 __asm__ volatile("dsb sy" ::: "memory");if(space==KBU_SE&&off==0x20)++kbu_native.default_writes;kbu_trace_end(0,v);return 0;
}
static void kbu_native_wait(void *ctx,uint32_t us){(void)ctx;delay(us);}
static uint64_t
kbu_native_now(void *ctx)
{
 (void)ctx;uint64_t ticks,ns;clock_get_uptime(&ticks);absolutetime_to_nanoseconds(ticks,&ns);return ns/1000;
}
void
kebab_bluetooth_uart_loopback(void)
{
 if(panic_active()||ml_at_interrupt_context()||get_preemption_level()||!ml_get_interrupts_enabled()){
  printf("KEBAB BTUART: end error=%d unsafe-context; no register access\n",EBUSY);return;
 }
 /* This destructive diagnostic is a post-BSD console operation. USB can
  * enumerate while platform/autoconfiguration is still in progress. The
  * real PID1 pointer is published by bsd_utaskbootstrap after that setup;
  * reject before any clock, mapping or mutex work until it exists. The
  * transport primitives themselves remain usable by a future owned driver. */
 if(__atomic_load_n(&initproc,__ATOMIC_ACQUIRE)==PROC_NULL){
  printf("KEBAB BTUART: end error=%d BSD startup incomplete; no register access\n",EAGAIN);return;
 }
 /* Existing acquisition owns only SE6/AHB votes and reports its real result.
  * Recheck branch accessibility inside our transaction before touching SE6. */
 kebab_bluetooth_clock_prepare();
 struct kbu_result out;memset(&out,0,sizeof(out));int e=EBUSY;
 const struct kbu_io io={kbu_native_read,kbu_native_write,kbu_native_wait,kbu_native_now,&out,&kbu_native.owner};
 kebab_geni_transaction_lock();
 if(!kbu_native.dead)e=kbu_loopback(&io,&out);
 if(out.changed&&!out.restored)kbu_native.dead=true;
 bool dead=kbu_native.dead;kebab_geni_transaction_unlock();
 printf("KEBAB BTUART: phase=%u frames=%u tx=%u rx=%u irq=%08x/%08x changed=%u restored=%u cleanup=%d quarantined=%u\n",out.phase,out.frames,out.tx,out.rx,out.mp,out.sp,out.changed,out.restored,out.cleanup_error,dead);
 printf("KEBAB BTUART: port default-state=%u actual-default-writes=%u\n",kbu_native.owner.default_state,kbu_native.default_writes);
 printf("KEBAB BTUART: preflight route=%08x gsi=%08x dma=%08x blocked=%03x value=%08x\n",out.route,out.gsi,out.dma,out.blocked_offset,out.blocked_value);
 printf("KEBAB BTUART: LUCID mode=%08x L=%08x user=%08x opmode=%08x alpha=%08x vote=%08x\n",out.pll[0],out.pll[1],out.pll[2],out.pll[3],out.pll[4],out.pll[5]);
 printf("KEBAB BTUART: end error=%d internal-SE6-only; no controller/HCI/RF qualification\n",e);
}
#endif

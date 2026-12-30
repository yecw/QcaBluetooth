/* QCA6390 / QUPv3 SE6 board backend. Explicit normal-console acquisition;
 * no automatic radio start, fabricated controller, address or power votes. */
#if defined(KEBAB)
#include <sys/types.h>
#include <sys/errno.h>
#include <sys/systm.h>
#include <kern/debug.h>
#include <kern/locks.h>
#include <kern/clock.h>
#include <libkern/libkern.h>
#include <machine/machine_routines.h>
#include "kebab_bluetooth.h"
#include "kebab_geni.h"
#include "kebab_geni_registers.h"
#include "kebab_bt_hw_impl.h"
#include "kebab_bt_clock_impl.h"
extern vm_offset_t ml_io_map(vm_offset_t,vm_size_t);
/* osfmk/arm/cpu_data.h is private to Mach; same exact ABI as the UFS core. */
extern int get_preemption_level(void);
/* Persistent C mappings match the existing boot-owned GENI backend lifetime. */
static struct {
 vm_offset_t gpio_low,gpio_high,gcc_vote,gcc_branch,se;
 uint32_t clock_owned;
 bool clock_dead;
} kbh_native;

static int
kbh_native_read(void *ctx,enum kbh_space space,uint32_t offset,uint32_t *value)
{
 (void)ctx;
 if(!value||!kbh_allowed(space,offset))return EINVAL;
 vm_offset_t *mapping;uint32_t physical,base,size;
 if(space==KBH_GPIO){
  if(offset>=0x7c000){mapping=&kbh_native.gpio_high;base=0x7c000;size=0x1000;}
  else{mapping=&kbh_native.gpio_low;base=0x10000;size=0x6000;}
  physical=0x0f900000+base; /* NORTH; touch uses a separate SOUTH tile. */
 }else if(space==KBH_GCC){
  if(offset==0x52008){mapping=&kbh_native.gcc_vote;base=0x52000;}
  else{mapping=&kbh_native.gcc_branch;base=0x17000;}
  physical=0x00100000+base;size=0x1000;
 }else{
  mapping=&kbh_native.se;base=0;physical=0x00998000;size=0x4000;
 }
 if(offset<base||offset-base>size-4)return EINVAL;
 if(!*mapping)*mapping=ml_io_map(physical,size);
 if(!*mapping)return ENOMEM;
 __asm__ volatile("dsb sy" ::: "memory");
 *value=*(volatile uint32_t *)(*mapping+offset-base);
 __asm__ volatile("dsb sy" ::: "memory");
 return 0;
}

void
kebab_bluetooth_hardware_report(void)
{
 if(panic_active()||ml_at_interrupt_context()||get_preemption_level()||!ml_get_interrupts_enabled()){
  printf("KEBAB BTHW: refused unsafe context; no mappings or register access\n");return;
 }
 struct kbh_snapshot status;
 /* The same mutex serializes touch's shared GCC vote register updates. */
 kebab_geni_transaction_lock();
 int error=kbh_snapshot_read(kbh_native_read,NULL,&status);
 kebab_geni_transaction_unlock();
 printf("KEBAB BTHW: fixed SE6/NORTH read-only snapshot error=%d valid=%x/%x/%x\n",error,status.gpio_valid,status.clock_valid,status.se_valid);
 for(unsigned i=0;i<6;++i)if((status.gpio_valid&(3u<<(i*2)))==(3u<<(i*2)))
  printf("KEBAB BTHW: GPIO%u ctl=%08x io=%08x mux=%u input=%u output=%u oe=%u\n",kbh_pins[i],status.gpio[i][0],status.gpio[i][1],(status.gpio[i][0]>>2)&15,status.gpio[i][1]&1,(status.gpio[i][1]>>1)&1,(status.gpio[i][0]>>9)&1);
 for(unsigned i=0;i<9;++i)if(status.clock_valid&(1u<<i))
  printf("KEBAB BTHW: GCC offset=%05x value=%08x\n",kbh_clock_offsets[i],status.clock[i]);
 for(unsigned i=0;i<12;++i)if(status.se_valid&(1u<<i))
  printf("KEBAB BTHW: SE6 offset=%03x value=%08x\n",kbh_se_offsets[i],status.se[i]);
 if((status.se_valid&0xc0)==0xc0)
  printf("KEBAB BTHW: TX FIFO depth=%u words width=%u bits; RX depth=%u words width=%u bits\n",kebab_geni_fifo_depth_words(status.se[6]),kebab_geni_fifo_width_bits(status.se[6]),kebab_geni_fifo_depth_words(status.se[7]),kebab_geni_fifo_width_bits(status.se[7]));
 if(error==EAGAIN)printf("KEBAB BTHW: SE6 registers deferred: required votes or running/valid HWCG clock state absent\n");
 printf("KEBAB BTHW: no GPIO/clock/power/controller writes; HCI and radio functionality not established\n");
}

/* Normal-context clock preparation. The only writable MMIO word in this
 * step is the fixed GCC vote register, and only the three SE6/wrap0 bits. */
static int
kbh_native_vote(void *ctx,uint32_t before,uint32_t after)
{
 if((before^after)&~KBH_REQUIRED_VOTES)return EINVAL;
 uint32_t current;int error=kbh_native_read(ctx,KBH_GCC,0x52008,&current);
 if(error)return error;
 if(current!=before)return EBUSY;
 __asm__ volatile("dsb sy" ::: "memory");
 *(volatile uint32_t *)(kbh_native.gcc_vote+8)=after;
 __asm__ volatile("dsb sy" ::: "memory");
 error=kbh_native_read(ctx,KBH_GCC,0x52008,&current);
 return error?error:current==after?0:EIO;
}
static void
kbh_native_wait_us(void *ctx,uint32_t us)
{
 (void)ctx;delay(us);
}
void
kebab_bluetooth_clock_prepare(void)
{
 if(panic_active()||ml_at_interrupt_context()||get_preemption_level()||!ml_get_interrupts_enabled()){
  printf("KEBAB BTCLK: end error=%d unsafe-context; no register access\n",EBUSY);return;
 }
 const struct kbh_clock_ops io={kbh_native_read,kbh_native_vote,kbh_native_wait_us,NULL};
 struct kbh_clock_result status;memset(&status,0,sizeof(status));
 kebab_geni_transaction_lock();
 int error=kbh_native.clock_dead?EBUSY:kbh_clock_prepare(&io,&status);
 if(!error)kbh_native.clock_owned|=status.added;
 else if(status.attempted&&!status.restored)kbh_native.clock_dead=true;
 uint32_t owned=kbh_native.clock_owned;bool dead=kbh_native.clock_dead;
 kebab_geni_transaction_unlock();
 printf("KEBAB BTCLK: error=%d before=%08x after=%08x added=%08x owned=%08x polls=%u attempted=%u restored=%u quarantined=%u\n",error,status.before,status.after,status.added,owned,status.polls,status.attempted,status.restored,dead);
 if(!error)kebab_bluetooth_hardware_report();
 printf("KEBAB BTCLK: end error=%d clocks-only; no GPIO/rail/RCG/UART/controller programming\n",error);
}
#endif

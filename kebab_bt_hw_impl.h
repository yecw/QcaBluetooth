/* Read-only board resource acquisition shared by hardware bring-up/tests.
 * Register facts: LineageOS SM8250 98a7970af93b7e01ee77156e7fa0eb7e059a57f0
 * kona-qupv3.dtsi, kona-pinctrl.dtsi, gcc-kona.c, qcom-geni-se.h,
 * clk-branch.c. This is an independently written fixed-resource adapter. */
enum kbh_space { KBH_GPIO, KBH_GCC, KBH_SE };
static const uint32_t kbh_pins[6]={16,17,18,19,21,124};
static const uint32_t kbh_clock_offsets[9]={
 0x52008,0x17004,0x17008,0x1772c,0x17730,0x17734,0x17738,0x1773c,0x17740
};
/* Status only: never read a FIFO data register, consume a byte or clear IRQs. */
static const uint32_t kbh_se_offsets[12]={
 0x68,0x6c,0x40,0x48,0x4c,0x908,0xe24,0xe28,0x800,0x804,0x610,0x640
};
#define KBH_REQUIRED_VOTES ((1u<<16)|(1u<<6)|(1u<<7))
#define KBH_CLOCK_OFF (1u<<31)
static bool
kbh_clocks_running(uint32_t vote,uint32_t master,uint32_t slave,uint32_t serial)
{
 if((vote&KBH_REQUIRED_VOTES)!=KBH_REQUIRED_VOTES)return false;
 if((master|serial)&KBH_CLOCK_OFF)return false;
 /* gcc-kona.c declares HWCG only for wrap0 slave AHB, bit1. In that
  * mode clk-branch.c intentionally does not wait for its CLK_OFF bit:
  * the bus ungates on demand. Do not apply this exception to SE6. */
 if((slave&KBH_CLOCK_OFF)&&!(slave&(1u<<1)))return false;
 return true;
}
struct kbh_snapshot {
 uint32_t gpio[6][2],clock[9],se[12];
 uint32_t gpio_valid,clock_valid,se_valid;
};
typedef int (*kbh_reader)(void *,enum kbh_space,uint32_t,uint32_t *);
static bool
kbh_allowed(enum kbh_space space,uint32_t offset)
{
 if(space==KBH_GPIO){
  for(unsigned i=0;i<6;++i)if(offset==kbh_pins[i]*0x1000||offset==kbh_pins[i]*0x1000+4)return true;
 }else if(space==KBH_GCC){
  for(unsigned i=0;i<9;++i)if(offset==kbh_clock_offsets[i])return true;
 }else if(space==KBH_SE){
  for(unsigned i=0;i<12;++i)if(offset==kbh_se_offsets[i])return true;
 }
 return false;
}
static int
kbh_snapshot_read(kbh_reader read,void *ctx,struct kbh_snapshot *out)
{
 if(!read||!out)return EINVAL;
 memset(out,0,sizeof(*out));
 for(unsigned i=0;i<6;++i){
  for(unsigned j=0;j<2;++j){
   int error=read(ctx,KBH_GPIO,kbh_pins[i]*0x1000+j*4,&out->gpio[i][j]);
   if(error)return error;
   out->gpio_valid|=1u<<(i*2+j);
  }
 }
 for(unsigned i=0;i<9;++i){
  int error=read(ctx,KBH_GCC,kbh_clock_offsets[i],&out->clock[i]);
  if(error)return error;
  out->clock_valid|=1u<<i;
 }
 if(!kbh_clocks_running(out->clock[0],out->clock[1],out->clock[2],out->clock[3]))return EAGAIN;
 for(unsigned i=0;i<12;++i){
  int error=read(ctx,KBH_SE,kbh_se_offsets[i],&out->se[i]);
  if(error)return error;
  out->se_valid|=1u<<i;
 }
 if(((out->se[0]>>8)&0xff)!=2)return EPROTONOSUPPORT;
 return 0;
}

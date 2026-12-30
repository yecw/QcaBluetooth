/* Bounded fixed SE6 clock vote, no rail/GPIO/UART programming. The board
 * lock serializes the shared GCC register. Roll back only newly added votes,
 * preserving all pre-existing and unrelated clock consumers. */
struct kbh_clock_ops {
 kbh_reader read;
 int (*vote)(void *,uint32_t,uint32_t);
 void (*wait_us)(void *,uint32_t);
 void *ctx;
};
struct kbh_clock_result {
 uint32_t before,after,added,halt[3],polls;
 bool attempted,restored;
};
static int
kbh_clock_prepare(const struct kbh_clock_ops *io,struct kbh_clock_result *out)
{
 if(!io||!io->read||!io->vote||!io->wait_us||!out)return EINVAL;
 memset(out,0,sizeof(*out));
 int error=io->read(io->ctx,KBH_GCC,0x52008,&out->before);
 if(error)return error;
 out->after=out->before;out->added=KBH_REQUIRED_VOTES&~out->before;
 if(out->added){
  out->attempted=true;
  error=io->vote(io->ctx,out->before,out->before|KBH_REQUIRED_VOTES);
  if(error)goto restore;
 }
 for(unsigned i=0;i<200;++i){
  error=io->read(io->ctx,KBH_GCC,0x52008,&out->after);if(error)goto restore;
  for(unsigned j=0;j<3;++j){
   error=io->read(io->ctx,KBH_GCC,kbh_clock_offsets[1+j],&out->halt[j]);
   if(error)goto restore;
  }
  out->polls=i+1;
  if(kbh_clocks_running(out->after,out->halt[0],out->halt[1],out->halt[2]))return 0;
  io->wait_us(io->ctx,1);
 }
 error=ETIMEDOUT;
restore:
 if(!out->added){out->restored=true;return error;}
 /* A failed write can still have reached hardware. Read its real state,
  * then remove only the votes this call attempted to acquire. */
 uint32_t current;
 if(io->read(io->ctx,KBH_GCC,0x52008,&current))return error;
 out->after=current;
 if(current&out->added){
  if(io->vote(io->ctx,current,current&~out->added))return error;
  if(io->read(io->ctx,KBH_GCC,0x52008,&out->after)||(out->after&out->added))return error;
 }
 out->restored=true;return error;
}

/* Read-only firmware VFAT reader. No allocation, writes or arbitrary path traversal,
 * executable trust claim or Bluetooth service publication. Fixed ASCII names;
 * one checked LFN slot covers every permitted image/firmware name (<=12). */
struct kbf_fat {
 const uint8_t *raw;
 uint32_t bytes,bps,cluster_bytes,clusters,fat,fat_bytes,root,root_bytes,data,bits;
 uint64_t logical_bytes;
 uint32_t logical_clusters;
};
struct kbf_file { uint32_t first,bytes; };
static uint16_t kbf_u16(const uint8_t *p){return (uint16_t)(p[0]|p[1]<<8);}
static uint32_t kbf_u32(const uint8_t *p){return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static uint64_t kbf_u64(const uint8_t *p){return (uint64_t)kbf_u32(p)|(uint64_t)kbf_u32(p+4)<<32;}
static bool kbf_power2(uint32_t n){return n&&!(n&(n-1));}
static bool kbf_cluster(const struct kbf_fat *f,uint32_t n){return n>=2&&n-2<f->clusters&&n<(f->bits==12?0xff0u:f->bits==16?0xfff0u:0xffffff0u);}
static bool kbf_eoc(const struct kbf_fat *f,uint32_t n){return n>=(f->bits==12?0xff8u:f->bits==16?0xfff8u:0xffffff8u);}
static bool
kbf_name_equal(const uint8_t *entry,const char name[11])
{
 for(unsigned i=0;i<11;++i){
  unsigned a=entry[i],b=(uint8_t)name[i];
  if(a>='a'&&a<='z')a-=32;
  if(b>='a'&&b<='z')b-=32;
  if(a!=b)return false;
 }
 return true;
}
/* A fixed 8.3 lookup target is at most 12 ASCII characters with its dot.
 * Only a complete single-slot LFN can equal it. Reject orphan/multi-slot,
 * malformed termination/padding, type/cluster and alias-checksum mismatches. */
static bool
kbf_lfn_equal(const uint8_t *e,const char name[11])
{
 if(e[0]!=0x41||e[11]!=0x0f||e[12]||kbf_u16(e+26))return false;
 char wanted[13];unsigned count=0,base=8,ext=3;
 while(base&&name[base-1]==' ')--base;
 while(ext&&name[8+ext-1]==' ')--ext;
 for(unsigned j=0;j<base;++j)wanted[count++]=name[j];
 if(ext){wanted[count++]='.';for(unsigned j=0;j<ext;++j)wanted[count++]=name[8+j];}
 static const uint8_t positions[13]={1,3,5,7,9,14,16,18,20,22,24,28,30};
 for(unsigned j=0;j<13;++j){
  unsigned ch=kbf_u16(e+positions[j]);
  if(j>=count){if(ch!=(j==count?0u:0xffffu))return false;continue;}
  unsigned expected=(uint8_t)wanted[j];
  if(ch>='a'&&ch<='z')ch-=32;
  if(expected>='a'&&expected<='z')expected-=32;
  if(ch!=expected)return false;
 }
 return true;
}
static uint8_t
kbf_alias_checksum(const uint8_t *e)
{
 uint8_t sum=0;
 for(unsigned j=0;j<11;++j)sum=(uint8_t)((sum>>1)|((sum&1)<<7))+e[j];
 return sum;
}
static int
kbf_next(const struct kbf_fat *f,uint32_t n,uint32_t *next)
{
 if(!kbf_cluster(f,n))return EINVAL;
 uint32_t off=f->bits==12?n+n/2:f->bits==16?n*2:n*4;
 unsigned size=f->bits==32?4:2;
 if(off>f->fat_bytes||size>f->fat_bytes-off)return EINVAL;
 const uint8_t *p=f->raw+f->fat+off;
 uint32_t v=f->bits==32?kbf_u32(p)&0xfffffff:kbf_u16(p);
 if(f->bits==12)v=(n&1)?v>>4:v&0xfff;
 if(!kbf_eoc(f,v)&&!kbf_cluster(f,v))return EINVAL;
 *next=v;return 0;
}
static int
kbf_init(struct kbf_fat *f,const uint8_t *raw,uint32_t bytes)
{
 if(!f||!raw||bytes<512||kbf_u16(raw+510)!=0xaa55)return EINVAL;
 uint32_t bps=kbf_u16(raw+11),spc=raw[13],reserved=kbf_u16(raw+14),fats=raw[16];
 uint32_t entries=kbf_u16(raw+17),total=kbf_u16(raw+19),fatsectors=kbf_u16(raw+22),bits=0,active=0;
 if(!total)total=kbf_u32(raw+32);
 if(!kbf_power2(bps)||bps<512||bps>4096||!kbf_power2(spc)||spc>128||!reserved||fats<1||fats>2||!total)return EINVAL;
 if(!fatsectors){
  fatsectors=kbf_u32(raw+36);bits=32;
  uint32_t flags=kbf_u16(raw+40);
  if(entries||kbf_u16(raw+42)||(flags&~0x8fu))return EINVAL;
  if(flags&0x80)active=flags&15;
  if(active>=fats)return EINVAL;
 }else if(!entries||entries%(bps/32))return EINVAL;
 uint64_t fatbytes=(uint64_t)fatsectors*bps,rootbytes=((uint64_t)entries*32+bps-1)/bps*bps;
 uint64_t root=((uint64_t)reserved+(uint64_t)fats*fatsectors)*bps,data=root+rootbytes,extent=(uint64_t)total*bps;
 /* Firmware images may retain only the populated prefix of a larger logical
  * FAT volume. BPB geometry determines FAT width; the resident container is
  * the absolute read limit. All metadata and each complete file cluster must
  * fit the resident bytes. This is not a writable mount or a full FS check. */
 if(!fatsectors||data>=extent||data>=bytes||fatbytes>bytes)return EINVAL;
 uint32_t clusterbytes=bps*spc,logical=(uint32_t)((extent-data)/clusterbytes);
 uint32_t clusters=(bytes-(uint32_t)data)/clusterbytes;if(clusters>logical)clusters=logical;
 if(!logical||!clusters||logical>0xfffffedu)return EINVAL;
 if(!bits)bits=logical<4085?12:16;
 if(bits==16&&logical>=65525)return EINVAL;
 uint64_t needed=bits==12?((uint64_t)(logical+2)*3+1)/2:(uint64_t)(logical+2)*(bits/8);
 if(needed>fatbytes)return EINVAL;
 uint32_t fat=(uint32_t)(((uint64_t)reserved+(uint64_t)active*fatsectors)*bps);
 if(fats==2&&!(bits==32&&(kbf_u16(raw+40)&0x80))&&memcmp(raw+fat,raw+fat+(uint32_t)fatbytes,(size_t)fatbytes))return EINVAL;
 struct kbf_fat result={raw,bytes,bps,clusterbytes,clusters,fat,(uint32_t)fatbytes,
     bits==32?kbf_u32(raw+44):(uint32_t)root,(uint32_t)rootbytes,(uint32_t)data,bits,extent,logical};
 if(bits==32&&!kbf_cluster(&result,result.root))return EINVAL;
 *f=result;return 0;
}
static uint32_t kbf_cluster_offset(const struct kbf_fat *f,uint32_t cluster){return f->data+(cluster-2)*f->cluster_bytes;}
static int
kbf_directory(const struct kbf_fat *f,uint32_t first,bool fixed,const char name[11],bool directory,struct kbf_file *file)
{
 uint32_t cluster=first;bool seen=false,long_match=false;uint8_t checksum=0;struct kbf_file found={0,0};
 if(!fixed){
  uint32_t probe=first;
  for(uint32_t i=0;;++i){
   uint32_t next;if(i>=f->clusters||kbf_next(f,probe,&next))return EINVAL;
   if(kbf_eoc(f,next))break;
   probe=next;
  }
 }
 for(uint32_t walked=0;walked<=f->clusters;++walked){
  if(!fixed&&!kbf_cluster(f,cluster))return EINVAL;
  uint32_t off=fixed?f->root:kbf_cluster_offset(f,cluster),size=fixed?f->root_bytes:f->cluster_bytes;
  for(uint32_t i=0;i<size;i+=32){
   const uint8_t *e=f->raw+off+i;
   if(!e[0]){if(seen){*file=found;return 0;}return ENOENT;}
   if(e[0]==0xe5){long_match=false;continue;}
   if(e[11]==0x0f){long_match=kbf_lfn_equal(e,name);checksum=e[13];continue;}
   bool match=kbf_name_equal(e,name)||(long_match&&checksum==kbf_alias_checksum(e));long_match=false;
   if((e[11]&0x08)||!match)continue;
   if(seen||(e[11]&0xc0)||((e[11]&0x10)!=0)!=directory)return EINVAL;
   uint32_t n=kbf_u16(e+26),bytes=kbf_u32(e+28);
   if(f->bits==32)n|=(uint32_t)kbf_u16(e+20)<<16;
   else if(kbf_u16(e+20))return EINVAL;
   if(!kbf_cluster(f,n)||(directory?bytes!=0:!bytes))return EINVAL;
   found.first=n;found.bytes=bytes;seen=true;
  }
  if(fixed){if(seen){*file=found;return 0;}return ENOENT;}
  uint32_t next;int error=kbf_next(f,cluster,&next);if(error)return error;
  if(kbf_eoc(f,next)){if(seen){*file=found;return 0;}return ENOENT;}
  cluster=next;
 }
 return EINVAL; /* Directory cycle or unreasonable chain. */
}
static int
kbf_find(const struct kbf_fat *f,const char name[11],struct kbf_file *file)
{
 struct kbf_file dir,found;
 int error=kbf_directory(f,f->root,f->bits!=32,"IMAGE      ",true,&dir);if(error)return error;
 error=kbf_directory(f,dir.first,false,name,false,&found);if(error)return error;
 if(found.bytes>f->bytes)return EINVAL;
 uint32_t remaining=found.bytes,cluster=found.first;
 for(uint32_t walked=0;walked<f->clusters;++walked){
  uint32_t next;if(kbf_next(f,cluster,&next))return EINVAL;
  if(remaining<=f->cluster_bytes){if(!kbf_eoc(f,next))return EINVAL;*file=found;return 0;}
  if(kbf_eoc(f,next))return EINVAL;
  remaining-=f->cluster_bytes;cluster=next;
 }
 return EINVAL;
}
static int
kbf_copy(const struct kbf_fat *f,const struct kbf_file *file,void *output,uint32_t capacity)
{
 if(!output||capacity<file->bytes)return ERANGE;
 uintptr_t begin=(uintptr_t)output,source=(uintptr_t)f->raw;
 if(begin>UINTPTR_MAX-file->bytes||(begin<source+f->bytes&&source<begin+file->bytes))return EINVAL;
 uint8_t *to=(uint8_t *)output;uint32_t cluster=file->first,remaining=file->bytes;
 while(remaining){
  uint32_t n=remaining<f->cluster_bytes?remaining:f->cluster_bytes;
  memcpy(to,f->raw+kbf_cluster_offset(f,cluster),n);to+=n;remaining-=n;
  if(remaining){uint32_t next;int error=kbf_next(f,cluster,&next);if(error)return error;cluster=next;}
 }
 return 0;
}

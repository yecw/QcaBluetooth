/* Fixed slot-b Bluetooth firmware, read-only. This code never changes the
 * keymaster inspector, enables the radio or publishes a fictional controller. */
#include <kern/kalloc.h>
#include <libkern/crypto/sha2.h>
#include "kebab_bt_fat_impl.h"
#define KBF_IMAGE_BYTES 0x100000u
static const char kbf_names[4][12]={"HTBTFW20TLV","HTNV20  BIN","HTBTXM  TLV","HTNV20XMBIN"};
static const char *const kbf_display[4]={"htbtfw20.tlv","htnv20.bin","htbtxm.tlv","htnv20xm.bin"};
static int
kbf_load_image(void *output)
{
 if(!output)return EINVAL;
 if(panic_active()||ml_at_interrupt_context()||get_preemption_level()||!ml_get_interrupts_enabled())return EBUSY;
 lck_mtx_lock(&kebab_ufs_lock);
 uint8_t saved_lun=su.lun;
 uint64_t saved_capacity=su.device_blocks,saved_first=su.first_block,saved_blocks=su.nblocks;
 int error=ENXIO;uint8_t *b=(uint8_t *)(su.dma+DMA_BOUNCE);
 uint32_t hsize,hcrc,tcrc,nent,esz,table_blocks;uint64_t current,backup,table,first,last,chosen=0;
 unsigned matches=0;
 if(!su.ready||su.failed||saved_lun!=0)goto restore;
 su.lun=4;error=ufs_read_capacity();if(error)goto restore;
 error=ufs_read_blocks(1,1);if(error)goto restore;
 hsize=kbf_u32(b+12);hcrc=kbf_u32(b+16);current=kbf_u64(b+24);backup=kbf_u64(b+32);
 first=kbf_u64(b+40);last=kbf_u64(b+48);table=kbf_u64(b+72);nent=kbf_u32(b+80);esz=kbf_u32(b+84);tcrc=kbf_u32(b+88);
 if(memcmp(b,"EFI PART",8)||kbf_u32(b+8)!=0x10000||kbf_u32(b+20)||hsize<92||hsize>UFS_BLOCK||
     current!=1||backup!=su.device_blocks-1||first<2||last<first||last>=backup||table<2||
     esz!=128||!nent||nent>BOUNCE_SIZE/128){error=EINVAL;goto restore;}
 table_blocks=(nent*128+UFS_BLOCK-1)/UFS_BLOCK;
 if(table>first||table_blocks>first-table){error=EINVAL;goto restore;}
 bzero(b+16,4);if(ufs_inspect_crc32(b,hsize)!=hcrc){error=EINVAL;goto restore;}
 error=ufs_read_blocks(table,table_blocks);if(error)goto restore;
 if(ufs_inspect_crc32(b,nent*128)!=tcrc){error=EINVAL;goto restore;}
 for(uint32_t i=0;i<nent;++i){
  const uint8_t *e=b+i*128;static const char name[]="bluetooth_b";bool match=true;unsigned nonzero=0;
  for(unsigned j=0;j<36;++j)if(kbf_u16(e+56+2*j)!=(j<sizeof(name)-1?(uint8_t)name[j]:0))match=false;
  if(!match)continue;
  for(unsigned j=0;j<16;++j)nonzero|=e[j];
  uint64_t begin=kbf_u64(e+32),end=kbf_u64(e+40);
  if(!nonzero||begin<first||end<begin||end>last||end-begin+1!=KBF_IMAGE_BYTES/UFS_BLOCK||end>UINT32_MAX){error=EINVAL;goto restore;}
  chosen=begin;++matches;
 }
 if(matches!=1){error=matches?EINVAL:ENOENT;goto restore;}
 error=ufs_read_blocks(chosen,KBF_IMAGE_BYTES/UFS_BLOCK);
 if(!error)memcpy(output,b,KBF_IMAGE_BYTES);
restore:
 su.lun=saved_lun;su.device_blocks=saved_capacity;su.first_block=saved_first;su.nblocks=saved_blocks;
 lck_mtx_unlock(&kebab_ufs_lock);return error;
}

/* Consumer selects a family only after reading the controller version.
 * Enumeration alone is NOT selection, signature validation or RF readiness. */
int
kebab_bluetooth_firmware_read(uint32_t family,void *output,uint32_t capacity,uint32_t *actual)
{
 if(!actual||!output||family>=4)return EINVAL;
 *actual=0;
 if(panic_active()||ml_at_interrupt_context()||get_preemption_level()||!ml_get_interrupts_enabled())return EBUSY;
 uint8_t *image=(uint8_t *)kalloc_data(KBF_IMAGE_BYTES,Z_WAITOK);if(!image)return ENOMEM;
 struct kbf_fat fat;struct kbf_file file;
 int error=kbf_load_image(image);
 if(!error)error=kbf_init(&fat,image,KBF_IMAGE_BYTES);
 if(!error)error=kbf_find(&fat,kbf_names[family],&file);
 if(!error)error=kbf_copy(&fat,&file,output,capacity);
 if(!error)*actual=file.bytes;
 kfree_data(image,KBF_IMAGE_BYTES);return error;
}

/* Bounded namespace evidence for unexpected vendor images; no file contents. */
static void
kbf_report_names(const struct kbf_fat *f,uint32_t first,bool fixed,const char *scope)
{
 uint32_t cluster=first;unsigned shown=0;
 for(uint32_t walked=0;walked<f->clusters&&shown<8;++walked){
  if(!fixed&&!kbf_cluster(f,cluster))return;
  uint32_t off=fixed?f->root:kbf_cluster_offset(f,cluster),size=fixed?f->root_bytes:f->cluster_bytes;
  for(uint32_t i=0;i<size&&shown<8;i+=32){
   const uint8_t *e=f->raw+off+i;
   if(!e[0])return;
   if(e[0]==0xe5||e[0]=='.')continue;
   if(e[11]==0x0f){
    static const uint8_t positions[13]={1,3,5,7,9,14,16,18,20,22,24,28,30};
    char part[14];for(unsigned j=0;j<13;++j){uint16_t ch=kbf_u16(e+positions[j]);part[j]=ch>=32&&ch<127?(char)ch:'.';}part[13]=0;
    printf("KEBAB BTFW: dir=%s LFN seq=%x checksum=%x chunk=%s\n",scope,e[0],e[13],part);continue;
   }
   if(e[11]&8)continue;
   char name[12];for(unsigned j=0;j<11;++j)name[j]=e[j]>=32&&e[j]<127?(char)e[j]:'.';name[11]=0;
   uint32_t n=kbf_u16(e+26);if(f->bits==32)n|=(uint32_t)kbf_u16(e+20)<<16;
   printf("KEBAB BTFW: dir=%s short-name=%s attr=%x first=%u bytes=%u\n",scope,name,e[11],n,kbf_u32(e+28));++shown;
   if((e[11]&0x10)&&!strcmp(scope,"root")&&kbf_cluster(f,n))kbf_report_names(f,n,false,name);
  }
  if(fixed)return;
  uint32_t next;if(kbf_next(f,cluster,&next)||kbf_eoc(f,next))return;cluster=next;
 }
}

void
kebab_bluetooth_firmware_report(void)
{
 if(panic_active()||ml_at_interrupt_context()||get_preemption_level()||!ml_get_interrupts_enabled())return;
 uint8_t *image=(uint8_t *)kalloc_data(KBF_IMAGE_BYTES,Z_WAITOK);if(!image){printf("KEBAB BTFW: allocation error=%d\n",ENOMEM);return;}
 struct kbf_fat fat;int error=kbf_load_image(image);unsigned valid=0;int file_error=0;
 if(!error){
  printf("KEBAB BTFW: LU4 bluetooth_b READONLY %u bytes; BPB bps=%u spc=%u reserved=%u fats=%u root=%u fat16=%u fat32=%u signature=%x\n",
      KBF_IMAGE_BYTES,kbf_u16(image+11),image[13],kbf_u16(image+14),image[16],kbf_u16(image+17),kbf_u16(image+22),kbf_u32(image+36),kbf_u16(image+510));
  printf("KEBAB BTFW: BPB total16=%u total32=%u media=%x type16hex=%llx\n",kbf_u16(image+19),kbf_u32(image+32),image[21],(unsigned long long)kbf_u64(image+54));
  uint64_t fat_at=(uint64_t)kbf_u16(image+11)*kbf_u16(image+14),fat_length=(uint64_t)kbf_u16(image+11)*kbf_u16(image+22);
  if(fat_at<KBF_IMAGE_BYTES&&fat_length>=16&&fat_length<=KBF_IMAGE_BYTES-fat_at){
   printf("KEBAB BTFW: FAT0 head=%llx/%llx crc=%x",(unsigned long long)kbf_u64(image+fat_at),(unsigned long long)kbf_u64(image+fat_at+8),ufs_inspect_crc32(image+fat_at,(uint32_t)fat_length));
   if(image[16]==2&&fat_length<=(KBF_IMAGE_BYTES-fat_at)/2)printf(" FAT1 crc=%x",ufs_inspect_crc32(image+fat_at+fat_length,(uint32_t)fat_length));
   printf("\n");
  }
  error=kbf_init(&fat,image,KBF_IMAGE_BYTES);
 }
 if(!error){
  printf("KEBAB BTFW: bounded FAT%u reader; logical-bytes=%llu resident-bytes=%u logical-clusters=%u readable-clusters=%u clusterbytes=%u\n",fat.bits,(unsigned long long)fat.logical_bytes,fat.bytes,fat.logical_clusters,fat.clusters,fat.cluster_bytes);
  kbf_report_names(&fat,fat.root,fat.bits!=32,"root");
  struct kbf_file image_dir;if(!kbf_directory(&fat,fat.root,fat.bits!=32,"IMAGE      ",true,&image_dir))kbf_report_names(&fat,image_dir.first,false,"image");
  for(unsigned i=0;i<4;++i){
   struct kbf_file file;int result=kbf_find(&fat,kbf_names[i],&file);
   if(!result){
    uint8_t *copy=(uint8_t *)kalloc_data(file.bytes,Z_WAITOK);if(!copy)result=ENOMEM;
    else{
     result=kbf_copy(&fat,&file,copy,file.bytes);
     if(!result){
      uint8_t hash[32],repeat[32];uint32_t actual=0;char hex[65];static const char digits[]="0123456789abcdef";SHA256_CTX ctx;
      SHA256_Init(&ctx);SHA256_Update(&ctx,copy,file.bytes);SHA256_Final(hash,&ctx);
      result=kebab_bluetooth_firmware_read(i,copy,file.bytes,&actual);
      if(!result&&actual!=file.bytes)result=EIO;
      if(!result){
       SHA256_Init(&ctx);SHA256_Update(&ctx,copy,actual);SHA256_Final(repeat,&ctx);
       if(memcmp(hash,repeat,32))result=EIO;
      }
      if(!result){
       for(unsigned j=0;j<32;++j){hex[j*2]=digits[hash[j]>>4];hex[j*2+1]=digits[hash[j]&15];}hex[64]=0;
       printf("KEBAB BTFW: image/%s bytes=%u sha256=%s API-repeat=PASS; not downloaded to controller\n",kbf_display[i],file.bytes,hex);
       valid|=1u<<i;
      }
     }
     kfree_data(copy,file.bytes);
    }
   }
   if(result){printf("KEBAB BTFW: image/%s error=%d\n",kbf_display[i],result);if(result!=ENOENT)file_error=result;}
  }
  if(file_error)error=file_error;
  else if((valid&3)!=3&&(valid&12)!=12)error=ENOENT;
 }
 printf("KEBAB BTFW: loader error=%d; no firmware/UFS write, no radio enable or scan claim\n",error);
 kfree_data(image,KBF_IMAGE_BYTES);
}

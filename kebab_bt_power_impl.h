/* Read-only fixed Bluetooth regulator discovery. No rail commands here.
 * cmd-db.c and kona-regulators.dtsi, LineageOS98a7970 define this layout.
 * The DB checksum field is unused by that firmware ABI; do not invent one.
 */
#ifndef KEBAB_BT_POWER_IMPL_H
#define KEBAB_BT_POWER_IMPL_H

#define KBP_DB_PA 0x80860000u
#define KBP_DB_SIZE 0x20000u
#define KBP_DB_HEADER 144u
#define KBP_RESOURCE_COUNT 3u

static const char kbp_names[KBP_RESOURCE_COUNT][8] = {
 "smpa5", "smpa6", "smpc8"
};
struct kbp_resource {
 uint32_t address;
 uint16_t slave_version, auxiliary_length;
 uint8_t auxiliary[16];
 uint32_t matches;
};
struct kbp_result {
 uint32_t version, standalone;
 struct kbp_resource resources[KBP_RESOURCE_COUNT];
};
struct kbp_conflict {
 uint32_t resource, slave_table, entry, offset, first_address, second_address;
};
struct kbp_io {
 int (*read32)(void *, uint32_t, uint32_t *);
 void *context;
};

/* Only aligned reads wholly inside the supplied reserved region. The native
 * callback independently enforces the physical mapping and the same bound. */
static int
kbp_word(const struct kbp_io *io, size_t length, uint32_t offset, uint32_t *value)
{
 if (!io || !io->read32 || !value || (offset & 3u) ||
     length < 4u || offset > length - 4u) return EINVAL;
 return io->read32(io->context, offset, value);
}

static int
kbp_discover(const struct kbp_io *io, size_t length, struct kbp_result *out,
    struct kbp_conflict *conflict)
{
 if (conflict) memset(conflict, 0, sizeof(*conflict));
 if (!out) return EINVAL;
 memset(out, 0, sizeof(*out));
 if (!io || !io->read32 || length < KBP_DB_HEADER || length > KBP_DB_SIZE ||
     (length & 3u)) return EINVAL;
 struct kbp_result found;
 memset(&found, 0, sizeof(found));
 uint32_t magic, reserved, mask = 0;
 int error = kbp_word(io, length, 0, &found.version);
 if (error) return error;
 error = kbp_word(io, length, 4, &magic);
 if (error) return error;
 if (found.version != 1u || magic != 0x0c0330dbu) return EINVAL;
 error = kbp_word(io, length, 140, &reserved);
 if (error) return error;
 found.standalone = reserved & 1u;
 for (unsigned slave = 0; slave < 8u; ++slave) {
  uint32_t w0, w1, w2, header = 8u + slave * 16u;
  error = kbp_word(io, length, header, &w0);
  if (error) return error;
  error = kbp_word(io, length, header + 4u, &w1);
  if (error) return error;
  error = kbp_word(io, length, header + 8u, &w2);
  if (error) return error;
  uint32_t id = w0 & 0xffffu, entries = w1 >> 16;
  uint32_t headers = KBP_DB_HEADER + (w0 >> 16);
  uint32_t auxiliary = KBP_DB_HEADER + (w1 & 0xffffu);
  if (!entries) continue;
  if (!id || id > 7u || entries > 1024u || (headers & 3u) ||
      headers > length || entries > (length - headers) / 24u ||
      auxiliary > length) return EINVAL;
  /* Firmware can have multiple tables of the same slave class. Search all
  * of them. Firmware may repeat an identical accelerator mapping (actual
  * smpa5 on this board does). The upstream query returns the first; here
  * merge only exact address/version/aux equivalence and report the count.
  * Conflicting selected identifiers remain a hard error. */
  for (unsigned entry = 0; entry < entries; ++entry) {
   uint32_t offset = headers + entry * 24u, name[2];
   error = kbp_word(io, length, offset, &name[0]);
   if (error) return error;
   error = kbp_word(io, length, offset + 4u, &name[1]);
   if (error) return error;
   for (unsigned index = 0; index < KBP_RESOURCE_COUNT; ++index) {
    if (memcmp(name, kbp_names[index], 8)) continue;
    uint32_t address, tail;
    error = kbp_word(io, length, offset + 16u, &address);
    if (error) return error;
    error = kbp_word(io, length, offset + 20u, &tail);
    if (error) return error;
    uint32_t bytes = tail & 0xffffu, relative = tail >> 16;
    if (id != 4u || (address & 0xffff0000u) != 0x00040000u ||
        (address & 0xffu) || relative > length - auxiliary ||
        bytes > length - auxiliary - relative) return EINVAL;
    struct kbp_resource resource;
    memset(&resource, 0, sizeof(resource));
    if (bytes > sizeof(resource.auxiliary)) return E2BIG;
    resource.address = address;
    resource.slave_version = (uint16_t)w2;
    resource.auxiliary_length = (uint16_t)bytes;
    resource.matches = 1;
    for (unsigned byte = 0; byte < bytes; ++byte) {
     uint32_t at = auxiliary + relative + byte, value;
     error = kbp_word(io, length, at & ~3u, &value);
     if (error) return error;
     resource.auxiliary[byte] = (uint8_t)(value >> ((at & 3u) * 8u));
    }
    if (mask & (1u << index)) {
     const struct kbp_resource *previous = &found.resources[index];
     if (previous->address != address ||
         previous->slave_version != resource.slave_version ||
         previous->auxiliary_length != bytes ||
         memcmp(previous->auxiliary, resource.auxiliary, sizeof(resource.auxiliary))) {
      if (conflict) *conflict = (struct kbp_conflict) {
       index, slave, entry, offset, previous->address, address
      };
      return EEXIST;
     }
     ++found.resources[index].matches;
     continue;
    }
    /* No alias may map two rail names to the same accelerator register. */
    for (unsigned previous = 0; previous < KBP_RESOURCE_COUNT; ++previous)
     if ((mask & (1u << previous)) &&
         found.resources[previous].address == address) return EINVAL;
    found.resources[index] = resource;
    mask |= 1u << index;
   }
  }
 }
 if (mask != (1u << KBP_RESOURCE_COUNT) - 1u) return ENOENT;
 *out = found;
 return 0;
}
#endif

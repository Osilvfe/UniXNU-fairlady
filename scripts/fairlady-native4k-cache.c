typedef unsigned char uint8_t;
typedef unsigned int uint32_t;
typedef unsigned long long uint64_t;
typedef long long int64_t;
typedef unsigned long size_t;
typedef unsigned long uintptr_t;

#define N4K_PAGE_SIZE 4096ULL
#define N4K_SIGNING_BLOCK_SIZE 16384ULL
#define N4K_CHUNK_SIZE (1024ULL * 1024ULL)
#define N4K_UNCACHED_SIZE (32ULL * 1024ULL * 1024ULL)
#define N4K_ENTRY_COUNT 64U
#define N4K_HASH_MAX_SIZE 48U

#define N4K_STATE_FREE 0U
#define N4K_STATE_BUILDING 1U
#define N4K_STATE_READY 2U

#define N4K_EIO 5
#define N4K_ENOMEM 12
#define N4K_ENOSPC 28
#define N4K_ENOTSUP 45
#define N4K_EOVERFLOW 84
#define N4K_EBADEXEC 85

#define N4K_UIO_READ 0
#define N4K_UIO_SYSSPACE 2
#define N4K_IO_NOCACHE 0x800
#define N4K_VM_PROT_READ 1
#define N4K_CS_VALIDATE_TAINTED 1U
#define N4K_CS_VALIDATE_NX 2U

#define N4K_CSB_NEXT 0x00U
#define N4K_CSB_VNODE 0x08U
#define N4K_CSB_BASE_OFFSET 0x28U
#define N4K_CSB_START_OFFSET 0x30U
#define N4K_CSB_END_OFFSET 0x38U
#define N4K_CSB_MEM_KADDR 0x50U
#define N4K_CSB_CDHASH 0x58U
#define N4K_CSB_HASHTYPE 0x70U
#define N4K_CSB_HASH_PAGESHIFT 0x78U
#define N4K_CSB_CD 0x80U

typedef void (*n4k_hash_init_t)(void *context);
typedef void (*n4k_hash_update_t)(void *context, const void *data, size_t size);
typedef void (*n4k_hash_final_t)(void *digest, void *context);

struct n4k_hash {
	uint8_t type;
	uint8_t padding[7];
	uint64_t size;
	uint64_t digest_size;
	n4k_hash_init_t init;
	n4k_hash_update_t update;
	n4k_hash_final_t final;
};

struct n4k_entry {
	uint32_t state;
	uint32_t hash_size;
	void *vnode;
	int64_t base_offset;
	uint64_t code_limit;
	uint64_t allocation_size;
	const uint8_t *hashes;
	uint64_t hash_count;
	uint8_t cdhash[20];
	uint8_t padding[12];
};

struct n4k_stats {
	uint64_t full_blocks;
	uint64_t page_checks;
	uint64_t ready_blobs;
	uint64_t failures;
};

typedef int (*n4k_validate_csblob_t)(const uint8_t *, size_t, const uint8_t **,
	const void **, const void **);
typedef int (*n4k_kmem_alloc_t)(void *, uint64_t *, uint64_t);
typedef void (*n4k_kmem_free_t)(void *, uint64_t, uint64_t);
typedef int (*n4k_vm_map_protect_t)(void *, uint64_t, uint64_t, int, int);
typedef void *(*n4k_context_current_t)(void);
typedef void *(*n4k_context_ucred_t)(void *);
typedef void *(*n4k_current_proc_t)(void);
typedef int (*n4k_vn_rdwr_t)(int, void *, void *, int, int64_t, int, int,
	void *, int *, void *);
typedef int (*n4k_printf_t)(const char *, ...);

typedef int (*n4k_ubc_add_t)(void *, uint32_t, int, int, int64_t, uint64_t *,
	uint64_t, void *, int, void **);
typedef int (*n4k_validate_hash_t)(void *, void *, uint64_t, const void *,
	uint64_t *, uint32_t *);

extern int n4k_original_ubc_add(void *, uint32_t, int, int, int64_t, uint64_t *,
	uint64_t, void *, int, void **);
extern int n4k_original_validate_hash(void *, void *, uint64_t, const void *,
	uint64_t *, uint32_t *);

static inline uint32_t
n4k_bswap32(uint32_t value)
{
	return __builtin_bswap32(value);
}

static inline uint64_t
n4k_bswap64(uint64_t value)
{
	return __builtin_bswap64(value);
}

static inline uint64_t
n4k_load64(const void *base, uint32_t offset)
{
	return *(const uint64_t *)((const uint8_t *)base + offset);
}

static inline uint32_t
n4k_load32(const void *base, uint32_t offset)
{
	return *(const uint32_t *)((const uint8_t *)base + offset);
}

static inline struct n4k_entry *
n4k_entries(void)
{
	return (struct n4k_entry *)(uintptr_t)N4K_TABLE_ADDRESS;
}

static inline struct n4k_stats *
n4k_stats(void)
{
	return (struct n4k_stats *)(uintptr_t)N4K_STATS_ADDRESS;
}

static inline void *
n4k_kernel_map(void)
{
	return *(void **)(uintptr_t)N4K_ADDR_KERNEL_MAP;
}

static int
n4k_equal(const uint8_t *left, const uint8_t *right, size_t size)
{
	uint8_t difference = 0;

	for (size_t index = 0; index < size; index++) {
		difference |= left[index] ^ right[index];
	}
	return difference == 0;
}

static void
n4k_copy(uint8_t *destination, const uint8_t *source, size_t size)
{
	for (size_t index = 0; index < size; index++) {
		destination[index] = source[index];
	}
}

static void
n4k_digest(const struct n4k_hash *hash, const void *data, size_t size,
	uint8_t digest[N4K_HASH_MAX_SIZE])
{
	uint64_t context[64];

	hash->init(context);
	hash->update(context, data, size);
	hash->final(digest, context);
}

static const struct n4k_hash *
n4k_hash_for_type(uint8_t type)
{
	switch (type) {
	case 1:
		return (const struct n4k_hash *)(uintptr_t)N4K_ADDR_CS_HASH_SHA1;
	case 2:
		return (const struct n4k_hash *)(uintptr_t)N4K_ADDR_CS_HASH_SHA256;
	case 3:
		return (const struct n4k_hash *)(uintptr_t)N4K_ADDR_CS_HASH_SHA256_TRUNCATE;
	case 4:
		return (const struct n4k_hash *)(uintptr_t)N4K_ADDR_CS_HASH_SHA384;
	default:
		return (const struct n4k_hash *)0;
	}
}

static int
n4k_entry_matches(const volatile struct n4k_entry *entry, void *vnode,
	int64_t base_offset, const uint8_t cdhash[20])
{
	return entry->vnode == vnode && entry->base_offset == base_offset &&
		n4k_equal((const uint8_t *)entry->cdhash, cdhash, 20);
}

static struct n4k_entry *
n4k_find_entry(void *vnode, int64_t base_offset, const uint8_t cdhash[20])
{
	struct n4k_entry *entries = n4k_entries();

	for (uint32_t index = 0; index < N4K_ENTRY_COUNT; index++) {
		if (__atomic_load_n(&entries[index].state, __ATOMIC_ACQUIRE) == N4K_STATE_READY &&
		    n4k_entry_matches(&entries[index], vnode, base_offset, cdhash)) {
			return &entries[index];
		}
	}
	return (struct n4k_entry *)0;
}

static struct n4k_entry *
n4k_reserve_entry(void)
{
	struct n4k_entry *entries = n4k_entries();

	for (uint32_t index = 0; index < N4K_ENTRY_COUNT; index++) {
		uint32_t expected = N4K_STATE_FREE;
		if (__atomic_compare_exchange_n(&entries[index].state, &expected,
		    N4K_STATE_BUILDING, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
			return &entries[index];
		}
	}
	return (struct n4k_entry *)0;
}

static void
n4k_release_entry(struct n4k_entry *entry)
{
	entry->hashes = (const uint8_t *)0;
	entry->allocation_size = 0;
	entry->hash_count = 0;
	__atomic_store_n(&entry->state, N4K_STATE_FREE, __ATOMIC_RELEASE);
}

static int
n4k_prepare(void *vnode, int64_t base_offset, uint64_t *signature_address,
	uint64_t signature_size, struct n4k_entry **prepared_entry, int *owned_entry)
{
	const uint8_t *code_directory = (const uint8_t *)0;
	const void *entitlements = (const void *)0;
	const void *der_entitlements = (const void *)0;
	const struct n4k_hash *hash;
	struct n4k_entry *entry;
	uint8_t cdhash_digest[N4K_HASH_MAX_SIZE];
	uint8_t cdhash[20];
	uint64_t code_limit;
	uint64_t code_limit_64;
	uint64_t code_slots;
	uint64_t hash_count;
	uint64_t allocation_size;
	uint64_t storage = 0;
	uint64_t buffer_address = 0;
	uint32_t version;
	uint32_t code_directory_size;
	uint32_t hash_offset;
	uint32_t scatter_offset;
	uint32_t hash_size;
	int error;

	*prepared_entry = (struct n4k_entry *)0;
	*owned_entry = 0;
	if (signature_address == (uint64_t *)0 || *signature_address == 0 || signature_size == 0) {
		return 0;
	}

	error = ((n4k_validate_csblob_t)(uintptr_t)N4K_ADDR_VALIDATE_CSBLOB)(
		(const uint8_t *)(uintptr_t)*signature_address, (size_t)signature_size,
		&code_directory, &entitlements, &der_entitlements);
	if (error != 0 || code_directory == (const uint8_t *)0) {
		return 0;
	}
	if (code_directory[39] != 14) {
		return 0;
	}

	hash = n4k_hash_for_type(code_directory[37]);
	hash_size = code_directory[36];
	version = n4k_bswap32(*(const uint32_t *)(code_directory + 8));
	code_directory_size = n4k_bswap32(*(const uint32_t *)(code_directory + 4));
	hash_offset = n4k_bswap32(*(const uint32_t *)(code_directory + 16));
	code_slots = n4k_bswap32(*(const uint32_t *)(code_directory + 28));
	code_limit = n4k_bswap32(*(const uint32_t *)(code_directory + 32));
	scatter_offset = version >= 0x20100U ?
		n4k_bswap32(*(const uint32_t *)(code_directory + 44)) : 0;
	code_limit_64 = version >= 0x20300U ?
		n4k_bswap64(*(const uint64_t *)(code_directory + 56)) : 0;

	if (hash == (const struct n4k_hash *)0 || hash_size == 0 ||
	    hash_size != hash->size || hash->digest_size > N4K_HASH_MAX_SIZE ||
	    code_directory_size < 64 || hash_offset > code_directory_size ||
	    code_slots > (code_directory_size - hash_offset) / hash_size ||
	    code_limit == 0 || scatter_offset != 0 || base_offset < 0 ||
	    ((uint64_t)base_offset & (N4K_PAGE_SIZE - 1)) != 0 ||
	    (code_limit_64 != 0 && code_limit_64 != code_limit) ||
	    code_slots != (code_limit + N4K_SIGNING_BLOCK_SIZE - 1) /
	        N4K_SIGNING_BLOCK_SIZE) {
		return N4K_ENOTSUP;
	}

	n4k_digest(hash, code_directory, code_directory_size, cdhash_digest);
	n4k_copy(cdhash, cdhash_digest, sizeof(cdhash));
	entry = n4k_find_entry(vnode, base_offset, cdhash);
	if (entry != (struct n4k_entry *)0) {
		*prepared_entry = entry;
		return 1;
	}
	entry = n4k_reserve_entry();
	if (entry == (struct n4k_entry *)0) {
		return N4K_ENOSPC;
	}

	hash_count = (code_limit + N4K_PAGE_SIZE - 1) / N4K_PAGE_SIZE;
	if (hash_count > (~0ULL - (N4K_PAGE_SIZE - 1)) / hash_size) {
		error = N4K_EOVERFLOW;
		goto failed;
	}
	allocation_size = hash_count * hash_size;
	allocation_size = (allocation_size + N4K_PAGE_SIZE - 1) &
		~(N4K_PAGE_SIZE - 1);
	if (allocation_size == 0) {
		error = N4K_EOVERFLOW;
		goto failed;
	}

	error = ((n4k_kmem_alloc_t)(uintptr_t)N4K_ADDR_KMEM_ALLOC)(
		n4k_kernel_map(), &storage, allocation_size);
	if (error != 0 || storage == 0) {
		error = N4K_ENOMEM;
		goto failed;
	}
	error = ((n4k_kmem_alloc_t)(uintptr_t)N4K_ADDR_KMEM_ALLOC)(
		n4k_kernel_map(), &buffer_address, N4K_CHUNK_SIZE);
	if (error != 0 || buffer_address == 0) {
		error = N4K_ENOMEM;
		goto failed;
	}

	for (uint64_t chunk = 0; chunk < code_limit; chunk += N4K_CHUNK_SIZE) {
		uint64_t chunk_size = code_limit - chunk;
		int residual = 0;
		int io_flags = code_limit > N4K_UNCACHED_SIZE ? N4K_IO_NOCACHE : 0;
		int64_t position;
		void *context;
		void *credential;

		if (chunk_size > N4K_CHUNK_SIZE) {
			chunk_size = N4K_CHUNK_SIZE;
		}
		if ((uint64_t)base_offset > 0x7fffffffffffffffULL - chunk) {
			error = N4K_EOVERFLOW;
			goto failed;
		}
		position = base_offset + (int64_t)chunk;
		context = ((n4k_context_current_t)(uintptr_t)N4K_ADDR_VFS_CONTEXT_CURRENT)();
		credential = ((n4k_context_ucred_t)(uintptr_t)N4K_ADDR_VFS_CONTEXT_UCRED)(context);
		error = ((n4k_vn_rdwr_t)(uintptr_t)N4K_ADDR_VN_RDWR)(N4K_UIO_READ,
			vnode, (void *)(uintptr_t)buffer_address, (int)chunk_size, position,
			N4K_UIO_SYSSPACE, io_flags, credential, &residual,
			((n4k_current_proc_t)(uintptr_t)N4K_ADDR_CURRENT_PROC)());
		if (error != 0 || residual != 0) {
			error = error != 0 ? error : N4K_EIO;
			goto failed;
		}

		for (uint64_t block = 0; block < chunk_size;
		    block += N4K_SIGNING_BLOCK_SIZE) {
			uint8_t digest[N4K_HASH_MAX_SIZE];
			const uint8_t *data = (const uint8_t *)(uintptr_t)buffer_address + block;
			const uint8_t *expected;
			uint64_t block_size = chunk_size - block;
			uint64_t file_offset = chunk + block;

			if (block_size > N4K_SIGNING_BLOCK_SIZE) {
				block_size = N4K_SIGNING_BLOCK_SIZE;
			}
			expected = code_directory + hash_offset +
				(file_offset / N4K_SIGNING_BLOCK_SIZE) * hash_size;
			n4k_digest(hash, data, (size_t)block_size, digest);
			if (!n4k_equal(expected, digest, hash_size)) {
				error = N4K_EBADEXEC;
				goto failed;
			}
			__atomic_add_fetch(&n4k_stats()->full_blocks, 1, __ATOMIC_RELAXED);

			for (uint64_t subpage = 0; subpage < block_size;
			    subpage += N4K_PAGE_SIZE) {
				uint64_t native_size = block_size - subpage;
				uint64_t native_index = (file_offset + subpage) / N4K_PAGE_SIZE;

				if (native_size > N4K_PAGE_SIZE) {
					native_size = N4K_PAGE_SIZE;
				}
				n4k_digest(hash, data + subpage, (size_t)native_size, digest);
				n4k_copy((uint8_t *)(uintptr_t)storage + native_index * hash_size,
					digest, hash_size);
			}
		}
	}

	error = ((n4k_vm_map_protect_t)(uintptr_t)N4K_ADDR_VM_MAP_PROTECT)(
		n4k_kernel_map(), storage, storage + allocation_size,
		N4K_VM_PROT_READ, 1);
	if (error != 0) {
		error = N4K_EIO;
		goto failed;
	}

	entry->hash_size = hash_size;
	entry->vnode = vnode;
	entry->base_offset = base_offset;
	entry->code_limit = code_limit;
	entry->allocation_size = allocation_size;
	entry->hashes = (const uint8_t *)(uintptr_t)storage;
	entry->hash_count = hash_count;
	n4k_copy(entry->cdhash, cdhash, sizeof(entry->cdhash));
	__atomic_store_n(&entry->state, N4K_STATE_READY, __ATOMIC_RELEASE);
	__atomic_add_fetch(&n4k_stats()->ready_blobs, 1, __ATOMIC_RELAXED);
	((n4k_kmem_free_t)(uintptr_t)N4K_ADDR_KMEM_FREE)(
		n4k_kernel_map(), buffer_address, N4K_CHUNK_SIZE);
	*prepared_entry = entry;
	*owned_entry = 1;
	return 1;

failed:
	if (buffer_address != 0) {
		((n4k_kmem_free_t)(uintptr_t)N4K_ADDR_KMEM_FREE)(
			n4k_kernel_map(), buffer_address, N4K_CHUNK_SIZE);
	}
	if (storage != 0) {
		((n4k_kmem_free_t)(uintptr_t)N4K_ADDR_KMEM_FREE)(
			n4k_kernel_map(), storage, allocation_size);
	}
	n4k_release_entry(entry);
	__atomic_add_fetch(&n4k_stats()->failures, 1, __ATOMIC_RELAXED);
	return error;
}

__attribute__((used))
int
native_ubc_cs_blob_add(void *vnode, uint32_t platform, int cpu_type,
	int cpu_subtype, int64_t base_offset, uint64_t *signature_address,
	uint64_t signature_size, void *image_params, int flags, void **returned_blob)
{
	struct n4k_entry *entry;
	int owned_entry;
	int prepared = n4k_prepare(vnode, base_offset, signature_address,
		signature_size, &entry, &owned_entry);
	int error;

	if (prepared > 1) {
		((n4k_printf_t)(uintptr_t)N4K_ADDR_PRINTF)(
			"[R39] native4k prepare failed errno=%d\n", prepared);
		return prepared;
	}
	error = n4k_original_ubc_add(vnode, platform, cpu_type, cpu_subtype,
		base_offset, signature_address, signature_size, image_params, flags,
		returned_blob);
	if (prepared == 1 && owned_entry != 0) {
		if (error != 0) {
			uint64_t storage = (uint64_t)(uintptr_t)entry->hashes;
			uint64_t allocation_size = entry->allocation_size;
			n4k_release_entry(entry);
			((n4k_kmem_free_t)(uintptr_t)N4K_ADDR_KMEM_FREE)(
				n4k_kernel_map(), storage, allocation_size);
		} else {
			((n4k_printf_t)(uintptr_t)N4K_ADDR_PRINTF)(
				"[R39] native4k ready blocks=%llu pages=%llu\n",
				(entry->code_limit + N4K_SIGNING_BLOCK_SIZE - 1) /
				N4K_SIGNING_BLOCK_SIZE, entry->hash_count);
		}
	}
	return error;
}

__attribute__((used))
int
native_validate_hash(void *blobs, void *pager, uint64_t page_offset,
	const void *data, uint64_t *bytes_processed, uint32_t *tainted)
{
	void *blob = blobs;

	while (blob != (void *)0) {
		int64_t base_offset = (int64_t)n4k_load64(blob, N4K_CSB_BASE_OFFSET);
		int64_t offset = (int64_t)page_offset - base_offset;
		int64_t start_offset = (int64_t)n4k_load64(blob, N4K_CSB_START_OFFSET);
		int64_t end_offset = (int64_t)n4k_load64(blob, N4K_CSB_END_OFFSET);

		if (offset >= start_offset && offset < end_offset &&
		    n4k_load64(blob, N4K_CSB_MEM_KADDR) != 0 &&
		    n4k_load64(blob, N4K_CSB_CD) != 0 &&
		    n4k_load32(blob, N4K_CSB_HASH_PAGESHIFT) == 14) {
			const struct n4k_hash *hash =
				(const struct n4k_hash *)(uintptr_t)n4k_load64(blob, N4K_CSB_HASHTYPE);
			void *vnode = (void *)(uintptr_t)n4k_load64(blob, N4K_CSB_VNODE);
			const uint8_t *cdhash = (const uint8_t *)blob + N4K_CSB_CDHASH;
			struct n4k_entry *entry = n4k_find_entry(vnode, base_offset, cdhash);
			uint64_t native_index = (uint64_t)offset / N4K_PAGE_SIZE;
			uint64_t native_size = N4K_PAGE_SIZE;
			uint8_t actual[N4K_HASH_MAX_SIZE];

			*bytes_processed = N4K_PAGE_SIZE;
			*tainted = 0;
			if (entry == (struct n4k_entry *)0 || hash == (const struct n4k_hash *)0 ||
			    ((uint64_t)offset & (N4K_PAGE_SIZE - 1)) != 0 || offset < 0 ||
			    (uint64_t)offset >= entry->code_limit ||
			    native_index >= entry->hash_count || hash->size != entry->hash_size ||
			    hash->digest_size > N4K_HASH_MAX_SIZE) {
				*tainted = N4K_CS_VALIDATE_TAINTED;
				return 0;
			}
			if ((uint64_t)offset + native_size > entry->code_limit) {
				native_size = entry->code_limit - (uint64_t)offset;
				*tainted |= N4K_CS_VALIDATE_NX;
			}
			n4k_digest(hash, data, (size_t)native_size, actual);
			if (!n4k_equal(entry->hashes + native_index * entry->hash_size,
			    actual, entry->hash_size)) {
				*tainted |= N4K_CS_VALIDATE_TAINTED;
			}
			__atomic_add_fetch(&n4k_stats()->page_checks, 1, __ATOMIC_RELAXED);
			return 1;
		}
		blob = (void *)(uintptr_t)n4k_load64(blob, N4K_CSB_NEXT);
	}
	return n4k_original_validate_hash(blobs, pager, page_offset, data,
		bytes_processed, tainted);
}

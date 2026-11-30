#ifndef __ARIKKEI_DICT_H__
#define __ARIKKEI_DICT_H__

/*
 * Arikkei
 *
 * Basic datatypes and code snippets
 *
 * Author:
 *   Lauris Kaplinski <lauris@kaplinski.com>
 *
 * This code is in public domain
 *
 */

 #include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct _ArikkeiDict ArikkeiDict;
typedef struct _ArikkeiDictEntry ArikkeiDictEntry;

struct _ArikkeiDictEntry {
	// 0 - empty entry
	// 1 - end of chain
	uint32_t next;
	uint32_t hash;
};

struct _ArikkeiDict {
	uint64_t seed;
	uint16_t key_offset;
	uint16_t key_size;
	uint16_t val_offset;
	uint16_t val_size;
	/**
	 * @brief Calculate the hash of the key
	 * 
	 * Notice that key_ptr is a pointer to the bytes of the key value, not necessarily to the
	 * key itselt. E.g. if the key is 'static char *string', then the actual value copied is
	 * the pointer and key_str is respecitvely pointer to a pointer (char **)
	 * 
	 * @param key The key to hash
	 * @param seed The seed for the hash function
	 * @return The hash of the key
	 */
	uint64_t (*hash) (const void *key_ptr, uint64_t seed);
	/**
	 * @brief Compare two keys for equality
	 * 
	 * @param lhs The left hand side key
	 * @param rhs The right hand side key
	 * @return 1 if keys are equal, 0 otherwise
	 */
	unsigned int (*equal) (const void *lhs, const void *rhs);
	/**
	 * @brief Copy key to the hash table
	 * 
	 * This function is called when the key is inserted into the hash table. It should copy the key
	 * to the hash table. The key is passed as a pointer to the storable data, not necessarily to the
	 * key value itself.
	 * If NULL, memcpy with key_size is used.
	 * 
	 * @param dst The destination location (inside table)
	 * @param src The pointer to the source key
	 */
	void (*copy_key) (void *dst, const void *src);
	/**
	 * @brief Free the key used in the hash table
	 * 
	 * It is called whenever the has table slot is cleared.
	 * If NULL, nothing is done.
	 * 
	 * @param key The key to free
	 */
	void (*free_key) (void *key);
	/**
	 * @brief Copy value to the hash table
	 * 
	 * This function is called when the value is inserted into the hash table. It should copy the value
	 * to the hash table. The value is passed as a pointer to the storable data, not necessarily to the
	 * value itself.
	 * If NULL, memcpy with val_size is used.
	 * 
	 * @param dst The destination location (inside table)
	 * @param src The pointer to the source value
	 */
	void (*copy_value) (void *dst, const void *src);
	/**
	 * @brief Free the value used in the hash table
	 * 
	 * It is called whenever the has table slot is cleared.
	 * If NULL, nothing is done.
	 * 
	 * @param value The value to free
	 */
	void (*free_value) (void *value);

	/* These should be left zeros for static initializer */
	unsigned int root_size;
	unsigned int size;
	unsigned int free;
	unsigned int entry_size;
	ArikkeiDictEntry *entries;
};

/**
 * @brief Set up ArikkeiDict with already initialized data
 * 
 * @param dict An partially-initialized ArikkeiDict
 * @param hashsize The initial hash size
 */
void arikkei_dict_setup(ArikkeiDict *dict, unsigned int hashsize);
void arikkei_dict_setup_full (ArikkeiDict *dict, unsigned int hashsize,
			      uint64_t (*hash) (const void *key_ptr, uint64_t seed),
			      unsigned int (*equal) (const void *lhs, const void *rhs));
void arikkei_dict_setup_sizes (ArikkeiDict *dict, unsigned int hashsize,
			       unsigned int key_size, unsigned int val_size,
			       uint64_t (*hash) (const void *key_ptr, uint64_t seed),
			       unsigned int (*equal) (const void *lhs, const void *rhs));
void arikkei_dict_release (ArikkeiDict *dict);

/**
 * @brief Insert a value into hash table
 * 
 * Keep in mind that it is the the dereferenced key that is copied into the hash table. Thus, if the
 * hash table should associate const char * with a value, the key should be a pointer to a const char *
 * (i.e. const char **).
 * A similar consideration applies to the value. It is the dereferenced value that is copied into the hash table.
 * The copy_key and copy_value functions are called (if present), otherwise memcpy is used to transfer key_size
 * and value_size bytes.
 * 
 * @param dict The hash table
 * @param key a pointer to the key
 * @param val a pointer to the value
 */
void arikkei_dict_insert(ArikkeiDict *dict, const void *key, const void *val);
/**
 * @brief Remove a key/value pair from the hash table
 * 
 * @param dict The hash table
 * @param key a pointer to the key
 * @return 1 if pair was removed, 0 if there was no such key
 */
unsigned int arikkei_dict_remove(ArikkeiDict *dict, const void *key);

void arikkei_dict_clear(ArikkeiDict *dict);
unsigned int arikkei_dict_exists(ArikkeiDict *dict, const void *key);
const void *arikkei_dict_lookup(ArikkeiDict *dict, const void *key);
/*
 * Lookup using foreign key with hash and equal provided by caller (lhs is foreign)
 * This is, e.g. needed to look up null-terminated string hasb by buffer/len pair or
 * if key is based on several fields of value
 */
const void *arikkei_dict_lookup_foreign (ArikkeiDict *dict, const void *foreign_key, uint64_t hash, unsigned int (*equal) (const void *foreign_key, const void *dict_key));
/* Stop if forall returns 0 */
unsigned int arikkei_dict_forall (ArikkeiDict *dict, unsigned int (* forall) (const void *, const void *, void *), void *data);
/* Remove entry if remove returns 1, return number of entries removed */
unsigned int arikkei_dict_remove_all (ArikkeiDict *dict, unsigned int (*remove) (const void *, const void *, void *), void *data);

void arikkei_dict_get_stats (ArikkeiDict *dict, unsigned int *n_entries, unsigned int *n_root, unsigned int *longest_chain, unsigned int *n_free);

/* Utility methods */
/**
 * @brief Calculate the hash of C string
 * 
 * NB! The actual type of the key ptr is char **
 * 
 * @param key_ptr The pointer to the key
 * @param seed The hash seed
 * @return uint64_t The hash value
 */
uint64_t arikkei_string_hash(const void *key_ptr, uint64_t seed);
unsigned int arikkei_string_equal (const void *l, const void *r);
/**
 * @brief Calculate the hash of pointer value
 * 
 * NB! The actual type of the key ptr is void **
 * 
 * @param key_ptr The pointer to the key
 * @param seed  The hash seed
 * @return uint64_t The hash value
 */
uint64_t arikkei_pointer_hash(const void *key_ptr, uint64_t seed);
unsigned int arikkei_pointer_equal (const void *l, const void *r);
/**
 * @brief Calculate the hash of 32-bit integer
 * 
 * The actual type of the key ptr is int32_t *
 * 
 * @param key_ptr The pointer to the key
 * @param seed The hash seed
 * @return uint64_t The hash value
 */
uint64_t arikkei_int32_hash(const void *key_ptr, uint64_t seed);
unsigned int arikkei_int32_equal (const void *l, const void *r);
/**
 * @brief Calculate the hash of 64-bit integer
 * 
 * The actual type of the key ptr is int64_t *
 * 
 * @param key_ptr The pointer to the key
 * @param seed The hash seed
 * @return uint64_t The hash value
 */
uint64_t arikkei_int64_hash(const void *key_ptr, uint64_t seed);
unsigned int arikkei_int64_equal (const void *l, const void *r);
/**
 * @brief Calculate the hash of memory block
 * 
 * @param key_ptr The pointer to the key
 * @param size The size of the memory block
 * @param seed The hash seed
 * @return uint64_t The hash value
 */
uint64_t arikkei_memory_hash(const void *key_ptr, unsigned int size, uint64_t seed);
unsigned int arikkei_memory_equal (const void *l, const void *r, unsigned int size);

static inline void
arikkei_dict_setup_string (ArikkeiDict *dict, unsigned int hashsize)
{
	arikkei_dict_setup_full (dict, hashsize, arikkei_string_hash, arikkei_string_equal);
}

static inline void
arikkei_dict_setup_pointer (ArikkeiDict *dict, unsigned int hashsize)
{
	arikkei_dict_setup_full (dict, hashsize, arikkei_pointer_hash, arikkei_pointer_equal);
}

static inline void
arikkei_dict_setup_int32 (ArikkeiDict *dict, unsigned int hashsize)
{
	arikkei_dict_setup_full (dict, hashsize, arikkei_int32_hash, arikkei_int32_equal);
}

static inline void
arikkei_dict_setup_int64 (ArikkeiDict *dict, unsigned int hashsize)
{
	arikkei_dict_setup_full (dict, hashsize, arikkei_int64_hash, arikkei_int64_equal);
}

#ifdef __cplusplus
}
#endif

#endif

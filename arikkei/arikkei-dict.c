#define __ARIKKEI_DICT_C__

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

#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <assert.h>

#include "arikkei-dict.h"
#include "arikkei-utils.h"
#include "hash.h"

#ifdef _WIN32
#define aligned_alloc(a,s) _aligned_malloc(s,a)
#define aligned_free(p) _aligned_free(p)
#else
#define aligned_free(p) free(p)
#endif

#define EMPTY 0
#define END 1

static ArikkeiDictEntry *
entry_ptr(ArikkeiDict *dict, ArikkeiDictEntry *entries, unsigned int pos)
{
	return (ArikkeiDictEntry *) ((char *) entries + pos * dict->entry_size);
}

static ArikkeiDictEntry *
dict_entry_ptr(ArikkeiDict *dict, unsigned int pos)
{
	return entry_ptr(dict, dict->entries, pos);
}

static void *
key_ptr(ArikkeiDict *dict, ArikkeiDictEntry *entry)
{
	return (char *) entry + dict->key_offset;
}

static void *
val_ptr(ArikkeiDict *dict, ArikkeiDictEntry *entry)
{
	return (char *) entry + dict->val_offset;
}

/* NULL key indicates that we want to keep the existing key */
/**
 * @brief Set the entry object
 * 
 * @param dict The dictionary
 * @param pos The entry position
 * @param next The next entry in list
 * @param hash The hash value of key
 * @param key The key value (NULL to keep the previous key)
 * @param val The data value
 * @param replace 1 if the entry is previously set
 */
static void
set_entry(ArikkeiDict *dict, unsigned int pos, unsigned int next, uint32_t hash, const void *key, const void *val, unsigned int replace)
{
	ArikkeiDictEntry *entry = dict_entry_ptr(dict, pos);
	entry->next = next;
	entry->hash = hash;
	if (key) {
		void *key_ptr = (char *) entry + dict->key_offset;
		if (replace && dict->free_key) dict->free_key(key_ptr);
		if (dict->copy_key) {
			dict->copy_key(key_ptr, key);
		} else {
			memcpy(key_ptr, key, dict->key_size);
		}
	}
	void *val_ptr = (char *) entry + dict->val_offset;
	if (replace && dict->free_value) dict->free_value(val_ptr);
	if (dict->copy_value) {
		dict->copy_value(val_ptr, val);
	} else {
		memcpy(val_ptr, val, dict->val_size);
	}
}

static inline void
clear_entry(ArikkeiDict *dict, ArikkeiDictEntry *entry)
{
		if (dict->free_key) {
			dict->free_key(key_ptr(dict, entry));
		}
		if (dict->free_value) {
			dict->free_value(val_ptr(dict, entry));
		}
}

static ArikkeiDictEntry *
allocate_entries(unsigned int size, unsigned int root_size, unsigned int entry_size)
{
	ArikkeiDictEntry *entries = (ArikkeiDictEntry *) aligned_alloc (16, size * entry_size);
	memset (entries, 0, size * entry_size);
	for (unsigned int i = root_size; i < size - 1; i++) ((ArikkeiDictEntry *) ((char *) entries + i * entry_size))->next = i + 1;
	((ArikkeiDictEntry *) ((char *) entries + (size - 1) * entry_size))->next = END;
	return entries;
}

void
arikkei_dict_setup_full (ArikkeiDict *dict, unsigned int hashsize,
			 uint64_t (* hash) (const void *key_ptr, uint64_t seed),
			 unsigned int (* equal) (const void *, const void *))
{
	arikkei_dict_setup_sizes(dict, hashsize, 8, 8, hash, equal);
}

static unsigned int
align16 (unsigned int v)
{
	return (v + 15) & ~(unsigned int) 15;
}

void
arikkei_dict_setup_sizes (ArikkeiDict *dict, unsigned int hashsize,
			  unsigned int key_size, unsigned int val_size,
			  uint64_t (* hash) (const void *key_ptr, uint64_t seed),
			  unsigned int (* equal) (const void *, const void *))
{
	if (hashsize < 3) hashsize = 3;

	memset(dict, 0, sizeof(ArikkeiDict));

	dict->root_size = hashsize;
	dict->size = 3 * hashsize;
	dict->key_offset = 16;
	dict->key_size = key_size;
	dict->val_offset = align16(dict->key_offset + key_size);
	dict->val_size = val_size;
	dict->entry_size = align16(dict->val_offset + val_size);
	dict->entries = allocate_entries(dict->size, dict->root_size, dict->entry_size);

	dict->free = dict->root_size;
	dict->hash = hash;
	dict->equal = equal;
}

void
arikkei_dict_setup(ArikkeiDict *dict, unsigned int hashsize)
{
	/* Sanity checks */
	arikkei_return_if_fail(dict != NULL);
	arikkei_return_if_fail(hashsize >= 3);
	arikkei_return_if_fail(dict->key_offset >= 8);
	arikkei_return_if_fail(dict->val_offset >= 8);
	arikkei_return_if_fail(dict->hash != NULL);
	arikkei_return_if_fail(dict->equal != NULL);

	dict->root_size = hashsize;
	dict->size = 3 * hashsize;
	dict->free = hashsize;
	dict->entry_size = align16(dict->val_offset + dict->val_size);
	dict->entries = allocate_entries(dict->size, dict->root_size, dict->entry_size);
}

static void
dict_reallocate (ArikkeiDict *dict, unsigned int new_root_size)
{
	unsigned int new_size = 3 * new_root_size;
	ArikkeiDictEntry *new_entries =  allocate_entries(new_size, new_root_size, dict->entry_size);
	unsigned int new_free = new_root_size;
	for (unsigned int hval = 0; hval < dict->root_size; hval++) {
		// Skip if root is empty
		ArikkeiDictEntry *root_entry = dict_entry_ptr(dict, hval);
		if(root_entry->next == EMPTY) continue;
		unsigned int pos = hval;
		do {
			ArikkeiDictEntry *entry = dict_entry_ptr(dict, pos);
			uint64_t new_hash = dict->hash(key_ptr(dict, entry), dict->seed);
			uint32_t new_root_idx = new_hash % new_root_size;
			uint32_t new_hval = new_hash >> 32;
			ArikkeiDictEntry *new_root_entry = entry_ptr(dict, new_entries, new_root_idx);
			if (new_root_entry->next == EMPTY) {
				/* Copy old root to new and update hash */
				memcpy(new_root_entry, entry, dict->entry_size);
				new_root_entry->hash = new_hval;
				new_root_entry->next = END;
			} else {
				unsigned int new_next = new_root_entry->next;
				new_root_entry->next = new_free;
				ArikkeiDictEntry *new_entry = entry_ptr(dict, new_entries, new_free);
				new_free = new_entry->next;
				memcpy(new_entry, entry, dict->entry_size);
				new_entry->hash = new_hval;
				new_entry->next = new_next;
			}
			pos = entry->next;
		} while (pos != END);
	}
	aligned_free (dict->entries);
	dict->entries = new_entries;
	dict->root_size = new_root_size;
	dict->size = new_size;
	dict->free = new_free;
}

void
arikkei_dict_release (ArikkeiDict *dict)
{
	for (unsigned int i = 0; i < dict->root_size; i++) {
		ArikkeiDictEntry *root_entry = dict_entry_ptr(dict, i);
		if (root_entry->next == EMPTY) continue;
		clear_entry(dict, root_entry);
		unsigned int pos = root_entry->next;
		while (pos != END) {
			ArikkeiDictEntry *entry = dict_entry_ptr(dict, pos);
			clear_entry(dict, entry);
			pos = entry->next;
		}
	}
	aligned_free (dict->entries);
}

void
arikkei_dict_insert(ArikkeiDict *dict, const void *key, const void *val)
{
	uint64_t hash = dict->hash(key, dict->seed);
	uint32_t root_idx = hash % dict->root_size;
	uint32_t hval = hash >> 32;
	ArikkeiDictEntry *root_entry = dict_entry_ptr(dict, root_idx);
	if(root_entry->next == EMPTY) {
		set_entry(dict, root_idx, END, hval, key, val, 0);
		return;
	}
	if ((hval == root_entry->hash) && dict->equal(key, key_ptr(dict, root_entry))) {
		set_entry(dict, root_idx, root_entry->next, hval, NULL, val, 1);
		return;
	}
	unsigned int pos = root_entry->next;
	while (pos != END) {
		ArikkeiDictEntry *entry = dict_entry_ptr(dict, pos);
		if ((hval == entry->hash) && dict->equal(key, key_ptr(dict, entry))) {
			set_entry(dict, pos, entry->next, hval, NULL, val, 1);
			return;
		}
		pos = entry->next;
	}
	if (dict->free != END) {
		pos = dict->free;
		ArikkeiDictEntry *entry = dict_entry_ptr(dict, pos);
		dict->free = entry->next;
		set_entry(dict, pos, root_entry->next, hval, key, val, 0);
		root_entry->next = pos;
		return;
	}
	dict_reallocate (dict, dict->root_size << 1);
	arikkei_dict_insert(dict, key, val);
}

unsigned int
arikkei_dict_remove(ArikkeiDict *dict, const void *key)
{
	uint64_t hash = dict->hash(key, dict->seed);
	uint32_t root_idx = hash % dict->root_size;
	uint32_t hval = hash >> 32;
	ArikkeiDictEntry *root_entry = dict_entry_ptr(dict, root_idx);
	if (root_entry->next == EMPTY) return 0;
	if ((hval == root_entry->hash) && dict->equal (key, key_ptr(dict, root_entry))) {
		/* Have to remove root key */
		clear_entry(dict, root_entry);
		/* Move next key to root position */
		if (root_entry->next != END) {
			int pos = root_entry->next;
			ArikkeiDictEntry *entry = dict_entry_ptr(dict, pos);
			memcpy(root_entry, entry, dict->entry_size);
			/* Add old entry to the free list */
			entry->hash = hval;
			entry->next = dict->free;
			dict->free = pos;
		} else {
			root_entry->next= EMPTY;
		}
		return 1;
	}
	ArikkeiDictEntry *prev_entry = root_entry;
	int pos = root_entry->next;
	while (pos != END) {
		ArikkeiDictEntry *entry = dict_entry_ptr(dict, pos);
		if ((hval == entry->hash) && dict->equal (key, key_ptr(dict, entry))) {
			clear_entry(dict, entry);
			prev_entry->next = entry->next;
			entry->next = dict->free;
			dict->free = pos;
			return 1;
		}
		prev_entry = entry;
		pos = entry->next;
	}
	return 0;
}

void
arikkei_dict_clear (ArikkeiDict *dict)
{
	for (unsigned int i = 0; i < dict->root_size; i++) {
		ArikkeiDictEntry *root_entry = dict_entry_ptr(dict, i);
		if (root_entry->next == EMPTY) continue;
		clear_entry(dict, root_entry);
		unsigned int pos = root_entry->next;
		root_entry->next = EMPTY;
		while (pos != END) {
			ArikkeiDictEntry *entry = dict_entry_ptr(dict, pos);
			clear_entry(dict, entry);
			pos = entry->next;
		}
	}
	for (unsigned int i = dict->root_size; i < dict->size - 1; i++) {
		dict_entry_ptr(dict, i)->next = i + 1;
	}
	dict_entry_ptr(dict, dict->size - 1)->next = END;
	dict->free = dict->root_size;
}

unsigned int
arikkei_dict_exists(ArikkeiDict *dict, const void *key)
{
	return arikkei_dict_lookup(dict, key) != NULL;
}

const void *
arikkei_dict_lookup (ArikkeiDict *dict, const void *key)
{
	uint64_t hash = dict->hash(key, dict->seed);
	uint32_t root_idx = hash % dict->root_size;
	uint32_t hval = hash >> 32;
	ArikkeiDictEntry *entry = dict_entry_ptr(dict, root_idx);
	if (entry->next == EMPTY) return NULL;
	if ((hval == entry->hash) && dict->equal (key, key_ptr(dict, entry))) {
		return val_ptr(dict, entry);
	}
	for (unsigned int pos = entry->next; pos != END; pos = entry->next) {
		entry = dict_entry_ptr(dict, pos);
		if ((hval == entry->hash) && dict->equal (key, key_ptr(dict, entry))) {
			return val_ptr(dict, entry);
		}
	}
	return NULL;
}

const void *
arikkei_dict_lookup_foreign (ArikkeiDict *dict, const void *foreign_key, uint64_t hash, unsigned int (*equal) (const void *lhs, const void *rhs))
{
	if (!foreign_key) return NULL;
	unsigned int pos = hash % dict->root_size;
	unsigned int hval = hash >> 32;
	if (dict_entry_ptr(dict, pos)->next == EMPTY) return NULL;
	do {
		ArikkeiDictEntry *entry = dict_entry_ptr(dict, pos);
		if ((hval == entry->hash) && equal(foreign_key, key_ptr(dict, entry))) {
			return val_ptr(dict, entry);
		}
		pos = entry->next;
	} while (pos != END);
	return NULL;
}

unsigned int
arikkei_dict_forall (ArikkeiDict *dict, unsigned int (* forall) (const void *, const void *, void *), void *data)
{
	for (unsigned int i = 0; i < dict->root_size; i++) {
		ArikkeiDictEntry *entry = dict_entry_ptr(dict, i);
		if (entry->next == EMPTY) continue;
		unsigned int pos = i;
		do {
			entry = dict_entry_ptr(dict, pos);
			if (!forall (key_ptr(dict, entry), val_ptr(dict, entry), data)) return 0;
			pos = entry->next;
		} while (pos != END);
	}
	return 1;
}

unsigned int
arikkei_dict_remove_all (ArikkeiDict *dict, unsigned int (*remove) (const void *, const void *, void *), void *data)
{
	unsigned int n_removed = 0;
	for (unsigned int hval = 0; hval < dict->root_size; hval++) {
		ArikkeiDictEntry *root_entry = dict_entry_ptr(dict, hval);
		if (root_entry->next == EMPTY) continue;
		unsigned int pos = root_entry->next;
		ArikkeiDictEntry *prev;
		if (remove(key_ptr(dict, root_entry), val_ptr(dict, root_entry), data)) {
			/* Remove root entry */
			clear_entry(dict, root_entry);
			root_entry->next = EMPTY;
			n_removed += 1;
			prev = NULL;
		} else {
			prev = root_entry;
		}
		while (pos != END) {
			ArikkeiDictEntry *entry = dict_entry_ptr(dict, pos);
			unsigned int next = entry->next;
			if (remove(key_ptr(dict, entry), val_ptr(dict, entry), data)) {
				/* Remove this entry */
				clear_entry(dict, entry);
				entry->next = dict->free;
				dict->free = pos;
				if (prev) prev->next = next;
				n_removed += 1;
			} else {
				/* Keep this entry */
				if (!prev) {
					/* Move to root */
					memcpy(root_entry, entry, dict->entry_size);
					prev = root_entry;
					entry->next = dict->free;
					dict->free = pos;
				} else {
					prev = entry;
				}
			}
			pos = next;
		}
	}
	return n_removed;
}

void
arikkei_dict_get_stats (ArikkeiDict *dict, unsigned int *n_entries, unsigned int *n_root, unsigned int *longest_chain, unsigned int *n_free)
{
	*n_entries = *n_root = *longest_chain = 0;
	for (unsigned int i = 0; i < dict->root_size; i++) {
		ArikkeiDictEntry *entry = dict_entry_ptr(dict, i);
		if (entry->next == EMPTY) continue;
		*n_entries += 1;
		*n_root += 1;
		unsigned int chain_length = 0;
		unsigned int pos = entry->next;
		while (pos != END) {
			pos = dict_entry_ptr(dict, pos)->next;
			*n_entries += 1;
			chain_length += 1;
		};
		if (chain_length > *longest_chain) *longest_chain = chain_length;
	}
	unsigned int pos = dict->free;
	while (pos != END) {
		*n_free += 1;
		pos = dict_entry_ptr(dict, pos)->next;
	}
}

uint64_t
arikkei_string_hash(const void *key_ptr, uint64_t seed)
{
	const char *p = *((const char **) key_ptr);
	return arikkei_hash_bytes(p, (p) ? strlen(p) : 0, seed);
}

unsigned int
arikkei_string_equal (const void *l, const void *r)
{
	const char *lhs = *((const char **) l);
	const char *rhs = *((const char **) r);
	return !strcmp (lhs, rhs);
}

uint64_t
arikkei_pointer_hash(const void *key_ptr, uint64_t seed)
{
	uint64_t val = *((uintptr_t *) key_ptr);
	return arikkei_hash_u64(val, seed);
}

unsigned int
arikkei_pointer_equal (const void *l, const void *r)
{
	return *((const void **) l) == *((const void **) r);
}

uint64_t
arikkei_int32_hash (const void *key_ptr, uint64_t seed)
{
	uint32_t val = *((uint32_t *) key_ptr);
	return arikkei_hash_u64(val, seed);
}

unsigned int
arikkei_int32_equal (const void *l, const void *r)
{
	const uint32_t *lhs = (const uint32_t *) l;
	const uint32_t *rhs = (const uint32_t *) r;
	return *lhs == *rhs;
}

uint64_t
arikkei_int64_hash (const void *key_ptr, uint64_t seed)
{
	uint64_t val = *((uint64_t *) key_ptr);
	return arikkei_hash_u64(val, seed);
}

unsigned int
arikkei_int64_equal (const void *l, const void *r)
{
	return *((const uint64_t *) l) == *((const uint64_t *) r);
}

uint64_t
arikkei_memory_hash (const void *data, unsigned int size, uint64_t seed)
{
	return arikkei_hash_bytes(data, size, seed);
}

unsigned int
arikkei_memory_equal (const void *lhs, const void *rhs, unsigned int size)
{
	return !memcmp (lhs, rhs, size);
}



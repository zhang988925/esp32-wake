#ifndef STORAGE_H
#define STORAGE_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

void storage_init(void);

bool storage_set_string(const char *key, const char *value);
bool storage_get_string(const char *key, char *out, size_t out_len);
bool storage_erase_key(const char *key);

bool storage_erase_all(void);

#ifdef __cplusplus
}
#endif

#endif /* STORAGE_H */

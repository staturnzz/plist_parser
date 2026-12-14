#ifndef plist_parser_h
#define plist_parser_h

#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <stdarg.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
#include <ctype.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/mman.h>

#define PLIST_OBJECT_TYPE_UNKNOWN ((uint8_t)(0xff))
#define PLIST_OBJECT_TYPE_ARRAY ((uint8_t)(0))
#define PLIST_OBJECT_TYPE_DICT ((uint8_t)(1))
#define PLIST_OBJECT_TYPE_UTF8_STRING ((uint8_t)(2))
#define PLIST_OBJECT_TYPE_UTF16_STRING ((uint8_t)(3))
#define PLIST_OBJECT_TYPE_NUMBER ((uint8_t)(4))
#define PLIST_OBJECT_TYPE_FLOAT ((uint8_t)(5))
#define PLIST_OBJECT_TYPE_BOOL ((uint8_t)(6))
#define PLIST_OBJECT_TYPE_DATA ((uint8_t)(7))
#define PLIST_OBJECT_TYPE_DATE ((uint8_t)(8))

typedef uint8_t plist_object_type_t;

typedef enum {
    PLIST_TYPE_UNKNOWN = -1,
    PLIST_TYPE_OPENSTEP,
    PLIST_TYPE_XML,
    PLIST_TYPE_BINARY
} plist_type_t;

typedef struct {
    char *data;
    uint32_t size;
    plist_type_t type;
    bool mapped;
    struct {
        char *root_start;
        uint32_t root_size;
    } xml;
    struct {
        uint64_t *offset_table;
        uint8_t reference;
    } binary;
    struct {
        uint32_t index;
    } openstep;
} plist_ctx_t;

typedef struct {
    uint32_t type:8;
    uint32_t ref_count:16;
    uint32_t __padding:8;
} plist_object_hdr_t;
 
typedef struct __plist_object {
    plist_object_hdr_t hdr;
    union {
        struct {
            uint16_t count;
            uint16_t storage;
            struct __plist_object **items;
        } array;

        struct {
            uint16_t count;
            uint16_t storage;
            char **keys;
            struct __plist_object **values;
        } dict;

        struct {
            char *data;
            uint32_t size;
        } string;

        struct {
            union {
                uint64_t u64;
                uint32_t u32;
                uint16_t u16;
                uint8_t u8;
                int64_t i64;
                int32_t i32;
                int16_t i16;
                int8_t i8;
            } value;
        } number;

        struct {
            union {
                double f64;
                float f32;
            } value;
        } floating;

        struct {
            bool value;
        } boolean;

        struct {
            uint8_t *bytes;
            uint32_t size;
        } data;

        struct {
            double timestamp;
        } date;
    };
} plist_object_t;

bool plist_object_is_dict(plist_object_t *object);
bool plist_object_is_array(plist_object_t *object);
bool plist_object_is_string(plist_object_t *object);
bool plist_object_is_number(plist_object_t *object);
bool plist_object_is_float(plist_object_t *object);
bool plist_object_is_bool(plist_object_t *object);
bool plist_object_is_data(plist_object_t *object);
bool plist_object_is_date(plist_object_t *object);

plist_object_t *plist_open(const char *path, void *data, uint32_t size);
void plist_close(plist_object_t *plist);
plist_object_t *plist_array_get(plist_object_t *array, uint16_t idx);
uint16_t plist_array_get_count(plist_object_t *array);
plist_object_t *plist_dict_get_value_at_idx(plist_object_t *dict, uint16_t idx);
const char *plist_dict_get_key_at_idx(plist_object_t *dict, uint16_t idx);
plist_object_t *plist_dict_get(plist_object_t *dict, char *key);
uint16_t plist_dict_get_count(plist_object_t *dict);
char *plist_get_string(plist_object_t *object);
char *plist_copy_string(plist_object_t *object);

uint64_t plist_number_get_value_u64(plist_object_t *object);
uint32_t plist_number_get_value_u32(plist_object_t *object);
uint16_t plist_number_get_value_u16(plist_object_t *object);
uint8_t plist_number_get_value_u8(plist_object_t *object);
int64_t plist_number_get_value_i64(plist_object_t *object);
int32_t plist_number_get_value_i32(plist_object_t *object);
int16_t plist_number_get_value_i16(plist_object_t *object);
int8_t plist_number_get_value_i8(plist_object_t *object);
double plist_float_get_value_f64(plist_object_t *object);
float plist_float_get_value_f32(plist_object_t *object);
bool plist_bool_get_value(plist_object_t *object);
double plist_date_get_value(plist_object_t *object);

uint64_t plist_dict_get_u64(plist_object_t *dict, char *key);
uint32_t plist_dict_get_u32(plist_object_t *dict, char *key);
uint16_t plist_dict_get_u16(plist_object_t *dict, char *key);
uint8_t plist_dict_get_u8(plist_object_t *dict, char *key);
int64_t plist_dict_get_i64(plist_object_t *dict, char *key);
int32_t plist_dict_get_i32(plist_object_t *dict, char *key);
int16_t plist_dict_get_i16(plist_object_t *dict, char *key);
int8_t plist_dict_get_i8(plist_object_t *dict, char *key);
double plist_dict_get_f64(plist_object_t *dict, char *key);
float plist_dict_get_f32(plist_object_t *dict, char *key);
bool plist_dict_get_bool(plist_object_t *dict, char *key);
double plist_dict_get_date(plist_object_t *dict, char *key);
plist_object_t *plist_dict_get_dict(plist_object_t *dict, char *key);
plist_object_t *plist_dict_get_array(plist_object_t *dict, char *key);

uint64_t plist_array_get_u64(plist_object_t *array, uint16_t idx);
uint32_t plist_array_get_u32(plist_object_t *array, uint16_t idx);
uint16_t plist_array_get_u16(plist_object_t *array, uint16_t idx);
uint8_t plist_array_get_u8(plist_object_t *array, uint16_t idx);
int64_t plist_array_get_i64(plist_object_t *array, uint16_t idx);
int32_t plist_array_get_i32(plist_object_t *array, uint16_t idx);
int16_t plist_array_get_i16(plist_object_t *array, uint16_t idx);
int8_t plist_array_get_i8(plist_object_t *array, uint16_t idx);
double plist_array_get_f64(plist_object_t *array, uint16_t idx);
float plist_array_get_f32(plist_object_t *array, uint16_t idx);
bool plist_array_get_bool(plist_object_t *array, uint16_t idx);
double plist_array_get_date(plist_object_t *array, uint16_t idx);
plist_object_t *plist_array_get_dict(plist_object_t *array, uint16_t idx);
plist_object_t *plist_array_get_array(plist_object_t *array, uint16_t idx);

#endif /* plist_parser_h */

#include "plist.h"
#include <time.h>
#include <limits.h>

static plist_object_t *plist_parse_openstep_object(plist_ctx_t *ctx);
static plist_object_t *plist_parse_xml_array(plist_ctx_t *ctx, char *data, uint32_t size);
static plist_object_t *plist_parse_xml_dict(plist_ctx_t *ctx, char *data, uint32_t size);
static plist_object_t *plist_array_create(void);
static plist_object_t *plist_dict_create(void);
static plist_object_t *plist_string_create(char *data, uint32_t size, bool is_utf16);
static plist_object_t *plist_number_create(uint64_t value);
static plist_object_t *plist_float_create(double value);
static plist_object_t *plist_date_create(double timestamp);
static plist_object_t *plist_bool_create(bool value);
static plist_object_t *plist_data_create(void *data, uint32_t size);
static void plist_object_release(plist_object_t *object);

bool plist_object_is_dict(plist_object_t *object)
{
    return object != NULL && object->hdr.type == PLIST_OBJECT_TYPE_DICT;
}

bool plist_object_is_array(plist_object_t *object)
{
    return object != NULL && object->hdr.type == PLIST_OBJECT_TYPE_ARRAY;
}

bool plist_object_is_string(plist_object_t *object)
{
    return object != NULL && (object->hdr.type == PLIST_OBJECT_TYPE_UTF8_STRING || object->hdr.type == PLIST_OBJECT_TYPE_UTF16_STRING);
}

bool plist_object_is_number(plist_object_t *object)
{
    return object != NULL && object->hdr.type == PLIST_OBJECT_TYPE_NUMBER;
}

bool plist_object_is_float(plist_object_t *object)
{
    return object != NULL && object->hdr.type == PLIST_OBJECT_TYPE_FLOAT;
}

bool plist_object_is_bool(plist_object_t *object)
{
    return object != NULL && object->hdr.type == PLIST_OBJECT_TYPE_BOOL;
}

bool plist_object_is_data(plist_object_t *object)
{
    return object != NULL && object->hdr.type == PLIST_OBJECT_TYPE_DATA;
}

bool plist_object_is_date(plist_object_t *object)
{
    return object != NULL && object->hdr.type == PLIST_OBJECT_TYPE_DATE;
}

char *plist_get_string(plist_object_t *object) {
    if (object == NULL) return NULL;
    if (object->hdr.type == PLIST_OBJECT_TYPE_UTF8_STRING) {
        if (object->string.data == NULL || object->string.size == 0) return NULL;
        return object->string.data;
    } else if (object->hdr.type == PLIST_OBJECT_TYPE_UTF16_STRING) {
        // todo
    }
    return NULL;
}

char *plist_copy_string(plist_object_t *object) {
    char *str = plist_get_string(object);
    if (str == NULL) return NULL;
    
    char *copy = calloc(1, object->string.size + 1);
    if (copy == NULL) return NULL;
    
    strncpy(copy, str, object->string.size);
    return copy;
}


static plist_object_t *plist_array_create(void) {
    plist_object_t *array = calloc(1, sizeof(plist_object_t));
    if (array == NULL) return NULL;

    array->array.items = malloc(sizeof(plist_object_t *) * 16);
    if (array->array.items == NULL) {
        free(array);
        return NULL;
    }

    bzero(array->array.items, sizeof(plist_object_t *) * 16);
    array->hdr.type = PLIST_OBJECT_TYPE_ARRAY;
    array->hdr.ref_count = 1;
    array->array.count = 0;
    array->array.storage = 16;
    return array;
}

static int plist_array_append(plist_object_t *array, plist_object_t *object) {
    if (array == NULL || object == NULL) return -1;
    if (array->array.count >= array->array.storage) {
        plist_object_t **new_data = realloc(array->array.items, sizeof(plist_object_t *) * (array->array.storage + 16));
        if (new_data == NULL) return -1;

        array->array.items = new_data;
        array->array.storage += 16;
    }
 
    object->hdr.ref_count++;
    array->array.items[array->array.count++] = object;
    return 0;
}

plist_object_t *plist_array_get(plist_object_t *array, uint16_t idx) {
    if (array == NULL || !plist_object_is_array(array) || idx >= array->array.count || array->array.items == NULL) return NULL;
    return array->array.items[idx];
}

uint16_t plist_array_get_count(plist_object_t *array)
{
    if (array == NULL || !plist_object_is_array(array)) return 0;
    return array->array.count;
}

static plist_object_t *plist_dict_create(void) {
    plist_object_t *dict = calloc(1, sizeof(plist_object_t));
    if (dict == NULL) return NULL;

    dict->dict.keys = malloc(sizeof(char *) * 16);
    if (dict->dict.keys == NULL) {
        free(dict);
        return NULL;
    }

    dict->dict.values = malloc(sizeof(plist_object_t *) * 16);
    if (dict->dict.values == NULL) {
        free(dict->dict.keys);
        free(dict);
        return NULL;
    }

    bzero(dict->dict.keys, sizeof(char *) * 16);
    bzero(dict->dict.values, sizeof(plist_object_t *) * 16);

    dict->hdr.type = PLIST_OBJECT_TYPE_DICT;
    dict->hdr.ref_count = 1;
    dict->dict.count = 0;
    dict->dict.storage = 16;
    return dict;
}

static int plist_dict_add(plist_object_t *dict, char *key, uint32_t key_len, plist_object_t *object) {
    if (dict == NULL || key == NULL || object == NULL) return -1;
    if (dict->dict.count == dict->dict.storage) {
        plist_object_t **new_values = realloc(dict->dict.values, sizeof(plist_object_t *) * (dict->dict.storage + 16));
        if (new_values == NULL) return -1;
        dict->dict.values = new_values;

        char **new_keys = realloc(dict->dict.keys, sizeof(char *) * (dict->dict.storage + 16));
        if (new_keys == NULL) return -1;
        dict->dict.keys = new_keys;
        dict->dict.storage += 16;
    }

    char *key_copy = calloc(1, key_len+1);
    if (key_copy == NULL) return -1;
    memcpy(key_copy, key, key_len);

    object->hdr.ref_count++;
    dict->dict.keys[dict->dict.count] = key_copy;
    dict->dict.values[dict->dict.count++] = object;
    return 0;
}

plist_object_t *plist_dict_get_value_at_idx(plist_object_t *dict, uint16_t idx)
{
    if (dict == NULL || !plist_object_is_dict(dict) || dict->dict.values == NULL) return NULL;
    return dict->dict.values[idx];
}

const char *plist_dict_get_key_at_idx(plist_object_t *dict, uint16_t idx)
{
    if (dict == NULL || !plist_object_is_dict(dict) || dict->dict.keys == NULL) return NULL;
    return dict->dict.keys[idx];
}

plist_object_t *plist_dict_get(plist_object_t *dict, char *key) {
    if (dict == NULL || !plist_object_is_dict(dict) || key == NULL || dict->dict.keys == NULL) return NULL;
    for (uint16_t i = 0; i < dict->dict.count; i++) {
        if (dict->dict.keys[i] != NULL && strcmp(dict->dict.keys[i], key) == 0) {
            return dict->dict.values[i];
        }
    }
    return NULL;
}

uint16_t plist_dict_get_count(plist_object_t *dict)
{
    if (dict == NULL || !plist_object_is_dict(dict)) return 0;
    return dict->dict.count;
}

static plist_object_t *plist_string_create(char *data, uint32_t size, bool is_utf16) {
    if (data == NULL || size == 0) return NULL;
    plist_object_t *string = calloc(1, sizeof(plist_object_t));
    if (string == NULL) return NULL;

    string->string.data = calloc(1, size + 2);
    if (string->string.data == NULL) {
        free(string);
        return NULL;
    }

    memcpy(string->string.data, data, size);
    string->hdr.type = is_utf16 ? PLIST_OBJECT_TYPE_UTF16_STRING : PLIST_OBJECT_TYPE_UTF8_STRING;
    string->hdr.ref_count = 1;
    string->string.size = size;
    return string;
}

static plist_object_t *plist_number_create(uint64_t value) {
    plist_object_t *number = calloc(1, sizeof(plist_object_t));
    if (number == NULL) return NULL;
 
    number->hdr.type = PLIST_OBJECT_TYPE_NUMBER;
    number->hdr.ref_count = 1;
    number->number.value.u64 = value;
    return number;
}

static plist_object_t *plist_float_create(double value) {
    plist_object_t *_float = calloc(1, sizeof(plist_object_t));
    if (_float == NULL) return NULL;
 
    _float->hdr.type = PLIST_OBJECT_TYPE_FLOAT;
    _float->hdr.ref_count = 1;
    _float->floating.value.f64 = value;
    return _float;
}

static plist_object_t *plist_date_create(double timestamp)
{
    plist_object_t *_date = calloc(1, sizeof(plist_object_t));
    if (_date == NULL) return NULL;

    _date->hdr.type = PLIST_OBJECT_TYPE_DATE;
    _date->hdr.ref_count = 1;
    _date->date.timestamp = timestamp;
    return _date;
}

static plist_object_t *plist_bool_create(bool value) {
    plist_object_t *boolean = calloc(1, sizeof(plist_object_t));
    if (boolean == NULL) return NULL;
 
    boolean->hdr.type = PLIST_OBJECT_TYPE_BOOL;
    boolean->hdr.ref_count = 1;
    boolean->boolean.value = value;
    return boolean;
}

static plist_object_t *plist_data_create(void *data, uint32_t size) {
    plist_object_t *_data = calloc(1, sizeof(plist_object_t));
    if (_data == NULL) return NULL;

    if (data == NULL || size == 0) {
        _data->data.bytes = NULL;
    } else {
        _data->data.bytes = calloc(1, size);
        if (_data->data.bytes == NULL) {
            free(_data);
            return NULL;
        }

        memcpy(_data->data.bytes, data, size);
    }

    _data->hdr.type = PLIST_OBJECT_TYPE_DATA;
    _data->hdr.ref_count = 1;
    _data->data.size = size;
    return _data;
}

static void plist_object_release(plist_object_t *object) {
    if (object == NULL || object->hdr.ref_count == 0) return;
    object->hdr.ref_count--;
    if (object->hdr.ref_count >= 1) return;

    switch (object->hdr.type) {
        case PLIST_OBJECT_TYPE_ARRAY: {
            for (uint16_t i = 0; i < object->array.count; i++) {
                if (object->array.items != NULL && object->array.items[i] != NULL) {
                    plist_object_release(object->array.items[i]);
                }
            }

            if (object->array.items != NULL) free(object->array.items);
            free(object);
        } break;

        case PLIST_OBJECT_TYPE_DICT: {
            for (uint16_t i = 0; i < object->dict.count; i++) {
                if (object->dict.keys != NULL && object->dict.keys[i] != NULL) {
                    free(object->dict.keys[i]);
                }

                if (object->dict.values != NULL && object->dict.values[i] != NULL) {
                    plist_object_release(object->dict.values[i]);
                }
            }

            if (object->dict.keys != NULL) free(object->dict.keys);
            if (object->dict.values != NULL) free(object->dict.values);
            free(object);
        } break;

        case PLIST_OBJECT_TYPE_UTF8_STRING: {
            if (object->string.data != NULL) free(object->string.data);
            free(object);
        } break;
        
        case PLIST_OBJECT_TYPE_UTF16_STRING: {
            if (object->string.data != NULL) free(object->string.data);
            free(object);
        } break;

        case PLIST_OBJECT_TYPE_NUMBER:
        case PLIST_OBJECT_TYPE_FLOAT:
        case PLIST_OBJECT_TYPE_BOOL:
        case PLIST_OBJECT_TYPE_DATE: {
            free(object);
        } break;

        case PLIST_OBJECT_TYPE_DATA: {
            if (object->data.bytes != NULL) free(object->data.bytes);
            free(object);
        } break;
        default: abort(); break;
    }
}

static inline uint64_t read_be(uint8_t *data, int count) {
    uint64_t value = 0;
    while (count--) {
        value = (value << 8) | *data++;
    }
    return value;
}

static inline char current_char(plist_ctx_t *ctx) {
    return ctx->data[ctx->openstep.index];
}

static plist_type_t plist_get_type(void *data, uint32_t size) {
    if (size <= 8) return PLIST_TYPE_UNKNOWN;
    if (strncmp((char *)data, "bplist", strlen("bplist")) == 0) return PLIST_TYPE_BINARY;
    if (strnstr((char *)data, "?xml", size) != NULL) return PLIST_TYPE_XML;
    if (strnstr((char *)data, "!DOCTYPE plist", size) != NULL) return PLIST_TYPE_XML;

    for (int i = 0; i < size; i++) {
        char current = ((char *)data)[i];
        if (current < 0 || current > 127) {
            return PLIST_TYPE_UNKNOWN;
        }
    }
    return PLIST_TYPE_OPENSTEP;
}

static char *plist_find(plist_ctx_t *ctx, char *search_start, uint32_t search_size, char *target) {
    if (ctx == NULL || search_start == NULL) return NULL;
    char *data_end = ctx->data + ctx->size;
    char *search_end = search_start + search_size;

    if ((uintptr_t)data_end < (uintptr_t)search_end) return NULL;
    if (search_size == 0) {
        search_end = data_end;
        search_size = (uint32_t)((uintptr_t)search_end - (uintptr_t)search_start);
    }
    return strnstr(search_start, target, search_size);
}

static int plist_compare(plist_ctx_t *ctx, char *compare_start, uint32_t compare_size, char *target) {
    if (ctx == NULL || compare_start == NULL) return -1;
    char *data_end = ctx->data + ctx->size;
    char *compare_end = compare_start + compare_size;

    if ((uintptr_t)data_end < (uintptr_t)compare_end) return -1;
    if (compare_size == 0) {
        compare_end = data_end;
        compare_size = (uint32_t)((uintptr_t)compare_end - (uintptr_t)compare_start);
    }
    return strncmp(compare_start, target, compare_size);
}

static plist_object_type_t plist_get_object_type(plist_ctx_t *ctx, void *start) {
    if (ctx == NULL || start == NULL) return PLIST_OBJECT_TYPE_UNKNOWN;
    if (ctx->type == PLIST_TYPE_XML) {
        if (plist_compare(ctx, start, strlen("<array/>"), "<array/>") == 0) return PLIST_OBJECT_TYPE_ARRAY;
        if (plist_compare(ctx, start, strlen("<dict/>"), "<dict/>") == 0) return PLIST_OBJECT_TYPE_DICT;
        if (plist_compare(ctx, start, strlen("<string/>"), "<string/>") == 0) return PLIST_OBJECT_TYPE_UTF8_STRING;
        if (plist_compare(ctx, start, strlen("<data/>"), "<data/>") == 0) return PLIST_OBJECT_TYPE_DATA;
        if (plist_compare(ctx, start, strlen("<data>"), "<data>") == 0) return PLIST_OBJECT_TYPE_DATA;
        if (plist_compare(ctx, start, strlen("<array>"), "<array>") == 0) return PLIST_OBJECT_TYPE_ARRAY;
        if (plist_compare(ctx, start, strlen("<dict>"), "<dict>") == 0) return PLIST_OBJECT_TYPE_DICT;
        if (plist_compare(ctx, start, strlen("<string>"), "<string>") == 0) return PLIST_OBJECT_TYPE_UTF8_STRING;
        if (plist_compare(ctx, start, strlen("<integer>"), "<integer>") == 0) return PLIST_OBJECT_TYPE_NUMBER;
        if (plist_compare(ctx, start, strlen("<real>"), "<real>") == 0) return PLIST_OBJECT_TYPE_FLOAT;
        if (plist_compare(ctx, start, strlen("<true/>"), "<true/>") == 0) return PLIST_OBJECT_TYPE_BOOL;
        if (plist_compare(ctx, start, strlen("<false/>"), "<false/>") == 0) return PLIST_OBJECT_TYPE_BOOL;
        if (plist_compare(ctx, start, strlen("<date>"), "<date>") == 0) return PLIST_OBJECT_TYPE_DATE;
    } else if (ctx->type == PLIST_TYPE_BINARY) {
        uint8_t marker = (uint8_t)((uintptr_t)start);
        if (marker == 0x8 || marker == 0x9) return PLIST_OBJECT_TYPE_BOOL;

        switch (marker >> 4) {
            case 0xa: return PLIST_OBJECT_TYPE_ARRAY;
            case 0xd: return PLIST_OBJECT_TYPE_DICT;
            case 0x5: return PLIST_OBJECT_TYPE_UTF8_STRING;
            case 0x4: return PLIST_OBJECT_TYPE_DATA;
            case 0x6: return PLIST_OBJECT_TYPE_UTF16_STRING;
            case 0x1: return PLIST_OBJECT_TYPE_NUMBER;
            case 0x2: return PLIST_OBJECT_TYPE_FLOAT;
            case 0x3: return PLIST_OBJECT_TYPE_DATE;
            default: break;
        }
    }
    return PLIST_OBJECT_TYPE_UNKNOWN;
}

static uint32_t plist_get_object_size(plist_ctx_t *ctx, char *start, plist_object_type_t type) {
    if (ctx == NULL || start == NULL || type == PLIST_OBJECT_TYPE_UNKNOWN) return 0;
    if (ctx->type == PLIST_TYPE_XML) {
        char *object_end = NULL;

        switch (type) {
            case PLIST_OBJECT_TYPE_ARRAY:
            case PLIST_OBJECT_TYPE_DICT: {
                char *self_closing_str = (type == PLIST_OBJECT_TYPE_ARRAY) ? "<array/>" : "<dict/>";
                uint32_t self_closing_size = (uint32_t)strlen(self_closing_str);
                if (plist_compare(ctx, start, self_closing_size, self_closing_str) == 0) {
                    return self_closing_size;
                }

                char *type_start_str = (type == PLIST_OBJECT_TYPE_ARRAY) ? "<array>" : "<dict>";
                char *type_end_str = (type == PLIST_OBJECT_TYPE_ARRAY) ? "</array>" : "</dict>";
                uint32_t type_start_size = (uint32_t)strlen(type_start_str);
                uint32_t type_end_size = (uint32_t)strlen(type_end_str);
                uint32_t size = type_start_size;
                int count = 1;
                
                while (size < ctx->xml.root_size - ((uintptr_t)start - (uintptr_t)ctx->xml.root_start) && count != 0) {
                    if (plist_compare(ctx, start + size, type_start_size, type_start_str) == 0) {
                        size += type_start_size;
                        count++;
                    } else if (plist_compare(ctx, start + size, type_end_size, type_end_str) == 0) {
                        size += type_end_size;
                        count--;
                    }
                    else {
                        size++;
                    }
                }
                return size;
            } break;
            
            case PLIST_OBJECT_TYPE_UTF8_STRING: {
                if ((object_end = plist_find(ctx, start, 0, "</string>")) == NULL) break;
                return (object_end + strlen("</string>")) - start;
            } break;

            case PLIST_OBJECT_TYPE_NUMBER: {
                if ((object_end = plist_find(ctx, start, 0, "</integer>")) == NULL) break;
                return (object_end + strlen("</integer>")) - start;
            } break;
            
            case PLIST_OBJECT_TYPE_FLOAT: {
                if ((object_end = plist_find(ctx, start, 0, "</real>")) == NULL) break;
                return (object_end + strlen("</real>")) - start;
            } break;

            case PLIST_OBJECT_TYPE_BOOL: {
                char *token_start = plist_find(ctx, start, 0, "<");
                if (token_start == NULL) break;

                if (plist_compare(ctx, token_start, strlen("<true/>"), "<true/>") == 0) { 
                    return strlen("<true/>");
                }

                if (plist_compare(ctx, token_start, strlen("<false/>"), "<false/>") == 0) {
                    return strlen("<false/>");
                }
            } break;

            case PLIST_OBJECT_TYPE_DATA: {
                char *self_closing_str = "<data/>";
                uint32_t self_closing_size = (uint32_t)strlen(self_closing_str);
                if (plist_compare(ctx, start, self_closing_size, self_closing_str) == 0) {
                    return self_closing_size;
                }

                if ((object_end = plist_find(ctx, start, 0, "</data>")) == NULL) break;
                return (object_end + strlen("</data>")) - start;
            } break;

            case PLIST_OBJECT_TYPE_DATE: {
                if ((object_end = plist_find(ctx, start, 0, "</date>")) == NULL) break;
                return (object_end + strlen("</date>")) - start;
            } break;

            default: break;
        }
        return 0;
    }
    return 0;
}

static plist_object_t *plist_parse_xml_string(plist_ctx_t *ctx, char *data, uint32_t size) {
    if (ctx == NULL || data == NULL || size == 0) return NULL;
    if (plist_compare(ctx, data, strlen("<string/>"), "<string/>") == 0) return plist_string_create("", 1, false);

    char *value_start = data + strlen("<string>");
    char *value_end = plist_find(ctx, value_start, 0, "</string>");
    if (value_end == NULL) return NULL;
    
    int value_len = (int)((uintptr_t)value_end - (uintptr_t)value_start);
    if (value_len >= 1) return plist_string_create(value_start, value_len, false);
    return plist_string_create("", 1, false);
}

static plist_object_t *plist_parse_xml_data(plist_ctx_t *ctx, char *data, uint32_t size) {
    if (ctx == NULL || data == NULL || size == 0) return NULL;
    if (plist_compare(ctx, data, strlen("<data/>"), "<data/>") == 0) return plist_data_create(NULL, 0);

    char *value_start = data + strlen("<data>");
    char *value_end = plist_find(ctx, value_start, 0, "</data>");
    if (value_end == NULL) return NULL;
    
    int value_len = (int)((uintptr_t)value_end - (uintptr_t)value_start);
    if (value_len >= 1) return plist_data_create(value_start, value_len);
    return plist_data_create(NULL, 0);
}

static plist_object_t *plist_parse_xml_number(plist_ctx_t *ctx, char *data, uint32_t size) {
    if (ctx == NULL || data == NULL || size == 0) return NULL;
    char *value_start = data + strlen("<integer>");
    char *value_end = plist_find(ctx, value_start, 0, "</integer>");
    if (value_end == NULL) return NULL;
    
    int value_len = (int)((uintptr_t)value_end - (uintptr_t)value_start) + 1;
    if (value_len > 32) return NULL;

    char buf[64] = {0};
    snprintf(buf, value_len, "%s", value_start);

    uint64_t val = (uint64_t)strtoull(buf, NULL, 0);
    if (val == ULLONG_MAX && errno == ERANGE) {
        return NULL;
    }
    return plist_number_create(val);
}

static plist_object_t *plist_parse_xml_float(plist_ctx_t *ctx, char *data, uint32_t size) {
    if (ctx == NULL || data == NULL || size == 0) return NULL;
    char *value_start = data + strlen("<real>");
    char *value_end = plist_find(ctx, value_start, 0, "</real>");
    if (value_end == NULL) return NULL;
    
    int value_len = (int)((uintptr_t)value_end - (uintptr_t)value_start) + 1;
    if (value_len > 32) return NULL;

    char buf[64] = {0};
    snprintf(buf, value_len, "%s", value_start);
    double val = (double)atof(buf);
    return plist_float_create(val);
}

static plist_object_t *plist_parse_xml_date(plist_ctx_t *ctx, char *data, uint32_t size) {
    if (ctx == NULL || data == NULL || size == 0) return NULL;
    char *value_start = data + strlen("<date>");
    char *value_end = plist_find(ctx, value_start, 0, "</date>");
    if (value_end == NULL) return NULL;

    int content_len = (int)((uintptr_t)value_end - (uintptr_t)value_start);
    if (content_len != 20) return NULL;

    struct tm time;
    memset(&time, 0, sizeof(time));
    strptime(value_start, "%Y-%m-%dT%H:%M:%SZ", &time);
    time_t unix = timegm(&time);
    return plist_date_create((double)unix - 978307200.0);
}

static plist_object_t *plist_parse_xml_bool(plist_ctx_t *ctx, char *data, uint32_t size) {
    if (ctx == NULL || data == NULL || size < 2) return NULL;
    return plist_bool_create(data[1] == 't');
}

static char *plist_skip_comments(plist_ctx_t *ctx, char *object_start)
{
    if (object_start[1] == '!') {
        while (object_start[1] == '!') {
            object_start = plist_find(ctx, object_start+1, 0, "<");
            if (object_start == NULL) {
                return NULL;
            }
        }
    }
    return object_start;
}

static plist_object_t *plist_parse_container_object(plist_ctx_t *ctx, char *object_start, uint32_t *object_size)
{
    plist_object_type_t object_type = plist_get_object_type(ctx, object_start);
    if (object_type == PLIST_OBJECT_TYPE_UNKNOWN) {
        return NULL;
    }

    *object_size = plist_get_object_size(ctx, object_start, object_type);
    if (*object_size == 0) {
        return NULL;
    }

    plist_object_t *object = NULL;
    switch (object_type) {
        case PLIST_OBJECT_TYPE_ARRAY:       object = plist_parse_xml_array (ctx, object_start, *object_size); break;
        case PLIST_OBJECT_TYPE_DICT:        object = plist_parse_xml_dict  (ctx, object_start, *object_size); break;
        case PLIST_OBJECT_TYPE_UTF8_STRING: object = plist_parse_xml_string(ctx, object_start, *object_size); break;
        case PLIST_OBJECT_TYPE_NUMBER:      object = plist_parse_xml_number(ctx, object_start, *object_size); break;
        case PLIST_OBJECT_TYPE_FLOAT:       object = plist_parse_xml_float (ctx, object_start, *object_size); break;
        case PLIST_OBJECT_TYPE_BOOL:        object = plist_parse_xml_bool  (ctx, object_start, *object_size); break;
        case PLIST_OBJECT_TYPE_DATA:        object = plist_parse_xml_data  (ctx, object_start, *object_size); break;
        case PLIST_OBJECT_TYPE_DATE:        object = plist_parse_xml_date  (ctx, object_start, *object_size); break;
        default: break;
    }

    return object;
}

static plist_object_t *plist_parse_xml_array(plist_ctx_t *ctx, char *data, uint32_t size) {
    plist_object_t *array = plist_array_create();
    if (plist_compare(ctx, data, strlen("<array/>"), "<array/>") == 0) return array;
    data += strlen("<array>");
    size -= strlen("<array>");
    bool is_valid = true;

    for (uint32_t i = 0; i < size; i++) {
        if (data[i]   != '<') continue; // Find next item that starts with <
        if (data[i+1] == '/') break;    // Stop parsing if item end </ is found
        char *object_start = &data[i];

        object_start = plist_skip_comments(ctx, object_start);
        if (object_start == NULL) {
            is_valid = false;
            break;
        }

        uint32_t object_size = 0;
        plist_object_t *object = plist_parse_container_object(ctx, object_start, &object_size);
        if (object == NULL) {
            is_valid = false;
            return NULL;
        }

        plist_array_append(array, object);
        plist_object_release(object);
        i += (object_size - 1);
    }

    if (!is_valid) {
        plist_object_release(array);
        return NULL;
    }
    return array;
}

static plist_object_t *plist_parse_xml_dict(plist_ctx_t *ctx, char *data, uint32_t size) {
    if (ctx == NULL || data == NULL || size == 0) return NULL;
    plist_object_t *dict = plist_dict_create();
    if (plist_compare(ctx, data, strlen("<dict/>"), "<dict/>") == 0) return dict;
    if (dict == NULL) return NULL;
    bool is_valid = true;

    for (uint32_t i = 0; i < size; i++) {
        if (plist_compare(ctx, data + i, strlen("<key>"), "<key>") != 0) continue;
        char *key_start = data + i + strlen("<key>");
        char *key_end = plist_find(ctx, key_start, 0, "</key>");
        if (key_end == NULL) {
            is_valid = false;
            break;
        }

        uint32_t key_len = (uint32_t)((uintptr_t)key_end - (uintptr_t)key_start);
        if (key_len == 0) {
            is_valid = false;
            break;
        }

        char *object_start = plist_find(ctx, key_end + strlen("</key>"), 0, "<");
        if (object_start == NULL) {
            is_valid = false;
            break;
        }

        object_start = plist_skip_comments(ctx, object_start);
        if (object_start == NULL) {
            is_valid = false;
            break;
        }

        uint32_t object_size = 0;
        plist_object_t *object = plist_parse_container_object(ctx, object_start, &object_size);
        if (object == NULL) {
            is_valid = false;
            return NULL;
        }

        plist_dict_add(dict, key_start, key_len, object);
        plist_object_release(object);
        i += (object_size - 1);
    }

    if (!is_valid) {
        plist_object_release(dict);
        return NULL;
    }
    return dict;
}

static plist_object_t *plist_parse_xml(plist_ctx_t *ctx) {
    char *plist_start = plist_find(ctx, ctx->data, 0, "<plist version=\"1.0\">");
    if (plist_start == NULL) return NULL;
    plist_start += strlen("<plist version=\"1.0\">");

    char *root_element_start = plist_find(ctx, plist_start, ctx->size - (plist_start - ctx->data), "<");
    if (root_element_start == NULL) return NULL;

    uint8_t root_element_type = 0;
    if (plist_compare(ctx, root_element_start, strlen("<dict>"), "<dict>") == 0) {
        root_element_type = PLIST_OBJECT_TYPE_DICT;
    }
    else if (plist_compare(ctx, root_element_start, strlen("<array>"), "<array>") == 0) {
        root_element_type = PLIST_OBJECT_TYPE_ARRAY;
    }
    else {
        return NULL;
    }

    char *plist_end = plist_find(ctx, ctx->data, 0, "</plist>");
    if (plist_end == NULL) return NULL;

    char *root_element_end_token = NULL;
    switch(root_element_type) {
        case PLIST_OBJECT_TYPE_DICT: {
            root_element_end_token = "</dict>";
        } break;

        case PLIST_OBJECT_TYPE_ARRAY: {
            root_element_end_token = "</array>";
        } break;
    }

    char *root_element_end = plist_find(ctx, plist_end-32, 32, root_element_end_token);
    if (root_element_end == NULL) return NULL;
    root_element_end += strlen(root_element_end_token);

    ctx->xml.root_start = root_element_start;
    ctx->xml.root_size = (uint32_t)(root_element_end - root_element_start);

    plist_object_t *root_object = NULL;
    switch(root_element_type) {
        case PLIST_OBJECT_TYPE_DICT: {
            root_object = plist_parse_xml_dict(ctx, ctx->xml.root_start, ctx->xml.root_size);
        } break;

        case PLIST_OBJECT_TYPE_ARRAY: {
            root_object = plist_parse_xml_array(ctx, ctx->xml.root_start, ctx->xml.root_size);
        } break;
    }
    return root_object;
}

static uint64_t plist_parse_binary_info(plist_ctx_t *ctx, uint64_t *offset, uint8_t info) {
    if (info != 0xf) return info;
    uint8_t marker = ctx->data[(*offset)++];
    uint64_t info_value = read_be((uint8_t *)ctx->data + *offset, 1 << (marker & 0xf));
    *offset += (1 << (marker & 0xf));
    return info_value;
}

static plist_object_t *plist_parse_binary_object(plist_ctx_t *ctx, uint64_t idx) {
    uint64_t offset = ctx->binary.offset_table[idx];
    uint8_t marker = ctx->data[offset++];
    uint8_t info = marker & 0xf;

    plist_object_type_t object_type = plist_get_object_type(ctx, (void *)((uintptr_t)marker));
    if (object_type == PLIST_OBJECT_TYPE_UNKNOWN) return NULL;
    plist_object_t *object = NULL;

    switch (object_type) {
        case PLIST_OBJECT_TYPE_ARRAY: {
            uint64_t len = plist_parse_binary_info(ctx, &offset, info);
            plist_object_t *array = plist_array_create();
            if (array == NULL) break;
            bool is_valid = true;

            for (uint64_t i = 0; i < len; i++) {
                uint64_t object_index = read_be((uint8_t *)ctx->data + offset, ctx->binary.reference);
                offset += ctx->binary.reference;

                plist_object_t *current_object = plist_parse_binary_object(ctx, object_index);
                if (current_object == NULL) {
                    is_valid = false;
                    break;
                }
                plist_array_append(array, current_object);
                plist_object_release(current_object);
            }

            if (!is_valid) plist_object_release(array);
            else object = array;
        } break;

        case PLIST_OBJECT_TYPE_DICT: {
            uint64_t key_count = plist_parse_binary_info(ctx, &offset, info);
            plist_object_t *dict = plist_dict_create();
            if (dict == NULL) break;
            bool is_valid = true;

            uint64_t *key_table = calloc(1, (key_count * sizeof(uint64_t)));
            if (key_table == NULL) {
                plist_object_release(dict);
                break;
            }

            for (uint64_t i = 0; i < key_count; i++) {
                key_table[i] = read_be((uint8_t *)ctx->data + offset, ctx->binary.reference);
                offset += ctx->binary.reference;
            }

            for (uint64_t i = 0; i < key_count; i++) {
                uint64_t value_index = read_be((uint8_t *)ctx->data + offset, ctx->binary.reference);
                offset += ctx->binary.reference;
                
                plist_object_t *key_object = plist_parse_binary_object(ctx, key_table[i]);
                if (key_object == NULL) {
                    is_valid = false;
                    break;
                }

                char *key = NULL;
                if (key_object->hdr.type != PLIST_OBJECT_TYPE_UTF8_STRING || (key = key_object->string.data) == NULL) {
                    plist_object_release(key_object);
                    is_valid = false;
                    break;
                }

                plist_object_t *current_object = plist_parse_binary_object(ctx, value_index);
                if (current_object == NULL) {
                    plist_object_release(key_object);
                    is_valid = false;
                    break;
                }

                plist_dict_add(dict, key, strlen(key), current_object);
                plist_object_release(current_object);
                plist_object_release(key_object);
            }

            free(key_table);
            if (!is_valid) plist_object_release(dict);
            else object = dict;
        } break;

        case PLIST_OBJECT_TYPE_UTF8_STRING: {
            int len = (int)plist_parse_binary_info(ctx, &offset, info);
            if (len <= 0) object = plist_string_create("", 1, false);
            else object = plist_string_create((char *)(ctx->data + offset), len, false);
        } break;

        case PLIST_OBJECT_TYPE_UTF16_STRING: {
            int len = (int)plist_parse_binary_info(ctx, &offset, info);
            if (len <= 0) object = plist_string_create("", 1, false);
            else object = plist_string_create((char *)(ctx->data + offset), len, true);
        } break;

        case PLIST_OBJECT_TYPE_DATA: {
            int len = (int)plist_parse_binary_info(ctx, &offset, info);
            if (len <= 0) object = plist_data_create(NULL, 0);
            else object = plist_data_create((void *)(ctx->data + offset), len);
        } break;

        case PLIST_OBJECT_TYPE_NUMBER: {
            int64_t value = (int64_t)read_be((uint8_t *)ctx->data + offset, 1 << info);
            object = plist_number_create(value);
        } break;

        case PLIST_OBJECT_TYPE_FLOAT: {
            uint8_t float_size = (1 << info);
            if (float_size == 4) {
                uint32_t u_value = (uint32_t)read_be((uint8_t *)ctx->data + offset, 4);
                float f_value = 0.0f;
                memcpy(&f_value, &u_value, 4);
                object = plist_float_create((double)f_value);
            } else if (float_size == 8 || float_size == 16) {
                uint64_t u_value = (uint64_t)read_be((uint8_t *)ctx->data + offset, 8);
                double f_value = 0.0f;
                memcpy(&f_value, &u_value, 8);
                object = plist_float_create(f_value);
            } else {
                object = plist_float_create((double)0.0);
            }
        } break;

        case PLIST_OBJECT_TYPE_BOOL: {
            object = plist_bool_create((marker == 0x9));
        } break;

        case PLIST_OBJECT_TYPE_DATE: {
            uint8_t timestamp_size = (1 << info);
            if (timestamp_size == 8) {
                uint64_t u_value = (uint64_t)read_be((uint8_t *)ctx->data + offset, 8);
                double f_value = 0.0f;
                memcpy(&f_value, &u_value, 8);
                object = plist_date_create(f_value);
            }
        } break;

        default: break;
    }
    return object;
}

static plist_object_t *plist_parse_binary(plist_ctx_t *ctx) {
    uint8_t *trailer = (uint8_t *)(ctx->data + ctx->size - 32);
    uint8_t offset_size = trailer[6];
    uint64_t object_count = read_be(trailer + 8, 8);
    uint64_t root_index = read_be(trailer + 16, 8);
    uint64_t table_offset = read_be(trailer + 24, 8);

    ctx->binary.reference = trailer[7];
    ctx->binary.offset_table = calloc(1, (object_count * sizeof(uint64_t)));
    if (ctx->binary.offset_table == NULL) return NULL;
    for (uint64_t i = 0; i < object_count; i++) {
        ctx->binary.offset_table[i] = read_be((uint8_t *)ctx->data + table_offset + (i * offset_size), offset_size);
    }

    plist_object_t *root = plist_parse_binary_object(ctx, root_index);
    free(ctx->binary.offset_table);
    ctx->binary.offset_table = NULL;
    return root;
}

static int plist_openstep_next_token(plist_ctx_t *ctx) {
    while (ctx->openstep.index < ctx->size) {
        char current = current_char(ctx);
        ctx->openstep.index++;

        switch (current) {
            case '\t' ... '\r':
            case ' ': continue;
            case '/': {
                if (ctx->openstep.index >= ctx->size) {
                    ctx->openstep.index--;
                    return 0;
                }

                switch (current_char(ctx)) {
                    case '/': {
                        ctx->openstep.index++;
                        while (ctx->openstep.index < ctx->size) {
                            if (current_char(ctx) == '\n' || current_char(ctx) == '\r') break;
                            ctx->openstep.index++;
                        }
                    } break;
                    case '*': {
                        ctx->openstep.index++;
                        while (ctx->openstep.index < ctx->size) {
                            current = current_char(ctx);
                            ctx->openstep.index++;

                            if (current == '*' && ctx->openstep.index < ctx->size) {
                                if (current_char(ctx) == '/') {
                                    ctx->openstep.index++;
                                    break;
                                }
                            }
                        }
                    } break;
                    default: {
                        ctx->openstep.index--;
                        return 0;
                    } break;
                }
            } break;
            default: {
                ctx->openstep.index--;
                return 0;
            } break;
        }
    }
    return -1;
}

static int plist_openstep_validate_char(char current) {
    if ((current >= 'a' && current <= 'z') ||
        (current >= 'A' && current <= 'Z') ||
        (current >= '0' && current <= '9')) return 0;

    switch (current) {
        case '$':
        case '/':
        case ':':
        case '.':
        case '-':
        case '_': return 0;
        default: return -1;
    }
}

static char *plist_parse_openstep_string(plist_ctx_t *ctx) {
    if (plist_openstep_next_token(ctx) != 0) return NULL;
    char current = current_char(ctx);
    bool quoted = (current == '\'' || current == '\"');
    if (quoted) ctx->openstep.index++;
    size_t len = 0;

    while (ctx->openstep.index < ctx->size) {
        if (quoted && current_char(ctx) == current) break;
        if (!quoted && plist_openstep_validate_char(current_char(ctx)) != 0) break;
        ctx->openstep.index++;
        len++;
    }

    if (ctx->size <= ctx->openstep.index || len == 0) return NULL;
    char *str = calloc(1, len+1);
    memcpy(str, &ctx->data[ctx->openstep.index-len], len);
    if (quoted) ctx->openstep.index++;
    return str;
}

static plist_object_t *plist_parse_openstep_data(plist_ctx_t *ctx) {
    char byte_str[ctx->size - ctx->openstep.index];
    bzero(byte_str, ctx->size - ctx->openstep.index);
    size_t len = 0;

    for (int i = ctx->openstep.index; i < ctx->size; i++) {
        if (ctx->data[i] == '>') break;
        if (isxdigit(ctx->data[i])) {
            byte_str[len++] = ctx->data[i];
        } else if (ctx->data[i] != ' ') {
            return NULL;
        }
    }

    ctx->openstep.index += len + 1;
    if (len == 0 || len % 2 != 0) return NULL;
    uint8_t bytes[len/2];
    bzero(bytes, len/2);

    for (int i = 0; i < len; i+=2) {
        char val[2] = {byte_str[i], byte_str[i+1]};
        bytes[i/2] = (uint8_t)strtol(val, NULL, 16);
    }
    return plist_data_create(bytes, len/2);
}

static plist_object_t *plist_parse_openstep_array(plist_ctx_t *ctx) {
    plist_object_t *array = plist_array_create();
    plist_object_t *entry = plist_parse_openstep_object(ctx);

    while (entry != NULL) {
        plist_array_append(array, entry);
        plist_object_release(entry);
        entry = NULL;

        if (plist_openstep_next_token(ctx) != 0) {
            plist_object_release(array);
            return NULL;
        }

        if (current_char(ctx) == ',') {
            ctx->openstep.index++;
            entry = plist_parse_openstep_object(ctx);
        }
    }

    if (plist_openstep_next_token(ctx) != 0 || current_char(ctx) != ')') {
        plist_object_release(array);
        return NULL;
    }

    ctx->openstep.index++;
    return array;
}

static plist_object_t *plist_parse_openstep_dict(plist_ctx_t *ctx) {
    char *key = plist_parse_openstep_string(ctx);
    if (key == NULL) return NULL;
    plist_object_t *dict = plist_dict_create();

    while (key != NULL) {
        if (plist_openstep_next_token(ctx) != 0) goto error;
        char current = current_char(ctx);
        plist_object_t *value = NULL;

        if (current == ';') {
            value = plist_string_create(key, strlen(key), false);
        } else if (current == '=') {
            ctx->openstep.index++;
            value = plist_parse_openstep_object(ctx);
        }

        if (value == NULL) goto error;
        plist_dict_add(dict, key, strlen(key), value);
        plist_object_release(value);
        free(key);
        key = NULL;
        
        if (plist_openstep_next_token(ctx) != 0) goto error;
        if (plist_openstep_validate_char(current_char(ctx)) == 0) {
            key = plist_parse_openstep_string(ctx);
        } else if (current_char(ctx) == ';') {
            ctx->openstep.index++;
            key = plist_parse_openstep_string(ctx);
        } else if (current_char(ctx) == '}') {
            ctx->openstep.index++;
            bool found_end = true;
            for (int i = ctx->openstep.index; i < ctx->size; i++) {
                if (ctx->data[i] == ';') {
                    found_end = false;
                    break;
                }
            }
            if (found_end) return dict;
        }
    }

    ctx->openstep.index++;
    return dict;

error:
    if (dict != NULL) plist_object_release(dict);
    if (key != NULL) free(key);
    return NULL;
}

static plist_object_t *plist_parse_openstep_object(plist_ctx_t *ctx) {
    if (plist_openstep_next_token(ctx) != 0) return NULL;
    char current = current_char(ctx);
    ctx->openstep.index++;

    switch (current) {
        case '{': return plist_parse_openstep_dict(ctx);
        case '(': return plist_parse_openstep_array(ctx);
        case '<': return plist_parse_openstep_data(ctx);
        case '\'':
        case '\"': {
            if (ctx->openstep.index <= ctx->size && current_char(ctx) == current) {
                ctx->openstep.index++;
                return plist_string_create("", 1, false);
            }

            ctx->openstep.index--;
            if (plist_openstep_validate_char(current) == 0) {
                return plist_parse_openstep_dict(ctx);
            } else {
                char *str = plist_parse_openstep_string(ctx);
                if (str == NULL) return NULL;
                plist_object_t *object = plist_string_create(str, strlen(str), false);
                free(str);
                return object;
            }
        }
        default: {
            ctx->openstep.index--;
            if (plist_openstep_validate_char(current) == 0) {
                if (ctx->openstep.index <= 1) {
                    return plist_parse_openstep_dict(ctx);
                } else {
                    char *str = plist_parse_openstep_string(ctx);
                    if (str == NULL) return NULL;
                    plist_object_t *object = plist_string_create(str, strlen(str), false);
                    free(str);
                    return object;
                }
            }
        }
    }
    return NULL;
}

static plist_object_t *plist_parse_openstep(plist_ctx_t *ctx) {
    if (ctx == NULL || ctx->data == NULL || ctx->size < 8) return NULL;
    ctx->openstep.index = 0;
    return plist_parse_openstep_object(ctx);
}

static plist_object_t *plist_parse(plist_ctx_t *ctx) {
    if (ctx == NULL || ctx->data == NULL || ctx->size <= 8) return NULL;
    switch (ctx->type) {
        case PLIST_TYPE_OPENSTEP: return plist_parse_openstep(ctx);
        case PLIST_TYPE_XML: return plist_parse_xml(ctx);
        case PLIST_TYPE_BINARY: return plist_parse_binary(ctx);
        default: break;
    }
    return NULL;
}

plist_object_t *plist_open(const char *path, void *data, uint32_t size) {
    if (path != NULL) {
        int fd = open(path, O_RDONLY);
        if (fd < 0) return NULL;

        struct stat st = {0};
        if (fstat(fd, &st) != 0 || st.st_size == 0) {
            close(fd);
            return NULL;
        }

        size = st.st_size;
        data = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
        close(fd);
        if (data == MAP_FAILED) return NULL;
    } else {
        if (data == NULL || size == 0) return NULL;
    }

    plist_type_t type = plist_get_type(data, size);
    if (type == PLIST_TYPE_UNKNOWN) {
        if (path != NULL) munmap(data, size);
        return NULL;
    }

    plist_ctx_t *ctx = calloc(1, sizeof(plist_ctx_t));
    ctx->mapped = (path != NULL);
    ctx->data = (char *)data;
    ctx->size = size;
    ctx->type = type;

    plist_object_t *plist_object = plist_parse(ctx);
    if (ctx->mapped) munmap(data, size);
    bzero(ctx, sizeof(plist_ctx_t));
    free(ctx);
    return plist_object;
}

void plist_close(plist_object_t *plist) {
    if (plist == NULL) return;
    plist_object_release(plist);
}

uint64_t plist_number_get_value_u64(plist_object_t *object)
{
    if (!plist_object_is_number(object)) return 0;
    return object->number.value.u64;
}

uint32_t plist_number_get_value_u32(plist_object_t *object)
{
    if (!plist_object_is_number(object)) return 0;
    return (uint32_t)object->number.value.u64;
}

uint16_t plist_number_get_value_u16(plist_object_t *object)
{
    if (!plist_object_is_number(object)) return 0;
    return (uint16_t)object->number.value.u64;
}

uint8_t plist_number_get_value_u8(plist_object_t *object)
{
    if (!plist_object_is_number(object)) return 0;
    return (uint8_t)object->number.value.u64;
}

int64_t plist_number_get_value_i64(plist_object_t *object)
{
    if (!plist_object_is_number(object)) return 0;
    return object->number.value.i64;
}

int32_t plist_number_get_value_i32(plist_object_t *object)
{
    if (!plist_object_is_number(object)) return 0;
    return (int32_t)object->number.value.i64;
}

int16_t plist_number_get_value_i16(plist_object_t *object)
{
    if (!plist_object_is_number(object)) return 0;
    return (int16_t)object->number.value.i64;
}

int8_t plist_number_get_value_i8(plist_object_t *object)
{
    if (!plist_object_is_number(object)) return 0;
    return (int8_t)object->number.value.i64;
}

double plist_float_get_value_f64(plist_object_t *object)
{
    if (!plist_object_is_float(object)) return 0;
    return object->floating.value.f64;
}

float plist_float_get_value_f32(plist_object_t *object)
{
    if (!plist_object_is_float(object)) return 0;
    return (float)object->floating.value.f64;
}

bool plist_bool_get_value(plist_object_t *object)
{
    if (!plist_object_is_bool(object)) return false;
    return object->boolean.value;
}

double plist_date_get_value(plist_object_t *object)
{
    if (!plist_object_is_date(object)) return false;
    return object->date.timestamp;
}

uint64_t plist_dict_get_u64(plist_object_t *dict, char *key)
{
    return plist_number_get_value_u64(plist_dict_get(dict, key));
}

uint32_t plist_dict_get_u32(plist_object_t *dict, char *key)
{
    return plist_number_get_value_u32(plist_dict_get(dict, key));
}

uint16_t plist_dict_get_u16(plist_object_t *dict, char *key)
{
    return plist_number_get_value_u16(plist_dict_get(dict, key));
}

uint8_t plist_dict_get_u8(plist_object_t *dict, char *key)
{
    return plist_number_get_value_u8(plist_dict_get(dict, key));
}

int64_t plist_dict_get_i64(plist_object_t *dict, char *key)
{
    return plist_number_get_value_i64(plist_dict_get(dict, key));
}

int32_t plist_dict_get_i32(plist_object_t *dict, char *key)
{
    return plist_number_get_value_i32(plist_dict_get(dict, key));
}

int16_t plist_dict_get_i16(plist_object_t *dict, char *key)
{
    return plist_number_get_value_i16(plist_dict_get(dict, key));
}

int8_t plist_dict_get_i8(plist_object_t *dict, char *key)
{
    return plist_number_get_value_i8(plist_dict_get(dict, key));
}

double plist_dict_get_f64(plist_object_t *dict, char *key)
{
    return plist_float_get_value_f64(plist_dict_get(dict, key));
}

float plist_dict_get_f32(plist_object_t *dict, char *key)
{
    return plist_float_get_value_f32(plist_dict_get(dict, key));
}

bool plist_dict_get_bool(plist_object_t *dict, char *key)
{
    return plist_bool_get_value(plist_dict_get(dict, key));
}

double plist_dict_get_date(plist_object_t *dict, char *key)
{
    return plist_date_get_value(plist_dict_get(dict, key));
}

plist_object_t *plist_dict_get_dict(plist_object_t *dict, char *key)
{
    plist_object_t *value = plist_dict_get(dict, key);
    return plist_object_is_dict(value) ? value : NULL;
}

plist_object_t *plist_dict_get_array(plist_object_t *dict, char *key)
{
    plist_object_t *value = plist_dict_get(dict, key);
    return plist_object_is_array(value) ? value : NULL;
}

uint64_t plist_array_get_u64(plist_object_t *array, uint16_t idx)
{
    return plist_number_get_value_u64(plist_array_get(array, idx));
}

uint32_t plist_array_get_u32(plist_object_t *array, uint16_t idx)
{
    return plist_number_get_value_u32(plist_array_get(array, idx));
}

uint16_t plist_array_get_u16(plist_object_t *array, uint16_t idx)
{
    return plist_number_get_value_u16(plist_array_get(array, idx));
}

uint8_t plist_array_get_u8(plist_object_t *array, uint16_t idx)
{
    return plist_number_get_value_u8(plist_array_get(array, idx));
}

int64_t plist_array_get_i64(plist_object_t *array, uint16_t idx)
{
    return plist_number_get_value_i64(plist_array_get(array, idx));
}

int32_t plist_array_get_i32(plist_object_t *array, uint16_t idx)
{
    return plist_number_get_value_i32(plist_array_get(array, idx));
}

int16_t plist_array_get_i16(plist_object_t *array, uint16_t idx)
{
    return plist_number_get_value_i16(plist_array_get(array, idx));
}

int8_t plist_array_get_i8(plist_object_t *array, uint16_t idx)
{
    return plist_number_get_value_i8(plist_array_get(array, idx));
}

double plist_array_get_f64(plist_object_t *array, uint16_t idx)
{
    return plist_float_get_value_f64(plist_array_get(array, idx));
}

float plist_array_get_f32(plist_object_t *array, uint16_t idx)
{
    return plist_float_get_value_f32(plist_array_get(array, idx));
}

bool plist_array_get_bool(plist_object_t *array, uint16_t idx)
{
    return plist_bool_get_value(plist_array_get(array, idx));
}

double plist_array_get_date(plist_object_t *array, uint16_t idx)
{
    return plist_date_get_value(plist_array_get(array, idx));
}

plist_object_t *plist_array_get_dict(plist_object_t *array, uint16_t idx)
{
    plist_object_t *value = plist_array_get(array, idx);
    return plist_object_is_dict(value) ? value : NULL;
}

plist_object_t *plist_array_get_array(plist_object_t *array, uint16_t idx)
{
    plist_object_t *value = plist_array_get(array, idx);
    return plist_object_is_array(value) ? value : NULL;
}

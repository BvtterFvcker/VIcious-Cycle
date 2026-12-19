/* The PE32+ image and import-library reader (cpp/pe), called by our C++.
   Plain C: nothing thrown crosses it. A parse hands back one result blob
   the caller decodes and frees; its layout is in cpp/pe/blob.h. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Status, the blob's first byte. */
enum {
    VICIOUS_PE_OK = 0,
    VICIOUS_PE_UNSUPPORTED = 1,
    VICIOUS_PE_MALFORMED = 2,
};

typedef struct {
    uint8_t* data;
    size_t len;
} vicious_pe_blob_t;

/* A whole image file / a whole .lib file. Never fails to return a blob. */
vicious_pe_blob_t vicious_pe_image_parse(const uint8_t* data, size_t len);
vicious_pe_blob_t vicious_pe_library_parse(const uint8_t* data, size_t len);
void vicious_pe_free(vicious_pe_blob_t blob);

/* The file offset backing `rva`, through `count` section records `stride`
   bytes apart, each holding u32 rva, virtual size, file offset, file size
   in a row from `first`. Returns 0 when nothing backs it. */
int vicious_pe_rva_to_file_offset(const void* first, size_t count, size_t stride, uint32_t rva, uint32_t* out);

/* The symbol-server key of a CodeView record into `out` (41 bytes room);
   returns its length. */
size_t vicious_pe_symbol_key(const uint8_t guid[16], uint32_t age, char* out);

/* Header field offsets in a raw image (layout.cpp); 0 when out of range. */
int vicious_pe_optional_header_offset(const uint8_t* data, size_t len, size_t* out);
int vicious_pe_file_header_offset(const uint8_t* data, size_t len, size_t* out);
int vicious_pe_data_directory_offset(const uint8_t* data, size_t len, size_t index, size_t* out);
int vicious_pe_read_u32(const uint8_t* data, size_t len, size_t at, uint32_t* out);

#ifdef __cplusplus
}
#endif

#include <getopt.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <cjson/cJSON.h>

#define FRU_AREA_OFFSET( x ) ( (size_t) ( x ) * 8 )

struct fru_header
{
	uint8_t format_version;
	uint8_t internal_use_offset;
	uint8_t chassis_offset;
	uint8_t board_offset;
	uint8_t product_offset;
	uint8_t multirecord_offset;
	uint8_t reserved;
	uint8_t checksum;
};

static uint8_t checksum (
	const uint8_t *data,
	size_t         len
) {
	uint8_t sum = 0;

	for ( size_t i = 0; i < len; i++ ) {
		sum += data[i];
	}

	return sum;
}

static void dump_hex (
	const uint8_t *data,
	size_t         len
) {
	for ( size_t i = 0; i < len; i++ ) {
		printf ( "%02x ", data[i] );
	}

	putchar ( '\n' );
}

/*
 * FRU string:
 *
 * bits 7:6 = type
 * bits 5:0 = length
 *
 * 00 = binary
 * 01 = BCD+
 * 10 = 6-bit ASCII
 * 11 = 8-bit ASCII
 */
static size_t print_fru_field (
	const uint8_t *data,
	size_t         remaining
) {
	if ( remaining == 0 ) {
		return 0;
	}

	uint8_t type = data[0] >> 6;
	size_t  len  = data[0] & 0x3f;

	if ( len + 1 > remaining ) {
		printf ( "INVALID FIELD: type_length=0x%02x, "
				 "length=%zu, remaining=%zu\n",
				 data[0], len, remaining );
		return 0;
	}

	printf ( "type=%u length=%zu: ", type, len );

	switch ( type ) {
		case 0 :
			printf ( "\tbinary: " );
			dump_hex ( data + 1, len );
			break;

		case 1 :
			printf ( "\tBCD+: " );
			for ( size_t i = 0; i < len; i++ ) {
				putchar ( data[1 + i] );
			}
			putchar ( '\n' );
			break;

		case 2 :
			printf ( "\t6-bit ASCII: " );

			/*
			 * FRU 6-bit ASCII packing.
			 * For diagnostic output, decode each byte
			 * as a sequence of 6-bit characters.
			 */
			uint32_t bits      = 0;
			unsigned bit_count = 0;

			for ( size_t i = 0; i < len; i++ ) {
				bits      |= (uint32_t) data[1 + i] << bit_count;
				bit_count += 8;

				while ( bit_count >= 6 ) {
					uint8_t c   = bits & 0x3f;
					bits      >>= 6;
					bit_count  -= 6;

					if ( c < 0x20 ) {
						c += 0x20;
					}

					putchar ( c );
				}
			}

			putchar ( '\n' );
			break;

		case 3 :
			printf ( "\tASCII: " );

			for ( size_t i = 0; i < len; i++ ) {
				uint8_t c = data[1 + i];

				if ( c >= 0x20 && c <= 0x7e ) {
					putchar ( c );
				} else {
					printf ( "\\x%02x", c );
				}
			}

			putchar ( '\n' );
			break;
	}

	return len + 1;
}

static int check_area_checksum (
	const char    *name,
	const uint8_t *data,
	size_t         area_len
) {
	if ( area_len == 0 ) {
		return -1;
	}

	uint8_t sum = checksum ( data, area_len );

	printf ( "\tchecksum: 0x%02x -> %s\n", data[area_len - 1], sum == 0 ? "OK" : "INVALID" );

	if ( sum != 0 ) {
		printf ( "\tchecksum sum = 0x%02x\n", sum );
		return -1;
	}

	(void) name;
	return 0;
}

static void fru_parse_chassis (
	const uint8_t *data,
	size_t         file_size,
	size_t         area_offset
) {
	if ( file_size < 2 ) {
		return;
	}

	uint8_t version      = data[0];
	uint8_t length_units = data[1];
	size_t  area_len     = FRU_AREA_OFFSET ( length_units );

	printf ( "\nChassis Info Area\n" );
	printf ( "\toffset:        0x%03zx\n", area_offset );
	printf ( "\tformat:        0x%02x\n", version );
	printf ( "\tlength:        %u units = %zu bytes\n", length_units, area_len );

	if ( area_len > file_size ) {
		printf ( "ERROR: area extends beyond file\n" );
		return;
	}

	if ( area_len < 4 ) {
		return;
	}

	printf ( "\tchassis type:  0x%02x\n", data[2] );

	size_t pos       = 3;
	size_t remaining = area_len - 4; /* checksum */

	printf ( "fields:\n" );

	for ( int field = 0; field < 2 && remaining; field++ ) {
		printf ( "\t[%u] ", field );

		size_t consumed = print_fru_field ( data + pos, remaining );

		if ( !consumed ) {
			break;
		}

		pos       += consumed;
		remaining -= consumed;
	}

	check_area_checksum ( "Chassis", data, area_len );
}

static void fru_parse_board (
	const uint8_t *data,
	size_t         file_size
) {
	if ( file_size < 5 ) {
		return;
	}

	uint8_t version      = data[0];
	uint8_t length_units = data[1];
	size_t  area_len     = FRU_AREA_OFFSET ( length_units );

	printf ( "\nBoard Info Area\n" );
	printf ( "\tformat:        0x%02x\n", version );
	printf ( "\tlength:        %u units = %zu bytes\n", length_units, area_len );

	if ( area_len > file_size ) {
		printf ( "ERROR: area extends beyond file\n" );
		return;
	}

	if ( area_len < 6 ) {
		return;
	}

	printf ( "\tlanguage:      0x%02x\n", data[2] );

	uint32_t mfg_minutes = ( (uint32_t) data[3] ) | ( (uint32_t) data[4] << 8 ) | ( (uint32_t) data[5] << 16 );

	printf ( "\tmfg date:      0x%06x (%u minutes since 1996-01-01)\n", mfg_minutes, mfg_minutes );

	size_t pos       = 6;
	size_t remaining = area_len - pos - 1;

	/*
	 * Board fields:
	 *
	 * 0 manufacturer
	 * 1 product name
	 * 2 serial number
	 * 3 part number
	 * 4 FRU file ID
	 * 5... custom fields
	 *
	 * 0xc1 = END OF FIELDS
	 */
	unsigned field = 0;

	printf ( "fields:\n" );

	while ( remaining ) {
		if ( data[pos] == 0xc1 ) {
			printf ( "\t[%u] END OF FIELDS (0xc1)\n", field );
			pos++;
			remaining--;
			break;
		}

		printf ( "\t[%u] ", field );

		size_t consumed = print_fru_field ( data + pos, remaining );

		if ( !consumed ) {
			break;
		}

		pos       += consumed;
		remaining -= consumed;
		field++;
	}

	check_area_checksum ( "Board", data, area_len );
}

static void fru_parse_product (
	const uint8_t *data,
	size_t         file_size
) {
	if ( file_size < 3 ) {
		return;
	}

	uint8_t version      = data[0];
	uint8_t length_units = data[1];
	size_t  area_len     = FRU_AREA_OFFSET ( length_units );

	printf ( "\nProduct Info Area\n" );
	printf ( "\tformat:        0x%02x\n", version );
	printf ( "\tlength:        %u units = %zu bytes\n", length_units, area_len );

	if ( area_len > file_size ) {
		printf ( "ERROR: area extends beyond file\n" );
		return;
	}

	if ( area_len < 4 ) {
		return;
	}

	printf ( "\tlanguage:      0x%02x\n", data[2] );

	size_t pos       = 3;
	size_t remaining = area_len - pos - 1;

	unsigned field = 0;

	printf ( "fields:\n" );

	while ( remaining ) {
		if ( data[pos] == 0xc1 ) {
			printf ( "\t[%u] END OF FIELDS (0xc1)\n", field );
			pos++;
			remaining--;
			break;
		}

		printf ( "\t[%u] ", field );

		size_t consumed = print_fru_field ( data + pos, remaining );

		if ( !consumed ) {
			break;
		}

		pos       += consumed;
		remaining -= consumed;
		field++;
	}

	check_area_checksum ( "Product", data, area_len );
}

static int read_file (
	const char *path,
	uint8_t   **data,
	size_t     *size
) {
	FILE *f = fopen ( path, "rb" );

	if ( !f ) {
		perror ( path );
		return -1;
	}

	if ( fseek ( f, 0, SEEK_END ) != 0 ) {
		perror ( "fseek" );
		fclose ( f );
		return -1;
	}

	long len = ftell ( f );

	if ( len < 0 ) {
		perror ( "ftell" );
		fclose ( f );
		return -1;
	}

	rewind ( f );

	*size = (size_t) len;
	*data = malloc ( *size );

	if ( !*data ) {
		perror ( "malloc" );
		fclose ( f );
		return -1;
	}

	if ( fread ( *data, 1, *size, f ) != *size ) {
		perror ( "fread" );
		free ( *data );
		fclose ( f );
		return -1;
	}

	fclose ( f );
	return 0;
}

int fru_data_from_path (
	/* dst */ struct fru_header *header,
	/* dst */ uint8_t          **file_data,
	/* dst */ size_t            *file_size,
	/* src */ const char        *path
) {
	uint8_t *data;
	size_t   size;

	if ( read_file ( path, &data, &size ) != 0 ) {
		return EXIT_FAILURE;
	}

	printf ( "\e[7mfile: %s, %zu bytes (0x%zx)\e[0m\n", path, size, size );

	if ( size < sizeof ( struct fru_header ) ) {
		fprintf ( stderr, "File too small for FRU header\n" );
		free ( data );
		return EXIT_FAILURE;
	}

	memcpy ( header, data, sizeof ( *header ) );

	*file_data = data;
	*file_size = size;

	return EXIT_SUCCESS;
}

int fru_print_from_struct (
	/* src */ const struct fru_header *header,
	/* src */ const uint8_t           *data,
	size_t                             size
) {
	printf ( "\nCommon Header\n" );
	printf ( "\tformat version:       0x%02x\n", header->format_version );
	printf ( "\tinternal use offset:  0x%02x -> 0x%03zx\n", header->internal_use_offset, FRU_AREA_OFFSET ( header->internal_use_offset ) );
	printf ( "\tchassis offset:       0x%02x -> 0x%03zx\n", header->chassis_offset, FRU_AREA_OFFSET ( header->chassis_offset ) );
	printf ( "\tboard offset:         0x%02x -> 0x%03zx\n", header->board_offset, FRU_AREA_OFFSET ( header->board_offset ) );
	printf ( "\tproduct offset:       0x%02x -> 0x%03zx\n", header->product_offset, FRU_AREA_OFFSET ( header->product_offset ) );
	printf ( "\tmultirecord offset:   0x%02x -> 0x%03zx\n", header->multirecord_offset, FRU_AREA_OFFSET ( header->multirecord_offset ) );
	printf ( "\treserved:             0x%02x\n", header->reserved );
	printf ( "\tchecksum:             0x%02x\n", header->checksum );

	printf ( "\theader checksum:      %s\n", checksum ( data, 8 ) == 0 ? "OK" : "INVALID" );

	size_t chassis_offset = FRU_AREA_OFFSET ( header->chassis_offset );

	size_t board_offset = FRU_AREA_OFFSET ( header->board_offset );

	size_t product_offset = FRU_AREA_OFFSET ( header->product_offset );

	if ( header->chassis_offset && chassis_offset < size ) {
		fru_parse_chassis ( data + chassis_offset, size - chassis_offset, chassis_offset );
	}

	if ( header->board_offset && board_offset < size ) {
		fru_parse_board ( data + board_offset, size - board_offset );
	}

	if ( header->product_offset && product_offset < size ) {
		fru_parse_product ( data + product_offset, size - product_offset );
	}

	printf ( "\nRaw dump\n" );
	dump_hex ( data, size );
	printf ( "\n" );

	return EXIT_SUCCESS;
}

#define FRU_FIELD_MAX_LEN 63
#define FRU_MAX_FIELDS    64
#define FRU_IMAGE_MIN     256
#define FRU_IMAGE_MAX     ( 255 * 8 )

enum
{
	CHASSIS_FIELD_PN = 0,
	CHASSIS_FIELD_SERIAL,
	CHASSIS_STD_FIELDS
};

enum
{
	BOARD_FIELD_MFG = 0,
	BOARD_FIELD_PNAME,
	BOARD_FIELD_SERIAL,
	BOARD_FIELD_PN,
	BOARD_FIELD_FILE,
	BOARD_STD_FIELDS
};

enum
{
	PRODUCT_FIELD_MFG = 0,
	PRODUCT_FIELD_PNAME,
	PRODUCT_FIELD_PN,
	PRODUCT_FIELD_VERSION,
	PRODUCT_FIELD_SERIAL,
	PRODUCT_FIELD_ATAG,
	PRODUCT_FIELD_FILE,
	PRODUCT_STD_FIELDS
};

struct fru_field_model
{
	uint8_t *raw;
	size_t   len;
};

struct fru_area_model
{
	int                    present;
	uint8_t                prefix[6];
	size_t                 prefix_len;
	struct fru_field_model fields[FRU_MAX_FIELDS];
	size_t                 field_count;
};

struct fru_model
{
	struct fru_area_model chassis;
	struct fru_area_model board;
	struct fru_area_model product;
};

struct fru_gen_args
{
	const char *input;
	const char *output;
	const char *from_json;
	int         date_unspec;

	const char *chassis_type;
	const char *chassis_pn;
	const char *chassis_serial;
	const char *board_mfg;
	const char *board_pname;
	const char *board_serial;
	const char *board_pn;
	const char *board_file;
	const char *board_date;
	const char *product_mfg;
	const char *product_name;
	const char *product_pn;
	const char *product_version;
	const char *product_serial;
	const char *product_atag;
	const char *product_file;

	const char *chassis_custom[FRU_MAX_FIELDS];
	const char *board_custom[FRU_MAX_FIELDS];
	const char *product_custom[FRU_MAX_FIELDS];
	size_t      chassis_custom_count;
	size_t      board_custom_count;
	size_t      product_custom_count;
};

static size_t finalize_area (
	uint8_t *area,
	size_t   used
) {
	size_t total = ( used + 1 + 7 ) & ~(size_t) 7;

	memset ( area + used, 0, total - used );

	area[1]         = (uint8_t) ( total / 8 );
	area[total - 1] = (uint8_t) ( -checksum ( area, total - 1 ) );

	return total;
}

static void fru_field_free (
	struct fru_field_model *field
) {
	free ( field->raw );
	field->raw = NULL;
	field->len = 0;
}

static void fru_area_free (
	struct fru_area_model *area
) {
	for ( size_t i = 0; i < area->field_count; i++ ) {
		fru_field_free ( &area->fields[i] );
	}

	area->field_count = 0;
}

static void fru_model_free (
	struct fru_model *model
) {
	fru_area_free ( &model->chassis );
	fru_area_free ( &model->board );
	fru_area_free ( &model->product );
}

static void fru_model_init (
	struct fru_model *model
) {
	memset ( model, 0, sizeof ( *model ) );

	model->chassis.present    = 1;
	model->chassis.prefix_len = 3;
	model->chassis.prefix[0]  = 0x01;
	model->chassis.prefix[2]  = 0x17;

	model->board.present    = 1;
	model->board.prefix_len = 6;
	model->board.prefix[0]  = 0x01;

	model->product.present    = 1;
	model->product.prefix_len = 3;
	model->product.prefix[0]  = 0x01;
}

static int fru_field_set_raw (
	struct fru_field_model *field,
	const uint8_t          *raw,
	size_t                  len
) {
	uint8_t *copy = malloc ( len ? len : 1 );

	if ( !copy ) {
		perror ( "malloc" );
		return -1;
	}

	memcpy ( copy, raw, len );

	free ( field->raw );
	field->raw = copy;
	field->len = len;

	return 0;
}

static int fru_field_set_text (
	struct fru_field_model *field,
	const char             *value
) {
	size_t   len = strlen ( value );
	uint8_t *raw = malloc ( len + 1 );

	if ( !raw ) {
		perror ( "malloc" );
		return -1;
	}

	raw[0] = (uint8_t) ( 0xc0 | len );
	memcpy ( raw + 1, value, len );

	free ( field->raw );
	field->raw = raw;
	field->len = len + 1;

	return 0;
}

static int fru_area_set_field (
	struct fru_area_model *area,
	size_t                 index,
	const char            *value
) {
	if ( index >= FRU_MAX_FIELDS ) {
		fprintf ( stderr, "too many fields (max %d)\n", FRU_MAX_FIELDS );
		return -1;
	}

	if ( strlen ( value ) > FRU_FIELD_MAX_LEN ) {
		fprintf ( stderr, "field value too long (max %d): %s\n", FRU_FIELD_MAX_LEN, value );
		return -1;
	}

	while ( area->field_count < index ) {
		if ( fru_field_set_raw ( &area->fields[area->field_count], (const uint8_t *) "\xc0", 1 ) ) {
			return -1;
		}

		area->field_count++;
	}

	if ( area->field_count == index ) {
		area->field_count++;
	}

	area->present = 1;

	return fru_field_set_text ( &area->fields[index], value );
}

static int fru_area_add_custom (
	struct fru_area_model *area,
	size_t                 std_fields,
	const char            *value
) {
	while ( area->field_count < std_fields ) {
		if ( fru_area_set_field ( area, area->field_count, "" ) ) {
			return -1;
		}
	}

	return fru_area_set_field ( area, area->field_count, value );
}

static size_t fru_area_encoded_size (
	const struct fru_area_model *area
) {
	size_t total = area->prefix_len + 1;

	for ( size_t i = 0; i < area->field_count; i++ ) {
		total += area->fields[i].len;
	}

	return ( total + 7 ) & ~(size_t) 7;
}

static size_t fru_area_encode (
	uint8_t                     *dst,
	const struct fru_area_model *area
) {
	memcpy ( dst, area->prefix, area->prefix_len );

	size_t pos = area->prefix_len;

	for ( size_t i = 0; i < area->field_count; i++ ) {
		memcpy ( dst + pos, area->fields[i].raw, area->fields[i].len );
		pos += area->fields[i].len;
	}

	dst[pos++] = 0xc1;

	return finalize_area ( dst, pos );
}

static int fru_model_write (
	const struct fru_model *model,
	const char             *path,
	size_t                  min_size
) {
	const struct fru_area_model *areas[3] = { &model->chassis, &model->board, &model->product };
	size_t                       needed   = sizeof ( struct fru_header );

	for ( int i = 0; i < 3; i++ ) {
		if ( areas[i]->present ) {
			needed += fru_area_encoded_size ( areas[i] );
		}
	}

	if ( needed > FRU_IMAGE_MAX ) {
		fprintf ( stderr, "FRU image too large (%zu bytes, max %d)\n", needed, FRU_IMAGE_MAX );
		return EXIT_FAILURE;
	}

	size_t   total = needed > min_size ? needed : min_size;
	uint8_t *image = calloc ( total, 1 );

	if ( !image ) {
		perror ( "calloc" );
		return EXIT_FAILURE;
	}

	struct fru_header *header = (struct fru_header *) image;

	header->format_version = 0x01;

	size_t off = sizeof ( struct fru_header );

	if ( model->chassis.present ) {
		header->chassis_offset = (uint8_t) ( off / 8 );
		off                   += fru_area_encode ( image + off, &model->chassis );
	}

	if ( model->board.present ) {
		header->board_offset = (uint8_t) ( off / 8 );
		off                 += fru_area_encode ( image + off, &model->board );
	}

	if ( model->product.present ) {
		header->product_offset = (uint8_t) ( off / 8 );
		off                   += fru_area_encode ( image + off, &model->product );
	}

	image[7] = (uint8_t) ( -checksum ( image, 7 ) );

	FILE *f = fopen ( path, "wb" );

	if ( !f ) {
		perror ( path );
		free ( image );
		return EXIT_FAILURE;
	}

	if ( fwrite ( image, 1, total, f ) != total ) {
		perror ( "fwrite" );
		fclose ( f );
		free ( image );
		return EXIT_FAILURE;
	}

	fclose ( f );

	printf ( "generated: %s, %zu bytes (chassis=0x%02x board=0x%02x product=0x%02x)\n",
			 path, total, header->chassis_offset, header->board_offset, header->product_offset );

	free ( image );

	return EXIT_SUCCESS;
}

static int fru_area_load (
	struct fru_area_model *area,
	const uint8_t         *data,
	size_t                 remaining
) {
	if ( remaining < area->prefix_len + 1 ) {
		return -1;
	}

	size_t area_len = (size_t) data[1] * 8;

	if ( area_len < area->prefix_len + 1 || area_len > remaining ) {
		return -1;
	}

	memcpy ( area->prefix, data, area->prefix_len );
	area->present = 1;

	size_t pos = area->prefix_len;
	size_t end = area_len - 1;

	while ( pos < end && area->field_count < FRU_MAX_FIELDS ) {
		uint8_t type_len = data[pos];

		if ( type_len == 0xc1 || type_len == 0x00 ) {
			break;
		}

		size_t field_len = (size_t) ( type_len & 0x3f ) + 1;

		if ( pos + field_len > end ) {
			break;
		}

		if ( fru_field_set_raw ( &area->fields[area->field_count], data + pos, field_len ) ) {
			return -1;
		}

		area->field_count++;
		pos += field_len;
	}

	return 0;
}

static int fru_model_load (
	struct fru_model *model,
	const uint8_t    *data,
	size_t            size
) {
	if ( size < sizeof ( struct fru_header ) ) {
		return -1;
	}

	struct fru_header header;
	memcpy ( &header, data, sizeof ( header ) );

	model->chassis.present = 0;
	model->board.present   = 0;
	model->product.present = 0;

	size_t chassis_offset = FRU_AREA_OFFSET ( header.chassis_offset );
	size_t board_offset   = FRU_AREA_OFFSET ( header.board_offset );
	size_t product_offset = FRU_AREA_OFFSET ( header.product_offset );

	if ( header.chassis_offset && chassis_offset < size ) {
		fru_area_load ( &model->chassis, data + chassis_offset, size - chassis_offset );
	}

	if ( header.board_offset && board_offset < size ) {
		fru_area_load ( &model->board, data + board_offset, size - board_offset );
	}

	if ( header.product_offset && product_offset < size ) {
		fru_area_load ( &model->product, data + product_offset, size - product_offset );
	}

	return 0;
}

static char *read_text_file (
	const char *path
) {
	FILE *f = fopen ( path, "rb" );

	if ( !f ) {
		perror ( path );
		return NULL;
	}

	if ( fseek ( f, 0, SEEK_END ) != 0 ) {
		perror ( "fseek" );
		fclose ( f );
		return NULL;
	}

	long len = ftell ( f );

	if ( len < 0 ) {
		perror ( "ftell" );
		fclose ( f );
		return NULL;
	}

	rewind ( f );

	char *text = malloc ( (size_t) len + 1 );

	if ( !text ) {
		perror ( "malloc" );
		fclose ( f );
		return NULL;
	}

	if ( fread ( text, 1, (size_t) len, f ) != (size_t) len ) {
		perror ( "fread" );
		free ( text );
		fclose ( f );
		return NULL;
	}

	text[len] = '\0';

	fclose ( f );

	return text;
}

static cJSON *json_object (
	cJSON      *root,
	const char *name
) {
	cJSON *item = cJSON_GetObjectItemCaseSensitive ( root, name );

	return cJSON_IsObject ( item ) ? item : NULL;
}

static const char *json_string (
	cJSON      *object,
	const char *name
) {
	cJSON *item = cJSON_GetObjectItemCaseSensitive ( object, name );

	return cJSON_IsString ( item ) ? item->valuestring : NULL;
}

static int json_int (
	cJSON      *object,
	const char *name,
	int        *value
) {
	cJSON *item = cJSON_GetObjectItemCaseSensitive ( object, name );

	if ( cJSON_IsNumber ( item ) ) {
		*value = item->valueint;
		return 0;
	}

	if ( cJSON_IsString ( item ) ) {
		char *end    = NULL;
		long  parsed = strtol ( item->valuestring, &end, 0 );

		if ( end && end != item->valuestring && *end == '\0' ) {
			*value = (int) parsed;
			return 0;
		}
	}

	return -1;
}

static int json_customs (
	struct fru_area_model *area,
	size_t                 std_fields,
	cJSON                 *object
) {
	cJSON *customs = cJSON_GetObjectItemCaseSensitive ( object, "custom" );

	if ( !cJSON_IsArray ( customs ) ) {
		return 0;
	}

	cJSON *item;

	cJSON_ArrayForEach ( item, customs ) {
		const char *value = NULL;

		if ( cJSON_IsString ( item ) ) {
			value = item->valuestring;
		} else if ( cJSON_IsObject ( item ) ) {
			value = json_string ( item, "data" );
		}

		if ( value && fru_area_add_custom ( area, std_fields, value ) ) {
			return -1;
		}
	}

	return 0;
}

static int fru_date_to_minutes (
	const char *text,
	uint32_t   *minutes
) {
	int day, month, year, hour = 0, minute = 0, second = 0;

	int parsed = sscanf ( text, "%d/%d/%d %d:%d:%d", &day, &month, &year, &hour, &minute, &second );

	if ( parsed < 3 ) {
		return -1;
	}

	struct tm date = { 0 };

	date.tm_mday  = day;
	date.tm_mon   = month - 1;
	date.tm_year  = year - 1900;
	date.tm_hour  = hour;
	date.tm_min   = minute;
	date.tm_sec   = second;
	date.tm_isdst = -1;

	struct tm epoch = { 0 };

	epoch.tm_mday  = 1;
	epoch.tm_mon   = 0;
	epoch.tm_year  = 96;
	epoch.tm_isdst = -1;

	time_t when = mktime ( &date );
	time_t base = mktime ( &epoch );

	if ( when == (time_t) -1 || base == (time_t) -1 ) {
		return -1;
	}

	long long value = (long long) ( when - base ) / 60;

	if ( value < 0 || value > 0xffffff ) {
		return -1;
	}

	*minutes = (uint32_t) value;

	return 0;
}

static void fru_area_set_date (
	struct fru_area_model *area,
	uint32_t               minutes
) {
	area->prefix[3] = (uint8_t) ( minutes & 0xff );
	area->prefix[4] = (uint8_t) ( ( minutes >> 8 ) & 0xff );
	area->prefix[5] = (uint8_t) ( ( minutes >> 16 ) & 0xff );
}

static int fru_model_apply_json (
	struct fru_model *model,
	const char       *path
) {
	char *text = read_text_file ( path );

	if ( !text ) {
		return -1;
	}

	cJSON *root = cJSON_Parse ( text );

	free ( text );

	if ( !root ) {
		fprintf ( stderr, "invalid JSON: %s\n", path );
		return -1;
	}

	int         rc = 0;
	const char *s;

	cJSON *chassis = json_object ( root, "chassis" );

	if ( chassis ) {
		int type;

		if ( json_int ( chassis, "type", &type ) == 0 ) {
			model->chassis.prefix[2] = (uint8_t) type;
		}

		if ( ( s = json_string ( chassis, "pn" ) ) ) {
			rc |= fru_area_set_field ( &model->chassis, CHASSIS_FIELD_PN, s );
		}

		if ( ( s = json_string ( chassis, "serial" ) ) ) {
			rc |= fru_area_set_field ( &model->chassis, CHASSIS_FIELD_SERIAL, s );
		}

		rc |= json_customs ( &model->chassis, CHASSIS_STD_FIELDS, chassis );
	}

	cJSON *board = json_object ( root, "board" );

	if ( board ) {
		int lang;

		if ( json_int ( board, "lang", &lang ) == 0 ) {
			model->board.prefix[2] = (uint8_t) lang;
		}

		if ( ( s = json_string ( board, "mfg" ) ) ) {
			rc |= fru_area_set_field ( &model->board, BOARD_FIELD_MFG, s );
		}

		if ( ( s = json_string ( board, "pname" ) ) ) {
			rc |= fru_area_set_field ( &model->board, BOARD_FIELD_PNAME, s );
		}

		if ( ( s = json_string ( board, "serial" ) ) ) {
			rc |= fru_area_set_field ( &model->board, BOARD_FIELD_SERIAL, s );
		}

		if ( ( s = json_string ( board, "pn" ) ) ) {
			rc |= fru_area_set_field ( &model->board, BOARD_FIELD_PN, s );
		}

		if ( ( s = json_string ( board, "file" ) ) ) {
			rc |= fru_area_set_field ( &model->board, BOARD_FIELD_FILE, s );
		}

		if ( ( s = json_string ( board, "date" ) ) ) {
			uint32_t minutes;

			if ( fru_date_to_minutes ( s, &minutes ) == 0 ) {
				fru_area_set_date ( &model->board, minutes );
			} else {
				fprintf ( stderr, "invalid board date: %s\n", s );
				rc = -1;
			}
		}

		rc |= json_customs ( &model->board, BOARD_STD_FIELDS, board );
	}

	cJSON *product = json_object ( root, "product" );

	if ( product ) {
		int lang;

		if ( json_int ( product, "lang", &lang ) == 0 ) {
			model->product.prefix[2] = (uint8_t) lang;
		}

		if ( ( s = json_string ( product, "mfg" ) ) ) {
			rc |= fru_area_set_field ( &model->product, PRODUCT_FIELD_MFG, s );
		}

		if ( ( s = json_string ( product, "pname" ) ) ) {
			rc |= fru_area_set_field ( &model->product, PRODUCT_FIELD_PNAME, s );
		}

		if ( ( s = json_string ( product, "pn" ) ) ) {
			rc |= fru_area_set_field ( &model->product, PRODUCT_FIELD_PN, s );
		}

		if ( ( s = json_string ( product, "ver" ) ) ) {
			rc |= fru_area_set_field ( &model->product, PRODUCT_FIELD_VERSION, s );
		}

		if ( ( s = json_string ( product, "serial" ) ) ) {
			rc |= fru_area_set_field ( &model->product, PRODUCT_FIELD_SERIAL, s );
		}

		if ( ( s = json_string ( product, "atag" ) ) ) {
			rc |= fru_area_set_field ( &model->product, PRODUCT_FIELD_ATAG, s );
		}

		if ( ( s = json_string ( product, "file" ) ) ) {
			rc |= fru_area_set_field ( &model->product, PRODUCT_FIELD_FILE, s );
		}

		rc |= json_customs ( &model->product, PRODUCT_STD_FIELDS, product );
	}

	cJSON_Delete ( root );

	return rc ? -1 : 0;
}

static int add_custom_arg (
	const char **list,
	size_t      *count,
	const char  *value
) {
	if ( *count >= FRU_MAX_FIELDS ) {
		fprintf ( stderr, "too many custom fields (max %d)\n", FRU_MAX_FIELDS );
		return -1;
	}

	list[(*count)++] = value;

	return 0;
}

static int fru_model_apply_args (
	struct fru_model          *model,
	const struct fru_gen_args *args
) {
	int         rc = 0;
	const char *s;

	if ( args->chassis_type ) {
		char         *end  = NULL;
		unsigned long type = strtoul ( args->chassis_type, &end, 0 );

		if ( !end || end == args->chassis_type || *end || type > 0xff ) {
			fprintf ( stderr, "invalid chassis type: %s\n", args->chassis_type );
			return -1;
		}

		model->chassis.prefix[2] = (uint8_t) type;
	}

	if ( ( s = args->chassis_pn ) ) {
		rc |= fru_area_set_field ( &model->chassis, CHASSIS_FIELD_PN, s );
	}

	if ( ( s = args->chassis_serial ) ) {
		rc |= fru_area_set_field ( &model->chassis, CHASSIS_FIELD_SERIAL, s );
	}

	for ( size_t i = 0; i < args->chassis_custom_count; i++ ) {
		rc |= fru_area_add_custom ( &model->chassis, CHASSIS_STD_FIELDS, args->chassis_custom[i] );
	}

	if ( ( s = args->board_mfg ) ) {
		rc |= fru_area_set_field ( &model->board, BOARD_FIELD_MFG, s );
	}

	if ( ( s = args->board_pname ) ) {
		rc |= fru_area_set_field ( &model->board, BOARD_FIELD_PNAME, s );
	}

	if ( ( s = args->board_serial ) ) {
		rc |= fru_area_set_field ( &model->board, BOARD_FIELD_SERIAL, s );
	}

	if ( ( s = args->board_pn ) ) {
		rc |= fru_area_set_field ( &model->board, BOARD_FIELD_PN, s );
	}

	if ( ( s = args->board_file ) ) {
		rc |= fru_area_set_field ( &model->board, BOARD_FIELD_FILE, s );
	}

	if ( args->date_unspec ) {
		fru_area_set_date ( &model->board, 0 );
	} else if ( ( s = args->board_date ) ) {
		uint32_t minutes;

		if ( fru_date_to_minutes ( s, &minutes ) ) {
			fprintf ( stderr, "invalid board date: %s\n", s );
			return -1;
		}

		fru_area_set_date ( &model->board, minutes );
	}

	for ( size_t i = 0; i < args->board_custom_count; i++ ) {
		rc |= fru_area_add_custom ( &model->board, BOARD_STD_FIELDS, args->board_custom[i] );
	}

	if ( ( s = args->product_mfg ) ) {
		rc |= fru_area_set_field ( &model->product, PRODUCT_FIELD_MFG, s );
	}

	if ( ( s = args->product_name ) ) {
		rc |= fru_area_set_field ( &model->product, PRODUCT_FIELD_PNAME, s );
	}

	if ( ( s = args->product_pn ) ) {
		rc |= fru_area_set_field ( &model->product, PRODUCT_FIELD_PN, s );
	}

	if ( ( s = args->product_version ) ) {
		rc |= fru_area_set_field ( &model->product, PRODUCT_FIELD_VERSION, s );
	}

	if ( ( s = args->product_serial ) ) {
		rc |= fru_area_set_field ( &model->product, PRODUCT_FIELD_SERIAL, s );
	}

	if ( ( s = args->product_atag ) ) {
		rc |= fru_area_set_field ( &model->product, PRODUCT_FIELD_ATAG, s );
	}

	if ( ( s = args->product_file ) ) {
		rc |= fru_area_set_field ( &model->product, PRODUCT_FIELD_FILE, s );
	}

	for ( size_t i = 0; i < args->product_custom_count; i++ ) {
		rc |= fru_area_add_custom ( &model->product, PRODUCT_STD_FIELDS, args->product_custom[i] );
	}

	return rc ? -1 : 0;
}

int main2 (
	int    argc,
	char **argv
) {
	const char *path = "fru.bin";

	if ( argc > 1 ) {
		path = argv[1];
	}

	return EXIT_SUCCESS;
}

static void print_usage (
	const char *prog
) {
	printf ( "usage: %s [options] <file>...\n", prog );
	printf ( "       %s -g -o <file> [field options | --from <json> | --input <fru>]\n", prog );
	printf ( "\noptions:\n" );
	printf ( "  -g, --gen                Generate or update FRU image\n" );
	printf ( "  -o, --output FILE        Output file (required with -g)\n" );
	printf ( "  -i, --input FILE         Existing FRU image to update\n" );
	printf ( "  -z, --from FILE          Load fields from a JSON template\n" );
	printf ( "  -t, --chassis-type N     Chassis type (default 0x17)\n" );
	printf ( "  -a, --chassis-pn STR     Chassis part number\n" );
	printf ( "  -c, --chassis-serial STR Chassis serial number\n" );
	printf ( "  -C, --chassis-custom STR Chassis custom field (repeatable)\n" );
	printf ( "  -m, --board-mfg STR      Board manufacturer\n" );
	printf ( "  -n, --board-pname STR    Board product name\n" );
	printf ( "  -d, --board-date DATE    Board date \"DD/MM/YYYY HH:MM:SS\"\n" );
	printf ( "  -u, --board-date-unspec  Leave board date unspecified\n" );
	printf ( "  -p, --board-pn STR       Board part number\n" );
	printf ( "  -s, --board-serial STR   Board serial number\n" );
	printf ( "  -f, --board-file STR     Board FRU file ID\n" );
	printf ( "  -B, --board-custom STR   Board custom field (repeatable)\n" );
	printf ( "  -G, --prod-mfg STR       Product manufacturer\n" );
	printf ( "  -N, --prod-name STR      Product name\n" );
	printf ( "  -M, --prod-modelpn STR   Product model / part number\n" );
	printf ( "  -V, --prod-version STR   Product version\n" );
	printf ( "  -S, --prod-serial STR    Product serial number\n" );
	printf ( "  -F, --prod-file STR      Product FRU file ID\n" );
	printf ( "  -A, --prod-atag STR      Product asset tag\n" );
	printf ( "  -P, --prod-custom STR    Product custom field (repeatable)\n" );
	printf ( "  -v, --verbose            Enable verbose mode\n" );
	printf ( "  -h, --help               Show this help\n" );
}

int main (
	int   argc,
	char *argv[]
) {
	int opt;

	int verbose     = 0;
	int gen         = 0;
	int fields_used = 0;

	struct fru_gen_args args = { 0 };

	static struct option long_options[] = {
		{ "gen",               no_argument,       0, 'g' },
		{ "verbose",           no_argument,       0, 'v' },
		{ "output",            required_argument, 0, 'o' },
		{ "input",             required_argument, 0, 'i' },
		{ "from",              required_argument, 0, 'z' },
		{ "chassis-type",      required_argument, 0, 't' },
		{ "chassis-pn",        required_argument, 0, 'a' },
		{ "chassis-serial",    required_argument, 0, 'c' },
		{ "chassis-custom",    required_argument, 0, 'C' },
		{ "board-mfg",         required_argument, 0, 'm' },
		{ "board-pname",       required_argument, 0, 'n' },
		{ "board-date",        required_argument, 0, 'd' },
		{ "board-date-unspec", no_argument,       0, 'u' },
		{ "board-pn",          required_argument, 0, 'p' },
		{ "board-serial",      required_argument, 0, 's' },
		{ "board-file",        required_argument, 0, 'f' },
		{ "board-custom",      required_argument, 0, 'B' },
		{ "prod-mfg",          required_argument, 0, 'G' },
		{ "prod-name",         required_argument, 0, 'N' },
		{ "prod-modelpn",      required_argument, 0, 'M' },
		{ "prod-version",      required_argument, 0, 'V' },
		{ "prod-serial",       required_argument, 0, 'S' },
		{ "prod-file",         required_argument, 0, 'F' },
		{ "prod-atag",         required_argument, 0, 'A' },
		{ "prod-custom",       required_argument, 0, 'P' },
		{ "help",              no_argument,       0, 'h' },
		{ 0,                   0,                 0, 0   },
	};

	while ( ( opt = getopt_long ( argc, argv, "gvo:i:z:t:a:c:C:m:n:d:up:s:f:B:G:N:M:V:S:F:A:P:h", long_options, NULL ) ) != -1 ) {
		switch ( opt ) {
			case 'v' :
			{
				verbose++;
				break;
			}

			case 'g' :
			{
				gen = 1;
				break;
			}

			case 'o' :
			{
				args.output = optarg;
				break;
			}

			case 'i' :
			{
				args.input = optarg;
				break;
			}

			case 'z' :
			{
				args.from_json = optarg;
				break;
			}

			case 't' :
			{
				args.chassis_type = optarg;
				fields_used       = 1;
				break;
			}

			case 'a' :
			{
				args.chassis_pn = optarg;
				fields_used     = 1;
				break;
			}

			case 'c' :
			{
				args.chassis_serial = optarg;
				fields_used         = 1;
				break;
			}

			case 'C' :
			{
				if ( add_custom_arg ( args.chassis_custom, &args.chassis_custom_count, optarg ) ) {
					return EXIT_FAILURE;
				}

				fields_used = 1;
				break;
			}

			case 'm' :
			{
				args.board_mfg = optarg;
				fields_used    = 1;
				break;
			}

			case 'n' :
			{
				args.board_pname = optarg;
				fields_used      = 1;
				break;
			}

			case 'd' :
			{
				args.board_date = optarg;
				fields_used     = 1;
				break;
			}

			case 'u' :
			{
				args.date_unspec = 1;
				fields_used      = 1;
				break;
			}

			case 'p' :
			{
				args.board_pn = optarg;
				fields_used   = 1;
				break;
			}

			case 's' :
			{
				args.board_serial = optarg;
				fields_used       = 1;
				break;
			}

			case 'f' :
			{
				args.board_file = optarg;
				fields_used     = 1;
				break;
			}

			case 'B' :
			{
				if ( add_custom_arg ( args.board_custom, &args.board_custom_count, optarg ) ) {
					return EXIT_FAILURE;
				}

				fields_used = 1;
				break;
			}

			case 'G' :
			{
				args.product_mfg = optarg;
				fields_used      = 1;
				break;
			}

			case 'N' :
			{
				args.product_name = optarg;
				fields_used       = 1;
				break;
			}

			case 'M' :
			{
				args.product_pn = optarg;
				fields_used     = 1;
				break;
			}

			case 'V' :
			{
				args.product_version = optarg;
				fields_used          = 1;
				break;
			}

			case 'S' :
			{
				args.product_serial = optarg;
				fields_used         = 1;
				break;
			}

			case 'F' :
			{
				args.product_file = optarg;
				fields_used       = 1;
				break;
			}

			case 'A' :
			{
				args.product_atag = optarg;
				fields_used       = 1;
				break;
			}

			case 'P' :
			{
				if ( add_custom_arg ( args.product_custom, &args.product_custom_count, optarg ) ) {
					return EXIT_FAILURE;
				}

				fields_used = 1;
				break;
			}

			case 'h' :
			{
				print_usage ( argv[0] );
				return EXIT_SUCCESS;
			}

			case '?' :
			{
				if ( optopt ) {
					fprintf ( stderr, "Unknown option: -%c\n", optopt );
				} else {
					fprintf ( stderr, "Unknown option: %s\n", argv[optind - 1] );
				}

				return EXIT_FAILURE;
			}
		}
	}

	if ( gen ) {
		if ( !args.output ) {
			fprintf ( stderr, "-g/--gen requires -o/--output <file>\n" );
			return EXIT_FAILURE;
		}

		struct fru_model model;

		fru_model_init ( &model );

		size_t min_size = FRU_IMAGE_MIN;

		if ( args.input ) {
			uint8_t *data;
			size_t   size;

			if ( read_file ( args.input, &data, &size ) != 0 ) {
				fru_model_free ( &model );
				return EXIT_FAILURE;
			}

			if ( fru_model_load ( &model, data, size ) != 0 ) {
				fprintf ( stderr, "invalid FRU image: %s\n", args.input );
				free ( data );
				fru_model_free ( &model );
				return EXIT_FAILURE;
			}

			min_size = size;
			free ( data );
		}

		if ( args.from_json && fru_model_apply_json ( &model, args.from_json ) != 0 ) {
			fru_model_free ( &model );
			return EXIT_FAILURE;
		}

		if ( fru_model_apply_args ( &model, &args ) != 0 ) {
			fru_model_free ( &model );
			return EXIT_FAILURE;
		}

		int rc = fru_model_write ( &model, args.output, min_size );

		fru_model_free ( &model );

		(void) verbose;

		return rc;
	}

	if ( args.output || args.input || args.from_json || fields_used ) {
		fprintf ( stderr, "-o/-i/--from and field options require -g/--gen\n" );
		return EXIT_FAILURE;
	}

	/* positional args ; */
	if ( optind < argc ) {
		for ( int i = optind; i < argc; i++ ) {
			struct fru_header header = { 0 };
			uint8_t          *data   = NULL;
			size_t            size   = 0;

			if ( fru_data_from_path ( &header, &data, &size, argv[i] ) == EXIT_SUCCESS ) {
				fru_print_from_struct ( &header, data, size );
				free ( data );
			}
		}
	}

	(void) verbose;

	return EXIT_SUCCESS;
}

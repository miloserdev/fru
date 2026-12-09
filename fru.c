#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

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

int main (
	int   argc,
	char *argv[]
) {
	int opt;

	int verbose = 0;
	/* int count   = 1; */

	while ( ( opt = getopt ( argc, argv, "v:h" ) ) != -1 ) {
		switch ( opt ) {
			case 'v' :
			{
				verbose++;
				break;
			}

				/*
			case 'n' :
			{
				count = atoi ( optarg );
				break;
			}
				*/

			case 'h' :
			{
				printf ( "usage: %s [options] <file>\n", argv[0] );
				printf ( "\noptions:\n" );
				printf ( "  -v    Enable verbose mode\n" );
				printf ( "  -h    Show this help\n" );
				return EXIT_SUCCESS;
			}

			case '?' :
			{
				fprintf ( stderr, "Unknown option: -%c\n", optopt );
				return EXIT_FAILURE;
			}
		}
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

	/*
	printf ( "verbose: %d\n", verbose );
	printf ( "count: %d\n", count );
	*/

	return EXIT_SUCCESS;
}

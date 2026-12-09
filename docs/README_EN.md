![demo](/docs/demo.png)

# FRU Parser / Generator

**English** | [简体中文](/docs/README_CN.md)

A small C tool for IPMI Platform Management FRU Information: it parses FRU
EEPROM images (such as `fru.bin`), verifies checksums, decodes fields, and can
generate or update images from the command line, a JSON template, or an existing
image.

## Features

- Parses the common header and the Chassis, Board and Product info areas.
- Verifies the header and per-area checksums.
- Decodes binary, BCD+, 6-bit ASCII and 8-bit ASCII fields.
- Generates FRU images with frugen-style field options:
  `--chassis-pn`, `--board-serial`, `--prod-version`, repeatable custom fields, etc.
- Loads all fields from a JSON template (via cJSON).
- Updates an existing image: only the fields you pass are changed, the rest are
  kept byte-for-byte.
- Computes area lengths and checksums automatically.

## Build

Requires a C compiler and cJSON (`pkg-config libcjson`).

```sh
make
```

## Usage

```sh
# Parse and dump an existing image
./fru fru.bin

# Generate from command-line fields
./fru -g -o out.bin \
  --chassis-pn CHASSIS_PN --chassis-serial CHASSIS_SERIAL \
  --board-mfg mlsd --board-serial BOARD_SERIAL \
  --prod-version 1.0 --prod-serial PROD_SERIAL

# Generate from a JSON template
./fru -g -o out.bin --from template.json

# Update an existing image, keeping untouched fields
./fru -g -i fru.bin -o out.bin --prod-version 2.0

# Build a ready-made example image
make example
```

Run `./fru -h` for the full option list. JSON templates use `chassis`, `board`
and `product` sections with `pn`, `serial`, `mfg`, `pname`, `ver`, `atag`,
`file`, `lang`, `date` and `custom[]` keys.

## Limitations

- Internal Use and Multirecord areas are not generated or preserved on update.
- New values are written as 8-bit ASCII; existing raw fields are preserved as-is
  when updating.

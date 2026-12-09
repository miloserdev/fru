![demo](/docs/demo.png)

# FRU 解析 / 生成工具

[English](/docs/README_EN.md) | **简体中文**

用于 IPMI Platform Management FRU Information 的小型 C 工具：解析 FRU EEPROM
镜像（如 `fru.bin`）、校验校验和、解码字段，并可从命令行、JSON 模板或已有镜像
生成或更新 FRU 镜像。

## 功能

- 解析公共头（Common Header）以及 Chassis、Board、Product 信息区。
- 校验头部校验和各区域校验和。
- 解码 binary、BCD+、6-bit ASCII 和 8-bit ASCII 字段。
- 使用 frugen 风格的字段选项生成镜像：
  `--chassis-pn`、`--board-serial`、`--prod-version`、可重复的自定义字段等。
- 通过 JSON 模板（cJSON）加载全部字段。
- 更新已有镜像：只修改传入的字段，其余字段按字节原样保留。
- 自动计算区域长度和校验和。

## 构建

需要 C 编译器和 cJSON（`pkg-config libcjson`）。

```sh
make
```

## 用法

```sh
# 解析并输出已有镜像
./fru fru.bin

# 使用命令行字段生成
./fru -g -o out.bin \
  --chassis-pn CHASSIS_PN --chassis-serial CHASSIS_SERIAL \
  --board-mfg mlsd --board-serial BOARD_SERIAL \
  --prod-version 1.0 --prod-serial PROD_SERIAL

# 使用 JSON 模板生成
./fru -g -o out.bin --from template.json

# 更新已有镜像，未传入的字段保持不变
./fru -g -i fru.bin -o out.bin --prod-version 2.0

# 生成示例镜像
make example
```

完整选项请运行 `./fru -h`。JSON 模板包含 `chassis`、`board`、`product` 三个
区段，支持 `pn`、`serial`、`mfg`、`pname`、`ver`、`atag`、`file`、`lang`、
`date` 和 `custom[]` 键。

## 限制

- 不生成也不保留 Internal Use 和 Multirecord 区域。
- 新写入的值使用 8-bit ASCII；更新时已有原始字段按原样保留。

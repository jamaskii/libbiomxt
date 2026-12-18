# libbiomxt

BioMXt (.bmxt): High-performance 2D matrix block-compression for bioinformatics. Efficiently handles billion-scale data and beyond with elite random-read speeds and minimal resource footprint.

专为生信设计的 2D 矩阵分块压缩格式核心库。支持超过十亿级数据，通过高效缓存机制实现极低开销下的优越随机读取性能。

This repository contains the core static library (`libbiomxt`). The command-line tool lives in [biomxt-cli](https://github.com/jamaskii/biomxt-cli).

本仓库为 BioMXt 的核心静态库（`libbiomxt`），命令行工具在 [biomxt-cli](https://github.com/jamaskii/biomxt-cli)。

## Build 构建

需要 CMake >= 3.15 和支持 C++17 的编译器；zstd 会由 CMake 自动拉取。

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

产物位于 `build/lib/`（Linux/macOS 为 `liblibbiomxt.a`，Windows 为 `libbiomxt.lib`）。

## Usage 使用

支持的压缩算法（通过 `csv_to_bmxt` 的 `algo` 参数选择）：

- `zstd`（默认）：Zstandard，压缩率与速度均衡
- `gzip`：zlib 实现，标准 gzip 流，块之间相互独立
- `lz4`：LZ4 原始块格式，解压速度优先

第三方依赖（zstd v1.5.5、zlib v1.3.1、lz4 v1.10.0）均由 CMake FetchContent 自动获取。

将本仓库作为子目录或通过 FetchContent 引入：

```cmake
include(FetchContent)
FetchContent_Declare(
    libbiomxt
    GIT_REPOSITORY https://github.com/jamaskii/libbiomxt.git
    GIT_TAG main
)
FetchContent_MakeAvailable(libbiomxt)

target_link_libraries(your_target PRIVATE libbiomxt)
```

主要公共头文件（均在 `include/biomxt/` 下）：

- `biomxt/biomxt_file.hpp`：读写 `.bmxt` 文件（按行列读取、随机访问等）
- `biomxt/biomxt_converter.hpp`：CSV/TSV 与 `.bmxt` 互转
- `biomxt/utils/compress_block.hpp`：块压缩/解压（zstd / gzip / lz4）底层封装
- `biomxt/utils/csv_parser.hpp`：CSV 行解析工具
- `biomxt/utils/true_string.hpp`：字符串宽度/编码处理工具
- `biomxt/struct/`：文件头、索引项、数据类型等结构定义
- `biomxt/cache/`：块缓存相关实现

## Tests 测试

`tests/` 下为独立的测试程序（未接入 CMake），可按需手动编译：

- `test_csv.cpp`：CSV 解析测试
- `test_conv.cpp`：CSV -> `.bmxt` 转换测试
- `test_compress.cpp`：压缩块往返与错误处理测试
- `test_cache.cpp`：块缓存性能测试

#!/bin/bash
# STM32 一键编译脚本 (Bash，适用于 WSL / Git Bash)
# 在项目根目录（含 CMakeLists.txt、CMakePresets.json）下执行
#
# 命令示例：
#   ./run.sh                    # Release 构建，-j16
#   ./run.sh Release            # 同上，显式指定 Release
#   ./run.sh Debug              # Debug 构建
#   ./run.sh --clean            # 先删除 build/Release 再配置+编译（会删掉该目录下所有 elf/bin/hex 等，不是只删 elf）
#   ./run.sh Debug --clean      # 先删除 build/Debug 再配置+编译
#   ./run.sh -j 8               # 并行数 8
#   ./run.sh Release --clean -j 8

set -e
CONFIG="Release"
JOBS=16
CLEAN=""
for arg in "$@"; do
  case "$arg" in
    Release|Debug) CONFIG="$arg" ;;
    --clean)       CLEAN=1 ;;
    -j*)           JOBS="${arg#-j}" ;;
  esac
done

# 项目根目录：脚本所在目录
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]:-$0}")" && pwd)"
cd "$SCRIPT_DIR"

if [[ ! -f CMakeLists.txt || ! -f CMakePresets.json ]]; then
  echo "Error: 请在项目根目录执行本脚本（需包含 CMakeLists.txt 与 CMakePresets.json）"
  exit 1
fi

BUILD_DIR="build/$CONFIG"

# 可选：清理该配置的构建目录
if [[ -n "$CLEAN" && -d "$BUILD_DIR" ]]; then
  echo "清理: $BUILD_DIR"
  rm -rf "$BUILD_DIR"
fi

# 配置
echo "配置: cmake --preset $CONFIG"
cmake --preset "$CONFIG"

# 编译
echo "编译: cmake --build $BUILD_DIR -j $JOBS"
cmake --build "$BUILD_DIR" -- -j "$JOBS"

# 修正 compile_commands.json 路径（/x/ -> X:/），便于 Windows 下 clangd/IDE 使用
CC_JSON="$BUILD_DIR/compile_commands.json"
if [[ -f "$CC_JSON" ]]; then
  sed -i.bak \
    -e 's|"/c/|"C:/|g' -e 's|"/d/|"D:/|g' -e 's|"/e/|"E:/|g' -e 's|"/f/|"F:/|g' \
    -e 's|"/g/|"G:/|g' -e 's|"/h/|"H:/|g' -e 's|"/i/|"I:/|g' -e 's|"/j/|"J:/|g' \
    -e 's|"/k/|"K:/|g' -e 's|"/l/|"L:/|g' -e 's|"/m/|"M:/|g' -e 's|"/n/|"N:/|g' \
    -e 's|"/o/|"O:/|g' -e 's|"/p/|"P:/|g' -e 's|"/q/|"Q:/|g' -e 's|"/r/|"R:/|g' \
    -e 's|"/s/|"S:/|g' -e 's|"/t/|"T:/|g' -e 's|"/u/|"U:/|g' -e 's|"/v/|"V:/|g' \
    -e 's|"/w/|"W:/|g' -e 's|"/x/|"X:/|g' -e 's|"/y/|"Y:/|g' -e 's|"/z/|"Z:/|g' \
    "$CC_JSON"
  rm -f "$CC_JSON.bak"
  echo "已更新 compile_commands.json 路径格式"
fi

# 查找 .elf（构建目录下通常只有一个；用 glob 避免 Windows/Git Bash 下 find 行为差异）
ELF_PATH=""
for f in "$BUILD_DIR"/*.elf; do
  [[ -f "$f" ]] && ELF_PATH="$f" && break
done
if [[ -z "$ELF_PATH" ]]; then
  echo "Error: 未找到 .elf 文件 (目录: $BUILD_DIR)"
  exit 1
fi
ELF_NAME=$(basename "$ELF_PATH")
BASE_NAME="${ELF_NAME%.elf}"
BIN_PATH="$BUILD_DIR/$BASE_NAME.bin"
HEX_PATH="$BUILD_DIR/$BASE_NAME.hex"

# 生成 .bin 和 .hex
arm-none-eabi-objcopy -O binary "$ELF_PATH" "$BIN_PATH"
arm-none-eabi-objcopy -O ihex "$ELF_PATH" "$HEX_PATH"

[[ -f "$BIN_PATH" ]] || { echo "Error: 未生成 .bin"; exit 1; }
[[ -f "$HEX_PATH" ]] || { echo "Error: 未生成 .hex"; exit 1; }

# 输出信息
echo ""
echo "ELF 大小:"
arm-none-eabi-size "$ELF_PATH"
echo "Binary: $BIN_PATH"
echo "HEX:    $HEX_PATH"
echo ""
echo "编译完成. 烧录示例（取消注释后使用）:"
echo "  openocd -f interface/cmsis-dap.cfg -f target/stm32f4x.cfg -c \"program $HEX_PATH verify reset exit\""

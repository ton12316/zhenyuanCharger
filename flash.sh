#!/bin/bash
# STM32 烧录 / 擦除脚本，需安装 OpenOCD。拷到任意 STM32 项目根目录即可用。
#
# 常用命令（在项目根目录执行）：
#
#   ./flash.sh              用 DAP 烧录（自动找 build/Release 里的 .hex）
#   ./flash.sh stlink       用 ST-Link 烧录
#   ./flash.sh --clean      擦除芯片里整片 Flash 的程序（不烧录）
#   ./flash.sh --build      先编译再烧录
#   ./flash.sh --retry 5    失败时自动重试 5 次（默认 3 次）
#
# 适配器（可选，写最后或中间都行）：
#   dap      DAP 下载器（默认）
#   stlink   ST-Link
#
# 其它选项：
#   --clean           只擦除芯片程序，不烧录
#   --build [Release|Debug]  烧录前先执行 run.sh 编译（默认 Release）
#   --hex <文件>       指定要烧录的 .hex
#   --elf <文件>       指定要烧录的 .elf
#   --target <名字>    芯片型号对应的 OpenOCD 目标（同时影响烧录和擦除），如 stm32f4x、stm32f1x、stm32f7x、stm32h7x、stm32l4x（默认 stm32f4x）
#   --retry <次数>     失败时自动重试次数（默认 3）
#   --loop             烧录成功后循环测试（一直重复烧录）
#   --no-reset        烧录时不执行 reset（某些板子需要）
#   --hard-reset       使用硬复位（通过 NRST 引脚）
#   --speed <kHz>      SWD 时钟速度（默认 1000）
#
# 示例：
#   ./flash.sh --clean
#   ./flash.sh --build
#   ./flash.sh --hex build/Release/LED.hex dap
#   ./flash.sh --retry 10    # 最多重试10次
#   ./flash.sh --loop        # 循环测试
#   ./flash.sh --speed 500   # 降低时钟速度到 500kHz

set -e
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]:-$0}")" && pwd)"
cd "$SCRIPT_DIR"

ADAPTER="dap"
DO_BUILD=""
DO_CLEAN=""
BUILD_CONFIG="Release"
HEX_PATH=""
ELF_PATH=""
TARGET_CFG="stm32f4x"
MAX_RETRY=3
LOOP_MODE=0
NO_RESET=0
HARD_RESET=0
SPEED="1000"

# 解析位置参数（适配器）
for a in "$@"; do
  case "$a" in
    dap|stlink) ADAPTER="$a" ;;
  esac
done

# 解析选项
while [[ $# -gt 0 ]]; do
  case "$1" in
    --build)      DO_BUILD=1; shift; [[ "$1" == Release || "$1" == Debug ]] && BUILD_CONFIG="$1" && shift || true ;;
    --clean)      DO_CLEAN=1; shift ;;
    --hex)        HEX_PATH="$2"; shift 2 ;;
    --elf)        ELF_PATH="$2"; shift 2 ;;
    --target)     TARGET_CFG="$2"; shift 2 ;;
    --retry)      MAX_RETRY="$2"; shift 2 ;;
    --loop)       LOOP_MODE=1; shift ;;
    --no-reset)   NO_RESET=1; shift ;;
    --hard-reset) HARD_RESET=1; shift ;;
    --speed)      SPEED="$2"; shift 2 ;;
    dap|stlink)   ADAPTER="$1"; shift ;;
    *)            shift ;;
  esac
done

# 选择 OpenOCD interface 配置
case "$ADAPTER" in
  dap)     INTERFACE_CFG="interface/cmsis-dap.cfg" ;;
  stlink)  INTERFACE_CFG="interface/stlink.cfg" ;;
  *)       echo "Error: 未知适配器 $ADAPTER，支持: dap, stlink"; exit 1 ;;
esac
TARGET_SCRIPT="target/${TARGET_CFG}.cfg"

# 颜色输出
GREEN='\033[0;32m'
RED='\033[0;31m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
CYAN='\033[0;36m'
NC='\033[0m' # No Color

log_info()    { echo -e "${GREEN}[INFO]${NC} $1"; }
log_warn()    { echo -e "${YELLOW}[WARN]${NC} $1"; }
log_error()   { echo -e "${RED}[ERROR]${NC} $1"; }
log_debug()   { echo -e "${CYAN}[DEBUG]${NC} $1"; }

# 硬件检查提示
show_hw_hints() {
  echo ""
  log_warn "=== 硬件连接问题排查 ==="
  echo ""
  echo -e "${BLUE}1. 检查连接:${NC}"
  echo "   - SWDIO, SWCLK, GND, 3.3V 是否正确连接"
  echo "   - NRST (复位) 引脚是否连接（可选）"
  echo ""
  echo -e "${BLUE}2. 检查供电:${NC}"
  echo "   - 板子是否正常供电"
  echo "   - 3.3V 电压是否正常"
  echo ""
  echo -e "${BLUE}3. 手动复位:${NC}"
  echo "   - 按下板子上的 RESET 按钮"
  echo "   - 或重新上电（拔掉 USB 再插上）"
  echo "   - 然后立即运行烧录命令"
  echo ""
  echo -e "${BLUE}4. Boot 配置:${NC}"
  echo "   - BOOT0 引脚应该接 GND（从 Flash 启动）"
  echo "   - BOOT1 引脚应该接 GND"
  echo ""
  echo -e "${BLUE}5. 芯片状态:${NC}"
  echo "   - 芯片可能处于低功耗模式（Standby/Stop）"
  echo "   - 尝试: ./flash.sh --hard-reset --speed 500"
  echo ""
}

# 执行烧录（带重试）
do_flash() {
  local attempt=1
  local flash_file="$1"
  local use_elf="$2"

  log_info "烧录文件: $flash_file"
  log_info "适配器: $ADAPTER ($INTERFACE_CFG), 目标: $TARGET_SCRIPT"
  log_info "SWD 速度: ${SPEED}kHz"

  while [[ $attempt -le $MAX_RETRY ]]; do
    echo ""
    log_info "尝试 $attempt/$MAX_RETRY..."

    # 构建烧录命令 - 尝试多种策略
    local openocd_cmd
    local strategy=""

    if [[ $attempt -eq 1 && $HARD_RESET -eq 0 ]]; then
      # 第一次尝试：标准 reset halt
      strategy="标准 reset halt"
      openocd_cmd="openocd -f \"$INTERFACE_CFG\" -f \"$TARGET_SCRIPT\""
      openocd_cmd="$openocd_cmd -c \"adapter speed $SPEED\""
      openocd_cmd="$openocd_cmd -c \"transport select swd\""
      openocd_cmd="$openocd_cmd -c \"init\""
      openocd_cmd="$openocd_cmd -c \"reset halt\""
      openocd_cmd="$openocd_cmd -c \"program $flash_file verify\""
      if [[ $NO_RESET -eq 0 ]]; then
        openocd_cmd="$openocd_cmd -c \"reset run\""
      fi
      openocd_cmd="$openocd_cmd -c \"exit\""
    elif [[ $attempt -eq 2 || $HARD_RESET -eq 1 ]]; then
      # 第二次尝试：使用 reset init
      strategy="reset init"
      openocd_cmd="openocd -f \"$INTERFACE_CFG\" -f \"$TARGET_SCRIPT\""
      openocd_cmd="$openocd_cmd -c \"adapter speed $SPEED\""
      openocd_cmd="$openocd_cmd -c \"transport select swd\""
      openocd_cmd="$openocd_cmd -c \"init\""
      openocd_cmd="$openocd_cmd -c \"reset init\""
      openocd_cmd="$openocd_cmd -c \"program $flash_file verify\""
      if [[ $NO_RESET -eq 0 ]]; then
        openocd_cmd="$openocd_cmd -c \"reset run\""
      fi
      openocd_cmd="$openocd_cmd -c \"exit\""
    elif [[ $attempt -eq 3 ]]; then
      # 第三次尝试：更低速度 + 跳过 reset
      local lower_speed=$((SPEED / 2))
      [[ $lower_speed -lt 100 ]] && lower_speed=100
      strategy="降低速度 ($lower_speed kHz) + 无 reset"
      openocd_cmd="openocd -f \"$INTERFACE_CFG\" -f \"$TARGET_SCRIPT\""
      openocd_cmd="$openocd_cmd -c \"adapter speed $lower_speed\""
      openocd_cmd="$openocd_cmd -c \"transport select swd\""
      openocd_cmd="$openocd_cmd -c \"init\""
      openocd_cmd="$openocd_cmd -c \"program $flash_file verify\""
      openocd_cmd="$openocd_cmd -c \"exit\""
    else
      # 后续尝试：更激进的方式
      local very_low_speed=100
      strategy="最低速度 ($very_low_speed kHz) + srst_only"
      openocd_cmd="openocd -f \"$INTERFACE_CFG\" -f \"$TARGET_SCRIPT\""
      openocd_cmd="$openocd_cmd -c \"adapter speed $very_low_speed\""
      openocd_cmd="$openocd_cmd -c \"transport select swd\""
      openocd_cmd="$openocd_cmd -c \"reset_config srst_only\""
      openocd_cmd="$openocd_cmd -c \"init\""
      openocd_cmd="$openocd_cmd -c \"reset halt\""
      openocd_cmd="$openocd_cmd -c \"program $flash_file verify\""
      openocd_cmd="$openocd_cmd -c \"reset run\""
      openocd_cmd="$openocd_cmd -c \"exit\""
    fi

    log_debug "策略: $strategy"

    # 执行命令
    eval "$openocd_cmd" 2>&1
    local exit_code=$?

    if [[ $exit_code -eq 0 ]]; then
      log_info "✓ 烧录成功!"
      return 0
    else
      log_warn "✗ 尝试 $attempt 失败 (退出码: $exit_code)"
      if [[ $attempt -lt $MAX_RETRY ]]; then
        local wait_time=$((attempt * 2))
        log_warn "等待 ${wait_time}秒 后重试..."
        sleep $wait_time
      fi
    fi
    ((attempt++))
  done

  log_error "烧录失败，已尝试 $MAX_RETRY 次"
  show_hw_hints
  return 1
}

# --clean：按目标芯片选择擦除命令（不同 M 内核/系列 Flash 驱动不同）
if [[ -n "$DO_CLEAN" ]]; then
  echo "擦除芯片 Flash（适配器: $ADAPTER, 目标: $TARGET_CFG）..."
  case "$TARGET_CFG" in
    stm32f1x)
      openocd -f "$INTERFACE_CFG" -f "$TARGET_SCRIPT" -c "adapter speed 1000" -c "init" -c "reset init" -c "flash erase_sector 0 0 last" -c "exit" ;;
    stm32f2x|stm32f4x|stm32f7x)
      openocd -f "$INTERFACE_CFG" -f "$TARGET_SCRIPT" -c "adapter speed 1000" -c "init" -c "reset init" -c "stm32f2x unlock 0" -c "stm32f2x mass_erase 0" -c "exit" ;;
    stm32h7x)
      openocd -f "$INTERFACE_CFG" -f "$TARGET_SCRIPT" -c "adapter speed 1000" -c "init" -c "reset init" -c "stm32h7x unlock 0" -c "stm32h7x mass_erase 0" -c "exit" ;;
    stm32l4x)
      openocd -f "$INTERFACE_CFG" -f "$TARGET_SCRIPT" -c "adapter speed 1000" -c "init" -c "reset init" -c "stm32l4x unlock 0" -c "stm32l4x mass_erase 0" -c "exit" ;;
    *)
      echo "未知目标 $TARGET_CFG，尝试通用擦除 (flash erase_sector 0 0 last)，若不支持请指定 --target"
      openocd -f "$INTERFACE_CFG" -f "$TARGET_SCRIPT" -c "adapter speed 1000" -c "init" -c "reset init" -c "flash erase_sector 0 0 last" -c "exit" ;;
  esac
  echo "擦除完成."
  exit 0
fi

# 若指定先编译
if [[ -n "$DO_BUILD" ]]; then
  log_info "先执行编译: run.sh $BUILD_CONFIG"
  bash run.sh "$BUILD_CONFIG"
fi

# 确定烧录文件：优先 --elf / --hex，否则在 build/Release 或 build/Debug 下找
BUILD_DIR="build/$BUILD_CONFIG"
if [[ -n "$ELF_PATH" ]]; then
  FLASH_FILE="$ELF_PATH"
  USE_ELF=1
elif [[ -n "$HEX_PATH" ]]; then
  FLASH_FILE="$HEX_PATH"
  USE_ELF=0
else
  FLASH_FILE=""
  for f in "$BUILD_DIR"/*.hex; do
    [[ -f "$f" ]] && FLASH_FILE="$f" && USE_ELF=0 && break
  done
  if [[ -z "$FLASH_FILE" ]]; then
    for f in "$BUILD_DIR"/*.elf; do
      [[ -f "$f" ]] && FLASH_FILE="$f" && USE_ELF=1 && break
    done
  fi
  if [[ -z "$FLASH_FILE" ]]; then
    log_error "未找到可烧录文件（目录: $BUILD_DIR），请先编译或使用 --hex/--elf 指定"
    exit 1
  fi
fi

[[ -f "$FLASH_FILE" ]] || { log_error "文件不存在: $FLASH_FILE"; exit 1; }

# 循环测试模式
if [[ $LOOP_MODE -eq 1 ]]; then
  log_info "=== 循环测试模式 ==="
  log_info "按 Ctrl+C 停止"
  local loop_count=0
  local success_count=0
  local fail_count=0

  while true; do
    ((loop_count++))
    echo ""
    echo "=========================================="
    log_info "循环 #$loop_count (成功: $success_count, 失败: $fail_count)"
    echo "=========================================="

    if do_flash "$FLASH_FILE" "$USE_ELF"; then
      ((success_count++))
      log_info "本次烧录成功，等待 2 秒后继续..."
    else
      ((fail_count++))
      log_error "本次烧录失败，等待 3 秒后重试..."
    fi

    sleep 2
  done
else
  # 单次烧录模式
  do_flash "$FLASH_FILE" "$USE_ELF" || exit 1
fi

cmake_minimum_required(VERSION 3.22)

# ETH 库
# 定义源文件
set(ETH_SOURCES
    eth_diag.c
)

# 定义头文件路径（供外部使用）
set(ETH_INCLUDE_DIRS
    ${CMAKE_CURRENT_SOURCE_DIR}
)

# 创建静态库
add_library(bsp_eth STATIC ${ETH_SOURCES})

# 设置头文件包含路径（public: 使用此库的代码也能访问这些头文件）
target_include_directories(bsp_eth PUBLIC
    ${ETH_INCLUDE_DIRS}
)

# 使用串口/printf输出（0=串口, 1=USB CDC）
target_compile_definitions(bsp_eth PRIVATE
    ETH_DIAG_PRINT_PORT=0
)

# 如果需要链接其他库，可以在这里添加
target_link_libraries(bsp_eth PUBLIC
    stm32cubemx
)

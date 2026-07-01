cmake_minimum_required(VERSION 3.22)

# CHARGER 库
# 定义源文件
set(LT_SHELL_SOURCES
    app_charger.c
)

# 定义头文件路径（供外部使用）
set(LT_SHELL_INCLUDE_DIRS
    ${CMAKE_CURRENT_SOURCE_DIR}
)

# 创建静态库
add_library(app_charger STATIC ${LT_SHELL_SOURCES})

# 设置头文件包含路径
target_include_directories(app_charger PUBLIC
    ${LT_SHELL_INCLUDE_DIRS}
    ${CMAKE_CURRENT_SOURCE_DIR}/../../BSP/CAN
)

# 链接依赖库
target_link_libraries(app_charger PUBLIC
    stm32cubemx
    bsp_can
)

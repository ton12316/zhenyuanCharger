cmake_minimum_required(VERSION 3.22)

# cJSON 库
# 定义源文件
set(CJSON_SOURCES
    cJSON.c
    cJSON_Utils.c
)

# 定义头文件路径（供外部使用）
set(CJSON_INCLUDE_DIRS
    ${CMAKE_CURRENT_SOURCE_DIR}
)

# 创建静态库
add_library(bsp_cjson STATIC ${CJSON_SOURCES})

# 设置头文件包含路径（public: 使用此库的代码也能访问这些头文件）
target_include_directories(bsp_cjson PUBLIC
    ${CJSON_INCLUDE_DIRS}
)

# 如果需要特定的编译定义，可以在这里添加
# target_compile_definitions(bsp_cjson PRIVATE
#     CJSON_ENABLE_DEBUG=1
# )

# 如果需要链接其他库，可以在这里添加
target_link_libraries(bsp_cjson PUBLIC
    stm32cubemx
)

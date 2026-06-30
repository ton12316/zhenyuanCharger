cmake_minimum_required(VERSION 3.22)

# TEST 测试模块
# 定义源文件
set(TEST_SOURCES
    charger_data_mock.c
)

# 定义头文件路径
set(TEST_INCLUDE_DIRS
    ${CMAKE_CURRENT_SOURCE_DIR}
)

# 创建静态库
add_library(test_mock STATIC ${TEST_SOURCES})

# 设置头文件包含路径
target_include_directories(test_mock PUBLIC
    ${TEST_INCLUDE_DIRS}
)

# 链接依赖库
target_link_libraries(test_mock PUBLIC
    stm32cubemx
    app_mqtt
)

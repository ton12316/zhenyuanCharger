cmake_minimum_required(VERSION 3.22)

# MQTT 库
# 定义源文件
set(MQTT_SOURCES
    mqtt_client.c
)

# 定义头文件路径（供外部使用）
set(MQTT_INCLUDE_DIRS
    ${CMAKE_CURRENT_SOURCE_DIR}
)

# 创建静态库
add_library(bsp_mqtt STATIC ${MQTT_SOURCES})

# 设置头文件包含路径（public: 使用此库的代码也能访问这些头文件）
target_include_directories(bsp_mqtt PUBLIC
    ${MQTT_INCLUDE_DIRS}
)

# 如果需要特定的编译定义，可以在这里添加
# target_compile_definitions(bsp_mqtt PRIVATE
#     MQTT_ENABLE_DEBUG=1
# )

# 如果需要链接其他库，可以在这里添加
target_link_libraries(bsp_mqtt PUBLIC
    stm32cubemx
)

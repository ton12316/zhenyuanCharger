cmake_minimum_required(VERSION 3.22)

# APP/MQTT 应用层
# 定义源文件
set(APP_MQTT_SOURCES
    app_mqtt.c
    mqtt_charger_bridge.c
)

# 定义头文件路径
set(APP_MQTT_INCLUDE_DIRS
    ${CMAKE_CURRENT_SOURCE_DIR}
)

# 创建静态库
add_library(app_mqtt STATIC ${APP_MQTT_SOURCES})

# 设置头文件包含路径
target_include_directories(app_mqtt PUBLIC
    ${APP_MQTT_INCLUDE_DIRS}
    ${CMAKE_CURRENT_SOURCE_DIR}/../CHARGER
)

# 链接依赖库
target_link_libraries(app_mqtt PUBLIC
    stm32cubemx
    bsp_mqtt
    bsp_cjson
    bsp_can
    app_charger
)

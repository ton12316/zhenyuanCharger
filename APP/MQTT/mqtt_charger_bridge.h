/**
 * @file mqtt_charger_bridge.h
 * @brief MQTT与充电器CAN的桥接层
 */

#ifndef MQTT_CHARGER_BRIDGE_H
#define MQTT_CHARGER_BRIDGE_H

#include "app_mqtt.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 获取MQTT-Charger桥接接口
 * @return 桥接接口指针
 */
const app_mqtt_ctrl_iface_t* mqtt_charger_bridge_get_iface(void);

#ifdef __cplusplus
}
#endif

#endif /* MQTT_CHARGER_BRIDGE_H */
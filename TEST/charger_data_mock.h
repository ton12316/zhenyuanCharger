/**
 * @file charger_data_mock.h
 * @brief 充电器模拟数据（用于测试）
 */

#ifndef CHARGER_DATA_MOCK_H
#define CHARGER_DATA_MOCK_H

#include "app_mqtt.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 获取模拟数据接口
 * @return 数据接口指针
 */
const app_mqtt_data_iface_t* charger_data_mock_get_iface(void);

#ifdef __cplusplus
}
#endif

#endif /* CHARGER_DATA_MOCK_H */

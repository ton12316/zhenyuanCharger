# cJSON库功能分析

## 概述
cJSON是一个轻量级的C语言JSON解析库，版本1.7.19，专为嵌入式系统设计。它提供了完整的JSON解析、构建、操作和输出功能。

## 主要功能

### 1. JSON解析功能 📖
- `cJSON_Parse()` - 解析JSON字符串为cJSON对象
- `cJSON_ParseWithLength()` - 解析指定长度的JSON字符串
- `cJSON_ParseWithOpts()` - 带选项的解析，可检查null终止
- `cJSON_GetErrorPtr()` - 获取解析错误位置

### 2. JSON构建功能 🏗️ **（特别适合组JSON数据）**

cJSON在构建JSON数据方面非常方便，提供了：

#### 基础创建函数
- `cJSON_CreateNull()` - 创建null值
- `cJSON_CreateTrue()` - 创建true值
- `cJSON_CreateFalse()` - 创建false值
- `cJSON_CreateBool()` - 创建布尔值
- `cJSON_CreateNumber()` - 创建数字
- `cJSON_CreateString()` - 创建字符串
- `cJSON_CreateArray()` - 创建数组
- `cJSON_CreateObject()` - 创建对象

#### 批量创建函数
- `cJSON_CreateIntArray()` - 从int数组创建JSON数组
- `cJSON_CreateFloatArray()` - 从float数组创建JSON数组
- `cJSON_CreateDoubleArray()` - 从double数组创建JSON数组
- `cJSON_CreateStringArray()` - 从字符串数组创建JSON数组

#### 便捷添加函数
- `cJSON_AddNullToObject()` - 添加null值到对象
- `cJSON_AddTrueToObject()` - 添加true值到对象
- `cJSON_AddFalseToObject()` - 添加false值到对象
- `cJSON_AddBoolToObject()` - 添加布尔值到对象
- `cJSON_AddNumberToObject()` - 添加数字到对象
- `cJSON_AddStringToObject()` - 添加字符串到对象
- `cJSON_AddArrayToObject()` - 添加数组到对象
- `cJSON_AddObjectToObject()` - 嵌套对象到对象

#### 通用添加函数
- `cJSON_AddItemToArray()` - 添加元素到数组
- `cJSON_AddItemToObject()` - 添加元素到对象
- `cJSON_AddItemReferenceToArray()` - 添加引用到数组
- `cJSON_AddItemReferenceToObject()` - 添加引用到对象

### 3. JSON操作功能 🔧

#### 查询功能
- `cJSON_GetArraySize()` - 获取数组大小
- `cJSON_GetArrayItem()` - 获取数组元素
- `cJSON_GetObjectItem()` - 获取对象元素（不区分大小写）
- `cJSON_GetObjectItemCaseSensitive()` - 获取对象元素（区分大小写）
- `cJSON_HasObjectItem()` - 检查对象是否包含某个键

#### 删除功能
- `cJSON_DeleteItemFromArray()` - 从数组删除元素
- `cJSON_DeleteItemFromObject()` - 从对象删除元素
- `cJSON_DetachItemFromArray()` - 从数组分离元素（不释放内存）
- `cJSON_DetachItemFromObject()` - 从对象分离元素（不释放内存）

#### 替换功能
- `cJSON_ReplaceItemInArray()` - 替换数组中的元素
- `cJSON_ReplaceItemInObject()` - 替换对象中的元素
- `cJSON_InsertItemInArray()` - 在数组指定位置插入元素

#### 类型检查功能
- `cJSON_IsInvalid()` - 检查是否无效
- `cJSON_IsFalse()` - 检查是否为false
- `cJSON_IsTrue()` - 检查是否为true
- `cJSON_IsBool()` - 检查是否为布尔值
- `cJSON_IsNull()` - 检查是否为null
- `cJSON_IsNumber()` - 检查是否为数字
- `cJSON_IsString()` - 检查是否为字符串
- `cJSON_IsArray()` - 检查是否为数组
- `cJSON_IsObject()` - 检查是否为对象

### 4. 输出功能 📤
- `cJSON_Print()` - 格式化输出JSON字符串（带缩进换行）
- `cJSON_PrintUnformatted()` - 无格式输出（紧凑格式）
- `cJSON_PrintBuffered()` - 缓冲输出，可预分配内存
- `cJSON_PrintPreallocated()` - 输出到预分配的缓冲区

### 5. 扩展工具功能 🛠️ (cJSON_Utils)

#### JSON Pointer (RFC6901)
- `cJSONUtils_GetPointer()` - 根据JSON Pointer路径获取元素
- `cJSONUtils_GetPointerCaseSensitive()` - 区分大小写的路径查询

#### JSON Patch (RFC6902)
- `cJSONUtils_GeneratePatches()` - 生成两个JSON的差异补丁
- `cJSONUtils_ApplyPatches()` - 应用补丁到JSON对象
- `cJSONUtils_AddPatchToArray()` - 添加补丁到数组

#### JSON Merge Patch (RFC7386)
- `cJSONUtils_MergePatch()` - 合并JSON对象
- `cJSONUtils_GenerateMergePatch()` - 生成合并补丁

#### 其他工具
- `cJSONUtils_SortObject()` - 对象按键排序
- `cJSONUtils_FindPointerFromObjectTo()` - 查找从一个对象到另一个对象的路径

### 6. 内存管理功能 💾
- `cJSON_Delete()` - 删除cJSON对象及其所有子对象
- `cJSON_InitHooks()` - 自定义内存分配函数
- `cJSON_malloc/cJSON_free()` - 使用自定义内存分配函数

### 7. 其他实用功能
- `cJSON_Duplicate()` - 复制cJSON对象
- `cJSON_Compare()` - 比较两个cJSON对象是否相等
- `cJSON_Minify()` - 压缩JSON字符串，去除空白字符
- `cJSON_SetValuestring()` - 设置字符串值
- `cJSON_SetNumberValue()` - 设置数字值
- `cJSON_SetBoolValue()` - 设置布尔值

## 实际使用示例

### 示例1：构建充电桩状态消息
```c
// 创建根对象
cJSON *root = cJSON_CreateObject();

// 添加设备基本信息
cJSON_AddStringToObject(root, "device_id", "charger_001");
cJSON_AddStringToObject(root, "status", "charging");
cJSON_AddNumberToObject(root, "voltage", 220.5);
cJSON_AddNumberToObject(root, "current", 32.8);
cJSON_AddNumberToObject(root, "power", 7.2);
cJSON_AddNumberToObject(root, "temperature", 35.6);

// 创建充电进度信息
cJSON *progress = cJSON_CreateObject();
cJSON_AddNumberToObject(progress, "current", 45.2);  // 当前电量
cJSON_AddNumberToObject(progress, "target", 80.0);   // 目标电量
cJSON_AddNumberToObject(progress, "time_remaining", 45);  // 剩余时间(分钟)
cJSON_AddItemToObject(root, "progress", progress);

// 创建充电端口数组
cJSON *ports = cJSON_CreateArray();
for(int i = 1; i <= 4; i++) {
    cJSON *port = cJSON_CreateObject();
    cJSON_AddNumberToObject(port, "port_id", i);
    cJSON_AddBoolToObject(port, "available", i % 2 == 0);
    cJSON_AddNumberToObject(port, "max_current", i == 1 ? 63.0 : 32.0);
    cJSON_AddItemToArray(ports, port);
}
cJSON_AddItemToObject(root, "ports", ports);

// 输出JSON字符串
char *json_str = cJSON_Print(root);
printf("%s\n", json_str);

// 输出结果：
// {
//     "device_id": "charger_001",
//     "status": "charging",
//     "voltage": 220.5,
//     "current": 32.8,
//     "power": 7.2,
//     "temperature": 35.6,
//     "progress": {
//         "current": 45.2,
//         "target": 80.0,
//         "time_remaining": 45
//     },
//     "ports": [
//         {"port_id": 1, "available": false, "max_current": 63.0},
//         {"port_id": 2, "available": true, "max_current": 32.0},
//         {"port_id": 3, "available": false, "max_current": 32.0},
//         {"port_id": 4, "available": true, "max_current": 32.0}
//     ]
// }

// 释放内存
free(json_str);
cJSON_Delete(root);
```

### 示例2：快速创建数组
```c
// 从C数组快速创建JSON数组
int voltages[] = {220, 380, 110, 48};
const char *modes[] = {"AC", "DC", "AC", "DC"};

cJSON *power_info = cJSON_CreateObject();
cJSON_AddItemToObject(power_info, "voltages", 
                     cJSON_CreateIntArray(voltages, 4));
cJSON_AddItemToObject(power_info, "modes", 
                     cJSON_CreateStringArray(modes, 4));

char *json_str = cJSON_PrintUnformatted(power_info);
printf("%s\n", json_str);
// 输出：{"voltages":[220,380,110,48],"modes":["AC","DC","AC","DC"]}

free(json_str);
cJSON_Delete(power_info);
```

### 示例3：解析MQTT命令消息
```c
const char *mqtt_command = "{\"cmd\":\"start_charging\",\"port\":2,\"target\":80}";

// 解析JSON字符串
cJSON *root = cJSON_Parse(mqtt_command);
if (root == NULL) {
    const char *error_ptr = cJSON_GetErrorPtr();
    printf("JSON解析错误: %s\n", error_ptr);
    return;
}

// 提取命令信息
cJSON *cmd = cJSON_GetObjectItem(root, "cmd");
cJSON *port = cJSON_GetObjectItem(root, "port");
cJSON *target = cJSON_GetObjectItem(root, "target");

if (cJSON_IsString(cmd) && cJSON_IsNumber(port) && cJSON_IsNumber(target)) {
    printf("命令: %s, 端口: %d, 目标电量: %d%%\n", 
           cmd->valuestring, port->valueint, target->valueint);
}

// 释放内存
cJSON_Delete(root);
```

### 示例4：动态修改JSON对象
```c
// 创建原始对象
cJSON *config = cJSON_CreateObject();
cJSON_AddStringToObject(config, "mode", "standby");
cJSON_AddNumberToObject(config, "max_current", 32.0);

// 修改现有字段
cJSON *mode_item = cJSON_GetObjectItem(config, "mode");
if (mode_item != NULL) {
    cJSON_SetValuestring(mode_item, "charging");
}

// 添加新字段
cJSON_AddNumberToObject(config, "timeout", 120);

// 删除字段
cJSON_DeleteItemFromObject(config, "max_current");

char *json_str = cJSON_Print(config);
printf("%s\n", json_str);
// 输出：{"mode": "charging", "timeout": 120}

free(json_str);
cJSON_Delete(config);
```

## 在MQTT充电桩项目中的应用建议

### 1. 设备状态上报
```c
cJSON *create_status_message(const char *device_id, int port, bool charging, 
                             float voltage, float current, float power) {
    cJSON *msg = cJSON_CreateObject();
    cJSON_AddStringToObject(msg, "device_id", device_id);
    cJSON_AddNumberToObject(msg, "port", port);
    cJSON_AddStringToObject(msg, "status", charging ? "charging" : "idle");
    cJSON_AddNumberToObject(msg, "voltage", voltage);
    cJSON_AddNumberToObject(msg, "current", current);
    cJSON_AddNumberToObject(msg, "power", power);
    cJSON_AddStringToObject(msg, "timestamp", __DATE__ " " __TIME__);
    return msg;
}
```

### 2. 命令解析
```c
void process_mqtt_command(const char *command_json) {
    cJSON *cmd = cJSON_Parse(command_json);
    if (cmd == NULL) return;
    
    cJSON *action = cJSON_GetObjectItem(cmd, "action");
    cJSON *port = cJSON_GetObjectItem(cmd, "port");
    
    if (cJSON_IsString(action) && cJSON_IsNumber(port)) {
        if (strcmp(action->valuestring, "start") == 0) {
            start_charging(port->valueint);
        } else if (strcmp(action->valuestring, "stop") == 0) {
            stop_charging(port->valueint);
        }
    }
    
    cJSON_Delete(cmd);
}
```

## 总结

**cJSON绝对能让您更方便地组JSON数据！** 它的API设计非常直观，提供了：

✅ **链式调用** - 可以快速构建复杂嵌套结构  
✅ **类型安全** - 明确的函数对应不同数据类型  
✅ **内存管理** - 自动处理内存分配和释放  
✅ **便捷宏** - 简化常见操作  
✅ **轻量级** - 适合嵌入式系统  
✅ **零依赖** - 只需要标准C库  

对于您的MQTT充电桩项目，cJSON非常适合构建设备状态、命令控制等JSON格式的消息数据。它比手动拼接字符串更安全、更可靠、更易维护。

## 性能特点

- **轻量级**：单个C文件和头文件，易于集成
- **低内存占用**：适合资源受限的嵌入式系统
- **无依赖**：只需要标准C库
- **可配置**：支持自定义内存分配函数
- **安全**：有嵌套深度和循环引用限制，防止栈溢出
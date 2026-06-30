Name（连接名称）：纯自定义标识，仅用于你在 MQTTX 客户端里区分不同的连接，没有任何网络 / 协议层面的实际作用。

Host（主机地址 / 服务器地址）：MQTT Broker（消息服务器）的网络地址，是客户端要连接的 “目标服务器”
broker.emqx.io这是 EMQX 官方提供的免费公共 MQTT 测试服务器，全球可用，专门用来做 MQTT 测试。
可以是域名（如broker.emqx.io），也可以是 IP 地址（如192.168.1.100，用于本地局域网服务器）。

前面的wss://是协议前缀，不是 Host 的一部分：
mqtt://：标准 MQTT/TCP 协议（桌面端原生）
ws://：非加密 WebSocket 协议
wss://：加密 WebSocket 协议（网页端唯一可用）


Port（端口号）
作用：服务器上对应服务的 “入口门牌号”，用来区分同一台服务器上的不同服务（比如 MQTT、HTTP、FTP 等）。
核心规则：协议和端口必须严格对应，绝对不能混用。


Client ID：
唯一身份标识：服务器靠它区分不同客户端，避免混淆
设备场景：device_001_sensor（设备编号 + 类型）
业务场景：app_user_12345（用户 ID + 业务标识）
注意：必须保证同一个 Broker 下不重复



Path（路径）
作用：仅 WebSocket（ws/wss）协议需要，是 MQTT over WebSocket 的访问路径，用来区分同一台服务器上的不同 WebSocket 服务。
原理：WebSocket 是基于 HTTP 协议升级的，所以需要一个 URL 路径来定位 MQTT 服务，就像访问网页的/index.html一样。
标准取值：EMQX 服务器的默认 WebSocket 路径是/mqtt
补充说明：
TCP 协议（mqtt://）完全不需要 Path，填了反而会报错。
只有ws:///wss://协议需要填写 Path，不同服务器的路径可能不同（比如有的是/ws），EMQX 公共服务器固定是/mqtt。










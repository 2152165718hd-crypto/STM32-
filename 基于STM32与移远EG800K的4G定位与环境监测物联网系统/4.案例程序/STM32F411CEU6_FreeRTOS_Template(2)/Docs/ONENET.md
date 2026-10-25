# OneNET 物模型与设备接入

导入文件为案例程序目录下的 `thingmodel-stm32-eg800k.json`，完整模型共 17 项属性，`events`、`services` 均为空数组。当前云端导出保存在 `OneNET物模型导入/cloud-model-current.json`。

## 属性

| 标识符 | 类型 | 单位/取值 | 权限 |
|---|---|---|---|
| temperature | float | -40～125 °C | r |
| humidity | float | 0～100 %RH | r |
| latitude | double | -90～90，WGS84 十进制度 | r |
| longitude | double | -180～180，WGS84 十进制度 | r |
| altitude | float | -1000～20000 m | r |
| speed | float | 0～1000 m/s | r |
| utc_time | string | YYYY-MM-DDTHH:mm:ssZ | r |
| sensor_valid | bool | 温湿度当前有效 | r |
| gnss_valid | bool | 定位当前有效 | r |
| csq | int32 | 0～31；99 未知，32～98 不由终端产生 | r |
| network_registered | bool | 上报当时蜂窝网络已注册 | r |
| mqtt_connected | bool | 上报当时模块 MQTT 已连接 | r |
| report_interval | int32 | 1～3600 s，默认 2 | rw |
| location | struct | 多来源定位、WGS84、年龄与精度 | r |
| gnss_status | struct | 卫星与定位能力诊断 | r |
| $OneNET_LBS | array | 基站定位观测 | r |
| $OneNET_LBS_WIFI | struct | Wi-Fi 定位观测 | r |

温湿度采集保留千分位，MQTT 上报按模型 `0.01` 步长四舍五入到两位小数，例如 23.479℃ → 23.48℃。布尔属性使用 JSON `true/false`，与平台实际 bool 定义保持一致。

无效温湿度不提交 temperature/humidity；无效定位不提交坐标、海拔、速度、UTC。客户端需要先读有效标志；平台保存的历史测量值不能当作当前有效值。设备在线状态以平台连接状态为准。

## 设备参数

本工程使用设备2：产品 `j9W6LuP3qF`、设备名 `2`，与设备1属于同一 OneNET 产品。设备参数从相对于工程根目录的 `../云平台参数/设备2/config.ini` 读取，按其中 `res/et/key/method/version` 重建 MD5 Token，并与同目录 `Token.log` 核对。固件私有头由该参数生成。Token 在北京时间 **2029-10-19 18:23:56** 失效。

`python Tools/configure_cloud.py` 和 `python Tools/build.py` 默认绑定上述设备2参数；缺失或身份不符时拒绝生成/构建，防止继续使用复制工程中的设备1头文件。`Tools/verify_board_cloud.py` 的云端入口也从设备2参数加载。配置工具仍支持通过 `--config` 显式导入 JSON，字段含义如下：

| 字段 | 填写内容 |
|---|---|
| product_id | OneNET 产品 ID，1～64 位字母、数字、下划线或横线 |
| device_name | 设备名称/连接 ClientID；创建时选用上述 ASCII 字符，区分大小写 |
| device_key | 设备级 Base64 密钥；使用 Token 时可留空 |
| token | 有效设备 Token；使用设备密钥生成时可留空；两者都有时优先 Token |
| mqtt_host | 平台 MQTT 地址，默认 mqtts.heclouds.com |
| mqtt_port | 当前固件支持 TCP 1883 |
| apn | SIM 所需 APN；使用模块默认值时留空 |
| token_expires_at | 设备密钥生成 Token 的 UTC 失效日期，例如 2030-01-01T00:00:00Z；留空则从生成时起一年 |

密钥需来自该设备，不使用产品级密钥。若平台要求 TLS/8883，保留平台实际参数并增加 EG800K SSL 适配后再使用；当前工具拒绝该配置。参数工具验证设备资源、Token 方法/签名长度/有效期、字段长度和 AT 字符，再原子替换私有头文件。Token 须在过期前重新生成并更新固件。

MQTT 3.1.1 连接：ClientID 为 device_name，Username 为 product_id，Password 为 Token。设备密钥只在生成工具中使用，固件仅存生成的 Token。鉴权格式为：

```text
version=2018-10-31
res=products/<product_id>/devices/<device_name>
method=sha256
string_to_sign = et + LF + method + LF + res + LF + version
sign = URL_encode(Base64(HMAC-SHA256(Base64_decode(device_key), string_to_sign)))
```

最终 Token 为 URL 编码后的查询参数串 `version=...&res=...&et=...&method=...&sign=...`。预生成 Token 也接受 OneNET 的 sha1/md5 方法。日志不输出密钥、Token 或 MQTT 认证查询。配置文件、生成头和配置后的固件含设备认证信息，作为私有交付材料保存。

## Topics 与消息

| 用途 | Topic |
|---|---|
| 属性上报 | $sys/<product_id>/<device_name>/thing/property/post |
| 平台属性上报应答 | $sys/<product_id>/<device_name>/thing/property/post/reply |
| 周期下发 | $sys/<product_id>/<device_name>/thing/property/set |
| 设置应答 | $sys/<product_id>/<device_name>/thing/property/set_reply |

发布 QoS 1；两个下行 Topic 以 QoS 1 订阅。模块发布成功与 OneNET 上报成功分别确认：收到对应 post/reply 的 code=200 才增加 reports_ok。完整属性上报示例在 `Output/Validation/post.example.json`。

1.1.2 启动先单独发送 ESC 和换行，等待 500ms 排出残留取消回应，再开始 AT 同步；MCU 重启不会切断 EG800K 供电。MQTT 建连前设置 `AT+QMTCFG="edit/timeout",0,1,5`，使中断的 MQTT 数据输入在 5 秒内退出。故障日志仅输出阶段、结果和 Tick，不打印认证命令。

设置示例：

```json
{"id":"req-1","version":"1.0","params":{"report_interval":15}}
```

设备仅接受该整数属性，范围 1～3600。先写入并验证 Flash，再更新周期并返回：

```json
{"id":"req-1","code":200,"msg":"success"}
```

400 表示参数无效，500 表示保存失败，503 表示请求队列/应答容量不足。ID 的有效 JSON 表达形式保留，避免引号或反斜线破坏应答。修改未变化的周期不写 Flash、不改变正常周期计时。

## 实际验收

1. 在平台核对完整 17 项物模型及唯一可写 report_interval。
2. 放入参数文件，生成私有头、全量构建并烧录；确认 USB 日志中 MQTT 连接与订阅成功。
3. 对应 USB `post id=... code=200` 与平台上报记录，验证默认 2 秒。
4. 下发 1、2、15、3600，检查设置应答、上报周期、设备重启后恢复；0/3601 应被拒绝。
5. 在无定位与有定位时长按确认/执行 report，验证首次无效定位与取得定位后的补报。
6. 断开/恢复网络后确认本地继续采集显示，平台恢复接收最新状态。

1.1.2 已重新完成真实测量、周期下发、重复值不写 Flash、非法值拒绝、重启恢复和主动重连检查。重启要求无 AT/异常重连/RX/LCD/上报错误；主动重连要求只增加一次请求对应的重连计数。当前实板记录见 [HARDWARE_VALIDATION_1.1.2.md](HARDWARE_VALIDATION_1.1.2.md)，构建与软件检查见 [VALIDATION.md](VALIDATION.md)。

OneNET 官方 [MQTT 限制](https://open.iot.10086.cn/doc/aiot/fuse/detail/921) 为设备上行每秒 1 条，超限顺延到下秒处理；默认 2 秒留出命令应答和重连容量。属性上传和设置应答共用设备上行。安卓 App 使用 HTTPS 每秒读取属性，设备在线状态查询缓存 10 秒，读取频率与 MQTT 上传频率独立。

本轮真实卫星定位已验证：云端 `gnss_valid=true`、`location.source=1`，海拔和速度具有与有效标志匹配的更新时间。Android 使用真实云端包回放，验证 GNSS 来源和运动值可用；未连接手机检查 UI。无 GNSS 有效解时仍上报无效标志，客户端隐藏保留的历史运动值。物理断网/恢复未在本轮验证，主动 MQTT 重连单独记录。

官方协议与 API：[设备属性/事件](https://open.iot.10086.cn/doc/v5/fuse/detail/902)、[设置设备属性](https://open.iot.10086.cn/doc/v5/fuse/detail/1418)、[设备最新属性查询](https://open.iot.10086.cn/doc/v5/fuse/detail/1421)、[物模型查询](https://open.iot.10086.cn/doc/v5/fuse/detail/1409)。本轮证据见 [验证记录](VALIDATION.md)。

"""Generate the independent OneNET model and its Chinese field list."""
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT.parent / '交付文档' / 'OneNET'
OUT.mkdir(parents=True, exist_ok=True)
properties = []

def number(kind, low, high, unit='', step='1'):
    return {'type': kind, 'specs': {'min': str(low), 'max': str(high), 'unit': unit, 'step': step}}

def boolean():
    return {'type': 'bool', 'specs': {'true': '是', 'false': '否'}}

def add(key, name, dtype, access='r', desc=''):
    properties.append(dict(identifier=key, name=name.replace(' ', ''), functionType='u', accessMode=access, desc=desc, dataType=dtype))

sensors = [
    ('temperature','温度','float',-40,85,'℃','0.01',10,35),
    ('humidity','相对湿度','float',0,100,'%RH','0.01',20,80),
    ('particle','颗粒物','int32',0,16383,'μg/m³','1',0,75),
    ('pressure','气压','float',300,1100,'hPa','0.01',900,1100),
    ('gas_index','气体相对值','float',0,100,'%','0.01',0,60),
]
for key,name,kind,lo,hi,unit,step,_,_ in sensors:
    add(key,name,number(kind,lo,hi,unit,step),desc='无效时不更新数值；同时读取 fault_mask。'+('AO 0～4.5 V 映射 0～100%，不是 ppm。' if key=='gas_index' else ''))
for key,name in [('fan_state','风扇实际状态'),('buzzer_state','蜂鸣实际状态'),('fan_forced','报警强制排风'),('muted','报警消音'),('rtc_valid','RTC 时间有效'),('storage_fault','存储故障'),('config_pending','配置待保存')]:
    add(key,name,boolean())
for key,name,high,desc in [
    ('led_mask','LED 实际位图',15,'bit0～bit3 对应 LED1～LED4'),
    ('alarm_mask','活动异常位图',31,'bit0～4：温度、湿度、颗粒物、气压、气体'),
    ('alarm_high_mask','上限异常位图',31,'相同位定义；活动且未置位表示下限异常'),
    ('alarm_level','最高报警等级',2,'0 正常，1 一级，2 二级'),
    ('fault_mask','传感器无效位图',31,'bit0～4：温度、湿度、颗粒物、气压、气体；置位表示数据无效或过期'),
    ('history_count','本地历史条数',992,'循环覆盖；RTC 无效的记录标记未校时'),
]: add(key,name,number('int32',0,high),desc=desc)
for key,name,kind,lo,hi,unit,step,low,high in sensors:
    for suffix,label,default in [('low','下限',low),('high','上限',high)]:
        add(key+'_'+suffix,name+label,number(kind,lo,hi,unit,step),'rw',f'默认 {default}{unit}；同一指标下限必须小于上限。')
for key,name,lo,hi,default in [('sample_seconds','采集周期',2,60,2),('record_seconds','记录周期',10,3600,60),('report_seconds','上报周期',2,3600,5)]:
    note=f'默认 {default}s。' if key=='report_seconds' else f'默认 {default}s；记录周期不得短于采集周期。'
    add(key,name,number('int32',lo,hi,'s'),'rw',note)
for key,name in [('display_mode','显示模式'),('fan_mode','风扇模式')]:
    add(key,name,{'type':'enum','specs':{'0':'自动','1':'手动'}},'rw','默认 0；风扇实际输出始终服从报警接管。' if key=='fan_mode' else '自动模式 5 秒翻页，操作后 30 秒恢复轮播。')
for key,name in [('fan_manual_on','手动风扇开关'),('buzzer_manual_on','手动蜂鸣开关')]:
    add(key,name,boolean(),'rw','默认 false；报警具有更高优先级。')

def param(key,name,dtype): return {'identifier':key,'name':name.replace(' ', ''),'dataType':dtype}
outputs=[param('alarm_mask','活动异常位图',number('int32',0,31)),param('high_mask','上限异常位图',number('int32',0,31)),param('level','最高等级',number('int32',0,2)),param('fault_mask','无效位图',number('int32',0,31)),param('time_valid','事件时间有效',boolean())]
events=[dict(identifier=key,name=name,functionType='u',eventType=kind,desc='北京时间显示，事件 time 为 UTC 毫秒；无效时省略 time。',outputData=outputs) for key,name,kind in [('alarm_begin','报警发生','alert'),('alarm_upgrade','新增异常或升级','alert'),('alarm_recover','报警恢复','info')]]
services=[dict(identifier='set_mute',name='设置报警消音',functionType='u',callType='async',desc='仅影响蜂鸣，新增异常或升级会重新提醒；全部恢复后自动清除。',input=[param('muted','消音开关',boolean())],output=[param('result','处理成功',boolean())])]
model={'properties':properties,'events':events,'services':services}
assert len({p['identifier'] for p in properties})==len(properties)
def check_names(value):
    if isinstance(value,dict):
        if 'name' in value:
            assert re.fullmatch(r'[A-Za-z\u4e00-\u9fff][A-Za-z0-9\u4e00-\u9fff_-]*',value['name']),value['name']
        for item in value.values(): check_names(item)
    elif isinstance(value,list):
        for item in value: check_names(item)
check_names(model)
destination=OUT/'thingmodel-environment.json'
destination.write_text(json.dumps(model,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
lines=['# 室内环境监测 OneNET 物模型','',f'导入文件：`{destination.name}`。含 {len(properties)} 个属性、3 个事件、1 个服务；采用工程示例的 properties / events / services 格式。导入与联调状态见固件验收报告。本次只交付固件接口，手机 APP 由用户后续开发。','','| 标识符 | 中文含义 | 类型 | 范围/枚举 | 单位 | 权限 | 说明 |','|---|---|---|---|---|---|---|']
for p in properties:
    d=p['dataType']; s=d['specs']; limits=f"{s['min']}～{s['max']}" if 'min' in s else '；'.join(k+'='+v for k,v in s.items())
    lines.append(f"| `{p['identifier']}` | {p['name']} | {d['type']} | {limits} | {s.get('unit','')} | {'读写' if p['accessMode']=='rw' else '只读'} | {p['desc']} |")
lines += ['','下发 params 使用直接数值，数值采用表内实际单位。固件将整批参数先解析、校验，再一次提交；非法字段、重复字段、越界值或下限≥上限时整批拒绝。小数最多两位，周期为整数，布尔参数使用 true/false。保存中 `config_pending=true`，失败可查看 `storage_fault`。','','```json','{"id":"101","version":"1.0","params":{"temperature_low":10.0,"temperature_high":35.0,"sample_seconds":2,"record_seconds":60}}','```','','远程风扇：`{"fan_mode":1,"fan_manual_on":true}`；报警强制排风时，关闭命令只改变手动设定，`fan_state` 仍为 true。','','消音服务 topic：`$sys/{产品ID}/{设备名}/thing/service/set_mute/invoke`，payload：`{"id":"102","params":{"muted":true}}`。响应 code=200 且 data.result=true 表示处理成功。','','事件：`alarm_begin` 为首次报警；`alarm_upgrade` 为新增异常、方向改变或升级；`alarm_recover` 为一项或全部恢复。value 包含 alarm_mask、high_mask、level、fault_mask、time_valid，位定义同上。','','上报分组发送，有效传感器才发送数值；故障同时用 fault_mask 表达。断网保留本地功能和 EEPROM 历史，重连同步当前状态与配置；云端事件队列有限，失败计数可在调试入口查看。','','官方参考：[物模型说明](https://iot.10086.cn/doc/aiot/fuse/detail/899)、[OneJSON 协议](https://iot.10086.cn/doc/aiot/fuse/detail/902)。']
(OUT/'物模型字段清单.md').write_text('\n'.join(lines)+'\n',encoding='utf-8')
print(destination)
print(f'{len(properties)} properties, {len(events)} events, {len(services)} service')

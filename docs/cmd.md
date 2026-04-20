<!--
 * @author: BC
 * @date: 26/03/13
 * @lastEditTime: 26/03/15
 * @description: 
 * @note: 
 * @version: 0.1.0
-->
<!-- 此文件禁止AI写入 -->

总览
- power
- set-uv
- set-op
- set-oc
- record
- rotate
- reset


# 电源控制
power [on/off/tog]: 开启/关闭/切换输出状态

# 保护

## 欠压保护
(under voltage)
set-uv <voltage:float>: 设置*欠压阈值*,
set-uv [on/off/tog]: 设置开启/关闭/更改欠压保护

如果在整个窗口时间内, 检测出的电压值都小于*欠压阈值*, 那么则触发欠压保护

## 过功率保护
（over power）
set-op <power:int>
set-op [on/off/tog]

## 过流保护
(over current)
set-oc <current:float>
set-oc [on/off/tog]

## 记录

record [on/off/tog/clear]: 开启/关闭/更改记录功能, 或清空当前记录值

记录功能可以记录
- 最小电压值
- 最大电流值
- 最大功率值

每次由下电到上电时， 记录的值会自动清除

# 默认输入映射

键盘:
- ArrowUP: 上电
- PageUP: 上电
- ArrowDown: 下电
- PageDOWN: 下电
- tab: 切换输出状态

鼠标:
- 左键: 上电
- 右键: 下电
- 中键: 切换输出状态

# 旋转屏幕
rotate

# 重置
reset: 重置配置数据

# Ctrl+C
当用户按下 Ctrl+C 时, 清空当前命令行, 取消命令的执行




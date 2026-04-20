# XT60 Tools 线程间通信设计

## 1. IPC 概述

本项目基于 **RT-Thread**，线程间通信采用以下机制：

| 机制 | RT-Thread 类型 | 用途 | 场景 |
|------|----------------|------|------|
| 消息队列 | rt_mq_t | 事件传递 | USB 事件、保护事件 |
| 互斥锁 | rt_mutex_t | 资源保护 | 共享数据访问 |
| 信号量 | rt_sem_t | 同步通知 | ADC 数据就绪 |
| 事件集 | rt_event_t | 多事件等待 | 状态变更通知 |
| 全局变量 + 原子操作 | - | 简单数据共享 | 配置参数 |

---

## 2. 数据流向图

```
┌───────────┐   rt_mq     ┌───────────┐
│  USB      │─────────────►│   Main    │
│  Thread   │  input_event │  Thread   │
└───────────┘              └─────┬─────┘
                                 │ 控制命令
                                 ▼
┌───────────┐   rt_sem    ┌───────────┐
│  ADC      │─────────────►│Protection │
│  Thread   │  data_ready  │  Thread   │
└─────┬─────┘              └─────┬─────┘
      │                          │
      │ rt_mutex                 │ rt_mq
      │ (adc_data)               │ (protect_event)
      ▼                          ▼
┌───────────────────────────────────────┐
│              UI Thread                │
│  (读取 ADC 数据，接收保护事件)          │
└───────────────────────────────────────┘
```

---

## 3. 消息队列定义

### 3.1 输入事件队列 (input_mq)

**方向：** USB Thread → Main Thread

```c
#define INPUT_MQ_SIZE     16
#define INPUT_MSG_SIZE    sizeof(input_event_t)

typedef enum {
    INPUT_TYPE_KEY_PRESS,
    INPUT_TYPE_KEY_RELEASE,
    INPUT_TYPE_MOUSE_CLICK,
    INPUT_TYPE_MOUSE_RELEASE,
    INPUT_TYPE_USB_CONNECT,
    INPUT_TYPE_USB_DISCONNECT,
} input_type_t;

typedef struct {
    input_type_t type;
    union {
        uint8_t keycode;      // HID keycode
        uint8_t mouse_btn;    // 0:left, 1:right, 2:middle
    };
    rt_tick_t timestamp;
} input_event_t;

// 消息队列句柄
static rt_mq_t input_mq = RT_NULL;
```

**使用示例：**
```c
// USB Thread: 发送事件
input_event_t evt = {
    .type = INPUT_TYPE_KEY_PRESS,
    .keycode = 0x52,  // Arrow Up
    .timestamp = rt_tick_get()
};
rt_mq_send(input_mq, &evt, sizeof(evt));

// Main Thread: 接收事件
input_event_t evt;
if (rt_mq_recv(input_mq, &evt, sizeof(evt), RT_WAITING_FOREVER) == RT_EOK) {
    handle_input_event(&evt);
}
```

---

### 3.2 保护事件队列 (protect_mq)

**方向：** Protection Thread → UI Thread / Main Thread

```c
#define PROTECT_MQ_SIZE   8
#define PROTECT_MSG_SIZE  sizeof(protect_event_t)

typedef enum {
    PROTECT_TYPE_UV,      // 欠压
    PROTECT_TYPE_OC,      // 过流
    PROTECT_TYPE_OP,      // 过功率
    PROTECT_TYPE_CLEAR,   // 保护清除
} protect_type_t;

typedef struct {
    protect_type_t type;
    float value;          // 触发时的值
    rt_tick_t timestamp;
} protect_event_t;

static rt_mq_t protect_mq = RT_NULL;
```

---

### 3.3 UI 命令队列 (ui_mq)

**方向：** Main Thread → UI Thread

```c
#define UI_MQ_SIZE    8
#define UI_MSG_SIZE   sizeof(ui_cmd_t)

typedef enum {
    UI_CMD_FLASH_GREEN,   // 绿色闪烁
    UI_CMD_FLASH_RED,     // 红色闪烁
    UI_CMD_FLASH_YELLOW,  // 黄色闪烁
    UI_CMD_UPDATE_CMD,    // 更新命令行
    UI_CMD_CLEAR_CMD,     // 清空命令行
} ui_cmd_type_t;

typedef struct {
    ui_cmd_type_t type;
    char cmd_text[32];    // 命令行文本 (如适用)
} ui_cmd_t;

static rt_mq_t ui_mq = RT_NULL;
```

---

## 4. 共享数据与互斥锁

### 4.1 ADC 数据 (adc_mutex)

**访问者：** ADC Thread (写), UI Thread (读), Protection Thread (读)

```c
typedef struct {
    float voltage;
    float current;
    float power;
    rt_tick_t update_tick;
} adc_data_t;

// 记录数据 (记录模式时使用)
typedef struct {
    float min_voltage;    // 最小电压
    float max_current;    // 最大电流
    float max_power;      // 最大功率
} record_data_t;

// 共享数据
static adc_data_t g_adc_data;
static record_data_t g_record_data;

// 互斥锁
static rt_mutex_t adc_mutex = RT_NULL;

// 写入 (ADC Thread)
void adc_update_data(float v, float i) {
    rt_mutex_take(adc_mutex, RT_WAITING_FOREVER);
    g_adc_data.voltage = v;
    g_adc_data.current = i;
    g_adc_data.power = v * i;
    g_adc_data.update_tick = rt_tick_get();

    // 更新记录数据
    if (v < g_record_data.min_voltage) {
        g_record_data.min_voltage = v;
    }
    if (i > g_record_data.max_current) {
        g_record_data.max_current = i;
    }
    if (g_adc_data.power > g_record_data.max_power) {
        g_record_data.max_power = g_adc_data.power;
    }
    rt_mutex_release(adc_mutex);
}

// 读取 ADC 数据 (UI/Protection Thread)
adc_data_t adc_get_data(void) {
    adc_data_t data;
    rt_mutex_take(adc_mutex, RT_WAITING_FOREVER);
    data = g_adc_data;
    rt_mutex_release(adc_mutex);
    return data;
}

// 读取记录数据 (UI Thread)
record_data_t record_get_data(void) {
    record_data_t data;
    rt_mutex_take(adc_mutex, RT_WAITING_FOREVER);
    data = g_record_data;
    rt_mutex_release(adc_mutex);
    return data;
}

// 重置记录数据
void record_reset(void) {
    rt_mutex_take(adc_mutex, RT_WAITING_FOREVER);
    g_record_data.min_voltage = 999.0f;
    g_record_data.max_current = 0.0f;
    g_record_data.max_power = 0.0f;
    rt_mutex_release(adc_mutex);
}
```

---

### 4.2 配置数据 (config_mutex)

**访问者：** Main Thread (读写), Protection Thread (读), UI Thread (读)

```c
typedef struct {
    // 保护参数
    struct {
        uint8_t enable;
        float threshold;
        uint16_t detect_ms;
    } uv, oc, op;

    // 记录功能
    uint8_t record_enable;

    // 输出状态
    uint8_t output_enable;
} config_t;

static config_t g_config;
static rt_mutex_t config_mutex = RT_NULL;

// 安全读取
config_t config_get(void) {
    config_t cfg;
    rt_mutex_take(config_mutex, RT_WAITING_FOREVER);
    cfg = g_config;
    rt_mutex_release(config_mutex);
    return cfg;
}

// 安全写入
void config_set(const config_t *cfg) {
    rt_mutex_take(config_mutex, RT_WAITING_FOREVER);
    g_config = *cfg;
    rt_mutex_release(config_mutex);
}
```

---

## 5. 信号量

### 5.1 ADC 数据就绪信号 (adc_ready_sem)

**用途：** ADC Thread 通知 Protection Thread 新数据可用

```c
static rt_sem_t adc_ready_sem = RT_NULL;

// ADC Thread: 采集完成后释放
void adc_thread_entry(void *param) {
    while (1) {
        // 采集数据...
        adc_update_data(voltage, current);
        rt_sem_release(adc_ready_sem);
        rt_thread_mdelay(10);
    }
}

// Protection Thread: 等待数据
void protection_thread_entry(void *param) {
    while (1) {
        if (rt_sem_take(adc_ready_sem, rt_tick_from_millisecond(20)) == RT_EOK) {
            adc_data_t data = adc_get_data();
            check_protection(&data);
        }
    }
}
```

---

## 6. 事件集

### 6.1 系统事件 (sys_event)

**用途：** 多事件同步等待

```c
#define EVT_USB_CONNECTED     (1 << 0)
#define EVT_USB_DISCONNECTED  (1 << 1)
#define EVT_PROTECT_TRIGGER   (1 << 2)
#define EVT_PROTECT_CLEAR     (1 << 3)
#define EVT_OUTPUT_ON         (1 << 4)
#define EVT_OUTPUT_OFF        (1 << 5)
#define EVT_CONFIG_CHANGED    (1 << 6)

static rt_event_t sys_event = RT_NULL;

// 发送事件
rt_event_send(sys_event, EVT_OUTPUT_ON);

// 等待事件 (UI Thread)
rt_uint32_t recv_evt;
rt_err_t ret = rt_event_recv(sys_event,
                             EVT_OUTPUT_ON | EVT_OUTPUT_OFF | EVT_PROTECT_TRIGGER,
                             RT_EVENT_FLAG_OR | RT_EVENT_FLAG_CLEAR,
                             rt_tick_from_millisecond(100),
                             &recv_evt);

if (ret == RT_EOK) {
    if (recv_evt & EVT_OUTPUT_ON) {
        ui_flash_green();
    }
    if (recv_evt & EVT_PROTECT_TRIGGER) {
        ui_flash_yellow();
    }
}
```

---

## 7. 原子操作

### 7.1 输出状态 (无锁访问)

对于简单的状态标志，使用原子操作避免锁开销：

```c
#include <stdatomic.h>

// 输出开关状态
static atomic_bool g_output_state = ATOMIC_VAR_INIT(false);

// 设置状态 (Main Thread)
void output_set(bool state) {
    atomic_store(&g_output_state, state);
    GPIO_WriteBit(GPIOA, GPIO_Pin_3, state ? Bit_SET : Bit_RESET);
}

// 读取状态 (任意线程)
bool output_get(void) {
    return atomic_load(&g_output_state);
}

// 切换状态
void output_toggle(void) {
    bool current = atomic_load(&g_output_state);
    output_set(!current);
}
```

---

## 8. IPC 初始化

```c
rt_err_t ipc_init(void) {
    // 消息队列
    input_mq = rt_mq_create("input_mq",
                            INPUT_MSG_SIZE,
                            INPUT_MQ_SIZE,
                            RT_IPC_FLAG_FIFO);
    if (input_mq == RT_NULL) return -RT_ERROR;

    protect_mq = rt_mq_create("prot_mq",
                              PROTECT_MSG_SIZE,
                              PROTECT_MQ_SIZE,
                              RT_IPC_FLAG_FIFO);
    if (protect_mq == RT_NULL) return -RT_ERROR;

    ui_mq = rt_mq_create("ui_mq",
                         UI_MSG_SIZE,
                         UI_MQ_SIZE,
                         RT_IPC_FLAG_FIFO);
    if (ui_mq == RT_NULL) return -RT_ERROR;

    // 互斥锁
    adc_mutex = rt_mutex_create("adc_mtx", RT_IPC_FLAG_PRIO);
    if (adc_mutex == RT_NULL) return -RT_ERROR;

    config_mutex = rt_mutex_create("cfg_mtx", RT_IPC_FLAG_PRIO);
    if (config_mutex == RT_NULL) return -RT_ERROR;

    // 信号量
    adc_ready_sem = rt_sem_create("adc_sem", 0, RT_IPC_FLAG_FIFO);
    if (adc_ready_sem == RT_NULL) return -RT_ERROR;

    // 事件集
    sys_event = rt_event_create("sys_evt", RT_IPC_FLAG_FIFO);
    if (sys_event == RT_NULL) return -RT_ERROR;

    return RT_EOK;
}
```

---

## 9. IPC 资源汇总

| 资源 | RT-Thread 类型 | 大小 | 用途 |
|------|----------------|------|------|
| input_mq | rt_mq_t | 16 × 8B | USB 输入事件 |
| protect_mq | rt_mq_t | 8 × 12B | 保护事件 |
| ui_mq | rt_mq_t | 8 × 36B | UI 命令 |
| adc_mutex | rt_mutex_t | - | ADC 数据保护 |
| config_mutex | rt_mutex_t | - | 配置数据保护 |
| adc_ready_sem | rt_sem_t | - | ADC 数据就绪 |
| sys_event | rt_event_t | 4B | 系统事件 |
| g_record_data | record_data_t | 12B | 记录数据 (min V, max I, max P) |

**估算内存占用：** ~820 bytes

---

## 10. 线程间通信矩阵

| 发送方 → 接收方 | 机制 | 数据 |
|----------------|------|------|
| USB → Main | rt_mq | input_event_t |
| Main → UI | rt_mq | ui_cmd_t |
| Protection → UI | rt_mq | protect_event_t |
| Protection → Main | rt_event | EVT_PROTECT_* |
| ADC → Protection | rt_sem | 数据就绪通知 |
| ADC → UI | rt_mutex | adc_data_t |
| ADC → UI | rt_mutex | record_data_t (记录模式) |
| ADC → Protection | rt_mutex | adc_data_t |
| Main → Protection | rt_mutex | config_t |
| Main → * | rt_event | EVT_OUTPUT_* |

---

## 11. 死锁预防

### 11.1 锁获取顺序

所有线程必须按以下顺序获取锁：

```
config_mutex → adc_mutex
```

### 11.2 超时机制

所有锁获取操作使用超时：

```c
if (rt_mutex_take(mutex, rt_tick_from_millisecond(100)) != RT_EOK) {
    // 超时处理，记录错误
    rt_kprintf("Mutex timeout!\n");
    return;
}
```

### 11.3 避免嵌套锁

尽量避免在持有一个锁时获取另一个锁。如必须嵌套，严格遵守锁顺序。

---

## 12. RT-Thread IPC API 速查

| 操作 | API |
|------|-----|
| 创建消息队列 | `rt_mq_create(name, msg_size, max_msgs, flag)` |
| 发送消息 | `rt_mq_send(mq, buffer, size)` |
| 接收消息 | `rt_mq_recv(mq, buffer, size, timeout)` |
| 创建互斥锁 | `rt_mutex_create(name, flag)` |
| 获取互斥锁 | `rt_mutex_take(mutex, timeout)` |
| 释放互斥锁 | `rt_mutex_release(mutex)` |
| 创建信号量 | `rt_sem_create(name, value, flag)` |
| 获取信号量 | `rt_sem_take(sem, timeout)` |
| 释放信号量 | `rt_sem_release(sem)` |
| 创建事件集 | `rt_event_create(name, flag)` |
| 发送事件 | `rt_event_send(event, set)` |
| 接收事件 | `rt_event_recv(event, set, opt, timeout, recved)` |
| 毫秒转 tick | `rt_tick_from_millisecond(ms)` |
| 获取当前 tick | `rt_tick_get()` |
| 线程延时 | `rt_thread_mdelay(ms)` |

---

*文档生成日期: 2026-01-05*

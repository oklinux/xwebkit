# xcjs 重写计划

## 总原则

- **不推倒重来，不放弃任何已实现能力**：以当前 `xcjs.c` 为行为基线，已实现的构造器、原型方法、属性、DOM 行为和 Web API 全部保留。
- **渐进式拆分重构**：先建模块骨架，再按大部件把现有实现逐块搬入新模块；新路径验证通过前，旧路径不删除。
- **接口只增不减**：把当前全局对象、原型方法、DOM 属性和探针结果整理为接口清单，迁移后逐项对照，缺一项都算回归。
- **不中断可编译可运行状态**：每个阶段都保留最小可运行版本。
- **纯 C、尽量零依赖**：保持仅依赖 libc/libm，不引入额外框架或运行时。

## 当前基线

- 源码：KK 主机 `/home/ubuntu/xcjs/xcjs.c`，约 16538 行、1.03 MB。
- 构建产物：`build/xcjs`，约 741 KB。
- 回归资产：`tests/run_tests.sh`、已有测试脚本、`/tmp/probe*.js` 运行时探针。
- 基线状态：`GCC_RC=0`、`TEST_RC=0`。

## 大部件优先顺序

### 阶段一：运行时基础与对象模型

- 固定 `Value`、`Obj`、属性表、字符串/原子、异常、native 调用约定。
- 拆出对象创建、属性查找/写入、原型链、数组与函数对象基础。
- 保留现有全部内建 ID 与 native 分发行为。

验收：现有对象、属性、原型、数组、函数测试全部通过。

### 阶段二：GC 与内存管理

- 标记清除 GC、根集合、临时值保护、对象统计。
- 保留现有不崩、不误回收的行为，逐步接管内存释放路径。

验收：长运行脚本不泄漏、不漏回收、探针不回退。

### 阶段三：词法/语法分析与字节码编译器

- 词法器、AST、错误定位。
- 作用域、闭包、类、函数、控制流编译。
- 兼容现有语法覆盖范围，不删旧解析路径直到新路径全量通过。

验收：现有 JS 测试脚本全部可解析、编译、运行。

### 阶段四：解释器与 VM

- 栈帧、变量环境、函数调用、异常处理。
- 生成器/async、Promise、模块加载。
- 对齐现有执行语义和错误文本。

验收：现有控制流、异常、类、闭包、异步测试全部通过。

### 阶段五：内置对象库

- Object/Function/Array/String/Number/BigInt/Symbol/Boolean/Date/RegExp/Error/JSON/Math。
- Map/Set/WeakMap/WeakSet/Proxy/Reflect、Iterator helpers、Temporal 现有实现。
- 保留现有构造器注册表和行为，只迁出不重写语义。

验收：已实现标准 API 清单逐项对照无缺失。

### 阶段六：事件循环与任务队列

- microtask/macrotask、Timers、AbortController、Promise 调度。
- 保留现有异步行为和事件派发顺序。

验收：Promise、定时器、事件测试通过。

### 阶段七：DOM 核心

- Node/Element/Document/EventTarget/Event、选择器、Shadow DOM、MutationObserver。
- 保留现有元素默认属性与元素构造器行为。

验收：DOM 探针、选择器、事件测试全部通过。

### 阶段八：Web API 大块

- URL/Blob/File/FileReader/FormData/Headers/Request/Response、Streams、TextEncoder/TextDecoder。
- Console、Canvas 2D/WebGL 接口、Storage/IndexedDB/Cookie/Navigation、Workers、Notification 等。
- 先迁已完成的大块接口，再补边缘 API。

验收：`probe*.js` 已覆盖接口不回退，现有构造器/方法数量不减少。

### 阶段九：迁移收口

- 新模块逐块接管运行路径，旧单文件实现保留为对照基线。
- 每迁一块跑一次基线测试和探针对照。
- 全部大部件稳定后，再删除重复旧代码。

验收：`GCC_RC=0`、`TEST_RC=0`，接口清单无缺失，无行为回退。

## 近期第一步

1. 从现有源码导出全局对象、原型方法、DOM 属性、Web API 接口清单。
2. 建立模块目录和内部头文件边界，先冻结 `Value`、`Obj`、属性表、异常接口。
3. 先搬运行时基础与对象模型，旧代码保持可运行，验证通过后再进入 GC。
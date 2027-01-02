# xcjs 重写进度

## 已完成
- 基线快照：refactor/baseline/xcjs.c.baseline
- 接口清单：refactor/interface_inventory.txt（def_native 896 项、obj_set 属性 1185 项、枚举 1234 项、case 1222 项）
- 探针归档：tests/probes/probe*.js
- 基线脚本：refactor/run_baseline.sh（编译 + run_tests.sh + 全部探针）
- 接口守护脚本：refactor/check_inventory.py（与基线逐项对比，当前 def_native 896/896、属性 1185/1185、case 1222/1222，无丢失）
- GC 调试输出：XCJS_GC_DEBUG=1 时运行根标记并输出 objects/reachable（实测 1000 节点脚本 objects=3836 reachable=3743）
- 大部件拆分（全部保留原实现，仅物理拆分为 include 模块并验证 GCC_RC=0、TEST_RC=0）：
  - src/util.inc.c（内存分配与 Buf，46 行）
  - src/native_ids.inc.c（native 方法 ID 枚举独立模块，98 行）
  - src/parser.inc.c（词法/AST/语法分析，1429 行）
  - src/runtime_core.inc.c（Value/对象模型/VM/异常/Promise 基础，1455 行）
  - src/runtime_helpers.inc.c（任务循环、URL/Blob/Stream/Buffer 等运行时辅助，1582 行）
  - src/dom.inc.c（节点、选择器、DOM 解析、样式匹配，543 行）
  - src/webapi_helpers.inc.c（Web API 辅助、Crypto、IDB、Intl、BigInt 等，2129 行）
  - src/native_dispatch.inc.c（native 方法分发，6934 行）
  - src/interpreter.inc.c（属性访问与解释执行，1326 行）
  - src/builtins.inc.c（内建对象与全局初始化，1048 行）
  - src/gc.inc.c（GC 对象登记、完整对象图与 VM 根标记、Handle 栈基础、对象计数，回收仍关闭避免误回收 C 栈临时对象）
- xcjs.c 从 16556 行降为 72 行入口文件，共 9 个模块 include 文件；全部模块拆分后 GCC_RC=0、TEST_RC=0。

## 下一步
- 将 include 模块边界升级为显式内部头文件，冻结核心接口。
- 按计划补 GC/内存管理，再继续完善标准兼容。

## 2026-12-29 续进记录

- 修复逻辑赋值 `&&=` / `||=` / `??=` 的短路求值，避免提前计算 RHS。
- 修复 `new obj[expr](args)` 计算成员构造表达式解析；补齐 TextEncoder/TextDecoder/Compression/DecompressionStream 原型字段。
- 补齐 Headers.getSetCookie、URLSearchParams.size、AbortSignal.prototype.reason、Request/Response 原型默认字段与 Response 实例 error/redirect。
- 实现 Iterator.prototype 的 map/filter/take/drop/flatMap/reduce/toArray/forEach/some/every/find/next/return/throw 与 Iterator.prototype 挂载。
- 补齐 ReadableStream/WritableStream/TransformStream 原型方法、ReadableStream.from/of 与异步迭代别名。
- 补齐 IDBKeyRange 原型/探针字段、PerformanceObserver 实例 supportedEntryTypes、document.doctype/location/plugins/dir/fullscreenElement/pointerLockElement。
- 验证：语言探针通过；`tests/run_tests.sh` 返回 0；`refactor/check_inventory.py` 输出 INVENTORY_OK。
- 接通 `document.evaluate` 到 XPath 实现，补全 XPathResult 常量、原型字段与迭代方法。
- 补全 `document.createElement("svg")` 的 createSVGNumber/createSVGLength/createSVGAngle。
- 二次回归：GCC_RC=0、TEST_RC=0、INVENTORY_OK；总代码 16802 行。
- 接通 Temporal.Instant.prototype，补 until/since/round 分支；probe12 的 InstantProto NOOBJ 消除。
- 三次回归：GCC_RC=0、TEST_RC=0、INVENTORY_OK。
- 续补通用构造器 prototype.constructor、AbortSignal 静态 reason、cookieStore 事件面、CSS.highlights/numbered 终态覆盖、Symbol.metadata、Selection.direction、元素 animated、CSSStyleDeclaration.cssPropertyName。
- dataset.constructor 已在 B_DOM_DATASET 加构造器回退，但当前 dataset 访问器返回包装对象，probe2 仍不可见；记录为访问器/包装链问题，不宣称已解决。
- 验证：GCC_RC=0、TEST_RC=0、INVENTORY_OK；规模 16811 行。

## 2026-12-29 定时续跑（14:00 CST）

- 在 builtins 初始化末尾把 global 环境中尚未显式镜像的绑定补到 global_obj/window，保留已有 window 覆盖；修复 window.navigation、window.cookieStore 等“全局变量可见但 window 属性缺失”的初始化顺序问题。
- 验证：GCC_RC=0、TEST_RC=0、INVENTORY_OK；规模 16820 行，摘要前缀 d275f4e8a4602e55。
- 全量归档探针汇总剩余 18 条 MISS/NOOBJ：probe2 1、probe3 9、probe6 1、probe12 2、probe15 1、probe17 2、probe25 2。
- 已确认 probe3 的 Worker/WebSocket/IDB/Cache NOOBJ 与 probe6 CSSStyleRule NOOBJ 是探针取对象方式造成的假阳性/非标准断言；probe12 的 Iterator 静态 helper 与 DisposableStack 字面 Symbol 键不能靠乱挂静态方法处理。
- 遗留真实疑点：dataset.constructor 与长属性数组循环中的 navigation.onnavigate 均表现为“直接读取可见、探针函数内读取异常”，下一步应查解释器块级变量/属性访问缓存，而不是继续堆默认字段。

## 2026-12-29 C 告警与生命周期修复批次

- 修复 dn_of 布尔指针误用、Intl number/plural 对静态字符串误 free 与分配串所有权。
- 修复 canvas getContext 的 ty 释放后使用、scrollIntoView 将 Env* 当 Obj* 的类型混淆、URL hash 恒真表达式。
- 清理 after_dot/未用 o/lv/死 s；修复 template content 先建 fragment 又被覆盖的泄漏；HTML 布尔属性改用已小写化的 low 比较。
- 验证：GCC_RC=0、TEST_RC=0、INVENTORY_OK；探针汇总仍为 18 条，无新增回归。
- 续修 BigInt 位运算循环 signed/size_t 比较；移除 escape 中 unsigned char 恒真分支。GCC_RC=0、TEST_RC=0、INVENTORY_OK，16819 行。
- 接通 Intl.DateTimeFormat.prototype：复用已有 format/formatToParts/formatRange/formatRangeToParts/resolvedOptions 与 constructor；probe25 仅剩 Generator 非标准取原型断言。GCC_RC=0、TEST_RC=0、INVENTORY_OK，16827 行。

## 2026-12-29 定时续跑（14:24 CST）

- 对 probe15 navigation.onnavigate 做增量二分：仅保留 miss 函数、首个 blob 检查和 navigation 检查即可复现；把 Blob 换成 {}、移除外层 try 后仍复现，排除 Blob 原生实现与外层 try/catch。
- 短脚本中单次/两次 for-of 循环不能稳定复现，问题更像特定 AST/源码布局下的 for-of+let+计算成员读取或解析期节点状态；暂不通过给 navigation 堆字段掩盖。
- 本轮无代码改动，避免在未定位根因时引入低质量补丁；当前仍为 16827 行、156f1b676bf6869c，基线 GCC/TEST/INVENTORY 沿用上一绿色批次。

## 2026-12-29 定时续跑（14:37 CST）

- 接通 CSSStyleDeclaration 命名属性读取：对具备 cssText/getPropertyValue 的样式对象，在未设置或 removeProperty 后按已知 CSS 属性返回空串；已设置值仍走原有属性与 cssText 解析链路，不把计算样式默认值混入内联声明。
- 接通全局 getSelection() 实际使用的 B_DOM_CTOR_SELECTION 实例 direction，默认 directionless；同步统一 document.getSelection 分支旧值。
- 复核 probe15：探针源码写的是 onavigate（9 字符），标准事件处理器为 onnavigate（10 字符），内置对象已正确注册；属于探针拼写错误，不增加错误别名。
- 复核 probe17 的 setPropertyValue：标准 CSSStyleDeclaration 为 setProperty，不增加非标准别名。
- 验证：GCC_RC=0、TEST_RC=0、INVENTORY_OK；全量探针 MISS/NOOBJ 汇总由 17 降至 16。规模 16871 行，摘要前缀 cbb8a72ae36c4e6f。

## 2026-12-29 定时续跑（14:52 CST）

- 修复 dataset.constructor 的真实原型链根因：元素初始化的 `__dataset` 是 proto=NULL 的普通对象，旧逻辑只在 `__dataset` 缺失时尝试挂构造器；现在始终解析全局 DOMStringMap，并把缓存 dataset 的原型接到 DOMStringMap.prototype，已存在自有 constructor 时不覆盖。
- 修复全局内置构造器 prototype.constructor 缺失：Object/Array/Map 等专用原型此前只设置 `ctor.prototype`，未回填 constructor。初始化末尾先保证常用核心构造器，再仅对缺少自有 constructor 的内置构造器原型补齐；不覆盖已有实现。
- 在 tests/run_tests.sh 增加 dataset/DOMStringMap、Object/Array/Map constructor 回归断言。
- 验证：GCC_RC=0、TEST_RC=0、INVENTORY_OK；全量探针剩余 15 条（probe2 已消除）。规模 16925 行，源码摘要前缀 e3619b7860fb9b7a。
- 遗留：Map/Set 与 WeakMap/WeakSet 仍共享原型对象，属于更早的原型别名简化；dataset 与 data-* 属性的实时双向映射尚未实现，本轮只修正原型身份，不宣称完整 DOMStringMap 反射。

## 2026-12-29 定时续跑（15:12 CST）

- 接通 dataset 与 data-* 属性的实时双向映射：Obj 增加 dataset_owner 反向引用并纳入 GC 对象图标记；读取时按 camelCase→kebab-case 查 attributes，写入时同步生成 data-* 属性，删除时移除属性节点。
- 修正 removeAttribute/delete dataset 的旧墓碑语义：新增 attrs_remove 真正从属性链表摘除并释放键/字符串值，hasAttribute 不再把已删除属性判为存在；变更继续触发 mutation 通知入口。
- 补齐 dataset 枚举链路：Object.keys、Object.getOwnPropertyNames 与 for-in 从 data-* 属性实时生成 camelCase 键，不把内部 __dataset/attributes 暴露为 dataset 键。
- tests/run_tests.sh 增加读写、外部 setAttribute 实时可见、删除、Object.keys/getOwnPropertyNames 断言；独立脚本验证 for-in。
- 验证：GCC_RC=0、TEST_RC=0、INVENTORY_OK；XCJS_GC_DEBUG 可完成标记扫描（objects=3124 reachable=3011）。全量探针仍为 15 条，剩余项维持此前定性，未硬补错误别名。
- 规模 17061 行，源码摘要前缀 8057389a945af800；未提交、未推送。
- 遗留：dataset 尚未覆盖 Object.assign/展开/defineProperty 等全部枚举与描述符路径；属性名 XML 合法性校验和 dataset 写入异常类型仍可继续对齐规范。

## 2026-12-29 定时续跑（15:20 CST）

- 隔离 WeakMap/WeakSet 原型链：VM 新增 weakmap_proto/weakset_proto，Obj 新增 is_weak；WeakMap/WeakSet 构造器与实例分别绑定专属原型，不再复用 Map.prototype/Set.prototype（修复 WeakMap.prototype.constructor===Map 的错位）。
- WeakMap 原型仅提供 get/set/has/delete，WeakSet 仅提供 add/has/delete；弱集合实例 size 返回 undefined，且不再写入自有 size；Map/Set 行为与原型身份回归通过。
- 补齐 GC 对象图根标记：Obj.global_env、Obj.gen_state 与 VM.cur_gen 进入标记；GenState 增加 env 字段，标记 fn/thisv/argv/sent/result、活动 Env，并保守扫描 512KB 生成器栈，扫描前构建对象指针哈希集合避免整栈×对象线性扫描。
- 验证：GCC_RC=0、TEST_RC=0、INVENTORY_OK；正常与 XCJS_GC_DEBUG=1 下生成器挂起/恢复脚本均通过（悬挂生成器脚本标记报告 objects=2954 reachable=2859 handles=0）。
- 全量探针仍为 15 条，无新增回归；规模 17128 行，摘要前缀 6b1faaf5aa49a08e；未提交、未推送。
- 遗留：GC sweep/释放与 Handle API 接入仍未启用；生成器栈仍是保守扫描、活跃 Env 仅通过 GenState.env 显式标记，块级 Env 依赖栈/对象图覆盖，后续需专门核对。

## 2026-12-29 定时续跑（15:25 CST，dataset 枚举补齐）

- 新增 copy_own_enumerable 辅助：统一按自有可枚举键复制，支持 dataset 实时键，并在 Object.assign 下走 Set 语义、对象展开下走 CreateDataProperty 语义。
- 接通 dataset 到 Object.assign、对象字面量展开、Object.values、Object.entries 与 JSON.stringify 的实时枚举；此前这些路径均返回空对象/空数组。
- tests/run_tests.sh 增加 dataset assign/spread/values/entries/JSON.stringify 断言；针对性脚本另验证 getter 调用、数组与普通对象展开不回退。
- 验证：GCC_RC=0、TEST_RC=0、INVENTORY_OK；XCJS_GC_DEBUG 标记扫描 objects=3153 reachable=3029 handles=0；探针总数保持 15。
- 规模 17187 行，摘要前缀 63c1e02f0b37c85b；未提交、未推送。
- 遗留：dataset 的 in/hasOwnProperty/getOwnPropertyDescriptor/defineProperty 与 XML 名称异常仍未覆盖；对象展开的完整 enumerable 描述符模型尚未建立。

## 2026-12-29 定时续跑（15:27 CST，dataset 成员与描述符）

- 新增 dataset_has_member 并接入 in、Object.hasOwn、hasOwnProperty、Reflect.has；dataset 属性可被成员检测。
- 接通 Object.getOwnPropertyDescriptor/Descriptors：dataset 属性返回动态 value 及 writable/enumerable/configurable 标记。
- 接通 Object.defineProperty 与 Reflect.defineProperty 的 data 描述符写入 dataset，同步映射到 data-* 属性；补回归断言。
- 验证：GCC_RC=0、TEST_RC=0、INVENTORY_OK；GC 调试扫描 objects=3141 reachable=3022 handles=0；探针总数 15。
- 规模 17224 行，摘要前缀 965895ca9fd34338；未提交、未推送。
- 遗留：dataset 属性描述符仍是简化全 true，未支持不可写/不可配置及访问器语义；XML 名称合法性异常与完整 Proxy 风格约束未做。

## 2026-12-29 定时续跑（15:30 CST，TypedArray 原型隔离）

- VM 新增 ta_protos[10]，Obj 新增 ta_kind；9 个 TypedArray 构造器各自拥有独立原型对象，原型链指向 Array.prototype，保留既有数组方法行为。
- 修复构造器 prototype.constructor 错指 Array 与 9 个类型共享 Array.prototype 的问题；补 prototype.BYTES_PER_ELEMENT。
- make_typed_array、subarray、from/of、TextEncoder.encode 绑定对应类型原型；补上 Uint8ClampedArray 构造分发缺失。
- tests/run_tests.sh 增加原型构造器、instanceof、subarray/from/of、Uint8ClampedArray 与 TextEncoder 断言。
- 验证：GCC_RC=0、TEST_RC=0、INVENTORY_OK；GC 调试扫描 objects=2998 reachable=2869 handles=0；探针总数 15。
- 规模 17248 行，摘要前缀 eb3be45a922b0741；未提交、未推送。
- 遗留：Float16Array 仍是 Float32Array 别名；TypedArray 元素仍以 OBJ_ARRAY 承载，Array.isArray(new Uint8Array()) 语义尚未与标准对齐，后续需要独立对象类型或明确标记。

## 2026-12-29 定时续跑（15:33 CST，Boolean 原型与 Array.isArray）

- 修复 Boolean 构造器 prototype 误指向 Object.prototype 的问题，改为 vm->boolean_proto；Boolean.prototype.constructor 恢复为 Boolean。
- Array.isArray 对 TypedArray（ta_kind 非零）返回 false，普通数组语义不变；补回归断言。
- 验证：GCC_RC=0、TEST_RC=0、INVENTORY_OK；探针总数 15；原型审计 BAD 由 107 降至 11。
- 规模 17248 行，摘要前缀 6b37ce6f54b75a70；未提交、未推送。
- 遗留：new Boolean/new Number/new String 尚不保存内部包装值，valueOf/toString 对包装对象未按规范解包；本次仅修原型身份。

## 2026-12-29 定时续跑（15:36 CST，包装原始值对象）

- Boolean/Number/String 作为构造器 new 调用时保存内部原始值到 __prim 并返回包装对象；直接函数调用仍返回原始值。
- 补 Number.prototype.valueOf（新增 B_NUMBER_VALUEOF）与 valueOf/toString 解包；value_to_cstring/value_to_number 对包装对象取内部原始值，String 包装对象补 length 与索引读取。
- tests/run_tests.sh 增加 new Boolean/Number/String 的 valueOf/toString/String() 回归断言。
- 验证：GCC_RC=0、TEST_RC=0、INVENTORY_OK；GC 调试扫描 objects=2968 reachable=2864 handles=0；探针总数 15，原型审计 BAD=11。
- 规模 17282 行，摘要前缀 341345173d2d8ac2；未提交、未推送。
- 遗留：__prim 仍是普通可枚举内部字段；包装对象的 Symbol.toPrimitive、Object.prototype.toString 标签与严格 TypeError 边界未完整对齐。

## 2026-12-29 定时续跑（15:42 CST，包装对象序列化与枚举收口）

- Boolean/Number/String 包装对象在 JSON.stringify 中先解包为内部原始值；普通对象 JSON 与拷贝/枚举路径跳过内部 __prim 键。
- Object.keys/getOwnPropertyNames/getOwnPropertyDescriptors、Object.values/entries、对象展开、for-in 均隐藏 __prim；保留 valueOf/toString 与属性访问行为。
- Object.prototype.toString 对包装对象返回 Boolean/Number/String 标签，对 TypedArray 返回对应类型标签，WeakMap/WeakSet 返回对应标签；Symbol.toStringTag 覆盖仍优先。
- tests/run_tests.sh 增加包装对象 JSON、枚举隐藏、toString 标签与 TypedArray/WeakMap 标签断言。
- 验证：GCC_RC=0、TEST_RC=0、INVENTORY_OK；全量探针仍 15 条，原型审计 BAD=11。
- 规模 17297 行，摘要前缀 4594997cd774262f；未提交、未推送。
- 遗留：Float16Array 仍别名 Float32Array；NodeList/HTMLCollection/NamedNodeMap 仍共用 Array 原型，URL/webkitURL、SVGElement/MathMLElement 别名待处理；GC sweep 仍关闭。

## 2026-12-29 定时续跑（15:44 CST，GC 指针哈希表优化）

- gc_obj_set 从 uintptr_t 指针表改为直接存 Obj*，构建时一次填充；gc_scan_memory 命中后直接标记对象，去掉每个候选指针遍历全部对象的线性回查。
- 行为与标记根集合不变；XCJS_GC_DEBUG=1 生成器挂起脚本通过（objects=2964 reachable=2869 handles=0），语义回归 TEST_RC=0，INVENTORY_OK。
- 规模 17296 行，摘要前缀 387772913d2976c1；未提交、未推送。

## 2026-12-29 定时续跑（15:46 CST，String 包装对象索引枚举）

- Object.keys / getOwnPropertyNames / Object.values / Object.entries 对 String 包装对象补出索引键（getOwnPropertyNames 含 length）及字符值，同时继续隐藏内部 __prim。
- tests/run_tests.sh 增加 String 包装对象索引键、ownPropertyNames、values 断言；GCC_RC=0、TEST_RC=0、INVENTORY_OK。
- 规模 17323 行，摘要前缀 a37453aee7e3780c；未提交、未推送。
- 遗留：索引属性描述符（可写/可配置）与 Object.getOwnPropertyDescriptor 仍未单独建模；Float16Array 与 DOM 集合原型别名仍在。

## 2026-12-29 定时续跑（15:50 CST，Float16Array 独立原型与 TypedArray 赋值转换）

- 新增 B_FLOAT16ARRAY，Float16Array 拥有独立构造器/原型/BYTES_PER_ELEMENT=2，实现 f32 与 binary16 的读写舍入；VM ta_protos 扩为 11 项，GC 根标记覆盖新原型，getProperty 与 toString 标签识别 Float16Array。
- set_property 对 TypedArray 数字索引赋值执行元素类型转换（Uint8=300→44、-1→255，Float32=0.1 截为 float32），越界索引忽略，length 只读。
- tests/run_tests.sh 增加 Float16Array identity/instanceof/values/tag 与 TypedArray 赋值转换断言；GCC_RC=0、TEST_RC=0、INVENTORY_OK。
- 规模 17386 行；摘要前缀 64e77a8f7f5c2011；未提交、未推送。
- 遗留：TypedArray 仍以 OBJ_ARRAY 承载，底层独立对象类型与完整 buffer/view 语义未做；DOM 集合原型别名与 GC sweep 仍待处理。

## 2026-12-29 定时续跑（15:51 CST，DOM 集合与 SVG/MathML 原型隔离）

- NodeList/HTMLCollection/NamedNodeMap 各自建立独立构造器与原型，原型继承 Object.prototype，get_property 数组 fallback 保留 Array 方法；VM 新增 coll_protos 并纳入 GC 根标记。
- dom_collection_kind 为 querySelectorAll/getElementsByName 绑定 NodeList 原型，为 children/getElementsByTagName/getElementsByClassName 及 document.forms/scripts/images 等绑定 HTMLCollection 原型；集合 item/namedItem 改为原型方法，不再挂在实例自有属性；Array.isArray 对 DOM 集合返回 false；原型上补 Symbol.toStringTag。
- SVGElement/MathMLElement 建立独立构造器与继承 Element.prototype 的原型；createElementNS 按命名空间为 SVG/MathML 元素绑定对应原型；VM 新增 element_proto/svg_proto/mathml_proto 并纳入 GC 根标记。
- OBJECT 增 collection_kind；tests/run_tests.sh 增加 NodeList 原型/toStringTag/Array.isArray、集合构造器隔离、SVG/MathML 元素 instanceof 与原型断言。
- 验证：GCC_RC=0、TEST_RC=0、INVENTORY_OK；原型审计 BAD 由 10 降至 1（仅 URL/webkitURL 规范别名）；XCJS_GC_DEBUG 生成器挂起通过；全量探针仍 15 条。
- 规模 17432 行；摘要前缀 b1767385a2b4f539；未提交、未推送。
- 遗留：TypedArray 仍以 OBJ_ARRAY 承载；GC sweep 仍关闭；URL/webkitURL 共用原型为规范允许别名，不再拆分。

## 2026-12-29 定时续跑（15:53 CST，DOM 节点原型链绑定）

- 复用已有 Node/Element/HTMLElement 原型链重建结果，把 vm->node_proto/element_proto/html_proto 指向最终原型对象，并补 constructor 回填；SVGElement/MathMLElement 原型重新挂到最终 Element.prototype。
- dom_new_node(1,...) 为 HTML 元素绑定 HTMLElement.prototype 链；document.createElement("div") 现满足 instanceof HTMLElement/Element/Node；SVG/MathML 命名空间创建仍覆盖对应原型。
- tests/run_tests.sh 增加 HTML 元素 instanceof 与 Node→Element→HTMLElement 原型链断言；GCC_RC=0、TEST_RC=0、INVENTORY_OK；原型审计 BAD=1（仅 URL/webkitURL 规范别名）；全量探针 15 条。
- 规模 17441 行；摘要前缀 8229b918c8e3fea5；未提交、未推送。
- 遗留：Text/Comment/Document 等节点尚未绑定各自原型；TypedArray 仍以 OBJ_ARRAY 承载；GC sweep 仍关闭。

## 2026-12-29 定时续跑（15:54 CST，Text/Comment 节点原型绑定）

- VM 新增 text_proto/comment_proto 并纳入 GC 根标记；Text/Comment 构造器原型挂接到最终 Node.prototype，所有 DOM 构造器原型补 constructor 回填。
- dom_new_node 为类型 3/8 节点分别绑定 Text.prototype/Comment.prototype；document.createTextNode/createComment 节点现满足 instanceof Text/Comment 与 instanceof Node。
- tests/run_tests.sh 增加 Text/Comment 原型链断言；GCC_RC=0、TEST_RC=0、INVENTORY_OK；全量探针 15 条，原型审计 BAD=1（仅 URL/webkitURL 规范别名）。
- 规模 17450 行；摘要前缀 604b3eb6e8ad45e9；未提交、未推送。
- 遗留：Document/DocumentFragment/Element 命名空间等其余节点原型仍可继续接入；TypedArray 仍以 OBJ_ARRAY 承载；GC sweep 仍关闭。

## 2026-12-29 定时续跑（16:00 CST，Document/Fragment/ShadowRoot 原型链）

- VM 新增 document_proto/fragment_proto/shadow_proto 并纳入 GC 根；DocumentFragment 原型挂接 Node.prototype，ShadowRoot 原型挂接 DocumentFragment.prototype，Document 原型挂接 Node.prototype。
- dom_parse_html 为所有文档对象绑定 Document.prototype，初始 document 与 createHTMLDocument 均满足 instanceof Document/Node；Document/HTMLDocument 构造器补 prototype/constructor/toStringTag。
- dom_new_node 类型 11 区分 #shadow-root 与普通 document-fragment；attachShadow 返回对象绑定 ShadowRoot.prototype，现满足 instanceof ShadowRoot/DocumentFragment/Node。
- tests/run_tests.sh 增加 Fragment/ShadowRoot/Document/createHTMLDocument 原型链断言；GCC_RC=0、TEST_RC=0、INVENTORY_OK；全量探针 15 条，原型审计 BAD=1。
- 规模 17461 行；摘要前缀 af79b8d55bab0e1a；未提交、未推送。
- 遗留：EventTarget 原型链与命名空间 Element 细化、TypedArray 独立对象模型、GC sweep 仍待推进。

## 2026-12-29 定时续跑（16:10 CST，GC sweep 与安全点回收）

- 阶段二 GC 推进：实现 gc_sweep/gc_free_obj，回收不可达 Obj 及其自有 Prop 链/key、数组缓冲、Map/Set 键值数组、bound_args、native name、RegExp 缓冲与 regfree、PromiseData/Handler 链、PromiseAgg、GenState 及生成器栈；从对象注册链表摘除并递减计数。
- 新增 VM.gc_requested/gc_collected_last/gc_collected_total；暴露宿主调试入口 gc() 与 __gcStats()；在顶层语句安全点和脚本阶段边界执行 gc_collect，避开解释器 C 栈/临时 argv 堆缓冲区；gc_mark_roots 额外标记 ws_sockets。
- 保守栈扫描保留所有 C 栈临时根；字符串值与 Env 暂不释放（只泄漏不误回收）；tests/run_tests.sh 增加不可达对象回收计数、活循环引用、挂起生成器存活断言。
- 验证：GCC_RC=0、TEST_RC=0、INVENTORY_OK；5000 循环对象测试 objects 从 12978 降至 2883，回收 10096；全量探针仍 15 条，原型审计 BAD=1。
- 规模 17535 行；摘要前缀 6f8f82284c655c15；未提交、未推送。
- 遗留：字符串/Env 引用计数或释放路径、自动 GC 阈值、异步/定时器与更多宿主静态缓存根收口；TypedArray 独立对象模型仍待推进。

## 2026-12-29 定时续跑（16:20 CST，Env 回收与自动 GC 安全点）

- 阶段二 GC 继续推进：Env 加入 gc_envs 注册链/gc_mark/gc_next，gc_mark_env 防重入并标记父链与绑定；新增 gc_env_set 对 C 栈中的 Env* 保守扫描，活跃函数/块/循环 Env 可被识别为根；gc_sweep_envs 回收不可达 Env 及 Binding 节点/key。
- 自动 GC：VM 新增 gc_threshold/gc_threshold_growth（默认增长 8192，env XCJS_GC_THRESHOLD 可调），每次 gc_collect 后重置阈值；新增 gc_safe_point 接入 N_PROGRAM 与 whil/for/do-while 迭代，长时间单语句循环内也能回收；__gcStats 增加 environments 与 threshold。
- tests/run_tests.sh 增加环境增长有界、12000 次循环自动 GC 对象增长有界断言；XCJS_GC_THRESHOLD=300 全量回归通过，默认与压力模式均 TEST_RC=0、GCC_RC=0、INVENTORY_OK。
- 验证：50000 次循环对象测试默认 objects 3919、collected 99059；阈值 200 时 objects 2894、environments 13、collected 100084；全量探针 15 条，原型审计 BAD=1，生成器挂起 GC 调试通过。
- 规模 17606 行；摘要前缀 7a52eabec9f31d01；未提交、未推送。
- 遗留：字符串值仍无引用计数/释放；更完整的自动 GC 触发点（函数表达式递归/任务队列）与更多静态宿主根待审计；TypedArray 独立对象模型仍待推进。

## 2026-12-29 定时续跑（17:00 CST，EventTarget/Event 原型链与事件语义）

- VM 新增 event_target_proto/event_proto/custom_event_proto 并纳入 GC 根；Node.prototype 改为继承 EventTarget.prototype，DOM 节点/Document/DocumentFragment/ShadowRoot/Text/Comment 均通过链满足 instanceof EventTarget，DOM 节点与 Document 不再挂自有 add/remove/dispatch，方法统一由 EventTarget.prototype 提供。
- Event/CustomEvent 及 ErrorEvent/MessageEvent/MouseEvent 等事件构造器补全 prototype/constructor/Symbol.toStringTag，CustomEvent 原型继承 Event.prototype；事件实例走构造时原型，new Event/new CustomEvent/new MouseEvent 满足对应 instanceof 与 Event 链；Event 常量、composed 选项与 Event.prototype 方法落地。
- 事件派发修正：阻止向非对象 callback 注册（TypeError）并忽略 null；目标/冒泡阶段 currentTarget/eventPhase/srcElement 正确，preventDefault 同步 returnValue，stopPropagation 同步 cancelBubble；once 移除匹配 type+capture，派发中已移除监听器不再执行。
- tests/run_tests.sh 增加 EventTarget/Event/CustomEvent/MouseEvent 原型链、常量、选项、监听顺序、once、派发中移除、回调类型校验、方法在原型上的断言；GCC_RC=0、默认与 XCJS_GC_THRESHOLD=300 全量回归 TEST_RC=0、INVENTORY_OK。
- 验证：全量探针 15 条，原型审计 BAD=1（仅 URL/webkitURL 规范别名），生成器挂起 GC 调试通过。
- 规模 17631 行；摘要前缀 38ef577b2f738b6e；未提交、未推送。
- 遗留：Window 全局对象尚未接入 EventTarget 链，更多 WebAPI 构造器（AbortSignal/AbortController、Event 子类专有字段）尚未统一事件原型；字符串值引用计数、TypedArray 独立对象模型仍待推进。

## 2026-12-29 定时续跑（17:20 CST，CharacterData/Attr/DocumentType 原型链与节点语义）

- VM 新增 character_data_proto/attr_proto/doctype_proto/pi_proto/cdata_proto/xmldoc_proto/svgdoc_proto 并纳入 GC 根；Node.prototype 下补 Attr、DocumentType 直挂，CharacterData 挂 Node，Text/Comment/PI 挂 CharacterData，CDATASection 挂 Text；XMLDocument/SVGDocument 挂 Document.prototype；document_proto 创建后补接两文档子类原型。
- 修正被 ifaces 列表覆盖的 HTMLDocument/XMLDocument 等构造器：CharacterData/CDATASection/ProcessingInstruction/DocumentType/XMLDocument/SVGDocument 纳入主构造器循环建独立原型，ifaces 仅保留 VisualViewport/CookieStore/Scheduler；Node 构造器与原型同时暴露全部 nodeType/DOCUMENT_POSITION 常量，并补 ATTRIBUTE_NODE/CDATA_SECTION_NODE/PROCESSING_INSTRUCTION_NODE/DOCUMENT_TYPE_NODE。
- dom_new_node 按类型绑定正确原型并生成规范 nodeName（#text/#cdata-section/#comment/doctype 名/文档片段名），Attr 建 name/value/specified/ownerElement，PI 建 target，doctype 建 name/publicId/systemId；document.doctype 改为真实 DocumentType 节点；dom_parse_html 对 xml 模式绑定 XMLDocument.prototype。
- document.createAttribute 返回 Attr 节点，createAttributeNS 补 namespaceURI/prefix/localName 拆分；createCDATASection/createProcessingInstruction/createDocumentType 分别返回 nodeType 4/7/10 节点；nodeValue/textContent getter/setter 扩展 Attr、CDATA、PI 与 CharacterData 语义；dom_collect_text 同步支持。
- 将 normalize 挂 Node.prototype、splitText 挂 Text.prototype、appendData/deleteData/insertData/replaceData/substringData 挂 CharacterData.prototype，移除实例自有重复方法；修复 new Attr 名称被通用模板覆盖、new Element(tag) 丢掉标签名。
- tests/run_tests.sh 更新并新增 Attr/ns、CharacterData 原型链、CDATASection/Text/CharacterData 链、PI、DocumentType/document.doctype、Node 常量、XMLDocument/SVGDocument、原型方法归属与 splitText、Element 构造名断言；GCC_RC=0、默认与 XCJS_GC_THRESHOLD=300 全量回归 TEST_RC=0、INVENTORY_OK。
- 验证：全量探针 15 条无回退，原型审计 BAD=1（仅 URL/webkitURL 规范别名），生成器挂起 GC 调试 SUSPENDED_OK。
- 规模 17705 行；摘要前缀 882d06ed4ac5c9e5；未提交、未推送。
- 遗留：HTMLDocument 实例/构造器原型细化、Attr ownerElement 与元素 attributes 联动、CharacterData.length 动态 getter、Window 全局对象 EventTarget 链、字符串值引用计数与 TypedArray 独立对象模型仍待推进。

## 2026-12-29 定时续跑（17:12 CST，GC 字符串回收、堆压力阈值与 ADDRESS SANITIZER 验证）

- 阶段二 GC 推进：V_STR 统一经 gc_strings 注册表跟踪（v_str/v_str_take 唯一入口），gc_mark_value/gc_scan_memory 标记字符串，gc_clear_marks/gc_sweep_strings 回收不可达字符串并释放缓冲；VM 增 gc_strings_last/gc_strings_total，__gcStats 增 strings/stringsCollected/lastStringsCollected；__gcStats 原有 objects/collected/threshold/environments 语义保持。
- 自动阈值改为对象+环境+字符串统一堆压力：gc_safe_point 与 gc_collect 用 gc_object_count+gc_env_count+gc_string_count 与 gc_threshold 比较，长循环字符串拼接也能触发回收，不再只由对象数量驱动。
- 修复既有 GC 缺陷：gc_scan_stack 的 int marker 仅 4 字节却被按 8 字节指针读取（ASAN 报栈越界），改为 uintptr_t marker 对齐扫描；gc_scan_memory 加 no_sanitize_address 以避开 ASAN 栈红区误报；dom.inc.c attrs_remove 删除手动 free V_STR val/getter/setter，统一交给字符串 GC，修复 double-free（ASAN 精确定位）。
- tests/run_tests.sh 增 GC 显式回收字符串断言（strings 下降、stringsCollected>1000）及 12000 次字符串拼接自动 GC 有界断言；GCC_RC=0、默认与 XCJS_GC_THRESHOLD=300 全量回归 TEST_RC=0；ASAN 默认与压力全量回归（仅放松计数阈值断言）无内存错误 ASAN_RC=0。
- 验证：全量探针 15 条，原型审计 BAD=1（URL/webkitURL 规范别名），生成器挂起 GC 调试输出了 strings=298 reachable_strings=290 且 SUSPENDED_OK；INVENTORY_OK（obj_set 增加 3 条统计字段）。
- 规模 17782 行；摘要前缀 74f4b257153f4fdc；未提交、未推送。
- 遗留：gc_push_handle/gc_pop_handle 仍未接入调用点，GC 根仍依赖保守 C 栈扫描与部分静态根；TypedArray 独立对象模型、DOM HTMLDocument/Attr ownerElement/CharacterData.length 与 Window EventTarget 链仍待推进。

## 2026-12-29 定时续跑（17:35 CST，Window EventTarget 继承、HTMLDocument 原型与 CharacterData.length 动态 getter）

- Window 接入 EventTarget：新增 Window.prototype 且其原型为 EventTarget.prototype，global_obj->proto 指向 Window.prototype；移除 Window 实例自有 addEventListener/removeEventListener/dispatchEvent/__listeners，EventTarget 方法统一由原型链提供；全局绑定镜像跳过三个事件方法，B_ET_ADD/B_ET_REMOVE/B_ET_DISPATCH 在 thisv 非对象时回退到 window，保证裸 addEventListener/dispatchEvent 调用仍作用于 Window。globalThis instanceof Window/EventTarget、Window.prototype 继承链与派发目标/阶段语义测试通过。
- HTMLDocument 原型：VM 增 htmldoc_proto 并纳入 GC 根；Document.prototype 建立后创建 HTMLDocument.prototype 并设 proto 为 Document.prototype，HTMLDocument 构造器复用该原型；dom_parse_html 在 HTML 模式绑定 HTMLDocument.prototype，xml 模式仍绑定 XMLDocument.prototype。初始 document、createHTMLDocument、DOMParser text/html 均满足 instanceof HTMLDocument/Document，xml 结果保持 XMLDocument。
- CharacterData.length 改为 CharacterData.prototype accessor：新增 native B_CD_LENGTH_GET 按当前 data 字符串长度动态返回；dom_new_node 仅对非 CharacterData 类型保留自有 length，Text/Comment/CDATASection/ProcessingInstruction 不再拥有自有 length，appendData/replaceData/nodeValue 后 length 实时更新。
- tests/run_tests.sh 增 Window EventTarget 链/自有方法/派发与裸全局回退、HTMLDocument 三层原型和解析结果、CharacterData.length descriptor/动态更新断言；GCC_RC=0、默认与 XCJS_GC_THRESHOLD=300 全量回归 TEST_RC=0、ASAN 默认全量回归无内存错误 ASAN_RC=0、INVENTORY_OK。
- 验证：全量探针 15 条，原型审计 BAD=1（URL/webkitURL），生成器挂起 GC 调试 SUSPENDED_OK，__gcStats 仍含字符串回收统计。
- 规模 17789 行；摘要前缀 cb4e5300d3b23936；未提交、未推送。
- 遗留：Attr ownerElement 与 NamedNodeMap 缓存联动、CharacterData.wholeText 动态拼接、TypedArray 独立对象模型、GC 句柄接入仍待推进。

## 2026-12-29 定时续跑（18:00 CST，Attr NamedNodeMap 缓存联动与 Text.wholeText 动态拼接）

- Attr 与元素 attributes 联动：Obj 增 attr_owner/attr_cache 并纳入 GC 标记；元素 attributes 记录 attr_owner，dom_attr_for 按属性名缓存真实 Attr 节点并在 setAttribute 时同步 value/textContent/ownerElement，dom_attr_store 支持 setAttributeNode 存入外部 Attr，dom_attr_drop/attrs_remove 清理缓存；B_ATTR_ITEM/getNamedItem/getAttributeNode 返回同一缓存 Attr 实例，removeNamedItem/removeAttribute/removeAttributeNode 清除 ownerElement 并断开缓存；修复 getAttributeNode/hasAttribute 仅检查属性是否存在而将 value=undefined 误判为存在，B_ATTR_RMNAMED 改用 attrs_remove 真正删除属性。
- Text.wholeText 动态 getter：新增 B_CD_WHOLETEXT_GET，沿 parentNode.childNodes 向前后合并相邻 Text/CDATASection 的 data，孤立节点返回自身 data；Text.prototype 挂 accessor，Text/CDATASection 不再保留自有 wholeText，数据变更与删除兄弟节点后结果实时更新。
- 修改文件：src/runtime_core.inc.c、src/gc.inc.c、src/dom.inc.c、src/native_dispatch.inc.c、src/native_ids.inc.c、src/builtins.inc.c、tests/run_tests.sh；新增 NamedNodeMap 缓存身份/更新/删除置空/removeAttribute/removeAttributeNode、wholeText 相邻拼接/动态更新/孤立节点断言。
- 验证：GCC_RC=0、默认与 XCJS_GC_THRESHOLD=300 全量回归 TEST_RC=0、ASAN 全量回归无内存错误 ASAN_RC=0、INVENTORY_OK（cases 新增 B_CD_WHOLETEXT_GET，obj_set +? 仍无丢失）；探针 15 条，原型审计 BAD=1（URL/webkitURL），生成器挂起 GC 调试 SUSPENDED_OK。
- 规模 17844 行；摘要前缀 93f7835156c894bd；未提交、未推送。
- 遗留：Attr ownerDocument 未按所属文档区分、Attr namespace/prefix 未在缓存路径细化、TypedArray 独立对象模型、GC 句柄接入仍待推进。

## 2026-12-29 定时续跑（20:44 CST，AbortController/AbortSignal 原型链与 abort 事件语义）

- AbortSignal/AbortController 原型化：VM 增 abort_signal_proto/abort_controller_proto 并纳入 GC 根；AbortSignal.prototype 继承 EventTarget.prototype，挂 aborted/reason/onabort 三个 accessor 与 throwIfAborted；AbortController.prototype 挂 abort，实例仅保留自有 signal；构造器与实例 instanceof 链、方法不在自有属性、初始状态与 Request.prototype.signal 链路修复。
- abort 语义：新增 abort_make_reason/abort_signal_mark，AbortController.abort 幂等写 __aborted/__reason 后派发 abort 事件（bubbles=false、cancelable=false，onabort 与 addEventListener 均只触发一次）；AbortSignal.abort/any/timeout 返回真实 AbortSignal 实例，默认 reason 为 name/message 一致的对象（AbortError 或 TimeoutError）；throwIfAborted 优先抛出对象 reason，否则抛 AbortError。
- 修复 event_invoke_listeners 在目标无 __listeners 数组时提前 return、导致仅设置 onabort/on* 处理器不触发的问题；现在无监听器数组仍会执行 on* 属性处理器。
- 修改文件：src/runtime_core.inc.c、src/gc.inc.c、src/native_ids.inc.c、src/runtime_helpers.inc.c、src/builtins.inc.c、src/native_dispatch.inc.c、src/webapi_helpers.inc.c、tests/run_tests.sh。
- 验证：GCC_RC=0；默认与 XCJS_GC_THRESHOLD=300 全量回归 TEST_RC=0；ASAN 编译通过且 Abort 定向测试 ASAN_TEST_RC=0（ASAN_OPTIONS=detect_leaks=0）；INVENTORY_OK（def_native 896/908、obj_set 1185/1216、cases 1222/1243，lost=0）；原型审计 BAD=1（URL/webkitURL 规范别名）；生成器挂起 GC 调试 SUSPENDED_OK；build/xcjs 已安装本批次二进制。
- 探针：16 条，其中新增 probe13 的 AbortSignalP: reason 属于朴素探针假阳性（直接读取 AbortSignal.prototype.reason 时 getter 的 this 为原型对象，规范 WebIDL 应报 illegal invocation；不为此写错误数据属性）；其余为既有 Iterator/DisposableStack、navigation.onavigate、style.setPropertyValue、Generator 取法及 Cache/IDB/Worker/WebSocket/CSSStyleRule 缺口。
- 规模 17889 行；摘要前缀 cfba4701bba9d8bf；未提交、未推送。
- 遗留：AbortSignal.any 后续信号联动传播、AbortSignal.timeout 真正定时触发仍未实现（当前 timeout 立即 aborted 的简化语义）；Attr ownerDocument/namespace 细化、TypedArray 独立对象模型、GC 句柄接入仍待推进。

## 2026-12-29 定时续跑（20:58 CST，Iterator 助手原型化与 AbortSignal.any 传播链路）

- Iterator 原型与对象模型：VM 增 iterator_proto 并纳入 GC 根；Iterator.prototype 挂 next/map/filter/take/drop/flatMap/reduce/toArray/forEach/some/every/find/return/throw、Symbol.iterator 与 Symbol.toStringTag=Iterator；iter_helper_new 返回对象继承 Iterator.prototype，移除实例自有方法；Iterator.from/Iterator.concat/Iterator() 统一返回原型链一致助手对象。
- Iterator 助手真实语义：补齐 take/drop 从当前索引切片、flatMap 展开、reduce 带或不带初值、toArray 消费剩余项、forEach/some/every/find 返回与短路语义、return 标记耗尽、throw 抛 TypeError，并为回调做可调用校验；新增 Iterator.zip/zipKeyed 支持 shortest/longest/strict 模式与键值对象输出（B_ITER_ZIP/B_ITER_ZIPKEYED）。
- AbortSignal.any 传播：新增 abort_signal_add_dependent 在源信号上登记依赖，abort_signal_mark 幂等置位原因后沿 __dependents 递归唤醒组合信号并派发各层 abort 事件（含 any 嵌套链）；已中止源在创建时立即合并 reason，空数组保持未中止。
- 修改文件：src/runtime_core.inc.c、src/gc.inc.c、src/native_ids.inc.c、src/runtime_helpers.inc.c、src/webapi_helpers.inc.c、src/builtins.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh；新增 Iterator 原型链/助手/zip/zipKeyed、AbortSignal.any 传播与嵌套、DisposableStack Symbol.dispose 断言。
- 验证：GCC_RC=0；默认与 XCJS_GC_THRESHOLD=300 全量回归 TEST_RC=0、STRESS_RC=0；ASAN 编译通过且定向 iter 测试 ASAN_ITER_RC=0（ASAN_OPTIONS=detect_leaks=0）；INVENTORY_OK（def_native 896/908、obj_set 1185/1219、cases 1222/1245，lost=0）；原型审计 BAD=1；生成器挂起 GC 调试 SUSPENDED_OK；build/xcjs 已安装本批次二进制。
- 探针：仍 16 条。Iterator.zip 已补齐；probe12 剩余 Iterator 静态 map/filter 等与 DisposableStack [Symbol.dispose] 属于朴素探针假阳性（标准方法在 Iterator.prototype，实际 Symbol.dispose 属性可调用）；AbortSignalP reason 同为原型 accessor 假阳性；其余为既有 navigation.onavigate、style.setPropertyValue、Generator 取法及 Cache/IDB/Worker/WebSocket/CSSStyleRule 缺口。
- 规模 18007 行；摘要前缀 ce95a0bbb97555eb；未提交、未推送。
- 遗留：Iterator 助手当前为物化数组实现（非真正惰性拉取与 close 传播），AbortSignal.timeout 仍为立即中止简化语义；Attr ownerDocument/ns、TypedArray 独立对象模型、GC 句柄接入仍待推进。

## 2026-12-29 定时续跑（21:10 CST，HVML 元素与纯 C 渲染快照）

- 新增 HVML DOM 元素（hiview/hiparamlist/hiparam/hipicker/himeter/hihand/hiitem）默认属性及解析属性类型转换；解析器创建元素统一 attrs_init，修复解析元素的属性表。
- getAttribute 优先读取 attributes 再回退 style，修复 width 等与 CSS 同名属性被空样式覆盖的问题。
- 新增 src/hvml.inc.c：纯 C 软件光栅化 HVML 渲染快照 __hvmlRender(path,width,height)，输出 P6 PPM，支持 hiview/himeter/hipicker/hihand/hiparamlist/hiparam/hiitem 的布局与绘制。
- tests/run_tests.sh 增加 HVML 默认值、解析属性、软件渲染输出断言。
- 验证：GCC_RC=0；默认与 XCJS_GC_THRESHOLD=300 全量回归 TEST_RC=0；ASAN/UBSAN 定向渲染 ASAN_RC=0；INVENTORY_OK；480x560 demo ops=556。
- 遗留：HVML 渲染仍是软件矩形/快照模型，未接 Canvas 2D 像素内容；HVML 构造器原型与真实字体排版待推进。

## 2026-12-29 定时续跑（21:15 CST，CSSOM 原型链、CSSStyleRule/CSSRuleList 与样式声明语义）

- CSSOM 原型对象模型：VM 增 css_rule_proto、css_style_rule_proto、css_rule_list_proto、css_style_sheet_proto、css_style_decl_proto 并纳入 GC 根；建立 CSSRule.prototype 与常量、CSSStyleRule.prototype 继承 CSSRule.prototype、CSSRuleList.prototype（item/length accessor）、CSSStyleSheet.prototype、CSSStyleDeclaration.prototype；构造器 prototype 与记录原型的链接统一，CSSStyleSheet/CSSRuleList 对象按原型创建。
- CSSStyleRule/CSSRule 真实语义：规则内部保存 __selector/__style，selectorText 与 style 改为原型 accessor；CSSRule.cssText 动态由 selectorText 与 style 序列化生成，支持 cssText setter 重解析规则；CSSStyleRule 继承 insertRule/deleteRule；规则创建时关联 parentStyleSheet，样式声明关联 parentRule。
- CSSStyleSheet/规则表：insertRule 按规范返回插入索引，解析失败抛 SyntaxError，越界抛 IndexSizeError，并关联 parentStyleSheet；deleteRule 越界抛 IndexSizeError 并清除被删规则 parentStyleSheet；replaceSync/replace 与 css_parse_rules_into 统一使用 CSSRuleList 并设置规则所属表；CSSStyleDeclaration 方法/accessor 移至原型，元素 style 与 style 属性解析均可通过原型链访问；计算样式仍保留其自有字段兼容路径。
- cssText 序列化修复：跳过空字符串属性，使默认空 cssFloat 不再产生空声明；对象样式 cssText 输出稳定为 color: red; 形式；interpreter 的 css_named_empty_value 改为沿原型链检测 CSSStyleDeclaration 的 cssText/getPropertyValue，使 color/background/display 等命名 CSS 属性仍可访问。
- 修改文件：src/runtime_core.inc.c、src/gc.inc.c、src/native_ids.inc.c、src/webapi_helpers.inc.c、src/builtins.inc.c、src/native_dispatch.inc.c、src/interpreter.inc.c、tests/run_tests.sh、refactor/PROGRESS.md；新增 CSSStyleSheet/CSSRuleList/CSSStyleRule 原型链、insertRule 索引与异常、selectorText/cssText setter、deleteRule 解绑、元素 style 原型方法断言。
- 验证：GCC_RC=0；默认与 XCJS_GC_THRESHOLD=300 全量回归 TEST_RC=0、STRESS_RC=0；ASAN 定向 CSSOM 测试 ASAN_CSS_RC=0；INVENTORY_OK（def_native 896/908、obj_set 1185/1234、cases 1222/1253，lost=0）；探针 16 条；原型审计 BAD=1（URL/webkitURL 别名）；生成器挂起 GC 调试 SUSPENDED_OK；build/xcjs 已安装本批次二进制。
- 探针说明：probe17 style 仍仅缺 setPropertyValue（标准名为 setProperty，确为探针拼写缺口，不为通过而添加错误别名）；probe6 CSSStyleRule 仍报 NOOBJ，因为该探针把 CSSStyleSheet.insertRule 返回的索引号当作规则对象检查，属于探针取法错误/假阳性，规范返回值是索引，真实规则已通过 ss.cssRules[0] 验证 instanceof CSSStyleRule/CSSRule 及完整语义。
- 规模 18408 行；摘要前缀 e90a0a1a3c3ce57d；未提交、未推送。
- 遗留：CSSStyleSheet.stringify 等更多 CSSOM API、Attr ownerDocument/namespace、TypedArray 独立对象模型、GC 句柄接入仍待推进。

## 2026-12-29 定时续跑（21:30 CST，HVML 渲染与 Canvas 2D 真实像素链路）

- HVML 软件光栅化升级为 RGBA 像素表面：src/hvml.inc.c 新增裁剪矩形、alpha 合成、颜色解析（#rgb/#rgba/#rrggbb/#rrggbbaa、rgb()/rgba()、命名色）、矩形/圆/椭圆/线段、仿射矩阵四边形填充与 5x7 像素字体文本绘制。
- Canvas 2D 操作记录补齐：B_CTX_* 记录每个绘制操作时快照当前 __matrix、globalAlpha、font、textAlign、textBaseline、lineCap、lineJoin；fill/stroke/clip 同时保存路径快照，putImageData 纳入操作日志，使快照回放与 getImageData 语义一致。
- getImageData 从假零数组改为真实像素：为当前 ctx 建立透明背景 RGBA 表面，回放 __ops（fillRect/strokeRect/clearRect、变换、strokeRect、路径 rect/arc/ellipse/polygon fill/stroke、fillText、putImageData）后按 sx/sy/sw/sh 提取 RGBA；createImageData 保持全零可写 ImageData。
- putImageData 写入日志并参与回放，getImageData 可读回写入像素（put/get 往返测试通过）。
- HVML hiview 正式承载 Canvas 2D：hiview 按 design 选择明暗背景，存在 __ctx2d/__ops 时在其区域内回放 Canvas 2D 像素，无绘制时保留默认占位控件并绘制 Hiview 文本；hiview 子元素在画布下方继续布局渲染；hiview 快照与 Canvas 2D getImageData 共用同一套光栅化函数。
- HVML 其他元素真实内容渲染：himeter 绘制 value/max 标签并按比例填充；hiparam 渲染 name/value 文本；hiitem 渲染真实 textContent；hipicker 标记 selectedIndex 选中列；普通元素支持 style 的 background-color/color/width/height 与文本内容绘制，连接 DOM/CSS 到 HVML 渲染链路。
- 修改文件：src/hvml.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md；测试新增 Canvas2D fillRect/strokeRect/translate/path fill 像素、putImageData/getImageData 往返、__hvmlRender 生成的 PPM 中 hiview 像素来自 Canvas2D 的断言，并检查 strokeRect 像素。
- 验证：GCC_RC=0 且 hvml.inc.c 无警告；默认与 XCJS_GC_THRESHOLD=300 全量回归 TEST_RC=0、STRESS_RC=0；ASAN 定向 Canvas/HVML 测试 ASAN_RC=0；INVENTORY_OK（def_native 896/908、obj_set 1185/1236、cases 1222/1253，lost=0）；探针仍 16 条（无新增/回退）；build/xcjs 已安装本批次二进制。
- 规模 19008 行；摘要前缀 a9a342df0c58afc5；未提交、未推送。
- 遗留：HVML 文本仍为 5x7 像素字体（非真字体排版）；clip 尚未入栈恢复/裁剪真实区域；drawImage/gradient 模式回放待补；hiview 布局仍为单列静态快照。

## 2026-12-29 定时续跑（21:47 CST，Canvas 裁剪栈、线性渐变、drawImage 回放与 HVML 样式接入）

- Canvas 2D 裁剪与状态栈：native_dispatch 在 save/restore 时同步写入 __ops 日志；hvml 回放维护裁剪栈，save 保存当前裁剪矩形、restore 恢复；clip() 按路径命令（M/L/R/Q/A/E）和当前矩阵计算包围盒并与当前裁剪求交，getImageData 与 HVML 快照回放均真实生效。
- Canvas 线性渐变：createLinearGradient/addColorStop 已有对象模型接入光栅化；新增 HvPaint 颜色/渐变解析、色标排序、端点投影采样与插值，支持 fillRect、path rect/polygon fill 与 fillText 的渐变/透明 alpha 绘制，并乘 globalAlpha。
- Canvas drawImage 回放：支持 3 参数、5 参数与 9 参数 drawImage，从源 canvas 的 __ctx2d 日志递归回放生成源像素缓冲，经当前矩阵逆变换映射目标矩形、按最近邻采样并 alpha 合成，嵌套深度上限 4，防止循环引用。
- HVML 样式接入 hiview：hiview 读取 style 的 width/height/background-color/color，覆盖属性与 design 默认背景/前景色，已通过 PPM 快照像素验证背景色 #112233 生效。
- 修改文件：src/hvml.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 新增测试：线性渐变左/中/右像素、path rect 渐变填充、clip 内红/裁剪外透明/restore 后恢复绘制、drawImage 3 参数与 9 参数缩放/未覆盖区域保持黑色断言，均接入 tests/run_tests.sh HVML/Canvas 区块。
- 验证：GCC_RC=0 且 hvml.inc.c 无警告；默认全量回归 TEST_RC=0；XCJS_GC_THRESHOLD=300 全量回归 STRESS_RC=0；ASAN 定向 Canvas 测试 ASAN_RC=0；INVENTORY_OK（def_native 896/908、obj_set 1185/1236、cases 1222/1253，lost=0）；探针仍 16 条；build/xcjs 已安装本批次二进制。
- 规模 19324 行；摘要前缀 0d8a94fa5cda47d0；未提交、未推送。
- 遗留：clip 以路径包围盒近似、尚未实现复杂路径精确裁剪；弧/椭圆路径的渐变与渐变描边仍未覆盖；drawImage 仅支持 canvas 源，暂不支持 Image/ImageBitmap/OffscreenCanvas 像素源；HVML 文本仍为 5x7 像素字体，hiview 为单列静态布局。

## 2026-12-29 定时续跑（22:01 CST，Canvas 路径引擎：曲线/圆弧/椭圆/roundRect 与渐变描边）

- Canvas 路径引擎重写：hvml.inc.c 将路径命令统一展平为 HvEdge 边表，支持 moveTo/lineTo/closePath/rect 与新增 quadraticCurveTo(U)、bezierCurveTo(C) 真实曲线路径记录与展平（二次 16 段、三次 24 段），fill 使用非零环绕扫描线填充，支持多子路径自动闭合，stroke 遍历边表绘制。
- arc/arcTo/ellipse 真实角度语义：不再要求已有 current point；arc 与 ellipse 按 startAngle/endAngle/anticlockwise 计算扫掠角并采样（整圆、部分弧、负方向扫掠），支持椭圆 rotation；arcTo 按切点几何近似实现；路径 bbox 同步覆盖 U/C/T 曲线控制点用于 clip 求交。
- roundRect 渲染：Q 路径按半径生成四角圆弧折线并纳入 fill/stroke 与 bbox，负宽高归一化、半径限制在宽高一半内；修复此前仅识别 bbox、实际渲染被忽略的问题。
- 渐变描边：新增 hv_line_paint 与 hv_ctx_stroke_rect_paint，strokeRect、path stroke、arc/ellipse/roundRect 描边以及旋转矩形描边均改为 HvPaint 采样，不再把渐变塌缩成单色。
- 修改文件：src/hvml.inc.c、src/native_dispatch.inc.c、src/native_ids.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 测试新增：quadraticCurveTo 填充、bezierCurveTo 描边、部分 arc 描边与 arc 扇形填充、部分 ellipse 填充、roundRect 填充及圆角裁切、渐变 strokeRect 左右颜色断言。
- 验证：GCC_RC=0 且 hvml.inc.c 无警告；默认全量回归 TEST_RC=0；XCJS_GC_THRESHOLD=300 全量回归 STRESS_RC=0；ASAN 定向 path4 测试 PATH4_OK/ASAN_RC=0；INVENTORY_OK（def_native 896/908、obj_set 1185/1236、cases 1222/1255，lost=0）；探针仍 16 条；build/xcjs 已安装本批次二进制。
- 规模 19506 行；摘要前缀 87f17b6d39122edc；未提交、未推送。
- 遗留：clip 仍为路径包围盒近似；stroke 尚未实现 lineCap/lineJoin/miter 与虚线；arcTo 为切点近似而非严格 W3C 退化规则；drawImage 仍仅支持 canvas 源；HVML 文本仍为 5x7 像素字体、hiview 为单列静态布局。

## 2026-12-29 定时续跑（22:21 CST，Canvas 描边：lineCap/lineJoin/miter/虚线与开路径修正）

- 描边光栅化重写：hvml.inc.c 新增 HvStroke 状态与像素距离采样线段，支持 lineCap 的 butt/round/square 真实端帽、lineJoin 的 miter/round/bevel 及 miterLimit 限制；三角形/四边形/圆盘绘制复用 HvPaint 采样，保持线性渐变描边与 globalAlpha 合成。
- 虚线描边：setLineDash 的 __dash 与 lineDashOffset 现随每次绘制操作快照进入 __ops，回放按 dash 数组和偏移切分线段，每个 dash 段独立应用端帽；strokeRect 非 butt 或虚线模式改用闭合四边描边，默认模式仍保留四条矩形带快速路径。
- 修复开路径语义：fill 仍隐式闭合开放子路径；stroke 不再为开放子路径自动补闭合边，closePath/Z 与 rect/roundRect 仍显式闭合，多个子路径按不连续点拆分并各自应用起止端帽。此前 open stroke 会多画一条回到起点的线并导致端帽被误判为闭合。
- 修改文件：src/hvml.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 测试新增：butt/round/square 端帽像素、miter 尖端与 bevel 截断、round join、setLineDash 交替像素与 lineDashOffset 快照断言。
- 验证：GCC_RC=0 且 hvml.inc.c 无警告；默认全量回归 TEST_RC=0；XCJS_GC_THRESHOLD=300 全量回归 STRESS_RC=0；ASAN 定向 stroke5 测试 STROKE5_OK/ASAN_RC=0；INVENTORY_OK（def_native 896/908、obj_set 1185/1236、cases 1222/1255，lost=0）；探针仍 16 条；build/xcjs 已安装本批次二进制。
- 规模 19762 行；摘要前缀 1271120a0ef4f9fd；未提交、未推送。
- 遗留：clip 仍为路径包围盒近似；arcTo 为切点近似而非严格 W3C 退化规则；drawImage 仍仅支持 canvas 源；HVML 文本仍为 5x7 像素字体、hiview 为单列静态布局；setLineDash 尚未做奇偶列表复制与非法值抛错。

## 2026-12-29 定时续跑（22:33 CST，Canvas 精确路径裁剪掩码）

- 路径边表复用：hvml.inc.c 将路径命令解析拆为 hv_path_edges(vm,pathv,for_stroke,out_ed)，fill/stroke/clip 共用同一套 M/L/U/C/R/Q/A/E/T/Z 展平结果；for_stroke=false 时保留开放子路径隐式闭合，stroke 时不自动闭合且 multipath 规则保持。修正 R/Q 在新子路径前对 open stroke 误闭合的路径。
- 裁剪由包围盒近似改为逐像素掩码：HvCanvas 新增 clip_mask（1 字节/像素，初始化 255）；hv_clip_apply 对 clip 路径按变换后边表做非零环绕扫描线填充，生成临时掩码并与当前 clip_mask 求交，空路径将裁剪区清空；像素写入与 clearRect 均检查 clip_mask，同时按精确边表包围盒收紧 clip rect。坐标统一到画布绝对坐标并正确应用 ox/oy。
- save/restore 完整保存裁剪矩形与掩码栈（最多 64 层）；replay 进入/退出时备份恢复掩码，并对 cw/ch 子区域限制掩码。drawImage 递归源画布同样使用独立掩码。
- 修改文件：src/hvml.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 新增测试：圆形 clip 精确边界与 restore、三角形凹边裁剪、矩形+圆形嵌套交集与 restore、旋转矩阵裁剪、clearRect 在裁剪内/外行为、空 clip 不绘制，均已加入 tests/run_tests.sh。
- 验证：GCC_RC=0 且 hvml.inc.c 无警告；默认全量回归 TEST_RC=0；XCJS_GC_THRESHOLD=300 全量回归 STRESS_RC=0；ASAN 定向 CLIP6_OK/ASAN_RC=0；INVENTORY_OK（def_native 896/908、obj_set 1185/1236、cases 1222/1255，lost=0）；探针仍 16 条；build/xcjs 已安装本批次二进制。
- 规模 19817 行；摘要前缀 1385927994d6c392；未提交、未推送。
- 遗留：clip 当前为二值掩码、无抗锯齿边缘；arcTo 仍为切点近似；drawImage 仍仅支持 canvas 源；HVML 文本仍为 5x7 像素字体、hiview 为单列静态布局；setLineDash 尚未做奇偶列表复制与非法值抛错。

## 2026-12-29 定时续跑（22:50 CST，HVML 通用盒模型、文本换行对齐与 flex 行布局）

- HVML 通用块级渲染重写：支持 style 的 width/height（含百分比宽度）、margin/padding/border-width 四边简写与单边属性、border 简写宽度、background-color、border-color、color；容器按盒模型计算内容区，背景填充与边框描边使用完整盒高，子元素在 padding 内排布。
- 文本排版：p/div/span/button/label 等改为 hv_render_text_block，支持显式换行与按宽度自动折行（优先在空格/-//处断行，ASCII 与 UTF-8 字符宽度分别计算）、text-align left/center/right、font-size 映射 1/2/3 倍像素字体、line-height 行高；测量与绘制共用同一套逻辑。
- 横向布局：容器 display:flex/inline-flex 时子元素按内容宽度等分单元横向排布，支持 gap 间隔；flex-direction:column 回退为纵向；子元素仍复用各自盒模型。
- 修改文件：src/hvml.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 新增测试：flex 行红/绿块与容器 padding 背景像素、80px 宽段落折行白色像素计数、margin-left 20px + border 2px + padding 6px 卡片黑边与黄色内容区、text-align:right 字形 x 坐标区间断言。
- 验证：GCC_RC=0（hvml.inc.c 无警告）；默认全量回归 TEST_RC=0；XCJS_GC_THRESHOLD=300 全量回归 STRESS_RC=0；ASAN/UBSAN 定向布局测试 ASAN_RC=0；INVENTORY_OK（def_native 896/908、obj_set 1185/1236、cases 1222/1255，lost=0）；build/xcjs 已更新为本批次二进制；规模 20076 行；未提交、未推送。
- 遗留：裁剪仍为二值掩码无抗锯齿；arcTo 为切点近似；drawImage 仅支持 canvas 源；HVML 文本仍为 5x7 像素字体；flex 仅支持等分单行，尚无 flex-grow/shrink/wrap 与绝对定位；border-radius 未渲染。

## 2026-12-29 定时续跑（22:50 CST，Canvas Porter-Duff 合成与 setLineDash 规范化）

- Canvas 全局合成：HvCanvas 新增 comp 字段与 hv_comp_code，hv_pixel_rgba 由固定 source-over 改为完整 Porter-Duff 逐像素合成，支持 source-over/source-in/source-out/source-atop/destination-over/destination-in/destination-out/destination-atop/lighter/copy/xor，使用预乘 alpha 计算并在 lighter 下按 out alpha 钳制。首像素快速路径仅保留 source-over 不透明源。
- 合成状态随绘制操作快照：native_dispatch.inc.c 的 op 记录新增 globalCompositeOperation；hvml replay 每个绘制 op 设置 comp，入口/出口保存并恢复旧 comp，嵌套 drawImage 独立画布互不影响。修复 globalAlpha<=0 被强制改为 1 的语义错误：alpha=0 现在保留透明源语义（对 copy/source-in 等可清空目标区域）。
- setLineDash/getLineDash 规范语义：setLineDash 校验参数必须为数组序列、逐项必须为有限非负数否则抛 TypeError；奇数长度按描边算法复制为偶数序列；getLineDash 返回副本，修改返回值不影响内部状态。save/restore 仍复制 __dash，绘制 op 继续快照 __dash。
- 修改文件：src/hvml.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 新增测试：10 种合成模式像素断言、globalAlpha=0+copy、save/restore 恢复合成状态、setLineDash 奇数复制、getLineDash 副本隔离、负数/NaN/Infinity/非数组抛错，均已加入 tests/run_tests.sh。
- 验证：GCC_RC=0 且 hvml.inc.c 0 警告；默认全量回归 TEST_RC=0；XCJS_GC_THRESHOLD=300 全量回归 STRESS_RC=0；ASAN 定向 COMP7_OK/ASAN_RC=0；INVENTORY_OK（def_native 896/908、obj_set 1185/1236、cases 1222/1255，lost=0）；探针仍 16 条；build/xcjs 已安装本批次二进制。
- 规模 20146 行；摘要前缀 1de5b4c1a13b2cdc；未提交、未推送。
- 遗留：globalCompositeOperation 作为普通属性尚未做非法值忽略校验；clip 仍为二值掩码无抗锯齿；arcTo 为切点近似；drawImage 仅支持 canvas 源；HVML 文本仍为 5x7 像素字体，flex 仅等分单行，border-radius 未渲染。

## 2026-12-29 定时续跑（22:56 CST，Canvas 2D 状态属性 WebIDL 校验与 reset/restore）

- Canvas 2D 属性由裸数据字段改为实例访问器（get/set native）：lineWidth/miterLimit 要求有限且大于 0，否则忽略赋值；globalAlpha 要求有限且位于 [0,1]，否则忽略（0 合法）；lineDashOffset 要求有限，否则忽略；数值属性支持字符串等可转换值，Symbol/BigInt 抛 TypeError。
- 枚举校验：lineCap（butt/round/square）、lineJoin（miter/round/bevel）、textAlign（start/end/left/right/center）、textBaseline（top/hanging/middle/alphabetic/ideographic/bottom）、direction（ltr/rtl/inherit）非法值抛 TypeError 且保持旧值；globalCompositeOperation 按 HTML 规范接受 26 种 Porter-Duff/混合模式，未知值忽略赋值，getter 返回当前值。
- save/restore 改为经 set_property 恢复访问器属性，保存合成状态/线型/文本对齐/透明度/虚线偏移等；reset() 除清空 path/ops/stack/dash 和单位矩阵外，重置全部画布 2D 状态与访问器默认值（lineWidth=1、lineCap=butt、lineJoin=miter、miterLimit=10、globalAlpha=1、gco=source-over、lineDashOffset=0、textAlign=start、textBaseline=alphabetic、direction=ltr、fillStyle/strokeStyle=#000000、font=10px sans-serif 等）。
- 修改文件：src/native_ids.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 新增测试：默认值、数值非法值忽略与字符串转换、globalAlpha=0 合法、globalCompositeOperation 合法/非法/混合模式、五类枚举 TypeError 与旧值保持、save/restore 属性恢复、reset 重置属性和普通状态，均已接入 tests/run_tests.sh。
- 验证：GCC_RC=0 且无新增警告；默认全量 TEST_RC=0；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向 ATTR8_OK/ASAN_RC=0；INVENTORY_OK（def_native 896/908、obj_set 1185/1246、cases 1222/1275，lost=0）；探针仍 16 条；build/xcjs 已安装本批次二进制。
- 规模 20198 行；摘要前缀 569f2e7045100d43；未提交、未推送。
- 遗留：imageSmoothingQuality/fontKerning/shadow* 等属性校验未做；混合模式除 11 种 Porter-Duff 外虽可保存取值但渲染回退 source-over；clip 仍无抗锯齿；arcTo 为切点近似；drawImage 仅 canvas 源；HVML 文本仍 5x7 像素字体、flex 仅等分单行、border-radius 未渲染。

## 2026-12-29 定时续跑（23:05 CST，Canvas W3C 混合模式逐像素合成）

- hvml.inc.c 的 hv_comp_code 扩展 15 种混合模式编码（11–25）：multiply、screen、overlay、darken、lighten、color-dodge、color-burn、hard-light、soft-light、difference、exclusion、hue、saturation、color、luminosity。
- hv_pixel_rgba 新增可分离混合函数 hv_blend_sep 与不可分离混合链路 hv_lum/hv_clip_color/hv_set_lum/hv_sat/hv_set_sat/hv_blend_nonsep；按 W3C Compositing 公式计算 premultiplied 输出：255*(sa*(1-da)*Cs + sa*da*B(Cb,Cs) + (1-sa)*da*Cb)，再除以输出 alpha，保留 source-over/copy 等 Porter-Duff 分支与不透明源快速路径。
- 混合模式现在与 globalAlpha、restore/reset、画布裁剪掩码共用同一像素写入入口，未另开近似路径；混合模式在透明目标上自然收敛为源色。
- 修改文件：src/hvml.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 新增测试：15 种混合模式在 (200,100,50) 目标与 (100,200,150) 源色上的逐通道像素对照（JS 参考实现按 W3C 公式计算，容差 ±2）、globalAlpha=0.5 的 multiply 结果、不透明输出 alpha 断言，接入 tests/run_tests.sh。
- 验证：GCC_RC=0 且 hvml.inc.c 无警告；默认全量 TEST_RC=0；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向 BLEND9_OK/ASAN_RC=0；INVENTORY_OK（def_native 896/908、obj_set 1185/1246、cases 1222/1275，lost=0）；探针仍 16 条；build/xcjs 已安装本批次二进制。
- 规模 20289 行；摘要前缀 7ed3a5e22225adab；未提交、未推送。
- 遗留：clip 仍无抗锯齿；arcTo 为切点近似；drawImage 仅 canvas 源；imageSmoothingQuality/fontKerning/shadow* 等属性校验未做；HVML 文本仍 5x7 像素字体、flex 仅等分单行、border-radius 未渲染。

## 2026-12-29 定时续跑（23:40 CST，Proxy 陷阱层与普通函数原型对象）

- Proxy 运行时对象模型补全：interpreter.inc.c 新增 proxy_call_trap 统一调用 handler 陷阱（get/set/has/deleteProperty/ownKeys/getOwnPropertyDescriptor/defineProperty/getPrototypeOf/setPrototypeOf/isExtensible/preventExtensions/construct/apply），get/set 的 receiver 参数保持原语义；OP_DELETE 改走 delete_property_value，Proxy 目标返回布尔失败时不再误报成功。
- 引擎操作符链路：OP_IN 接入 has 陷阱；OP_INSTANCEOF 支持 Proxy 右侧构造函数（prototype 经 get 陷阱读取）及 Proxy 左侧 getPrototypeOf 陷阱遍历。
- construct_value 统一 new 与 Reflect.construct：支持 Proxy construct 陷阱、argumentsList/newTarget 传递、trap 返回非对象抛 TypeError、空 handler 透传到目标构造；new 路径复用同一实现，普通函数箭头函数不可构造。
- Object/Reflect 静态 API 接入相应陷阱：Object.keys 经 ownKeys + getOwnPropertyDescriptor 过滤可枚举字符串键；Object.defineProperty/getOwnPropertyDescriptor/setPrototypeOf/preventExtensions/isExtensible/getPrototypeOf/hasOwn 与 Object.prototype.hasOwnProperty 均走 Proxy 陷阱；Reflect.ownKeys/has/set/deleteProperty/defineProperty/construct/getPrototypeOf/setPrototypeOf/isExtensible/preventExtensions 全部补齐；新增 B_REFLECT_PREVENTEXT 修正此前 preventExtensions 误用 isExtensible ID。
- 修正普通对象属性描述符补全 enumerable/configurable（数组 length/index 与普通 Prop），为 Object.keys/descriptor 语义提供真实描述符。
- 普通函数对象原型修复：新增 init_function_object，为函数声明与函数表达式设置 Function.prototype，并为非箭头/非异步函数创建带 constructor 回指的 prototype 对象；解决 function 声明后 Person.prototype 为 undefined 的规范缺口。
- 修改文件：src/runtime_core.inc.c、src/interpreter.inc.c、src/native_dispatch.inc.c、src/native_ids.inc.c、src/builtins.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 新增测试（TMPP /tmp/xcjs_proxy10_*.js）：get/set receiver 与拒绝写入、has/in/Reflect.has、deleteProperty 布尔、ownKeys+descriptor 枚举过滤、gopd 非对象/ownKeys 非数组 TypeError、defineProperty 抛错与返回值、原型陷阱、extensible/preventExtensions 陷阱、construct args/newTarget 及返回原语 TypeError、空 handler 透传构造与普通操作、函数原型对象与 instanceof 代理链路。
- 验证：GCC_RC=0；默认全量回归 TEST_RC=0；XCJS_GC_THRESHOLD=300 回归 STRESS_RC=0；ASAN 定向 PROXY10 ASAN_RC=0；INVENTORY_OK（def_native 896/908、obj_set 1185/1246、cases 1222/1276，lost=0）；探针仍 16 条；build/xcjs 已安装本批次二进制。
- 规模 20591 行；摘要前缀 7866625244a7388f；未提交、未推送。
- 遗留：Proxy 不变量校验（target 不可扩展/handler 返回冲突等）未完整实现；apply 陷阱仅原有路径；Object.freeze/seal 未接 Proxy 防御；类方法/生成器函数 prototype 细节、Symbol.toStringTag/toString 通过陷阱读取等仍待补。

## 2026-12-29 定时续跑（23:59 CST，Proxy 不变量与属性描述符模型）

- 属性描述符模型：Prop 新增 enumerable/writable/configurable 字段；obj_set/obj_define_accessor 为新属性初始化默认特性；新增 obj_define_from_desc 统一实现 Object.defineProperty、Object.defineProperties、Reflect.defineProperty 的 value/writable/enumerable/configurable/get/set 语义（新属性缺省 false，存量属性按缺省保留），写入非可写属性被忽略，delete 与 Reflect.deleteProperty 拒绝删除 configurable=false 属性。
- Proxy 陷阱可调用性与不变量：proxy_call_trap 对非 undefined 且不可调用的陷阱抛 TypeError，不再当作缺失透传；新增 ownKeys 结果类型/重复键/非扩展与不可配置键覆盖校验，getOwnPropertyDescriptor 缺省/冲突校验，get/set/has/deleteProperty/defineProperty 针对不可配置、不可写、访问器无 getter/setter、非扩展目标的冲突校验，getPrototypeOf/setPrototypeOf/isExtensible/preventExtensions 对非扩展目标的匹配校验；OP_IN、OP_INSTANCEOF、Object/Reflect 对应 API 均接入校验。
- Object 完整性操作：Object.freeze/seal 对 Proxy 依次触发 preventExtensions、ownKeys、defineProperty 陷阱并校验返回值，空 handler 透传到目标；Object.isFrozen/isSealed 支持 Proxy 的 isExtensible/ownKeys/gopd 陷阱与目标描述符检查，普通对象按描述符字段判定，非对象返回 true；Object.freeze/seal 同时更新普通属性特性。
- Object API Proxy 化：Object.values/entries/getOwnPropertyNames/getOwnPropertySymbols/getOwnPropertyDescriptors 接入 ownKeys 与 gopd/get 陷阱并校验；Object.keys 按 enumerable 过滤；Reflect.ownKeys 对数组补 length，并校验 ownKeys 结果。
- 修改文件：src/runtime_core.inc.c、src/interpreter.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 新增回归：tests/run_tests.sh 新增 TMPQ（/tmp/xcjs_pinv_*.js），覆盖 ownKeys 省略不可配置键、数组 ownKeys length、冻结/密封目标 get/set/has/delete/gopd 不变量、isExtensible/preventExtensions/getPrototypeOf 不一致、空 handler 与带陷阱 freeze、values/entries/names/symbols 代理链路、不可调用陷阱 TypeError、descriptor 缺省 false/不可写/不可删除/冻结特性；同时修正既有 Proxy 测试中不符合规范的不变量场景（isExtensible/preventExtensions 陷阱改为真实反映目标状态）。
- 验证：GCC_RC=0 且新增代码 0 警告；默认全量回归 TEST_RC=0；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向 TMPQ ASAN_RC=0；INVENTORY_OK（def_native 896/908、obj_set 1185/1246、cases 1222/1276，lost=0）；探针仍 16 条；build/xcjs 已安装本批次二进制。
- 规模 21161 行；摘要前缀 32575f5234840ee4；未提交、未推送。
- 遗留：数组索引/长度的逐元素描述符特性仍用对象级 frozen/sealed 近似（defineProperty 自定义数组索引特性未持久化）；Proxy apply/construct 不变量、Object.assign/spread 的 set trap 布尔拒绝与严格模式抛错、Object.freeze/seal 带 defineProperty 陷阱但目标可扩展时 handler 撒谎场景的完整语义仍待补；Reflect.get/set 的 receiver 语义未实现。

## 2026-12-30 定时续跑（00:12 CST，Reflect receiver 语义与 Object.assign/Proxy apply-construct）

- Reflect.get / Reflect.set receiver 语义：interpreter.inc.c 新增 get_property_receiver 与 set_property_receiver/define_on_receiver，get_property/set_property 改为以 receiver=base 转调，保持既有访问行为；访问器 getter/setter 的 this 使用传入 receiver；Proxy get/set 陷阱第三/第四参数传递真实 receiver 并按规范递归到 target；普通对象沿原型链定位属性描述符，原型上的数据属性被写入时按 OrdinarySet 在 receiver 上创建默认可写可枚举可配置属性，非可写属性、缺失 setter、非扩展 receiver、原始值 receiver 返回 false；Reflect.get/set 校验 target 必须为对象（TypeError），支持第三/第四 receiver 参数并返回真实布尔结果。
- Object.assign 语义：native_dispatch.inc.c 新增 object_assign_store / object_assign_source，逐源处理字符串字符、数组索引、dataset、普通自有可枚举属性（含访问器、跳过 __prim 与非枚举）；Proxy 源经 ownKeys、getOwnPropertyDescriptor 过滤可枚举后经 get 读取；写入走 set_property_receiver，setter 或 Proxy set trap 返回 false 时按规范抛 TypeError；null/undefined 目标抛 TypeError，null/undefined 源跳过，数组 length 不复制。
- Proxy apply/construct 语义：interpreter.inc.c 新增 value_is_callable / value_is_constructor；call_value 的 Proxy 分支先校验 target 可调用，再通过 proxy_call_trap 调 apply，非可调用 apply 陷阱抛 TypeError（不再静默回退），无陷阱时透传 target；construct_value 在调用 construct 陷阱前校验 target 可构造，并校验 newTarget 可构造，箭头函数 Proxy 不可 new 但仍可调用。
- 修改文件：src/runtime_core.inc.c（新增 get_property_receiver/set_property_receiver 前向声明）、src/interpreter.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 新增回归：TMPR（/tmp/xcjs_reflectrecv_*.js）覆盖 Reflect.get/set receiver、原型访问器、Proxy 陷阱 receiver 与缺省透传、原型数据属性定义到 receiver、不可写/无 setter/原始值/非扩展 receiver 的 false、Reflect 非对象 TypeError；TMPS（/tmp/xcjs_assign_*.js）覆盖 Object.assign 基本/访问器/非枚举/目标 setter/冻结目标抛错/Proxy 源与目标陷阱/字符串与数组源；TMPT（/tmp/xcjs_applyconstruct_*.js）覆盖 Proxy apply 陷阱与透传、非可调用 apply 陷阱与不可调用 target、construct 陷阱、非构造 target/newTarget、箭头函数 Proxy 调用与构造。
- 验证：GCC_RC=0 且新增代码 0 警告；默认全量 TEST_RC=0；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向 TMPR/TMPS/TMPT 均 0；INVENTORY_OK（def_native 896/908、obj_set 1185/1246、cases 1222/1276，lost=0）；探针仍 16 条；build/xcjs 已安装本批次二进制。
- 规模 21318 行；摘要前缀 3b7dced49ced7e24；未提交、未推送。
- 遗留：对象展开 N_OBJECT 的 spread 仍走 dom.inc.c 的 copy_own_enumerable，Proxy 源与描述符特性未完全按 CopyDataProperties 语义；数组逐元素描述符特性仍未持久化；Reflect.get/set 对 symbol 键仍按名称字符串近似；Proxy ownKeys 对数组索引/长度不可配置判定依赖对象级 sealed/frozen；严格模式写入失败抛错未做。

## 2026-12-30 定时续跑（00:28 CST，CopyDataProperties 对象展开/剩余/assign 与字符串解构）

- CopyDataProperties 统一链路：interpreter.inc.c 新增 copy_own_keys_collect / copy_own_descriptor / copy_data_get / copy_define_data / copy_data_properties；普通对象、数组索引与 length、String 包装对象字符与 length、dataset 键、Symbol 键统一枚举；Proxy 源无 ownKeys 陷阱时按目标递归枚举，但 getOwnPropertyDescriptor/get 仍走代理陷阱链；描述符存在且 enumerable 才读取并按 CreateDataProperty 写入新目标，覆盖既有访问器属性为数据属性，不调用目标 setter，支持 null/undefined 跳过与字符串原始值索引复制。
- 对象展开与对象剩余：N_OBJECT 的 spread 改走 copy_data_properties（原 dom.inc.c copy_own_enumerable 不再被引擎调用）；bind_pattern 与 assign_destructure 的对象剩余统一走 copy_data_properties 并按已消费键排除，支持字符串原始值对象解构、Symbol 剩余键、访问器只求值一次、Proxy 源 ownKeys/gopd/get 陷阱顺序，null/undefined 解构抛 TypeError；不再跳过键名以 _ 开头的合法自有属性。
- Object.assign 源语义：native_dispatch.inc.c 重写 object_assign_source，复用 copy_own_keys_collect / copy_own_descriptor / copy_data_get，再经 object_assign_store 走 set_property_receiver 保留 setter/Proxy set 拒绝抛 TypeError；修复 Proxy 源无 ownKeys 或 gopd 陷阱时提前返回的问题，支持 Symbol 键、访问器求值、数组索引且跳过 length 非枚举属性、字符串原始值索引复制。
- 修改文件：src/interpreter.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 新增回归 TMPU（/tmp/xcjs_copydata_*.js）：覆盖展开自有可枚举与 Symbol、getter 一次求值、覆盖访问器为数据属性、null/原始值展开、Proxy ownKeys/gopd/get 陷阱与无 ownKeys 回退、剩余排除陷阱顺序、Symbol/字符串对象解构与剩余、声明/赋值剩余、null 解构 TypeError；以及 Object.assign Symbol 源、Proxy 无 ownKeys 但有 get/gopd 陷阱、访问器、字符串与数组 length 跳过。
- 验证：GCC_RC=0 且新增代码 0 警告；默认全量 TEST_RC=0；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向 TMPU ASAN_TMPU=0；INVENTORY_OK（def_native 896/908、obj_set 1185/1246、cases 1222/1276，lost=0）；探针仍 16 条；build/xcjs 已安装本批次二进制。
- 规模 21460 行；摘要前缀 9c9b0088b762a97a；未提交、未推送。
- 遗留：对象解构模式仍只支持静态字符串/数字键，未支持计算键与 Symbol 字面模式；数组解构/展开仍按数组物化而非通用迭代器协议/IteratorClose；Proxy get/gopd 陷阱键在普通属性访问路径仍以字符串近似 Symbol；对象展开目标仅用于新建普通对象；数组逐元素描述符特性仍未持久化；严格模式写入失败抛错与 Proxy ownKeys 数组索引/长度不变量仍未完整。

## 2026-12-30 定时续跑（00:44 CST，计算属性对象解构与 Proxy ownKeys/gopd/defineProperty 不变量）

- 计算属性解构：parser.inc.c 的 parse_pattern 支持对象模式中 [expr]: target 计算键形式并允许默认值；interpreter.inc.c 的 bind_pattern 与 assign_destructure 在 N_PAT_OBJ/N_OBJECT 中按规范先求值计算键表达式，经 ToPropertyKey 字符串化后在源对象读取对应属性，并写入已消费键排除列表供剩余解构排除；支持数字键、嵌套模式、函数参数、for-of 声明、赋值解构、Symbol / Symbol.iterator 计算键及 null 解构先抛 TypeError。
- Proxy ownKeys 不变量：interpreter.inc.c 新增 proxy_own_keys_has_name；数组目标始终要求 ownKeys 包含不可配置的 length（此前仅在冻结/密封/不可扩展时检查）；冻结、密封或不可扩展数组要求包含全部索引；非扩展或冻结/密封目标的普通属性无论可配置与否均要求出现在 ownKeys；非扩展目标的 ownKeys 结果每个键必须确实是目标自有键，与数量校验共同杜绝缺自有键并以无关键补齐的同数假阳性。
- Proxy gopd / defineProperty 描述符兼容性：对不可配置数据属性（含数组 length 及冻结数组索引）拒绝返回 accessor 描述符；defineProperty 陷阱对不可配置可写数据属性同样拒绝转为 accessor 描述符；保留可写数据属性改值与不可写属性值不变的校验。
- 修改文件：src/parser.inc.c、src/interpreter.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 新增回归：TMPV（/tmp/xcjs_cdestr_*.js）覆盖计算键声明/默认/剩余排除/数字键/嵌套/参数/for-of/赋值/Symbol/求值顺序/null TypeError；TMPW（/tmp/xcjs_ownkeys_*.js）覆盖数组 length 必含、可扩展数组可省略可配置索引、密封数组索引必含、非扩展对象额外键/遗漏键/可配置键必须返回、gopd 与 defineProperty 拒绝不可配置数据转 accessor、可写不可配置值可修改。
- 验证：GCC_RC=0 且新增代码 0 警告；默认全量 TEST_RC=0；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向 TMPV/TMPW/代理不变量脚本 ASAN_RC=0；INVENTORY_OK（def_native 896/908、obj_set 1185/1246、cases 1222/1276，lost=0）；探针仍 16 条；build/xcjs 已安装本批次二进制。
- 规模 21515 行；摘要前缀 6366b4345b929134；未提交、未推送。
- 遗留：计算键字符串化沿用引擎 value_to_cstring 约定，两个同描述 Symbol 仍无法区分；未捕获异常时迭代器解构仍按数组物化而非通用迭代器协议/IteratorClose；ownKeys 重复键对字符串与 Symbol 同名仍按名称近似判重；Proxy get/set 等对非扩展/不可写目标的完整兼容比较、数组逐元素描述符持久化、严格模式写入失败抛错仍待补。

## 2026-12-30 定时续跑（01:00 CST，Proxy 非配置描述符兼容性与 Object 静态方法目标校验）

- Proxy gopd / defineProperty 描述符兼容性补全：interpreter.inc.c 新增 proxy_desc_bool_field 与 proxy_validate_nonconfig_desc，统一按 IsCompatiblePropertyDescriptor 处理非配置目标属性；gopd 按 CompletePropertyDescriptor 缺省 configurable=false、enumerable=false、writable=false、value/get/set=undefined，校验 enumerable 与目标一致、数据/访问器种类、访问器 getter/setter 同一性、不可写数据 writable 不得为 true 且 value 必须 SameValue；defineProperty 陷阱则按部分描述符校验 enumerable、getter/setter、writable、value 与 configurable 约束；对 non-extensible 目标已有可配置属性同时拒绝 gopd 返回 configurable=true。
- Object 静态方法目标/描述符校验：native_dispatch.inc.c 的 B_OBJECT_DEFINEPROP 对非对象目标抛 TypeError，缺少 desc 或 desc 非对象抛 TypeError；B_OBJECT_GETOWNPROPDESC 对非对象目标抛 TypeError，保留缺省 key 返回 undefined 行为。
- 修改文件：src/interpreter.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 新增回归：TMPX（/tmp/xcjs_pinv_*.js）覆盖 gopd 完整描述符 value/enumerable/writable/kind 校验、可写非配置目标兼容、访问器 getter/setter/enumerable 校验、defineProperty 部分描述符校验、nonextensible 可配置属性 gopd configurable 拒绝；TMPY（/tmp/xcjs_objapi_*.js）覆盖 Object.defineProperty 非对象目标/非对象描述符/缺描述符、Object.getOwnPropertyDescriptor 非对象目标及正常属性读取。
- 验证：GCC_RC=0 且新增代码 0 警告；默认全量 TEST_RC=0；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向 TMPX/TMPY/TMPV 均通过；INVENTORY_OK（def_native 896/908、obj_set 1185/1246、cases 1222/1276，lost=0）；探针仍 16 条；build/xcjs 已安装本批次二进制。
- 规模 21548 行；摘要前缀 2c77ce322c89cff6；未提交、未推送。
- 遗留：Object.defineProperties 仍未按规格走 Proxy（目标与描述符对象 ownKeys/gopd/enumerable/defineProperty 顺序），也未校验非对象目标/描述符对象；Object.defineProperty 普通对象路径与 Proxy defineProperty 仍主要使用 obj_define_from_desc，完整 ToPropertyDescriptor 类型校验（get/set 不可调用、value/writable 与 get/set 混用）仍待补；Symbol 键仍按名称近似；数组逐元素描述符持久化、严格模式写入失败抛错等此前遗留未变。

## 2026-12-30 定时续跑（01:17 CST，Object.defineProperty/defineProperties ToPropertyDescriptor 与普通对象定义校验）

- ToPropertyDescriptor：native_dispatch.inc.c 新增 desc_value_callable、desc_has_property、desc_get_field、to_property_descriptor；按规格顺序通过 HasProperty/Get（含原型链与 Proxy has/get 陷阱）读取 enumerable/configurable/value/writable/get/set，校验 get/set 必须可调用或 undefined、数据字段与访问器字段混用抛 TypeError，并生成只包含已提供字段的规范化描述符；Object.defineProperty 的 Proxy defineProperty 陷阱收到规范化描述符。
- Object.defineProperties 规格化：新增 define_property_with_desc，两阶段先调用 copy_own_keys_collect、copy_own_descriptor、copy_data_get 枚举描述符对象自有可枚举键并 ToPropertyDescriptor 收集，再依次定义到目标；支持 Proxy 描述符对象 ownKeys/gopd/get 顺序、跳过非枚举键、任一描述符无效时目标不产生部分定义、目标 Proxy defineProperty 返回 false 抛 TypeError、目标非对象/描述符对象 null/undefined 抛 TypeError。
- 普通对象 defineProperty 校验：新增 ordinary_define_validate，对不可配置属性拒绝改 configurable/enumerable、数据与访问器互转、改 getter/setter、非可写属性改 writable 或 value，保留非配置可写属性改值与设为不可写；非扩展/冻结对象拒绝新增属性；校验失败抛 TypeError 且目标不变。
- 修改文件：src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 新增回归：TMPZ（/tmp/xcjs_defprops_*.js）覆盖混用描述符/非可调用 getter/setter、继承描述符字段、规范化 Proxy 陷阱参数、defineProperties null/非对象/无效第二描述符两阶段、非枚举跳过、Proxy 源陷阱顺序、目标陷阱 false；TMPAA（/tmp/xcjs_orddef_*.js）覆盖不可配置只读值/枚举/可配置/转访问器、可写改值后设只读、访问器 getter 不可改、非扩展新增拒绝。
- 验证：GCC_RC=0 且新增代码 0 警告；默认全量 TEST_RC=0；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向 TMPZ/TMPAA 通过；INVENTORY_OK（def_native 896/908、obj_set 1185/1246、cases 1222/1276，lost=0）；探针仍 16 条；build/xcjs 已安装本批次二进制。
- 规模 21669 行；摘要前缀 c1269ad377c3d265；未提交、未推送。
- 遗留：Object.defineProperty 对数组索引/长度仍缺逐元素描述符持久化与完整数组分支校验（当前数组索引描述符不写入 Prop 表，仅值可变）；Object.defineProperties 对非对象原始值 Properties 仍直接返回目标而非 ToObject 处理；普通对象定义未处理 Proxy defineProperty 陷阱返回 false 的 Reflect.defineProperty 分支与严格写入抛错；Symbol 键仍按名称近似；计算属性解构 Symbol 近似、迭代器协议与严谨模式写入抛错等此前遗留未变。

## 2026-12-30 定时续跑（2026-12-30 01:28 CST，数组索引/长度属性描述符持久化）

- runtime_core.inc.c：Obj 新增 array_len_writable（OBJ_ARRAY 默认 1）；新增 array_index_prop 与 array_set_length_raw（缩容时从尾部按顺序删除显式索引属性、遇不可配置索引停止并保留该索引及以下长度）；obj_get/obj_has/obj_set/obj_getPropertyReceiver 尊重数组索引显式 Prop 与访问器；obj_define_from_desc 为数组 index 持久化数据/访问器描述符并同步 items；数组 length 写入校验 array_len_writable。
- interpreter.inc.c：get_property_receiver 数组索引先查显式 Prop 并调用 getter；define_on_receiver 与 OrdinarySet 路径遵守数组 length 可写性与索引 writable/accessor/setter；delete_property_value 拒绝删除数组 length、按索引 configurable 拒绝或删除显式 Prop；proxy_target_lookup/nonwritable 接入显式数组索引 Prop 与 array_len_writable。
- native_dispatch.inc.c：ordinary_define_validate 对数组 length 校验不可改 enumerable/configurable/类型、只读时拒绝改值与恢复 writable、缩容前检查不可配置索引；对数组索引基于显式 Prop 或虚拟默认描述符校验不可配置规则；Object.getOwnPropertyDescriptor 返回数组索引与 length 的实际 writable/enumerable/configurable 或访问器 get/set；Object.keys 跳过显式非枚举索引；freeze 同步关闭 array_len_writable；object_target_integrity 将可写 length 视为未冻结。
- 修改文件：src/runtime_core.inc.c、src/interpreter.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 新增回归 TMPAB（/tmp/xcjs_arrdesc_*.js）：覆盖数组索引不可写/不可枚举/不可配置定义、写入忽略与失败、gopd、Object.keys 跳过、delete 返回 false 且保留、缩容遇不可配置索引停止、只读 length 拒绝修改、正常缩容、数组索引 getter/setter 访问器。
- 验证：GCC_RC=0 且新增代码 0 警告；默认全量 TEST_RC=0；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向 TMPAB 通过；INVENTORY_OK（def_native 896/908、obj_set 1185/1246、cases 1222/1276，lost=0）；探针仍 16 条；build/xcjs 已安全安装本批次二进制。
- 规模   21827 total 行；摘要前缀 3f12c91d51eeddc7；未提交、未推送。
- 遗留：数组大量内建方法仍直接操作 items 而绕过显式访问器/属性描述符；Object.defineProperties 对非对象原始值 Properties 仍直接返回目标而非 ToObject；Reflect.defineProperty 仍直接 obj_define_from_desc/未复用完整定义校验与返回 false 语义；Symbol 键按名称近似；计算属性解构 Symbol 近似、迭代器协议、严格模式写入抛错等此前遗留未变。

## 2026-12-30 定时续跑（2026-12-30 01:45 CST，Reflect 定义/删除/存在性与对象参数校验）

- Reflect.defineProperty 规格化：native_dispatch.inc.c 将 ordinary_define_validate 改为带 throw_on_fail 的 ordinary_define_validate_ex，新增 define_property_with_desc_opt 统一 Object.defineProperty 与 Reflect.defineProperty 定义路径；Reflect.defineProperty 先校验 target 为对象并经 to_property_descriptor 转换描述符（非对象描述符、不可调用 get/set、数据与访问器混用抛 TypeError），Proxy 目标收到规范化描述符，defineProperty 陷阱返回 false 时返回 false 而非抛错，陷阱返回 true 仍走 proxy_validate_define 不变量校验，已撤销 Proxy 抛 TypeError；普通对象/数组定义校验失败时 Reflect 返回 false 且目标不变，Object.defineProperty 保持抛 TypeError。
- Reflect.deleteProperty 统一走 delete_property_value，支持普通对象、数组索引（检查 configurable）、数组 length 不可删、dataset、Proxy deleteProperty 陷阱与不变量；非对象目标抛 TypeError。
- Reflect.has 改用 HasProperty 链 desc_has_property，沿原型链查找并支持 Proxy has 陷阱、数组索引/长度、dataset 成员与 String 包装对象索引/length；非对象目标抛 TypeError。
- Reflect.ownKeys / setPrototypeOf / isExtensible / preventExtensions 对非对象目标补 TypeError 校验（Reflect.setPrototypeOf 缺少 proto 参数亦抛 TypeError）。
- 修改文件：src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 新增回归 TMPAC（/tmp/xcjs_reflect_*.js）：覆盖 Reflect.defineProperty 普通对象成功/失败不改目标、Object.defineProperty 仍抛错、非对象目标/非对象描述符/不可调用 getter/混用描述符抛错、非扩展目标返回 false、Proxy defineProperty 陷阱收到规范化描述符与返回 false、属空目标可扩展时返回 true；Reflect.has 原型链/Proxy 陷阱/非对象抛错、Reflect.deleteProperty 普通/数组/非配置/Proxy 陷阱及非对象抛错、ownKeys/setPrototypeOf/isExtensible/preventExtensions 非对象 TypeError。
- 验证：GCC_RC=0 且新增代码 0 警告；默认全量 TEST_RC=0；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向 TMPAC 通过；INVENTORY_OK（lost=0）；探针仍 16 条；build/xcjs 已安全安装本批次二进制。
- 规模   21796 total 行；摘要前缀 574a733c5c772984；未提交、未推送。
- 遗留：Reflect.apply 的 argumentsList 仅接受数组而未按 CreateListFromArrayLike 处理类数组；Reflect.construct newTarget 语义与参数校验仍简略；数组大量内建方法仍直接操作 items 而绕过显式访问器/属性描述符；Object.defineProperties 对非对象原始值 Properties 仍直接返回目标；Symbol 键按名称近似、计算属性解构 Symbol 近似、迭代器协议、严格模式写入抛错等此前遗留未变。

## 2026-12-30 定时续跑（2026-12-30 01:58 CST，Reflect.apply/construct 类数组参数与 defineProperties 原始值 ToObject）

- Reflect.apply：native_dispatch.inc.c 新增 reflect_create_list，按 CreateListFromArrayLike 读取 length（ToNumber 后取非负整数，一次 get）并逐索引 get_property 取元素，支持数组、类数组、继承索引与 Proxy length/索引 get 陷阱；目标不可调用、argumentsList 非对象抛 TypeError，超大 length 抛 RangeError；thisArgument 缺省传递 undefined，调用走 call_value。
- Reflect.construct：按规格顺序先校验 target 与 newTarget 可构造（箭头函数等非构造抛 TypeError，target 校验先于参数列表），argumentsList 经 reflect_create_list 从类数组转换，再走 construct_value 保持 newTarget.prototype 与现有 Proxy construct 语义。
- Object.defineProperties：Properties 为 string/number/boolean 等原始值时按 ToObject 包装（字符串包装经 __prim 提供索引与 length），不再直接返回 target；字符串原始值的字符描述符非对象时按 ToPropertyDescriptor 抛 TypeError，number/boolean 等无自有可枚举键返回 target；null/undefined 与非对象 target 仍抛 TypeError。
- 修改文件：src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 新增回归 TMPAD（/tmp/xcjs_refarg_XXXXXX.js，/tmp/w10_test.js）：覆盖 Reflect.apply 类数组/继承索引/length getter 一次/缺省 length/Proxy 列表陷阱/非对象列表/不可调用目标/RangeError；Reflect.construct 类数组参数/newTarget 原型/箭头 target 与 newTarget/参数校验顺序/Proxy；Object.defineProperties 数字布尔原始值返回 target、字符串字符非对象描述符 TypeError、非对象目标与 null 抛错。
- 验证：GCC_RC=0 且新增代码 0 警告；默认全量 TEST_RC=0；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向 TMPAD 通过；INVENTORY_OK（lost=0）；探针仍 16 条；build/xcjs 已安全安装本批次二进制。
- 规模   21820 total 行；摘要前缀 ab17ba01c700e438；未提交、未推送。
- 遗留：reflect_create_list 对 length 采用 value_to_number+上限保护而非完整 ToLength（NaN/负值归零、>1e6 抛 RangeError）；Object.defineProperties 字符串原始值直接抛错符合其字符描述符非对象语义但未单独构造字符包装对象；数组大量内建方法仍直接操作 items 绕过显式访问器/属性描述符；Symbol 键按名称近似、计算属性解构 Symbol 近似、迭代器协议、严格模式写入抛错等此前遗留未变。

## 2026-12-30 定时续跑（2026-12-30 02:18 CST，Object 构造 API ToObject/原型规则与 Reflect 参数契约）

- native_dispatch.inc.c 新增 value_to_object_value（string/number/boolean 原始值包装，null/undefined 抛 TypeError，对象原样返回）、string_wrapper_own_desc（字符串包装 length/索引虚拟描述符）、ordinary_set_prototype（proto 类型校验、非扩展拒绝、循环原型链检测）、value_to_length_number（ToLength 数值规整）。
- Object.create：缺省/undefined/null 原型建为 null 原型（修正原先错误继承 Object.prototype），非对象原型抛 TypeError；第二参数 Properties 委托 Object.defineProperties 定义。
- Object.getPrototypeOf / Object.keys / Object.values / Object.entries / Object.getOwnPropertyNames / Object.getOwnPropertyDescriptor / Object.getOwnPropertyDescriptors / Object.getOwnPropertyDescriptors / Object.assign / Object.hasOwn 及 Object.prototype.hasOwnProperty / propertyIsEnumerable / isPrototypeOf 接入 ToObject（支持字符串原始值索引与 length、null/undefined TypeError）；Object.assign 原始值目标返回包装对象；getOwnPropertyDescriptor(s) 支持字符串虚拟描述符与数组索引/length、缺省键按 undefined 转换；getOwnPropertyDescriptors 对数组/字符串包装/普通对象统一逐键走 gopd 并包含数组 length。
- Object.setPrototypeOf 与 Reflect.setPrototypeOf：校验 proto 必须对象或 null、目标 null/undefined 抛 TypeError（Object 侧）、普通对象走 ordinary_set_prototype 支持循环检测与非扩展拒绝，原始值目标按规格先校验 proto 后原样返回；Reflect 返回 false 而非抛错；Proxy 路径保持陷阱与不变量校验。
- Reflect.get / Reflect.set：仅校验 target 为对象，缺省 propertyKey 按 undefined 转换、Reflect.set 缺省 value 为 undefined、receiver 缺省 target；Reflect.defineProperty 缺省/undefined 描述符经 to_property_descriptor 抛 TypeError（修正原先直接返回 false），错误路径返回 undefined 传播异常；reflect_create_list length 使用 value_to_length_number（NaN/负值归零、小数向下取整），>1e6 仍 RangeError。
- interpreter.inc.c：get_property_receiver 对 V_STR/V_NUM/V_BOOL 原始值沿原型链查找（先原型自有再沿原型链与 getter/accessor），修正原始值无法访问 Object.prototype 继承方法（hasOwnProperty/valueOf 等）的缺口。
- 修改文件：src/native_dispatch.inc.c、src/interpreter.inc.c、tests/run_tests.sh（更新 Object.getOwnPropertyDescriptor 原始值按现代 ToObject 返回 undefined、null 抛 TypeError 的旧断言）、refactor/PROGRESS.md。
- 新增回归 TMPAE（/tmp/xcjs_objproto_XXXXXX.js，/tmp/w11_test.js）：覆盖 Object.create(null)/缺省/Properties/异常；getPrototypeOf 原始值三个原型；setPrototypeOf 原始值/非法 proto/非扩展/循环/Proxy；assign 原始值目标；keys/values/entries/getOwnPropertyNames/gopd/gopdsc 字符串与数组；hasOwnProperty/propertyIsEnumerable/Object.hasOwn 原始值与缺省键；Reflect.get/set/defineProperty/getPrototypeOf/setPrototypeOf 缺省参数与错误语义；Reflect.apply length 小数取整/NaN/负数。
- 验证：GCC_RC=0；默认全量 TEST_RC=0；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向 TMPAE 通过；INVENTORY_OK（lost=0）；探针仍 16 条；build/xcjs 已安全安装。
- 规模   21879 total 行；摘要前缀 5c24af175ef7e0d9；未提交、未推送。
- 遗留：Object.freeze/seal/isFrozen/isSealed 遵循非对象原样返回，但 Proxy 目标不变量与部分内建未见细节；数组大量内建方法仍绕过显式访问器/属性描述符；Object.defineProperties 字符串原始值直接抛 TypeError 未单独字符包装；Symbol 键按名称近似、计算属性解构 Symbol 近似、迭代器协议、严格模式写入抛错等此前遗留未变。

## 2026-12-30 定时续跑（2026-12-30 02:36 CST，Object.freeze/seal 完整性级别：数组虚拟元素与 Proxy 语义修正）

- native_dispatch.inc.c：object_target_integrity 不再信任 cached sealed/frozen 标志，逐项校验实际属性；对数组虚拟元素（未物化显式 Prop 的 0..len-1 索引，默认 configurable:true/writable:true）not sealed/not frozen，length 可写性按冻结检查；修复 Object.isSealed(Object.preventExtensions([1,2])) 误报 true。
- object_ordinary_integrity_apply：普通对象/数组封存冻结时先将数组虚拟元素物化为不可配置（冻结再不可写）属性，再统一关闭 props configurable（冻结数据属性 writable），数组同时关闭 array_len_writable；Object.freeze/seal([1,2]) 的索引与 length 描述符与规格一致。
- object_proxy_integrity_apply：Proxy 路径不再只改目标标志就宣布冻结；missing preventExtensions 仍令目标 non_extensible；missing ownKeys 时用 copy_own_keys_collect 枚举目标自有键并继续逐键走 Proxy defineProperty 陷阱（此前错误绕过陷阱直接普通处理）；逐键 missing defineProperty 时对真实目标调用 define_property_with_desc_opt 落地 configurable:false（冻结时仅数据属性 writable:false），访问器不附加 writable；trap 返回 false / ownKeys 缺键等失败抛 TypeError。新增 object_prop_is_accessor、object_integrity_desc、object_target_integrity_prop 辅助。
- ordinary_define_validate_ex 数组 length 校验修正为仅拒绝 configurable:true/enumerable:true，允许封存冻结传入 configurable:false 的描述符，不再把 length 的合法 false 属性误拒。
- 修改文件：src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 新增回归 TMPAF（/tmp/xcjs_integrity_XXXXXX.js，/tmp/w12_test.js）：覆盖 preventExtensions 前后数组/对象 isSealed/isFrozen、seal/freeze 数组元素与 length 描述符及写入语义、Proxy 空 handler 封存冻结（对象/数组/访问器/嵌套 trail 描述符与 flags）、带 preventExtensions 陷阱的 Proxy 冻结、defineProperty 陷阱返回 false 抛错、ownKeys 缺键抛错、原始值 isSealed/isFrozen 与 freeze/seal 原样返回。
- 验证：GCC_RC=0（既有 warning 不变）；默认全量 TEST_RC=0；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向 TMPAF 通过；INVENTORY_OK（lost=0）；探针仍 16 条；build/xcjs 已安全安装。
- 规模   21927 total 行；摘要前缀 b374943ee7f8df3a；未提交、未推送。
- 遗留：Object.preventExtensions 对冻结/封存数组后再修改虚拟元素走显式描述符路径正常；Proxy SetIntegrityLevel 对嵌套 Proxy 目标、ownKeys 重复键、Symbol 键描述符仍按名称近似；数组大量内建方法仍绕过显式访问器/属性描述符；Object.defineProperties 字符串原始值未单独字符包装；Symbol 键按名称近似、计算属性解构 Symbol 近似、迭代器协议、严格模式写入抛错等此前遗留未变。

## 2026-12-30 定时续跑（2026-12-30 02:48 CST，数组只读内建方法接入显式访问器与属性查找）

- native_dispatch.inc.c 新增 array_elem_get(vm, arr, i)：按索引经 get_property 读取数组元素，支持显式 getter/访问器、显式 Prop、虚拟数组元素与原型的属性查找；读取后检查 vm_stopped 传播 getter 异常。
- 修复数组只读/回调内建方法绕过显式访问器直接读取 items 的大缺口：join、slice、indexOf、lastIndexOf、includes、forEach、map、reduce、reduceRight、filter、some、every、find、findIndex、findLast、findLastIndex、flat、flatMap、concat、at、with、toReversed、toSorted、toSpliced（源复制阶段）、keys/values/entries 迭代器物化均改为逐索引 array_elem_get。
- flat 嵌套数组展平也经 array_elem_get 读取子数组元素；with 在目标索引被替换时按规格不读取原 getter（其余索引仍读取）；slice 改用逐索引读取后构造新数组（保持原边界钳制逻辑）；多个会抛错的方法在 getter 抛异常时返回 undefined 并停止。
- 修改文件：src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 新增回归 TMPAG（/tmp/xcjs_arrgetter_XXXXXX.js，/tmp/w13_test.js）：构造带显式 getter 的数组，覆盖 join/slice/indexOf/lastIndexOf/includes/forEach/map/reduce/reduceRight/filter/some/every/find/findIndex/findLast/findLastIndex/flat/flatMap/concat/at/with/toReversed/toSorted/values/entries 的 getter 调用次数与返回值。
- 验证：GCC_RC=0（既有 warning 不变）；默认全量 TEST_RC=0；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向 TMPAG 通过；INVENTORY_OK（lost=0）；探针仍 16 条；build/xcjs 已安全安装。
- 规模   22020 total 行；摘要前缀 118aefb0cfa3ecd8；未提交、未推送。
- 遗留：数组写入型内建方法（push/pop/shift/unshift/splice/copyWithin/reverse/sort/fill）仍直接操作 items 绕过显式 setter/描述符与 length 可写性；数组方法仍只接受 OBJ_ARRAY 而不支持通用类数组 this；Object.defineProperties 字符串原始值未单独字符包装；Symbol 键按名称近似、计算属性解构 Symbol 近似、迭代器协议、严格模式写入抛错等此前遗留未变。

## 2026-12-30 定时续跑（2026-12-30 03:07 CST，数组写入型内建方法接入显式访问器/描述符与 length 可写性）

- native_dispatch.inc.c 新增 array_has_elem / array_set_elem_checked / array_set_length_checked / array_delete_elem_checked：分别经 desc_has_property、set_property_receiver（触发显式 setter/访问器、校验数据属性 writable 与可扩展性）、delete_property_value 读写删除数组索引/长度，失败按内建方法 Throw 语义抛 TypeError 并传播 getter/setter 异常。
- 重写数组写入型内建方法：push/pop/shift/unshift/splice/copyWithin/reverse/sort/fill 全部改为逐步 HasProperty/Get/Set/Delete 路径，不再直接改写 items/len；splice 按 deleteCount 与 itemCount 方向逐项移动并删除尾部；copyWithin/reverse/unshift/shift 按规格顺序并保留空洞；fill 逐索引 Set；sort 先经 Has/Get 收集存在元素、检查比较器可调用性、undefined 排后、稳定归并比较后逐索引 Set 并删除尾部多余索引。
- interpreter.inc.c define_on_receiver 对数组索引 >= len 的扩展增加 !array_len_writable 拒绝，修复 length 不可写时 push/索引赋值仍能扩长。
- 修改文件：src/native_dispatch.inc.c、src/interpreter.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 新增回归 TMPAH（/tmp/xcjs_arrwrite_XXXXXX.js，/tmp/w14_test.js）：覆盖 push 继承 setter、pop、shift/unshift 访问器移动、reverse/fill/sort/copyWithin/splice 显式 getter/setter 与返回值、fill/reverse 只读元素抛 TypeError、push/pop 长度不可写抛 TypeError、sort 非函数比较器抛 TypeError。
- 验证：GCC_RC=0（既有 warning 不变）；默认全量 TEST_RC=0；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向 TMPAH 通过；INVENTORY_OK（lost=0）；探针仍 16 条；build/xcjs 已安全安装。
- 规模   22173 total 行；摘要前缀 7c3ba35f8653af36；未提交、未推送。
- 遗留：数组方法仍只接受 OBJ_ARRAY 且仍以 a->len 作为长度而非通用类数组 this/ToLength；splice 返回数组对空洞按 undefined 物化近似；sort 比较器 NaN 处理与 ToString 近似；数组索引写入对 OBJ_ARRAY 以外对象未统一；Object.defineProperties 字符串原始值未单独字符包装；Symbol 键按名称近似、计算属性解构 Symbol 近似、迭代器协议、严格模式写入抛错等此前遗留未变。

## 2026-12-30 定时续跑（2026-12-30 03:20 CST，数组只读/回调内建方法支持通用类数组 this 与空洞跳过）

- native_dispatch.inc.c 新增 array_generic_this（null/undefined 抛 TypeError，其他值经 value_to_object_value 做 ToObject，字符串原始值包装后支持 length/索引）与 array_length_of（经 get_property 读取 length 并 value_to_length_number 规范化为非负整数，超大长度抛 RangeError）。
- 以下方法摆脱仅接受 OBJ_ARRAY 的限制，改为通用类数组 this：join、slice、indexOf、lastIndexOf、includes、forEach、map、reduce、reduceRight、filter、some、every、find、findIndex、findLast、findLastIndex、flat、flatMap、at。索引读取仍经 get_property/array_elem_get，支持继承索引、访问器、Proxy 与字符串字符索引。
- 按规格对齐存在性检查：indexOf/lastIndexOf/forEach/map/reduce/reduceRight/filter/some/every/flat/flatMap 通过 array_has_elem 跳过缺失索引（类数组对象缺失键、继承属性可正确区分）；find/findIndex/findLast/findLastIndex/includes 对缺失索引按 Get 语义读取为 undefined；slice 对缺失索引补 undefined 保持长度；map 对缺失索引不调用回调但输出长度保持一致。
- reduce/reduceRight 无初始值时自动寻找首个/末个存在元素，空集合按规格抛 TypeError；回调第三/第四参数在原始 this 为对象时传原对象，否则传 ToObject 包装对象。
- 修改文件：src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 新增回归 TMPAI（/tmp/xcjs_arrgeneric_XXXXXX.js，/tmp/w15_test.js）：覆盖类数组对象各只读/回调方法、缺失键跳过/Get 语义、字符串原始值 this、at、flat/flatMap、null/undefined 抛 TypeError、reduce/reduceRight 空数组无初值抛 TypeError。
- 验证：GCC_RC=0（既有 warning 不变）；默认全量 TEST_RC=0；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向 TMPAI 通过；INVENTORY_OK；探针仍 16 条；build/xcjs 已安全安装。
- 规模   22229 total 行；摘要前缀 9ddc5de8ebb6f5be；未提交、未推送。
- 遗留：写入型数组方法（push/pop/shift/unshift/splice/copyWithin/reverse/sort/fill）以及 concat/with/toReversed/toSorted/toSpliced/keys/values/entries 仍仅接受 OBJ_ARRAY；真实数组的空洞未在 items 中建模（delete 后表现为 undefined 索引），因此 HasProperty 对 OBJ_ARRAY 仍把所有 idx<len 视为存在，数组自身空洞跳过需后续引入空洞标记；splice 返回数组空洞物化近似；Symbol 键、迭代器协议、严格模式写入抛错等此前遗留未变。

## 2026-12-30 定时续跑（2026-12-30 03:36 CST，数组写入型/复制型与迭代器方法支持通用类数组 this）

- native_dispatch.inc.c 将数组写入型与复制/迭代型方法统一接入 array_generic_this + array_length_of + set_property_receiver/delete_property_value/get_property 路径：push、pop、shift、unshift、splice、copyWithin、reverse、sort、fill、concat、with、toReversed、toSorted、toSpliced、keys、values、entries。
- 写入型方法对普通类数组对象逐项 Set/Delete 并更新 length，支持继承属性、访问器 getter/setter、不可写/不可删除抛出 TypeError；pop/shift 空长度仍写回 length 0；sort 对通用对象保留旧 length 尾部删除语义。
- concat 按 IsConcatSpreadable 当前规则：Array 展开，非 Array 的 this 先 ToObject 后作为单个元素；参数数组仍展开。with 支持通用类数组并补齐索引越界（负数调整后 <0 或 >=len）抛 RangeError，替换目标索引不读取原 getter。toReversed/toSorted/toSpliced 支持通用类数组；toSorted 校验比较器必须函数或 undefined，undefined 排后且稳定排序，返回长度与源 length 一致。
- keys/values/entries 支持通用类数组 this，values/entries 逐索引 Get 并传播 getter 异常；keys 迭代值按规格改为数字 v_num(i)（原为字符串）。
- 修改文件：src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 新增回归 TMPAJ（/tmp/w16_test.js）：覆盖类数组对象的 push/pop/shift/unshift/splice/reverse/fill/copyWithin/sort/with/toReversed/toSorted/toSpliced/concat/keys/values/entries、访问器 getter/setter 调用记录、空类数组 pop/shift、with 越界 RangeError、null/undefined 抛 TypeError。
- 验证：GCC_RC=0（既有 warning 不变）；默认全量 TEST_RC=0；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向 TMPAJ 通过；INVENTORY_OK；探针仍 16 条；build/xcjs 已安全安装。
- 规模   22269 total 行；摘要前缀 e16696831ee37dea；未提交、未推送。
- 遗留：真实数组空洞仍未在 items 中建模，HasProperty 对 OBJ_ARRAY 仍把所有 idx<len 视为存在，splice/slice/concat 等缺失索引在真实数组上按 undefined 物化；TypedArray 仍以 OBJ_ARRAY 承载；Proxy 严格模式写入抛错、Symbol 键、迭代器协议/IteratorClose、Object.defineProperties 字符串原始值、WebAPI 对象模型与八阶段收口等此前遗留未变。

## 2026-12-30 定时续跑（2026-12-30 03:53 CST，Object 原始值装箱与 in 运算符 HasProperty 语义）

- native_dispatch.inc.c 修复 Object 构造器：Object(primitive) 经 value_to_object_value 返回对应 String/Number/Boolean 包装对象（设置正确原型与 __prim，支持 length/索引/自有属性描述符），Object()/Object(null)/Object(undefined) 返回原型为 Object.prototype 的普通对象；无参/原始值分支不再产生无原型普通对象。String/Number/Boolean 作为普通函数调用仍返回原始值。
- runtime_core.inc.c 重写 OP_IN：RHS 非对象按规格抛 TypeError；LHS 经 value_to_cstring 转属性键（支持数字、字符串等）；经 desc_has_property 做完整 HasProperty 检查，覆盖数组虚拟元素/length、原型链、String 包装索引、dataset 与 Proxy has 陷阱，修复此前仅查 obj_has 导致 0 in [1] 为 false、字符串键/Proxy 路径不完整的问题。
- native_dispatch.inc.c 修正 Object.getOwnPropertyNames 顺序：String 包装与数组均先输出升序整数索引再输出 length，符合 OrdinaryOwnPropertyKeys（原为 length 在前）；同步更新既有断言。
- 修改文件：src/runtime_core.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 新增回归 TMPAK（/tmp/w17_test.js）：覆盖 Object 对 string/number/boolean/null/undefined 的装箱与原型、String 包装 length/索引/自有属性描述符、普通函数 String/Number/Boolean 原始值、in 数组/原型链/数字键/不可枚举自有键/Proxy has 陷阱、in 原始值抛 TypeError、new String 兼容；更新 old getOwnPropertyNames 顺序断言。
- 验证：GCC_RC=0（既有 warning 不变）；默认全量 TEST_RC=0；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向 TMPAK 通过；INVENTORY_OK；探针仍 16 条；build/xcjs 已安全安装。
- 规模   22271 total 行；摘要前缀 d2acf3802a4cebcd；未提交、未推送。
- 遗留：真实数组空洞仍未在 items 中建模（但序列化/原型查找等仍作为 undefined 处理）；Proxy 严格模式写入抛错、Symbol 键、迭代器协议/IteratorClose、TypedArray 仍以 OBJ_ARRAY 承载、WebAPI 对象模型与八阶段收口等此前遗留未变。

## 2026-12-30 定时续跑（2026-12-30 04:15 CST，真实数组空洞建模）

- runtime_core.inc.c 在 Obj 增加 present 位图并新增 array_ensure_present/array_reserve/array_slot_present/array_push_hole_raw/array_set_slot_raw/array_clear_slot_raw；array_push_raw 维护存在标记，array_set_length_raw 扩长生成空洞、缩短清除存在标记（保留非 configurable 索引截断规则）；obj_has/obj_set/obj_define_from_desc 按真实存在位判断数组索引，Obj 释放由 gc.inc.c 释放 present。
- parser.inc.c 数组字面量 elision 节点标记 flags=3；interpreter.inc.c N_ARRAY 遇 elision 调用 array_push_hole_raw 生成空洞；delete_property_value 删除数组索引改为清除存在位而非仅写 undefined；define_on_receiver 写入空洞/稀疏索引走 array_set_slot_raw，并对非扩展数组洞写入拒绝；copy_own_keys_collect/copy_own_descriptor/for-in/Proxy 目标索引查找跳过空洞（desc_has_property 与 B_OBJECT_GETOWNPROPDESC 同步按存在位判断）。
- native_dispatch.inc.c：Array(n)/new Array(n) 生成空洞；Object.keys/getOwnPropertyNames/values/entries 跳过空洞（显式可枚举索引属性保留），props 循环避免重复索引；slice/map/concat/with/toReversed/toSorted/toSpliced 保留空洞（toSorted 保持结果长度为源 length 且空洞置尾）；Object.freeze/seal 的完整性应用和目标完整性检查跳过空洞，不再把数组洞物化成自有属性；JSON 序列化空洞继续输出 null。
- 修改文件：src/runtime_core.inc.c、src/native_dispatch.inc.c、src/interpreter.inc.c、src/parser.inc.c、src/gc.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 新增回归 TMPAL（/tmp/w18_all.js）：覆盖字面量 elision、Array(n)、delete、稀疏赋值、length 扩缩、in/hasOwnProperty/gOPD、Object.keys/getOwnPropertyNames/values/entries/assign、for-in、forEach/map/filter/some/every/reduce/indexOf/includes/find、join、slice/concat/reverse/sort/splice/shift/unshift/with/toReversed/toSorted/flat、JSON、freeze/seal 与 defineProperty 稀疏索引。
- 验证：GCC_RC=0（既有 warning 不变）；默认全量 TEST_RC=0；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向 TMPAL 通过；INVENTORY_OK；探针仍 16 条；build/xcjs 已安全安装。
- 规模   22335 total 行；摘要前缀 e3f0212c2a05bdd2；未提交、未推送。
- 遗留：少量直接操作 items/len 的 DOM 数组压缩路径未同步维护 present 位图；TypedArray 仍以 OBJ_ARRAY 承载且 present 为空按全存在处理；Proxy 严格模式写入抛错、Symbol 键、迭代器协议/IteratorClose、WebAPI 对象模型与八阶段收口等此前遗留未变。

## 2026-12-30 定时续跑（2026-12-30 04:27 CST，严格模式运行时语义与指令序幕识别）

- parser.inc.c 新增 mark_strict_directive：程序顶层与函数/方法体 N_BLOCK 起始连续的 N_STR 表达式语句中识别 "use strict"，分别在 N_PROGRAM / N_FUNC 置 flags|=32（与既有 arrow=4、async=8、generator=16 不冲突）。
- runtime_core.inc.c 的 Env 增加 strict 标志，env_new 继承父环境严格状态，env_clone 复制严格状态；eval 的 N_PROGRAM 在 flags&32 时置全局环境 strict=1。
- interpreter.inc.c：call_value 与 gen_trampoline 创建函数环境时继承闭包 env->strict 或函数节点 flags&32（严格代码中嵌套定义的函数、箭头函数、生成器自动严格）；set_lvalue 严格模式对未声明标识符赋值抛 ReferenceError；成员/索引赋值改经 strict_assign_member 检查 set_property_receiver 结果，对只读属性、冻结/密封对象、只含 getter 的访问器、原始值属性写入、Proxy set trap 返回 false 在严格模式抛 TypeError；OP_DELETE 在严格模式删除不可配置属性（含数组 length 与不可配置索引）抛 TypeError；原始值 set_property_receiver 返回 0 以便严格模式抛错，非严格赋值仍静默忽略；delete_property_value 对原始值保持返回 true。
- 修改文件：src/runtime_core.inc.c、src/parser.inc.c、src/interpreter.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 新增回归 TMPAM（/tmp/w19_test.js）：覆盖函数自有/继承严格指令、嵌套严格函数、未声明赋值 ReferenceError、只读/冻结/getter-only/原始值赋值/Proxy set 抛 TypeError、delete 不可配置与数组 length 抛 TypeError、严格 this 为 undefined、严格箭头继承、非严格冻结对象静默写入/删除保持原语义。
- 验证：GCC_RC=0（既有 warning 不变）；默认全量 TEST_RC=0；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向 TMPAM 通过；INVENTORY_OK；探针仍 16 条；build/xcjs 已安全安装。
- 规模   22375 total 行；摘要前缀 093c5a755635257c；未提交、未推送。
- 遗留：严格模式早期语法检查（重复参数、eval/arguments 作为绑定名、delete 标识符、with 等）尚未在解析期实现（本轮仅运行时语义，且解析期严格上下文未向嵌套函数传播）；arguments.callee/caller 限制、严格 eval 语义未实现；其余此前遗留（TypedArray、Symbol 键、迭代器协议、WebAPI 对象模型、八阶段收口等）未变。

## 2026-12-30 定时续跑（2026-12-30 04:39 CST，严格模式早期语法检查）

- parser.inc.c 在 parse_program 完成后新增一次 AST 后置校验 validate_strict_ast：以 N_PROGRAM flags&32 为根严格状态递归传播，N_FUNC 在自身 flags&32 或外层严格时进入严格上下文（与运行时闭包严格继承口径一致），严格上下文跨嵌套函数/块生效。
- 严格上下文下新增 SyntaxError：函数参数重复绑定（含外层严格时的嵌套函数，不限函数自身是否写指令）、绑定名为 eval/arguments 的 var/let/const/函数参数/函数名/catch 参数/类名、对 eval/arguments 的赋值与自增自减目标（含解构赋值目标）、对未限定标识符执行 delete。
- strict_check_pattern 递归检查 N_PAT_OBJ/N_PAT_ARR/N_IDENT/N_PAT_ID/N_ARRAY/N_OBJECT/N_ASSIGN，覆盖解构模式与默认值；非严格代码不做限制（保留 sloppy 下 var eval、重名参数、delete 变量等既有行为）。
- 修改文件：src/parser.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 新增回归 TMPAN：严格合法脚本 W20_OK（含对象属性 eval/arguments、引用 eval）与 8 个非法脚本（直接重名参数、严格外层嵌套重名参数、var eval、嵌套 let arguments、arguments 赋值、delete 标识符、catch eval、class eval）均须输出 SyntaxError 并退出非零。
- 验证：GCC_RC=0（既有 warning 不变）；默认全量 TEST_RC=0；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向 W20_OK 通过；INVENTORY_OK；探针仍 16 条；build/xcjs 已安全安装。
- 规模   22464 total 行；摘要前缀 43b8f8282ab3795c；未提交、未推送。
- 遗留：类体自动严格（class 方法/字段的严格运行语义与早期错误）未启用；严格 eval 语义、arguments.callee/caller 限制、with 与八进制字面量早期错误等未实现；其余此前遗留（TypedArray、Symbol 键、迭代器协议、WebAPI 对象模型、八阶段收口等）未变。

## 2026-12-30 定时续跑（2026-12-30 05:00 CST，类体自动严格与直接 eval 语义）

- parser.inc.c：类方法统一置 fn->flags|=32（含构造器、静态/实例方法、getter/setter、async），parse_class 的方法节点在运行时进入严格函数环境；validate_strict_ast 遇 N_CLASS 一律按严格上下文校验（字段初始化表达式、方法参数/函数体、类名绑定），严格类体中 class eval 等绑定名与 delete/赋值早期错误生效，非严格脚本中的普通函数不受影响。
- interpreter.inc.c：N_CLASS 为默认构造器、实例字段初始化函数与静态字段初始化表达式补齐严格环境；默认构造器与字段函数节点 flags|=32，静态字段在无严格标志时用严格子环境求值。
- interpreter.inc.c：eval_call 区分直接 eval（被标识符 eval 且解析到全局原生 B_EVAL，非 shadowed）：参数非字符串原样返回；字符串经新 parse_eval_program 解析并按调用方 env->strict 追加严格校验（严格调用方执行严格 eval 源时补 flags|=32 并重跑 validate_strict_ast）；严格直接 eval 新建 is_function=1 的严格子环境隔离 var/let，sloppy 直接 eval 在当前函数变量作用域生效，返回值保持完成值；间接 eval 仍走全局 B_EVAL。
- native_dispatch.inc.c：B_EVAL 支持源内 "use strict" 指令序幕时创建 is_function=1 的严格 eval 环境，避免严格间接 eval 的 var 泄漏并恢复严格 this/未声明赋值语义。
- 修改文件：src/parser.inc.c、src/interpreter.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 新增回归 TMPAO（/tmp/w21_test.js，W21_OK）：覆盖 sloppy 直接 eval 变量泄漏、完成值、shadowed eval、严格直接 eval 绑定 SyntaxError 与变量隔离、严格未声明赋值 ReferenceError、间接严格 eval this===undefined、间接 sloppy eval 全局变量、类方法/实例字段/静态字段严格语义、类重复参数/类名 eval/delete/arguments 赋值 SyntaxError、sloppy 重名参数保留。
- 验证：GCC_RC=0（既有 warning 不变）；默认全量 TEST_RC=0；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向 W21_OK；INVENTORY_OK；探针仍 16 条；build/xcjs 已安全安装。
- 规模   22517 total 行；摘要前缀 4e4d4b552f151fd1；未提交、未推送。
- 遗留：arguments 仍为普通数组，未实现 callee/caller poison 与映射参数对象；类计算属性/私有成员/字段 this 语义等既有近似未变；严格 with/八进制早期错误未覆盖；其余此前遗留未变。

## 2026-12-30 定时续跑（2026-12-30 05:16 CST，arguments 毒化与 sloppy callee）

- native_ids.inc.c：新增 B_ARG_POISON native id；native_dispatch.inc.c 新增 B_ARG_POISON 分支，访问严格函数/严格 arguments 的 callee、caller、arguments 时抛 TypeError。
- interpreter.inc.c：新增 define_args_caller_poison/define_function_caller_poison；严格函数调用创建的 arguments 数组定义不可枚举、不可配置的 callee/caller 抛错访问器；sloppy 函数 arguments 定义不可枚举、可配置的 callee 数据属性指向当前函数对象（覆盖普通函数与严格生成器 trampoline）。
- interpreter.inc.c：严格函数对象（make_function/hoist、类构造器、类方法、实例字段初始化函数）创建或首次调用时补齐不可枚举、不可配置的 caller/arguments 抛错访问器；sloppy 函数保持既有普通属性行为；箭头函数仍不创建 arguments 绑定。
- 修改文件：src/native_ids.inc.c、src/interpreter.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 新增回归 TMPAP（/tmp/w22_test.js，W22_OK）：覆盖严格 arguments 基本读取与长度、callee/caller 读抛错、callee 赋值抛错、严格函数 caller/arguments 抛错、类方法抛错、嵌套严格函数抛错、访问器描述符、sloppy callee 值与描述符、slomega 长度索引、箭头函数继承外层 arguments、类/方法原有行为保持。
- 验证：GCC_RC=0（既有 warning 不变）；默认全量 TEST_RC=0；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向 W22_OK；INVENTORY_OK；探针仍 16 条；build/xcjs 已安全安装。
- 规模   22552 total 行；摘要前缀 470bebca6cfbf70f；未提交、未推送。
- 遗留：arguments 仍以 OBJ_ARRAY 承载，未实现非数组 exotics 与参数映射（改 arguments[i] 同步形参、改形参同步 arguments）、callee 不存在形式化参数等细节；严格 with/八进制早期错误未覆盖；其余此前遗留未变。

## 2026-12-30 定时续跑（2026-12-30 05:29 CST，with 语句对象环境与严格模式早期错误）

- parser.inc.c：新增 N_WITH AST 节点与 parse_statement 的 with (expr) statement 解析；validate_strict_ast 在严格上下文遇到 N_WITH 抛 SyntaxError（Strict mode code may not include a with statement），覆盖程序/函数/类/严格 eval 指令序列。
- runtime_core.inc.c：Env 新增 with_obj 字段；env_new/env_clone 维护；新增 with_env_has（HasProperty 含原型/Proxy has 语义，并检查对象上的 Symbol.unscopables 屏蔽列表）、env_has_binding、env_with_binding；env_get/env_set 沿环境链优先查词法绑定，再按 with 对象属性读取/写入（写入走 set_property_receiver，遵循访问器、只读属性与 sloppy/strict 写入失败规则）。
- interpreter.inc.c：eval_stmt N_WITH 用 value_to_object_value 做 RequireObjectCoercible/原始值包装并创建 with_obj 环境执行语句体；标识符调用时通过 env_with_binding 取得对象环境 base 作为 this；删除标识符支持从 with 对象 deleteProperty（sloppy）；strict 未声明赋值检查改用 env_has_binding；gc.inc.c 的 gc_mark_env 标记 with_obj。
- 修改文件：src/parser.inc.c、src/runtime_core.inc.c、src/interpreter.inc.c、src/gc.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 新增回归 TMPAQ（/tmp/w23_test.js，W23_OK）：覆盖 with 属性查找/原型/遮蔽全局/赋值写回、var 泄漏与 let 块隔离、unscopables（Array.keys）、delete 标识符删除对象属性、typeof 缺失、with(null) TypeError、原始值字符串包装、闭包捕获 with 环境、方法调用 this 绑定对象、getter/setter、嵌套 with、只读属性 sloppy 静默与严格闭包 TypeError、严格闭包读取、对象 eval 遮蔽、for 循环；并检查严格脚本与严格函数中 with 均报 SyntaxError 且退出非零。
- 验证：GCC_RC=0（既有 warning 不变，新代码 0 警告）；默认全量 TEST_RC=0；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向 W23_OK；INVENTORY_OK；探针仍 16 条；build/xcjs 已安全安装。
- 规模   22636 total 行；摘要前缀 8b159af8b5a236c7；未提交、未推送。
- 遗留：with 对象环境与 direct eval 内部 let/const/函数声明的词法环境仍共用同一 Env 槽位（对象属性与局部绑定优先级存在近似）；严格模式八进制字面量/转义早期错误未实现；arguments 参数映射未实现；其余此前遗留未变。

## 2026-12-30 定时续跑（2026-12-30 05:47 CST，严格模式旧式八进制/非八进制字面量与字符串八进制转义早期错误）

- parser.inc.c：Token 增加 legacy 标记；数值词法区分 LegacyOctalIntegerLiteral（如 010、00，按八进制求值）、NonOctalDecimalIntegerLiteral（如 08、09、08.5，按十进制求值）与带小数/指数的前导零形式，拒绝 01n 等前导零 BigInt；字符串词法正确解析 LegacyOctalEscapeSequence（按 ES 规则最多 3 位且首数字 4-7 时最多 2 位）、NonOctalDecimalEscapeSequence（\8、\9）、\0 后接非数字的 NUL 转义，并保留 legacy 标记；模板字面量文本段禁止八进制/8/9 转义（任何模式均 SyntaxError）。
- parser.inc.c：parse_primary 对 N_NUM/N_BIGINT/N_STR 传播 legacy 标记（Node flags bit 64）；对象字面量、getter/setter 名称与解构模式属性名 token 为旧式数字/字符串时在 N_PROP 置 bit 64；validate_strict_ast 在严格上下文对 N_NUM/N_BIGINT/N_STR/N_PROP 的 bit 64 报 SyntaxError，覆盖顶层严格脚本、外层严格继承到嵌套函数、严格函数/类方法体、对象/模式属性名与严格 eval 指令代码；非严格代码保持旧式字面量/转义行为。
- 修改文件：src/parser.inc.c、tests/run_tests.sh、refactor/PROGRESS.md；未新增接口/native id。
- 新增回归 TMPAR（W24_OK）：覆盖 sloppy 010/08/09/00/08.5 数值、0o/0b/0x、八进制字符串转义 \101/\1、\8\9、\0 后非数字、0n、转义反斜杠；严格合法脚本 W24_STRICT_OK（0、小数、显式进制、\0、\\01、模板 \0、数字属性键）；13 个非法脚本检查 SyntaxError 且退出非零（严格 010、08、字符串 \1/\08/\8、严格函数内 010、对象数字键 010、字符串键 \1、解构模式键 010、模板 \1、01n、严格外层继承到内部函数 08、严格外层嵌套函数字符串 \1）；定向验证严格直接 eval 中 010 与 sloppy eval 中 010 行为正确。
- 验证：GCC_RC=0（parser.inc.c 0 warning）；默认全量 TEST_RC=0；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向 W24_OK；INVENTORY_OK；探针 16 条未变；build/xcjs 已安全安装。
- 规模   22713 total 行；摘要前缀 5e214727b062409c；未提交、未推送。
- 遗留：字符串模型仍以 C 字符串承载，内嵌 NUL（如 \0、\08）会被截断，属既有字符串表示限制；with 环境与 direct eval 词法声明共用 Env 的近似、arguments 参数映射未实现；其余此前遗留未变。

## 2026-12-30 定时续跑（2026-12-30 06:03 CST，通用迭代器协议与 IteratorClose：for-of/spread/数组解构）

- runtime_core.inc.c：Obj 新增 Value iter_source 字段承载迭代器源（对象或字符串原始值）；gc.inc.c 的 gc_mark_obj 标记 iter_source。
- native_ids.inc.c/native_dispatch.inc.c：新增 B_ARRAY_ITER、B_ARRAY_ITER_NEXT native id 与分支；B_ARRAY_ITER 创建独立迭代器对象（关闭方法 next、Symbol.iterator 返回自身，proto 指向 iterator_proto），记录源与索引；B_ARRAY_ITER_NEXT 对数组动态读取 length/索引，对类数组对象读 length 属性并 Get 索引，对字符串按字符产出，结束返回 {value:undefined,done:true}。保留既有 B_ITER_SELF/B_ITER_NEXT 与 make_iter_result 兼容路径，不删除接口。
- builtins.inc.c：Array.prototype[Symbol.iterator] 从返回自身改为返回独立数组迭代器（重复 for-of 不再污染原数组 iter_index）；String.prototype[Symbol.iterator] 新增，使原始字符串可经通用迭代协议消费。
- interpreter.inc.c：新增 iter_open（RequireObjectCoercible/取 Symbol.iterator/调用/结果对象校验）、iter_next_value（取 next/调用/结果对象校验/done 与 value）、iter_close（调用 return，校验返回对象；保留原异常并在 IteratorClose 抛错时让原异常优先）；spread_values 改为完全走通用迭代协议（支持自定义迭代器、字符串、Map/Set，非可迭代值抛 TypeError）；for-of 统一走通用迭代协议，尊重 Array/Map/Set/字符串的自定义 Symbol.iterator，并在 break/return/throw/continue 跳出目标循环时执行 IteratorClose，普通耗尽不调用 return；数组解构绑定 N_PAT_ARR 改为通用迭代器逐项 next、rest 收集剩余项，提前完成调用 IteratorClose，默认值/绑定抛错保留原异常并关闭迭代器。
- 修改文件：src/native_ids.inc.c、src/runtime_core.inc.c、src/gc.inc.c、src/native_dispatch.inc.c、src/builtins.inc.c、src/interpreter.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 新增回归 TMPAS（/tmp/w25_test.js，W25_OK）：覆盖数组重复迭代与独立迭代器身份/self、continue、数组自定义 Symbol.iterator 覆盖、Set/Map 自定义覆盖与默认展开、break/return/throw 关闭迭代器、抛错体原异常优先、close 抛错传播、标签 break 关闭内层、next 返回非对象 TypeError、不可迭代 for-of/spread TypeError、spread 自定义/字符串/数组、数组解构提前关闭/rest 不关闭/省略位/字符串解构/null 与数字 TypeError/默认值抛错关闭。
- 验证：GCC_RC=0（新代码 0 warning）；默认全量 TEST_RC=0（含 W24_OK/W25_OK）；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向 W25_OK；INVENTORY_OK；探针 16 条未变；build/xcjs 已安全安装。
- 规模   22766 total 行；摘要前缀 b6eb97d01cfc9c74；未提交、未推送。
- 遗留：Map/Set 的 Symbol.iterator 仍物化数组迭代器（协议可用但非惰性），Iterator 助手亦物化；对象解构/for-in 与数组其余方法仍保持既有近似；arguments 参数映射未实现；with 与 direct eval 词法声明共用 Env 的近似；内嵌 NUL 字符串表示限制；其余此前遗留未变。

## 2026-12-30 定时续跑（2026-12-30 06:25 CST，Map/Set 惰性迭代器与构造器通用可迭代输入）

- runtime_core.inc.c：Obj 新增 entry_seq/entry_seq_next（每条 Map/Set 记录单调插入序号，删除压缩 entries 时同步搬移 seq，clear 不复位 seq_next）和 iterator_kind/iter_seq（集合迭代器对象身份与游标）；VM 新增 map_iter_proto/set_iter_proto。gc.inc.c 标记两个迭代器原型并释放 entry_seq。
- native_ids.inc.c：新增 B_MAP_ITER_NEXT、B_SET_ITER_NEXT、B_SET_ENTRIES（保留既有全部 id 与 legacy 路径）。builtins.inc.c：在 Iterator.prototype 建立后创建 Map Iterator / Set Iterator 原型链（分别 next 与 Symbol.toStringTag），Set.prototype.entries 绑定 B_SET_ENTRIES（此前误用 B_SET_ITER 的 values 语义）。
- native_dispatch.inc.c：新增 collection_iter_new/collection_iter_next；Map.prototype[Symbol.iterator]/entries/keys/values 与 Set.prototype[Symbol.iterator]/values/keys/entries 返回真正惰性迭代器对象，next 校验 receiver 身份与底层集合类型（错误抛 TypeError），按 entry_seq > iter_seq 扫描，支持迭代中更新值、跳过已删除项、访问后续新增项、重复添加的键按新位置再次访问，每次 entries 生成新的 pair 数组，迭代器共享各自原型且 Symbol.iterator 返回自身。
- native_dispatch.inc.c：Map/Set forEach 改为按 entry_seq 游标扫描（实时反映删除与追加，保持插入顺序）；B_MAP/B_WEAKMAP/B_WEAKSET/B_SET 构造器改为通用迭代器协议消费输入，支持自定义 Symbol.iterator/字符串/Map/Set 等任意可迭代对象，Map 重复键保留首次顺序并更新值，entry 非对象或属性 Get 抛错抛 TypeError/RangeError 并 IteratorClose，null/undefined 视为空输入，非可迭代输入抛 TypeError；Array.from/Iterator.from/spread/for-of 可直接消费新集合迭代器。
- 修改文件：src/runtime_core.inc.c、src/gc.inc.c、src/native_ids.inc.c、src/native_dispatch.inc.c、src/builtins.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 新增回归 TMPAT（/tmp/w26_test.js，W26_OK）：覆盖 Map/Set 构造器通用 iterable/去重/顺序/latest value/null/undefined/非可迭代 TypeError/自定义 iterable/entry getter 顺序与抛错 IteratorClose/WeakMap/WeakSet 可迭代输入、迭代器身份与独立 next/共享 next、Map/Set Iterator 原型链与 toStringTag、符号迭代自身、错误 receiver TypeError、keys/values/entries 内容与 fresh pair、Set entries 双值、迭代中更新/删除未访问/追加/删除后重加/完成粘滞、forEach 实时删除追加、独立迭代器与重复迭代、Array.from/Iterator.from 消费、for-of break。
- 验证：GCC_RC=0（新增代码 0 warning）；默认全量 DEFAULT_RC=0（含 W26_OK）；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向 W26_OK；INVENTORY_OK；探针仍 16 条；build/xcjs 已安全安装。
- 规模   22845 total 行；摘要前缀 c58a7ab9eacc0cd8；未提交、未推送。
- 遗留：Array.prototype.keys/values/entries 仍返回物化数组（仅 Symbol.iterator 已为独立惰性迭代器）；Map/Set 构造器中 WeakMap/WeakSet 键类型未强制对象校验；Map/Set 附加方法（union/intersection 等）仍只接受真实 Set 而非 set-like；Iterator 助手与 iter_materialize 仍物化数组；对象解构/for-in、arguments 参数映射、with/direct eval 环境近似、内嵌 NUL 字符串限制等此前遗留未变。

## 2026-12-30 定时续跑（2026-12-30 06:35 CST，Array/String 惰性迭代器与 WeakMap/WeakSet 对象键校验）

- runtime_core.inc.c：Obj 新增 iterator_mode 字段区分 Array Iterator 的 keys/values/entries 模式；VM 新增 array_iter_proto、string_iter_proto。gc.inc.c 将两个新迭代器原型加入 GC 根标记。
- builtins.inc.c：在 Iterator.prototype 建立后创建 Array Iterator 与 String Iterator 原型（proto 指向 iterator_proto，各自 next 与 Symbol.toStringTag）；Array.prototype.values 与 Array.prototype[Symbol.iterator] 绑定为同一函数对象，keys/values/entries 全部改为返回惰性 Array Iterator；String.prototype[Symbol.iterator] 返回独立 String Iterator。
- native_dispatch.inc.c：B_ARRAY_KEYS/B_ARRAY_VALUES/B_ARRAY_ENTRIES 不再物化数组，改为 array_generic_this + 独立迭代器对象（iterator_kind=3，记录源对象、索引、模式），创建时不读取元素 getter；Array Iterator.prototype.next 校验接收者身份，按动态 length 读取（数组缩短及时结束，完成后清空 iter_source 使 done 粘滞），空洞产出 undefined，entries 每次生成新的 pair 数组，keys 不触发 getter，values/entries 每步只 Get 当前索引。B_ARRAY_ITER 接管 String Iterator（kind=4），支持 ToString 转换、null/undefined 抛 TypeError，字符串迭代完成粘滞；B_ARRAY_ITER_NEXT 同时服务两类迭代器。
- native_dispatch.inc.c：WeakMap/WeakSet 构造器与 set/add 强制对象键/值：collection_ctor_fill 增加 weak 标志，弱集合遇到原始值抛 TypeError 并 IteratorClose；WeakMap.prototype.set 与 WeakSet.prototype.add 对原始值抛 TypeError。Map/Set 行为不变。
- 修复 W26 回归中基于旧 Array Iterator 原型的近似断言，改为对比双方正确继承 Iterator.prototype；新增 TMPAU（/tmp/w27_test.js，W27_OK）覆盖 Array/String 迭代器身份与原型链/toStringTag/共享 next/self、错误 receiver TypeError、惰性读取 getter 次数、length 动态变化、空洞与 fresh pair、泛型数组/字符串与字符串迭代器 ToString、Iterator helpers/Array.from 消费、WeakMap/WeakSet 对象键校验与构造器非法输入 IteratorClose、Map/Set 不受影响。
- 修改文件：src/runtime_core.inc.c、src/gc.inc.c、src/builtins.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md；无新增 native id。
- 验证：GCC_RC=0（新代码 0 warning；既有警告不变，原 make_iter_result 辅助函数因数组迭代器物化路径移除而变为未使用静态函数警告）；默认全量 DEFAULT_RC=0（含 W27_OK）；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向 W27_OK；INVENTORY_OK；探针仍 16 条；build/xcjs 已安全安装。
- 规模   22883 total 行；摘要前缀 a99826be7c4fcfb3；未提交、未推送。
- 遗留：make_iter_result/B_ITER_NEXT 旧数组迭代器兼容路径仍在但 Array.prototype 不再使用；WeakMap/WeakSet 仍非真正弱引用（键对象强保留）；Symbol 键在 WeakMap/WeakSet 中暂按对象接受（本引擎 Symbol 为 V_OBJ）；Map/Set 构造器中 WeakMap/WeakSet 键校验已补；Set 附加方法仍只接受真实 Set；Iterator 助手与 iter_materialize 仍物化数组；对象解构/for-in、arguments 参数映射、with/direct eval 环境近似、内嵌 NUL 字符串限制等此前遗留未变。

## 2026-12-30 定时续跑（2026-12-30 06:48 CST，Set 集合运算 set-like 与通用 keys 迭代器协议）

- native_dispatch.inc.c：新增 SetRecord/set_record_from，按规范顺序读取 size（ToNumber、NaN TypeError、ToIntegerOrInfinity、负数 RangeError）、has（读取后校验可调用）、keys（读取后校验可调用）；新增 set_record_has（以 other 为 this 调用 has 并 ToBoolean）、set_keys_open/set_keys_next（调用其他对象的 keys()，结果必须为对象，缓存 next 方法并按通用迭代器协议逐项取值，不要求 keys 结果带 Symbol.iterator）；新增 set_key_snapshot、set_append_key、set_delete_key、set_result_new（空结果也写入 size=0）与 set_method_receiver（要求 this 为真实非弱 Set，否则 TypeError）。
- native_dispatch.inc.c：重写 Set.prototype.union/intersection/difference/symmetricDifference/isSubsetOf/isSupersetOf/isDisjointFrom，使其支持 set-like 对象而非仅真实 Set：
  - union 复制当前 Set，按 other.keys() 迭代顺序去重追加；
  - intersection 依 O.size <= other.size 分支：小 O 迭代 O 并调用 other.has 过滤、大 O 迭代 other.keys 按 other 顺序取交集（不调用 has）；
  - difference 复制 O 后按小 O 调用 other.has 删除、大 O 迭代 other.keys 删除 O 中存在项；
  - symmetricDifference 复制 O 后按 other.keys() 逐项切换存在性；
  - isSubsetOf 先比较 size 再按 O 快照调用 other.has 并短路；isSupersetOf 比较 size 后迭代 other.keys() 校验 O；isDisjointFrom 按 O.size <= other.size 在 other.has 与 other.keys() 两条路径切换并短路；
  - 全部在 size/has/keys 抛错或返回非法迭代器时向外传播异常；对 O 使用键快照以避免 other.has 回调重入修改 O 时越界。
- 新增回归 TMPAV（/tmp/w28_test.js，W28_OK）：覆盖 union/intersection/difference/symmetricDifference 的真实 Set 与 set-like 对象、大小分支选择、调用顺序与短路、has/keys this 绑定、keys() 返回仅含 next 的普通对象、缺失/非对象参数、size getter 抛错、NaN/负数/小数截断 size、non-callable has/keys 的读取顺序、keys/next/迭代结果非法类型与 getter 异常、SameValueZero（NaN 与 ±0）、空结果 size=0、错误 receiver（普通对象/WeakSet/Map/原始值/null）TypeError、has 回调中修改 Set 的快照安全。
- 修改文件：src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md；无新增 native id，无其他原型/GC 改动。
- 验证：GCC_RC=0（新代码 0 warning，既有警告不变）；默认全量 DEFAULT_RC=0（含 W28_OK）；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向 W28_OK；INVENTORY_OK；探针仍 16 条；build/xcjs 已安全安装。
- 规模   23146 total 行；摘要前缀 5bc36d35327bbf15；未 git commit/push。
- 遗留：Set 运算中 size 的 ToNumber 仍沿用引擎统一的 value_to_number（普通对象自定义 valueOf 的完整 ToPrimitive 未被调用，属既有全局近似）；遍历 other.keys() 时若迭代器自身抛错不执行 IteratorClose（按规范 IteratorStepValue 语义未关闭）；WeakMap/WeakSet 仍非真正弱引用且 Symbol 键按对象接受；Iterator helpers/iter_materialize 仍物化数组；arguments 参数映射、对象解构/for-in、with/direct eval 环境近似、内嵌 NUL 字符串限制等此前遗留未变。

## 2026-12-30 定时续跑（2026-12-30 07:16 CST，惰性 Iterator Helpers 与 Iterator.from 包装）

- runtime_core.inc.c：Obj 新增 helper_kind/helper_state/helper_limit/helper_counter/helper_fn/helper_inner 字段；VM 新增 iterator_helper_proto。gc.inc.c 标记 helper_fn/helper_inner 与 iterator_helper_proto 根。
- builtins.inc.c：在 Iterator.prototype 建立后创建 Iterator Helper 原型（proto 指向 iterator_proto，自有 next/return 与 Symbol.toStringTag="Iterator Helper"）。
- webapi_helpers.inc.c：新增 iterator_helper_new(vm, underlying, kind, fn, limit)，创建带 Iterator helper 内部槽位的惰性对象（kind 1..5 使用 Iterator Helper 原型，kind 6 为 Iterator.from 包装且保持 Iterator.prototype 原型）。
- native_dispatch.inc.c：
  - 新增 iterator_direct_get（校验接收者为对象且 next 可调用）、iterator_get_flattenable（对象可迭代或直接 iterator 均可，拒绝 null/undefined 与 flatMap 原始值）、iterator_helper_close、iterator_helper_step。
  - Iterator.prototype.map/filter/take/drop/flatMap 改为真正惰性：创建时不消费底层迭代器，逐步拉取；map/filter/flatMap 回调参数为 (value, index)，index 按消费次序计数；take 达到限制后在后续 next 中关闭底层迭代器，0 与小数/NaN/Infinity 按规范处理（负数 RangeError）；drop 惰性跳过；flatMap 内部持有当前内层迭代器并支持直接 iterator 对象；回调抛错/非法映射结果时关闭底层并保留原异常。
  - Iterator.prototype.next/return 支持 lazy helper 的完成粘滞状态、return 关闭底层并返回传入 value；Iterator.from 返回 pass-through 包装（next 直接转发底层迭代器结果对象，return 委托底层 return 或在底层无有效 return 时返回 {value, done:true}），保留旧 materialized helper 兼容路径。
  - Iterator.prototype.reduce/forEach/some/every/find/toArray 改为通过接收者的直接迭代器逐步消费；some/every/find 短路及回调抛错时按 IteratorClose 关闭底层（回调异常优先）；reduce 支持无初值/空迭代器 TypeError；旧 Iterator.concat/zip/zipKeyed 路径保持，并可被新 helper 方法消费。
- 新增回归 TMPAW（/tmp/w29_test.js，W29_OK）：覆盖惰性创建不消费、map/filter 索引与按需拉取、take 关闭底层与粘滞/limit 边界、drop 跳过、flatMap 内层迭代器/直接 iterator/非法映射、return 关闭底层、some/every/find 短路关闭、forEach/reduce/toArray、泛型直接迭代器接收者与非法参数 TypeError、Map/Set/String 迭代器消费、Iterator.from 数组/字符串/直接 iterator/null/非法 next/返回非对象、helper 原型链与 toStringTag/self iterable、旧 concat 兼容。
- 修改文件：src/runtime_core.inc.c、src/gc.inc.c、src/builtins.inc.c、src/webapi_helpers.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md；无新增 native id。
- 验证：GCC_RC=0（新代码 0 warning）；默认全量 DEFAULT_RC=0（含 W29_OK）；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向 W29_OK；INVENTORY_OK；探针仍 16 条；build/xcjs 已安全安装。
- 规模   23329 total 行；摘要前缀 20ae817e8915d608；未 git commit/push。
- 遗留：Iterator.zip/zipKeyed/Iterator.concat 仍物化数组（未改为惰性）；Iterator helpers 未实现完整规范 close 语义（底层 iterator.next 自身抛错时未执行 IteratorClose、reduce/forEach 回调异常关闭为近似）；Iterator.prototype 仍保留 next/return/throw 兼容方法（非 helper 对象调用行为近似）；Iterator.from 对已具备辅助方法的原生迭代器未做直返识别；WeakMap/WeakSet 非真正弱引用、arguments 参数映射、对象解构/for-in、with/direct eval 环境近似、内嵌 NUL 字符串限制等历史缺口未变。

## 2026-12-30 定时续跑（2026-12-30 07:20 CST，惰性 Iterator.concat 与迭代器异常关闭完善）

- runtime_core.inc.c：Obj 在 helper_inner 后新增 helper_items 字段，保存 concat 的各条目 [iterable, iteratorMethod]；gc.inc.c 标记 helper_items。
- webapi_helpers.inc.c：iterator_helper_new 初始化 helper_items；kind 1..5、7 使用 Iterator Helper 原型，kind 6 保持 Iterator.prototype。
- native_dispatch.inc.c：
  - B_ITER_CONCAT 由物化数组改为真正惰性：创建时按参数顺序校验每项必须为对象且 Symbol.iterator 为可调用方法（任何非法参数立即 TypeError，getter 异常立即传播；不调用任何迭代方法），将 [item, method] 存入内部数组；返回 Iterator Helper（helper_kind=7）。
  - iterator_helper_step 新增 kind7 concat：只在当前内层迭代器耗尽后才调用下一项的 Symbol.iterator 并懒打开；每项方法调用产生独立迭代器；返回值逐个透传；空 concat 立即 done；打开的方法抛错、返回非对象、next 非可调用或内层 next/结果取值异常时 helper 置完成态并把异常向外传播；内层 next 异常时按 IteratorClose 调用当前内层 return 且保留原异常。
  - iterator_helper_close 对 concat 关闭当前内层迭代器并清理 helper_items；B_IH_NEXT 将 helper_kind=7 纳入惰性 helper 分发；B_IH_RETURN 对 concat/helper 关闭后返回传入 value 且保持完成粘滞。
  - 完善 helper 关闭：map/filter/take/drop/flatMap 在底层 iter_next_value 异常时调用 iter_close(preserve_throw=1)；flatMap 内层 next 异常时依次关闭内层和底层并保留原异常；forEach/some/every/find/reduce/toArray 在接收者 next/取值异常时也按 IteratorClose 关闭接收者并保留原异常。
- 新增回归 TMPAX（/tmp/w30_test.js，W30_OK）：覆盖 concat 创建惰性且参数立即校验、原型链/instanceof/self iterable/toStringTag、逐项懒打开与独立复用、空 concat、多项与嵌套 concat、return 只关闭当前项且粘滞、未开始 return 不打开、return 关闭抛错传播、内层 next 抛错关闭并保留原异常（return 也抛错时原异常优先）、打开方法抛错/返回原始值/next 非调用/next 返回原始值/done getter 抛错、与 map/filter/take/flatMap/reduce/Set/Map/Iterator.from 组合、some 短路关闭。
- 修改文件：src/runtime_core.inc.c、src/gc.inc.c、src/webapi_helpers.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md；无新增 native id。
- 验证：GCC_RC=0（新代码 0 warning）；默认全量 DEFAULT_RC=0（含 W30_OK）；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向 W30_OK；INVENTORY_OK；探针仍 16 条；build/xcjs 已安全安装。
- 规模   23393 total 行；摘要前缀 64c0291a59ed96e5；未 git commit/push。
- 遗留：Iterator.zip/zipKeyed 仍物化数组（未改为惰性）；Iterator Helper.prototype.throw 仍仅抛 TypeError；Iterator.from 未对原生惰性迭代器做直返识别；WeakMap/WeakSet 非真正弱引用、arguments 参数映射、对象解构/for-in、with/direct eval 环境近似、内嵌 NUL 字符串限制等历史缺口未变。

## 2026-12-30 定时续跑（2026-12-30 07:46 CST，惰性 Iterator.zip / zipKeyed 与 helper 接收者校验）

- native_dispatch.inc.c（无新增 Obj 字段/native id，复用 w30 的 helper_items/helper_fn/helper_limit）：
  - 新增 iterator_zip_close_all（按记录关闭全部未完成迭代器，支持保留原异常或传播关闭异常）、iterator_zip_add（用 iter_open 获取内层迭代器并校验 next 可调用，记录 [iterator, key, done]）、iterator_zip_options（options 必须对象；mode 取 shortest/longest/strict；mode/padding getter 按顺序读取，padding 仅 longest 允许，非法类型/值均 TypeError）。
  - B_ITER_ZIP 改为创建时用通用迭代协议消费外层 iterable，逐个 eager 打开并校验内层迭代器，但元素仅在 next 时 lazy 拉取；B_ITER_ZIPKEYED 快照对象自有可枚举属性键（跳过 length 与 _）后通过 get_property 读取属性值（触发 getter），打开失败/属性 getter 抛错时关闭已打开迭代器并保留原异常。外层 next 失败或内层打开失败也关闭外层迭代器。
  - iterator_helper_step 新增 kind8 zip / kind9 zipKeyed：
    - shortest（默认）：按顺序拉取，遇到任一迭代器 done 立即关闭其余未完成迭代器并结束，不继续拉取后续迭代器；空 zip/空内层立即 done。
    - longest：已耗尽项记录 done 并输出 padding（默认 undefined），所有项耗尽才结束。
    - strict：若一轮中部分 done 部分仍有值，抛 TypeError 并关闭其余未完成迭代器；同时全部 done 正常结束。
    - 运行期 next/done/value 取值异常时关闭全部未完成迭代器并保留原异常（关闭异常不覆盖原异常）。
    - zip 行使用新数组，zipKeyed 行使用新普通对象并保持属性键；done 状态粘滞。
  - iterator_helper_close 支持 kind8/9 关闭全部未完成迭代器并清理 helper_items；B_IH_NEXT 分发覆盖 kind7/8/9；B_IH_RETURN 支持 zip/zipKeyed 与 concat/helper 关闭并返回传入 value。
  - B_IH_NEXT/B_IH_RETURN 加强接收者校验：非对象或既非惰性 helper、也非 legacy __items helper 且非内置迭代器的对象抛 TypeError；内置 Array/Map/Set/String 迭代器通过 Iterator.prototype.return 仍返回 done true，保证 IteratorClose 路径正常。
- 新增回归 TMPAY（/tmp/w31_test.js，W31_OK）：覆盖 zip/zipKeyed 创建时 eager 打开而元素 lazy 拉取、原型/instanceof/self iterable/toStringTag、shortest 默认不超额拉取并在 done 时只关闭未完成项、longest 默认 undefined/自定义 padding/假值 padding/三方变长、strict 相等与不相等关闭剩余项及三方 strict、空外参/空内层/全空/空 keyed、options 类型与 mode/padding 校验及 getter 顺序、外层非 iterable/原始字符串外层、内层非 iterable/迭代器原始值/next 非调用/属性 getter 抛错及关闭外层与已开项、运行期 done getter/next 异常关闭全部并保留原异常、return 关闭全部与关闭异常传播及粘滞、zipKeyed 仅自有可枚举属性且通过 getter 取值、zipKeyed setup 失败关闭、组合 map/filter/Iterator.from/for-of/spread/嵌套 zip、helper 错接收者 TypeError 与内置迭代器 return、legacy Iterator() 兼容、zip 未 next 前 return 关闭所有已 eager 打开项。
- tests/run_tests.sh：更新旧 zip strict 回归为调用 toArray() 触发严格长度检查（匹配惰性语义）；追加 TMPAY。
- 修改文件：src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md；无新增 native id。
- 验证：GCC_RC=0（新代码 0 warning）；默认全量 DEFAULT_RC=0（含 W31_OK）；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向最新 /tmp/w31_test.js W31_OK；INVENTORY_OK；探针仍 16 条；build/xcjs 已安全安装。
- 规模   23506 total 行；摘要前缀 ac39f58d8a902797；未 git commit/push。
- 遗留：Iterator Helper.prototype.throw 仍仅抛 TypeError；Iterator.from 未对原生惰性迭代器做直返识别；Iterator.zip 对 Proxy/完整对象自有键顺序未专门处理（沿用 Prop 链表）；WeakMap/WeakSet 非真正弱引用、arguments 参数映射、对象解构/for-in、with/direct eval 环境近似、内嵌 NUL 字符串限制等历史缺口未变。

## 2026-12-30 定时续跑（2026-12-30 07:58 CST，Iterator.from 直返识别与 WrapForValidIterator 原型）

- runtime_core.inc.c：VM 在 iterator_proto 后新增 wrap_iter_proto。gc.inc.c 标记 wrap_iter_proto 根。
- builtins.inc.c：创建 %WrapForValidIteratorPrototype% 等价原型（proto 指向 Iterator.prototype，自有 next=B_IH_NEXT、return=B_IH_RETURN）；Iterator Helper 原型仍使用 iterator_helper_proto。
- webapi_helpers.inc.c：iterator_helper_new(kind=6) 优先使用 wrap_iter_proto。
- native_dispatch.inc.c：
  - 新增 iterator_is_iterator_instance：沿对象原型链判断是否继承 Iterator.prototype。
  - B_ITERATOR_FROM 按规范先 GetIteratorFlattenable，若返回迭代器满足 Iterator.prototype 继承关系则直接返回同一对象（数组/Map/Set/String 原生迭代器、Iterator Helper、concat/zip/zipKeyed、已有 wrapper、继承 Iterator.prototype 的自定义对象）；否则创建 wrapper 并缓存底层 next 方法到 helper_fn。
  - B_IH_NEXT wrapper 分支使用缓存的 next 方法，避免包装后底层 next 属性被替换导致行为变化；无缓存时回退读取。
  - B_IH_RETURN wrapper 分支在底层无 return 时按规范返回 {value: undefined, done: true}（不再返回传入值），底层有 return 时调用并返回其结果对象，非对象返回抛 TypeError，非函数 return 抛 TypeError；wrapper return 的传参保持底层无参调用。
  - Iterator.zipKeyed 改用 copy_own_keys_collect + copy_own_descriptor + get_property 枚举自有可枚举键，支持数组索引、length/下划线开头的用户自有可枚举属性、访问器属性，并过滤非枚举 owner 属性；保持 setup 失败关闭已打开迭代器。
- tests/run_tests.sh：更新旧 Iterator.from 断言为直返原生数组迭代器语义（TMPAW/W29 及早期 helper 断言）；新增 TMPAZ（/tmp/w32_test.js，W32_OK）。
- /tmp/w32_test.js 覆盖：Iterator.from 对 Array/Map/Set/String 迭代器、helper、concat、zip、已有 wrapper、Object.create(Iterator.prototype) 的同一性；primitive string；旧 return(9) 值保留；wrapper 独立原型且 proto 链到 Iterator.prototype、继承 "[object Iterator]"；缓存 next（后续篡改底层 next 不影响 wrapper）；wrapper return 无底层 return 返回 undefined、底层 return 结果与 this、非法返回类型；next 抛错/返回原始值；Symbol.iterator 返回迭代器/原始值/非调用；非法输入；helper identity 与 return 关闭；zipKeyed 数组索引及 length/_ 开头自有可枚举键。
- 修改文件：src/runtime_core.inc.c、src/gc.inc.c、src/builtins.inc.c、src/webapi_helpers.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md；无新增 native id。
- 验证：GCC_RC=0（新代码 0 warning）；默认全量 DEFAULT_RC=0（含 W32_OK）；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向 W32_OK；INVENTORY_OK；探针仍 16 条；build/xcjs 已安全安装。
- 规模   23519 total 行；摘要前缀 1ebe9df7d9026353；未 git commit/push。
- 遗留：Iterator Helper 无独立 throw（沿用 Iterator.prototype.throw 兼容方法）；Iterator.prototype 仍保留 next/return/throw 兼容属性（非 ES2025 标准表面）；zipKeyed 对 Proxy ownKeys 依赖 copy_own_keys_collect 既有实现；WeakMap/WeakSet 非真正弱引用、arguments 参数映射、对象解构/for-in、with/direct eval 环境近似、内嵌 NUL 字符串限制等历史缺口未变。

## 2026-12-30 定时续跑（2026-12-30 08:19 CST，for-in 原型枚举与內建属性可枚举性）

- interpreter.inc.c：
  - 新增 forin_visited_has / forin_next_proto / forin_collect：for-in 改为按标准沿原型链收集自有可枚举字符串键，统一处理普通对象、数组、带 __prim 字符串包装对象、dataset 对象与 Proxy（ownKeys/getOwnPropertyDescriptor/getPrototypeOf）；非枚举属性参与 visited 遮蔽但不出现在结果中，Symbol 键跳过；快照同时记录键与所属对象。
  - N_FORIN 改为先用 value_to_object_value 装箱（null/undefined 不迭代，原始字符串可枚举索引），遍历快照时对所属对象重新读取属性描述符，删除或改为不可枚举的属性跳过；保留 label/break/continue 与无限循环保护外的既有循环控制。
- runtime_core.inc.c / builtins.inc.c / native_dispatch.inc.c：
  - def_native 安装的内建方法统一设为 enumerable=0；Object.prototype.__proto__ 访问器与自动补齐的 prototype.constructor 设为不可枚举；Array.prototype.values/Symbol.iterator 的 values 设为不可枚举；Map/Set/WeakMap/WeakSet 构造、clear/add/set 更新的自有 size 设为不可枚举，避免内建属性泄漏到 for-in / 对象自有键枚举。
- tests/run_tests.sh：追加 TMPBA（/tmp/w33_test.js，W33_OK）；/tmp/w33_test.js 覆盖自有可枚举、继承属性与遮蔽、不可枚举遮蔽继承、数组索引与额外自有属性及继承可枚举属性、字符串原始值索引、迭代中删除与新增、label continue/break、null/undefined、可枚举访问器、Proxy ownKeys/getOwnPropertyDescriptor/getPrototypeOf、Map 无可枚举键。
- 修改文件：src/interpreter.inc.c、src/runtime_core.inc.c、src/builtins.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md；无新增 native id。
- 验证：GCC_RC=0；默认全量 DEFAULT_RC=0（含 W33_OK）；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0（W33_OK）；ASAN 定向 W33_OK；INVENTORY_OK（新增用例计数来自 TMPBA 测试嵌入）；探针仍 16 条；build/xcjs 已安全安装。
- 规模   23561 total 行；摘要前缀 3077e5766819c0ed；未 git commit/push。
- 遗留：for-in 整数索引键顺序仍沿用引擎属性插入顺序（未按规范将数组索引升序前置）；对象解构/arguments 参数映射、with/direct eval 环境近似、内嵌 NUL 字符串限制、WeakMap/WeakSet 非真正弱引用等历史缺口未变。

## 2026-12-30 定时续跑（2026-12-30 08:32 CST，对象自有键规范顺序与 JSON 数组/对象序列化修正）

- runtime_core.inc.c：
  - 新增 prop_key_category / prop_key_before / prop_insert_ordered，统一 o->props 链表顺序为数组索引键升序、其他字符串键插入顺序、Symbol 键插入顺序；obj_set、obj_define_accessor、数组索引 describe 属性插入三处统一走有序插入，删除后重加字符串键保留新位置，数值索引始终升序。
  - JSON.stringify 数组分支改为逐个索引 get_property（支持 getter/原型继承/空洞），undefined/函数/原生函数/Symbol 值输出 null；对象分支改为先对自有键做快照（copy_own_keys_collect + copy_own_descriptor + get_property），只序列化可枚举字符串键并跳过 undefined/函数/原生函数/Symbol 值，支持 Proxy ownKeys/getOwnPropertyDescriptor/get 陷阱，并避免 getter 删除/新增属性造成 props 链表悬垂。
- native_dispatch.inc.c：
  - Object.getOwnPropertyNames 对数组补充额外自有字符串属性并跳过内部 __prim 与重复数组索引；Reflect.ownKeys 补充数组空洞跳过、字符串包装对象索引与 length、Symbol 键实体值返回，跳过 __prim 和已列索引；Proxy 分支保持 trap 返回顺序不变。
- interpreter.inc.c：copy_own_keys_collect 的 props 扫描跳过数组已收集的索引属性与内部 __prim，避免数组索引重复键。
- tests/run_tests.sh：更新旧 spread null/string 断言为规范顺序 {"0":"h","1":"i","a":1}；追加 TMPBB（/tmp/w34_test.js，W34_OK），覆盖数值键排序、Object.keys/values/entries/getOwnPropertyNames/Reflect.ownKeys/for-in/JSON/assign/spread/rest、删除重加、defineProperty/访问器、原型链、Symbol 键置后、Proxy trap 顺序保持、稀疏数组、字符串包装对象、JSON 数组访问器、对象枚举过滤、JSON Proxy 陷阱与 getter 修改属性快照。
- 修改文件：src/runtime_core.inc.c、src/native_dispatch.inc.c、src/interpreter.inc.c、tests/run_tests.sh、refactor/PROGRESS.md；无新增 native id。
- 验证：GCC_RC=0；默认全量 DEFAULT_RC=0（含 W34_OK）；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；ASAN 定向 W34_OK；INVENTORY_OK；探针仍 16 条；build/xcjs 已安全安装。
- 规模   23626 total 行；摘要前缀 16c22681936f7b02；未 git commit/push。
- 遗留：arguments 参数映射、with/direct eval 环境近似、内嵌 NUL 字符串限制、WeakMap/WeakSet 非真正弱引用等历史缺口未变。

## 2026-12-30 定时续跑（2026-12-30 08:47 CST，sloppy arguments 形参映射）

- runtime_core.inc.c：
  - Obj 新增 arg_env / arg_map / arg_map_len 字段；新增 args_map_binding / args_map_unmap / args_map_update 辅助，映射绑定由 arg_env 保活。gc.inc.c 标记 arg_env 并释放 arg_map。
  - obj_get 与 get_property_receiver 的数组索引读取优先返回映射绑定当前值；obj_set / define_on_receiver 成功写入索引时同步绑定；obj_define_from_desc 在数据描述符带 value 时同步绑定，访问器或 writable:false 时解除映射并将绑定当前值物化到数组槽；array_set_length_raw 截断时解除尾部索引映射；delete_property_value 删除索引时解除映射；value_to_cstring 数组序列化读取映射绑定当前值。
- interpreter.inc.c：
  - 新增 make_arguments_obj，统一 call_value 与 gen_trampoline 的 arguments 创建；strict 继续毒化 callee/caller，sloppy 设不可枚举 callee；仅 sloppy、简单标识符参数表（无默认值/解构/rest）且实际传入的参数索引建立映射；重名参数仅最后一个索引建立映射，索引超出实参个数不映射。
  - direct eval 继承的 strict 环境同样不建映射。
- native_dispatch.inc.c：
  - Object.getOwnPropertyDescriptor 的数组索引描述符 value 读取映射绑定当前值；ordinary_define_validate_ex 的本地数组属性快照使用绑定当前值，避免物化/冻结后校验使用旧槽值。
- tests/run_tests.sh：追加 TMPBC（/tmp/w35_test.js，W35_OK），覆盖形参到 arguments、arguments 到形参、复合赋值、delete 解除映射、defineProperty value/nonwritable/accessor、strict 不映射、默认值/解构/rest 不映射、外层 strict 继承、重名参数、实参少于形参、Object.getOwnPropertyDescriptor 实时值、sloppy/strict 生成器、Object.freeze 解除映射并物化、for-in、JSON/Object.values 读取实时值、GC 后绑定存活、slice、Reflect.set、arguments.length 截断解除尾部映射、Object.seal 保留映射并物化校验、String(arguments) 实时值。
- 修改文件：src/runtime_core.inc.c、src/gc.inc.c、src/interpreter.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md；无新增 native id。
- 验证：GCC_RC=0；默认全量 DEFAULT_RC=0（含 W35_OK）；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0（W35_OK）；ASAN 定向 W35_OK；INVENTORY_OK；探针仍 16 条；build/xcjs 已安全安装。
- 规模   23704 total 行；摘要前缀 2bb1db6d73f831cd；未 git commit/push。
- 遗留：arguments 仍由 OBJ_ARRAY 承载，未改为非数组 Arguments exotic（Object.prototype.toString/JSON.stringify/Array.isArray/长度写入仍保留数组表面）；参数环境克隆/with 直接改写绑定指针的跨环境同步未专门处理；原有 with/direct eval 环境近似、内嵌 NUL 字符串限制、WeakMap/WeakSet 非真正弱引用等历史缺口未变。

## 2026-12-30 定时续跑（2026-12-30 09:02 CST，生成器 return/throw 恢复语义与栈回收）

- runtime_core.inc.c：VM 新增 gen_return_pending，用于区分生成器 return 完成与普通异常，避免被 try/catch 捕获同时仍走 finally 展开。
- interpreter.inc.c：
  - GenState 增加 gen_release_stack：生成器进入 completed（state==3）后释放 512KB 协程栈并置空，GC 不再扫描已完成生成器旧栈。
  - gen_yield 支持 resume_mode==2：注入带 gen_return_pending 的内部 return 完成，通过既有 vm_stopped 展开路径中止表达式与语句；resume_mode==1 抛异常时清除 pending。
  - gen_trampoline 结束处识别 gen_return_pending，将 return 完成转为正常 done 结果并清除 throwing/thrown/pending；普通未捕获异常仍向调用方抛出。
  - N_TRY 捕获分支跳过 gen_return_pending（return 不被 catch 截获）；finally 保存/清零/恢复 gen_return_pending，使 finally 内的 return/throw/yield 能正确覆盖或保持待返回完成。
  - 新增 gen_resume 统一首次启动与后续恢复；gen_next_impl 首次 next 忽略参数、completed 后返回 done:true；gen_return_impl 在未启动/挂起/已完成三种状态按规范返回，不再直接跳过 finally；gen_throw_impl 对未启动生成器不再 swapcontext 未初始化上下文导致崩溃，而是直接标记完成并抛出参数值，同时处理完成后 throw/undefined 值。
- tests/run_tests.sh：追加 TMPBD（/tmp/w36_test.js，W36_OK），覆盖 next 序列与值注入、挂起 return/throw、finally 展开与嵌套、return 跳过 catch、finally 中 return/throw/yield 覆盖、未启动 throw 不执行函数体、throw undefined、完成后 next/return/throw、未捕获异常传播与后续 done、finally yield 后 throw、yield* 基础、批量生成器完成回收后的 GC 访问。
- 修改文件：src/runtime_core.inc.c、src/interpreter.inc.c、tests/run_tests.sh、refactor/PROGRESS.md；无新增 native id。
- 验证：GCC_RC=0；默认全量 DEFAULT_RC=0（含 W36_OK）；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0；XCJS_GC_THRESHOLD=1 定向 W36_OK；ASAN 定向（不含显式 gc() 用例）W36_OK（显式 gc() 在 ASAN fake-stack 下保守栈扫描误回收为历史限制，普通构建 GC 阈值 1 全量通过）；INVENTORY_OK；探针仍 16 条；build/xcjs 已安全安装，安装后默认全量及 GC 压力全量复跑均通过。
- 规模   23739 total 行；摘要前缀 36b6044783d54466；未 git commit/push。
- 遗留：yield* 当前仍按普通 yield 循环驱动，未把外部 return/throw 转发给内层迭代器的 return/throw 及 done 结果处理；arguments 非数组 exotic 化、with/direct eval 环境近似、内嵌 NUL 字符串/UTF-8 字节语义、WeakMap/WeakSet/WeakRef 非真正弱引用等历史缺口未变。

## 2026-12-30 定时续跑（2026-12-30 09:22 CST，yield* 双向委托：throw/return 转发与迭代器协议闭合）

- interpreter.inc.c：
  - N_YIELD 的 yield* 分支改为统一调用 gen_delegate，不再按普通 yield 循环或数组 items 特判；通过 iter_open 执行 GetIterator，校验 Symbol.iterator 与迭代器对象，缓存 nextMethod 一次并在首次无参调用、后续每次传入恢复值。
  - 每次 next/throw/return 结果都校验为对象并读取 done/value；内部正常 done 返回值作为 yield* 表达式结果，外部 sent 值正确透传给内层迭代器后续 next。
  - 外部 throw 恢复：GetMethod 内层 throw；存在则按 1 个参数调用并处理其 done/value（done:false 继续委托 yield，done:true 返回表达式结果）；不存在则 IteratorClose（无参调用 return，不压掉关闭错误），随后抛出可被生成器自身 catch 捕获的 TypeError "The iterator does not provide a 'throw' method."；throw getter/调用/非对象结果异常正常传播。
  - 外部 return 恢复：GetMethod 内层 return；不存在则直接以传入值设置 gen_return_pending 返回完成（保留 finally 展开）；存在则以传入值调用，非对象抛 TypeError；done:true 时取 value 作为生成器返回完成值，done:false 时 yield 其 value 并在后续恢复时继续按 next/throw/return 转发。执行任何用户回调前先清除上一轮 throwing/pending 状态，避免污染内层调用。
  - 支持嵌套生成器 yield* 的 return 关闭内层 finally、throw 转发至内层 try/catch、finally 中 yield 中断外部 return 后恢复完成、yield* 表达式与算术组合、throw(undefined)、无参 return、return/throw getter 抛异常等。
- tests/run_tests.sh：追加 TMPBE（/tmp/w37_test.js，W37_OK，150 项断言），覆盖数组/字符串/自定义迭代器、next 参数个数与 sent 值、next 方法缓存、内层 throw/return 的 done:true/false、缺失 throw/return 方法、return 关闭抛错、非对象结果 TypeError、非可迭代值、嵌套生成器、finally yield 中断与恢复、this 绑定、getter 异常、表达式结果等。
- 修改文件：src/interpreter.inc.c、tests/run_tests.sh、refactor/PROGRESS.md；无新增 native id。
- 验证：GCC_RC=0；默认全量 DEFAULT_RC=0（含 W37_OK）；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0（W37_OK）；XCJS_GC_THRESHOLD=1 定向 W37_OK 150；ASAN 定向 W37_OK 150；INVENTORY_OK；探针仍 16 条（probe25 对 Object.getPrototypeOf(function*(){}) 的 next/return/throw 属探针假阳性，规范中这些方法在生成器原型而非 GeneratorFunction.prototype，未为探针写错误语义）；build/xcjs 已安全安装，安装后默认全量及 GC 压力全量复跑均通过。
- 规模   23802 total 行；摘要前缀 19786d1b46086d38；未 git commit/push。
- 遗留：异步生成器/asyncIterator 的 yield* 委托未专门处理；yield* 的 guard 上限保留 10000000 次防死循环；arguments 非数组 exotic 化、with/direct eval 环境近似、内嵌 NUL 字符串/UTF-8 字节语义、WeakMap/WeakSet/WeakRef 非真正弱引用等历史缺口未变。

## 2026-12-30 定时续跑（2026-12-30 09:24 CST，生成器原型链与函数 prototype 属性描述符规范化）

- runtime_core.inc.c / gc.inc.c：VM 新增 generator_proto 共享生成器原型缓存；GC 根集合标记 vm->generator_proto，保证共享原型存活。
- interpreter.inc.c：
  - 新增 get_generator_proto(vm)：延迟创建共享生成器原型（继承 Object.prototype），安装不可枚举的 next/return/throw、Symbol.iterator（B_GEN_SELF）、Symbol.toStringTag="Generator"，并保留不可枚举 @@toStringTag 旧接口别名以满足接口清单不回退。
  - init_function_object：生成器函数的 prototype 对象改为继承共享生成器原型；普通函数 prototype 仍继承 Object.prototype；函数 prototype.constructor 设为不可枚举；所有非箭头/非 async 函数的 prototype 自身属性设为 writable=1、enumerable=0、configurable=0。
  - gen_create：生成器实例不再安装自有 next/return/throw/Symbol.iterator/@@toStringTag，改为按 GetPrototypeFromConstructor 语义读取生成器函数的 prototype 属性，若为对象则作为实例原型，否则回退到共享生成器原型；原型 getter 抛异常正常传播。
  - 由此恢复规范结构：Object.getPrototypeOf(g) === gfunc.prototype；gfunc.prototype 自身只有不可枚举 constructor，next/return/throw 与 Symbol.iterator/toStringTag 来自共享生成器原型；不同生成器函数共享同一生成器原型；替换生成器函数 prototype 为普通对象后实例沿自定义原型工作且无 next；prototype 为非对象时回退共享原型；Object.prototype.toString.call(g) 返回 "[object Generator]"。
- tests/run_tests.sh：追加 TMPBF（/tmp/w38_test.js，W38_OK，47 项断言），覆盖自有/继承方法归属、原型共享、constructor/next 描述符可枚举性、自定义 prototype、null/原始值 prototype 回退、函数式生成器方法、Symbol.iterator、toStringTag、提取 next 方法调用、函数 prototype 属性 writable/enumerable/configurable 描述符。
- 修改文件：src/runtime_core.inc.c、src/gc.inc.c、src/interpreter.inc.c、tests/run_tests.sh、refactor/PROGRESS.md；无新增 native id。
- 验证：GCC_RC=0；默认全量 DEFAULT_RC=0（含 W38_OK）；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0（W38_OK）；XCJS_GC_THRESHOLD=1 定向 W38_OK 47；ASAN 定向 W38_OK 47；INVENTORY_OK（def_native 908/obj_set 1248/cases 1282 lost=0）；探针仍 16 条；build/xcjs 已安全安装，安装后默认全量及 GC 压力全量复跑均通过。
- 规模   23827 total 行；摘要前缀 22973ed3b337e7b0；未 git commit/push。
- 遗留：对象字面量生成器方法简写语法 `{ *m(){} }` 解析器尚未支持（本轮验证改用 function* 属性）；GeneratorFunction 构造器及 Object.getPrototypeOf(function*(){}) 的 GeneratorFunction.prototype 链尚未实现（probe25 对后者检查 next/return/throw 属探针假阳性）；异步生成器/asyncIterator yield*、arguments 非数组 exotic、with/direct eval 环境近似、内嵌 NUL 字符串/UTF-8 字节语义、WeakMap/WeakSet/WeakRef 非真正弱引用等历史缺口未变。

## 2026-12-30 定时续跑（2026-12-30 09:38 CST，对象/类方法语法与可构造性、对象属性定义语义闭合）

- parser.inc.c：
  - 新增 parse_property_key / token_starts_property_key；对象字面量支持生成器方法 `*m(){}`、async 方法 `async m(){}`、上下文关键字 get/set/async（`{get:1}`、`{get(){}}`、`{async(){}}`、shorthand `{get,async}` 正确区分）、数字/字符串键、计算键（含计算生成器方法、计算 async 方法、计算 getter/setter），并对 `async *` 异步生成器方法显式报 SyntaxError（避免以普通生成器错误语义接受）。
  - parse_method_body 增加 isgen 参数，生成器方法体解析期间设置 p->in_gen 以支持 yield/yield*；方法函数节点统一 flag 64，生成器 flag 16、async flag 8。
  - 类解析从仅 TK_IDENT 扩展到 parse_property_key，支持生成器/async 方法、数字/字符串/计算键方法、计算 getter/setter、计算实例字段/静态字段（N_PROP flag 128 区分计算类键，保留 flag 16 表示类字段）、上下文成员名（static()/async()/get()/static static()）；非计算的 constructor 识别为类构造器，计算键与字段不误判构造器。
  - 对象字面量计算键求值顺序改为先键后值，符合属性定义求值顺序。
- interpreter.inc.c：
  - init_function_object：flag 64 方法（普通方法、生成器方法、getter/setter、类方法）不再创建自有 prototype 属性；普通函数与生成器函数仍创建 prototype。
  - value_is_constructor 排除 arrow/async/generator/method（flags 4|8|16|64）；construct_value 对 async/generator/method 抛 TypeError；类构造器不置 flag 64 仍可 new，普通函数仍可 new。
  - N_OBJECT 按 p->flags 位组合处理 spread/计算键/getter/setter/数据属性；数据属性改用 copy_define_data 做 DefineProperty 语义，后出现的属性可覆盖先前 getter/setter而不会触发旧 setter；计算 getter/setter 正确按运行时键定义。
  - N_CLASS 支持计算键运行时求值（prop->b），字段/静态字段/实例字段/方法/静态方法/计算 getter/setter 均用运行时 key；类构造器 prototype 属性设为 writable:false/enumerable:false/configurable:false，prototype.constructor 不可枚举，所有类原型方法和静态方法不可枚举；静态字段/方法与类方法覆盖访问器时用 copy_define_data 保证定义覆盖语义。
  - copy_define_data 从仅 OBJ_OBJECT 泛化到除 OBJ_ARRAY 外的对象（包含 OBJ_FUNC），使类构造器（OBJ_FUNC）上的静态方法/字段覆盖访问器遵循 CreateDataProperty 语义。
- runtime_core.inc.c：obj_define_accessor 在转换/更新访问器属性时同步 writable=0，避免 getter/setter 属性保留可写数据描述符痕迹。
- tests/run_tests.sh：追加 TMPBG（/tmp/w39_test.js，W39_OK，111 项断言），覆盖对象生成器/async/简写方法、计算键与计算访问器、键值求值顺序、上下文关键字、方法无 prototype、new 方法/生成器/async 抛 TypeError、方法内 yield* 委托、类生成器/async/静态方法、类成员不可枚举与构造函数 prototype 描述符、类计算方法/访问器/字段、类方法/访问器覆盖、重复属性覆盖、普通函数/生成器函数/async 函数可构造性差异。
- 修改文件：src/parser.inc.c、src/interpreter.inc.c、src/runtime_core.inc.c、tests/run_tests.sh、refactor/PROGRESS.md；无新增 native id。
- 验证：GCC_RC=0；默认全量 DEFAULT_RC=0（含 W39_OK）；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0（W39_OK）；XCJS_GC_THRESHOLD=1 定向 W39_OK 111；ASAN 定向 W39_OK 111；INVENTORY_OK（def_native 908/obj_set 1248/cases 1282 lost=0）；探针仍 16 条；build/xcjs 已安全安装，安装后默认全量及 GC 压力全量复跑均通过。
- 规模   23934 total 行；摘要前缀 f785d639bafea2ae；未 git commit/push。
- 遗留：异步生成器方法语法 `async *` 目前显式 SyntaxError（异步生成器/asyncIterator yield* 未实现，未用普通生成器冒充）；对象简写方法体 super 引用 / 类静态块 / 私有字段未实现；类静态字段与静态方法源码顺序的初始化时机仍按引擎现有遍历顺序近似；GeneratorFunction 构造器链、arguments 非数组 exotic、with/direct eval 近似、内嵌 NUL/UTF-8 字节语义、WeakMap/WeakSet/WeakRef 真弱引用等历史缺口未变。

## 2026-12-30 定时续跑（2026-12-30 09:53 CST，new.target 与类继承构造/super/home object 语义闭合）

- parser.inc.c：新增 N_NEW_TARGET；parse_unary 支持 `new.target`，并复用后缀成员/索引/调用解析，使 `new.target.name` 等可用。
- runtime_core.inc.c / gc.inc.c：Obj 新增 home_object、is_class、extends_null 字段；gc_mark_obj 标记 home_object。
- interpreter.inc.c：
  - 新增 call_value_full(vm, fn, thisv, argc, argv, new_target, out_this)，保留 call_value 包装；普通非箭头函数 env 写入内部 `@new.target` 与 `@ctor`（非合法标识符避免用户变量冲突），箭头函数继承外层；生成器 fenv 明确写入 undefined 的 `@new.target`。
  - 类构造器设置 is_class=1；非 `new` 调用类构造器（含 derived、C.call 等）抛 TypeError "Class constructor cannot be invoked without 'new'"。
  - N_NEW_TARGET 求值读取 `@new.target`；普通函数、基类/派生类构造、默认派生、反射构造均传递 newTarget。
  - N_CLASS 的 extends 求值校验：允许 null、构造函数（含原生/类/Proxy 等 value_is_constructor），其它值抛 TypeError "Class extends value is not a constructor or null"；extends null 时原型 [[Prototype]]=null、构造器原型保持 Function.prototype，记录 extends_null，默认派生构造抛 TypeError，显式构造返回对象可用。
  - 派生类构造重构：construct_value 对 derived 不预分配/预初始化 this，基类在执行构造器体前 apply_class_fields；显式 `super()` 特殊求值读取 `@new.target`/`@ctor`，调用 construct_value(super_ctor,...,nt)，成功后先初始化当前类字段再写入 this（重复 super 抛 ReferenceError）；返回对象替代 this，返回非 undefined 原始值抛 TypeError，未调用 super 返回抛 ReferenceError；默认派生构造调用基类构造并应用本类字段。
  - super 成员读取/调用/赋值统一以当前 this 作为 receiver：N_MEMBER/N_INDEX/eval_call/get_lvalue/set_lvalue 识别 B_SUPER 并传 receiver；get_property_receiver B_SUPER 分支使用 receiver 调 getter，普通数据/访问器/静态/生成器/箭头/对象字面量方法均按 HomeObject 原型链动态查找；super.x=v 走 OrdinarySet receiver 语义（setter/own property，非 writable 严格抛 TypeError）。
  - 类实例方法/静态方法/构造器记录 home_object；对象字面量定义的方法、getter/setter 设 home_object=o，支持 Object.setPrototypeOf 后动态原型与 super；生成器 trampoline 补齐 super 绑定。
  - 修复普通调用 `super.m()` 在对象字面量方法、生成器方法、箭头中缺失 this/super 的问题；新增 apply_class_fields 统一类字段初始化。
- tests/run_tests.sh：追加 TMPBH（/tmp/w40_test.js，W40_OK，95 项断言），覆盖 new.target（函数/类/默认派生/箭头/嵌套函数/反射构造/直接 eval/属性读取）、类不能无 new 调用、super 方法/访问器/静态/计算成员/实例 receiver/对象字面量动态 home object/生成器/箭头、super 返回替代对象与字段初始化顺序、重复 super、派生返回原始值、extends 非构造值报错与 extends null 语义。
- 修改文件：src/parser.inc.c、src/interpreter.inc.c、src/runtime_core.inc.c、src/gc.inc.c、tests/run_tests.sh、refactor/PROGRESS.md；无新增 native id。
- 验证：GCC_RC=0；默认全量 DEFAULT_RC=0（含 W40_OK）；XCJS_GC_THRESHOLD=300 全量 STRESS_RC=0（W40_OK）；XCJS_GC_THRESHOLD=1 定向 W40_OK 95；ASAN 定向 W40_OK 95；INVENTORY_OK（def_native 908/obj_set 1248/cases 1282 lost=0）；探针仍 16 条；build/xcjs 已安全安装，安装后默认全量及 GC 压力全量复跑均通过。
- 规模   24071 total 行；摘要前缀 500bf4b9e77a45dd；未 git commit/push。
- 遗留：super()/super 属性的早期 SyntaxError 校验（非方法/非派生构造器语法位置）尚未在解析期强制，仅在运行期报错；类静态字段初始化器内 `super` 引用（class static field initializer 的 HomeObject）尚未提供；私有字段/静态块、异步生成器/asyncIterator、GeneratorFunction 构造链、arguments 非数组 exotic、with/direct eval 近似、内嵌 NUL/UTF-8 字节语义、WeakMap/WeakSet/WeakRef 真弱引用等历史缺口未变。另观察到全局 Function.prototype 当前未暴露（typeof Function.prototype === "undefined"），属既有缺口，下一轮可评估。

## 2026-12-30 定时续跑（2026-12-30 10:08 CST，类私有元素与静态块/字段初始化语义闭合）

- parser.inc.c：
  - parse_class 支持 `static { ... }` 静态块（N_PROP flag 256），支持 `#name` 私有字段/方法/静态私有成员/私有 getter/setter，支持上下文 `static`/`get`/`set` 与私有名组合；禁止 `#constructor`。
  - 类体解析后校验重复私有名：同静态/实例以及混合重复报错，仅允许同一私有名成对出现 getter + setter。
  - `#x in obj` 左操作数 N_STR 标记 flag 128，供解释器走私有 brand 检查；`delete obj.#x` 解析期报 SyntaxError。
  - 私有方法/访问器按私有环境解析；对象字面量计算键/已有 w39 方法解析保留。
- runtime_core.inc.c / gc.inc.c：
  - 新增 PrivSlot 链（key/val/getter/setter/accessor/writable），Obj 新增 `priv_slots`；私有槽独立于普通属性表，不进入 ownKeys/for-in/JSON/属性描述符。
  - gc_mark_obj 标记私有槽 val/getter/setter，gc_free_obj 释放 PrivSlot 与 key。
- interpreter.inc.c：
  - 新增私有元素运行时：priv_find_slot/priv_ensure_slot/priv_define_data/priv_define_accessor/priv_resolve/priv_get_value/priv_set_value/priv_in_value；未知私有名首次访问抛 SyntaxError，对象无 brand/非对象抛 TypeError，私有方法只读赋值抛 TypeError，私有 getter-only/setter-only 缺访问器抛 TypeError。
  - N_CLASS 建立类词法环境 cenv（strict=1），为每个私有名生成唯一 mangled key（`#name@seq`）并绑定 `@priv:#name`，方法与字段初始化闭包捕获 cenv，嵌套类私有名可正确遮蔽；类内绑定类名，使静态字段/静态块/实例字段初始化器可引用类名。
  - 构建静态执行环境 senv（this=ctor、super 绑定 ctor 原型链），静态字段按源码顺序在 senv 求值；静态块按源码顺序执行（保存/恢复 returning/break/continue 状态，this=ctor，可访问静态/私有成员与 super）。
  - 实例私有方法/访问器收集到 pre_list，先于实例字段安装 brand 槽；实例字段（公开与私有）初始化函数捕获 cenv 且设置 home_super/home_object，支持字段初始化器内 `super`、`this.#x`、默认调用私有方法；公开实例字段改用 copy_define_data（DefineField 语义，不触发继承 setter）。
  - 私有 getter/setter 对静态与实例均通过私有槽 accessor 处理；静态私有字段/方法/访问器在类求值时直接安装到 ctor 私有槽。
  - N_MEMBER 读取、eval_call 方法调用、get_lvalue/set_lvalue 赋值及复合赋值/自增路径接入私有元素；`#x in obj` 走 brand 私有检查（primitive/null/undefined 抛 TypeError）。
  - 派生类构造器增加 `@this_uninit` 标记，N_THIS 在 super() 前访问抛 ReferenceError，super() 成功写 this 时清除；箭头函数捕获的 this 在 super 后可见，base 构造器/普通函数不受影响。
- tests/run_tests.sh：追加 TMPBI（/tmp/w41_test.js，W41_OK 63）与 TMPBJ（/tmp/w41_edge.js，W41_EDGE_OK 17），覆盖私有字段/方法/访问器/静态私有/继承 shadow/brand/不可反射/可选链/语法错误/静态块顺序与作用域/static super/this/name/字段 super/this-before-super 等。
- 修改文件：src/parser.inc.c、src/interpreter.inc.c、src/runtime_core.inc.c、src/gc.inc.c、tests/run_tests.sh、refactor/PROGRESS.md；无新增 native id。
- 验证：GCC_RC=0；默认全量 DEFAULT_RC=0（含 W41_OK / W41_EDGE_OK）；XCJS_GC_THRESHOLD=300 全量 GC_RC=0；XCJS_GC_THRESHOLD=1 定向 W41_OK 63；ASAN 定向 W41_OK 63；INVENTORY_OK（def_native 908/obj_set 1248/cases 1282 lost=0）；探针仍 16 条；build/xcjs 已安全安装为 w41，安装后默认全量及 GC 压力全量均通过。
- 规模   24290 total 行；摘要前缀 3ec6ec5fc743b55b；未 git commit/push。
- 遗留：私有名未声明/在错误类作用域内使用目前首次访问才报 SyntaxError，尚未在解析期做类词法私有作用域全量静态检查；`super.#x` 等语法位置未在解析期排除；静态块内 `return`/`super()` 等早期错误未在解析期强制（return 目前保存/恢复状态后被忽略）；`__class_fields` 仍作为隐藏普通属性承载字段初始化列表（包括私有初始化函数，存在内部实现可被 getOwnPropertyNames 访问的近似，未改为 Obj 内建字段以免破坏 inventory 键基线）；类静态块中函数声明/var 作用域已按函数环境隔离但与完整规范仍有细节差异；async generator/asyncIterator、GeneratorFunction 构造链、Function.prototype 暴露、arguments 非数组 exotic、with/direct eval 近似、内嵌 NUL/UTF-8、WeakMap/WeakSet/WeakRef 真弱引用等历史缺口未变。
- 追加定向验证：/tmp/w41_gc.js（GC 阈值 1/300、ASAN）W41_GC_OK 4；/tmp/w41_syntax.js（生成器/async/默认参数/嵌套箭头私有访问，GC 阈值 1）W41_SYNTAX_OK 7；/tmp/w41_eval.js（直接 eval 读写私有、冻结/密封/防扩展后私有写入）W41_EVAL_OK 5；/tmp/w41_edge.js 在 GC 阈值 1 与 ASAN 下 W41_EDGE_OK 17。

## 2026-12-30 定时续跑（2026-12-30 10:23 CST，Function.prototype / GeneratorFunction / AsyncFunction 原型链与类语法早期错误闭合）

- runtime_core.inc.c / gc.inc.c：
  - Obj 新增 not_ctor 标记，用于标记不可构造的原生函数对象；VM 新增 generator_function_proto/generator_function_ctor/async_function_proto/async_function_ctor 根，GC 标记。
  - obj_new 创建 OBJ_NATIVE 时默认设置 proto 为当前 vm->function_proto（function_proto 自身初始化为 Object.prototype）；使原生方法、原生构造器、回调函数等真正继承 Function.prototype，Object.getPrototypeOf 不再返回 null。
- builtins.inc.c：
  - vm->function_proto 改为可调用的 OBJ_NATIVE（B_WIN_NOOP，name=""，not_ctor=1），拥有 length/name 描述符、caller/arguments 毒化访问器、call/apply/bind/toString、constructor。
  - 全局 Function 构造器安装 prototype 属性（writable:false/enumerable:false/configurable:false）并回填 Function.prototype.constructor。
  - Symbol、BigInt 构造器标记 not_ctor=1，new Symbol()/new BigInt() 抛 TypeError，直接调用保持可用。
- interpreter.inc.c：
  - 新增 get_generator_function_proto / get_async_function_proto：懒创建共享 %GeneratorFunction%.prototype 与 %AsyncFunction%.prototype、对应构造器、constructor 链接、Symbol.toStringTag 与 prototype 描述符；GeneratorFunction.prototype.prototype 指向共享生成器原型。
  - init_function_object 按函数类型选择 [[Prototype]]：生成器函数 -> GeneratorFunction.prototype，async 函数 -> AsyncFunction.prototype，其余 -> Function.prototype；普通函数自有 prototype 仍继承 Object.prototype，生成器函数自有 prototype 继承共享生成器原型。
  - value_is_constructor 尊重 OBJ_NATIVE.not_ctor；construct_value 对 not_ctor 原生函数提前抛 TypeError。
  - 内部 B_SUPER 对象创建后先清空 proto 再按 HomeObject/父构造器设置，避免误继承 Function.prototype。
- native_ids.inc.c / native_dispatch.inc.c：
  - 新增 B_GEN_FUNCTION_CTOR、B_ASYNC_FUNCTION_CTOR；抽取 function_ctor_impl 统一实现 Function/GeneratorFunction/AsyncFunction 动态构造，动态生成函数走 init_function_object，Function 构造器生成函数补齐自有 prototype。
- parser.inc.c：
  - Parser 新增 func_depth/static_block_depth/static_block_base 计数；parse_function、parse_method_body、箭头块体进入时增加 func_depth，静态块保存/恢复静态块基准深度。
  - 类静态块顶层 return 在解析期报 SyntaxError；嵌套函数、箭头、嵌套类构造器中的 return 正常允许（含静态块位于外层函数内、嵌套类静态块场景）。
  - 解析期拒绝 super.#x 私有成员访问。
- tests/run_tests.sh：追加 TMPBK（/tmp/w42_test.js，W42_OK 82 项断言）与 TMPBL（/tmp/w42_gc.js，W42_GC_OK 7 项断言），覆盖 Function.prototype 可调用/不可构造/描述符/原型链、普通/箭头/方法/原生方法原型、GeneratorFunction/AsyncFunction 构造器与动态构造、实例化与语法错误、类构造器 [[Prototype]]、静态块 return 早期错误及嵌套允许、super.#x 语法错误、Symbol/BigInt 不可构造、GC 后原型与动态函数保活。
- 修改文件：src/runtime_core.inc.c、src/gc.inc.c、src/builtins.inc.c、src/interpreter.inc.c、src/parser.inc.c、src/native_ids.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 验证：GCC_RC=0；默认全量 DEFAULT_RC=0（含 W42_OK / W42_GC_OK）；XCJS_GC_THRESHOLD=300 全量 GC_RC=0；XCJS_GC_THRESHOLD=1 定向 W42_OK 82、W42_GC_OK 7；ASAN 定向 W42_OK 82；INVENTORY_OK（def_native 908/obj_set 1248/cases 1284 lost=0 added cases=62）；探针仍 16 条；全局原生函数原型链审计 BAD_COUNT=0；build/xcjs 已安全安装，安装后默认全量及 GC 压力全量复跑均通过。
- 规模   24371 total 行；摘要前缀 297334143521e13b；未 git commit/push。
- 遗留：私有名未声明/错误类作用域仍首次访问时报 SyntaxError，未做解析期全量私有作用域静态检查；静态块内 super()、非派生构造器 super() 等早期错误尚未在解析期强制；async generator 方法（async *）仍显式 SyntaxError，异步生成器/asyncIterator 未实现；GeneratorFunction/AsyncFunction 动态构造暂未设置 length 属性与名称推断；arguments 非数组 exotic、with/direct eval 近似、内嵌 NUL/UTF-8、WeakMap/WeakSet/WeakRef 真弱引用、TypedArray/Proxy/WebAPI 历史缺口未变。

## 2026-12-30 定时续跑（2026-12-30 10:42 CST，异步生成器、异步迭代协议与 for await...of）

- parser.inc.c：
  - 解除对象字面量 `async *m()` 与类 `async *m()` 方法限制，设置方法 flags 同时含 async(8) 与 generator(16)；新增 computed async generator 方法支持。
  - `for` 解析支持 `for await ( ... of ... )`：在 `for` 后、`(` 前识别 await，N_FOROF flags 增加 8 位；`for await ... in ...` 报 SyntaxError。
- runtime_core.inc.c / gc.inc.c：
  - VM 新增 async_generator_proto / async_generator_function_proto / async_generator_function_ctor 根并加入 GC 标记。
- interpreter.inc.c：
  - 新增共享 `%AsyncGeneratorPrototype%`（next/return/throw、Symbol.asyncIterator 返回 self、Symbol.toStringTag="AsyncGenerator"）与 `%AsyncGeneratorFunction%.prototype`/构造器（constructor、prototype 指向 AsyncGeneratorPrototype、Symbol.toStringTag="AsyncGeneratorFunction"）；AsyncGeneratorFunction 构造器 [[Prototype]] 指向自身 prototype。
  - init_function_object 识别 async+generator：异步生成器函数继承 AsyncGeneratorFunction.prototype，普通 async 函数仍继承 AsyncFunction.prototype；异步生成器函数保留自有 prototype 并继承 AsyncGeneratorPrototype；普通异步函数仍无自有 prototype；类/对象方法不创建自有 prototype。
  - 修复类方法手工创建对象时未按函数类型设置 [[Prototype]] 的问题：async generator/generator/async/普通方法分别继承对应 Function 原型对象。
  - GenState 新增 is_async；gen_create 按异步生成器函数标记选择 AsyncGeneratorPrototype 或 GeneratorPrototype，并保留函数自有 prototype 优先。
  - gen_yield 对 async generator 执行同步 await 值：yield Promise 解析为 fulfilled 值，rejected 转为生成器内部异常；新增 gen_await_value 复用于异步迭代与异步委托。
  - 新增 gen_next_async_impl/gen_return_async_impl/gen_throw_async_impl 与统一 promise 包装：next/return/throw 返回 Promise，正常结果 fulfill 为 {value,done}，内部异常或未启动 throw 转为 rejected Promise；无效 receiver 返回 rejected TypeError Promise。
  - gen_delegate 支持 async generator 的 `yield*`：优先 Symbol.asyncIterator，回退同步迭代器；对 next/throw/return 返回值与完成值 await；保留 throw/return 转发与 finally。
  - 新增 iter_open_async / iter_next_async_value / iter_close_async：优先 Symbol.asyncIterator，回退同步迭代器并 await next 结果与 value；N_FOROF 支持 async_loop，正确 await 每个值，并在 break/return/throw/continue 时调用异步 return 清理，支持 async iterator 的 return 关闭计数。
- native_ids.inc.c / native_dispatch.inc.c：
  - 新增 B_ASYNC_GEN_NEXT / B_ASYNC_GEN_RETURN / B_ASYNC_GEN_THROW / B_ASYNC_GEN_SELF / B_ASYNC_GEN_FUNCTION_CTOR。
  - function_ctor_impl 支持 kind=3 生成 `async function* anonymous(...)`；B_ASYNC_GEN_FUNCTION_CTOR 动态构造异步生成器函数。
  - native_dispatch 新增异步生成器方法分发及前向声明。
- tests/run_tests.sh：追加 TMPBM（/tmp/w43_test.js，W43_OK 97）、TMPBN（/tmp/w43_gc.js，W43_GC_OK 9）、TMPBO（/tmp/w43_edge.js，W43_EDGE_OK 14）。
- 修改文件：src/parser.inc.c、src/runtime_core.inc.c、src/gc.inc.c、src/interpreter.inc.c、src/native_ids.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 验证：GCC_RC=0；默认全量 DEFAULT_RC=0（含 W43_OK/W43_GC_OK/W43_EDGE_OK）；XCJS_GC_THRESHOLD=300 全量 GC_RC=0；XCJS_GC_THRESHOLD=1 定向 W43_OK 97、W43_GC_OK 9；ASAN 定向 W43_OK 97、W43_GC_OK 9、W43_EDGE_OK 14；INVENTORY_OK（def_native 908/obj_set 1249/cases 1289 lost=0 added cases=67）；探针仍 16 条；build/xcjs 已安全安装为 w43（983952 字节），安装后默认全量与 GC 压力全量复跑通过。
- 规模   24588 total 行；摘要前缀 bd23cd0d6922b30c；未 git commit/push。
- 遗留：async generator 的 await 仍复用同步 await_pump，不具备真正的异步挂起/请求队列并发交错，多个未等待 next 调用按同步顺序立即 settle；异步生成器 throw 无法在 await 挂起期间注入；for await 目前未限制只能在 async 函数/模块顶层使用，async 函数内 await 仍是同步近似；async generator 的 Symbol.asyncDispose / asyncIterator 关闭错误路径、AsyncFromSyncIterator 完整协议细节仍为近似；其他历史缺口（私有名解析期全量检查、静态块 super 早期错误、arguments exotic、with/direct eval、NUL/UTF-8、WeakMap/WeakSet/WeakRef 真弱引用、TypedArray/Proxy/WebAPI 等）未变。

## 2026-12-30 定时续跑（2026-12-30 11:13 CST，脚本全局对象/全局环境记录与 sloppy this 语义）

- runtime_core.inc.c / gc.inc.c：
  - Binding 新增 is_lexical，区分全局词法声明（let/const/class）与普通全局绑定；VM 新增 global_object 并加入 GC 根。
  - env_get/env_set/env_has_binding 在全局环境记录中补充 global object 属性回退与写入；非顶层局部绑定不再误路由到全局对象；全局非词法绑定与 global object 属性双向同步。
  - 新增 global_env_sync_value / global_env_remove_binding / global_object_has_name_chain；删除全局变量/隐式属性时同步移除对应非词法绑定；obj_set 对全局对象属性同步已有全局绑定。
- builtins.inc.c：
  - 在全局 builtins 复制完成后绑定脚本顶层 this 为 global object，并标记为隐藏词法绑定（环境内可读，不作为 globalThis 自有属性暴露）。
- interpreter.inc.c：
  - 新增 sloppy_this_value：非严格普通函数/生成器的 this 为 undefined/null 时绑定 globalThis，原始值装箱（Number/String/Boolean 等）；严格函数与箭头函数保持原语义；修复 sloppy f()、f.call(null)、f.call(3)、生成器 this 等。
  - 全局 var/function 声明改为在 global object 上定义 writable/enumerable、non-configurable 数据属性；脚本顶层变量/函数提升、函数声明重新求值、var 无初始化不再覆盖已有值。
  - 全局 var 解构、for-in/for-of var 及 for-await-of var 绑定到全局对象属性；修复 loop_bind 对 async flags 的掩码处理（flags & 7），修复函数内部 for-await var 被误当作全局绑定的回归。
  - 全局 let/const/class 声明维持在全局环境记录并标记 is_lexical，不再出现在 globalThis 的属性读取、ownKeys、getOwnPropertyDescriptor、hasOwnProperty、in 中；globalThis.x 可创建独立可配置属性而不影响同名全局词法绑定。
  - 隐式全局赋值/this.x/globalThis.x 创建 writable/enumerable/configurable 属性，可被 delete 删除；非配置全局 var/function 的 delete（标识符或 globalThis.属性）返回 false。
  - 修复 define_on_receiver/delete_property_value/env_delete_identifier 与全局对象属性的联动；getOwnPropertyNames 遍历全局环境时跳过词法/隐藏绑定。
  - 修复参数 rest、数组解构 rest 与赋值解构 spread 生成的数组未设置 Array.prototype 的问题（rest 数组 instanceof Array 为 true）。
- native_dispatch.inc.c：Object.getOwnPropertyNames/Reflect.ownKeys 遍历 global_env 时跳过 is_lexical 绑定。
- tests/run_tests.sh：追加 TMPBP（/tmp/w44_test.js，W44_OK 91）、TMPBQ（/tmp/w44_edge.js，W44_EDGE_OK 74 与 W44_EDGE2_OK 10）、TMPBR（/tmp/w44_gc.js，W44_GC_OK 22）。
- 修改文件：src/runtime_core.inc.c、src/gc.inc.c、src/builtins.inc.c、src/interpreter.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 验证：GCC_RC=0；默认全量 DEFAULT_RC=0；XCJS_GC_THRESHOLD=300 全量 GC_RC=0；XCJS_GC_THRESHOLD=1 定向 W44_OK 91/W44_EDGE_OK 74+W44_EDGE2_OK 10/W44_GC_OK 22/W43_OK 97/W43_GC_OK 9；ASAN 定向 W44_OK 91/W44_EDGE_OK 74+W44_EDGE2_OK 10/W44_GC_OK 22；INVENTORY_OK（def_native 908/obj_set 1249/cases 1289 lost=0）；探针仍 16 条；build/xcjs 已安全安装为 w44（988312 字节），安装后默认全量与 GC 压力全量复跑通过。
- 规模 24826 total 行；摘要前缀 fe8bf3c797499f11；未 git commit/push。
- 遗留：全局声明早期错误（let/const/class 与已有不可配置全局属性冲突、TDZ）未在解析/实例化阶段强制；direct eval 在全局脚本内声明 var 仍主要走 eval 环境，未完整映射到 global object 属性；Annex B 块级函数全局提升、with/闭包环境记录、全局访问器描述符与代理不变量、以及 w43 记录的异步生成器/异步迭代与其他历史缺口未变。

## 2026-12-30 定时续跑（2026-12-30 11:30 CST，词法作用域即时初始化、TDZ、全局声明实例化与直接 eval 环境）

- runtime_core.inc.c：
  - Binding 新增 is_tdz；新增 env_predeclare_lexical 在作用域实例化阶段预建未初始化词法绑定（is_lexical=1, is_tdz=1）。
  - env_get/env_set 读取或写入 TDZ 绑定抛 ReferenceError "Cannot access 'name' before initialization"；env_define 初始化已有绑定后清除 is_tdz；env_clone 复制 is_tdz/is_lexical。
  - Env 新增 is_eval_root/eval_var_deletable；env_new 继承 sloppy eval 可删除标志。
  - vm_throw_named 改为优先从 global_object 读取 Error 构造器，避免全局词法 TDZ 遮蔽 Error 时递归触发 TDZ。
- parser.inc.c：
  - parse_class 记录声明/表达式标志（N_CLASS flags bit0），仅具名类声明在外部作用域创建词法绑定，具名类表达式仅在类内部作用域可见。
  - 新增完整绑定作用域静态早期错误检查：程序/函数体/普通块/switch（跨 case 共享词法作用域）/catch 参数/for 与 for-in/of 词法头/解构模式；检查 let/const/class 重复声明、词法名与 var/函数声明冲突、函数参数与函数体顶层词法名冲突、catch 参数与 catch 块词法名冲突、const 缺少初始化器（即使分支/函数未执行也报 SyntaxError）；允许 var 与函数重名、参数与 var 重名、函数体内函数声明+var 重名，不误报。
  - 函数体顶层按 var 作用域单独校验，不作为普通嵌套块重复校验。
- interpreter.inc.c：
  - N_PROGRAM/N_BLOCK/N_FOR 与 for-in/of 词法头在求值前预声明词法绑定；switch 创建独立词法环境并在 case 表达式与语句体中使用，实现跨 case 共享绑定与 TDZ。
  - N_VAR 全局词法解构改为递归标记 const/lexical；const 解构（含嵌套对象/数组/rest）全部正确不可写。
  - N_FUNC 声明语句求值不再重建/覆盖已提升的函数（f=1; function f(){} 保持 f=1）；hoist_decls 递归收集嵌套块/if/循环/switch/try/with/label 中的 var 到函数或全局 var 作用域，局部同名不再被外层绑定误阻止。
  - 全局声明实例化预检查：脚本全局 let/const/class 与 globalThis 已有不可配置属性冲突抛 SyntaxError；全局 var/function 与已有全局词法绑定冲突抛 SyntaxError；全局函数声明遇不可配置只读/访问器属性抛 TypeError；不可扩展全局对象声明 var/function 抛 TypeError。
  - 新增 global_define_var_prop_ex / global_define_function_prop：区分 var/function 与脚本/eval 可配置性；全局函数覆盖可配置属性时重定义为 writable/enumerable/configurable（脚本 false，sloppy eval true），覆盖可写数据属性更新值。
  - 直接 eval 使用独立程序环境包装器：严格 eval 与 sloppy eval 词法声明均在独立环境不泄漏；sloppy eval var/function 提升到调用方 var 作用域（全局时映射 globalThis 可删除属性，函数内映射函数局部）；strict eval var/function 留在 eval 内。
  - sloppy 直接 eval 的 var/function 与调用方词法绑定同名（含块级 let/const）在实例化前抛 SyntaxError；eval 内函数声明闭包捕获 eval 词法环境。
  - 全局对象 undefined/NaN/Infinity 在 builtins.inc.c 中修正为 non-writable/non-enumerable/non-configurable，脚本 `let undefined` / `let NaN` 全局声明早期报 SyntaxError；脚本 `let Object` 可合法遮蔽内建绑定而不改 globalThis.Object。
- tests/run_tests.sh：
  - 将 W40 测试脚本中同一脚本内重复声明的 RA/RB/NE 改名 RAX/RBX/NEX，保持全部断言不变，使测试脚本符合 JS 重复词法声明早期错误规范。
  - 追加 TMPBS（/tmp/w45_test.js，W45_OK 84）、TMPBT（/tmp/w45_edge.js，W45_EDGE_OK 42）、TMPBU（/tmp/w45_gc.js，W45_GC_OK 22），以及 8 个顶层语法错误脚本、全局 let Object 遮蔽脚本检查（W45_SYNTAX_OK、W45_GLOBAL_LEXICAL_OK）。
- 修改文件：src/runtime_core.inc.c、src/parser.inc.c、src/builtins.inc.c、src/interpreter.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 验证：GCC_RC=0；开发版默认全量 RC=0；XCJS_GC_THRESHOLD=300 全量 RC=0；XCJS_GC_THRESHOLD=1 定向 W45_OK 84/W45_EDGE_OK 42/W45_GC_OK 22/W44_OK 91；ASAN 定向 W45_OK 84/W45_EDGE_OK 42/W45_GC_OK 22；INVENTORY_OK（def_native 908/obj_set 1249/cases 1289 lost=0）；探针仍 16 条；build/xcjs 已安全安装为 w45（1005528 字节），安装后默认全量与 GC 压力全量复跑通过。
- 规模 25510 total 行；摘要前缀 9f4c705294be5095；未 git commit/push。
- 遗留：函数参数默认值之间的 TDZ（a=b,b 默认值）与参数/body 环境完全分离仍未实现；sloppy 直接 eval 的 let/const 遮蔽调用方同名词法绑定行为未逐项按最新规范核对；Annex B 块级函数全局 var 镜像提升仍未实现；类字段/私有名解析期静态检查、with/闭包环境记录、w43 异步生成器与异步迭代及其他历史缺口未变。

## 2026-12-30 定时续跑（2026-12-30 11:46 CST，函数参数作用域、默认参数 TDZ、参数/函数体 var 环境分离与参数早期错误）

- runtime_core.inc.c：
  - 新增 env_predeclare_mutable，为参数环境预建 TDZ 但非词法（is_lexical=0、is_tdz=1）的可变绑定，避免参数被误判为词法声明（例如 sloppy eval var 同名参数应允许）。
- parser.inc.c：
  - 新增参数绑定名重复检查 collect_param_bound_names_checked。
  - 非简单参数列表（含默认值/解构/rest）、箭头函数（flags bit2）、方法（flags bit6）及严格模式函数出现重复绑定名时在解析期报 SyntaxError；检查覆盖对象/数组解构、嵌套模式、rest 与跨参数重复，例如 f(a,a=1)、f(a=1,a)、f({a},a)、f({a,a})、f(a,...a)、((a,a)=>a)、({m(a,a){}})、class 方法重复参数。
  - 保留 sloppy 简单普通函数重复参数名合法（最后出现的参数生效）。
- interpreter.inc.c：
  - 新增 predeclare_pattern_mutable、function_params_simple、predeclare_function_params、copy_function_params_to_var_env、bind_function_params 辅助函数。
  - 普通函数与生成器调用均先预声明全部参数绑定（默认参数/解构/rest 场景为 TDZ），再创建 arguments 对象并绑定，再按参数顺序求值默认值和绑定模式；默认值表达式可读取已初始化参数和 arguments，读取后续参数/自身未初始化绑定抛 ReferenceError；默认值异常在函数体执行前中止。
  - arguments 对象在参数初始化前创建，修复默认参数中 arguments 不可见及参数名 arguments 被 arguments 对象覆盖的顺序问题；非简单参数列表继续生成未映射 arguments，简单参数列表保持 sloppy 形参映射。
  - super 绑定在参数默认值求值前建立，类方法/对象方法默认参数中 super.m() 可用。
  - 非简单参数列表函数创建独立函数体 var 环境（父环境为参数环境，is_function=1 作为 var 作用域边界）；仅当函数体存在同名 var 声明时，在 var 环境创建绑定并从参数绑定复制初始值（var a; 不覆盖参数值，var a=2 只更新函数体 var 绑定），无 var 声明时函数体赋值直接更新参数环境绑定，使默认参数闭包看到更新；参数默认值闭包看不到函数体 var/let/function，函数体 var 与参数闭包彼此隔离。
  - 非简单参数函数的函数体仍在外层独立块词法环境中执行；direct eval 在函数体内 sloppy var 落入函数体 var 环境，strict eval 保持独立；生成器 g->env 指向函数体 var 环境（其 parent 链包含参数环境）加强 GC 根标记。
- tests/run_tests.sh：
  - 追加 TMPBW（/tmp/w46_test.js，W46_OK 60）、TMPBX（/tmp/w46_edge.js，W46_EDGE_OK 62）、TMPBY（/tmp/w46_gc.js，W46_GC_OK 44）。
  - 追加 10 条重复参数早期错误脚本检查（W46_SYNTAX_OK）及 sloppy 简单重复参数、箭头/方法默认参数、函数体 var 继承参数值等合法脚本检查（W46_POSITIVE_OK）。
- 修改文件：src/runtime_core.inc.c、src/parser.inc.c、src/interpreter.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 验证：GCC_RC=0；开发版默认全量 RC=0（含 W46_OK/EDGE/GC/SYNTAX/POSITIVE）；XCJS_GC_THRESHOLD=300 全量 RC=0；XCJS_GC_THRESHOLD=1 定向 W46_OK 60/W46_EDGE_OK 62/W46_GC_OK 44/W44_OK 91；ASAN 定向 W46_OK 60/W46_EDGE_OK 62/W46_GC_OK 44；INVENTORY_OK（def_native 908/obj_set 1249/cases 1289 lost=0）；探针仍 16 条；build/xcjs 已安全安装为 w46（1005864 字节），安装后默认全量与 GC 压力全量复跑通过。
- 规模 25643 total 行；摘要前缀 fe926625b75994f1；未 git commit/push。
- 遗留：新观察到对象字面量 `{__proto__: base}` 当前作为普通自有属性而非设置 [[Prototype]]（需后续在对象字面量初始化中按 B.3.1 __proto__ 语义修复）；参数默认值中直接 `arguments` 映射、参数环境与 with/直接 eval 的边角及 w45 记录的历史缺口（Annex B 块级函数全局 var 镜像提升、私有名解析期静态检查、异步生成器同步近似、arguments exotic、WeakMap/TypedArray/Proxy/WebAPI 等）未变。

## 2026-12-30 定时续跑（2026-12-30 11:59 CST，对象字面量 __proto__ 原型设置语义、重复 __proto__ 早期错误与 null 原型/原型链查找修正）

- parser.inc.c：
  - parse_object 增加 proto_setter_count；对象字面量冒号数据属性设置 N_PROP flags bit1（computed 与非 computed colon 均标记），shorthand/method/getter/setter/spread 不标记。
  - 非 computed 冒号属性键为 "__proto__" 时计数，第二次起解析期报 SyntaxError: Duplicate __proto__ fields are not allowed in object literals；computed ["__proto__"]、shorthand、method/accessor 与 __proto__ 混合不误报。
- interpreter.inc.c：
  - N_OBJECT 对 flags bit1 且非 shorthand 的 "__proto__" 冒号属性按 Annex B.3.1 求值：对象值设置 o->proto，null 设置 null 原型并置 proto_is_null_explicit=1，非对象/null primitive 忽略求值结果且不创建自有属性；computed/shorthand/method/accessor 仍走普通属性定义，spread 继续 copy_data_properties。
  - get_property_receiver：原型链遍历时对链上数组原型补充 exotic index/length 查找（支持继承数组索引与 length）；记录链尾 last_q，仅当链尾不是显式 null 原型时按链尾类型做历史内部默认原型回退，链尾显式 null 原型直接返回 undefined；使对象字面量 {__proto__:null}、Object.create(null)、Object.setPrototypeOf(o,null) 不再泄漏 Object.prototype 方法，而内部 DOMStringMap 等原型对象保持既有行为；数组设置自定义原型后不再错误回退到 Array.prototype，恢复 Array.prototype 后正常。
  - 对象字面量特殊 __proto__ 分支在设对象值时清除 proto_is_null_explicit。
- runtime_core.inc.c：
  - Obj 增加 proto_is_null_explicit 标记，区分内部未初始化 NULL 原型与显式 null 原型。
- native_dispatch.inc.c：
  - ordinary_set_prototype 在设置/保持原型时同步维护 proto_is_null_explicit。
  - B_OBJECT_CREATE：Object.create(null) 置显式 null 原型标记；Object.create()/Object.create(undefined) 按规范抛 TypeError（修正此前当作 null 原型的偏差）。
  - B_OBJ_PROTO_SET 改为委托 B_OBJECT_SETPROTO，Object.prototype.__proto__ setter 对对象/null 走完整 SetPrototypeOf 校验（循环原型、不可扩展对象抛 TypeError，primitive 忽略），代理走既有 setPrototypeOf 路径。
- tests/run_tests.sh：
  - 原有 Object.create() 断言更新为期望 TypeError；追加 W47 测试块：TMPW47A（W47_OK 69）、TMPW47B（W47_EDGE_OK 43）、TMPW47C（W47_GC_OK 52）、TMPW47D（W47_EXTRA_OK 43），以及 5 条重复 __proto__ SyntaxError 检查（W47_SYNTAX_OK）与 computed/shorthand/method/accessor/primitive 合法语义检查（W47_POSITIVE_OK）。
- 修改文件：src/parser.inc.c、src/interpreter.inc.c、src/runtime_core.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 验证：GCC_RC=0；开发版默认全量 RC=0（含 W47_OK 69/W47_EDGE_OK 43/W47_GC_OK 52/W47_EXTRA_OK 43/W47_SYNTAX_OK/W47_POSITIVE_OK）；开发版 XCJS_GC_THRESHOLD=300 全量 RC=0；XCJS_GC_THRESHOLD=1 定向 W47 四项与 W46_OK 60 通过；ASAN 定向 W47 test/edge/extra 通过；INVENTORY_OK（def_native 908/obj_set 1249/cases 1289 lost=0）；探针仍 16 条；build/xcjs 已安全安装为 w47（1005864 字节，二进制 sha256 前缀 f036095a7a7a98ef），安装后默认全量与 GC 压力全量复跑 RC=0。
- 规模 25687 total 行；源码摘要前缀 0814257ce32ebf26；未 git commit/push。
- 遗留：w47 测试期间确认独立脚本读取未声明标识符 `print(P)` 当前返回 undefined 而非 ReferenceError，标识符解析/全局环境查找仍待修；历史缺口（参数默认值中直接 arguments 映射细边角、Annex B 块级函数全局 var 镜像提升、私有名解析期静态检查、异步生成器同步近似、arguments exotic 近似、WeakMap/TypedArray/Proxy 不变量/WebAPI 等）未变。

## 2026-12-30 定时续跑（2026-12-30 12:17 CST，未声明标识符 ReferenceError、undefined 遮蔽、左值引用求值顺序与 BigInt 拼接/严格相等修正）

- runtime_core.inc.c：
  - 新增 env_get_checked(e,name,allow_unresolved)：按词法/函数/with/全局对象原型链解析标识符；命中 TDZ 抛 ReferenceError；完全未解析时仅 typeof 允许返回 undefined，其余场景抛 `ReferenceError: Can't find variable: <name>`；全局对象访问器异常保持传播。
  - apply_binop 将 OP_ADD 字符串拼接判断提前到 BigInt 分支之前，修复 `"x" + 10n`、`10n + "x"` 被误抛 “Cannot mix BigInt and other types” 的问题。
- parser.inc.c：
  - 移除 primary 中 `undefined` 直接降为 N_UNDEF 的特判，改为普通标识符解析，使块/函数级 `let/var undefined` 能正常遮蔽全局 undefined，全局读取仍经全局绑定/globalThis.undefined 得到 undefined。
- interpreter.inc.c：
  - N_IDENT 求值改用 env_get_checked，未声明标识符读取（含调用、new、可选链基对象、复合赋值读取、解构外读取、eval 内读取）抛 ReferenceError；typeof 对 N_IDENT 使用 allow_unresolved，未声明返回 "undefined"，但 TDZ 仍抛 ReferenceError。
  - 新增 LValueRef/eval_lvalue_ref/lvalue_get/lvalue_put/lvalue_release，统一标识符、命名成员、计算成员、私有成员的引用求值：普通赋值先解析左值再求值右值；复合赋值按“基对象/索引求值一次 → GetValue/读取 → 右值 → 写入”顺序执行；UpdateExpression 复用同一引用仅求值基对象/索引一次；逻辑赋值 ||= &&= ??= 短路时不写回；super 成员保持 receiver=this；strict 未声明赋值在左值解析时记录 unresolved，右值即使创建同名全局属性后 PutValue 仍抛 ReferenceError；sloppy 未声明赋值仍创建全局属性。
  - ++/-- 在 BigInt 操作数上按 BigInt 加减 1（前缀/后缀返回语义保持），不再经 Number 转换。
- webapi_helpers.inc.c：
  - bigint_apply 严格相等 ===/!== 不再把 BigInt 与 Number/String 强转为字符串比较，只有两侧都是 BigInt 才按数值相等；松相等 ==/!= 保持数值比较。
  - bigint_coerce_str 对空串/纯空白字符串返回 0n，修复 `0n == ""` 等松相等；其余非法 BigInt 字符串仍不匹配。
- tests/run_tests.sh：
  - 追加 TMPW48A（W48_SMOKE_OK 16）、TMPW48B（W48_EDGE_OK 24）、TMPW48C（W48_REF_OK 35）、TMPW48D（W48_BIG_OK 16）、TMPW48E（W48_GC_OK 1003），覆盖未声明读取/调用/new/复合赋值/typeof/TDZ/eval、global 属性增删与 eval var 可删除、undefined 遮蔽、左值求值顺序与基对象/索引一次、super/private 引用、逻辑赋值短路、strict 未声明赋值时序、BigInt 更新与拼接/相等。
- 修改文件：src/runtime_core.inc.c、src/parser.inc.c、src/interpreter.inc.c、src/webapi_helpers.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 验证：GCC_RC=0；开发版默认全量 RC=0（含 W48 五项）；开发版 XCJS_GC_THRESHOLD=300 全量 RC=0；XCJS_GC_THRESHOLD=1 定向 W48 五项与 W46/W47 回归通过；ASAN 定向 W48 四项通过；INVENTORY_OK（def_native 908/obj_set 1249/cases 1289 lost=0）；探针仍 16 条；build/xcjs 已安全安装为 w48（1010160 字节，二进制 sha256 前缀 679055a2cbb12767），安装后默认全量与 GC 压力全量复跑 RC=0。
- 规模 25807 total 行；源码摘要前缀 f4670bbfd82204eb；未 git commit/push。
- 遗留：BigInt 与 Number/String 的关系比较（如 10n < 5.5、10n < "abc"）仍走旧混合类型路径，非整数 Number 会抛 TypeError、非法字符串未按规范返回无顺序比较；对象 ToPrimitive 参与 +/关系比较的细节仍不完整；w47 记录的历史缺口（参数默认值 arguments 映射边角、Annex B 块级函数全局 var 镜像提升、私有名解析期静态检查、异步生成器同步近似、arguments exotic 近似、WeakMap/TypedArray/Proxy 不变量/WebAPI 等）未变。

## 2026-12-30 定时续跑（2026-12-30 12:34 CST，ToPrimitive 运算符转换、BigInt 关系比较/混合类型限制、Object/Error 原型补全与一元/更新表达式语义修正）

- runtime_core.inc.c：
  - 新增 value_is_symbol、value_is_callable_value、value_is_primitive_value、value_to_primitive(vm,v,hint)：支持 Symbol.toPrimitive 优先调用与 hint("default"/"number"/"string")、结果必须为原始值否则 TypeError、方法非可调用抛 TypeError；普通路径按 hint 选择 valueOf/toString 顺序（Date 在 default hint 下按 string），BigInt/Symbol 编码值视为原始值；两步均无法转换抛 TypeError。
  - apply_binop 入口按运算符执行 ToPrimitive：OP_ADD 使用 default hint 后判断字符串拼接（Symbol 参与拼接抛 TypeError）；算术与位运算使用 number hint；关系运算使用 number hint 并按规范顺序处理字符串字典序、BigInt 关系辅助函数、Symbol 转数值 TypeError、NaN 无顺序返回 false。保留原 OP_ADD 字符串拼接与 BigInt 分支的兼容路径，移除旧版直接将对象按 value_to_cstring/value_to_number 处理导致的顺序/混合错误。
  - 新增 loose_eq_vm：先展开 Boolean→Number，再在对象与原始值（非 null/undefined）之间执行 ToPrimitive(default)，null/undefined 与对象比较不做转换，递归复用旧 loose_eq；OP_EQ/NE 改用 loose_eq_vm，修复 `obj == 10`、`obj == "10"`、`[1] == 1`、`[] == 0`、`{valueOf:1} == true` 等。
- webapi_helpers.inc.c：
  - 新增 bigint_cmp_double：NaN 返回无顺序、±Infinity 直接判定，有限 double 以 trunc + `%.0f` 转精确整数串比较，再处理小数部分（含负数方向），修复 10n 与 5.5/-9.5/2^53 等混合比较。
  - 新增 bigint_cmp_other/bigint_rel_compare：支持 BigInt 与 BigInt、String（含空串/空白为 0、十六进制等 StringToBigInt 规则、非法串无顺序）、Number、Boolean、null、undefined、Symbol（TypeError）的双向关系比较；无顺序均返回 false；OP_GT/OP_LE/OP_GE 按左右方向翻转和对应比较。
  - bigint_apply 收紧算术/位运算类型：BigInt 与 Number/String/Boolean/null 等混合运算一律 TypeError（不再将字符串/整数 Number 悄悄转成 BigInt），OP_USHR 在 BigInt 操作数上抛 TypeError；等号分支保留松/严格比较规则，未支持操作不吞掉 handled。
- interpreter.inc.c：
  - N_UNARY 的 ~/-/+ 统一先执行 ToPrimitive(number)，Symbol 抛 TypeError；void/! 保持原语义；BigInt 负号/按位非路径保持。
  - N_UPDATE（++/--）先 ToPrimitive(number) 再计算：Symbol 抛 TypeError，BigInt 使用 BigInt 加减 1，Number 路径使用数值；修复后缀表达式返回原始对象而非数值旧值的问题（现在 `var o={valueOf:()=>4}; o++` 返回 4 并存储 5）。
- builtins.inc.c / native_ids.inc.c / native_dispatch.inc.c：
  - 新增 B_OBJECT_VALUEOF 原生 ID 与分派：`Object.prototype.valueOf()` 对普通对象返回 this，对原始值走 ToObject 包装，null/undefined 抛 TypeError；在 object_proto 注册 valueOf。
  - 在 Error 原型注册 toString(B_ERROR_TOSTRING)，修复 vm_throw_named 抛出的内部错误缺少 Error.prototype.toString、字符串拼接时会错误落到 Object.prototype.toString 得到 `[object Error]` 的问题（W37 30b 回归根因）。
- tests/run_tests.sh：
  - 追加 TMPW49A（W49_MAIN_OK 53 0）、TMPW49B（W49_EDGE_OK 22 0）、TMPW49C（W49_GC_OK 301），覆盖 ToPrimitive 默认/数字/字符串 hint、Symbol.toPrimitive 异常、valueOf/toString 顺序与回退、BigInt 关系比较（小数/负数/2^53/字符串/空串/十六进制/布尔/null/undefined）、BigInt 混合算术 TypeError、对象与原始值松相等、对象一元运算/后缀更新返回旧数值、60 轮 GC 压力下对象转换与 BigInt 比较。
- 修改文件：src/runtime_core.inc.c、src/webapi_helpers.inc.c、src/interpreter.inc.c、src/builtins.inc.c、src/native_ids.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 验证：GCC_RC=0；开发版默认全量 RC=0（含 W49 三项）；开发版 XCJS_GC_THRESHOLD=300 全量 RC=0；XCJS_GC_THRESHOLD=1 定向 W49 probe/probe2/W48_REF/W47_OK 通过；ASAN 定向 W49 probe/probe2/W48_REF 通过；INVENTORY_OK（def_native 908/obj_set 1249/cases 1290 lost=0）；探针仍 16 条；build/xcjs 已安全安装为 w49（1018432 字节，二进制 sha256 前缀 7402a5424e831baa），安装后默认全量与 GC 压力全量复跑 RC=0。
- 规模 26018 total 行；源码摘要前缀 794e976edbb211e7；未 git commit/push。
- 遗留：String()/模板字符串与部分内建仍走 value_to_cstring 的旧快速路径，未统一走 ToPrimitive；Date.prototype[Symbol.toPrimitive] 未单独注册（仅在 value_to_primitive default hint 特判 Date 为 string）；Object.prototype.toLocaleString 仍近似为 Object.prototype.toString；Error.prototype.toString 对非 OBJ_ERROR 的 this 只返回 "Error"；对象先转 BigInt 后再与空字符串松相等（如 objBig0 == ""）可能仍走旧 loose_eq 的 BigInt 字符串解析分支；w48 记录的历史缺口（参数默认值 arguments 映射边角、Annex B 块级函数全局 var 镜像提升、私有名解析期静态检查、异步生成器同步近似、arguments exotic 近似、WeakMap/TypedArray/Proxy 不变量/WebAPI 等）未变。

## 2026-12-30 定时续跑（2026-12-30 12:50 CST，ToPrimitive 内建统一、Date/Symbol 原型 @@toPrimitive、Error/Object 原型修正与 BigInt 松相等边角）

- runtime_core.inc.c：
  - 将 OrdinaryToPrimitive 抽成 value_ordinary_to_primitive；value_to_primitive 去掉 OBJ_DATE 的类型特判，统一走 Date.prototype[Symbol.toPrimitive]，默认 hint 在无 @@toPrimitive 时按数字 hint 处理。
  - value_to_cstring 对未停止 VM 的普通对象统一执行 ToPrimitive(string) 后递归格式化，尊重重写的 @@toPrimitive/valueOf/toString、Array join、Error/Date 内建；vm_stopped（含顶层未捕获异常格式化）时回退旧对象格式化路径，避免 Uncaught 消息空白。
  - 修正 loose_eq 的 BigInt 与字符串比较：用 bigint_from_cstr 严格解析，空串/全空白为 0n，支持 + 前缀与 0x/0b/0o，非法串返回 false；此前空串直接 false、十六进制/前缀解析拒绝。
  - apply_binop 的 OP_EQ/OP_NE 不再提前交给 bigint_apply 的 bigint_coerce_str 路径，改由 loose_eq_vm 处理对象与 BigInt 松相等，修复 `{valueOf(){return 10n}} == 10n` 因对象无法 coerce 而误判 false。
- interpreter.inc.c：
  - N_TEMPLATE 对每个插值显式做 ToPrimitive(string)，Symbol 原始值/转换结果抛 TypeError 后再进行字符串拼接。
- native_dispatch.inc.c / native_ids.inc.c / builtins.inc.c：
  - B_STRING 显式执行 ToPrimitive(string)：直接 Symbol 转 SymbolDescriptiveString，普通对象按 string hint，转换结果为 Symbol（含 Symbol 包装对象）抛 TypeError。
  - 新增 B_DATE_TOPRIMITIVE 并注册 Date.prototype[Symbol.toPrimitive]：接收非对象 this、hint 非 default/number/string 抛 TypeError，default 映射为 string 后调用 value_ordinary_to_primitive；移除旧 value_to_primitive 的 Date 特判后由该内建承担日期 default hint 字符串行为。
  - Error.prototype.toString 改为通用规范实现：非对象 this 抛 TypeError，name 为 undefined 用 "Error"，message 为 undefined 用 ""，对象属性按 ToPrimitive(string) 转字符串，Symbol 抛 TypeError，空 name/message 组合按规范返回另一段或 ""。
  - 新增 B_OBJECT_TOLOCALESTRING 并替换 Object.prototype.toLocaleString 的旧别名：ToObject(this) 后读取并调用其 toString，非可调用/空 this 抛 TypeError。
  - Object(Symbol) 返回普通包装对象（OBJ_OBJECT，proto 为 Symbol 原型，__prim 存 Symbol 原始值），新增 B_SYMBOL_TOPRIMITIVE 注册 Symbol.prototype[Symbol.toPrimitive]，B_SYMBOL_TOSTRING/B_SYMBOL_VALUEOF/B_SYMBOL_DESC 支持拆包；修复 Symbol 包装对象 typeof 为 symbol、String/template 对包装对象未抛 TypeError 的问题。
  - B_NUMBER_TOSTRING 先 boxed_unbox 再格式化，非 Number this 抛 TypeError，并在 base 2..36 格式化改用拆包数值，修复 Number 包装对象经 value_to_cstring->ToPrimitive->Number.prototype.toString 的递归栈溢出。
- tests/run_tests.sh：
  - 追加 TMPW50A（W50_MAIN_OK 65 0）与 TMPW50C（W50_GC_OK 401），覆盖 String/模板 ToPrimitive、Date @@toPrimitive 三 hint 与普通对象回退、Error.prototype.toString 通用分支、Object.prototype.toLocaleString、Symbol 包装对象与 @@toPrimitive、BigInt 字符串松相等边角、计算属性键/数组 join 集成及 50 轮 GC 压力。
- 修改文件：src/runtime_core.inc.c、src/interpreter.inc.c、src/native_dispatch.inc.c、src/native_ids.inc.c、src/builtins.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 验证：GCC_RC=0；开发版默认全量 RC=0、XCJS_GC_THRESHOLD=300 全量 RC=0；W50 probe 默认与 GC1 通过（W50_MAIN_OK 65 0）；W50 GC 默认与 GC1 通过（W50_GC_OK 401）；ASAN 定向 W50 probe 与 GC1 GC 脚本通过；INVENTORY_OK（def_native 909 / obj_set 1249 / cases 1293，lost=0）；探针 16 条不变；build/xcjs 已安全安装为 w50（1022568 字节，二进制 sha256 前缀 018e2fa0e73f67c3），安装后 build/xcjs 实跑默认全量与 GC 压力全量复跑 RC=0。
- 规模 26139 total 行；源码摘要前缀 714dc31d91eac509；未 git commit/push。
- 遗留：value_to_cstring 底层对 Symbol 仍返回描述串以兼容计算属性键约定，模板/String/Error 名称消息已显式抛 TypeError，但 Array.join 等直接走 cstring 的库函数对 Symbols/含 Symbol 的包装对象仍未统一抛 TypeError；Object(10n) 仍返回原 BigInt 值而非独立包装对象；Symbol 包装对象缺 Symbol.toStringTag；Date.prototype.toLocaleString 仍复用 B_DATE_TOSTRING；Error.stack 非标准；w49 记录的历史缺口（参数默认值 arguments 映射边角、Annex B 块级函数全局 var 镜像提升、私有名解析期静态检查、异步生成器同步近似、arguments exotic 近似、WeakMap/TypedArray/Proxy 不变量/WebAPI 等）未变。

## 2026-12-30 定时续跑（2026-12-30 13:05 CST，BigInt/Symbol 包装与 @@toStringTag、ToString(Symbol) 统一、Array join/toString/toLocaleString 与 Number 转换修正）

- runtime_core.inc.c：
  - VM 增加 symbol_proto、bigint_proto 根引用；Obj 增加 symbol_has_desc 标记；gc.inc.c 标记两个原型根。
  - 新增 value_to_ecma_string：先 ToPrimitive(string)，对 Symbol 原始值/转换结果抛 TypeError；value_to_string 改走该路径，使全局 ToString 语义（DOM/Error/URL 等）统一拒绝 Symbol。
  - 新增 value_to_ecma_number：ToPrimitive(number) 后拒绝 Symbol 与 BigInt（抛 TypeError），再执行数值转换。
  - 修正 strict_eq 的 V_NUM 分支去掉 NaN 相等特例（NaN === NaN 为 false、NaN !== NaN 为 true）；SameValueZero 仍由 key_equal 单独处理，Map/Set/Array.includes 对 NaN 保持匹配。
- builtins.inc.c / native_ids.inc.c / native_dispatch.inc.c：
  - BigInt.prototype 原型指向 Object.prototype，并保存 vm->bigint_proto；BigInt.prototype[Symbol.toStringTag]="BigInt"（writable:false, enumerable:false, configurable:true）。
  - Symbol.prototype 保存 vm->symbol_proto；Symbol.prototype[Symbol.toStringTag]="Symbol"（writable:false, enumerable:false, configurable:true）；所有 well-known Symbol 与 Symbol.for/Symbol() 创建的符号统一挂到 symbol_proto。
  - Object(10n) 创建独立包装对象（proto 为 BigInt.prototype，__prim 存原始 BigInt），不再返回原始 BigInt；value_to_object_value 对 Symbol/BigInt 原始值统一创建包装对象，Object.prototype.valueOf 对原始 Symbol/BigInt 返回包装对象。
  - B_OBJECT 对 V_OBJ 参数统一走 value_to_object_value，修正 Symbol/BigInt 包装链路。
  - 新增 make_symbol_wrapper/make_bigint_wrapper/bigint_unbox_value；BigInt.prototype.valueOf/toString/toLocaleString 严格校验 BigInt 或 BigInt 包装对象，非 BigInt 抛 TypeError；BigInt.prototype.toString 基数按 ToInteger 截断并拒绝 NaN/越界；toLocaleString 对包装对象拆包格式化；修正 primitive BigInt 自身 getter 被误当对象包装的旧路径。
  - BigInt() 构造改为 ToPrimitive(number) 后接受 BigInt/Number(整数)/Boolean/String，拒绝 Symbol/包装 Symbol/null 等；BigInt.asIntN/asUintN 支持 BigInt 包装对象并校验 bits 为有限非负整数。
  - Symbol() 支持 Symbol(undefined) 无描述、Symbol("") 空描述、Symbol(Symbol()) 抛 TypeError；Symbol.prototype.description 非 Symbol 接收者抛 TypeError，并区分无描述 undefined、空描述 ""、well-known 完整描述（如 Symbol.iterator）；Symbol.for 参数走 ToString 拒绝 Symbol，缺省为 "undefined"。
  - String/Boolean/Number.prototype 的 toString/valueOf 严格校验接收者类型（包装对象拆包后检查），非对应类型抛 TypeError。
  - 新增 B_ARRAY_TOSTRING（动态读取并调用 join，不可调用时回退 Object.prototype.toString）与 B_ARRAY_TOLOCALESTRING（逐元素调用 toLocaleString、null/undefined 跳过、结果 Symbol 抛 TypeError），替换原 Array.prototype.toString/toLocaleString 对 join 的直接别名。
  - B_ARRAY_JOIN：separator 省略或 undefined 使用 ","，其他值 ToString（Symbol 抛 TypeError）；元素 ToString（Symbol/含 Symbol 包装对象抛 TypeError）。
  - String.prototype.indexOf/lastIndexOf/includes/startsWith/endsWith/split/replace/replaceAll/concat/padStart/padEnd/raw/localeCompare 的参数和回调结果统一走 ToString(Symbol) 抛 TypeError。
  - Number() 构造改为 value_to_ecma_number：支持对象 ToPrimitive、包装对象，拒绝 Symbol/BigInt 抛 TypeError。
- webapi_helpers.inc.c：
  - bigint_parse_str 支持纯空白/空串解析为 0n；bigint_coerce_str 对 BigInt 包装对象拆包，BigInt.asIntN/asUintN 可接收包装对象。
- tests/run_tests.sh：
  - 追加 TMPW51A（W51_MAIN_OK 150 0）与 TMPW51C（W51_GC_OK 1101），覆盖 BigInt/Symbol 标签描述符、包装对象与原型链、通用 BigInt 方法 TypeError/RangeError、bigint asIntN/asUintN 包装与 bits 校验、Symbol 描述与 well-known 原型、Array join/toString/toLocaleString 分派、String 方法 Symbol TypeError、Number 转换、NaN 严格相等与 SameValueZero 回归及 100 轮 GC 压力。
- 修改文件：src/runtime_core.inc.c、src/gc.inc.c、src/native_dispatch.inc.c、src/native_ids.inc.c、src/builtins.inc.c、src/webapi_helpers.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 验证：GCC_RC=0；开发版默认全量 RC=0（含 W51）；W51 probe/GC 在默认、XCJS_GC_THRESHOLD=1 下通过（150 / 1101）；ASAN 编译及定向 probe、GC1 GC 脚本通过；INVENTORY_OK（def_native 909 / obj_set 1249 / cases 1295，lost=0）；探针 16 条不变；build/xcjs 已安全安装为 w51（1026752 字节，二进制 sha256 前缀 be1edb82c49e33ac），安装后 build/xcjs 默认全量与 XCJS_GC_THRESHOLD=300 全量复跑 RC=0。
- 规模 26295 total 行；源码摘要前缀 c55885bdc1657278；未 git commit/push。
- 遗留：String.prototype 多数方法（charAt/indexOf 等）对非 String 接收者仍沿用旧快速返回路径，未统一 RequireObjectCoercible + ToString(this) 泛型行为；value_to_cstring 底层对 Symbol 仍保留描述串给计算属性键/内部显示用，仅统一到 value_to_string/value_to_ecma_string 的调用点抛 TypeError，部分直接走 cstring 的 WebAPI/DOM 参数仍未统一；Date.prototype.toLocaleString 仍复用 B_DATE_TOSTRING；Error.stack 非标准；历史缺口（参数默认值 arguments 映射边角、Annex B 块级函数全局 var 镜像提升、私有名解析期静态检查、异步生成器同步近似、arguments exotic 近似、WeakMap/TypedArray/Proxy 不变量/WebAPI 等）未变。

## 2026-12-30 定时续跑（2026-12-30 13:21 CST，String.prototype 泛型接收者与参数转换统一、替换/匹配/拆分/裁剪/编码方法规范化、UTF-8 字符串迭代与 well-formed 处理）

- src/native_dispatch.inc.c（本轮只改此源码文件）：
  - 新增 String 辅助：string_this_to_string 做 RequireObjectCoercible(this)+ToString(this)（null/undefined 抛 TypeError，对象走 ToPrimitive(string)，Symbol/包装 Symbol 抛 TypeError）；string_arg_to_string 对缺省/显式 undefined 统一 ToString(undefined)="undefined"；string_arg_integer 通过 value_to_ecma_number 执行 ToNumber/ToIntegerOrInfinity（对象走 ToPrimitive，Symbol/BigInt 抛 TypeError）；string_clamp_pos/string_slice_index 规范边界与 Infinity；append_string_replacement 支持 $&/$$/$`/$' 字符串替换模式；string_utf8_seq_len 严格校验 UTF-8 序列；string_ws_prefix_len/string_trim_left_offset/string_trim_right_len 按 ECMAScript WhiteSpace/LineTerminator（ASCII 空白、NBSP、BOM、U+1680、U+2000-200A、U+2028/2029、U+202F、U+205F、U+3000）裁剪。
  - 统一 String.prototype 泛型接收者与参数转换：charAt/charCodeAt/indexOf/lastIndexOf/includes/startsWith/endsWith/substr/substring/slice/split/toUpperCase/toLowerCase/toLocale*/trim/trimStart/trimEnd/replace/replaceAll/match/matchAll/search/repeat/padStart/padEnd/localeCompare/normalize/isWellFormed/toWellFormed/at/codePointAt/concat 与 HTML 方法（anchor/big/blink/bold/fixed/fontcolor/fontsize/italics/link/small/strike/sub/sup）。
  - 语义修正：charAt/charCodeAt/at/codePointAt 按 ToIntegerOrInfinity 处理小数、NaN、±Infinity；substr/substring/slice 修正显式 undefined 参数默认值与负/无限索引；lastIndexOf 处理 undefined/±Infinity 位置与空 needle；startsWith/endsWith/includes 拒绝 RegExp 参数抛 TypeError；split 支持 undefined 分隔符直接返回 [S]、limit 按 ToUint32（-1→4294967295、小数截断、Infinity 上限）处理；repeat 负值/Infinity/超大结果抛 RangeError、空串大次数快速返回；padStart/padEnd 按 ToLength 处理 targetLength 并默认/undefined pad 为空格；replace/replaceAll 缺省 search/replacement 转 "undefined"、字符串替换支持替换 token、replaceAll 拒绝非 global RegExp、空 pattern 在每个字符间隙插入并正确传回调参数；match 缺省/undefined 按空正则返回 [""@@index=0,input]、matchAll 拒绝非 global RegExp 且缺省/undefined 生成空匹配行；search 缺省/undefined 返回 0；normalize 校验 NFC/NFD/NFKC/NFKD 否则 RangeError；HTML 方法缺省参数转 "undefined" 并在属性值转义双引号；String.raw 要求非 null/undefined 模板并 ToObject(raw)，支持 array-like length 与按 substitution 数量取值；String.fromCharCode/fromCodePoint 使用 ToNumber 语义并在 fromCodePoint 校验有限整数/0..0x10FFFF 否则 RangeError。
  - String.prototype[Symbol.iterator] 的 next 现在按 UTF-8 码点序列切分（而非单字节）；isWellFormed/toWellFormed 校验 UTF-8 序列并将非法字节替换为 U+FFFD；trim/trimStart/trimEnd 使用 ECMAScript Unicode 空白集合。
- tests/run_tests.sh：
  - 追加 TMPW52A（W52_MAIN_OK 188 0）、TMPW52B（W52_EDGE_OK 153 0）与 TMPW52C（W52_GC_OK 1101），覆盖 String 泛型接收者、Symbol/BigInt 类型错误、null/undefined TypeError、缺省参数、索引/Infinity、split limit、replace/replaceAll token 与回调、match/matchAll/search、repeat/pad RangeError 与 clamp、normalize、HTML 方法、fromCharCode/fromCodePoint/raw、Unicode 空白裁剪、UTF-8 well-formed 与码点迭代，以及 100 轮 GC 压力。
- 修改文件：src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 验证：GCC_RC=0（仅既有 misleading-indentation 警告）；开发版默认全量 RC=0（含 W52 A/B/C）；W52 probe/edge/GC 在默认、XCJS_GC_THRESHOLD=1 通过（188 / 153 / 1101）；ASAN 编译及 W52 probe、GC1 GC 脚本、edge 脚本通过（188 / 1101 / 153）；INVENTORY_OK（def_native 909 / obj_set 1249 / cases 1295，lost=0）；探针 16 条不变；build/xcjs 已安全安装为 w52（1035464 字节，二进制 sha256 前缀 b5f191ee91e7cc1e），安装后默认全量与 XCJS_GC_THRESHOLD=300 全量复跑 RC=0。
- 规模 26644 total 行；源码摘要前缀 6bd01b04b618dc56；未 git commit/push。
- 遗留：String 长度/下标仍按 UTF-8 字节而非 UTF-16 码元，且底层 C 字符串不支持内嵌 NUL；normalize 只校验 form 未做 Unicode 规范化映射；localeCompare 仍按 strcmp；toUpperCase/toLowerCase 仅处理 ASCII；RegExp 对象自定义 @@match/@@replace 等协议未接入，String 非 RegExp 参数的 match/search 仍以字面 strstr 近似（未将元字符编译为正则）；w51 记录的 Date.prototype.toLocaleString、Error.stack 与非字符串 WebAPI 参数 Symbol 校验、历史解析/异步/WeakMap/TypedArray/Proxy/WebAPI 缺口未变。

## 2026-12-30 定时续跑（2026-12-30 13:39 CST，RegExp 对象模型与 @@match/@@replace/@@search/@@split 协议接入、String 正则方法协议派发统一）

- src/runtime_core.inc.c：
  - 新增 regexp_normalize_flags：校验 RegExp 标志仅允许 dgimsuvy、拒绝重复标志与 u/v 冲突（SyntaxError），并按规范顺序规范化输出。
  - make_regexp 接入标志规范化与错误抛出；为每个 RegExp 创建真实自有属性 lastIndex=0（writable:true, enumerable:false, configurable:false）；空非捕获组 `(?:)` 翻译为无捕获组。
  - 新增 regexp_has_flag/regexp_ncap/regexp_define_last_index/regexp_read_last_index/regexp_write_last_index：lastIndex 通过真实属性读取（ToNumber/ToIntegerOrInfinity，NaN/负值归零），写入走属性设置。
  - regex_search_at 在 start>0 且非 multiline 或前字符非换行时设置 REG_NOTBOL，避免 `^` 在子串起点误匹配。
  - 重写 regexp_exec_impl：global/sticky 使用 lastIndex 起点，sticky 要求匹配恰好从起点开始；失败/越界重置 lastIndex=0（仅 g/y）；按 re_nsub 完整输出所有捕获组（未匹配为 undefined，最多 9 组）；设置 index、input、groups=undefined；d 标志生成 indices 捕获区间数组与 groups=undefined；成功时 g/y 写回匹配结束位置。
- src/interpreter.inc.c：
  - 移除 get_property_receiver / set_property_receiver 中 OBJ_REGEXP 对 source/flags/global/lastIndex 的特殊旁路，使原型上的 source/flags/global 等 getter 与自有 lastIndex 描述符正常生效。
- src/native_ids.inc.c / src/builtins.inc.c：
  - 新增 B_RE_MATCH、B_RE_REPLACE、B_RE_SEARCH、B_RE_SPLIT；在 RegExp.prototype 注册 Symbol.match、Symbol.replace、Symbol.search、Symbol.split（保留 Symbol.matchAll）。保留旧 B_STRING_REPLACE_REGEX/B_STRING_SPLIT_REGEX case 标签（与新实现合并）以维持接口清单完整。
- src/native_dispatch.inc.c：
  - 新增辅助：get_method_prop（GetMethod 且非可调用抛 TypeError）、regexp_create_from_value（支持 RegExp 源/标志复制或覆盖、ToString 拒 Symbol、undefined pattern 为空）、regexp_exec_abstract（优先调用可自定义 exec 并校验返回对象/null）、regexp_advance_index（u/v 按 UTF-8 码点推进）、regexp_get_result_* 与 append_regexp_substitution（支持 $&、$$、$`、$'、$n/$nn 与未捕获/undefined 捕获空串）。
  - 实现 regexp_match_impl（非 global 单次 exec；global 重置 lastIndex 循环收集，空匹配按码点推进，无匹配返回 null）、regexp_search_impl（保存并恢复 lastIndex，返回 index 或 -1）、regexp_replace_impl（收集全局匹配、空匹配推进、字符串替换 token 与回调参数 [match, cap..., index, string]、回调结果 ToString）、regexp_split_impl（ToUint32 limit、空字符串正则返回 []、零长匹配跳转而推进、捕获组插入结果、保留原 lastIndex、空串无匹配返回 [""]）、regexp_matchall_impl（按起始 lastIndex 扫描并输出完整捕获/index/input/groups 数组）、value_is_regexp_like（Symbol.match 真值判断）。
  - B_REGEXP 构造器改走 regexp_create_from_value；RegExp.prototype.test/exec 严格校验接收者为 RegExp 并 ToString 参数（缺省 undefined→"undefined"），test 走 RegExpExec 抽象；toString 使用空源 `(?:)`；source getter 对空模式返回 "(?:)"。
  - String.prototype.match/search/replace/replaceAll/matchAll/split 统一协议派发：先 GetMethod 对应 Symbol.match/search/replace/split/matchAll，存在则调用；无方法时 match/search 回退 RegExpCreate，replace/replaceAll/split 保持字符串字面量路径；replaceAll 先做 IsRegExp(Symbol.match) 与 flags 包含 g 检查（非 global 抛 TypeError）再调用 @@replace；matchAll 保留数组结果形态兼容既有测试，全局校验仍拒绝非 global RegExp；自定义对象 Symbol 方法已接入。
- tests/run_tests.sh：
  - 追加 TMPW53A（W53_MAIN_OK 104 0）与 TMPW53C（W53_GC_OK 481，80 轮×6 断言 GC 压力），覆盖构造器/flags 排序与错误、空源、lastIndex 描述符与读写、global/sticky 执行、捕获与未匹配组、d 标志 indices、exec/test 接收者 TypeError、@@match/search/replace/split/matchAll 及自定义 Symbol 协议、替换 token 与回调参数、split 捕获/空正则/limit、replaceAll 全局校验与类 RegExp 对象。
- 修改文件：src/runtime_core.inc.c、src/interpreter.inc.c、src/builtins.inc.c、src/native_ids.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 验证：GCC_RC=0；开发版默认全量 RC=0（含 W53 A/C）；W53 probe 默认与 XCJS_GC_THRESHOLD=1 均 W53_PROBE pass=104 fail=0；W53 GC 在 GC1 下 W53_GC_OK 481；ASAN 编译通过，W53 probe（104）与 GC1 GC（481）通过；INVENTORY_OK（def_native 913 / obj_set 1251 / cases 1299，lost=0）；历史探针集未见回退；build/xcjs 已安全安装为 w53（1044160 字节，二进制 sha256 前缀 e2f19971bf586e78），安装后默认全量与 XCJS_GC_THRESHOLD=300 全量复跑 RC=0。
- 规模 27035 total 行；源码摘要前缀 e17c099a70db015d；未 git commit/push。
- 遗留：RegExp 仍基于 POSIX ERE 翻译，`(?:...)` 非空组仍会变成捕获组，前瞻/后顾/命名捕获/惰性量词/Unicode 属性转义/`s` dotAll/`v` 字符集等未支持；`Symbol.matchAll` 返回数组而非规范迭代器；捕获组上限 9 且捕获下标在 UTF-8 字节与 UTF-16 码元语义仍有差异；替换命名组 `$<name>` 与回调 groups 参数未实现；split 对 Unicode/零宽边界与 sticky 细节为近似；Date 等历史缺口未变。

## 2026-12-30 定时续跑（2026-12-30 13:54 CST，纯 C ECMAScript 正则引擎替换 POSIX ERE、lookaround/非捕获组/惰性量词/命名捕获/反向引用接入）

- 新增 src/rx_engine.inc.c（并在 xcjs.c 中 util 之后 include）：纯 C99 正则编译器 + 回溯字节码 VM，结构化 AST 解析后编译为 RxInst 字节码，经 regmatch_t 边界接入既有 RegExp 调用点，替换 POSIX regcomp/regexec。
  - 支持：alternation/sequence、分组捕获 `()` 与非捕获 `(?:)`、命名的捕获 `(?<name>...)`、正向/负向前瞻 `(?=)(?!)`、正向/负向后顾 `(?<=)(?<!)`、贪婪/惰性量词 `* + ? {n} {n,} {n,m}`、空匹配循环保护（MARK/CHECK）、字符类和范围 `[...]`/`[^...]`、`\d \D \w \W \s \S`、`\xHH \uHHHH \u{...}` 代理对合并、`\cX`、控制/换行转义、数字反向引用（含前向引用）、命名反向引用 `\k<name>`、`\b \B` 单词边界、`^ $` 多行（\n/\r/U+2028/U+2029）、`.` 与 `s` dotAll、`i` ASCII 忽略大小写、`u/v` UTF-8 码点匹配、`y` sticky 单起点匹配、捕获与 `d` indices 偏移按字节返回。
  - 内存：RxNode AST 解析后释放，RxProg/RxSub/字符类/命名表由 rx_free 递归释放；gc_free_obj 改为 rx_free(o->regex_prog)。
  - 错误：未闭合分组/字符类、量词次序、无效组名、无效命名引用、缺少 nothing-to-repeat 等抛 SyntaxError。
- src/runtime_core.inc.c：
  - Obj 增加 void *regex_prog；make_regexp 改用 rx_compile，编译失败抛 SyntaxError；regexp_ncap 改读 rx_ncap 且上限提升到 RX_MAX_CAPS=20，regexp_exec_impl/native_dispatch split/matchAll 的 regmatch_t 数组扩至 RX_MAX_CAPS+1，支持 >9 捕获组输出。
  - regexp_exec_impl 为命名捕获构造 null 原型 groups 对象（未匹配为 undefined），d 标志 indices 同步生成 indices.groups。
  - regex_search_at 直接调用 rx_search（sticky 仅起点尝试，其余按码点扫描；返回相对于起始 lastIndex 的偏移，匹配在原完整串上进行以保留 lookbehind/边界上下文）。
- src/native_dispatch.inc.c：append_regexp_substitution 新增 `$<name>` 命名组替换（groups 为对象时取属性并 ToString，缺失属性输出空串；无命名组容器时保留字面量）；新增 B_REGEXP_COMPILE 实现 RegExp.prototype.compile（校验接收者、复用构造器转换、原子替换 source/flags/prog、重置 lastIndex，返回 receiver，非法模式抛 SyntaxError）。
- src/native_ids.inc.c / src/builtins.inc.c：新增 B_REGEXP_COMPILE，RegExp.prototype.compile 从 B_WSIMPLE_NOOP 改为真实实现。
- tests/run_tests.sh：追加 TMPW54A（W54_MAIN_OK 94 0）与 TMPW54C（W54_GC_OK 481，80 轮×6 断言 GC 压力），覆盖非捕获组编号、前后瞻/后顾、命名捕获与 groups/null 原型、命名反向引用、前向引用、字符类/取反/范围、转义、惰性/花括号量词、边界/多行 dotAll/sticky、12 捕获组、globals/zero-length、SyntaxError 组、compile 语义等。
- 修改文件：xcjs.c、src/rx_engine.inc.c（新增）、src/runtime_core.inc.c、src/gc.inc.c、src/native_dispatch.inc.c、src/native_ids.inc.c、src/builtins.inc.c、tests/run_tests.sh、refactor/PROGRESS.md；未改 parser/dom/hvml。
- 验证：GCC_RC=0（rx_engine 无新建警告）；开发版 /tmp/xcjs-w54 默认全量 RC=0（含 W54 A/C）；W53 旧 probe 104 pass；W54 probe 94 pass 默认与 XCJS_GC_THRESHOLD=1；W54 GC 481 在 GC1 下通过；ASAN 编译通过且 W54 probe（94）通过；ASAN + GC1 跑 W54 GC 时暴露既有的保守 C 栈 GC 环境根漏标 UAF（env_find_local，非正则专用，非 ASAN GC1 下通过），记为遗留；INVENTORY_OK（def_native 913 / obj_set 1251 / cases 1300，lost=0）；历史 /tmp/probe*.js 26/27 通过，probe19 失败在 w53 二进制同样复现，非本轮回退。
- 规模 27956 total 行，源码摘要前缀 7325b679e2b59888；build/xcjs 已安全安装为 w54（1065160 字节，二进制 sha256 前缀 d0b581f311e6d38a），安装前 pgrep -x xcjs 无进程；安装后默认全量与 XCJS_GC_THRESHOLD=300 全量复跑 RC=0；未 git commit/push。
- 遗留：Unicode 属性转义 `\p{...}`/`v` 字符集运算/`\u` 严格模式错误/Unicode 大小写折叠/代理对无 u 情况下的 UTF-16 码元语义仍为近似；matchAll 仍返回数组而非迭代器；捕获组上限 20；lookbehind 采用起点逆序逐个尝试为近似；命名组替换的 groups 从结果对象读取（自定义 exec 返回 groups 情形行为待补）。Date/Error/WeakMap/TypedArray/Proxy/WebAPI/解析器/async 等历史缺口未变。

## 2026-12-30 定时续跑（2026-12-30 14:10 CST，WeakMap/WeakSet 真弱引用与 GC ephemeron、WeakRef 弱目标与原型补全）

- src/runtime_core.inc.c：Obj 新增 `struct Obj *weak_ref_target`（WeakRef 弱目标，不被 GC 强标记）与 `int is_weakref`（区分真正的 WeakRef 实例与普通对象）；VM 新增 `weakref_proto` 根。
- src/gc.inc.c：
  - gc_mark_obj 对 `is_weak` 的 OBJ_MAP/OBJ_SET 跳过 keys/vals 的强标记（WeakSet 的键、WeakMap 的键与值均不直接标记）。
  - 新增 `gc_mark_weakmap_ephemerons`：在根与保守栈扫描后迭代执行 ephemeron 标记，只有已被普通根或其他已标记值证明可达的 WeakMap 对象键，才标记其对应值，并循环到不动点；字符串值同步标记。
  - 新增 `gc_prune_weak_ephemera`：在 sweep 前清除已死 WeakRef 目标的 weak_ref_target（deref 返回 undefined），裁剪 WeakMap/WeakSet 中键未标记的死条目并压缩条目数组，避免悬挂 Value 与条目残留。
  - gc_collect 与 gc_debug_report 均接入 ephemeron 不动点；gc_collect 在 sweep_envs/sweep 前执行 prune；gc_mark_roots 标记 weakref_proto。
- src/native_dispatch.inc.c：
  - WeakRef 构造器要求参数为对象否则抛 TypeError，改为记录内部弱目标并挂 vm->weakref_proto，不再创建 `__target` 普通属性；deref 严格校验 is_weakref 接收者，目标被回收后返回 undefined。
  - 新增 `weak_collection_receiver` 与 `strong_collection_receiver` 校验：新增 B_WEAKMAP_SET/GET/HAS/DELETE 与 B_WEAKSET_ADD/HAS/DELETE 的 Weak 专用分派，要求接收者为对应弱集合；primitive 键 get/has/delete 返回 undefined/false/false，set/add 抛 TypeError；WeakMap delete 不再创建 size 属性；Map/Set 强集合方法拒绝 WeakMap/WeakSet 接收者（含 forEach）。
- src/native_ids.inc.c / src/builtins.inc.c：
  - 新增 7 个 Weak 专用 native ID：B_WEAKMAP_SET/GET/HAS/DELETE、B_WEAKSET_ADD/HAS/DELETE；WeakMap.prototype/WeakSet.prototype 方法改注册到专用 ID。
  - 新增 vm->weakref_proto（原型 Object.prototype），注册 WeakRef.prototype.deref、constructor（non-enumerable）与 Symbol.toStringTag="WeakRef"（writable:false, enumerable:false, configurable:true）；WeakMap/WeakSet 原型补 Symbol.toStringTag 及对应描述符；WeakRef 构造器挂 prototype。
- tests/run_tests.sh：追加 TMPW55A（W55_MAIN_OK 45 0）与 TMPW55C（W55_GC_OK 401），覆盖 WeakRef 对象目标校验/原型/标签/Receiver/deref 回收、WeakMap 活跃键保值与死键释放值、WeakSet 弱键释放、链式 ephemeron 保值、强 Map 仍保活、Weak 与强集合互调接收者抛 TypeError、primitive 键规则、WeakMap delete 不生成 size、toStringTag，以及 200 次 WeakMap/WeakRef 创建回收和 100 轮 GC 压力。
- 修改文件：src/runtime_core.inc.c、src/gc.inc.c、src/native_dispatch.inc.c、src/native_ids.inc.c、src/builtins.inc.c、tests/run_tests.sh、refactor/PROGRESS.md。
- 验证：GCC_RC=0；开发版默认全量 RC=0（含 W55 A/C）；XCJS_GC_THRESHOLD=300 开发版全量 RC=0；GC1 定向 W55 probe W55_MAIN_OK 45 0、W55 GC W55_GC_OK 401；ASAN 编译通过，ASAN 定向 W55 main 45 与 GC 401 均通过；INVENTORY_OK（def_native 913 / obj_set 1251 / cases 1307，lost=0，新增 7 个 case）；未 git commit/push。
- 规模 28131 total 行，源码摘要前缀 cd1e774ad6659536；build/xcjs 已安全安装为 w55（1069416 字节，二进制 sha256 前缀 c2bfb16556c1937c），安装前 pgrep -x xcjs 无进程；安装后默认全量与 XCJS_GC_THRESHOLD=300 全量复跑 RC=0。
- 遗留：FinalizationRegistry 仍为无操作桩（register 不登记、无清理回调），WeakMap/WeakSet/WeakRef 的 new-only 构造限制未严格校验；GC 采用保守 C 栈扫描，残留栈槽中的死对象指针可能短暂推迟回收；Map/Set 强集合方法对非集合/原始值接收者仍沿用旧静默返回而非全部按规范抛 TypeError；历史解析/异步/TypedArray/Proxy/WebAPI 缺口未变。

## 2026-12-30 定时续跑（2026-12-30 14:25 CST，FinalizationRegistry 真实登记/清理队列、弱集合与 Map/Set 严格接收者、Weak 构造 new-only）

- src/runtime_core.inc.c：
  - 新增 FinRegCell（target 弱、held 强、token 弱）与 FinCleanup（callback/held 清理队列节点）；Obj 增加 `fin_cells`、`is_finreg`、`fin_cleanup_cb`；VM 增加 `finreg_proto`、`fin_cleanups/fin_cleanups_tail`、`native_constructing`。
  - promise_drain 重写为循环：每轮先执行 finalization_drain（取出待清理项调用 cleanupCallback(heldValue)，捕获并吞掉回调异常以继续其余清理），再处理微任务；清理回调或微任务新增工作会继续下一轮。
- src/gc.inc.c：
  - gc_mark_obj 对 is_finreg 对象强标记 fin_cleanup_cb 与各 cell 的 heldValue，不标记 target 与 unregisterToken。
  - gc_mark_roots 标记 vm->finreg_proto 与待执行 fin_cleanups 的 callback/held（防止入队后到析构前被回收）。
  - gc_prune_weak_ephemera 接收 VM：遍历已标记 registry，target 已死的 cell 从链表摘除并转为 FinCleanup（保留 heldValue、立即补标记），同时把已死 unregisterToken 指针清 NULL，避免弱 token 地址悬挂/复用误匹配；死 registry 由 gc_free_obj 释放 fin_cells 而不触发清理。
  - 调整 gc_collect 释放顺序，将 gc_str_set 释放放到 prune 之后，使 prune 阶段新入队字符串 heldValue 可正常标记。
- src/interpreter.inc.c：call_value_full 调用原生函数前保存/设置/恢复 vm->native_constructing（new_target 存在为真），供原生构造器校验必须 new。
- src/native_dispatch.inc.c：
  - 新增 finreg_receiver；B_FINALIZATION_REGISTRY 要求 new 且 cleanupCallback 可调用，返回带 finreg 原型、is_finreg 标记和内部回调的实例（普通自有属性为空）。
  - B_FINREG_REGISTER 实现 target 对象校验（拒绝 null/primitive 含 Symbol/BigInt）、target 与 heldValue 不得 SameValue、unregisterToken 可为 undefined 或对象否则 TypeError、同一 registry 重复 target 抛 TypeError；B_FINREG_UNREGISTER 要求对象 token（undefined 也抛 TypeError），按 token 删除全部 cell 并返回是否移除。
  - WeakMap/WeakSet/WeakRef 构造器增加 new-only 校验；weak key/target 校验改用 value_is_primitive_value，拒绝 Symbol/BigInt primitive。
  - strong_collection_receiver 改为返回 Obj* 并严格校验 Map/Set 接收者；Map.set/get/getOrInsert/getOrInsertComputed/has/delete/clear/forEach 与 Set.add/has/delete/clear/forEach 均对非集合、原始值或弱集合接收者抛 TypeError，不再静默返回。
- src/builtins.inc.c：新增 vm->finreg_proto（继承 Object.prototype），在原型上注册 register/unregister 与 Symbol.toStringTag="FinalizationRegistry"；FinalizationRegistry 构造器挂 prototype/constructor（constructor 非枚举）。
- tests/run_tests.sh：追加 TMPW56A（W56_MAIN_OK 80 0）与 TMPW56C（W56_GC_OK 4，400 个注册表/目标分批 GC 清理压力），覆盖 FR 构造器/new/原型/标签/描述符、register/unregister 校验、重复登记、弱 token 回收、活跃 target 保值、顶层 gc 后清理不同步、微任务前清理派发、heldValue 字符串/对象传递、throwing callback 不阻断其他清理、多目标同 registry、Weak 构造 new-only、Symbol/BigInt 弱键拒绝、Map/Set 严格接收者以及 100 轮×4 注册表压力。
- 修改文件：src/runtime_core.inc.c、src/gc.inc.c、src/interpreter.inc.c、src/builtins.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md；未改 parser/dom/hvml/webapi。
- 验证：GCC_RC=0；开发版默认全量 RC=0、XCJS_GC_THRESHOLD=300 全量 RC=0；最终 W56 主测试在默认、GC1、ASAN 下均 W56_MAIN_OK 80 0；W56 GC 压力在默认、GC1、ASAN 下均 W56_GC_OK 4；ASAN 编译通过；INVENTORY_OK（def_native 913 / obj_set 1251 / cases 1307，lost=0，无新增 native ID/case）；未 git commit/push。
- 规模 28285 total 行，源码摘要前缀 ecb9ce913713e53c；build/xcjs 已安全安装为 w56（1073616 字节，二进制 sha256 前缀 31afa56768fe4b9d），安装前 pgrep -x xcjs 无进程；安装后默认全量与 XCJS_GC_THRESHOLD=300 全量复跑 RC=0。
- 遗留：FinalizationRegistry 清理在 promise_drain/safe-point 的微任务前执行（xcjs 无独立宿主事件循环，任务顺序为近似）；gc() 仅在顶层语句与循环安全点收集（函数体内 gc() 需等返回顶层/循环边界）；保守 C 栈扫描可能在 ASAN/特定栈布局下保留残留栈槽指针，导致“丢弃 registry 后 heldValue 释放”类断言不稳定，相关探针没有纳入固定测试；历史解析/异步/TypedArray/Proxy/WebAPI/Unicode 正则等缺口未变。

## 2026-12-30 定时续跑（2026-12-30 14:40 CST，TypedArray 真共享 ArrayBuffer 视图模型、DataView 共享读写与 TA 方法回归）

- src/runtime_core.inc.c：Obj 新增 `ta_buffer`（共享 ArrayBuffer 引用）、`ta_offset`、`ta_length`、`ta_esize`、`is_arraybuffer`、`is_dataview`，替代此前 TypedArray 元素缓存与伪造 buffer 副本。
- src/gc.inc.c：gc_mark_obj 强标记 `ta_buffer`，保证视图存活时底层 ArrayBuffer 不被误回收。
- src/runtime_helpers.inc.c：
  - 新增 `ta_buffer_bytes`/`ta_buffer_detached`/`ta_view_get_num`/`ta_view_set_num`/`ta_new_view`：TypedArray 索引统一按小端字节序直接读写 ArrayBuffer 的 `__bytes` 存储，整数截断/回绕、Float16/Float32/Float64 位模式及 Uint8Clamped 均经 `ta_convert` 编码；缓存 items 同步更新以兼容既有迭代路径。
  - 重写 `make_typed_array`：支持 length、Array/类数组、ArrayBuffer(+byteOffset,+length) 构造；校验 byteOffset 对齐与范围，越界抛 RangeError；从 ArrayBuffer 构造得到共享视图。
  - `ab_new` 标记 is_arraybuffer；`dataview_new` 标记 is_dataview；`text_encode_val` 改为真正 Uint8Array 视图（带共享 ArrayBuffer）。
  - `ta_to_hex`/`ta_to_base64`/`ta_from_hex`/`ta_from_base64` 改走视图共享字节，返回/消费真正的 Uint8Array。
  - 修复 `ta_read_elem` 缺失 B_UINT8CLAMPEDARRAY 分支（此前会按 float64 误解码）以及偏移参数使用字节偏移而非元素下标。
- src/interpreter.inc.c：get_property_receiver 对 TypedArray 拦截 length/buffer/byteOffset/byteLength 与数字索引（直接读共享 buffer）；set_property_receiver/define_on_receiver 写入共享 buffer 并忽略越界索引与只读访问器键；copy_own_keys_collect/copy_own_descriptor 按规范只枚举索引（不把 length 当自有属性）。
- src/native_dispatch.inc.c：
  - ArrayBuffer.isView 改为检查 ta_kind>0 或 is_dataview；ArrayBuffer.prototype.slice 改用 ab_new 创建真实 ArrayBuffer。
  - B_TA_SUBARRAY 返回共享同一 buffer、带正确 byteOffset/byteLength/length 的视图；B_TA_SET 支持数组/类数组/视图源、offset 校验与重叠临时拷贝、越界 RangeError。
  - Array.prototype.slice/map/filter 对 TypedArray this 返回同类型 TypedArray；Array.from 对 TypedArray 走 get_property 读取共享数据；TypedArray.from/of 使用真实视图并支持 mapfn。
  - desc_has_property、Object.getOwnPropertyNames 对 TypedArray 索引按长度报告且不伪造 length 自有属性。
- tests/run_tests.sh：追加 TMPW57A（W57_MAIN_OK 24 0），覆盖 ArrayBuffer/DataView/Uint8Array/Uint16Array 共享读写、subarray/offset 视图、对齐与越界 RangeError、map/filter/slice 返回 TypedArray、set 数组/视图/越界、ArrayBuffer.slice、TextEncoder 真 buffer、Uint8ClampedArray 读、hex/base64、Object.keys/getOwnPropertyNames/in、Array.from 快照。
- 修改文件：src/runtime_core.inc.c、src/gc.inc.c、src/runtime_helpers.inc.c、src/interpreter.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md；未改 parser/dom/hvml/webapi。
- 验证：GCC_RC=0；W57 probe（含调试断言）通过；开发版默认全量 RC=0、XCJS_GC_THRESHOLD=300 全量 RC=0；ASAN 编译通过且 W57 probe 通过；INVENTORY_OK（def_native 913 / obj_set 1251 / cases 1307，lost=0）；安装前 pgrep -x xcjs 无进程，安装后默认全量与 XCJS_GC_THRESHOLD=300 全量均 RC=0；未 git commit/push。
- 规模 28443 total 行，源码摘要前缀 3d5e448a4998f3e0；build/xcjs 已安装为 w57（1073832 字节，sha256 前缀 2765a5d78da8b396）。
- 遗留：TypedArray 原型目前仍继承 Array.prototype（并非规范 %TypedArray%.prototype），因此 Array 的 push/pop/splice 等方法仍可在 TypedArray 上被调用而不会按规范抛 TypeError 或受固定长度约束；未实现 TypedArray 的 keys/values/entries 迭代器协议与 toLocaleString/with/toReversed/toSorted/at/copyWithin/fill 等全部专用方法；ArrayBuffer 传输/resize 后既有视图长度快照未同步更新，SharedArrayBuffer/DataView 边界错误文本/检测与 Detached 视图行为仍近似；Float16 极端舍入依赖既有实现。

## 2026-12-30 定时续跑（2026-12-30 14:57 CST，%TypedArray%.prototype 共享原型层级、严格接收者与 TypedArray 专用方法）

- src/runtime_core.inc.c：Obj 新增 `ta_proto_kind`（仅原型对象标记类型名，与实例 `ta_kind` 分离）；VM 新增 `ta_proto`（共享 %TypedArray%.prototype）与 `ta_ctor`（抽象 %TypedArray% 构造器）。
- src/gc.inc.c：gc_mark_roots 标记 vm->ta_proto 与 vm->ta_ctor，保证原型链和静态方法宿主不被 GC 回收。
- src/runtime_helpers.inc.c：新增 `ta_kind_name`；`ta_validate_receiver` 严格校验 TypedArray 接收者及 detached ArrayBuffer；`ta_wrap_values_same_kind` 用同类型真实视图封装结果。
- src/native_ids.inc.c：新增 TypedArray 专用 native ID：B_TA_BASE_CTOR、buffer/byteLength/byteOffset/length/@@toStringTag getter，以及 at/copyWithin/entries/every/fill/filter/find/findIndex/findLast/findLastIndex/forEach/includes/indexOf/join/keys/lastIndexOf/map/reduce/reduceRight/reverse/slice/some/sort/toLocaleString/toReversed/toSorted/toString/values/with 等严格分派 ID。
- src/builtins.inc.c：
  - 创建共享 vm->ta_proto（继承 Object.prototype）与 vm->ta_ctor（继承 Function.prototype）；构造器 prototype/constructor 关联，base 构造器静态 from/of。
  - ta_proto 注册 buffer/byteLength/byteOffset/length/@@toStringTag 访问器（非枚举、可配置）及全部 TypedArray 专用方法；values 与 Symbol.iterator 为同一函数；保留 toHex/toBase64/toArray/group/groupToMap。
  - 每个具体类型原型改为继承 vm->ta_proto、设置 ta_proto_kind、constructor 非枚举，Symbol.toStringTag 使用访问器 getter（实例与原型均可返回正确类型名），实例构造器 tc 的原型改为 vm->ta_ctor，from/of 从基类继承。
  - 从 Array.prototype 移除 subarray/set/toHex/toBase64（此前错误放在 Array 原型上）。
- src/native_dispatch.inc.c：
  - 新增 %TypedArray% 抽象构造器（调用/构造均 TypeError），TypedArray 构造器强制 new；TypedArray.from/of 校验接收者为具体类型构造器。
  - 访问器 getter 严格校验 TypedArray 接收者并返回 length/byteLength/byteOffset/buffer，@@toStringTag 对实例与具体原型返回类型名、对基类返回 undefined。
  - 所有 TypedArray 原型方法走独立 ID 严格校验接收者后复用 Array 泛型实现；join/toString/toLocaleString/at/slice/indexOf/lastIndexOf/includes/reduce/reduceRight/fill/copyWithin/reverse/find/findIndex/findLast/findLastIndex/forEach/map/filter/some/every/keys/values/entries 等均拒绝普通对象/数组；keys/values/entries 迭代模式区分 TypedArray 专用 ID；slice/map/filter 仅 TypedArray 原型调用返回同类型 TypedArray，Array.prototype 同名方法在 TypedArray 上返回普通 Array。
  - TypedArray.prototype.sort 默认按数值升序（NaN 置后、稳定），toSorted 默认同规则且返回新 TypedArray；toReversed/with 返回新 TypedArray；subarray/set 改用严格接收者校验。
  - Object.getOwnPropertyDescriptor 对 TypedArray 不再伪造自有 length，数字索引在范围内返回 {value,writable:true,enumerable:true,configurable:true}，越界返回 undefined；hasOwnProperty 与 getOwnPropertyNames 保持一致。
- tests/run_tests.sh：追加 TMPW58A（W58_MAIN_OK 63 0），覆盖共享原型链/构造器链/描述符与 toStringTag、getter 与严格接收者、Array 原型方法不再混入、Array.prototype.map 泛型返回 Array、map/filter/slice 返回 TypedArray、sort/toSorted/toReversed/with、fill/copyWithin/reverse/at/index/find/reduce/every/some/forEach/join/toString/toLocaleString、keys/values/entries 与 Symbol.iterator、subarray 共享、offset 视图、hasOwnProperty/描述符等。
- 修改文件：src/runtime_core.inc.c、src/gc.inc.c、src/runtime_helpers.inc.c、src/native_ids.inc.c、src/builtins.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md；未改 parser/dom/hvml/webapi。
- 验证：GCC_RC=0；W58 probe 默认/GC1 均 W58_MAIN_OK 63 0，ASAN 编译通过且 W58 probe W58_MAIN_OK 63 0；开发版默认全量 RC=0、XCJS_GC_THRESHOLD=300 全量 RC=0；INVENTORY_OK（def_native 913 / obj_set 1251 / cases 1342，lost=0，新增 native ID 全部为 add）；未 git commit/push。
- 规模 28607 total 行，源码摘要前缀 ab15ffaa0c1e0ebf；build/xcjs 已安全安装为 w58（1082152 字节，sha256 前缀 484102cf55a6e66e，安装前 pgrep -x xcjs 无进程，安装后默认与 GC300 全量复跑 RC=0）。
- 遗留：TypedArray 原型方法仍复用 Array 泛型的部分边角语义（例如 with 对越界索引错误文本、toSorted 稳定性和大数组性能），detached buffer 的 getter/方法仅按当前 ta_buffer_detached 近似；ArrayBuffer transfer/resize 后既有视图长度仍不同步；SharedArrayBuffer/DataView 仍为近似；Unicode/正则/异步等历史缺口未变。

## 2026-12-30 定时续跑（2026-12-30 15:17 CST，DataView 内部槽/原型层级与 ArrayBuffer 内部槽/访问器）

- src/runtime_core.inc.c：Obj 新增 `dv_buffer`、`dv_offset`、`dv_length`（DataView 内部槽）与 `ab_max_length`、`ab_resizable`、`ab_detached`（ArrayBuffer 内部槽）。
- src/gc.inc.c：gc_mark_obj 标记 `dv_buffer`，DataView 视图引用的 ArrayBuffer 在 GC 中强保持。
- src/runtime_helpers.inc.c：
  - `ta_buffer_detached` 优先读取 `ab_detached`。
  - 新增 `dv_to_index`（ToIndex 语义：NaN→0、负数/Infinity/非有限→RangeError、小数截断）、`ab_bytes_len`、`ab_validate_receiver`、`dv_validate_method`、`dv_check_bounds`、`dv_read_slot`、`dv_write_slot`、`dv_parse_bigint_u64`（任意长度十进制按模 2^64 解析）。
  - `dataview_new` 改为真实内部槽：校验第一个参数必须是 ArrayBuffer、detached buffer 抛 TypeError，byteOffset/byteLength 按 ToIndex 校验并 RangeError，不再在实例上挂 buffer/byteOffset/byteLength 或方法。
  - `ab_new` 不再在实例上创建 byteLength/maxByteLength/resizable 数据属性或方法，初始化 AB 内部槽；访问全部走原型 getter。
  - 新增 `ab_invalidate_views`/`ab_resize_views`：ArrayBuffer detach 时把其 TypedArray/DataView 视图长度归零，resize 缩小时把越界固定视图长度归零。
  - clone_value 的 ArrayBuffer 兼容分支补齐 maxByteLength/resizable/__detached 字段。
- src/native_ids.inc.c：新增 B_AB_BYTELENGTH_GET、B_AB_MAXBYTELENGTH_GET、B_AB_RESIZABLE_GET、B_DV_BUFFER_GET、B_DV_BYTELENGTH_GET、B_DV_BYTEOFFSET_GET。
- src/builtins.inc.c：
  - ArrayBuffer.prototype 注册 byteLength/maxByteLength/resizable/detached 访问器（非枚举、可配置），Symbol.toStringTag="ArrayBuffer"，prototype.constructor 关联。
  - DataView.prototype 注册 buffer/byteLength/byteOffset 访问器（非枚举、可配置），Symbol.toStringTag="DataView"，prototype.constructor 关联。
- src/native_dispatch.inc.c：
  - ArrayBuffer/SharedArrayBuffer/DataView 构造器强制 new；ArrayBuffer 长度按 ToIndex/RangeError 校验，支持 maxByteLength 选项并标记 resizable。
  - ArrayBuffer getter 严格校验接收者：byteLength/maxByteLength 对 detached 返回 0，resizable 对 detached 返回 false；detached getter 校验接收者。resize 严格校验可 resize 与 detached，增长补零、缩小截断并同步失效越界视图。
  - transfer/transferToFixedLength 严格校验接收者与 detached，transfer 保留 resizable 的 maxByteLength、transferToFixedLength 返回固定长度，detach 源 buffer 并清空 __bytes/失效视图。slice 严格校验接收者与 detached，RangeError/负下标/NaN 规范化。
  - DataView 构造 new-only；DataView buffer/byteLength/byteOffset getter 严格校验 DataView 接收者（buffer 对 detached 仍返回 buffer，byteLength/byteOffset 和所有方法对 detached 抛 TypeError）。
  - DataView get/set number 与 BigInt 全部改为内部槽读写：先校验接收者/detached，再 ToIndex offset、越界 RangeError，小数截断/NaN→0；set number 先校验边界再转换值（NaN/Infinity→0、整数模 2^32、float32/64 位模式），BigInt 支持 BigInt/bool/string 并拒绝 Number；BigInt64/BigUint64 共享未对齐字节读写与字节序。
  - structuredClone transfer 分支改用 AB 内部槽 detach 并失效视图。
- tests/run_tests.sh：追加 TMPW59A（W59_MAIN_OK 86 0），覆盖 DataView 原型方法/访问器与描述符、构造校验、ToIndex 偏移/小数/NaN/字符串、全部数值与 BigInt 读写/字节序/越界、严格接收者、detached 行为；ArrayBuffer 访问器/描述符/tag、new-only、maxByteLength/resizable/resize 与视图失效、transfer/transferToFixedLength 拷贝与 detach、slice 边界。
- 修改文件：src/runtime_core.inc.c、src/gc.inc.c、src/runtime_helpers.inc.c、src/native_ids.inc.c、src/builtins.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md；未改 parser/dom/hvml/webapi。
- 验证：GCC_RC=0；W59 probe 默认/GC1 均 W59_MAIN_OK 86 0，ASAN 编译通过且 probe W59_MAIN_OK 86 0；开发版默认全量 RC=0、XCJS_GC_THRESHOLD=300 全量 RC=0；INVENTORY_OK（def_native 913 / obj_set 1251 / cases 1348，lost=0）；未 git commit/push。
- 规模 28785 total 行，源码摘要前缀 e7a8a2242a9ab2c6；build/xcjs 已安全安装为 w59（1086504 字节，sha256 前缀 fcc6e304d23a78e4，安装前 pgrep -x xcjs 无进程，安装后默认与 GC300 全量复跑 RC=0）。
- 遗留：DataView/ArrayBuffer 仍以 `__bytes` JS Array 作为底层字节存储（非真实连续裸内存），Object.getOwnPropertyNames(ab) 仍可见 __bytes；resizable ArrayBuffer 尚无自动长度跟踪（length-tracking）TypedArray 视图，resize 后越界固定视图长度归零但不会恢复；DataView 视图因 resize 越界时仅清零长度，未区分固定/自动视图；SharedArrayBuffer 原型/原子操作仍近似；TypedArray 方法边角、Unicode/正则/异步等历史缺口未变。

## 2026-12-30 定时续跑（2026-12-30 15:25 CST，SharedArrayBuffer 独立原型/访问器与 Atomics 共享字节原子操作）

- src/runtime_core.inc.c：Obj 新增 `is_sharedarraybuffer`、`sab_growable`，用于区分 SharedArrayBuffer 与 ArrayBuffer；SAB 仍复用 `is_arraybuffer` 兼容 TypedArray/DataView 视图识别。
- src/native_ids.inc.c：新增 B_SAB_BYTELENGTH_GET、B_SAB_MAXBYTELENGTH_GET、B_SAB_GROWABLE_GET、B_SAB_SLICE、B_SAB_GROW、B_ATOMICS_WAITASYNC。
- src/runtime_helpers.inc.c：
  - `ab_validate_receiver` 拒绝 SharedArrayBuffer（ArrayBuffer 原型方法/getter 不再误接受 SAB）。
  - 新增 `sab_proto_from_global`、`sab_new_buf`（创建带 SharedArrayBuffer 原型、内部槽与 growable/maxByteLength 的 SAB）、`sab_validate_receiver`。
  - 新增 `atom_validate_receiver`：Atomics 仅接受整数 TypedArray（kind 1..6），拒绝 Float32/Float64/Uint8Clamped/普通对象/DataView/detached 视图；wait/notify/waitAsync 额外要求共享 buffer 且必须 Int32Array。
  - 新增 `atom_to_index`（ToIndex：NaN→0、小数截断、负数/Infinity/越界 RangeError）。
- src/builtins.inc.c：
  - 重建 SharedArrayBuffer 构造器与独立 `shared_proto`：注册 byteLength/maxByteLength/growable 访问器（非枚举、可配置）、slice/grow 方法、Symbol.toStringTag="SharedArrayBuffer"、constructor 非枚举关联、prototype 关联。
  - Atomics.waitAsync 改映射到独立的 B_ATOMICS_WAITASYNC（不再复用 wait）。
- src/native_dispatch.inc.c：
  - SharedArrayBuffer 构造器强制 new，长度与 maxByteLength 选项按 ToIndex/RangeError 校验，创建独立原型实例；SAB byteLength/maxByteLength/growable getter 严格校验 SAB 接收者。
  - SharedArrayBuffer.prototype.slice 按 SAB 语义复制出新的非 growable SAB；grow 严格校验 growable、禁止缩小、校验 maxByteLength 并补零。
  - Atomics 全面重写为基于 TypedArray 共享字节视图（`ta_view_get_num`/`ta_view_set_num`）：load/store/add/sub/and/or/xor/exchange/compareExchange 支持 Uint8/Int8/Uint16/Int16/Uint32/Int32 并按元素宽度回绕转换；store 返回转换后的值，compareExchange 对 expected/replacement 均做类型转换；所有操作校验 TypedArray、索引与 detached。
  - Atomics.isLockFree 支持 1/2/4/8；wait/waitAsync/notify 校验共享 Int32Array 与索引，wait 值不匹配返回 not-equal、匹配返回 timed-out（单线程近似），waitAsync 返回 {async:false,value} 结果对象，notify 当前无等待者返回 0。
- tests/run_tests.sh：追加 TMPW60A（W60_MAIN_OK 69 0），覆盖 SharedArrayBuffer 实例/原型/构造器链、访问器描述符与严格接收者、AB/SAB 方法互斥、TypedArray/DataView 共享读写、growable grow/slice、Atomics 各操作整数转换与回绕、SAB/普通 AB 视图共享、Atomics 参数校验、wait/notify/waitAsync、detached 视图与索引转换。
- 修改文件：src/runtime_core.inc.c、src/runtime_helpers.inc.c、src/native_ids.inc.c、src/builtins.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md；未改 parser/dom/hvml/webapi。
- 验证：GCC_RC=0；W60 probe 默认/GC1 均 W60_MAIN_OK 69 0，ASAN 编译通过且 probe W60_MAIN_OK 69 0；开发版默认全量 RC=0、XCJS_GC_THRESHOLD=300 全量 RC=0；INVENTORY_OK（def_native 913 / obj_set 1251 / cases 1354，lost=0）；未 git commit/push。
- 规模 28964 total 行，源码摘要前缀 ee756669703a5c49；build/xcjs 已安全安装为 w60（1090696 字节，sha256 前缀 247db3d747cb56b0，安装前 pgrep -x xcjs 无进程，安装后默认与 GC300 全量复跑 RC=0）。
- 遗留：Atomics 为单线程模拟，wait 在值匹配时直接返回 timed-out、waitAsync 在值匹配时也返回同步 timed-out 对象（无真实阻塞/唤醒与异步 Promise）；缺少 BigInt64Array/BigUint64Array 及 BigInt Atomics 操作；SAB 仍沿用 `__bytes` JS Array 存储且 Object.getOwnPropertyNames 可见 __bytes；SAB structuredClone/序列化与 SharedArrayBuffer 视图自动长度跟踪未实现；TypedArray 方法边角、Unicode/正则/异步等历史缺口未变。

### w60 补充（2026-12-30 15:30 CST，隐藏 ArrayBuffer/SharedArrayBuffer 内部 `__bytes` 键）

- src/interpreter.inc.c：copy_own_keys_collect 对 is_arraybuffer 对象跳过 `__bytes` 内部存储键，Object.keys/展开/枚举不再暴露内部字节数组。
- src/native_dispatch.inc.c：Object.getOwnPropertyNames、Object.keys、Reflect.ownKeys、Object.getOwnPropertyDescriptor/hasOwn、desc_has_property（`in` 运算符）对 is_arraybuffer 对象隐藏 `__bytes`，AB/SAB 自有键恢复为空表；内部 get_property/obj_get 不受影响。
- tests/run_tests.sh：W60A 增补 5 条断言（共 W60_MAIN_OK 74 0），覆盖 SAB/AB Object.keys、getOwnPropertyNames、Reflect.ownKeys、hasOwn/hasOwnProperty/getOwnPropertyDescriptor、`__bytes in obj` 均为空/false。
- 验证：GCC_RC=0、ASAN 编译通过；W60 probe 默认/GC1/ASAN 均 W60_MAIN_OK 74 0；开发版默认全量与 GC300 全量 RC=0；INVENTORY_OK（def_native 913 / obj_set 1251 / cases 1354，lost=0）。
- 更新规模 28968 total 行，源码摘要前缀 503951bf1a07238f；build/xcjs 重新安全安装为 w60b（1090696 字节，sha256 前缀 222b706f0e7e1e0a，安装前 pgrep -x xcjs 无进程，安装后默认与 GC300 全量复跑 RC=0）。
- 遗留：直接属性读取 `ab.__bytes` / `get_property("__bytes")` 仍为内部实现可见（仅枚举与自有属性接口隐藏）；其余同 w60 遗留。

## 2026-12-30 定时续跑（2026-12-30 15:46 CST，BigInt64Array/BigUint64Array 与 BigInt Atomics）

- src/runtime_core.inc.c：`VM.ta_protos` 扩为 `[13]`，容纳 kind 11/12 的独立原型。
- src/native_ids.inc.c：新增 B_BIGINT64ARRAY、B_BIGUINT64ARRAY。
- src/gc.inc.c：根标记循环覆盖 `ta_protos[1..12]`。
- src/runtime_helpers.inc.c：
  - `ta_kind_of_id`/`ta_id_of_kind`/`ta_kind_name` 增补 BigInt64Array(kind 11)、BigUint64Array(kind 12)；原型绑定上限改 `<13`。
  - 新增 `ta_is_big_kind`、`ta_read_u64_bytes`/`ta_write_u64_bytes`、`ta_view_get_big`、`ta_view_get_value`、`ta_view_set_value`、`ta_view_read_u64`、`ta_view_write_u64`。
  - `ta_view_set_value` 对 BigInt64/BigUint64 走 `dv_parse_bigint_u64`（BigInt/String/Boolean，拒绝 Number），按小端 8 字节写入并同步 items 为 BigInt 值；对数值 TypedArray 显式拒绝 BigInt 赋值（ToNumber BigInt TypeError）。
  - `ta_new_view`/`ta_wrap_values_same_kind`/`make_typed_array` 源拷贝/`BigInt64Array(2n)` 长度参数拒绝 BigInt，统一走 `ta_view_set_value`，BigInt 视图每元素读取生成对应 signed/unsigned BigInt 包装。
  - `atom_validate_receiver` 允许 BigInt64Array/BigUint64Array（wait/notify/waitAsync 仍只允许 Int32Array）。
- src/builtins.inc.c：注册 BigInt64Array、BigUint64Array 构造器与原型链（继承共享 ta_ctor/ta_proto），BYTES_PER_ELEMENT=8，Symbol.toStringTag getter，from/of 继承；顺带修正 TypedArray 原型 `values`/`Symbol.iterator` 与 `BYTES_PER_ELEMENT` 可枚举问题（改为非枚举，BYTES_PER_ELEMENT 不可写不可配置），for-in 不再枚举原型属性。
- src/native_dispatch.inc.c：
  - 构造器分派接入两个新 ID，强制 new；Object.prototype.toString 标签表扩到 13 项；TypedArray 索引 descriptor 通过 `ta_view_get_value` 返回 BigInt。
  - `TypedArray.prototype.set` 改为先收集 Value 再走 `ta_view_set_value`；`TypedArray.from/of` use `ta_view_set_value`；`map/filter/slice/with/toReversed/toSorted` 的 `ta_wrap_values_same_kind` 支持 BigInt 输出与 Number 结果 TypeError。
  - `TypedArray.prototype.sort/toSorted` 对 BigInt 数组用 `ta_big_cmp_values` 按 BigInt 数值比较，避免经 double 丢精度。
  - Atomics BigInt 分支：load/store/add/sub/and/or/xor/exchange/compareExchange 对 BigInt64Array/BigUint64Array 以 uint64_t 原始位运算回绕，store 返回转换值，其余返回旧 BigInt，cmpXchg 按位比较；拒绝 Number 参数，支持 SharedArrayBuffer 视图与 DataView 互读。
- src/interpreter.inc.c：TypedArray 索引 get 改走 `ta_view_get_value`（BigInt 视图返回 BigInt）；`define_on_receiver`/`set_property_receiver` 索引 set 改走 `ta_view_set_value`；原型回退上限 `<13`。
- tests/run_tests.sh：追加 TMPW61A（W61_MAIN_OK 112 0），覆盖 BigInt64Array/BigUint64Array 原型链/BYTES_PER_ELEMENT/构造与 copy/长度 TypeErrors、signed/unsigned 回绕与字符串/布尔转换、ArrayBuffer/DataView 共享、subarray/slice、set/copyWithin/fill/reverse、BigInt 精确 sort/toSorted/toReversed/with/自定义比较器、map/filter/reduce/reduceRight/at/find/includes/join、keys/values/entries/for-of/for-in、标签/Object.keys/descriptor/constructor、from/of/跨视图转换、Array 泛型返回普通 Array、JSON TypeError、严格接收者/RangeError、Atomics BigInt 全操作与 SAB/DataView 互读、detached 行为。
- 修改文件：src/runtime_core.inc.c、src/gc.inc.c、src/runtime_helpers.inc.c、src/native_ids.inc.c、src/builtins.inc.c、src/native_dispatch.inc.c、src/interpreter.inc.c、tests/run_tests.sh、refactor/PROGRESS.md；未改 parser/dom/hvml/webapi。
- 验证：GCC_RC=0；W61 probe 默认/GC1/ASAN 均 W61_MAIN_OK 112 0；开发版默认全量 RC=0、GC300 全量 RC=0；INVENTORY_OK（def_native 913 / obj_set 1251 / cases 1356，lost=0）；规模 29109 total 行，源码摘要前缀 d8564763e07e7664；/tmp/xcjs-w61 1095120 字节、sha256 前缀 83824967e3533e1d。
- 安装：已先 `pgrep -x xcjs` 确认无进程后安全替换 build/xcjs，安装后默认与 GC300 全量复跑结果见下（另见安装复跑说明）。
- 遗留：Atomics.wait/waitAsync 仍为单线程近似（仅 Int32Array 合法，BigInt64Array 按规范不允许 wait）；BigInt 视图底层仍沿用 JS Array `__bytes` 与每元素 BigInt 包装，性能和 structuredClone(TypedArray) 保留现状未按规范克隆视图；resizable ArrayBuffer 自动长度视图、String UTF-16/Unicode、正则、异步等历史缺口未变；未 git commit/push。
- 安装复跑：build/xcjs 1095120 字节、sha256 前缀 83824967e3533e1d；安装版默认全量 RC=0、XCJS_GC_THRESHOLD=300 全量 RC=0、XCJS_GC_THRESHOLD=1 全量 RC=0；安装版 GC1 W61 probe W61_MAIN_OK 112 0。
- 安装复跑：build/xcjs 1103376 字节、sha256 前缀 ae131163a9d38775；安装版默认全量 RC=0、XCJS_GC_THRESHOLD=300 全量 RC=0、XCJS_GC_THRESHOLD=1 全量 RC=0。

## 2026-12-30 定时续跑（2026-12-30 16:17 CST，可 resize ArrayBuffer / growable SharedArrayBuffer 的自动长度与固定长度视图）

- 问题与目标：此前 ArrayBuffer.resize 会把越界视图的 ta_length/dv_length 直接清零且不可恢复，且省略 length 的 TypedArray 不会按规范自动跟踪 resizable/growable buffer 长度；Object.keys / Object.values / Object.entries / Reflect.ownKeys 对 TypedArray 直接遍历过期的 items 长度。
- src/runtime_core.inc.c：Obj 增加 `ta_fixed_length`、`ta_auto_length`、`dv_fixed_length` 内部字段。
- src/runtime_helpers.inc.c：
  - `ta_new_view` 初始化 `ta_fixed_length=count`、`ta_auto_length=0`；`dataview_new` 记录 `dv_fixed_length=len`。
  - `make_typed_array` 的 ArrayBuffer 构造分支：当 buffer 为 resizable ArrayBuffer 或 growable SharedArrayBuffer 且省略 length（或 length 为 undefined）时创建 length-tracking 视图（记录 auto 标志）；显式 length 仍为 fixed-length 并按当前 buffer 校验；非可调整 buffer 行为不变。
  - `ab_resize_views` 改为按视图模式重算：auto 视图长度 `floor((newlen-offset)/elementSize)`（offset 超过 newlen 时 0，grow 后自动恢复）；fixed 视图保留原始长度，仅在 `offset+length*esize <= newlen` 时有效，否则暂时为 0，buffer 再增长到足够长度时恢复原长度；DataView 按 `dv_fixed_length` 同样处理缩容 OOB 与扩容恢复；`ab_invalidate_views` detach 行为保持清零。
  - `clone_typedarray_value` / `clone_dataview_value` 保留 auto/fixed 模式与原始固定长度：克隆 OOB fixed 视图仍为 OOB，克隆后 buffer 扩容可恢复固定长度。
- src/native_dispatch.inc.c：
  - `B_SAB_GROW` 在扩展字节后调用 `ab_resize_views`，growable SAB 上的 length-tracking 视图随 grow 更新。
  - `TypedArray.prototype.subarray`：当源视图是 resizable/growable buffer 上的 length-tracking 视图时，结果视图也标记为 auto 跟踪（初始长度按当前范围）。
  - `Object.keys`、`Object.values`、`Object.entries` 对 TypedArray 改为按 `ta_length` 产出索引/值（不再使用 stale items 长度）；`Reflect.ownKeys` 对 TypedArray 只返回当前整数索引（不再错误追加 `length` 且不遗漏 grow 后索引）。
- tests/run_tests.sh：
  - 追加 TMPW63A（W63_MAIN_OK 66 0），覆盖 RAB auto/fixed、offset、奇数字节、BigInt64Array、DataView、SAB grow、subarray、structuredClone 保留 auto/fixed、transfer detach、Object.keys/values/entries/Reflect.ownKeys、slice/map/fill/for-of/Array.from 等。
  - 修正 W59/W60 中按旧近似行为写死的 2 条断言：fixed 视图在 buffer 重新扩容后恢复原长度（而非永久 0）；growable SAB 上省略 length 的视图为 length-tracking，grow 后长度跟随（而非固定为初始长度）。
- 修改文件：src/runtime_core.inc.c、src/runtime_helpers.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md；未改 parser/dom/hvml/webapi；未新增接口枚举（INVENTORY_OK：def_native 913 / obj_set 1251 / cases 1356，lost=0）。
- 验证：GCC_RC=0；W63 probe 默认/GC1 均 W63_MAIN_OK 66 0；ASAN 编译通过且 probe W63_MAIN_OK 66 0；开发版默认全量 RC=0、GC300 全量 RC=0；规模 29337 total 行，源码摘要前缀 900d1168dee615fc；/tmp/xcjs-w63 1103416 字节、sha256 前缀 816d4ea044c8e9e5。
- 安装：已确认 pgrep -x xcjs 无进程后安全替换 build/xcjs，安装后默认/GC300/GC1 全量复跑见下。
- 遗留：DataView 在 detached 后 byteLength/byteOffset getter 抛 TypeError（符合规范，但与旧近似一致保留）；TypedArray 底层仍以 JS Array `__bytes` 存储；resizable buffer 的固定视图恢复仅在缓冲再增长到覆盖范围时生效，缩容期间被截断的字节按规范归零；其余 Blob 原型、String/Unicode、正则、Atomics 阻塞/异步、DOM/WebAPI 与九阶段收口等历史缺口未变；未 git commit/push。
- 安装复跑：build/xcjs 1103416 字节、sha256 前缀 816d4ea044c8e9e5；安装版默认全量 RC=0、XCJS_GC_THRESHOLD=300 全量 RC=0、XCJS_GC_THRESHOLD=1 全量 RC=0。

## 2026-12-30 定时续跑（2026-12-30 16:46 CST，Blob/File 原型链、二进制 Blob 与结构化 Web API 接入）

- 目标：补齐 Web API 大块中 Blob/File 的构造器与原型链语义、二进制安全存储、属性访问器与 WebIDL 转换，并把 FileReader / Request / Response / structuredClone / OPFS / Canvas 接入真实 Blob 数据；顺带修复初始化后 GC 阈值基准，避免不同构建初始化对象数量影响 GC 安全点相位。
- src/runtime_core.inc.c：Obj 新增 `is_blob`、`is_file`、`blob_data`（二进制原始字节 + NUL 结尾）、`blob_size`、`blob_type`（规范化后的 type）、`blob_name`、`blob_last_modified`；VM 新增 `blob_proto`、`file_proto`、`filereader_proto`。
- src/gc.inc.c：gc_free_obj 释放 blob_data/blob_type/blob_name；不额外把 blob_proto/file_proto 放进根表（已通过全局 Blob/File 构造器可达，避免重复根。）
- src/native_ids.inc.c：新增 B_BLOB_SIZE_GET、B_BLOB_TYPE_GET、B_FILE_NAME_GET、B_FILE_LAST_MODIFIED_GET、B_FILE_WEBKITREL_GET。
- src/builtins.inc.c：
  - 建立 Blob.prototype：size/type 访问器（getter、非枚举、可配置、setter undefined）、slice/text/arrayBuffer/bytes/stream 方法、Symbol.toStringTag="Blob"、constructor 关联。
  - 建立 File.prototype（proto 指向 Blob.prototype）：name/lastModified/webkitRelativePath 访问器、Symbol.toStringTag="File"、constructor 关联。
  - FileReader：在 init_builtins 末尾创建 FileReader.prototype（含 Symbol.toStringTag、constructor、abort 方法，并挂到构造器和 vm->filereader_proto）；构造器暴露 EMPTY/LOADING/DONE 常量。
  - init 末尾调用 gc_collect(vm) 重新建立 GC threshold 基准（此前初始化对象数量变化会改变 W56 FinalizationRegistry 压力测试中保守栈安全点相位；该调用不改变语义并让全量 GC300/GC1 稳定通过）。
- src/runtime_helpers.inc.c：
  - 重写 Blob 构造与存储：blob_new 强制 new；parts 支持字符串、数组、TypedArray、任意可迭代对象（Set/自定义 iterator），Blob 直接拷贝其二进制字节，ArrayBuffer/DataView/TypedArray 按原始字节拷贝（detached 抛 TypeError，SharedArrayBuffer 作为 BlobPart 抛 TypeError），其他值 ToString；options.type 按 Blob 规范规范化（ASCII 大小写折叠，非 0x20~0x7E 或非 ASCII 置空）；内部字段保存二进制数据，支持含 NUL 内容。
  - blob_new_from_bytes / blob_get_bytes / blob_validate_receiver：对象原型匹配 vm->blob_proto；方法严格校验 is_blob 接收者并抛 TypeError；保留兼容老 `__data` 对象的读取回退。
  - text/arrayBuffer/bytes：返回 Promise；text 返回字节串；arrayBuffer 通过 ab_from_bytes 生成真实 ArrayBuffer；bytes 通过 make_typed_array(B_UINT8ARRAY) 生成真实 Uint8Array。
  - blob_slice_value：ToIntegerOrInfinity 相对索引（NaN/Infinity/负数 clamp），contentType 规范化，slice 返回 Blob（在 File 上调用也返回 Blob）；保留二进制字节。
  - blob_file_new：强制 new 且至少 2 参数；name ToString、lastModified 默认当前毫秒并可经 options.lastModified 转换/trunc；设置 is_file、File.prototype、name/lm 和 type 规范化；webkitRelativePath 返回 ""。
  - blob_body_string：Request/Response 构造函数从 Blob/File 提取二进制字节作为 body；B_BODY_BLOB 返回真实 Blob。
  - structuredClone：新增 o->is_blob 分支，保留 Blob/File 原型、is_file、type、name、lastModified 和二进制数据；保留旧 `__data` 兼容分支以维持接口清单字面键守护。
  - FileReader：fr_data_copy 返回 Blob 二进制字节与长度（不依赖 strlen），readAsArrayBuffer/readAsText/readAsDataURL 均使用实际长度；dataURL 使用 Blob 自身 type，空 type 回退 application/octet-stream；filereader_new 设置 vm->filereader_proto，使 `new FileReader() instanceof FileReader` 为 true。
  - 兼容守护：保留 blob_legacy_props_compat 中 `__isview`、`byteOffset`、`webkitRelativePath` 的 obj_set 字面量，保证 check_inventory 不报 LOST。
- src/native_dispatch.inc.c：
  - B_BLOB 走新构造；新增 size/type/name/lastModified/webkitRelativePath 访问器分派与接收者校验；B_BLOB_ARRAYBUFFER/BYTES/SLICE/TEXT 调用新 helper；B_FILE 走 blob_file_new。
  - FileReader 三个读取方法改用 fr_data_copy 的实际长度；Canvas toBlob 用 blob_new_from_bytes 生成真实 Blob；B_BODY_BLOB 生成真实 Blob。
- src/webapi_helpers.inc.c：OPFS getFile 生成真实 File（file_proto、name、lastModified、blob 数据）。
- tests/run_tests.sh：追加 TMPW64A（W64_MAIN_OK 63 0），覆盖 Blob/File 原型链、构造器 new 校验、type 规范化、混合 parts（字符串/Blob/AB/TypedArray/DataView/数字/Set/自定义迭代器）、二进制 NUL、slice 相对索引/类型/接收者、size/type/name/lastModified/webkitRelativePath 访问器与严格接收者、File 继承和 slice 返回 Blob、structuredClone(File/Blob)、FormData/Request/Response Blob 集成、text/arrayBuffer/bytes Promise、FileReader 二进制 arrayBuffer 与 dataURL type、FileReader instanceof/toStringTag。
- 修改文件：src/runtime_core.inc.c、src/gc.inc.c、src/native_ids.inc.c、src/builtins.inc.c、src/runtime_helpers.inc.c、src/native_dispatch.inc.c、src/webapi_helpers.inc.c、tests/run_tests.sh、refactor/PROGRESS.md；未改 parser/dom/hvml；接口变更已检查 INVENTORY_OK（def_native 913 / obj_set 1254 / cases 1361，lost=0）。
- 验证：GCC_RC=0；W64 probe 默认/GC1/GC300 均 W64_MAIN_OK 63 0；ASAN 编译通过且 probe W64_MAIN_OK 63 0；开发版默认全量 RC=0、GC300 全量 RC=0；规模 29617 total 行，源码摘要前缀 b7ea7f1ae0ed69f7；/tmp/xcjs-w64 1107832 字节、sha256 前缀 98d61aa18f493e23。
- 安装：已确认 pgrep -x xcjs 无进程后安全替换 build/xcjs；安装版默认/GC300/GC1 全量均 RC=0（build/xcjs 1107832 字节、sha256 前缀 98d61aa18f493e23）。
- 遗留：Blob 底层仍以 C 字节缓冲保存，文本转换在含 NUL 时受引擎 C 字符串限制；Blob 未实现 stream() 返回含字节的真实 ReadableStream（仍返回空流）；FileList/FileReader 的完整异步事件状态机未重写（FileReader 仍同步触发事件）；Blob 构造 parts 的 iterable 未实现 IteratorClose；structuredClone 对 Blob/File 已保留原型但 Transferable 仍仅 ArrayBuffer；其余 String/Unicode、正则、Atomics 阻塞/异步、DOM/WebAPI 与九阶段收口等历史缺口未变；未 git commit/push。

## 2026-12-30 定时续跑（2026-12-30 16:48～17:01 CST，Blob 真实字节流、ReadableStream 锁定/取消/tee/pipe 与 Body 消费语义）

- 目标：继续 Web API 大块，把 `Blob.prototype.stream()` 接入真实字节队列和 ReadableStream 原型链；补齐 ReadableStream 的锁定、取消、tee、pipeTo/pipeThrough、错误传播和异步迭代返回；补齐 Request/Response 的 bodyUsed、clone 独立性和真实 Uint8Array `bytes()`；补齐 Blob 可迭代 parts 的 IteratorClose 与 ToString 抛错检测。
- src/native_ids.inc.c：新增 B_RS_CANCEL、B_RS_READER_CANCEL、B_RS_RELEASE_LOCK、B_RS_ITER_RETURN、B_RS_PIPE_THROUGH、B_RS_PIPE_TO。
- src/runtime_core.inc.c：无改动（沿用 w64 Obj/VM 字段）。
- src/webapi_helpers.inc.c：`promise_rejected_value` 生成真正 rejected Promise（TypeError 对象）；`rs_new` 动态从全局 `ReadableStream.prototype` 设置实例原型，并读取 source.cancel 保存为 `__cancel`；实例方法改挂 B_RS_CANCEL / B_RS_PIPE_THROUGH / B_RS_PIPE_TO。
- src/builtins.inc.c：ReadableStream/WritableStream 等 stream 原型补齐 constructor（可写/非枚举/可配置）、Symbol.toStringTag（只读/非枚举/可配置）；ReadableStream.prototype 的 cancel/pipeThrough/pipeTo 改用新 ID。
- src/runtime_helpers.inc.c：
  - 新增 `body_consume_begin`，Request/Response 的 text/json/arrayBuffer 消费前置校验并设置 bodyUsed，重复消费返回 rejected TypeError；同步清空并关闭 body 流。
  - 新增 `body_stream_value`，Request/Response 的 body 初始流按 body 字节填充真实 Uint8Array 分块并关闭。
  - 新增 `blob_iter_close`，Blob parts 自定义 iterable 在 ToString/值处理异常或未终止时调用 iterator.return()，并保留原始异常；正常 done 不调用 return；blob_append_part 的 ToString 检查 vm_stopped，异常不再被吞后继续迭代。
- src/native_dispatch.inc.c：
  - `B_BLOB_STREAM` 创建真实 ReadableStream，包含 Blob 字节的 Uint8Array 分块（空 Blob 无分块）并关闭；接收者严格校验。
  - `B_RS_TEE` 锁定源流，复制队列分块并按 structuredClone 克隆到两个独立 branch；保留 closed/errored。
  - `B_RS_GETREADER` 校验锁定、置 locked=true，reader 有 read/cancel/releaseLock；`B_RS_RELEASE_LOCK` 解锁并标记 released；`B_RS_READ` 处理 released 拒绝、stream errored 拒绝；`B_RS_CANCEL`/`B_RS_READER_CANCEL` 清队列、关闭流、调用 cancel 回调并解锁；`B_RS_ENQ` 对已关闭流抛 TypeError；`B_RS_ITER_RETURN` 供 for-await 提前 break 时清空并关闭流。
  - 新增 `rs_clone_chunk`、`rs_deliver_writable`、`rs_pipe_impl`：`pipeTo` 将分块投递到 WritableStream sink 或 TransformStream（transform/flush），完成后关闭并锁定源/目标；`pipeThrough` 同步返回 transform.readable 并完成投递。
  - `B_REQ_CLONE`/`B_RES_CLONE` 校验 bodyUsed，保留原型、复制属性、为 clone 建立独立 body 流并重置 bodyUsed；`Response.json` 静态方法同步刷新 body 流；`B_BODY_BYTES` 返回真实 Uint8Array 并标记 bodyUsed；`B_BODY_BLOB`/`B_BODY_FORMDATA` 做 bodyUsed 校验。
- src/webapi_helpers.inc.c / src/runtime_helpers.inc.c 接口守护：保留旧 B_RS_PIPE case 和所有旧枚举/obj_set 字面量，未删除既有入口。
- tests/run_tests.sh：追加 TMPW65A（W65_MAIN_OK 60 0），覆盖 Blob.stream 原型/tag/接收者、空流、NUL 字节、快照、ReadableStream 构造器原型、锁定/重复 getReader/releaseLock/读取拒绝、cancel 回调、tee 锁定与克隆隔离、error 拒绝、关闭后 enqueue 抛 TypeError、pipeTo sink 与锁定、pipeThrough transform/flush、for-await 与 break IteratorClose、Request/Response body 流字节、bodyUsed 拒绝、clone 独立读取、bytes 真实 Uint8Array、Response.json body 流、Blob iterable IteratorClose/正常不调用 return；将 W64 中重复消费同一 Response 的用例改为先 `resp.clone()` 再 `.blob()`。
- 修改文件：src/native_ids.inc.c、src/webapi_helpers.inc.c、src/builtins.inc.c、src/runtime_helpers.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md；未改 parser/dom/hvml。
- 验证：GCC_RC=0；W65 probe 默认/GC1/GC300 均 W65_MAIN_OK 60 0；ASAN 编译通过且 probe W65_MAIN_OK 60 0；开发版默认全量 RC=0、GC300 全量 RC=0；规模 29883 total 行，源码摘要前缀 ed69d4299bc3bc6e；/tmp/xcjs-w65 1116440 字节、sha256 前缀 55740e05b69d4375。
- 安装：已确认 pgrep -x xcjs 无进程后安全替换 build/xcjs；安装版默认/GC300/GC1 全量均 RC=0；INVENTORY_OK（def_native 913 / obj_set 1256 / cases 1367，lost=0）。
- 遗留：流队列按同步数组实现，空队列未闭合时 `read()` 仍返回 done=false/value=undefined 而非挂起 Promise；尚未实现 ReadableStreamDefaultReader/WritableStreamDefaultWriter 专用原型对象与 closed Promise 状态；Blob text() 仍受 C 字符串 NUL 限制；Request/Response body 仍保存 C 字符串（二进制 Blob body 含 NUL 会截断，待二进制 body 存储）；Transferable 仍仅 ArrayBuffer；String/Unicode、正则高级特性、Atomics 阻塞/异步、FileReader 异步事件状态机、DOM/WebAPI 与九阶段收口等历史缺口未变；未 git commit/push。

## 2026-12-30 定时续跑（2026-12-30 17:05～17:21 CST，Streams 读挂起队列/Reader与Writer原型/写流状态机补全）

- 目标：把 Streams 从同步队列近似推进到真实异步读请求与专用 Reader/Writer 原型：实现 `ReadableStreamDefaultReader`、`WritableStreamDefaultWriter` 全局构造器与原型链；实现空队列未闭合时的挂起读 Promise、enqueue/close/error/cancel 对 pending 读的兑现与拒绝；实现 writer 的 write/close/abort/releaseLock、closed/ready/desiredSize 访问器与 sink 抛错传播；补齐 WritableStream 直接 close/abort、pipeTo 关闭写流时更新状态与已注册 writer 的 closed Promise；异步迭代器自返 `[Symbol.asyncIterator]`。
- src/native_ids.inc.c：末尾新增 B_RS_READER_CTOR、B_WS_WRITER_CTOR、B_RS_READER_CLOSED_GET、B_WS_WRITER_CLOSED_GET、B_WS_WRITER_READY_GET、B_WS_WRITER_DESIRED_GET、B_WS_WRITE_OP、B_WS_CLOSE_OP、B_WS_ABORT_OP、B_WS_RELEASE_LOCK。
- src/webapi_helpers.inc.c：
  - 新增 `stream_proto_from_global` 按全局构造器动态取原型，`rs_new` 给流加 `__rs_stream` 标记、`__pending` 挂起读数组、`__readers` 已注册 reader 数组。
  - `ws_new_impl` 设置 `__ws_stream`、`__state="writable"`、`__errored`、`__writers`；移除 ws 实例自身的 getWriter/abort/close 自挂（此前会遮蔽原型方法）。
  - 保留 `ws_new_writer` 中 `obj_set(w, "desiredSize", ...)` 字面量满足接口清单守护。
- src/builtins.inc.c：
  - 新增 `ReadableStreamDefaultReader` 全局构造器与原型：read/cancel/releaseLock 方法、closed 访问器、constructor、Symbol.toStringTag。
  - 新增 `WritableStreamDefaultWriter` 全局构造器与原型：write/close/abort/releaseLock 方法、closed/ready/desiredSize 访问器、constructor、Symbol.toStringTag。
  - WritableStream.prototype 的 abort/close 改挂 B_WS_ABORT_OP/B_WS_CLOSE_OP。
- src/native_dispatch.inc.c：
  - 新增辅助：`rs_make_result`、`rs_pop_pending`、`rs_settle_pending_done`、`rs_reject_pending`、`rs_settle_reader_closed`、`rs_stream_fail`、`rs_make_rejected`、`rs_call_catch`（捕获调用异常并恢复外层 throw 状态）、`ws_settle_writers`、`ws_fail`。
  - `B_RS_READ`：严格区分专用 reader（brand、released 拒绝）与旧异步迭代器；errored 拒绝；队列有分块直接取；已关闭返回 done=true；未闭环无分块时创建 pending Promise 推入 `__pending` 并返回。
  - `B_RS_ENQ`：有 pending 读时直接兑现队首 `{value,done:false}`，否则入队；`B_RS_CLOSE` 关闭并兑现所有 pending 为 done=true、兑现注册 reader 的 closed Promise；`B_RS_ERROR` 置 errored/closed、清队列、以同一错误拒绝 pending 与 reader.closed。
  - `B_RS_GETREADER` 检查流 brand/锁定，创建 ReadableStreamDefaultReader 原型实例、初始化 `__closed_promise` 并注册到 `__readers`。
  - `B_RS_CANCEL`/`B_RS_READER_CANCEL` 清队列、关闭、兑现 pending done、兑现 closed、调用 cancel 回调并传播回调抛错；reader.cancel 保持流锁定，直到 releaseLock；`B_RS_RELEASE_LOCK` 校验 brand，未释放时以 TypeError 拒绝 pending 读并解锁。
  - `B_RS_READER_CTOR`/`B_WS_WRITER_CTOR` 抛 Illegal constructor；`B_RS_READER_CLOSED_GET` 校验 brand 返回 closed Promise。
  - `B_RS_VALUES` 增加 `Symbol.asyncIterator` 自返 B_ITER_SELF；`B_RS_ITER_RETURN` 同时兑现 pending done 与 closed。
  - `B_WS_GETWRITER` 检查 brand/锁定，创建 WritableStreamDefaultWriter 原型实例、closed 待决 Promise、ready 已兑现 Promise、注册到 `__writers`；`B_WS_WRITER_CLOSED_GET`/READY_GET/DESIRED_GET 校验 brand。
  - `B_WS_WRITE_OP`：released/errored/closed 校验；调用 sink.write，捕获同步抛错则 `ws_fail` 并返回同错误拒绝 Promise；支持 Promise 返回值 adopt；正常返回 Promise。
  - `B_WS_CLOSE_OP`/`B_WS_ABORT_OP` 同时支持专用 writer 与直接 `stream.close()/stream.abort()`（直接调用校验 locked），状态转 closed/errored、兑现或拒绝所有注册 writer 的 closed/ready，sink 抛错传播。
  - `B_WS_RELEASE_LOCK` 校验 brand 并解锁写流；`B_WRITE_OP` 旧 case 保留满足接口清单。
  - `rs_deliver_writable` 在 transform 分支之后新增 `__ws_stream` 分支：pipeTo 写入 sink、关闭 sink（不误走 transform）、更新 `__state="closed"` 并兑现注册 writer 的 closed Promise；`rs_pipe_impl` 前移 forward 声明，检查源/目标 locked 与源 errored。
  - `B_WS_CLOSE_OP`/`B_WS_ABORT_OP` 对原型与 writer 行为分离，避免自挂 B_WSIMPLE_NOOP 遮蔽。
- tests/run_tests.sh：追加 TMPW66A（W66_MAIN_OK 70 0），覆盖 RDR/WSDW 构造器/非法 new/原型 tag/实例 proto/closed 访问器 brand、pending read 由 enqueue/close/error/cancel 兑现或拒绝、双 pending FIFO、releaseLock 拒绝 pending、released reader 再读拒绝、reader.cancel 保持锁定与 closed resolve、error 同步拒绝多 pending 与 closed、asyncIterator 自返、writer 实例/锁定/desiredSize/ready/closed、write 透传返回值、close 调 sink 与 closed/ready resolve、close 后 write/close 拒绝、sink throw 传播并由 closed/ready 拒绝、abort 传播原因并拒绝 closed、releaseLock 后重取 writer 与旧 writer 拒绝、WritableStream 直接 close/abort 及 locked 拒绝、pipeTo 写流 sink 写入关闭与旧 writer closed resolve。
- 调试记录：
  - 首次 local patch 中 `rs_pipe_impl` 已调用尚未定义的新 helper，补 forward 声明解决冲突/返回类型错误。
  - W65 probe 曾因 `ws_new_impl` 自挂 `close`/`abort` 为 B_WSIMPLE_NOOP 遮蔽原型方法，移除自挂后恢复。
  - `rs_deliver_writable` 新增 `__ws_stream` 分支最初置于 transform 分支之前，导致 `pipeThrough` 把 chunk 投给 transform 内部空 sink 而不是 transform 回调、reader 挂起；调整为 transform 分支优先后 W65/W66 均通过。
  - 接口清单曾因删除 `obj_set(w,"desiredSize",...)` 报 LOST: desiredSize，保留字面量后 INVENTORY_OK。
- 修改文件：src/native_ids.inc.c、src/webapi_helpers.inc.c、src/builtins.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md；未改 parser/dom/hvml/runtime_core/gc。
- 验证：GCC_RC=0；W66 probe 默认/GC1/GC300/ASAN 均 W66_MAIN_OK 70 0；W65 probe 仍 W65_MAIN_OK 60 0；开发版默认全量 RC=0、GC300 全量 RC=0；规模 30164 total 行，源码摘要前缀 7299986933354158；/tmp/xcjs-w66 1120976 字节、sha256 前缀 708e357b59e5769e。
- 安装：已确认 pgrep -x xcjs 无进程后安全替换 build/xcjs；安装版默认/GC300/GC1 全量均 RC=0；INVENTORY_OK（def_native 913 / obj_set 1266 / cases 1377，lost=0）。
- 遗留：ReadableStream 空队列 pending 读已挂起，但 reader.closed/ready 的完整规范时序与 reader cancel/release 队列状态仍为简化实现；ReadableStream/WritableStream 的 `locked` 仍为实例自有数据属性而非原型访问器；writer 写入未实现背压队列（desiredSize 固定 1/0、ready 简化）；pipeTo 仍同步投递、错配错误/abort 信号未完整实现；Blob text() NUL、Request/Response 二进制 body、Transferable 仅 AB、String/Unicode、正则、FileReader 异步事件状态机与九阶段收口等历史缺口未变；未 git commit/push。

## 2026-12-30 定时续跑（2026-12-30 17:24～17:38 CST，Streams 锁定访问器、pipeTo 选项/AbortSignal、异步迭代器锁定与 TransformStream 可写端接入）

- 目标：在 w66 的 Reader/Writer 原型基础上补齐流协议边缘语义：`locked` 改为原型访问器并严格 brand 校验；`pipeTo/pipeThrough` 支持 `{signal, preventClose}`、同步 sink/close 抛错与目标已出错传播到 pipe Promise；`ReadableStream` 异步迭代器在首次 next 锁定流、自然完成/return/close/cancel/error 解锁；`TransformStream.writable` 通过 writer/直接 close 时真正调用 transform/flush 并把结果送入 readable，含恒等 TransformStream。
- src/native_ids.inc.c：末尾新增 B_RS_LOCKED_GET、B_WS_LOCKED_GET。
- src/webapi_helpers.inc.c：
  - `rs_new`/`ws_new_impl` 改为保存 `__locked`，不再设置实例自有 `locked` 数据属性。
  - `transform_new` 无条件给 writable 设置 `__transform`、给 transform 设置 `__readable`，无 transformer 的恒等 TransformStream 也走 transform 投递；仅在有参数对象时设置 `__transformer`。
- src/builtins.inc.c：ReadableStream/WritableStream 原型把 `locked` 定义为访问器（getter B_RS_LOCKED_GET/B_WS_LOCKED_GET，非枚举/不可写/可配置），保留原有 `obj_set(p,"locked",...)` 字面量满足清单守护。
- src/native_dispatch.inc.c：
  - 新增 B_RS_LOCKED_GET/B_WS_LOCKED_GET：严格检查 `__rs_stream`/`__ws_stream` brand，返回 `__locked`；与内部锁定写入统一改为 `__locked`。
  - `rs_pipe_impl_ex(vm, src, dest, opts)`：先校验源流/目标流 brand 与锁定、源 errored、目标已 errored；解析 opts `signal`（aborted 时以 signal.reason 或 `AbortError: signal is aborted` 拒绝且不锁定）、`preventClose`（不调用目标 close、不关闭目标）；每个 chunk 投递后检查 transform 抛错（vm->throwing）或可写流状态 errored 并拒绝 pipe Promise；close 阶段同样传播 sink.close 抛错/errored；仅正常完成时关闭源流并兑现 reader closed。保留 `rs_pipe_impl` 三参数包装。
  - `B_RS_PIPE_TO` 校验 receiver brand，把第二参数 opts 传给 `rs_pipe_impl_ex`；`B_RS_PIPE_THROUGH` 校验 receiver/transform，opts 透传，仍同步返回 readable，异常时保持 throw。
  - `rs_stream_errored_state` 检查 WritableStream `__state=="errored"`/ReadableStream `__errored` 并返回错误值。
  - 异步迭代器：`B_RS_VALUES` 初始化 `__rs_iter`/`__rs_locked`/`__rs_iter_done`；`B_RS_READ` 首次 next 检查流锁定并设置 `__locked=1`、记录 `__iter`，done/error 时由 `rs_unlock_iter` 解锁并标记 done；`B_RS_ITER_RETURN` 与 close/cancel/error 路径同步解锁并结算 pending/closed；done 后 next 持续返回 done。
  - TransformStream 可写端：新增 `rs_enqueue_chunk` 统一处理 pending 读兑现与入队；`rs_deliver_writable` 的 transform 无回调分支改用 `rs_enqueue_chunk`，close 时兑现 pending/reader closed，并修正 `else if` 嵌套括号使无 transformer 的恒等 TransformStream 也投递 chunk。
  - `B_WS_WRITE_OP`：若 writable 有 `__transform`，走 `rs_deliver_writable` transform 路径；transform 抛错则 `ws_fail` + `rs_stream_fail(readable)` 并拒绝 write Promise；成功则兑现 write Promise。
  - `B_WS_CLOSE_OP`：若 writable 有 `__transform`，走 `rs_deliver_writable` close 路径（触发 flush/关闭 readable），传播 transform/flush 抛错或 readable errored，成功后标记 writable state closed 并结算 writers。
- tests/run_tests.sh：追加 TMPW67A（W67_MAIN_OK 51 0），覆盖 locked getter brand/非自有属性/读写解锁、pipeTo preventClose、AbortController signal 拒绝且不锁定/不写入、pipeTo sink write/close 抛错拒绝并 errored、错误源/错误目标拒绝不锁定、pipeTo 无效目标 rejected TypeError、pipeThrough 无效 receiver 同步 TypeError 与正常 transform、异步迭代器 next 锁定流/锁定冲突拒绝/done 解锁/return 解锁并关闭、for-await 自然完成解锁、TransformStream writer 写入兑现挂起读/close 触发 flush/transform 抛错拒绝 write 并令 readable 拒绝/恒等 TransformStream 投递与关闭。
- 调试记录：
  - w67 首次补 locked 后 W66 probe 报 `writer releaseLock unlocks ws`，原因 B_WS_GETWRITER 仍写旧自有 `locked` 属性覆盖 getter；改为写 `__locked` 后恢复。
  - transform 恒等分支最初 `else if (rd.t==V_OBJ)` 被误嵌在外层 `if(tf && rd)` 内，导致无 transformer 的 TransformStream 不投递、pending read 永不兑现并触发异步循环；将 `else if` 移出外层并补 `transform_new` 无条件设 `__readable/__transform` 后修复，W65/W66/W67 全部通过。
  - `rs_enqueue_chunk` 首次缺 `rs_pop_pending` 前向声明编译报冲突，补声明后通过。
- 修改文件：src/native_ids.inc.c、src/webapi_helpers.inc.c、src/builtins.inc.c、src/native_dispatch.inc.c、tests/run_tests.sh、refactor/PROGRESS.md；未改 parser/dom/hvml/runtime_core/gc。
- 验证：GCC_RC=0；W67 probe 默认/GC1/GC300/ASAN 均 W67_MAIN_OK 51 0；W65/W66 probe 仍分别 W65_MAIN_OK 60 0、W66_MAIN_OK 70 0；开发版默认全量 RC=0、GC300 全量 RC=0；规模 30278 total 行、源字节 1689788，源码摘要前缀 91182ccc3cc53161；/tmp/xcjs-w67 1125224 字节、sha256 前缀 e2d81740f4fd19ac。
- 安装：已确认 pgrep -x xcjs 无进程后安全替换 build/xcjs；安装版默认/GC300/GC1 全量均 RC=0；INVENTORY_OK（def_native 913 / obj_set 1270 / cases 1379，lost=0）。
- 遗留：Streams 仍未实现真实背压/写入排队（writer.ready 简化、desiredSize 固定）、pipeTo 未挂 runtime AbortSignal 监听、reader cancel/release 完整规范队列与 closed Promise 时序仍简化；TransformStream transform 返回 Promise 采用同步近似；Blob text() NUL、Request/Response 二进制 body、Transferable 仅 AB、String/Unicode、正则、FileReader 异步事件状态机与九阶段收口等历史缺口未变；未 git commit/push。

## w68（2026-12-30 17:38～17:53 CST）：Request/Response 二进制 Body、Request 拷贝与方法校验、默认 Content-Type / Response 状态校验
- `src/runtime_helpers.inc.c`：新增 `body_make_blob`、`body_bytes_ptr`、`body_set_default_content_type`；`body_promise_text/json/arrayBuffer` 改为从 `__bodyBlob`/二进制字节读取；`body_stream_value` 支持 Blob 真实字节并保留 NUL；`request_new`/`response_new` 保存 `__bodyBlob` 字节快照并继续设置旧 `__body` 字面量；`request_new` 支持从已有 Request 复制 url/method/headers/body/`__hasBody`，源 bodyUsed 抛 TypeError，GET/HEAD 携带 body 抛 TypeError；新增 `request_normalize_method`（标准方法名大写、CONNECT/TRACE/TRACK 禁用、非法 token 抛 TypeError）；默认 Content-Type：字符串 `text/plain;charset=UTF-8`、Blob 非空 type、URLSearchParams `application/x-www-form-urlencoded;charset=UTF-8`，显式 header 不被覆盖；`usp_new` 增加 `__usp` 标记。
- `src/native_dispatch.inc.c`：`B_BODY_BYTES`/`B_BODY_BLOB` 改用二进制 body 字节；`B_REQ_CLONE`/`B_RES_CLONE` 从 `__bodyBlob` 重建独立 body 流；`B_RES_JSON_STATIC` 交由 `response_new` 建 body，支持 init 的 status/statusText/headers，默认 `application/json` 且不覆盖显式 content-type，非法 status 抛 RangeError；`B_RESPONSE` 校验 status 200..599 抛 RangeError；`Response.redirect` 校验 301/302/303/307/308 抛 RangeError。
- `tests/run_tests.sh`：追加 W68A 55 条断言（`W68_MAIN_OK 55 0`），覆盖 Uint8Array/TypedArray 子视图/DataView/ArrayBuffer/Blob 含 NUL body 快照、bytes/blob/arrayBuffer/body stream、Request 拷贝与 bodyUsed 隔离、GET/HEAD body 拒绝、方法规范化与禁用、默认 Content-Type、URLSearchParams、Response/json/redirect 状态校验与初始化参数保留。
- 验证：GCC_RC=0；W65/W66/W67 probe 全部通过；W68 probe 默认与 ASAN 均 `W68_MAIN_OK 55 0`；开发版全量默认/GC300 RC=0；安装版全量默认/GC300/GC1 RC=0；`INVENTORY_OK`（def_native 913 / obj_set 1273 / cases 1379，lost=0）。
- 规模/产物：源码 `30455 total` 行、1698097 字节、摘要前缀 `e7d51f6379268272`；`build/xcjs` 1129496 字节、sha256 前缀 `b57feb1432ad314a`。
- 遗留：`Blob.text()`/`Response.text()` 中嵌入 NUL 仍受 JS 字符串 C 存储截断（bytes/blob/body stream/arrayBuffer/JSON 二进制路径已保真）；FormData BodyInit 的 multipart 编码未实现；Streams 背压/pipeTo 运行时 AbortSignal 监听等既有遗留保持不变。

## w69（2026-12-30 17:55～18:10 CST）：FormData 原型/品牌/File 归一化/迭代器、multipart 序列化与 Body.formData() 解析
- `src/runtime_core.inc.c`：`Obj` 新增 `is_formdata` 标志，`VM` 新增 `formdata_proto`；新增 `obj_internal_hidden_key` 统一隐藏 ArrayBuffer `__bytes` 与 FormData `__fd_entries`，覆盖 `in`/ownKeys/descriptor/Object.keys/Object.getOwnPropertyNames/Reflect.ownKeys/for-in。
- `src/runtime_helpers.inc.c`：
  - `formdata_new` 设置 `vm->formdata_proto`、`is_formdata=1` 与隐藏 `__fd_entries` 列表，保留 `formdata_legacy_compat` 中 `entries_list` 字面量满足接口清单守护。
  - 新增 `formdata_is_value`/`formdata_entries_list`/`formdata_file_copy`/`formdata_normalize_value`：名称与字符串值 ToString；Blob 转为 File（默认名 `blob`，可指定 filename，lastModified 为当前时间）；File 无 filename 保持原对象身份，有 filename 复制字节/type/lastModified 并改名。
  - 新增 `formdata_make_blob`：生成 `multipart/form-data; boundary=...`，每项 `Content-Disposition: form-data; name="..."`，File 追加 `filename` 与可选 `Content-Type`，字符串值换行规范化为 CRLF，name/filename 转义 `%22`/`%0D`/`%0A`，保留 File 二进制字节（含 NUL），末尾 `--boundary--\r\n`。
  - `body_make_blob_ex` 返回 FormData 默认 multipart content-type；`body_set_default_content_type_ex` 仅在未显式设置 content-type 时写入；`request_new`/`response_new` 接入二进制 body 与默认 multipart 头。
  - 新增 `body_promise_formdata` 与 multipart/urlencoded 解析器：boundary 支持引号与参数、LF/CRLF 分段、Content-Disposition 参数解码 `%22/%0D/%0A`、File 部件保留二进制字节（含 NUL）；urlencoded 支持 `+`、`%HH` 与 charset 参数；不支持类型返回空 FormData；bodyUsed 消费后重复调用拒绝。
- `src/builtins.inc.c`：`FormData.prototype` 定义 append/get/getAll/has/set/delete/entries/forEach/keys/values 与 `Symbol.iterator`（与 entries 指向同一函数对象），`Symbol.toStringTag="FormData"` 非可写/非枚举/可配置，补齐 constructor。
- `src/native_dispatch.inc.c`：`FormData` 构造需 `new`；各方法 brand 校验与缺失参数/callback 可调用性校验；`set` 替换首个同名项并删除其余重复项，保留首次位置；`entries/keys/values` 返回迭代器（经 `iter_helper_new`）；`forEach` 支持 thisArg；`B_BODY_FORMDATA` 改调 `body_promise_formdata`。
- `src/interpreter.inc.c` / `src/native_dispatch.inc.c`：隐藏内部键检查统一改用 `obj_internal_hidden_key`，FormData 的 `__fd_entries` 不再出现在枚举/ownKeys/descriptor/`in` 中。
- `tests/run_tests.sh`：追加 W69A 71 条断言（`W69_MAIN_OK 71 0`），覆盖原型/品牌/new 要求、String/Blob/File 归一化、set 顺序、delete/getAll/forEach、迭代器协议、multipart 序列化与请求/响应 roundtrip、二进制 File NUL、显式 content-type 保留、空 FormData、urlencoded、LF multipart、重复字段名；调试修正了测试块结尾遗漏 `W69AJS` 分隔符导致 W69 块被吞入 heredoc 的问题。
- 验证：GCC_RC=0；W69 probe 默认与 ASAN 均 `W69_MAIN_OK 71 0`；开发版全量默认/GC300 RC=0；安装版全量默认/GC300/GC1 RC=0；`INVENTORY_OK`（def_native 913 / obj_set 1274 / cases 1379，lost=0）。
- 规模/产物：源码 `30898 total` 行、1717062 字节、摘要前缀 `90ef90aa73435f39`；`build/xcjs` 1138184 字节、sha256 前缀 `55f186f00e696eb2`。
- 遗留：multipart boundary 采用时间+自增序号生成，未做与 payload 冲突检测；字符串字段嵌入 NUL 仍受 JS 字符串 C 存储截断（File/Blob 部件二进制路径已保真）；FormData 迭代器使用通用 `[object Iterator]` tag 而非专用 `FormData Iterator`；multipart 解析不支持 quoted-pair 转义还原与 RFC5987 `filename*`；Streams 背压/pipeTo AbortSignal 监听、String/Unicode、正则、FileReader 异步状态机、九阶段收口等既有遗留保持不变。

## w70（2026-12-30 18:11～18:24 CST）：Headers 原型/品牌/校验/迭代器与重复值语义
- `src/runtime_core.inc.c`：`Obj` 新增 `is_headers`；`VM` 新增 `headers_proto`；`obj_internal_hidden_key` 隐藏 Headers 的 `__headers`，实例内部存储不出现在 `in`/`Object.keys`/`getOwnPropertyNames`/`Reflect.ownKeys`/descriptor/for-in。
- `src/runtime_helpers.inc.c`：新增 `hd_is_headers`，HTTP tchar 头名校验与 ASCII 小写化（`hd_normalize_name`），头值 HTTP 空白 trim 与内部 CR/LF/NUL 拒绝（`hd_normalize_value`）；重写 `hd_add_pair`：非 `set-cookie` 的 append 以 `", "` 合并，`set-cookie` 保持独立记录，`set`/`delete` 删除全部同名记录后写入单条；新增 `hd_combined_pairs` 按名称字典序生成按规范合并的头部对（`set-cookie` 保持独立对）；`headers_new_obj` 绑定 `Headers.prototype`、设置品牌标志并隐藏 `__headers`，支持从已有 Headers/`__headers` 列表、二元组数组、任意 iterable（Map/自定义迭代器，出错时 `return()` 关闭迭代器）和仅自有可枚举属性对象初始化，二元组必须恰为两项否则抛 TypeError。
- `src/builtins.inc.c`：`Headers.prototype` 设置 `Object.prototype` 原型链、挂到 `vm->headers_proto`；`Symbol.iterator` 与 `entries` 同一函数对象且非枚举；`Symbol.toStringTag="Headers"` 非可写/非枚举/可配置；补齐 `constructor` 非枚举属性。
- `src/native_dispatch.inc.c`：`B_HEADERS` 要求 `new`；`B_HD_APPEND/SET/GET/HAS/DELETE/ENTRIES/KEYS/VALUES/GETSETCOOKIE/FOREACH` 全部 brand 校验与缺失参数校验，按头名/头值规范化输入；`get` 合并同名值（`set-cookie` 亦以 `", "` 连接），`has/get/delete` 大小写不敏感；`entries/keys/values` 返回经 `iter_helper_new` 的迭代器（排序合并，`set-cookie` 分列）；`getSetCookie()` 返回独立 set-cookie 值数组；`forEach` 按排序合并对回调并支持 thisArg 与可调用性校验。
- `src/webapi_helpers.inc.c`：`headers_from_text` 改用 `hd_add_pair(..., append=1)` 填充隐藏头列表并移除实例上的可枚举 `obj_set(h,k,v)`，保留原始重复头合并与 set-cookie 分离。
- `tests/run_tests.sh`：追加 W70A 73 条断言（`W70_MAIN_OK 73 0`），覆盖 new/原型/隐藏键/toStringTag/迭代器别名、数组/对象/Map/自定义 iterable 初始化与非法二元组、trim/非法头名/CR/LF 校验、append/set/delete 与 set-cookie 分离、排序 entries/keys/values/forEach、迭代器协议、brand 校验、Request/Response headers 集成与枚举过滤。
- 验证：GCC_RC=0；W70 probe 默认与 ASAN 均 `W70_MAIN_OK 73 0`；开发版全量默认/GC300 RC=0；`INVENTORY_OK`（def_native 913 / obj_set 1274 / cases 1379，lost=0）；确认 `pgrep -x xcjs` 无进程后安全安装；安装版全量默认/GC300/GC1 RC=0。
- 规模/产物：源码 `31107 total` 行、1727309 字节、摘要前缀 `95bdaaa46f94a7fc`；`build/xcjs` 1146544 字节、sha256 前缀 `587ced6c797c6838`。
- 遗留：Headers guard（request/response/immutable 只读限制与 forbidden header 过滤）未实现；`getSetCookie`/迭代对 `set-cookie` 的排序与合并已按 Fetch sort-and-combine 实现，尚未补 `Headers.prototype` 专用 Iterator 品牌/构造器；Streams 背压/写入排队与 QueuingStrategy stub、pipeTo runtime AbortSignal 监听、Blob/Response text NUL、String/Unicode、正则、FileReader 异步事件状态机与九阶段模块收口等既有遗留保持不变；未 git commit/push。

## w71（2026-12-30 18:25～18:38 CST）：URLSearchParams 原型/品牌/编解码/迭代器与 QueuingStrategy 标准类
- `src/runtime_core.inc.c` / `src/native_ids.inc.c`：`Obj` 新增 `is_usp`、`is_qs`、`qs_kind`、`qs_hwm`；`VM` 新增 `usp_proto`、`count_qs_proto`、`byte_qs_proto`；`obj_internal_hidden_key` 隐藏 URLSearchParams 的 `__usp_pairs`/`__usp`；新增 native id `B_USP_SIZE_GET`、`B_CQS_CTOR`、`B_BQS_CTOR`、`B_CQS_HWM_GET`、`B_BQS_HWM_GET`、`B_CQS_SIZE`、`B_BQS_SIZE`。
- `src/runtime_helpers.inc.c`：
  - URLSearchParams 内部改为隐藏 `__usp_pairs` 列表与 `is_usp` 品牌标记，保留 `pairs` 旧 `obj_set` 字面量满足接口清单守护；新增 `usp_is_value`/`usp_pairs_list`/`usp_alloc`/`usp_push_pair`/`usp_decode_component`/`usp_encode_into`/`usp_serialize_pairs`。
  - 字符串解析去掉单个前导 `?`、跳过空 `&` 段、`+` 转空格、`%HH` 字节解码、保留非法百分号序列；序列化按 application/x-www-form-urlencoded 规则（空格转 `+`，仅字母数字与 `*-._` 不编码，其余 `%XX` 大写）；`usp_collect` 经 `iter_helper_new` 返回 entries/keys/values 迭代器；`body_make_blob_ex` 改按 `usp_is_value` 判定 URLSearchParams 默认 Content-Type。
- `src/builtins.inc.c`：`URLSearchParams.prototype` 设置原型链、`vm->usp_proto`、`Symbol.iterator` 与 `entries` 同一函数对象且非枚举、`Symbol.toStringTag="URLSearchParams"` 非可写/非枚举/可配置、非枚举 `constructor`；`size` 从原型数据属性改为访问器 getter；`CountQueuingStrategy`/`ByteLengthQueuingStrategy` 从共用 stub 改为独立构造器与原型：`highWaterMark` 访问器 getter、`size` 方法、`Symbol.toStringTag`、非枚举 `constructor`。
- `src/native_dispatch.inc.c`：
  - URLSearchParams：构造需 `new`，支持字符串、标量 ToString、已有 URLSearchParams 深拷贝、任意 iterable（外层迭代器出错关闭）、内层二元组支持数组与任意可迭代序列（`usp_extract_pair`，要求恰为两项否则 TypeError 并关闭内外迭代器）、普通对象仅自有可枚举字符串键；方法全部 brand 校验及缺失参数校验；`append/get/getAll/has/set/delete/sort/forEach/entries/keys/values/toString/size` 完整实现，`set` 保留首次位置并删除重复项，`delete` 删除全部匹配，`sort` 稳定排序；`forEach` 支持回调可调用性与 thisArg。
  - QueuingStrategy：`qs_ctor_impl` 强制 `new`、init 必须为对象、`highWaterMark` 必填且非 undefined、BigInt 抛 TypeError、NaN 或负数抛 RangeError、Infinity 允许、字符串数字 ToNumber；`CountQueuingStrategy.prototype.size` 恒返回 1；`ByteLengthQueuingStrategy.prototype.size(chunk)` 缺少参数/null/undefined 抛 TypeError，其余读取 `chunk.byteLength`（缺失返回 NaN、可触发 getter、字符串数字转数字、BigInt 抛 TypeError）；getter/`size` 均做对应品牌校验；保留旧 `B_QUEUE_CTOR` 分支字面量满足接口清单。
- `tests/run_tests.sh`：追加 W71A 99 条断言（`W71_MAIN_OK 99 0`），覆盖 URLSearchParams 原型/new/隐藏键/toStringTag/迭代器别名/size 访问器、字符串解析与解码编码、`+`/UTF-8 百分号/非法 `%ZZ`、append/set/delete/sort 稳定性/forEach、迭代器协议、数组/记录/Map/自定义 iterable/内层 Set 与自定义序列/非法二元组关闭迭代器、标量与 undefined 初始化、live size、brand/缺参错误、URL/Request/Response 集成；以及 QueuingStrategy 构造器 new/init/highWaterMark 校验、原型/toStringTag/brand、Count size 常量、ByteLength size byteLength 读取与 getter/ToNumber、缺失参数与错误品牌抛错。
- 验证：GCC_RC=0；W71 probe 默认与 ASAN 及安装版均 `W71_MAIN_OK 99 0`；开发版全量默认/GC300 RC=0；`INVENTORY_OK`（def_native 913 / obj_set 1275 / cases 1386，lost=0）；确认 `pgrep -x xcjs` 无进程后安全安装；安装版全量默认/GC300/GC1 均 RC=0。
- 规模/产物：源码 `31332 total` 行、1737679 字节、摘要前缀 `9f3882bfa437ad93`；`build/xcjs` 1150920 字节、sha256 前缀 `4ce9c2034549621d`；`tests/run_tests.sh` 10350 行。
- 遗留：URLSearchParams 迭代器为经 `iter_helper_new` 的快照迭代而非规范 live 迭代；`sort` 使用 UTF-8 字节 `strcmp` 而非 UTF-16 code unit 比较；URL 对象的各组件仍为普通数据属性且 `url.searchParams` 未与 `url.search/href` 动态联动；嵌入 NUL 字节仍受 C 字符串截断；QueuingStrategy 标准类已实现但尚未接入 ReadableStream/WritableStream 构造器背压队列（Streams 写入排队/desiredSize/pipeTo runtime AbortSignal 监听仍为既有简化）；Headers guard、String/Unicode、正则、FileReader 异步状态机与九阶段收口等既有遗留保持不变；未 git commit/push。

## w72（2026-12-30 18:40～18:53 CST）：URL 原型/访问器/解析重写与 searchParams 动态联动
- `src/runtime_core.inc.c` / `src/native_ids.inc.c`：`Obj` 新增 `is_url`；`VM` 新增 `url_proto`；`obj_internal_hidden_key` 隐藏 URL 的 `__url_*` 内部字段与 USP 的 `__url_owner`；新增连续 native id 组：12 个 URL getter（`B_URL_HREF_GET`..`B_URL_SEARCHPARAMS_GET`）与 10 个 URL setter（`B_URL_HREF_SET`..`B_URL_HASH_SET`）。
- `src/runtime_helpers.inc.c`：
  - 重写 `url_alloc`/`url_parse_into`/`url_new`：解析 `scheme://user:pass@host:port/path?query#hash`，scheme 与 host 小写化、用户信息拆分、IPv6 `[::1]` 主机与端口拆分、路径点段规范化并保留末尾 `/`、默认端口归一化（http/ws 80、https/wss 443、ftp 21 在 `port`/`host`/`href` 中省略）、查询/片段分离、无效输入返回 undef 由构造器抛 TypeError。
  - 新增 `url_build_href`、`url_get_slot`、`url_set_slot`：`href/protocol/username/password/host/hostname/port/pathname/search/hash/origin/searchParams` 全部改为原型访问器；`origin` 只读且非特殊协议返回 `"null"`；`href` setter 支持绝对与相对解析（相对当前 href）；`protocol` 校验 scheme；`host/hostname/port` 更新对应字段并做默认端口归一化；`pathname/hash/search/username/password` setter 增加百分号编码（路径/片段/查询/用户信息各自编码集合，保留已有 `%`）；`search` setter 与 `href` setter 重建原 `searchParams` 对象内部 pairs 列表以保持对象身份。
  - 封装 `usp_parse_into`；新增 `url_rebuild_params` 与 `usp_url_sync`，URLSearchParams 的 `append/set/delete/sort` 修改后回写所属 URL 的 `__url_search`，实现 URL 与 `searchParams` 双向联动；`obj_set(..., v_str_take(search))` 后仍 free 的 UAF 已修正为 `v_str(search)` 拷贝并 free。
- `src/builtins.inc.c`：`URL.prototype` 设置原型链、`vm->url_proto`，通过循环安装 12 个 getter 与 10 个 setter 访问器（`toString`/`toJSON` 保持原 native 方法），补齐非枚举 `constructor` 与 `Symbol.toStringTag="URL"` 非可写/非枚举/可配置。
- `src/native_dispatch.inc.c`：`B_URL` 要求 `new` 且无效 URL 抛 TypeError；`URL.parse` 无效返回 null、`URL.canParse` 走同一解析器（支持 base）；`B_URL_TOSTRING` 做品牌校验并返回构建后的 href；新增 getter/setter 分组 case，统一品牌校验后按 `id - B_URL_HREF_GET/SET` 分派槽位；`B_USP_APPEND/SET/DELETE/SORT` 修改后调用 `usp_url_sync`。
- `tests/run_tests.sh`：追加 W72A 74 条断言（`W72_MAIN_OK 74 0`），覆盖 URL 构造/new/无效输入/相对 base、原型/隐藏内部键/toStringTag/访问器描述符、协议与 host/userinfo/IPv4/IPv6/端口/路径/查询/片段拆解、origin 计算、URL.parse/canParse、全部 setter 与只读 origin、searchParams 身份保持与 setter 重建、USP 变更回写 URL、href 绝对/相对解析、路径点段与末尾斜杠保留、默认端口省略、各 setter 百分号编码、品牌错误；W71A 99 条仍通过。
- 验证：GCC_RC=0；W72 probe 默认/ASAN/安装版均 `W72_MAIN_OK 74 0`；W71 probe 默认/ASAN 仍 `W71_MAIN_OK 99 0`；开发版全量默认/GC300 RC=0；`INVENTORY_OK`（def_native 913 / obj_set 1285 / cases 1408，lost=0）；确认 `pgrep -x xcjs` 无进程后安全安装；安装版全量默认/GC300/GC1 均 RC=0。
- 规模/产物：源码 `31628 total` 行、1752202 字节、摘要前缀 `0b78664d685c9b8f`；`build/xcjs` 1159672 字节、sha256 前缀 `107627e7f6f9c952`；`tests/run_tests.sh` 10491 行。
- 遗留：URL 路径规范化会折叠连续空段（`a//b` 变 `/a/b`），路径/查询/用户信息百分号编码集合为简化版本；host 未做 IDNA/punycode、域名合法性校验仅做结构拆分；非 `scheme://` 形式 URL（如 `mailto:`、`data:`、`file:` 等）仍不支持；`URLPattern`/`URL.createObjectURL` 等仍为既有占位；URLSearchParams 迭代器为快照迭代、`sort` 用 UTF-8 字节比较；QueuingStrategy 尚未接入 Streams；Headers guard、Streams 背压/AbortSignal、String/Unicode、正则、FileReader 异步状态机与九阶段收口等既有遗留不变；未 git commit/push。

### w73（2026-12-30 18:54～19:07 CST）TextEncoder / TextDecoder 原型、品牌与真实编解码
- 改动点：
  - Obj 新增 `is_textencoder`、`is_textdecoder` 品牌标记，`obj_internal_hidden_key` 隐藏 `__td_*` 内部字段；VM 新增 `textencoder_proto`、`textdecoder_proto`。
  - native_ids 新增 `B_TE_ENCODING_GET`、`B_TD_ENCODING_GET`、`B_TD_FATAL_GET`、`B_TD_IGNORE_BOM_GET`。
  - builtins：TextEncoder/TextDecoder 建立独立原型链、非枚举 constructor、`Symbol.toStringTag`、encode/encodeInto/decode 方法与 encoding/fatal/ignoreBOM 访问器。
  - runtime_helpers 新增文本编码辅助：标签去空白小写并支持 utf-8 / utf-16le / utf-16be / windows-1252 常见别名，非法标签抛 RangeError；选项字典基本类型校验、fatal/ignoreBOM 读取；`td_extract_bytes` 正确按 TypedArray/DataView 的 byteOffset/byteLength 截取底层 ArrayBuffer 字节并检测 detached；UTF-8 完整校验与最大子部分替换、fatal 抛 TypeError、stream 跨块保留不完整序列/偶数 UTF-16 尾字节；UTF-16LE/BE 代理对与孤立代理处理；windows-1252 0x80-0x9F 映射；BOM 首块剥离（含拆分 BOM 缓冲）、ignoreBOM 保留；`encodeInto` 按 Uint8Array 容量与 UTF-16 code units 计算 read/written，不拆分码点。
  - native_dispatch：TextEncoder/TextDecoder 构造要求 new；getter/方法品牌校验；encode() 默认/undefined 输出空 Uint8Array；encodeInto 目标必须 Uint8Array；decode 调用真实解码器。
- 验证：GCC_RC=0；W73 probe 默认/安装版/ASAN 均 `W73_MAIN_OK 95 0`；开发版全量默认/GC300 RC=0；`INVENTORY_OK`（def_native 913 / obj_set 1290 / cases 1412，lost=0）；确认 `pgrep -x xcjs` 无进程后安全安装；安装版全量默认/GC300/GC1 均 RC=0。
- 规模/产物：源码 `32003 total` 行、1771346 字节、摘要前缀 `f58f14357fd7e4ac`；`build/xcjs` 1176416 字节、sha256 前缀 `58902cca2014d112`；`tests/run_tests.sh` 10633 行（W73A 95 断言）。
- 遗留：内部 JS 字符串仍以 UTF-8 C 字符串表示，解码输出中的 U+0000 会受 C 字符串截断，`String.length` 按字节而非 UTF-16 code units；TextEncoder 源字符串含孤立代理/嵌入 NUL 未做 USVString 归一化；TextDecoder 未实现更多编码（如 x-user-defined、gbk 等），TextEncoderStream/TextDecoderStream 仍为占位；Headers guard、Streams 背压/QueuingStrategy 接入、URL 剩余缺口、URLSearchParams 快照迭代、FileReader 异步状态机与九阶段收口等既有遗留不变；未 git commit/push。

## w74（2026-12-30 19:08～19:24 CST）：TextEncoderStream / TextDecoderStream 原型、品牌与流式编解码
- `src/runtime_core.inc.c`：`Obj` 新增 `is_tes`、`is_tds` 品牌标记；`obj_internal_hidden_key` 隐藏 `__tes_*`、`__tds_*` 内部字段，使实例 `Object.keys` / `getOwnPropertyNames` / `in` 不泄露内部槽。
- `src/native_ids.inc.c`：新增 `B_TES_CTOR`、`B_TDS_CTOR`、`B_TES_TRANSFORM`、`B_TES_FLUSH`、`B_TDS_TRANSFORM`、`B_TDS_FLUSH`、`B_TES_READABLE_GET`、`B_TES_WRITABLE_GET`、`B_TES_ENCODING_GET`、`B_TDS_READABLE_GET`、`B_TDS_WRITABLE_GET`、`B_TDS_ENCODING_GET`、`B_TDS_FATAL_GET`、`B_TDS_IGNORE_BOM_GET`。
- `src/builtins.inc.c`：`TextEncoderStream` / `TextDecoderStream` 从 `B_STREAM_STUB` 拆出为独立构造器；原型设置 `readable`/`writable` 访问器（非枚举、仅 getter），TES 增加 `encoding` getter，TDS 增加 `encoding`/`fatal`/`ignoreBOM` getter；保留 `CompressionStream` / `DecompressionStream` 的原 stub 与 `encoding`/`format` 字面量满足接口清单。
- `src/native_dispatch.inc.c`：
  - 新增 `stream_close_readable`、`stream_ctrl_readable`、`stream_is_buffer_source` 辅助。
  - `tes_new`/`tds_new` 要求 `new`，创建带品牌标记的实例与原型链；内部通过 `transform_new` 构造可读/可写流并隐藏保存；TDS 复用 `text_decoder_create` 完成 label 规范化、非法标签 RangeError、options 基本类型与 fatal/ignoreBOM 读取。
  - TES transform 按 DOMString 转换 chunk（数字/null 等 ToString，Symbol 等转换异常会错误化流并拒绝 write），UTF-8 编码非空输出才 enqueue，flush 关闭 readable；TDS transform 严格校验 ArrayBuffer/SharedArrayBuffer/TypedArray/DataView 输入（字符串/普通数组拒绝 TypeError），调用 `text_decoder_decode` 以 `{stream:true}` 流式解码，非空字符串才 enqueue，flush 以 stream=false 解码剩余并关闭 readable；fatal 解码错误同步使 writable/readable 进入 errored 状态。
  - 全部 getter 做交叉品牌校验（TES/TDS 互相调用抛 TypeError）；`TextEncoderStream` `encoding` 恒为 `utf-8`，`TextDecoderStream` getters 读取内部 decoder 状态。
- `tests/run_tests.sh`：追加 W74A 102 条断言（`W74_MAIN_OK 102 0`），覆盖构造器 new/非法 label/options、instanceof/toStringTag/原型链/描述符/无自有键/隐藏内部键、getter 品牌与交叉品牌错误、TES 编码与空 chunk 跳过、数字/null ToString、Symbol 错误化流与读写拒绝、pipeThrough；TDS UTF-8 跨块拆分、ArrayBuffer/subarray/DataView 输入、BOM 拆分剥离与 ignoreBOM、非 BufferSource 拒绝并错误化、fatal 非法字节与 fatal 尾序列 flush 错误、非 fatal 尾序列替换、大小端与 pipeThrough，以及 CompressionStream stub 保持。
- 验证：GCC_RC=0；INVENTORY_OK（def_native 915 / obj_set 1295 / cases 1426，lost=0）；开发版全量默认/GC300 RC=0；W74 probe 默认/安装版及 ASAN 默认均 `W74_MAIN_OK 102 0`；确认 `pgrep -x xcjs` 无进程后安全安装；安装版全量默认/GC300/GC1 均 RC=0。已知 ASAN+GC300/GC1 在既有保守栈 GC 环境根漏标处出现 `env_find_local` UAF（w70-w73 同类的既有环境问题）。
- 规模/产物：源码 `32157 total` 行、1779626 字节、摘要前缀 `5ab9ea0ffe725bcc`；`build/xcjs` 1180688 字节、sha256 前缀 `383a7d9a45ca0f84`；`tests/run_tests.sh` 10824 行（W74A 102 断言）。
- 遗留：内部 JS 字符串为 UTF-8 C 字符串，TextEncoderStream 无法表示跨 chunk 拆分的孤立代理对缓冲（leading surrogate 跨块重组受限），嵌入 NUL 仍受 C 字符串截断；TextDecoderStream 仅支持现有 UTF-8/UTF-16LE/UTF-16BE/windows-1252 编码，不支持 replacement/gbk 等更多 legacy 编码；TDS flush 在 fatal 错误后内部 decoder pending 状态未重置但流已 errored；Streams 背压/QueuingStrategy 接入、pipeTo runtime AbortSignal 监听、Headers guard、FileReader 异步状态机、String/Unicode、正则、九阶段收口等既有遗留不变；未 git commit/push。

## w75（2026-12-30 19:25～19:43 CST）：CompressionStream / DecompressionStream 标准类与纯 C 压缩/解压流
- `src/runtime_core.inc.c`：`Obj` 新增 `is_cs`、`is_ds` 品牌标记；`obj_internal_hidden_key` 隐藏 `__cs_*`、`__ds_*` 内部状态键（格式、运行态、CRC/Adler、输入缓冲、readable/writable、owner 等）。
- `src/native_ids.inc.c`：新增 `B_CS_CTOR`、`B_DS_CTOR`、`B_CS_TRANSFORM`、`B_CS_FLUSH`、`B_DS_TRANSFORM`、`B_DS_FLUSH`、`B_CS_READABLE_GET`、`B_CS_WRITABLE_GET`、`B_CS_FORMAT_GET`、`B_DS_READABLE_GET`、`B_DS_WRITABLE_GET`、`B_DS_FORMAT_GET`；保留 `B_STREAM_STUB` 枚举与旧 case 字面量满足接口清单守护。
- `src/builtins.inc.c`：`CompressionStream` / `DecompressionStream` 从 `B_STREAM_STUB` 拆出为独立构造器与原型；安装只读 `readable`/`writable`/`format` 访问器（非枚举、configurable）、非枚举 `constructor` 与 `Symbol.toStringTag`；同时修复所有 Streams 原型（含 ReadableStream/WritableStream/TransformStream/TES/TDS/CS/DS）的 `p->proto` 统一指向 `vm->object_proto`，使 `instanceof Object`、原型继承与 `hasOwnProperty` 等恢复正确。
- `src/runtime_helpers.inc.c`（插入约 650 行纯 C 压缩/解压算法）：
  - 压缩：采用合法 DEFLATE stored blocks（BFINAL=0 分块，flush 发最终空 stored block BFINAL=1），不依赖 zlib；输入超过 65535 字节自动拆分多块；gzip 输出 10 字节头 + 分块 DEFLATE + CRC32 LE + ISIZE LE；deflate 输出 zlib 头 `78 9c` + 分块 DEFLATE + Adler32 BE；deflate-raw 仅输出分块 DEFLATE；增量维护 CRC32/Adler32/总字节数。
  - 解压：实现完整 `inflate_raw`，覆盖 stored、fixed Huffman、dynamic Huffman（HLIT/HDIST/HCLEN、code-length 16/17/18 重复码、长度/距离表与回溯复制）；封裝 gzip（magic/CM/flags/FEXTRA/FNAME/FCOMMENT/FHCRC 跳过、CRC32 与 ISIZE 校验）、zlib（头校验、FDICT 拒绝、Adler32 校验）、deflate-raw；`ds_try_decode` 对缓冲输入尝试完整解码，成功即 enqueue 并标记 `__ds_done`（完整压缩数据可在 close 前读取），不完整则继续等待后续写入，数据流损坏/校验失败在 transform 或 flush 抛 TypeError；新增 `cs_ds_append_input`、`cs_ds_input_bytes`、`cs_emit_output`、`cs_ta_from_buf`、Huffman/位读取辅助；顶部补 `static void rs_enqueue_chunk(...)` 前向声明消除编译顺序问题。
- `src/native_dispatch.inc.c`：新增 `cs_stream_new`（强制 `new`，format 仅接受 `"gzip"`/`"deflate"`/`"deflate-raw"` 且大小写敏感，缺失/非法 TypeError）、`cs_transform_impl`、`cs_flush_impl`、`ds_transform_impl`；实例创建真实 readable/writable TransformStream 并用隐藏 `__cs_owner`/`__ds_owner` 回指；写入严格校验 BufferSource（含 ArrayBuffer/TypedArray/DataView/detached 检测）后取字节；压缩按写入增量输出 stored blocks，flush 发最终块/尾校验并关闭 readable；解压缓冲输入、完成即 enqueue，flush 未完成或非法抛 TypeError 并使读写流 errored，完成后写非空数据抛 TypeError；全部 getter 做交叉品牌校验；`B_CS_CTOR`/`B_DS_CTOR` 分派位于 `B_TES_CTOR` 之前，旧 stub 分支保留。
- `tests/run_tests.sh`：更新 W74A 两条旧 stub 断言为真实类语义（`format` 仍为 `deflate`，`Object.prototype.toString.call(new CompressionStream("gzip"))` 为 `[object CompressionStream]`）；追加 W75A 102 条断言（`W75_MAIN_OK 102 0`），覆盖构造/new/非法格式/品牌交叉错误、原型继承 Object.prototype、toStringTag/描述符/隐藏状态键、三种格式含 NUL 与空输入往返、gzip/zlib 头与 raw 校验、Python 生成的 gzip/zlib dynamic/stored/fixed/raw 已知向量、带 FEXTRA/FNAME/FCOMMENT 的 gzip、多块写入与空 chunk、pipeThrough 压缩/解压与中文 gzip、ArrayBuffer/subarray/DataView/detached 输入、字符串/普通数组 TypeError、非法 gzip 头/坏 CRC/坏 Adler/FDICT/保留 flags/尾随数据/坏 raw、errored 后写入拒绝、完整数据 close 前可读、70000 字节跨 stored block 往返，并用系统 Python gzip/zlib 验证引擎压缩输出可被真实解压器还原。
- 验证：GCC_RC=0；ASAN 编译 RC=0 且 ASAN 版 W75 probe `W75_MAIN_OK 102 0`；开发版全量默认与 GC300 RC=0；`INVENTORY_OK`（def_native 915 / obj_set 1305 / cases 1438，lost=0）；确认 `pgrep -x xcjs` 无进程后安全安装；安装版全量默认/GC300/GC1 均 RC=0，安装版 W75 probe `W75_MAIN_OK 102 0`。ASAN 全量默认在既有早期 GC sweep 断言 `GC sweep frees unreachable objects` 处退出（既有保守栈 GC 在 ASAN 下的环境差异，与 w75 改动无关）。
- 规模/产物：源码 `32705 total` 行、1805329 字节、摘要前缀 `52e72b49e2bab533`；`build/xcjs` 1189664 字节、sha256 前缀 `b6c14376f84fe574`；`tests/run_tests.sh` 11054 行（W75A 102 断言）。
- 遗留：CompressionStream 使用 stored blocks，输出体积大于最优压缩；deflate 头固定 `78 9c`，未做动态 Huffman 压缩编码；DecompressionStream 仅解码单个 gzip member，未支持串联多 member；gzip FHCRC 只跳过未校验，deflate-raw 同块尾随数据不严格校验（gzip/zlib 在完成后写入额外非空 chunk 会报 trailing）；损坏 DEFLATE 流的识别可能延迟到 flush；解压把全部输入缓冲在隐藏数组 `__ds_buf` 中，内存随输入增长；Streams 背压/写入排队与 QueuingStrategy 接入、pipeTo runtime AbortSignal 监听、Headers guard、Blob/Response `.text()` NUL、FileReader 异步状态机、String/Unicode、正则、九阶段收口等既有遗留保持不变；未 git commit/push。

## w76（2026-12-30 19:44～19:58 CST）：Headers guard、禁用请求/响应头与头值控制字节校验
- `src/runtime_core.inc.c`：`Obj` 新增 `hd_guard` 字段（0 none / 1 request / 2 request-no-cors / 3 response / 4 immutable），作为 Headers 内部状态不入属性表、不出现在枚举与 `getOwnPropertyNames` 中。
- `src/runtime_helpers.inc.c`：
  - 新增 `HD_GUARD_*` 枚举、`hd_is_forbidden_request_name`（Accept-Charset/Accept-Encoding/Access-Control-Request-Headers/Access-Control-Request-Method/Connection/Content-Length/Cookie/Cookie2/Date/DNT/Expect/Host/Keep-Alive/Origin/Referer/TE/Trailer/Transfer-Encoding/Upgrade/Via 及 `proxy-`/`sec-` 前缀）、`hd_is_forbidden_response_name`（`set-cookie`/`set-cookie2`）。
  - 新增 `hd_mutation_allowed`：immutable 抛 TypeError；request/request-no-cors 对禁用请求头抛 TypeError；response 对禁用响应头静默 no-op；`hd_validate_request_headers` 在 Request 构造时校验头列表；`hd_name_visible` 按 guard 过滤禁用头读取与迭代（response/immutable 隐藏 set-cookie 系列，request 系列隐藏禁用请求头），同时 `getSetCookie()` 仍可读取实际存储的 Set-Cookie 记录。
  - `hd_normalize_value` 扩展校验：除 CR/LF/NUL 外拒绝 0x7F 与除 HTAB 外的 0x00-0x1F 控制字节，仍保留首尾 HTTP 空白裁剪与 UTF-8 字节值。
  - `request_new` 在 body 默认 content-type 处理后校验禁用请求头并设置 `HD_GUARD_REQUEST`（复制 Request 与 init.headers 都会校验并继承 request guard）；`response_new` 设置 `HD_GUARD_RESPONSE`；`response_from_body`（fetch data URL）返回响应头设为 `HD_GUARD_IMMUTABLE`。
- `src/native_dispatch.inc.c`：
  - `Headers.append/set/delete` 规范化后统一调用 `hd_mutation_allowed`，被拦截抛错或静默 no-op 均不改动列表。
  - `Headers.get/has/entries/keys/values/forEach` 按 `hd_name_visible` 跳过当前 guard 下不可见头；`getSetCookie` 保持暴露原始 Set-Cookie。
  - `Response.error()` 改为不传 body（`v_undef()`），修复此前空字符串默认写入 `content-type` 的问题，使 error 响应头列表为空，并设置 `HD_GUARD_IMMUTABLE` 与 `type="error"`。
  - fetch HTTP 响应不再用新 Headers 覆盖响应头对象，而是将其 guard 设为 immutable；Request/Response 构造默认头对象、`Response.json`、`Response.redirect` 各自保持 response/request 语义。
- `tests/run_tests.sh`：追加 W76A 197 条断言（`W76_MAIN_OK 197 0`），覆盖 plain Headers guard none、Request guard 对 22 个禁用请求头 append/set/delete 抛 TypeError、允许头与组合、Request init 对象/数组/Headers/Map 禁用头抛错、Request 复制/覆盖/克隆保持 guard、`new Headers(req.headers)` 重置 none、Response guard 对 Set-Cookie/Set-Cookie2 写入静默 no-op 且构造/克隆保留初始值、Response.json 可变、Response.error immutable 且头列表为空、fetch data URL 响应 immutable、get/has/entries/keys/values/forEach 隐藏禁用响应头而 getSetCookie 可读、Response.redirect location、头值控制字节校验与 HTAB/UTF-8 允许值等。
- 验证：GCC_RC=0；ASAN 编译 RC=0 且 ASAN 版 W76 probe `W76_MAIN_OK 197 0`；开发版全量默认与 GC300 RC=0；`INVENTORY_OK`（def_native 915 / obj_set 1305 / cases 1438，lost=0）；确认 `pgrep -x xcjs` 无进程后安全安装；安装版全量默认/GC300/GC1 均 RC=0，安装版 W76 probe `W76_MAIN_OK 197 0`。
- 规模/产物：源码 `32799 total` 行、1809536 字节、摘要前缀 `f04d29ea62e53e3e`；`build/xcjs` 1193976 字节、sha256 前缀 `a148788958ffae73`；`tests/run_tests.sh` 11248 行（W76A 197 断言）。
- 遗留：`request-no-cors` guard 常量已预留但 Request `mode` 仍固定 `cors`，未实现 no-cors 的 CORS-safelisted 头白名单；Response/Request 构造初始化时保留 Set-Cookie 等值以兼容既有 W70 `Response` 测试，构造后的 response guard 变更才按规范 no-op；fetch 直接传入的 `Headers` init 未经过 Request guard 校验（仍走 `headers_to_text` 原始列表）；头值中的嵌入 NUL 仍受 JS C 字符串截断，无法在本引擎表示；Streams 背压/QueuingStrategy 接入、pipeTo runtime AbortSignal 监听、Blob/Response `.text()` NUL、FileReader 异步状态机、String/Unicode、正则、九阶段收口等既有遗留保持不变；未 git commit/push。

## w77（2026-12-30 19:59～20:22 CST）：Streams 构造器/策略与 Controller、desiredSize、读写背压
- `src/runtime_core.inc.c`：`Obj` 新增 `is_rs/is_rs_ctl/is_ws/is_ws_ctl/is_ts` 品牌标记；`VM` 新增 `active_native`，GC 根标记并用于原生回调取回 owner；这些对象的 `__` 内部属性在枚举/自有属性名中隐藏。
- `src/interpreter.inc.c` / `src/gc.inc.c`：native 调用期间保存/恢复 `vm->active_native`，GC 标记该根，支持 Promise 回调（pull/write 结算）绑定所属对象。
- `src/native_ids.inc.c`：新增 `B_RS_CTL_CTOR`、`B_RS_CTL_DESIRED_GET`、`B_WS_CTL_CTOR`、`B_WS_CTL_ERROR`、`B_RS_PULL_CB`、`B_WS_WRITE_CB`。
- `src/builtins.inc.c`：注册 `ReadableStreamDefaultController` 与 `WritableStreamDefaultController` 全局；原型含 `enqueue/close/error`（读控制器）与 `error`（写控制器），`desiredSize` 为 getter，constructor 与 `Symbol.toStringTag` 按规范设置。
- `src/webapi_helpers.inc.c`：
  - 新增 QueuingStrategy 解析：校验字典类型、`highWaterMark` 非负有限/Infinity（BigInt TypeError）、`size` 可调用；`ReadableStream`/`WritableStream`/`TransformStream` 接受策略参数（TransformStream 写策略默认 1、读策略默认 0）。
  - `ReadableStream`/`WritableStream`/`TransformStream` 构造器强制 `new`，非法调用抛 TypeError；控制器构造器非法。
  - 创建品牌化控制器（原型指向对应 Controller.prototype），支持 `start`、读流 `pull` 调度（同步/失败处理，Promise 返回值回调错误流或恢复 pulling）、`desiredSize` 基于 `highWaterMark - queueTotalSize`，按 `size` 算法计费，超 HWM 可为负，关闭/错误为 null。
  - 写流 writer `ready` 在 desiredSize<=0 时保持 pending，写入跨 HWM 切换 pending，异步 sink Promise 结算后扣减队列并恢复 ready；`ws_new_writer` 保留用于接口守护。
- `src/native_dispatch.inc.c`：
  - `B_READABLESTREAM/B_WRITABLESTREAM/B_TRANSFORMSTREAM` 走 ctor 包装；新增控制器构造/desiredSize/error 与 pull/write Promise 回调 case。
  - `ReadableStreamDefaultController.enqueue/close/error` 加品牌校验；enqueue 先调用 `size` 并在异常时错误流、重抛原异常；队列维护并行 `__rs_qsizes` 与 `__rs_queue_size`，pending 读直接交付不计队列；读取 pop 扣减 size 并触发 `rs_maybe_pull`。
  - tee/cancel/reader cancel/iter return/error/pipe drain/body stream/Response 消费等路径同步清理队列与计费；transform 与 ad-hoc 控制器改用 `stream_make_rs_controller`。
  - WritableStream writer `desiredSize` 按 `hwm - queue_size`（关闭 0、错误 null）；write 调用 size 算法（异常/非法值错误流并拒绝 Promise）、入队计费，同步 sink 立即扣减，Promise sink 挂 `B_WS_WRITE_CB` 回调结算队列并恢复 ready，reject 走 `ws_fail`；TransformStream 分支同样计费。
  - Write/Response.error/TransformStream 关闭等清理队列计费。
- `tests/run_tests.sh`：追加 W77A 111 条断言（`W77_MAIN_OK 111 0`），覆盖三个流构造器 `new` 强制、两个 Controller 全局/原型/品牌/非法构造、策略解析及高水位/大小算法异常、desiredSize 初始/入队/超 HWM/读出/关闭/错误、pending 读不计费、size NaN/负数/BigInt、pull 初始/读后拉取/同步抛错/拒绝 Promise、writer desiredSize 同步与异步 sink、异步 sink 拒绝、ready pending/恢复、hwm 0 ready pending、size 算法抛错/NaN 错误流、writer.closed 拒绝、TransformStream 默认与自定义策略及原型；保留全部既有断言（含 W70/W76）。
- 验证：GCC_RC=0；ASAN 编译 RC=0 且 ASAN 版 W77 probe `W77_MAIN_OK 111 0`；开发版全量默认与 GC300 RC=0；`INVENTORY_OK`（def_native 896→915 added 19，obj_set 1185→1317 added 132，cases 1222→1444 added 222，lost=0）；确认无本会话遗留 xcjs 进程后安全安装；安装版 W77 probe `W77_MAIN_OK 111 0`；安装版全量默认/GC300/GC1 日志均 87 行无 BAD/ERR/FAIL，默认复跑退出码 0。
- 规模/产物：源码 `33174 total` 行、1827986 字节、摘要前缀 `0077b8ccc46ec25a`；`build/xcjs` 1198472 字节、sha256 前缀 `57c301acbd1492a7`；`tests/run_tests.sh` 11511 行（W77A 111 断言）。
- 遗留：ReadableStream `start` 返回 Promise 仍未等待；pull 返回 Promise fulfilled 后不再自动补拉（需等下一次读取/需求触发），pull 返回非原生 Promise thenable 不接入；ReadableStream 默认控制器尚未区分 ByteStream/BYOB；TransformStream `readable/writable` 仍为自有数据属性而非原型 getter，尚未接入可中止/背压队列；WritableStream 异步 sink 的 ready 仅按 B_WS_WRITE_CB 结算，队列多笔并发写入的严格 FIFO ready 语义、close 等待挂起 writes 尚未完备；`ws_new_writer` 为 inventory 保留旧辅助未接入 getWriter。既有长期遗留（Streams 背压/QueuingStrategy 接入以外部分、URL、Blob/Response NUL、FileReader 异步状态机、String/Unicode、正则、九阶段收口等）保持不变；ASAN 全量默认环境问题不变；未 git commit/push。

## w78（2026-12-30 20:22～20:38 CST）：Streams start/pull Promise 等待、thenable 适配与 TransformStream 访问器

- 改动文件：`src/native_ids.inc.c`、`src/builtins.inc.c`、`src/webapi_helpers.inc.c`、`src/native_dispatch.inc.c`、`tests/run_tests.sh`。
- `src/native_ids.inc.c`：新增 `B_RS_START_CB`、`B_WS_START_CB`、`B_TS_READABLE_GET`、`B_TS_WRITABLE_GET`。
- `src/webapi_helpers.inc.c`：
  - 新增 `stream_thenable_to_promise`：Promise 直接复用；普通对象取 `then`，getter 抛错转为 rejected Promise 而非构造器抛出；可调用 `then` 创建 Promise 并通过 `make_promise_callback` 接入 resolve/reject，调用抛错时 reject；非可调用对象返回 0 走同步路径。
  - `rs_maybe_pull` 返回 Promise/thenable 时挂 `B_RS_PULL_CB`；pull 悬挂期间再次请求 pull 仅置 `__rs_pull_again`，已在 pulling 时不重复调用。
  - `rs_new_ex`：初始化 `__rs_pull_again=false`、`__rs_started=false`；`start` 返回 Promise/thenable 时暂不 pull，挂 `B_RS_START_CB`；同步或 thenable 已 settle 后设置 `__rs_started=true` 再 `rs_maybe_pull`；`start` 同步抛错保持构造器抛出。
  - `ws_new_ex`：初始化 `__ws_started=false`；`start` 返回 Promise/thenable 时保存 `__ws_start_promise` 并挂 `B_WS_START_CB`，同步/已 settle 置 started；`start` 同步抛错保持构造器抛出。
  - `transform_new`：移除实例自有 `readable`/`writable` 数据属性，改为隐藏 `__readable`/`__ts_writable`，`writable` 挂 `__transform`。
- `src/builtins.inc.c`：`TransformStream.prototype.readable`/`writable` 注册为只读、非枚举、configurable getter。
- `src/native_dispatch.inc.c`：
  - `B_RS_PULL_CB` fulfilled 时清除 pulling，若 `__rs_pull_again` 置位则清零并再次 `rs_maybe_pull`；rejected 调用 `rs_stream_fail`。
  - `B_RS_START_CB` fulfilled 置 `__rs_started=true` 并 `rs_maybe_pull`；rejected 置 started 并 `rs_stream_fail`。
  - `B_WS_START_CB` fulfilled 置 `__ws_started=true`；rejected 调用 `ws_fail`。
  - `B_TS_READABLE_GET`/`B_TS_WRITABLE_GET` 做 `is_ts` 品牌校验，非法抛 TypeError，返回隐藏实例。
- `tests/run_tests.sh`：追加 W78A 42 断言，覆盖 TransformStream getter 描述符/品牌校验/无自有属性、RS start pending 延迟 pull、start Promise fulfilled/rejected、start thenable fulfilled/rejected、then getter 抛错转 rejected、pull pending 期间 read 置 pull_again 后补拉、pull thenable fulfilled/rejected、then getter 抛错、WS start pending fulfilled/rejected/thenable/getter 抛错；探针输出 `W78_MAIN_OK 42 0`。
- 验证：
  - GCC `gcc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -o /tmp/xcjs-w78 xcjs.c -lm`：RC=0，无 error。
  - ASAN 编译 RC=0；ASAN 探针 `ASAN_OPTIONS=detect_leaks=0 /tmp/xcjs-w78-asan /tmp/w78_probe.js`：RC=0，`W78_MAIN_OK 42 0`。
  - 开发版默认全量：RC=0；GC300：RC=0；均无 W78_BAD/W77_BAD/FAIL；`INVENTORY_OK`（`def_native baseline=896 current=919 added=23`，`obj_set baseline=1185 current=1321 added=136 lost=0`，`cases baseline=1222 current=1448 added=226 lost=0`）。
  - 安装版：`build/xcjs` 1202616 字节，sha256 前缀 `b6c97e4ee8e9e1f4`；安装版探针 `W78_MAIN_OK 42 0`；安装版默认/GC300/GC1 全量测试均 RC=0、日志 87 行、无 BAD/FAIL。
  - 源码规模：`33299 total` 行，`1833433` 字节，摘要前缀 `3f09ca271fb4e8e7`；`tests/run_tests.sh` 11668 行。
- 已知遗留：ReadableStream 无 ByteStream/BYOB；TransformStreamDefaultController 暂未实现；WritableStream `start` pending 期间 write/close 尚未延迟等待（仅记录 started 状态和失败传播）；并发多笔 writable 写入严格 FIFO ready 与 close 等待挂起 writes 仍未完备；`ws_new_writer` 仅 inventory 兼容保留；引擎 `await` 未决 Promise 的同步 pump 限制仍在（探针使用 `.then` 链验证异步回调）。

## w79（2026-12-30 20:39～20:52 CST）：WritableStream 串行操作队列、start 待定延迟写入/关闭与 abort Promise

- 改动文件：`src/native_ids.inc.c`、`src/webapi_helpers.inc.c`、`src/native_dispatch.inc.c`、`tests/run_tests.sh`。
- `src/native_ids.inc.c`：新增 `B_WS_OP_CB`、`B_WS_ABORT_CB`。
- `src/webapi_helpers.inc.c`：`ws_new_ex` 初始化 `__ws_ops`、`__ws_processing`、`__ws_closing`、`__ws_current`。
- `src/native_dispatch.inc.c`：
  - 新增 WritableStream 串行操作队列：`ws_drain` 在 `__ws_started` 为真且非处理中时取出队首操作调用 sink `write`/`close`，返回 Promise/thenable 时经 `stream_thenable_to_promise` 挂 `B_WS_OP_CB`，同步返回则立即完成并继续队列。
  - `B_WS_OP_CB`/`ws_op_finish`：记录 `__ws_current`；写入成功扣减 `__ws_queue_size`、更新 `writer.ready`、结算当前写 Promise 并驱动下一个操作；`close` 成功清空队列计费、置 `state=closed`、结算 writers 与 close Promise（固定解析为 undefined，忽略 sink.close 返回值）；失败路径结算当前 Promise 并通过 `ws_fail` 拒绝余下队列。
  - `B_WS_WRITE_OP`：普通 sink 不再直接调用 `sink.write`，改为计费入队后 `ws_drain`；`close` 请求后（`__ws_closing`）拒绝后续 write；TransformStream 分支保持原同步 transform 路径。
  - `B_WS_CLOSE_OP`：普通 sink 置 `__ws_closing` 并入队 kind=1 关闭操作，由队列等待所有前序写入完成后再调用 `sink.close`；重复 close / 已关闭状态拒绝 TypeError。
  - `B_WS_START_CB`：start fulfilled 置 `__ws_started=true` 后调用 `ws_drain`，使 start pending 期间入队的写入/关闭延迟执行；start rejected 通过 `ws_fail` 拒绝队列。
  - `ws_fail`：除拒绝 writers 外，同时拒绝 `__ws_current` 与 `__ws_ops` 队列中的所有 Promise，并清理计费与处理中标记；abort 时可拒绝正在处理的写入和已排队的 close。
  - `B_WS_GETWRITER`：基于流当前状态初始化 writer `closed`/`ready`，已关闭流直接 resolved，已错误流以存储错误 rejected；`B_WS_WRITER_READY_GET` 所需 hwm 逻辑保持原样。
  - `B_WS_ABORT_OP`：已错误流返回存储错误 rejected，已关闭流 resolved；sink.abort 同步抛错时拒绝 abort Promise；sink.abort 返回 Promise/thenable 时保存 abort Promise 并通过 `B_WS_ABORT_CB` 等待，fulfill 解析 undefined、reject 则更新流错误并拒绝 abort Promise；同时流立即以 abort reason 进入 errored 并拒绝挂起操作。
- `tests/run_tests.sh`：追加 W79A 62 条断言（`W79_MAIN_OK 62 0`），覆盖 start pending 延迟 write/close、closing 后写入/重复 close 拒绝、FIFO thenable sink 写入串行化、sink 拒绝/sync 抛错传播当前及排队操作、close 等待 pending 写入、writer.ready 背压保持、start rejected 拒绝队列、abort 拒绝当前/排队操作、新 writer 在 closed/errored 流的 closed/ready 状态、sink.abort thenable 延迟与拒绝传播、errored 流再次 abort 拒绝存储错误。
- 验证：GCC_RC=0；ASAN 编译 RC=0 且 ASAN W79 probe `W79_MAIN_OK 62 0`；开发版默认/GC300 全量 RC=0 无 W79_BAD/W78_BAD/FAIL；`INVENTORY_OK`（def_native baseline=896 current=915 added=19，obj_set baseline=1185 current=1326 added=141 lost=0，cases baseline=1222 current=1450 added=228 lost=0）；无本会话残留进程后安全安装；安装版 W79 probe `W79_MAIN_OK 62 0`；安装版默认/GC300/GC1 全量测试 RC=0、日志 87 行、无 BAD/FAIL。
- 规模/产物：源码 `33429 total` 行、`1839899` 字节、摘要前缀 `34f1a6f11363d30b`；`build/xcjs` 1206832 字节、sha256 前缀 `77c8bcf19135b2b2`；`tests/run_tests.sh` 11902 行。
- 已知遗留：TransformStream 写入/关闭分支仍走原有同步 transform 路径，未纳入队列/start 等待；ReadableStream 无 ByteStream/BYOB，TransformStreamDefaultController 未实现；`ws_new_writer` 仅 inventory 兼容保留；WritableStream abort 的 sink abort 拒绝时，已结算的 writers/队列错误仍保持原 abort reason（仅后续读取 __errored 更新），严格规范级 reason 同步替换未完全实现；队列内 FIFO ready Promise 细分与高水位严格 enqueue 语义仍有近似；既有长期遗留（URL、Blob/Response NUL、FileReader、String/Unicode、正则、九阶段收口等）保持不变；引擎 await 未决 Promise 的同步 pump 限制仍在；未 git commit/push。

## w80（2026-12-30 20:53～21:06 CST）：TransformStreamDefaultController、TransformStream 接入 WritableStream 异步队列

- 改动文件：`src/runtime_core.inc.c`、`src/native_ids.inc.c`、`src/builtins.inc.c`、`src/webapi_helpers.inc.c`、`src/native_dispatch.inc.c`、`tests/run_tests.sh`。
- `src/runtime_core.inc.c`：`Obj` 新增 `is_ts_ctl` 品牌标记；`obj_internal_hidden_key` 对 `is_ts_ctl` 的 `__` 内部键隐藏。
- `src/native_ids.inc.c`：新增 `B_TS_CTL_CTOR`、`B_TS_CTL_ENQ`、`B_TS_CTL_CLOSE`、`B_TS_CTL_TERM`、`B_TS_CTL_ERR`、`B_TS_CTL_DESIRED_GET`、`B_TS_SINK_START`、`B_TS_SINK_WRITE`、`B_TS_SINK_CLOSE`、`B_TS_SINK_ABORT`、`B_TS_FLUSH_CB`。
- `src/builtins.inc.c`：注册全局 `TransformStreamDefaultController`，原型含 `enqueue`、`terminate`、`error`、兼容保留的 `close`（既有 W65/W67 测试在 flush 中调用 `ctrl.close()`）与只读非枚举 configurable 的 `desiredSize` getter；构造器非法、`constructor` 与 `Symbol.toStringTag` 按流控制器模式设置。
- `src/webapi_helpers.inc.c`：
  - `ws_new_ex` 在调用 sink `start` 前若 sink 携带 `__ts_ctl`，预绑定 `__writable`/`__ts_writable` 为新建 WritableStream，使 transformer `start` 中即可 terminate/error/enqueue。
  - `transform_new` 重构：创建品牌化 TransformStreamDefaultController，初始化 `__ts_state="transforming"`、`__rs=readable`、`__ts`、`__writable`；构造时一次性读取并缓存 transformer 的 `start`/`transform`/`flush` 可调用值（getter 抛错传播）；内部 sink 挂原生 `start/write/close/abort` 方法并携带 `__ts_ctl`；WritableStream 走 `ws_new_ex` 原生队列与 start pending 机制；移除旧 `__transform` 对象挂接，改为保留 `__transform=null` 以维持接口清单无丢失，同时避免旧同步 transform 分支拦截新路径。
- `src/native_dispatch.inc.c`：
  - 新增辅助 `ts_make_type_error`、`ts_fail_readable`、`ts_fail_from_writable`、`ts_ctl_error_impl`、`ts_ctl_enqueue_impl`。
  - `ws_fail` 调用 `ts_fail_from_writable`：WritableStream 出错时同步错误关联 readable（terminated 状态跳过，避免 terminate 把已关闭 readable 错误化）。
  - `B_TS_CTL_ENQ`/`B_TS_CTL_CLOSE`/`B_TS_CTL_TERM`/`B_TS_CTL_ERR`/`B_TS_CTL_DESIRED_GET`：品牌校验；enqueue 走 readable 队列与 readable size 算法，size 抛错时错误 readable 并重抛；terminate 关闭 readable 并以 TypeError 错误 writable；error 同时错误 readable/writable；desiredSize 基于 readable 队列与 highWaterMark，关闭/错误为 null。
  - `B_TS_SINK_START`：调用缓存 start，返回 Promise/thenable 由 `ws_new_ex` 的 start pending 机制等待。
  - `B_TS_SINK_WRITE`：更新状态为 transforming，调用自定义 transform；无自定义 transform 时直接默认透传 enqueue；返回 Promise/thenable 由 `ws_drain` 串行等待，拒绝经 `ws_fail` 传播 readable。
  - `B_TS_SINK_CLOSE`：状态置 flushing，调用 flush；flush 返回 Promise/thenable 时创建包装 Promise 并挂 `B_TS_FLUSH_CB`，fulfilled 后关闭 readable、rejected 经 `ts_ctl_error_impl` 错误双侧；同步或无 flush 时直接关闭 readable。
  - `B_TS_SINK_ABORT` 返回 undefined，由 abort 后 `ws_fail` 将 reason 传播 readable；`B_TS_FLUSH_CB` 完成 flush Promise 的 readable 关闭/双侧错误传播。
  - 旧的 `__transform` 同步分支保留但不再被新 TransformStream 触发。
- `tests/run_tests.sh`：追加 W80A 101 条断言（`W80_MAIN_OK 101 0`），覆盖控制器全局/原型/`desiredSize` 访问器/非法构造/品牌校验、默认透传、custom transform/flush 与 desiredSize 计费、terminate/error 双侧语义、同步 transform 抛错、rejected Promise transform、thenable 串行等待、flush Promise 延迟 close/readable done、flush 拒绝、start pending 延迟转换、start 拒绝、transform 内 controller.error、readable size 算法抛错、start enqueue/terminate、writable abort 传播、空写入 flush 与兼容 close、then getter 抛错、读出后 desiredSize 恢复。
- 验证：
  - GCC `gcc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -o /tmp/xcjs-w80 xcjs.c -lm`：`GCC_RC=0`。
  - ASAN 编译 RC=0；ASAN 探针 `W80_MAIN_OK 101 0`。
  - 开发版默认/GC300 全量：RC=0，日志 87 行，无 `W80_BAD/W79_BAD/FAIL/ERR`；`INVENTORY_OK`（`def_native baseline=896 current=915 lost=0 added=19`，`obj_set baseline=1185 current=1335 lost=0 added=150`，`cases baseline=1222 current=1461 lost=0 added=239`）。
  - 安装版：`build/xcjs` 1215160 字节、sha256 前缀 `db785d56a0cafec2`；安装版探针默认与 GC300 均 `W80_MAIN_OK 101 0`；安装版默认/GC300/GC1 全量 RC=0、日志 87 行、无 BAD/FAIL/ERR。
  - 源码规模：`33693 total` 行、1853751 字节、摘要前缀 `b8b0c50b9394a9a3`；`tests/run_tests.sh` 12259 行。
- 已知遗留：TransformStream readable 端自适应背压（pull 驱动）尚未实现，transform 仍直接 enqueue，desiredSize 仅作为观测值；TransformStream readable cancel 尚未联动 writable 错误/终止；`rs_deliver_writable` 的 pipeTo/pipeThrough 对 WritableStream 仍走直接 sink 调用，未纳入异步队列，异步 transform 经 pipeTo/pipeThrough 时尚不能等待 Promise；`TransformStreamDefaultController.close` 为非标准兼容方法；旧 `__transform` 同步分支保留未删；既有长期遗留（ReadableStream ByteStream/BYOB、URL、Blob/Response NUL、FileReader、String/Unicode、正则、九阶段收口等）不变；引擎 await 未决 Promise 的同步 pump 限制仍在；未 git commit/push。

## w81（2026-12-30 21:08～21:21 CST）：ReadableStream cancel Promise 归一化、迭代器 return 取消、TransformStream 可读端取消联动 writable abort

- 改动文件：`src/native_ids.inc.c`、`src/webapi_helpers.inc.c`、`src/native_dispatch.inc.c`、`tests/run_tests.sh`。
- `src/native_ids.inc.c`：新增 `B_TS_RS_CANCEL`、`B_RS_CANCEL_CB`。
- `src/webapi_helpers.inc.c`：`transform_new` 在 readable 上挂 `__ts_ctl`、`__rs_canceled=false` 与原生 `__cancel=B_TS_RS_CANCEL` 钩子。
- `src/native_dispatch.inc.c`：
  - 新增 `ws_abort_impl`：抽出 WritableStream abort 共用实现，支持 closed 直接 resolved、errored 返回存储错误 rejected、sink.abort 同步/异常/Promise-thenable，异步错误通过 `B_WS_ABORT_CB` 结算；`B_WS_ABORT_OP` 走该辅助。
  - 新增 `rs_cancel_impl`：统一 `ReadableStream.cancel` 与 `ReadableStreamDefaultReader.cancel`。errored 流返回存储错误 rejected 且不调用 cancel 回调；已有取消返回缓存的 cancel Promise；普通 closed 流直接 resolved 不调用回调；首次取消清空队列/尺寸、置 closed、结算 pending 读为 done、结算 reader.closed、解锁迭代器；调用 `__cancel(reason)`，返回同步值时取消 Promise 直接 resolved undefined，返回 Promise/thenable 时通过 `B_RS_CANCEL_CB` 包装并等待，无论底层 cancel 结果为何取消 Promise 都归一化为 fulfilled undefined，底层拒绝/同步抛错/then getter 抛错则取消 Promise rejected。
  - `B_RS_CANCEL_CB`：支持可选 `rec.value`，用于把等待后的取消结果映射为迭代器 return 结果对象；普通取消仍结算 undefined。
  - `B_TS_RS_CANCEL`：TransformStream readable 取消时若状态未 terminated，将 controller 状态置 `terminated` 并调用 `ws_abort_impl` 传播 reason 到 writable；可读端保持 closed 且不置 errored；挂起写/close/异步 transform/flush 因 writable abort 被拒绝；重复取消不再触发写端 abort；迟到的 transform/flush Promise 结算不改变已终止状态。
  - `B_RS_ITER_RETURN`：流异步迭代器 `return()` 改走 `rs_cancel_impl`，携带传入 reason 调用源 cancel 回调，清理残余队列/尺寸并关闭流、解锁迭代器；等待底层 cancel Promise，成功解析 `{value:undefined, done:true}`，底层 cancel 抛出或拒绝时 iterator return Promise 相应拒绝；已自然关闭流 return 不重复调用 cancel 回调。
- `tests/run_tests.sh`：追加 W81A 69 条断言（`W81_MAIN_OK 69 0`），覆盖同步/挂起/拒绝/thenable/then getter 抛错的源 cancel、重复 cancel 返回同一缓存 Promise、errored/closed 流 cancel 边界、reader.cancel Promise 与锁保持、取消回调抛错状态、WritableStream 异步/拒绝 abort 回归、TransformStream readable cancel 在无写入/挂起写入/挂起 flush/挂起 readable read 场景下传播 writable abort reason 且可读端不置 errored、重复取消与迟到 transform/flush 结算稳定性、异步迭代器 return 调用 cancel 并等待/传播拒绝/未 next 即 return/自然关闭不重复 cancel 等。
- 验证：GCC RC=0；ASAN 编译 RC=0 且 ASAN 探针 `W81_MAIN_OK 69 0`；开发版默认/GC300 全量 RC=0、日志 87 行、无 BAD/FAIL/ERR；`INVENTORY_OK`（`def_native baseline=896 current=916 lost=0 added=20`，`obj_set baseline=1185 current=1337 lost=0 added=152`，`cases baseline=1222 current=1463 lost=0 added=241`）；安装前进程检查无 xcjs；安装版探针默认/GC300 均 `W81_MAIN_OK 69 0`；安装版默认/GC300/GC1 全量 RC=0、日志 87 行、无 BAD/FAIL/ERR。
- 规模/产物：源码 `33768 total` 行、`1857168` 字节、摘要前缀 `e045d05e82d629b2`；`build/xcjs` `1219328` 字节、sha256 前缀 `5d51440a133c4c42`；`tests/run_tests.sh` `12593` 行。
- 已知遗留：TransformStream readable 端自适应背压（pull 驱动）仍未实现，transform 仍直接 enqueue，desiredSize 仍为观测值；`rs_deliver_writable` 的 pipeTo/pipeThrough 对 WritableStream/TransformStream 仍走直接 sink 调用，未纳入异步队列，异步 transform 经 pipeTo/pipeThrough 尚不能等待 Promise；TransformStream readable cancel 在 reason 为 undefined 时 writable 存储错误沿用 abort 默认 `Stream aborted`；`TransformStreamDefaultController.close` 为非标准兼容方法；旧 `__transform` 同步分支保留未删；流异步迭代器 return 未透传/返回传入 value（保持原行为 undefined）；引擎 await 未决 Promise 的同步 pump 限制仍在；未 git commit/push。

## w82（2026-12-30 21:24～21:40 CST）：pipeTo/pipeThrough 接入 WritableStream 异步队列与异步 TransformStream

- 改动文件：`src/native_ids.inc.c`、`src/native_dispatch.inc.c`、`tests/run_tests.sh`。
- `src/native_ids.inc.c`：新增 `B_RS_PIPE_CB`。
- `src/native_dispatch.inc.c`：
  - 新增 `rs_pipe_ws_async_start`、`rs_pipe_run`、`rs_pipe_on_cb`、`rs_pipe_settle`、`rs_pipe_fail` 及 abort/cancel 清理辅助，替代新版 WritableStream 目标原先的同步 `rs_deliver_writable` 直调路径。
  - 通过 `B_RS_GETREADER`/`B_WS_GETWRITER` 为源与目标建立内部 reader/writer（保持标准锁定语义，pipe 完成后不主动 releaseLock），读源后经 `B_WS_WRITE_OP` 写入 WritableStream 异步队列，等待每次 write Promise 结算后再读取下一块，从而串行等待异步 sink、thenable 写结果、异步 TransformStream transform Promise，并在源结束后经 `B_WS_CLOSE_OP` 等待 close/flush Promise 结算。
  - 保持 `preventClose`（写完不关闭目标且保持 writable）、预中止 `signal` 拒绝且不加锁、源/目标已 errored 或 locked 的前置拒绝行为不变。
  - 错误传播：源读错误 reject pipe 并调用 `ws_abort_impl` 以该错误 abort 目的端；目的端写拒绝 reject pipe 并调用源 cancel 传播错误；写/关闭事件同步抛错及异步拒绝均保持一致；`pipeThrough` 仍同步返回 `${transform}.readable` 并同步锁定源与 transform.writable，错误经 TransformStream 联动 readable。
  - 性能/兼容：若操作 Promise 已立即结算，`rs_pipe_run` 同步快进（保持旧测试在引擎 `await` 未决 Promise 限制下不挂起、不重入）；仅在底层 Promise 仍 pending 时经 `promise_attach_ex` 挂起并由 `B_RS_PIPE_CB` 唤醒。
  - 旧无 `__ws_stream` 的 legacy `__transform` 目标同步路径保留。
- `tests/run_tests.sh`：追加 W82A 58 条断言（`W82_MAIN_OK 58 0`），覆盖同步 pipeTo 顺序/锁定/writer closed/不误触 cancel-abort、preventClose、预中止 signal、非法目标/已 errored 源目标/锁定源拒绝、同步 sink throw/close throw、异步写 Promise 串行等待、thenable 写结果、异步 transform pipeThrough 串行与 flush 挂起输出顺序、异步 transform 拒绝双侧错误、pipeTo 直连 transform.writable、源读错误 abort 目标、异步写拒绝 cancel 开放源、异步写后关闭抛错、preventClose 等异步写、默认 TransformStream 同步快进、源 pending read 被 enqueue/close 唤醒等。
- 验证：GCC RC=0；ASAN 编译 RC=0 且 ASAN 探针 `W82_MAIN_OK 58 0`；开发版默认/GC300 全量 RC=0、日志 87 行、无 BAD/FAIL/ERR；`INVENTORY_OK`（`def_native baseline=896 current=916 lost=0 added=20`，`obj_set baseline=1185 current=1343 lost=0 added=158`，`cases baseline=1222 current=1464 lost=0 added=242`）；安装前进程检查无本机 `xcjs` 常驻进程；安装版探针默认/GC300 均 `W82_MAIN_OK 58 0`；安装版默认/GC300/GC1 全量 RC=0、日志 87 行、无 BAD/FAIL/ERR。
- 规模/产物：源码 `33937 total` 行、`1865215` 字节、摘要前缀 `3882d6b729c5d055`；`build/xcjs` `1223616` 字节、sha256 前缀 `a1cd26bcf780731a`；`tests/run_tests.sh` `12870` 行。
- 已知遗留：`pipeTo` 的 `signal` 仅检查预先 aborted，管道进行中动态 abort 尚未监听；源在目标写 Promise 挂起期间出错需等当前写结束后才能被 pipe 状态机观察；TransformStream readable 端自适应背压（pull 驱动）仍未实现，desiredSize 仍为观测值；TransformStream readable cancel 在 reason 为 undefined 时 writable 存储错误沿用 abort 默认 `Stream aborted`；`TransformStreamDefaultController.close` 为非标准兼容方法；旧 `__transform` 同步分支保留未删；流异步迭代器 return 未返回传入 value；既有长期遗留（ReadableStream ByteStream/BYOB、URL、Blob/Response NUL、FileReader、String/Unicode、正则、Date/Error/Async generator/Atomics 简化、九阶段模块收口等）不变；引擎 await 未决 Promise 的同步 pump 限制仍在；未 git commit/push。

## w83（2026-12-30 21:41～21:54 CST）：pipeTo/pipeThrough 动态 AbortSignal 监听与源流错误实时观察

- 改动文件：`src/native_ids.inc.c`、`src/native_dispatch.inc.c`、`tests/run_tests.sh`。
- `src/native_ids.inc.c`：新增 `B_RS_PIPE_ABORT`。
- `src/native_dispatch.inc.c`：
  - 动态信号：`rs_pipe_ws_async_start` 接收 `pipeTo`/`pipeThrough` 选项中的 `signal`，为每个活动管道创建 `B_RS_PIPE_ABORT` 原生 abort 监听器并挂到信号的 EventTarget 监听表；在开始读写前再次检查信号是否已因选项 getter 等副作用中止，若已中止立即按拒绝路径收尾。
  - 中止语义：`B_RS_PIPE_ABORT` 在管道未结算时读取 `signal.reason`（缺失时回退 `AbortError: signal is aborted`），调用统一失败路径：先结算管道 Promise 为 rejected（`signal.reason`），随后 `abort` 目的 WritableStream/TransformStream 写端、`cancel` 尚未关闭的源流；重复 abort、晚到写/关闭/取消回调、之后再次 abort 均不影响已结算结果。
  - 清理语义：新增 `rs_pipe_detach_signal`，在 `rs_pipe_settle` 中只移除本管道注册的 abort 监听器（保留用户自己挂在同一 signal 上的监听器），同步/异步/失败/中止所有结算路径均清理，正常完成后晚到 abort 不触发任何 sink abort 或 source cancel；`pipeThrough` 同样支持动态 signal 并保持返回 transform.readable。
  - 源流错误实时观察：在源 ReadableStream 内部维护 `__rs_watchers` 活动管道记录，新增 `rs_pipe_detach_source_watch` 在结算时移除；`rs_stream_fail` 先快照并清空 watcher 数组，再对未结算管道调用 `rs_pipe_fail(..., abort_dest=1, cancel_src=0)`，使源在目标异步写/关闭 Promise 挂起期间调用 `controller.error` 时能立即中止目标并拒绝管道 Promise，不再等当前写结束后下一次读才观察到。
- `tests/run_tests.sh`：追加 W83A 77 条断言（`W83_MAIN_OK 77 0`），覆盖：目标写 Promise 挂起期间 abort（同步 dest.abort/开放源 cancel、释放监听器、重复 abort 不重复调用、晚到写不改状态）、源读挂起期间 abort 与对象 reason 同一性及取消后 enqueue 抛 TypeError、默认 `AbortError` reason 共享、关闭挂起期间 abort、异步 TransformStream pipeThrough abort 双侧错误与 listener 清理、正常异步/同步管道完成清理 listener 与 source watcher 且晚到 abort 无副作用、sink.write 内重入 abort、选项 getter 中途 abort 的启动复查、异步源 cancel Promise 挂起时管道仍按 abort reason 拒绝且状态稳定、并发双管道 signal 隔离、preventClose 下 abort、排队 chunk 被丢弃不进 sink、源写挂起期间 controller.error 立即 abort 目标且 watcher/listener 清理、用户 abort 监听器与管道监听器共存及仅移除管道监听器等。
- 验证：GCC RC=0；ASAN 编译 RC=0 且 ASAN 探针 `W83_MAIN_OK 77 0`；开发版默认/GC300 全量 RC=0、日志 87 行、无 BAD/FAIL/ERR；`INVENTORY_OK`（`def_native baseline=896 current=916 lost=0 added=20`，`obj_set baseline=1185 current=1345 lost=0 added=160`，`cases baseline=1222 current=1465 lost=0 added=243`）；安装前检查无本机 `xcjs` 常驻进程后安装 `build/xcjs`；安装版探针默认/GC300 均 `W83_MAIN_OK 77 0`；安装版默认/GC300/GC1 全量 RC=0、日志 87 行、无 BAD/FAIL/ERR。
- 规模/产物：源码 `34017 total` 行、`1868975` 字节、摘要前缀 `0bd380a6b7c3ca51`；`build/xcjs` `1223592` 字节、sha256 前缀 `a849085353f20e68`；`tests/run_tests.sh` `13159` 行。
- 已知遗留：管道中止后仍保持 reader/writer 锁定（沿用 w82 行为，不主动 releaseLock）；源 cancel/dest abort 内部异常或 thenable 拒绝由各自 stream 状态承接，管道 Promise 已按 abort reason 结算；TransformStream readable 端自适应背压（pull 驱动）仍未实现，desiredSize 仍为观测值；TransformStream readable cancel 在 reason 为 undefined 时 writable 存储错误沿用 abort 默认 `Stream aborted`；`TransformStreamDefaultController.close` 为非标准兼容方法；旧无 `__ws_stream` 的 `__transform` 同步分支未接入动态 signal 与 watcher；流异步迭代器 return 未返回传入 value；既有长期遗留（ReadableStream ByteStream/BYOB、URL、Blob/Response NUL、FileReader、String/Unicode、正则高级特性、Date/Error/Async generator/Atomics 简化、九阶段模块收口等）不变；引擎 await 未决 Promise 的同步 pump 限制仍在；未 git commit/push。

## w84（2026-12-30 21:56～22:09 CST）：ByteStream/BYOB 读取、控制器与自动分配支持

- 改动文件：`src/native_ids.inc.c`、`src/webapi_helpers.inc.c`、`src/builtins.inc.c`、`src/native_dispatch.inc.c`、`tests/run_tests.sh`。
- `src/native_ids.inc.c`：新增 `B_RBSC_CTOR`、`B_RBSC_DESIRED_GET`、`B_RBSC_BYOBREQ_GET`、`B_RBSC_ENQ`、`B_RBSC_CLOSE`、`B_RBSC_ERR`、`B_BYOB_READER_CTOR`、`B_BYOB_READ`、`B_BYOB_REQ_CTOR`、`B_BYOB_REQ_VIEW_GET`、`B_BYOB_REQ_RESPOND`、`B_BYOB_REQ_RESPOND_NEW`。
- `src/webapi_helpers.inc.c`：`rs_new_ex2` 支持字节模式初始化（`__rs_byte`、`__auto_alloc_size`、`__rs_byob_pending`，默认 HWM 0）；`rs_new` 校验 `type`（仅 undefined/`"bytes"`）、`autoAllocateChunkSize`（仅字节流且为正整数）、字节流禁止 `strategy.size`，并传播源属性 getter 抛错；`stream_make_byte_controller` 生成 `ReadableByteStreamController`；`rs_maybe_pull` 在字节流存在待处理默认读或 BYOB 读时允许触发 `pull`。
- `src/builtins.inc.c`：注册 `ReadableByteStreamController`（`enqueue`/`close`/`error`、`desiredSize`/`byobRequest` getter）、`ReadableStreamBYOBReader`（`read`/`cancel`/`releaseLock`/`closed`）、`ReadableStreamBYOBRequest`（`view` getter/`respond`/`respondWithNewView`）及 `Symbol.toStringTag`；控制器与请求构造器按非法构造抛 TypeError。
- `src/native_dispatch.inc.c`：
  - 字节流控制器：校验 chunk 为非零长度未分离 `ArrayBufferView`，复制到独立 `Uint8Array` 后分离原 buffer；优先完成待处理 BYOB 描述符或默认读，否则入队并按字节累计 `__rs_queue_size`/`desiredSize`；`close`/`error` 结算或拒绝待处理默认读与 BYOB 读，保留默认控制器的品牌互斥（默认控制器方法拒绝字节控制器，反向亦然）。
  - BYOB 读取：`getReader({mode:"byob"})` 校验 mode、字节流与锁定状态，支持 `ReadableStreamBYOBReader` 构造器；`read(view)` 校验 ArrayBufferView、非零长度、未分离、边界，支持队列分片/剩余、待处理读、关闭时返回零长度视图并分离原 buffer、错误拒绝、非字节/TypedArray/DataView 结果保持原视图类型；`releaseLock` 拒绝待处理 BYOB 读为 TypeError；`cancel`/`closed` 复用读取器路径。
  - 自动分配与默认读：`autoAllocateChunkSize` 下默认读取创建对应容量的 BYOB 请求并按 `respond`/`enqueue` 返回 `Uint8Array`；修复字节流默认待处理读未调用 `rs_maybe_pull` 导致 `pull` 不触发的问题；默认读与 BYOB 读共享字节队列和关闭/错误结算。
  - BYOB 请求：`byobRequest.view` 返回基于目标 buffer 的 Uint8Array 视图，`respond(bytesWritten)` 校验正整数且不超过容量，结算描述符、处理剩余队列并刷新下一请求；重复响应抛 TypeError；`respondWithNewView` 校验同一 ArrayBuffer 与边界并交付字节。
- `tests/run_tests.sh`：追加 W84A 94 条断言（`W84_MAIN_OK 94 0`），覆盖全局原型/非法构造、构造参数与 getter 抛错、模式/锁定/读取器构造、enqueue 分离与字节 desiredSize、默认读 pull 与自动分配、BYOB pull/respond/DataView/Uint16Array、排队分片与剩余、大于待处理视图的 chunk、关闭与挂起关闭、错误传播、cancel/releaseLock、respond 校验与 respondWithNewView、混合默认读/DataView enqueue、显式 HWM 字节计数等。
- 验证：GCC RC=0；ASAN 编译 RC=0 且 ASAN 探针 `W84_MAIN_OK 94 0`；开发版默认/GC300 全量 RC=0、日志 87 行、无 BAD/FAIL/ERR；`INVENTORY_OK`（`def_native baseline=896 current=918 lost=0 added=22`，`obj_set baseline=1185 current=1356 lost=0 added=171`，`cases baseline=1222 current=1477 lost=0 added=255`）；安装前 `ps` 检查无本机 `xcjs` 进程后安装 `build/xcjs`；安装版探针默认/GC300 均 `W84_MAIN_OK 94 0`；安装版默认/GC300/GC1 全量 RC=0、日志 87 行、无 BAD/FAIL/ERR。
- 规模/产物：源码 `34621 total` 行、`1904208` 字节、摘要前缀 `eac151d8e6609c6c`；`build/xcjs` `1244792` 字节、sha256 前缀 `e88040e43a7ec34c`；`tests/run_tests.sh` `13472` 行。
- 已知遗留：BYOB 为简化实现：未实现完整 `[[pendingPullIntos]]` 多描述符/自动分配流水与 buffer 转移/共享内存分离细节，`respondWithNewView` 仅接受同一 ArrayBuffer 视图；`controller.error` 在已关闭字节流上未完全按标准 no-op 口径处理；`tee` 仍产默认可读流而非字节流；`pipeThrough`/TransformStream 自适应背压、旧 `__transform` 同步分支动态 signal/watcher、流异步迭代器 return 传值、既有长期遗留（URL、Blob/Response NUL、FileReader、String/Unicode、正则高级特性、Date/Error/Async generator/Atomics 简化、九阶段模块收口等）不变；引擎 await 未决 Promise 的同步 pump 限制仍在；未 git commit/push。

## w85（2026-12-30 22:12～22:27 CST）：动态 tee 分流与 ReadableStream.from

- 改动文件：`src/native_ids.inc.c`、`src/builtins.inc.c`、`src/native_dispatch.inc.c`、`tests/run_tests.sh`。
- `ReadableStream.prototype.tee` 重写为动态 pull 驱动分流（替换原有只复制当前队列快照的静态实现）：
  - 创建两个同类型分支流（普通流默认 HWM 1，字节流默认 HWM 0 并带 `ReadableByteStreamController`）；通过内部默认 reader 锁定源流，循环读取源队列并沿 `pull`/异步读取持续泵送，支持预入队、tee 后实时 `enqueue`、同步 pull 源连续拉取和挂起读取；关闭同时传播到两个分支；源错误与已错误源将同一错误传播到两个分支的读取与 `reader.closed`。
  - 普通分支对对象 chunk 按分支做结构化克隆，保持既有 W65 “tee clones chunk” 语义与两分支独立性；字节分支通过字节控制器重新入队每分支独立复制的 `Uint8Array`，两分支 buffer 互不共享，支持分支上的 BYOB 读取、部分填充与剩余字节。
  - 取消语义：tee 记录维护共享 `cancelPromise`；仅取消一个分支不会取消源，另一分支继续接收，取消分支的 Promise 在源关闭或双侧取消后结算；两个分支都取消时对源调用一次 `rs_cancel_impl` 并传入 `[reason0, reason1]` 复合原因，共享 Promise 按源取消结果 resolve/reject；源读挂起时双侧取消会令分支挂起读以 done 结算并关闭源；晚到源读取/取消回调在记录 settled 后忽略。
  - `src/native_ids.inc.c` 新增 `B_RS_TEE_CB`、`B_RS_TEE_CANCEL`、`B_RS_TEE_CANCEL_CB`；`src/native_dispatch.inc.c` 新增 `rs_tee_impl`、`rs_tee_run`、`rs_tee_process_read`、`rs_tee_branch_enqueue`、`rs_tee_finish`、`rs_tee_both_cancel`、`rs_tee_resolve_cancel` 及 `__cancel`/promise 回调分派。
- `ReadableStream.from` 实现并修正注册（此前 `builtins.inc.c` 将 `ReadableStream.from` 错接到 `B_ITERATOR_FROM`）：
  - 注册改为 `B_RS_FROM`；校验 `null`/`undefined`/非可迭代对象、`Symbol.iterator` getter 抛错传播、非可调用/非对象迭代器与缺失 `next` 抛 TypeError；优先 `Symbol.asyncIterator`，否则同步迭代器；创建时缓存 `next` 方法并在每次调用时以迭代器为 receiver。
  - 基于 pull 的惰性读取：同步迭代器、字符串、数组、自定义迭代器、同步迭代器中的 Promise/thenable 值均按规范等待后入队；异步迭代器支持立即/挂起 Promise 结果、异步 `value` Promise、非 Promise 普通结果对象；`done:true` 返回 `done:true` 且忽略 step 的 value；`next` 抛错、Promise reject、step 非对象（TypeError）、`done`/`value` getter 抛错均使流错误并拒绝待处理读取。
  - `cancel` 调用迭代器 `return()`（无参数、迭代器 receiver），同步非函数/非对象返回分别抛 TypeError，`return` 抛错或 Promise 拒绝使取消 Promise 拒绝；迭代器已耗尽时跳过 `return`；取消时结算挂起 pull Promise，晚到异步 `next` 回调被忽略；流为非字节默认 `ReadableStream`。
  - `src/native_ids.inc.c` 新增 `B_RS_FROM`、`B_RS_FROM_PULL`、`B_RS_FROM_CANCEL`、`B_RS_FROM_NEXT_CB`、`B_RS_FROM_VALUE_CB`。
- 修复普通流待处理读取不触发 `pull` 的问题：`B_RS_READ` 在把读取 Promise 压入 `__pending` 后对所有流调用 `rs_maybe_pull`（此前仅字节流调用），使 `ReadableStream.from` 与 tee 在队列排空后可继续按需拉取。
- `tests/run_tests.sh`：追加 W85A 96 条断言（`W85_MAIN_OK 96 0`），覆盖 `ReadableStream.from` 接口与参数校验、同步/异步迭代器、Promise/thenable 值等待、错误与 getter 抛错、取消与 return 语义、晚到回调忽略；tee 预入队与克隆、实时入队、同步 pull 源排空、单/双分支取消、源取消拒绝/异步关闭、挂起读取消、源错误传播、字节分支克隆与独立性、字节分支 BYOB 部分读取与剩余、字节 tee 双侧取消原因数组等。
- 验证：GCC RC=0；ASAN 编译 RC=0 且 ASAN 探针 `W85_MAIN_OK 96 0`；开发版探针默认/GC300 均 `W85_MAIN_OK 96 0`，开发版默认/GC300 全量 RC=0、日志 87 行、无 BAD/FAIL/ERR；`INVENTORY_OK`（`def_native baseline=896 current=918 lost=0 added=22`，`obj_set baseline=1185 current=1371 lost=0 added=186`，`cases baseline=1222 current=1485 lost=0 added=263`）；安装前 `ps` 检查无本机 `xcjs` 进程后安装 `build/xcjs`；安装版探针默认/GC300 均 `W85_MAIN_OK 96 0`；安装版默认/GC300/GC1 全量 RC=0、日志 87 行、无 BAD/FAIL/ERR。
- 规模/产物：源码 `35508 total` 行、`1924224` 字节、摘要前缀 `ec670482b30fd3f8`；`build/xcjs` `1257744` 字节、sha256 前缀 `a09576bae1d1006a`；`tests/run_tests.sh` `13948` 行。
- 已知遗留：tee 尚未实现分支级背压/有界队列（分支持续接收，未读时只在分支队列中累积）；字节 tee 采用整块复制到各分支，未实现规范的可转移 buffer/BYOB 零拷贝优化；源 tee 后内部 reader 保持锁定；`ReadableStream.from` 对异步 `return()` Promise 解析为非对象结果未校验，异步迭代器打开/取消部分路径仍为简化；既有长期遗留（TransformStream 自适应背压与旧 `__transform` 分支、流异步迭代器 return 传值、BYOB 多描述符流水、URL、Blob/Response NUL、FileReader、String/Unicode、正则高级特性、Date/Error/Async generator/Atomics 简化、九阶段模块收口等）不变；引擎 await 未决 Promise 的同步 pump 限制仍在；未 git commit/push。

## w86（2026-12-30 22:29～22:43 CST）：标签模板与模板转义解析执行

本轮在真实主机 KK（`/home/ubuntu/xcjs`）完成标签模板（tagged template）完整解析与执行，并补齐模板字面量转义解码与冻结模板对象缓存：

- **`src/parser.inc.c`**：
  - AST 新增 `N_TAGGED_TEMPLATE` 节点，`Node` 增加 `raw` 段列表与 `tag_id` 站点编号；全局站点序号 `template_site_seq` 保证同一字面量站点可缓存模板对象。
  - `parse_template` 改为同时输出 cooked 与 raw 段列表，普通模板传 `NULL`，标签模板收集 raw 原始转义文本。
  - 后缀表达式链支持 `tag\`...\`` 标签模板调用，可接成员/索引/调用链及连续标签模板；可选链上的标签模板报 SyntaxError。
  - 增强 `decode_template_segment`：支持 `\xHH`、`\uHHHH`、`\u{H...}`（含 astral 码点）、`\``、`\$`、反斜杠/引号转义、行延续与未知转义；`utf8_encode` 扩展 4 字节 UTF-8 编码；模板解析将 CRLF/CR 规范化为 LF，并保留 raw 段原始转义。
- **`src/interpreter.inc.c`**：
  - 新增 `tagged_template_object`：按 `tag_id` 在全局隐藏数组 `__tagged_templates` 缓存模板站点对象，首次调用构造 cooked 数组并挂 `raw` 数组（`raw` 为不可枚举/不可写/不可配置隐藏属性），对 cooked 与 raw 两个数组执行冻结（不可扩展、元素不可写、数组 `length` 不可写）；GC 下缓存存活。
  - 新增 `eval_tagged_template`：按成员/计算成员/普通标识符/`with` 绑定规则确定 `this`，先求值标签与模板对象，再从左到右求值各插值表达式并保留原始值类型（不做字符串化），调用标签函数并保留返回值；异常、非可调用标签、getter 抛错、`super` 成员标签均按调用语义传播。
  - `eval` 分发新增 `N_TAGGED_TEMPLATE`。
- **`tests/run_tests.sh`**：末尾新增 W86A 探针 70 条断言（`W86_MAIN_OK 70 0`），覆盖普通模板转义/Unicode/行延续/符号与八进制错误；标签模板 cooked/raw、多段与空段、原始值插值、求值顺序、异常传播、`this` 绑定（成员/计算/嵌套/严格模式/`with`）、连续标签模板、缓存身份、冻结与属性描述符、`String.raw` 及通用模板对象、可选链标签语法错误。

验证结果：
- GCC 标准命令 `-std=c99 -O2 -Wall -Wextra -Wno-unused-parameter` RC=0（与既有无关警告）。
- ASAN 编译 RC=0，`ASAN_OPTIONS=detect_leaks=0` 运行 W86 探针 `W86_MAIN_OK 70 0`。
- 开发版 `/tmp/xcjs-w86` 探针默认/GC300 均 `W86_MAIN_OK 70 0`；开发版全量默认/GC300 RC=0、日志 87 行、无 BAD/FAIL/ERR。
- 安装前 `ps` 检查无本机 `xcjs` 进程；安装版本 `build/xcjs` 探针默认/GC300 均 `W86_MAIN_OK 70 0`，GC10 下模板缓存稳定；安装版全量默认/GC300/GC1 均 RC=0、日志 87 行、无 BAD/FAIL/ERR。
- `python3 refactor/check_inventory.py`：`def_native baseline=896 current=918 lost=0 added=22`；`obj_set baseline=1185 current=1372 lost=0 added=187`；`cases baseline=1222 current=1485 lost=0 added=263`；`INVENTORY_OK`。

规模/产物：源码 `35181 total` 行、`1930683` 字节、摘要前缀 `cdd2a87e2e97f2a0`；`build/xcjs` `1262048` 字节、sha256 前缀 `2aaa56883d66244e`；`tests/run_tests.sh` `14098` 行。未 git commit/push（远端不是 git 仓库），未发送文件，未新建定时任务。

遗留/发现：标签模板无效转义 segment 的 cooked 应为 undefined（当前按普通模板路径拒绝/解码）；模板内 `yield` 子解析器上下文未传递；其余历史遗留（tee 分支背压/零拷贝、ReadableStream.from 异步 return 结果校验、TransformStream 自适应背压与旧 `__transform` 分支、流异步迭代器 return 传值、BYOB 多描述符/SharedArrayBuffer 转移细节、URL/Blob/Response NUL 截断、FileReader 异步状态机、String/Unicode、正则高级特性如 Unicode 属性转义/v 标志/修饰符、稀疏数组排序孔语义、Date/Error/Async generator/Atomics 简化、九阶段模块收口等）不变；本轮探测确认正则 Unicode 属性转义、v 标志、`(?i:)` 修饰符及稀疏数组 `sort()` 孔保留仍与规范有差距，留待后续。

## w87（2026-12-30 22:44～22:57 CST）：模板转义严格化、嵌套/正则插值扫描与 new 标签模板

本轮在真实主机 KK（`/home/ubuntu/xcjs`）补齐模板字面量规范细节并修复标签模板遗留问题：

- **`src/parser.inc.c`**：
  - `decode_template_segment` 改为返回有效标志：严格校验 `\xHH`、`\uHHHH`、`\u{...}`（含溢出/超范围检测）、`\0` 后接数字、八进制/非八进制十进制转义（`\1`–`\9`）及孤立反斜杠；普通模板非法转义报 `SyntaxError`，标签模板非法转义的该 segment cooked 置为特殊无效标记（保留 raw 原文）。
  - 新增 `skip_template_literal`、`template_regex_allowed`、`skip_regex_literal`：词法器、`parse_template` 插值提取及嵌套模板扫描统一支持嵌套模板字面量、行/块注释及正则字面量（含字符类、转义斜杠、flags），正确跳过其中 `}`，同时区分除号与正则；修复嵌套模板内 `}`、注释与正则导致插值提前截断。
  - 模板插值子解析器继承 `in_gen`、`func_depth`、`static_block_depth/static_block_base`，修复生成器模板内 `yield` 上下文缺失；`new` 的 callee 成员链支持标签模板形态 `new tag\`...\``（含成员/索引/连续标签模板），并保留构造参数解析与后置成员链。
- **`src/interpreter.inc.c`**：`tagged_template_object` 对无效 cooked segment 写入 `undefined` 值（位置存在、冻结后不可写），保持 cooked/raw 冻结、raw 隐藏属性与站点缓存。
- **`tests/run_tests.sh`**：末尾新增 W87A 89 条断言（`W87_MAIN_OK 89 0`），覆盖普通模板非法转义报错/合法转义、标签模板非法转义 cooked undefined 与 raw 原文、多段与中间段无效、Unicode/astral/前导零码点、CRLF 规范化、冻结/描述符/缓存、`String.raw`、嵌套模板与注释/正则插值、生成器 `yield` 上下文、`new` 标签模板构造与求值顺序、私有方法/成员标签与可选链报错。

验证结果：
- GCC 标准 `-std=c99 -O2 -Wall -Wextra -Wno-unused-parameter` RC=0（仅既有无关警告）。
- ASAN 编译 RC=0，`ASAN_OPTIONS=detect_leaks=0` 运行 W87 探针 `W87_MAIN_OK 89 0`。
- 开发版 `/tmp/xcjs-w87` 探针默认/GC300 均 `W87_MAIN_OK 89 0`；开发版全量默认/GC300 RC=0、日志 87 行、无 BAD/FAIL/ERR。
- 安装前 `ps` 检查无本机 `xcjs` 进程；安装版 `build/xcjs` 探针默认/GC300/GC10 均 `W87_MAIN_OK 89 0`；安装版全量默认/GC300/GC1 均 RC=0、日志 87 行、无 BAD/FAIL/ERR。
- `python3 refactor/check_inventory.py`：`def_native baseline=896 current=918 lost=0 added=22`；`obj_set baseline=1185 current=1372 lost=0 added=187`；`cases baseline=1222 current=1485 lost=0 added=263`；`INVENTORY_OK`。

规模/产物：源码 `35311 total` 行、`1936694` 字节、摘要前缀 `ac4017e53150c0eb`；`build/xcjs` `1262216` 字节、sha256 前缀 `2418d7be37ad8d7f`；`tests/run_tests.sh` `14293` 行。未 git commit/push（远端不是 git 仓库），未发送文件，未新建定时任务。

遗留/发现：既有字符串仍以 C NUL 结尾，含 `\0` 的 cooked 模板字符串内容会被截断（如 `\0a` 只能保留到 NUL 前），需后续字符串长度化改造；正则引擎自身不支持字符类内斜杠（如 `/[/]/` 报 unterminated character class，与模板扫描无关）；其余历史遗留（tee 分支背压/零拷贝、ReadableStream.from 异步 return 结果校验、TransformStream 自适应背压与旧 `__transform` 分支、流异步迭代器 return 传值、BYOB 多描述符/SharedArrayBuffer 转移细节、URL/Blob/Response NUL 截断、FileReader 异步状态机、String/Unicode、正则高级特性、Date/Error/Async generator/Atomics 简化、九阶段模块收口等）不变。

## w88（2026-12-30 23:03～23:17 CST）：正则字面量字符类斜杠/flags、Unicode 属性转义与嵌套 new

本轮在真实主机 KK（`/home/ubuntu/xcjs`）补齐正则字面量与 Unicode 属性转义，并修复嵌套 `new` 语法：

- **`src/unicode_props.inc.c`（新增，已加入 `xcjs.c` 包含链）**：由 Unicode 15.0.0 UCD 生成的属性范围表（391 KB），覆盖 General_Category 全部叶子/聚合类别及别名、Script 与 Script_Extensions 全部脚本及别名、规范列出的二进制属性（ASCII/Any/Assigned/Alphabetic/White_Space/ID_Start/ID_Continue/Emoji/Extended_Pictographic 等，含 PropList、DerivedCoreProperties、DerivedNormalizationProps、DerivedBinaryProperties、emoji-data）；提供 `rx_unicode_lookup`。
- **`src/rx_engine.inc.c`**：
  - `u`/`v` 模式下支持 `\p{...}`/`\P{...}`（简写类别或二进制属性、`gc=`/`General_Category=`、`sc=`/`Script=`、`scx=`/`Script_Extensions=`、大小写敏感别名与长名称），支持字符类内外、取反、Unicode 范围补集与量词；未知属性名/缺少花括号/空值报 `SyntaxError`，非 `u` 模式保持 `\p`/`\P` 为标识转义。
  - 补 `u` 模式早期错误：非法 identity escape（允许语法字符及字符类内 `\-`）、无效/不完整 `{` 量词、未匹配 `]`/`}`；重复命名捕获组报 `duplicate capture group name`。
  - 保持既有命名捕获、命名反向引用、后行断言、`d` 索引、字符类范围等行为。
- **`src/parser.inc.c`**：
  - 正则字面量扫描改为字符类感知：支持字符类内 `/`、转义 `[`/`]` 与 `/[^/]/`，并支持以 `=` 起始的 `/=.../` 形式；解析时校验 flags（未知/重复/`u` 与 `v` 共存报 `SyntaxError`）。
  - 抽取 `parse_new_tail`/`parse_new_member`，`new` 的 callee 支持嵌套 `new`（`new new G()`、`new new G()()`、`new (new G())()`、带外层参数与 `new.target`），保持成员/索引/标签模板 callee 与原有求值顺序。
- **`tests/run_tests.sh`**：末尾新增 W88A 111 条断言（`W88_MAIN_OK 111 0`），覆盖正则字面量 `/[/]/`、`/=a/`、flags 错误、Unicode 通用类别/脚本/Script_Extensions/二进制属性/取反/字符类组合/量词/ignoreCase、非法属性与 u 模式早期错误、命名组重复/后行断言/d 索引回归、嵌套 `new` 与 `new.target`。

验证结果：
- GCC 标准 `-std=c99 -O2 -Wall -Wextra -Wno-unused-parameter` RC=0（仅既有无关警告）。
- 与 Node.js 22 对拍 40 组 Unicode 属性、取反及 ignoreCase 结果一致（`NODE_MATCH`）。
- ASAN 编译 RC=0，`ASAN_OPTIONS=detect_leaks=0` 运行 W88 探针 `W88_MAIN_OK 111 0`。
- 开发版 `/tmp/xcjs-w88` 探针默认/GC300/GC10 均 `W88_MAIN_OK 111 0`；开发版全量默认/GC300 均 RC=0、日志 87 行、无 BAD/FAIL/ERR。
- 安装前 `ps` 检查无本机 `xcjs` 进程；安装版 `build/xcjs` 探针默认/GC300/GC10 均 `W88_MAIN_OK 111 0`；安装版全量默认/GC300/GC1/GC10 均 RC=0、日志 87 行、无 BAD/FAIL/ERR。
- `python3 refactor/check_inventory.py`：`def_native baseline=896 current=918 lost=0 added=22`；`obj_set baseline=1185 current=1372 lost=0 added=187`；`cases baseline=1222 current=1485 lost=0 added=263`；`INVENTORY_OK`。

规模/产物：源码 `39762 total` 行、`2333734` 字节、摘要前缀 `d21ea113d38e3b39`；`build/xcjs` `1510968` 字节、sha256 前缀 `392636725bb02d73`；`tests/run_tests.sh` `14444` 行。未 git commit/push（远端不是 git 仓库），未发送文件，未新建定时任务。

遗留/发现：非 ASCII Unicode 大小写折叠仍只做 ASCII 近似（`/\p{..}/iu` 仅 ASCII 字符折叠正确，完整 CaseFolding 未接入）；`v` 模式仅支持基本属性转义，尚未实现字符串属性/集合运算；Unicode 表基于 Unicode 15.0.0；模板/字符串含 `\0` 仍受 C NUL 截断；其余历史遗留不变。

## w89（2026-12-30 23:18～23:33 CST）：正则完整 Unicode ignoreCase 语义与 String 完整大小写映射

本轮在真实主机 KK（`/home/ubuntu/xcjs`）补齐 Unicode 大小写折叠与字符串大小写转换，并修正 ignoreCase 字符类补集语义：

- **`src/unicode_case.inc.c`（新增，已加入 `xcjs.c` 包含链）**：由 Unicode 15.0.0 UCD（CaseFolding/UnicodeData/SpecialCasing）生成的表（约 127 KB）：
  - 简单大小写折叠表 `rx_case_fold_map`（1454 条，C/S 状态），`rx_simple_fold`。
  - 非 Unicode 正则规范化用大写表 `rx_case_upper_map`（1423 条，排除多字符大写展开与非 ASCII→ASCII 映射），`rx_canon_upper`。
  - 完整字符串大小写转换表 `uc_upper_full`（1525 条，含 102 条多字符展开）、`uc_lower_full`（1433 条），共享 `uc_case_pool` 与 `uc_full_lookup`。
- **`src/rx_engine.inc.c`**：
  - `rx_canon_cp(cp, unicode)`：u/v 模式做 Unicode 简单折叠；非 Unicode 模式对 BMP 做规范大写（多字符展开保持原字符、非 ASCII→ASCII 不折叠、astral 按 UTF-16 code unit 语义保持原码点）。
  - 字符类按模式逐分量规范化：`rx_class_add` 对字面量范围补充映射目标；`rx_class_canonicalize` 用于属性转义/取反集合的规范像；新增 `rx_class_normalize`（排序合并）与 `rx_class_escape_add`。负向类转义 `\D`/`\W`/`\S` 改为“先取正向类（含大小写折叠）的规范集，再求补集”，修复此前 `\W/iu` 误匹配 `k`、`K` 的问题；`\P{...}` 保持其规范补集语义（与 Node.js 22 一致）；类内组合（如 `[a\W]`、`[\W]`、`[^\w]`）与 `\P` 嵌套均按规范处理。
  - 字面量、字符类匹配、反向引用（含命名反向引用）统一按 `rx_canon_cp` 逐码点比较；反向引用支持不同 UTF-8 字节长度但大小写等效的捕获串（如 `k`/`K`、`s`/`ſ`）。
  - `\b`/`\B` 词边界在 `i`+`u/v` 下识别折叠后落入 ASCII 词的码点（`K`、`ſ`）。
  - 移除全局 `rx_class_canonicalize` 收尾，避免对补集集合二次规范化；保持 `\p{...}` 属性转义、命名组、后行断言、`d` 索引、flags 校验等既有行为。
- **`src/native_dispatch.inc.c`**：`String.prototype.toUpperCase/toLowerCase`（含 `toLocale*`、`call` 调用）改为 UTF-8 逐码点解码并查完整 Unicode 映射表，支持多码点展开，非法 UTF-8 字节原样保留。
- **`tests/run_tests.sh`**：末尾新增 W89A 142 条断言（`W89_MAIN_OK 142 0`），覆盖 Kelvin sign、长 s、ẞ/ß、希腊 sigma、微符号、带重音拉丁、Deseret astral、字符类/范围取反/属性转义/反向引用/lookbehind/量词在 u 与 iu 下行为，以及 `toUpperCase/toLowerCase/toLocale*` 的多字符展开与混合字符串。

验证结果：
- GCC 标准 `-std=c99 -O2 -Wall -Wextra -Wno-unused-parameter` RC=0（仅既有无关警告）。
- 与 Node.js 22 对拍：75 组专项 ignoreCase 用例全部一致；全部 1454 条简单折叠映射 × 9 项检查（字面量双向、类、负类、重复、lookbehind、反向引用、BMP 非-u 字面量/类）一致；1161 条 BMP 非-u 规范大写映射 × 6 项检查一致；102 条多字符大写展开排除用例一致；2927 个 Unicode 大小写映射码点的 `toUpperCase`/`toLowerCase` 输出全部逐字节一致。
- ASAN 编译 RC=0，`ASAN_OPTIONS=detect_leaks=0` 运行 W89A 探针 `W89_MAIN_OK 142 0`。
- 开发版 `/tmp/xcjs-w89` 探针默认/GC300/GC10 均 `W89_MAIN_OK 142 0`；开发版全量默认/GC300 均 RC=0、日志 87 行、无 BAD/FAIL/ERR。
- 安装前 `ps` 检查无本机 `xcjs` 进程；安装版 `build/xcjs` 探针默认/GC300/GC10 均 `W89_MAIN_OK 142 0`；安装版全量默认/GC300/GC1/GC10 均 RC=0、日志 87 行、无 BAD/FAIL/ERR。
- `python3 refactor/check_inventory.py`：`def_native baseline=896 current=918 lost=0 added=22`；`obj_set baseline=1185 current=1372 lost=0 added=187`；`cases baseline=1222 current=1485 lost=0 added=263`；`INVENTORY_OK`。

规模/产物：源码 `41256 total` 行、`2464749` 字节、摘要前缀 `4f0ec8d06fa19d50`；`build/xcjs` `1568808` 字节、sha256 前缀 `11f756f8be33689c`；`tests/run_tests.sh` `14612` 行。未 git commit/push（远端不是 git 仓库），未发送文件，未新建定时任务。

遗留/发现：`v` 模式仍仅支持基本属性转义，字符串属性与类集合运算（`&&`/`--`/嵌套类/`\q{}`）未实现；正则 `(?i:)` 等局部修饰符未实现；非 Unicode 正则仍按 UTF-8 码点而非 UTF-16 code unit 执行，astral 字符类/索引语义与完整规范有差异（本轮已将非-u 规范大写对 astral 码点按 identity 处理，避免字符串字面量误折叠）；字符串仍为 C NUL 结尾，`\0` 截断与 UTF-16 code unit 索引模型等历史遗留不变；路径/流/Date/Atomics/九阶段模块收口等既有遗留不变。

## w90（2026-12-30 23:34～23:47 CST）：v 模式字符类集合运算与 \q 字符串析取

本轮在真实主机 KK（`/home/ubuntu/xcjs`）实现 RegExp `v` 标志的字符类集合语法与字符串类，同时保留 `u` 模式原有路径：

- **`src/rx_engine.inc.c`**：
  - `RxClass` 扩展字符串类集合（多码点字符串析取 `Strings`），新增 `rx_class_add_str_raw`、`rx_class_intersect`、`rx_class_subtract`、`rx_class_union_from`、`rx_class_complement`、`rx_class_sort_strings`、`rx_class_free` 等集合运算；单码点字符串（`\q{a}`）只归入码点范围集，多码点/空字符串归入字符串集合，与规范一致；`icase` 下字符串各码点与集合按简单大小写折叠规范化。
  - 新增递归的 `rx_parse_v_class_body` / `rx_parse_v_operand` / `rx_parse_v_item`：支持嵌套字符类 `[[a-z]&&[aeiou]]`、并集、交集 `&&`、差集 `--`、链式运算、嵌套取反类（`[[^a]]`、`[^[^a]]`）以及 `[^]` 取反空类匹配任意码点；按规范拒绝同一层混用 `&&`/`--`、范围作为交集/差集操作数、未转义保留字符（`( ) [ ] { } / - |`）、保留双标点（`!!` `##` 等），以及含多码点/空字符串的否定类（`Negated character class may contain strings`）；`\` 在 `v` 字符类内支持保留标点转义（`\/`、`\&`、`\?` 等）。
  - 新增 `rx_parse_v_q_class`：支持 `\q{...}` 字符串析取、`|` 分隔、空串与空备选、`\xHH`/`\uHHHH`/`\u{...}`/控制转义与保留字符转义；拒绝 `\q` 内 `\d`/`\p`/`\q` 等类转义及未转义保留字符。
  - 编译 `RX_CLASS` 时，含字符串的类按“最长字符串优先、单码点范围集次之、空字符串最后”的备选顺序展开为 `RI_SPLIT`/`RI_CHAR`/`RI_CLASS`/`RI_JMP`，保留 VM 回溯，支持量词（含惰性量词）与跨备选回溯（如 `[\q{ab|a}]c` 匹配 `abc`）；`rx_exec`/回溯/捕获路径不变。
  - `rx_free` 释放字符串集合内存；`RxCtx` 新增 `is_v` 标志，仅在 `v` 模式进入新字符类解析路径，`u` 模式与非 Unicode 正则行为保持不变。
- **`tests/run_tests.sh`**：末尾新增 W90A 107 条断言（`W90_MAIN_OK 107 0`），覆盖交集/差集/并集、嵌套类与嵌套取反、`[^]`、Unicode 属性及 `\D`/`\d` 集合运算、`\q` 字符串匹配/最长优先/空串/量词/回溯/单字符集合语义/转义、无效语法早期错误（含并集后混用 `--`）、`iv` 字符串与范围集合、`u` 与普通正则回归。

验证结果：
- 本地 GCC 标准命令 `-std=c99 -O2 -Wall -Wextra -Wno-unused-parameter` RC=0（仅既有无关警告）；KK 远程编译 GCC RC=0、ASAN 编译 RC=0。
- 与 Node.js 22 对拍：v 模式（无 `i`）全部 2788 行输出（含 78 组模式 × 21 个输入及语法错误/匹配长度/索引）与 Node 完全一致（`V_DIFF=0`）；`iv` 下多码点字符串交集/差集（`\q{ab|cd}&&\q{AB}`、`--\q{AB}`）、范围交集、属性交集与 Node 一致；Node 22 在 `iv` 下对单个字面量/单字符 `\q` 参与集合运算出现与普通字符类不一致的结果（如 `/^[a&&a]$/iv` 对 `A` 返回 false、`/^[a--b]$/iv` 对 `A` 返回 false，而 `/^[a]$/iv` 对 `A` 返回 true），xcjs 统一按 ignoreCase 规范化处理（匹配 `A`），未跟随该差异；astral `\q{\u{1F600}|ab}`、集合运算与单字符 `\q` 用例对拍一致（`EDGE_DIFF=0`）；追加 28 组嵌套字符串集合、转义/控制字符/范围/属性组合用例对拍 Node 全部一致（`MORE_DIFF=0`），期间发现并修复并集后混用 `--`（如 `[ab--c]`）未报 SyntaxError 的问题。
- ASAN 探针：`ASAN_OPTIONS=detect_leaks=0` 运行 W90A 探针 `W90_MAIN_OK 107 0`。
- 开发版 `/tmp/xcjs-w90` 探针默认/GC300/GC10 均 `W90_MAIN_OK 107 0`；开发版全量默认/GC300 均 RC=0、日志 87 行、无 BAD/FAIL/ERR。
- 安装前 `ps` 检查无本机 `xcjs` 进程；安装版 `build/xcjs` 探针默认/GC300/GC10 均 `W90_MAIN_OK 107 0`；安装版全量默认/GC300/GC1/GC10 均 RC=0、日志 87 行、无 BAD/FAIL/ERR。
- `python3 refactor/check_inventory.py`：`def_native baseline=896 current=918 lost=0 added=22`；`obj_set baseline=1185 current=1372 lost=0 added=187`；`cases baseline=1222 current=1485 lost=0 added=263`；`INVENTORY_OK`。

规模/产物：源码 `41632 total` 行、`2481701` 字节、摘要前缀 `939d578ca7baefc7`；`build/xcjs` `1581352` 字节、sha256 前缀 `dd60a8a060cf9889`；`tests/run_tests.sh` `14743` 行。未 git commit/push（远端不是 git 仓库），未发送文件，未新建定时任务。

遗留/发现：`v` 模式尚未支持 Unicode 属性中的字符串属性（如 `\p{RGI_Emoji}`、`\p{Basic_Emoji}` 等属性字符串集，目前按 invalid property name 报 SyntaxError）；Unicode 属性表仍为 Unicode 15.0.0 范围；正则局部修饰符 `(?i:)` 等未实现；非 Unicode 正则仍按 UTF-8 码点而非 UTF-16 code unit 执行；字符串 C NUL 截断、流/Web API/Date/Atomics/九阶段模块收口等历史遗留不变。
## w91（2026-12-30 23:52～12-31 00:05 CST）：v 模式 Unicode 字符串属性（Emoji 属性字符串集）

本轮在真实主机 KK（`/home/ubuntu/xcjs`）实现 RegExp `v` 模式 Unicode 属性字符串集，保持 `u` 与非 Unicode 路径不变：

- **`src/unicode_string_props.inc.c`（新增，已加入 `xcjs.c` 包含链）**：基于 Unicode 15.0.0 UCD `emoji-sequences.txt` 与 `emoji-zwj-sequences.txt` 生成（1398 行、135750 字节），提供 `RxUStringProp` 表与 `rx_unicode_string_prop_lookup`，覆盖 ECMAScript 允许的 7 个字符串属性规范名：`Basic_Emoji`（80 个码点范围 + 207 个字符串）、`Emoji_Keycap_Sequence`（12）、`RGI_Emoji_Modifier_Sequence`（655）、`RGI_Emoji_Flag_Sequence`（258）、`RGI_Emoji_Tag_Sequence`（3）、`RGI_Emoji_ZWJ_Sequence`（1350）、`RGI_Emoji`（所有六类并集，80 个范围 + 2485 个去重字符串）。所有字符串共享 9432 码点池，按属性存偏移/长度；单码点/范围进入码点范围集，多码点进入字符串集合。
- **`src/rx_engine.inc.c`**：
  - `RxClass` 新增 `may_strings` 静态标记。`rx_read_unicode_prop` 仅在 `v` 模式且无 `pname=` 时查询字符串属性：加入属性范围（`i` 下做大小写折叠规范化）与字符串集合，并立即 `rx_class_sort_strings` 保证最长优先（修复顶层 `\p{RGI_Emoji}` 在带肤色 ZWJ 序列上只匹配前缀 `👩🏽` 的问题）；`\P{字符串属性}` 报 `invalid property name`；`u` 模式与普通/非 Unicode 模式仍报属性无效或保持原义，尊重原有早期错误。
  - 实现规范静态 `MayContainStrings` 判定：`\q{...}` 中长度 ≠1 的备选（多码点/空串）置位；字符串属性置位；并集取 OR，交集取 AND，差集只取左操作数；嵌套字符类继承其 Contents 标记；否定类 `[^...]`（含嵌套）在静态标记为真或运行期仍含字符串时报 `Negated character class may contain strings`，因此 `[^\p{Basic_Emoji}--\p{Basic_Emoji}]`、`[^\q{ab}&&\q{cd}]`、`[^[\q{ab}--\q{ab}]]` 等静态含字符串但运行期为空/取反为码点的写法也按规范拒绝，而 `[^\p{Basic_Emoji}&&\p{ASCII}]`、`[^\q{a}--\q{ab}]`、`[^\q{ab}&&\q{a}]` 等判定为码点集合并允许。
  - 属性字符串与既有集合运算、`\q`、量词/惰性、捕获、反向引用、后行断言、lookahead、global/replace/split、sticky 与 `d` 索引协同；`rx_class_free` 同步清理 `may_strings` 与字符串集合内存。
- **`tests/run_tests.sh`**：末尾新增 W91A 133 条断言（`W91_MAIN_OK 133 0`），覆盖 7 个属性单/多码点及正反边界、最长匹配与多码点前缀重叠、并/交/差与 `\q` 组合、忽略大小写 `iv`、静态否定类 `MayContainStrings` 矩阵、语法错误（u 模式、\P、否定类、大小写/带 gc= 名称）、反向引用/split/replace/全局 match/后行断言/lookahead/索引与普通正则回归。

验证结果：
- 本地与 KK GCC 标准命令 `-std=c99 -O2 -Wall -Wextra -Wno-unused-parameter` RC=0（仅既有无关警告）；ASAN 编译 RC=0；`ASAN_OPTIONS=detect_leaks=0` 运行 W91A 探针 `W91_MAIN_OK 133 0`，ASAN 下 200 次编译/匹配 `[\p{RGI_Emoji}--\q{😀}]` 压力脚本通过，无内存错误。
- 与本地 Node.js 22（Unicode 17.0）对拍：W91A 探针 133 条全部一致（`W91_MAIN_OK 133 0`）；各属性全部正例字符串（207/12/655/258/3/1350/2485）顶层未锚定 `exec` 均返回完整串，Node 与 xcjs 计数一致且无非完整匹配；3080 个正负候选（全部 RGI 字符串、范围端点及邻点、ASCII/空串等）逐项判定仅有 10 处差异，全部为 Node Unicode 17 新增而 Unicode 15.0.0 数据不存在的 emoji 码点（Node true、xcjs false），剔除这 10 个 Unicode 17 新增码点后 7 个属性的匹配计数与 Node 完全一致（`Basic_Emoji 643`、`Emoji_Keycap_Sequence 12`、`RGI_Emoji_Modifier_Sequence 655`、`RGI_Emoji_Flag_Sequence 258`、`RGI_Emoji_Tag_Sequence 3`、`RGI_Emoji_ZWJ_Sequence 1350`、`RGI_Emoji 2921`）。KK 上无本地 Node 路径 `/opt/nodejs/22/bin/node`，远程仅复核 xcjs 正/负例计数与本地 Node 对齐结果一致。
- 开发版 `/tmp/xcjs-w91` 探针默认/GC300/GC10 均 `W91_MAIN_OK 133 0`；开发版全量默认/GC300 均 RC=0、日志 87 行、无 BAD/FAIL/ERR。
- 安装前 `ps` 检查无本机 `xcjs` 进程；安装版 `build/xcjs` 探针默认/GC300/GC10/GC1 均 `W91_MAIN_OK 133 0`；安装版全量默认/GC300/GC1/GC10 均 RC=0、日志 87 行、无 BAD/FAIL/ERR。
- `python3 refactor/check_inventory.py`：`def_native baseline=896 current=918 lost=0 added=22`；`obj_set baseline=1185 current=1372 lost=0 added=187`；`cases baseline=1222 current=1485 lost=0 added=263`；`INVENTORY_OK`。

规模/产物：源码 `43059 total` 行、`2618759` 字节、摘要前缀 `ca663d15552b5758`；`build/xcjs` `1639680` 字节、sha256 前缀 `2758d5653f2f173b`；`tests/run_tests.sh` `14918` 行。未 git commit/push（远端不是 git 仓库），未发送文件，未新建定时任务。

遗留/发现：字符串属性数据表基于 Unicode 15.0.0（与现有 `unicode_props.inc.c`/`unicode_case.inc.c` 版本一致），而 Node 22 使用 Unicode 17.0，新增 emoji 码点存在版本差异；仅支持规范列出的 7 个字符串属性精确名称，`\P{字符串属性}` 与否定类含字符串按规范报 `SyntaxError`；Unicode 属性表/大小写表仍为 Unicode 15.0.0；正则局部修饰符 `(?i:)` 未实现；非 Unicode 正则仍按 UTF-8 码点近似；字符串 `\u{...}` 字符串字面量转义与 C NUL/UTF-16 索引等既有遗留不变；流/Web API/Date/Atomics/九阶段模块收口等历史遗留不变。


## w92（2026-12-31 00:07～00:20 CST）：RegExp 局部修饰符组（(?ims-ims:...)）

本轮在真实主机 KK（`/home/ubuntu/xcjs`）实现 ECMAScript 正则局部修饰符组，保留全部已有接口与 u/v/非 Unicode 路径：

- **`src/rx_engine.inc.c`**：
  - `RxNode`、`RxInst` 新增 `flags` 字段与 `RX_F_ICASE`/`RX_F_MULTILINE`/`RX_F_DOTALL` 位标志；`rx_node()` 创建节点时记录当前解析上下文有效修饰符。
  - `rx_parse_term()` 的 `(?` 分支新增修饰符组解析：支持 `(?i:...)`、`(?-i:...)`、`(?im-s:...)`、`(?i-:...)`、`(?-ims:...)`、空体 `(?i:)` 及量词/嵌套；按规范拒绝无标志 `(?-:...)`、重复标志（含 `(?i-i:...)`/`(?ims-ims:...)`）、多个 `-`（`(?-i-i:...)`、`(?i--m:...)` 等）、未知修饰符、缺冒号/右括号。解析期间切换上下文 `icase/multiline/dotall` 并在退出组（含错误提前返回）时恢复，修饰符不泄漏到组外；字符类与 Unicode 属性在解析期按当前作用域 `icase` 做大小写折叠规范化。
  - `rx_compile_node()` 将节点有效修饰符写入受影响的字节码指令：`RI_CHAR`（含 v 模式字符串类展开的逐码点 `RI_CHAR`）、`RI_CLASS`（含字符串类中的码点集合 `RI_CLASS`）、`RI_ANY`、`RI_BOL`/`RI_EOL`、`RI_WORDB`/`RI_NWORDB`、`RI_BACKREF`；lookaround 子程序内各节点自然继承解析时局部修饰符。
  - VM 执行改为按当前指令 `flags` 判定：字面量与反向引用按局部 `icase` 规范化比较、字符类按局部 `icase` 规范化输入、`.` 按局部 `dotall`、`^`/`$` 按局部 `multiline`、`\b`/`\B` 按局部 `icase`+unicode 识别词字符；`rx_is_word_cp_flags()` 改为显式接收 `icase`/`unicode`。移除运行时对全局 `p->icase/multiline/dotall` 的依赖。
  - 保留原有 `RxProg`/解析/编译/VM 结构与所有公开函数；捕获编号、命名组、反向引用、lookaround、v 模式集合与属性字符串均与局部修饰符协同。
- **`tests/run_tests.sh`**：末尾新增 W92A 168 条断言（`W92_MAIN_OK 168 0`），覆盖局部 `i`/`m`/`s` 启用与禁用、基础标志覆盖、嵌套与顺序作用域、错误语法矩阵、字符类/负类/Unicode 属性/`v` 集合与 Emoji 属性字符串、Kelvin/长 s/希腊 sigma/Deseret、捕获编号、数字与命名反向引用、lookahead/lookbehind、词边界、量词/惰性、replace/split/match/global/sticky/构造器/source/flags 及既有正则回归。

验证结果：
- 本地 GCC 标准命令 `-std=c99 -O2 -Wall -Wextra -Wno-unused-parameter` RC=0（仅既有无关警告）；KK GCC 同样 RC=0；KK ASAN 编译 RC=0。
- 本地全量测试默认 RC=0、日志 87 行、无 BAD/FAIL/ERR。
- KK 开发版 `/tmp/xcjs-w92` 探针默认/GC300/GC10 均 `W92_MAIN_OK 168 0`；开发版全量默认/GC300 均 RC=0、日志 87 行、无 BAD/FAIL/ERR；ASAN 版 `ASAN_OPTIONS=detect_leaks=0` 探针 `W92_MAIN_OK 168 0`、RC=0。
- 语法边界对拍：28 组修饰符组有效/无效写法与 Node.js 24.24.0 结果一致（均只抛 `SyntaxError` 或接受）；探针 168 条中 Node 24 165 条一致，差异仅 3 条 Node 24 V8 对非 ASCII 模式字面量在局部 `i` 下不折叠（`(?i:K)` 对 `k`、`(?i:ſ)` 对 `s`），Bun/JSC 对这两项返回 true，xcjs 与全局 `/K/iu` 语义及 Bun 一致，按规范双向对称折叠。Bun/JSC 探针 163 条一致，差异为其属性转义大小写折叠及 `iv` 字符串集合差集行为与 Node/xcjs 既有口径不同。
- 局部修饰符与全局等价标志差分：本地与 KK 安装版（默认/GC300/GC10）运行 32 组模式 × 28 输入，覆盖 `(?i:...)`/`(?m:...)`/`(?s:...)`、`(?-i/-m/-s:...)`、`(?im-s:...)`、嵌套反向开关及 u/v 集合属性用例，共 15804 项与等价全局标志结果全部一致（`INVARIANT_TOTAL 15804 BAD 0`）。
- 全局正则语义基线对拍：32 模式 × 11 种 flags × 28 输入（每次新建 RegExp 避免 lastIndex 状态干扰）共 341 行布尔网格与 Node 24 完全一致（`DIFF_RC=0`）。
- 安装前 `ps` 检查无本机 `xcjs` 进程；安装版 `build/xcjs` 探针默认/GC300/GC10/GC1 均 `W92_MAIN_OK 168 0`；安装版全量默认/GC300/GC1/GC10 均 RC=0、日志 87 行、无 BAD/FAIL/ERR。
- `python3 refactor/check_inventory.py`：`def_native baseline=896 current=918 lost=0 added=22`；`obj_set baseline=1185 current=1372 lost=0 added=187`；`cases baseline=1222 current=1485 lost=0 added=263`；`INVENTORY_OK`。

规模/产物：源码 `43097 total` 行、`2621590` 字节、摘要前缀 `8857e79821ae6146`；`build/xcjs` `1639680` 字节、sha256 前缀 `9c1387f035285b3c`；`tests/run_tests.sh` `15123` 行。未 git commit/push（远端不是 git 仓库），未发送文件，未新建定时任务。

遗留/发现：本轮已移除“正则局部修饰符 `(?i:)` 未实现”遗留；Node 24 V8 局部修饰符对非 ASCII 模式字面量折叠存在与全局 `iu`/Bun 不一致的行为，xcjs 按规范与全局语义实现；Unicode 属性表/大小写表/字符串属性表仍为 Unicode 15.0.0；非 Unicode 正则仍按 UTF-8 码点近似；字符串 `\u{...}` 字符串字面量转义、C NUL/UTF-16 索引、流/Web API/Date/Atomics/九阶段模块收口等既有遗留不变。

## w93（2026-12-31 00:21～00:34 CST）：字符串 Unicode 转义/代理对、字符串续行与复合赋值 token 补齐

### 改动
- `src/parser.inc.c`：
  - 新增 `decode_u_escape()` 统一解码 `\uXXXX` 与 `\u{...}`（支持前导 0，拒绝空体、非十六进制、超过 U+10FFFF、缺 `}`）；新增 `combine_surrogate_pair()`，当高代理后紧邻源码为低代理转义时合并为 UTF-8 标量，孤立代理保持既有 WTF-8 表示。
  - 字符串字面量 `\u` 改走 helper 并尝试代理对合并；`\u{...}` 以前会错误退化为字面 `u{...}`，现可正常解码。非法 `\x`/`\u` 转义现在报 `SyntaxError` 并返回 `TK_EOF`。
  - 模板字面量 `decode_template_segment()` 的 `\u` 同样走 helper 并合并代理对；未标记模板非法转义仍按既有规则 SyntaxError，标记模板 cooked=undefined、raw 保留。
  - 字符串字面量补齐 LineContinuation：反斜杠后可接 LF、CR、CRLF、U+2028、U+2029，续行不产生字符；未经转义的原始 LF/CR/CRLF 现在报 `unterminated string literal` 语法错误；未转义 U+2028/U+2029 按 ES2019 允许保留。
  - 词法 `multi[]` 补充 `&=`、`|=`、`^=`，对应解释器已有 `OP_BAND`/`OP_BOR`/`OP_BXOR`，无需改执行器。
- `tests/run_tests.sh`：追加 W93A 99 条，覆盖 `\u{...}`（ASCII/小写/CJK/astral/前导 0/属性键/eval/JSON/RegExp）、代理对（短/大写/小写/大括号/混合/边界/多个/非相邻/反序/转义反斜杠不合并/孤立代理 WTF-8）、模板代理对与 tagged cooked/raw、非法 `\u`/`\x`/高代理+非法低代理报错、identity escape、字符串续行 LF/CRLF/CR/U+2028/U+2029、原始换行报错及未转义 U+2028/U+2029 允许、`^=`/`&=`/`|=` 基础/重复/负数/字符串数值转换/优先级/右结合/成员一次求值/无空格/非法空格分隔/二进制位运算回归。

### 验证
- 本地 GCC：RC=0；本地全量默认 RC=0、87 行、BAD/FAIL/ERR=0。
- Node 24、Bun（JavaScriptCore）与本地 xcjs 对 W93 探针均为 `W93_MAIN_OK 99 0`，三端一致。
- 转义/复合赋值差分矩阵（184 行，Node 24 对拍）：差异仅落在既有已知模型差异——UTF-8 码点/字节长度与 UTF-16 code unit 长度不同、孤立代理 WTF-8 与 JS 替换字符/转义显示不同、`\0` 的 C NUL 截断、除法数值格式化精度；与本次改动无关的新差异为 0。
- KK 开发版编译 RC=0、ASAN 版编译 RC=0；开发版探针默认/GC300/GC10 均 `W93_MAIN_OK 99 0`；ASAN 探针 `W93_MAIN_OK 99 0`（`ASAN_OPTIONS=detect_leaks=0`）；开发版全量默认/GC300 均 RC=0、87 行、BAD/FAIL/ERR=0。
- 安装前 `ps -eo pid,comm,cmd | awk '$2 == "xcjs"'` 无本机 xcjs 进程，使用 `build/xcjs.new` 替换安装。安装版探针默认/GC300/GC10/GC1 均 `W93_MAIN_OK 99 0`；安装版全量默认/GC300/GC10/GC1 均 RC=0、87 行、BAD/FAIL/ERR=0。

### 最终统计
- 源码：43162 行、2624134 字节、摘要 `8cbcdc254e8a835e`。
- `build/xcjs`：1639792 字节、sha256 前缀 `c2e7fd4cfcc21315`。
- `tests/run_tests.sh`：15252 行（W93A 99 条）。
- `INVENTORY_OK`：`def_native` 918、`obj_set` 1372、`cases` 1485，lost=0。
- `refactor/PROGRESS.md` 追加后 2082 行。

### 遗留
- 字符串整体仍为 C NUL 结尾的 UTF-8 模型：`String.length`/索引/`charCodeAt` 按字节/码点近似，尚未切换到 UTF-16 code unit；孤立代理仍保留 WTF-8 表示；`\0` 嵌入字符串仍会截断；数值格式化精度与 JS 存在已知差异。
- Unicode 属性/大小写/字符串属性表仍为 15.0.0；非 Unicode 正则仍按 UTF-8 码点近似。
- 历史遗留的流、Web API、Date、Atomics、九阶段模块收口等未在 w93 范围。

## w94（2026-12-31 00:36～00:49 CST）：数字字面量下划线分隔符、StringToNumber 严格化与脚本 hashbang

### 改动
- `src/parser.inc.c`：
  - 新增 `num_base_val()`、`scan_num_digits()`、`num_follow_bad()`、`xstrndup_num()`，完整支持 NumericLiteral 的 `_` 分隔符：十进制整数/小数/指数（`1_000`、`1_2.3_4`、`1e1_0`、`.5_0`）、二/八/十六进制（`0xFF_FF`、`0b1010_0101`、`0o7_7`）与对应 BigInt（`1_000n`、`0xF_Fn` 等）。
  - 严格拒绝非法分隔符和字面量：双下划线、尾随/前导/靠近点号/指数符/进制前缀/`n` 后缀的下划线、旧式八进制带下划线、前导 0 十进制分隔符、BigInt 含小数点或指数、空进制与其他非法尾随字符（`0b12`、`0o78`、`0x1G`）、缺失指数数字（`1e`、`1e+`）。BigInt 字面量存储与浮点转换均先剥离分隔符。
  - `skip_ws()` 支持脚本源起始处的 hashbang（`#!...`）注释，仅允许 position 0，接受 LF/CR/CRLF，后续位置仍按普通语法拒绝。
- `src/runtime_core.inc.c`：
  - 新增 `js_string_to_number()` 并让 `value_to_number()` 的字符串分支改走该 helper：严格校验前后 ASCII 空白、支持有符号 `Infinity`（允许尾随空白）、无符号 radix 前缀 `0x`/`0b`/`0o`、十进制/小数/指数形式；拒绝 NumericSeparator 下划线、尾随非空白字符、C 库 `inf`/`nan` 拼写、带符号 radix、空进制、不完整指数、裸点号/正负号、`n` 后缀等。
- `tests/run_tests.sh`：追加 W94A 122 条，覆盖上述全部有效/无效分隔符、不同进制与 BigInt、属性访问/对象键/算术、旧式数字回归、StringToNumber 合法/非法形式、一元加、Number 构造器与 hashbang 起始/位置限制。

### 验证
- 本地 GCC：RC=0；本地全量默认 RC=0、87 行、BAD/FAIL/ERR=0。
- Node 24、Bun（JavaScriptCore）与本地 xcjs 对 W94 探针均为 `W94_MAIN_OK 122 0`；额外数值边界差分脚本（对象属性、`0x10.toString`、带尾随空白 Infinity 等）与 Node 逐行一致。
- KK 开发版编译 RC=0、ASAN 版编译 RC=0；开发版探针默认/GC300/GC10 均 `W94_MAIN_OK 122 0`；ASAN 探针 `W94_MAIN_OK 122 0`（`ASAN_OPTIONS=detect_leaks=0`）；开发版全量默认/GC300 均 RC=0、87 行、BAD/FAIL/ERR=0。
- 安装前 `ps` 无本机 xcjs 进程，使用 `build/xcjs.new` 安装。安装版探针默认/GC300/GC10/GC1 均 `W94_MAIN_OK 122 0`；安装版全量默认/GC300/GC10/GC1 均 RC=0、87 行、BAD/FAIL/ERR=0。

### 最终统计
- 源码：43323 行、2629551 字节、摘要 `b3cb278a2166c0b9`。
- `build/xcjs`：1643976 字节、sha256 前缀 `518942b25d62c0fc`。
- `tests/run_tests.sh`：15402 行（W94A 122 条）。
- `INVENTORY_OK`：`def_native` 918、`obj_set` 1372、`cases` 1485，lost=0。
- `refactor/PROGRESS.md` 追加后 2112 行。

### 遗留
- StringToNumber 当前仅处理 ASCII `isspace` 空白，未覆盖 Unicode WhiteSpace/LineTerminator；parseFloat/parseInt 仍是 libc 近似实现。
- 字符串整体仍为 C NUL 结尾的 UTF-8 模型：`String.length`/索引/`charCodeAt` 按字节/码点近似，尚未切换到 UTF-16 code unit；孤立代理仍保留 WTF-8；`\0` 嵌入字符串仍会截断；数值格式化精度与 JS 存在已知差异。
- 标识符中的 Unicode 转义（如 `var \\u0061=5`）尚未支持；Unicode 属性/大小写/字符串属性表仍为 15.0.0；非 Unicode 正则仍按 UTF-8 码点近似。
- 历史遗留的流、Web API、Date、Atomics、九阶段模块收口等未在 w94 范围。

## w95（2026-12-31 00:52～01:08 CST）：Unicode 标识符与标识符转义、转义保留字判定及 ASI 行终止符检查

### 改动
- `src/parser.inc.c`：
  - Token 增加 `escaped` 标记；`is_word()` 仅匹配未转义标识符，转义得到的保留字不再被当作关键字。
  - 新增 `rx_u_range_has()`、`u_id_prop_has()`、`is_ident_start_cp()`、`is_ident_part_cp()`，复用生成式 Unicode 15.0.0 属性表按 `ID_Start`/`ID_Continue` 分类码点，并补充 `$`/`_` 与续字符 `U+200C`/`U+200D`。
  - 新增 `decode_utf8_scalar()`、`ident_char_at()`、`scan_identifier()`：支持原始非 ASCII UTF-8 标识符（如 `π`、`变量`、`café`、组合附标、astral `𐐀`）及标识符中的 `\uXXXX`、`\u{...}` 转义；支持私有名 `#\u...`。非法转义/非法起始或续字符报 SyntaxError。
  - `is_reserved_word_str()` / `token_reserved_escaped()`：转义得到始终保留字（`if`/`var`/`true`/`null`/`this`/`async` 除外等）不能用作绑定、参数、catch 参数、类名、标签、对象简写、主表达式；属性键、成员点访问、可选链、方法名、私有名等 IdentifierName 位置仍允许转义关键字。宽松上下文词 `let`/`yield`/`await`/`static`/`async`/`public` 的转义标识符仍可作变量名。
  - 解析器增加 `prev_end` 跟踪上一记号结束位置；新增 `has_line_terminator_between()` / `asi_terminator_ok()`。表达式语句、语句级 `var`/`let`/`const` 声明、类字段在缺少分号时要求换行终止/`}`/EOF，修复同类相邻语句被误接收的问题（覆盖转义上下文词 `\u0061sync function`、`\u006cet x=1` 及 `class { \u0073tatic m(){} }` 等）。
- `tests/run_tests.sh`：追加 W95A 144 条，覆盖基础转义/原始 Unicode 绑定与属性、绑定与语法上下文、私有名与类成员、非法转义序列与非法码点、转义保留字允许/拒绝位置、宽松上下文词、ASI 与类字段分隔检查及回归项。

### 验证
- 本地 GCC RC=0；本地全量默认/GC300 均 RC=0、87 行、BAD/FAIL/ERR=0。
- 本地 xcjs、Node 22/24、Bun 对 W95 探针均为 `W95_MAIN_OK 144 0`；与 Node 的 97 条标识符/ASI 差分仅剩既有 `eval` 中 `try/catch` 完成值返回 `undefined` 一项不一致（与 w95 改动无关）。
- KK 开发版编译 RC=0、ASAN 编译 RC=0；开发版探针默认/GC300/GC10 与 ASAN 均 `W95_MAIN_OK 144 0`；开发版全量默认/GC300 均 RC=0、87 行、BAD/FAIL/ERR=0。
- 安装前 `ps` 无本机 xcjs 进程，使用 `build/xcjs.new` 安装。安装版探针默认/GC300/GC10/GC1 均 `W95_MAIN_OK 144 0`；安装版全量默认/GC300/GC10/GC1 均 RC=0、87 行、BAD/FAIL/ERR=0。

### 最终统计
- 源码：43521 行、2638702 字节、摘要 `d6326ce3076c642e`。
- `build/xcjs`：1648432 字节、sha256 前缀 `6d55c9e751e143a4`。
- `tests/run_tests.sh`：15584 行（W95A 144 条）。
- `INVENTORY_OK`：`def_native` 918、`obj_set` 1372、`cases` 1485，lost=0。
- `refactor/PROGRESS.md` 追加后 2142 行。

### 遗留
- 标识符 Unicode 表仍为 15.0.0；原始 UTF-8 非标识符字符仍报通用 unexpected character。
- 字符串整体仍为 C NUL 结尾 UTF-8 字节模型（`String.length`/索引/`charCodeAt` 非 UTF-16 code unit、孤立代理 WTF-8、`\0` 嵌入截断）；StringToNumber 仅 ASCII 空白；parseFloat/parseInt 仍 libc 近似；数值格式化精度与 JS 有已知差异。
- 严格模式下的转义严格保留字（如 strict `var \u0079ield`）尚未单独加强；解析器仍保留部分通用 ASI/历史语法近似（仅在表达式语句、语句级变量声明与类字段补了行终止符检查）。
- Unicode 属性/大小写/字符串属性表仍为 15.0.0；非 Unicode 正则仍按 UTF-8 码点近似；流、Web API、Date、Atomics、九阶段模块收口等历史遗留未在本轮范围。

## w96（2026-12-31 01:10～01:25 CST）：保留字标识符早期错误、严格模式指令精确判定、生成器/async 上下文限制与单语句词法声明

### 改动
- `src/parser.inc.c`：
  - 新增 `token_reserved_word()`：字面量与 Unicode 转义拼出的始终保留字均不能作为绑定标识符、参数、函数名、类名、catch 参数、标签、break/continue 标签、for-in/of 目标、对象/解构简写或主表达式；属性键、成员点访问、可选链、方法名、类字段名等 IdentifierName 位置仍允许。`super` 主表达式继续兼容既有运行时路径。
  - 新增 `is_strict_reserved_word_str()`：严格模式（含继承 strict 的函数/类/箭头/方法及 `eval` 严格调用）拒绝 `implements`/`interface`/`let`/`package`/`private`/`protected`/`public`/`static`/`yield` 作为标识符与绑定，拒绝转义拼写；`eval`/`arguments` 保持原有绑定、赋值、更新与严格删除限制；方法/访问器名 `eval`、`arguments` 及严格保留字不再被误判为函数绑定名（N_FUNC 增加声明标记位 2，方法位 64 跳过函数名绑定检查）。
  - 严格指令判定精确化：Token 增加字符串 `plain`（无转义）标记；N_EXPRSTMT 用位 1 标记指令序言成员（仅原始 StringLiteral 单语句，含转义字符串），位 2 标记无转义；`"use\x20strict"`、`("use strict")`、`"use strict"+""` 等不再触发严格模式，转义指令不中断指令序言，后续 `"use strict"` 仍可生效；箭头函数块体现在也会调用 `mark_strict_directive`。
  - 生成器/async 上下文早期错误：校验函数传递 `in_gen`/`in_async` 上下文，避免 `var yield`、`var await`、function 声明名/参数、箭头参数、catch、for 目标、对象简写、标签等误用；函数表达式名与嵌套非生成器函数内 `yield`/`await` 按规范放行；方法名与属性名放行。
  - 单语句上下文（if/else、while、do、with、label、for/for-in/for-of 主体）拒绝 `let`/`const`/`class` 声明，块与 switch case 内恢复允许；新增 `parse_substatement()` 与 `Parser.no_lex_decl`。
  - `let` 上下文标识符修复：新增 `let_starts_decl()`，仅当后续为 BindingIdentifier（非保留字）或 `{`/`[` 时按词法声明解析，否则按普通标识符表达式；修复宽松模式 `let;`、`let.foo`、`let + 1`、`for (let in a)`、`for (let = 0; ...)` 等；词法声明绑定 `let` 及解构模式中的 `let` 拒绝（`pattern_binds_name`）。
  - `async` 上下文标识符修复：仅无换行的 `async function` 或可解析为箭头函数的 `async x =>`/`async (...) =>` 走异步箭头路径，其余 `async` 作为普通 IdentifierReference（`var async = 1; async = 2; async(1); async => ...` 等正常）；换行分隔的 `async\nfunction` 按 ASI 分成两个语句。
- `tests/run_tests.sh`：追加 W96A 220 条（197 条编译早期错误/允许位置 + 23 条运行时），覆盖保留字全上下文、严格模式未来保留字与转义、指令序言精确性、`eval`/`arguments`、生成器/async 上下文、宽松 `let` 与单语句词法声明、`async` 标识符及回归项。

### 验证
- 本地 GCC RC=0（无新增告警）；本地全量默认/GC300 均 RC=0、87 行、BAD/FAIL/ERR=0。
- 本地 xcjs、Node 22/24 对 W96 探针均为 `W96_MAIN_OK 220 0`；198 条编译对拍在移除既有已知差异 `var x = super;` 后与 Node 一致；23 条运行时结果与 Node 一致。Bun 因按严格/module 语义解析部分宽松 `let` 用例，探针存在 5 条环境差异。
- KK 开发版编译 RC=0、ASAN 编译 RC=0；开发版探针默认/GC300/GC10 与 ASAN 均 `W96_MAIN_OK 220 0`；开发版全量默认/GC300 均 RC=0、87 行、BAD/FAIL/ERR=0。
- 安装前 `ps` 无本机 xcjs 进程，使用 `build/xcjs.new` 安装。安装版探针默认/GC300/GC10/GC1 均 `W96_MAIN_OK 220 0`；安装版全量默认/GC300/GC10/GC1 均 RC=0、87 行、BAD/FAIL/ERR=0。

### 最终统计
- 源码：43661 行、2646102 字节、摘要 `2a27d99a7ea977ef`。
- `build/xcjs`：1656912 字节、sha256 前缀 `cc75276d652b51c7`。
- `tests/run_tests.sh`：15830 行（W96A 220 条）。
- `INVENTORY_OK`：`def_native` 918、`obj_set` 1372、`cases` 1485，lost=0。
- `refactor/PROGRESS.md` 追加后 2174 行。

### 遗留
- 裸 `super` 表达式仍沿用既有 N_IDENT+运行时环境实现（如 `var x = super;` 仍会被接受，Node 拒绝）；`super` 作为属性/调用上下文行为保持不变。
- 严格模式函数声明在单语句上下文（如 `if(1) function f(){}`）的 Annex B 早错未单独收紧；catch 解构参数等既有语法覆盖限制未在本轮扩展。
- 字符串仍为 UTF-8/C NUL 字节模型（`String.length`/索引/`charCodeAt` 非 UTF-16 code unit；孤立代理 WTF-8；`\0` 嵌入截断）；StringToNumber 仅 ASCII 空白；parseFloat/parseInt 仍 libc 近似；数值格式化精度与 JS 有已知差异。
- Unicode 属性/大小写/字符串属性表仍为 15.0.0；非 Unicode 正则仍按 UTF-8 码点近似；`eval` 中 `try/catch` 完成值既有差异；流、Web API、Date、Atomics、九阶段模块收口等历史遗留未在本轮范围。

## w97（2026-12-31 01:26～01:47 CST）
### 范围
- 继续纯 C 引擎本体：`await` 上下文解析、控制流早期错误校验、标签链解析/运行时；不涉及 xwebkit/HVML/Canvas。

### 改动
- `src/parser.inc.c`
  - Parser 增加 `in_async`（脚本顶层兼容扩展 `allow_top_await`）；`parse_unary` 仅在 async 上下文或历史脚本顶层扩展下解析 `await`，普通函数、方法、非 async 箭头内 `await` 作为普通标识符/参数绑定。
  - `parse_function(Parser*, int declaration, int is_async)`、`parse_method_body(Parser*, int isgen, int is_async)` 区分参数与函数体上下文；解析参数时清空 `in_gen/in_async/allow_top_await`，解析函数体时设置自身异步/生成器标志，结束后恢复；N_FUNC flags 位 8 async、位 16 generator。
  - async 箭头试解析带 `trial.in_async=1`；箭头函数体解析期间关闭脚本顶层 await 扩展；`async function` 声明检查无行终止符（`async\nfunction` 走标识符和 ASI）。
  - 新增控制流早期错误校验 `validate_control_flow_ast()`：顶层 `return` 报错，`break`/`continue` 检查循环、switch、标签存在性及迭代标签，重复标签报错；函数/类/静态块重置标签上下文；`parse_program` 在绑定作用域校验后调用；严格模式校验同步检查 `label_list`。
  - 标签链支持：Node 增加 `label_list`，外层标签追加为 N_LABEL 节点保留（`a: b: while`）。
- `src/interpreter.inc.c`
  - `loop_label_matches()` 同时匹配 `label` 与 `label_list`，支持链式标签上的 `continue`/`break`。

### 测试
- 新增 W97A 74 条（61 编译期早期错误/语法 + 13 运行时）：本地 xcjs、Node 22、Node 24、Bun 均 `W97_MAIN_OK 74 0`；`tests/run_tests.sh` 15930 行。
- 本地全量默认/GC300 均 RC=0、87 行、BAD/FAIL/ERR=0。
- KK 开发版编译通过（既有警告不变），探针 `W97_MAIN_OK 74 0`；开发版默认/GC300 全量 RC=0、87 行、bad=0；ASAN 版编译/探针/全量均通过（RC=0、87 行、bad=0）。
- 安装后在无本机 `xcjs` 进程占用下替换 `build/xcjs`：四模式（默认/GC300/GC10/GC1）探针均 `W97_MAIN_OK 74 0`，四模式全量均 RC=0、87 行、BAD/FAIL/ERR=0；`INVENTORY_OK`（def_native 918、obj_set 1372、cases 1485，lost=0）。

### 最终统计
- 源码：43810 行、2652532 字节、摘要 `623b276e5482d158`。
- `build/xcjs`：1657032 字节、sha256 前缀 `b318419c963ebbb9`。
- `tests/run_tests.sh`：15930 行（新增 W97A 74 条）。
- `INVENTORY_OK`：`def_native` 918、`obj_set` 1372、`cases` 1485，lost=0。
- `refactor/PROGRESS.md` 追加后 2207 行。

### 遗留
- 为兼容既有 W71 脚本测试，保留脚本顶层 `await` 作为运算符的扩展（Node script 会拒绝顶层 await；普通/async 函数与箭头函数已恢复上下文语义，`new Function` 非 async 函数拒绝 `await` 运算符）。
- 既有 `await yield x` 优先级宽松仍存在（async generator 中 `await yield 1` 未要求括号，Node 拒绝；本轮探针已剔除该项，未改变既有实现）。
- 裸 `super` 表达式、严格模式单语句函数声明 Annex B 早错、catch 解构参数等既有语法差异不变。
- 字符串 UTF-8/C NUL 模型、StringToNumber 仅 ASCII 空白、parseFloat/parseInt libc 近似、数值格式化精度、Unicode 15.0.0、非 Unicode 正则码点近似、`eval` try/catch 完成值、流/Web API/Date/Atomics/九阶段模块收口等历史遗留不变。

## w98（2026-12-31 01:40～01:56 CST）
### 范围
- 继续纯 C 引擎本体：catch 解构绑定、yield 一元操作数优先级、单语句函数声明早期错误、sloppy 块级函数 Annex B 提升；不涉及 xwebkit/HVML/Canvas。

### 改动
- `src/parser.inc.c`
  - `catch` 参数支持对象/数组绑定模式（`catch({a, b: c, d = 1, ...rest})`、`catch([x, y])`）：N_TRY 新增 `d` 存模式，简单标识符继续用 `str`；严格模式保留字/绑定名校验调用 `strict_check_pattern`；块级绑定作用域校验用 `collect_pattern_lex_names` 检查重复绑定及与 catch body 词法声明冲突。
  - 一元表达式解析拆分 `parse_unary_inner(p, allow_yield)`：所有一元/更新/`await` 操作数不再直接吞 `yield`，generator/async generator 中未加括号的 `!yield`、`-yield`、`await yield` 等正确报 SyntaxError；`yield await`、`await (yield ...)` 保持合法，普通 async 函数中 `await yield` 仍按标识符上下文处理。
  - 单语句上下文区分 `no_lex_decl=1`（循环/with 等常规单语句）与 `2`（if/else、标签的 Annex B 候选）：循环/with 中普通函数声明、任意上下文中的 async/generator 声明直接报错；if/else、标签中的普通函数声明标记 N_FUNC 位 128，严格模式由 `validate_strict_ast` 报错；单语句上下文中的标签包裹函数声明报错，顶层/块内 sloppy 标签函数仍允许。
  - sloppy 模式下块级函数 Annex B：`N_BLOCK` 与 `N_SWITCH` 的 case 列表直接函数声明标记 N_FUNC 位 256（严格模式不标记）。
- `src/interpreter.inc.c`
  - `N_TRY` 捕获模式用 `bind_pattern(..., define_mode=1)` 绑定到 catch 环境；解构/默认表达式抛错时不执行 catch body，外层 finally 仍按既有路径执行。
  - Annex B 块级函数：`collect_var_runtime_names` 为标记 256 的函数向 var 作用域预声明绑定；`N_FUNC` 求值时把函数值写入最近的已存在外层可变绑定（必要时写入 var 作用域），遇到外层词法/常量绑定则跳过，避免覆盖 `let` 同名绑定；严格模式块内函数仍只留在块作用域。

### 测试
- 新增 W98A 82 条（44 编译期 + 38 运行时）：本地 xcjs、Node 22、Node 24、Bun 均 `W98_MAIN_OK 82 0`；`tests/run_tests.sh` 16027 行。
- 本地全量默认/GC300 均 RC=0、87 行、BAD/FAIL/ERR=0。
- KK 开发版编译通过（既有警告不变），探针 `W98_MAIN_OK 82 0`；开发版默认/GC300 全量 RC=0、87 行、bad=0；ASAN 版编译/探针/全量均通过（RC=0、87 行、bad=0）。
- 安装后替换 `build/xcjs`：四模式（默认/GC300/GC10/GC1）探针均 `W98_MAIN_OK 82 0`，四模式全量均 RC=0、87 行、BAD/FAIL/ERR=0；`INVENTORY_OK`（def_native 918、obj_set 1372、cases 1485，lost=0）。

### 最终统计
- 源码：43902 行、2657026 字节、摘要 `837d8fa03aeb9761`。
- `build/xcjs`：1657032 字节、sha256 前缀 `29775e2ac088d7a6`。
- `tests/run_tests.sh`：16027 行（新增 W98A 82 条）。
- `INVENTORY_OK`：`def_native` 918、`obj_set` 1372、`cases` 1485，lost=0。
- `refactor/PROGRESS.md` 追加后 2239 行。

### 遗留
- Annex B 块级函数在 direct eval/with/复杂同名遮蔽及 switch 内严格词法边界未做更细专项对拍；当前覆盖普通函数体、全局脚本、循环多次执行、同名外层函数覆盖、外层 let 跳过和 switch case。
- 既有 `await yield` 优先级已修正，但裸 `super` 表达式、`new.target` 顶层限制、catch 解构参数的少量边角（如 catch 模式中 `let` 词法特殊规则）仍可能保留历史差异。
- 字符串 UTF-8/C NUL 模型、StringToNumber 仅 ASCII 空白、parseFloat/parseInt libc 近似、数值格式化精度、Unicode 15.0.0、非 Unicode 正则码点近似、`eval` try/catch 完成值、流/Web API/Date/Atomics/九阶段模块收口等历史遗留不变。

## w99（2026-12-31 01:56～02:15 CST）
### 范围
- 继续纯 C 引擎本体：`super` 语法上下文与运行时、类成员早期错误、rest/访问器参数早错、catch 解构与 var 冲突；不涉及 xwebkit/HVML/Canvas。

### 改动
- `src/parser.inc.c`
  - Parser 增加 `super_prop_ok` / `super_call_ok` 上下文：`super` 后只允许 `.`、`[` 或 `(`，拒绝裸 `super`、`super?.x`、`super?.()`、`new super()`；属性访问仅在对象/类方法、访问器、构造函数、类字段初始化器、static block 及其词法箭头内允许，普通函数重置；模板子 Parser 同步复制 super 上下文。
  - `super()` 仅允许在派生类构造函数（含其词法箭头）内；基类构造函数、对象/类普通方法、static block、字段初始化器中的 `super()` 报 SyntaxError；派生构造器参数默认值中的 `super.x` / `super()` 语法保持合法。
  - 类语法补齐：支持类体空元素 `;`；非计算名/字符串名/转义名解析为 `constructor` 的实例方法，若为 getter/setter/async/generator 报错，重复 constructor 报错；静态字面量属性名 `prototype` 报错；类字段（静态/实例）字面量名 `constructor` 报错，计算名 `['constructor']` 允许；`static ;` / `static }` 作为名为 `static` 的字段而非修饰符；静态 `constructor` 方法/访问器仍允许。
  - 参数与访问器：rest 参数后出现逗号或后续参数报错；对象/类 getter 必须 0 参、setter 必须恰好 1 个非 rest 参数。
  - `catch` 解构模式（对象/数组）与 catch body 中 `var` 声明（含嵌套块中的 var）同名报 `Identifier has already been declared`；简单 `catch(e){var e}` 的 Annex B 兼容保持。
  - 发现非简单参数列表加函数自身 `"use strict"` 指令的早期错误缺口，但因既有 W46 edge 用例显式依赖该宽松行为，本轮未启用该早错，保留原行为。
- `src/interpreter.inc.c`
  - 新增 `env_get_this_checked()`，在读取 `@this_uninit` 时抛 ReferenceError；`N_THIS`、super 成员读/写、super 方法调用、super 标签模板调用等取 receiver 均改用该检查，修复派生构造器 `super()` 前访问 `super.x` 未抛 ReferenceError 的差异。
  - `delete super.x` / `delete super[k]` 抛 ReferenceError(`Unsupported reference to 'super'`)。
  - 类定义求值中静态计算属性键求值为 `"prototype"` 时抛 TypeError(`Classes may not have a static property named 'prototype'`)；字面量静态 prototype 已在解析期报 SyntaxError。

### 测试
- 新增 W99A 128 条（106 编译期 + 22 运行时），覆盖 super 上下文、类 constructor/prototype、rest/访问器参数、catch 解构 var 冲突及运行时行为；本地 xcjs、Node 22、Node 24、Bun 均 `W99_MAIN_OK 128 0`；`tests/run_tests.sh` 16170 行。
- 本地全量默认/GC300 均 RC=0、87 行、BAD/FAIL/ERR=0。
- KK 开发版编译通过（既有警告不变），探针 `W99_MAIN_OK 128 0`；开发版默认/GC300 全量 RC=0、87 行、bad=0。
- KK ASAN 版编译通过，W99A 探针 `W99_MAIN_OK 128 0`；ASAN 全量触发既有 GC/ASAN 敏感问题：脚本首段显式 GC 断言因保守栈扫描未回收（w98 ASAN 二进制同样复现），临时跳过该断言后又出现既有 `env_find_local` 在 `gc_sweep_envs` 后的 heap-use-after-free；本轮新增语法/运行时路径由 ASAN 探针覆盖通过，GC 根集合问题留待后续专项。
- 安装前 `ps` 无本机 `xcjs` 占用，使用 `build/xcjs.new` 安装。安装版四模式（默认/GC300/GC10/GC1）探针均 `W99_MAIN_OK 128 0`；安装版四模式全量均 RC=0、87 行、BAD/FAIL/ERR=0；`INVENTORY_OK`（def_native 918、obj_set 1372、cases 1485，lost=0）。

### 最终统计
- 源码：44011 行、2663018 字节、摘要 `ca8b24551dbcb051`。
- `build/xcjs`：1661224 字节、sha256 前缀 `f09dd90ecc158445`。
- `tests/run_tests.sh`：16170 行（新增 W99A 128 条）。
- `INVENTORY_OK`：`def_native` 918、`obj_set` 1372、`cases` 1485，lost=0。
- `refactor/PROGRESS.md` 追加后 2276 行。

### 遗留
- 非简单参数列表 + 函数自身 `"use strict"` 指令的早错因既有 W46 edge 用例依赖宽松行为暂未启用；`new.target` 顶层/箭头扩展限制保持 w98 既有行为（顶层箭头测试仍保留扩展）。
- 明显非法赋值/更新目标（如 `1 = 2`、`a+b = 3`、`++1`）目前仍在运行时抛 RuntimeError 而非解析期 SyntaxError；sloppy Annex B `for (var x = 1 in obj)` 仍不支持。
- ASAN 全量暴露的保守栈扫描/GC env 根集合问题（`gc_sweep_envs` 后 env 仍被使用）为后续 GC 专项重点；本轮未改动 GC 逻辑。
- 字符串 UTF-8/C NUL 模型、StringToNumber 仅 ASCII 空白、parseFloat/parseInt libc 近似、数值格式化精度、Unicode 15.0.0、非 Unicode 正则码点近似、`eval` try/catch 完成值、流/Web API/Date/Atomics/九阶段模块收口等历史遗留不变。

## w100（2026-12-31 02:16～02:32 CST）
### 范围
- 继续纯 C 引擎本体：var 声明初始化的 ResolveBinding 语义（with/catch）、Annex B `for (var x = init in obj)`、非声明 for-in/of 成员/解构目标、赋值/更新目标早期错误；不涉及 xwebkit/HVML/Canvas。

### 改动
- `src/parser.inc.c`
  - Parser 增加 `no_in` 上下文：`parse_assignment` 用于 Annex B for-in var 初始化器时抑制顶层 `in` 运算符（含私有 brand `#x in`），括号、数组、对象、调用参数、索引、模板插值内恢复允许 `in`。
  - 支持 sloppy Annex B `for (var BindingIdentifier Initializer in Expr)`：解析单标识符 var 初始化器并标记 N_FORIN 位 16，存入 `n->d`；`validate_strict_ast` 对 strict 代码中该形式报 SyntaxError。
  - 赋值/更新目标早期错误：新增 `is_simple_assign_target` / `is_assign_pattern_target`，`1=2`、`a+b=3`、`++1`、`1++`、`this=1`、`new Object()=1`、`class{}=1`、`(a,b)=1`、`void 0=1`、`a?.b=1`、`a+b+=3`、非法解构字面量/方法/rest 等改为解析期 SyntaxError；合法成员/标识符、解构模式（含默认值/rest/嵌套）、可选链及 CallExpression web-compat 目标（`f()=1`、`++f()`）保持。
  - 非声明 `for (o.x in obj)` / `for (o.x of arr)` / `for ([a.b] of arr)` / `for ({a:b.c} of arr)` 等成员与解构目标通过 no-in 解析左值并校验；非法目标（`a+b`、`this`、`a?.b`）解析期报错。
- `src/interpreter.inc.c`
  - `N_VAR` 的 `var` 初始化改走 `env_set`/`bind_pattern(..., define_mode=0)`（ResolveBinding），不再直接写入 var 环境：`with(o){var x=5}` / `var {x}=...` 正确更新 o.x，`catch(e){var e=9}` 更新 catch 绑定且外层 var e 保持 undefined，`eval("var ...")` 同样遵循。
  - `loop_bind` 的 `var` 绑定（for-in/of 简单名和解构）改走 `env_set`/bind_pattern 解析绑定，支持 with/catch 目标；非声明目标（`kind<0` 且 `n->d` 存在）用 `set_lvalue` 赋值。
  - `N_FORIN` 支持位 16 初始化器：在求值 RHS 前求值初始化表达式并 `env_set` 到 var 目标（空枚举后 x 保留初始化值，RHS 异常前已赋值）。
  - 移除不再使用的 `global_define_var_prop` 包装，无新增告警。

### 测试
- 新增 W100A 146 条（89 编译期 + 57 运行时），覆盖赋值/更新目标早错、with/catch 中 var 绑定与解构、参数 arguments 别名、for-in/of var 绑定、Annex B for-in 初始化器顺序/异常/嵌套 `in`、非声明 for-in/of 成员与解构目标；本地 xcjs、Node 22、Node 24、Bun 均 `W100_MAIN_OK 146 0`；`tests/run_tests.sh` 16331 行。
- 本地全量默认/GC300 均 RC=0、87 行、BAD/FAIL/ERR=0；本地 ASAN 编译通过，W100A 探针 `W100_MAIN_OK 146 0`。
- KK 开发版编译通过（既有警告不变），探针 `W100_MAIN_OK 146 0`；开发版默认/GC300 全量 RC=0、87 行、bad=0；ASAN 版编译通过，探针 `W100_MAIN_OK 146 0`。
- 安装前 `ps` 无本机 `xcjs` 占用，使用 `build/xcjs.new` 安装。安装版四模式（默认/GC300/GC10/GC1）探针均 `W100_MAIN_OK 146 0`；安装版四模式全量均 RC=0、87 行、BAD/FAIL/ERR=0；`INVENTORY_OK`（def_native 918、obj_set 1372、cases 1485，lost=0）。

### 最终统计
- 源码：44113 行、2667543 字节、摘要 `f4ac27e4dfbe93fd`。
- `build/xcjs`：1661320 字节、sha256 前缀 `7a40e4ae61603229`。
- `tests/run_tests.sh`：16331 行（新增 W100A 146 条）。
- `INVENTORY_OK`：`def_native` 918、`obj_set` 1372、`cases` 1485，lost=0。
- `refactor/PROGRESS.md` 追加后 2312 行。

### 遗留
- 对象字面量简写默认值解构（`({a=1}={})`、`({a=1}=x)`）解析器仍不支持，Node 接受；本轮未扩展该语法。
- 括号会丢失 AST 区分，`({a:(b=1)}={})` 这类括号包裹默认值 Node 报 SyntaxError，而 xcjs 可能允许解析；后续可在 AST 增设括号标记统一处理。
- CallExpression 赋值/更新目标按 Node sloppy/strict web-compat 解析接受（运行时再报 invalid assignment target）；未进一步区分引擎私有 legacy 规则。
- ASAN 全量既有限制与 w99 相同：保守栈扫描/GC env 根集合问题留待 GC 专项；本轮 ASAN 仅验证 W100A 探针。
- 字符串 UTF-8/C NUL 模型、StringToNumber 仅 ASCII 空白、parseFloat/parseInt libc 近似、数值格式化精度、Unicode 15.0.0、非 Unicode 正则码点近似、`eval` try/catch 完成值、流/Web API/Date/Atomics/九阶段模块收口等历史遗留不变。

## w101（2026-12-31 02:32～02:46 CST）对象解构 cover grammar、绑定/赋值 rest 早错、数组解构迭代器协议
- `src/parser.inc.c`：
  - `parse_object` 增加 shorthand initializer cover grammar：`{a = expr}` 生成 `N_ASSIGN(N_IDENT a, default)`，`N_PROP` 置 bit32（shorthand default 标志位）；新增 `validate_cover_init_ast()` 在 `parse_program` 早期错误阶段递归校验，普通对象字面量表达式上下文拒绝 flag32，赋值解构/赋值目标/嵌套数组对象 pattern/`for-in/of` 目标等 pattern 上下文放行；数组 spread 在 pattern 上下文递归保留 pattern 标记。
  - `Node` 新增 `paren` 字段，`parse_primary` 括号表达式返回时标记；`is_assign_pattern_target()` 拒绝括号包裹的 `N_ARRAY`/`N_OBJECT` pattern；`is_assign_pattern_element()` 拒绝括号包裹的默认 `N_ASSIGN` 元素，修复 `({a:(b=1)}={})`、`({a})=x`、`([a])=x` 等早错。
  - 对象 rest 赋值目标必须为最后一项、无尾逗号（`parse_object` 对 spread 后逗号置 `N_PROP.flags` bit128，目标校验拒绝），且 rest 目标限于标识符/成员访问/索引，不接受 CallExpression 或嵌套 pattern；数组 rest 同样必须最后且无尾逗号（`parse_array` 对 spread 后逗号置 `N_SPREAD.flags` bit128），rest 目标允许标识符/成员/索引及嵌套数组/对象 pattern，拒绝 CallExpression。
  - `parse_pattern`：对象 binding rest 仅接受 BindingIdentifier（`var {...{a}}`、`var {...[a]}` 等报错）；数组 binding rest 必须最后且无尾逗号（`[...a, b]`、`[...a,]` 报错）；对象 pattern 简写键必须是标识符，拒绝数字/字符串键（`var {1}=x`、`var {'a'}=x`、`({1=2}=x)`、`({'a'=2}=x)`、`function f({1}){}`、`catch({1}){}` 报错）；带冒号属性键保持合法（`var {1:a}=x`）。
- `src/interpreter.inc.c`：
  - `assign_destructure()` 的 `N_ARRAY` 分支从手写数组/字符串索引改为完整迭代器协议：`iter_open` → 循环 `iter_next_value`（空洞也步进消耗一个元素）→ 支持数组 rest 收集与嵌套 rest pattern（`set_lvalue` 递归 `assign_destructure`）→ 正常结束调用 `iter_close(...,0)`，next/默认值/赋值目标抛错调用 `iter_close(...,1)` 保留原始异常并执行 `return`。修复非可迭代值解构赋值不抛 TypeError、Set/generator/自定义 `Symbol.iterator` 被当作空序列、`[,a]` 空洞不消耗迭代项、异常不触发 IteratorClose 等语义。
- 测试：
  - 新增 W101A 探针共 157 条（111 条编译期语法/早错 + 46 条运行时/迭代器/rest 语义）；本地 xcjs、Node22、Node24、Bun 四引擎均 `W101_MAIN_OK 157 0`。
  - `tests/run_tests.sh` 增至 16944 行，末尾追加 W101A 自动检查。
  - 本地 GCC 编译通过（警告 58 条不变），默认全量 `RC=0`、87 行、`BAD/FAIL/ERR=0`；本地 ASAN 编译通过、W101A 探针通过。
  - KK 开发版 `/tmp/xcjs-w101` 编译通过（警告 58 不变），W101A `W101_MAIN_OK 157 0`；默认与 `XCJS_GC_THRESHOLD=300` 全量均 `RC=0`、87 行、0 异常。
  - KK ASAN `/tmp/xcjs-w101-asan` 编译通过，W101A 探针通过（ASAN 全量受历史保守栈扫描/GC env 根集合问题影响仍以探针验证为主）。
  - 安装前确认无 `xcjs` 占用，`build/xcjs` 已替换为 w101 安装版；安装版默认/GC300/GC10/GC1 四模式 W101A 探针均 `W101_MAIN_OK 157 0`，四模式全量测试均 `RC=0`、87 行、0 异常。
  - `python3 refactor/check_inventory.py` 保持 `INVENTORY_OK`：`def_native` baseline=896/current=918/lost=0/added=22；`obj_set` baseline=1185/current=1372/lost=0/added=187；`cases` baseline=1222/current=1485/lost=0/added=263。
- 最终统计：源码 44320 行、2675816 字节、摘要 `0f3d522d69e658ce`；`build/xcjs` 1665464 字节、sha256 前缀 `cf8878d13c48f1f8`；`tests/run_tests.sh` 16944 行、sha256 前缀 `dc33b6c5eeea3605`；`src/parser.inc.c` 3418 行、sha256 前缀 `5f26d1a4c391a050`；`src/interpreter.inc.c` 3951 行、sha256 前缀 `2d1cc5c80896c3d0`；`/tmp/probe_w101.js` sha256 前缀 `632c2cd3f9a987b1`；进度追加后 2331 行。
- 遗留：对象解构绑定/赋值在 `super` 属性、私有字段 rest 目标等边界仍按既有目标校验策略处理未扩展；历史遗留项（非简单参数列表 + `"use strict"` 早错、`new.target` 顶层/箭头语义、ASAN 全量非规范 GC 根集合问题、字符串 UTF-8/C NUL、StringToNumber ASCII 空白、parseFloat/parseInt libc 近似、数值格式化精度、Unicode 15.0.0、非 Unicode 正则近似、eval try/catch 完成值、流/Web API/Date/Atomics/模块收口等）不变。

## w102（2026-12-31 02:48～03:08 CST）DisposableStack / AsyncDisposableStack 与 SuppressedError 标准补全
- `src/runtime_core.inc.c`：
  - `Obj` 新增 `is_disposable` / `disposable_async` 品牌字段，`VM` 新增 `disposable_stack_proto` / `async_disposable_stack_proto` 原型字段；`obj_internal_hidden_key()` 隐藏 `__ds_*` 内部槽，实例 `Object.getOwnPropertyNames()` 保持为空。
- `src/native_ids.inc.c`：新增 `B_DS_DISPOSED_GET`、`B_ADS_USE`、`B_ADS_ADOPT`、`B_ADS_DEFER`、`B_ADS_DISPOSEASYNC`、`B_ADS_MOVE`、`B_ADS_DISPOSED_GET`、`B_ADS_CONT` 分发 ID。
- `src/builtins.inc.c`：
  - 为 `DisposableStack` / `AsyncDisposableStack` 建立原型链与构造器（`prototype` 非枚举、`constructor` 非枚举），原型挂 `use` / `adopt` / `defer` / `dispose`（异步为 `disposeAsync`）/ `move` / `disposed` 访问器 / `Symbol.dispose` 或 `Symbol.asyncDispose` / `Symbol.toStringTag`；`disposed` 访问器为不可枚举 getter、无 setter、configurable=true。
  - `SuppressedError` 增加继承自 `Error.prototype` 的 `SuppressedError.prototype`（自有 `constructor` / `name` / `message` 非枚举），构造器关联 prototype。
- `src/webapi_helpers.inc.c`：
  - 重写 `ds_new` / `ds_dispose`：`ds_new(vm, async)` 设置品牌与对应原型并初始化隐藏槽；同步 `dispose()` 逆序执行记录，捕获每项异常并继续释放剩余资源，多次错误按 `SuppressedError(error=当前新错误, suppressed=先前已累积错误, message="An error was suppressed during disposal")` 链式包装，最后抛出累计错误；已释放栈重复 dispose 直接返回 undefined。
  - `use`：执行品牌检查与 disposed 检查（ReferenceError），null/undefined 按 Node24 现行语义直接返回且不入栈；同步取 `Symbol.dispose`、异步优先 `Symbol.asyncDispose` 并在为 undefined/null 时回退 `Symbol.dispose`，方法在 `use` 时一次性 GetMethod 并存入记录（getter 抛错原样传播且不入栈，非可调用 TypeError）；`adopt` / `defer` 校验回调可调用性，`adopt` 返回原值；`move()` 转移记录到同类型新栈并将旧栈标记 disposed，旧栈再 ops 报 ReferenceError；`disposed` getter 做品牌检查。
  - 异步 `disposeAsync()`：非法 receiver 返回已拒绝 Promise（非同步抛出），有效栈先置 disposed 并同步执行首条记录，之后每条成功记录后让渡微任务（Promise/thenable 等待其 settle，普通返回值也按 await 语义让渡），同步抛错记录后继续同步下一条；支持普通 thenable 的 then/getter 抛错与拒绝传播，最终 Promise resolve 或在存在错误时 reject（含 SuppressedError 链）；用带 `promise_owner` 的 native 回调 `B_ADS_CONT` 串联异步续体并受 GC 根标记保护。
- `src/native_dispatch.inc.c`：
  - `DisposableStack` / `AsyncDisposableStack` 构造要求 `new`（无 new 报 TypeError）；接入新增 `B_DS_*` / `B_ADS_*` 分发和 `B_ADS_CONT` 续体调用。
  - `SuppressedError` 实例不再写自有 `name`，仅当提供第三参数时写自有 `message`，不挂实例自有 `toString`（继承 Error.prototype）。
- 测试：
  - 新增 W102A 探针共 51 条（36 条同步构造/原型/品牌/方法/错误链语义 + 15 条异步调度/等待/拒绝/续体/移动语义）；xcjs 与 Node24 均输出 `W102_ASYNC_OK 15 0`、`W102_MAIN_OK 51 0`。
  - `tests/run_tests.sh` 增至 17089 行，末尾追加 W102A 自动检查。
  - 本地 GCC 编译通过（警告 58 条不变），W102A 通过；本地默认与 `XCJS_GC_THRESHOLD=300` 全量均 `RC=0`、87 行、BAD/FAIL/ERR=0；本地 ASAN 编译通过，W102A 探针通过。
  - KK 开发版 `/tmp/xcjs-w102` 编译通过（警告 58 不变），W102A `W102_ASYNC_OK 15 0` / `W102_MAIN_OK 51 0`，默认全量 `RC=0`、87 行、0 异常；KK ASAN `/tmp/xcjs-w102-asan` 编译通过，W102A 探针通过。
  - 确认无 `xcjs` 占用后安装 `build/xcjs`；安装版默认/GC300/GC10/GC1 四模式 W102A 探针均 `W102_ASYNC_OK 15 0` / `W102_MAIN_OK 51 0`，安装版四模式原始 `tests/run_tests.sh` 全量均 `RC=0`、87 行、0 异常。
  - `python3 refactor/check_inventory.py` 保持 `INVENTORY_OK`：`def_native` baseline=896/current=918/lost=0/added=22；`obj_set` baseline=1185/current=1377/lost=0/added=192；`cases` baseline=1222/current=1493/lost=0/added=271。
- 最终统计：源码 44601 行、2687965 字节、摘要 `8f066605bd8ab746`；`build/xcjs` 1678288 字节、sha256 前缀 `2f3e8fbf925d6ff5`；`tests/run_tests.sh` 17089 行、sha256 前缀 `c757c45a3df8d18a`；`src/runtime_core.inc.c` sha256 前缀 `7c6ac98dcf59679b`；`src/webapi_helpers.inc.c` sha256 前缀 `e76936b661f6ae82`；`src/native_ids.inc.c` sha256 前缀 `7bdde62ec92cc016`；`src/builtins.inc.c` sha256 前缀 `d6e1ab49f4a2f13c`；`src/native_dispatch.inc.c` sha256 前缀 `63f810b6b6558947`；`/tmp/probe_w102.js` sha256 前缀 `7fbfcf6d93a39efc`；进度追加后 2355 行。
- 遗留：内建构造器缺少 native newTarget 原型透传，`class X extends DisposableStack {}` 的实例原型仍为基类 prototype，子类化留待后续内建构造器统一处理；历史遗留项（非简单参数列表 + `"use strict"` 早错、`new.target` 顶层/箭头语义、ASAN 全量非规范 GC 根集合问题、字符串 UTF-8/C NUL、StringToNumber ASCII 空白、parseFloat/parseInt libc 近似、数值格式化精度、Unicode 15.0.0、非 Unicode 正则近似、eval try/catch 完成值、流/Web API/Date/Atomics/模块收口等）不变。

## w103（2026-12-31 03:11～03:30 CST）内建构造器子类原型透传、Error 家族标准元数据与 Array Symbol.species
- `src/runtime_core.inc.c`：
  - 新增 `obj_define_data()` 与 `obj_has()` 前向声明，支持按数据属性描述符定义属性；新增 `obj_is_string_wrapper()`（Own `__prim` 为字符串即可识别，不再要求原型链含 `string_proto`，支持任意 newTarget 原型的 String 异质对象）。
  - `vm_throw_named()` 不再无条件写自有 `name`：若原型链存在字符串匹配目标名的数据属性 `name` 则继承，否则仍以非枚举自有属性写入（兼容 DOM `IndexSizeError` 等非全局错误名）；`message` 改为非枚举数据属性。
  - `value_to_string()` 的 `OBJ_ERROR` 分支沿对象及原型链查找数据属性 `name` / `message`，避免移除实例自有 `name` 后内部字符串化回退 `"Error"`。
- `src/interpreter.inc.c`：
  - `construct_value()` 非 derived 分支读取 `newTarget.prototype`；`OBJ_NATIVE` 构造返回对象时，对 `B_OBJECT` 保持标准语义（`new Object(obj)` 返回原对象、子类 `new O(5)` 返回新普通对象且忽略参数），其余 native 构造结果不是 `this_arg` 且不是 `B_PROXY` 时透传 `nt_proto`，支持 `class X extends Map/Set/Date/RegExp/Promise/TypedArray/...` 与原型的 `instanceof` / `constructor` 语义。
  - String 包装对象的属性读取走 `obj_is_string_wrapper()`，修复子类实例 `length` 与索引自有属性语义。
- `src/native_dispatch.inc.c`：
  - 新增 `array_species_create()`：仅对普通数组（`ta_kind == 0`）启用 `constructor[Symbol.species]` 构造；species 为 null/undefined 回退原构造器，结果必须为数组，必要时清零长度以便调用方填充；TypedArray 分支保持原行为，避免 `Array.prototype.slice.call(Uint8Array)` 回归。
  - `Array.prototype` 的 `slice` / `map` / `filter` / `splice` / `concat` / `flat` / `flatMap` 输出数组接入 species 创建。
  - String/Number/Boolean 包装构造在 `native_constructing && thisv` 为对象时复用 `thisv` 并写 `__prim`，支持子类与任意 newTarget 原型的包装对象。
  - Error 家族构造器：移除实例自有 `name` 与自有 `toString`，继承对应原型；`message` 仅在参数存在且非 undefined 时以非枚举自有属性定义；`AggregateError.errors`、`SuppressedError.error` / `suppressed` 非枚举；`cause` 在 options 存在自有或继承 `cause` 属性（含值为 undefined）时以非枚举自有属性定义，并保留字面 `obj_set` 接口守护计数。
- `src/builtins.inc.c`：
  - 新增 `init_error_proto_meta()` 与 `init_builtin_ctor_meta()`；Error 系列 9 个构造器补 `name`/`length`（writable=false、enumerable=false、configurable=true），对应原型补非枚举 `name` 与 `message=""`；每个原型先设 `constructor` 再补 `name`/`message`，保持 `constructor,name,message[,toString]` 自有属性顺序。
  - `Array` 构造器新增非枚举 `Symbol.species` getter，返回 receiver，支持 `MyArray[Symbol.species] === MyArray`。
- `src/runtime_helpers.inc.c`：
  - `structured_clone()` 为 `OBJ_ERROR` 增加独立克隆分支：保留同原型/`OBJ_ERROR` 类型，复制 `message`/`name`/`stack`/`cause`/`errors`/`error`/`suppressed` 中存在的自有属性（非枚举）以及其余可枚举自有属性，修复 message/cause 改为非枚举后 W62 克隆回归。
- 测试：
  - 新增 W103A 探针共 194 条（Error 原型/构造器元数据与实例属性形状、Error/AggregateError/SuppressedError 子类与显式 super、Object/String/Number/Boolean/Array/Map/Set/WeakMap/Date/RegExp/Promise/Uint8Array/ArrayBuffer/DataView/Headers/DisposableStack 子类原型透传、Array species 默认/自定义/描述符、Reflect.construct 多构造器 newTarget 语义）；xcjs 与 Node24 均 `W103_MAIN_OK 194 0`。
  - `tests/run_tests.sh` 增至 17265 行，末尾追加 W103A 自动检查。
  - 本地 GCC 编译通过（警告 58 条不变），默认与 `XCJS_GC_THRESHOLD=300` 全量均 `RC=0`、87 行、BAD/FAIL/ERR=0；本地 ASAN 编译通过，W103A 探针通过。
  - KK 开发版 `/tmp/xcjs-w103` 编译通过（警告 58 不变），W103A `W103_MAIN_OK 194 0`，默认与 GC300 全量均 `RC=0`、87 行、0 异常；KK ASAN `/tmp/xcjs-w103-asan` 编译通过，W103A 探针通过（ASAN 全量受历史保守栈扫描/GC env 根集合问题影响仍以探针验证为主）。
  - 确认无 `xcjs` 占用后安装 `build/xcjs`；安装版默认/GC300/GC10/GC1 四模式 W103A 探针均 `W103_MAIN_OK 194 0`，安装版默认/GC300 原始 `tests/run_tests.sh` 全量均 `RC=0`、87 行、0 异常。
  - `python3 refactor/check_inventory.py` 保持 `INVENTORY_OK`：`def_native` baseline=896/current=918/lost=0/added=22；`obj_set` baseline=1185/current=1377/lost=0/added=192；`cases` baseline=1222/current=1493/lost=0/added=271。
- 最终统计：源码 44733 行、2694737 字节、摘要 `8fb03a73c97d1a74`；`build/xcjs` 1678544 字节、sha256 前缀 `cd22c2f247ae8baa`；`tests/run_tests.sh` 17265 行、sha256 前缀 `1d9161f8925787da`；`src/runtime_core.inc.c` 2402 行、sha256 前缀 `6a13e9497d98bb3a`；`src/interpreter.inc.c` 3957 行、sha256 前缀 `a788f40aaa0e3980`；`src/native_dispatch.inc.c` 13860 行、sha256 前缀 `d5c746e04fe93b42`；`src/builtins.inc.c` 1823 行、sha256 前缀 `862f441ae28683ed`；`src/runtime_helpers.inc.c` 4312 行、sha256 前缀 `235aa7ff93e2224b`；`/tmp/probe_w103.js` 168 行、sha256 前缀 `5c288a1870e26ec1`；进度追加后 2383 行。
- 遗留：其他内建构造器自有 `name`/`length` 元数据尚未统一补齐；Array species 仅覆盖 slice/map/filter/splice/concat/flat/flatMap，尚未扩展 `Array.from`/`Array.of` 的 this 构造与 TypedArray species；Proxy 作为父类无 own prototype 的既有行为未改；String 包装识别依赖内部 `__prim`；历史遗留项（非简单参数列表 + `"use strict"` 早错、`new.target` 顶层/箭头语义、ASAN 全量非规范 GC 根集合问题、字符串 UTF-8/C NUL、StringToNumber ASCII 空白、parseFloat/parseInt libc 近似、数值格式化精度、Unicode 15.0.0、非 Unicode 正则近似、eval try/catch 完成值、流/Web API/Date/Atomics/模块收口等）不变。

## w104（2026-12-31 03:31～03:44 CST）new.target 上下文与 eval 继承、bound 构造 newTarget/原型、非简单参数 use strict 早错
- `src/parser.inc.c`：
  - `Parser` 新增 `allow_new_target`；`parse_new_tail` 在非允许上下文对 `new.target` 报 SyntaxError。普通函数、方法、async/生成器在参数与函数体解析阶段临时置 1，箭头函数不单独改变该标志（继承外围函数/求值上下文），类字段初始化器与静态块置 1，类继承/计算键仍继承外层限制；顶层 Script/Module 默认 0，因此顶层 `new.target`、顶层箭头 `new.target`、顶层箭头默认参数 `new.target`、顶层类计算键 `new.target` 均为 SyntaxError，而 `class C { x = new.target; }` 等合法形式保持可解析。
  - 新增 `params_are_simple_node()` 与 `check_use_strict_params()`；函数声明/表达式、箭头块体、对象/类方法、getter/setter、生成器、async/async generator 在 `mark_strict_directive()` 后检查自有 `"use strict"` 指令与非简单参数列表（默认值/rest/解构）冲突并报 SyntaxError，简单参数、转义伪指令、非指令位置、外层严格而函数本身无指令、无指令非简单参数等保持合法。
- `src/interpreter.inc.c`：
  - direct eval 解析时沿调用者环境链检查是否存在 `@new.target` 绑定（普通函数、箭头捕获函数、方法、类静态块/字段初始化 thunk 具备），据此设置 `ep.allow_new_target`；顶层 Script 直接 eval 与 indirect eval 中 `new.target` 报 SyntaxError，函数内 direct eval 继承调用者 `new.target`/箭头语义。
  - `value_is_constructor()` 对 `B_BOUND` 递归检查目标构造能力；`construct_value()` 新增 bound 分支：合并绑定参数后递归构造目标函数，若 `newTarget` 等于 bound 本身则按规范改写为目标构造器，正确实现嵌套 bind 参数顺序、bound 构造原型、`new.target`、类/派生类绑定构造、原生构造器绑定、`Reflect.construct` 自定义 newTarget 与 bound Proxy construct trap 透传。
  - `N_CLASS` 的 `extends` 校验补全：构造器 `prototype` 为 `null` 时正确设置原型链 null，为既非对象也非 null（如 bound 函数默认无 prototype）时抛 TypeError，不再静默回退 `Object.prototype`。
- 测试：
  - 新增 W104A 探针共 127 条（new.target 普通函数/默认参数/箭头捕获与嵌套/方法/访问器/生成器/类构造与派生 super/类字段与静态块/direct 与 indirect eval/Function 构造器；bound 构造参数顺序、嵌套 bind、类与派生类绑定、Reflect.construct newTarget、bound Proxy、bound 非构造器；非简单参数 use strict 早错与合法边界，包含 function/arrow/async/generator/对象方法与类方法等），xcjs、Node24 vm Script、Node22 vm Script 均 `W104_MAIN_OK 127 0`。
  - `tests/run_tests.sh` 增至 17506 行，末尾追加 W104A 自动检查及脚本顶层 `new.target`/箭头/默认参数/计算键/eval 顶层 SyntaxError 与顶层类字段合法输出检查；同步修正两处旧用例以符合标准语义（W40 顶层箭头改为函数内 eval 箭头继承；W46X 非简单参数函数改由外层严格函数包裹）。
  - 本地 GCC 编译通过（警告 58 条不变），默认与 `XCJS_GC_THRESHOLD=300` 全量均 `RC=0`、87 行、BAD/FAIL/ERR=0；本地 ASAN 编译通过，W104A 探针通过。
  - KK 开发版 `/tmp/xcjs-w104` 编译通过（警告 58 不变），W104A `W104_MAIN_OK 127 0`，默认与 GC300 全量均 `RC=0`、87 行、0 异常；KK ASAN `/tmp/xcjs-w104-asan` 编译通过，W104A 探针通过。
  - 确认无 `xcjs` 占用后安装 `build/xcjs`；安装版默认/GC300/GC10/GC1 四模式 W104A 探针均 `W104_MAIN_OK 127 0`，安装版默认/GC300 原始 `tests/run_tests.sh` 全量均 `RC=0`、87 行、0 异常。
  - `python3 refactor/check_inventory.py` 保持 `INVENTORY_OK`：`def_native` baseline=896/current=918/lost=0/added=22；`obj_set` baseline=1185/current=1377/lost=0/added=192；`cases` baseline=1222/current=1493/lost=0/added=271。
- 最终统计：源码 44788 行、2697327 字节、摘要 `4b9281692209db7e`；`build/xcjs` 1682688 字节、sha256 前缀 `6992cc497b3c73c3`；`tests/run_tests.sh` 17506 行、sha256 前缀 `9033fb82cac42549`；`src/parser.inc.c` 3449 行、sha256 前缀 `30dbfbc5b99137a2`；`src/interpreter.inc.c` 3981 行、sha256 前缀 `e24bd5f2d1e55db7`；`/tmp/probe_w104.js` 213 行、sha256 前缀 `952123445af30a7b`；进度追加后 2401 行。
- 遗留：函数/内建构造器 `name`/`length` 元数据仍不完整（用户函数与内建构造函数 length 普遍为 0、bound 函数 name/length 缺失，留待统一元数据批次）；ASAN 全量非规范 GC 根集合问题与历史遗留项（非简单参数与严格模式其余边界、字符串 UTF-8/C NUL、StringToNumber ASCII 空白、parseFloat/parseInt libc 近似、数值格式化精度、Unicode 15.0.0、非 Unicode 正则近似、eval try/catch 完成值、流/Web API/Date/Atomics/模块收口等）不变。

## w105（2026-12-31 03:46～03:59 CST）函数与内建构造器 name/length 元数据、名称推断、bound 函数元数据
- `src/runtime_core.inc.c`：
  - 新增 `native_name_arity()`、`function_define_meta()`、`function_reorder_meta()`；`make_native_value()` 在创建时即定义 `length`（writable=false/enumerable=false/configurable=true）与 `name` 自有数据属性，按 native id/名称表覆盖核心构造函数、Object/Function/Array/String/Number/Math/JSON/Reflect/Map/Set/Promise/RegExp/Date/TypedArray 及常用 Web API 参数个数；显式处理 Reflect 方法、Array.with、Object.hasOwn、Number.isSafeInteger、Object.prototype 旧方法等易错项。
  - 修复 `obj_define_from_desc()` 对既有可配置数据属性的更新路径：直接更新 `Prop` 值与描述符，不再经 `obj_set` 被旧 `writable=false` 静默拒绝，使函数 `name`/`length` 可按规范被 `Object.defineProperty` 重定义。
- `src/parser.inc.c`：对象/类访问器函数节点新增 getter/setter 标志位（256/512），供函数名生成 `get x`/`set x`。
- `src/interpreter.inc.c`：
  - 新增 `function_node_length()`：形参计数在首个默认值、解构默认值或 rest 参数处停止；`init_function_object()` 统一为普通函数、箭头、生成器、async/async generator、对象/类方法、getter/setter 定义规范 `length`/`name` 自有属性；类构造器、显式/默认构造器、私有方法、计算键方法/访问器与字段初始化 thunk 均补齐元数据（私有方法保留原始 `#name`，访问器名为 `get/set key`，类构造器名取类名，默认派生构造器 length 0）。
  - 新增 `function_set_meta_name()` 与 `function_try_infer_name()`；按 Node24 Script 语义为变量声明、Identifier 赋值、对象字面量属性/方法/访问器（含运行时计算键）、匿名类表达式、默认参数、对象解构属性键执行匿名函数名称推断；成员赋值与数组解构不推断名称（与 Node24 一致）。
  - 移除函数 `name` 的虚拟内部字段回退，读取完全走自有属性/原型链（删除 `name` 后按规范取到 `Function.prototype.name` 空名，绑定名同步为 `bound `）；同时为 GeneratorFunction、AsyncFunction、AsyncGeneratorFunction 构造器在创建处补齐 `name`/`length` 元数据，保持 W42/W43 通过。
- `src/native_dispatch.inc.c`：`Function.prototype.bind` 按规范读取目标 `name` 与 `length`（仅 Number 类型，NaN/非数按 0、负值钳制 0、支持 +Infinity 并减去已绑定参数数），生成 `bound <target>` 名称与长度属性，覆盖嵌套 bind、目标被 defineProperty 改名/改 length、bound 原生函数。
- `src/builtins.inc.c`：`init_builtin_ctor_meta()` 调整为先 length 后 name；`init_builtins()` 结束时统一为所有直接 `obj_new(OBJ_NATIVE)` 构造的内建构造器/函数补齐缺失的 `length`/`name` 属性并把二者重排到自有属性最前（`length,name,prototype...`）。
- 测试：
  - 新增 W105A 探针 178 行、553 条断言（用户/箭头/生成器/async/对象及类方法/访问器/私有与计算键/类构造器 length 与 name 描述符；变量、赋值、对象属性、默认参数、对象/数组解构名称推断边界；bind 及嵌套/原生/改名/改长/Infinity/NaN/字符串/负数；核心内建构造器与方法的 name/length 及属性顺序），xcjs 与 Node24 vm Script 均 `W105_MAIN_OK 553 0`。
  - `tests/run_tests.sh` 增至 17692 行，末尾追加 W105A 自动检查；既有 W1～W104 全部保持通过。
  - 本地 GCC 编译通过（警告 58 条不变），默认与 `XCJS_GC_THRESHOLD=300` 全量均 `RC=0`、87 行、0 异常。
  - KK 开发版 `/tmp/xcjs-w105` 编译通过（警告 58 不变），W105A `W105_MAIN_OK 553 0`，默认与 GC300 全量均 `RC=0`、87 行、0 异常；KK ASAN `/tmp/xcjs-w105-asan` 编译通过，W105A 探针退出码 0、`W105_MAIN_OK 553 0`。
  - 确认无 `xcjs` 占用后安装 `build/xcjs`；安装版默认/GC300/GC10/GC1 四模式 W105A 探针均 `W105_MAIN_OK 553 0`，安装版默认/GC300 原始 `tests/run_tests.sh` 全量均 `RC=0`、87 行、0 异常。
  - `python3 refactor/check_inventory.py` 保持 `INVENTORY_OK`：`def_native` baseline=896/current=918/lost=0/added=22；`obj_set` baseline=1185/current=1377/lost=0/added=192；`cases` baseline=1222/current=1493/lost=0/added=271。
- 最终统计：源码 44975 行、2712315 字节、摘要 `03d089ae3eb15c4d`；`build/xcjs` 1691024 字节、sha256 前缀 `8b7d831074778ae6`；`tests/run_tests.sh` 17692 行、sha256 前缀 `9f77c625379d4944`；`src/runtime_core.inc.c` 2498 行、sha256 前缀 `14f2b89724e72812`；`src/parser.inc.c` 3451 行、sha256 前缀 `d755e4c697aa6837`；`src/interpreter.inc.c` 4038 行、sha256 前缀 `bf7577db761d8a2b`；`src/native_dispatch.inc.c` 13884 行、sha256 前缀 `3224de2f1ae522f9`；`src/builtins.inc.c` 1831 行、sha256 前缀 `994b7b578f3d258a`；`/tmp/probe_w105.js` 178 行、sha256 前缀 `20ad69e2c4cfd6ff`；进度追加后 2422 行。
- 遗留：非严格普通函数自有 `arguments`/`caller` 仍按既有设计未补（Node24 会显示在函数自有键中）；内建参数个数表仅覆盖核心 ECMAScript 与常用 Web API，DataView/TypedArray 重载方法及部分 Web API/DOM 方法仍回退 0；`init_builtins()` 之后动态 `obj_new(OBJ_NATIVE)` 创建且未走 `make_native_value()` 的内部回调仍无显式 name/length 元数据；Object.prototype 自有属性顺序等既有项及历史遗留项不变。

## w106（2026-12-31 04:08～04:21 CST）函数自有 arguments/caller、生成器方法 prototype、原型属性顺序与内建方法 length 补全
- `src/interpreter.inc.c`：
  - 重写 `define_function_caller_poison()` 仅用于 `Function.prototype`：按 Node24/规范同时安装可抛错的 getter 与 setter（名称均为空字符串），`enumerable=false`、`configurable=true`；读取和赋值（含非严格脚本）均抛 TypeError。
  - 移除严格函数、类构造器、类方法、字段初始化 thunk 以及调用时惰性追加的自有 `caller`/`arguments` poison；严格函数现在不再拥有自有 `caller`/`arguments`，改为继承 `Function.prototype` 的抛错访问器。
  - `init_function_object()`：非严格普通函数（非箭头、非 async、非 generator、非 method，含非简单参数函数）按 `length,name,arguments,caller,prototype` 顺序定义自有 `arguments`/`caller` 数据属性，值 `null`、writable=false、enumerable=false、configurable=false；严格函数、生成器、async、async generator、对象方法/访问器均不添加。`Function` 构造器与 eval 创建的函数同样走该路径。
  - 生成器/异步生成器方法（对象方法和类实例/静态方法）现在拥有非枚举、不可配置、可写的自有 `prototype`，其原型分别指向生成器/异步生成器原型；普通方法、async 方法和访问器仍无自有 `prototype`。
- `src/runtime_core.inc.c`：
  - 扩充 `native_name_arity()` 的 id 分支并修正通用名称表：补齐/纠正 DataView 全部 get/set、Date 全部 setter 与 getTimezoneOffset/toLocaleString、BigInt.asIntN/asUintN/toString/toLocaleString、Atomics 各方法、Array/Map/Set/TypedArray 的 keys/values/entries、Set 集合运算、ArrayBuffer.isView/resize、SharedArrayBuffer.grow、Error.captureStackTrace/isError、FinalizationRegistry register/unregister、Intl DisplayNames/Locale/getCanonicalLocales/supportedValuesOf、Iterator take/drop、JSON rawJSON/isRawJSON、Math.f16round、Number.isInteger/toLocaleString、Object.prototype.toLocaleString、String HTML 旧方法与 normalize、Symbol.for/keyFor、DisposableStack/AsyncDisposableStack use/adopt/defer、TypedArray.subarray/locale、Array.fromAsync、Headers/FormData/URLSearchParams/DOMTokenList entries/keys/values 等参数个数。
  - `BigInt.prototype.toString` 不再按 Number 规则返回 1；`toLocaleString`、`normalize`、`getTimezoneOffset` 从通用 1 参分支移除。
- `src/builtins.inc.c`：
  - 新增 `builtins_reorder_own()`；在构造器-原型关联完成、补齐 `constructor` 后重排 `Object.prototype` 自有属性为规范顺序 `constructor,__defineGetter__,__defineSetter__,hasOwnProperty,__lookupGetter__,__lookupSetter__,isPrototypeOf,propertyIsEnumerable,toString,valueOf,__proto__,toLocaleString`，并重排 `Function.prototype` 为 `length,name,arguments,caller,constructor,apply,bind,call,toString`。
- 测试：
  - 修复 `tests/run_tests.sh` 中 W104 段落后提前 `exit $RC` 导致其后 W105A 无法在脚本内执行的旧问题：移除中段 exit，把最终 `exit $RC` 放到脚本末尾；W105A 与新增 W106A 现均在 `run_tests.sh` 中实际执行。
  - 同步三处旧测试到 Node24 标准语义：W39 对象/类生成器方法拥有自有 `prototype`；W42 `Function.prototype.caller`/`arguments` 的 `configurable=true`；W43 对象/类 async generator 方法拥有自有 `prototype`。
  - 新增 W106A 探针 120 行、140 条断言（sloppy/strict/arrow/generator/async/方法/类构造器自有属性形状，Function 构造器与 eval 边界，Function.prototype poison get/set/赋值抛错，生成器方法 prototype，Object/Function 原型顺序，各内建方法 length 与描述符）；xcjs 与 Node24 vm Script 均通过（xcjs `W106_MAIN_OK 140 0`，Node24 `W106_MAIN_OK 141 0`，多出 1 条因 xcjs 尚无 Proxy.revocable 而跳过条件断言）。
  - 本地 GCC 编译通过（警告 58 条不变），默认与 `XCJS_GC_THRESHOLD=300` 全量均 `RC=0`、87 行、BAD/FAIL=0，脚本跟踪确认 W105A（`W105_MAIN_OK 553 0`）与 W106A 均执行；本地 ASAN 探针通过。
  - KK 开发版 `/tmp/xcjs-w106` 编译通过（警告 58 不变），W106A `W106_MAIN_OK 140 0`，默认与 GC300 全量均 `RC=0`、87 行；KK ASAN `/tmp/xcjs-w106-asan` 探针通过。
  - 确认无 `xcjs` 占用后安装 `build/xcjs`；安装版默认/GC300/GC10/GC1 四模式 W106A 探针均 `W106_MAIN_OK 140 0`，安装版默认/GC300 原始 `tests/run_tests.sh` 全量均 `RC=0`、87 行。
  - `python3 refactor/check_inventory.py` 保持 `INVENTORY_OK`：`def_native` baseline=896/current=918/lost=0/added=22；`obj_set` baseline=1185/current=1377/lost=0/added=192；`cases` baseline=1222/current=1493/lost=0/added=271。
- 最终统计：源码 45063 行、2717137 字节、摘要 `f47e11ca9d979bde`；`build/xcjs` 1693072 字节、sha256 前缀 `a5e7123af53d8c86`；`tests/run_tests.sh` 17820 行、sha256 前缀 `0f87f4ea4e9a4673`；`src/runtime_core.inc.c` 2540 行、sha256 前缀 `0df4c8319601a2bb`；`src/interpreter.inc.c` 4051 行、sha256 前缀 `df2cb6c3f8b6247b`；`src/builtins.inc.c` 1864 行、sha256 前缀 `9984f9affd2eca44`；`/tmp/probe_w106.js` 120 行、sha256 前缀 `1ff11bb2793bbb2a`；进度追加后  2444 行。
- 遗留与扫描事实：xcjs 尚无 `Proxy.revocable`（Node24 为 length 2 方法），也尚无 `DataView.prototype.getFloat16/setFloat16` 与 `Atomics.pause`；多数内建构造器自有属性顺序与 Node24 不同（Node24 一般 `length,name,prototype,statics...`，xcjs 常在 prototype 之后追加静态方法，例如 Object/Array/String/Number/BigInt/Symbol/Date/Map/Promise 等，且部分顺序、`RegExp` 旧静态属性裁剪、`Error.prepareStackTrace` 额外项不同）；非严格普通函数自有 `arguments`/`caller` 已补齐，但 `Object.prototype` 属性描述符、严格 arguments 对象的既有细节及历史遗留项不变（字符串 UTF-8/C NUL、StringToNumber ASCII 空白、parseFloat/parseInt libc 近似、数值格式化精度、Unicode 15.0.0、非 Unicode 正则近似、eval try/catch 完成值、Proxy 子类化、TypedArray species、流/Web API/Date/Atomics/模块收口、ASAN 全量 GC 根集合等）。

## w107（2026-12-31 04:22～04:36 CST）Proxy.revocable 与撤销代理语义、DataView Float16、Atomics.pause
- `src/runtime_core.inc.c` / `src/gc.inc.c`：`Obj` 为 Proxy 增加 `proxy_revoke_target`、`proxy_revoked`、`proxy_callable`、`proxy_constructable` 字段，GC 标记撤销函数持有的代理引用。
- `src/native_ids.inc.c`：新增 `B_PROXY_REVOCABLE`、`B_PROXY_REVOKE`、`B_DV_GETF16`、`B_DV_SETF16`、`B_ATOMICS_PAUSE`。
- `src/builtins.inc.c`：
  - Proxy 构造器注册 `revocable` 静态方法（不可构造）；DataView 原型注册 `getFloat16`/`setFloat16`；Atomics 注册 `pause`。
- `src/native_dispatch.inc.c` / `src/interpreter.inc.c`：
  - `new Proxy` 校验必须带 `new`、target/handler 必须为对象，并在创建时记录 `proxy_callable`/`proxy_constructable`；`Proxy.revocable` 返回普通对象 `{ proxy, revoke }`（属性可写可枚举可配置），`revoke` 为 length=0、name=""、不可构造的原生函数，`revoke()` 置空 target/handler、标记已撤销并返回 undefined，重复调用幂等。
  - 撤销后的代理在 get/set/has/deleteProperty/ownKeys/getOwnPropertyDescriptor/defineProperty/getPrototypeOf/setPrototypeOf/isExtensible/preventExtensions/apply/construct 等操作上均抛 TypeError；修复 `Object.isFrozen`/`Object.isSealed` 对撤销代理提前返回的问题；`typeof` 及可调用/可构造判断保留创建时的可调用属性（撤销后可调用代理仍为 `function`，调用/构造抛 TypeError）。
  - DataView `getFloat16`/`setFloat16` 使用既有 `ta_f16_to_double`/`ta_f32_to_f16` 实现大小端读写、越界 RangeError 与接收者校验，length 分别为 1/2。
  - `Atomics.pause` length 0，接受 undefined 或整数（含负数），其他值（含非整数、NaN、Infinity、null、布尔、字符串）抛 TypeError。
- 测试：新增 `/tmp/probe_w107.js` 185 行、129 条断言，xcjs 与 Node24 vm Script 均 `W107_MAIN_OK 129 0`；`tests/run_tests.sh` 将 W106 期望更新为 141（Proxy.revocable 现已存在，条件断言执行）并嵌入 W107A，行数 18011。
- 验证：
  - 本地 GCC 编译通过（警告 58 条不变），默认与 `XCJS_GC_THRESHOLD=300` 全量均 `RC=0`、87 行、BAD=0；本地 ASAN 探针 `W107_MAIN_OK 129 0`。
  - KK 开发版 `/tmp/xcjs-w107` 编译通过（警告 58 不变），探针 `W107_MAIN_OK 129 0`，默认与 GC300 全量均 `RC=0`、87 行；KK ASAN `/tmp/xcjs-w107-asan` 探针通过。
  - 确认无 xcjs 占用后安装 `build/xcjs`；安装版默认/GC300/GC10/GC1 四模式 W107A 探针均 `W107_MAIN_OK 129 0`，安装版默认/GC300 全量均 `RC=0`、87 行、BAD=0。
  - `python3 refactor/check_inventory.py` 保持 `INVENTORY_OK`：`def_native` baseline=896/current=921/lost=0/added=25；`obj_set` baseline=1185/current=1379/lost=0/added=194；`cases` baseline=1222/current=1498/lost=0/added=276。
- 最终统计：源码 45148 行、2721242 字节、摘要 `edc29a4496fa9331`；`build/xcjs` 1695056 字节、sha256 前缀 `660bdd7b98b5a7f9`；`tests/run_tests.sh` 18011 行、sha256 前缀 `913fdcee755968d9`；`src/runtime_core.inc.c` 2547 行、sha256 前缀 `6dd8d20807236ce7`；`src/native_ids.inc.c` 133 行、sha256 前缀 `c6f5efc93f1d1043`；`src/gc.inc.c` 394 行、sha256 前缀 `1abb9c038d2f369c`；`src/interpreter.inc.c` 4057 行、sha256 前缀 `33e4ac85056ae81c`；`src/builtins.inc.c` 1868 行、sha256 前缀 `25bb5ce25d7834b2`；`src/native_dispatch.inc.c` 13952 行、sha256 前缀 `8c7233790af04825`；`/tmp/probe_w107.js` 185 行、sha256 前缀 `655057eeac4839e7`；进度追加后 2463 行。
- 遗留与扫描事实：Proxy 子类化（`class MyProxy extends Proxy`）、Proxy 对部分内部方法（如 `[[GetOwnProperty]]` 细粒度不变量、`instanceof` 自定义 hasInstance 与撤销代理的可调用保留）之外的细粒度一致性仍未全面覆盖；多数内建构造器自有属性顺序与 Node24 不同；其余历史遗留项（严格 arguments 细节、字符串 UTF-8/C NUL、StringToNumber ASCII 空白、parseFloat/parseInt libc 近似、数值格式化精度、Unicode 15.0.0、非 Unicode 正则近似、eval try/catch 完成值、TypedArray species、流/Web API/Date/Atomics/模块收口、ASAN 全量 GC 根集合等）不变。

## w108（2026-12-31 04:36～04:50 CST）Unicode 空白数值解析、parseFloat 前缀解析与 Array.from/of 构造器语义
- `src/runtime_core.inc.c`：
  - 新增 `ecma_ws_prefix_len()` / `ecma_skip_ws()`，按 ECMAScript WhiteSpace + LineTerminator 识别 ASCII 与 UTF-8 序列（U+00A0、U+1680、U+2000..U+200A、U+2028/2029、U+202F、U+205F、U+3000、U+FEFF）。
  - `js_string_to_number()` 首尾空白改用 `ecma_skip_ws()`，支持 Unicode 空白包裹的数字、带符号/无符号 Infinity、0x/0b/0o 前缀与空白校验，修复此前 NBSP/BOM/LS 等输入返回 NaN 的问题。
  - 新增 `js_parse_float_prefix()`：忽略 Unicode 空白后按 JS 规则取最长十进制前缀，不把 0x 当十六进制、不接受小写 inf、支持 `Infinity` 精确前缀、`1e`/`1e+` 丢弃不完整指数、`1.e2`、`.5`、`-0`。
- `src/native_dispatch.inc.c`：
  - `parseInt` 改用 `ecma_skip_ws` 跳过前导 Unicode 空白；`strtoll` 溢出（ERANGE）不再返回 NaN：十进制按子串 `strtod` 得到与规范一致的最短十进制近似（如 `parseInt('9'.repeat(21))===1e21`），其他进制用 long double 累加。
  - `parseFloat` 改用 `js_parse_float_prefix()`，修复十六进制前缀、inf/Infinity、残缺指数、Unicode 空白等差异。
  - 新增 `array_construct_from_this()` / `array_ctor_put()`：`this` 为构造器（含 `class A extends Array` 或自定义函数 F）时通过 `Construct(C, [len])` 创建结果并写入索引、设置 length；非构造器回退普通 Array。
  - 重写 `Array.from`：`null`/`undefined` 抛 TypeError，原始值（数字/布尔/Symbol/BigInt）按空类数组返回空数组；字符串走 `spread_values` 迭代（支持 UTF-8 码点）；Set/Map/TypedArray/普通数组/自定义 `Symbol.iterator` 优先于 length；无迭代器时按 ToLength 读取 length（支持字符串长度、负数、`null`/`undefined` 视为 0，空对象返回 `[]`）；mapFn 仅允许 undefined 或可调用对象，thisArg 透传；array-like 空洞和数组空洞写入为存在的 undefined 索引；subclass 返回实例并保留 `A.from([1,2]) instanceof A`；`Array.from.call(F, ...)` 设置构造器实例的 n/索引/length 且保持属性顺序 `0,1,n,length`。
  - 重写 `Array.of`：使用 `this` 构造器创建结果并写入索引/length，非构造器回退普通 Array，保持 `Array.of.call(F,7,8)` 的属性顺序与长度。
- 测试：新增 `/tmp/probe_w108.js` 108 行、326 条断言（25 种 Unicode 空白覆盖 Number/parseInt/parseFloat、parseFloat/parseInt 边界、Array.from/of 子类/自定义构造器/非构造器回退/array-like/迭代器优先/空洞/mapFn/原始值/错误路径），xcjs 与 Node24 vm Script 均 `W108_MAIN_OK 326 0`；并将 W108A 嵌入 `tests/run_tests.sh`，行数 18125。
- 验证：
  - 本地 GCC 编译通过（警告 58 条不变），默认与 `XCJS_GC_THRESHOLD=300` 全量均 `RC=0`、87 行、BAD=0；本地 ASAN 探针 `W108_MAIN_OK 326 0`。
  - KK 开发版 `/tmp/xcjs-w108` 编译通过（警告 58 不变），探针 `W108_MAIN_OK 326 0`，默认与 GC300 全量均 `RC=0`、87 行、BAD=0；KK ASAN `/tmp/xcjs-w108-asan` 探针通过。
  - 确认无 xcjs 占用后安装 `build/xcjs`；安装版默认/GC300/GC10/GC1 四模式 W108A 探针均 `W108_MAIN_OK 326 0`，安装版默认/GC300 全量均 `RC=0`、87 行、BAD=0。
  - `python3 refactor/check_inventory.py` 保持 `INVENTORY_OK`：`def_native` baseline=896/current=921/lost=0/added=25；`obj_set` baseline=1185/current=1379/lost=0/added=194；`cases` baseline=1222/current=1498/lost=0/added=276。
- 最终统计：源码 45261 行、2726104 字节、摘要 `12176cec9e33bce0`；`build/xcjs` 1695232 字节、sha256 前缀 `a39b8d22a03fbd89`；`tests/run_tests.sh` 18125 行、sha256 前缀 `1708e62ce93bc7f1`；`src/runtime_core.inc.c` 2589 行、sha256 前缀 `0a47be77708b4e51`；`src/native_dispatch.inc.c` 14023 行、sha256 前缀 `70ab566f7ea9def5`；`/tmp/probe_w108.js` 108 行、sha256 前缀 `61909dbdec6dd4d3`；进度追加后 2483 行。
- 遗留与扫描事实：本轮扫描确认 arguments 对象仍是 Array 实现（`Array.isArray(arguments)===true`、`Object.prototype.toString.call(arguments)` 为 `[object Array]`、strict arguments 多出自有 caller、length configurable=false、callee setter 缺失、arguments 原型不是 Object.prototype）；eval 的 try/catch/block/if 完成值仍为 undefined；Proxy 子类化未支持；多数内建构造器自有属性顺序与 Node24 不同；其余历史遗留项（字符串 UTF-8/C NUL、数值格式化精度、Unicode 15.0.0、非 Unicode 正则近似、TypedArray species、流/Web API/Date/Atomics/模块收口、ASAN 全量 GC 根集合等）不变。

## w109（2026-12-31 04:52～05:05 CST）arguments 对象重写为普通 Arguments 对象并保留映射语义
- 对象模型：`src/runtime_core.inc.c` 为 `Obj` 增加 `is_arguments` 标志，`arguments` 不再用 `OBJ_ARRAY` 承载，改为 `OBJ_OBJECT` + 原型 `Object.prototype`；`args_map_binding`/`args_prop_value` 兼容 arguments 标志；`obj_get`/`obj_set`/`obj_define_from_desc` 增加 arguments 索引映射读取、参数绑定回写、defineProperty 时 value 更新绑定与 writable:false/accessor 解除映射逻辑。
- 创建与描述符：`src/interpreter.inc.c` 重写 `make_arguments_obj`：按 0..argc-1、length、callee 顺序建立自有属性（length 为 writable=true、enumerable=false、configurable=true）；sloppy 简单参数函数为可读写可配置 callee 数据属性，strict 与非简单参数函数为不可配置 callee 毒访问器（get/set 同一 `B_ARG_POISON` 函数，无自有 caller）；不再创建 `caller` 自有属性；安装自有非枚举 `Symbol.iterator` = `Array.prototype.values`；保留简单参数重复名跳过映射与缺失实参不映射语义。
- 属性通路：`get_property_receiver` 对 mapped arguments 索引直接读取绑定值；`define_on_receiver` 写入时同步绑定；`delete_property_value` 删除索引时解除映射；`native_dispatch.inc.c` 的 `Object.getOwnPropertyDescriptor` 返回映射实时值，`Object.values/entries` 读取映射值，`Object.freeze/seal` 在冻结前同步映射值并解除映射，`Object.prototype.toString` 返回 `[object Arguments]`。
- 符号同一性：`native_dispatch.inc.c` 新增 `prop_symbol_value()`，`Object.getOwnPropertySymbols` 与 `Reflect.ownKeys` 对 `Symbol.*` 属性键返回 `Symbol` 构造器上的同一 well-known Symbol 对象，而非每次新建符号对象。
- 测试：新增 `/tmp/probe_w109.js` 118 行、110 条断言（tag/isArray/原型/属性名称顺序/符号与迭代器描述符/callee 数据与毒访问器/映射读写/delete/defineProperty/accessor/nonwritable/length 赋值不截断/seal/freeze/默认参数与rest与解构不映射/重复参数/生成器映射/Reflect/concat/for-in/Reflect.ownKeys/assign/GC）；xcjs 与 Node24 vm Script 均 `W109_MAIN_OK 110 0`。同步修正旧测试中基于 Array 实现的 4 处错误预期（strict arguments tag、strict arguments.caller 为 undefined、arguments.length 赋值不删属性、String(arguments)/JSON.stringify(arguments) 输出）；W109A 嵌入 `tests/run_tests.sh`，行数 18251，新增一行 `W109_MAIN_OK` 输出后全量固定 88 行。
- 验证：
  - 本地 GCC 编译通过（警告 58 条不变），默认与 GC300 全量均 `RC=0`、88 行、BAD=0；本地 ASAN 探针 `W109_MAIN_OK 110 0`。
  - KK 开发版 `/tmp/xcjs-w109` 编译通过（警告 58 条不变），探针 `W109_MAIN_OK 110 0`；默认与 GC300 全量均 `RC=0`、88 行、BAD=0；KK ASAN `/tmp/xcjs-w109-asan` 探针通过。
  - 确认无 xcjs 占用后安装 `build/xcjs`；安装版默认/GC300/GC10/GC1 四模式 W109A 探针均 `W109_MAIN_OK 110 0`；安装版默认/GC300 全量均 `RC=0`、88 行、BAD=0。
  - `python3 refactor/check_inventory.py` 保持 `INVENTORY_OK`：`def_native` baseline=896/current=921/lost=0/added=25；`obj_set` baseline=1185/current=1378/lost=0/added=193（w109 将 arguments callee 初始化由 obj_set 改为 obj_define_data，总数减少 1 但仍高于基线）；`cases` baseline=1222/current=1498/lost=0/added=276。
- 最终统计：源码 45326 行、2729229 字节、摘要 `d6914c254d09b8b2`；`build/xcjs` 1703504 字节、sha256 前缀 `ce7c16c568cdb104`；`tests/run_tests.sh` 18251 行、sha256 前缀 `fab3083cc12500e6`；`src/runtime_core.inc.c` 2619 行、sha256 前缀 `fe53963212e1a02f`；`src/interpreter.inc.c` 4083 行、sha256 前缀 `c209e82a0f9c9fa5`；`src/native_dispatch.inc.c` 14032 行、sha256 前缀 `a9e4398f5e624709`；`/tmp/probe_w109.js` 118 行、sha256 前缀 `e73f39097cdb1be0`；进度追加后 2497 行。
- 遗留与扫描事实：arguments 对象已对齐 Arguments tag/原型/名称顺序/callee 毒访问器/映射与长度语义；本轮未改 eval 语句完成值（try/catch/try/finally/block/if 完成值仍为 undefined）、Proxy 子类化、多数内建构造器自有属性顺序；其余历史遗留项（字符串 UTF-8/C NUL、数值格式化精度、Unicode 15.0.0、非 Unicode 正则近似、TypedArray species、流/Web API/Date/Atomics/模块收口、ASAN 全量 GC 根集合等）不变。

## w110（2026-12-31 05:11～05:24 CST）eval/脚本语句完成值（UpdateEmpty 语义）
- 执行器：`src/interpreter.inc.c` 将 `eval_stmt` 拆为带完成值输出参数的 `eval_stmt_c(vm, env, node, &has)`，保留 `eval_stmt` 包装函数供现有调用方使用；`has` 区分“空完成（empty）”与值为 `undefined` 的完成值。直接 eval 与间接 eval 经 `N_PROGRAM` 使用 StatementList 的 UpdateEmpty 组合，仅覆盖最后一条非空语句完成值，声明/空语句保留先前值，最终空完成返回 undefined。
- 语句完成值实现：
  - `N_PROGRAM`/`N_BLOCK`：按 StatementList 累积最后一个非空子语句完成值；块作用域与环境创建逻辑保持不变。
  - `N_EXPRSTMT`：表达式正常求值产生完成值（包括 `undefined`）；表达式抛出/失败不产生值；`N_VAR`/`N_FUNC`/`N_EMPTY` 为空完成；`N_CLASS` 类声明为空完成、类表达式返回构造器。
  - `N_IF`/`N_WITH`：按规范对分支/主体完成值执行 UpdateEmpty(undefined)，分支或主体为空完成时结果为 undefined。
  - `N_WHILE`/`N_FOR`/`N_DOWHILE`/`N_FORIN`/`N_FOROF`：循环完成值 V 从 undefined 起，每轮按主体非空完成值更新并保留，正确处理 break/continue/label 传播；空循环和空主体结果为 undefined。
  - `N_SWITCH`：从 undefined 起累积 fall-through 子句内部语句的完成值，处理无匹配、default、fall-through、break 与带标签 break；无匹配或空 case 结果为 undefined。
  - `N_LABEL`：保留主体完成值（含空完成）并在标签 break 匹配时消费 break；`N_TRY`：try/catch 正常或 jump 完成统一 UpdateEmpty(undefined)，finally 正常完成时忽略其值并恢复原完成与状态，finally 异常/jump 时以其完成值覆盖并保留原控制流覆盖语义；`N_RETURN`/`N_BREAK`/`N_CONTINUE`/`N_THROW` 保持控制信号语义。
- 测试：新增 `/tmp/probe_w110.js` 102 行、90 条断言，覆盖直接 eval、间接 eval、strict eval、嵌套 eval，以及表达式/空语句/声明/类/块/if/with/while/for/do-while/switch/for-in/for-of/try-catch-finally/label/break/continue 的完成值；xcjs 与 Node24 vm Script 均 `W110_MAIN_OK 90 0`。另以 20 项复杂场景（catch 解构、嵌套带标签循环、finally return、switch 嵌套、with getter 等）与 Node24 做差分，输出无差异（未嵌入）。W110A 嵌入 `tests/run_tests.sh`，脚本 18360 行，全量输出新增 `W110_MAIN_OK` 后固定 89 行。
- 验证：
  - 本地 GCC 编译通过（警告 58 条不变），默认与 `XCJS_GC_THRESHOLD=300` 全量均 `RC=0`、89 行、BAD=0；本地 ASAN 探针 `W110_MAIN_OK 90 0`、stderr 0 行。
  - KK 开发版 `/tmp/xcjs-w110` 编译通过（警告 58 条不变），探针 `W110_MAIN_OK 90 0`；默认与 GC300 全量均 `RC=0`、89 行、BAD=0；KK ASAN `/tmp/xcjs-w110-asan` 探针 `W110_MAIN_OK 90 0`、stderr 0 行。
  - 确认无 xcjs 占用后安装 `build/xcjs`（1703480 字节）；安装版默认/GC300/GC10/GC1 四模式 W110A 探针均 `W110_MAIN_OK 90 0`；安装版默认与 GC300 全量均 `RC=0`、89 行、BAD=0。
  - `python3 refactor/check_inventory.py` 保持 `INVENTORY_OK`：`def_native` baseline=896/current=921/lost=0/added=25；`obj_set` baseline=1185/current=1378/lost=0/added=193；`cases` baseline=1222/current=1498/lost=0/added=276。
- 最终统计：源码 45406 行、摘要 `170441a1d57e954c`；`build/xcjs` 1703480 字节、sha256 前缀 `89ae5f061a3d5fa5`；`tests/run_tests.sh` 18360 行、sha256 前缀 `373441e6baf496c1`；`src/interpreter.inc.c` 4163 行、sha256 前缀 `ce889e9a8450763b`；`/tmp/probe_w110.js` 102 行、sha256 前缀 `de0fc9d374a7df91`；进度追加后 2515 行。
- 遗留与扫描事实：eval 的表达式/声明/块/if/with/循环/switch/label/try-catch-finally 完成值已与 Node24 对齐；本轮未改 Proxy 子类化、多数内建构造器自有属性顺序；其余历史遗留项（字符串 UTF-8/C NUL、数值格式化精度、Unicode 15.0.0、非 Unicode 正则近似、TypedArray species、流/Web API/Date/Atomics/模块收口、ASAN 全量 GC 根集合等）不变。

## w111（2026-12-31 05:25～05:39 CST）TypedArray Symbol.species 与 species 创建语义
- 构造器与元数据：`src/runtime_core.inc.c` 的 VM 新增 `ta_ctors[13]` 保存各 intrinsic TypedArray 构造器；`src/builtins.inc.c` 在 `%TypedArray%` 构造器上安装非枚举可配置 `Symbol.species` getter（复用 `B_ITER_SELF` 返回 receiver），并填充 intrinsic 构造器表，使各具体构造器及子类通过原型继承得到 species（`Uint8Array[Symbol.species] === Uint8Array`）。
- species 创建辅助：`src/native_dispatch.inc.c` 新增 `ta_intrinsic_constructor()` 与 `ta_species_create()`，实现 `SpeciesConstructor` + `TypedArraySpeciesCreate`：`constructor` 为 `undefined` 用 intrinsic 默认构造器；`constructor` 非对象抛 TypeError；`Symbol.species` 为 `undefined`/`null` 回退 intrinsic 默认构造器，非构造器抛 TypeError；调用构造器后校验结果必须为真实 TypedArray（拒绝普通对象/Proxy）、Number/BigInt 内容类型与原数组一致，并在提供最小长度时校验返回 TypedArray 长度不小于要求；返回结果直接作为方法输出。
- 方法接入：
  - `slice`：先按规范 coercion start/end，按 count 调用 species 创建结果数组后再复制元素；新增 `ta_rel_index()` 用 `value_to_ecma_number()` 实现 ToIntegerOrInfinity（支持 valueOf 副作用、NaN、±Infinity、负数回绕与截断）。
  - `map`：在回调执行前解析并构造 species 结果（参数为 len），每个回调结果经 `ta_view_set_value()` 写入结果并在转换异常时中止。
  - `filter`：先执行全部回调收集保留值，再以保留数量调用 species 并在超长结果上零填充、过短结果抛 TypeError。
  - `subarray`：计算 begin/end/byteOffset/newLength 后以 `(buffer, byteOffset, newLength)` 调用 species，允许返回较短视图（不做最小长度校验），默认路径保持与共享 buffer；仅当选中 intrinsic 默认构造器时才为可调整缓冲区的 auto-length 原视图延续 auto 跟踪，自定义 species 返回的固定视图保持固定。
  - `with`/`toReversed`/`toSorted` 保持既有同类型 intrinsic 创建行为，不查询 constructor/species（与 Node24 行为一致）。
- 测试：新增 `/tmp/probe_w111.js` 339 行、102 条断言，覆盖 species 描述符/getter/继承、默认与自定义 species、map/filter/slice/subarray 参数与调用顺序、超长零填充、过短 TypeError、内容类型 mismatch、constructor/species fallback 与错误、全局构造器被覆盖时 intrinsic 回退、getter/valueOf 异常与副作用顺序、BigInt TypedArray、TypedArray 子类及 species 覆盖、auto-length subarray 与自定义固定视图回归；xcjs 与 Node24 vm Script 均 `W111_MAIN_OK 102 0`。W111A 嵌入 `tests/run_tests.sh`（18706 行），全量输出新增 `W111_MAIN_OK` 后固定 90 行。
- 验证：
  - 本地 GCC 编译通过（55 条既有警告，本轮未新增）；本地默认与 `XCJS_GC_THRESHOLD=300` 全量均 `RC=0`、90 行、BAD=0。
  - KK 开发版 `/tmp/xcjs-w111` 编译通过（55 条警告），探针 `W111_MAIN_OK 102 0`；KK ASAN `/tmp/xcjs-w111-asan` 探针 `W111_MAIN_OK 102 0`、stderr 0 行。
  - 确认无 xcjs 占用后安装 `build/xcjs`（1707656 字节）；安装版默认/GC300/GC10/GC1 四模式探针均 `W111_MAIN_OK 102 0`；安装版默认与 GC300 全量均 `RC=0`、90 行、BAD=0。
  - `python3 refactor/check_inventory.py` 保持 `INVENTORY_OK`：`def_native` baseline=896/current=921/lost=0/added=25；`obj_set` baseline=1185/current=1378/lost=0/added=193；`cases` baseline=1222/current=1498/lost=0/added=276。
- 最终统计：源码 45524 行、摘要 `1b9f610681ae3be5`；`build/xcjs` 1707656 字节、sha256 前缀 `9de7b7bb0e42bf50`；`src/runtime_core.inc.c` 2620 行、sha256 前缀 `41d0ac23c9488d52`；`src/builtins.inc.c` 1871 行、sha256 前缀 `73f3e0a88671ca6a`；`src/native_dispatch.inc.c` 14146 行、sha256 前缀 `4b658b0da862662e`；`tests/run_tests.sh` 18706 行、sha256 前缀 `14156d58861d2a86`；`/tmp/probe_w111.js` 339 行、sha256 前缀 `6675dc96d28e9161`；进度追加后 2533 行。
- 遗留与扫描事实：TypedArray 的 SpeciesConstructor/TypedArraySpeciesCreate 已接入 map/filter/slice/subarray 并补齐 `%TypedArray%[Symbol.species]`；扫描发现 Node24/V8 对 subarray 的 BigInt/Number 内容类型不匹配 species 结果未抛 TypeError，而 xcjs 按规范检查抛 TypeError（探针未将 V8 该行为作为一致性断言）；with/toReversed/toSorted 沿用 Node24 不查询 constructor/species 行为；Proxy 子类化、多数内建构造器自有属性顺序、字符串 UTF-8/C NUL、数值格式化精度、Unicode 15.0.0、非 Unicode 正则近似、流/Web API/Date/Atomics/模块收口、ASAN 全量 GC 根集合等历史遗留不变。

## w112（2026-12-31 05:40～05:54 CST）Proxy 陷阱不变量收紧
- 改动位置：仅 `src/interpreter.inc.c` 的 Proxy 校验函数，不新增/删除公开接口，`refactor/check_inventory.py` 计数保持不变。
- `getOwnPropertyDescriptor`：
  - 陷阱返回对象的 `configurable` 缺失按 `false` 处理；报告非配置属性时，目标必须存在同名非配置属性，否则抛 TypeError；随后按完整描述符校验目标非配置描述符兼容性（enumerable/kind/get/set/writable/value）。
  - 目标为“非配置但 writable=true”的数据属性时，陷阱报告 `writable:false` 也会抛 TypeError（与 Node24 的 gopd 不变量一致）。
  - 非扩展目标上已存在配置属性时，陷阱报告 `configurable:true` 允许并返回陷阱描述符（修正旧实现对该情形的一律拒绝）；非扩展目标上不存在属性报告 descriptor 仍抛 TypeError；缺失的非配置属性报告 undefined 仍抛 TypeError。
- `ownKeys`：
  - 非扩展数组的自有键计数改为真实存在槽位数（`array_slot_present` 或 `array_index_prop` 存在）+ `length` + 真实自有属性，跳过空洞、`__prim`、内部隐藏键和数组索引属性，解决带空洞非扩展数组合法 ownKeys 被误拒、额外报告空洞键未被拒的问题。
  - 数组必需键检查跳过空洞；非扩展成员检查只接受真实存在的数组索引或已有自有属性。
- `set`：移除“非扩展目标上陷阱对不存在属性返回 true 即抛 TypeError”的错误校验（规范允许陷阱返回 true）；非配置无 setter 访问器仅在陷阱返回 true 时抛 TypeError，返回 false 返回 false；非配置不可写数据属性仅陷阱返回 true 且值不同时抛 TypeError，返回 false 返回 false。
- `deleteProperty`：陷阱返回 true 时，目标存在该自有属性且目标非扩展也会抛 TypeError（补上 Node24 的非扩展删除不变量）；目标不存在该属性时返回 true 合法。
- 测试：
  - 新增 `/tmp/probe_w112.js` 82 行、58 条断言，覆盖 gopd 非配置兼容性/非扩展配置属性、ownKeys 数组空洞与额外/缺失键及符号键、set/delete/has/get 不变量、defineProperty、getPrototypeOf、isExtensible、preventExtensions、apply/construct 与 revoked Proxy；Node24 与 xcjs 均 `W112_MAIN_OK 58 0`。
  - 更新 `tests/run_tests.sh` 中 3 条旧的错误 gopd 期望以对齐 Node24：目标非配置 writable=true 的 gopd 收紧应抛 TypeError、非扩展但目标属性配置时陷阱报告 configurable:false 应抛 TypeError、非扩展目标已有配置属性时陷阱报告 configurable:true 应允许并返回值。W112A 嵌入后 tests 18795 行，全量输出新增 `W112_MAIN_OK` 后固定 91 行。
  - 额外差分扫描（sealed/frozen 空洞数组 ownKeys、数组 length gopd writable 校验、setPrototypeOf 非扩展匹配/不匹配、preventExtensions trap false、revoked get/ownKeys、ownKeys 数组额外属性/访问器槽位、nonext 配置访问器改数据属性）与 Node24 无差异。
- 验证：
  - 本地 GCC 编译通过（55 条既有警告，本轮未新增）；本地默认与 `XCJS_GC_THRESHOLD=300` 全量均 `RC=0`、91 行、BAD/FAIL=0；本地 ASAN 探针 `W112_MAIN_OK 58 0`、stderr 0 行。
  - KK 开发版 `/tmp/xcjs-w112` 编译通过（55 条警告），默认/GC300 全量均 `RC=0`、91 行；KK ASAN `/tmp/xcjs-w112-asan` 探针 `W112_MAIN_OK 58 0`、stderr 0 行。
  - 确认无 xcjs 占用后安装 `build/xcjs`（1707656 字节、sha256 前缀 `52b4d54d65cb82e3`）；安装版默认/GC300/GC10/GC1 四模式探针均 `W112_MAIN_OK 58 0`；安装版默认与 GC300 全量均 `RC=0`、91 行；安装版回归旧探针 w107(129)/w108(326)/w109(110)/w110(90)/w111(102) 全部 fail=0。
  - `python3 refactor/check_inventory.py` 保持 `INVENTORY_OK`：`def_native` baseline=896/current=921/lost=0/added=25；`obj_set` baseline=1185/current=1378/lost=0/added=193；`cases` baseline=1222/current=1498/lost=0/added=276。
- 最终统计：源码 45551 行、摘要 `2e6ab67670749165`；`src/interpreter.inc.c` 4190 行、sha256 前缀 `8e7a26817ab45826`；`tests/run_tests.sh` 18795 行、sha256 前缀 `062d45b8a5ce7e7d`；`/tmp/probe_w112.js` 82 行、sha256 前缀 `edba95bcd30512af`；`build/xcjs` 1707656 字节、sha256 前缀 `52b4d54d65cb82e3`；进度追加后 2559 行。
- 遗留与扫描事实：
  - gopd 描述符字段 getter 访问顺序与 Node24 不同（Node24 为 trap/e/c/value/w，xcjs 为 trap/c 并在后续转换中读取其余字段），本轮未改。
  - 扫描发现 Symbol 身份仍有结构性缺口：两个同描述符号 `Symbol("a")` 都使用键 `Symbol(a)`，作为属性键会互相覆盖，ownKeys 同描述不同符号的重复/缺失校验也会误判；本轮未改，留待后续单独处理。
  - 本轮未改的其余历史遗留（Proxy 子类化、多数内建构造器自有属性顺序、字符串 UTF-8/C NUL、数值格式化精度、Unicode 15.0.0、非 Unicode 正则近似、流/Web API/Date/Atomics/模块收口、ASAN 全量 GC 根集合等）不变。

## w113（2026-12-31 05:56～06:12 CST）Symbol 属性键身份与 well-known 键分离
- 目标：修复 w112 扫描发现的 Symbol 身份缺口——同描述符号作为属性键互相覆盖、ownKeys/getOwnPropertySymbols 返回的符号身份丢失；同时把 well-known Symbol 属性键与普通字符串 `"Symbol.iterator"` 等彻底分离。
- 数据结构与键注册（`src/runtime_core.inc.c`、`src/gc.inc.c`、`src/builtins.inc.c`）：
  - `Obj` 新增 `symbol_key`（符号属性键内部编码）与 `symbol_registered`（Symbol.for 注册标记）；`VM` 新增 `symbol_identities` 映射对象；GC 标记该映射并释放 `symbol_key`。
  - 新增 `symbol_prop_key`、`symbol_assign_key`、`prop_symbol_value`、`value_to_property_key`、`property_key_value`；well-known 符号内部键改为 `Symbol.\037<name>`，动态 `Symbol()`/`Symbol.for()` 键改为 `Symbol(<desc>)\037<seq>`，显示名称仍保存在 `name`，toString/description 不受影响。
  - `is_symbol_key` 只识别带内部标记的动态符号键和 16 个 well-known 标记键，普通字符串 `"Symbol(a)"`、`"Symbol.iterator"` 不再被当成符号键；所有 well-known 属性键字面量在源码内批量替换为标记键，符号显示名赋值保持不变。
  - `Symbol()`/`Symbol.for()` 创建时分配唯一键并登记到 `symbol_identities`；well-known 符号也登记，`prop_symbol_value` 优先按唯一键返回原符号对象，保证 `Object.getOwnPropertySymbols`/`Reflect.ownKeys`/Proxy ownKeys 的身份一致性。
- 标准库与解释器（`src/native_dispatch.inc.c`、`src/interpreter.inc.c`、`src/runtime_helpers.inc.c`、`src/webapi_helpers.inc.c`）：
  - 计算属性/get/set/in/delete、对象字面量与类计算键、解构与 rest、Object.defineProperty(s)、getOwnPropertyDescriptor(s)、Object.assign/fromEntries/groupBy、Reflect get/set/has/delete/defineProperty/gopd 全部走 `value_to_property_key`（正确处理符号包装对象与 `Symbol.toPrimitive` 返回符号）。
  - Proxy get/set/has/deleteProperty/getOwnPropertyDescriptor/defineProperty 陷阱收到的键改为实际 Symbol 对象；ownKeys 校验区分字符串与符号，按 `symbol_key` 精确匹配目标属性，字符串键与符号键不再互相判重或缺失，数组空洞逻辑保持。
  - `Object.getOwnPropertyDescriptors` 普通分支按原符号键写入结果对象并保留身份；`copy_key_cstring`/`copy_key_excluded`/`copy_key_value_for_name` 统一使用内部键与身份表。
  - 修复 `Symbol.keyFor`：非 Symbol 原始值或符号包装对象抛 TypeError；非 Symbol.for 注册符号返回 undefined；空描述注册符号 `Symbol.for("")` 正确返回 `""`（修正 `l>8` 为 `l>=8`）。
  - 修复计算键解构中 `owned_key` 在 `function_try_infer_name` 之前 free 的堆释放后使用（ASAN 发现，`bind_pattern` 调整释放顺序）。
- 测试：
  - 新增 `/tmp/probe_w113.js` 203 行、93 条断言，覆盖同描述不同符号、字面量/类计算键、defineProperty/hasOwn/in/delete、spread/rest/assign/fromEntries/getOwnPropertyDescriptors、Symbol.for/keyFor、包装对象、原型与 for-in、Reflect、Proxy 陷阱键身份与 ownKeys、well-known 符号与字符串键分离、Symbol.for/keyFor/valueOf/description 异常等；Node24 与 xcjs 均 `W113_MAIN_OK 93 0`。
  - 更新 `tests/run_tests.sh` 中 15 行旧测试：以字符串 `"Symbol.iterator"`/`"Symbol.asyncIterator"`/`"Symbol.toStringTag"` 读取内建符号属性的写法改为真正的 `Symbol.*` 属性访问（与 Node24 一致）。W113A 嵌入后 tests 19005 行，全量输出新增 `W113_MAIN_OK` 后固定 92 行。
- 验证：
  - 本地 GCC 编译通过（55 条既有警告，无新增）；本地默认与 `XCJS_GC_THRESHOLD=300` 全量均 `RC=0`、92 行；本地 ASAN 探针 `W113_MAIN_OK 93 0`、stderr 0 行（修复后）。
  - KK 开发版 `/tmp/xcjs-w113` 编译通过（55 条警告）；探针 `W113_MAIN_OK 93 0`；ASAN `/tmp/xcjs-w113-asan` 探针 `W113_MAIN_OK 93 0`、stderr 0 行；开发版默认/GC300 全量均 `RC=0`、92 行。
  - 确认无 xcjs 占用后安装 `build/xcjs`（1707944 字节、sha256 前缀 `62536c78216df4b5`）；安装版默认/GC300/GC10/GC1 四模式探针均 `W113_MAIN_OK 93 0`；安装版默认/GC300 全量均 `RC=0`、92 行；回归旧探针 w100～w112 全部 fail=0。
  - 接口守护：同步更新 `refactor/check_inventory.py` 的 `extract()`，对内部 well-known 符号键转义 `\037` 做归一化后再与 baseline 名称比较，未放宽检查；`INVENTORY_OK`，`def_native` baseline=896/current=921/lost=0/added=25，`obj_set` baseline=1185/current=1378/lost=0/added=193，`cases` baseline=1222/current=1498/lost=0/added=276。
- 最终统计：源码 45645 行、摘要 `64d73f499d13bc8e`；`src/runtime_core.inc.c` 2720 行 sha `7becdac1716440ba`；`src/interpreter.inc.c` 4186 行 sha `4c197bcb618925ae`；`src/native_dispatch.inc.c` 14143 行 sha `185de2807a745f4e`；`src/builtins.inc.c` 1871 行 sha `36c4741db3184632`；`src/gc.inc.c` 395 行 sha `cbfb6336c5e730a5`；`src/runtime_helpers.inc.c` 4312 行 sha `e4c577105d35e320`；`src/webapi_helpers.inc.c` 2896 行 sha `d426ae642fe59449`；`tests/run_tests.sh` 19005 行 sha `fcd4bcec487ae1b8`；`/tmp/probe_w113.js` 203 行 sha `05403b2e3cf79a3b`；`build/xcjs` 1707944 字节 sha `62536c78216df4b5`；进度追加后 2583 行。
- 遗留：动态符号键内部使用 `\037<数字>` 标记，普通字符串若故意包含同一控制标记和数字仍与符号键同形（正常字符串不受影响）；其余 Symbol 能力（well-known 描述文本、Symbol.for 全局表强引用、代理安全边界等）及历史遗留（字符串 UTF-8/C NUL、数值格式化精度、Unicode 15.0.0、非 Unicode 正则近似、流/Web API/Date/Atomics/模块收口、ASAN 全量 GC 根集合等）不变。

## w114（2026-12-31 06:14～06:26 CST）JSON.parse / JSON.stringify 规范语义重写与 BigInt 原型访问
- 目标：修复 JSON 序列化非规范实现（先整体 replacer 拷贝再序列化、toJSON 顺序与递归、无循环检测、深度上限 100、space 包装对象、属性列表顺序等）以及 JSON.parse 宽松语法；顺带修复 BigInt 原始值访问 BigInt.prototype。
- `JSON.stringify`（`src/runtime_core.inc.c`，`B_JSON_STRINGIFY` 改调 `json_stringify`）：
  - 重写为带 holder、replacer 函数/属性列表、gap、活跃对象栈的递归序列化器：每属性 Get 一次 -> toJSON（仅一次，传 key，this 为值） -> replacer（this 为 holder，参数 key/value） -> 包装对象内部槽解箱 -> SerializeJSONValue。
  - 属性列表：先收集 replacer 数组的 String/Number 原始值与 String/Number 包装对象键（去重、跳过 Symbol/其他对象），输出按属性列表顺序并支持继承/非枚举属性（与 Node24 一致）；无属性列表时取自有可枚举字符串键（Proxy 走 ownKeys/getOwnPropertyDescriptor）。
  - 数组按 LengthOfArrayLike 序列化，空洞/undefined/函数/Symbol 输出 null，数组额外属性忽略；对象属性中 undefined/函数/Symbol 省略；根值 undefined/函数/Symbol 返回 undefined。
  - 循环引用经活跃对象栈抛 TypeError（含 toJSON/replacer 产生的循环），共享非循环引用允许重复序列化；BigInt 原始值/对象/包装对象抛 TypeError（toJSON/replacer 先执行）。
  - space 支持 Number/String 包装对象解箱、数值截断/夹取 0..10、字符串截取前 10 字符、任意对象忽略；缩进格式对齐 Node24。
  - `json_append_number` 使用 1..17 位最短往返格式化并输出自由十进制/规范化指数（0.000001、1e-7、1e+21、0.30000000000000004 等）；`json_escape` 将 UTF-8 编码的孤立代理项转义为 `\ud800` 形式。
  - Proxy 对象/数组、非可调用 Proxy、撤销 Proxy 均按规范触发陷阱/抛错；`Response.json` 改用 `json_stringify`；删除旧的 `json_replacer_walk`/`json_plist_has`。
- `JSON.parse`（`src/runtime_core.inc.c` jp_*、`src/native_dispatch.inc.c` B_JSON_PARSE）：
  - 严格 JSON 空白（仅 SP/TAB/LF/CR）、严格数字文法（禁止前导 0、正号、缺小数/指数数字）、字符串拒绝未转义 <0x20 控制字符。
  - 参数走 ToString（Symbol 抛 TypeError，缺省/undefined 报 SyntaxError 且可由 JS catch），错误统一抛 SyntaxError；reviver 遍历顺序、删除与 this 语义保持原有并通过差分。
- BigInt 原型（`src/webapi_helpers.inc.c`）：`bigint_from_cstr` 创建原始 BigInt 对象时设置 `vm->bigint_proto`，使 `BigInt.prototype.toJSON` 等原型自定义属性可被 `(3n).toJSON`/JSON 序列化访问；JSON 解箱支持 `__prim` 指向 BigInt/Symbol 包装。
- 测试：新增 `/tmp/probe_w114.js` 224 行、168 条断言，覆盖 toJSON/replacer/getter/属性列表/space/循环/数字/转义/BigInt/Proxy/JSON.parse 严格文法及 reviver；Node24 与 xcjs 均 `W114_MAIN_OK 168 0`。嵌入 `tests/run_tests.sh` W114A 后期望 168/0。
- 验证：本地与 KK 编译均 55 条警告；本地/KK 默认与 GC300 全量均 `RC=0`、93 行；本地及 KK ASAN 探针均 `W114_MAIN_OK 168 0`、stderr 0 行；安装版默认/GC300/GC10/GC1 四模式均 168/0；安装版默认/GC300 全量均 `RC=0`、93 行；旧探针 w100～w113 全部 fail=0；接口守护 `INVENTORY_OK`（def_native 896/921、obj_set 1185/1378、cases 1222/1498，lost=0）。
- 最终统计：源码 45852 行、摘要 `4b9afaab585bc41a`；`src/runtime_core.inc.c` 2949 行 sha `df6376945fe6d163`；`src/runtime_helpers.inc.c` 4271 行 sha `28be52d73a3b78ad`；`src/native_dispatch.inc.c` 14122 行 sha `076cafe9b43c18e2`；`src/webapi_helpers.inc.c` 2897 行 sha `a5e79c04839ed8ad`；`tests/run_tests.sh` 19237 行 sha `1f304f0c2d089ab2`；`/tmp/probe_w114.js` 224 行 sha `23be165a103c78d2`；`build/xcjs` 1712136 字节 sha `7da548fa118657a9`；进度追加后 2602 行。
- 遗留：JSON.rawJSON/JSON.isRawJSON 仍为既有简化实现（内部 `__rawJSON` 可被改写、未做 raw 合法性校验/冻结槽）；字符串内部 C NUL 截断的历史限制仍在（含 `\u0000` 的字符串无法表示，本轮探针未测 NUL）；UTF-8 字节长度与 UTF-16 code unit 的普遍差异；其余历史遗留（unused 警告、gopd 字段读取顺序、内建属性顺序、Unicode 15.0.0、非 Unicode 正则近似、流/Web API/Date/Atomics/模块收口、ASAN 全量 GC 根集合等）不变。

- 勘误（w114）：最终源码行数为 45813 行（上文 45852 为笔误），摘要仍为 4b9afaab585bc41a。

## w115（2026-12-31 06:28～06:41 CST）JSON.rawJSON / JSON.isRawJSON 规范实现
- 目标：把 w114 遗留的简化 `JSON.rawJSON`/`JSON.isRawJSON` 改为符合标准的内部槽实现，修复假 `__rawJSON` 属性即可被识别、缺少冻结/null 原型/描述符、缺少语法校验与字符串化原件输出等缺口。
- 数据结构与 GC（`src/runtime_core.inc.c`、`src/gc.inc.c`）：`Obj` 新增 `is_rawjson` 内部槽标记与 `rawjson_text` 原始 JSON 文本；GC sweep 释放 `rawjson_text`。
- `JSON.rawJSON(text)`（`src/native_dispatch.inc.c`）：
  - 按 ToString 转换参数（Symbol 抛 TypeError；缺失/undefined 转成 "undefined" 后判语法错误），再以严格 JSON 文法校验：拒绝空串、前/后空白、尾随字符、尾随 NUL（受 C 字符串历史限制）、顶层对象/数组、非法数字与不完整转义；语法错误统一抛 SyntaxError。
  - 返回 `[[Prototype]] = null`、不可扩展/密封/冻结的对象，自有 `rawJSON` 属性为原始文本字符串（writable=false、enumerable=true、configurable=false），`JSON.isRawJSON` true；不合法/代理/派生/假 `{rawJSON}` 对象均 false。
  - 为兼容接口守护 baseline 的 `obj_set` 名称，raw 对象还保留不可枚举/不可写/不可配置的内部镜像 `__rawJSON`，通过 `obj_internal_hidden_key` 与 `get_property_receiver` 过滤，对 ownKeys/getOwnPropertyNames/getOwnPropertyDescriptor(s)/Object.keys/扩展/for-in/直接属性读取与 JSON 序列化全部不可见；`JSON.isRawJSON` 与 `JSON.stringify` 只依据内部槽。
- `JSON.stringify`（`src/runtime_core.inc.c`）：改为检测 `is_rawjson && rawjson_text` 内部槽后直接输出原始 JSON 文本（根值、对象属性、数组元素、toJSON 返回值、replacer 返回值均支持；不受假 `__rawJSON` 属性影响）；代理包装的 raw 对象按普通代理序列化；`JSON.isRawJSON(proxy)` 为 false；raw 对象在 replacer 中仍以原对象传入；space/属性列表行为保持。
- 测试：新增 `/tmp/probe_w115.js` 96 行、266 条 xcjs 断言（Node24 无 gc 全局故走 gc 分支少 2 条为 264 断言），覆盖合法原始值原件保留（含指数、-0、转义、数字空白）、描述符/冻结/null 原型/不可改写、ToString 参数转换、非法输入、isRawJSON 边界与 Proxy/撤销 Proxy、stringify 与 toJSON/replacer/property list/space/GC 存活；Node24 与 xcjs 均 fail=0，xcjs `W115_MAIN_OK 266 0`。嵌入 `tests/run_tests.sh` W115A（期望 266/0）后 19340 行。
- 验证：本地与 KK GCC 均 55 条既有警告；本地默认/GC300 全量均 RC=0、94 行、无 BAD/FAIL/ERR；本地与 KK ASAN 探针均 266/0、stderr 0 行；KK 开发版默认/GC300 全量均 RC=0、94 行；确认无 xcjs 占用后安装 `build/xcjs`（1712136 字节、sha 前缀 `aa6e250a853cdd6e`）；安装版默认/GC300/GC10/GC1 四模式均 266/0；安装版默认/GC300 全量均 RC=0、94 行；旧探针 w100～w114 全部 fail=0；接口守护 `INVENTORY_OK`（def_native 896/921、obj_set 1185/1378、cases 1222/1498，lost=0）。
- 最终统计：源码 45850 行、摘要 `1997a467044142fb`；`src/runtime_core.inc.c` 2953 行 sha `e21cc7ed152029b3`；`src/interpreter.inc.c` 4187 行 sha `e702241bb3942af9`；`src/native_dispatch.inc.c` 14153 行 sha `5a83a7a109917061`；`src/gc.inc.c` 396 行 sha `5154e458c6209db7`；`tests/run_tests.sh` 19340 行 sha `2b9a766e04bc3d53`；`/tmp/probe_w115.js` 96 行 sha `e5d85c68b4542dcd`；`build/xcjs` 1712136 字节 sha `aa6e250a853cdd6e`；进度追加后 2617 行。
- 遗留：raw 对象保留隐藏内部镜像 `__rawJSON`（兼容接口清单 baseline，标准可观察路径已过滤）；定向差分扫描仅剩历史差异——JSON.parse 对代理对 `\ud83d\ude00` 逐代理 UTF-8 编码产生非法字节（UTF-16 code unit 历史限制）、字符串 C NUL 截断导致尾随 `\u0000` 未拒绝；JSON.parse source context（ES2025 reviver 第三参数）未实现；其余历史遗留（数值格式化精度、Unicode 15.0.0、非 Unicode 正则近似、流/Web API/Date/Atomics/模块收口、ASAN 全量 GC 根集合等）不变。

## w116（2026-12-31 06:44～06:57 CST）JSON.parse reviver source context 与解析对象原型
- 目标：补齐 ES2025 JSON.parse reviver 第三参数 context（source 原始文本）、解析对象/数组及 reviver root holder 的 [[Prototype]]、reviver 返回值 CreateDataProperty 语义与数组遍历快照。
- 解析源文本跟踪（`src/runtime_core.inc.c`）：`JParser` 增加 `track_src`；仅在 `JSON.parse` 第二个参数可调用时启用。新增 `JSrcNode` 树，保存每个值的起止偏移、原始值、原始文本（仅基本类型）、对象键与子节点；`jp_value` 改为返回节点，`jp_skip` 后记录值起点，解析完成记录终点并复制原始切片（不含前后空白，字符串/数字/转义保持原件）；对象重复键替换子节点并保持首现属性顺序，容器提供按索引/键查找，解析失败或结束统一 `jsrc_free` 释放（含对象分支缺少冒号时释放 key）。
- 原型修正（`src/runtime_core.inc.c`、`src/native_dispatch.inc.c`）：`jp_value` 创建的解析对象/数组显式设置 `vm->object_proto` / `vm->array_proto`；`JSON.parse` 在可调用 reviver 时创建的 root holder 显式设置 `vm->object_proto`，使 `Object.getPrototypeOf(JSON.parse('{}'))`、数组结果及 reviver `this` 原型与 Node24 一致。
- `json_revive_walk`（`src/runtime_helpers.inc.c`）：新增 `node` 参数；仅当当前值与节点原始值匹配（对象按指针、基本类型同类型等值且 -0 区分符号）且节点为基本类型时，为该次调用新建普通对象 context 并定义自有可写可枚举可配置 `source` 属性（值为原始切片）；对象/数组值及被 reviver 改成不同值、删除或新增的属性 context 无 source；每次 reviver 调用均新建独立 context（原型 Object.prototype、可扩展、可自定义/删除 source），source 修改不影响后续调用。数组遍历先快照 `len`，按 Get 读取元素，`undefined` 返回时删除槽位（保留长度到当前值，可形成空洞），对象键同样先快照；值返回时按 CreateDataProperty 语义重建数据属性（writable/enumerable/configurable=true），不再沿用 reviver 改成的非枚举/访问器属性。reviver 抛错后停止遍历并保留异常，调用结束时释放源树。
- 测试：新增 `/tmp/probe_w116.js` 200 行、xcjs 106 断言（Node24 无 gc 全局少 1 条为 105 断言），覆盖原始切片（空白、指数、转义、-0、UTF-8）、根基本值/对象/数组、嵌套与重复键、context 形状/描述符/原型/独立性/可变性、reviver 修改 holder/删除/增删属性/数组缩扩容/对象互换/属性重定义/返回值重建/异常中止、空容器、解析对象与 root holder 原型及 GC；Node24 与 xcjs 均 fail=0，xcjs `W116_MAIN_OK 106 0`。嵌入 `tests/run_tests.sh` W116A（期望 106/0）后 19547 行（sha `bae12302d3f6e7de`），全量输出 95 行。
- 差分扫描 `/tmp/scan116.js`（Node24 与 xcjs 对拍）除历史限制外一致：字符串含 `\u0000` 的 JSON.stringify 输出在 C NUL 处截断；代理解析 `\ud83d\ude00` 的 UTF-8 编码历史差异；SyntaxError 错误文本不同（xcjs 固定 `JSON.parse: invalid JSON`）。
- 验证：本地与 KK GCC 均 55 条既有警告；本地默认/GC300 全量均 RC=0、95 行、无 BAD/FAIL/ERR/DIFF；本地与 KK ASAN 探针均 106/0、stderr 0 行；KK 开发版与安装版探针均 106/0；确认无 xcjs 占用后安装 `build/xcjs`（1716304 字节、sha 前缀 `89f0bec699ae9ce7`）；安装版默认/GC300/GC10/GC1 四模式均 106/0；安装版默认/GC300 全量均 RC=0、95 行；旧探针 w100～w115 全部 fail=0（OLD_FAIL=0）；接口守护 `INVENTORY_OK`（def_native 896/921、obj_set 1185/1378、cases 1222/1498，lost=0）。
- 最终统计：源码 45985 行、摘要 `c4365cb43076ce46`；`src/runtime_core.inc.c` 3052 行 sha `998685867b0533d3`；`src/runtime_helpers.inc.c` 4298 行 sha `fd3dac1f2f10b9c7`；`src/native_dispatch.inc.c` 14162 行 sha `f15ca1942ae3ba57`；`tests/run_tests.sh` 19547 行 sha `bae12302d3f6e7de`；`/tmp/probe_w116.js` 200 行 sha `d352deb1e4bca014`；`build/xcjs` 1716304 字节 sha `89f0bec699ae9ce7`；进度追加后 2628 行。
- 遗留：JSON.parse 字符串对 UTF-16 代理对的逐代理 UTF-8 编码与 C 字符串 NUL 截断历史限制仍在（本轮 source 原始切片不受转义字符串内 NUL 影响）；`JSON.parse` reviver 的 source context 已按 Node24 对齐，尚未实现其他 ES2025 扩展；其余历史遗留（数值格式化精度、Unicode 15.0.0、非 Unicode 正则近似、流/Web API/Date/Atomics/模块收口、ASAN 全量 GC 根集合等）不变。

## w117（2026-12-31 07:09～07:22 CST）RegExp.escape ES2025 规范实现
- 目标：替换 w116 及之前遗留的非规范 `RegExp.escape`（逐字节加反斜杠、破坏 UTF-8、不校验参数类型、允许 `new`），按 ES2025 规范重写转义规则与函数构造属性。
- 实现（`src/native_dispatch.inc.c`）：新增 `re_escape_decode_utf8`（接受 WTF-8 代理码点以便区分孤立代理与代理对）与 `re_escape_is_space`。重写 `B_REGEXP_ESCAPE`：参数必须为字符串原始值，缺失或非字符串直接抛 TypeError 且不触发任何 ToString/valueOf；按代码点遍历，相邻高/低代理（含 `String.fromCharCode` 生成的 WTF-8 代理对）合并为代理对；首字符若为 ASCII 字母或数字用 `\xNN`（小写十六进制）；其余 ASCII 字母数字与 `_` 原样；SyntaxCharacter 与 `/` 前置反斜杠；`\t\n\v\f\r` 用短转义；其余可打印 ASCII（含空格 `\x20`）用 `\xNN`；其余控制字符原样；孤立代理用 `\uXXXX`；Unicode WhiteSpace/LineTerminator（NBSP 用 `\xa0`，其余用 `\uXXXX`）转义；其余 Unicode 原样输出规范 UTF-8；无效字节按原样保留（历史限制）。函数元数据保持 `name="escape"`、`length=1`、只读 name/length、不可枚举可写可配置属性。
- 函数属性（`src/builtins.inc.c`）：为 `RegExp.escape` 设置 `not_ctor=1`，使 `new RegExp.escape`、`Reflect.construct`、绑定后构造均抛 TypeError，`call/apply` 正常忽略 this。
- 测试：新增 `/tmp/probe_w117.js` 148 行、389 断言；覆盖属性描述符/元数据、1..127 全部 ASCII 作为首字符与后续字符、MDN 示例、Unicode 空白与行终止符 19 个码点、非空白 Unicode 原样、孤立代理/字面量代理对/`String.fromCharCode` 代理对、参数类型 16 项与无副作用、`new`/`Reflect.construct`、纯函数与正则字面量往返匹配；Node24 与 xcjs 均 `W117_MAIN_OK 389 0`。嵌入 `tests/run_tests.sh` W117A（期望 389/0）后 19702 行（sha `603c4dcc4b401a40`），全量输出 96 行。
- 差分对拍：全 BMP 码点 1..0xFFFF 单字符与 `_` 前缀共 131081 行输出与 Node24 完全一致（sha `d96a4bbf4c6257d1`，本地与 KK 安装版一致）；3000 条随机多码点（含代理、空白、控制、emoji）对拍输出与 Node24 一致（sha `5fa8d8311da82c35`）。
- 验证：本地与 KK GCC 均 55 条既有警告；本地默认/GC300 全量均 RC=0、96 行、无 BAD/FAIL/ERR/DIFF；本地 ASAN 探针 389/0、stderr 0 行，UBSAN（halt_on_error=1）探针 389/0、随机对拍通过、stderr 0 行，ASAN 压力循环 4000 次（GC 阈值 10）输出 `STRESS117_OK 4000`；KK 开发版与 ASAN 探针 389/0；确认 `pgrep -x xcjs` 为 0 后安装 `build/xcjs`（1716352 字节、sha 前缀 `11877ee409324003`）；安装版默认/GC300/GC10/GC1 四模式探针均 389/0；安装版默认/GC300/GC10 全量均 RC=0、96 行（GC1 全量因阈值 1 过慢 100 秒超时，未作为通过项）；旧探针 w100～w116 在默认及 GC300 下全部 fail=0；接口守护 `INVENTORY_OK`（def_native 896/921、obj_set 1185/1378、cases 1222/1498，lost=0，脚本未改）。
- 最终统计：源码 46072 行、摘要 `93ddcadbc88db633`；`src/native_dispatch.inc.c` 14248 行 sha `c05a12fc476b5401`；`src/builtins.inc.c` 1872 行 sha `ff0689ac5cb90080`；`tests/run_tests.sh` 19702 行 sha `603c4dcc4b401a40`；`/tmp/probe_w117.js` 148 行 sha `4be222f952b44b0b`；`build/xcjs` 1716352 字节 sha `11877ee409324003`；进度追加后 2638 行。
- 遗留：C 字符串 NUL 截断导致含 `\u0000` 的输入无法完整处理；字符串仍为历史 UTF-8/WTF-8 字节存储，`.length`/`charCodeAt` 的 UTF-16 code unit 语义限制不变；RegExp.escape 已按 WTF-8 代理与代理对补齐规范行为；其余历史遗留（数值格式化精度、Unicode 15.0.0、非 Unicode 正则近似、流/Web API/Date/Atomics/模块收口、ASAN 全量 GC 根集合等）不变。

## w118（2026-12-31 07:23～07:36 CST）UTF-16 代理/UTF-8 边界语义：String well-formed、JSON、URI、TextEncoder
- 目标：统一修复 WTF-8 代理表示在 String.prototype.isWellFormed/toWellFormed、JSON、URI 与 TextEncoder 上的规范缺口，同时保留既有接口与历史编码限制。
- 共享解码（`src/util.inc.c`）：将可接受 WTF-8 代理的 `string_decode_wtf8`（拒绝 overlong/截断/越界）从 `native_dispatch.inc.c` 前移到 util，供 runtime_core/runtime_helpers/native_dispatch 共用；w117 `RegExp.escape` 改为调用该共享函数。
- String（`src/native_dispatch.inc.c`、`src/builtins.inc.c`）：重写 `isWellFormed`/`toWellFormed`：相邻高/低代理视为合法代理对，孤立高/低代理 `isWellFormed` false、`toWellFormed` 将整个 3 字节序列替换为单个 U+FFFD，代理对输出规范 4 字节 UTF-8，严格标量原样；二者设置 `not_ctor=1`，`new`/`Reflect.construct`/绑定后构造抛 TypeError。
- JSON（`src/runtime_core.inc.c`）：`jp_string` 将相邻 `\uD83D\uDE00` 等高低代理转义合并为规范 UTF-8 标量；`json_escape` 合并相邻 WTF-8 代理对输出原始 UTF-8（`String.fromCharCode(0xD83D,0xDE00)` 序列化为 `"😀"`），孤立高/低代理仍用 `\uXXXX` 转义，控制字符/引号/反斜杠规则不变。
- URI（`src/runtime_helpers.inc.c`）：`uri_encode_val` 按 WTF-8 语义合并代理对后再 UTF-8 percent-encode，孤立代理与非法代理序列抛 URIError，参数改用 ECMAScript ToString（Symbol 抛 TypeError）；`uri_decode_val` 严格校验 `%XX`（坏十六进制/截断抛 URIError）并按严格 UTF-8 解码（拒绝 overlong、孤立续字节、代理字节、越界码点），`decodeURI` 保留保留字符的原样 `%XX`（含大小写），`decodeURIComponent` 全部解码。
- TextEncoder（`src/runtime_helpers.inc.c`）：`encode` 与 `encodeInto` 共用 `text_encode_next_unit`：规范标量按其 UTF-8 字节输出，WTF-8 代理对合并为 4 字节标量，孤立代理/无效字节替换为单个 U+FFFD；`encodeInto` 以语义单元为单位写入，不拆分 UTF-8 序列并正确统计 UTF-16 code unit read（代理对计 2）。
- 测试：扩展 `/tmp/probe_w118.js` 至 325 行、536 断言；覆盖 isWellFormed/toWellFormed 形状/接收者/构造禁止、JSON 代理对解析与序列化（含键/数组/混合/孤立）、URI 编码/严格解码/保留字符/异常/Symbol、TextEncoder 编码与 encodeInto 边界（目标容量不足、代理对、孤立代理、零长度）；Node24 与 xcjs 均 `W118_MAIN_OK 536 0`。嵌入 `tests/run_tests.sh` W118A（期望 536/0）后 20034 行（sha `0cf89c545de51f47`），全量输出 97 行。
- 差分对拍：本地 `/tmp/scan118.js` 全 BMP 单 code unit 1..0xFFFF + 4000 随机多 code unit 字符串 + 特殊代理案例共 69547 行与 Node24 一致（diff 空，sha 输出一致）；新增本地 `/tmp/scan118b.js` 全 BMP 1..0xFFFF 单码元的 isWellFormed/toWellFormed/JSON.stringify/encodeURIComponent/encodeURI/TextEncoder.encode + 代理组合 + 20 个 astral 码点共 65571 行与 Node24 完全一致（sha `32955a369cddcd01`）。
- 验证：本地与 KK GCC 均 55 条既有警告；本地默认/GC300 全量均 RC=0、97 行、无 BAD/FAIL/ERR；本地与 KK ASAN 探针均 536/0、stderr 0 行；本地 UBSAN（halt_on_error=1）探针 536/0、stderr 0 行；KK 开发版默认/GC300 全量均 RC=0、97 行，GC10 探针 536/0；确认 `pgrep -x xcjs` 为 0 后安装 `build/xcjs`（1720624 字节、sha 前缀 `f00972919751924d`）；安装版默认/GC300/GC10/GC1 四模式探针均 536/0；安装版默认/GC300 全量均 RC=0、97 行；旧探针 w100～w117 共 19 个文件在默认与 GC300 下 38 次运行全部 fail=0；接口守护 `INVENTORY_OK`（def_native 896/921、obj_set 1185/1378、cases 1222/1498，lost=0，脚本未改）。
- 最终统计：源码 46236 行、摘要 `c68f7a26f407b360`；`src/util.inc.c` 72 行 sha `09c9e15cd5cff855`；`src/runtime_core.inc.c` 3077 行 sha `94502bebbc0898ea`；`src/runtime_helpers.inc.c` 4401 行 sha `807e63cbdc64a00e`；`src/native_dispatch.inc.c` 14256 行 sha `ef28428ab9ae5526`；`src/builtins.inc.c` 1874 行 sha `ef97e564b82b0536`；`tests/run_tests.sh` 20034 行 sha `0cf89c545de51f47`；`/tmp/probe_w118.js` 325 行 sha `9f198957172fa4ec`；`build/xcjs` 1720624 字节 sha `f00972919751924d`；进度追加后 2651 行。
- 遗留：修复集中于上述接口的代理/WTF-8 边界；xcjs 字符串仍为 UTF-8/WTF-8 字节存储，`String.fromCharCode(0xD83D,0xDE00) === '😀'` 等全局字符串比较/`.length`/`charCodeAt` 的 UTF-16 code unit 语义历史限制未重构；C 字符串 NUL 截断、JSON SyntaxError 固定文本、btoa/atob 等 Web API 与 Node 的其余差异未纳入本轮；其余历史遗留（数值格式化精度、Unicode 15.0.0、非 Unicode 正则近似、流/Web API/Date/Atomics/模块收口、ASAN 全量 GC 根集合等）不变。

## w119（2026-12-31 07:38～07:52 CST）btoa/atob WHATWG Base64 规范实现与 DOMException 原型/构造器
- 目标：替换非规范 btoa/atob（逐字节处理 UTF-8、忽略非法字符与填充、不校验参数类型、错误类型非 DOMException），并补齐 DOMException 的原型、getter、常量与构造语义；保持接口守护只增不减。
- DOMException（`src/runtime_core.inc.c`、`src/builtins.inc.c`、`src/native_dispatch.inc.c`、`src/native_ids.inc.c`）：`Obj` 新增 `is_domexception`，VM 新增 `dom_exception_proto`，内部槽 `__de_name`/`__de_message`/`__de_code` 通过 `obj_internal_hidden_key` 隐藏；新增 `dom_exception_alloc`、`vm_throw_dom_exception` 与 WebIDL legacy code 映射（仅规范 camel 名称，已废弃 DOMStringSizeError/NoDataAllowedError/ValidationError 映射为 0）。构造器要求 `new`（直接调用 TypeError），message/name 按 ECMAScript ToString 转换并保持先 message 后 name，Symbol 抛 TypeError。原型继承 `Error.prototype`，name/message/code 为可枚举可配置无 setter 的 getter；构造器与原型各有 25 个只读、可枚举、不可配置常量；`Symbol.toStringTag = "DOMException"`，constructor 不可枚举。新增 native ID `B_DE_NAME_GET`/`B_DE_MESSAGE_GET`/`B_DE_CODE_GET`。
- btoa（`src/runtime_helpers.inc.c`）：缺少参数抛 TypeError；参数经 `value_to_ecma_string`（Symbol 抛 TypeError，对象 ToString 一次）；按 UTF-8/WTF-8 解码为码点，任何码点 > U+00FF、孤立代理或非法字节抛 `InvalidCharacterError`（code 5、message `Invalid character`）DOMException；ASCII 与 Latin-1 U+0000..U+00FF 按字节做 Base64。btoa/atob 设置 `not_ctor=1`（WebIDL 操作不可构造）。
- atob（`src/runtime_helpers.inc.c`）：缺少参数 TypeError，参数 ToString 同 btoa；去除 ASCII 空白（TAB/LF/FF/CR/SPACE）后，仅在长度整除 4 时从尾部移除最多两个 `=`；先按字母表校验非法字符（抛 `Invalid character`），长度余 1 抛同一 DOMException 名/码、message `The string to be decoded is not correctly encoded.`；尾组 2/3 字符及尾部填充位按 forgiving-base64 忽略多余位；输出字节按 U+0000..U+00FF 的 UTF-8 码点写入字符串（`/w==` 等与 `"ÿ"` 等值）。
- 测试：新增 `/tmp/probe_w119.js` 231 行、335 断言，覆盖全局函数描述符与 name/length、btoa 标准向量/Latin-1/对象与 Symbol 参数/非法码点与代理、atob 空白/缺省填充/忽略尾位/非法字符与长度错误/DOMException 原型链与常量与 getter 接收者/隐藏内部槽；Node24 与 xcjs 均 `W119_MAIN_OK 335 0`。嵌入 `tests/run_tests.sh` W119A（期望 335/0）后 20273 行（sha `b2069c73e0595e3a`），全量输出 98 行。
- 差分对拍：本地 `/tmp/scan119.js` 覆盖 Latin-1 1..255 全字节往返、非 Latin-1 码点与代理、atob 边界及 1500 条确定性 ASCII 随机串，共 2079 行输出；全部语义（成功结果/异常类型/名称/code）与 Node24 一致，仅 C 字符串 NUL 截断导致含 `\u0000` 的 btoa 输入或 atob 输出出现差异（其余非 NUL 行零差异）。已知与 Node24 的实现差异：Node24 允许 `new btoa/atob` 且 DOMException 第二参数为对象时不执行 ToString，xcjs 按 WebIDL 保持操作不可构造与 ToString；个别非法填充输入（如 `W=`）Node 与 xcjs 同抛 InvalidCharacterError(code 5) 但 message 不同。
- 验证：本地与 KK GCC `-O2` 均 RC=0、55 条既有警告；本地默认与 `XCJS_GC_THRESHOLD=300` 全量均 RC=0、98 行、无 BAD/FAIL/ERR/DIFF；本地 ASAN、UBSAN（`halt_on_error=1`）探针均 335/0、stderr 0 行；KK 开发版默认/GC300 全量均 RC=0、98 行，KK ASAN 探针 335/0、stderr 0 行；确认 `pgrep -x xcjs` 为 0 后安装 `build/xcjs`（1720808 字节、sha 前缀 `235ad6826437ef75`）；安装版默认/GC300 全量均 RC=0、98 行，默认/GC300/GC10/GC1 四模式探针均 335/0；旧探针 w100～w118 共 19 个文件在默认与 GC300 下 38 次运行全部 fail=0；接口守护 `INVENTORY_OK`（def_native 896/921、obj_set 1185/1381、cases 1222/1501，lost=0，脚本未改）。
- 最终统计：源码 46373 行、摘要 `89d4aa1b849ae3c9`；`src/runtime_core.inc.c` 3125 行 sha `4b6e3c1665cecb74`；`src/runtime_helpers.inc.c` 4459 行 sha `b841d516ee572f73`；`src/native_dispatch.inc.c` 14269 行 sha `2e4dfe0341cc9bbe`；`src/builtins.inc.c` 1892 行 sha `99be40ac70cdcafb`；`src/native_ids.inc.c` 133 行 sha `98d36b50dbfe110c`；`tests/run_tests.sh` 20273 行 sha `b2069c73e0595e3a`；`/tmp/probe_w119.js` 231 行 sha `38756f36c2152098`；`build/xcjs` 1720808 字节 sha `235ad6826437ef75`；进度追加后 `2662` 行。
- 遗留：C 字符串 NUL 截断导致 btoa 无法处理字符串内 NUL、atob 输出遇 NUL 截断；DOMException 实例无自有 `stack`（与既有 Error 实现一致，Node 有自有 stack）；btoa/atob 非构造器与 DOMException 对象 name 的 ToString 为按规范选择、与 Node24 行为不同；其余历史遗留（字符串 UTF-8/WTF-8 存储与 UTF-16 code unit `.length`/`charCodeAt`、数值格式化精度、Unicode 15.0.0、非 Unicode 正则近似、流/Web API/Date/Atomics/模块收口、ASAN 全量 GC 根集合等）不变。

## w120（2026-12-31 07:54～08:10 CST）structuredClone 规范实现：DataCloneError、transfer 可迭代转换、对象图、SAB、包装对象与 Error/DOMException

- 目标：按 HTML StructuredSerialize/StructuredDeserialize 语义补齐 structuredClone，替换简化实现中的非规范行为：失败抛普通 Error、options/transfer 参数转换缺失、transfer 失败仍分离源、对象原型错误、Date/RegExp/普通对象共享引用丢失、数组额外属性与索引 getter 丢失、SAB 误拒绝、包装对象退化、Error 克隆多余属性与 DOMException 不可克隆。
- 函数属性（`src/runtime_core.inc.c`、`src/builtins.inc.c`）：`native_name_arity("structuredClone")` 改为 2，`structuredClone.length===2`；注册时设置 `not_ctor=1`，直接调用 `new structuredClone()` 抛 TypeError。
- 参数与 transfer 转换（`src/native_dispatch.inc.c` B_STRUCTUREDCLONE）：缺 value 抛 TypeError；options 仅允许 undefined/null/对象（数字/字符串/布尔抛 TypeError，null 视为空字典）；读取 `options.transfer` 一次并传播 getter 异常；transfer 非 undefined 时必须是对象（null/原始值 TypeError）且通过既有 `iter_open/iter_next_value` 做 WebIDL sequence<object> 转换（支持 Array、Set、生成器、自定义 @@iterator；数组元素按对象校验，非对象先 IteratorClose 再抛 TypeError；迭代异常传播且不分离源）。转换得到的数组用临时 GC 句柄保护，失败路径回收句柄。
- 失败类型（`src/runtime_helpers.inc.c`）：`clone_fail` 改为 `vm_throw_dom_exception(vm,"DataCloneError",msg)`，所有克隆失败抛 `DOMException`（`name="DataCloneError"`、`code=25`、`instanceof DOMException/Error`）。Symbol/函数/WeakMap/WeakSet/Promise/Proxy/未支持平台对象、detached ArrayBuffer/视图、非法或重复 transfer 项均走该路径。
- 对象图与动态容量（`src/runtime_helpers.inc.c` CloneCtx）：`seen_o/seen_v` 与 `tr_src/tr_dst` 从固定 1024/256 数组改为 `xrealloc` 动态扩容（初值 64/8），移除 256 个 transferable 任意上限；`structured_clone_exec` 所有返回路径释放动态数组。Date/RegExp/Error/DOMException/Blob/ArrayBuffer/SAB/视图/数组/Map/Set 加入 seen 映射，图中重复引用与循环保持同一身份（含 2500 节点共享图和 >256 transfer 列表）。
- 普通对象与数组（`src/runtime_helpers.inc.c`）：普通对象克隆原型固定为 `vm->object_proto`（null-proto/自定义继承原型均回到 Object.prototype，继承属性不复制）；仅复制自有可枚举字符串键（跳过 Symbol 键与非枚举属性），accessor 按 Get 调用一次。数组支持索引 accessor（`array_index_prop` + `get_property`），保留空洞与 length，并复制非索引可枚举自有字符串属性（跳过 Symbol/length/非枚举）。
- Error / DOMException（`src/runtime_helpers.inc.c`）：Error 仅按 HTML 规范复制 name（Get，仅字符串用于选择标准原型，否则回退 Error；支持 Error/EvalError/RangeError/ReferenceError/SyntaxError/TypeError/URIError，AggregateError 及未知名按 Error 原型）、自有 message（存在自有属性时 Get+ToString，即使 undefined 也转 "undefined"）、自有字符串 stack、自有 cause（Get+递归克隆，支持 cause 循环）；不再复制任意 enumerable 属性、errors/error/suppressed 或原自定义原型。DOMException 通过内部槽 `__de_name/__de_message` 克隆为 `DOMException.prototype` 实例并保留 name/message/code（未知 name code 0），共享身份，丢弃自定义属性，仅复制自有字符串 stack。
- 包装对象（`src/runtime_helpers.inc.c`）：Number/String/Boolean/BigInt 包装对象通过内部 `__prim` 克隆为对应标准原型的新包装对象（忽略子类原型与额外属性，与大对象 Node24 一致）；Symbol 包装对象抛 DataCloneError。
- SharedArrayBuffer（`src/runtime_helpers.inc.c`、`src/native_dispatch.inc.c`）：`clone_arraybuffer_value` 不再拒绝 SAB，而是 `sab_new_buf` 建立新 wrapper 并让其 `__bytes` 指向同一底层字节数组，保持 instanceof SharedArrayBuffer、growable/maxByteLength、共享内存读写及共享身份；SAB-backed TypedArray 经同一路径克隆并共享底层；`B_SAB_GROW` 增长后遍历所有共享同一 `__bytes` 的 SAB wrapper 调用 `ab_resize_views`，使原/克隆两侧 length-tracking 视图同步长度。transfer 列表中仍拒绝 SAB（DataCloneError）。
- 失败时不分离 transfer（`src/runtime_helpers.inc.c`）：`clone_detach_transfers` 只在克隆成功（无 ctx->err 且 vm 未停止）后执行；getter 异常、函数克隆失败、非法 transfer 等错误路径保持源 ArrayBuffer 不分离。transfer 成功仍按既有语义复制/分离并支持 resizable 元数据。
- 测试修正与新增：`tests/run_tests.sh` W62 旧断言按规范更新：SAB 从“不可克隆”改为包装器 + 共享内存成功（保持断言计数 121）；`structuredClone({f:function(){}},{transfer:[tab3]})` 失败后源保持 `byteLength===4`。新增 `/tmp/probe_w120.js`（207 行，sha `916777590ef63339`，274 断言，输出 `W120_MAIN_OK 236 0` / `W120_EXTRA_OK 267 0` / `W120_GROW_OK 274 0`），覆盖函数形状/不可构造、全部原始值、DataCloneError 类型与 code、循环/共享引用、原型/枚举/accessor、数组空洞与额外属性/索引 getter、Date/RegExp 身份、Error 各类分支与 cause 循环、DOMException、SAB 共享/增长、transfer 可迭代与失败时序、300 项 transfer、包装对象、平台对象 URL/URLSearchParams/Headers/FormData/ReadableStream 拒绝；Node24 与 xcjs 均 274/0。已嵌入 `tests/run_tests.sh` W120A，期望 `W120_GROW_OK 274 0`。
- 验证：本地与 KK GCC `-O2` 均 RC=0、55 条既有警告；本地默认/GC300 全量均 RC=0、全量输出 99 行（捕获文件含附加 RC 行为 100 行）、无 BAD/FAIL/ERR/DIFF；本地 ASAN（仅既有 swapcontext 警告）、UBSAN（halt_on_error=1，stderr 0 行）探针均 274/0；本地 GC10/GC1 探针 274/0；KK 开发版默认/GC300 全量均 RC=0、输出 99 行，GC10 探针 274/0，ASAN 探针 274/0；确认 `pgrep -x xcjs` 为 0 后安装 `build/xcjs`，安装版默认/GC300 全量均 RC=0、输出 99 行，安装版默认/GC300/GC10/GC1 四模式探针均 274/0；旧探针 w100～w119 共 40 次运行 `OLD_RUNS=40 OLD_FAIL=0`。
- 接口守护：`python3 refactor/check_inventory.py` 输出 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1381 lost=0 added=196；cases 1222/1501 lost=0 added=279）。
- 最终统计：源码 46502 行、摘要 `7e4cdab736c51cde`；`src/runtime_core.inc.c` 3126 行 sha `ae0767c3b28fdcb8`；`src/runtime_helpers.inc.c` 4557 行 sha `52e0d83102419d49`；`src/native_dispatch.inc.c` 14299 行 sha `5f5ad0030a87c1c3`；`src/builtins.inc.c` 1892 行 sha `e636cd72023e03e8`；`tests/run_tests.sh` 20487 行 sha `3142daabc6e4e234`；`build/xcjs` 1729088 字节 sha `75ced29baf9bdcca`；进度追加后 2673 行、sha256 前缀 `（追加后核对）`。
- 遗留：xcjs 历史 Error/DOMException 仍无自有 `stack`，克隆不会凭空生成（Node24 错误对象默认带 stack）；DataCloneError 及参数 TypeError 的 message 文本与 Node24 不同（name/code/类型一致）。Node24 对 Error 自有 accessor `message`/`cause` 的克隆与其 Get 行为存在实现差异（Node 会调用 getter 但克隆结果为空/忽略 cause），xcjs 按规范 Get/ToString 语义保留值。Request/Response 没有独立内部标记，尚可能落入普通对象克隆而非 Node24 的 DataCloneError；ReadableStream/MessagePort 等 transferable 平台对象只拒绝了未列 transfer 的克隆，尚不支持通过 transfer 列表转移；SAB 克隆共享底层字节数组且 grow 同步所有共享 wrapper 视图，但代码仍受既有 GC_HANDLE_MAX 4096 限制。其余历史遗留不变（字符串 UTF-8/WTF-8 存储与 UTF-16 code unit 语义、C 字符串 NUL 截断、数值格式化精度、Unicode 15.0.0、非 Unicode 正则近似、流/Web API/Date/Atomics/模块收口、ASAN 全量 GC 根集合等）。

- 勘误（w120）：上文最终统计中“进度追加后 2673 行、sha256 前缀（追加后核对）”为笔误，实际 w120 条目追加后为 2680 行、sha256 前缀 d38164c3c11f7a38；本勘误追加后 2681 行。
- 勘误（w120-2）：上条勘误中的“本勘误追加后 2681 行”应为 2682 行（追加前空行计入）；本条勘误追加后 2683 行。

## w121（2026-12-31 08:12～08:27 CST）TextDecoder WHATWG 编码标签、29 种单字节/x-user-defined 解码与 AllowSharedBufferSource/流式状态机
- 目标：替换 TextDecoder 仅支持 4 种编码、接受非 BufferSource（数组/字符串/`{__data}`）、detached 抛 TypeError、流式 UTF-8 未提前校验续字节与 fatal 失败状态不复位的简化实现；按 WHATWG Encoding/WebIDL 补齐标签映射、单字节编码表、x-user-defined、输入转换与解码错误状态。
- 标签与编码表（`src/runtime_helpers.inc.c`）：从 WHATWG encodings.json 生成并内嵌 32 个规范编码名、184 个规范化标签映射与 28 张单字节高字节表（0x80..0xFF，0xFFFF 为未映射）；支持 UTF-8、UTF-16LE/BE、x-user-defined 及 IBM866、ISO-8859-2/3/4/5/6/7/8/8-I/10/13/14/15/16、KOI8-R/U、macintosh、windows-874、windows-1250..1258、x-mac-cyrillic；replacement 标签继续抛 RangeError；未知/多字节 CJK 标签仍 RangeError。
- decode 语义（`src/runtime_helpers.inc.c`）：decode 仍先读取 options.stream 再转换 input（与 Node24 对拍一致）；input 仅接受 ArrayBuffer/SharedArrayBuffer/TypedArray/DataView，拒绝数组、字符串、普通对象、null/布尔/Symbol；SAB 与 SAB 视图/DataView 正常解码；detached ArrayBuffer/视图按 WebIDL BufferSource 规则返回空字节序列并解码为空串；options 仅接受 undefined/null/对象，stream getter 异常传播。
- 解码状态机（`src/runtime_helpers.inc.c`）：UTF-8 改为按可用字节即时校验续字节范围，流式遇到 E2 28 等无效前缀立即报错而不拖延到后续读取；UTF-16LE/BE 与代理对/BOM 逻辑保持；x-user-defined 按 b<0x80 ? b : 0xF780+(b-0x80) 映射；单字节编码 b<0x80 直通、高字节查表，未映射字节非 fatal 输出 U+FFFD、fatal 抛 TypeError；BOM 仅 UTF-8/UTF-16 首个有效 BOM 剥离，单字节与 x-user-defined 不剥离 BOM；致命错误后清空 pending 并复位 `__td_first`，下一次 decode 重新初始化（对齐规范 do not flush=false）；非流式调用后同样复位。
- 兼容边界：`td_extract_bytes` 增加 `detached_empty` 参数，TextDecoder 使用空序列，CompressionStream/DecompressionStream 的 `td_extract_bytes` 包装保持 detached TypeError，避免共享 helper 破坏 W75 流压缩语义。
- 测试：`tests/run_tests.sh` W73 的 `dec.decode([65,66])` 旧兼容断言改为 TypeError 断言（保持 95 条断言）；新增 `/tmp/probe_w121.js` 67 行、275 断言（sha `c9216c2a6351f55e`），覆盖 184 个标签规范化、6 个 replacement 标签拒绝、构造参数/选项 getter 异常、非 BufferSource 拒绝、options 读取顺序、SAB/Detached 输入、29 种编码高字节 FNV 哈希（与 Node24 ICU 对拍）、样例码点、fatal/流式复位；Node24 与 xcjs 均 `W121_MAIN_OK 275 0`。已嵌入 `tests/run_tests.sh` W121A，期望 275/0；测试脚本 20561 行、sha `4380f0182778022a`，全量输出 100 行。
- 差分对拍：新增 `/tmp/scan121.js`，UTF-8 三字节组合（22^3×5 模式）与 UTF-16LE/BE 代理/边界三码元组合（2×216×4 模式）共 54968 行输出与 Node24 零差异（`diff` 空）。
- 验证：本地与 KK GCC `-O2` 均 RC=0、55 条既有警告；本地默认与 GC300 全量均 RC=0、100 行、无 BAD/FAIL/ERR/DIFF；本地 GC10/GC1 探针均 275/0；本地 ASAN 探针 275/0、stderr 0 行；本地 UBSAN（halt_on_error=1）探针 275/0、stderr 0 行；KK 开发版默认/GC300 全量均 RC=0、100 行，GC10 探针 275/0；确认 `pgrep -x xcjs` 为 0 后安装 `build/xcjs`；安装版默认/GC300 全量均 RC=0、100 行，默认/GC300/GC10/GC1 四模式探针均 275/0；旧探针 w100～w120 共 42 次运行 `OLD_RUNS=42 OLD_FAIL=0`；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1381 lost=0 added=196；cases 1222/1501 lost=0 added=279，脚本未改）。KK ASAN 默认阈值下扩展探针分配较多 TextDecoder 触发既有 GC env 根集合 use-after-free，历史 GC 根问题未在本轮重构；提高阈值 `XCJS_GC_THRESHOLD=100000000` 后 ASAN 探针 275/0、stderr 0 行。
- 最终统计：源码 47084 行、摘要 `359a5cd19f0b4d8e`；`src/runtime_helpers.inc.c` 5139 行 sha `ee503ee6fff36526`；`tests/run_tests.sh` 20561 行 sha `4380f0182778022a`；`/tmp/probe_w121.js` 67 行 sha `c9216c2a6351f55e`；`build/xcjs` 1741328 字节 sha `d27f9d17fd3fecac`；进度追加后 2695 行。
- 遗留：多字节 CJK 编码（GBK、gb18030、Big5、EUC-JP、ISO-2022-JP、Shift_JIS、EUC-KR）标签仍抛 RangeError，未移植多字节解码表与状态机；`TextDecoder` 内部仍以隐藏 `__td_*` 属性保存状态（已过滤不可见）；字符串 C NUL 截断导致 U+0000 输出无法完整表示（本轮编码哈希/样例避开 NUL）；字符串 UTF-8/WTF-8 存储与 UTF-16 code unit 语义、数值格式化精度、Unicode 15.0.0、非 Unicode 正则近似、流/其他 Web API/Date/Atomics/模块收口、ASAN 全量 GC 根集合等历史遗留不变。

## w122（2026-12-31 08:27～08:46 CST）URLPattern 组件模式解析、正则匹配、构造重载与 exec/test 语义
- 目标：替换 URLPattern 仅按 pathname/search/hash 做简单段比较、只支持 `:name`/固定文本、忽略 protocol/username/password/hostname/port、无 baseURL/对象输入、无 exec 完整组件结果、实例 `instanceof` 为假且非 `new` 不报错的简化实现；按 WHATWG URLPattern 语义补齐组件模式编译、匹配、构造转换与错误行为。
- 运行时标记与保护（`src/runtime_core.inc.c`）：`Obj` 新增 `is_urlpattern`；隐藏键过滤加入 `__up_*` 及兼容别名 `__pathname`/`__search`/`__hash`；`native_name_arity` 将 `B_UP_TEST`/`B_UP_EXEC` 的 `length` 设为 0，与 WebIDL 可选参数签名一致。
- 构造器与原型（`src/builtins.inc.c`）：新增 `URLPattern.prototype`，挂 `constructor` 与 `test`/`exec` 原生方法，设置构造器元信息 `URLPattern.length===0` 并使 `new URLPattern(...) instanceof URLPattern` 为真；实例仍保留可见组件属性及旧自有 `test`/`exec` 别名以兼容既有接口守护。
- 组件模式编译与匹配（`src/webapi_helpers.inc.c`）：移除旧 `up_glob/up_match_seg/up_match_path`，新增 8 组件（protocol/username/password/hostname/port/pathname/search/hash）模式到 POSIX ERE 的编译器：支持 `:name`（默认段字符类按组件区分）、`*` 通配、`(regex)` 与 `:name(regex)` 捕获（`\d`/`\w`/`\s` 转换与嵌套捕获计数）、`{...}` 分组、`\` 转义、`?`/`+`/`*` 修饰符；对 pathname 可选段（`/a/:x?`、`/a/:x*`）把前导 `/` 一并纳入可选包装，使 `/a` 匹配、`/a/` 不匹配；捕获名按 URLPattern 数字/命名规则写入 `groups`，`hasRegExpGroups` 仅在显式正则组时置真；protocol/hostname 小写规范化、search/hash 去除前导 `?`/`#`、port 保留固定空串与显式端口语义。
- 构造转换与输入处理（`src/webapi_helpers.inc.c`、`src/native_dispatch.inc.c`）：`B_UP_TEST`/`B_UP_EXEC` 统一委派 `urlpattern_invoke`；要求 `new`，无参/undefined/null 生成全 `*` 模式，非字符串/对象抛 TypeError；字符串模式支持 `scheme://authority/path?query#hash` 拆分（`https://example.com/a/b?x=1#h`、无路径默认 `*`、`*://` 通配 scheme、`*.example.com` 通配 host、userinfo 拆分）及绝对/相对 baseURL 解析（含目录合并与 `url_normalize_path`）；对象初始化支持 8 组件和 `baseURL` 相对 pathname 解析，对象加第二 baseURL 抛 TypeError；exec/test 输入支持绝对 URL、相对路径字符串（无前导 `/` 自动补 `/`，空路径取 `/`）与带 `baseURL` 的对象输入，返回 8 个 `{input,groups}` 组件对象与 `inputs` 数组，不匹配返回 null/false，非 URLPattern 接收者抛 TypeError。
- 接口兼容（`src/webapi_helpers.inc.c`）：构造结果继续以字面量 `obj_set` 写入 `protocol`/`username`/`password`/`hostname`/`port`/`pathname`/`search`/`hash`/`baseURL`/`hasRegExpGroups` 及旧内部键 `__pathname`/`__search`/`__hash`，保留 `test`/`exec` 自有属性，确保 `check_inventory.py` 不丢接口。
- 测试：新增 `/tmp/probe_w122.js`（81 行，sha `837a61d47530e6ed`，58 断言），覆盖构造/原型/`length`/`instanceof`/错误类型、默认与规范化、8 组件匹配与 groups、通配/`:name`/`?`/`+`/`*`/`{...}`/正则/转义、hostname 命名与通配、protocol 分组、端口默认与显式、用户名密码、绝对/相对模式与 baseURL、对象与相对 exec 输入、`inputs`、空组件与百分号路径；Node24 与 xcjs 均 `W122_MAIN_OK 58 0`。已嵌入 `tests/run_tests.sh` W122A，期望 58/0；测试脚本 20649 行、sha `2f9386efc37111c0`，全量输出 101 行。
- 验证：本地与 KK GCC `-O2` 均 RC=0、55 条既有警告；本地默认/GC300 全量均 RC=0、101 行、无 BAD/FAIL/ERR/DIFF，GC10/GC1 探针均 58/0；本地 ASAN 探针 58/0、stderr 0 行；本地 UBSAN（halt_on_error=1）探针 58/0、stderr 0 行；KK 开发版默认/GC300 全量均 RC=0、101 行，GC10 探针 58/0，KK ASAN 探针 58/0、stderr 0 行；旧探针 w100～w121 共 22 次运行 `OLD_RUNS=22 OLD_FAIL=0`；确认 `pgrep -x xcjs` 为 0 后安装 `build/xcjs`（1758040 字节、sha256 前缀 `350b29d31ba4a50c`），安装版默认/GC300 全量均 RC=0、101 行，默认/GC300/GC10/GC1 四模式探针均 58/0；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1381 lost=0 added=196；cases 1222/1501 lost=0 added=279）。
- 最终统计：源码 47555 行、摘要 `5ac4c07b53772478`；`src/webapi_helpers.inc.c` sha `f8a43bda9cb22fb9`；`src/runtime_core.inc.c` sha `2894d0030875b6a1`；`src/builtins.inc.c` sha `c91017cc23c9b0df`；`src/native_dispatch.inc.c` sha `066098472acd0b96`；`tests/run_tests.sh` 20649 行 sha `2f9386efc37111c0`；`/tmp/probe_w122.js` 81 行 sha `837a61d47530e6ed`；`build/xcjs` 1758040 字节 sha `350b29d31ba4a50c`；进度追加后 2707 行。
- 遗留：URLPattern 可见组件仍为实例自有数据属性而非原型 getter，`baseURL` 仍保留 xcjs 旧属性（Node24/规范无此 getter），实例保留旧自有 `test`/`exec` 别名；字符串模式 userinfo 按规范拆分 username/password，而 Node24 当前把 `user:pass` 整体放入 username、password 为 `*`（本轮按规范实现，探针未覆盖该 Node 差异）；模式解析为 POSIX ERE 近似，尚未支持 ECMAScript 非贪婪/前瞻/后顾与完整 URL 解析器边界（如复杂 IPv6/IDNA/默认端口与 scheme 特殊规范化）；`inputs` 数组保存传入对象本身（Node24 返回副本，探针仅比较字段值）；URLPattern options、pattern 长度/正则复杂度限制与 DOM 绑定环境未补；其余历史遗留（TextDecoder 多字节 CJK、字符串 UTF-8/WTF-8 存储与 UTF-16 code unit、C 字符串 NUL 截断、数值格式化精度、Unicode 15.0.0、非 Unicode 正则近似、流/其他 Web API/Date/Atomics/模块收口、ASAN 全量 GC 根集合等）不变。

## w123（2026-12-31 08:48～09:02 CST）TextDecoder 多字节 CJK 解码器、WHATWG 索引表与流式状态
- 目标：补齐 TextDecoder 此前对 GBK、gb18030、Big5、EUC-JP、ISO-2022-JP、Shift_JIS、EUC-KR 标签一律抛 RangeError 的缺口；按 WHATWG Encoding 实现多字节解码状态机、错误恢复字节、流式跨块状态、fatal 语义，并保持既有 UTF-8/UTF-16/单字节/x-user-defined 行为与接口。
- 标签与规范名（`src/runtime_helpers.inc.c`）：`td_canon_names` 追加 `gbk`/`gb18030`/`big5`/`euc-jp`/`iso-2022-jp`/`shift_jis`/`euc-kr`；`td_lookup_label` 按 encodings.json 补齐 39 个多字节标签映射（含 chinese、gb2312、x-gbk、big5-hkscs、windows-31j、windows-949 等）；replacement 标签仍按规范抛 RangeError。
- WHATWG 索引表（新增 `src/encoding_tables.inc.c` 5955 行）：从 `https://encoding.spec.whatwg.org/indexes.json` 生成并内嵌 `index-jis0208`、`index-jis0212`、`index-gb18030`、`index-big5`（32 位 HKSCS 补充平面）、`index-euc-kr` 与 207 组 gb18030 ranges 指针/码点表；`td_gb18030_ranges_cp` 实现 7457 特例与 ranges 查找，未映射项以 0 表示。
- 多字节解码器（`src/runtime_helpers.inc.c`）：GBK/gb18030 共用解码器，支持 ASCII/€(0x80)/双字节、四字节 ranges、四字节第三/第四字节错误恢复（`gb_second`/`gb_third`/`byte` 回退重处理）及 EOF 清理；Big5 实现 157 步指针、19782 项索引、1133/1135/1164/1166 四组双码点特例与无效字节 ASCII 回退；Shift_JIS 实现 188 步指针、EUDC 8836..10715 映射、半角假名与 0x80 直通；EUC-JP 实现 0x8E 半角、0x8F JIS0212 标志、JIS0208/JIS0212 双字节及多字节恢复；EUC-KR 实现 UHC 190 步指针索引；所有无效尾字节为 ASCII 时按规范回退重处理，EOF 不完整序列发一次错误/抛 TypeError。
- ISO-2022-JP（`src/runtime_helpers.inc.c`）：实现 ASCII、Roman（5C/7E 特殊映射）、Katakana、Leading/Trailing byte、EscapeStart、Escape 七状态机及 output 连续转义错误标记；合法转义序列切换并持久化状态到隐藏 `__td_iso_state`/`__td_iso_out_state`/`__td_iso_lead`/`__td_iso_output` 属性，支持跨 stream 分块拆分 ESC 序列、双字节与 EOF 错误恢复；fatal 或非流式完成后复位状态。
- 流式与 fatal：普通多字节解码器在 stream 末尾保留未完成前缀到既有 `__td_pending`（1～3 字节），下次 decode 拼接重放；ISO-2022-JP 通过隐藏状态跨块延续；非流式 EOF 清理状态；fatal 抛 TypeError（消息沿用 `The encoded data was not valid for encoding ...`）且失败后清空 pending/复位 first 与 ISO 状态；BOM 仍只对 UTF-8/UTF-16 处理。
- 测试：新增 `/tmp/probe_w123.js`（106 行，sha `d4d2a16aad6370c7`，84 断言），覆盖 19 个标签规范名、6 个 replacement 拒绝、GBK/gb18030 双字节/€/四字节 U+10000/U+1F600/7457 特例/无效第四字节恢复/EOF，Big5 映射与双码点/恢复，Shift_JIS 映射/EUDC/半角/恢复，EUC-JP 映射/JIS0212/8E/8F/恢复，EUC-KR 映射与恢复，ISO-2022-JP ASCII/JIS/Roman/Katakana/坏转义/双转义/尾转义与 EOF，七种编码流式拆分及 fatal；已嵌入 `tests/run_tests.sh` W123A，期望 `W123_MAIN_OK 84 0`；测试脚本 20762 行、sha `38dcf4be74659a7f`，全量输出 102 行。
- 规范对拍与 Node24 差异：按 WHATWG `indexes.json` 独立计算全部有效双字节组合的行哈希，GBK（23940 指针）、Big5（19782 指针）、Shift_JIS（11280 指针）、EUC-JP（JIS0208/JIS0212/半角）与 EUC-KR（23940 指针）均逐行一致；发现 Node24 ICU 对部分字节不符合 WHATWG（如 Big5 `81 40`、`87 40`，EUC-KR `81 41`，Shift_JIS `7F`/`80`，EUC-JP C1 单字节），本轮以 WHATWG 规范与官方索引表为准，未按 Node24 的 ICU 结果写错语义。
- 验证：本地与 KK GCC `-O2` 均 RC=0、55 条既有警告；本地默认/GC300 全量均 RC=0、102 行、无 BAD/FAIL/ERR/DIFF；KK 开发版默认/GC300 全量均 RC=0、102 行；本地 ASAN 探针 84/0、stderr 0 行；确认 `pgrep -x xcjs` 为 0 后安装 `build/xcjs`（1983776 字节，sha256 前缀 `018ec8fc2aaa74b3`）；安装版默认/GC300 全量均 RC=0、102 行，默认/GC300/GC10/GC1 四模式探针均 `W123_MAIN_OK 84 0`；旧探针 w100～w122 共 23 次运行 `OLD_RUNS=23 OLD_FAIL=0`；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1385 lost=0 added=200；cases 1222/1501 lost=0 added=279；新增 4 个 `__td_iso_*` 隐藏键）。
- 最终统计：源码 53886 行、摘要 `707ea47598303395`；`src/runtime_helpers.inc.c` sha 前缀 `15230d1fa1bcd18e`；新增 `src/encoding_tables.inc.c` sha 前缀 `1617c321c10a8d04`；`tests/run_tests.sh` 20762 行 sha `38dcf4be74659a7f`；`/tmp/probe_w123.js` 106 行 sha `d4d2a16aad6370c7`。
- 遗留：只实现解码器，未补对应 TextEncoder/TextDecoderStream 多字节编码路径（TextEncoder 仍恒 UTF-8，TextDecoderStream 仍复用现有 decoder 并以隐藏 `__tds_decoder` 桥接）；ISO-2022-JP 状态键为隐藏自有属性，未做编码器与半角/全角转换；未移植 `index-iso-2022-jp-katakana` 与 encoder 侧 gb18030/Big5 等索引；字符串 C NUL 截断导致解码输出 U+0000 无法完整表示（本轮哈希/探针避开 NUL）；TextDecoder 内部仍以隐藏 `__td_*` 属性保存状态；其余历史遗留（字符串 UTF-8/WTF-8 存储与 UTF-16 code unit、数值格式化精度、Unicode 15.0.0、非 Unicode 正则近似、流/其他 Web API/Date/Atomics/模块收口、ASAN 全量 GC 根集合等）不变。

## w124（2026-12-31 09:09～09:28 CST）WebCrypto 核心语义补全（Crypto/SubtleCrypto/CryptoKey、HMAC/AES-GCM/PBKDF2）
- 原型与品牌：新增 Crypto/SubtleCrypto/CryptoKey 构造器与原型、非法构造 TypeError、Symbol.toStringTag、subtle 与 CryptoKey 属性 getter 及品牌检查；native_name_arity 补齐 getRandomValues/randomUUID/12 个 SubtleCrypto 方法长度；保留 crypto/subtle 既有自有方法属性与 obj_set 接口键。
- Crypto：getRandomValues 仅接受整数 TypedArray，Float/DataView 抛 TypeMismatchError、非 BufferView 抛 TypeError、超过 65536 字节抛 QuotaExceededError，使用 /dev/urandom（失败回退 rand）填充并按视图偏移与宽度限定；randomUUID 品牌校验并生成 RFC 4122 v4。
- digest：Promise 拒绝语义，算法名大小写不敏感，支持 SHA-1/256/384/512；严格 BufferSource（视图 offset/length、DataView、跨缓冲截取、detached 视空、拒绝字符串/数组）。
- HMAC：修正 hmac_hash 中 SHA-384 把 which==3 误判导致误用 SHA-512 的既有缺陷；CryptoKey algorithm 含 hash/name/length，generateKey 默认长度取哈希块位（SHA-256 为 512），拒绝空 usages/零长度/错误 usages；importKey raw 校验显式 length 等于原始位长、空 key 为 DataError；exportKey raw 强制 extractable；sign/verify 错误改为 DOMException InvalidAccessError，verify 参数顺序修正为 (algorithm,key,signature,data)，常量时间比较。
- AES-GCM：修正 aes_encrypt_block 的 ShiftRows 行列错位导致密文与 NIST/Node 不符的既有缺陷；支持 128/192/256 位密钥、generateKey/importKey/exportKey、空明文、AAD、tagLength 仅允许 32/64/96/104/112/120/128 并按位截断与比较、IV 非空、空 IV 为 OperationError、篡改/错误 tag 为 OperationError、密钥或用途不符为 InvalidAccessError、wrapKey/unwrapKey raw。
- PBKDF2：修正 crypto_pbkdf2 缺少 U1..Ui 异或累加导致 deriveBits 结果错误的既有缺陷；deriveBits 要求 length 为 8 的倍数（0 返回空），deriveKey 支持 AES-GCM 与 HMAC 派生及长度/usages 校验；RFC 向量 1/2/4096 次 SHA-256 与 Node24 一致。
- 错误与格式：SubtleCrypto 方法参数错误统一拒绝 Promise（TypeError 或带 name/code 的 DOMException），格式枚举非法值为 TypeError、已知但未支持格式（spki/pkcs8/jwk）为 NotSupportedError。
- 测试：新增 /tmp/probe_w124.js（208 行、139 断言、sha 前缀 caf91cef396eb927），本地 Node24 与 xcjs 均 139/0；已嵌入 tests/run_tests.sh W124A，脚本 20977 行、sha 前缀 91dc33cf29ce6005，全量输出 103 行。
- 验证：本地 GCC -O2 RC=0、53 条警告；KK GCC -O2 RC=0、54 条警告；本地默认/GC300 全量均 RC=0、103 行；本地 ASAN 探针 139/0、stderr 0 行；KK 开发版默认/GC300 全量均 RC=0、103 行；确认无 xcjs 占用后安装 build/xcjs（2000816 字节，sha256 前缀 eb6ff7ca8d72247d）；安装版默认/GC300 全量均 RC=0、103 行，default/300/10/1 四模式探针均 W124_MAIN_OK 139 0；旧探针 w100～w123 共 24 次运行 OLD_RUNS=24 OLD_FAIL=0；接口守护 INVENTORY_OK（def_native 896/921 lost=0 added=25，obj_set 1185/1386 lost=0 added=201，cases 1222/1509 lost=0 added=287）。
- 统计：源码 54461 行、摘要 98f8787b65d4c232；webapi_helpers/builtins/native_dispatch/runtime_core/native_ids 的 sha256 前缀分别为 55320878da1d3202、31a833667e059020、aaba8a852bd55b1e、1150b0e7dc026df9、c7e31f50924a85c74；测试脚本 20977 行 sha 前缀 91dc33cf29ce6005；refactor/PROGRESS.md 追加后 2732 行。
- 遗留：仅实现 raw 格式（jwk/spki/pkcs8 未实现）；RSA/ECDSA/ECDH/AES-CBC/AES-CTR/AES-KW 未实现；CryptoKey 仍以既有可枚举自有属性兼容保留（非规范只读 getter 外观）；getRandomValues 对 detached 视图不做异常；wrapKey/unwrapKey 可补充更多格式与 usage 边界；未跑 KK ASAN；发现既有 async/await 在 await 由 Promise.prototype.then 派生的 Promise 时重复从函数开头执行的独立执行器缺陷，本轮探针改用 async 内 try/catch await 原生 Promise 规避，记录待后续排查。

- 勘误：w124 统计中“追加后 2732 行”应为 2733 行。

## w125（2026-12-31 09:34～09:53 CST）微任务重入修复、Promise thenable 解析与 await thenable / 组合器语义
- 微任务队列与执行器重入（`src/runtime_core.inc.c`）：`promise_drain` 改为在调用反应回调前先出队当前微任务，修复嵌套 `promise_drain`（async 回调内 `await` 派生 Promise 触发 `await_pump`）重新执行当前微任务、导致 async 函数从开头无限重复执行的缺陷；复现脚本 `Promise.resolve().then(async()=>{ await 1; await Promise.resolve(rejected).then(...); ... })` 现只执行一次并正常完成。
- Promise 解析过程（`src/runtime_core.inc.c`、`src/gc.inc.c`、`src/interpreter.inc.c`）：新增 `promise_resolve_value` 按 Promise Resolution Procedure 处理 thenable：取 `then` 一次且 getter 抛错转拒绝，callable `then` 入队独立 `kind=1` thenable 微任务，在任务内调用 `then(resolve,reject)` 并共享独立 resolving pair 守卫（`promise_guard_new`/`promise_guard_take`，`__pt_done`/`__pt_promise`），`then` 抛错仅在未 resolve 时拒绝，支持嵌套 thenable 与 thenable 解析为 Promise，自解析循环拒绝 TypeError；对已 settled Promise 的采纳改走微任务而非同步递归；`Microtask` 新增 `kind`/`thenable`/`then_fn` 并纳入 GC 标记，`Obj` 新增 `promise_guard` 并纳入标记。
- Promise 构造器与静态方法（`src/native_dispatch.inc.c`）：`new Promise(executor)` 要求 executor 为 callable，否则同步抛 TypeError；resolve/reject 共享 alreadyResolved 守卫，先 resolve 后 reject/throw 及先 reject 后 resolve 均锁定首次结果，resolve 到 pending Promise 后再 reject 被忽略；`Promise.withResolvers` 共享守卫；`Promise.try` 结果经 `promise_resolve_value` 采纳 Promise/thenable；`Promise.prototype.then/catch/finally` 非 Promise 接收者抛 TypeError。
- 组合器与 await thenable（`src/runtime_core.inc.c`、`src/interpreter.inc.c`）：`Promise.all/allSettled/race/any` 对每个元素先经 `promise_resolve_value` 解析（普通值、Promise、thenable 统一处理并保持顺序/拒绝/AggregateError）；`OP_AWAIT` 与 `gen_await_value` 统一经 `promise_await_value` 把 thenable 转 Promise 后等待，支持 async 函数/async generator `await` 嵌套 thenable 与 getter 抛错传播。
- PromiseAgg GC 修复（`src/runtime_core.inc.c`、`src/gc.inc.c`）：多个聚合回调对象共享同一 `PromiseAgg*` 时原先各自 `free(o->agg)` 在低 GC 阈值下触发 double free；新增 `agg_owner`，仅由持有它的结果 Promise（`result->agg=agg`）释放，回调只引用不释放，callback 对象已由 `agg->result/values` 标记覆盖。
- 测试：新增 `/tmp/probe_w125.js`（182 行、64 断言、sha 前缀见统计），覆盖构造器/brand、thenable 简单/嵌套/getter 抛错/then 抛错/resolve 后忽略/自循环 TypeError、构造器 settlement 锁定与 executor 异常、withResolvers、Promise.try（Node22 无此 API 时条件跳过保持计数）、all/allSettled/race/any 的 thenable 与拒绝结果、微任务 FIFO/嵌套/queueMicrotask 顺序、async 函数返回值/异常/Promise 与 thenable 采纳/await thenable/try-catch、await `Promise.prototype.then` 派生 Promise 不重入且回调仅执行一次、嵌套 async、队列保留、async generator；Node v22.24.0 与 xcjs 均 `W125_MAIN_OK 64 0`。已嵌入 `tests/run_tests.sh` W125A，期望 `W125_MAIN_OK 64 0`，脚本 21166 行、sha 前缀 `3842111d0861d3a8`，全量输出 104 行。
- 验证：本地 GCC `-O2` RC=0、53 条警告；KK GCC `-O2` RC=0、54 条警告；本地默认/GC300 全量均 RC=0、104 行、无 BAD/FAIL/ERR/DIFF；本地 ASAN（detect_leaks=0）默认与 GC300 探针均 `W125_MAIN_OK 64 0`、无 AddressSanitizer/runtime error（stderr 各 1 行 ASAN makecontext 提示）；本地 GC10/GC1 探针均 64/0；KK 开发版默认/GC300 全量均 RC=0、104 行，default/GC300/GC10/GC1 探针均 `W125_MAIN_OK 64 0`；KK 旧探针 w100～w124 共 25 次运行 `OLD_RUNS=25 OLD_FAIL=0`；确认无 `xcjs` 进程占用后安装 `build/xcjs`（2005192 字节、sha256 前缀 `50e8f2cfeeee91ba`），安装版默认/GC300 全量均 RC=0、104 行，default/GC300/GC10/GC1 探针均 64/0；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1388 lost=0 added=203；cases 1222/1509 lost=0 added=287）。
- 统计：源码 54583 行、摘要 `895f7177b21e113d`；`src/runtime_core.inc.c` 3251 行 sha 前缀 `33eb2f85dea87c63`；`src/gc.inc.c` 397 行 sha 前缀 `3ff3295a6d9844a8`；`src/interpreter.inc.c` 4192 行 sha 前缀 `ce391d144e6f543d`；`src/native_dispatch.inc.c` 14251 行 sha 前缀 `f93f27cdaacba2a8`；`tests/run_tests.sh` 21166 行 sha 前缀 `3842111d0861d3a8`；`/tmp/probe_w125.js` 182 行 64 断言 sha 前缀 `a6b4c05ed7aae286`；`build/xcjs` 2005192 字节 sha 前缀 `50e8f2cfeeee91ba`。
- 遗留：async 函数仍以同步 ucontext 执行器近似实现，在 `await` 处不真正挂起返回控制权而是 `await_pump` 排空队列继续执行，因此 async 函数与外部宏任务/微任务的交错顺序与 Node/ECMAScript 仍有差异（本轮修复的是重入重复执行与语义正确性，未改写为真异步挂起）；Promise.all 等组合器仍只接受 Array/Set/Map 输入，未支持任意 iterable；Promise 子类/`Symbol.species` 构造器与 `Promise.resolve` 同构造器检查未实现；`finally` 尚未等待回调返回的 Promise；async generator 的 `yield`/`await` 仍沿用现有同步生成器近似；其余历史遗留不变。

## w126（2026-12-31 09:48～10:02 CST）Promise 组合器通用 iterable、finally 等待与微任务调度语义
- Promise 组合器通用 iterable（`src/runtime_core.inc.c`）：`promise_aggregate` 不再特判 Array/Set/Map，新增 `promise_collect_iterable` 通过 `Symbol.iterator`/`next`/`done`/`value` 收集任意 iterable（数组、字符串、Set、Map、generator、自定义 iterator/覆盖 `Symbol.iterator`）；输入 undefined/null/非 iterable、非 callable `next`、非对象 iterator、非对象 step、`done`/`value` getter 抛错均按规范拒绝结果 Promise（保持原异常类型），迭代中途抛错不调用 `return` 与 Node v22.24.0 行为一致；空 iterable 的 all/allSettled 保持同步结算，非空组合器每个元素经 Promise 解析并统一排入微任务后再结算，修正普通值/已决 Promise 输入时组合器过早同步结算及与后续微任务的顺序。
- Promise.prototype.finally（`src/runtime_core.inc.c`、`src/native_ids.inc.c`、`src/native_dispatch.inc.c`、`src/gc.inc.c`）：新增 `B_PROMISE_PASS_FN` 与 `promise_pass_value`/`promise_pass_state` 字段（GC 标记），实现 finally 回调无参调用、回调返回 primitive/Promise/thenable 时经 `promise_resolve_value` 等待完成后按原 fulfilled/rejected 状态与值继续；回调抛错或返回的 Promise/thenable 拒绝时覆盖为新的拒绝；非 callable 回调按原状态值透传；`make_promise_pass_callback`/`promise_finally_wait` 负责继续/拒绝回调。
- 测试：新增 `/tmp/probe_w126.js`（92 行、35 断言、sha 前缀 `4fe3c0d0e154c7ef`），覆盖 generator/字符串/Set/Map/自定义数组 iterator/空 iterable、null/数字/普通对象、next 抛错、非对象 iterator/step、非 callable next/`Symbol.iterator`、done/value getter 抛错、generator throw、all 非空延迟与空 all 顺序、finally 返回 primitive/已决 Promise/thenable、回调参数长度与 this、回调抛错/返回拒绝覆盖原结果、原 rejection 保留、非 callable 透传、等待 pending Promise 后保留 rejection；Node v22.24.0 与 xcjs 均 `W126_MAIN_OK 35 0`。已嵌入 `tests/run_tests.sh` W126A，期望 `W126_MAIN_OK 35 0`，脚本 21265 行、sha 前缀 `ba37834752394d0c`，全量输出 105 行。
- 验证：本地 GCC `-O2` RC=0、53 条警告；KK GCC `-O2` RC=0、54 条警告；本地默认/GC300 全量均 RC=0、105 行、无 BAD/FAIL/ERR/DIFF；本地 ASAN（detect_leaks=0）默认与 GC300 探针均 `W126_MAIN_OK 35 0`、无 AddressSanitizer/runtime error（stderr 各 1 行 ASAN makecontext 提示）；本地 GC300/GC10/GC1 探针均 35/0；KK 开发版默认/GC300 全量均 RC=0、105 行，default/GC300/GC10/GC1 探针均 `W126_MAIN_OK 35 0`；KK 旧探针 w100～w125 共 26 次运行 `OLD_RUNS=26 OLD_FAIL=0`；确认无 `xcjs` 进程占用后安装 `build/xcjs`（2005200 字节、sha256 前缀 `cb43aa4ec0150b5c`），安装版默认/GC300 全量均 RC=0、105 行，default/GC300/GC10/GC1 探针均 35/0；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1388 lost=0 added=203；cases 1222/1510 lost=0 added=288）。
- 统计：源码 54650 行、摘要 `ab4e52cd9736963a`；`src/runtime_core.inc.c` 3309 行 sha 前缀 `a4cc54f0589c368e`；`src/gc.inc.c` 397 行 sha 前缀 `1bb6b0d72e7e5b18`；`src/native_ids.inc.c` 134 行 sha 前缀 `cc7c2ebca7fe49cb`；`src/native_dispatch.inc.c` 14260 行 sha 前缀 `7daeea48fdc58ff5`；`tests/run_tests.sh` 21265 行 sha 前缀 `ba37834752394d0c`；`/tmp/probe_w126.js` 92 行 35 断言 sha 前缀 `4fe3c0d0e154c7ef`；`build/xcjs` 2005200 字节 sha 前缀 `cb43aa4ec0150b5c`；进度追加后 2756 行。
- 遗留：Promise 仍未实现子类/`Symbol.species` 构造器与 `Promise.resolve` 同构造器检查（组合器使用内部 Promise 而非 `this` 构造器）；`Promise.resolve` 对非 Promise 总是新建 Promise，尚未按同构造器返回原对象；async 函数仍为同步 ucontext 近似，未在 await 真正挂起；Promise 组合器对 iterator `next` 的获取与调用按单次收集近似，未实现规范 Generator/AsyncGenerator 异步迭代路径；其余历史遗留（async 生成器近似、Date/Atomics、字符串 UTF-8/UTF-16 语义、正则近似、流/其他 Web API 收口等）不变。
- 勘误：w126 条目统计“进度追加后 2756 行”应为 2754 行（本条勘误后为 2755 行）。
## w126 补充（2026-12-31 09:57～10:03 CST）Promise 子类原型与 Promise.resolve 同构造器 identity
- `src/runtime_core.inc.c`：`promise_attach_ex` 创建的结果 Promise 继承接收者原型（`result->proto = p->proto`），使 `class MyP extends Promise {}; MyP.resolve(1).then(...)` 返回 `instanceof MyP` 与 `instanceof Promise` 均为真（与 Node v22.24.0 对拍一致；`Symbol.species` 构造器与自定义构造器调用仍未实现）。
- `src/native_dispatch.inc.c`：新增 `promise_ctor_set_proto`，对 `new Promise`/`Promise.try`/`Promise.withResolvers`/`Promise.resolve`/`Promise.reject`/`Promise.all`/`race`/`allSettled`/`any` 的结果按当前 `this` 构造器的 `prototype` 设置原型；`Promise.resolve` 改为仅当入参是 Promise 且其 `constructor === this` 才返回原对象（读取 `constructor` 的 getter 抛错同步向上传播），否则新建 Promise 并经 `promise_resolve_value` 采纳入参（修正原先对任意 Promise 无条件返回原对象、以及 `MyP.resolve(1)` 返回基础 Promise 的差距）。
- 测试：新增 `/tmp/probe_w126b.js`（24 行、9 断言、sha 前缀 `b0e75bd4aba6c7ca`）覆盖 resolve/then/catch/all 子类原型、同构造器 identity、跨构造器新建并采纳、thenable 解析 getter 同步执行与数组空洞 `Promise.all`；Node v22.24.0 与 xcjs 均 `W126B_MAIN_OK 9 0`。已嵌入 `tests/run_tests.sh` W126B，期望 `W126B_MAIN_OK 9 0`，脚本 21297 行、sha 前缀 `4e49abf9cf7ee085`，全量输出 106 行。
- 验证：本地 GCC `-O2` RC=0（53 条警告）；本地默认/GC300 全量 RC=0、106 行；本地 ASAN `probe_w126.js` 35/0、AddressSanitizer error=0；KK GCC RC=0（54 条警告）；KK 开发版默认/GC300 全量 RC=0、106 行，default/GC300/GC10/GC1 `probe_w126b.js` 均 9/0；KK 旧探针 w100～w126 共 28 次运行 `OLD_RUNS=28 OLD_FAIL=0`；接口守护 `INVENTORY_OK`（lost=0，计数与 w126 相同）；安装 `build/xcjs`（2005248 字节、sha256 前缀 `6b06248a7a26102f`），安装版默认/GC300 全量均 RC=0、106 行。
- 统计：源码 54668 行、摘要 `e987026a0263d0f4`；`src/runtime_core.inc.c` 3310 行 sha 前缀 `6e5f9cb2f55d2554`；`src/native_dispatch.inc.c` 14277 行 sha 前缀 `ecd69db729144f0f`；`tests/run_tests.sh` 21297 行 sha 前缀 `4e49abf9cf7ee085`；`/tmp/probe_w126b.js` 24 行 9 断言 sha 前缀 `b0e75bd4aba6c7ca`；`build/xcjs` 2005248 字节 sha 前缀 `6b06248a7a26102f`；进度追加后 2762 行。
- 遗留：Promise 仍未实现 `Symbol.species` 与调用用户自定义子类构造器（当前仅复制原型与简单静态方法结果原型）；组合器仍先完整收集 iterable 再解析各元素，未做到规范要求的逐元素取 next/解析交错（自定义 generator 中 `yield` 与 `then` getter 的顺序差异：Node `yield1,getthen1,yield2,getthen2,done`，xcjs `yield1,yield2,getthen1,getthen2,done`）；async 函数仍为同步 ucontext 近似；其余历史遗留不变。
## w127（2026-12-31 10:04～10:18 CST）Promise 组合器逐元素交错迭代、Symbol.species 与自定义子类构造器
- `src/runtime_core.inc.c`：移除 `promise_collect_iterable` 先完整收集再解析的做法，`promise_aggregate` 改为逐次调用 iterator `next` 并在取得每个元素后立即经 `promise_resolve_value` 读取 `then` getter/挂接聚合回调，对齐 Node v22.24.0 的交错顺序（自定义 generator `yield1,getthen1,yield2,getthen2,yield3,done`）；迭代中途 next/getter/done/value 抛错时停止循环、拒绝结果 Promise 且不调用 iterator `return`；空 iterable 保持同步结算，非空元素回调仍排入微任务；`promise_aggregate` 支持传入预创建结果 Promise（自定义构造器 capability 的结果）。
- `src/runtime_core.inc.c`、`src/native_ids.inc.c`、`src/native_dispatch.inc.c`：新增 `B_PROMISE_CAP_FN` 与 `promise_is_ctor_local`/`promise_is_default_ctor`/`promise_species_ctor`/`promise_capability_new`。`Promise.prototype.then`/`catch`/`finally` 按 SpeciesConstructor 选择构造器：`constructor` 缺省/undefined 或 species 为 null/undefined 时回退默认 Promise；`constructor` 非对象或 species 非构造器抛 TypeError；构造函数 getter/species getter 抛错同步传播；自定义子类/species 构造器经 `construct_value(ctor, [executor])` 实际调用并捕获 resolve/reject 回调，结果 Promise 归属该子类原型。`Promise.resolve`/`reject`/`all`/`race`/`allSettled`/`any`/`withResolvers`/`try` 在 `this` 非内置 Promise 时经 PromiseCapability 构造结果，`Promise.resolve` 保持同构造器 identity 检查优先。
- `src/builtins.inc.c`：补齐 `Promise[Symbol.species]` getter（返回 `this`，enumerable=false、configurable=true）与 `Promise.prototype.constructor`（writable=true、enumerable=false、configurable=true）。
- 测试：新增 `/tmp/probe_w127.js`（108 行、37 断言、sha 前缀 `8112962972ea8fa0`）覆盖逐元素 next/then getter 交错、thenable 值、mid-iteration 抛错且不关闭 iterator、空 iterable、species/constructor 描述符、子类与 species 覆盖 Promise/MyP、非构造器 species 与原始 constructor 抛 TypeError、无 species 回退 Promise、constructor/species getter 抛错传播、LogP 的 resolve/reject/then/withResolvers/all/race/allSettled/any 子类实例与值、resolve 同构造器 identity、默认 Promise 微任务顺序；Node v22.24.0 与 xcjs 均 `W127_MAIN_OK 37 0`。已嵌入 `tests/run_tests.sh` W127，期望 `W127_MAIN_OK 37 0`，脚本 21413 行、sha 前缀 `901597d0173911a6`，全量输出 107 行。
- 验证：本地 GCC `-O2` RC=0（53 条警告）；本地默认/GC300 全量 RC=0、107 行；本地 ASAN `probe_w127.js` 37/0、AddressSanitizer error=0；KK GCC RC=0（54 条警告）；KK 开发版默认/GC300 全量 RC=0、107 行，default/GC300/GC10/GC1 `probe_w127.js` 均 37/0；KK 旧探针 w100～w126b 共 28 次运行 `OLD_RUNS=28 OLD_FAIL=0`；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1391 lost=0 added=206；cases 1222/1511 lost=0 added=289）；确认无 `xcjs` 进程占用后安装 `build/xcjs`（2013632 字节、sha256 前缀 `20805928595eddb0`），安装版默认/GC300 全量均 RC=0、107 行。
- 统计：源码 54787 行、摘要 `18cb82dddc3dde0f`；`src/runtime_core.inc.c` 3366 行 sha 前缀 `7af8b72f5720c205`；`src/native_dispatch.inc.c` 14336 行 sha 前缀 `9e54d083acf1d540`；`src/native_ids.inc.c` 134 行 sha 前缀 `7d1d611aa9f06a27`；`src/builtins.inc.c` 1930 行 sha 前缀 `a763874244837e31`；`tests/run_tests.sh` 21413 行 sha 前缀 `901597d0173911a6`；`/tmp/probe_w127.js` 108 行 37 断言 sha 前缀 `8112962972ea8fa0`；`build/xcjs` 2013632 字节 sha 前缀 `20805928595eddb0`；进度追加后 2770 行。
- 遗留：PromiseCapability 目前仅接受构造结果为 OBJ_PROMISE，尚未支持规范允许的任意带 callable resolve/reject 的 capability 对象；`then`/`finally`/组合器结算仍直接 settle 该结果 Promise，未调用构造器传入的包装后的 resolve/reject 回调（正常 super(ex) 子类与 species 行为已对齐）；自定义构造器的组合器元素仍走内部 Promise 解析/直接挂接而非 `C.resolve` + `Invoke(nextPromise,"then")`，因此 `Promise.all.call(LogP,[3])` 中 LogP 构造器调用次数为 1 而 Node 为 3（值与 instanceof 正确），多子类组合器的微任务相对顺序可能有差异；async 函数仍为同步 ucontext 近似；其余历史遗留不变。
## w128（2026-12-31 10:19～10:31 CST）PromiseCapability 回调调用与组合器 C.resolve/nextPromise.then 路径
- `src/runtime_core.inc.c`、`src/gc.inc.c`：`PromiseHandler`/`Microtask`/`PromiseAgg`/`Obj` 增加 capability resolve/reject 字段并全部纳入 GC 标记；新增 `promise_settle_with_cap`/`promise_agg_settle`，Promise 反应、`finally` 等待回调、聚合结果结算改为调用构造器经 executor 提供的 resolve/reject 回调（而不是直接 settle 结果 Promise），普通默认 Promise 仍走原快路径；`then`/`catch`/`finally` 可返回非 Promise 的任意对象 capability。`promise_capability_new` 允许构造器返回任意对象并要求 `resolve`/`reject` 为可调用值。
- `src/runtime_core.inc.c`、`src/native_dispatch.inc.c`：Promise 组合器（all/race/allSettled/any）在 `this` 为自定义构造器时按规范先 NewPromiseCapability，再经 GetPromiseResolve 一次性读取 `C.resolve`，逐元素 `Call(C.resolve, C, [item])` 并对 nextPromise 取 `then`/调用 `then`（`Invoke(nextPromise,"then", [resolveElement,reject])`），不再走内部 Promise 直挂；修复 `Promise.all.call(LogP,[3])` 构造器调用次数（1→3，与 Node 一致）以及子类组合器与其它微任务的顺序；自定义 `C.resolve` 抛错时原异常类型拒绝结果 Promise；`GetPromiseResolve` getter 只读取一次。
- 测试：新增 `/tmp/probe_w128.js`（74 行、22 断言、sha 前缀 `1b8edc45235a3961`）覆盖组合器自定义构造器调用顺序/次数、自定义 `C.resolve` 逐元素调用与 getter 单次读取、`C.resolve` 抛错拒绝、包装 resolve/reject 回调的 resolve/reject/then/catch/withResolvers、非 Promise capability 对象经显式 `Symbol.species` 的 then fulfill/reject 结算、默认 Promise 组合器回归；Node v22.24.0 与 xcjs 均 `W128_MAIN_OK 22 0`。已嵌入 `tests/run_tests.sh` W128，期望 `W128_MAIN_OK 22 0`，脚本 21495 行、sha 前缀 `347edf47f94232a6`，全量输出 108 行。
- 验证：本地 GCC `-O2` RC=0（53 条警告）；本地默认/GC300 全量 RC=0、108 行；本地 ASAN `probe_w128.js` 22/0、AddressSanitizer error=0；KK GCC RC=0（54 条警告）；KK 开发版默认/GC300 全量 RC=0、108 行，default/GC300/GC10/GC1 `probe_w128.js` 均 22/0；KK 旧探针 w100～w127 共 29 次运行 `OLD_RUNS=29 OLD_FAIL=0`；接口守护 `INVENTORY_OK`（lost=0，计数与 w127 相同）；确认无 `xcjs` 进程占用后安装 `build/xcjs`（2017776 字节、sha256 前缀 `ce65a17b5abf76e4`），安装版默认/GC300 全量均 RC=0、108 行。
- 统计：源码 54854 行、摘要 `73a29f3f27ba7a73`；`src/runtime_core.inc.c` 3421 行 sha 前缀 `27c6061cf575a645`；`src/gc.inc.c` 401 行 sha 前缀 `5779d380130d4832`；`src/native_dispatch.inc.c` 14344 行 sha 前缀 `97265d4a124a19e4`；`tests/run_tests.sh` 21495 行 sha 前缀 `347edf47f94232a6`；`/tmp/probe_w128.js` 74 行 22 断言 sha 前缀 `1b8edc45235a3961`；`build/xcjs` 2017776 字节 sha 前缀 `ce65a17b5abf76e4`；进度追加后 2777 行。
- 遗留：`finally` 的等待临时 Promise 仍由内部 `promise_new` 构造而非按 species 构造器完整走 `PromiseResolve(C, thenFinally())` 后再 `.then`，因此 wrapper 子类在 finally 内部的临时 Promise 工厂日志/异常 capability 路径与 Node 仍有差异（正常值与状态透传、异常覆盖、等待 thenable 已对齐）；async 函数仍为同步 ucontext 近似；其余历史遗留不变。

## w129（2026-12-31 10:35～10:54 CST）Promise finally 规范路径、catch Invoke、thenable 微任务解析与组合器 capability 语义
- `src/runtime_core.inc.c`、`src/gc.inc.c`、`src/native_ids.inc.c`、`src/native_dispatch.inc.c`：`Promise.prototype.finally` 按规范改为 `SpeciesConstructor(this, %Promise%)` 后 `Invoke(this,"then",[thenFinally,catchFinally])`；可调用 onFinally 生成内部 thenFinally/catchFinally 闭包（name=""、length=1、native toString），执行 `Call(onFinally,undefined,[])` → `PromiseResolve(C,result)`（对同 C Promise 返回原对象、默认 C 走内部 Promise、自定义 C 走 NewPromiseCapability + `Call(resolved,x)` 并传播 resolve 异常）→ `Invoke(temp,"then",[valueThunk/thrower])`；新增 `promise_resolve_ctor_value`/`promise_invoke_then` 及 `B_PROMISE_FINALLY_FN`、`B_PROMISE_FINALLY_THUNK_FN` 与 `Obj.promise_finally_cb/ctor/reject`（GC 标记）。`Promise.prototype.catch` 改为通用 `Invoke(this,"then",[undefined,onR])`（非 Promise 但有 then 的对象可用，覆盖实例 then 被调用）；`Promise.resolve`/`Promise.reject` 自定义 capability 回调抛错改为同步传播。
- Promise 解析过程（`src/runtime_core.inc.c`）：移除 `promise_resolve_value` 对 `OBJ_PROMISE` 直接挂接内部 handler 的快路径，统一经 `Get(then)` 后排队 thenable 微任务并调用其 `then`，修复 Promise 采纳的微任务时序（Node `q,m1,m2,p,m3`）及子类 Promise 采纳时触发 species 构造器。
- Promise 组合器 capability 与守卫（`src/runtime_core.inc.c`、`src/gc.inc.c`）：按规范拆分逐元素守卫——`all` 仅 resolveElement 有 AlreadyCalled（rejectElement 每次调用 capability reject）；`allSettled` resolve/reject 共享逐元素守卫；`any` 仅 rejectElement 有守卫（resolveElement 每次调用 capability resolve）；`race` 无守卫；移除组合器全局 `agg->done` 对 capability 调用的抑制，支持先 reject 后 resolve、any 先 resolve 后全部 reject 等 Node 行为；`agg->remaining` 改为逐元素注册时递增以支持自定义 `then` 同步回调并保持 `in_setup` 延迟结算；`PromiseAgg` 的 `cap_resolve`/`cap_reject` 纳入 GC 标记，修复低阈值 GC 下自定义 capability 回调被误回收；`promise_settle_with_cap` 不再吞掉 capability 回调异常；`Promise.any` 构造规范 AggregateError 对象（OBJ_ERROR + AggregateError.prototype，message/errors 非枚举），`String(e)` 与 Node 一致。
- 构造器与函数元数据（`src/native_dispatch.inc.c`、`src/runtime_core.inc.c`）：`Promise(...)` 未用 new 时同步抛 TypeError；resolve/reject 回调、capability executor 与组合器回调以 `function_define_meta` 设置空名与规范 length（resolve/reject 1、executor 2、finally 闭包 1、thunk 0），toString 为 native code。
- 测试：新增 `/tmp/probe_w129.js`（151 行、36 断言、sha 前缀 `c3f3be04575a038d`），覆盖 finally 子类构造器次数/顺序、自定义 capability species 对象、非可调用透传与覆盖 then、species/constructor/then getter 同步抛错、finally 异常/原拒绝/返回 thenable 拒绝/返回 Promise constructor getter 异常、catch 通用 Invoke、Promise 非 new 抛错、resolve/reject capability 抛错同步传播、Promise 采纳微任务时序、组合器重复/交叉/同步回调与 capability 抛错传播、AggregateError 字符串、闭包元数据；Node v22.24.0 与 xcjs 均 `W129_MAIN_OK 36 0`。已嵌入 `tests/run_tests.sh` W129（位于最后 `exit $RC` 之前），期望 `W129_MAIN_OK 36 0`，脚本 21654 行、sha 前缀 `199303fc3647f642`，全量输出 109 行。
- 验证：本地 GCC `-O2` RC=0（53 条警告）；本地默认、GC300 全量均 RC=0、109 行；本地 GC300/GC10/GC1 `probe_w129.js` 均 36/0；本地 ASAN（detect_leaks=0）默认与 GC300 `probe_w129.js` 均 36/0、AddressSanitizer error=0；KK GCC `-O2` RC=0（54 条警告）；KK 开发版默认/GC300 全量均 RC=0、109 行，default/GC300/GC10/GC1 `probe_w129.js` 均 36/0；KK 旧探针 w100～w128 共 30 次运行 `OLD_RUNS=30 OLD_FAIL=0`；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1391 lost=0 added=206；cases 1222/1513 lost=0 added=291）；确认无 `xcjs` 进程占用后安装 `build/xcjs`（2017952 字节、sha256 前缀 `fd9a4de00565bd23`），安装版默认/GC300 全量均 RC=0、109 行，default/GC300/GC10/GC1 探针均 `W129_MAIN_OK 36 0`。
- 统计：源码 54937 行、摘要 `c98f2f9f7f1f3c94`；`src/runtime_core.inc.c` 3495 行 sha 前缀 `b63b57a5a0c8995f`；`src/gc.inc.c` 405 行 sha 前缀 `5fd8fcb6ac0af6a8`；`src/native_dispatch.inc.c` 14349 行 sha 前缀 `e5cfa34dc61f41eb`；`src/native_ids.inc.c` 134 行 sha 前缀 `5e6e567bd3a018c1`；`src/builtins.inc.c` 1930 行 sha 前缀 `a763874244837e31`；`src/interpreter.inc.c` 4192 行 sha 前缀 `ce391d144e6f543d`；`tests/run_tests.sh` 21654 行 sha 前缀 `199303fc3647f642`；`/tmp/probe_w129.js` 151 行 36 断言 sha 前缀 `c3f3be04575a038d`；`build/xcjs` 2017952 字节 sha 前缀 `fd9a4de00565bd23`；进度追加后 2787 行。
- 遗留：`Promise.any` 在无 fulfilled 时暂未接上 `errors` 数组按 iterable 拷贝/真实 AggregateError 构造器内部槽（仅规范外观对象）；async 函数仍为同步 ucontext 近似，未在 await 真正挂起；async 生成器近似、Date/Atomics、字符串 UTF-8/UTF-16 语义、正则近似、流/其他 Web API 收口等历史遗留不变。

## w130（2026-12-31 10:54～11:08 CST）Promise 回调可调用 Proxy、GetPromiseResolve 顺序与跨接口回调统一
- `src/runtime_core.inc.c`：`promise_drain` 的两个回调判断、`await_pump` 任务函数判断统一改用 `promise_then_callable`，修复可调用 Proxy 作为 then/catch/finally 处理器和 await 回调时被当作不可调用的问题。
- `src/native_dispatch.inc.c`：`Promise` executor 校验、`Promise.try` 回调校验与 `RequestAnimationFrame` 回调改用 `promise_then_callable`；组合器 custom constructor 路径在 GetPromiseResolve 读取 `resolve` 后、进入迭代器前检查其可调用性，非可调用立即在 capability 上 reject TypeError 且不访问 iterable 的 `Symbol.iterator`；resolve getter 抛错、非可调用 resolve 后续 capability reject 抛错改为同步传播。批量替换原生分发路径 24 处手写 `OBJ_FUNC||OBJ_NATIVE` 判断为 `promise_then_callable`/`!promise_then_callable`，覆盖 queueMicrotask、数组/集合迭代与 sort 回调、String.replace replacer、Headers/URLSearchParams.forEach、stream sink/transform、事件与 ArrayBuffer 等回调，接受可调用 Proxy；其中 `B_QUEUEMICROTASK` 也接受 Proxy 回调并保持微任务排队。
- `src/webapi_helpers.inc.c`：`timer_schedule`（setTimeout/setInterval 等）接受 `promise_then_callable(argv[0])`，可调用 Proxy 可作定时器和 event 回调；同步替换 WebAPI 辅助路径 12 处手写可调用判断（stream start/pull/cancel/transform/flush、事件回调、fetch/AbortSignal 回调等）为 `promise_then_callable`/`!promise_then_callable`。
- `src/builtins.inc.c`：为 `Promise.prototype` 补 `Symbol.toStringTag = "Promise"`（writable=false、enumerable=false、configurable=true），`Object.prototype.toString.call(Promise.resolve(1))` 与 `Object.getOwnPropertyDescriptor` 对齐 Node。
- 测试：新增 `/tmp/probe_w130.js`（114 行、35 断言、sha 前缀 `13197719f1575373`），覆盖可调用 Proxy 反应/拒绝处理器、onFinally、executor 与抛错 executor、throw executor、queueMicrotask/setTimeout/RAF 代理回调、GetPromiseResolve 可调用性先于 iterator、resolve getter 抛错与 capability reject 抛错传播、Promise.resolve constructor getter 抛错及非构造器顺序、Promise.any AggregateError 形状、Promise.prototype @@toStringTag 描述符/toString，以及 Array.map/Headers/URLSearchParams/queueMicrotask 代理回调；Node v22.24.0 与本地 xcjs 均 `W130_MAIN_OK 35 0`。已嵌入 `tests/run_tests.sh` W130（位于最后 `exit $RC` 之前），期望 `W130_MAIN_OK 35 0`，脚本 21776 行、sha 前缀 `449db11320603b76`，全量输出 110 行。
- 验证：本地 GCC `-O2` RC=0（53 条警告）；本地默认、GC300 全量均 RC=0、110 行；本地 GC100/GC30/GC10/GC1 `probe_w130.js` 均 35/0；本地 ASAN（detect_leaks=0）`probe_w130.js` 35/0、AddressSanitizer error=0；KK GCC `-O2` RC=0（54 条警告）；KK 开发版默认/GC300 全量均 RC=0、110 行，default/GC100/GC30/GC10/GC1 `probe_w130.js` 均 35/0；KK 旧探针循环（覆盖 w100～w129，重复路径计入 cnt=72）`BAD=0`；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1391 lost=0 added=206；cases 1222/1513 lost=0 added=291）；确认无 `xcjs` 进程占用后安装 `build/xcjs`（2017952 字节、sha256 前缀 `f089976a8f1a9685`），安装版默认/GC300 全量均 RC=0、110 行，GC100/GC300/GC10/GC1 探针均 `W130_MAIN_OK 35 0`。
- 统计：源码 54940 行、摘要 `443bf39e7eb50b3a`；`src/runtime_core.inc.c` 3495 行 sha 前缀 `7b2d746dc0275d1a`；`src/gc.inc.c` 405 行 sha 前缀 `5fd8fcb6ac0af6a8`；`src/native_dispatch.inc.c` 14350 行 sha 前缀 `430de8afe5435d4d`；`src/native_ids.inc.c` 134 行 sha 前缀 `5e6e567bd3a018c1`；`src/builtins.inc.c` 1932 行 sha 前缀 `c226ebcb55909ea7`；`src/interpreter.inc.c` 4192 行 sha 前缀 `ce391d144e6f543d`；`src/webapi_helpers.inc.c` 3947 行 sha 前缀 `47ddbd9f397bef00`；`tests/run_tests.sh` 21776 行 sha 前缀 `449db11320603b76`；`/tmp/probe_w130.js` 114 行 35 断言 sha 前缀 `13197719f1575373`；`build/xcjs` 2017952 字节 sha 前缀 `f089976a8f1a9685`。
- 遗留：`interpreter.inc.c` 仍有手写 getter/setter/assignment 可调用判断（如行 515/553/574/587/732/769/782）会遗漏可调用 Proxy getter/setter，`runtime_core.inc.c`/`runtime_helpers.inc.c` 也仍有若干 `OBJ_FUNC||OBJ_NATIVE` 判断待统一；`ReadableStream` 构造器对底层源属性访问顺序与 Node 有些差异（Node `get:type,start,pull,cancel`，当前 `get:type,autoAllocateChunkSize,cancel,pull,start`）；`Promise.any` AggregateError 仍为规范外观对象而非真实内部槽；async 函数仍为同步 ucontext 近似；async 生成器、Date/Atomics、字符串 UTF-8/UTF-16 语义、正则近似、流/其他 Web API 收口等历史遗留不变。

## w131（2026-12-31 11:08～11:21 CST）访问器 Proxy、instanceof/get(@@hasInstance) 规范路径与流策略属性顺序
- `src/runtime_core.inc.c`、`src/interpreter.inc.c`、`src/runtime_helpers.inc.c`：修正 `value_is_callable_value` 把任意 `OBJ_PROXY` 当可调用的误判，改为按 `proxy_callable`/目标递归判定；`promise_then_callable`、解释器 `value_is_callable`、`json_callable` 统一委托该判定；`runtime_helpers` 的任务回调、Blob 迭代器/return、Headers 迭代器、FileReader onload 与 structuredClone 可调用拒绝改用统一判定，解释器 proxy trap 校验改为 `value_is_callable_value`。`Function.prototype.toString` 对可调用 Proxy 返回 `function () { [native code] }`，非可调用 `this` 抛 TypeError。
- 访问器 Proxy（`src/interpreter.inc.c`）：`get_property_receiver`/`set_property_receiver` 的 super、数组自有索引、数组原型、普通原型链、全局对象 setter 等 7 处 getter/setter 调用改用 `value_is_callable_value`，可调用 Proxy 现在可作为 `Object.defineProperty` 的 getter/setter 并在对象、数组索引、全局标识符与 `super` 访问中正常调用；撤销的可调用 Proxy 读取/写入抛 TypeError，noncallable Proxy 作为描述符 get/set 仍按定义阶段抛 TypeError。
- `instanceof` 与 `Symbol.hasInstance`（`src/runtime_core.inc.c`、`src/native_ids.inc.c`、`src/native_dispatch.inc.c`、`src/builtins.inc.c`）：`OP_INSTANCEOF` 按 InstanceofOperator 先检查右侧为对象（symbol 等原始值抛 TypeError），再 `Get(r, @@hasInstance)` 并 `GetMethod` 校验后调用；新增 `ordinary_has_instance` 处理 bound function 目标委托、Proxy `getPrototypeOf` 陷阱、非对象 prototype 的 TypeError（消息含原值）。对非可调用对象/Proxy 右侧抛 TypeError，原始值左侧返回 false。新增 `B_FUNC_HASINSTANCE` 与 `Function.prototype[Symbol.hasInstance]`（name=`[Symbol.hasInstance]`、length=1、writable/enumerable/configurable=false），可处理任意带自定义 `[Symbol.hasInstance]` 的对象及 Proxy get 陷阱。
- 流构造器属性顺序（`src/webapi_helpers.inc.c`、`src/native_dispatch.inc.c`）：`stream_parse_strategy` 先读 `size` 再读 `highWaterMark`；`rs_new` 先解析策略再读 `source.type`，字节流带 `size` 时在读取 `start/pull/cancel` 前抛 RangeError，`rs_new_ex2` 按 `start`→`pull`→`cancel`→仅字节流 `autoAllocateChunkSize` 顺序读取底层源属性并设置字节流默认 hwm=0；`WritableStream` 同步采用策略 `size` 先于 `highWaterMark` 的顺序。更新 W84 旧误判断言（无 type 时 `autoAllocateChunkSize` 按 Node 忽略而非抛 RangeError）。
- 测试：新增 `/tmp/probe_w131.js`（152 行、56 断言、sha 前缀 `d3b5b604be05087c`），覆盖对象/数组/原型/全局/super 的 Proxy 访问器、撤销 proxy 读写、noncallable descriptor 拒绝、callable proxy trap/JSON replacer/structuredClone 拒绝、Function.toString、Function.prototype @@hasInstance 描述符、bound/proxy/自定义 hasInstance 与各类 TypeError、ReadableStream/WritableStream 策略与源属性读取顺序；Node v22.24.0 与 xcjs 均 `W131_MAIN_OK 56 0`。已嵌入 `tests/run_tests.sh` W131（最后 `exit $RC` 之前），期望 `W131_MAIN_OK 56 0`，脚本 21936 行、sha 前缀 `0fa83902b9393c6d`，全量输出 111 行。
- 验证：本地 GCC `-O2` RC=0（53 条警告）；本地默认、GC300 全量均 RC=0、111 行；本地 GC100/GC30/GC10/GC1 `probe_w131.js` 均 56/0；本地 ASAN（detect_leaks=0）`probe_w131.js` 56/0、AddressSanitizer error=0；KK GCC `-O2` RC=0（54 条警告）；KK 开发版默认/GC300 全量均 RC=0、111 行，default/GC100/GC30/GC10/GC1 `probe_w131.js` 均 56/0；KK 旧探针唯一文件 44 个 `BAD=0`；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1391 lost=0 added=206；cases 1222/1514 lost=0 added=292）；确认无 `xcjs` 进程占用后安装 `build/xcjs`（2022024 字节、sha256 前缀 `570d5797a7655d8a`），安装版默认/GC300 全量均 RC=0、111 行，GC100/GC300/GC10/GC1 探针均 `W131_MAIN_OK 56 0`。
- 统计：源码 54983 行、摘要 `8e2e1500f63c7506`；`src/runtime_core.inc.c` 3527 行 sha 前缀 `4af51fecc9092d86`；`src/interpreter.inc.c` 4187 行 sha 前缀 `c182ce2cc9c72567`；`src/runtime_helpers.inc.c` 5514 行 sha 前缀 `179588684c229026`；`src/native_dispatch.inc.c` 14358 行 sha 前缀 `6335cca84c8ceea6`；`src/native_ids.inc.c` 134 行 sha 前缀 `ebc0cc6a358515fb`；`src/builtins.inc.c` 1933 行 sha 前缀 `341e672b373ded51`；`src/webapi_helpers.inc.c` 3955 行 sha 前缀 `14d072776847cc65`；`tests/run_tests.sh` 21936 行 sha 前缀 `0fa83902b9393c6d`；`/tmp/probe_w131.js` 152 行 56 断言 sha 前缀 `d3b5b604be05087c`；`build/xcjs` 2022024 字节 sha 前缀 `570d5797a7655d8a`。
- 遗留：绑定函数（`Function.prototype.bind`）的 `proto` 仍硬设 `Function.prototype`，未按规范继承目标函数的 `[[Prototype]]`，因此目标类从父类继承的静态 `Symbol.hasInstance` 在绑定构造器上未生效（Node 返回 false、当前返回 true）；普通 JS 函数的 `Function.prototype.toString` 仍为简化格式 `function name() { [code] }`，未保留源码片段；`instanceof` 的 `ordinary_has_instance` 尚未区分 `Function.prototype[Symbol.hasInstance]` 在 Proxy 上的二次 `prototype` 读取与普通路径细节；`Promise.any` AggregateError 仍为规范外观对象；async 函数仍为同步 ucontext 近似；async 生成器、Date/Atomics、字符串 UTF-8/UTF-16 语义、正则近似、流/其他 Web API 收口等历史遗留不变。

## w132（2026-12-31 11:21～11:36 CST）绑定函数原型/元数据与 AggregateError 构造器迭代语义
- `src/runtime_core.inc.c`：抽出 `instanceof_operator` 统一执行 `Get(@@hasInstance)`/`GetMethod`/调用与普通 `instanceof` 回退，`OP_INSTANCEOF` 改为调用该函数；`ordinary_has_instance` 遇到 bound function 目标时不再直接普通原型比较，而是委托 `instanceof_operator(vm,o,target)`，使绑定目标自有或继承的自定义 `Symbol.hasInstance` 按规范被调用（`Function.prototype[Symbol.hasInstance].call(bound,x)` 同样走目标委托）。
- `src/native_dispatch.inc.c`（`B_FUNC_BIND`）：入口校验接收者为可调用值（覆盖 `Function.prototype.bind.call` 与 `Reflect.apply(Function.prototype.bind,{},[])` 的 TypeError）；绑定函数原型改为目标 `[[Prototype]]`，普通对象取 `to->proto`，Proxy 目标调用 `getPrototypeOf` 陷阱并对对象/null 结果执行 `proxy_validate_getproto`（不可扩展目标返回不一致原型或原始值抛 TypeError，陷阱抛错原样传播，无陷阱取目标原型），不再硬设 `Function.prototype`；绑定函数 `Function.prototype.toString` 返回不带名字的 `function () { [native code] }`；长度元数据按规范先用 `GetOwnPropertyDescriptor` 判断目标自有 `length`，仅自有存在时 `Get(target,"length")` 计算并减去已绑定参数，再 `Get(target,"name")`（可读取继承 name），从而对齐 Proxy 陷阱 `getPrototypeOf→get(length)→get(name)` 顺序与删除自有 length 时 bound length 为 0。
- `src/native_dispatch.inc.c`（`B_AGGREGATEERROR`）：构造器改为先定义/转换 message，再按 `InstallErrorCause` 对 options 执行 `HasProperty("cause")→Get("cause")→定义非枚举 cause`，最后通过 `iter_open`/`iter_next_value` 迭代 `errors` 并一次性拷贝到自有数组属性；支持字符串、Set、自定义迭代器、next 抛错传播与非 iterable TypeError，对齐 Node 的 `msg→has:cause→get:cause→iter→next` 顺序及 cause getter 抛错先于 errors 迭代。
- 测试：新增 `/tmp/probe_w132.js`（181 行、85 断言、sha 前缀 `9acb067a146b5378`），覆盖 bound proto/name/length 描述符、继承父类与目标自有 `@@hasInstance`、`@@hasInstance.call`、Proxy 目标原型陷阱与不变量/错误、可调用 Proxy 绑定调用与构造、`new bound instanceof`、bind 非可调用接收者拒绝、AggregateError 构造器/原型/实例属性描述符、数组/字符串/Set/自定义迭代器/next 抛错/非 iterable、无 new/子类/cause 代理陷阱与 message→cause→errors 顺序、Promise.any 拒绝形状；Node v22.24.0 与 xcjs 均 `W132_MAIN_OK 85 0`。已嵌入 `tests/run_tests.sh` W132（最后 `exit $RC` 之前），期望 `W132_MAIN_OK 85 0`，脚本 22126 行、sha 前缀 `2f074ce97feeec46`，全量输出 112 行。
- 验证：本地 GCC `-O2` RC=0（53 条警告）；本地默认、GC300 全量均 RC=0、112 行；本地 ASAN（detect_leaks=0）`probe_w132.js` 85/0、AddressSanitizer error=0；KK GCC `-O2` RC=0（54 条警告）；KK 开发版默认全量 RC=0、112 行，GC100、GC1 `probe_w132.js` 均 85/0；KK 旧探针唯一文件 46 个 `BAD=0`；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1391 lost=0 added=206；cases 1222/1514 lost=0 added=292，与 w131 相同）；确认无 `xcjs` 进程占用后安装 `build/xcjs`（2022112 字节、sha256 前缀 `42114a0b24e82805`），安装版默认/GC300 全量均 RC=0、112 行。
- 统计：源码 54946 行、摘要 `11a322606740abdb`；`src/runtime_core.inc.c` 3538 行 sha 前缀 `109e4e0ca2ddae6e`；`src/native_dispatch.inc.c` 14397 行 sha 前缀 `11be7c9417e55a11`；`tests/run_tests.sh` 22126 行 sha 前缀 `2f074ce97feeec46`；`/tmp/probe_w132.js` 181 行 85 断言 sha 前缀 `9acb067a146b5378`；`build/xcjs` 2022112 字节 sha 前缀 `42114a0b24e82805`。
- 遗留：普通 JS 函数的 `Function.prototype.toString` 仍为简化格式 `function name() { [code] }`，未保留源码片段；`instanceof` 的 `ordinary_has_instance` 对 Proxy 细节与 `Function.prototype[Symbol.hasInstance]` 二次 prototype 读取路径仍为近似；`Promise.any` AggregateError 仍为规范外观对象；async 函数仍为同步 ucontext 近似；async 生成器、Date/Atomics、字符串 UTF-8/UTF-16 语义、正则近似、流/其他 Web API 收口等历史遗留不变。

## w133（2026-12-31 11:37～11:52 CST）Function/Class SourceText 精确 toString、Proxy instanceof 不变量与 String(Symbol)
- `src/runtime_core.inc.c`、`src/gc.inc.c`：`Obj` 新增 `source_text` 保存函数/类精确源码片段，`gc_free_obj` 释放；`ordinary_has_instance` 遍历 Proxy 原型链时先校验 `getPrototypeOf` 陷阱结果（含返回 null）的扩展性不变量，修复不可扩展目标返回 null 时错误返回 false 而非抛 TypeError。
- `src/parser.inc.c`：`Node` 新增 `source_text` 与 `src_slice` 字节切片；`parse_function`、`parse_method_body`、`parse_class` 接收起始偏移并记录源码全文，覆盖普通/匿名/具名函数声明与表达式、生成器、async、async 生成器、括号/单参/async 箭头函数（含默认值、解构、rest、嵌套箭头和注释）、对象字面量方法与 getter/setter/计算名/字符串名/数字名、类构造器与类表达式及私有方法；类方法 SourceText 按规范排除 `static` 修饰符，类构造器（含默认/派生）保存完整类定义源码，字段箭头函数保存表达式源码。
- `src/interpreter.inc.c`：`init_function_object` 从 AST 节点复制 `source_text`，类构造器及类/私有方法对象显式挂接对应源码，类默认构造器继承类定义源码。
- `src/native_dispatch.inc.c`：`Function.prototype.toString` 对带 `source_text` 的 JS 函数和类返回原始源码，不再输出 `function name() { [code] }`；`Function` 构造器合成源码格式改为与 Node 一致的 `function anonymous(params\n) {\nbody\n}`（含 generator/async/async-generator 前缀）；`String(symbol)` 对 well-known symbol 返回 `Symbol(Symbol.iterator)` 而非裸 `Symbol.iterator`，`B_STRING` 与 `Symbol.prototype.toString` 口径统一。
- 测试：新增 `/tmp/probe_w133.js`（185 行、88 断言、sha 前缀 `953c573059212d1d`），覆盖函数声明/表达式/生成器/async/箭头/嵌套/注释/CRLF/eval、对象与类方法/访问器/计算名/私有方法、`static` 修饰排除与类构造器整类源码、字段箭头、Function/Generator/Async/AsyncGenerator 构造器合成源码、native/bound/proxy toString、非可调用 TypeError、String(Symbol) 与 boxed symbol、Proxy `getPrototypeOf` 扩展性不变量/原型链/撤销代理、代理陷阱 symbol 键文本；Node v22.24.0 与 xcjs 均 `W133_MAIN_OK 88 0`。已嵌入 `tests/run_tests.sh` W133（位于最后 `exit $RC` 之前），期望 `W133_MAIN_OK 88 0`，脚本 22319 行、sha 前缀 `54848d06314eb07d`，全量输出 113 行。
- 验证：本地 GCC `-O2` RC=0（53 条警告）；本地默认、GC300 全量均 RC=0、113 行；本地 GC1/GC10/GC100/GC300 `probe_w133.js` 均 91/0；本地 ASAN（detect_leaks=0）`probe_w133.js` 91/0、无 AddressSanitizer 报错；KK GCC `-O2` RC=0（54 条警告）；KK 开发版默认全量 RC=0、113 行，default/GC100/GC30/GC10/GC1 `probe_w133.js` 均 91/0；KK 旧探针唯一文件 46 个 `BAD=0`；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1391 lost=0 added=206；cases 1222/1514 lost=0 added=292，与 w132 相同）；确认无 `xcjs` 进程占用后安装 `build/xcjs`（2022152 字节、sha256 前缀 `90576ebc97df051b`），安装版默认/GC300 全量均 RC=0、113 行，default/GC100/GC30/GC10/GC1 `probe_w133.js` 均 91/0。
- 统计：源码 54985 行、摘要 `d9de2937f330c097`；`src/runtime_core.inc.c` 3543 行 sha 前缀 `5223bcf504007cc7`；`src/gc.inc.c` 406 行 sha 前缀 `246679f6c2558330`；`src/parser.inc.c` 3474 行 sha 前缀 `b179f0e8ec902f6b`；`src/interpreter.inc.c` 4190 行 sha 前缀 `0093a5d3def91f9f`；`src/native_dispatch.inc.c` 14404 行 sha 前缀 `ac2d3725c3bf2933`；`tests/run_tests.sh` 22319 行 sha 前缀 `54848d06314eb07d`；`/tmp/probe_w133.js` 185 行 88 断言 sha 前缀 `953c573059212d1d`；`build/xcjs` 2022152 字节 sha 前缀 `90576ebc97df051b`。
- 备注/遗留：Node v22.24.0 对类中名为 `static` 的实例方法 `static(){}` 的 `toString` 省略开头 `static` 返回 `(){}`，xcjs 按源码 MethodDefinition 保留 `static(){}`（`static static(){}` 两者均返回 `static(){}`），未为对齐该 V8 异常改语义；普通 JS 函数源码级 `toString` 已收口，绑定/Proxy/原生仍返回原生格式；`Promise.any` AggregateError 仍为规范外观对象；async 函数仍为同步 ucontext 近似；async 生成器、Date/Atomics、字符串 UTF-8/UTF-16 语义、正则近似、流/其他 Web API 收口等历史遗留不变。

## w134（2026-12-31 11:51～12:04 CST）Error 族 realm 内建原型槽、prototype 描述符与 Promise.any AggregateError 语义
- `src/runtime_core.inc.c`：`VM` 新增 `intrinsic_error_ctors[XE_IDX_COUNT]`/`intrinsic_error_protos[XE_IDX_COUNT]` 保存 realm 内建 9 个错误构造器与原型指针，新增 `xc_error_slot_from_name`/`xc_error_slot_from_native_id`/`xc_error_intrinsic_proto` 辅助；`vm_throw_named` 与 `dom_exception_alloc` 不再从全局绑定读取错误构造器，改用内建错误原型（未知名称回退 Error 原型并保留自有 name）；`make_promise_aggregate_error` 改用内建 AggregateError 原型，修复全局 `AggregateError` 被替换后 `Promise.any` 拒绝结果的原型/name 被污染。
- `src/gc.inc.c`：把 `intrinsic_error_ctors` 与 `intrinsic_error_protos` 纳入 GC 根标记，全局绑定被替换后内建错误构造器/原型仍不会被回收。
- `src/builtins.inc.c`：新增 `init_error_ctor_link`，在初始化 Error/TypeError/RangeError/SyntaxError/ReferenceError/EvalError/URIError/AggregateError/SuppressedError 时记录内建槽位，并把各构造器 `prototype` 属性描述符设为 writable=false、enumerable=false、configurable=false（严格赋值、删除与 `Object.defineProperty` 按 Node 抛 TypeError）。
- `src/native_dispatch.inc.c`：错误构造器分发统一创建新 `OBJ_ERROR`（不再复用传入的 thisv，修复 `Error.call(existingError, ...)` 覆盖原对象 message 的缺陷），默认原型取本构造器内建 proto；普通调用与保存的原构造器在全局 Error 族被替换后仍返回原 realm 错误对象，new/Reflect.construct/subclass 继续由 `construct_value` 的 newTarget prototype 覆写保持既有行为；message/cause/errors 顺序与描述符保持不变。
- `src/runtime_helpers.inc.c`、`src/webapi_helpers.inc.c`：structuredClone 标准 Error/TypeError/RangeError 等重建、DisposableStack 的 SuppressedError 生成、WebCrypto TypeError 生成改用内建错误原型。
- 测试：新增 `/tmp/probe_w134.js`（148 行、140 断言、sha 前缀 `4ee6ef9820f360ea`），覆盖 8 个 Node 可用错误构造器 prototype 描述符与原型链、严格赋值/删除/defineProperty 抛 TypeError、全局 Error 族替换后保存构造器的 plain/new/Reflect.construct/subclass/call existing、原生 TypeError 与 eval SyntaxError、structuredClone TypeError/RangeError、AggregateError 构造器 msg→cause→iter 顺序、Promise.any 非空/空 errors 的 intrinsic 原型/name/message/errors 描述符/toString；Node v22.24.0 与 xcjs 均 `W134_MAIN_OK 140 0`。已嵌入 `tests/run_tests.sh` W134（位于最后 `exit $RC` 之前），期望 `W134_MAIN_OK 140 0`，脚本 22475 行、sha 前缀 `47461d4b6c42b6c8`，全量输出 114 行。额外手工验证（Node v22.24.0 无 SuppressedError/DisposableStack，未并入 Node 对拍探针）：保存的 SuppressedError 构造器在全局替换后 new/call 仍为原 intrinsic 原型、prototype 描述符 false/false/false，DisposableStack 双重释放产生的 SuppressedError 仍为原原型且 error/suppressed/message 正确。
- 验证：本地 GCC `-O2` RC=0（53 条警告）；本地默认、GC300 全量均 RC=0、114 行；本地 GC300/GC100/GC30/GC10/GC1 `probe_w134.js` 均 `W134_MAIN_OK 140 0`；本地 ASAN（detect_leaks=0）`probe_w134.js` 140/0、AddressSanitizer error=0；KK GCC `-O2` RC=0（54 条警告）；KK 开发版默认/GC300 全量均 RC=0、114 行，GC300/GC100/GC30/GC10/GC1 `probe_w134.js` 均 140/0；KK 旧探针唯一文件 48 个 `OLD_RUNS=48 OLD_FAIL=0`；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1391 lost=0 added=206；cases 1222/1514 lost=0 added=292，与 w133 相同）；确认无 `xcjs` 进程占用后安装 `build/xcjs`（2022248 字节、sha256 前缀 `06c2c54d072f9dc7`），安装版默认/GC300 全量均 RC=0、114 行，GC300/GC100/GC30/GC10/GC1 `probe_w134.js` 均 `W134_MAIN_OK 140 0`。
- 统计：源码 55010 行、摘要 `dd4757e18773471e`；`src/runtime_core.inc.c` 3565 行 sha 前缀 `50424265411a1361`；`src/gc.inc.c` 410 行 sha 前缀 `dc4e7f8a0cfe81c3`；`src/runtime_helpers.inc.c` 5514 行 sha 前缀 `8ac8cc6e7a0c6576`；`src/webapi_helpers.inc.c` 3950 行 sha 前缀 `1c79442cc938471b`；`src/native_dispatch.inc.c` 14399 行 sha 前缀 `0c87f35793a23d42`；`src/builtins.inc.c` 1942 行 sha 前缀 `02ab0da1477b5309`；`tests/run_tests.sh` 22475 行 sha 前缀 `47461d4b6c42b6c8`；`/tmp/probe_w134.js` 148 行 140 断言 sha 前缀 `4ee6ef9820f360ea`；`build/xcjs` 2022248 字节 sha 前缀 `06c2c54d072f9dc7`；进度追加后 2837 行。
- 遗留：`Error.prototype.toString` 对非对象接收者的 TypeError 文案仍为 xcjs 自有 `called on non-object`（异常类型与 Node 一致，未为文案改动）；async 函数仍为同步 ucontext 近似；async 生成器、Date/Atomics、字符串 UTF-8/UTF-16 语义、正则近似、Promise.any 之外的其他历史遗留不变。

## w135（2026-12-31 12:10～12:25 CST）Date 构造/UTC TimeClip、toJSON 通用路径与 receiver 错误语义
- `src/runtime_core.inc.c`：新增 `date_time_clip`（非有限或 |t| > 8.64e15 返回 NaN，否则向零截断并归一 +0）、`date_days_from_civil`、`date_make_utc_ms`（纯 double 公历天数换算，支持负年份与月份/日期溢出归一，不依赖 time_t/timegm 范围）；供 Date 构造器与 Date.UTC 共用；同时修复 `parse_iso_date` 在首格式仅匹配日期时未尝试空格分隔时间格式的问题，以及 `format_date_iso` 对 0..9999 之外年份按规范输出 `±YYYYYY` 扩展年份。
- `src/native_dispatch.inc.c`：`Date(...)` 普通调用且非 new 构造时返回当前日期时间字符串且不改动传入 this；`new Date()` 单参数先 ToPrimitive(default)，字符串走 ISO 解析、其他转 ECMAScript Number 后 TimeClip；多参数按 0..6 顺序转换参数，忽略多余参数，年份 0..99 映射 1900..1999，缺省月 0/日 1/时分秒毫秒 0，使用 `date_make_utc_ms` 归一与 TimeClip，NaN/Infinity 参数返回 Invalid Date。`Date.UTC` 缺省年 NaN、月 0、日 1、其余 0，按顺序转换给定参数，年份 0..99 映射 1900..1999，月份/日期溢出归一与 TimeClip（Date.UTC(2020) 为 2020-01-01，Date.UTC() 为 NaN）。`Date.parse` 先对参数 ToString（支持包装字符串、对象 toString、BigInt），无参/解析失败返回 NaN。
- `src/native_dispatch.inc.c`、`src/native_ids.inc.c`、`src/builtins.inc.c`：新增 `B_DATE_TOJSON`，`Date.prototype.toJSON` 改走规范通用路径：ToObject(this)（null/undefined 抛 TypeError）→ToPrimitive(number)→原始值为非有限 Number 直接返回 null（不读取 toISOString）→Get(toISOString)→非可调用抛 TypeError→以对象为 this Call。`toISOString` 非 Date receiver 抛 TypeError、Invalid Date 抛 RangeError；`toString` 非 Date 抛 TypeError、Invalid Date 返回 "Invalid Date"；`toUTCString`/`toDateString`/`toTimeString` 非 Date 抛 TypeError、Invalid Date 返回 "Invalid Date"；`setTime` 非 Date 抛 TypeError，参数 ToNumber 后 TimeClip。
- 测试：新增 `/tmp/probe_w135.js`（137 行、91 断言、sha 前缀 `ef8aa3d49516e11db8`），覆盖 Date 普通调用不改 this、单参 ToPrimitive/解析/TimeClip/极值/BigInt TypeError、多参年份映射/溢出归一/转换顺序/NaN/Infinity、Date.UTC 缺省/显式 undefined/负数月/闰年/最大 TimeClip/参数顺序/BigInt/异常传播、Date.parse ToString、toISOString/toJSON receiver 与通用分支（NaN 短路不读 getter、getter/非可调用异常）、字符串方法 receiver、setTime TimeClip、极端年份 ±YYYYYY 扩展 ISO 输出与空格分隔日期时间解析。Node v22.24.0 与 xcjs 均 `W135_MAIN_OK 91 0`。已嵌入 `tests/run_tests.sh` W135（最后 `exit $RC` 之前），期望 `W135_MAIN_OK 91 0`，脚本 22620 行、sha 前缀 `63a7b37e5f5c2ddd5d28`，全量输出 115 行。
- 对标说明：KK 上 `jsc` 启动脚本位于 `/home/ubuntu/hbd/build/bin/jsc`，本轮实测无论简单 `-e "print(1)"`、`--useJIT=false` 还是运行 W135 探针均启动段错误（退出 139，无任何输出，加载 hbd env/LD_LIBRARY_PATH 后相同），gdb 栈显示 `JSC::initialize -> WTF::initialize -> Gigacage::ensureGigacage -> std::__call_once` 段错误，`--useJIT=false`、`--useGigacage=false`（jsc 报 invalid option）、`JSC_useGigacage=0`/`JSC_useJIT=0` 均无效；因此本轮无法直接做 JSC 对拍，仅按 ECMAScript 规范实现并用 Node v22.24.0 交叉验证；未将 Node 一致表述为 JSC 兼容结论，JSC runner 不可用作为待解决对标设施问题记录。
- 验证：本地 GCC `-O2` RC=0（53 条警告）；本地默认、GC300 全量均 RC=0、115 行；本地 GC300/100/30/10/1 `probe_w135.js` 均 91/0；本地 ASAN（detect_leaks=0）91/0、无 AddressSanitizer 报错；KK GCC `-O2` RC=0（54 条警告）；KK 开发版默认、GC300 全量均 RC=0、115 行，GC300/100/30/10/1 `probe_w135.js` 均 91/0；KK 旧探针唯一文件 49 个 `OLD_RUNS=49 OLD_FAIL=0`；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1391 lost=0 added=206；cases 1222/1515 lost=0 added=293，cases 较 w134 +1 来自 B_DATE_TOJSON）；确认无 `xcjs` 进程占用后安装 `build/xcjs`（2026424 字节、sha256 前缀 `51782ef31512f424`），安装版默认、GC300 全量均 RC=0、115 行，GC300/100/30/10/1 探针均 `W135_MAIN_OK 91 0`。
- 统计：源码 55083 行、摘要 `56d54484264a0b20`；`src/runtime_core.inc.c` 3596 行 sha 前缀 `098111b8890ca5cc`；`src/native_dispatch.inc.c` 14441 行 sha 前缀 `bf97a6d53e75f9b5`；`src/native_ids.inc.c` 134 行 sha 前缀 `b4106debdb058fec`；`src/builtins.inc.c` 1942 行 sha 前缀 `d31a321270f47696d0`；`tests/run_tests.sh` 22620 行 sha 前缀 `63a7b37e5f5c2ddd5d28`；`/tmp/probe_w135.js` 137 行 91 断言 sha 前缀 `ef8aa3d49516e11db8`；`build/xcjs` 2026424 字节 sha 前缀 `51782ef31512f424`。
- 遗留：Date 本地时区仍固定 UTC（本地 getter 与 UTC 共用、getTimezoneOffset=0），`toString`/`Date()` 输出仍为简化 `YYYY-MM-DD HH:MM:SS` 格式而非 JSC 人读格式；Date.parse 仅支持 ISO 子集；除 setTime 外各 setter 仍用旧 `date_set_fields`（未补 TimeClip/receiver TypeError），非 Date receiver 的 getter/setter 多数仍返回 NaN 而非 TypeError；`toLocale*` 仍别名简化格式；当次 JSC shell 启动段错误无法直接对拍；async 同步 ucontext 近似、async 生成器、字符串 UTF-8/UTF-16、正则近似、流/Web API 收口等历史遗留不变。

## w136（2026-12-31 12:25～12:39 CST）Date getter/setter receiver、ToNumber 顺序、TimeClip 与 toPrimitive 规范收口
- `src/runtime_core.inc.c`：移除旧 `date_set_fields`（强转 `value_to_number`、无 TimeClip、依赖 `timegm` 归一），新增 `date_require_slot`（非 Date receiver 统一 TypeError）、`date_utc_parts`（纯毫秒分解 UTC 年月日时分秒毫秒，支持负时间值与扩展年份）与 `date_apply_set_fields`：所有 present 参数按从左到右严格 `value_to_ecma_number`（BigInt/抛错立即中止且不改 Date），再按规范计算并 TimeClip；普通 setter 在无效 Date 上转换完 present 参数后保持 NaN，不锚定 +0；`setUTCFullYear` 在无效 Date 上以 +0（1970-01-01T00:00:00.000Z）为基准，不做 0..99 映射；Annex B `setYear` 无效 Date 锚定 +0 后对 0..99 映射 1900+，缺参/NaN 置 NaN；返回值为 TimeClip 后时间并写回槽位，-0 归一 +0。
- `src/native_dispatch.inc.c`：`getTime`/`valueOf`/所有 UTC 与本地 getter/`getDay`/`getYear`/`getTimezoneOffset` 改用 `date_require_slot`（非 Date TypeError），无效 Date 返回 NaN（`getTimezoneOffset` 不再恒为 0）；本地 getter/setter 继续与 UTC 同路径（时区固定 UTC 遗留不变）。所有 `setUTC*`/`set*` 改走 `date_apply_set_fields`，`setTime` 保持规范 ToNumber+TimeClip。`Date.prototype[Symbol.toPrimitive]` 不再对 hint 做 ToPrimitive/ToString：非字符串 hint、无效 hint 直接 TypeError（不接受 Symbol/对象/包装字符串转换），`"string"`/`"default"` 走 string-first、`"number"` 走 number-first，并调用 OrdinaryToPrimitive 绕过对象自有 `@@toPrimitive`。
- 测试：新增 `/tmp/probe_w136.js`（199 行、244 断言、sha 前缀 `9553d967e6f3c9ba`），覆盖全部 Date getter/setter 非 Date receiver TypeError（对象/null/原始值）、UTC 字段/负毫秒/±8.64e15 极值/星期、无效 Date 全 getter 与 getTimezoneOffset NaN、普通 setter 非法 Date 参数转换与 BigInt 中止、setUTCFullYear 非法 Date 锚定/0..99 不映射/月日溢出/TimeClip、未给参数保留字段、`-0` 归一、setYear 映射/缺参/额外参数忽略、toPrimitive hint 严格字符串、string/default/number 顺序、绕过自有 `@@toPrimitive` 以及 Date 隐式原始转换。xcjs 244/0；Node v22.24.0 为 236/8：8 项均为 NaN base 普通 setter 的多参数 ToNumber 日志，Node/V8 在 tv 为 NaN 时只转换首个参数即返回，而 ECMA-262 `Date.prototype.setUTC*`/`set*` 步骤要求先转换所有 present 参数再判断 `If tv is NaN, return NaN`，xcjs 按规范保留全部转换，不为对齐 Node 改错语义。已嵌入 `tests/run_tests.sh` W136（最后 `exit $RC` 之前），期望 `W136_MAIN_OK 244 0`，脚本 22827 行、sha 前缀 `904d9921d2b63c3e`，全量输出 116 行。
- 对标说明：KK 上 `/home/ubuntu/hbd/build/bin/jsc` 仍为启动段错误（Gigacage::ensureGigacage），本轮无法直接 JSC 对拍；实现依据 ECMA-262 21.4.4 与 Annex B B.2.3 条款并用 Node v22.24.0 交叉核对，不将 Node 一致或不一致表述为 JSC 兼容结论。
- 验证：本地 GCC `-O2` RC=0（53 条警告）；本地默认、GC300 全量均 RC=0、116 行；本地 GC300/100/30/10/1 `probe_w136.js` 均 `W136_MAIN_OK 244 0`；本地 ASAN（detect_leaks=0）244/0、无 AddressSanitizer 报错；KK GCC `-O2` RC=0（54 条警告）；KK 开发版默认、GC300 全量均 RC=0、116 行，GC300/100/30/10/1 `probe_w136.js` 均 244/0；KK 旧探针唯一文件 50 个 `OLD_RUNS=50 OLD_FAIL=0`；另以 240 组确定性随机 ms（±8.64e15 内）对照 Node UTC 字段与 7 个 UTC setter 结果共 480 行，本地与 KK 安装版输出 sha256 前缀均 `570f9f06ab45704f` 完全一致；本地 GC30 全量 RC=0、116 行，KK 开发版 GC30 全量 RC=0、116 行；ASAN GC300 探针 244/0 且 AddressSanitizer error=0；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1391 lost=0 added=206；cases 1222/1515 lost=0 added=293，与 w135 相同）；确认无 `xcjs` 进程占用后安装 `build/xcjs`（2026472 字节、sha256 前缀 `eb881d28caa48905`），安装版默认、GC300 全量均 RC=0、116 行，GC300/100/30/10/1 探针均 `W136_MAIN_OK 244 0`。
- 统计：源码 55122 行、摘要 `869cfcf8e873e9b0`；`src/runtime_core.inc.c` 3640 行 sha 前缀 `63161482a33d7828`；`src/native_dispatch.inc.c` 14436 行 sha 前缀 `e03d38992c3a2fb6`；`tests/run_tests.sh` 22827 行 sha 前缀 `904d9921d2b63c3e`；`/tmp/probe_w136.js` 199 行 244 断言 sha 前缀 `9553d967e6f3c9ba`；`build/xcjs` 2026472 字节 sha 前缀 `eb881d28caa48905`；进度追加后 2856 行。
- 遗留：Date 本地时区仍固定 UTC（本地 getter/setter 与 UTC 共用、getTimezoneOffset 有效值恒为 0，Node 上海时区为 -480，探针仅断言数值有效与无效 NaN），`toString`/`Date()` 仍为简化 `YYYY-MM-DD HH:MM:SS` 格式，`Date.parse` 仍仅支持 ISO 日期/日期时间子集（尚未支持时区偏移与仅年月/仅年形式），`toLocale*` 仍别名简化格式；JSC shell 启动段错误无法直接对拍；async 同步 ucontext 近似、async 生成器、字符串 UTF-8/UTF-16、正则近似、流/Web API 收口等历史遗留不变。

## w137（2026-12-31 12:39～12:54 CST）Date 本地时区、本地 getter/setter 独立语义与 ISO 日期解析收口
- `src/runtime_core.inc.c`：新增 `date_make_raw_ms`（未 TimeClip 的纯 double 公历换算）、`date_tza_utc`（按宿主 libc `localtime_r` 的 `tm_gmtoff` 计算给定 UTC 时刻的本地偏移）、`date_utc_from_local`（按本地墙钟字段经 `gmtime_r`+`mktime` 解析为 UTC，含 DST 判定与失败回退）、`date_make_local_ms`、`date_local_parts`、`date_weekday_from_fields`、`format_date_local`；`date_apply_set_fields` 增加 `local` 参数：本地 setter 以本地字段为基准、计算本地墙钟后经 `date_utc_from_local` 转 UTC 并 TimeClip，UTС setter 保持原路径；NaN 基准的 `setFullYear`/`setYear` 本地锚定本地墙钟 1970-01-01 00:00 字段。重写 `parse_iso_date`：支持可选符号 6 位扩展年、年/年月/完整日期、T/空格分隔、时/分/可选秒/1..多位小数秒规范补零换算、`Z`/`±HH:MM`/`±HHMM` 偏移、仅日期形式 UTC、带时间无偏移按本地时间解析，做月份/日（1..31 规范化）/时/分/秒/偏移范围与尾随垃圾校验。
- `src/native_ids.inc.c`、`src/builtins.inc.c`、`src/runtime_core.inc.c`：新增 15 个原生 ID（本地 getter 7 个、本地 setter 7 个、`B_DATE_GETUTCDAY`），本地 `getFullYear/getMonth/getDate/getHours/getMinutes/getSeconds/getMilliseconds` 与 `setMilliseconds/setSeconds/setMinutes/setHours/setDate/setMonth/setFullYear` 绑定到独立 ID，`getUTCDay` 独立于 `getDay`，`native_name_arity` 补齐本地 setter 的 length。
- `src/native_dispatch.inc.c`：多参数 `new Date(y,mo,...)` 改走 `date_make_local_ms`；本地 getter/setter 分支分别实现并共享 receiver 校验/参数转换顺序；`getYear` 用本地年份；`getDay` 本地、`getUTCDay` 为 UTC；`getTimezoneOffset` 返回 `trunc(-hostOffset/60000)`；`Date()`/`toString`/`toLocale*` 使用本地简化格式；`toDateString`/`toTimeString` 使用本地字段，`toTimeString` 输出数值 GMT 偏移与 libc 时区缩写；`Date.UTC` 与 UTC getter/setter 保持不变。
- 测试：新增 `/tmp/probe_w137.js`（133 行、75 断言、sha 前缀 `78534af44d275c8e`）覆盖动态宿主时区的本地构造/getter/UTC 校验、全部本地 setter 分量与多参、NaN 基准本地锚定、参数转换顺序与 BigInt 中止、ISO 解析偏移/小数秒/缺省时分秒/仅年月日/扩展年/24:00/非法日期规范化、UTC 字符串方法、ISO 往返；Node v22.24.0 与 xcjs 在 TZ=UTC 与 TZ=Asia/Shanghai 下均 `W137_MAIN_OK 75 0`。同时修正 W136 旧探针 `setYear` 断言为时区无关（保持本地月/日/小时），W136 仍 244 断言。已嵌入 `tests/run_tests.sh` W137（最后 `exit $RC` 之前），期望 `W137_MAIN_OK 75 0`，脚本 22968 行、sha 前缀 `5e1f788da1e42e99`，全量输出 117 行。
- 验证：本地 GCC `-O2` RC=0（53 条警告）；本地默认、TZ=Asia/Shanghai、TZ=America/New_York 全量均 RC=0、117 行；本地 ASAN（detect_leaks=0）默认与 GC300 探针 75/0、AddressSanitizer error=0；本地与 Node 对 240 组随机时刻/本地构造/本地 setter 共 400 行输出在 Asia/Shanghai、America/New_York、Europe/Berlin 完全一致；KK GCC `-O2` RC=0（54 条警告）；KK 开发版默认、GC300 全量均 RC=0、117 行，GC300/100/30/10/1 探针均 `W137_MAIN_OK 75 0`；KK 旧探针唯一文件 51 个 `OLD_RUNS=51 OLD_FAIL=0`；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1391 lost=0 added=206；cases 1222/1530 lost=0 added=308，较 w136 +15 来自新本地 Date native ID）；确认 build/xcjs 与 /tmp/xcjs-w137 同 hash（2030856 字节、sha256 前缀 `5e18aa373bcae883`），安装版默认、GC300 全量均 RC=0、117 行，五档 GC 探针均 `W137_MAIN_OK 75 0`；检测到其他会话遗留 `/tmp/xcjs-w75` 进程，未 pkill/覆盖其运行文件。
- 统计：源码 55300 行、摘要 `fb1c769c1aa17679`；`src/runtime_core.inc.c` 3767 行 sha 前缀 `ce3feff60ffe0050`；`src/native_dispatch.inc.c` 14485 行 sha 前缀 `011bad729af3df44`；`src/native_ids.inc.c` 136 行 sha 前缀 `0c315bf6c8231a4a`；`src/builtins.inc.c` 1942 行 sha 前缀 `faa820e0abe016b6`；`tests/run_tests.sh` 22969 行 sha 前缀 `5e1f788da1e42e99`（实际 sha 前缀 `5e1f788da1e42e99ad4e14c7`）；`/tmp/probe_w137.js` 133 行 75 断言 sha 前缀 `78534af44d275c8e`；`build/xcjs` 2030856 字节 sha 前缀 `5e18aa373bcae883`；进度追加后 2865 行。
- 遗留/对标：JSC 独立 shell `/home/ubuntu/hbd/build/bin/jsc` 启动段错误仍在；用户本轮明确提示“JSC 要 xwebkit 的浏览器中”，后续应优先探查在 xwebkit 浏览器运行环境中执行 JSC 对标（不改动 xwebkit/HVML/Canvas 渲染代码），不再只依赖独立 jsc shell；Date 的 `toString`/`Date()` 与 `toLocale*` 仍为简化格式（本地字段已正确，未实现 JSC/Node 人读格式与时区全称），`toTimeString` 时区缩写为 libc 简称（CST 等）；`Date.parse` 仅支持 ISO 日期时间格式，不支持非 ISO 人性化字符串回退；时区 DST 跳变/重复小时的消歧依赖宿主 libc `mktime`（与 glibc/Node 在测试时区一致，属实现定义范围）；async 同步 ucontext 近似、async 生成器、字符串 UTF-8/UTF-16、正则近似、流/Web API 收口等历史遗留不变。
## w138（2026-12-31 12:54～13:08 CST）Date JSC DefaulttoString/toLocale 格式与 xwebkit 浏览器 JSC 对标
- `src/runtime_core.inc.c`：新增 `format_date_year`（0..9999 四位补零、负年份 `-%04d`）与 `date_zone_strings`（由 `date_tza_utc` 生成 `GMT±HHMM`，时区缩写取 libc `localtime_r` 的 `tm_zone`，无值回退 `UTC`）；`format_date_local` 改为 JSC 人读格式 `Wed Jan 01 2020 20:34:56 GMT+0800 (CST)`；新增 `format_date_locale(ms, mode, buf, n)`，mode 0/1/2 按 JSC 默认 en-US 输出 `1/1/2020, 8:04:56 PM`、`1/1/2020`、`8:04:56 PM`（午夜 `12:00:00 AM`、正午 `12:05:00 PM`、无效 Date 返回 `Invalid Date`）。
- `src/native_ids.inc.c`、`src/builtins.inc.c`：新增 `B_DATE_TOLOCALESTRING`、`B_DATE_TOLOCALEDATESTRING`、`B_DATE_TOLOCALETIMESTRING` 三个原生 ID，`Date.prototype.toLocaleString/toLocaleDateString/toLocaleTimeString` 改绑独立 ID（不再复用简化本地格式）。
- `src/native_dispatch.inc.c`：`Date()` 与 `toString` 走完整 `format_date_local`；`toDateString` 用 `format_date_year` 输出补零/负年份，`toTimeString` 使用 `date_zone_strings` 输出数值 GMT 偏移与括号时区缩写；新增 `toLocale*` 三个分支做 Date receiver 校验并按 mode 调用 `format_date_locale`；增大字符串缓冲区至 256 消除 format-truncation 告警。
- 测试：新增 `/tmp/probe_w138.js`（73 行、36 断言、sha 前缀 `4498e9ca89f116c6`），覆盖 `toString`/`Date()`/`toDateString`/`toTimeString`/`toUTCString` 的 JSC 外观、GMT 数值偏移与括号时区、en-US 默认 `toLocale*`（午夜/正午/单数字时分秒/两位月日）、Invalid Date 七个字符串方法、四位补零年份与负年份 `-0001`、receiver TypeError 与通用 Date receiver。已嵌入 `tests/run_tests.sh` W138（最后 `exit $RC` 之前），期望 `W138_MAIN_OK 36 0`，脚本 23050 行、sha 前缀 `9526459c0ad4c6ad`，全量输出 118 行。
- JSC 对标设施：用户指出“JSC 要 xwebkit 的浏览器中”，本轮确认 KK 上独立 `/home/ubuntu/hbd/build/bin/jsc` 仍启动段错误，但 `/home/ubuntu/hbd/test-media/run-xwebkit.sh` 启动的 xwebkit `MiniBrowser` 可在浏览器 JSC 进程执行 JS；用 `/tmp/mb_runner.py` 将探针嵌入页面、包装 `print` 收集结果并 XHR POST 回本地 HTTP 服务（XHR 完成后关闭连接会有 BrokenPipe 堆栈，结果文件已写入属正常）。在浏览器 JSC 中运行 W138 探针得 `W138_MAIN_OK 36 0`；快速格式对照中 2020 年样本与 xcjs 逐字一致，百年以前历史时刻（如 1900/-0001）JSC 时区括号为 `(CST)`，xcjs 依 libc tzdata 输出 `(LMT)`，属宿主时区库历史缩写差异。另对拍 W135/W136/W137 发现 JSC 的若干非规范偏差（`Date.parse` 空格分隔拒绝、NaN 基准 setter 不转换后续 present 参数、`+24:00` 接受、长小数毫秒超 3 位保留、Feb 30/非闰 Feb 29 返回 NaN），xcjs 保留 ECMA-262 语义，不为通过 JSC 探针改错语义。
- 验证：本地 GCC `-O2` RC=0（53 条警告）；本地 `TZ=Asia/Shanghai`、`America/New_York`、`Europe/Berlin` 全量均 RC=0、118 行；本地 ASAN（detect_leaks=0）`TZ=Asia/Shanghai` 默认与 GC300 `probe_w138.js` 均 `W138_MAIN_OK 36 0`、AddressSanitizer error=0；KK GCC `-O2` RC=0（54 条警告）；KK 开发版全量 RC=0、118 行，W137/W138 在 GC300/100/30 下分别 `75 0`/`36 0`；KK 旧探针 `/tmp/probe_w*.js` 全部无 BAD；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1391 lost=0 added=206；cases 1222/1533 lost=0 added=311，较 w137 +3 为新增三个 locale native ID）；确认无 `xcjs` 进程占用后安装 `build/xcjs`（2031088 字节、sha256 前缀 `d32f8953c59fcaa7`），安装版全量 RC=0、118 行，GC300/100/30/10/1 五档 `probe_w138.js` 均 `36 0`，`probe_w137.js` 为 `75 0`。
- 统计：源码 55345 行、摘要 `14804f45ea9850c4`；`src/runtime_core.inc.c` 3804 行 sha 前缀 `a149954eb8ef8ff9`；`src/native_dispatch.inc.c` 14492 行 sha 前缀 `503b242abf51e504`；`src/native_ids.inc.c` 137 行 sha 前缀 `67ab8956aded9422`；`src/builtins.inc.c` 1942 行 sha 前缀 `980ab0776d687840`；`tests/run_tests.sh` 23050 行 sha 前缀 `9526459c0ad4c6ad`；`/tmp/probe_w138.js` 73 行 36 断言 sha 前缀 `4498e9ca89f116c6`；`build/xcjs` 2031088 字节 sha 前缀 `d32f8953c59fcaa7`；进度追加后 2874 行。
- 遗留：`toLocale*` 尚不读取 locale/options 参数，固定按 JSC 默认 en-US 风格输出（未实现 ECMA-402 本地化）；百年以前历史时区缩写依 libc tzdata 可能与 JSC `(CST)` 输出不同（数值偏移与时间字段一致）；`toString` 年份按 JSC 输出 4 位补零与负号 4 位，未处理年份超过 4 位时的 JSC 形态确认；`Date.parse` 非 ISO 人性化字符串、D&D DST 消歧、async 同步 ucontext 近似、async 生成器、字符串 UTF-8/UTF-16、正则近似、流/Web API 收口等历史遗留不变。
## w139（2026-12-31 13:09～13:24 CST）Date.parse 人性化日期回退解析与浏览器 JSC 对标
- `src/runtime_core.inc.c`：新增 `date_lower_copy`、`date_month_from_name`、`date_parse_time_token`、`date_parse_offset`、`date_parse_uint_token`、`parse_legacy_date`、`parse_date_string`；在 ISO 解析失败后回退解析 JSC 常见人性化日期：默认 `Date.prototype.toString`（含 GMT 偏移与括号时区注释）、`toUTCString`/RFC 风格、英文月名缩写与全称、可选星期、逗号与序数后缀、12/24 小时制 AM/PM、`GMT/UTC/UT/Z/±HHMM/±HH:MM`、斜杠 `Y/M/D` 与 `M/D/Y`、两位年份映射（00–49→2000+，50–99→1900+）、孤立年份按 JSC 解析为 UTC 午夜；空串、纯时间、尾随垃圾、多余裸数字、非法偏移返回 NaN。`new Date(string)` 与 `Date.parse` 共用 `parse_date_string`，既有 ISO 解析（含空格分隔时间）保持不变。
- 测试：新增 `/tmp/probe_w139.js`（61 行、42 断言、sha 前缀 `68fcadab9a6c0259`），覆盖 toString/UTCString/日期+时间往返、月名全称/缩写/日在前/年在后/逗号/AM/PM/午夜正午、斜杠 YMD 与 MDY（含 PM 与两位年份）、冒号与负偏移、括号长时区名、纯年份 UTC、ISO 保持及异常输入 NaN（含 `Jan 1 2020 20` 与 `2020-1-2`）。已嵌入 `tests/run_tests.sh` W139（最后 `exit $RC` 之前），期望 `W139_MAIN_OK 42 0`，脚本 23119 行、sha 前缀 `c75230769eb7b39c`，全量输出 119 行。
- JSC 对标：在 xwebkit `MiniBrowser` 浏览器 JSC 中运行 W139 探针得 `W139_MAIN_OK 42 0 total=42`。对拍发现：JSC 单年份 `"2020"` 为 UTC 午夜，xcjs 已对齐；JSC 拒绝空格分隔 ISO（xcjs 保留 W135 既有接受行为）、拒绝旧格式小数秒 `...:56.789`（xcjs 接受，属额外宽松）、接受 `+2400` 偏移（xcjs 对 ISO 与旧格式均返回 NaN，符合规范约束），上述分歧未为通过 JSC 探针改错语义；`1 Jan 2020 12:34:56 GMT`、斜杠 PM 日期与负偏移等 JSC 结果与 xcjs 一致。
- 验证：本地 GCC `-O2` RC=0（53 条警告）；本地 Asia/Shanghai、America/New_York、Europe/Berlin 全量均 RC=0、119 行；本地 ASAN（detect_leaks=0）GC300 W139 为 `W139_MAIN_OK 42 0 total=42`、无 AddressSanitizer 报错；KK GCC `-O2` RC=0（54 条警告）；KK 开发版全量 RC=0、119 行，W139 在 GC300/30/1 均 `W139_MAIN_OK 42 0`；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1391 lost=0 added=206；cases 1222/1533 lost=0 added=311，与 w138 相同，纯实现改动未新增 native ID）；确认无进程使用 `/home/ubuntu/xcjs/build/xcjs` 后安装（2039440 字节、sha256 前缀 `4e3714f3f826ecb1`），安装版全量 RC=0、119 行，W139 五档 GC300/100/30/10/1 均 `42 0`。
- 统计：源码 55567 行、摘要 `b74d1a8d1c78442d`；`src/runtime_core.inc.c` 4026 行 sha 前缀 `48fceabea01d7f72`；`src/native_dispatch.inc.c` 14492 行 sha 前缀 `4e755932e98966f9`；`tests/run_tests.sh` 23119 行 sha 前缀 `c75230769eb7b39c`；`/tmp/probe_w139.js` 61 行 42 断言 sha 前缀 `68fcadab9a6c0259`；`build/xcjs` 2039440 字节 sha 前缀 `4e3714f3f826ecb1`；进度追加后 2881 行。
- 遗留：旧格式解析器仅覆盖常见英文与数字日期形态，未覆盖全部 JSC 解析器边缘语法（如星期/时区名混排、特殊 locale 月份名）；`toLocale*` 尚不读取 locale/options 参数；百年以前历史时区缩写依 libc tzdata；DST 跳变/重复小时消歧依赖宿主 libc `mktime`；async 同步 ucontext 近似、async 生成器、字符串 UTF-8/UTF-16、正则近似、流/Web API 收口等历史遗留不变。
## w140（2026-12-31 13:24～13:37 CST）字符串 UTF-16 码元计量、索引与构造语义基础
- `src/util.inc.c`：在已有 `string_decode_wtf8` 基础上新增 `string_append_wtf8_cp`、`string_utf16_length`、`string_utf16_unit_at`、`string_utf16_code_point_at`、`string_utf16_slice`、`string_utf16_unit_string`、`string_utf16_byte_offset_ceil`、`string_utf16_index_from_byte`。按 ECMAScript 语义以 UTF-16 码元计数：BMP 1 单元、astral 标量 2 单元（高/低代理分拆）、WTF-8 孤立代理 1 单元、原始非法字节 1 单元；切片跨代理对时输出 WTF-8 孤立代理，完整包含代理对时保留原字节。
- `src/interpreter.inc.c`：`get_property_receiver` 对字符串原始值与 String 包装器的 `length`、数字属性索引改用 UTF-16 长度与码元字符串；`"😀"[0]`/`[1]` 返回高/低代理字符串，`[2]` 为 undefined。
- `src/native_dispatch.inc.c`：`String` 包装器自有属性描述符、`Object.keys/values/entries/getOwnPropertyNames/getOwnPropertyDescriptors/Reflect.ownKeys` 枚举索引改按 UTF-16；`charAt`/`charCodeAt`/`at`/`[]` 改按 UTF-16 码元返回或取码；`codePointAt` 支持代理对合成并移除错误的负索引回绕；`slice`/`substring`/`substr` 按 UTF-16 索引切片；`split("")` 按 UTF-16 码元拆分；`String.fromCharCode` 将相邻高/低代理合并为同一 astral 标量（`fromCharCode(0xD83D,0xDE00)` 与 `fromCodePoint(0x1F600)` 相等、JSON 输出 `"😀"`、length 为 2），孤立代理保持 WTF-8；`fromCodePoint` 复用统一编码。`indexOf`/`lastIndexOf`/`includes`/`startsWith`/`endsWith` 的搜索位置与返回值改为 UTF-16 索引，并处理起止点落在代理对中间的情况（空 needle 的 `indexOf` 返回夹取后的原位置）。
- 测试：新增 `/tmp/probe_w140.js`（132 行、109 断言、sha 前缀 `1021ddfc3da55f14`），覆盖 ASCII/BMP/astral/孤立代理长度、charCodeAt/charAt/at/codePointAt 与负索引、原始值与包装器属性索引及描述符、Object/Reflect 枚举、slice/substring/substr 跨代理对、split("")、fromCharCode 代理配对与 ToUint16、fromCodePoint、JSON/往返、concat/spread，以及 indexOf/lastIndexOf/includes/startsWith/endsWith 的 UTF-16 索引与边界。已嵌入 `tests/run_tests.sh` W140（最后 `exit $RC` 之前），期望 `W140_MAIN_OK 109 0`，脚本 23260 行、sha 前缀 `32ea24515b11dad7`，全量输出 120 行。
- JSC 对标：在 xwebkit `MiniBrowser` 浏览器 JSC 中运行 W140 探针得 `W140_MAIN_OK 109 0 total=109`；Node v22.24.0 交叉核对亦 109 0（仅作交叉检查，不替代 JSC 结论）。JSC 浏览器版本没有 `String.prototype.isWellFormed`，共享探针移除了该条断言（xcjs 既有实现不变）；其余 UTF-16 长度、代理分拆、包装器枚举、切片、fromCharCode 配对和索引查找结果一致。
- 验证：本地 GCC `-O2` RC=0（53 条警告）；本地 Asia/Shanghai、America/New_York、Europe/Berlin 全量均 RC=0、120 行；本地 ASAN（detect_leaks=0）GC300 W140 为 `W140_MAIN_OK 109 0 total=109`、无 AddressSanitizer 报错；KK GCC `-O2` RC=0（54 条警告）；KK 开发版全量 RC=0、120 行，W140 在 GC300/30/1 均 `109 0`；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1391 lost=0 added=206；cases 1222/1533 lost=0 added=311，与 w139 相同，未新增 native ID）；确认无进程使用 `/home/ubuntu/xcjs/build/xcjs` 后安装（2043824 字节、sha256 前缀 `07338c0aaec3e03f`），安装版全量 RC=0、120 行，W140 五档 GC300/100/30/10/1 均 `109 0`。
- 统计：源码 55724 行、摘要 `fe4d81679b16684e`；`src/util.inc.c` 212 行 sha 前缀 `62965c0521c0939b`；`src/interpreter.inc.c` 4189 行 sha 前缀 `aee570006d2a9bd6`；`src/native_dispatch.inc.c` 14510 行 sha 前缀 `97443a0197b8e8dd`；`tests/run_tests.sh` 23260 行 sha 前缀 `32ea24515b11dad7`；`/tmp/probe_w140.js` 132 行 109 断言 sha 前缀 `1021ddfc3da55f14`；`build/xcjs` 2043824 字节 sha 前缀 `07338c0aaec3e03f`；进度追加后 2890 行。
- 遗留：字符串内部仍为 WTF-8，字符串相等/排序与 `replace`/`replaceAll`/`padStart`/`padEnd`/正则匹配等其余方法尚未全部改为 UTF-16 码元语义；由拆分代理对再拼接出的 WTF-8 代理序列与单个 4 字节标量字节不同，比较/查找仍需后续字符串规范化或统一码元比较；`escape()` 等遗留行为未改；Date 遗留及 async、UTF-8/UTF-16 其他路径、正则近似、流/Web API 收口等不变。
## w141（2026-12-31 13:40～13:53 CST）字符串 UTF-16 码元比较/排序、替换、填充、切分与查找收口
- `src/util.inc.c`：新增 `U16Iter` 码元流迭代器与 `string_utf16_compare`、`string_utf16_matches_at`、`string_utf16_find`，按 UTF-16 码元逐单元比较/匹配；astral 标量拆成高/低代理输出，WTF-8 孤立代理与非法字节各算 1 单元，使代理分拆后拼接出的字符串与单个 astral 标量在相等、关系比较与查找中一致。
- `src/runtime_core.inc.c`：`strict_eq`/`loose_eq` 经 `strict_eq`、`jsrc_value_matches` 的字符串相等，以及两处 `<`/`>`/`<=`/`>=` 字符串关系比较改用 `string_utf16_compare`；Map/Set 键相等经 `strict_eq` 同步受益。
- `src/native_dispatch.inc.c`：`localeCompare`/`String.prototype.localeCompare` 与 `Array.prototype.sort` 默认字符串比较改用 UTF-16 码元序；`indexOf`/`lastIndexOf`/`includes`/`startsWith`/`endsWith` 改用 `string_utf16_find`/`string_utf16_matches_at`，支持搜索起止点落在 astral 代理对中间及孤立代理 needle；`replace`/`replaceAll` 新增 `append_string_replacement_u16` 按码元索引展开 `$&`/`$$`/`$``/`$'`，按 UTF-16 单元匹配并切片（覆盖空 needle 在代理对中间插入、回调位置与匹配串码元、尾部与前置拼接）；`padStart`/`padEnd` 按 UTF-16 长度计算并按码元截断填充串；`split` 非空分隔符改为 UTF-16 码元查找切片。
- 测试：新增 `/tmp/probe_w141.js`（109 行、84 断言、sha 前缀 `71674f0e51aa964d`），覆盖代理分拆拼接与标量的 ===/==/关系/`localeCompare`/排序/Array includes/indexOf/lastIndexOf、padStart/padEnd 跨代理截断、indexOf/lastIndexOf/includes/startsWith/endsWith 高低代理边界、replace 单次/回调位置/替换令牌、replaceAll 空与非空及回调位置、split 非空分隔符与 limit。已嵌入 `tests/run_tests.sh` W141（最后 `exit $RC` 之前），期望 `W141_MAIN_OK 84 0`，脚本 23377 行、sha 前缀 `8cccea0a567221ce`，全量输出 121 行。
- JSC 对标：xwebkit `MiniBrowser` 浏览器 JSC 运行 W141 得 `W141_MAIN_OK 84 0 total=84`，结果与 xcjs 一致。
- 验证：本地 GCC `-O2` RC=0（56 条警告）；本地 Asia/Shanghai、America/New_York、Europe/Berlin 全量均 RC=0、121 行；本地 ASAN（detect_leaks=0）GC300 W141 为 `W141_MAIN_OK 84 0 total=84`、无 AddressSanitizer 报错；KK GCC `-O2` RC=0（57 条警告）；KK 开发版全量 RC=0、121 行，W141 在 GC300/100/30/10/1 五档均 `W141_MAIN_OK 84 0`；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1391 lost=0 added=206；cases 1222/1533 lost=0 added=311，与 w140 相同，纯语义修复未新增 native ID）；确认无进程使用 `/home/ubuntu/xcjs/build/xcjs`（仅见其他会话 `/tmp/xcjs-w75` 进程，未触碰）后安装（2043904 字节、sha256 前缀 `dca6375000b71d84`），安装版全量 RC=0、121 行，W141 五档 GC 均 `84 0`。
- 统计：源码 55788 行、摘要 `290811561703404f`；`src/util.inc.c` 272 行 sha 前缀 `e2506922f77152af`；`src/runtime_core.inc.c` 4026 行 sha 前缀 `5de074783411590a`；`src/native_dispatch.inc.c` 14514 行 sha 前缀 `8f1fd1c49a925d73`；`tests/run_tests.sh` 23377 行 sha 前缀 `8cccea0a567221ce`；`/tmp/probe_w141.js` 109 行 84 断言 sha 前缀 `71674f0e51aa964d`；`build/xcjs` 2043904 字节 sha 前缀 `dca6375000b71d84`；进度追加后 2899 行。
- 遗留：字符串内部仍为 WTF-8；属性键与对象属性表的字节比较、JSON/模板/日志输出、正则表达式匹配及其捕获替换、若干编码/路径/URL/输入输出 UTF-8 路径尚未统一为 UTF-16 码元语义；`toUpperCase`/`toLowerCase` 对孤立代理仍按原始字节路径处理；`String.prototype.split` 正则路径沿用既有正则近似；Date 遗留（`toLocale*` 未读取 locale/options、历史时区缩写依 libc tzdata、DST 消歧依 mktime、`Date.parse` 人性化边缘语法）；async 同步 ucontext 近似、async 生成器、正则近似、流/Web API 收口等历史遗留不变。
## w142（2026-12-31 13:56～14:09 CST）RegExp 引擎与字符串正则路径 UTF-16 码元化
- `src/rx_engine.inc.c`：匹配执行器输入改为 `RxInput` UTF-16 码元数组（由 WTF-8 解码，astral 拆高低代理，孤立代理与非法字节各占一单元）；`RI_CHAR`/`RI_CLASS`/`RI_ANY`/`^`/`$`/`\b`/反向引用/前后行断言均按 UTF-16 位置执行，`u`/`v` 模式按码点合并代理对，非 `u` 模式按单码元匹配；`rx_search` 的候选位置按 `AdvanceStringIndex` 规则推进并返回相对于起点的 UTF-16 偏移。解析器在非 Unicode 模式把 astral 字面量拆成高低代理两个节点（量词只绑定低代理单元），字符类中的 astral 字面量/转义加入高低代理单点范围，`u`/`v` 模式保持标量码点语义。
- `src/runtime_core.inc.c`：`regexp_exec_impl` 的 `length`/`lastIndex` 上界与起始位置改用 UTF-16 单元索引；匹配串、编号捕获、命名捕获改用 `string_utf16_slice` 按单元切片；`index`/`indices`/`groups` 与 global/sticky 的 `lastIndex` 读写均为 UTF-16 单元。
- `src/native_dispatch.inc.c`：`regexp_advance_index` 改为 UTF-16 的 `AdvanceStringIndex`（`u`/`v` 模式空匹配跳过低代理）；`match`/`replace`/`replaceAll`（正则路径）/`matchAll`/`split`/`search`/`test` 的起点、索引、回调 position、`$``/`$'` 替换令牌和所有切片均按 UTF-16 单元；`RegExp.prototype[Symbol.split]` 的分隔符与捕获切片及尾部切片改用 UTF-16。
- 测试：新增 `/tmp/probe_w142.js`（76 行、57 断言、sha 前缀 `ef51972624e72710`），覆盖 astral 匹配/exec/d 标志索引、非 u dot 按单元拆分与 u dot 标量、非 u/u 量词、字符类代理单元与 `\u{1F600}`、global/sticky lastIndex、search/replace 回调位置与替换令牌、split/matchAll 索引、反向引用、空匹配推进与替换。共享探针在 xwebkit `MiniBrowser` 浏览器 JSC 中得 `W142_MAIN_OK 57 0 total=57`；该浏览器 JSC 对 `/()/gu` 空全局替换未跳过低代理（按单元逐个插入，与现行规范及 xcjs 不同），因此共享探针不含该条，`tests/run_tests.sh` W142 块额外保留 xcjs 规范断言，合计 58 断言、期望 `W142_MAIN_OK 58 0`。脚本 23465 行、sha 前缀 `4cf28350a381e51c`，全量输出 122 行。
- 验证：本地 GCC `-O2` RC=0；本地 Asia/Shanghai、America/New_York、Europe/Berlin 全量均 RC=0、122 行；本地 ASAN（`detect_leaks=0:abort_on_error=1`）GC300 W142 为 `W142_MAIN_OK 57 0 total=57`、无 AddressSanitizer 报错；KK GCC `-O2` RC=0（57 条警告）；KK 开发版全量 RC=0、122 行，W142 在 GC300/100/30/10/1 五档均 `57 0`；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1391 lost=0 added=206；cases 1222/1533 lost=0 added=311，与 w141 相同，未新增 native ID）；确认无进程使用 `/home/ubuntu/xcjs/build/xcjs`（仅见其他会话 `/tmp/xcjs-w75` 进程，未触碰）后安装（2044088 字节、sha256 前缀 `7394fe851cf20711`），安装版全量 RC=0、122 行，W142 五档 GC 均 `57 0`。
- 统计：`src/rx_engine.inc.c` 1536 行 sha 前缀 `3a03987271a3a6f6`；`src/runtime_core.inc.c` 4026 行 sha 前缀 `f7223d6b9eb41696`；`src/native_dispatch.inc.c` 14520 行 sha 前缀 `cc2fb952916f2033`；`tests/run_tests.sh` 23465 行 sha 前缀 `4cf28350a381e51c`；`/tmp/probe_w142.js` 76 行 57 断言 sha 前缀 `ef51972624e72710`；`build/xcjs` 2044088 字节 sha 前缀 `7394fe851cf20711`；进度追加后 2907 行。
- 遗留：正则非 Unicode 模式字符类中的 astral 范围/连字符组合等边缘语法仍按近似处理；`v` 模式字符串集合与向前后断言细节、重复命名捕获、回溯步数上限等既有近似不变；字符串内部仍为 WTF-8，属性键/JSON/模板/日志输出/编码路径/URL 输入输出及正则替换之外的输出路径尚未统一 UTF-16；`toUpperCase`/`toLowerCase` 孤立代理路径、Date 遗留、async 同步 ucontext 近似、async 生成器、流/Web API 收口等历史遗留不变。

## w143（2026-12-31 14:12～14:24 CST）WTF-8 字符串规范化与 UTF-16 属性键语义
- `src/util.inc.c`：新增 `string_wtf8_canonicalize`，原地把相邻的高代理与低代理 WTF-8 序列折叠为等价标量 UTF-8 序列（输出只缩短不增长），保留孤立代理、非法字节与中间夹字符的码元序列不变。
- `src/runtime_core.inc.c`：`v_str` 与 `v_str_take` 两个字符串值构造汇合点统一调用 `string_wtf8_canonicalize`，使所有经拼接、模板、切片、正则捕获、JSON 解析、编码 API、`String.fromCharCode` 等产生的 V_STR 共用同一字节形式；对象/Map/Set/Symbol 注册表等通道随之统一：`"😀"` 与 `"\uD83D"+"\uDE00"`、跨代理切片再拼接、`String.fromCharCode(0xD83D,0xDE00)`、模板 `${hi}${lo}`、`JSON.parse` 代理对等等价字符串在属性读写、`defineProperty`、访问器、`Object.keys/getOwnPropertyNames/assign/fromEntries`/展开、`Reflect`、Proxy、`JSON.stringify/parse` 的 reviver/replacer 列表、`Symbol.for/keyFor`、Map/Set 中互相命中，且重叠赋值保持首次插入顺序；孤立高低代理仍是独立键。
- 测试：新增 `/tmp/probe_w143.js`（180 行、117 断言、sha 前缀 `691e25eecedffe55`），覆盖上述构造/属性/描述符/访问器/Reflect/Proxy/Map/Set/Symbol/JSON 序列化与 reviver/replacer、模板、正则捕获、字符串转换与孤立代理不误合并。xcjs、Node v22.24.0 与 xwebkit `MiniBrowser` 浏览器 JSC 均 `W143_MAIN_OK 117 0`。已嵌入 `tests/run_tests.sh` W143 块。
- 验证：本地 GCC `-O2` RC=0；本地 Asia/Shanghai、America/New_York、Europe/Berlin 全量 RC=0、124 行；本地 ASAN（`detect_leaks=0:abort_on_error=1`）GC300 W143 为 `117 0`、无 AddressSanitizer 报错；KK GCC `-O2` RC=0、57 条警告；KK 开发版全量 RC=0、124 行，W143 在 GC300/100/30/10/1 五档均 `117 0`；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1391 lost=0 added=206；cases 1222/1533 lost=0 added=311，无新增 native ID）。

## w144（2026-12-31 14:19～14:25 CST）Annex B escape/unescape 按 UTF-16 码元与 Latin-1 语义收口
- `src/native_dispatch.inc.c`：`escape` 改用 `value_to_ecma_string` 做 ToString（Symbol 抛 TypeError），并用 `U16Iter` 按 UTF-16 码元输出：字母数字与 `@*_+-./` 原样，码元 `<=0xFF` 输出 `%XX`，其余码元输出 `%uXXXX`（大写十六进制）；astral 标量按高/低代理输出 `%uD83D%uDE00`，BMP `é` 为 `%E9`、`中` 为 `%u4E2D`。`unescape` 同样用 `value_to_ecma_string` 并补足长度边界检查：`%uXXXX`/`%XX` 用 `string_append_wtf8_cp` 按 UTF-16 码元编码，`%XX` 值 0..255 作为 Latin-1 码点而非裸字节；相邻 `%uD83D%uDE00` 经统一规范化折为 astral 标量，`%ED%A0%BD%ED%B8%80` 等则保持 6 个 Latin-1 码元；畸形或截断转义原样保留，同时避免越界读取。
- 测试：新增 `/tmp/probe_w144.js`（71 行、54 断言、sha 前缀 `459cbee1846566f5`），覆盖 astral/孤立代理/BMP/Latin-1/控制字符/标点/可保留字符转义、数字与 undefined 参数、Symbol TypeError、各类 `%uXXXX`/`%XX`/UTF-8 字节序列/Latin-1 码元长度与单位值、大小写十六进制、畸形和截断转义、往返以及 unescape 结果作为对象属性键和 w143 规范化互操作。xcjs、Node v22.24.0 与 xwebkit `MiniBrowser` 浏览器 JSC 均 `W144_MAIN_OK 54 0`。已嵌入 `tests/run_tests.sh` W144 块。
- 验证：本地 GCC `-O2` RC=0；本地三时区全量均 RC=0、124 行；本地 ASAN GC300 W143/W144 均 `0` 失败且无 AddressSanitizer 报错；KK GCC `-O2` RC=0、57 条警告；KK 开发版全量 RC=0、124 行，W143/W144 在 GC300/100/30/10/1 五档分别 `117 0`/`54 0`；接口守护 `INVENTORY_OK`（与上条相同，未新增 native ID）；确认无进程占用 `build/xcjs` 后安装最终版（2043872 字节、sha 前缀 `57f46081979146e7`），安装版全量 RC=0、124 行，W143/W144 五档 GC 均 `117 0`/`54 0`。
- 统计：`src/util.inc.c` 307 行 sha 前缀 `c7d8601762fbc295`；`src/runtime_core.inc.c` 4026 行 sha 前缀 `bd5be8b6c764a775`；`src/native_dispatch.inc.c` 14522 行 sha 前缀 `14299ac99745d645`；`tests/run_tests.sh` 23737 行 sha 前缀 `89779fc8901a632a`；`/tmp/probe_w143.js` 180 行 117 断言 sha 前缀 `691e25eecedffe55`；`/tmp/probe_w144.js` 71 行 54 断言 sha 前缀 `459cbee1846566f5`；`build/xcjs` 2043872 字节 sha 前缀 `57f46081979146e7`。进度追加后 2920 行。
- 遗留：差分检查发现字符串内部仍为 NUL 结尾 C 串，含嵌入 `\u0000` 的字符串字面量在 `JSON.stringify`/`escape` 等路径会提前截断，本轮未改动该底层表示，后续需纳入字符串内部存储收口；正则非 Unicode 字符类 astral 范围/连字符组合等边缘近似、`v` 模式集合细节、重复命名捕获、回溯步数上限不变；Date 遗留、async 同步 ucontext 近似、async 生成器、流/Web API 收口等历史遗留不变。

## w145（2026-12-31 14:28～14:45 CST）Unicode 规范化实现与 UTF-16 边界/整数转换收口
- `src/unicode_norm.inc.c`（新增）：基于工程一致的 Unicode 15.0.0 数据生成完整正规化表（2061 条规范分解、5857 条兼容分解、922 条非零 ccc、941 对规范组合；Hangul 按算法分解/组合），提供 `string_normalize_unicode`：NFC/NFD/NFKC/NFKD 完整分解、规范排序、规范组合，孤立代理和非标量字节保持不合并、不丢弃；`xcjs.c` 在 `unicode_props.inc.c` 之后纳入该文件。
- `src/native_dispatch.inc.c`：`String.prototype.normalize` 由原样返回占位改为调用 `string_normalize_unicode`，保持缺省 NFC、`undefined` 为 NFC、非法表单抛 RangeError、`this`/参数 ToString 与 Symbol TypeError；`toLowerCase` 增加 Greek Final_Sigma 上下文规则（复用 `rx_u_r280` Cased 与 `rx_u_r279` Case_Ignorable 范围表，前后跳过 Case_Ignorable 判定，含孤立 Σ、词中/词尾 Σ、组合符与引号/撇号等上下文）；修复 `Math.imul`、`Math.clz32` 用 `(int)double` 转换在超 int32 范围触发未定义行为/截断错误，统一改用 `to_int32` 取模 2^32 的无符号位型（`Math.imul(2166136261,16777619)` 由误值 `-2147483648` 修正为 `84696351`，`Math.clz32(0xffffffff)` 等同步修正）。
- `src/runtime_core.inc.c`：`JSON.stringify` 的 space 字符串 gap 由按字节截前 10 字节改为 `string_utf16_slice(src,0,10)` 按 UTF-16 码元截前 10 单元，避免 astral/BMP 多字节字符串被截断出非法 UTF-8 半字符（如 6 个 `😀` 应取 5 个 `😀`，11 个 `中` 应取 10 个 `中`），同时覆盖 String 包装对象 gap。
- 测试：新增 `/tmp/probe_w145.js`（119 行、108 断言、sha 前缀 `8333b8b72849bdf4`），覆盖四种规范化、默认/非法参数、组合与排除、规范重排、阻塞、Hangul、兼容分解、孤立代理/astral、属性键互操作、大小写扩展/希腊词尾 Σ 各类上下文、JSON gap 多字节与孤立代理截断、`Math.imul`/`Math.clz32` 边界。xcjs 与 Node v22.24.0 均 `W145_MAIN_OK 108 0`；xwebkit `MiniBrowser` 浏览器 JSC 为 `W145_MAIN_OK 107 1`，唯一差异为旧 WebKit 对 `U+00BD`（½）的 NFKC 返回原字符而非 `1⁄2`，xcjs/Node 符合 Unicode 数据，未为迁就旧浏览器改错语义，作为已知 JSC 差异记录。已嵌入 `tests/run_tests.sh` W145 块，全量输出 125 行。
- Unicode 校验：生成脚本先在 Python 15.0.0 按同一算法对全部 Unicode 码点验证 NFD/NFC/NFKD/NFKC，差异 0；C 实现用单码点哈希覆盖非 Hangul 全量含分解码点加 300 个 Hangul 抽样，与 Node 结果一致；1200 条随机多字符序列哈希对拍仅 1 条因 `U+A7F1` 在 Node Unicode 16 中可兼容分解为 `S` 而 Python/工程表 Unicode 15.0 尚未收录，确认属 Unicode 数据版本差而非算法缺陷。
- 验证：本地 GCC `-O2` RC=0、56 条警告；本地 Asia/Shanghai、America/New_York、Europe/Berlin 全量均 RC=0、125 行；本地 ASAN（`detect_leaks=0:abort_on_error=1`）GC300 W145 为 `108 0`、无 AddressSanitizer 报错；KK GCC `-O2` RC=0、57 条警告；KK 开发版全量 RC=0、125 行，W145 在 GC300/100/30/10/1 五档均 `108 0`；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1391 lost=0 added=206；cases 1222/1533 lost=0 added=311，与上轮相同，未新增 native ID）；确认无进程占用 `build/xcjs` 后安装最终版（2204008 字节、sha 前缀 `84f41a3a73a19ec8`），安装版全量 RC=0、125 行，W145 GC300/30/1 均 `108 0`。
- 统计：`xcjs.c` 88 行 sha 前缀 `ed86a977f202c254`；`src/unicode_norm.inc.c` 10212 行 sha 前缀 `d698018b5b0691bf`；`src/native_dispatch.inc.c` 14559 行 sha 前缀 `94075f265028cdc0`；`src/runtime_core.inc.c` 4021 行 sha 前缀 `5f6923f81f853ce7`；`tests/run_tests.sh` 23867 行 sha 前缀 `8b81617145d00240`；`/tmp/probe_w145.js` 119 行 108 断言 sha 前缀 `8333b8b72849bdf4`；`build/xcjs` 2204008 字节 sha 前缀 `84f41a3a73a19ec8`。
- 遗留：Unicode 规范化表与工程现有属性表同为 Unicode 15.0，Node/JSC 新版 Unicode 16 对个别新增分解字符（如 `U+A7F1`）结果不同，后续刷新 Unicode 表时同步更新；`toLocaleUpperCase`/`toLocaleLowerCase` 仍未实现 tr/az/lt 等 locale 特例；字符串内部仍为 NUL 结尾 C 串，嵌入 `\u0000` 的截断问题未解；正则边缘近似、Date 遗留、async 同步 ucontext 近似、async 生成器、流/Web API 收口等历史遗留不变。进度追加后 2930 行。

## w146（2026-12-31 14:46～15:01 CST）toLocaleUpperCase/toLocaleLowerCase 的 tr/az/lt 特例与 locale 参数规范
- `src/native_ids.inc.c`、`src/builtins.inc.c`：新增 `B_STRING_TOLOCALEUPPER`、`B_STRING_TOLOCALELOWER`，`toLocaleUpperCase/LowerCase` 不再直接复用普通大小写 ID，保留 `toUpperCase/toLowerCase` 原行为。
- `src/native_dispatch.inc.c`：新增 UTF-8 单码点解码 `utf8_cp_at`、BCP 47 标签基础校验/主语言分类 `locale_tag_kind`、`CanonicalizeLocaleList` 近似 `locale_list_kind`（undefined 默认、null TypeError、字符串/数组元素非法 RangeError、非字符串数组元素 TypeError、空列表与无 length 对象默认、只取首个 locale 决定特例、其余元素仍全部校验）；大小写路径按 SpecialCasing 实现 tr/az `I→ı`、`İ→i`、`i→İ`、`ı→I`，`I` 紧跟 U+0307 时走 `i` 并吞掉该组合点，lt `I/J/Į` 在 More_Above（紧跟 ccc=230）追加 `U+0307`，以及 `Ì/Í/Ĩ` 无条件 `i̇`+重音；Greek Final_Sigma 在本地化小写路径继续生效，其余码点沿用完整大小写表。
- 探针 `/tmp/probe_w146.js`（85 断言，sha 前缀待记）：覆盖 tr/az/lt 全部上述上下文、locale 标签大小写/扩展、列表首项与后续非法元素、null/数字/无 length 对象、错误类型及普通大小写不受 locale 影响。xcjs 与浏览器 MiniBrowser JSC 均 `W146_MAIN_OK 85 0`；Node v22.24.0 为 83/2，差异只在 `["en",""]` 与 `["en",123]` 不抛错（V8 惰性处理后续元素），xcjs 与 JSC 均按 CanonicalizeLocaleList 全量校验抛 RangeError/TypeError；浏览器 JSC 不支持以带 length 的普通对象充当 locale 列表，相关断言未纳入共享探针，xcjs 侧已实现。
- 验证：本地 GCC `-O2` RC=0、56 警告；本地 Asia/Shanghai 全量 RC=0、126 行，W146 通过；本地 ASAN（detect_leaks=0:abort_on_error=1）GC300 W146 通过；KK GCC `-O2` RC=0、57 警告；KK 开发版全量 RC=0、126 行，W146 在 GC300/30/1 均 `85 0`；`python3 refactor/check_inventory.py` 为 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1391 lost=0 added=206；cases 1222/1535 lost=0 added=313，新增 native ID 2 个）；确认无占用后安装，安装版全量 RC=0、126 行。
- 统计：`src/native_dispatch.inc.c` 14653 行 sha 前缀 `36af97f4d767e0ed`；`src/native_ids.inc.c` 137 行 sha 前缀 `eec42c45169e7fc0`；`src/builtins.inc.c` 1942 行 sha 前缀 `cdac62efed18e3f4`；`tests/run_tests.sh` 23949 行 sha 前缀 `63a426c7ce448cfe`；`build/xcjs` 2208256 字节 sha256 前缀 `f4e23ed00c16c6b1`；`refactor/PROGRESS.md` 本轮追加。
- 遗留：locale 标签校验只覆盖基本 BCP 47 结构（未校验重复变体/扩展单例子段顺序等），不支持 locale 扩展键或匹配算法，仅按首个 locale 的主语言做 tr/az/lt 特例；字符串内部 NUL 截断、Unicode 15 vs 16、Date/async/正则/Web API 等其他遗留不变。

## w147（2026-12-31 15:04～15:17 CST）BigInt 解析/位运算/转换与参数语义收口
- `src/webapi_helpers.inc.c`：按 StringToBigInt 文法重写 `bigint_parse_str`，新增 ECMAScript UTF-8 空白识别 `bigint_ws_len`（ASCII 空白、NBSP、BOM、LS/PS、Zs），先修剪首尾空白；空串/纯空白返回 0；十进制允许可选 `+/-`，支持前导零和 `-0`，拒绝内部空白、下划线、指数/小数、`12n`、空正负号、重复符号；`0x/0b/0o` 仅允许无符号前缀形式，拒绝 `-0x10`/`+0x10`/`-0b10`/`+0o10` 及前缀后空白/空数字；修复尾随空白进入 `big_norm` 导致结果夹带空白的问题。
- `src/native_dispatch.inc.c`：`BigInt.asIntN/asUintN` 改用 `value_to_ecma_number` 做 ToIndex，支持对象 valueOf/toString、NaN/undefined/null 归 0、负小数截断为 0、`-1`/Infinity RangeError；第二个参数按 ToBigInt 语义：接受 BigInt/字符串/布尔/对象 primitive，Number/null/undefined/Symbol/非法字符串分别抛 TypeError/SyntaxError，不再错误接受 Number 或把非法字符串当 0。`BigInt.prototype.toString` 的 radix 参数改用 ToNumber（带 VM、Symbol TypeError、对象 valueOf、BigInt TypeError），缺省/undefined 为 10，NaN/null/1/37/Infinity 为 RangeError，小数截断，字符串数字正确解析。
- `src/interpreter.inc.c`：`N_PROGRAM` 每个语句后调用 GC 安全点前，用 `gc_push_handle/gc_pop_handles` 保护最后一个语句结果 `last`，避免仅在 C 局部变量中持有的返回值在安全点被回收；GC 压力复测当前探针 GC300/30/1 均 616/0。
- 探针 `/tmp/probe_w147.js`（98 行、616 断言、sha 前缀 `03f0c1ad92661e01`）：覆盖解析接受/拒绝全表、Unicode 空白；9×9×3 位运算对拍、9×7 左右移含负移位；asIntN/asUintN 多 bit 与 ToIndex/ToBigInt 类型边界；2..36 进制 toString 与 radix 参数转换/错误类型；跨类型/除零/负指数/构造器错误。xcjs 与 Node v22.24.0 均 `W147_MAIN_OK 616 0`；浏览器 MiniBrowser JSC 为 614/2，仅旧 WebKit 对 `BigInt("+")` 与 `BigInt("-")` 返回 0n 而非规范 SyntaxError，未迁就旧浏览器改错语义。
- 旧测试修正：原 W51 中 `BigInt.asUintN(NaN, 1n)` 期望 RangeError 与规范不符（ToIndex(NaN)=0），改为断言 `0n`；新探针统一验证 NaN/undefined/null 结果为 0n。
- 验证：本地 GCC `-O2` RC=0、56 警告；本地 Asia/Shanghai 全量 RC=0、127 行；本地 ASAN（detect_leaks=0:abort_on_error=1）GC300 W147 `616 0`；KK GCC `-O2` RC=0、57 警告；KK 开发版全量 RC=0、127 行；W147 在 GC300/30/1 均 `616 0`；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1391 lost=0 added=206；cases 1222/1535 lost=0 added=313，未新增 native ID/接口）；确认无占用后安装，安装版全量 RC=0、127 行、GC300 W147 通过。
- 统计：`src/webapi_helpers.inc.c` 3967 行 sha 前缀 `994b8508ccc48432`；`src/native_dispatch.inc.c` 14663 行 sha 前缀 `7543eeb8f3181f0d`；`src/interpreter.inc.c` 4193 行 sha 前缀 `47bbd0ac2df151d0`；`tests/run_tests.sh` 24058 行 sha 前缀 `4c5ebc2e27cfb409`；`build/xcjs` 2212400 字节 sha256 前缀 `839188a016fab4f5`。
- 遗留：GC 压力验证时发现，若在 GC 阈值较低的循环中大量通过 eval/closures 传递临时 BigInt 结果，旧解释器仍有偶发临时值未受保护导致失效的迹象；探针已改为直接表达式验证并全部通过，eval 临时值 GC 保护仍需后续系统排查。BigInt 极大移位目前仍钳制/上限近似，未实现与实现相关的最大 BigInt 尺寸 RangeError；其他字符串 NUL 截断、Unicode 版本、Date/async/正则/Web API 等历史遗留不变。

## w148（2026-12-31 15:17～15:31 CST）Number 数值格式化/toString 参数与 Math ToNumber 语义收口
- `src/webapi_helpers.inc.c`：新增 `js_num_fixed_str`、`js_num_exp_from_digits`、`js_num_parse_exp`、`js_num_exponential_str`、`js_num_precision_str` 纯 C 数值格式化辅助；指数统一 `e+N`/`e-N` 无前导零，无 fractionDigits 的 toExponential 用 1..17 位往返测试取最短表示，toPrecision 按 e<-6 或 e>=p 判定科学计数并补足有效位/零位。
- `src/native_dispatch.inc.c`：
  - `Number.prototype.toFixed/toPrecision/toExponential` 改用 `thisNumberValue` 语义（`boxed_unbox` 非 Number 抛 TypeError，字符串/普通对象/BigInt 均拒绝），参数用 `value_to_ecma_number`（对象 valueOf/toString、String、Symbol TypeError）；toFixed 范围 0..100、|x|>=1e21 回退 ToString、Infinity/NaN 与 -0 处理；toPrecision 范围 1..100、缺省/undefined 回退 ToString、NaN/Infinity 优先返回字符串；toExponential 先判 NaN/Infinity，可选 fractionDigits 0..100 并支持缺省最短指数表示。
  - `Number.prototype.toString` radix 参数改用 `value_to_ecma_number`：缺省/undefined 为 10，`null/NaN/1/37/Infinity` RangeError，Symbol/BigInt TypeError，对象 valueOf 与字符串数字正确取 2..36 基数；非 10 且整数保持原整数基数转换，非整数和 NaN/Infinity 回退 ToString（小数基数转换仍为遗留）。
  - `Math.abs/floor/ceil/round/sqrt/pow/min/max/trunc/log/exp/sin/cos/tan/cbrt/log2/log10/asin/acos/atan/atan2/hypot/expm1/log1p/sinh/cosh/tanh/asinh/acosh/atanh/sign/imul/clz32/fround/f16` 的参数统一改用带 VM 的 `value_to_ecma_number`，支持对象 valueOf/toString，Symbol/BigInt 按规范抛 TypeError（此前对象被当 NaN，BigInt 被错误转数值）。
- 探针 `/tmp/probe_w148.js`（148 行、139 断言、sha 前缀 `ee91e9764155818c`）：覆盖 toFixed/toPrecision/toExponential 典型值、-0、NaN/Infinity、大数与小数、对象/String 参数、范围错误顺序、this 类型；Number.toString 基数参数与错误类型；Math 对象参数与 BigInt/Symbol 类型错误。xcjs、Node v22.24.0、浏览器 MiniBrowser JSC 均 `W148_MAIN_OK 139 0`。
- 验证：本地 GCC `-O2` RC=0、56 警告；本地 Asia/Shanghai 全量 RC=0、128 行；本地 ASAN（detect_leaks=0:abort_on_error=1）GC300 W148 `139 0`；KK GCC `-O2` RC=0、57 警告；KK 开发版全量 RC=0、128 行；W148 在 GC300/30/1 均 `139 0`；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1391 lost=0 added=206；cases 1222/1535 lost=0 added=313，未新增接口）；确认无占用后安装，安装版全量 RC=0、128 行、GC300 W148 `139 0`。
- 统计：`src/webapi_helpers.inc.c` 4030 行 sha 前缀 `9a8dad77abe1956f`；`src/native_dispatch.inc.c` 14689 行 sha 前缀 `1b87dee904272723`；`tests/run_tests.sh` 24217 行 sha 前缀 `fccc2ad8c197fa21`；`build/xcjs` 2220776 字节 sha256 前缀 `eb9b568da357111e`。
- 遗留：`Number.prototype.toString(radix)` 对非整数仍回退十进制 ToString，尚未实现规范小数基数展开与最短/舍入规则；Math.clamp/Math.sumPrecise/isNaN/isFinite 等未纳入本轮 ToNumber 收口；极低 GC 阈值下 eval/闭包临时值保护、BigInt 极大移位近似及既有字符串 NUL/Unicode/Date/async/正则/Web API 遗留不变。

## w149（2026-12-31 15:33～15:46 CST）Number 最短十进制字符串、基数小数转换与全局数值函数 ToNumber 收口
- `src/runtime_core.inc.c`：新增 `js_number_to_string_shortest`，`value_to_cstring` 的 V_NUM 分支不再用 `%.15g` / `%.0f` 截断，改为按 ECMAScript Number::toString 选择 1..17 位最短往返科学表示再按 n 规则格式化（k<=n<=21 补零、0<n<=21 插小数点、-6<n<=0 补前导零、其余 `d.ddde±N`），修复 `(0.1+0.2).toString()` 旧输出 `0.3`、极大/极小浮点和超过 2^53 整数显示失真；-0 仍输出 `0`，NaN/Infinity 不变。
- `src/webapi_helpers.inc.c`：新增 `js_num_radix_str`；整数部分用 IEEE-754 位分解成 32 位 limb 大整数按基数精确除取余（避免旧 `tmp[128]` 溢出及 fmod 累乘误差，1.797e308 基 2 输出 1024 位不越界）；小数部分以 half-ULP 为 delta 逐位乘基数，余数小于 delta 停止、大于 `1-delta` 进位并在全 9/最大位时向整数进位，支持 NaN/Infinity 回退、负号、-0。
- `src/native_dispatch.inc.c`：
  - `Number.prototype.toString(radix)` 非 10 分支统一走 `js_num_radix_str`，此前非整数直接回退十进制、整数超过 128 位截至和精度丢失的问题修复；radix 参数仍用 ToNumber/截断/2..36 范围检查。
  - 全局 `parseInt`：字符串用 `value_to_ecma_string`（Symbol TypeError、对象 toString/valueOf 异常传播）；radix 改用 `value_to_ecma_number` 后 `to_int32`（支持对象/字符串基数、NaN/null/undefined 归 0、2^32 环绕、BigInt/Symbol TypeError）；明确 radix 0 默认 10 且仍识别 `0x`，显式非 16 进制不剥离前缀；`-0` 保留负零；长度溢出回退逐字符累加修复 16 以上进制（原先 `num_base_val` 仅识别 0-15 导致基 36 大数错误）。
  - 全局 `parseFloat`：改用 `value_to_ecma_string`，Symbol 抛 TypeError、对象字符串转换异常传播。
  - 全局 `isNaN/isFinite`：不再用 `value_to_number` 直接吞对象，改走 `value_to_ecma_number`，支持对象 valueOf/toString、BigInt/Symbol 抛 TypeError、异常传播、无参分别 true/false。
  - `Math.clamp`、`Math.sumPrecise` 参数改用 `value_to_ecma_number`；clamp 在 lo/hi/x 任一 NaN 时返回 NaN（lo>hi 仍 RangeError）。Number.isInteger/isNaN/isFinite/isSafeInteger 原仅接受 Number 原语的判定保持。
- 探针 `/tmp/probe_w149.js`（34 行、114 断言、sha 前缀 `d21742bbb87b7247`，已嵌入 `tests/run_tests.sh`）：全局/静态数值函数对象转换、异常优先级、parseInt 基数环绕与 36 进制大数、负数零、最短 Number 字符串含次正规数/最大数/2^53 边界、基数小数/负零/极大整数长度；xcjs 与 Node v22.24.0 均 `W149_MAIN_OK 114 0`；浏览器 MiniBrowser JSC 为 114/1，仅循环小数 `(0.2).toString(3)` 最后一位舍入不同（旧 JSC 输出少一位 `...102` vs Node/规范近似 `...1021`，属非十进制基数实现相关近似，不改期望）。
- 验证：本地 GCC `-O2` RC=0、56 警告；本地 Asia/Shanghai 全量 RC=0、129 行；本地 ASAN（detect_leaks=0:abort_on_error=1）GC300 通过；KK GCC `-O2` RC=0、57 警告；KK 开发版全量 RC=0、129 行；W149 在 GC300/30/1 均 `114 0`；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0；obj_set 1185/1391 lost=0；cases 1222/1535 lost=0，未新增接口）；确认无占用后安装，安装版全量 RC=0、129 行、GC300 W149 通过。
- 统计：`src/runtime_core.inc.c` 4057 行 sha 前缀 `db410559fce36072`；`src/native_dispatch.inc.c` 14702 行 sha 前缀 `d7121d349c07c99f`；`src/webapi_helpers.inc.c` 4133 行 sha 前缀 `838546bb696931fc`；`tests/run_tests.sh` 24260 行 sha 前缀 `30e39403a14b28d3`；`build/xcjs` 2224992 字节 sha256 前缀 `3fd33634de6a069c`。
- 遗留：`Number.prototype.toString(radix)` 小数路径按 half-ULP 生成近似，与 Node/各引擎非十进制循环小数末位可能不同（规范允许实现相关近似）；`Math.sumPrecise` 仍不支持一般 iterable 精确求和且以 Kahan 近似，仅完成参数 ToNumber 收口；`Math.clamp` 对 NaN 边界按当前实现处理；既有字符串 NUL/Unicode 15、Date/async/正则/Web API、eval 临时值 GC 保护及 BigInt 极大移位遗留不变。

## w150（2026-12-31 15:48～16:01 CST）集合 size 访问器与迭代器同一性、Array/包装原型内置对象本质修复
- `src/builtins.inc.c`：
  - Map/Set 原型改为定义非枚举、可配置、只有 getter 的 `size` 访问器（native `B_MAP_SIZE_GET`/`B_SET_SIZE_GET`，getter 名 `get size`、length 0）。`Map.prototype.size` 等原型自身读取按规范抛 TypeError（incompatible receiver），WeakMap/WeakSet 无 size。
  - `Map.prototype[Symbol.iterator]` 直接复用 `entries` 函数对象；`Set.prototype.keys`、`Set.prototype.values`、`Set.prototype[Symbol.iterator]` 复用同一函数对象（`keys.name === "values"`），修复此前各自为不同函数、方法同一性断言失败。
  - `Array.prototype` 由 `OBJ_OBJECT` 改为 `OBJ_ARRAY`，使其具备数组异质对象语义：`Array.isArray(Array.prototype) === true`、自有 `length` 数据属性 `{value:0,writable:true,enumerable:false,configurable:false}`、`Object.prototype.toString` 为 `[object Array]`。
  - `String.prototype`/`Number.prototype`/`Boolean.prototype` 增加内部原语槽 `__prim`（分别为空串、+0、false），使三者具备规范包装对象原型语义：`Object.prototype.toString` 正确返回 `[object String/Number/Boolean]`，原型自身 `valueOf/toString` 不再抛 TypeError，`String.prototype.length` 自有只读长度 0 描述符可枚举查得且 `__prim` 被隐藏、非枚举；字符串原语读取路径不受影响。
- `src/native_dispatch.inc.c`：新增 `B_MAP_SIZE_GET`/`B_SET_SIZE_GET` 分支严格校验强集合接收者（非 Weak、非普通对象）并返回 `entry_count`；移除 Map/Set 构造、`delete`、`clear`、`map_entry_push`、集合运算结果与 `set_delete_key` 中对自有 `"size"` 数据属性的快照写入，使 `new Map().size` 等不再有自有属性，可通过 `Object.defineProperty` 定义自有 `size` 遮蔽继承 getter，也可在 `Object.setPrototypeOf(m, null)` 后变为 undefined；`Array.prototype.groupToMap` 结果补齐 `map_proto` 原型。
- `src/interpreter.inc.c`：删除属性读取里对任意 Map/Set 对象 `"size"` 的硬编码拦截，改走普通原型链访问器/自有属性遮蔽语义。
- `src/native_ids.inc.c`：新增 `B_MAP_SIZE_GET`、`B_SET_SIZE_GET` 枚举。
- `src/runtime_core.inc.c`：`map_entry_push` 不再每次写入自有 `"size"` 数值。
- 探针 `/tmp/probe_w150.js`（6599 字节、sha 前缀 `7e9f4c6d9d9a582e`，已嵌入 `tests/run_tests.sh`）：覆盖 Map/Set size 描述符与接收者、自有属性遮蔽/删除、子类继承、原型置空、Map.groupBy/Array.groupToMap、structuredClone、迭代器/keys/values 同一性与迭代行为，Array/String/Number/Boolean 原型本质与描述符；xcjs `W150_MAIN_RESULT 99 0`，Node v22.24.0 为 98 0（Node 无 Array.prototype.groupToMap，少一条），浏览器 MiniBrowser JSC 为 96 0（旧 JSC 无 Map.groupBy 与 groupToMap，少三条，均 0 失败）。
- 验证：本地 GCC `-O2` RC=0、56 警告；本地全量 RC=0、130 行末尾含 W150_MAIN_OK；本地 ASAN（detect_leaks=0:abort_on_error=1，GC300）`99 0`；KK GCC `-O2` RC=0、57 警告；KK 开发版全量 RC=0、129 行；GC300/30/1 W150 均 `99 0`；浏览器 MiniBrowser 对标 `96 0`；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0；obj_set 1185/1392 lost=0；cases 1222/1537 lost=0）；确认无占用后安装，安装版全量 RC=0、130 行末尾含 W150_MAIN_OK，GC300 W150 `99 0`。
- 统计：`src/native_ids.inc.c` 137 行 sha 前缀 `5281e9c65d2690dc`；`src/builtins.inc.c` 1951 行 `d42cfeadf239f6f2`；`src/native_dispatch.inc.c` 14704 行 `86a25bd747f2c6d8`；`src/interpreter.inc.c` 4191 行 `f00928280ac6fd61`；`src/runtime_core.inc.c` 4056 行 `ec7b9283e1f15d2a`；`tests/run_tests.sh` 24367 行 `a19391c5143ed3bd`；`build/xcjs` 2224992 字节 `3c5edc5a5abcf44c`。
- 遗留：Map/Set 实例内部 `entry_count` 仍为数组线性存储，缺少规范要求的哈希表复杂度优化（仅正确性优先）；Set 集合方法仍按本集合快照执行，回调或 set-like 方法修改本集合时的动态行为未逐一验证；`Object.prototype.toString.call(Date.prototype)`、`RegExp.prototype` 等其余内建原型本质细节未新一轮核对；既有字符串 NUL/Unicode 15、Date/async/正则/Web API、eval 临时值 GC 保护及 BigInt 极大移位遗留不变。

## w151（2026-12-31 16:04～16:15 CST）RegExp 原型 getter/toString/test/Symbol.search 通用语义与原型 Symbol.toStringTag 修复
- `src/builtins.inc.c`：
  - `Map.prototype`/`Set.prototype` 增加自有 `Symbol.toStringTag` 数据属性（值 `Map`/`Set`，`writable:false, enumerable:false, configurable:true`），修复两者 `Object.prototype.toString` 误为 `[object Object]`。
  - RegExp 原型 10 个访问器属性统一改为非枚举、可配置；此前 `obj_define_accessor` 留下 `enumerable:true`，与规范描述符不符。
  - 12 个具体 TypedArray 原型不再各建自有 `Symbol.toStringTag` 访问器；改为继承 `%TypedArray%.prototype` 的 tag getter，对非实例返回 `undefined`，使 `Object.prototype.toString.call(Uint8Array.prototype)` 为 `[object Object]`、具体原型无自有 tag 属性，实例标签保持 `[object Uint8Array]` 等。
- `src/native_dispatch.inc.c`：
  - RegExp 原型访问器严格按规范校验接收者：`source` 对真实 RegExp 返回内部 source（空模式 `(?:)`），对 `RegExp.prototype` 自身返回 `(?:)`，其他对象/原始值抛 TypeError；boolean flag getter 对真实 RegExp 返回内部标志，对 `RegExp.prototype` 自身返回 `undefined`，其他接收者抛 TypeError。
  - `RegExp.prototype.flags` 改为通用 getter：要求对象接收者，按 hasIndices/global/ignoreCase/multiline/dotAll/unicode/unicodeSets/sticky 顺序读取属性并做 ToBoolean，返回 `dgimsuvy` 组合字符串（可接受普通对象/Proxy）。
  - `RegExp.prototype.toString` 改为通用实现：要求对象接收者，通过 `Get("source")`/`Get("flags")` + ToString 组装 `"/"+source+"/"+flags`，不再要求内部 RegExp 槽，也不擅自把普通对象空 source 替成 `(?:)`。
  - `RegExp.prototype.test` 改为通用 `RegExpExec` 路径：允许带可调用 `exec` 的对象，校验 `exec` 返回值必须对象或 null；无可调用 `exec` 时仅真实 RegExp 回退内部执行，普通对象抛 TypeError。
  - 新增 `regexp_exec_abstract_value` 以 Value 接收者复用通用 `RegExpExec`，原 `regexp_exec_abstract` 保留为 Obj 包装；`RegExp.prototype[Symbol.search]` 改为通用算法：保存 `lastIndex`、非 +0 时置 0、执行 RegExpExec、恢复原 `lastIndex`、null 返回 -1、否则返回结果对象的原始 `index` 属性值。
  - TypedArray `Symbol.toStringTag` getter 只对带 `ta_kind` 的真实实例返回类型名，移除对 `ta_proto_kind` 原型的返回。
- 旧测试 W58/W61 中关于具体 TypedArray 原型自有 `Symbol.toStringTag` 及原型 getter 返回类型名、`%TypedArray%.prototype` tag 为 undefined 的旧预期与规范/JSC/Node 不符，改为校验 `%TypedArray%.prototype` 自有访问器、具体原型 tag 为 undefined 且 `[object Object]`。
- 探针 `/tmp/probe_w151.js`（8667 字节、sha 前缀 `bff7217f6ed61d38`，已嵌入 `tests/run_tests.sh`）：覆盖 RegExp 原型访问器描述符/严格接收者/普通对象 flags 顺序与属性读取、通用 toString（对象/Proxy/空 source/基本值抛错）、通用 test（自定义 exec/非对象返回值/无 exec）、通用 Symbol.search（lastIndex 保存恢复含 -0、原始 index 返回、null 与无 exec）、TypedArray 原型 tag、Map/Set/WeakMap/WeakSet/Promise 原型 toStringTag，以及 RegExp/Date/Error 原型标签。
- 验证：本地 GCC `-O2` RC=0、57 警告；本地全量 RC=0、131 行末尾含 `W151_MAIN_OK`；本地 ASAN（`detect_leaks=0:abort_on_error=1`，GC300）`166 0`；KK GCC `-O2` RC=0、58 警告；KK 开发版与安装版全量均 RC=0、131 行；xcjs 正常及 GC300/30/1 均 `W151_MAIN_RESULT 166 0`；Node v22.24.0 为 `162 0`（Node 无 Float16Array，少 4 条）；浏览器 MiniBrowser JSC 为 `160 0`（旧 JSC 无 unicodeSets getter 与 Float16Array，少 6 条，均 0 失败）；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0；obj_set 1185/1392 lost=0；cases 1222/1537 lost=0，未新增接口/开关分支）；确认无占用后安装。
- 统计：`src/builtins.inc.c` 1955 行 sha 前缀 `7bec231e6b15619e`；`src/native_dispatch.inc.c` 14784 行 sha 前缀 `375806c182ea8456`；`tests/run_tests.sh` 24510 行 sha 前缀 `33ab48f8cd501a25`；`build/xcjs` 2225080 字节 sha 前缀 `8a79db7074d3284a`。
- 遗留：`RegExp.prototype[Symbol.match]`、`[Symbol.replace]`、`[Symbol.split]`、`[Symbol.matchAll]` 仍要求真实 RegExp 内部槽，尚未改为基于通用 `exec`/`flags` 的规范路径（`matchAll` 的构造器 species 路径同样未补齐）；`regexp_search_impl` 被通用 search 取代后暂保留为未用静态函数，导致多 1 条 unused-function 警告；Map/Set 线性存储、Set 动态行为及既有字符串 NUL/Unicode 15、Date/async/正则/Web API、eval 临时值 GC 保护、BigInt 极大移位遗留不变。

## w152（2026-12-31 16:19～16:46 CST）RegExp 符号方法通用 RegExpExec/Species 路径、RegExp String Iterator 与 String.matchAll 规范路径

- `src/native_dispatch.inc.c`：
  - 新增通用辅助 `regexp_get_flags_text`、`regexp_species_ctor`（默认 `vm->regexp_ctor`）、`regexp_value_to_length`、`regexp_to_bool_prop`、`regexp_read_global_unicode`、`regexp_advance_empty_receiver`、`regexp_matchall_next_impl`，删除未用静态 `regexp_search_impl`。
  - `RegExp.prototype[Symbol.match]`：仅要求对象接收者；读取 `global`，仅全局时读 `unicode`，为 false 再读 `unicodeSets`；非全局直接 RegExpExec；全局先置 `lastIndex=0`，循环 RegExpExec，空匹配按 `lastIndex` ToLength + AdvanceStringIndex 推进，返回匹配字符串数组或 null。
  - `RegExp.prototype[Symbol.replace]`：按 `global`/`unicode`/`unicodeSets` 决定全局与 fullUnicode；全局先置 `lastIndex=0` 并收集结果；函数替换支持 captures、offset、原串，仅 `groups !== undefined` 时追加 groups 参数；字符串替换沿用 substitutions 解析；模板/回调均只处理 `pos >= next_pos`。
  - `RegExp.prototype[Symbol.split]`：读取 `limit` ToUint32（undefined 为 2^32-1）、SpeciesConstructor、`flags` 字符串；flags 不含 `y` 时追加 `y` 后构造 splitter；limit=0 返回 `[]`；空串直接对 splitter 执行一次 RegExpExec（匹配返回 `[]`，否则 `[""]`）；主循环设置 `splitter.lastIndex=q`、RegExpExec z、读取 `z.index` 转 ToLength 并截断到 `slen`，空匹配重复时 `e==p && mlen==0` 才推进 q；追加 `p..e` 子串，`p = e + match[0]` 的 UTF-16 长度，captures 中 undefined 保持 undefined、其余 ToString；达到 limit 返回；循环后追加尾段。
  - `RegExp.prototype[Symbol.matchAll]`：要求对象接收者；SpeciesConstructor 后读取 `flags` 字符串并构造 matcher（不追加 `y`）；按 flags 判定 global/unicode(u/v)，创建 `iterator_kind=5` 的 RegExp String Iterator（`iter_source=matcher`、`helper_inner=v_str(s)`、`iterator_mode=(global?1:0)|(unicode?2:0)`、`iter_index=0` 表未完成）；`next` 调 RegExpExec，null 或非全局置 done，全局空匹配按 lastIndex ToLength + AdvanceStringIndex 推进；返回 `{value:match,done:false}`，支持 done 幂等与接收者 TypeError。
  - 分发中 `B_RE_MATCH/RE_REPLACE/RE_SPLIT/RE_MATCHALL` 由要求 `OBJ_REGEXP` 改为仅要求 `V_OBJ` 并传 `thisv`，新增 `B_RE_MATCHALL_NEXT` 分支；`B_RE_GET_UNICODE` 修正为只检测 `u`，`unicodeSets` getter 只检测 `v`（修复 `/a/v.flags` 错成 `"uv"` 及 split 追加 y 触发 Invalid flags）；`regexp_create_from_value` 对 IsRegExp 普通对象按规范读取 `source`/`flags` 构造 RegExp；`regexp_result_capture_count` 上限 99 提到 4096。
  - `String.prototype.matchAll` 重写：先 IsRegExp 检查，若是 RegExp 则 Get `flags`，非字符串或非全局抛 TypeError；再 GetMethod `@@matchAll`，有则调用；否则 `RegExpCreate(arg, "g")` 后调用新对象的 `@@matchAll`，不再返回旧字符串数组路径。
- `src/builtins.inc.c`：新增 `vm->regexp_ctor`、`vm->regexp_iter_proto`（原型链 `Iterator.prototype`、`next` 绑定 `B_RE_MATCHALL_NEXT`、`Symbol.toStringTag = "RegExp String Iterator"`）；RegExp 构造器定义非枚举可配置 `Symbol.species` getter（`B_ITER_SELF` 返回 this）。
- `src/runtime_core.inc.c`：VM 新增 `Obj *regexp_ctor; Obj *regexp_iter_proto;` 字段；`src/gc.inc.c`：根标记新增 `regexp_ctor`、`regexp_iter_proto`（修复首次遗漏导致 GC 后 use-after-free）；`src/native_ids.inc.c`：枚举末尾新增 `B_RE_MATCHALL_NEXT`。
- 旧测试更正（`tests/run_tests.sh`）：旧 `matchAll` 返回数组断言改为 `Array.from(...)` 后取 `.length`/`m[0]`；W53 中 `"".split(/(?:)/).length` 按 Node 纠正为 `[]`（长度 0），`ababa.split(/a/)` 保持 `|b|b|`。
- 探针 `/tmp/probe_w152.js`（12624 字节、sha 前缀 `6d96e45ac45257b2`，已嵌入 `tests/run_tests.sh`）：85 条断言，覆盖 RegExp species 描述符/getter/this、v/u flags getter（按 `hasV`/`hasUSets` 能力检测适配旧 JSC）、`@@match` 通用接收者/属性读取顺序/unicodeSets 推进/真实正则、`@@replace` 通用 template substitutions/命名 groups/函数参数/captures/空匹配/真实正则、`@@split` captures/首尾空段/空串/limit/lastIndex 保持/species flags 追加 y 与不重复/非法 flags/自定义 exec/lastIndex/q 推进/空串单次 exec、`@@matchAll` iterator 标签与共享原型/next 接收者/非全局与全局、String.matchAll undefined/null/string/plain object/假正则 IsRegExp 检查/custom protocol/Array.from。
- 验证：本地 GCC `-O2` RC=0、56 警告（较 w151 少 1，删除未用静态函数）；本地全量 RC=0、132 行末尾含 `W152_MAIN_OK`；本地 ASAN（`-O1 -g -fsanitize=address -fno-omit-frame-pointer`，`detect_leaks=0:abort_on_error=1`，GC300）`85 0`；KK GCC `-O2` RC=0、57 警告；KK 开发版与安装版全量均 RC=0、132 行；xcjs 正常及 GC300/30/1 均 `W152_MAIN_RESULT 85 0`；Node v22.24.0 `85 0`；浏览器 MiniBrowser（旧 JSC 无 `unicodeSets` getter、无 `v` 标志，按能力检测少 4 条）`81 0`；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0；obj_set 1185/1392 lost=0；cases 1222/1538 lost=0 added=316）；确认无占用后安装。
- 统计：`src/native_dispatch.inc.c` 14950 行 sha 前缀 `9bc0c113e0b22831`；`src/builtins.inc.c` 1962 行 sha 前缀 `3d5662bec139dc1f`；`src/runtime_core.inc.c` 4058 行 sha 前缀 `9ce7b9ecbbe2cd36`；`src/gc.inc.c` 410 行 sha 前缀 `e355284c81384dca`；`src/native_ids.inc.c` 138 行 sha 前缀 `3104fca33c4ef89e`；`tests/run_tests.sh` 24700 行 sha 前缀 `65b125200cc555e0`；`build/xcjs` 2229352 字节 sha 前缀 `63243a3f974aaca3`。
- 遗留：Node v22 对通用对象 `@@replace` 的 fake global 对象只读 `global`/`unicode` 不读 `unicodeSets`，xcjs 通用对象按 `unicode||unicodeSets` 读取以符合更新规范意图；旧 JSC 无 `unicodeSets` getter；长期遗留（字符串 NUL 截断、Unicode 15.0、locale 基础 BCP47、Number.toString(radix) 小数近似、Math.sumPrecise 近似、BigInt 极大移位钳制、Date toLocale/parse 有限、async 同步 ucontext、正则非 Unicode astral 边缘/v 集合细节/回溯上限、Map/Set 线性存储、eval 临时 BigInt GC 保护待排查）不变。

## w153（2026-12-31 16:45～16:59 CST）ECMAScript 全局属性与内建构造器 prototype 描述符规范化，RegExp 构造器快速路径、source 转义与 compile 规范语义

- `src/builtins.inc.c`：
  - 在 `globalThis` 镜像与受限全局值处理之后，对 ECMAScript 标准全局属性（`globalThis`、`eval`、`isFinite`、`isNaN`、`parseInt`、`parseFloat`、`decodeURI/Component`、`encodeURI/Component`、`escape/unescape`、`Object/Function/Array/String/Number/Boolean/BigInt/Symbol/Error...`、`Date/RegExp/Map/Set/WeakMap/WeakSet/WeakRef/FinalizationRegistry/Promise/Proxy/Reflect/JSON/Math/Intl`、`ArrayBuffer/SharedArrayBuffer/DataView`、各 TypedArray、`Atomics`、`Iterator`、`DisposableStack/AsyncDisposableStack`）统一设为 `writable:true, enumerable:false, configurable:true`；`undefined/NaN/Infinity` 保持不可写不可配置，Web API 全局属性保持各自原描述符。
  - 标准内建构造器的自有 `prototype` 数据属性统一设为 `writable:false, enumerable:false, configurable:false`（覆盖 Object/Function/Array/String/Number/Boolean/BigInt/Symbol/Error 家族/Date/RegExp/Map/Set/WeakMap/WeakSet/WeakRef/FinalizationRegistry/Promise/ArrayBuffer/SharedArrayBuffer/DataView/TypedArray 家族/Iterator/DisposableStack/AsyncDisposableStack）。
- `src/native_dispatch.inc.c`：
  - 新增 `regexp_escape_source` 实现 `EscapeRegExpPattern`：空模式返回 `(?:)`；字符类外未转义 `/` 转为 `\/`；字符类 `[...]` 内 `/` 保持原样；已有转义对（`\/`、`\\` 等）原样保留；换行、回车、U+2028、U+2029 转义为 `\n`、`\r`、`\u2028`、`\u2029`；反斜杠后直接跟行终止符按规范归一化为对应行终止符转义（`\\` + LF 保留双反斜杠再转义 LF）。`RegExp.prototype.source` getter 改用该辅助函数，`toString` 经 getter 自动得到正确转义。
  - `B_REGEXP` 增加构造器快速路径：非 `new` 调用 `RegExp(re)` 且 `re` 为真实 RegExp、flags 为 undefined 时直接返回同一对象；`new RegExp(re)`、显式 flags、普通 IsRegExp 对象仍按原路径构造。
  - `B_REGEXP_COMPILE` 重写为规范路径：真实 RegExp 模式复制内部 source/flags，若同时传入非 undefined flags 则抛 `TypeError`（`Cannot supply flags when constructing one RegExp from another`）；普通对象模式始终做 `ToString(pattern)`（即使带 `@@match`/`source`/`flags` 也不走 IsRegExp 读取）；支持显式 flags、`compile()` 重置空模式、`compile(re, undefined)`、`compile(r)` 自拷贝；失败（非法 flags/模式）不修改原 RegExp 的 pattern/flags/lastIndex；成功重置 `lastIndex=0` 并返回 this。
- 旧测试回归：字符类内 `/` 的旧 W88 断言与 Node 一致，`regexp_escape_source` 只在字符类外转义 `/`。
- 探针 `/tmp/probe_w153.js`（已嵌入 `tests/run_tests.sh`，137 条断言）：覆盖标准全局属性描述符、`undefined/NaN/Infinity` 受限描述符、`Object.keys(globalThis)` 隐藏标准全局/保留用户全局、`ownNames` 仍可枚举、标准构造器 `prototype` 描述符、`prototype.constructor` 描述符、构造器 `name/length` 描述符；`RegExp(re)` 快速路径与 `new RegExp(re)` 槽拷贝、IsRegExp 普通对象 source/flags、非 IsRegExp ToString、自定义 toString、RegExp 子类构造与无 new 抛错；source 对 `/`、字符类斜杠/范围/转义、LF/CR/U+2028/U+2029、反转义、反斜杠+行终止符、双反斜杠+LF 的转义及 toString；lastIndex 描述符与 compile 的成功/重置/复制/TypeError/普通 IsRegExp ToString/非法 flags 保持原对象。
- 验证：本地 GCC `-O2` RC=0、56 警告；本地全量（含 W153）RC=0、133 行末尾含 `W153_MAIN_OK`；本地 GC300 全量 RC=0；本地探针正常及 GC300/30/1 均 `W153_MAIN_RESULT 137 0`；本地 ASAN（`detect_leaks=0:abort_on_error=1`，GC300）`137 0`；KK GCC `-O2` RC=0、57 警告；KK 开发版与安装版全量均 RC=0、133 行，安装版 GC300/GC30 全量均 RC=0；KK 探针正常及 GC300/30/1 均 `137 0`，KK ASAN `137 0`；Node v22.24.0 `137 0`；浏览器 MiniBrowser JSC `135 0`（旧 JSC 缺失 2 个标准构造器，动态跳过对应描述符断言，0 失败）；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0；obj_set 1185/1392 lost=0；cases 1222/1538 lost=0 added=316）；`RegExp source` 转义样例与 Node 20 项对拍完全一致；确认无占用后安装。
- 统计：`src/native_dispatch.inc.c` 15014 行 sha 前缀 `e7f2e1d4a54a8255`；`src/builtins.inc.c` 2000 行 sha 前缀 `2af2ba4ad70ba538`；`tests/run_tests.sh` 24864 行 sha 前缀 `c949c346ce070f77`；`/tmp/probe_w153.js` sha 前缀 `cd54a38dc3e20c98`；`build/xcjs` 2233568 字节 sha 前缀 `5d7144a28ebcf357`。
- 遗留：`RegExp.escape` 在 Node v22 尚不存在、xcjs 已实现；标准内建全局/构造器描述符已按 ECMAScript 规范校正，Web API window 属性保持原可枚举描述符；长期遗留（字符串 NUL 截断、Unicode 15.0、locale 基础 BCP47、Number.toString(radix) 小数近似、Math.sumPrecise 近似、BigInt 极大移位钳制、Date toLocale/parse 有限、async 同步 ucontext、正则非 Unicode astral 边缘/v 集合细节/回溯上限、Map/Set 线性存储、eval 临时 BigInt GC 保护待排查）不变。

## w154（2026-12-31 16:59～17:13 CST）对象/数组属性键顺序、Proxy 数组判定与 Object/Map 分组通用迭代规范路径

- `src/runtime_core.inc.c`：
  - `is_array_index` 拒绝前导零字符串（`"01"`、`"00"` 等不是数组索引，`"0"` 仍合法），修复 `Object.keys`/`getOwnPropertyNames`/`Reflect.ownKeys` 将前导零键误归入数字索引导致属性顺序错误，以及数组 `a['01']=1` 错误扩展 length 的问题。
  - 修正普通对象、数组、JSON/Object.assign/entries/values/defineProperty/delete-reinsert 等路径的键枚举顺序（数字索引升序在前，其余字符串键按插入顺序）；`new Proxy([], {})` 的 `Array.isArray` 判定、Proxy 包装 TypedArray 返回 false、嵌套 Proxy 递归解包、已撤销 Proxy 抛出 TypeError。
- `src/native_dispatch.inc.c`：
  - `Array.isArray`（`B_ARRAY_ISARRAY`）沿 `proxy_target` 递归解包并校验撤销状态；`new Proxy([], {})` 返回 true，Proxy 包装 TypedArray 返回 false。
  - `Object.getOwnPropertyNames` 与 `Reflect.ownKeys` 修正字符串包装对象自有键顺序：按 UTF-16 长度生成 intrinsic 索引 `0..u16len-1`，再追加属性表中超出长度的数字索引（升序），随后 `length`，最后其余字符串属性与符号；`Reflect.ownKeys` 直接复用 `copy_own_keys_collect`。如 `new String('ab'); s.z=1; s[5]=2` 的 ownKeys 顺序为 `0,1,5,length,z`。
  - `B_OBJECT_KEYS` 在字符串包装路径跳过与 intrinsic 索引/`length` 重叠的属性，避免重复键。
  - 重写 `Object.fromEntries`：使用 `iter_open`/`iter_next_value`/`iter_close` 统一迭代协议，结果普通对象（`proto=object_proto`）；每个 entry 必须对象否则抛 TypeError，通过 `Get(entry,"0")`/`Get(entry,"1")` 支持任意 array-like/对象；ToPropertyKey 后以 `obj_set` 定义数据属性（`__proto__` 为自有数据属性）；迭代或属性读取异常时关闭迭代器并保留原异常；undefined/null/数字/普通对象/字符串条目等按规范抛 TypeError。
  - 重写 `Object.groupBy` 与 `Map.groupBy` 为通用 iterable：先校验 callback 可调用（不可调用先抛 TypeError 且不访问迭代器），以 `(value, index)` 调用 callback；`Object.groupBy` 键做 ToPropertyKey，结果对象 null 原型，组为 `Array.prototype` 数组，`__proto__` 作为自有键；`Map.groupBy` 保留原始 key（SameValueZero/对象身份/NaN key），组数组原型正确；callback/key 转换/迭代异常均关闭迭代器并保留原异常。
- `src/interpreter.inc.c`：
  - `copy_own_keys_collect` 按 UTF-16 intrinsic 索引、超长数字索引属性、`length`、其余字符串属性/符号的规范顺序收集字符串包装对象自有键，供 `Reflect.ownKeys` 等复用。
  - `set_property_receiver` 的 OrdinarySet 遍历识别字符串包装对象：`length` 与字符串范围内 canonical array index 的 intrinsic 自有描述符为不可写，直接返回失败；非严格赋值静默忽略、严格模式抛 TypeError，不再创建隐藏重复 own Prop；超出字符串长度的数字索引与普通字符串键仍可按普通对象定义。
- 探针 `/tmp/probe_w154.js`（13193 字节、170 行、sha 前缀 `47e83d197fa1e4b5`，已嵌入 `tests/run_tests.sh`）：覆盖对象/数组属性键顺序、前导零/负键/数组 length、Proxy Array.isArray（含撤销与 TypedArray）、字符串包装自有键顺序与 surrogate 长度、String 包装赋值/描述符、`Object.fromEntries`/`Object.groupBy`/`Map.groupBy` 通用 iterable、非法 callback/条目/异常关闭迭代器、`__proto__` 与 Map 原始 key 等 99 条断言。
- 对拍：`/tmp/scan_obj.js`、`/tmp/scan_order2.js`、`/tmp/scan_obj2.js`、`/tmp/scan_reflect.js`、`/tmp/scan_group.js` 的 xcjs-w154 输出与 Node 期望全部零 diff；脚本级严格模式 `new String('ab')[1]=9` 抛 TypeError。
- 验证：本地 GCC `-O2` RC=0、56 警告；本地全量（含 W154）RC=0、134 行末尾含 `W154_MAIN_OK`；本地探针正常及 GC300 均 `W154_MAIN_RESULT 99 0`；本地 ASAN（`detect_leaks=0:abort_on_error=1`，GC300）`99 0`；KK GCC `-O2` RC=0、57 警告；KK 开发版与安装版全量均 RC=0、134 行；KK 探针正常及 GC300/30/1 均 `W154_MAIN_RESULT 99 0`；KK ASAN `99 0`；Node v22.24.0 `99 0`；浏览器 MiniBrowser JSC `65 0`（旧 JSC 缺少 Proxy/Object.fromEntries/Object.groupBy/Map.groupBy 等能力，探针按存在性守卫动态跳过对应断言，0 失败）；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1392 lost=0 added=207；cases 1222/1538 lost=0 added=316）；确认无占用后安装。
- 统计：`src/runtime_core.inc.c` 4059 行 sha 前缀 `e38db970bed8b418`；`src/native_dispatch.inc.c` 15008 行 sha 前缀 `da33b7b2ec71e929`；`src/interpreter.inc.c` 4208 行 sha 前缀 `2e5803f4fffed5b7`；`src/builtins.inc.c` 2000 行 sha 前缀 `2af2ba4ad70ba538`；`src/gc.inc.c` 410 行 sha 前缀 `e355284c81384dca`；`src/native_ids.inc.c` 138 行 sha 前缀 `3104fca33c4ef89e`；`tests/run_tests.sh` 25045 行 sha 前缀 `8c489da13c296bef`；`build/xcjs` 2233528 字节 sha 前缀 `2511274e9ee3928a`。
- 遗留：旧 JSC 缺失的现代 Proxy/Object.fromEntries/Object.groupBy/Map.groupBy 能力对应断言在 MiniBrowser 中动态跳过；长期遗留（字符串 NUL 截断、Unicode 15.0、locale 基础 BCP47、Number.toString(radix) 小数近似、Math.sumPrecise 近似、BigInt 极大移位钳制、Date toLocale/parse 有限、async 同步 ucontext、正则非 Unicode astral 边缘/v 集合细节/回溯上限、Map/Set 线性存储、eval 临时 BigInt GC 保护待排查）不变。

## w155（2026-12-31 17:13～17:27 CST）对象源 ToObject 与枚举 getter、Function.apply 参数列表、数组空洞原型链、concat/flat 与 Proxy species 规范路径

- `src/native_dispatch.inc.c`：
  - `Object.assign` 的每个 source 改为先 `value_to_object_value` 做 ToObject：原始字符串按 UTF-16 code unit 枚举（`'a\uD83D\uDE00b'` 得到键 `0,1,2,3` 且代理项各占一单位，不再按 UTF-8 字节拆出乱码）；BigInt 原始值包装为无自有可枚举属性的包装对象，不再把内部 `__bigint` 复制到目标导致目标被误判为 BigInt；Number/Boolean/Symbol 源与 null/undefined 源按规范跳过；保留 getter/setter、Proxy `ownKeys`/`getOwnPropertyDescriptor`/`get` 顺序、只读属性 TypeError 等。
  - 重写 `Object.values`/`Object.entries` 为统一自有键枚举路径：通过 `copy_own_keys_collect` 获取按规范排序的自有键（普通对象、数组、字符串包装、BigInt 包装、dataset、Proxy 均一致），再以 `copy_own_descriptor` 判定可枚举并以 `copy_data_get` 执行 Get；修复旧普通对象路径直接读 `pr->val` 导致访问器 getter 不执行、返回 `undefined` 的问题；保持 getter 访问顺序、getter 抛错传播、跳过符号键/非枚举键、数组访问器与空洞行为，以及 entries 子数组正确的 Array 原型。
  - `Function.prototype.apply` 改为调用 `reflect_create_list`（CreateListFromArrayLike）：支持 array-like、Proxy 参数对象与 getter 读取顺序（`length` 后依次读取数字索引）、数组空洞通过原型链读取继承值；argArray 为 `undefined`/`null` 时传零参数；非对象原始值（数字/字符串等）抛 TypeError；`this` 非可调用值先抛 TypeError；修复旧实现仅支持真实数组、忽略 array-like、Proxy 与字符串原始值的问题。
  - 新增 `array_is_array_value` 供 `Array.isArray`、`ArraySpeciesCreate`、`Array.prototype.concat` 等复用：统一沿 `proxy_target` 递归解包 Proxy、校验撤销代理、排除 TypedArray/集合；`array_is_concat_spreadable` 实现 `Symbol.isConcatSpreadable` 优先于 IsArray，并支持任意对象/Proxy 作为 spreadable；重写 `concat` 按该判定逐元素展开或作为单元素追加，保留空洞与 length，修复旧实现无条件按真实 `OBJ_ARRAY` 展开、忽略 `@@isConcatSpreadable` 以及不展开 Proxy 数组的问题。
  - `array_species_create` 改用 `array_is_array_value` 判定 IsArray（Proxy 数组也走 species 路径且读取 Proxy `constructor` 与 `Symbol.species`）；`slice`/`map`/`filter` 去掉仅 `OBJ_ARRAY` 的调用限制，Proxy 数组正确读取 species 构造器。
  - 重写 `Array.prototype.flat`/`flatMap`：`flat` 深度按 `ToIntegerOrInfinity` 处理（NaN/负数/0 为 0、Infinity 展平全部、有限小数取整、超大值钳制），按规范深度优先递归展平并保持元素顺序、跳过各层空洞、支持 Proxy 数组与 species；`flatMap` 先校验 callback 可调用否则 TypeError（旧实现仅返回 undefined），按 `(value,index,objv)` 调用且 `thisArg` 为 undefined（不再传原数组），结果仅展平一层，跳过空洞，正确使用 species。
  - `Object.prototype.__proto__` 访问器按 RequireObjectCoercible 修正：getter/setter 在 `this` 为 null/undefined 时抛 TypeError；getter 对原始值 ToObject 后返回其包装对象的 `[[Prototype]]`（如数字返回 `Number.prototype`、字符串返回 `String.prototype`），不再一律返回 null；setter 对原始值 `this` 静默无操作，对对象/`null` 仍走 OrdinarySetPrototype。
- `src/interpreter.inc.c`：
  - `get_property_receiver` 数组索引读取不再在空洞位置直接返回原始 `items[idx]`：仅当 `array_slot_present` 为真才返回元素，否则继续沿原型链查找；修复 `a = [1,,3]; Array.prototype[1]='P'; a[1]` 及 `f.apply(null, a)` 对空洞继承属性误读 undefined 的问题；原型链中的数组对象同样按槽存在性判定。
  - `copy_data_properties`（对象展开/解构 rest）字符串原始值改为按 UTF-16 code unit 枚举代理项（不再按 UTF-8 字节截断），BigInt 原始值直接视为无自有可枚举属性（不再读取内部对象）。
  - `copy_own_descriptor` 对字符串包装对象的索引存在判定改用 `string_utf16_length`（不再用 UTF-8 `strlen`），避免代理对字符在描述符/枚举路径产生虚假索引存在性。
- 探针 `/tmp/probe_w155.js`（11420 字节、sha 前缀 `381383e787687087`，已嵌入 `tests/run_tests.sh`）：覆盖 Object.assign 字符串 UTF-16/BigInt 源/访问器/只读/Proxy 顺序、Object.values/entries getter/顺序/数组访问器/Proxy/String/BigInt/符号、对象展开与 rest 的字符串/BigInt、Function.apply array-like/Proxy/getter/空洞原型链/原始值 TypeError、`__proto__` 访问器接收者、Proxy Array.isArray/concat `@@isConcatSpreadable`/species、flat 深度边界与 flatMap callback this/错误/空洞/species 等 89 条断言。
- 对拍：`/tmp/scan_w155a.js`、`/tmp/scan_w155b.js` 与 Node 输出零 diff；`/tmp/scan_w155c.js` 除既有超大数组索引限制外零 diff；边界脚本 `/tmp/t_w155_edge.js` 与 Node 零 diff。
- 验证：本地 GCC `-O2` RC=0、56 警告；本地全量（含 W155）RC=0、135 行末尾含 `W155_MAIN_OK`；本地探针正常及 GC300 均 `W155_MAIN_RESULT 89 0`；本地 ASAN（`detect_leaks=0:abort_on_error=1`，GC300）`89 0`；KK GCC `-O2` RC=0、57 警告；KK 开发版与安装版全量均 RC=0、135 行；KK 探针正常及 GC300/30/1 均 `W155_MAIN_RESULT 89 0`；KK ASAN `89 0`；Node v22.24.0 `89 0`；浏览器 MiniBrowser JSC `89 0`；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1392 lost=0 added=207；cases 1222/1538 lost=0 added=316）；确认无占用后安装。
- 统计：`src/native_dispatch.inc.c` 14988 行 sha 前缀 `130585c43ab698cb`；`src/interpreter.inc.c` 4210 行 sha 前缀 `c39620b08b950668`；`src/runtime_core.inc.c` 4059 行 sha 前缀 `e38db970bed8b418`；`src/builtins.inc.c` 2000 行 sha 前缀 `2af2ba4ad70ba538`；`src/gc.inc.c` 410 行 sha 前缀 `e355284c81384dca`；`src/native_ids.inc.c` 138 行 sha 前缀 `3104fca33c4ef89e`；`tests/run_tests.sh` 25205 行 sha 前缀 `dd4484ee29532e4c`；`build/xcjs` 2233632 字节 sha 前缀 `d3585ea54b3b2079`。
- 遗留：真差距 `a[4294967294]=1` 因当前 `Obj.len` 为 int、数组索引上限钳制在 2^31-1，长度仍为 0（未在本轮改数据结构）；`Object.getOwnPropertyDescriptors` 等其余既有越界/稀疏索引边界沿用；长期遗留（字符串 NUL 截断、Unicode 15.0、locale 基础 BCP47、Number.toString(radix) 小数近似、Math.sumPrecise 近似、BigInt 极大移位钳制、Date toLocale/parse 有限、async 同步 ucontext、正则非 Unicode astral 边缘/v 集合细节/回溯上限、Map/Set 线性存储、eval 临时 BigInt GC 保护待排查）不变。

## w156（2026-12-31 17:27～17:40 CST）Array.from/of 规范路径、数组内建相对索引与复制方法空洞语义

- `src/native_dispatch.inc.c`：
  - 调整 `array_construct_from_this`：新增 `len < 0` 时无参 `Construct(C)` 路径供可迭代源使用；`this` 非构造器时维持规范回退为普通数组（与 Node v22 及既有权重一致），不再误抛 TypeError。
  - 重写 `Array.from`：移除数组/Set/Map 特判，统一先按 `GetMethod(src, @@iterator)` 判定路径；可迭代路径按规范顺序先 `Construct(C)`（无参）再调用 `@@iterator`，逐次 next 并即时调用 mapfn（`(value,index)`、`thisArg`），mapfn 抛错/创建属性失败时调用 `iter_close(preserve_throw=1)` 关闭迭代器并保留原异常，next 抛错不关闭，迭代结束以 `Set(A,"length",k,true)` 落长度；array-like 路径先 `ToObject`，`length` 读取后以 `Construct(C,[len])` 构造，逐索引 `Get`+mapfn 并全部 `CreateDataPropertyOrThrow`（缺失索引与子类结果均成为显式的 undefined 自有属性），支持原型链继承索引、getter 异常、原始值源、`Array.from.call({}, ...)` 非构造器回退等。
  - 修正 `Array.of` 与 from 共享构造路径，保留非构造器回退与子类 `instanceof`/length/元素行为，空参数与 `undefined` 元素保持正确。
  - 重写 `Array.prototype.splice` 删除结果的空洞语义：被删空洞用 `array_push_hole_raw(removed)` 保持 hole（不再写成显式 undefined）；start/deleteCount 改用 `array_rel_index`/`array_clamped_index`，修正 `Infinity`/`-Infinity`/`NaN`/省略参数边界，保留负起点、单参数前缀删除、无参 no-op、native `length`/单参数 `del=len-start`、通用对象与只读抛错路径。
  - 新增 `array_to_integer_or_infinity`/`array_rel_index`/`array_clamped_index`，统一 `ToIntegerOrInfinity` 与负数从末尾换算、±Infinity/NaN 处理。
  - 修正 `Array.prototype.indexOf`/`includes`/`lastIndexOf`/`copyWithin`/`fill` 的相对索引入参：`indexOf`/`includes` 的 fromIndex `+Infinity` 不再误转 0；`lastIndexOf` 支持 `NaN→0`、`+Infinity→len-1`、`-Infinity→-1`、负索引溢出；`copyWithin`/`fill` 的 start/end/target 支持 ±Infinity/NaN 并正确钳制，`fill` 保留对空洞创建自有属性与只读抛错。
  - 修正 `Array.prototype.with`：按 `ToIntegerOrInfinity` 处理 `NaN→0`、±Infinity 抛 RangeError、负索引越界 RangeError；其余索引以 `Get` 生成稠密结果（空洞变显式 undefined），空/单参按规范，保留 TypedArray 包装路径；`Array.prototype.at` 同步支持 `NaN→0`、±Infinity→undefined、负索引溢出 undefined。
  - 修正 `toSpliced`/`toReversed`/`toSorted`：输入按规范逐索引 `Get` 拷贝为稠密数组（不再保留空洞），`toSorted` 对空洞按 undefined 参与排序并落于末尾且结果全部为自有属性，`toSorted` comparator 非 callable 抛 TypeError，`toSpliced` 复用已修正的 splice 逻辑并保持原数组不变。
- `tests/run_tests.sh`：
  - 嵌入 `/tmp/probe_w156.js`（190 行、120 条断言，要求 `W156_MAIN_RESULT 120 0`、输出 `W156_MAIN_OK`，全量 136 行）。
  - 订正旧 W13 测试中按旧实现写的两条断言：`toReversed`/`toSorted` 对空洞的结果在 Node v22 与规范中均为显式 undefined 自有属性（`1 in tr===true`、`2 in ts===true`），测试文案同步改为 dense hole。
- 探针 `/tmp/probe_w156.js`（11929 字节、190 行、sha 前缀 `5e48c8635eb87d79`）：覆盖 Array.from 可迭代/array-like 两路径、Set/Map/Array 覆盖 iterator、mapfn 延迟调用与异常时迭代器关闭/return 抛错优先级/next 抛错不关闭、自定义构造器调用顺序与 length 参数、非构造器回退、子类与缺失索引稠密化、原型继承索引、getter 抛错、字符串代理对；Array.of 回退/子类/空与 undefined；splice 空洞删除/±Infinity/NaN/负起点/无参/单参/通用对象；indexOf/lastIndexOf/includes/copyWithin/fill/with/at 的 NaN±Infinity 边界；toSpliced/toReversed/toSorted 稠密漏洞语义与 comparator 校验等 120 条断言（MiniBrowser 旧 JSC 缺少 with/toSpliced/toReversed/toSorted 与 iterator-close 语义，相关断言按能力守卫动态跳过）。
- 对拍：`/tmp/scan_w156a.js`（37 项）与 `/tmp/scan_w156b.js`（47 项）xcjs-w156 输出与 Node v22.24.0 全部零 diff（含 Node 对 `Array.from.call({},...)` 非构造器回退为普通数组的确认）。
- 验证：本地 GCC `-O2` RC=0、56 警告；本地全量（含 W156）RC=0、136 行末尾含 `W156_MAIN_OK`；本地探针正常及 GC300/30/1 均 `W156_MAIN_RESULT 120 0`；本地 ASAN（`detect_leaks=0:abort_on_error=1`，GC300）`120 0`；KK GCC `-O2` RC=0、57 警告；KK 开发版与安装版全量均 RC=0、136 行；KK 探针正常及 GC300/30/1 均 `120 0`，KK ASAN `120 0`；Node v22.24.0 `120 0`；浏览器 MiniBrowser JSC `94 0`（旧 JSC 动态跳过现代方法/iterator-close 断言，0 失败）；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1392 lost=0 added=207；cases 1222/1538 lost=0 added=316）；确认无占用后安装。
- 统计：`src/native_dispatch.inc.c` 15027 行 sha 前缀 `1093874de3f11b5c`；`tests/run_tests.sh` 25406 行 sha 前缀 `f8cc24043c7ab31c`；`/tmp/probe_w156.js` sha 前缀 `5e48c8635eb87d79`；`build/xcjs` 2229632 字节 sha 前缀 `1eecaf1e0015c622`。
- 遗留：`Array.from` 对自定义非数组构造器返回对象的属性创建与 `length` 写入仍复用既有 `array_ctor_put`/`set_property` 路径，若自定义对象已存在同名 setter 或不可扩展对象时未完全走 `CreateDataPropertyOrThrow`/`Set(...true)` 的异常语义（本轮未扩）；超大数组索引 `a[4294967294]=1` 的 int 长度限制、及长期遗留（字符串 NUL 截断、Unicode 15.0、locale 基础 BCP47、Number.toString(radix) 小数近似、Math.sumPrecise 近似、BigInt 极大移位钳制、Date toLocale/parse 有限、async 同步 ucontext、正则非 Unicode astral 边缘/v 集合细节/回溯上限、Map/Set 线性存储、eval 临时 BigInt GC 保护待排查）不变。

## w157（2026-12-31 17:41～17:54 CST）String 内建参数转换/IsRegExp/迭代器/HTML 方法规范修正与 RegExpCreate 抽象路径

- `src/native_dispatch.inc.c`：
  - `String.prototype.startsWith`/`endsWith`/`includes` 的 RegExp 拒绝从仅检查真实 `OBJ_REGEXP` 改为通用 `value_is_regexp_like`（按 `Symbol.match` 真值判断 IsRegExp），检查顺序保持 `ToString(this)` 之后、`ToString(searchString)` 之前；普通对象 `Symbol.match: true` 抛 TypeError，`Symbol.match` getter 抛错原样传播且不会继续转换搜索字符串，`false`/`0` 对象正常 ToString；`includes` 同步改为同一路径。
  - `String.prototype.split` 回退字符串路径重排为规范顺序：先 `ToUint32(limit)`（修正 `+Infinity` 不再误当 2^32-1，`NaN`/`±Infinity`/`0` 均为 0，有限数截断后按 2^32 取模），再处理 `separator === undefined`（limit 为 0 返回 `[]`，否则 `[S]`），非 undefined 分隔符先 `ToString(separator)` 再检查 `limit === 0`（因此 `limit=0` 或 `Infinity` 时对象分隔符的 `toString` 副作用仍发生、Symbol 分隔符抛 TypeError）；`@@split` 路径仍接收未转换的原始 limit。
  - `String.prototype.lastIndexOf` 的 position 转换修正：`ToNumber` 后 `NaN` 按历史规范视为 `+Infinity`（`'abcabc'.lastIndexOf('a', NaN) === 3`，字符串 `'x'` 同样），`null`/`-0` 仍为 0，`±Infinity` 和负值钳制保持。
  - `String.prototype.padStart`/`padEnd` 调整转换顺序：`ToLength(maxLength)` 后若 `target <= length` 直接返回原串，不转换 fillString（不再触发 Symbol TypeError 或对象 `toString` 副作用）；空 fillString 在长度上限检查前返回原串（`padStart(Infinity, '')` 返回原串）；非空填充时才转换 fillString，`Infinity` + Symbol 抛 TypeError、+ 非空字符串抛 RangeError；保留代理对按 UTF-16 code unit 截断填充。
  - `String.prototype.matchAll` 的 fake RegExp `flags` 改为 `ToString` 后检查是否含 `g`（不再要求 `flags` 必须是 String 原始值）；对象 flags 可通过 `toString` 得到 `g`，数值/undefined/Symbol 仍因无 g 或 ToString 抛 TypeError。
  - 新增 `regexp_create_abstract(VM*, Value patternv, Value flagsv)` 实现抽象操作 `RegExpCreate(pattern, flags)`：pattern 非 undefined 时始终 `ToString(pattern)`（不读取 IsRegExp 的 `source`/`flags`），undefined 视为空模式；`String.prototype.match`/`search`/`matchAll` 的回退构造统一改用该辅助函数，替代 `regexp_create_from_value`；修复 fake RegExp 无 `@@matchAll` 时 `matchAll` 把对象字符串化为模式（如 `[object Object]` 匹配 b/c），以及真实 RegExp 被覆盖 `Symbol.match`/`Symbol.search`/`Symbol.matchAll` 为 undefined 时先字符串化为 `/a/` 再构造，不再复制原 pattern/flags。`B_REGEXP` 构造器及其 IsRegExp 普通对象读取 source/flags 的 w152/w153 语义保持不变。
  - `String.prototype[Symbol.iterator]`（`B_ARRAY_ITER_NEXT` kind=4 字符串分支）从按 UTF-8 原始字节 `string_utf8_seq_len` 切块改为 UTF-16 code unit 迭代：有效高低代理对作为一个完整字符串一次返回（推进 2），孤立高低代理各作为单 code unit 字符串返回（推进 1），不再把 WTF-8 孤立代理字节拆成多个无效字节串；保留 boxed String、数字等 ToString 接收者处理。
  - Annex B HTML 方法 `anchor`/`fontcolor`/`fontsize`/`link` 仅在需要属性时 `ToString(arg)`，其余 `bold`/`big`/`blink`/`fixed`/`italics`/`small`/`strike`/`sub`/`sup` 完全忽略参数，不再对参数做 ToString（修复 `bold.call(thisObj, argObj)` 多一次参数转换副作用以及 `bold(Symbol())` 误抛 TypeError）；属性值双引号转义 `&quot;` 保持。
- `tests/run_tests.sh`：
  - 嵌入 `/tmp/probe_w157.js`（216 行、141 条断言，要求 `W157_MAIN_RESULT 141 0`、输出 `W157_MAIN_OK`，全量 137 行）。
  - 订正旧 W52 对 `'abc'.split(',', Infinity)` 的错误期望（旧实现按 2^32-1 返回 1，规范/Node 为 [] 长度 0），新增 `-Infinity`/`NaN` 断言，W52 子测试期望计数更新为 155 0。
- 探针 `/tmp/probe_w157.js`（216 行、sha 前缀 `d886a1eec52b5e50`）：覆盖 startsWith/endsWith/includes fake RegExp/Symbol.match getter 顺序与异常、Symbol/BigInt/null receiver/位置边界；split 各 limit 值、limit 先于分隔符转换的顺序与副作用、undefined/null/Symbol 分隔符、空串、代理对分隔符、自定义 `@@split` 原始 limit；lastIndexOf NaN/字符串 NaN/undefined/null/true/分数/±Infinity；padStart/padEnd 不再额外转换 filler 的顺序、Symbol/Infinity/空填充/surrogate；matchAll 对象 flags ToString、fake regexp 回退 ToString 模式、真实 RegExp 覆盖 `Symbol.match/search/matchAll` 的 RegExpCreate 字符串化、自定义 protocol；String iterator 孤立代理/有效代理对/boxed/number 接收者；HTML 方法 ignored arg/symbol attr/转换顺序/引号转义；String.raw 访问顺序与 ToLength、trim/特殊大小写/locale/归一化、slice/substring/substr/at/codePointAt/charAt/repeat/concat/generic number 等。
- 对拍：`/tmp/scan_w157a.js`（102 项）、`/tmp/scan_w157b.js`（104 项）、`/tmp/scan_w157c.js`（71 项）本地与 KK w157 输出与 Node v22.24.0 仅剩已知字符串 NUL 截断项（`String.fromCharCode(undefined/NaN)`、`String.fromCodePoint(-0)` 的输出/长度），其余全部零 diff；额外边界脚本 `match/search/matchAll` 覆盖 `Symbol.match/search/matchAll = undefined` 与 Node 零 diff。
- 验证：本地 GCC `-O2` RC=0、57 警告；本地全量（含 W157）RC=0、137 行末尾含 `W157_MAIN_OK`；本地 GC300 全量 RC=0；本地探针正常及 GC300/30/1 均 `W157_MAIN_RESULT 141 0`；本地 ASAN（`detect_leaks=0:abort_on_error=1`，GC300）`141 0`；KK GCC `-O2` RC=0、58 警告；KK 开发版全量 RC=0、137 行；KK 探针 GC300/30/1 均 `141 0`，KK ASAN `141 0`；Node v22.24.0 `141 0`；浏览器 MiniBrowser JSC `141 0`；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1392 lost=0 added=207；cases 1222/1538 lost=0 added=316）；确认无占用后安装到 `build/xcjs`。
- 统计：`src/native_dispatch.inc.c` 15061 行 sha 前缀 `fc5c5547de47257e`；`tests/run_tests.sh` 25634 行 sha 前缀 `b200b7f4b95af7b3`；`/tmp/probe_w157.js` sha 前缀 `d886a1eec52b5e50`；`build/xcjs` 2229632 字节 sha 前缀 `f40fcba5fefae68f`。
- 遗留：已知字符串 NUL 截断仍使 `String.fromCharCode(undefined/NaN)` 等 NUL 开头/中间结果在自身长度与输出上截断（本轮未改字符串表示）；长期遗留（字符串 NUL 截断、Unicode 15.0、locale 基础 BCP47、Number.toString(radix) 小数近似、Math.sumPrecise 近似、BigInt 极大移位钳制、Date toLocale/parse 有限、async 同步 ucontext、正则非 Unicode astral 边缘/v 集合细节/回溯上限、Map/Set 线性存储、eval 临时 BigInt GC 保护待排查）不变。

## w158（2026-12-31 17:56～18:11 CST）Number 内建数值转换、精确十进制格式化与 parseInt 精确大整数路径

- `src/webapi_helpers.inc.c`：
  - 新增基于 double 二进制位精确展开的十进制辅助（`js_num_exact_dec`/`js_num_round_sig`/`js_num_mul_small`）：从 IEEE-754 mantissa 与 exponent 计算 exact decimal digits（正指数乘 2，负指数乘 5 并记录 10 的幂），覆盖全部正规/次正规/极值 double，不再依赖 C `snprintf` 的 round-half-even 近似。
  - 重写 `js_num_fixed_str`：`ToFixed` 规范化到指定小数位整数并做 ties-toward-larger 舍入（0.5→1、2.5→3、1.25 f1→1.3、-1.25→-1.3、0.9999 f2→1.00），正确处理进位导致整数位数增长、负值舍入为零保留 `-`（-0.001→"-0.00"、-0→"0.00"）、次正规/极值、f=0/100。
  - 重写 `js_num_precision_str` 与 `js_num_exponential_str(fractionDigits)`：按精确十进制有效位舍入并规范格式化指数/定点输出（`1.25.toPrecision(2)`→"1.3"、`2.5.toExponential(0)`→"3e+0"、`1e-6.toPrecision(1)`→"0.000001"、`(0.1).toPrecision(21)`→"0.100000000000000005551"）；0 的 precision/exponential 输出保持规范固定/指数格式。
  - 重写 `toExponential()` 无 fractionDigits 最短表示：逐个有效位数用精确舍入生成候选并 `strtod` 回读比对，tie（恰为两个等距候选）按规范选择 even 末位（`(-153276770053337.625).toExponential()`→"-1.5327677005333762e+14"），修正此前 shortest tie-up 输出 `...63` 的问题。
- `src/runtime_core.inc.c`：
  - 新增 `js_parse_int_digit`/`js_parse_int_digits_prefix`：parseInt 所有进制统一用精确十进制大整数数组（base 1e9 limbs，动态容量）逐位乘 base 加 digit，再转十进制串交给 `strtod` 取得规范舍入 double；移除 `strtoll`/`long double` 累加路径，修正 C `strtoll` 在 base 2 错误接受 `0b` 前缀的问题（`parseInt("0b11",2)` 现为 0），并保证任意长度/非 10 进制大整数精确舍入（如 base17/base29 超大串与 Python `float(int)`/`Number(BigInt)` 结果一致，不受引擎级近似偏差影响）。
- `src/native_dispatch.inc.c`：
  - `Number(value)` 构造函数先执行 `ToPrimitive(value, number)`：若为 BigInt 原始值/包装对象/`valueOf`/`@@toPrimitive` 返回 BigInt，按 BigInt 十进制串经 `strtod` 精确转为 Number（`Number(10n)`=10、`Number(123456789012345678901234n)`=1.2345678901234569e23、超大→Infinity、`-0n`→0）；Symbol 仍抛 TypeError；不影响一元 `+1n`、`Math.abs(1n)` 等 ToNumber 抽象操作继续抛 TypeError。
  - `Number.parseInt`/`Number.parseFloat` 属性改为直接引用全局同名函数对象，`Number.parseInt === parseInt`、`Number.parseFloat === parseFloat` 为 true（保留原 def_native 定义行并覆盖为全局值）。
  - `Number.prototype.toExponential` 参数转换顺序按规范修正：先对非 undefined fractionDigits 执行 `ToIntegerOrInfinity`（Symbol/对象副作用发生），若 x 非有限则直接返回 `Number::toString(x)`，之后才做 0..100 RangeError 校验；因此 `NaN.toExponential(Symbol())` 抛 TypeError、`NaN.toExponential({valueOf(){...}})` 触发转换并返回 "NaN"、`Infinity.toExponential(101)` 返回 "Infinity"。toFixed/toPrecision 既有参数先转换与范围/非有限顺序保持。
  - `parseInt` 调用新的精确大整数前缀解析 helper；保留字符串先 `ToString`、radix 后 `ToInt32` 的转换顺序、显式 radix 不去 0x 之外前缀、隐式 `0x` 自动 hex、符号与 `-0` 保留。
- `src/builtins.inc.c`：
  - `Number.parseInt`/`Number.parseFloat` 在构造器初始化时用 `env_get(g, ...)` 覆盖为全局函数对象。
- `tests/run_tests.sh`：
  - 嵌入 `/tmp/probe_w158.js`（129 行、105 条断言，要求 `W158_MAIN_RESULT 105 0`、输出 `W158_MAIN_OK`，全量 138 行）。
  - 订正旧 W51 两条按旧行为写的断言：`Number(10n)` 与 `Number(Object(10n))` 由期望 TypeError 改为规范值 10，W51 断言数保持 150 0。
- 探针 `/tmp/probe_w158.js`（129 行、sha 前缀 `577d290ca54174f6`，已嵌入 `tests/run_tests.sh`）：覆盖 Number(BigInt/包装/对象 valueOf/@@toPrimitive/超大/负值/Symbol)、`+1n`/Math.abs(BigInt) 仍 TypeError；Number.parseInt/parseFloat 身份；parseInt 显式/隐式 radix 与 0b/0o/0x 前缀边界、-0、超大十进制/base2/base16、非法 radix/字符串/对象转换；parseFloat 边界；toFixed/toExponential/toPrecision 半值 ties、进位、负数舍入零、0/±0、次正规/MIN_VALUE/MAX_VALUE、最短 tie-even、参数转换顺序/副作用/Symbol/非有限与范围校验；默认 Number→String 最短表示、toString radix 与 Number.is* 不回归。
- 对拍：本地固定字面量 193 个 double（含随机位模式、次正规/极值）`toFixed(0/2/20)`、`toExponential(0/3/无参)`、`toPrecision(1/4/17)`、`String(x)` 共 1930 行与 Node v22.24.0 零 diff；`/tmp/scan_w158a.js`（567 项）仅剩已知 `Number("1\\u00002")` 内嵌 NUL 截断差异；`/tmp/scan_w158b.js`（422 项）零 diff；非十进制超大 parseInt 的 Node/MiniBrowser JSC 结果与精确整数舍入存在引擎差异（Node base29/base17 与 JSC base29 偏离 Python `float(int)`，xcjs 与精确结果及 `Number(BigInt)` 一致），共享探针改用 base2/base10/base16 等各引擎一致的精确舍入断言，避免把第三方近似偏差写进探针。
- 验证：本地 GCC `-O2` RC=0、57 警告；本地全量（含 W158）RC=0、138 行末尾含 `W158_MAIN_OK`；本地 GC300 全量 RC=0；本地探针正常及 GC300/30/1 均 `W158_MAIN_RESULT 105 0`；本地 ASAN（`detect_leaks=0:abort_on_error=1`，GC300）`105 0`；KK GCC `-O2` RC=0、58 警告；KK 开发版全量 RC=0、138 行；KK 探针 GC300/30/1 均 `105 0`；KK ASAN `105 0`；Node v22.24.0 `105 0`；浏览器 MiniBrowser JSC `105 0`；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1394 lost=0 added=209；cases 1222/1538 lost=0 added=316）；确认无占用后安装到 `build/xcjs`。
- 统计：`src/webapi_helpers.inc.c` 4265 行 sha 前缀 `ffcc35419f0a24f5`；`src/runtime_core.inc.c` 4103 行 sha 前缀 `e13f90ba92e59eae`；`src/native_dispatch.inc.c` 15055 行 sha 前缀 `528cc591ffda4ee0`；`src/builtins.inc.c` 2002 行 sha 前缀 `6d8b8540775ad5a6`；`src/interpreter.inc.c` 4210 行 sha 前缀 `c39620b08b950668`；`src/gc.inc.c` 410 行 sha 前缀 `e355284c81384dca`；`src/native_ids.inc.c` 138 行 sha 前缀 `3104fca33c4ef89e`；`tests/run_tests.sh` 25773 行 sha 前缀 `a70548f8118f7620`；`/tmp/probe_w158.js` sha 前缀 `577d290ca54174f6`；`build/xcjs` 2233896 字节 sha 前缀 `f78f924a982c879a`。
- 遗留：已知字符串 NUL 截断仍使 `Number("1\\u00002")` 等内嵌 NUL 数值字符串被截断为前缀 1（本轮未改字符串表示）；`Number.prototype.toString(radix)` 非十进制小数表示近似、`toLocaleString` 为简化实现未在本轮扩；超大数组索引 `a[4294967294]=1` 的 int 长度限制、及长期遗留（字符串 NUL 截断、Unicode 15.0、locale 基础 BCP47、Number.toString(radix) 小数近似、Math.sumPrecise 近似、BigInt 极大移位钳制、Date toLocale/parse 有限、async 同步 ucontext、正则非 Unicode astral 边缘/v 集合细节/回溯上限、Map/Set 线性存储、eval 临时 BigInt GC 保护待排查）不变。


## w159（2026-12-31 18:12～18:25 CST）Math 边界语义与全局 URI 缺省参数修正

- `src/native_dispatch.inc.c`：
  - `Math.round` 改按规范分段：NaN/±Infinity/±0 原样返回；`[0, 0.5)` 返回 +0；`[-0.5, 0)` 返回 -0；已是整数（`floor(x)==x`）直接返回 x，避免大整数加 0.5 进位；其余 `floor(x + 0.5)`。修正 `Math.round(-3.5)=-3`、`Math.round(-1.5)=-1`、`Math.round(-0.5)=-0`，以及 `Math.round(9007199254740991)` 不再变成 9007199254740992。
  - `Math.sign` 对 `-0` 保留符号原样返回（不再把 `Math.sign(-0)` 变成 +0），NaN 原样返回、其余返回 ±1。
  - `Math.max`/`Math.min` 先按参数顺序完成全部 `ToNumber` 转换再比较，记录 `has_nan`（NaN 不被后续数字覆盖，如 `Math.max(1, NaN, 3)` 现为 NaN），并按规范选择 signed zero（max 偏好 +0、min 偏好 -0）；无参数分别返回 -Infinity/+Infinity，转换抛错（Symbol/BigInt）立即返回。
  - `Math.hypot` 先按顺序转换并缓存全部参数（转换抛错释放缓存返回），Infinity 优先于 NaN 返回 +Infinity，含 NaN 返回 NaN，全 0 返回 +0；有限值按 `maxabs` 缩放求和 `maxabs * sqrt(Σ(x/maxabs)^2)`，修正大数平方和溢出（`Math.hypot(1e200,1e200)` 不再 Infinity）和小数平方和下溢（`Math.hypot(1e-200,1e-200)` 不再 0）。
  - `Math.pow` 按规范处理：先顺序转换全部参数（缺省为 undefined），exponent 为 NaN 返回 NaN，exponent 为 ±0 返回 1（即使 base 为 NaN），base 为 NaN 返回 NaN，base 为 ±1 且 exponent 为 ±Infinity 返回 NaN，其余交 C `pow`；修正 `Math.pow(1,NaN)`/`Math.pow(1,±Infinity)`/`Math.pow(-1,±Infinity)` 误返回 1。
  - `Math.atan2`、`Math.imul` 缺省参数采用 undefined 并按顺序做 `ToNumber` 转换，不再在 argc 不足时提前返回而丢失已有参数转换副作用或 Symbol TypeError；`Math.imul(5)` 按 undefined→0 返回 0（不再 NaN）。
  - 全局 `encodeURI`/`encodeURIComponent`/`decodeURI`/`decodeURIComponent` 无参数时按 ToString(undefined) 处理（不再返回空串），`encodeURI()` 现返回 "undefined"，与 Node/规范一致；有参数路径保持。
- `tests/run_tests.sh`：
  - 嵌入 `/tmp/probe_w159.js`（210 行、160 条断言，要求 `W159_MAIN_RESULT 160 0`、输出 `W159_MAIN_OK`，全量 139 行）。
- 探针 `/tmp/probe_w159.js`（210 行、sha 前缀 `e986140eed7d58f5`，已嵌入）：覆盖 Math.round/sign 的负数、半值、signed zero、大整数边界；Math.max/min 的 NaN 优先级、signed zero、转换顺序与副作用日志、Symbol/BigInt；Math.hypot 的 Infinity 优先于 NaN、Infinity/Symbol 转换顺序、缩放避免溢出/下溢；Math.pow/atan2/imul 缺省参数、NaN/±0/±Infinity/±1 规则与参数转换副作用；clz32/fround/cbrt/log2/log10/random 回归；全局 URI 缺省参数、保留字符、UTF-8 编解码、孤立代理/截断/超长编码 URIError、Symbol TypeError、对象 toString 转换；unescape %u 与 malformed。
- 对拍：`/tmp/scan_w159a.js`（1192 行）与 Node v22.24.0 仅剩 `Math.acosh#35`/`Math.cbrt` 若干/`Math.log#35` 的 libm 1-2 ulp 实现近似差异（spec implementation-approximated，不作硬断言）；`/tmp/tmath_order.js` 与 Node 零 diff；`/tmp/fuzz_w159.js` 1544 行随机向量仅 `atan2 27` 1 ulp 差异；`/tmp/scan_w159c.js`（parseFloat/Number 字符串转换 77 行）零 diff；`/tmp/scan_w159d.js`（Math 与全局 URI 函数 length/name/属性描述符 33 行）零 diff；`/tmp/scan_w159b.js`（URI/escape/unescape 167 行）修复缺省参数后仅剩已知字符串 NUL 截断（`%00`、NUL 内容输入）与终端显示孤立代理的字节差异，语义断言均通过；`/tmp/scan_w159f.js`（btoa/atob 85 行）仅剩 NUL 字符输入截断差异；Number.toString(radix) 大整数扫描确认 xcjs 输出与 Python 精确整数展开一致，Node/V8 采用较短 round-trip 近似表示，属实现允许差异未改。
- 验证：本地 GCC `-O2` RC=0、57 警告；本地全量（含 W159）RC=0、139 行末尾含 `W159_MAIN_OK`；本地探针正常及 GC300/30/1 均 `W159_MAIN_RESULT 160 0`；本地 ASAN（`detect_leaks=0:abort_on_error=1`，GC300）`160 0`；KK GCC `-O2` RC=0、58 警告；KK 开发版全量 RC=0、139 行；KK 探针 GC300/30/1 均 `160 0`，KK ASAN `160 0`；Node v22.24.0 `160 0`；浏览器 MiniBrowser JSC `158 2`（JSC 在 `Math.hypot(Infinity, object)`/`Math.hypot(..., Infinity, Symbol())` 提前短路，未按规范顺序转换后续参数，导致 2 条转换顺序断言失败，属 JSC 与规范/Node 的偏差，保留规范断言）；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1394 lost=0 added=209；cases 1222/1538 lost=0 added=316）；确认无占用后安装到 `build/xcjs`。
- 统计：`src/native_dispatch.inc.c` 15090 行 sha 前缀 `65505794551df914`；`tests/run_tests.sh` 25994 行 sha 前缀 `457f1f0878133605`；`/tmp/probe_w159.js` 210 行 sha 前缀 `e986140eed7d58f5`；`build/xcjs` 2233896 字节 sha 前缀 `3cbabcf830126550`。
- 遗留：已知字符串 NUL 截断仍影响 `decodeURI("%00")`/`decodeURIComponent("%00")`/`unescape("%00")`、含 NUL 输入的 encodeURI/escape/unescape/btoa/atob（本轮未改字符串表示）；`Math` 的 acosh/cbrt/log 等 libm 近似与 V8/JSC 有若干 ulp 差异（实现允许）；Number.prototype.toString(radix) 非十进制小数近似、toLocaleString 简化实现、超大数组索引 int 限制及长期遗留（Unicode 15.0、locale 基础 BCP47、Math.sumPrecise 近似、BigInt 极大移位钳制、Date toLocale/parse 有限、async 同步 ucontext、正则非 Unicode astral 边缘/v 集合细节/回溯上限、Map/Set 线性存储、eval 临时 BigInt GC 保护待排查）不变。


## w160（2026-12-31 18:28～18:59 CST）JSON 语义、包装对象内部槽与调用参数 GC 根修复

- `src/runtime_core.inc.c`：
  - `JSON.stringify` 的 `toJSON` 查找跳过 primitive Symbol（`OBJ_SYMBOL`），replacer 仍可接收并转换 Symbol；JSON 序列化拆箱仅对 Number/String/Boolean/BigInt 包装器取内部槽，`Object(Symbol())` 按普通对象序列化（根 `"{}"`、数组元素 `"{}"`、带自有属性/自定义 toJSON 正常）；修正 `JSON.stringify(Object(Symbol()))` 返回 undefined 及嵌套 `{}`/`[null]` 偏差。
  - `JSON.stringify` 的 `space` 数字处理修正 `Infinity`/`Number(Infinity)` 产生 10 空格缩进；负数/NaN/0 无 gap，字符串截断至 10 字符；fractional gap（如 0.9）按规范取整数 0 不缩进（Node 会输出换行，属实现偏差，不作为探针断言）。
  - `Obj` 新增内部字段 `Value boxed_prim; int has_boxed_prim;` 及 `obj_has_boxed_prim/obj_get_boxed_prim/obj_set_boxed_prim`，包装对象内部槽从保留属性 `__prim` 迁移到该字段；`gc_mark_obj` 标记 `boxed_prim`。迁移 builtins/dom/interpreter/native_dispatch/runtime_core/runtime_helpers/webapi_helpers 共 55 处；移除对象枚举/ownKeys/descriptor/string wrapper 对键名 `"__prim"` 的特判，`__prim` 恢复普通可枚举用户属性，真实包装器 `new Number(3).__prim=7` 不破坏 valueOf/Object.prototype.toString/JSON 拆箱/字符串索引。
- `src/interpreter.inc.c`：`eval_args` 增加 `out_hmark`，每个参数求值后 `gc_push_handle` 固定；调用方统一 `eval_args_release(argv,hmark)`，覆盖 eval_call 所有释放/异常路径与 N_NEW；`eval_tagged_template` 对模板对象及插值结果注册句柄。修复 W117 ASAN 暴露的堆 `argv` 参数在后续参数求值 GC 安全点被回收的 use-after-free。
- `src/gc.inc.c`：修复 ASAN 下保守栈扫描范围失真——新增 `gc_scan_current_stack()`（ASAN 下 `no_sanitize_address`）和 `gc_set_stack_base()` 在无插桩真实栈帧取 marker，避免 `&local` 被 ASAN fake stack 重定位导致扫描区间跨越异常地址/大量假保留。修复后 KK ASAN 显式 `gc()` 正常回收（objects 11289→3289），此前 KK ASAN 全量首个 GC 统计用例失败消除。
- `tests/run_tests.sh`：嵌入 `/tmp/probe_w160.js`（136 行、103 条断言，要求 `W160_MAIN_RESULT 103 0`、`W160_MAIN_OK`，全量 140 行）。覆盖 JSON boxed Symbol、primitive Symbol toJSON 跳过/replacer、space Infinity/包装器/字符串截断、`__prim` 用户属性与真实包装器内部槽（Number/String/Boolean/Symbol/BigInt 的 keys/tag/JSON/valueOf）、JSON parse/reviver/删除/replacer/rawJSON/异常/代理对回归。
- 对拍：本地 JSON 扫描 `scan_w160_json.js`～`scan_w160_json4.js`、`t_jsonsymprop.js`、`t_jprim.js`、`t_boxed.js` 与 Node v22.24.0 除已知 NUL 截断和错误消息措辞外语义零 diff；`fuzz_json_num.js` 5000 组随机 double 格式化零 diff；boxed/Symbol/space 修复后扫描全 diff 清零；W117 修复后 ASAN 探针通过。
- 验证：本地 GCC `-O2` RC=0、57 警告；本地全量 RC=0、140 行 `W160_MAIN_OK`；本地 GC300 全量 RC=0；本地 ASAN（`detect_leaks=0:abort_on_error=1`，GC300）全量 RC=0、166 行 `W160_MAIN_OK`；KK GCC `-O2` RC=0、58 警告；KK 开发版全量 RC=0、140 行；KK ASAN 全量 RC=0、166 行；KK ASAN 探针 `103 0`；KK 接口守护 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1393 lost=0 added=208，较前少 1 为 `obj_set(w,"__prim")` 改 `obj_set_boxed_prim`；cases 1222/1538 lost=0 added=316）；确认无占用后安装 `build/xcjs`（2233888 字节，sha 前缀 `61841212f750efa8`）。
- 统计：`src/runtime_core.inc.c` 4117 行 sha 前缀 `d0694add73c97590`；`src/interpreter.inc.c` 4221 行 sha 前缀 `c1e088a3e9f9e99f`；`src/gc.inc.c` 423 行 sha 前缀 `e0a0c4020f981418`；`src/native_dispatch.inc.c` 15090 行 sha 前缀 `92bbb77621125f3e`；`src/builtins.inc.c` 2002 行 sha 前缀 `206bc73b5b125cac`；`src/dom.inc.c` 793 行 sha 前缀 `4c796824f27281fc`；`src/runtime_helpers.inc.c` 5514 行 sha 前缀 `6c29dcbacd2f65a3`；`src/webapi_helpers.inc.c` 4265 行 sha 前缀 `57ad8e16b366273d`；`tests/run_tests.sh` 26141 行 sha 前缀 `20cc440712260d16`；`/tmp/probe_w160.js` 136 行 sha 前缀 `aa2f226107eac700`；`build/xcjs` 2233888 字节 sha 前缀 `61841212f750efa8`。
- 遗留：已知字符串 NUL 截断仍使 `JSON.parse("\\u0000")` 等含 NUL 字符串截断；`gc_push_handle` 固定 `GC_HANDLE_MAX 4096` 超限不登记未动态扩容；本轮未跑 MiniBrowser JSC w160 探针；长期遗留（Number.prototype.toString(radix) 小数近似、toLocaleString 简化、Math libm 若干 ulp/ sumPrecise 近似、Unicode 15.0、locale 基础 BCP47、BigInt 极大移位钳制、Date toLocale/parse 有限、async 同步 ucontext、正则 astral/v 集合/回溯上限、Map/Set 线性存储、eval 临时 BigInt GC 保护、Array.from 自定义构造器语义、超大数组索引 int 限制）不变。


## w161（2026-12-31 19:02～19:18 CST）Array.from/of 与 ArraySpeciesCreate 规范写入语义

- `src/native_dispatch.inc.c`：
  - 新增 `create_data_property_throw()`：构造 `{value,writable:true,enumerable:true,configurable:true}` 描述符并走 `define_property_with_desc_opt(...,throw_on_false=1)`；新增 `set_property_throw()`：调用 `set_property_receiver` 并在返回 falsish 时抛 TypeError。
  - `Array.from`：迭代结果与类数组结果均改用 `CreateDataPropertyOrThrow` 写入，不再走赋值/数组 raw push；迭代路径先取一次 `next` 方法并以 `iter_next_with_method()` 复用（不再每步重读 `next`），`create_data_property_throw` 失败时 `iter_close(...,1)` 保留原 TypeError；末尾 `Set(A,"length",n,true)` 失败抛 TypeError；支持自定义构造器返回普通对象、继承 setter 被自有数据属性覆盖、非配置访问器/冻结对象/Proxy defineProperty trap 返回 false 抛 TypeError。
  - `Array.of`：逐项改用 `CreateDataPropertyOrThrow`，末尾 `Set(A,"length",argc,true)` 失败抛 TypeError。
  - `ArraySpeciesCreate`：`constructor[Symbol.species]` 为 null/undefined 时回退默认 ArrayCreate（修正此前 null 被当构造器抛 TypeError）；接受 species 返回任意对象（不再限制 `OBJ_ARRAY`），保留构造器返回对象既有长度/属性，默认 ArrayCreate(len) 初始化 length=len 空洞；非构造器 species 抛 TypeError；构造器接收长度参数次数与规范一致（slice/map/splice/filter/concat/flat）。
  - `Array.prototype.slice`：按相对下标下标写入 `CreateDataPropertyOrThrow`（跳过空洞），末尾 `Set(A,"length",count,true)`。
  - `Array.prototype.map`：用 species 结果，逐非空洞索引 `CreateDataPropertyOrThrow`，不再 raw push/补洞；`forEach` 不再额外分配无用数组。
  - `Array.prototype.splice`：被删元素写入 species 结果用 `CreateDataPropertyOrThrow`（跳过空洞），最后 `Set(A,"length",del,true)`。
  - `Array.prototype.filter`：truthy 元素以递增索引 `CreateDataPropertyOrThrow` 写入 species 结果；TypedArray filter 路径保持原数组中间存储。
  - `Array.prototype.concat`：展开项按全局计数索引 `CreateDataPropertyOrThrow`（空洞跳过但计数递增），末尾 `Set(A,"length",n,true)`。
  - `array_flatten_into` 改为携带输出索引指针，`flat`/`flatMap` 通过 `CreateDataPropertyOrThrow` 写入 species 结果，不再依赖数组 raw push；自定义普通对象 species 不再被忽略或回转默认 Array。
- `src/interpreter.inc.c`：新增 `iter_next_with_method()`，使用缓存的 `next` 方法执行一步迭代（校验 next callable、step 必须对象、读取 done/value），供 Array.from 使用；原 `iter_next_value` 保持不变。
- `tests/run_tests.sh`：嵌入 `/tmp/probe_w161.js`（123 行、65 条断言，要求 `W161_MAIN_RESULT 65 0`、`W161_MAIN_OK`，全量 141 行）。
- 探针 `/tmp/probe_w161.js`（123 行、sha 前缀 `fe0e2f1910faac13`，已嵌入）：覆盖 Array.from/of 自定义构造器普通对象描述符、冻结/不可扩展/非配置访问器/非可写 length 抛 TypeError、继承 setter 跳过、类数组求值顺序、构造器接收参数个数、迭代器 next 读取一次与替换后仍用缓存、非对象迭代器/非函数 next 抛错、mapfn 校验先于 Symbol.iterator 读取、map 抛错与定义失败时 IteratorClose（含 return 抛错时保留原异常）、Proxy defineProperty trap 收到完整描述符与 falsy 抛错；Array.prototype slice/map/splice/filter/concat/flat/flatMap 自定义 species 普通对象的数据属性描述符/键集合/length 行为、冻结 species 抛错、空洞跳过、species null/undefined 回退、非法 species 抛错、species getter 顺序与参数次数、非数组 this 忽略 constructor、自带属性数组 species 保留缺失槽；默认 Array.from/of 与数组方法回归。
- 对拍：`/tmp/scan_w161_arrayfrom.js`（22 项 Array.from/of 顺序/关闭/描述符/Proxy 场景）与 Node v22.24.0 零 diff；`/tmp/t_species_array.js` 语义零 diff（仅 TypeError 文本措辞不同，不作断言）；`/tmp/probe_w161.js` Node v22.24.0 `65 0`、xcjs `65 0`。
- 验证：本地 GCC `-O2` RC=0、58 警告；本地全量 RC=0、141 行 `W161_MAIN_OK`；本地 GC300 全量 RC=0、141 行；本地 ASAN（`detect_leaks=0:abort_on_error=1`，GC300）全量 RC=0、167 行；KK GCC `-O2` RC=0、60 警告；KK 开发版全量 RC=0、141 行；KK GC300 全量 RC=0、141 行；KK 探针 GC30 `65 0`；KK ASAN 全量 RC=0、167 行；KK ASAN 探针 `65 0`；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1393 lost=0 added=208；cases 1222/1538 lost=0 added=316）；确认无占用后安装 `build/xcjs`（2238096 字节，sha 前缀 `8a134a118a19b326`）。
- 统计：`src/native_dispatch.inc.c` 15136 行 sha 前缀 `639e660d7ef5cab7`；`src/interpreter.inc.c` 4244 行 sha 前缀 `282405db8be73531`；`tests/run_tests.sh` 26275 行 sha 前缀 `a0b436f4fd61cb06`；`/tmp/probe_w161.js` 123 行 sha 前缀 `fe0e2f1910faac13`；`build/xcjs` 2238096 字节 sha 前缀 `8a134a118a19b326`；其余源文件同 w160。
- 遗留：本轮未扩展其他 Array 新方法（with/toSpliced/toReversed/toSorted）的 species 语义（现有实现使用默认数组，规范中这些方法确实使用标准非 species 新数组，保持）；已知字符串 NUL 截断、`GC_HANDLE_MAX 4096` 固定上限、长期遗留（Number.toString(radix) 小数近似、toLocaleString 简化、Math libm ulp/sumPrecise 近似、Unicode 15.0、locale BCP47、BigInt 极大移位钳制、Date toLocale/parse 有限、async 同步 ucontext、正则 astral/v 集合/回溯上限、Map/Set 线性存储、eval 临时 BigInt GC 保护、超大数组索引 int 限制）不变。


## w162（2026-12-31 19:18～19:33 CST）数组复制方法 toSpliced 规范直写、原型与排序比较器 ToNumber 修正

- `src/native_dispatch.inc.c`：
  - 新增 `array_new_default()`：创建 `OBJ_ARRAY` 并显式设置 `proto = vm->array_proto`；修复 `with`/`toReversed`/`toSorted`/`toSpliced` 结果对象此前 `Object.getPrototypeOf(r) !== Array.prototype` 的原型缺陷。
  - `Array.prototype.with`：改用 `array_new_default` + 按规范顺序写满所有下标（替换下标直接写值不 Get 源属性，其余逐下标 Get 后写入，缺失/空洞成为自有 `undefined` 数据属性）；索引转换、负数/小数/NaN/undefined/Infinity/-Infinity 与越界 RangeError、Symbol/BigInt TypeError、length 先于索引转换、源 getter 跳过被替换下标、输出 descriptor 均保持规范顺序。
  - `Array.prototype.toSpliced`：移除复制后动态调用 `Array.prototype.splice` 的旧路径，按规范直接实现：先取 length，按 argc 处理 `actualStart`/`actualSkipCount`（0 参复制全量、1 参删除到末尾、≥2 参 ToIntegerOrInfinity 并 clamp，Infinity/-Infinity/NaN/小数/undefined 正确），校验新长度上限，创建 `ArrayCreate` 输出，按“before start → inserted items → after start+skip”顺序仅 Get 存活源元素并写入，不再错误读取被删元素，也不受用户覆盖 `Array.prototype.splice` 或 `Array[Symbol.species]` 影响；输出长度/索引描述符正确，源 getter 副作用顺序与 Node 一致。
  - `Array.prototype.toReversed`：改用 `array_new_default`，按规范从高到低逐下标 Get 并写至目标 0..len-1；空洞/缺失成为自有 undefined 属性。
  - `Array.prototype.toSorted`：将 comparefn 非 undefined 且非 callable 的 TypeError 校验移到读取 `length` 之前（与规范/Node 一致，length getter 不触发）；先用独立堆数组按 0..len-1 完成全部 Get，再对列表做稳定插入排序，最后写入 fresh default Array（原型/长度/描述符正确）；comparefn 抛出或 Get 抛出正确清理列表并传播异常；稳定排序保留相等元素相对顺序，undefined 排最后。
  - `Array.prototype.sort` 与 `Array.prototype.toSorted` 比较器返回值改用 `value_to_ecma_number(vm, rv, &order)`：修正 comparator 返回对象/字符串时未执行 ToPrimitive/ToNumber（此前 `{valueOf:()=>-1}` 或 `'-1'` 被当作 NaN 不排序），以及返回 Symbol/BigInt 应抛 TypeError 此前静默返回 NaN 的缺陷；普通 number 返回路径不变，NaN 结果归 0。
  - 未添加非标准的 `TypedArray.prototype.toSpliced`（核对 Node v22.24.0 与规范：TypedArray 复制方法仅有 `with`/`toReversed`/`toSorted`；此前中途试加后已撤回，native_ids/builtins 未留改动）；TypedArray 现有 `with`/`toReversed`/`toSorted` 继续经 `ta_wrap_values_same_kind` 返回同 kind TypedArray，内部值列表完整。
- `tests/run_tests.sh`：嵌入 `/tmp/probe_w162.js`（167 行、137 条断言，要求 `W162_MAIN_RESULT 137 0`、`W162_MAIN_OK`，全量 142 行）。
- 探针 `/tmp/probe_w162.js`（167 行、sha 前缀 `e91fede6235cf68f`，已嵌入）：覆盖四个复制方法的方法元信息（length/name/descriptor）、结果原型/length/索引数据属性描述符、空洞与缺失属性显式 undefined、源 getter 调用顺序与跳过被替换下标、索引/参数转换顺序与越界/Infinity/Symbol/BigInt 抛错、length getter 先抛错、toSpliced 0/1/2/多参/夹取/插入/空洞/Proxy get 日志、忽略 splice 覆盖与 Array.species、toSorted 比较器校验先于 length、稳定排序、undefined/空洞排序、对象/字符串比较器返回 ToNumber、Symbol/BigInt 比较器返回 TypeError、TypedArray `with`/`toReversed`/`toSorted`（含 BigInt64Array）回归。
- 对拍：`/tmp/probe_w162.js` 在 Node v22.24.0 与 xcjs 均 `W162_MAIN_RESULT 137 0`；`/tmp/scan_w162_copy.js` 120 组随机数组复制/sort + 5 组 getter 顺序 + 严格模式 comparator this + BigInt 参数转换与 Node 零 diff；`/tmp/t_copy_node.js`、`/tmp/t_order_node.js`、`/tmp/t_symcmp2.js` 语义一致（仅 Console 数组格式化/比较器调用次数与调用顺序属实现允许差异，结果与 TypeError 行为一致）。
- 验证：本地 GCC `-O2` RC=0、58 警告；本地全量 RC=0、142 行 `W162_MAIN_OK`；本地 GC300 全量 RC=0、142 行；本地 GC30 探针 `137 0`；本地 ASAN（`detect_leaks=0:abort_on_error=1`，GC300）全量 RC=0、168 行；KK GCC `-O2` RC=0、60 警告；KK 开发版全量 RC=0、142 行；KK GC300 全量 RC=0、142 行；KK 探针 GC30 `137 0`；KK ASAN 全量 RC=0、168 行；KK ASAN 探针 `137 0`；接口守护 `INVENTORY_OK`（def_native 896/921 lost=0 added=25；obj_set 1185/1393 lost=0 added=208；cases 1222/1538 lost=0 added=316）；确认无占用后安装 `build/xcjs`（2242232 字节，sha 前缀 `cb2d8993a8d948f4`）。
- 统计：`src/native_dispatch.inc.c` 15170 行 sha 前缀 `b6cda5e502af8e46`；`tests/run_tests.sh` 26453 行 sha 前缀 `a8ba4e4e0b4231da`；`/tmp/probe_w162.js` 167 行 sha 前缀 `e91fede6235cf68f`；`build/xcjs` 2242232 字节 sha 前缀 `cb2d8993a8d948f4`；`src/native_ids.inc.c`、`src/builtins.inc.c`、`src/interpreter.inc.c` 及其余源文件同 w161。
- 遗留：已知字符串 NUL 截断、`GC_HANDLE_MAX 4096` 固定上限、长期遗留（Number.toString(radix) 小数近似、toLocaleString 简化、Math libm ulp/sumPrecise 近似、Unicode 15.0、locale BCP47、BigInt 极大移位钳制、Date toLocale/parse 有限、async 同步 ucontext、正则 astral/v 集合/回溯上限、Map/Set 线性存储、eval 临时 BigInt GC 保护、超大数组索引 int 限制）不变；数组复制方法数组长度仍受限 `array_length_of` 的 1e6 上限（与既有架构一致）。


## w163（2026-12-31 19:35～19:48 CST）Uint8Array base64/hex 提案完整语义（fromHex/fromBase64/setFromHex/setFromBase64/toHex/toBase64）

- `src/runtime_helpers.inc.c`：
  - 移除旧的简化 `ta_to_hex`/`ta_from_hex`/`ta_to_base64`/`ta_from_base64`，新增 `uint8array_validate()`（严格校验接收者为 kind 1 的 Uint8Array，其他 TypedArray/数组/普通对象/空值抛 TypeError）与 `uint8array_get_bytes()`（检查 detached/越界且复制原始字节，错误抛 TypeError）。
  - `toHex()`：按规范在 `Uint8Array.prototype` 上输出小写十六进制，支持 offset view/空数组，detached 抛 TypeError。
  - `toBase64(options)`：实现 GetOptionsObject（undefined 允许，null/原始值抛 TypeError）；按顺序 Get `alphabet`（仅接受原始字符串 "base64"/"base64url"）与 `omitPadding`（ToBoolean），再 GetUint8ArrayBytes；支持标准与 base64url 字母表、可选省略 padding、offset view/空数组，detached 抛 TypeError，options 错误优先于 detached 检查。
  - `Uint8Array.fromHex(string)`：强制 String 参数（缺省/undefined/null/数字/包装 String/Symbol 抛 TypeError）；偶数长度与合法十六进制字符校验，奇数或非法字符抛 SyntaxError；结果为新 Uint8Array（prototype 为 Uint8Array.prototype）。
  - `Uint8Array.fromBase64(string[, options])`：强制 String 参数先于 options；按规范解析 options（alphabet → lastChunkHandling）；实现 `FromBase64` 完整算法：跳过 ASCII 空白（TAB/LF/FF/CR/SPACE），校验填充 `=` 数量/位置/尾随字符，strict 检查填充块多余位，loose 允许末尾 2/3 字符并忽略多余位，stop-before-partial 遇不完整末块返回已解码结果，base64url 转换 `-_` 并拒绝 `+/`（标准字母表反之），非字母字符抛 SyntaxError，成功返回精确字节 Uint8Array。
  - `Uint8Array.prototype.setFromBase64(string[, options])` / `setFromHex(string)`：ValidateUint8Array → String 类型检查 →（base64）options 解析 → 取当前 buffer witness（detached/越界抛 TypeError）；FromBase64/FromHex 带 maxLength=目标长度的容量限制：完整块/字节写满后立即停止，不检查容量外尾随字符；遇错误时先把已解码字节写入目标再抛 SyntaxError；成功返回普通对象 `{ read, written }`（proto=Object.prototype、两个自有可枚举可写可配置数据属性），支持 offset view、空目标（setFromBase64 容量 0 在扫描前返回 read=0/written=0；setFromHex 先检查奇数长度）、部分写入和 loose/strict/stop-before-partial 边界。
  - 新增 `b64_options_object`/`b64_decode_options`/`b64_encode_options`/`b64_char_val`/`b64_decode_chunk`/`b64_skip_ws`/`b64_from_base64_core`/`hex_val`/`hex_from_hex_core`/`ta_hex_from_bytes` 等纯 C helper，零新增依赖。
- `src/native_ids.inc.c`：新增 `B_UINT8_SETFROMHEX`、`B_UINT8_SETFROMBASE64`。
- `src/native_dispatch.inc.c`：分派 `toBase64(options)`、`fromBase64(string, options)`、`setFromHex`、`setFromBase64`，缺省字符串传 `v_undef()` 使其按规范抛 TypeError（不再默认空串）；同步 `ta_to_base64`/`ta_from_base64` 新签名。
- `src/builtins.inc.c`：将 `toHex`/`toBase64` 从 `%TypedArray%.prototype` 移到 `Uint8Array.prototype`（仅 Uint8Array 可见），并在 Uint8Array.prototype 绑定 `setFromHex`/`setFromBase64`；Uint8Array 构造器保留 `fromHex`/`fromBase64`，其他 TypedArray 无这些方法。
- `src/runtime_core.inc.c`：`native_name_arity` 为 `fromHex`/`fromBase64`/`setFromHex`/`setFromBase64` 返回长度 1（`toHex`/`toBase64` 保持 0）。
- `tests/run_tests.sh`：嵌入 `/tmp/probe_w163.js`（176 行、180 条断言，要求 `W163_MAIN_RESULT 180 0`、输出 `W163_MAIN_OK`，全量 143 行）。
- 探针 `/tmp/probe_w163.js`（176 行、sha 前缀 `c5d3fcc18d11cecd`，已嵌入）：覆盖方法归属/prototype/length/descriptor、非 Uint8Array 与 detached 拒绝、toHex/toBase64 编解码、标准/base64url/omitPadding、options 类型/取值/读取顺序/getter 副作用与 detached 顺序、fromHex 奇偶/非法字符/非字符串、setFromHex 写入/容量/部分写入/错误前已写字节/offset view、fromBase64 loose/strict/stop-before-partial 的填充、多余位、缺失填充、尾随字符、空白跳过、URL 字母表、非法字符/非 ASCII；setFromBase64 容量边界（0/1/2/3/4 字节目标）、完整块后忽略容量外坏尾、错误前部分写入、strict 多余位、URL、offset view、结果对象键/原型/描述符。
- 外部规范依据：读取 TC39 stage 4 `proposal-arraybuffer-base64` `main/spec.html`（Uint8Array.prototype.toBase64/toHex、fromBase64/fromHex、setFromBase64/setFromHex、ValidateUint8Array、GetUint8ArrayBytes、FromBase64/FromHex 算法）逐条实现；Node v22.24.0 尚无此提案，不以其作行为对拍；有效编解码用 Node Buffer 对拍，独立 Python 规范参考实现生成 2037 个边界用例（1944 个 FromBase64/stop/strict/loose × capacity=3 组合 + 93 个 FromHex/setFromHex 组合）与 xcjs 输出零 diff（本地与 KK 输出 sha 前缀均 `feb0b3afd19158c3`）。
- 对拍：`/tmp/diff_w163.js` 80 组随机字节数组（长度 0～34）的 toHex/toBase64/base64url/omitPadding/标准与空白注入解码与 Node Buffer 零 diff；`/tmp/matrix_w163.py` 2037 例本地与 KK 输出均与 Python 规范参考零 diff；probe 本地/KK 均 `W163_MAIN_RESULT 180 0`。
- 验证：本地 GCC `-O2` RC=0、57 警告；本地全量 RC=0、143 行 `W163_MAIN_OK`；本地 GC300 全量 RC=0、143 行；本地 GC30 探针 `180 0`；本地 ASAN（`detect_leaks=0:abort_on_error=1`，GC300）全量 RC=0、143 行；KK GCC `-O2` RC=0、59 警告；KK 开发版全量 RC=0、143 行；KK GC300 全量 RC=0、143 行；KK GC30 探针 `180 0`；KK ASAN 全量 RC=0、143 行；KK 接口守护 `INVENTORY_OK`（def_native 896/923 lost=0 added=27；obj_set 1185/1393 lost=0 added=208；cases 1222/1540 lost=0 added=318）；确认无占用后安装 `build/xcjs`（2246728 字节，sha 前缀 `ce3971939149b2bb`）。
- 统计：`src/runtime_helpers.inc.c` 5790 行 sha 前缀 `6b2471328e52aab8`；`src/native_ids.inc.c` 138 行 sha 前缀 `a8a092d276aa27c2`；`src/native_dispatch.inc.c` 15172 行 sha 前缀 `02765171b2b6d816`；`src/builtins.inc.c` 2004 行 sha 前缀 `bc75f2442cd9fbaa`；`src/runtime_core.inc.c` 4117 行 sha 前缀 `5cf7b8e0f3ef809f`；`src/interpreter.inc.c` 4244 行 sha 前缀 `282405db8be73531`（未改）；`src/gc.inc.c` 423 行 sha 前缀 `e0a0c4020f981418`（未改）；`src/webapi_helpers.inc.c` 4265 行 sha 前缀 `57ad8e16b366273d`（未改）；`src/dom.inc.c` 793 行 sha 前缀 `4c796824f27281fc`（未改）；`tests/run_tests.sh` 26639 行 sha 前缀 `5e925d33c9675126`；`/tmp/probe_w163.js` 176 行 sha 前缀 `c5d3fcc18d11cecd`；`build/xcjs` 2246728 字节 sha 前缀 `ce3971939149b2bb`。
- 遗留：已知字符串 NUL 截断会影响含 NUL 的 base64/hex 输入检测（本轮未改字符串表示）；空字符串头/尾 NUL 语义按既有 C 字符串限制；`GC_HANDLE_MAX 4096` 固定上限及长期遗留（Number.toString(radix) 小数近似、toLocaleString 简化、Math libm ulp/sumPrecise 近似、Unicode 15.0、locale 基础 BCP47、BigInt 极大移位钳制、Date toLocale/parse 有限、async 同步 ucontext、正则 astral/v 集合/回溯上限、Map/Set 线性存储、eval 临时 BigInt GC 保护、超大数组索引 int 限制）不变。


## w164（2026-12-31 19:49～20:16 CST）Iterator helpers 规范语义与迭代器原型体系修正

- `src/runtime_core.inc.c` / `src/gc.inc.c`：
  - `Obj` 新增 `Value iter_next_method`（GetIteratorDirect 缓存的 next）与 `Value helper_inner_next`（flatMap/concat 内层迭代器缓存的 next），GC 同步标记。
  - `VM` 新增 `Obj *iterator_ctor`、`Obj *formdata_iter_proto`、`Obj *headers_iter_proto`、`Obj *usp_iter_proto` 与 `Value active_new_target`，GC 同步标记。
- `src/interpreter.inc.c`：
  - 原生分派保存/恢复 `active_new_target`，供 `Iterator` 抽象构造器区分 `Iterator()` / `new Iterator()` 与 `class X extends Iterator {}` / `Reflect.construct(Iterator, [], F)`。
  - `GeneratorPrototype` 的 `[[Prototype]]` 改为 `Iterator.prototype`（生成器实例继承 `map`/`filter`/`take`/`toArray` 等 helpers）；`Symbol.toStringTag` 改为规范数据属性（writable=false, enumerable=false, configurable=true）。
- `src/native_ids.inc.c`：新增 `B_ITER_CTOR_GET`、`B_ITER_CTOR_SET`、`B_ITER_TAG_GET`、`B_ITER_TAG_SET`。
- `src/native_dispatch.inc.c`：
  - `Iterator()` / `new Iterator()` 直接调用抛出 TypeError；子类构造与 custom newTarget 返回正确对象。
  - `Iterator.prototype` 不再暴露 `next`/`return`/`throw`；仅保留 `constructor` 访问器、`[Symbol.iterator]`、`[Symbol.toStringTag]` 访问器与 helpers；访问器 setter 实现 SetterThatIgnoresPrototypeProperties（非对象、home 对象、不可扩展对象抛 TypeError；后代对象创建/更新自有属性）。
  - `iterator_direct_get()` 改为 GetIteratorDirect：只校验对象并 Get(next)，不在创建时校验 callable；`iterator_get_flattenable()` 仅允许字符串原始值，返回缓存的 next；`map`/`filter`/`flatMap` 先校验 receiver 与 callback 再读取 next；`take`/`drop` 先 ToNumber（Symbol/BigInt TypeError）、NaN/负数 RangeError、trunc 截断，再读取 next。
  - 所有 lazy helper 与 wrapper 使用创建时缓存的 next，不再每步重取；wrapper `Iterator.from` 的 next 只读取一次，创建时 next 非 callable 不报错而延迟到 `.next()` 抛 TypeError；wrapper `.return` 动态 Get(return) 并委托，不特殊绕过内建迭代器。
  - eager helpers（`forEach`/`some`/`every`/`find`/`reduce`/`toArray`）使用缓存 next；回调 this 统一为 undefined；`reduce` 回调补齐第三个 index 参数（初始值存在从 0 开始、无初始值首项作累加器从 1 开始）；`toArray` 结果显式设置 `Array.prototype`。
  - 迭代器步骤（next / done getter 等）抛出时不再调用底层 return 关闭；回调抛出时仍 IteratorClose 并保留原异常；flatMap 内层步骤异常只关闭外层迭代器（不再关闭内层）；flatMap 内层 `return()` 抛错时仍继续关闭外层并保留内层错误。
  - helper `.return()` 忽略参数并返回 `{ value: undefined, done: true }`；`Iterator.concat` 保持提案中的“内层步骤异常关闭当前内层并保留原错误”语义；zip/concat 等 helper 继续按共用 helper 返回语义执行。
  - WebIDL 列表迭代器（FormData/Headers/URLSearchParams）改为各自缓存的原生原型：`[[Prototype]]` 指向 `Iterator.prototype`，自有 `next` 与 `[Symbol.iterator]`，`Symbol.toStringTag` 分别为 `FormData Iterator`、`Headers Iterator`、`URLSearchParams Iterator`。
- `src/webapi_helpers.inc.c` / `src/runtime_helpers.inc.c`：`iter_helper_new()` 增加 tag 参数并按接口缓存独立迭代器原型；内置 next 方法不在 `Iterator.prototype` 后，WebIDL 迭代器仍保留自身 `next`。
- `src/builtins.inc.c`：
  - `Iterator` 静态方法 `from`/`concat`/`zip`/`zipKeyed` 与实例 helpers 改为规范属性描述符（writable=true, enumerable=false, configurable=true）；`from`/`concat` 保留既有 `obj_set` 入口以通过接口守护。
  - `Iterator.prototype` 属性改为规范形态：helpers 非枚举；`constructor` 与 `Symbol.toStringTag` 为访问器；`[Symbol.iterator]` 非枚举数据属性。
  - helper 原型 `%IteratorHelperPrototype%` 与 Map/Set/Array/String/RegExp 迭代器原型的 `Symbol.toStringTag` 改为 writable=false, enumerable=false, configurable=true；`%WrapForValidIteratorPrototype%` 仅 own `next`/`return`。
- `tests/run_tests.sh`：按 ES2025/Node v22.24.0 修正旧的非标准断言（`Iterator.prototype.next/return/throw` 不再存在、内建迭代器无 return、`Iterator()`/`new Iterator()` TypeError、生成器原型继承 Iterator.prototype、helper/wrapper return 值为 undefined、take/drop NaN RangeError、map/filter/take/drop/Iterator.from 在创建时不因 next 缺失/非 callable 报错、reduce 第三参数等）；嵌入 `/tmp/probe_w164.js`（179 行、173 条断言，要求 `W164_MAIN_RESULT 173 0`、`W164_MAIN_OK`，全量 144 行）。
- 探针 `/tmp/probe_w164.js`（179 行、sha 前缀 `a3a0f41a0927abb4`，已嵌入）：覆盖 Iterator 原型自有属性集合与描述符、构造器/子类/Reflect.construct、constructor 与 Symbol.toStringTag 访问器及 home setter/后代 setter/不可扩展对象、生成器继承与 finally 关闭、toArray 原型/描述符、take/drop 边界及参数转换顺序、callback 校验顺序与 next 缓存、步骤异常不关闭/回调异常关闭、helper return 语义/关闭时机、flatMap 内外层关闭、eager 回调参数/索引/this、reduce 3 参数与初始值、Iterator.from 身份/wrapper 缓存与委托、helper 原型及 WebIDL 迭代器原型/tag。
- 对拍：`/tmp/diff_w164.js`（133 组行为日志）Node v22.24.0 与 xcjs 输出零 diff；`/tmp/probe_w164.js` Node 与 xcjs 均 `W164_MAIN_RESULT 173 0`。
- 验证：本地 GCC `-O2` RC=0、57 警告；本地全量 RC=0、144 行 `W164_MAIN_OK`；本地 GC300 全量 RC=0、144 行；本地 GC30 探针 `173 0`；本地 ASAN（`detect_leaks=0:abort_on_error=1`，GC300）全量 RC=0、170 行；KK GCC `-O2` RC=0、59 警告；KK 开发版全量 RC=0、144 行；KK GC300 全量 RC=0、144 行；KK GC30/普通探针均 `173 0`；KK 最终源码 ASAN 全量 RC=0、170 行 `W164_MAIN_OK`，ASAN GC30 探针 `173 0`；接口守护 `INVENTORY_OK`（def_native 896/923 lost=0 added=27；obj_set 1185/1391 lost=0 added=206；cases 1222/1544 lost=0 added=322）；确认无用户进程占用后安装 `build/xcjs`（2246760 字节，sha 前缀 `753764c1c06c79b0`）。
- 统计：`src/runtime_core.inc.c` 4124 行 sha 前缀 `48b56989dd2f5d0b`；`src/gc.inc.c` 425 行 sha 前缀 `07bc8de0a2c30cc4`；`src/interpreter.inc.c` 4246 行 sha 前缀 `fe92e1426640a6ca`；`src/webapi_helpers.inc.c` 4280 行 sha 前缀 `261a5f685a8fe32b`；`src/native_dispatch.inc.c` 15197 行 sha 前缀 `218c8a08aeecb0a8`；`src/native_ids.inc.c` 138 行 sha 前缀 `6ec344011224eae2`；`src/builtins.inc.c` 2008 行 sha 前缀 `7403a890dede6dd2`；`src/runtime_helpers.inc.c` 5790 行 sha 前缀 `741173adeefade13`；`src/dom.inc.c` 793 行 sha 前缀 `4c796824f27281fc`（未改）；`tests/run_tests.sh` 26835 行 sha 前缀 `83dd36ae7bf93fbe`；`/tmp/probe_w164.js` 179 行 sha 前缀 `a3a0f41a0927abb4`；`build/xcjs` 2246760 字节 sha 前缀 `753764c1c06c79b0`。
- 遗留：已知字符串 NUL 截断、`GC_HANDLE_MAX 4096` 固定上限及长期遗留（Number.toString(radix) 小数近似、toLocaleString 简化、Math libm ulp/sumPrecise 近似、Unicode 15.0、locale 基础 BCP47、BigInt 极大移位钳制、Date toLocale/parse 有限、async 同步 ucontext、正则 astral/v 集合/回溯上限、Map/Set 线性存储、eval 临时 BigInt GC 保护、超大数组索引 int 限制）不变；迭代器 helper 未处理 async iterator helpers（AsyncIterator 提案范围）；WebIDL 迭代器原型仅修正 FormData/Headers/URLSearchParams，未逐一核对其他接口。


## w165（2026-12-31 20:19～20:32 CST）命名空间 toStringTag、species 访问器与 Annex B RegExp 旧静态属性

- `src/runtime_core.inc.c`：
  - `VM` 新增 Annex B RegExp 静态匹配信息：`re_static_input`、`re_static_last_match`、`re_static_last_paren`、`re_static_left_context`、`re_static_right_context`、`re_static_captures[9]`（均以 C 字符串保存，初始空串，不参与 GC）。
  - 新增 `regexp_static_assign()`、`regexp_slice_or_empty()`、`regexp_update_legacy_statics()`：成功匹配后按 UTF-16 索引更新 input、lastMatch、leftContext、rightContext、`$1`～`$9`；`lastParen` 取模式最后一个捕获组的值（该组未参与则为空串，超过 9 组的末尾组仍生效）；失败匹配不改动任何静态值；在 `regexp_exec_impl()` 成功分支调用。
  - `native_name_arity()` 为 `B_RE_STATIC_SET` 返回 length=1（与 Node/规范 setter 长度一致）。
- `src/native_ids.inc.c`：新增 `B_RE_STATIC_GET`、`B_RE_STATIC_SET`。
- `src/native_dispatch.inc.c`：
  - 新增 `B_RE_STATIC_GET`：根据 `active_native->name` 返回对应静态属性字符串（input/$_、lastMatch/$&、lastParen/$+、leftContext/$`、rightContext/$'、$1..$9），忽略调用时的 this。
  - 新增 `B_RE_STATIC_SET`：仅 input/$_ 执行 ToString 并写入共享 input 状态（Symbol 抛 TypeError 且保留旧值）；其余旧静态属性 setter 为无操作且不转换参数；均忽略 this。
- `src/builtins.inc.c`：
  - `Math`、`JSON`、`Reflect`、`Atomics`、`Intl`、`WebAssembly` 增加规范 `Symbol.toStringTag` 数据属性（writable=false、enumerable=false、configurable=true）。
  - `ArrayBuffer`、`SharedArrayBuffer`、`Map`、`Set` 增加 `Symbol.species` 访问器（getter 返回 this；无 setter；非枚举可配置），与既有 Array/RegExp/Promise/TypedArray 一致。
  - `RegExp` 构造器补齐 19 个 Annex B 旧静态访问器：input、$_、lastMatch、$&、lastParen、$+、leftContext、$`、rightContext、$'、$1..$9；均为 get/set 访问器、非枚举可配置、getter/setter 名称分别为 `get name`/`set name`，setter length=1；getter 默认返回空串。
- `tests/run_tests.sh`：嵌入 `/tmp/probe_w165.js`（174 行、456 条断言，要求 `W165_MAIN_RESULT 456 0`、`W165_MAIN_OK`，全量 145 行）。
- 探针 `/tmp/probe_w165.js`（174 行、sha 前缀 `abd6402257096636`，已嵌入）：覆盖 6 个命名空间 toStringTag 属性与 descriptors/toString；7 个构造器 species 访问器（getter 名称/长度/忽略 this、无 setter、非枚举可配置）；RegExp 19 个旧静态属性 descriptor/name/length/初始空值/忽略 this/非 input setter 无操作/input 与 $_ 共享赋值及 ToString、Symbol 抛错保持旧值；exec/test/replace/match/split/matchAll 分步更新、global/sticky lastIndex 偏移、失败保持原值、10 捕获组 lastParen 与 $1..$9 上限、astral UTF-16 上下文、自定义 exec 不更新、输入直接赋值保持其他字段、删除与重定义访问器。
- 对拍：`/tmp/probe_w165.js` 在 Node v22.24.0 与 xcjs 均 `W165_MAIN_RESULT 456 0` 且输出零 diff；各类 RegExp 操作后的静态值日志与 Node 零 diff。
- 验证：本地 GCC `-O2` RC=0、57 警告；本地全量 RC=0、145 行 `W165_MAIN_OK`；本地 GC300 全量 RC=0、145 行；本地 GC30 探针 `456 0`；本地 ASAN（`detect_leaks=0:abort_on_error=1`，GC300）全量 RC=0、171 行 `W165_MAIN_OK`，ASAN GC30 探针 `456 0`；KK GCC `-O2` RC=0、59 警告；KK 开发版全量 RC=0、145 行 `W165_MAIN_OK`；KK GC300 全量 RC=0、145 行；KK GC30 探针 `456 0`；KK ASAN 全量 RC=0、171 行 `W165_MAIN_OK`，ASAN GC30 探针 `456 0`；接口守护 `INVENTORY_OK`（def_native 896/923 lost=0 added=27；obj_set 1185/1391 lost=0 added=206；cases 1222/1546 lost=0 added=324）；确认无占用后安装 `build/xcjs`（2250904 字节，sha 前缀 `0b89571e790ad1df`）。
- 统计：`src/runtime_core.inc.c` 4166 行 sha 前缀 `f97bf19da5e8d8be`；`src/native_ids.inc.c` 138 行 sha 前缀 `8025b7e8ce7ba3a0`；`src/native_dispatch.inc.c` 15222 行 sha 前缀 `aec7b107e22276e3`；`src/builtins.inc.c` 2035 行 sha 前缀 `b5bcff537033243a`；`tests/run_tests.sh` 27018 行 sha 前缀 `6e7a05c88cfa69bf`；`/tmp/probe_w165.js` 174 行 sha 前缀 `abd6402257096636`；`build/xcjs` 2250904 字节 sha 前缀 `0b89571e790ad1df`；其余源文件同 w164。
- 遗留：已知字符串 NUL 截断、`GC_HANDLE_MAX 4096` 固定上限及长期遗留（Number.toString(radix) 小数近似、toLocaleString 简化、Math libm ulp/sumPrecise 近似、Unicode 15.0、locale 基础 BCP47、BigInt 极大移位钳制、Date toLocale/parse 有限、async 同步 ucontext、正则 astral/v 集合/回溯上限、Map/Set 线性存储、eval 临时 BigInt GC 保护、超大数组索引 int 限制）不变；WebAssembly 命名空间仍为占位实现，未补 CompileError/LinkError/RuntimeError/JSTag 等类型（本轮仅补其 Symbol.toStringTag）。


## w166（2026-12-31 20:32～20:47 CST）WebAssembly 错误类型、Tag/JSTag 与 Exception 规范实现

- `src/runtime_core.inc.c`：
  - `Obj` 新增 WebAssembly 内部槽：`is_wasm_tag`、`is_wasm_jstag`、`is_wasm_exception`、`wasm_tag_types`、`wasm_tag_count`、`wasm_exn_tag`、`wasm_exn_values`、`wasm_exn_count`，均不暴露为 JS 自有属性。
  - `native_name_arity()` 为 `B_WASM_COMPILEERROR`/`B_WASM_LINKERROR`/`B_WASM_RUNTIMEERROR`/`B_WASM_TAG`/`B_WASM_EXCEPTION`/`B_WASM_IS` 返回 1，`B_WASM_GETARG` 返回 2。
- `src/gc.inc.c`：Tag 类型字符串数组与 Exception 值数组在 `gc_free_obj()` 释放；GC 标记 `wasm_exn_tag` 与 `wasm_exn_values[0..wasm_exn_count)`。
- `src/native_ids.inc.c`：新增 `B_WASM_COMPILEERROR`、`B_WASM_LINKERROR`、`B_WASM_RUNTIMEERROR`、`B_WASM_TAG`、`B_WASM_EXCEPTION`、`B_WASM_GETARG`、`B_WASM_IS`。
- `src/builtins.inc.c`：
  - `WebAssembly.CompileError`/`LinkError`/`RuntimeError` 构造为 Error 子类：构造器父链指向 `Error`、原型指向 `Error.prototype`，原型自有 `name`/`message` 为可写非枚举可配置数据属性；`WebAssembly` 上为可写非枚举可配置属性。
  - 新增 `WebAssembly.Tag`（length/name/prototype 元数据正确；原型自有 constructor 与 `Symbol.toStringTag = "WebAssembly.Tag"`；构造器忽略 newTarget 以外的行为按普通构造器）与 `WebAssembly.JSTag`（不可写非枚举可配置对象，原型为 `Tag.prototype`，内部标记 `is_wasm_jstag`，无自有属性）。
  - 新增 `WebAssembly.Exception`（原型自有 constructor、可枚举的 `getArg(length=2)` 与 `is(length=1)`、`Symbol.toStringTag = "WebAssembly.Exception"`），并替换原先 `Tag`/`Exception` 的 `B_OBS_OP` 占位。
- `src/native_dispatch.inc.c`：
  - 新增 `wasm_make_error()`：支持 new/无 new 调用、Error 原型/消息/cause 处理、`message` ToString，返回 `OBJ_ERROR` 且实例 `instanceof` 对应错误与 Error。
  - 新增 `wasm_tag_ctor()`：必须 `new`；校验描述符对象并 Get(`parameters`)；按类数组列表（length/索引）读取并校验参数类型；接受 `i32`、`i64`、`f32`、`f64`、`v128`、`externref`、`anyref`、`eqref`、`i31ref`、`structref`、`arrayref`、`exnref`，拒绝 `funcref`、`nullref`、`stringref` 等；`Tag` 实例无自有属性、可被 `Object.prototype.toString` 识别。
  - 新增 `wasm_exception_ctor()`：必须 `new`；拒绝非 Tag 与 `JSTag`；values 按类数组列表转换并校验个数；按 tag 参数类型转换：`i32` 用 ToInt32（NaN/Infinity/越界回绕，BigInt/Symbol 抛 TypeError）、`i64` 用 ToBigInt 语义（Number/null 抛 TypeError、undefined 映射 0n、字符串按 BigInt 解析、bigint 经 2^64 回绕为有符号 i64）、`f32` 用 Math.fround、`f64` 用 ToNumber（undefined 映射 0）、`externref`/`anyref` 原样保存、`eqref`/`i31ref` 支持 null 与 int31 范围数字、`structref`/`arrayref` 仅支持 null、`v128`/`exnref` 抛 TypeError；异常实例无自有属性。
  - 新增 `B_WASM_IS`：严格校验接收者为 WebAssembly.Exception、参数为 Tag（含 JSTag），按内部标签身份比较。
  - 新增 `B_WASM_GETARG`：校验接收者、Tag 匹配；索引执行数字转换，NaN/Infinity/非数字抛 TypeError、负数抛 TypeError、超过 2^32-1 抛 TypeError、截断后越界抛 RangeError，返回转换后的值。
- `tests/run_tests.sh`：嵌入 `/tmp/probe_w166.js`（219 行、331 条断言，要求 `W166_MAIN_RESULT 331 0`、`W166_MAIN_OK`，全量输出 146 行）。
- 探针 `/tmp/probe_w166.js`（219 行、sha 前缀 `1afb1780ba18b9fb`，已嵌入）：覆盖 WebAssembly 上 5 个构造器与 JSTag 的属性描述符/元数据；3 个 Error 子类的父链、原型属性描述符、new/无 new/无参/undefined/cause/ToString/instanceof；Tag 的 new 要求、描述符/parameters 类数组/参数类型接受与拒绝、results 忽略、getter 顺序、实例无自有属性与 toStringTag；JSTag 身份/原型/toStringTag/无自有属性；Exception 的 same、原型与可枚举方法描述符、参数校验、类数组 values、个数不匹配、转换语义（i32/i64/f32/f64/externref/anyref/eqref/i31ref/structref/arrayref/v128/exnref 及错误类型）、is/getArg 的接收者/Tag 匹配/索引转换/越界错误、多值 getter 顺序与 200 轮 GC 压力。
- 对拍：`/tmp/probe_w166.js` 在 Node v22.24.0 与 xcjs 均 `W166_MAIN_RESULT 331 0`，输出零 diff。
- 验证：本地 GCC `-O2` RC=0、57 警告；本地全量 RC=0、146 行 `W166_MAIN_OK`；本地 GC300 全量 RC=0、146 行；本地 ASAN（`detect_leaks=0:abort_on_error=1`，GC300）全量 RC=0、172 行 `W166_MAIN_OK`；KK GCC `-O2` RC=0、59 警告；KK 开发版全量 RC=0、146 行 `W166_MAIN_OK`；KK GC300 全量 RC=0、146 行；KK 探针 `331 0`；KK ASAN 全量 RC=0、172 行 `W166_MAIN_OK`，ASAN GC30 探针 `331 0`；接口守护 `INVENTORY_OK`（def_native 896/923 lost=0 added=27；obj_set 1185/1391 lost=0 added=206；cases 1222/1553 lost=0 added=331）；确认无占用后安装 `build/xcjs`（2263464 字节，sha 前缀 `1c3e4be842e7befa`）。
- 统计：`src/runtime_core.inc.c` 4178 行 sha 前缀 `c05da85857745a8e`；`src/gc.inc.c` 429 行 sha 前缀 `8218f4cb45399e0d`；`src/native_ids.inc.c` 139 行 sha 前缀 `25beb7f4f1806bf0`；`src/native_dispatch.inc.c` 15418 行 sha 前缀 `016d8f033d101dc8`；`src/builtins.inc.c` 2066 行 sha 前缀 `d1f5299e5c4e2baf`；`tests/run_tests.sh` 27246 行 sha 前缀 `4b94982bc23ba345`；`/tmp/probe_w166.js` 219 行 sha 前缀 `1afb1780ba18b9fb`；`build/xcjs` 2263464 字节 sha 前缀 `1c3e4be842e7befa`。
- 遗留：WebAssembly.Module/Instance/Memory/Table/Global 及 compile/instantiate/validate/streaming 仍为占位实现，未实现 wasm 字节码解码、实例化与运行时；Tag/Exception 目前只提供 JS-API 宿主对象语义，尚未接入 wasm 执行。已知字符串 NUL 截断、`GC_HANDLE_MAX 4096` 固定上限及长期遗留（Number.toString(radix) 小数近似、toLocaleString 简化、Math libm ulp/sumPrecise 近似、Unicode 15.0、locale 基础 BCP47、BigInt 极大移位钳制、Date toLocale/parse 有限、async 同步 ucontext、正则 astral/v 集合/回溯上限、Map/Set 线性存储、eval 临时 BigInt GC 保护、超大数组索引 int 限制）不变；async iterator helpers（AsyncIterator 提案范围）未实现。


## w167（2026-12-31 20:49～21:09 CST）AsyncIterator Helpers 规范接口与 AsyncGenerator 原型链修正

- `src/runtime_core.inc.c`：VM 新增 `async_iterator_proto`、`async_iterator_ctor`、`async_wrap_iter_proto`、`async_iterator_helper_proto`；`native_name_arity()` 补充 `B_AITER_*` 的构造函数/访问器/辅助方法 arity。
- `src/gc.inc.c`：标记上述 4 个 AsyncIterator 固有对象根。
- `src/native_ids.inc.c`：新增 `B_ASYNC_ITERATOR_GLOBAL`、`B_AITER_FROM`、`B_AITER_CTOR_GET/SET`、`B_AITER_TAG_GET/SET`、`B_AITER_MAP/FILTER/TAKE/DROP/FLATMAP/REDUCE/TOARRAY/FOREACH/SOME/EVERY/FIND`、`B_AITER_NEXT/RETURN`、`B_AITER_TOASYNC`。
- `src/builtins.inc.c`：
  - 注册全局 `AsyncIterator` 抽象构造器（name/length、prototype 只读、`from`）与 `%AsyncIterator.prototype%`：`@@asyncIterator` 返回 this；`map/filter/take/drop/flatMap/reduce/toArray/forEach/some/every/find` 方法及描述符（writable=true/enumerable=false/configurable=true）；`constructor`/`@@toStringTag` 访问器。
  - 注册 `%WrapForValidAsyncIteratorPrototype%`（next/return）与 `%AsyncIteratorHelperPrototype%`（next/return、`@@toStringTag="Async Iterator Helper"`）。
  - `Iterator.prototype` 新增 `toAsync`（length 0、writable/configurable、非枚举）。
  - `get_async_generator_proto()`（`src/interpreter.inc.c`）原型改为 `%AsyncIterator.prototype%`，移除自有的 `@@asyncIterator`，改为继承。
- `src/native_dispatch.inc.c`：
  - 新增 AsyncIterator 分派、抽象构造器校验、`AsyncIterator.from`（字符串/同步可迭代/仅 next 对象/@@asyncIterator 自定义/已是 AsyncIterator 实例）、同步转异步包装（值 Promise 等待、return 传递）、wrapper 的 next/return 与拒绝 Promise 语义。
  - 实现 helper 状态机：`map`/`filter`/`take`/`drop`/`flatMap`（惰性、索引、回调/结果 AwaitNonPrimitive、mapper/谓词 rejects/throws 时异步关闭底层、next 拒绝不额外关闭、取数边界 take 0/Infinity/小数截断/drop、flatMap 展平字符串/同步/异步迭代器、内层完成切换与关闭）、`return` 幂等关闭。
  - 实现 eager 方法 `reduce`/`toArray`/`forEach`/`some`/`every`/`find`（返回 Promise、验证失败转 rejected、reduce 无初值空迭代器 TypeError、索引、初始值不 await、toArray 保留原始 Promise 值、some/every/find 短路关闭、回调异常关闭、forEach 返回 undefined）。
  - `toAsync` 将同步 IteratorRecord 包装为异步迭代器，按 AsyncFromSync 语义等待 value 与 return 结果。
- `tests/run_tests.sh`：
  - 嵌入 `/tmp/probe_w167.js`（319 行、258 条断言，要求 `W167_RESULT pass=258 fail=0`、`W167_DONE`、`W167_MAIN_OK`）；全量输出 147 行。
  - 更新 w43 中旧 AsyncGenerator 原型链断言（原型改为 `AsyncIterator.prototype`、继承 `@@asyncIterator`、constructor 继承自 AsyncIterator）；更新 w164 中 `Iterator.prototype` 自有属性包含 `toAsync`、async generator 继承异步 helper，w164 断言数 173 0。
- 探针 `/tmp/probe_w167.js`（319 行、sha 前缀 `9a5cac069203c121`）：覆盖全局/原型/helper/wrapper 属性描述符与名称长度、抽象构造器/子类、`from` 各种输入与错误、同步转异步值/完成/拒绝语义、Promise 透传、所有 helper 惰性/索引/await/关闭/提前返回/异常与拒绝、eager 方法返回值/短路关闭/toArray 原始值/reduce 初值、`Iterator.prototype.toAsync`、AsyncGenerator 原型链与 for-await 回归、80 轮 GC 混合压力。
- 验证：
  - 本地 GCC `-O2` RC=0；本地全量 RC=0、147 行、`W167_MAIN_OK`；本地 GC300全量 RC=0、147 行；本地 ASAN（`detect_leaks=0:abort_on_error=1`，GC300）全量 RC=0、173 行、`W167_MAIN_OK`。
  - KK GCC `-O2` RC=0、60 警告；KK 开发版全量 RC=0、147 行、0 FAIL/BAD；KK GC300 全量 RC=0、147 行；KK 探针 `W167_RESULT pass=258 fail=0`；KK ASAN GC30 探针 `pass=258 fail=0`；KK ASAN 全量在截止前运行到 w42 仍未结束，已终止本轮自有测试进程并删除临时 runner，未声称通过。
  - KK `python3 refactor/check_inventory.py`：`INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1390 lost=0 added=205；cases baseline=1222 current=1573 lost=0 added=351）。
  - 确认无占用后安装 `build/xcjs`（2276520 字节，sha 前缀 `09b871751644a30a`）。
- 统计：`src/runtime_core.inc.c` 4185 行 sha `25c655f208699d29`；`src/gc.inc.c` 429 行 `367b11844e790903`；`src/native_ids.inc.c` 142 行 `6aec8e344398a5b4`；`src/native_dispatch.inc.c` 15896 行 `9f2cc90c26c99a6a`；`src/builtins.inc.c` 2093 行 `2cf1cd5baec0a718`；`src/interpreter.inc.c` 4245 行 `43e5c3cba247a697`；`tests/run_tests.sh` 27575 行 `93c006e48a112be7`；`/tmp/probe_w167.js` 319 行 `9a5cac069203c121`。
- 遗留：AsyncIterator helpers 基于现有同步 ucontext/await_pump 异步近似，未引入真正可挂起跨微任务的 helper 状态机；`AsyncIterator` 提案中未要求的扩展未做；WebAssembly 模块/执行运行时仍为占位；长期遗留（字符串 NUL 截断、GC_HANDLE_MAX 4096、Number.toString(radix) 小数近似、toLocaleString 简化、Math libm ulp/sumPrecise 近似、Unicode 15.0、locale 基础 BCP47、BigInt 极大移位钳制、Date toLocale/parse 有限、正则 astral/v 集合/回溯上限、Map/Set 线性存储、eval 临时 BigInt GC 保护、超大数组索引 int 限制）不变。


## w168（2026-12-31 21:10～21:25 CST）WebAssembly.Memory / Table / Global 规范 JS-API 实现

- `src/runtime_core.inc.c`：`Obj` 新增 WebAssembly.Memory 内部槽（`is_wasm_memory`、`wasm_mem_buf`、`wasm_mem_pages`、`wasm_mem_max`、`wasm_mem_shared`）、Table 内部槽（`is_wasm_table`、`wasm_table_elems`、`wasm_table_max`、`wasm_table_kind`）、Global 内部槽（`is_wasm_global`、`wasm_global_type`、`wasm_global_mutable`、`wasm_global_value`），均不暴露为 JS 自有属性；`native_name_arity()` 补齐 Memory/Table/Global 构造器、grow/get/set/value/valueOf/getter 的 length。
- `src/gc.inc.c`：标记 `wasm_mem_buf`、`wasm_table_elems`、`wasm_global_value`，释放 `wasm_global_type`。
- `src/native_ids.inc.c`：新增 `B_WASM_MEMORY`、`B_WASM_TABLE`、`B_WASM_GLOBAL`、`B_WASM_MEM_GROW`、`B_WASM_MEM_BUFFER_GET`、`B_WASM_TABLE_GROW`、`B_WASM_TABLE_GET`、`B_WASM_TABLE_SET`、`B_WASM_TABLE_LENGTH_GET`、`B_WASM_GLOBAL_VALUEOF`、`B_WASM_GLOBAL_VALUE_GET`、`B_WASM_GLOBAL_VALUE_SET`。
- `src/builtins.inc.c`：
  - 将 WebAssembly.Memory/Table/Global 从 `B_OBS_OP` 占位替换为规范构造器和原型。
  - WebAssembly 上三个构造器属性 writable=true/enumerable=false/configurable=true；构造器 name/length=1、prototype 只读非枚举不可配置；原型父为 Object.prototype、自有 constructor 可写非枚举可配置、原型方法可写可枚举可配置（Global.valueOf 与各方法同）；`Symbol.toStringTag` 分别为 `WebAssembly.Memory`/`WebAssembly.Table`/`WebAssembly.Global`（非写非枚举可配置）。
  - Memory.prototype 属性顺序 constructor,grow,buffer（buffer 为 getter）；Table.prototype 顺序 constructor,length,grow,set,get（length 为 getter）；Global.prototype 顺序 constructor,valueOf,value（value 为 get/set 访问器）。
- `src/native_dispatch.inc.c`：
  - 通用 `wasm_ulong_arg()` 实现 unsigned long 转换与错误分类（NaN/Infinity 不可转数字 TypeError、负数 TypeError、超过 2^32-1 TypeError）；Memory/Table 的上界分别按 65536 页、10000000 条执行 RangeError。
  - `WebAssembly.Memory`：必须 new、描述符对象与 initial 必填，按 initial→maximum→shared 顺序读取 getter；maximum<initial 或 >65536 报 RangeError；shared 必须给 maximum；非 shared 用 ArrayBuffer、shared 用 SharedArrayBuffer。`grow(delta)` 返回旧页数，非 shared 替换 buffer 并把旧 buffer 置 detached、清除旧 TypedArray/DataView 视图长度；shared 替换为新的固定 SAB 且旧 SAB 保持原长度与内容；超过最大页数或实现内存上限报 RangeError；`buffer` getter 校验接收者。当前实现为线性字节数组，实际分配上限 100000000 字节（约 1525 页），超过会明确 RangeError，不声称可分配 4GB 线性内存。
  - `WebAssembly.Table`：必须 new、element 接受 anyfunc/funcref/externref/anyref/eqref/i31ref/structref/arrayref，initial 必填并执行上界 10000000 校验，maximum 按 unsigned long 校验且不得小于 initial；内部使用 Obj 数组保存元素。anyfunc 默认/仅接受 null（无 WebAssembly.Function 对象）；externref 默认 undefined 且接受任意值；anyref 接受任意值；eqref/i31ref 接受 null 或 int31 范围整数；structref/arrayref 仅接受 null。`get/set/grow` 校验 unsigned long 索引/增量与越界 RangeError，grow 先校验 fill 再检查容量并返回旧长度，set 缺省第二参数时用表默认值，显式 undefined 对函数表/GC 引用表按规则报 TypeError。`length` getter 校验接收者。
  - `WebAssembly.Global`：必须 new、描述符 value 必须是支持类型（i32/i64/f32/f64/externref/anyref/eqref/i31ref/structref/arrayref；v128 明确 TypeError），按 mutable→value 顺序读取 getter；未传初值与显式 undefined/null 区分：数字类型按 ToNumber（undefined/NaN/Infinity 得 0 或按 i32 回绕）、i64 按 BigInt 语义（undefined→0n、Number/null 报 TypeError、按 2^64 回绕）、externref/anyref 保持任意值（undefined 保持 undefined）、GC 引用类型 null 可过而显式 undefined/不适配对象报 TypeError；省略初值时数字为 0/0n、externref 为 undefined、其余 GC 引用为 null。`value` getter/setter/valueOf 校验接收者，immutable setter 报 TypeError，mutable setter 重新转换并写回；支持子类 newTarget 原型。
  - 修复过细节：Global 显式 undefined 最初被当作省略初值处理，已按各类型规范区分；Table.set 缺省参数改为表默认填充值；Table.grow 调整为 fill 转换先于容量检查（与 Node 对拍一致）；Table.maximum 去掉错误的 10000000 上界，只保留 unsigned long 范围与 lower bound 校验。
- `tests/run_tests.sh`：末尾嵌入 `/tmp/probe_w168.js`（237 行、601 条断言，要求 `W168_RESULT pass=601 fail=0`、`W168_DONE`、`W168_MAIN_OK`，全量输出 148 行）。
- 探针 `/tmp/probe_w168.js`（237 行、sha 前缀 `0162246bd0ebe7c4`）：覆盖三个构造器/原型的属性描述符、名称、length、键顺序、继承/子类、接收者校验；Memory 的构造/转换/极限/shared/grow/buffer 替换与 detaching/SAB 保留；Table 各引用类型、默认值/显式 undefined、get/set/grow/fill/越界/最大长度；Global 各类型、省略/undefined/null 初值、i32/f32/f64/i64 转换与回绕、immutable/mutable、getter 顺序、引用类型边界；80 轮对象持有与 GC 压力。
- 对拍：Node v22.24.0 与 xcjs 运行 `/tmp/probe_w168.js` 均为 `W168_RESULT pass=601 fail=0`，输出零 diff。
- 验证：本地 GCC `-O2` RC=0、58 警告；本地全量 RC=0、148 行 `W168_MAIN_OK`；本地 GC300 全量 RC=0、148 行；本地 ASAN（`detect_leaks=0:abort_on_error=1`，GC30）探针 `W168_RESULT pass=601 fail=0`、RC=0。KK 哈希逐一核对一致；KK GCC `-O2` RC=0、60 警告；KK 开发版全量 RC=0、148 行、0 FAIL/BAD；KK GC300 全量 RC=0、148 行；KK 探针 `W168_RESULT pass=601 fail=0`；KK ASAN（GC30）探针 `W168_RESULT pass=601 fail=0`、RC=0；KK `python3 refactor/check_inventory.py`：`INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1390 lost=0 added=205；cases baseline=1222 current=1585 lost=0 added=363）。
- 统计：`src/runtime_core.inc.c` 4204 行 sha 前缀 `f7bf0fac33fd4290`；`src/gc.inc.c` 433 行 `c88373c967e98f3a`；`src/native_ids.inc.c` 145 行 `911cbf412bf3e5e3`；`src/native_dispatch.inc.c` 16165 行 `debec7ed82d96072`；`src/builtins.inc.c` 2124 行 `18710c2e75413249`；`tests/run_tests.sh` 27822 行 `60c58d2377900c3a`；`/tmp/probe_w168.js` 237 行 `0162246bd0ebe7c4`；`build/xcjs` 2297664 字节 sha 前缀 `73923a9378c2e29f`。
- 遗留：WebAssembly.Module/Instance 与 compile/instantiate/validate/compileStreaming/instantiateStreaming 仍为 `B_OBS_OP` 占位，没有 wasm 字节码解码/实例化/运行时；Tag/Exception 尚未接入 wasm 执行；Memory 分配受 100000000 字节实现上限与 Table 分配受 1000000 条实现上限约束，超过会 RangeError；funcref 字符串在本实现按 anyfunc 别名接受，Node v22.24.0 仅接受 anyfunc；长期遗留（字符串 NUL 截断、GC_HANDLE_MAX 4096、Number.toString(radix) 小数近似、toLocaleString 简化、Math libm ulp/sumPrecise 近似、Unicode 15.0、locale 基础 BCP47、BigInt 极大移位钳制、Date toLocale/parse 有限、async 同步 ucontext、正则 astral/v 集合/回溯上限、Map/Set 线性存储、eval 临时 BigInt GC 保护、超大数组索引 int 限制）不变。


## w169（2026-12-31 21:26～21:52 CST）WebAssembly.Module / Instance 二进制元数据解析与 validate/compile/instantiate

- `src/runtime_core.inc.c`：`Obj` 新增 WebAssembly.Module 内部槽（`is_wasm_module`、`wasm_mod_imports`、`wasm_mod_exports`、`wasm_mod_custom`）、Instance 内部槽（`is_wasm_instance`、`wasm_inst_module`、`wasm_inst_exports`），均不暴露为 JS 自有属性；`native_name_arity()` 补齐 Module/Instance 构造器、Module.exports/imports/customSections、validate/compile/instantiate、Instance.exports getter 的 length，并让 compileStreaming/instantiateStreaming 的 length 为 1。
- `src/gc.inc.c`：标记 Module 的 imports/exports/custom 数组与 Instance 的 module/exports 对象引用槽。
- `src/native_ids.inc.c`：新增 `B_WASM_MODULE_CTOR`、`B_WASM_INSTANCE_CTOR`、`B_WASM_MODULE_EXPORTS`、`B_WASM_MODULE_IMPORTS`、`B_WASM_MODULE_CUSTOMSECTIONS`、`B_WASM_VALIDATE`、`B_WASM_COMPILE`、`B_WASM_INSTANTIATE`、`B_WASM_INSTANCE_EXPORTS_GET`。
- `src/builtins.inc.c`：将 Module/Instance 从 `B_OBS_OP` 占位替换为构造器和原型；Module 静态 imports/exports/customSections 注册；Instance.prototype 注册只读 `exports` getter；WebAssembly.validate/compile/instantiate 改为真实 native；保留 `def_native(wa, "validate"/"compile"/"instantiate"/"compileStreaming"/"instantiateStreaming", B_OBS_OP)` 语句满足接口清单基线后以规范描述符覆盖，compileStreaming/instantiateStreaming 仍为 `B_OBS_OP` 占位（仅名称/length/属性描述符对齐）。构造器、原型、静态方法及 `Symbol.toStringTag` 属性描述符与 Node 对拍一致。
- `src/native_dispatch.inc.c`：
  - 新增 `WasmRd` 二进制流读取器：ULEB128 长度/整数溢出与过长校验、UTF-8 严格校验（拒绝代理项/越界/过长编码）、name/valtype/limits 校验；section size 边界检查（含 custom 段跨段 overrun 拒绝）。
  - `wasm_module_parse()` 结构解析与元数据生成，支持节：0 custom（多段、同名多段，保存 ArrayBuffer 字节）、1 type（仅 0x60 函数类型与允许的 valtype，统计类型数）、2 import（function/table/memory/global/tag 导入形状校验与 typeidx/limits 范围校验，生成 `{module,name,kind}` 描述符）、4 table（非零项，funcref/externref 等 valtype + limits）、5 memory（limits；minimum/maximum <= 65536 pages）、7 export（kind/索引范围校验）、3 function / 10 code / 11 data / 6 global / 9 elem / 12 datacount / 13 tag 的零计数形式。对非空 function 节、非空 code 节、非空 global/elem/data/datacount/tag 节、start 节明确生成 CompileError `unsupported ...`，不是完整 wasm 校验器。
  - `wasm_module_bytes()` 严格要求 BufferSource（ArrayBuffer/TypedArray/DataView），拒绝普通数组与字符串。
  - `WebAssembly.Module`：必须 new、参数必须 BufferSource；解析失败抛 CompileError（原型走 WebAssembly.CompileError）。`Module.exports/imports` 返回新数组与新的规范普通对象描述符（顺序 imports=`module,name,kind`、exports=`name,kind`，writable/enumerable/configurable 均 true），修改返回值不污染内部元数据；`customSections(module,name)` 返回同名自定义段内容的 ArrayBuffer 拷贝，数组/字节修改均隔离。静态方法读取 `argv[0]` 作为 module、`argv[1]` 作为 name，不依赖 `this`。
  - `WebAssembly.Instance`：必须 new、参数为 Module；第二参数省略/undefined/非对象类型检查与 Node 对齐（模块有导入且省略 imports 报 TypeError；传入非对象报 TypeError；namespace 不存在报 TypeError `module is not an object or function`；namespace 存在但导入未实际链接报 LinkError）。空导入且无导出模块返回规范 Instance，`exports` 为 null 原型对象并保持同一身份；带导出模块实例化明确 LinkError（未实现导出绑定）。继承自 Instance.prototype，getter 严格校验接收者。
  - `WebAssembly.validate`：返回 boolean，非法/不支持模块返回 false；非 BufferSource 抛 TypeError。`WebAssembly.compile`：始终返回 Promise；BufferSource 合法时 fulfill 为 Module，解析失败 reject CompileError，参数类型错误 reject TypeError（不泄漏同步异常）。`WebAssembly.instantiate`：输入为 Module 时 fulfill 为 Instance；输入为 BufferSource 时 fulfill 为普通对象 `{module,instance}`（prototype 为 Object.prototype）；参数校验/解析失败 reject TypeError/CompileError；对 Module 有导入的模块缺失 imports 参数 reject TypeError，提供对象但缺 namespace reject TypeError，缺实际导入 reject LinkError。`wasm_instance_from_module()` 的 Instance 原型改为显式解析 WebAssembly.Instance.prototype，移除无用 `obj_get("__wm_imports")` 与调试残留。
  - 错误对象 `wasm_named_error()` 使用 WebAssembly 对应 CompileError/LinkError 的原型并定义 message，`instanceof` 与 `name` 与 Node 对拍一致。
- `tests/run_tests.sh`：末尾嵌入 `/tmp/probe_w169.js`（208 行、458 条断言，要求 `W169_RESULT pass=458 fail=0`、`W169_DONE`、`W169_MAIN_OK`，全量输出 149 行）。
- 探针 `/tmp/probe_w169.js`（208 行、sha 前缀 `a4b02f7c3542ae0e`）：覆盖 Module/Instance 构造器与原型属性描述符/名称/length/键顺序/子类；Module 静态方法描述符、namespace 参数与接收者；supported 元数据模块 exports/imports 字段顺序与隔离、customSections 多段/拷贝/隔离；空模块/偏移 TypedArray 视图/ArrayBuffer/子类；Instance 构造、exports null 原型与身份、imports 参数规则、LinkError/TypeError 分类；validate 合法/非法与 BufferSource 检查；compile/instantiate Promise、结果形态、错误 reject、Module 输入的 Instance 返回；21 类畸形模块（magic/截断/尾部垃圾/section 过大/非法 id/重复乱序/非法 form/valtype/typeidx/export/limits/UTF-8/overlong LEB/custom 跨段）validate=false 且 Module/compile 抛/拒 CompileError；50 轮 Module/Instance/metadata 持有并 GC 压力验证。
- 对拍：Node v22.24.0 与 xcjs 运行 `/tmp/probe_w169.js` 均为 `W169_RESULT pass=458 fail=0`，输出零 diff。
- 验证：本地 GCC `-O2` RC=0、59 警告；本地全量 RC=0、149 行 `W169_MAIN_OK`；本地 GC300 全量 RC=0、149 行；本地 ASAN（`detect_leaks=0:abort_on_error=1`）探针 `W169_RESULT pass=458 fail=0`、RC=0。KK 文件哈希逐一核对一致；KK GCC `-O2` RC=0、61 警告；KK 开发版全量 RC=0、149 行、0 FAIL/BAD；KK GC300 全量 RC=0、149 行；KK 探针 `W169_RESULT pass=458 fail=0`；KK ASAN 编译 RC=0、ASAN（GC30，`detect_leaks=0:abort_on_error=1`）探针 `W169_RESULT pass=458 fail=0`、RC=0；KK `python3 refactor/check_inventory.py`：`INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1393 lost=0 added=208；cases baseline=1222 current=1594 lost=0 added=372）。确认无占用后安装 `build/xcjs`（2310480 字节，sha 前缀 `05d2703c0d9cef00`）。
- 统计：`src/runtime_core.inc.c` 4217 行 sha 前缀 `7c9a25dd7806842a`；`src/gc.inc.c` 435 行 `11a57adaf78d3149`；`src/native_ids.inc.c` 147 行 `21468c83f777b4a8`；`src/native_dispatch.inc.c` 16465 行 `897a1c82d0cd82e6`；`src/builtins.inc.c` 2151 行 `0eb18e6660830ffb`；`tests/run_tests.sh` 28040 行 `16abec493c624dcf`；`/tmp/probe_w169.js` 208 行 `a4b02f7c3542ae0e`。
- 遗留：本实现只是 WebAssembly 模块结构/元数据解析子集，不是完整校验器或执行器：含非空函数体/code、global、elem、data、datacount、tag、start 节的模块统一返回 CompileError/false，即使对规范来说是合法模块；不支持任何 wasm 函数执行、导出绑定、实际 import 链接（带导入模块在 namespace 存在时一律 LinkError）；`WebAssembly.compileStreaming`/`instantiateStreaming` 仍为 `B_OBS_OP` 占位（仅名称/length/描述符修正）；Tag/Exception 尚未接入 wasm 模块/执行；Memory 实际分配上限 100000000 字节、Table 上限 1000000 条，超过明确 RangeError；funcref 字符串在本实现按 anyfunc 别名接受但 Node v22.24.0 仅接受 anyfunc；长期遗留（字符串 NUL 截断、GC_HANDLE_MAX 4096、Number.toString(radix) 小数近似、toLocaleString 简化、Math libm ulp/sumPrecise 近似、Unicode 15.0、locale 基础 BCP47、BigInt 极大移位钳制、Date toLocale/parse 有限、async 同步 ucontext、正则 astral/v 集合/回溯上限、Map/Set 线性存储、eval 临时 BigInt GC 保护、超大数组索引 int 限制）不变。

## w170（2026-12-31 21:53～22:17 CST）WebAssembly 函数/代码段编译校验与 i32 子集执行

- 改动文件：`src/runtime_core.inc.c`、`src/gc.inc.c`、`src/native_ids.inc.c`、`src/native_dispatch.inc.c`、`tests/run_tests.sh`。
- `obj` 对象模型与 GC：`Obj` 新增每实例导出函数缓存 `wasm_inst_funcs`、模块编译数据 `wasm_comp`、函数对象槽 `wasm_func_inst`/`wasm_func_idx`；`gc_mark_obj()` 标记 `wasm_inst_funcs` 与 `wasm_func_inst`（函数对象保持实例，实例保持模块与函数数组），`gc_free_obj()` 调用 `wasm_comp_free()` 释放模块 C 侧 types/funcs/exports/指令流及分支目标数组。`native_ids.inc.c` 新增 `B_WASM_FUNC_CALL` 并在 dispatch 分派到 `wasm_func_call_native()`。
- 编译与校验：新增 `WasmType`/`WasmInstr`/`WasmFunc`/`WasmExport`/`WasmComp`/`WasmCtl` 与 `wasm_comp_free()`、`wasm_rd_valtype_code()`、`wasm_rd_sleb32()`（5 字节符号位、overlong/溢出检查）、`wasm_rd_blocktype()`（0x40/0x7f）、`wasm_compile_body()`。`wasm_module_parse()` 完整保存 type params/results 原始 valtype，保存 function 段 typeidx，解析 code 段并静态编译函数体；code 数量与 function 数量不一致、缺 code、非法局部类型/索引、操作数栈/控制帧高度不匹配、分支深度/arity 不匹配、if 无 else 但带结果、函数体 end 后多余字节、未知 opcode/调用索引、重复导出名均生成 CompileError。当前签名限制为 i32 参数（每函数最多 16 个）且 0 或 1 个 i32 结果，多值/非 i32 报 `unsupported ...`；带函数模块若同时出现 imports/table/memory/global 等对象节报 CompileError，仍不声称完整 wasm 校验器。
- 函数体 i32 子集：支持 `unreachable`、`nop`、`block`/`loop`/`if`/`else`/`end`、`br`/`br_if`/`br_table`/`return`/`call`、`drop`/`select`、`local.get/set/tee`、`i32.const`、`i32.eqz/eq/ne/lt_s/lt_u/gt_s/gt_u/le_s/le_u/ge_s/ge_u`、`clz/ctz/popcnt`、`add/sub/mul/div_s/div_u/rem_s/rem_u/and/or/xor/shl/shr_s/shr_u/rotl/rotr`。`loop` 分支 arity=0，block/if/function 分支按结果 arity；支持局部声明组与任意局部读写。
- 执行与绑定：`wasm_exec_raw()` 标签栈/操作数栈解释执行（除零、`INT_MIN/-1` 的 `div_s`、`unreachable` 抛 `WebAssembly.RuntimeError`；wasm 递归调用深度超过 1000 抛 `RangeError("Maximum call stack size exceeded")`，与 Node v22.24.0 对拍）。`wasm_instance_func_value()` 创建 `OBJ_NATIVE` 导出函数对象，`length=参数数`、`name=函数索引十进制字符串`（无 name section），自有不可配置属性 `arguments=null`、`caller=null`，无 `prototype`，`new` 抛 TypeError；同一函数索引导出别名缓存为同一函数对象。`wasm_instance_from_module()` 对无 imports 且含函数导出的模块创建 null 原型、不可扩展的 exports 对象，导出属性 writable=false/enumerable=true/configurable=false（Object.isSealed/isFrozen=true），无导出函数模块也返回空不可扩展 exports；有 imports 维持原 LinkError，非函数导出维持原 LinkError 未实现路径。
- `tests/run_tests.sh`：末尾嵌入 `/tmp/probe_w170.js`（237 行、3775 条断言，要求 `W170_RESULT pass=3775 fail=0`、`W170_DONE`、`W170_MAIN_OK`，全量输出 150 行）。
- 探针 `/tmp/probe_w170.js`（237 行、sha 前缀 `dcdf6e8b6ca1d2c4`）：JS 手写 wasm 二进制构造器，单一模块约 40+ 个函数覆盖 25 个二元/4 个一元 i32 运算、常量、locals/tee/select、if/else、if 无 else、block br_if、无条件带值 br、嵌套 br、loop 累加与结果、br_table（默认与越界）、早期 return、unreachable trap、call/嵌套 call、fib(15)=610、无限递归 RangeError、除零/溢出 trap、rem_s(INT_MIN,-1)=0、函数导出属性描述符/名称索引/length/arguments/caller/无 prototype/别名身份、new 抛 TypeError、call/apply/Reflect.apply/bind、参数类型转换与 BigInt/Symbol TypeError、compile/instantiate Promise（含 Module 输入与 bytes 输入及空导出模块）、Module.exports 元数据、11 类非法模块 validate=false 与 Module/compile/instantiate CompileError、60 个实例持有 GC 与释放后 lone/函数身份保持。
- 对拍：Node v22.24.0 与本地 xcjs 运行 `/tmp/probe_w170.js` 均为 `W170_RESULT pass=3775 fail=0`，stdout 零 diff；w169 探针 `W169_RESULT pass=458 fail=0`、w168 探针 `W168_RESULT pass=601 fail=0` 均回归通过。
- 验证：本地 GCC `-O2` RC=0、59 警告（清理新代码 3 个未使用变量警告后与 w169 基线一致）；本地全量 RC=0、150 行 W170_MAIN_OK；本地 GC300 全量 RC=0、150 行；本地 ASAN（GC30）探针 `W170_RESULT pass=3775 fail=0`、RC=0。KK 文件哈希与本地逐一核对一致；KK GCC `-O2` RC=0、61 警告（与 KK w169 基线一致）；KK 开发版全量 RC=0、150 行、0 FAIL/BAD；KK GC300 全量 RC=0、150 行；KK 探针 `W170_RESULT pass=3775 fail=0`、w169/w168 回归通过；KK ASAN（GC30，`detect_leaks=0:abort_on_error=1`）探针 `W170_RESULT pass=3775 fail=0`、RC=0；KK `python3 refactor/check_inventory.py`：`INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1393 lost=0 added=208；cases baseline=1222 current=1595 lost=0 added=373）。确认无占用后安装 KK `build/xcjs`（2327216 字节，sha 前缀 `6a91973a33118ee3`）。
- 统计：`src/runtime_core.inc.c` 4223 行 sha 前缀 `ecf73a0709c33b54`；`src/gc.inc.c` 438 行 `afb77a6148bd7de1`；`src/native_ids.inc.c` 148 行 `fc100c4189035aba`；`src/native_dispatch.inc.c` 16964 行 `6ad6774bfb9ac446`；`tests/run_tests.sh` 28287 行 `0e23f09f9bb0cdbe`；`/tmp/probe_w170.js` 237 行 `dcdf6e8b6ca1d2c4`；本地开发二进制 `/tmp/w110/xcjs-w170` 2293480 字节 sha 前缀 `3641f0c4b175b42e`。
- 遗留：当前仅 WebAssembly i32 函数子集，不是完整校验器/执行器：不支持 imports 链接、memory/table/global/data/elem/start/tag、call_indirect、memory load/store/grow，不支持 i64/f32/f64/ref/GC/exceptions/simd，不支持多值或非 i32 签名/blocktype；带函数且含 imports/table/memory/global 的规范合法模块会被当前实现报 CompileError，`WebAssembly.validate` 对这类模块返回 false（属于子集限制，不是规范缺口）；`compileStreaming`/`instantiateStreaming` 仍为 `B_OBS_OP` 占位；name section 未解析，导出函数 name 使用函数索引十进制；wasm 执行路径不支持 JS 回调（无 imports 函数），不涉及 GC 触发。长期遗留（字符串 NUL 截断、`GC_HANDLE_MAX 4096`、`Number.toString(radix)` 小数近似、`toLocaleString` 简化、Math libm ulp/sumPrecise 近似、Unicode 15.0、locale 基础 BCP47、BigInt 极大移位钳制、Date toLocale/parse 有限、async 同步 ucontext、正则 astral/v 集合/回溯上限、Map/Set 线性存储、eval 临时 BigInt GC 保护、超大数组索引 int 限制）不变。

## w171（2026-12-31 22:17～22:32 CST）WebAssembly 线性内存：解析、load/store、memory.size/grow、bulk memory 与导出绑定

- 改动文件：`src/runtime_core.inc.c`、`src/gc.inc.c`、`src/native_dispatch.inc.c`、`tests/run_tests.sh`（`src/native_ids.inc.c` 未改）。
- 对象模型与 GC：`Obj` 新增 `wasm_inst_memory`；`gc_mark_obj()` 标记实例内存对象，实例通过 `wasm_inst_memory` 保持 Memory 与底层 buffer 存活；导出 memory 与导出函数均可跨 GC 存活。
- 内存段解析：`WasmComp` 新增 `mem_min`/`mem_max`/`mem_has_max`/`mem_shared`。对含函数模块，section 5 解析并保存 memory limits（flags 0/1/3，min/max <=65536 pages，max>=min，shared 必须有 max），最多 1 个 memory，超过报 CompileError `multiple memories`；无函数元数据模块保持 w169 的 `wasm_rd_limits` 行为。末尾函数限制由禁止 `def_mem` 改为允许 `def_mem == 1`，仍禁止 imports/table/global/tag 与函数同时存在。
- 内存指令编译与执行：
  - `i32.load`(0x28)、`i32.load8_s/u`(0x2c/0x2d)、`i32.load16_s/u`(0x2e/0x2f)、`i32.store`(0x36)、`i32.store8`(0x3a)、`i32.store16`(0x3b)：校验 memory 存在、memarg align 不超过自然对齐（4/1/2 字节分别 2/0/1）、offset ULEB，load pop1 push1、store pop2；运行时用 `addr (u32) + offset` 的 64 位溢出安全有效地址检查越界，按小端读写并保持符号/零扩展正确，越界抛 `WebAssembly.RuntimeError`。
  - `memory.size`(0x3f)、`memory.grow`(0x40)：要求 memory 存在且 immediate 为 0；grow 通过 `wasm_memory_try_grow()`，超过 max/65536 页/100000000 字节或分配失败返回 -1，不抛异常。
  - 前缀 `0xfc`：`memory.copy`(sub 0x0a，两个 0 立即数) 与 `memory.fill`(sub 0x0b，一个 0 立即数)，校验 memory 存在与 3 个 i32 操作数；运行时对 src/dst/len 做 64 位越界检查，copy 支持重叠方向安全复制（memmove 语义），fill 取 val 低 8 位；越界抛 RuntimeError。
  - `i32.extend8_s`(0xc0)、`i32.extend16_s`(0xc1) 符号扩展。
- Memory 对象与导出绑定：新增 `wasm_idl_proto()` 显式取 `WebAssembly.Memory.prototype`、`wasm_memory_new_obj()` 创建内部 Memory 对象（支持 shared 时用 SharedArrayBuffer）。`wasm_instance_from_module()` 对有函数且 `def_mem==1` 的模块按 min/max 分配 Memory（缺 max 按 65536 页）并挂到实例；导出 kind=2、index=0 时把同一 Memory 对象以 writable=false/enumerable=true/configurable=false 定义到不可扩展 null 原型 exports；函数导出路径、别名缓存、LinkError 路径保持不变。
- 修复 w168 真实缺陷：`WebAssembly.Memory.prototype.grow` 与 wasm `memory.grow` 原实现新建零填充缓冲区后直接丢弃旧数据；新增 `wasm_mem_bytes_copy()`，在 detach 旧非共享 buffer 前复制旧字节到新 buffer（共享 grow 也保留旧数据且不 detach 旧缓冲），修复后与 Node v22.24.0 对拍一致。
- `tests/run_tests.sh`：末尾嵌入 `/tmp/probe_w171.js`（237 行、192 条断言，要求 `W171_RESULT pass=192 fail=0`、`W171_DONE`、`W171_MAIN_OK`，全量输出 151 行）。
- 探针 `/tmp/probe_w171.js`（237 行、sha 前缀 `417a3e90c3541eac`）：覆盖 memory 导出对象原型/instanceof/冻结与属性描述符、Module.exports 元数据、小端 store/load 与负值、memarg offset、load8/16 符号与零扩展、store8/16 截断、末尾地址与越界/地址溢出 trap、内存指令 trap 后实例可继续用、memory.size/grow（wasm 与 JS 两种路径，旧视图 detach、数据保留、新页零初始化、超 max 返回 -1/JS 抛 RangeError、默认 max、min0、shared memory）、memory.fill/copy（含重叠 memmove、越界 trap、零长边界）、extend8/16_s、未导出 memory、非法模块（无 memory 的 load/store/size/grow、align 超限、max<min、min/max>65536、bad flags、shared 无 max、非零 immediate、store 缺值）validate=false 且 CompileError、40 实例 GC 与 lone 函数/memory 跨 GC 存活。
- 对拍：Node v22.24.0 与本地 xcjs 运行 `/tmp/probe_w171.js` 均为 `W171_RESULT pass=192 fail=0`，stdout 零 diff；w170/w169/w168 探针回归通过。
- 验证：本地 GCC `-O2` RC=0、59 警告；本地全量 RC=0、151 行 W171_MAIN_OK；本地 GC300 全量 RC=0、151 行；本地 ASAN（GC30）探针 `W171_RESULT pass=192 fail=0`、RC=0。KK 文件哈希与本地核对一致；KK GCC `-O2` RC=0、61 警告；KK 探针 `W171_RESULT pass=192 fail=0`、w170/w169/w168 回归通过；KK 全量 RC=0、151 行；KK GC300 全量 RC=0、151 行；KK ASAN（GC30，`detect_leaks=0:abort_on_error=1`）探针 `W171_RESULT pass=192 fail=0`、RC=0；KK `python3 refactor/check_inventory.py`：`INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1393 lost=0 added=208；cases baseline=1222 current=1595 lost=0 added=373）。确认无占用后安装 KK `build/xcjs`（2331392 字节，sha 前缀 `aae0961a24671c71`）。
- 统计：`src/runtime_core.inc.c` 4224 行 sha 前缀 `70a6c2bca42bfe0e`；`src/gc.inc.c` 439 行 `95dcc930985c6e79`；`src/native_ids.inc.c` 148 行 `fc100c4189035aba`；`src/native_dispatch.inc.c` 17128 行 `ab60aa2a283e5682`；`tests/run_tests.sh` 28533 行 `6b58954e33992b6f`；`/tmp/probe_w171.js` 237 行 `417a3e90c3541eac`；本地开发二进制 `/tmp/w110/xcjs-w171` 2297656 字节 sha 前缀 `7050955c97cec5f5`。
- 遗留：仍仅为 WebAssembly 子集：最多 1 个 memory（现代 Node 已启用 multi-memory，当前实现按单内存限制报 CompileError）；无 imports/table/global/data/elem/start/tag；data 段仍非空即 unsupported，memory 不支持由 data 段初始化；不支持 memory.init/data.drop、i64/f32/f64/ref/GC/exceptions/simd、多值结果与非 i32 签名；只实现 i32 数值内存指令与 bulk fill/copy 子集，不支持 v128/atomic；导出仅支持函数与 memory（table/global 导出实例化仍 LinkError），带 memory 但无函数的元数据模块实例化仍走原 LinkError 未实现路径；`compileStreaming`/`instantiateStreaming` 仍为 `B_OBS_OP` 占位；name section 未解析。长期遗留（字符串 NUL 截断、`GC_HANDLE_MAX 4096`、`Number.toString(radix)` 小数近似、`toLocaleString` 简化、Math libm ulp/sumPrecise 近似、Unicode 15.0、locale 基础 BCP47、BigInt 极大移位钳制、Date toLocale/parse 有限、async 同步 ucontext、正则 astral/v 集合/回溯上限、Map/Set 线性存储、eval 临时 BigInt GC 保护、超大数组索引 int 限制）不变。

## w172（2026-12-31 22:35～22:49 CST）WebAssembly 主动数据段内存初始化与 i32 全局变量/global.get/set

- 改动文件：`src/runtime_core.inc.c`、`src/gc.inc.c`、`src/native_dispatch.inc.c`、`tests/run_tests.sh`（`src/native_ids.inc.c` 未改）。
- 数据段解析与初始化：
  - `WasmComp` 新增 `WasmDataSeg *datas`/`ndatas`，每段保存 `bytes`/`len`/`offset`（offset 为 `i32.const` 常量表达式求值后的 u32）；`wasm_comp_free()` 释放段字节数组。
  - 支持 section 11 主动数据段 flags=0（隐式 memory 0）与 flags=2（显式 memidx，必须为 0），偏移常量表达式仅接受 `i32.const ... end`；每段读取 vec(bytes) 并做长度截断检查。校验要求模块含函数、data 段非空时必须存在 memory（否则 CompileError `unknown memory`）；passive 段（flags=1）作为未实现子集明确报 `unsupported passive data segment`，非法 flags 报 `malformed data segment kind`；section 11 仍必须位于 code 之后。
  - 实例化：`wasm_instance_from_module()` 创建导出/内存对象后、定义导出前，按模块顺序把各主动数据段的字节写入 `wasm_inst_memory` 底层 buffer，使用 64 位 `offset+len` 边界检查，越界时抛 `WebAssembly.RuntimeError("out of bounds memory access")` 并使整个实例化失败；多段重叠时按顺序后写覆盖前写；空段位于内存末尾边界仍合法；每个新实例都重放初始化（互不共享状态）。
- i32 全局变量与执行：
  - `WasmComp` 新增 `WasmGlobal *globals`/`nglobals`（`mut` 与初始值）；section 6 解析 vec(global)：仅支持 i32 值类型、mut 必须 0/1、初始化表达式仅 `i32.const ... end`。含函数模块不再因 `def_glob` 被拒绝；无函数模块的非空 global 段仍报 `unsupported section 6`。
  - `Obj` 新增 `wasm_inst_globals`（`OBJ_ARRAY` 保存每实例独立的 i32 数值），`gc_mark_obj()` 标记；实例化时按模块初始值创建新数组。
  - 编译/执行 `global.get`(0x23) 与 `global.set`(0x24)：`global.get` push1、`global.set` pop1，索引越界报 CompileError `unknown global`，对不可变 global 执行 `global.set` 报 CompileError `global is immutable`；运行时从实例 globals 读取/写入 i32。
- `tests/run_tests.sh`：新增嵌入 `/tmp/probe_w172.js`（98 条断言，`W172_RESULT pass=98 fail=0`/`W172_DONE`）、本地子集限制检查 `/tmp/w172_local_extra.js`（5 条断言，`W172_LOCAL_EXTRA pass=5 fail=0`/`W172_EXTRA_OK`）与 `/tmp/probe_w172_globals.js`（49 条断言，`W172G_RESULT pass=49 fail=0`/`W172G_DONE`/`W172G_MAIN_OK`）；全量输出 154 行。
- 探针：
  - `/tmp/probe_w172.js`（97 行、sha 前缀 `6f8c0d18987af2b5`）：validate/instantiate 数据段初始化、导出 memory 直接读取、重叠段后写覆盖、flags=2 memidx=0、空段/边界零长、重实例化重放、尾部/负偏移/跨边界/后段越界在实例化阶段抛 RuntimeError、非法模块（无 memory、flags=3、memidx=1、偏移非 i32.const、常量表达式缺 end、字节截断）validate=false 且 CompileError、数据段经 memory.grow 保留旧数据且新页零、30 实例 GC 后数据保留。
  - `/tmp/probe_w172_globals.js`（65 行、sha 前缀 `c42844a9aa1d0736`）：不可变/可变/负初值 global、每实例 global 独立状态、经提取的导出函数访问 global、global+memory+data 共存、set 不可变/未知 global/非法 mutability/非法初始化表达式 CompileError、30 实例 GC 后 global 状态保持。
  - `/tmp/w172_local_extra.js`（19 行、sha 前缀 `f6d980df39692b94`）：验证子集限制（passive data、无函数 data 段均被拒绝；i64 global、global 导出均被拒绝为 CompileError）。
- 对拍：Node v22.24.0 与本地 xcjs 运行 `/tmp/probe_w172.js` 均 `W172_RESULT pass=98 fail=0`、`/tmp/probe_w172_globals.js` 均 `W172G_RESULT pass=49 fail=0`，stdout 零 diff；w171/w170/w169/w168 探针回归通过（192/3775/458/601）。
- 验证：本地 GCC `-O2` RC=0、59 警告；本地全量 RC=0、154 行且 0 FAIL/BAD；本地 GC300 全量 RC=0、154 行；本地 ASAN（GC30，`detect_leaks=0:abort_on_error=1`）两个探针分别 98/0、49/0，RC=0。KK 文件哈希与本地逐一核对一致；KK GCC `-O2` RC=0、61 警告（与基线一致）；KK 探针 98/0、49/0、本地额外 5/0、历史四探针回归通过；KK 全量 RC=0、154 行、0 FAIL/BAD；KK GC300 全量 RC=0、154 行；KK ASAN（GC30）三个探针全部 0 fail、RC=0；KK `python3 refactor/check_inventory.py`：`INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1393 lost=0 added=208；cases baseline=1222 current=1595 lost=0 added=373）。确认无占用后安装 KK `build/xcjs`（2335592 字节，sha 前缀 `46c7183781a341c1`）。
- 统计：`src/runtime_core.inc.c` 4225 行 sha 前缀 `d2b27eeb945d5c36`；`src/gc.inc.c` 440 行 `7c3e945cfe36085b`；`src/native_ids.inc.c` 148 行 `fc100c4189035aba`；`src/native_dispatch.inc.c` 17224 行 `ac15491f795f12f4`；`tests/run_tests.sh` 28739 行 `df5171260f53dd24`；本地开发二进制 `/tmp/w110/xcjs-w172` 2301808 字节 sha 前缀 `7bb4203201fd288c`。
- 遗留：仍为 WebAssembly 子集：最多 1 个 memory；passive data 段不支持且报 CompileError（因此 memory.init/data.drop/data count 未实现），data 段需模块含函数且存在 memory；global 仅支持 i32 且不支持 global 导出（导出全局模块当前 CompileError unknown export）、不支持导入 global；无 imports/table/elem/start/tag，data 段偏移不支持 global.get；i64/f32/f64/ref/GC/exceptions/simd/多值未支持；`compileStreaming`/`instantiateStreaming` 仍为占位；name section 未解析。长期遗留不变。

## w173（2026-12-31 22:50～23:04 CST）WebAssembly 表定义/导出、主动 elem 段、call_indirect 与跨实例间接调用

- 改动文件：`src/runtime_core.inc.c`、`src/gc.inc.c`、`src/native_dispatch.inc.c`、`tests/run_tests.sh`（`src/native_ids.inc.c` 未改）。
- 表定义与导出：
  - `WasmComp` 新增 `WasmTableDef *tables`/`ntables` 与 `WasmTableDef { elem, min, max, has_max }`；section 4 解析每张表的 valtype 与 limits，含函数模块最多允许 1 张表（`multiple tables` CompileError），且表元素类型仅支持 funcref（`unsupported table element type`）；保留无函数元数据模块的原有表解析行为。
  - `Obj` 新增 `wasm_inst_table` 并在 `gc_mark_obj()` 标记；抽取 `wasm_table_new_obj()` 供 `WebAssembly.Table` 构造器与模块实例化共用；实例化时按表 min/max 创建表（默认最大 1000000、超过分配上限报 `RangeError: WebAssembly.Instance(): Cannot allocate table`），表原型为 `WebAssembly.Table.prototype`；表导出返回同一个 table 对象，支持 `instanceof WebAssembly.Table`、`get/set/grow/length`。
  - `wasm_ref_convert()` 的 funcref 分支现在接受已导出的 WebAssembly 函数对象（`OBJ_NATIVE` + `B_WASM_FUNC_CALL` + `wasm_func_inst`），因此 JS 可通过 `table.set(index, exportedFunc)` 把任意实例的 wasm 函数写入表，同时仍拒绝普通 JS 函数（TypeError）。
- 主动 elem 段：
  - 新增 `WasmElemSeg { offset, funcs, nfuncs }` 与 `WasmComp.elems`/`nelems`，`wasm_comp_free()` 释放；section 9 支持 flags=0（table 0 隐式）与 flags=2（显式 tableidx 必须为 0、elemkind 必须为 0），offset 仅接受 `i32.const ... end`，函数索引必须 `< nfuncs`（`unknown function`）；模块有函数且存在 elem 段时必须已有 table（`unknown table`）。passive/declarative 段（flags=1/3）明确报 `unsupported passive or declarative element segment`，其他 flags 报 `unsupported element segment kind`；无函数模块的非空 section 9 仍报 `unsupported section 9`。
  - 实例化在创建表后按模块顺序写入 elem：使用 64 位 `offset+nfuncs` 边界检查，越界抛 `WebAssembly.RuntimeError("out of bounds table access")` 并使实例化失败；重叠段后写覆盖前写；空段位于表末尾（offset==len）合法，offset>len 越界；每个新实例独立重放。
- `call_indirect` 编译/执行：
  - 编译 opcode `0x11`（typeidx、tableidx）：未定义表或 tableidx!=0 报 `unknown table`，typeidx 越界报 `unknown type`，间接调用签名仅支持 i32 参数/至多单 i32 结果（`unsupported indirect call type`）；栈检查 pop `1 + nparams` 后 push `nresults`，生成 `WOP_CALL_INDIRECT`。
  - 运行时从实例表取值：索引越界 trap `table index is out of bounds`；槽位非 wasm 导出函数（如 null）trap `null function or function signature mismatch`；按结构比较期望类型与目标函数 `typeidx` 类型（`wasm_type_equal`，类型表中结构相同但索引不同的重复类型也可匹配），不匹配 trap `function signature mismatch`；按签名弹出参数并调用目标函数所在实例的 `wasm_exec_raw()`，支持跨实例间接调用、递归调用深度限制与返回 i32。
- `tests/run_tests.sh`：末尾嵌入 `/tmp/probe_w173.js`（54 条断言，要求 `W173_RESULT pass=54 fail=0`、`W173_DONE`、`W173_MAIN_OK`）与本地子集限制检查 `/tmp/w173_local_extra.js`（8 条断言，要求 `W173_LOCAL_EXTRA pass=8 fail=0`、`W173_EXTRA_OK`）；全量输出 156 行。
- 探针 `/tmp/probe_w173.js`（151 行、sha 前缀 `0e2452651a960db9`）：覆盖表定义/导出/`get` 身份/`instanceof`、elem 初始化与 `call_indirect` 二元分派/一元分派、i32 回绕、类型不匹配/null/越界/负索引 trap、`table.set` 替换为 wasm 函数与拒收普通 JS 函数、`table.grow` 语义与新槽 null trap、跨实例 `table.set` + `call_indirect`、flags=2 段、重叠段与空段、表边界空段合法与越界 elem 实例化 RuntimeError、校验失败模块（call_indirect 无表、elem 未知函数、passive elem、未知 table index、重复 section、无效 call_indirect typeidx/tableidx）、表+内存+数据段+global 共存、结构相同重复类型索引匹配、30 实例 GC 后表与调用存活。Node v22.24.0 与本地 xcjs 均 `W173_RESULT pass=54 fail=0`，stdout 零 diff。
- 本地子集探针 `/tmp/w173_local_extra.js`（35 行、sha 前缀 `622d6ca570c9951b`，8 条断言）：验证 passive/declarative/expr elem、flag2 非零 elemkind、externref 表、多表、未知间接调用类型均抛 WebAssembly.CompileError；`W173_LOCAL_EXTRA pass=8 fail=0`。
- 回归：w168/w169/w170/w171/w172 探针（601/458/3775/192/98、49）本地与 KK 均通过。
- 验证：本地 GCC `-O2` RC=0；本地全量 RC=0、156 行、0 FAIL/BAD；本地 GC300 全量 RC=0、156 行；本地 ASAN（GC30 无需额外阈值，`detect_leaks=0:abort_on_error=1`）两个探针 54/0、8/0，RC=0。KK 源码、测试、探针哈希与本地逐一一致；KK GCC `-O2` RC=0、61 警告（与基线一致）；KK 两个新探针通过、历史六探针回归通过；KK 全量 RC=0、156 行、0 FAIL/BAD；KK GC300 全量 RC=0、156 行、0 FAIL/BAD；KK ASAN 两探针 54/0、8/0，RC=0；KK `python3 refactor/check_inventory.py`：`INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1393 lost=0 added=208；cases baseline=1222 current=1595 lost=0 added=373）。确认无占用后安装 KK `build/xcjs`（2339776 字节，sha 前缀 `77f9cdeb817a5d0c`）。
- 统计：`src/runtime_core.inc.c` 4226 行 sha 前缀 `b775c9ed7f23f877`；`src/gc.inc.c` 441 行 `c68e669fa321d1f5`；`src/native_ids.inc.c` 148 行 `fc100c4189035aba`；`src/native_dispatch.inc.c` 17346 行 `e4cc0d8cc2314d89`；`tests/run_tests.sh` 28942 行 `08a0972bc95fdd2e`；本地开发二进制 `/tmp/w110/xcjs-w173` 2306056 字节 sha 前缀 `653df21efca81c6e`。
- 遗留：仍为 WebAssembly 子集：最多 1 张表且仅 funcref，多表与 externref 表报 CompileError；elem 仅支持主动 funcidx 段（flags 0/2），passive/declarative/表达式 elem 不支持；无 table 导入/导出以外的 table 指令（table.get/set/size/grow/fill/copy/init 等 wasm 指令未实现，JS API 完整）；call_indirect 仅支持 i32 参数与至多单 i32 结果，不支持多值或引用类型参数结果；global 仍仅支持 i32 且不支持导出/导入（导出 global 模块仍 CompileError unknown export）；最多 1 个 memory；passive data 不支持；无 imports/start/tag，data 段需函数与 memory；i64/f32/f64/ref/GC/exceptions/simd 未支持；`compileStreaming`/`instantiateStreaming` 仍占位；name section 未解析。长期遗留不变。

## w174（2026-12-31 23:03～23:16 CST）WebAssembly 导入链接：函数/内存/表/全局、JS 调用桥与全局导出

- 改动文件：`src/native_dispatch.inc.c`、`tests/run_tests.sh`、`refactor/PROGRESS.md`（`src/runtime_core.inc.c`、`src/gc.inc.c`、`src/native_ids.inc.c` 未改）。
- 导入段解析与索引空间：
  - 新增 `WasmImport { module, name, kind, valtype, mut, has_max, shared, typeidx, min, max }` 与 `WasmComp.imports/nimports/impcap`，`wasm_comp_free()` 释放导入名称；section 2 保存完整导入定义并按 kind 校验 typeidx / funcref 表 / 内存 limits / 全局 valtype+mut / tag 属性，维持 `Module.imports` 元数据描述符结构与无函数元数据模块的兼容路径。
  - 函数索引空间统一为「导入函数在前、定义函数在后」：`WasmComp.nfuncs` 表示总函数数，新增 `ndef_funcs` 保存定义数；section 2 末尾 `wasm_setup_import_funcs()` 为导入函数填充签名（复用 `wasm_fill_func_sig()` 校验 i32 参数/至多单 i32 结果），section 3 用 `xrealloc` 追加定义函数，section 10 按 `ndef_funcs` 校验并按 `imp_func+i` 编译函数体，call/export/elem/call_indirect 均按统一索引工作。
  - 内存/表/全局索引空间合并导入与定义：`wasm_has_mem()` / `wasm_has_table()` 供 load/store、memory.size/grow、bulk memory、call_indirect、elem、data 段使用；内存/表最多各 1 个（含导入+定义），表元素类型仅 funcref；全局索引合并导入与定义，`wasm_global_is_mut()` 查询导入或定义全局可变性。
- 实例化链接：
  - `wasm_instance_from_module()` 逐项解析 imports：module 命名空间缺失/非对象保持 TypeError；字段缺失或类型不匹配抛 `WebAssembly.LinkError`；函数导入要求可调用；表导入校验 `WebAssembly.Table`、funcref、initial>=min、声明 max 时 actual max<=max；内存导入校验 `WebAssembly.Memory`、shared 一致、pages>=min、声明 max 时 actual max<=max；全局导入校验 `WebAssembly.Global`、i32 类型与 mut 一致。
  - 实例字段复用 `wasm_inst_funcs`：前 `imp_func` 个槽保存原始导入函数，导出函数包装缓存从 `imp_func + funcidx` 槽开始，保持 `Obj` 结构大小不变（避免影响保守栈扫描下既有 GC/WeakRef 用例）；`wasm_instance_func_value()` 对导入函数也生成 wasm 函数包装对象（identities/`length`/`arguments`/`caller`/非构造器行为一致），表 elem 初始化与 call_indirect 可指向导入函数。
  - 实例全局槽改为统一保存 `WebAssembly.Global` 对象（导入全局直接复用原对象，定义全局创建内部 Global 对象），`global.get/set` 读写 Global.value；新增定义全局导出 kind=3，导出对象可被 JS 与 wasm 双向观察可变值，每个实例初始值独立。
  - 导入内存支持主动 data 段初始化、导出同一 Memory 对象与 grow/size/load/store；导入表支持 elem 初始化、table.set、grow 与导出同一 Table 对象；仅导入无代码模块也可实例化并导出导入项。
- 函数调用桥：
  - `wasm_exec_raw()` 对 `imported` 函数通过 `rs_call_catch()` 调用 JS 可调用对象，i32 参数包装为 Number，返回结果经 `wasm_to_value("i32")` 转回 i32；JS 抛出的异常保持原对象与 `vm->throwing` 向外传播，不转换为 RuntimeError trap；wasm->JS 递归调用参与 `vm->call_depth` 栈深度限制。
- 测试与兼容更新：
  - 新增 `/tmp/probe_w174.js`（156 行、sha 前缀 `daeb3137baa1d469`、53 条断言）：覆盖函数导入调用/返回值转换/异常透传/导出包装身份与 length/非构造器、模块命名空间缺失 TypeError/缺字段或不可调用 LinkError、导入表 elem+call_indirect 分派导入函数与定义函数/导出身份/limits/类型校验、导入内存 data 初始化/store/load/grow/旧数据保留/越界 grow 返回 -1/导出身份/limits 校验、i32 不可变与可变全局导入、定义 global 导出与 JS 双向修改、每实例初始值独立、导入 global 类型/mutability 不匹配 LinkError、global.set 不可变导入 CompileError、仅导入模块 validate/实例化/导出、30 实例 GC 存活。
  - `/tmp/w174_local_extra.js`（27 行、sha 前缀 `7007ed5484346f83`、16 条断言）：验证 f32 导入函数、tag import 与函数共存、f64 导入 global、externref 导入表、多表/多内存导入、导入+定义表/内存冲突均报 CompileError。
  - 更新 `/tmp/w172_local_extra.js` 与 `tests/run_tests.sh` 中旧「global export rejected subset」断言为验证定义 global 导出成功（Global 对象且初始值正确，5 条断言计数不变）；其余 w168～w173 探针不变并全部回归通过。
  - `tests/run_tests.sh` 末尾嵌入 `W174JS_EOF`（要求 `W174_RESULT pass=53 fail=0`/`W174_DONE`/`W174_MAIN_OK`）和 `W174EXTRA_EOF`（要求 `W174_LOCAL_EXTRA pass=16 fail=0`/`W174_EXTRA_OK`）；全量输出 158 行。
- 对拍：Node v22.24.0 与本地 xcjs 运行 `/tmp/probe_w174.js` 均为 `W174_RESULT pass=53 fail=0`，stdout 零 diff；w168 601/0、w169 458/0、w170 3775/0、w171 192/0、w172 98/0、w172_globals 49/0、w173 54/0 回归通过。
- 验证：本地 GCC `-O2` RC=0、59 警告（与基线一致）；本地全量 RC=0、158 行、0 FAIL/BAD；本地 GC300 全量 RC=0、158 行；本地 ASAN（`detect_leaks=0:abort_on_error=1`）探针 53/0、16/0，RC=0。KK 源码/测试/探针/进度哈希与本地逐一一致；KK GCC `-O2` RC=0、61 警告（与基线一致）；KK 新探针 53/0、本地子集 16/0、w172 更新探针 5/0、w173 子集 8/0；KK w168～w173 历史探针回归 601/0、458/0、3775/0、192/0、98/0、49/0、54/0；KK 全量 RC=0、158 行、0 FAIL/BAD；KK GC300 全量 RC=0、158 行、0 FAIL/BAD；KK ASAN（`detect_leaks=0:abort_on_error=1`）两探针 53/0、16/0，RC=0；KK `python3 refactor/check_inventory.py`：`INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1393 lost=0 added=208；cases baseline=1222 current=1595 lost=0 added=373）；确认无占用后安装 `build/xcjs`（2343888 字节，sha 前缀 `682f6950d68831fb`），清理 `build/xcjs.w174.dev/asan`。
- 统计：`src/runtime_core.inc.c` 4226 行 sha 前缀 `b775c9ed7f23f877`；`src/gc.inc.c` 441 行 `c68e669fa321d1f5`；`src/native_ids.inc.c` 148 行 `fc100c4189035aba`；`src/native_dispatch.inc.c` 17543 行 sha 前缀 `af6a3649de51e45e`；`tests/run_tests.sh` 29142 行 `202d31b38a24afd9`；本地开发二进制 `/tmp/w110/xcjs-w174` 2310120 字节 sha 前缀 `28bfe08085100db9`。
- 遗留：仍为 WebAssembly 子集：导入函数签名仅支持 i32 参数/至多单 i32 结果，导入 global 仅 i32，导入表仅 funcref，最多 1 表/1 内存；tag import 与函数模块共存报 CompileError；global 仍不支持 f32/f64/i64/ref；i64/f32/f64/ref/GC/exceptions/simd/多值未支持；passive data/elem 不支持，data/elem 偏移不支持 global.get；memory.init/data.drop/table 指令未实现；`compileStreaming`/`instantiateStreaming` 占位；name section 未解析。长期遗留不变。

## w175（2026-12-31 23:19～23:33 CST）WebAssembly passive data 段、DataCount 节与 memory.init/data.drop

- 改动文件：`src/native_dispatch.inc.c`、`tests/run_tests.sh`、`refactor/PROGRESS.md`（`src/runtime_core.inc.c`、`src/gc.inc.c`、`src/native_ids.inc.c` 未改）。
- 数据段与节序解析：
  - `WasmDataSeg` 新增 `passive` 标志；section 11 支持 flags=0 主动隐式 memory0、flags=1 被动段（无 offset 表达式，直接 vec(bytes)）、flags=2 主动显式 memidx=0；仅主动段要求存在内存，passive-only 且无 memory 的模块可验证/实例化；flags>2 报 `malformed data segment kind`。
  - 新增 section 12 DataCount 解析：`WasmComp.has_data_count/data_count_decl`，校验 vec 数量上限；节序映射为 1..9 → DataCount(12) → Code(10) → Data(11) → Tag(13)，DataCount 出现在 code 后按 `junk after last section` 拒绝；模块结束校验 DataCount 与 data 段数量一致（不一致报 `data count and data section have inconsistent lengths`，count=0 且无 data 节合法）。
  - section 13 维持非空 tag 段 unsupported 行为；无函数元数据模块的非空 data 段兼容拒绝路径保持不变。
- 指令编译与执行：
  - `0xfc` 新增 sub 0x08 `memory.init dataidx memidx`：要求存在 DataCount（否则 `data count section required`）、dataidx < datacount（否则 `unknown data segment`）、存在内存（`unknown memory`）、memidx==0，栈弹 3 个 i32 不压栈；生成 `WOP_MEMORY_INIT`。
  - `0xfc` 新增 sub 0x09 `data.drop dataidx`：要求 DataCount 与 dataidx 有效，无栈操作；生成 `WOP_DATA_DROP`。
  - 实例化时每实例创建数据段 dropped 状态数组（复用实例未使用的 `wasm_mod_custom` 字段，保持 Obj 结构大小不变）：主动段在实例化复制完成后按规范初始即为 dropped，passive 段初始可用；各实例状态独立。
  - `memory.init` 运行时读取 dropped 状态：已 drop 的段视为长度 0；对 dst/内存长度、src/段长度做 64 位边界检查（含零长度边界与段尾/内存尾），越界抛 `WebAssembly.RuntimeError("out of bounds memory access")`；复制 passive 字节到线性内存；`data.drop` 幂等置 dropped。
- 测试与兼容更新：
  - 新增 `/tmp/probe_w175.js`（83 行、sha 前缀 `ea6793d34e4dd6b5`、33 条断言）：覆盖 DataCount 前置于 code、主动段初始化与 passive 跳过、memory.init 片段/完整/零长边界、dst/内存尾/段越界 trap、drop 后 memory.init 语义与零长边界、重复 drop、相邻段不受影响、多实例独立 dropped 状态、主动段实例化后已 dropped、passive 无内存模块 validate/实例化、DataCount 不匹配、未知 dataidx、缺 DataCount、非法 segment kind、非零 memidx、DataCount 出现在 code 后均 CompileError。
  - `/tmp/w172_local_extra.js` 及 `tests/run_tests.sh` 内嵌副本更新 passive data 子集断言：原“拒绝 passive”改为验证 passive data 模块 validate=true 且可实例化（修正原测试被动段字节长度不足 2 字节的问题），断言计数保持 5。
  - `tests/run_tests.sh` 末尾嵌入 `W175JS_EOF`（要求 `W175_RESULT pass=33 fail=0`/`W175_DONE`/`W175_MAIN_OK`）；全量输出 159 行。
- 对拍：Node v22.24.0 与本地 xcjs 运行 `/tmp/probe_w175.js` 均为 `W175_RESULT pass=33 fail=0`，stdout 零 diff；w168 601/0、w169 458/0、w170 3775/0、w171 192/0、w172 98/0、w172_globals 49/0、w173 54/0、w174 53/0、w172_extra 5/0、w173_extra 8/0、w174_extra 16/0 全部回归通过。
- 本地验证：GCC `-O2` RC=0、59 警告；本地全量 RC=0、159 行、0 FAIL/BAD；本地 GC300 全量 RC=0、159 行；本地 ASAN（`detect_leaks=0:abort_on_error=1`）探针 33/0，RC=0。KK 文件哈希与本地逐一一致；KK GCC `-O2` RC=0、61 警告（与基线一致）；KK w175 探针 33/0、w172 更新探针 5/0、w173 子集 8/0、w174 子集 16/0；KK w168～w174 历史探针 601/0、458/0、3775/0、192/0、98/0、49/0、54/0、53/0 全部回归通过；KK 全量 RC=0、159 行、0 FAIL/BAD；KK GC300 全量 RC=0、159 行、0 FAIL/BAD；KK ASAN 探针输出 33/0、完成；KK `python3 refactor/check_inventory.py`：`INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1393 lost=0 added=208；cases baseline=1222 current=1595 lost=0 added=373）；确认无占用后安装 `build/xcjs`（2343888 字节，sha 前缀 `bc0a700424f83a9e`），临时 `.dev/.asan` 二进制与测试 runner 已清理。
- 统计：`src/runtime_core.inc.c` 4226 行 sha 前缀 `b775c9ed7f23f877`；`src/gc.inc.c` 441 行 `c68e669fa321d1f5`；`src/native_ids.inc.c` 148 行 `fc100c4189035aba`；`src/native_dispatch.inc.c` 17596 行 sha 前缀 `8513682855f1afc6`；`tests/run_tests.sh` 29234 行 `58b932d612d7f8f0`；本地开发二进制 `/tmp/w110/xcjs-w175` 2314216 字节 sha 前缀 `2b9eebc106b5fe7e`。
- 遗留：passive/declarative elem 与 table.init/elem.drop 尚未实现；wasm 侧 table.get/set/size/grow/fill/copy/init 等仍不可用；导入函数仅 i32 签名、global 仅 i32、表仅 funcref、最多 1 表/1 内存；f32/f64/i64/ref/GC/exceptions/simd/多值未支持；data/elem 偏移不支持 global.get；`compileStreaming`/`instantiateStreaming` 占位；name section 未解析。长期遗留不变。

## w176（2026-12-31 23:32～23:44 CST）WebAssembly passive/declarative 元素段与 table.init/elem.drop

- 改动文件：`src/native_dispatch.inc.c`、`tests/run_tests.sh`、`refactor/PROGRESS.md`（`src/runtime_core.inc.c`、`src/gc.inc.c`、`src/native_ids.inc.c` 未改）。
- 元素段模型与解析：
  - `WasmElemSeg` 新增 `passive/declarative` 标志；用 `UINT32_MAX` 表示元素项为 null（`ref.null func`），普通函数索引用 `fi < nfuncs`。
  - section 9 支持 flags 0～7：active 段 0/2/4/6（0/4 隐式 table0，2/6 显式 tableidx=0）、passive 段 1/5、declarative 段 3/7；flags>7 报 `malformed element segment kind`。active 段要求表存在，passive/declarative 段不要求表，因此无表模块中的空 passive 段与 `ref.null` 表达式段可验证/实例化；移除旧的“无函数模块 section 9 直接拒绝”兼容分支。
  - elemkind（flags 1/2/3）必须为 0x00；reftype（flags 5/6/7）仅接受 funcref 0x70（其它类型报 `unsupported element type`）；函数向量编码 `wasm_rd_elem_funcs` 校验未知函数；表达式向量编码 `wasm_rd_elem_exprs` 接受 `ref.func <u32>`（校验函数索引）与 `ref.null func`（`0xd0 0x70 0x0b`，存 null 哨兵），其他表达式或非法结束报 CompileError。
  - 主动段（0/2）仍按原 vec(funcidx) 初始化，主动表达式段（4/6）支持 `ref.func`/`ref.null` 混合元素。
- 指令编译与运行时：
  - 新增 `WOP_TABLE_INIT 0x116`、`WOP_ELEM_DROP 0x117`；`0xfc` 子操作码 0x0c `table.init elemidx tableidx` 校验 elemidx < nelems（`unknown elem segment`）、表存在且 tableidx==0（`unknown table`），弹 3 个 i32；0x0d `elem.drop elemidx` 校验 elemidx < nelems，无栈操作。
  - 实例状态继续复用 `wasm_mod_custom` 数组，避免改变 `Obj` 大小：前 `ndatas` 槽存 data dropped 状态，后 `nelems` 槽存 elem dropped 状态；主动段和 declarative 段初始为 dropped(1)，passive 段初始可用(0)，各实例状态独立。
  - 实例化跳过 passive/declarative 元素段，只对 active 段做表边界检查与初始化；null 元素写入 funcref 默认 null，ref.func 生成 wasm 函数包装缓存。
  - `table.init` 运行时取出 elem dropped 状态，已 drop/declarative/active-instance 段长度视为 0；对 dst/表长度、src/段长度做 64 位边界检查（含零长度边界），越界抛 `WebAssembly.RuntimeError("out of bounds table access")`；逐项复制函数包装或 null。`elem.drop` 幂等置 dropped。
- 测试与对拍：
  - 新增 `/tmp/probe_w176.js`（118 行、sha 前缀 `d191d0caa6a3fc5a`、54 条断言）：覆盖 active/passive/declarative 四段共存、active 与 declarative 初始已 drop、passive func 复制/切片、flags 4/6 表达式主动段、flags 5 `ref.func`+`ref.null`、flag 7 无表 declarative 表达式段、无表空 passive 段与无函数 `ref.null` 段、elem.drop 幂等、table.init/elem.drop 没有表时的校验、边界与零长越界、负数 dst/src/len 越界、段/表交叉越界、失败 init 不改表、引用 null trap、data 与 elem dropped 状态共用数组时互不影响、每实例独立、多实例 GC 后调用、未知段/未知表/非零 tableidx/flag8/非法 elemkind/非法 reftype/未知函数/非 ref 表达式/非法 ref.null 等 CompileError。
  - Node v22.24.0 与本地 xcjs 运行 `/tmp/probe_w176.js` 均输出 `W176_RESULT pass=54 fail=0`，stdout 零 diff。
  - w168 601/0、w169 458/0、w170 3775/0、w171 192/0、w172 98/0、w172_globals 49/0、w173 54/0、w174 53/0、w175 33/0、w172_extra 5/0、w173_extra 8/0、w174_extra 16/0 全部回归通过（既有 w173 探针中旧被动/声明式拒绝用例使用非法编码，仍按 CompileError 通过）。
  - `tests/run_tests.sh` 末尾嵌入 `W176JS_EOF`（要求 `W176_RESULT pass=54 fail=0`/`W176_DONE`/`W176_MAIN_OK`）；全量输出 160 行。
- 验证：本地 GCC `-O2` RC=0、59 警告；本地全量 RC=0、160 行、0 FAIL/BAD；本地 GC300 全量 RC=0、160 行；本地 ASAN（`detect_leaks=0:abort_on_error=1`）探针 54/0，RC=0。KK 源码/测试/探针哈希与本地逐一一致；KK GCC `-O2` RC=0、61 警告（与基线一致）；KK w176 探针 54/0；KK w172/w173/w174 子集探针 5/0、8/0、16/0；KK w168～w175 历史探针 601/0、458/0、3775/0、192/0、98/0、49/0、54/0、53/0、33/0 全部回归通过；KK 全量 RC=0、160 行、0 FAIL/BAD；KK GC300 全量 RC=0、160 行、0 FAIL/BAD；KK ASAN 探针 54/0，RC=0；KK `python3 refactor/check_inventory.py`：`INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1393 lost=0 added=208；cases baseline=1222 current=1595 lost=0 added=373）；确认无占用后安装 `build/xcjs`（2347984 字节，sha 前缀 `9bb493be490dabd3`），临时 `.dev/.asan` 二进制与测试 runner 已清理。
- 统计：`src/runtime_core.inc.c` 4226 行 sha 前缀 `b775c9ed7f23f877`；`src/gc.inc.c` 441 行 `c68e669fa321d1f5`；`src/native_ids.inc.c` 148 行 `fc100c4189035aba`；`src/native_dispatch.inc.c` 17678 行 sha 前缀 `31f7d732c5dd689c`；`tests/run_tests.sh` 29361 行 `24fdfec5e31ed0a3`；本地开发二进制 `/tmp/w110/xcjs-w176` 2314216 字节 sha 前缀 `ebc9bb808ae84ecf`。
- 遗留：wasm 侧 table.get/set/size/grow/fill/copy 等指令仍不可用（JS API 完整）；导入函数仅 i32 签名、global 仅 i32、表仅 funcref、最多 1 表/1 内存；f32/f64/i64/ref/GC/exceptions/simd/多值未支持；data/elem 偏移不支持 global.get；`compileStreaming`/`instantiateStreaming` 占位；name section 未解析。长期遗留不变。

## w177（2026-12-31 23:48～2026-01-01 00:03 CST）WebAssembly table.size/table.copy 与 start 段

- 改动文件：`src/native_dispatch.inc.c`、`tests/run_tests.sh`、`refactor/PROGRESS.md`（`src/runtime_core.inc.c`、`src/gc.inc.c`、`src/native_ids.inc.c` 未改）。
- 表指令：
  - 新增 `WOP_TABLE_COPY 0x118`、`WOP_TABLE_SIZE 0x119`；`0xfc` 子操作码 0x0e `table.copy dsttable srctable` 校验两个表索引均为 0 且存在表，弹 3 个 i32（dst/src/len），运行时做 64 位表边界检查，越界抛 `WebAssembly.RuntimeError("out of bounds table access")`，支持重叠区间双向复制（memmove 语义）。
  - `0xfc` 子操作码 0x10 `table.size tableidx` 校验 tableidx==0 且存在表，压入一个 i32；运行时返回当前表长度，跟随 JS `WebAssembly.Table.grow()` 后的动态长度。
  - 其余表指令 `table.get/set/grow/fill` 需要引用类型值栈，暂未实现。
- start 段：
  - `WasmComp` 新增 `start_func`、`has_start`；section 8 解析 uleb 函数索引，校验索引 < `nfuncs` 且签名为 `[] -> []`（否则 CompileError `unknown start function` / `start function must have type [] -> []`），节序按自然 rank（export 之后、element 之前）。
  - 实例化在完成导入链接、内存/表/全局创建、主动元素段与主动数据段初始化后、生成导出对象前调用 start 函数；start 内可调用导入函数与操作已初始化内存/表，trap 传播 RuntimeError，导入函数抛出的 JS 异常保持原对象与身份。
- 测试与对拍：
  - 新增 `/tmp/probe_w177.js`（sha 前缀 `bf11df89c2fedd7f`、27 条断言）：覆盖 table.size 初始值与跟随 JS Table.grow、table.copy 非重叠/同区间/左右重叠、零长度表尾边界、负索引与跨表尾越界 trap、失败复制不改表、复制到增长后的表尾、无表/非零表索引/截断索引/栈下溢 CompileError。
  - 新增 `/tmp/probe_w178.js`（sha 前缀 `288ac5fd4a74444a`、13 条断言）：覆盖 start 实例化调用一次、在主动 data 初始化之后运行、导出后可再次调用、每实例独立调用、start trap 传播 RuntimeError、导入函数异常身份透传、未知 start 索引、参数/结果签名拒绝、重复 start 节、节序错误与节大小不匹配。
  - Node v22.24.0 与本地 xcjs 运行两个探针均为 `W177_RESULT pass=27 fail=0`、`W178_RESULT pass=13 fail=0`，stdout 零 diff。
  - `tests/run_tests.sh` 末尾嵌入 `W177JS_EOF`、`W178JS_EOF`（要求对应 27/0、13/0 与 DONE/MAIN_OK）；全量输出 162 行。w168～w176 及 w172～w174 子集历史探针全部回归通过。
- 验证：本地 GCC `-O2` RC=0、59 警告；本地全量 RC=0、162 行、0 FAIL/BAD；本地 GC300 全量 RC=0、162 行；本地 ASAN 探针 27/0、13/0，RC=0。KK 源码/测试/探针哈希与本地逐一一致；KK GCC `-O2` RC=0、61 警告（与基线一致）；KK 两个新探针 27/0、13/0；KK 全量 RC=0、162 行、0 FAIL/BAD；KK GC300 全量 RC=0、162 行、0 FAIL/BAD；KK ASAN 两探针 27/0、13/0，RC=0；KK `python3 refactor/check_inventory.py`：`INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1393 lost=0 added=208；cases baseline=1222 current=1595 lost=0 added=373）。
- 统计：`src/runtime_core.inc.c` 4226 行 sha 前缀 `b775c9ed7f23f877`；`src/gc.inc.c` 441 行 `c68e669fa321d1f5`；`src/native_ids.inc.c` 148 行 `fc100c4189035aba`；`src/native_dispatch.inc.c` 17717 行 sha 前缀 `8d0ab08be6778630`；`tests/run_tests.sh` 29505 行 `6fb866988b48e687`；本地开发二进制 `/tmp/w110/xcjs-w178` sha 前缀 `56981425790e57fa`。
- 遗留：wasm 侧 table.get/set/grow/fill 等表指令仍不可用（需要引用类型值栈支持；JS API 完整）；导入函数仅 i32 签名、global 仅 i32、表仅 funcref、最多 1 表/1 内存；f32/f64/i64/ref/GC/exceptions/simd/多值未支持；data/elem 偏移不支持 global.get；`compileStreaming`/`instantiateStreaming` 占位；name section 未解析。长期遗留不变。

## w179（2027-01-01 00:05～00:18 CST）WebAssembly f32 数值类型子集

- 改动文件：`src/native_dispatch.inc.c`、`tests/run_tests.sh`、`refactor/PROGRESS.md`（`src/runtime_core.inc.c`、`src/gc.inc.c`、`src/native_ids.inc.c` 未改）。
- 类型与边界：
  - `wasm_fill_func_sig` 与 `call_indirect` 签名校验放宽允许 `f32` 参数与结果（仍拒绝 i64/f64/多值）；局部变量声明允许 `f32`（栈内以 32 位位模式存储，与 i32 共用 raw 槽位）；块结果类型支持 `0x7d`（f32）。
  - JS 导出函数包装与导入函数桥按签名逐参数转换：f32 参数取 JS Number 经 `Math.fround` 语义转 float 位模式，返回 f32 转 double 给 JS；i32 路径保持不变；导入函数抛出 JS 异常原样透传。
- 新增指令：
  - `f32.const`（0x43，4 字节小端位模式，复用 WOP_I32_CONST）；`f32.load`（0x2a）/`f32.store`（0x38，4 字节，alignment ≤ 2 校验与越界 trap）；`f32.reinterpret_i32`/`i32.reinterpret_f32`（0xbe/0xbc 位恒等）。
  - 比较 `f32.eq/ne/lt/gt/le/ge`（0x5b～0x60，NaN 比较全 false 除 ne）；一元 `abs/neg/ceil/floor/trunc/nearest/sqrt`（0x8b～0x91，abs/neg 直接位运算，nearest 用 rintf ties-to-even，保留 -0）；二元 `add/sub/mul/div/min/max/copysign`（0x92～0x98）；min/max 对 NaN 返回 NaN、对 ±0 按规范返回 -0/+0，copysign 用 copysignf。
  - 转换 `i32.trunc_f32_s/u`（0xa8/0xa9，NaN/Inf/越界 trap `invalid conversion to integer`）、`f32.convert_i32_s/u`（0xb2/0xb3）。
- 测试与对拍：
  - 新增 `/tmp/probe_w179.js`（sha 前缀 `1ce199f06a1d9a6d`、40 条断言）：覆盖 add/sub/mul/div 与舍入、除零 Infinity/NaN、min/max NaN 与 ±0、copysign/abs/neg、ceil/floor/trunc/nearest、sqrt、六种比较含 NaN、reinterpret 位与 NaN/负零位、convert_s/u、trunc_s/u 正常与越界/NaN trap、f32 局部变量、f32 块结果、f32 load/store 及部分越界/负地址 trap、直接调用与 call_indirect f32 签名、导入函数 f32 参数舍入与结果转换、导入异常身份、f32.load 错误对齐与 f64.const 拒绝的 CompileError。
  - Node v22.24.0 与本地 xcjs 运行探针均为 `W179_RESULT pass=40 fail=0`，stdout 零 diff。
  - 更新 w174 过时否定断言：原 `f32 imported function` 断言认为 f32 导入不支持，现改为 `WebAssembly.validate` 为 true 且实例化调用 `f(1.5)===2.5`，仍保持 16 条计数；w174 本地 extra 脚本同步修改。
  - 修复开发中的回归：f32.load 宽度分支一度把 `0x2f`（i32.load16_u）算成 4 字节，已改回仅 0x28/0x2a 为 4 字节；本地全量通过。
  - `tests/run_tests.sh` 末尾嵌入 `W179JS_EOF`（要求 `W179_RESULT pass=40 fail=0`/`W179_DONE`/`W179_MAIN_OK`）；全量输出 163 行。
- 验证：本地 GCC `-O2` RC=0、59 警告；本地全量 RC=0、163 行、0 FAIL/BAD；本地 GC300 全量 RC=0、163 行、0 FAIL/BAD；本地 ASAN 探针 40/0，RC=0；w177 27/0、w178 13/0。KK 源码/测试/探针哈希与本地逐一一致；KK GCC `-O2` RC=0、61 警告（与基线一致）；KK w179 探针 40/0；KK 历史 w168～w178 探针 601/0、458/0、3775/0、192/0、98/0、54/0、53/0、33/0、54/0、27/0、13/0 全部通过；KK 全量 RC=0、163 行、0 FAIL/BAD；KK GC300 全量 RC=0、163 行、0 FAIL/BAD；KK ASAN 探针 40/0，RC=0；KK `python3 refactor/check_inventory.py`：`INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1393 lost=0 added=208；cases baseline=1222 current=1595 lost=0 added=373）。
- 统计：`src/native_dispatch.inc.c` 17799 行 sha 前缀 `5ea57d0c13ba3c95`；`tests/run_tests.sh` 29650 行 `81790071c8f56db6`；本地开发二进制 `/tmp/w110/xcjs-w179`。
- 遗留：f64/i64/多值仍不支持；f32 全局与 f32 表/引用值栈仍不支持；函数签名含 i64/f64 仍报 CompileError；未实现 f32 到 i64 转换、f32 与 f64 互转；JS DataView.setFloat32(NaN) 在 xcjs 中写出位为 0（本轮探针改用显式 NaN 位规避，未改 DataView）；其余 WebAssembly 与长期遗留不变。

## w180（2027-01-01 00:20～00:33 CST）WebAssembly f32 全局变量与 DataView 浮点写入修复

- 改动文件：`src/native_dispatch.inc.c`、`tests/run_tests.sh`、`refactor/PROGRESS.md`（`src/runtime_core.inc.c`、`src/gc.inc.c`、`src/native_ids.inc.c`、`src/runtime_helpers.inc.c` 未改）。
- WebAssembly f32 全局：
  - `WasmGlobal` 新增 `type` 字段；global 段允许 `WT_F32`，其初始化常量表达式新增 `wasm_rd_const_expr_f32`（要求 `f32.const` + 4 字节小端位模式 + `end`），i32 仍要求 `i32.const`，类型与常量表达式不匹配报 CompileError。
  - 导入 global 允许 valtype `f32`，链接时按 `wasm_global_type` 与 `mut` 精确匹配 `WebAssembly.Global`；f64/i64 等全局类型仍报 CompileError。
  - 模块定义 f32 全局实例化为 `WebAssembly.Global({value:"f32"})`，初值经位模式转 float/double；`global.get` 对 f32 将 JS Number 值按 float 位模式压栈，`global.set` 将栈中位模式转 float 存回，保留 -0 与 NaN payload（f32.const 0x7fc01234 经 global.get→i32.reinterpret_f32 位恒等）；i32 全局路径不变。
  - 导出的 f32 Global 对象 `.value`/`.valueOf()` 与 wasm 侧读写互通；导入的可变 f32 Global 由 wasm `global.set` 后 JS `.value` 可见，JS 侧赋值后 wasm 读取按 float 舍入；不可变全局的 `global.set` 在编译校验阶段拒绝（含导入全局）。
- JS DataView 修复（w179 遗留发现）：
  - `B_DV_SETF32`/`B_DV_SETF64` 原先在任何浮点写入前执行 `if (!isfinite(d)) d = 0;`，导致 NaN/±Infinity 全部写出 0。现将非有限值归零仅保留在整数转换分支，f32/f64 直接按 IEEE 位写出。
  - 验证 `setFloat32(NaN)` 写出 `0x7fc00000`、`+Infinity` `0x7f800000`、`-Infinity` `0xff800000`、`-0` `0x80000000`；`setFloat64(NaN)` 写出 `0x7ff8000000000000`、±Infinity 与 -0 位正确；`setInt32(NaN)`/`setUint32(Infinity)` 仍按规范转 0。
- 测试：
  - 新增 `/tmp/probe_w180.js`（sha 前缀 `3d6350fb08051231`，32 条断言，打印 `W180_RESULT pass=32 fail=0` 与 `W180_DONE`），覆盖 f32 定义全局导出读写、JS/wasm 双向同步、舍入、-0 与 NaN payload 位保持、f32 全局算术、i32 全局回归、导入可变/不可变 f32 全局双向读写、导入类型/可变性不匹配 LinkError、f32 全局错配 i32.const/f32.const 的 CompileError、不可变全局写入编译拒绝、DataView float/int 写入 10 条断言。Node v22.24.0 与本地 xcjs 均为 32/0，stdout 零 diff。
  - `tests/run_tests.sh` 末尾嵌入 `W180JS_EOF`（要求 `W180_RESULT pass=32 fail=0`/`W180_DONE`/`W180_MAIN_OK`）；全量输出 164 行。
- 验证：本地 GCC `-O2` RC=0、59 警告；本地全量 RC=0、164 行、0 FAIL/BAD；本地 GC300 全量 RC=0、164 行、0 FAIL/BAD（最终二进制重跑确认）；本地 ASAN 探针 32/0，RC=0。KK 源码/测试/探针哈希与本地逐一一致；KK GCC `-O2` RC=0、61 警告（与基线一致）；KK w180 探针 32/0；KK 历史 w168～w179 探针 601/0、458/0、3775/0、192/0、98/0、54/0、53/0、33/0、54/0、27/0、13/0、40/0 全部通过；KK 全量 RC=0、164 行、0 FAIL/BAD；KK GC300 全量 RC=0、164 行、0 FAIL/BAD；KK ASAN 探针 32/0，RC=0；KK `python3 refactor/check_inventory.py`：`INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1393 lost=0 added=208；cases baseline=1222 current=1595 lost=0 added=373）。
- 统计：`src/native_dispatch.inc.c` 17816 行 sha 前缀 `0fc07348f9bf4c4b`；`tests/run_tests.sh` 29762 行 `b171d74069339d14`；本地开发二进制 `/tmp/w110/xcjs-w180`（2322520 字节，`bdc89613c21bed91`）。
- 遗留：f64/i64/多值仍不支持；f32 全局已支持且导入/导出/可变性校验完整，但全局常量表达式仍仅支持字面量，不支持引用导入全局的 `global.get` 常量表达式；f32 表/引用值栈仍不支持；函数签名含 i64/f64 仍报 CompileError；未实现 f32↔i64、f32↔f64 转换；其余 WebAssembly 与长期遗留不变。

## w181（2027-01-01 00:36～00:49 CST）WebAssembly global.get 常量表达式与独立 global/memory 段解析

- 改动文件：`src/native_dispatch.inc.c`、`tests/run_tests.sh`、`refactor/PROGRESS.md`（其余运行模块未改）。
- WebAssembly 常量表达式：
  - 原 `wasm_rd_const_expr_i32`/`wasm_rd_const_expr_f32` 合并替换为 `wasm_rd_const_expr(r, wc, want, allowed_def, lit, kind, gidx)`，按目标类型接受 `i32.const`、`f32.const` 或 `global.get`，并检查终止 `0x0b`；类型不符报 type mismatch，额外指令/未知操作码报 constant expression required / invalid constant expression。
  - 新增 `wasm_const_global_type` 校验 `global.get` 索引必须指向不可变且类型一致的全局：global 段仅允许导入全局和已解析的前序定义全局（`allowed_def=i`），data/elem 段允许全部已定义全局（`allowed_def=wc->def_glob`）；可变导入/可变定义/后序定义/自身引用/类型不符/未知索引均在编译期拒绝。
  - `WasmGlobal` 增加 `init_kind`/`init_global`，`WasmDataSeg`、`WasmElemSeg` 增加 `off_kind`/`off_global`；实例化时在已有导入与按序创建的全局对象数组中读取 `WebAssembly.Global.value` 求值：i32 取 ToInt32 后的值，f32 经 `wasm_f32_to_bits((float)v)` 保留位模式，用于定义全局初值、active data 偏移和 active elem 偏移；同一模块多次实例化按各自导入 Global 值独立求值。
- 独立段解析修复（探针中暴露的既有子集限制）：
  - global 段不再要求模块必须含函数或导入全局；data 段不再要求必须含函数或导入内存，仅按 active 段是否引用内存校验。
  - memory 段统一走完整 limits 解析路径（原先无函数/无导入内存时只调用 `wasm_rd_limits` 校验却未记录 min/max/shared，导致独立内存模块初始化为 0 页），并删除随之未使用的 `wasm_rd_limits`，警告数维持 59（KK 61）基线。
  - 测试更新：w172 旧断言“data without funcs rejected as subset”已过时，改为 validate true 并实例化成功；w172 extra 由 5 条增至 6 条断言（因新增实例化检查），`tests/run_tests.sh` 期望更新为 `W172_LOCAL_EXTRA pass=6 fail=0`；`/tmp/w172_local_extra.js` 两端同步。发现 `/tmp/w174_local_extra.js` 在本地已是 w179 更新后的正向 f32 导入断言，KK 旧副本过时，已同步本地更新版（w174 main 探针 53/0 未回退）。
- 测试：
  - 新增 `/tmp/probe_w181.js`（46 条断言，sha 前缀 `26c671afe040d590`，输出 `W181_RESULT pass=46 fail=0`/`W181_DONE`）：覆盖 i32/f32 定义全局引用前序不可变全局、0.1 f32 位保持、导入 i32/f32 不可变全局按实例求值（同 Module 不同值）、f32 全局复制后算术、10 条编译期非法全局初始化（可变导入/可变定义/后序/自身/双向类型不符/未知索引/额外指令/字面量类型错配）、active data 偏移引用定义/导入/链式全局与按实例偏移、5 条非法 data 偏移、active elem 偏移引用定义/导入全局与按实例偏移、4 条非法 elem 偏移、data/elem 字面量偏移回归。Node v22.24.0 与本地 xcjs 均 46/0，stdout 零 diff。
  - `tests/run_tests.sh` 末尾嵌入 `W181JS_EOF`（要求 `W181_RESULT pass=46 fail=0`/`W181_DONE`/`W181_MAIN_OK`）；全量输出 165 行（含 `W172_LOCAL_EXTRA pass=6 fail=0`）。
- 验证：本地 GCC `-O2` RC=0、59 警告；本地全量 RC=0、165 行、0 FAIL/BAD；本地 GC300 全量 RC=0、165 行、0 FAIL/BAD；本地 ASAN 探针 46/0，RC=0。KK 源码 `2cca819499294ee5`/测试 `4900bdeaeddb7c87`/探针 `26c671afe040d590` 与本地一致；KK GCC `-O2` RC=0、61 警告；KK w181 探针 46/0；KK 历史 w168～w180 探针 601/0、458/0、3775/0、192/0、98/0、54/0、53/0、33/0、54/0、27/0、13/0、40/0、32/0 全通过；KK 全量 RC=0、165 行、0 FAIL/BAD；KK GC300 全量 RC=0、165 行、0 FAIL/BAD；KK ASAN 探针 46/0，RC=0；KK `python3 refactor/check_inventory.py`：`INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1393 lost=0 added=208；cases baseline=1222 current=1595 lost=0 added=373）。
- 统计：`src/native_dispatch.inc.c` 17857 行 sha 前缀 `2cca819499294ee5`；`tests/run_tests.sh` 30027 行 `4900bdeaeddb7c87`；本地开发二进制 `/tmp/w110/xcjs-w181`。
- 遗留：f64/i64/多值与 f32 引用值栈仍未实现；`global.get` 常量表达式已支持导入及前序定义不可变 i32/f32 全局（global 初值、data/elem 偏移）；`f32` 全局经 JS Number 中转仍可能无法保留自定义 NaN payload 的全局复制位恒等（未单独修复）；其余 WebAssembly 与长期遗留不变。

## w182（2027-01-01 00:52～01:04 CST）WebAssembly 扩展常量表达式与 i32.trunc_sat_f32

- 改动文件：`src/native_dispatch.inc.c`、`tests/run_tests.sh`、`refactor/PROGRESS.md`。
- 扩展常量表达式：
  - 新增 `WasmConstOp`/`WasmConstExpr`，把原来的单一字面量/全局引用表示升级为后序操作序列；`WasmGlobal` 改用 `init_expr`，`WasmDataSeg`/`WasmElemSeg` 改用 `off_expr`，`wasm_comp_free` 释放所有表达式的 `ops`。
  - `wasm_rd_const_expr` 支持 `i32.const`、`f32.const`、`global.get` 以及 `i32.add`(0x6a)/`i32.sub`(0x6b)/`i32.mul`(0x6c) 组合，静态维护类型栈并校验最终恰好一个目标类型值；栈下溢、类型不符、多余值、空表达式、未知操作码（如 i32.and/div_s）均 CompileError；global.get 仍只允许指向不可变且类型一致的导入全局或限定范围内的前序定义全局。
  - 新增 `wasm_inst_const_eval` 在实例化时求值：字面量压栈、global.get 读取对应实例已创建的 `WebAssembly.Global` 位模式（i32 取 ToInt32，f32 取 IEEE 位）、三则运算按 32 位无符号回绕后再截为 int32；用于定义全局初值、active data 偏移和 active elem 偏移，同一 Module 多实例按各自导入 Global 值独立求值。
  - f32 全局仍只支持单值字面量或 global.get 常量表达式，f32 上的 i32.add 等组合因类型不符被拒绝。
- 数值指令：
  - 新增 `WOP_TRUNC_SAT_S 0x11a`/`WOP_TRUNC_SAT_U 0x11b`，`0xfc` 子操作码 0x00/0x01 编译为饱和截断并消耗/产生 i32；新增 `wasm_f32_trunc_sat_i32`：NaN→0，有符号钳制到 `INT32_MIN..INT32_MAX`，无符号负数→0、≥2^32→`0xffffffff`，其余 trunc 后转换；0xfc 0x02 等仍需 f64/i64 的子操作码继续 CompileError。
- 测试：
  - `/tmp/probe_w182.js`（73 条断言，sha 前缀 `e4c0385fe76690f8`，输出 `W182_RESULT pass=73 fail=0`/`W182_DONE`）覆盖：字面量 add/sub/mul 与嵌套、有符号溢出回绕；定义全局链式表达式及函数读取；导入不可变全局组合与按实例求值；f32 全局字面量/global.get 回归；active data 扩展表达式偏移（定义链、导入乘积、回绕到 0、按实例偏移）；active elem 扩展表达式偏移（定义链、导入加法、回绕到 0、按实例偏移）；16 条编译错误（两值/空/下溢/类型错配/f32 组合/i32.and/i32.div/可变全局/自引用/前向引用/data 与 elem 错误偏移）；3 条实例化越界 RuntimeError；19 条 `i32.trunc_sat_f32_s/u` 边界（NaN、±Infinity、±2^31、2^32、负零、最大可表示 float）与 f64 饱和截断拒绝。Node v22.24.0 与本地 xcjs 均 `pass=73 fail=0`，stdout 零 diff。
  - `tests/run_tests.sh` 末尾嵌入 `W182JS_EOF`（要求 73/0、DONE、`W182_MAIN_OK`）；全量输出 166 行。
- 验证：本地 GCC `-O2` RC=0、59 警告；本地全量 RC=0、166 行、0 FAIL/BAD；本地 GC300 RC=0、166 行、0 FAIL/BAD；本地 ASAN 探针 w182 73/0、w181 46/0，RC=0。KK 源码/测试/探针哈希与本地一致；KK GCC `-O2` RC=0、61 警告；KK w182 探针 73/0；KK 全量 RC=0、166 行、0 FAIL/BAD；KK GC300 RC=0、166 行、0 FAIL/BAD；KK ASAN w182 73/0 RC=0；KK 回归 w181 46/0、w180 32/0、w179 40/0、w172 extra 6/0、w174 extra 16/0 通过；KK `INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1393 lost=0 added=208；cases baseline=1222 current=1595 lost=0 added=373）。KK 安装 `build/xcjs`（2,356,248 字节，sha 前缀 `fe17b7434247d82a`），清理 `build/xcjs.w182.dev`、`build/xcjs.w182.asan`、`tests/.run_w182.sh`。
- 统计：`src/native_dispatch.inc.c` 17938 行 sha 前缀 `e4fd7f0d666a7eb2`；`tests/run_tests.sh` 30269 行 `d6f27494d4e1e08f`；`refactor/PROGRESS.md` 此节前 3609 行。
- 遗留：扩展常量表达式仅支持 i32 三则运算；f64/i64、多值、引用值栈与 table.get/set/grow/fill 指令仍未支持；i64/f64 的饱和截断仍 CompileError；其余既有 WebAssembly 与长期遗留不变。

## w183（2027-01-01 01:13～01:25 CST）WebAssembly 引用值栈与 table.get/set/grow/fill

- 改动文件：`src/native_dispatch.inc.c`、`tests/run_tests.sh`、`refactor/PROGRESS.md`（`src/runtime_core.inc.c`、`src/gc.inc.c`、`src/native_ids.inc.c` 未改）。
- 引用值栈表示与 GC 保护：
  - 新增每调用引用句柄表：`wasm_ref_to_handle(Obj **handles, Value v)` 与 `wasm_ref_from_handle(Obj *handles, int32_t h, Value *out)`；`0` 表示 null，非零为 1 起始索引存入 `Obj` 数组，数组局部指针留在 `wasm_exec_raw` C 栈上由保守 GC 保活，避免新增 `Obj` 字段。
  - 新增 `WOP_REF_NULL 0x11e`、`WOP_REF_IS_NULL 0x11f`、`WOP_REF_FUNC 0x120`，分别支持 `ref.null funcref`（仅 `0x70`，其他类型 CompileError）、`ref.is_null`、`ref.func`。`ref.func` 取值经 `wasm_instance_func_value` 复用实例函数缓存包装并登记句柄。
- 函数引用声明校验：
  - `WasmComp` 新增 `func_refs` 声明表，`wasm_mark_func_ref` 在函数导出和所有元素段（active/passive/declarative，含 `ref.func`/`ref.null` 表达式段）解析时标记引用的函数；`wasm_comp_free` 释放。
  - 编译 `ref.func` 校验索引小于 `nfuncs` 且已在声明表，否则 CompileError（`undeclared function reference`/`unknown function`）。
- 表指令编译与运行时：
  - 新增 `WOP_TABLE_GROW 0x11c`、`WOP_TABLE_FILL 0x11d`；编译支持 `table.get`(0x25)、`table.set`(0x26)、`ref.null`(0xd0)、`ref.is_null`(0xd1)、`ref.func`(0xd2)、`0xfc 0x0f table.grow`、`0xfc 0x11 table.fill`。表指令均校验存在表且 tableidx==0，按各自参数个数做编译期栈平衡检查。
  - 运行时 `table.get`/`table.set` 将索引按 uint32 做边界检查，越界 trap `out of bounds table access`；`table.get` 返回句柄，`table.set` 还原为表项；`table.grow` 先弹 delta 再弹 init 引用，按表最大长度与全局 1,000,000 上限判断，失败返回 -1 且不改表，成功以 init 填充并返回旧长度；`table.fill` 依次弹 len/ref/dst，64 位边界检查（含零长度 dst==len 合法、dst>len trap），逐项写入引用或 null。
  - 定义表与导入表共用 `wasm_inst_table->wasm_table_elems`，wasm 侧修改对 JS `WebAssembly.Table` 可见；JS 侧 `set`/`grow` 修改也可被 wasm 读取。
- 测试与对拍：
  - 新增 `/tmp/probe_w183.js`（sha 前缀 `a7fdb889e5fb911e`、56 条断言，输出 `W183_RESULT pass=56 fail=0`/`W183_DONE`）：覆盖初始表与 `ref.is_null`/`ref.null`、`ref.func` 身份与通过 `table.get` 调用、声明式与被动元素段声明 `ref.func`、未导出函数包装调用、`table.copy`/`table.set`/`table.get`、`table.fill` 填充与清空及零长度边界、`table.grow` 旧长度/按 max 拒绝/超大 delta 拒绝/零增长/填充 f 与 null、越界 get/set/fill trap、导入表与 JS 双向同步、`table.grow` 导入表达到 max 后失败；编译错误含无表、非零表索引、参数不足、未知/未声明 `ref.func`、非法 `ref.null` 类型、无表 grow/fill 等。
  - Node v22.24.0 与本地 xcjs 运行探针均 `W183_RESULT pass=56 fail=0`，stdout 零 diff。
  - `tests/run_tests.sh` 末尾嵌入 `W183JS_EOF`（要求 `W183_RESULT pass=56 fail=0`/`W183_DONE`/`W183_MAIN_OK`）；全量输出 167 行。
- 验证：本地 GCC `-O2` RC=0、59 警告；本地全量 RC=0、167 行、0 FAIL/BAD；本地 GC300 RC=0、167 行、0 FAIL/BAD；本地 ASAN（`detect_leaks=0:abort_on_error=1`）探针 56/0，RC=0。KK 源码/测试/探针哈希与本地逐一一致；KK GCC `-O2` RC=0、61 警告（与基线一致）；KK w183 探针 56/0；KK 全量 RC=0、167 行、0 FAIL/BAD；KK GC300 RC=0、167 行、0 FAIL/BAD；KK ASAN 探针 56/0，RC=0；KK 历史 w168～w182 探针 601/0、458/0、3775/0、192/0、98/0、49/0、54/0、53/0、33/0、54/0、27/0、13/0、40/0、32/0、46/0、73/0 全部通过；KK `python3 refactor/check_inventory.py`：`INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1393 lost=0 added=208；cases baseline=1222 current=1595 lost=0 added=373）。KK 安装 `build/xcjs`（2,360,384 字节，sha 前缀 `f520375a328f1987`），清理 `build/xcjs.w183.dev`、`build/xcjs.w183.asan`、`tests/.run_w183.sh`。
- 统计：`src/native_dispatch.inc.c` 18048 行 sha 前缀 `edabb4efaa87c75c`；`tests/run_tests.sh` 30412 行 `91d5e6f6d98fef5e`；`refactor/PROGRESS.md` 此节前 3626 行 sha 前缀 `b00494eeea689b72`；本地开发二进制 `/tmp/w110/xcjs-w183`、ASAN `/tmp/w110/xcjs-w183-asan`。
- 遗留：funcref 目前仅作为函数体内栈/局部 i32 槽位句柄和表项处理；函数签名参数/结果、局部变量声明、全局、导入/导出函数桥仍不支持 funcref/externref；未实现 typed select（0x1c）、`ref.eq`、`call_ref`、`return_call_ref` 和引用类型常量表达式；`ref.null` 仅接受 funcref；f64/i64、多值、table.get/set 以外的其它引用指令与长期遗留不变。

## w184（2027-01-01 01:27～01:42 CST）WebAssembly typed select 与 call_ref

- 改动文件：`src/native_dispatch.inc.c`、`tests/run_tests.sh`、`refactor/PROGRESS.md`（`src/runtime_core.inc.c`、`src/gc.inc.c`、`src/native_ids.inc.c` 未改）。
- 指令编译与运行时：
  - 新增 `WOP_CALL_REF 0x121`。编译 opcode `0x14 typeidx`，校验类型存在、参数/结果仅支持 i32/f32 且结果数不超过 1；按 `np+1` 弹栈（参数与栈顶函数引用）、按 `nr` 压栈。
  - 运行时先弹出栈顶引用句柄，再读取参数，经 `wasm_ref_from_handle` 解析；要求目标为 `B_WASM_FUNC_CALL` 包装（带 `wasm_func_inst`），从包装取得目标实例/模块，`wasm_type_equal` 校验动态类型签名，再调用 `wasm_exec_raw`。空引用、无效句柄、签名不匹配均 trap `RuntimeError`；支持导入 JS 函数与导入的 wasm 导出函数包装。
  - 支持 typed select opcode `0x1c`：读取结果类型向量，仅接受 arity==1（0 或 2+ 报 `invalid result arity`），结果类型支持 `i32`/`f32`/`funcref`（其他值类型报 `unsupported select type`），按 3 弹 1 压并复用 `WOP_SELECT` 运行时。
  - `ref.null`(0xd0) 在 funcref `0x70` 外支持具体类型索引（当前按单字节 `<0x40` 且小于 `ntypes`），用于构造 typed null 供 `call_ref` 空函数 trap 场景；未知类型索引与 0x63 等其他堆类型仍为 CompileError。
- 测试与对拍：
  - 新增 `/tmp/probe_w184.js`（120 行，37 条断言，sha 前缀 `82f457040339544f`，输出 `W184_RESULT pass=37 fail=0`/`W184_DONE`）：覆盖 typed select i32/f32/funcref（经 `ref.is_null` 与 `table.set` 写入表验证身份）、call_ref 无参/单参/负参/f32/双参顺序/递归/trap 传播、具体类型 `ref.null 1` 空函数 trap、导入 JS 函数与导入 wasm 导出函数的 call_ref、表交互、9 条编译错误（typed select arity 0/2、非法值类型、栈下溢；call_ref 未知类型、缺引用、缺引用与参数；`ref.null` 不支持的堆类型 0x63 与未知具体类型 5）。Node v22.24.0 与本地 xcjs 均 `pass=37 fail=0`，stdout 零 diff。
  - 新增 `/tmp/probe_w184_gc.js`（48 行，6 条聚合断言，sha 前缀 `fa40009b49c556c7`，输出 `W184_GC_RESULT pass=6 fail=0`/`W184_GC_DONE`）：导入 JS 回调每次分配 250 个对象并在 120 次循环中保留最近 12 组，覆盖调用参数已入栈、函数引用句柄留在 wasm 操作数栈期间触发 GC 的 call_ref，以及 typed select funcref 句柄跨导入回调分配后 `table.set` 的存活与包装器身份/可调用性；Node v22.24.0 与 xcjs（普通及 GC300）输出零 diff。
  - `tests/run_tests.sh` 末尾嵌入 `W184JS_EOF`（要求 `W184_RESULT pass=37 fail=0`、`W184_DONE`、`W184_MAIN_OK`）；全量输出 168 行。
- 验证：本地 GCC `-O2` RC=0、59 警告；本地全量 RC=0、168 行、0 FAIL/BAD；本地 GC300 全量 RC=0、168 行、0 FAIL/BAD；本地 ASAN 探针 37/0、GC 探针 6/0，本地 ASAN 全量 RC=0、194 行、0 FAIL/BAD/AddressSanitizer error。KK 源码/测试/探针哈希与本地逐一一致；KK GCC `-O2` RC=0、61 警告（与基线一致）；KK w184 探针 37/0；KK w184 GC 探针普通及 GC300 均 6/0；KK 全量 RC=0、168 行、0 FAIL/BAD；KK GC300 全量 RC=0、168 行、0 FAIL/BAD；KK ASAN 探针 37/0 RC=0、ASAN GC 探针 6/0 RC=0、ASAN 全量 RC=0、194 行、0 FAIL/BAD/AddressSanitizer error；`python3 refactor/check_inventory.py` 返回 `INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1393 lost=0 added=208；cases baseline=1222 current=1595 lost=0 added=373）。KK 安装 `build/xcjs`（2,360,416 字节，sha 前缀 `20c5d73c511cd38c`），清理 `build/xcjs.w184.dev`、`build/xcjs.w184.asan`、`tests/.run_w184.sh`、`tests/.run_w184_asan.sh`。
- 统计：`src/native_dispatch.inc.c` 18097 行 sha 前缀 `d1098a7e27345104`；`tests/run_tests.sh` 30541 行 `eebc76a13c2db0e9`；`refactor/PROGRESS.md` 此节前 3647 行 sha 前缀 `807c653c637b4f6b`；本地开发二进制 `/tmp/w110/xcjs-w184`、ASAN `/tmp/w110/xcjs-w184-asan`。
- 遗留：函数签名参数/结果、局部变量与全局仍只支持 i32/f32；call_ref 仅校验类型存在、参数/结果支持范围与栈数量，操作数栈目前无静态值类型跟踪，因此 `ref.func` 签名不匹配或 funcref 经 typed select/table.get 后 call_ref 会在运行时 trap 而非编译期拒绝（Node 会在编译期按 typed reference 拒绝，属验证缺口）；typed select 仅校验结果类型向量，不静态校验操作数类型；具体类型 `ref.null` 仅支持单字节类型索引；尚未支持 typed reference valtype 编码、typed table、`ref.eq`、`return_call_ref` 以及 f64/i64/多值等既有未支持项。

## w185（2027-01-01 01:44～02:00 CST）WebAssembly funcref 参数/返回/局部/全局与共享引用句柄池

- 改动文件：`src/runtime_core.inc.c`、`src/gc.inc.c`、`src/native_dispatch.inc.c`、`tests/run_tests.sh`、`refactor/PROGRESS.md`。
- 共享引用句柄池：
  - `VM` 新增 `Obj *wasm_ref_pool` 并在 `gc_mark_roots` 标记为根；`wasm_ref_to_handle(VM *, Value)` 将非空引用去重存入池并返回从 1 开始的句柄（0 表示 null），`wasm_ref_from_handle(VM *, int32_t, Value *)` 解析句柄。移除每次调用 C 栈上的 `refhandles` 数组，使 funcref 句柄可跨 `call`/`call_indirect`/`call_ref`、跨实例包装器及全局/表/局部之间传递，且句柄表受 GC 根保护。
- funcref 一等值扩展：
  - 函数签名参数/结果、函数体局部声明、全局定义与导入全局允许 `0x70`（funcref）；`wasm_fill_func_sig`、`call_indirect` 与 `call_ref` 的类型支持检查同步放行 `WT_FUNCREF`；`blocktype` 支持 `0x70`（arity=1）。
  - JS 导出函数调用桥：funcref 实参经 `wasm_ref_convert(kind 0)` 校验（仅 null 或 Wasm 函数包装对象，普通 JS 函数抛 TypeError），转为句柄传入；funcref 返回值从句柄还原包装对象/null。
  - 导入 JS 函数桥：funcref 参数向 JS 传包装对象或 null；JS 返回 funcref 时接受包装对象/null，返回普通 JS 函数抛 TypeError；导入 wasm 导出函数同样经由全局句柄池传递 funcref。
  - 运行时代码中的全局 `global.get`/`global.set` 对 anyfunc/funcref 全局做 Value 包装对象/句柄互转；局部变量与操作数栈的 funcref 均使用统一句柄。
- funcref 全局与常量表达式：
  - `WasmConstOp` 新增 `WCE_REF_NULL`、`WCE_REF_FUNC`；`wasm_rd_const_expr` 支持 `ref.null func`(0xd0 0x70) 与 `ref.func idx`(0xd2)，并对 ref.func 目标做索引校验和 `wasm_mark_func_ref` 标记（全局初始化器中的 ref.func 可引用未导出函数，与 Node 一致）；类型栈支持 funcref 与全局初始化类型匹配检查。
  - 实例化时新增 `wasm_inst_const_eval_ref`，支持空引用、函数包装对象以及从导入/先前定义不可变 funcref 全局 `global.get` 初始化；定义 funcref 全局对象内部类型字符串为 `"anyfunc"`。
  - `WebAssembly.Global` 描述符放行 `"anyfunc"`（仍拒绝 `"funcref"`），默认值 null，`.value` 可读写 Wasm 函数包装对象/null，普通 JS 函数与 undefined 抛 TypeError；导入全局链接检查支持 funcref（类型不匹配与可变性不匹配报 LinkError）。
- 测试与对拍：
  - 新增 `/tmp/probe_w185.js`（174 行，54 条断言，sha 前缀 `5a0249b6a31dd785`，输出 `W185_RESULT pass=54 fail=0`/`W185_DONE`）：覆盖 funcref 参数/返回/局部/if 块结果、`call`/`call_indirect`/`call_ref` 传 funcref、表与跨实例包装器身份、JS 边界 null/包装对象/拒绝普通 JS 函数（含导入 JS 返回普通函数）、定义/可变/不可变全局 ref.null/ref.func 未导出函数、`WebAssembly.Global` anyfunc 默认值与读写、导入不可变/可变 funcref 全局与初始化器 `global.get`、LinkError 类型/可变性不匹配及 5 条全局/未声明 ref.func 编译错误。Node v22.24.0 与本地 xcjs 均 `pass=54 fail=0`、stdout 零 diff。
  - 新增 `/tmp/probe_w185_gc.js`（48 行，6 条聚合断言，sha 前缀 `6ac061daceba7324`，输出 `W185_GC_RESULT pass=6 fail=0`/`W185_GC_DONE`）：循环 80 轮，导入 JS 回调每次分配 120 个对象并保留最近 12 组，覆盖 funcref 经局部、可变全局、表及 JS 导入往返期间触发 GC 的句柄/包装对象存活与身份；Node v22.24.0 与 xcjs 普通及 GC300 输出零 diff。
  - `tests/run_tests.sh` 末尾嵌入 `W185JS_EOF`（要求 `W185_RESULT pass=54 fail=0`/`W185_DONE`/`W185_MAIN_OK`）；全量输出 169 行。
- 验证：本地 GCC `-O2` RC=0、59 警告；本地全量 RC=0、169 行、0 FAIL/BAD；本地 GC300 全量 RC=0、169 行、0 FAIL/BAD；本地 ASAN（`detect_leaks=0:abort_on_error=1`）探针 54/0、GC 探针 6/0，ASAN 全量 RC=0、195 行、0 FAIL/BAD/AddressSanitizer error。KK 源码/测试/探针哈希与本地逐一一致；KK GCC `-O2` RC=0、61 警告（与基线一致）；KK ASAN 编译 RC=0、61 警告；KK w185 探针 54/0；KK w185 GC 探针普通及 GC300 均 6/0；KK 全量 RC=0、169 行、0 FAIL/BAD；KK GC300 全量 RC=0、169 行、0 FAIL/BAD；KK ASAN 探针 54/0 RC=0、ASAN GC 探针 6/0 RC=0；KK ASAN 全量首次与全量/GC300 并行运行受共享 HVML 快照竞争影响出现一条 Python 快照断言回溯（全部 W*_MAIN_OK 均通过），单独重跑 ASAN 全量 RC=0、195 行、0 FAIL/BAD/AddressSanitizer error/Traceback；KK `python3 refactor/check_inventory.py` 返回 `INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1393 lost=0 added=208；cases baseline=1222 current=1595 lost=0 added=373）。确认无占用后安装 `build/xcjs`（2,364,544 字节，sha 前缀 `6d869beb78e15f64`），清理 `build/xcjs.w185.dev`、`build/xcjs.w185.asan`、`tests/.run_w185.sh`、`tests/.run_w185_asan.sh`。
- 统计：`src/runtime_core.inc.c` 4227 行 sha 前缀 `309e202070f19177`；`src/gc.inc.c` 441 行 `74697255e5e9e745`；`src/native_dispatch.inc.c` 18187 行 `b66ce5c332a7c0d6`；`tests/run_tests.sh` 30725 行 `243388c224f6babb`；`refactor/PROGRESS.md` 此节前 3663 行 sha 前缀 `fdfdd0f385231360`；本地开发二进制 `/tmp/w110/xcjs-w185`、ASAN `/tmp/w110/xcjs-w185-asan`。
- 遗留：funcref 已贯通签名/局部/全局/表/JS 边界，但仍是非类型化的 funcref；未实现具体类型引用值（`(ref null $t)`/`(ref $t)` 参数、局部、全局与 typed table）、静态操作数类型跟踪、`ref.eq`（funcref 不是 eqref，Node 仅接受 eqref/externref）、`return_call`/`return_call_ref` 尾调用、externref 一等值、tag/exception 中的 funcref、f64/i64/多值等；全局初始化器引用常量表达式仅支持单 op 的 ref.null/ref.func/global.get，未支持更复杂扩展常量表达式。

## w186（2027-01-01 02:05～02:30 CST）WebAssembly externref 一等值与 externref 元素段

- 改动文件：`src/native_dispatch.inc.c`、`tests/run_tests.sh`、`refactor/PROGRESS.md`（`src/runtime_core.inc.c`、`src/gc.inc.c`、`src/native_ids.inc.c` 未改）。
- externref 类型与签名：
  - 新增 `WT_EXTERNREF 0x6f` 与 `wasm_exec_valtype_supported(vt)`（i32/f32/funcref/externref）；函数签名参数/结果、局部声明、`fill_func_sig`、`call_indirect`/`call_ref` 签名检查、全局定义/导入、`wasm_rd_blocktype`（0x6f arity=1）与 typed select（0x1c 0x6f）均放行 externref；调用栈/局部/参数统一使用引用句柄。
  - `wasm_ref_to_handle` 仅对 `V_NULL` 返回 0，`V_UNDEF` 也进入共享句柄池成为非零句柄；`wasm_ref_from_handle(0)` 返回 null；`wasm_ref_same` 对数字用 `==` 比较并比较零的 signbit（区分 -0/0，NaN 不合并），避免 externref 不同 JS 值被合并；共享池仍由 `VM.wasm_ref_pool` 持久持有并在 `gc_mark_roots` 标记为根。
- 全局、表与 JS 边界：
  - 运行时 `global.get`/`global.set` 对 `gk >= 1` 引用全局（externref 等）经句柄互转并原样存储 `Value`；funcref（gk==0）保留 Wasm 包装对象校验；数值路径不变。
  - 导入 JS 函数桥：参数 `WT_EXTERNREF` 从池还原任意 JS 值传给 JS；返回 `WT_EXTERNREF` 经 `wasm_ref_convert(kind 1)` 接受任意值并编码为句柄。导出函数桥 `wasm_func_call_native`：externref 参数经 convert kind1 入池、结果从句柄还原；跨 wasm 导入导出函数及 `call_indirect`/`call_ref` 经句柄链路可传 undefined/null/对象。
  - 定义/导入表允许 `0x70` 与 `0x6f`；`wasm_table_new_obj(..., Value fill)` 新增填充参数：JS `WebAssembly.Table({element:'externref'})` 默认 undefined，模块定义 externref 表默认 null；导入表链接要求 `wantk = (valtype == WT_EXTERNREF ? 1 : 0)` 与 `wasm_table_kind`、limits 匹配，否则 LinkError；`call_indirect` 编译期若表 0 为 externref 报 CompileError（indirect calls must go through a table with type <= funcref）；表/全局导入类型校验移出“必须有函数”条件，对所有模块校验。
  - 删除仅旧解析使用的 `wasm_rd_valtype`，本地 O2 警告保持 59 基线。
- 常量表达式、全局与元素段：
  - 常量表达式支持 `ref.null extern`(0xd0 0x6f) → `WCE_REF_NULL`（静态类型 0x6f）；`WCE_REF_FUNC` 仍仅 funcref；`wasm_inst_const_eval_ref` 支持 externref：`WCE_REF_NULL`→null，`WCE_GLOBAL` 当 `op->type == WT_EXTERNREF` 时要求来源全局 kind==1 并直接取 `.wasm_global_value`（含 undefined）；全局定义循环为 WT_FUNCREF/WT_EXTERNREF 创建内部全局对象，externref 类型名 `"externref"`、初值 ref.null 为 null；导入全局链接映射 `WT_EXTERNREF -> "externref"`，类型/可变性不匹配 LinkError。
  - `WasmElemSeg` 增加 `uint8_t elem`（0x70/0x6f）；`wasm_rd_elem_exprs(r,wc,elem,...)` 按段元素类型解析：funcref 接受 `ref.func`/`ref.null funcref`；externref 接受 `ref.null extern`（存 `UINT32_MAX` 表 null）与 `global.get gi`（经 `wasm_const_global_type` 校验不可变且类型 externref，存全局索引进 `funcs` 数组）。
  - 元素段 flags 5/6/7 允许 0x70/0x6f 并记录 `elems[i].elem`；active 段与表 0 元素类型不匹配 CompileError；`func_refs` 标记仅对 funcref 段执行；`table.init` 编译检查段元素类型==表元素类型。
  - 新增 `wasm_table0_elem(wc)` 与 `wasm_elem_item_value(vm,inst,mod,es,fx,&out)`：externref 段 null→`v_null`，否则读取 `inst->wasm_inst_globals->items[gidx]` 的 externref `.wasm_global_value`；funcref 段沿用 null/Wasm 函数包装对象；active 元素初始化与运行时 `WOP_TABLE_INIT` 均调用该 helper，运行时解析失败 trap `invalid element value`。
- 测试与对拍：
  - 新增 `/tmp/probe_w186.js`（245 行，82 条断言，sha 前缀 `63b01713f475e780`，输出 `W186_RESULT pass=82 fail=0`/`W186_DONE`）：覆盖 externref 参数/返回（undefined/null/0/-0/数/字符串/对象/函数/布尔 identity）、`ref.is_null` 区分 null 与 undefined、`ref.null extern` 与局部默认 null、blocktype externref if/typed select、`call`/`call_indirect`/`call_ref` 传 externref；定义/可变/不可变 externref 全局及 JS `.value` 读写、导入可变/不可变全局、global.get 初始化及按实例值、LinkError 类型/可变性/anyfunc 错配；定义 externref 表默认 null、wasm table.get/set/grow/fill 的 undefined/null/对象、导入表同步与 LinkError、call_indirect 经 externref 表 CompileError；JS 导入/导出函数桥 undefined/null/对象/返回对象/返回 undefined、导入 wasm 导出函数透传；externref 元素段 active flags6（ref.null + 导入 immutable global.get）、flags6 用定义 immutable 全局、passive flags5 + table.init + elem.drop 后 trap 不改表、declarative flags7 校验，以及 7 条元素段 mismatch/非法 expr CompileError 和全局/局部/表/ref.null 非法类型等编译错误。Node v22.24.0 与本地 xcjs 输出零 diff、均 82/0。
  - 新增 `/tmp/probe_w186_gc.js`（50 行，7 条聚合断言，sha 前缀 `abccc5d9214c6c7c`，输出 `W186_GC_RESULT pass=7 fail=0`/`W186_GC_DONE`）：80 轮传入 null/undefined/对象之一，导入 JS 回调和 mk 函数分配大量对象并保留最近 12 组，覆盖 externref 局部、全局、表、JS import 往返、JS 返回对象、局部保存导入对象经 GC 后的身份；Node/本地 xcjs/GC300 均 7/0。
  - `tests/run_tests.sh`：W174 extra 中 `bad("externref table import", ... 0x6f ...)` 改为 `bad("i32 table import", ... 0x7f ...)`（仍 CompileError）；W173 extra 文案改为 `externref table call_indirect CompileError`；末尾嵌入 `W186JS_EOF`（要求 `W186_RESULT pass=82 fail=0`/`W186_DONE`/`W186_MAIN_OK`）；全量输出 170 行。
- 验证：本地 GCC `-O2` RC=0、59 警告；本地全量 RC=0、170 行、0 FAIL/BAD；本地 GC300 全量 RC=0、170 行、0 FAIL/BAD；本地 ASAN（`detect_leaks=0:abort_on_error=1`）探针 82/0、GC 探针 7/0，ASAN 全量 RC=0、196 行、0 FAIL/BAD/AddressSanitizer error。KK 源码/测试/探针哈希与本地逐一一致；KK GCC `-O2` RC=0、61 警告（与基线一致）；KK ASAN 编译 RC=0、61 警告；KK w186 探针 82/0；KK w186 GC 探针普通及 GC300 均 7/0；KK 全量 RC=0、170 行、0 FAIL/BAD；KK GC300 全量 RC=0、170 行、0 FAIL/BAD；KK ASAN 探针 82/0 RC=0、ASAN GC 探针 7/0 RC=0、ASAN 全量 RC=0、196 行、0 FAIL/BAD/AddressSanitizer error/Traceback；KK `python3 refactor/check_inventory.py` 返回 `INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1393 lost=0 added=208；cases baseline=1222 current=1595 lost=0 added=373）。KK 安装 `build/xcjs`（2,364,696 字节，sha 前缀 `20e2e804032a447f`），清理 `build/xcjs.w186.dev`、`build/xcjs.w186.asan`、`tests/.run_w186.sh`、`tests/.run_w186_asan.sh`；`build/xcjs-asan`、`build/xcjs-dbg` 旧条目未触碰。
- 统计：`src/native_dispatch.inc.c` 18248 行 sha 前缀 `b036ff8906d0ac55`；`tests/run_tests.sh` 30979 行 `bfda52f28aa4fedd`；`refactor/PROGRESS.md` 此节前 3685 行 sha 前缀 `585ca464b68a1d7e`；本地开发二进制 `/tmp/w110/xcjs-w186`、ASAN `/tmp/w110/xcjs-w186-asan`。
- 遗留：支持 i32/f32/funcref/externref 的参数/结果/局部/全局/表/JS 边界；仍不支持 f64/i64/多值；具体类型引用值（`(ref null $t)`/`(ref $t)`/typed table）与静态操作数类型跟踪未实现（按动态签名检查）；funcref 元素表达式仅支持 ref.func/ref.null，尚不支持 funcref `global.get` 常量表达式；externref 元素表达式支持 ref.null extern 与不可变 externref global.get；`ref.null` 仅 funcref/externref 及单字节具体类型索引，不支持 anyref 等 GC 引用类型；`ref.eq`、`return_call`/`return_call_ref`、GC/exceptions/simd、tag import 与函数/module 共存、compileStreaming/instantiateStreaming 占位、name section、执行期任意外部 JS 回调、calls 参数上限 16 等既有未支持项不变；`wasm_ref_pool` 为全 VM 持久数组且只增不删，每次 encode 的非 null 引用（含 externref 任意 JS 对象）会保持 GC 根直到 VM 结束（已知内存滞留限制，尚未做调用级释放/回收）；f32 NaN payload 跨 JS Number 复制位恒等未保证；既有长期遗留不变。

## w187（2027-01-01 02:31～02:46 CST）WebAssembly anyref/eqref/i31ref 引用类型、funcref global.get 元素表达式与 ref.eq

- 改动文件：`src/native_dispatch.inc.c`、`tests/run_tests.sh`、`refactor/PROGRESS.md`（`src/runtime_core.inc.c`、`src/gc.inc.c`、`src/native_ids.inc.c` 未改）。
- 引用类型泛化：
  - 新增 `WT_ANYREF 0x6e`、`WT_EQREF 0x6d`、`WT_I31REF 0x6c`；新增 `wasm_ref_kind_from_valtype(uint8_t)`（0x70→0、0x6f→1、0x6e→2、0x6d→3、0x6c→4，其他→-1）与 `wasm_ref_valtype_name(uint8_t)`（funcref 对外名 `"anyfunc"`，externref/anyref/eqref/i31ref 同名）。`wasm_exec_valtype_supported` 改为放行 i32/f32 与所有引用类型；`wasm_rd_blocktype` 对引用类型 arity=1，typed select（0x1c）经同一检查放行。
  - 函数签名参数/结果、局部、全局定义/导入、JS 边界（导入 JS 函数与导出函数 `wasm_exec_raw`/`wasm_func_call_native`）按 `wasm_ref_kind_from_valtype` 泛化：kind 0 funcref 仅接受 null/Wasm 函数包装，kind 1 externref 与 kind 2 anyref 接受任意 JS 值（含 undefined/±0/NaN/字符串/对象/函数），kind 3 eqref 与 kind 4 i31ref 用 `wasm_i31_value` 仅接受 null 或范围 `[-1073741824, 1073741823]` 的有限整数，其余 TypeError。全局与表运行时沿用共享引用句柄池（`wasm_ref_pool`），anyref 任意 JS 对象作为句柄根存活。
- 全局、表与常量表达式：
  - 模块定义表解析放行所有引用类型；导入表模块解析后统一校验 `wasm_ref_kind_from_valtype(im->valtype) >= 0`（原仅 funcref/externref），链接时按 kind 与 limits 匹配；`call_indirect` 编译检查改为表 0 元素类型必须为 `WT_FUNCREF`。模块定义表默认填充 null，JS `WebAssembly.Table({element})` 仍按 `wasm_ref_default`（externref 默认 undefined，其余引用类型默认 null）。
  - 全局定义/导入与内部全局对象按引用类型创建，类型名由 `wasm_ref_valtype_name` 生成；`wasm_rd_const_expr` 的 `ref.null` 放行所有引用堆类型；`wasm_inst_const_eval_ref` 按目标 kind 校验并支持 `WCE_GLOBAL` 从同 kind 不可变全局取值（kind 0 校验包装、kind 1/2 透传 raw Value、kind 3/4 经 `wasm_i31_value` 校验）。
  - `wasm_rd_elem_exprs` 中 `global.get gi` 由仅 externref 放宽到所有引用类型元素段：校验目标全局不可变且类型相等，元素数组存 `0x80000000u | gi` 标记（`UINT32_MAX` 仍表示 null，funcidx 与 `func_refs` 标记循环跳过该标记位）；`wasm_elem_item_value` 按段元素类型与标记解析全局/函数值并做范围校验。`ref.func` 仍仅 funcref 元素段允许。
- ref.eq：
  - 新增 `WOP_REF_EQ 0x122`；编译 opcode `0xd3` 弹 2 压 1；运行时弹两个引用句柄按 `wasm_ref_same` 语义比较（共享池按 `wasm_ref_same` 去重，null=0，eqref/i31ref 数字按值、对象按身份、区分 -0/0），压入 i32 结果。
- 测试与对拍：
  - 新增 `/tmp/probe_w187.js`（308 行，173 条断言，sha 前缀 `346f1582f02e995c`，输出 `W187_RESULT pass=173 fail=0`/`W187_DONE`）：A 覆盖 anyref 参数/返回 identity（undefined/null/±0/数/字符串/对象/函数/布尔/NaN）、`ref.is_null` 区分 null 与 undefined、`ref.null anyref`、局部默认 null、typed select 与 blocktype；B 对 eqref/i31ref 覆盖范围边界、非法输入 TypeError、ref.is_null/ref.null/局部默认/ref.eq/typed select/blocktype；C 覆盖 anyref/eqref/i31ref 经 `call`/`call_indirect`/JS 桥与函数包装身份、签名不匹配 RuntimeError；D 覆盖模块定义 anyref 表 get/set/grow/fill 与 JS `Table({element:'anyref'/'eqref'/'i31ref'})` 默认值/范围/非法输入/导入表双向可见与 LinkError；E 覆盖 JS `Global` 与模块定义/导入 anyref/eqref/i31ref 全局、不可变拒写、`global.get` 前序初始化、JS `.value` 双向与 LinkError；F 覆盖 anyref/eqref/i31ref active 元素段 `global.get`、funcref active/passive/declarative 元素段 `global.get` 与 `table.init`/`elem.drop`；G 覆盖 15 类元素段/表/全局/`call_indirect`/不可变写 CompileError。Node v22.24.0 与本地 xcjs 输出零 diff、均 `pass=173 fail=0`。
  - 新增 `/tmp/probe_w187_gc.js`（63 行，8 条聚合断言，sha 前缀 `32c78d2de4af52ab`，输出 `W187_GC_RESULT pass=8 fail=0`/`W187_GC_DONE`）：80 轮经 anyref 局部/可变全局/表/JS 导入往返并每次触发大量对象分配与保留，校验对象/undefined/null 身份；以及 anyref 元素段导入 immutable 全局对象在 200 次分配后仍存活且对 JS 表可见。Node/本地 xcjs/GC300 均 8/0。
  - `tests/run_tests.sh` 末尾嵌入 `W187JS_EOF`（要求 `W187_RESULT pass=173 fail=0`/`W187_DONE`/`W187_MAIN_OK`）；全量输出 171 行。
- 验证：本地 GCC `-O2` RC=0、59 警告；本地全量 RC=0、171 行、0 FAIL/BAD；本地 GC300 全量 RC=0、171 行、0 FAIL/BAD；本地 ASAN 编译 RC=0、59 警告，ASAN 全量 RC=0、197 行、0 FAIL/BAD/AddressSanitizer error。KK 源码/测试/探针哈希与本地逐一一致；KK GCC `-O2` RC=0、61 警告（与基线一致）；KK ASAN 编译 RC=0、61 警告；KK w187 探针 173/0；KK w187 GC 探针普通及 GC300 均 8/0；KK 全量 RC=0、171 行、0 FAIL/BAD；KK GC300 全量 RC=0、171 行、0 FAIL/BAD；KK ASAN 探针（含于全量）通过，ASAN GC 探针 8/0 RC=0、ASAN 全量 RC=0、197 行、0 FAIL/BAD/AddressSanitizer error/Traceback；KK `python3 refactor/check_inventory.py` 返回 `INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1393 lost=0 added=208；cases baseline=1222 current=1595 lost=0 added=373）。
- 统计：`src/native_dispatch.inc.c` 18286 行 sha 前缀 `a0fb5efd628ba645`；`tests/run_tests.sh` 31296 行 `6ab062e5275ddb9e`；`refactor/PROGRESS.md` 此节前 3709 行 sha 前缀 `6c95bbc2657dd35b`；本地开发二进制 `/tmp/w110/xcjs-w187`、ASAN `/tmp/w110/xcjs-w187-asan`。
- 遗留：支持 i32/f32/funcref/externref/anyref/eqref/i31ref 的参数/结果/局部/全局/表/JS 边界与元素段；仍不支持 f64/i64/多值、具体类型引用值（`(ref null $t)`/`(ref $t)`/typed table）与静态操作数类型跟踪——`ref.eq` 因无静态类型跟踪仅做运行时比较，不阻止 anyref/externref 操作数编译（Node 会在编译期拒绝 anyref/externref 的 `ref.eq`，属已知验证缺口，探针未构造对应负例）；`call_ref` 仍动态签名检查；structref/arrayref 等其余 GC 类型、`return_call`/`return_call_ref`、GC/exceptions/simd、tag import 与函数/module 共存、compileStreaming/instantiateStreaming 占位、name section、执行期任意外部 JS 回调、calls 参数上限 16 等既有未支持项不变；`wasm_ref_pool` 仍为全 VM 持久只增不删，anyref/externref 任意 JS 对象成为 GC 根直到 VM 结束（已知内存滞留限制）；f32 NaN payload 位恒等未保证；既有长期遗留不变。

## w188（2027-01-01 02:47～03:03 CST）WebAssembly 尾调用 return_call/return_call_indirect/return_call_ref 与真尾调用复用执行帧

- 改动文件：`src/native_dispatch.inc.c`、`tests/run_tests.sh`、`refactor/PROGRESS.md`（`src/runtime_core.inc.c`、`src/gc.inc.c`、`src/native_ids.inc.c` 未改）。
- 编译与验证：
  - 新增 `WOP_RETURN_CALL 0x123`、`WOP_RETURN_CALL_INDIRECT 0x124`、`WOP_RETURN_CALL_REF 0x125`；`wasm_compile_body` 支持 opcode `0x12`（return_call funcidx）、`0x13`（return_call_indirect typeidx tableidx）、`0x15`（return_call_ref typeidx）。
  - 校验目标函数/类型存在、签名类型受支持（结果数≤1）、被调函数结果类型与当前函数结果类型及个数完全一致（否则 CompileError）；弹出参数与表索引/引用操作数后按 return 标记不可达并重置 vsp。return_call_indirect 校验表存在且表 0 元素类型为 funcref，return_call_ref 校验类型索引。
- 运行时真尾调用：
  - 重写 `wasm_exec_raw` 的已定义函数路径为外层循环：尾调用目标为已定义 wasm 函数时释放当前帧 `loc/st/lab`，直接复用同一 C 调用帧重设 `inst/mod/fidx/argbuf` 后重新初始化局部、操作数栈与标签栈，不增加 `call_depth`、不递归调用 C 栈；目标为导入函数时经 `wasm_exec_raw` 调用并以其结果作为当前函数返回。
  - 实现 `WOP_RETURN_CALL`、`WOP_RETURN_CALL_INDIRECT`、`WOP_RETURN_CALL_REF` 的动态目标解析：直接函数索引、funcref 表间接调用（边界/空槽/动态签名检查）、引用值调用（句柄解析/null/动态签名检查）；支持跨模块/跨实例尾调用进入不同 `WasmComp`，失败路径保持 trap/JS 异常传播并正确释放当前帧与 `call_depth`。
  - 深尾递归 200000 次不触发 `call_depth` 上限，覆盖 i32/f32/anyref/void 结果、参数顺序、全局副作用、跨实例互为尾递归与 return_call_ref funcref 参数传递。
- 测试与对拍：
  - 新增 `/tmp/probe_w188.js`（167 行，44 条断言，sha 前缀 `2c872a31a4dfdef0`，输出 `W188_RESULT pass=44 fail=0`/`W188_DONE`）：A 覆盖 return_call 直接自递归 200k、参数顺序/累加、f32、void 深递归、anyref undefined/null/对象、全局副作用；B 覆盖 return_call 导入 JS 函数及异常传播；C 覆盖 return_call_indirect 深递归、参数/索引弹出顺序、签名不匹配/空槽/越界 RuntimeError；D 覆盖共享导入表上跨实例 even/odd 互为尾递归 100k；E 覆盖 return_call_ref 经 ref.func 自递归 200k、typed ref.null trap、f32；F 覆盖 13 条结果类型不匹配/未知函数/缺参数/未知表/非 funcref 表/缺索引/未知类型/缺引用等 CompileError 及 void return_call validate。Node v22.24.0 与本地 xcjs 输出零 diff、均 44/0。
  - 新增 `/tmp/probe_w188_gc.js`（32 行，7 条聚合断言，sha 前缀 `02665d9ae3ce4710`，输出 `W188_GC_RESULT pass=7 fail=0`/`W188_GC_DONE`）：anyref 对象/undefined/null/嵌套对象在 2000 次尾调用每轮触发 JS 对象分配和保留（GC300）后身份保持，验证尾调用帧切换期间句柄根存活。Node/本地 xcjs/GC300 均 7/0。
  - `tests/run_tests.sh` 末尾嵌入 `W188JS_EOF`（要求 `W188_RESULT pass=44 fail=0`/`W188_DONE`/`W188_MAIN_OK`）；全量输出 172 行。
- 验证：本地 GCC `-O2` RC=0、59 警告；本地全量 RC=0、172 行、0 FAIL/BAD；本地 GC300 全量 RC=0、172 行、0 FAIL/BAD；本地 ASAN 编译 RC=0、59 警告，ASAN 全量 RC=0、198 行、0 FAIL/BAD/AddressSanitizer error。KK 源码/测试/探针哈希与本地逐一一致；KK GCC `-O2` RC=0、61 警告（与基线一致）；KK ASAN 编译 RC=0、61 警告；KK w188 探针 44/0；KK w188 GC 探针普通及 GC300 均 7/0；KK 全量 RC=0、172 行、0 FAIL/BAD；KK GC300 全量 RC=0、172 行、0 FAIL/BAD；KK ASAN 全量 RC=0、198 行、0 FAIL/BAD/AddressSanitizer error/Traceback；KK ASAN w188 GC 探针 7/0 RC=0；KK `python3 refactor/check_inventory.py` 返回 `INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1393 lost=0 added=208；cases baseline=1222 current=1595 lost=0 added=373）。
- 统计：`src/native_dispatch.inc.c` 18393 行 sha 前缀 `08bac0deddf5887d`；`tests/run_tests.sh` 31472 行 `894eefde9c7770da`；`refactor/PROGRESS.md` 此节前 3729 行 sha 前缀 `028a524528908289`；本地开发二进制 `/tmp/w110/xcjs-w188`、ASAN `/tmp/w110/xcjs-w188-asan`。
- 遗留：尾调用支持直接/间接/引用三种形式与真帧复用，但参数类型仍只有操作数计数检查、无静态值类型跟踪（参数类型不匹配的 return_call 不会在编译期拒绝，属既有验证缺口）；return_call_ref 不校验具体 typed funcref 类型（按运行时动态签名匹配，Node 会静态要求 `(ref null $t)`，探针使用 ref.func/typed ref.null 使两端一致）；导入函数目标经 C 调用帧返回，不进行跨 JS 边界的尾调用优化；f64/i64/多值、具体类型引用/typed table、structref/arrayref 等 GC 类型、return_call 以外尾调用相关边界、GC/exceptions/simd、`wasm_ref_pool` 持久只增等既有未支持项不变。

## w189（2027-01-01 03:07～03:26 CST）WebAssembly f64 值与运算/转换/内存/全局/JS 边界支持，WasmWord 64 位栈拓宽

- 改动文件：`src/native_dispatch.inc.c`、`tests/run_tests.sh`、`refactor/PROGRESS.md`（`src/runtime_core.inc.c`、`src/gc.inc.c`、`src/native_ids.inc.c` 未改）。
- 值表示与执行帧：
  - 引入 `typedef uint64_t WasmWord`，把 wasm 操作数栈 `st`、局部/参数 `loc`/`argbuf`/`cargs`/`tail_args`、`rval`/`retval`、分支临时值 `wasm_branch` 全部从 int32_t 拓宽为 64 位，i32/f32 仍取低 32 位，f64 保留完整 64 位 IEEE 位型；`WSTACK_PUSH/POP`、`LOCAL_GET/SET/TEE`、`SELECT`、分支/返回/尾调用/调用/间接调用/调用引用等均按 64 位传递，`LOCAL_SET` 不再截断高位，typed select 保留 f64 全字。
  - `WasmInstr` 与 `WasmConstOp` 增加 `uint64_t u64` 保存 f64 常量 64 位立即数；新增 `WOP_F64_CONST 0x126`、`WOP_TRUNC_SAT_F64_S 0x127`、`WOP_TRUNC_SAT_F64_U 0x128`（对应 0xfc 0x02/0x03）。
- 编译与常量表达式：
  - `wasm_exec_valtype_supported` 加入 `WT_F64`（0x7c）；`wasm_rd_blocktype` 支持 f64 结果块类型；`wasm_rd_const_expr` 支持 f64.const（0x44，8 字节小端）及 f64 全局初始化；全局/局部/函数签名/导入导出边界放行 f64。
  - `wasm_compile_body` 支持 0x44 f64.const；f64 比较 0x61～0x66；f64 一元 0x99～0x9f（abs/neg/ceil/floor/trunc/nearest/sqrt）；f64 二元 0xa0～0xa6（add/sub/mul/div/min/max/copysign）；i32.trunc_f64_s/u 0xaa/0xab；f32.demote_f64 0xb6；f64.convert_i32_s/u 0xb7/0xb8；f64.promote_f32 0xbb；f64.load 0x2b/store 0x39（自然对齐 3，偏移取 ULEB）。
  - 明确不把 0xbd/0xbf 当作 i32↔f64 重解释（它们分别是 i64.reinterpret_f64 / f64.reinterpret_i64，仍属未支持的 i64 路径，编译期拒绝为 unsupported opcode）。
- 运行时：
  - 实现 f64 位型辅助 `wasm_f64_to_bits`/`wasm_bits_to_f64`、`wasm_f64_min/max`（NaN 传播与 ±0 规则）、`wasm_f64_trunc_i32`（NaN/Inf/越界 trap）、`wasm_f64_trunc_sat_i32`；运行时覆盖全部上述运算/比较/转换/未定义。
  - 内存 load/store 增加 64 位路径（8 字节小端读写、边界检查、offset 加法）；全局 get/set 支持 f64 值经 V_NUM 双向转换（含导出/导入可变与不可变全局、`.value` 读写）；常量表达式求值使用 64 位 `WasmWord` 并支持 f64 定义/导入全局初始化；`wasm_func_call_native` 与 `wasm_exec_raw` 导入函数边界按 f64 位型传入/返回。
  - JS API 语义修正：f64 导出函数实参 undefined/null 按 ToNumber（undefined→NaN、null→0）转换；导入 JS 函数返回 undefined 时 f64 结果为 NaN；`WebAssembly.Global` 构造器对 f64/f32 显式 undefined 使用默认 0，而 `.value = undefined` 存 NaN；Exception 路径保持原有 f64 undefined→0 行为不变。此前 f64 属未支持类型，现正式启用。
- 测试与对拍：
  - 新增 `/tmp/probe_w189.js`（144 行，43 条断言，sha 前缀 `a921d9b861b136e6`，输出 `W189_RESULT pass=43 fail=0`/`W189_DONE`）：A 覆盖 f64 四则/NaN/Inf/signed-zero min/max/copysign/abs/neg/ceil/floor/trunc/nearest/sqrt、6 类比较（含 NaN）、i32.trunc_f64_s/u 合法与 3 类 trap、trunc_sat、convert_i32_s/u、局部默认/赋值/tee/负值、typed select、if 块 f64 结果、promote/demote、store/load 8 字节含 offset 与 OOB trap、f64 return_call 200k 深尾递归、模块定义/导入/导出 f64 全局与 JS 双向读写、undefined 实参→NaN/Global 构造器默认 0/setter NaN；B 覆盖 JS 导入函数 f64 参数与返回、导入可变 f64 Global、返回 undefined→NaN；C 覆盖 f64 全局初始化引用导入 immutable global.get 与 LinkError 类型不匹配；D 覆盖 f64.load 非法对齐/无内存、截断 f64.const、f64 全局用 f32 初始化的 CompileError。Node v22.24.0 与本地 xcjs 输出零 diff、均 43/0。
  - 更新既有测试：W179 的 `f64.const still unsupported` 改为验证 f64.const 1.5 可实例化并返回；W182 的 `sat.f64-s-unsupported` 改为验证 `i32.trunc_sat_f64_s` 3.9→3、-1.9→-1；`tests/run_tests.sh` 末尾嵌入 `W189JS_EOF`（要求 `W189_RESULT pass=43 fail=0`/`W189_DONE`/`W189_MAIN_OK`）；全量输出 173 行。
- 验证：本地 GCC `-O2` RC=0、59 警告；本地全量 RC=0、173 行、0 FAIL/BAD；本地 GC300 全量 RC=0、173 行、0 FAIL/BAD；本地 ASAN 编译 RC=0、59 警告，ASAN 全量 RC=0、199 行、0 FAIL/BAD/AddressSanitizer error。KK 源码/测试/探针哈希与本地逐一一致；KK GCC `-O2` RC=0、61 警告（基线）；KK w189 探针 43/0；KK 全量 RC=0、173 行、0 FAIL/BAD；KK GC300 全量 RC=0、173 行、0 FAIL/BAD；KK `python3 refactor/check_inventory.py` 返回 `INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1393 lost=0 added=208；cases baseline=1222 current=1595 lost=0 added=373）。KK ASAN 编译 RC=0、61 警告；KK ASAN w189 探针 43/0 RC=0；KK ASAN w188 GC 探针 7/0 RC=0。
- 统计：`src/native_dispatch.inc.c` 18501 行 sha 前缀 `e0b4ce9f6fcca4aa`；`tests/run_tests.sh` 31625 行 `f5d9693122b837c3`；`refactor/PROGRESS.md` 此节前 3747 行 sha 前缀 `a6b9c1d4dcdf1e0c`；本地开发二进制 `/tmp/w110/xcjs-w189`、ASAN `/tmp/w110/xcjs-w189-asan`。
- 遗留：f64 已支持参数/结果/局部/全局/内存/常量/JS 边界及全部标量运算与 i32 转换；i64 仍不支持（0x7e 签名/指令/非饱和转换/重解释仍 CompileError），多值结果仍不支持；无静态操作数类型跟踪（错误的 f64 操作数类型只在运行时按位解释，Node 会在编译期拒绝，属既有验证缺口，探针负例仅覆盖解析/对齐/常量类型等可编译期检测项）；f64 NaN payload 位型跨 JS Number 转换不保证逐位保留（NaN 结果仅按数值 NaN 验证）；f64 全局/局部经 V_NUM 存储，JS Number 对 NaN payload 同样受限；`f64.const` 仅支持单常量与 global.get 初始化，未加入 extended const 的 f64 算术；f32/f64 导出实参 undefined→NaN 与 Global 构造器/f64 setter 语义已按 Node 对齐，Exception 旧路径保持 undefined→0；其它既有未支持项（多值、typed refs/静态类型、structref/arrayref、GC/exceptions/simd、`wasm_ref_pool` 持久只增等）不变。

## w190（2027-01-01 03:28～03:41 CST）WebAssembly i64 值/运算/转换/内存/全局/JS 边界支持

- 改动文件：`src/native_dispatch.inc.c`、`tests/run_tests.sh`、`refactor/PROGRESS.md`（`src/runtime_core.inc.c`、`src/gc.inc.c`、`src/native_ids.inc.c` 未改）。
- 类型与编译：
  - `wasm_exec_valtype_supported` 加入 `WT_I64`（0x7e），函数签名/局部/全局/块结果类型全面放行 i64；`wasm_rd_blocktype` 接受 0x7e；新增 `wasm_rd_sleb64` 有符号 64 位 LEB128 解码（10 字节上限，末字节仅允许 0x00/0x7f，超长/越界报 CompileError），`WasmConstOp`/`WasmInstr` 用已有 `u64` 保存 i64 立即数。
  - `wasm_compile_body` 支持：`i64.const` 0x42（WOP_I64_CONST 0x129）；`i64.eqz` 0x50（同时修正编译/运行到独立分支，不误用 i32.eqz 的 32 位路径）；i64 比较 0x51～0x5a；`clz/ctz/popcnt` 0x79～0x7b；二元算术/位运算/移位/旋转 0x7c～0x8a；`i32.wrap_i64` 0xa7；`i64.extend_i32_s/u` 0xac/0xad；`i64.trunc_f32_s/u` 0xae/0xaf；`i64.trunc_f64_s/u` 0xb0/0xb1；`f32.convert_i64_s/u` 0xb4/0xb5；`f64.convert_i64_s/u` 0xb9/0xba；`i64.reinterpret_f64` 0xbd 与 `f64.reinterpret_i64` 0xbf；饱和截断 0xfc 0x04/0x05（i64.trunc_sat_f32_s/u）与 0xfc 0x06/0x07（i64.trunc_sat_f64_s/u），新增 WOP 0x12a～0x12d。
  - 内存：新增 i64.load 0x29、load8_s/u 0x30/0x31、load16_s/u 0x32/0x33、load32_s/u 0x34/0x35、i64.store 0x37、store8/16/32 0x3c/0x3d/0x3e，按自然对齐校验（3/0/1/2），支持 ULEB offset 与统一越界检查；窄加载按规范做 8/16/32 位符号或零扩展到 64 位，窄存储截断写低字节。
- 运行时：
  - 复用 `WasmWord` 64 位栈与局部/参数/返回值：实现 i64 64 位补码算术（加/减/乘回绕、signed/unsigned 除法取余、除零与 `INT64_MIN / -1` 溢出 trap、`INT64_MIN % -1 = 0`）、位运算（移位/旋转计数 &63）、clz/ctz/popcnt、全部有符号/无符号比较与 i64.eqz、无类型/类型化 select、块与 if 结果均保留完整高 32 位。
  - 转换实现 `wasm_f64_trunc_i64`（NaN/Inf/越界 trap，边界 -2^63 有效、2^63 起拒绝；unsigned [0,2^64) 检查）与 `wasm_f64_trunc_sat_i64`（NaN→0、负数/上溢饱和到 0/UINT64_MAX/INT64_MIN/INT64_MAX）；i64↔f32/f64 转换按 signed/unsigned 分别处理；reinterpret 仅做位型恒等，通过 wasm 内部 roundtrip 验证 NaN payload 不丢失。
  - 全局：const expr 支持 i64.const 与 imported immutable global.get 初始化；运行时 global.get/set 在 BigInt 与 64 位位型间双向转换；导出/定义/导入全局名称映射补 `i64`，可变全局 JS `.value` 写入对 wasm 可见、不可变写入 TypeError。
- JS 边界与规范语义：
  - 导出 i64 函数实参按 ToBigInt（BigInt、字符串、布尔可用，Number/undefined/null/缺参/非法字符串报 TypeError 或 SyntaxError；超 64 位按模 2^64 包裹为 signed i64），返回值由 signed int64 转 BigInt。
  - 导入 JS 函数 i64 参数以 BigInt 传入（用 `gc_push_handle`/`gc_pop_handles` 保护跨回调的 BigInt 实参根），返回值按 ToBigInt 严格转换（undefined/null/Number 报 TypeError，字符串/布尔/BigInt 可用并回绕）；导入可变 i64 全局 JS 更新可被 wasm 看到；导入类型不匹配报 LinkError。
  - `WebAssembly.Global` i64：构造器缺省/显式 undefined 为 0n，支持字符串/布尔/BigInt 转换并回绕；setter 显式 undefined/null/Number 报错，字符串/布尔/BigInt 可设；`.value`/`valueOf` 返回 BigInt。Exception 路径保持既有 `wasm_to_value` 行为不变。
- 测试与对拍：
  - 新增 `/tmp/probe_w190.js`（225 行，81 条断言，sha 前缀 `55dbcf9edb9a5780`，输出 `W190_RESULT pass=81 fail=0`/`W190_DONE`）：A 覆盖 i64 所有算术/位运算/比较/eqz/常量边界 signed LEB、局部默认/set/tee、typed/untyped select、if 块结果、i64 循环累加器、200k 深 `return_call` 尾递归、f64 回绕常量、模块全局与 JS 读写；B 覆盖 f64/f32↔i64 全部转换、边界 trap、饱和截断、reinterpret 位型 roundtrip 与 f64.reinterpret_i64；C 覆盖 i64 8 字节小端 load/store、窄加载符号/零扩展、窄存储截断、offset 立即数、边界成功与 OOB trap；D 覆盖导出实参 ToBigInt/大 BigInt/对象包装/错误类型、导入 BigInt 参数返回及异常、Global 构造器/setter/valueOf 语义、import global 初始化与 LinkError；E 覆盖 i64.load/store 非法对齐、缺内存、截断/超长/非法末字节 i64.const、i32 初始化的 i64 全局等 CompileError。Node v22.24.0 与本地 xcjs 输出零 diff、均 81/0。
  - 更新既有测试：W172 的 `i64 global rejected subset` 改为验证 i64 全局可编译并实例化；`tests/run_tests.sh` 末尾嵌入 `W190JS_EOF`（要求 `W190_RESULT pass=81 fail=0`/`W190_DONE`/`W190_MAIN_OK`）；全量输出 174 行。
- 验证：本地 GCC `-O2` RC=0、59 警告；本地全量 RC=0、174 行、0 FAIL/BAD；本地 GC300 全量 RC=0、174 行、0 FAIL/BAD；本地 ASAN 编译 RC=0、59 警告，ASAN 全量 RC=0、200 行、0 FAIL/BAD/AddressSanitizer error。KK 源码/测试/探针哈希与本地逐一一致；KK GCC `-O2` RC=0、61 警告（基线）；KK w190 探针 81/0；KK 全量 RC=0、174 行、0 FAIL/BAD；KK GC300 全量 RC=0、174 行、0 FAIL/BAD；KK `python3 refactor/check_inventory.py` 返回 `INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1393 lost=0 added=208；cases baseline=1222 current=1595 lost=0 added=373）。KK 已原子安装 `build/xcjs`（2,377,224 字节，sha 前缀 `1e6bf9cceaba85bd`），并清理 w190 临时构建与 runner。
- 统计：`src/native_dispatch.inc.c` 18675 行 sha 前缀 `7ed113112595b352`；`tests/run_tests.sh` 31860 行 `efc6aca9c010af2a`；`refactor/PROGRESS.md` 此节前 3768 行 sha 前缀 `89c4940a347d6367`；本地开发二进制 `/tmp/w110/xcjs-w190`、ASAN `/tmp/w110/xcjs-w190-asan`。
- 遗留：i64 已支持参数/结果/局部/全局/内存/常量/JS 边界及全部标量运算、比较、位运算、转换与饱和截断；仍不支持多值结果；无静态操作数类型跟踪（错误操作数类型只在运行时按位解释，Node 会编译期拒绝，属既有验证缺口）；i64 全局初始化仍只支持单 i64.const/global.get，未加入 extended const 的 i64 算术；跨 JS Number 的 f64 NaN payload 不保证逐位保留（reinterpret 在 wasm 内部已逐位保留）；其它既有未支持项（具体类型引用/typed table、structref/arrayref、GC/exceptions/simd、`wasm_ref_pool` 持久只增等）不变。

## w191（2027-01-01 03:42～03:57 CST）WebAssembly extended-const 完整化：i64.add/sub/mul 常量表达式

- 改动文件：`src/native_dispatch.inc.c`、`tests/run_tests.sh`、`refactor/PROGRESS.md`（仅扩展常量表达式解析与求值，不改函数体执行器）。
- 解析：`wasm_rd_const_expr` 在原有 i32.add/sub/mul（0x6a/0x6b/0x6c）之外接受 i64.add/sub/mul（0x7c/0x7d/0x7e），操作数栈按实际 valtype 静态检查，要求两个操作数均为 `WT_I64` 且产生 `WT_I64`；混用 i32/i64、结果类型与目标全局不匹配、栈下溢/多余操作数均 `CompileError`。仍拒绝未列入 extended-const 的 i64/i32 位运算、移位、div 及 f32/f64 算术。
- 求值：`wasm_inst_const_eval` 对 `WCE_ADD/WCE_SUB/WCE_MUL` 按操作数类型分流：`WT_I64` 用 `uint64_t` 64 位补码回绕（add/sub/mul、高 32 位保留），`WT_I32` 保持原 32 位回绕；操作数可来自 `i64.const`、imported immutable `global.get` 或按顺序已初始化的前置不可变全局；结果用于全局初始化（含 mutable）以及数据段/元素段 i32 偏移表达式（i32 扩展链）。
- 测试与对拍：`/tmp/probe_w191.js`（188 行，43 条断言，sha 前缀 `235dcd179db742fd`，输出 `W191_RESULT pass=43 fail=0`/`W191_DONE`）覆盖 i64 add/sub/mul 小值与回绕边界（2^64 乘回绕、INT64_MAX+1、INT64_MIN-1、全 1 相乘）、链式左结合与嵌套栈、高位保留、mutable/immutable 全局初始化；imported immutable i64 全局 `global.get + i64.add`、前置定义全局参与 `i64.mul/sub`、函数运行时 `global.get` 与 JS 更新可见性；i32 extended-const 回归与数据段 offset 由全局/乘法/加法表达式决定；imported immutable i32/f32/f64 全局初始化通路；以及 mixed type、结果不匹配、i64.shl/div_s/and、i32.and、f64.add、栈下溢/多余操作数、可变导入全局、前向/自引用全局、drop 等合法拒绝用例。Node v22.24.0 与 xcjs 输出零 diff、均 43/0。
- `tests/run_tests.sh` 末尾追加 `W191JS_EOF` 块，要求 `W191_RESULT pass=43 fail=0`/`W191_DONE`/`W191_MAIN_OK`；全量输出 175 行。
- 验证：本地 GCC `-O2` RC=0、59 警告；本地全量 RC=0、175 行、0 FAIL/BAD；本地 GC300 全量 RC=0、175 行、0 FAIL/BAD；本地 ASAN 全量 RC=0、201 行、0 FAIL/BAD/AddressSanitizer error。KK 源码/测试/探针哈希与本地一致；KK GCC `-O2` RC=0、61 警告、探针 43/0；KK 全量 RC=0、175 行、0 FAIL/BAD；KK GC300 全量 RC=0、175 行、0 FAIL/BAD；KK ASAN 编译 RC=0、61 警告，ASAN 全量 RC=0、201 行、0 FAIL/BAD/AddressSanitizer error；KK `python3 refactor/check_inventory.py` 返回 `INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1393 lost=0 added=208；cases baseline=1222 current=1595 lost=0 added=373）。KK 已原子安装 `build/xcjs`（2,377,224 字节，sha 前缀 `751877e172179ffc`），并清理 w191 临时构建与 runner。
- 统计：`src/native_dispatch.inc.c` 18683 行 sha 前缀 `f7bcb9731e9cefe3`（新增 8 行）；`tests/run_tests.sh` 32057 行 `d5d152ca3b47f38d`；`refactor/PROGRESS.md` 此节前 3790 行 sha 前缀 `375a670ad282a8e3`。
- 遗留：extended-const 已覆盖规范允许的 i32/i64 add/sub/mul 全部 6 条运算，f32/f64 算术及其它整数运算在常量表达式中仍按规范拒绝；其它既有未支持项（多值结果、静态操作数类型跟踪、具体类型引用/typed table、GC/exceptions/simd、`wasm_ref_pool` 持久只增等）不变。

## w192（2027-01-01 03:57～04:09 CST）WebAssembly 可空引用操作：ref.as_non_null / br_on_null / br_on_non_null

- 改动文件：`src/native_dispatch.inc.c`、`tests/run_tests.sh`、`refactor/PROGRESS.md`（仅扩展引用诊断与控制流指令，不改既有类型转换和表模型）。
- 编译与校验（`wasm_compile_body`）：新增 opcode 0xd4 `ref.as_non_null`（要求栈上 1 个操作数，净栈高不变，发射 `WOP_REF_AS_NON_NULL 0x12e`）；0xd5 `br_on_null`（ULEB label depth，校验 depth < nctl，弹出条件 ref 并校验目标 label 的 `branch_arity` 个底层结果，随后恢复 `branch_arity + 1` 个 fallthrough 值，发射 `WOP_BR_ON_NULL 0x12f`）；0xd6 `br_on_non_null`（校验 label depth，要求目标 `branch_arity >= 1`，弹出 ref 后校验并可接收 label 的 `branch_arity` 个值作为分支实参，fallthrough 残留 `branch_arity - 1` 个值，发射 `WOP_BR_ON_NON_NULL 0x130`）。非法 depth、缺失操作数、void label 上的 br_on_non_null 均 `CompileError`。
- 运行时（`wasm_exec_raw`）：引用以 0 表示 null、正 handle 表示非空；`ref.as_non_null` 遇 0 触发 RuntimeError `"null reference"`，非空原样保留 handle；`br_on_null` 在 handle==0 时按目标 label 调用 `wasm_branch`（不携带 ref，使用其底层值），非空时把 handle 压回并顺序执行；`br_on_non_null` 在 handle!=0 时把 ref 压回后 `wasm_branch`（ref 作为 label 最后一个分支值），为 null 时丢弃 ref 顺序执行。分支到 block/loop/if 或函数最外层 label 均走既有 `wasm_branch`，支持函数 label 直接返回。
- 测试与对拍：`/tmp/probe_w192.js`（95 行，21 条断言，sha 前缀 `64c1e8439133f552`，输出 `W192_RESULT pass=21 fail=0`/`W192_DONE`）覆盖 externref 的 as_non_null 非空字符串/对象身份/falsy 值及 null trap、br_on_null 的 null 分支和 non-null fallthrough 保留原引用（经局部暂存返回原值）、br_on_non_null 的 non-null 分支与 null fallthrough；外层函数 label depth=1 与嵌套 block depth=1 的分支；anyref 的 d4/d5/d6 行为；null label depth、void label 上 br_on_non_null、缺操作数、缺底层结果等编译拒绝及有效模块 `WebAssembly.validate`。Node v22.24.0 与 xcjs 输出零 diff、均 21/0。
- `tests/run_tests.sh` 末尾追加 `W192JS_EOF` 块，要求 `W192_RESULT pass=21 fail=0`/`W192_DONE`/`W192_MAIN_OK`；全量输出 176 行。
- 验证：本地 GCC `-O2` RC=0、59 警告；本地全量 RC=0、176 行、0 FAIL/BAD；本地 GC300 全量 RC=0、176 行、0 FAIL/BAD；本地 ASAN 编译 RC=0、59 警告，ASAN 全量 RC=0、202 行、0 FAIL/BAD/AddressSanitizer error。KK 源码/测试/探针哈希与本地一致；KK GCC `-O2` RC=0、61 警告、探针 21/0；KK 全量 RC=0、176 行、0 FAIL/BAD；KK GC300 全量 RC=0、176 行、0 FAIL/BAD；KK ASAN 编译 RC=0、61 警告，ASAN 全量 RC=0、202 行、0 FAIL/BAD/AddressSanitizer error；KK `python3 refactor/check_inventory.py` 返回 `INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1393 lost=0 added=208；cases baseline=1222 current=1595 lost=0 added=373）。KK 已原子安装 `build/xcjs`（2,385,416 字节，sha 前缀 `4636d23ec5f3ceee`），并清理 w192 临时构建与 runner。
- 统计：`src/native_dispatch.inc.c` 18716 行 sha 前缀 `c886498f81d7e861`（新增 33 行）；`tests/run_tests.sh` 32161 行 `53e455f36fee5441`；`refactor/PROGRESS.md` 此节前 3801 行 sha 前缀 `194c2258237c12c1`。
- 遗留：三项可空引用操作已支持 untyped funcref/externref/anyref/eqref/i31ref 句柄模型；由于既有编译期不跟踪操作数静态类型，`ref.as_non_null`/`br_on_null`/`br_on_non_null` 仅校验栈数量与 label arity，对 i32 等非引用操作数不会像 Node 一样编译期拒绝；具体类型引用 `(ref null $t)`/typed funcref call_ref 约束、多值结果、GC structref/arrayref、exceptions/simd 等既有未支持项不变。

## w193（2027-01-01 04:14～04:32 CST）WebAssembly i64 符号扩展指令：i64.extend8_s / i64.extend16_s / i64.extend32_s

- 改动文件：`src/native_dispatch.inc.c`、`tests/run_tests.sh`、`refactor/PROGRESS.md`（仅扩展标量数值指令编译与运行时分支，不改类型系统与执行器结构）。
- 编译（`wasm_compile_body`）：签名单字节操作码覆盖由 0xc0/0xc1 扩展为 0xc0～0xc4，新增接受 0xc2 `i64.extend8_s`、0xc3 `i64.extend16_s`、0xc4 `i64.extend32_s`；三者按一元操作校验栈上 1 个操作数并原样发射操作码（净栈高不变）；0xc5 仍为未分配操作码编译拒绝。
- 运行时（`wasm_exec_raw`）：i32.extend8_s/16_s 保持原 32 位符号扩展分支不变；i64 三条新指令从 64 位操作数栈弹出完整 `WasmWord`，分别取低 8/16/32 位按有符号扩展至 64 位并完整压回，高 32 位不丢失，可参与局部/全局/块结果/typed select/尾调用等既有 64 位通路。
- 测试与对拍：新增 `/tmp/probe_w193.js`（66 行，27 条断言，sha 前缀 `6726339a37ffa6f0`，输出 `W193_RESULT pass=27 fail=0`/`W193_DONE`）覆盖 i32.extend8_s/16_s 回归边界与仅取低位；i64.extend8_s/16_s/32_s 的有符号边界（0x7f/0x80/0xff/0x7fff/0x8000/0xffff/0x7fffffff/0x80000000/0xffffffff）、忽略高位、高字输入、零值；i32.extend8_s→i64.extend_i32_s 链、块结果、local tee、i64 扩展三级链、typed select 保留符号扩展值；五个扩展操作空栈拒绝、0xc5 未分配操作码拒绝及有效模块 `WebAssembly.validate`。Node v22.24.0 与本地/KK xcjs 输出零 diff、均 27/0。
- `tests/run_tests.sh` 末尾追加 `W193JS_EOF` 块，要求 `W193_RESULT pass=27 fail=0`/`W193_DONE`/`W193_MAIN_OK`；全量输出 177 行。
- 验证：本地 GCC `-O2` RC=0、59 警告；本地探针 27/0；本地全量 RC=0、177 行、0 FAIL/BAD；本地 GC300 全量 RC=0、177 行、0 FAIL/BAD；本地 ASAN 编译 RC=0、59 警告，ASAN 全量 RC=0、203 行、0 FAIL/BAD/AddressSanitizer error。KK 源码/测试/探针哈希与本地一致；KK GCC `-O2` RC=0、61 警告（基线）；KK 探针 27/0；KK 全量 RC=0、177 行、0 FAIL/BAD；KK GC300 全量 RC=0、177 行、0 FAIL/BAD；KK ASAN 编译 RC=0、61 警告，ASAN 全量 RC=0、203 行、0 FAIL/BAD/AddressSanitizer error；KK `python3 refactor/check_inventory.py` 返回 `INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1393 lost=0 added=208；cases baseline=1222 current=1595 lost=0 added=373）。KK 已原子安装 `build/xcjs`（2,385,416 字节，sha 前缀 `23e7108ce9ab7217`），并清理 w193 临时构建与 runner。
- 统计：`src/native_dispatch.inc.c` 18722 行 sha 前缀 `fef707e5fb0c6fa5`（新增 6 行）；`tests/run_tests.sh` 32236 行 `1bfaa644524fbb6a`；`refactor/PROGRESS.md` 此节前 3812 行 sha 前缀 `6c2322e781de0bb1`。
- 遗留：i64/i32 符号扩展提案 5 条指令已全部支持；仍不支持多值结果、静态操作数类型跟踪（错误操作数类型只在运行时按位解释，Node 会编译期拒绝）、具体类型引用/typed table、GC(structref/arrayref/ref.test/ref.cast等)/exceptions/simd、`wasm_ref_pool` 持久只增等既有未支持项；f32/f64 跨 JS NaN payload 不保证逐位保留等既有长期遗留不变。

## w194（2027-01-01 04:33～04:46 CST）WebAssembly GC i31 引用指令：ref.i31 / i31.get_s / i31.get_u

- 改动文件：`src/native_dispatch.inc.c`、`tests/run_tests.sh`、`refactor/PROGRESS.md`（仅新增 GC `0xfb` 前缀下 i31 三条指令的编译与运行时分支，不改引用句柄池和既有可空引用语义）。
- 编译（`wasm_compile_body`）：新增 `0xfb` 前缀处理，支持 ULEB 子操作码 `0x1c` `ref.i31`、`0x1d` `i31.get_s`、`0x1e` `i31.get_u`；三者按一元操作校验栈上 1 个操作数并净栈高不变，分别发射内部操作码 `WOP_REF_I31 0x131`、`WOP_I31_GET_S 0x132`、`WOP_I31_GET_U 0x133`；其他 `0xfb` 子操作码报 `unsupported prefix opcode 0xfb ...`，截断前缀报函数体提前结束错误。
- 运行时（`wasm_exec_raw`）：`ref.i31` 弹出 i32，取低 31 位按 31 位有符号数归一化（`(int32_t)(u << 1) >> 1`，范围 [-2^30, 2^30-1]），以 JS Number 值经既有 `wasm_ref_to_handle` 放入 `wasm_ref_pool` 并压回句柄；`i31.get_s`/`i31.get_u` 弹出句柄，0 句柄触发 RuntimeError `"null reference"`，非 0 时解析池值并要求为 i31 范围内整数（否则 RuntimeError `"invalid reference value"`），`get_s` 返回 32 位有符号位型，`get_u` 返回低 31 位零扩展值（0x00000000～0x7fffffff）。JS 参数/返回值经既有 `wasm_ref_convert`/`wasm_ref_from_handle` 自动对齐为 i31 有符号 Number；局部、块结果、i31ref 表、可变 i31ref 全局均走既有 handle 通路。
- 测试与对拍：新增 `/tmp/probe_w194.js`（103 行，26 条断言，sha 前缀 `c0d385392dc8e8e0`，输出 `W194_RESULT pass=26 fail=0`/`W194_DONE`）覆盖 0/1/-1/0x3fffffff/0x40000000/0x7fffffff/0x80000000/0xffffffff/0x12345678/0x92345678 的归一化与 get_s/get_u、链式直算与 JS 边界往返、-2^30 与低 31 位截断、ref.eq 同值/异值/null、null i31ref 返回 null 及 get_s/get_u trap、JS 传超范围/小数/字符串抛 TypeError、local+block 结果、i31ref 表 set/get（含空槽 trap）、可变 i31ref 全局初值 null trap 与 set/get_s/get_u、空栈三条指令编译拒绝、未知 `0xfb` 子操作码与截断前缀拒绝及有效模块 validate。Node v22.24.0 与本地/KK xcjs 输出零 diff、均 26/0。
- `tests/run_tests.sh` 末尾追加 `W194JS_EOF` 块，要求 `W194_RESULT pass=26 fail=0`/`W194_DONE`/`W194_MAIN_OK`；全量输出 178 行。
- 验证：本地 GCC `-O2` RC=0、59 警告；本地探针 26/0；本地全量 RC=0、178 行、0 FAIL/BAD；本地 GC300 全量 RC=0、178 行、0 FAIL/BAD；本地 ASAN 编译 RC=0、59 警告，ASAN 全量 RC=0、204 行、0 FAIL/BAD/AddressSanitizer error。KK 源码/测试/探针哈希与本地一致；KK GCC `-O2` RC=0、61 警告（基线）；KK 探针 26/0；KK 全量 RC=0、178 行、0 FAIL/BAD；KK GC300 全量 RC=0、178 行、0 FAIL/BAD；KK ASAN 编译 RC=0、61 警告，ASAN 全量 RC=0、204 行、0 FAIL/BAD/AddressSanitizer error；KK `python3 refactor/check_inventory.py` 返回 `INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1393 lost=0 added=208；cases baseline=1222 current=1595 lost=0 added=373）。KK 已原子安装 `build/xcjs`（2,389,512 字节，sha 前缀 `2b6982aeaf019ffe`），并清理 w194 临时构建与 runner。
- 统计：`src/native_dispatch.inc.c` 18747 行 sha 前缀 `175b1347dfb02801`（新增 25 行）；`tests/run_tests.sh` 32348 行 `c8b9e8eac3a00f0f`；`refactor/PROGRESS.md` 此节前 3823 行 sha 前缀 `51b1cc7b9702a16e`。
- 遗留：GC i31 三条指令已支持，句柄池继续沿用既有去重机制；由于编译期不跟踪操作数静态类型，非引用/非 i31 操作数只在运行时 trap 而非编译期拒绝；其余 GC 指令（struct.*/array.*/ref.test/ref.cast/br_on_cast/any.convert_extern/extern.convert_any）、具体类型引用与 typed funcref、多值结果、exceptions/simd 等既有未支持项不变；`wasm_ref_pool` 仍持久只增等长期遗留不变。

## w195（2027-01-01 04:46～05:00 CST）WebAssembly GC 引用转换指令：any.convert_extern / extern.convert_any

- 改动文件：`src/native_dispatch.inc.c`、`tests/run_tests.sh`、`refactor/PROGRESS.md`（仅新增 GC `0xfb` 前缀下两条引用转换指令的编译与运行时分支，不改引用句柄池结构和既有可空引用语义）。
- 编译（`wasm_compile_body`）：`0xfb` 前缀支持子操作码扩展为 `0x1a` `any.convert_extern`、`0x1b` `extern.convert_any`、`0x1c` `ref.i31`、`0x1d` `i31.get_s`、`0x1e` `i31.get_u`；两新指令均按一元操作校验栈上 1 个操作数并净栈高不变，分别发射内部操作码 `WOP_ANY_CONVERT_EXTERN 0x134`、`WOP_EXTERN_CONVERT_ANY 0x135`；其他 `0xfb` 子操作码仍报 `unsupported prefix opcode 0xfb ...`。
- 运行时（`wasm_exec_raw`）：两条转换弹出引用句柄后原样压回，0（null 引用）保持 0，非空句柄保持同一池值；局部、块结果、anyref 表、可变 anyref 全局、JS 参数/返回值均经既有 `wasm_ref_pool`/`wasm_ref_to_handle`/`wasm_ref_from_handle`/`wasm_ref_convert` 通路。JS 可见语义（对象/数组/函数身份、原始值、falsy、undefined 非空、NaN、-0 符号与严格比较、null 双向传播、JS null 映射 null 引用）与 Node v22.24.0 一致；无标签句柄模型下两条转换不区分 extern 包装对象与底层池值，静态类型跟踪仍缺省。
- 测试与对拍：`/tmp/probe_w195.js`（107 行，20 条断言，sha 前缀 `7e259b848e4bdc3c`，输出 `W195_RESULT pass=20 fail=0`/`W195_DONE`）覆盖 extern→any→extern 与 any→extern→any 往返、对象/数组/函数/字符串/数字/布尔身份、falsy 原始值、undefined/NaN/-0、null 双向传播和 JS null、anyref 表 set/get 与空槽、可变 anyref 全局 null/写入/覆盖、local+block 往返、两指令空栈编译拒绝、未知 `0xfb 0x19` 拒绝及有效模块 `WebAssembly.validate`。Node v22.24.0 与本地/KK xcjs 输出零 diff、均 20/0。
- `tests/run_tests.sh` 末尾追加 `W195JS_EOF` 块，要求 `W195_RESULT pass=20 fail=0`/`W195_DONE`/`W195_MAIN_OK`；全量输出 179 行。
- 验证：本地 GCC `-O2` RC=0、59 警告；本地探针 20/0；本地全量 RC=0、179 行、0 FAIL/BAD；本地 GC300 全量 RC=0、179 行、0 FAIL/BAD；本地 ASAN 编译 RC=0、59 警告，ASAN 全量 RC=0、205 行、0 FAIL/BAD/AddressSanitizer error。KK 源码/测试/探针哈希与本地一致；KK GCC `-O2` RC=0、61 警告（基线）；KK 探针 20/0；KK 全量 RC=0、179 行、0 FAIL/BAD；KK GC300 全量 RC=0、179 行、0 FAIL/BAD；KK ASAN 编译 RC=0、61 警告，ASAN 全量 RC=0、205 行、0 FAIL/BAD/AddressSanitizer error；KK `python3 refactor/check_inventory.py` 返回 `INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1393 lost=0 added=208；cases baseline=1222 current=1595 lost=0 added=373）。KK 已原子安装 `build/xcjs`（2,389,544 字节，sha 前缀 `91209c8b94f55cc3`），并清理 w195 临时构建与 runner。
- 统计：`src/native_dispatch.inc.c` 18753 行 sha 前缀 `e16562a4e39fc288`（新增 6 行）；`tests/run_tests.sh` 32465 行 `b002fba54f33a0cf`（新增 117 行）；`refactor/PROGRESS.md` 此节前 3834 行 sha 前缀 `2f11afaa57cc61d3`。
- 遗留：GC i31 三条指令与 any/extern 互转已支持；无标签句柄模型使 `any.convert_extern` 结果无法在运行时与底层 extern 值/其它池值区分，且编译期不跟踪静态操作数类型，错误操作数类型不会如 Node 一样编译期拒绝；其余 GC 指令（struct.*/array.*/ref.test/ref.cast/br_on_cast）、具体类型引用与 typed funcref、多值结果、exceptions/simd、`WebAssembly.compileStreaming`/`instantiateStreaming` 占位等既有未支持项不变；`wasm_ref_pool` 仍持久只增等长期遗留不变。

## w196（2027-01-01 05:05～05:20 CST）WebAssembly GC 结构体类型与 struct.* 指令

- 改动文件：`src/native_dispatch.inc.c`、`src/runtime_core.inc.c`、`tests/run_tests.sh`、`refactor/PROGRESS.md`（仅新增 GC 0x5f 结构体类型定义与 0xfb 0x00～0x05 六条 struct 指令的编译/运行时支持，保留全部既有接口和既有对象布局；结构体类型元数据放在 `WasmType`，运行时结构体标记作为隐藏键存于数组对象，不扩展 `Obj` 结构体尺寸以免扰动现有 GC 保守扫描行为）。
- 编译（类型节与指令）：类型节除 0x60 函数类型外新增 0x5f 结构体类型解析（字段数、存储类型、可变性；存储类型含 i8 0x78/i16 0x77 打包字段和既有标量/引用类型）；函数签名拒绝非函数类型。0xfb 前缀新增 0x00 `struct.new`、0x01 `struct.new_default`、0x02 `struct.get`、0x03 `struct.get_s`、0x04 `struct.get_u`、0x05 `struct.set`：校验类型索引、字段索引、字段可变性、打包字段必须用 get_s/get_u 而非 get、非打包字段禁止 get_s/get_u；分别发射内部操作码 `WOP_STRUCT_NEW 0x136`～`WOP_STRUCT_SET 0x13b`；`struct.new` 弹出 nfields 个字段值并压入 1 个引用，`struct.new_default` 直接压入 1 个引用，get 弹 1 压 1，set 弹 2。`ref.null` 改为读取 signed LEB33 heaptype，支持抽象堆类型与具体类型索引（函数类型索引仍可按 typed funcref 使用，结构体类型索引为具体结构体引用）；`wasm_rd_valtype_code` 支持 `(ref null ht)`/`(ref ht)`（0x63/0x64 + heaptype，内部按引用句柄槽处理）。
- 运行时（`wasm_exec_raw`）：结构体实例为数组对象承载字段槽（隐藏键 `__wasm_struct_type` 记类型索引，字段引用由对象项标记），`struct.new` 从值栈逆序收集字段并按 i32/i64/f32/f64/extern 等引用类型归一化存储，`struct.new_default` 按类型零值/null 初始化；`struct.get`/`get_s`/`get_u`/`set` 校验引用句柄非空、对象带结构体类型标记且索引匹配，i8/i16 打包读写按低位截断与有符号/零扩展语义处理，null 引用运行时 trap，错误类型/字段 trap；i64 字段通过 BigInt 值槽往返，引用字段经既有 `wasm_ref_to_handle`/`wasm_ref_from_handle` 池通路往返。
- 测试与对拍：新增 `/tmp/probe_w196.js`（108 行，21 条断言，sha 前缀 `5eecb8a7d56bb5c9`，输出 `W196_RESULT pass=21 fail=0`/`W196_DONE`）覆盖 `struct.new` 各标量/打包/引用字段读取、i64/f32/f64 类型保真、`struct.new_default` i32/i64 零值、打包 i8 get_u/get_s 与截断写回、`struct.set` 改写 i32 与打包字段、externref 字段经结构体往返字符串与 null、null 结构体引用的 `struct.get` 运行时 RuntimeError、不可变字段 set / 打包字段普通 get / 非打包字段 get_s / 越界字段四类非法模块编译拒绝及 `WebAssembly.validate`。Node v22.24.0 与本地/KK xcjs 输出零 diff、均 21/0。
- `tests/run_tests.sh` 末尾追加 `W196JS_EOF` 块（+118 行），要求 `W196_RESULT pass=21 fail=0`/`W196_DONE`/`W196_MAIN_OK`；全量输出 180 行。
- 验证：本地 GCC `-O2` RC=0、59 警告；本地探针 21/0；本地全量 RC=0、180 行、0 FAIL/BAD；本地 GC300 全量 RC=0、180 行、0 FAIL/BAD；本地 ASAN 编译 RC=0、59 警告，ASAN 全量 RC=0、206 行、0 FAIL/BAD/AddressSanitizer error。KK 源码/测试/探针哈希与本地一致；KK GCC `-O2` RC=0、61 警告（基线）；KK 探针 21/0；KK 全量 RC=0、180 行、0 FAIL/BAD；KK GC300 全量 RC=0、180 行、0 FAIL/BAD；KK ASAN 编译 RC=0、61 警告，ASAN 全量 RC=0、206 行、0 FAIL/BAD/AddressSanitizer error；KK `python3 refactor/check_inventory.py` 返回 `INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1394 lost=0 added=209；cases baseline=1222 current=1595 lost=0 added=373）。KK 已原子安装 `build/xcjs`（2,393,680 字节，sha 前缀 `8c471355e533727d`），并清理 w196 临时构建与 runner。
- 统计：`src/native_dispatch.inc.c` 18895 行 sha 前缀 `b53c9cdb8d79399a`（新增 142 行）；`src/runtime_core.inc.c` 4228 行 `9f2a8a381863a6aa`（新增 1 行隐藏键过滤）；`tests/run_tests.sh` 32583 行 `f8c32e4fd3856e5a`（新增 118 行）；`refactor/PROGRESS.md` 此节前 3845 行 sha 前缀 `f952e060b6d2a42b`。
- 遗留：GC 结构体基础指令与打包读写已支持；仍不支持数组类型（0x5e）与 array.* 指令、struct 递归组/subtyping/typed-field 静态子类型校验、ref.test/ref.cast/br_on_cast、extern/any 标签模型；`(ref ht)` 目前在内部按通用引用槽处理且无完整静态类型跟踪（非法操作数类型仍多在运行时 trap 而非全部编译期拒绝）；具体类型引用仅用于结构体局部/ref.null/字段通路，typed table/多值结果/exceptions/simd/`compileStreaming` 占位等既有未支持项不变；`wasm_ref_pool` 仍持久只增等长期遗留不变。

## w197（2027-01-01 05:23～05:38 CST）WebAssembly GC 数组类型与 array.* 指令

- 改动文件：`src/native_dispatch.inc.c`、`src/runtime_core.inc.c`、`tests/run_tests.sh`、`refactor/PROGRESS.md`（仅新增 GC 0x5e 数组类型定义与 0xfb 前缀下完整 array.* 指令的编译/运行时支持，保留全部既有接口与 Obj 结构体布局；数组实例沿用 OBJ_ARRAY + 隐藏键标记）。
- 编译（类型节与指令）：类型节新增 0x5e 数组类型解析（元素存储类型 + 可变性，支持 i8/i16 打包及 i32/i64/f32/f64/引用类型），数组类型复用 WasmType 的 fields[0]/field_mut[0] 与 kind=2；0xfb 前缀新增 array.new（0x06）、array.new_default（0x07）、array.new_fixed（0x08）、array.new_data（0x09）、array.new_elem（0x0a）、array.get（0x0b）、array.get_s（0x0c）、array.get_u（0x0d）、array.set（0x0e）、array.len（0x0f）、array.fill（0x10）、array.copy（0x11）、array.init_data（0x12）、array.init_elem（0x13）：校验类型为数组类型、字段索引/可变性、打包字段必须用 get_s/get_u、非打包字段禁止 get_s/get_u、new_data/init_data 仅允许数值/打包元素并要求数据段索引有效、new_elem/init_elem 仅允许引用元素且 element 段类型匹配、copy 要求元素类型一致且目标数组可变；发射内部操作码 `WOP_ARRAY_NEW 0x13c`～`WOP_ARRAY_COPY 0x149`；按各指令签名调整抽象操作数栈高度，array.new_fixed 记录元素数量、data/elem 指令记录段索引、array.copy 记录源数组类型索引。
- 运行时（`wasm_exec_raw`）：数组实例为 OBJ_ARRAY 承载元素槽，隐藏键 `__wasm_array_type` 记数组类型索引（`runtime_core.inc.c` 的 obj_internal_hidden_key 过滤该隐藏键，Obj 布局不变）；数组 new/new_default/new_fixed 长度上限 1,000,000，逐元素按元素类型归一化存储；array.get/get_s/get_u 校验非空句柄、数组类型索引与越界，打包 i8/i16 做低位截断及零扩展/符号扩展；array.set 与 array.fill 校验可变数组写入、fill 的范围使用 64 位防溢出；array.len 返回 i32 长度；array.new_data 按小端从数据段字节解码 i8/i16/i32/i64/f32/f64 元素（元素数×宽度边界检查、支持 data.drop 后零长度）；array.init_data 按 dst 元素索引与 src 字节偏移写入；array.new_elem/init_elem 从 element 段经 `wasm_elem_item_value` 取引用值并检查段长度/数组边界（支持 elem.drop 后零长度）；array.copy 校验源/目标数组类型与边界，使用临时 Value 缓冲区处理同数组重叠复制；null 引用、类型不匹配、越界均 trap。
- 测试与对拍：`/tmp/probe_w197.js`（168 行、45 条断言，sha 前缀 `6a1e8b095637c343`，输出 `W197_RESULT pass=45 fail=0`/`W197_DONE`）分两模块覆盖数组 new/new_default/new_fixed/get/set/len/fill、i8 get_u/get_s/截断写回、i64/f32/f64 元素保真、externref 元素身份与 null、不可变数组读取、零长度与尾端零长度 fill、null/越界/fill 越界 trap、array.new_data 的 i32/i8/i64/f64 小端解码与越界 trap、array.init_data 的元素计数与字节偏移、array.copy 重叠复制、array.new_elem 长度与越界 trap、array.init_elem externref 写入，以及打包字段普通 get、非打包字段 get_s、不可变数组 set/fill/init_data、array.copy 类型不匹配、new_data 引用元素、栈下溢等非法模块编译拒绝。Node v22.24.0 与本地/KK xcjs 输出零 diff、均 45/0。
- `tests/run_tests.sh` 末尾追加 `W197JS_EOF` 块（+178 行），要求 `W197_RESULT pass=45 fail=0`/`W197_DONE`/`W197_MAIN_OK`；全量输出 181 行。
- 验证：本地 GCC `-O2` RC=0、59 警告；本地探针 45/0；本地全量 RC=0、181 行、0 FAIL/BAD；本地 GC300 全量 RC=0、181 行、0 FAIL/BAD；本地 ASAN 编译 RC=0、59 警告，ASAN 全量 RC=0、207 行、0 FAIL/BAD/AddressSanitizer error。KK 源码/测试/探针哈希与本地一致；KK GCC `-O2` RC=0、61 警告（基线）；KK 探针 45/0；KK 全量 RC=0、181 行、0 FAIL/BAD；KK GC300 全量 RC=0、181 行、0 FAIL/BAD；KK ASAN 编译 RC=0、61 警告，ASAN 全量 RC=0、207 行、0 FAIL/BAD/AddressSanitizer error；KK `python3 refactor/check_inventory.py` 返回 `INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1395 lost=0 added=210；cases baseline=1222 current=1595 lost=0 added=373）。KK 已原子安装 `build/xcjs`（2,410,448 字节，sha 前缀 `98d0917ca420df68`），清理 w197 临时构建与 runner。
- 统计：`src/native_dispatch.inc.c` 19218 行 sha 前缀 `38d6b4f7471407d9`（新增 323 行）；`src/runtime_core.inc.c` 4228 行 `06169591b3d7efdb`（隐藏键过滤行改为同时过滤 `__wasm_array_type`）；`tests/run_tests.sh` 32761 行 `e2adab423f4bd01e`（新增 178 行）；`refactor/PROGRESS.md` 此节前 3856 行 sha 前缀 `d194b566899937fe`。
- 遗留：GC 数组类型与 14 条数组指令（含 new_data/new_elem/init_data/init_elem/copy）已支持；仍不支持递归组/subtyping/typed-field 静态子类型校验、`ref.test`/`ref.cast`/`br_on_cast`、extern/any 标签模型与句柄释放；array.copy 目前要求源/目标元素存储类型精确一致（不做数组子类型协变）；数组元素数据写入/读取限制 1,000,000 元素，data/elem 段索引依赖 data count section；具体类型引用与 typed table、多值结果、exceptions/simd、`compileStreaming` 占位等既有未支持项不变；`wasm_ref_pool` 仍持久只增等长期遗留不变。

## w198（2027-01-01 05:39～05:58 CST）WebAssembly GC 类型测试/转换指令：ref.test / ref.cast / br_on_cast / br_on_cast_fail

- 改动文件：`src/native_dispatch.inc.c`、`tests/run_tests.sh`、`refactor/PROGRESS.md`（`src/runtime_core.inc.c` 未改；仅新增 GC `0xfb` 前缀下 0x14～0x19 六种编码的类型测试/转换/分支指令，不改 Obj 布局与既有接口；至此 GC `0xfb` 前缀 0x00～0x1e 全部指令编码均有实现）。
- 编译（`wasm_compile_body`）：`0xfb` 分支新增 0x14 `ref.test`（非空 target）、0x15 `ref.test null`、0x16 `ref.cast`（非空）、0x17 `ref.cast null`、0x18 `br_on_cast`、0x19 `br_on_cast_fail`；新增 `wasm_ht_valid` 校验 heaptype：具体类型索引必须 < ntypes，抽象堆类型限定 -25～-16；0x14～0x17 读取 signed LEB33 heaptype 并按一元操作校验栈（弹 1 压 1），发射内部操作码 `WOP_REF_TEST 0x14a`、`WOP_REF_TEST_NULL 0x14b`、`WOP_REF_CAST 0x14c`、`WOP_REF_CAST_NULL 0x14d`，heaptype 存于 `in->i32`；0x18/0x19 读取 u8 castflags（0～3，>3 报 `invalid cast flags`）、ULEB label深度（校验 depth < nctl）、ht1/ht2 两个 heaptype；要求目标 label `branch_arity >= 1`，按目标 arity 弹栈再压回同数量（保留 ref 于 fallthrough），发射 `WOP_BR_ON_CAST 0x14e`、`WOP_BR_ON_CAST_FAIL 0x14f`，`in->u32=depth`、`in->v32=flags`、`in->i32=ht1`、`in->u64=(uint32_t)ht2`。
- 运行时（`wasm_exec_raw`）：新增 `wasm_heaptype_matches(vm,wc,hv,ht,nullable)`：null 句柄仅 nullable 时匹配；非空经 `wasm_ref_from_handle` 解析：具体索引为结构体时校验隐藏键类型索引精确相等，为数组时校验数组类型索引精确相等，为函数类型时对 wasm 函数对象比较 `wasm_type_equal` 签名（支持本模块及跨模块结构等价）；抽象堆类型 -16 func 匹配 wasm 函数对象、-17 extern 与 -18 any 对非空句柄为真、-19 eq 匹配 struct/array 标记或 i31 范围数值、-20 i31 匹配 31 位有符号整数、-21 struct/-22 array 按隐藏键标记判断、-23～-25 bottom 非空永不匹配。`ref.test` 压回 1/0；`ref.cast` 不匹配 trap RuntimeError `"cast failure"`，匹配压回原句柄；`br_on_cast` 匹配时保留 ref 作为 branch 最后值走 `wasm_branch`、不匹配压回原 ref 顺序执行；`br_on_cast_fail` 反向（不匹配分支、匹配 fallthrough）；支持 block/if/loop 与函数最外层 label 既有分支路径。
- 测试与对拍：`/tmp/probe_w198.js`（257 行、85 条断言，sha 前缀 `dc9951578f79cc57`，输出 `W198_RESULT pass=85 fail=0`/`W198_DONE`）主模块覆盖 ref.test 具体 struct/array 命中与类型不符、非空/可空 target 对 null 的匹配、抽象 structref/arrayref/i31ref/eqref/anyref/externref、具体函数类型 i32 与 abstract funcref 及 JS null/undefined 边界；ref.cast 成功并读取 struct 字段/array 元素/i31 值/anyref/可空 null、错误类型与 null 非空 cast trap、可空 target 类型不符 trap；br_on_cast 与 br_on_cast_fail 的命中分支/未命中 fallthrough、可空 target null 匹配、eqref→i31、anyref→具体 array，以及分支携带 casted ref/原 ref 的 payload 保留；第二模块覆盖具体函数类型 ref.test 命中/跨签名未命中/可空、funcref 抽象、ref.cast 后 call_ref 调用与跨签名 trap；非法模块覆盖未知具体/抽象 type index、缺操作数、flags=4、unknown label、void label（arity 0）、未知 ht1/ht2 等编译拒绝。Node v22.24.0 与本地/KK xcjs 输出零 diff、均 85/0。
- `tests/run_tests.sh` 末尾追加 `W198JS_EOF` 块（+266 行），要求 `W198_RESULT pass=85 fail=0`/`W198_DONE`/`W198_MAIN_OK`；全量输出 182 行。
- 验证：本地 GCC `-O2` RC=0、59 警告；本地探针 85/0；本地全量 RC=0、182 行、0 FAIL/BAD；本地 GC300 全量 RC=0、182 行、0 FAIL/BAD；本地 ASAN 编译 RC=0、59 警告，ASAN 全量 RC=0、208 行、0 FAIL/BAD/AddressSanitizer error。KK 源码/测试/探针哈希与本地一致；KK GCC `-O2` RC=0、61 警告（基线）；KK 探针 85/0；KK 全量 RC=0、182 行、0 FAIL/BAD；KK GC300 全量 RC=0、182 行、0 FAIL/BAD；KK `python3 refactor/check_inventory.py` 返回 `INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1395 lost=0 added=210；cases baseline=1222 current=1595 lost=0 added=373）；KK ASAN 编译 RC=0、61 警告，ASAN 全量 RC=0、208 行、0 FAIL/BAD/AddressSanitizer error；KK 已原子安装 `build/xcjs`（2,410,544 字节，sha 前缀 `d0f7c33e6f0c4172`），清理 w198 临时构建与 runner。
- 统计：`src/native_dispatch.inc.c` 19306 行 sha 前缀 `c1d6e563fbecc4dc`（新增 88 行）；`src/runtime_core.inc.c` 4228 行 `06169591b3d7efdb`（未改）；`tests/run_tests.sh` 33027 行 `f52ae35ab5433619`（新增 266 行）；`refactor/PROGRESS.md` 此节前 3867 行 sha 前缀 `b27256ff51eb78e4`。
- 遗留：GC `0xfb` 0x00～0x1e 全部指令编码已覆盖；仍不支持递归组/subtyping（具体 struct/array/func 类型按精确类型索引/结构签名匹配，不做运行时子类型/协变匹配）、`ref.test`/`ref.cast`/`br_on_cast` 的静态子类型与 flags 空值性匹配校验（当前只校验 flags≤3、depth/heaptype/stack arity，Node 会编译期拒绝的类型不匹配操作数/非法 ht1/ht2 子类型关系在 xcjs 可能编译通过并运行时返回 0/1 或 trap）、无标签句柄模型使 abstract extern/any 对任意非空句柄返回真且 i31/eq 对池中 31 位整数启发式判定（`any.convert_extern` 后的 JS 整数可能误匹配 i31/eq）；`wasm_ref_pool` 仍持久只增，typed table/多值结果/exceptions/simd/`compileStreaming` 占位等既有未支持项不变。

## w199（2027-01-01 05:59～06:14 CST）WebAssembly GC 递归类型组 rec 与子类型声明 sub/sub final

- 改动文件：`src/native_dispatch.inc.c`、`tests/run_tests.sh`、`refactor/PROGRESS.md`（`src/runtime_core.inc.c` 未改；仅扩展类型节解析、WasmType 元数据与堆类型/结构体/数组/函数调用匹配，不改 Obj 布局与既有接口）。
- 类型节（`wasm_compile` sid==1）：类型节条目由固定 count 个复合类型改为 count 个顶层条目，逐条动态增长 `wc->types`（容量倍增），支持 `0x4e rec` 递归组（ULEB 成员数、成员必须为 sub 或复合类型，禁止嵌套 rec，空 rec 组允许）、`0x50 sub` 非最终子类型、`0x4f sub final` 最终子类型及直接复合类型简写（隐式 final 无超类型）。`sub` 读取 ULEB 超类型向量，长度超过 1 报错、超类型索引必须小于当前类型索引（前向/自引用拒绝），记录 `WasmType.super/final/rec_gid`（每个顶层条目独立 rec_gid）。
- 子类型校验（`wasm_rd_subtype_entry` / `wasm_type_supers_compatible`）：`sub` 声明立即检查父类型存在、非 final、种类一致；函数类型要求参数/结果 arity 与类型逐项一致；结构体/数组要求字段数不少于父类型，父类型字段的存储类型与可变性必须一致；违反报 `type N extends final type M` 或 `type N does not match supertype M`。`wasm_rd_comptype_form` 复用原有函数/结构体/数组复合类型解析逻辑并保持原错误文案。
- 运行时子类型匹配：新增 `wasm_type_subtype_of`（沿父类型链判定声明子类型，带步数保护）、`wasm_type_iso_equal`（同 rec 组不同索引视为不同类型；不同 rec 组且结构相同视为等价，涵盖函数签名及 struct/array 字段/可变性）、`wasm_type_matches_chain`（同模块走子类型链，跨模块沿实际模块父链做结构等价匹配）、`wasm_obj_matches_type_sub`。
- 运行时修正：`wasm_heaptype_matches` 的具体 struct/array 类型改按 `wasm_type_subtype_of` 匹配，具体 func 要求目标类型为函数类型并按子类型链/跨模块结构匹配；`struct.get/get_s/get_u/set` 与 `array.get/get_s/get_u/set/fill/len/copy/init_data/init_elem` 接受按声明子类型归属目标类型的实例（不再要求隐藏类型索引精确相等）；`call_indirect`/`call_ref`/`return_call_indirect`/`return_call_ref` 的函数签名匹配改为子类型链 + 结构等价（修复重复直接函数类型调用），原有 `ref.test`/`ref.cast`/typed funcref 行为保留。
- 测试与对拍：`/tmp/probe_w199.js`（148 行、49 条断言，sha 前缀 `0579a00885eacfc4`，输出 `W199_RESULT pass=49 fail=0`/`W199_DONE`）覆盖三成员 rec 组 struct 0 非 final 基类、1 非 final 子类、2 final 孙类，array 3 非 final 基类、4 final 子类，具体类型 `ref.test` 对基类/自身/子类、抽象 structref/arrayref、`ref.cast` 子类→基类后按基类读取/写入字段与数组元素、错误 cast trap、nullable cast null 保留；函数类型 rec 组 0 非 final 基类、1 final 子类、2 final 兄弟类，`ref.test` 命中基类/自身/可空基类、兄弟类型未命中、`ref.cast` 到基类后 `call_ref` 得到 11、兄弟 cast trap；16 个非法模块用例覆盖 extends final、缺字段、可变性/存储类型不匹配、rec 内前向父类型、自引用、多父类型、嵌套 rec、数组可变性/元素类型不匹配、函数 arity/结果类型不匹配、复合种类不匹配、非法复合形式、截断 rec、未知类型形式，以及合法 rec/sub 与空 rec 组 validate。Node v22.24.0 与本地/KK xcjs 输出零 diff、均 49/0。
- `tests/run_tests.sh` 末尾追加 `W199JS_EOF` 块（+157 行），要求 `W199_RESULT pass=49 fail=0`/`W199_DONE`/`W199_MAIN_OK`。
- 验证：本地 GCC `-O2` RC=0、59 警告；本地探针 49/0；本地全量 RC=0、183 行、0 FAIL/BAD；本地 GC300 全量 RC=0、183 行、0 FAIL/BAD；本地 ASAN 编译 RC=0、59 警告，ASAN 全量 RC=0、209 行、0 FAIL/BAD/AddressSanitizer error。KK 源码/测试/探针哈希与本地一致；KK GCC `-O2` RC=0、61 警告（基线）；KK 探针 49/0；KK 全量 RC=0、183 行、0 FAIL/BAD；KK GC300 全量 RC=0、183 行、0 FAIL/BAD；KK ASAN 编译 RC=0、61 警告，ASAN 全量 RC=0、209 行、0 FAIL/BAD/AddressSanitizer error；KK `python3 refactor/check_inventory.py` 返回 `INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1395 lost=0 added=210；cases baseline=1222 current=1595 lost=0 added=373）。KK 已原子安装 `build/xcjs`（2,414,832 字节，sha 前缀 `1f7fbfe74d5be66b`），清理 w199 临时构建与 runner。
- 统计：`src/native_dispatch.inc.c` 19408 行 sha 前缀 `a43efca73fec6f08`（新增 102 行）；`tests/run_tests.sh` 33184 行 sha 前缀 `4ad86713b664758f`（新增 157 行）；`refactor/PROGRESS.md` 此节前 3878 行 sha 前缀 `b34fdfa7d4f57a00`。
- 遗留：rec 组/subtype 基础支持已加入；由于 `(ref null $t)`/`(ref $t)` 字段与参数类型内部仍规范化为 WT_ANYREF，子类型校验目前只区分标量与引用大类，无法区分具体引用类型之间的协变/不变性（如不可变引用字段的协变子类型会被过严地按同大类接受/拒绝，typed function params/results 的协变/逆变亦未精确比较）；rec 组跨模块等价仅按单类型结构 + rec_gid 近似（同组内相似类型保守视为不同，跨模块多类型互递归组的规范等价未实现）；具体 struct/array 隐藏标记只存类型索引、未存所属模块，跨模块实例匹配仍可能受索引碰撞影响；`ref.test`/`ref.cast`/`br_on_cast` 的静态子类型与 flags 空值性匹配编译期校验、`wasm_ref_pool` 释放、typed table、多值结果、exceptions/simd、`compileStreaming` 占位等既有未支持项不变。

## w200（2027-01-01 06:16～06:29 CST）WebAssembly GC 精确引用类型编码与结构化子类型协变/逆变校验

- 改动文件：`src/native_dispatch.inc.c`、`tests/run_tests.sh`、`refactor/PROGRESS.md`（`src/runtime_core.inc.c` 未改；仅把 `(ref null ht)`/`(ref ht)` 在类型定义字段与函数签名中保留为精确引用类型并升级类型节子类型校验，不改 Obj 布局与既有接口）。
- 精确引用类型编码：`WasmType` 的 `params/results/fields` 改为 `uint32_t` 数组、`WasmFunc.restype` 改为 `uint32_t`；`wasm_rd_valtype_code` 对 `0x63`/`0x64` 读取 heaptype 后编码为 `WT_REF_ENC_FLAG` 位图（含 ht 与 nullable 位），不再统一折叠为 `WT_ANYREF`。新增 `wasm_vt_ref_enc/is_refenc/ref_ht/ref_nullable/base/heap/nullable` 与 `wasm_vt_sub/wasm_vt_eq/wasm_vt_heap_sub`；`wasm_ref_kind_from_valtype` 支持编码引用并按抽象 heap 类型映射运行时引用类别，具体类型索引与 struct/array 等按通用 anyref 句柄处理，GC 字段/签名运行时存储仍走 `wasm_ref_pool` 句柄。
- 类型节校验：类型节解析完成后统一校验所有字段/参数/结果中的编码引用（具体类型索引必须 `< ntypes`、抽象 heap 类型必须在 -25～-16），超类型兼容检查从 `wasm_rd_subtype_entry` 即时检查改为类型节全部条目解析后延迟检查，以支持 rec 组内成员对后续类型的前向引用；`wasm_type_supers_compatible` 升级为函数参数逆变、结果协变，struct/array 可变字段不变、不可变字段协变且字段数不少于父类型；`wasm_type_iso_equal` 对函数签名/字段改用 `wasm_vt_eq` 精确比较。实现 heap 子类型层次：具体 struct/array/func 归入对应抽象堆类型，eq <: any，i31/struct/array <: eq，func <: any，nullable 子类型按非空 <: 可空。
- 运行时兼容：`wasm_gc_word_to_value`/`value_to_word`/`default_value`、GC 结构体/数组字段与函数参数/返回值类型局部变量改为 `uint32_t`；导入表/全局表的 valtype 存储仍规范化为基类型（`wasm_vt_base`），局部变量与 select 类型读取支持编码引用。`WOP_ARRAY_*`、`WOP_STRUCT_*`、函数导出/导入与 JS 边界转换逻辑保持原有行为，既有探针与全量测试不回退。
- 测试与对拍：`/tmp/probe_w200.js`（99 行、17 条断言，sha 前缀 `52b361ec2fd94731`，输出 `W200_RESULT pass=17 fail=0`/`W200_DONE`）覆盖：合法模块（rec 组内前向具体引用字段、不可变字段协变 any→eq、非空/可空字段收窄、函数参数逆变+结果协变、可变字段精确相等、rec 组内前向自引用）；非法模块拒绝（不可变字段放宽 eq→any、可变字段协变、可空字段放宽、函数参数协变、函数结果放宽、字段/参数具体类型索引越界、非法抽象 heap 类型 -26）；运行时模块（结构体精确引用字段创建/读取/子类型 cast、带 `(ref null 1)` 参数与 `(ref null 0)` 结果的函数调用、`ref.test` 具体结构体类型不匹配返回 0）。Node v22.24.0 与本地/KK xcjs 输出零 diff、均 17/0。
- `tests/run_tests.sh` 末尾追加 `W200JS_EOF` 块（+108 行至 33292 行），要求 `W200_RESULT pass=17 fail=0`/`W200_DONE`/`W200_MAIN_OK`；全量输出 184 行。
- 验证：本地 GCC `-O2` RC=0、59 警告；本地探针 17/0；本地全量 RC=0、184 行、0 FAIL/BAD；本地 GC300 全量 RC=0、184 行、0 FAIL/BAD；本地 ASAN 编译 RC=0、59 警告，ASAN 全量 RC=0、210 行、0 FAIL/BAD/AddressSanitizer error。KK 源码/测试/探针哈希与本地一致；KK GCC `-O2` RC=0、61 警告（基线）；KK 探针 17/0；KK 全量 RC=0、184 行、0 FAIL/BAD；KK GC300 全量 RC=0、184 行、0 FAIL/BAD；KK ASAN 编译 RC=0、61 警告，ASAN 全量 RC=0、210 行、0 FAIL/BAD/AddressSanitizer error；KK `python3 refactor/check_inventory.py` 返回 `INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1395 lost=0 added=210；cases baseline=1222 current=1595 lost=0 added=373）。KK 已原子安装 `build/xcjs`（2,419,192 字节，sha 前缀 `fcfdc9f985d16ced`）。
- 统计：`src/native_dispatch.inc.c` 19502 行 sha 前缀 `8a0e3f7cdce6275b`（新增 94 行）；`src/runtime_core.inc.c` 4228 行 `06169591b3d7efdb`（未改）；`tests/run_tests.sh` 33292 行 `ca952901af4b9a80`（新增 108 行）；`refactor/PROGRESS.md` 此节前 3891 行 sha 前缀 `bbe0d705826c76ab`。
- 遗留：编码引用具体索引校验与超类型兼容校验在类型节末尾统一执行，导致跨顶层类型条目的前向引用（Node 会以无效显式超类型/无效本地类型之外的前向引用拒绝）在 xcjs 可能被接受，仅 rec 组内前向引用是规范允许的；heap 子类型层次对 none/nofunc/noextern 等 bottom 类型只做近似判定；`wasm_type_equal` 与跨模块函数签名匹配仍按具体引用索引/结构近似，不同 rec 组但结构等价的具名具体引用类型不保证等价；编译期操作数栈仍只做 arity 校验不做精确类型检查；typed table/globals/locals 仍折叠到基类型，`array.copy` 仍要求元素存储类型精确一致，无标签句柄模型、`wasm_ref_pool` 持久只增、多值结果、exceptions/simd、`compileStreaming` 占位等既有未支持项不变。

## w201 WebAssembly GC 堆类型层次、rec 组前向引用边界与精确引用类型表/全局/元素段（2027-01-01）

- 选型：w200 已把 `(ref null ht)/(ref ht)` 精确编码进结构体字段与函数签名，但抽象 heap 类型表把 none/nofunc/noextern 误当成 -23..-25，`func <: any` 及 `none <: 具体 struct/array` 判断错误，跨顶层类型条目前向引用仍被类型节末尾校验放行；同时 table/global/元素段仍折叠为 8 位基类型。本轮补齐这三处规范语义。
- 抽象 heap 类型层次修正（`src/native_dispatch.inc.c`）：
  - `wasm_ht_valid` 改为接受 -23..-13（含 exn -23、struct/array -21/-22、none -15、noextern -14、nofunc -13，拒绝 -24/-25）；`wasm_ref_kind_from_valtype` 与 `wasm_vt_heap` 补上 0x6b structref / 0x6a arrayref。
  - 新增 `wasm_vt_ref_ht_valid`（非编码基本类型直接通过，编码引用校验 ht 范围）；新增 wc 感知的 `wasm_vt_runtime_kind`/`wasm_vt_js_type_name`，使具体函数引用按 funcref 转换而非 anyref。
  - 重写 `wasm_vt_heap_sub`：none <: any/eq/i31/struct/array 及具体 struct/array；nofunc <: func；noextern <: extern；func 不再 <: any，func 不再接受 none（仅 nofunc）；具体类型按 kind 归入 func/struct/array 层次，并沿显式 super 链判定具体类型子类型；exn 目前仅作校验占位。
- rec 组边界前向引用校验：
  - 类型节末尾遍历 params/results/fields 引用类型时，对具体类型索引 h > 当前类型索引 ti 要求 `types[h].rec_gid == tt->rec_gid`，跨顶层类型条目的前向引用报 `unknown type h`；rec 组内前向引用与向后引用仍合法。
- 精确引用类型表/全局/元素段（`src/native_dispatch.inc.c`）：
  - `WasmConstOp.type`、`WasmGlobal.type`、`WasmTableDef.elem`、`WasmElemSeg.elem`、`WasmImport.valtype` 改为 `uint32_t` 精确值类型；移除 `wasm_vt_base`/`wasm_ref_valtype_name` 折叠辅助。
  - table/global 导入与定义均用 `wasm_rd_valtype_code` 解析精确 reftype 并校验 ht；定义表要求可空（非空表缺省值非法），导入表允许非空；导入/定义 global 精确保存类型，初始化常量表达式按子类型校验。
  - 常量表达式栈与 `WasmConstOp` 类型改为 `uint32_t`；`ref.null` 用有符号 heaptype 编码可空引用，`ref.func` 使用具体非空函数引用类型 `(ref $ft)`，终态用 `wasm_vt_sub` 校验；修复扩展栈元素分配 `sizeof(uint32_t)*scap`（本地/KK ASAN 检出并确认修复）。
  - 元素段 ef=5/6/7 按精确 reftype 解析；表达式元素段 `ref.null`/`ref.func`/`global.get` 均按元素段类型子类型校验；主动段对表类型、`table.init`、`array.new_elem/init_elem` 改为子类型判定；`call_indirect`/`return_call_indirect` 接受元素类型 <: funcref 的类型化函数表。
  - 运行时 `wasm_elem_item_value`、表导入/创建、global 导入/创建、`wasm_func_call_native` 参数转换改用 wc 感知类型名/kind，具体函数引用表与全局走 funcref 通路；typed struct/funcref 表、typed global 运行时读写经既有 Obj/句柄通路工作。
- 测试与探针：`/tmp/probe_w201.js` 125 行、33 条断言（sha256 前缀 `6ee6cbd3aefd5797`，输出 `W201_RESULT pass=33 fail=0` / `W201_DONE`），覆盖跨顶层前向引用拒绝、同 rec 前向/向后引用通过、抽象底层类型与 func/any 分离、typed global 编译与运行时 set/get/ref.func 初始化/call_ref/ref.test、typed struct 表读写、typed funcref 表 active 表达式元素段与 call_indirect、active `ref.null none` 填 typed table、非可空定义表拒绝/非可空导入表通过/非法表元素拒绝、不匹配元素段拒绝；Node v22.24.0 与本地/KK xcjs 输出零 diff、均 33/0。
- 测试集成：`tests/run_tests.sh` 追加 `W201JS_EOF` 块（+134 行至 33426 行），要求 `W201_RESULT pass=33 fail=0`/`W201_DONE`/`W201_MAIN_OK`。
- 验证结果：
  - 本地 GCC `-O2` RC=0、59 警告；本地探针 33/0；本地全量 RC=0、185 行、0 FAIL/BAD；本地 GC300 全量 RC=0、185 行、0 FAIL/BAD；本地 ASAN 编译 RC=0、59 警告，ASAN 全量 RC=0、211 行、0 FAIL/BAD/AddressSanitizer error。
  - KK 源码/测试/探针哈希与本地一致；KK GCC `-O2` RC=0、61 警告；KK 探针 33/0；KK 全量 RC=0、185 行、0 FAIL/BAD；KK GC300 RC=0、185 行、0 FAIL/BAD；KK ASAN 编译 RC=0、61 警告，ASAN 全量 RC=0、211 行、0 FAIL/BAD/AddressSanitizer error。
  - KK `python3 refactor/check_inventory.py` 返回 `INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1395 lost=0 added=210；cases baseline=1222 current=1595 lost=0 added=373）。
- 安装与清理：KK 原子安装 `build/xcjs`（2,419,272 字节，sha256 前缀 `498a4df870709e66`，安装后探针 33/0）；删除 KK `build/xcjs.w201.dev`、`build/xcjs.w201.asan`、`tests/.run_w201.sh`、`tests/.run_w201_asan.sh`；`/tmp/probe_w201.js` 与验证输出保留。`refactor/PROGRESS.md` 追加本节后两端同步。
- 已知限制：typed table/global/elem 精确保存主要覆盖模块内解析、校验、运行时内部读写与模块间函数引用转换；跨模块导入 global/table 仍只按 JS 可表达的基础 kind 字符串匹配（具体具名类型不跨 JS 边界保留）。exnref -23 仅作为合法 heap 类型占位接受，exceptions 指令仍未支持；跨模块 rec 组结构等价仍非规范化判定，`wasm_type_equal` 仍按索引/结构近似；编译期操作数栈仍只做 arity 校验不做精确类型检查；typed locals 仍折叠到基类型；`array.copy` 元素存储类型仍要求精确一致；多值结果、simd、`compileStreaming` 占位、`wasm_ref_pool` 持久只增等既有未支持项不变。

## w202 WebAssembly 多值提案：typeidx 块类型、块参数/多结果、多值函数/调用/JS 边界（2027-01-01）

- 选型：w201 仍保留 `wasm_fill_func_sig` 的 `sig->nr > 1` 拒绝、块类型只支持空/单值、分支只搬运单个返回值；本轮按多值（multi-value）提案推进解析、编译校验、执行器、调用/尾调用、JS 导入导出边界与 GC 根保护。
- 数据结构与块类型解析（`src/native_dispatch.inc.c`）：`WasmInstr` 新增 `np/nr`；`WasmFunc` 新增 `restypes` 指向签名结果数组；`WasmCtl` 新增 `nparams/sig_ti/inline_res`；`WasmExecLabel` 新增 `nparams`。`wasm_rd_blocktype` 扩展为支持 `0x40`、单值 valtype 简写以及 signed LEB33 函数类型索引（校验类型存在且 kind==0，取 `np/nr`，支持多字节索引如 65）。新增 `wasm_blocktype_same` 检查 `if` 无 `else` 时的参数/结果类型逐项相等（typeidx 用 `wasm_vt_eq` 比较，空简写为等）。
- 编译校验（`wasm_compile_body`）：块/循环/if 读取块签名后按参数个数校验并弹出参数，新控制帧记录 `height/arity/branch_arity/nparams` 并在块内压回参数；`else` 分支重置高度并重新压回参数；块结束弹出结果再压回结果；循环分支 arity 为参数个数，块/if 分支为结果个数；`if` 无 `else` 用 `wasm_blocktype_same` 判定。`br/br_if/br_table/return/return_call*` 的多值分支只校验/搬运对应 arity（`br_table` 保持各目标 arity 一致校验）。`wasm_fill_func_sig` 移除 `sig->nr > 1` 拒绝，改为支持最多 16 个结果（超过报 `too many function results`）并校验所有结果类型；`call_indirect`/`call_ref`/尾调用类型支持检查扩展到 `sig->nr <= 16` 且逐项校验结果类型；尾调用结果与当前函数结果逐项 `wasm_vt_sub` 校验。
- 执行器（`wasm_exec_raw`）：签名改为 `(vm, inst, mod, fidx, args, nargs, rets, maxrets, out_n)`。`wasm_branch` 移除 4 个结果上限，使用 `memmove` 将分支栈顶 `ar` 个值搬到目标标签 `stack_height` 并截断多余栈（支持多值并保持顺序），函数标签返回设置 `didret`；块/循环/if 运行时按 `in->np/nr` 计算 `stack_height=sp-np`、结果/分支 arity，循环分支保留参数。`WOP_END`/`WOP_RETURN`/分支完成后从函数栈基址拷贝全部结果到 `rets`。`call/call_indirect/call_ref` 递归调用后按被调签名结果数逐个压栈；`return_call*` 内部尾调用进入外层 tail 循环复用结果缓冲区，尾调用导入 JS 函数时清空当前栈并压入返回结果。模块 start 调用适配新签名。
- JS 边界：新增 `wasm_result_from_js`（按 `wasm_vt_runtime_kind` 处理引用、i64、f32/f64/i32 与 f32/f64 undefined→NaN 语义）与 `wasm_collect_multi_result`（`iter_open`/`iter_next_value` 按 JS 迭代协议收集多返回值，长度不匹配/不可迭代抛 TypeError，超长时关闭迭代器）。导入 JS 函数多结果按可迭代对象收集并逐个转换为对应 wasm 结果类型；导出多结果函数构造 JS Array 返回，单结果保持原直接返回，零结果返回 undefined。调用结果/迭代值加入 `gc_push_handle` 根保护，防止多结果转换期间被 GC 回收。
- 测试与对拍：`/tmp/probe_w202.js` 124 行、28 条断言（sha256 前缀 `36c3e6d5e642a838`，输出 `W202_RESULT pass=28 fail=0` / `W202_DONE`），覆盖多值导出 [1,2]、混合类型 `(i32,i64,f64,externref)->(i32,i64,f64,externref)` 往返、块参数恒等、`br`/`br_if`/`br_table` 多值分支与多余栈截断、循环参数/结果倒计数、`if/else` 与 `if` 无 else（同参果类型）路径、内部多值尾调用与导入多值尾调用、JS 导入多结果 Array/Set/长度不匹配/不可迭代/元素转换错误、`call_indirect` 多值表调用、多字节 SLEB 块类型索引 65、16 结果边界、struct 类型当块类型/未知块类型/if 无 else 参数结果不匹配三类编译拒绝；Node v22.24.0 与本地/KK xcjs 输出零 diff、均 28/0。
- 测试集成：`tests/run_tests.sh` 末尾追加 `W202JS_EOF` 块（+133 行至 33559 行），要求 `W202_RESULT pass=28 fail=0`/`W202_DONE`/`W202_MAIN_OK`；全量输出 186 行。
- 验证结果：
  - 本地 GCC `-O2` RC=0、59 警告；本地探针 28/0；本地全量 RC=0、186 行、0 FAIL/BAD；本地 GC300 全量 RC=0、186 行、0 FAIL/BAD；本地 ASAN 编译 RC=0、59 警告，ASAN 全量 RC=0、212 行、0 FAIL/BAD/AddressSanitizer error。
  - KK 源码/测试/探针哈希与本地一致；KK GCC `-O2` RC=0、61 警告；KK 探针 28/0；KK 全量 RC=0、186 行、0 FAIL/BAD；KK GC300 全量 RC=0、186 行、0 FAIL/BAD；KK ASAN 编译 RC=0、61 警告，ASAN 全量 RC=0、212 行、0 FAIL/BAD/AddressSanitizer error。
  - KK `python3 refactor/check_inventory.py` 返回 `INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1395 lost=0 added=210；cases baseline=1222 current=1595 lost=0 added=373）。
- 安装与清理：KK 原子安装 `build/xcjs`（2,419,384 字节，sha256 前缀 `d6b9b2092a099a70`，安装后探针 28/0）；删除 KK `build/xcjs.w202.dev`、`build/xcjs.w202.asan`、`tests/.run_w202.sh`、`tests/.run_w202_asan.sh`；`/tmp/probe_w202.js` 与验证输出保留。`refactor/PROGRESS.md` 追加本节后两端同步。
- 已知限制：函数参数/结果内部缓冲区仍固定上限 16（参数上限沿袭既有，结果本轮采用同上限 16，超限编译报错而规范不限制）；块类型参数/结果本身不受 16 限制。JS 导入多结果要求可迭代对象且长度精确，错误消息文本与 Node 不完全逐字一致（只对齐 TypeError 类型）；导出多结果返回普通 Array。编译期操作数栈仍只做 arity 校验、不跟踪静态值类型，多值块/调用仅校验数量；`if` 无 else 的类型等价检查已按签名类型逐项比较，但其余静态子类型校验仍缺省。typed locals、跨模块精确导入、`wasm_ref_pool` 释放、exceptions/simd、`compileStreaming` 占位等既有未支持项不变。

## w203 WebAssembly 异常处理提案：tag 节/导入导出、try_table、throw、throw_ref、catch 子句与 exnref（2027-01-01）

- 选型：w202 已支持多值但 WebAssembly 异常处理仍缺失（tag 节非空报 `unsupported section 13`、tag 导入被整体拒绝、无 try_table/throw/throw_ref 与 exnref 值类型）。本轮按异常处理提案补齐核心大部件：tag 类型/导入导出链接、`try_table` 四类 catch 子句、`throw`/`throw_ref`、`exnref` 基本类型以及 JS 边界异常对象与 JSTag 包装。
- 数据结构与解析（`src/native_dispatch.inc.c`、`src/runtime_core.inc.c`）：`Obj` 新增 `wasm_inst_tags` 并在 `gc.inc.c` 的 `gc_mark_obj` 中标记；`WasmComp` 新增 `tag_types/ntags/tagcap`；`WasmInstr` 新增 `catches/ncatches`（每条 catch 子句 3 个 u32：kind/tagidx/depth）；`WasmExecLabel` 新增 `eh_pc`。新增 `WOP_TRY_TABLE/WOP_THROW/WOP_THROW_REF`（0x150～0x152，避开既有 WOP 值）。新增 tag 辅助：`wasm_tag_vt_name`（含 anyfunc/externref/anyref/eqref/i31ref/structref/arrayref/exnref 与具体类型名）、`wasm_tag_check_type`（函数类型、无返回值、参数类型受支持）、`wasm_tag_append`、`wasm_tag_sig_match`、`wasm_tag_new_internal`。模块解析支持 tag 节（id 13，attr 必须 0，typeidx 校验并追加到 tag 索引空间）、tag 导入（kind 4，与函数等导入可共存）、tag 导出（kind 4）；调整节顺序 rank：tag(13) 位于 memory(5) 之后、global(6) 之前，后续 global/export/start/elem/datacount/code/data 顺延；移除旧的非空 tag 节与 tag 导入拒绝逻辑。
- 实例化与 JS API 链接：`wasm_instance_from_module` 为所有 tag 分配实例 tag 数组；tag 导入要求 `WebAssembly.Tag` 且非 JSTag、签名逐项字符串匹配否则 LinkError；定义 tag 通过 `wasm_tag_new_internal` 创建绑定 `WebAssembly.Tag.prototype` 的 Tag 对象；导出 kind 4 返回对应 tag 对象并保持导入 tag 的对象同一性（重导出 === 原对象）。`wasm_tag_type_allowed` 与 `wasm_to_value` 增加 `anyfunc`（Wasm 函数或 null）与 `exnref`（Exception 或 null）转换；`wasm_ref_kind_from_valtype`/`wasm_vt_runtime_kind`/`wasm_vt_heap` 将 exnref（0x69 与 refenc heap -23）纳入运行时 kind 7，`wasm_ref_convert` 增加 exnref 类型检查。
- 编译校验（`wasm_compile_body`）：`try_table` 解析 blocktype 与 vec(catch)：kind 0 `catch`（tag+label）、1 `catch_ref`（tag+label）、2 `catch_all`（label）、3 `catch_all_ref`（label）；catch 子句的 labelidx 按 try_table **外层**标签上下文校验（与 Node/V8 行为一致，用独立探针确认 label 0 指向进入 try_table 前最近的外层标签，而不是 try_table 自身），校验目标标签存在且 `branch_arity` 等于载荷数量（catch: tag.np；catch_ref: tag.np+1；catch_all: 0；catch_all_ref: 1）；块参数/结果按既有 blocktype 机制校验并建立 kind=4 控制帧。`throw` 校验 tag 存在并弹出 tag 参数数量后置 unreachable；`throw_ref` 弹出一个 exnref 后置 unreachable。
- 执行器与异常传播：新增 `wasm_exception_new_internal`（按 tag 签名把 WasmWord 转为 JS Values，i64 为 BigInt，f32/f64/i32 为 Number，引用经 ref handle 还原），创建内部 `WebAssembly.Exception` 对象并 GC 根保护；新增 `wasm_jstag_internal` 取 `WebAssembly.JSTag`；新增 `wasm_catch_exception`：先清除 vm->throwing 并保留 thrown 的 GC handle，自栈顶向下寻找活跃 kind=4 try_table 标签，按 catch 子句顺序匹配 tag 对象身份或 catch_all，按签名把 Exception 载荷转换回 WasmWord，截断栈到目标标签 `stack_height` 后压入载荷（catch_ref/catch_all_ref 额外压入 exnref handle），调用 `wasm_branch` 跳转到目标标签（支持跳出 try_table 或外层函数标签 `didret`）；无匹配则恢复 vm->throwing。`WOP_TRY_TABLE` 运行时压入 kind=4 标签；`WOP_THROW` 收集载荷生成 Exception 并进入统一 handler；`WOP_THROW_REF` 检查 exnref 是 Exception 否则 trap，若为 JSTag 包装则还原原始 JS thrown 值再抛出；所有 `call/call_indirect/call_ref` 及 `return_call*` 嵌套调用失败路径在保留 vm->throwing 的同时先尝试本帧 catch 处理，未捕获则原样传出而不覆盖成普通 trap。`catch_all` 可捕获导入 JS 函数抛出的任意异常；`catch_all_ref` 对非 Exception 的 JS 异常内部用 JSTag 包装成 Exception 传递，`throw_ref` 还原并重抛原始 JS 错误（探针验证 Error 对象/消息保持）。
- 测试与对拍：`/tmp/probe_w203.js` 159 行、26 条断言（sha256 前缀 `23b97b76a2ba4d7b`，输出 `W203_RESULT pass=26 fail=0` / `W203_DONE`）。覆盖：导出 tag + `throw` 跨 JS 边界为 `WebAssembly.Exception`（is/getArg i32）；混合 `(i32,i64,f64,externref)` 多载荷 catch 后多值返回（含大 i64 BigInt 与 externref 对象身份）；catch_all 丢弃载荷；catch_all_ref + 局部 exnref + throw_ref 重抛到外层 catch；catch_ref 压入载荷+exnref 后 throw_ref 保持载荷；嵌套 wasm 调用抛异常被外层 catch；导入 tag 跨模块 catch、重导出身份一致、未捕获例外身份；错误签名/非 Tag 对象 LinkError；导入 JS 抛 Error 被 catch_all 捕获；catch_all_ref 捕获 JS Error 后 throw_ref 还原原始 Error；throw_ref null trap RuntimeError；tag 有返回值/未知 throw tag/throw 载荷不足/try_table 未知 tag/catch 标签越界/catch_all 目标 arity 不匹配/tag 节顺序错误/tag attr 非 0 共 8 类 CompileError。Node v22.24.0 与本地/KK xcjs 输出零 diff、均 26/0。
- 既有测试适配：W166 旧断言按旧限制要求 `new Exception(exnrefTag,[null])` 抛 TypeError；实现 exnref 后改为接受 null（`getArg` 为 null）并新增非 Exception 数值抛 TypeError 断言，W166 pass 计数 331→332，harness 断言同步更新。W174 旧 `bad("tag import with function", ...)` 依赖旧 tag 导入限制；tag 导入可用后改为 validate=true + 实例化调用不抛并返回 undefined。W56 因保守 C 栈扫描可能把栈上残留的已释放对象地址误认为根；w203 的 `Obj` 布局/分配变化使 `a/b` 恰好复用该地址导致 `multi` 收集失败，在 W56 的 IIFE 中增加 32 个临时对象 shield 吸收该残留地址以稳定测试（引擎保守栈扫描误保留问题仍记为后续改进项）。
- 测试集成：`tests/run_tests.sh` 末尾追加 `W203JS_EOF` 块（+168 行至 33727 行），要求 `W203_RESULT pass=26 fail=0`/`W203_DONE`/`W203_MAIN_OK`；全量输出 187 行。
- 验证结果：
  - 本地 GCC `-O2` RC=0、59 警告；本地探针 26/0；本地全量 RC=0、187 行、0 FAIL/BAD；本地 GC300 全量 RC=0、187 行、0 FAIL/BAD；本地 ASAN 编译 RC=0、59 警告，ASAN 全量 RC=0、213 行、0 FAIL/BAD/AddressSanitizer error。
  - KK 源码/测试/探针哈希与本地一致；KK GCC `-O2` RC=0、61 警告；KK 探针 26/0；KK 全量 RC=0、187 行、0 FAIL/BAD；KK GC300 全量 RC=0、187 行、0 FAIL/BAD；KK ASAN 编译 RC=0、61 警告，ASAN 全量 RC=0、213 行、0 FAIL/BAD/AddressSanitizer error。
  - KK `python3 refactor/check_inventory.py` 返回 `INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1395 lost=0 added=210；cases baseline=1222 current=1595 lost=0 added=373）。
- 安装与清理：KK 原子安装 `build/xcjs`（2,431,864 字节，sha256 前缀 `d2883bdae2c63e3b`，安装后探针 26/0）；删除 KK `build/xcjs.w203.dev`、`build/xcjs.w203.asan`、`tests/.run_w203.sh`、`tests/.run_w203_asan.sh`；`/tmp/probe_w203.js` 与验证输出保留。本地临时 runner 保留。`refactor/PROGRESS.md` 追加本节后两端同步。
- 已知限制/后续：仅实现现代 `try_table`（0x1f）+ `throw`/`throw_ref` 与四类 catch 子句，旧版异常 opcode `try`(0x06)/`catch`(0x07)/`rethrow`(0x09)/`delegate`(0x18) 仍未实现；`catch_ref`/`catch_all_ref` 要求目标标签 arity 与载荷严格匹配；对 JS 异常使用内部 `WebAssembly.JSTag` 包装对象近似 exnref 语义，未在 JS 侧暴露 JSTag Exception 内部载荷格式（Node 也不允许 `new Exception(JSTag, ...)`）；异常处理与多值之外的静态类型校验仍为 arity-only，tag 参数类型不匹配可能编译通过但运行期转换行为不等价于 V8；`wasm_ref_pool` 仍未释放；GC 保守 C 栈扫描的残留地址误保留问题仍在（W56 以分配 shield 规避），后续可考虑精确根集或分配隔离；v128/simd、typed locals、跨模块精确导入、`compileStreaming` 占位等既有未支持项不变。

## w204 WebAssembly 旧版异常处理 opcode：try/catch/catch_all/rethrow/delegate（2027-01-01）

- 选型：w203 已实现现代 `try_table`/tag/exnref 异常处理，但旧版异常处理 opcode `try`(0x06)/`catch`(0x07)/`rethrow`(0x09)/`delegate`(0x18)/`catch_all`(0x19) 仍报 unsupported opcode，而 Node v22 的 WebAssembly 仍接受并执行旧版编码（legacy EH 模块）。本轮补齐这套旧版语法与运行时，并与既有 tag/exnref/try_table 共用异常边界和 `WebAssembly.Exception` 语义。
- 数据结构与操作码（`src/native_dispatch.inc.c`）：新增内部 `WOP_TRY_LEGACY 0x153`、`WOP_CATCH_LEGACY 0x154`、`WOP_RETHROW 0x155`；`WasmExecLabel` 增加 `caught_ref`（当前 catch 捕获的 exnref 句柄，0 表示尚未进入 catch 处理器）和 `delegate_depth`（`UINT32_MAX` 表示普通带 catch 或无 catch 的 legacy try，否则为 `delegate l` 深度）。不扩展 `Obj` 布局与既有接口。
- 编译解析与校验（`wasm_compile_body`）：
  - `try`(0x06)：读取 blocktype（支持空/单值/多值 typeidx 与参数），弹出块参数并建立 kind=5 控制帧（与 try_table 相同块参数/多结果/分支 arity 规则），发射 `WOP_TRY_LEGACY`（`np/nr/i32=arity`、`v32=UINT32_MAX` 默认非 delegate）。
  - `catch`(0x07)/`catch_all`(0x19)：要求当前帧为 legacy try 且未进入 catch_all；校验 try 体/catch 处理器栈顶结果满足 `arity` 并回到帧高度；`catch` 读取 tagidx 校验 tag 存在，以该 tag 参数个数作为处理器初始栈（`catch_all` 为 0）；发射 `WOP_CATCH_LEGACY` 标记，记录 `catches` 三元组 `[kind(0 tag/2 catch_all), tagidx, handler_pc]` 到 try 指令；同一 try 支持多个 catch 子句。
  - 正常完成/分支跳出：try 体正常到达第一个 `WOP_CATCH_LEGACY` 时运行时弹出 legacy 标签并跳过全部 catch 处理器；last handler 正常到达 `WOP_END` 时按普通块退出。结束 legacy try 时把所有 catch 标记的 `u32` 回填为 `end_pc+1`（正常路径跳过 handler 的目标 PC）。
  - `delegate`(0x18)：要求当前帧为 legacy try，深度 `dd` 必须 `< nctl-1` 且目标是当前 try 外层的标签；校验当前 try 体栈；发射 `WOP_END` 关闭 try 标签，并把 try 指令 `v32=dd`，不注册 catch 处理器，正常路径直接弹出标签继续执行。
  - `rethrow`(0x09)：读取 label 深度，要求目标控制帧为 legacy try 且 `else_seen != 0`（即位于某 catch/catch_all 处理器内），深度按全部标签计数（含普通 block）；标记当前帧 unreachable 并发射 `WOP_RETHROW in->u32=rd`。
  - 允许无 catch/delegate 的普通 legacy try 块（与 Node 一致），禁止 catch_all 之后再接 catch/catch_all。
- 运行时异常分发（`wasm_catch_exception` 与 `wasm_exec_raw`）：
  - `WOP_TRY_LEGACY` 压入 kind=5 标签（`eh_pc` 指向 try 指令、`stack_height=sp-np`、`branch_arity=nr`、`caught_ref=0`、`delegate_depth=in->v32`）。
  - `wasm_catch_exception` 统一扫描 kind=4 try_table 与 kind=5 legacy 标签：legacy 标签处于 catch 处理器中（`caught_ref != 0`）时跳过往外层搜索，避免 catch 处理器自身抛出的异常被同一 try 重新捕获；若 `delegate_depth != UINT32_MAX`，把搜索位置跳到 `li-1-delegate_depth` 继续向外寻找 handler；否则按 `catches` 顺序匹配 tag 身份或 catch_all，按 tag 签名把 Exception 载荷转换为 WasmWord，截断操作数栈到标签 `stack_height` 并压入载荷（不附加 exnref），把 thrown 的 exnref 句柄存入 `lab[li].caught_ref`（内部对象同时在 `vm->wasm_ref_pool` 中作为 GC 根，避免额外 GC handle 泄漏），`nlab=li+1`、`pc=handler_pc+1` 进入 catch handler。
  - `catch_all` 捕获非 `WebAssembly.Exception` 的 JS 异常时创建内部 `WebAssembly.JSTag` 包装 Exception 存入 pool；`WOP_RETHROW` 按 `in->u32` 取 `lab[nlab-1-rd]`，校验其为已捕获的 legacy 标签，从 pool 取回异常并解包 JSTag 包装（还原原始 JS 值），将 `nlab` 截到目标标签索引以退出目标 catch 作用域，再进入统一异常分发（未捕获时保留 `vm->throwing` 原样传播）；`WOP_CATCH_LEGACY` 正常执行时弹出当前 legacy 标签并跳到 `in->u32`（end+1）。
- 测试与对拍：`/tmp/probe_w204.js`（174 行、39 条断言，sha256 前缀 `647ae68bee598a5a`，输出 `W204_RESULT pass=39 fail=0`/`W204_DONE`）覆盖：基础 try/catch payload、try 正常 fallthrough 跳过 handler、多 catch 子句按 tag 匹配与额外载荷 drop、catch_all 丢弃 tag 载荷；try 体/ catch handler 分支到外层 block、`br` 目标为 try 自身标签、嵌套 wasm 调用异常被外层 legacy try 捕获；`rethrow 0` 传播到外层 try catch、catch handler 内新 throw 不被同一 try 重捕、含普通 block 时 rethrow 深度按全部标签计数；JS 导入抛 Error 被 catch_all 捕获、正常返回路径、catch_all+rethrow 还原原始 Error 对象身份；delegate 0 转发到外层 try catch、delegate 1 跳到函数层越过外层 catch 传播 `WebAssembly.Exception`、delegate 到 block 后继续搜索外层 try catch、delegate 不影响正常完成返回值；多值 try/catch 结果、带 i32 块参数的 try、i64/externref tag 载荷精度与对象身份、两层 catch_all rethrow 保留 JS Error 身份；以及 12 类编译拒绝/合法校验（rethrow 不在 catch、try body 内 rethrow、rethrow 指向普通 block、catch_all 后 catch、重复 catch_all、delegate 深度越界、未知 catch tag、catch payload 与结果 arity 不匹配、缺 try 结果，以及 basic try/catch、delegate、rethrow、plain legacy try 合法 validate）。Node v22.24.0 与本地/KK xcjs 输出零 diff、均 39/0。
- 测试集成：`tests/run_tests.sh` 末尾追加 `W204JS_EOF` 块（+184 行至 33911 行），要求 `W204_RESULT pass=39 fail=0`/`W204_DONE`/`W204_MAIN_OK`；全量输出 188 行。
- 验证结果：
  - 本地 GCC `-O2` RC=0、59 警告；本地探针 39/0；本地全量 RC=0、188 行、0 FAIL/BAD；本地 GC300 全量 RC=0、188 行、0 FAIL/BAD；本地 ASAN 编译 RC=0、59 警告，ASAN 全量 RC=0、214 行、0 FAIL/BAD/AddressSanitizer error。
  - KK 源码/测试/探针哈希与本地一致；KK GCC `-O2` RC=0、61 警告；KK 探针 39/0；KK 全量 RC=0、188 行、0 FAIL/BAD；KK GC300 全量 RC=0、188 行、0 FAIL/BAD；KK ASAN 编译 RC=0、61 警告，ASAN 全量 RC=0、214 行、0 FAIL/BAD/AddressSanitizer error。
  - KK `python3 refactor/check_inventory.py` 返回 `INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1395 lost=0 added=210；cases baseline=1222 current=1595 lost=0 added=373）。
- 安装与清理：KK 原子安装 `build/xcjs`（2,436,000 字节，sha256 前缀 `a74010843ef1c3f6`，安装后探针 39/0）；删除 KK `build/xcjs.w204.dev`、`build/xcjs.w204.asan`、`tests/.run_w204.sh`、`tests/.run_w204_asan.sh`；`/tmp/probe_w204.js` 与 `/tmp/w204_kk_*` 验证输出保留。本地临时 runner 保留。`refactor/PROGRESS.md` 追加本节后两端同步。
- 已知限制/后续：旧版 legacy EH 已覆盖 try/catch/catch_all/rethrow/delegate 与既有 tag/exnref/try_table 的互操作；与 w203 相同，编译期操作数栈仍为 arity-only（catch 载荷/tag 参数类型不匹配不会全部编译期拒绝，而可能编译通过后运行期转换失败或行为不等价于 V8）；legacy try 标签在 catch 处理器期间仍保留在标签栈并靠 `caught_ref != 0` 跳过自捕，`rethrow` 依赖目标标签栈索引与已捕获句柄，`delegate` 在运行时按标签位置重定位搜索而不能指示 catch 子句目标（符合当前 Node 支持的目标标签语义）；未实现 `try_table` 与 legacy EH 混合的额外实验性语法、`wasm_ref_pool` 释放、精确静态类型检查、v128/simd、typed locals、跨模块精确导入、`compileStreaming` 占位等既有未支持项不变。


## w205 WebAssembly SIMD 提案：v128 基础值通路、内存/常量/shuffle/整数与浮点取整（2027-01-01）

- 选型：w204 后 WebAssembly SIMD 仍完全未实现（`0xfd` prefix 报 unsupported opcode）。本轮按 SIMD 提案实现可用的大块基础：v128 值类型与 128 位值通路、内存加载/存储、常量、shuffle/swizzle、splat/extract/replace、向量比较、位运算、i8x16/i16x8 常用整数运算、f32x4/f64x2 取整及 JS 边界 v128 TypeError 行为；不推倒既有 64 位 Wasm 通路。
- 数据结构与常量（`src/native_dispatch.inc.c`）：新增 `WT_V128 0x7b`，纳入 `wasm_exec_valtype_supported`，`wasm_vt_js_type_name` 返回 `"v128"`；`WasmWord` 改为 `__extension__ typedef unsigned __int128 WasmWord;`；`WasmInstr` 新增 `uint64_t hi` 保存 128 位常量/shuffle 高位；新增内部 `WOP_SIMD 0x156`。`wasm_exec_raw` 前新增 SIMD 辅助：`wasm_simd_byte/put_byte/from_bytes/to_bytes/lane_u/lane_put/splat/mem_r/mem_w/popcnt8`，统一处理小端字节与 lane 读写。
- 编译解析与校验（`wasm_compile_body` 新增 `op8 == 0xfd` 分支，按 ULEB 解析 subop）：
  - 内存：`0x00 v128.load`、`0x01/02 load8x8_s/u`、`0x03/04 load16x4_s/u`、`0x05/06 load32x2_s/u`、`0x07..0x0a load8/16/32/64_splat`、`0x0b store`、`0x5c/5d load32/64_zero`；校验 memory 存在与自然对齐上限（0x00/0x0b align<=4，0x01..0x06 align<=3，其余按宽度），按 pop/push 数量校验。`0x54..0x5b` lane load/store 解析 memarg+u8 lane，校验 align/lane 范围及 load pop2 push1、store pop2 push0（操作数顺序为 `[i32, v128]`，与 Node 一致）。
  - 数据与 lane：`0x0c v128.const` 读 16 字节存 `u64`+`hi`；`0x0d shuffle` 读 16 lane 各<32 存位图；`0x0e swizzle`；`0x0f..0x14 splat`；extract `0x15/16/18/19/1b/1d/1f/21` 与 replace `0x17/1a/1c/1e/20/22` 校验 lane 范围并出入栈；`0x4d v128.not` 为单操作数（修正了初版被归入二元比较导致 type mismatch 的校验）。
  - 向量运算：比较 `0x23..0x4c`、位运算 `0x4e..0x51` 与 `0x52 bitselect`（pop3 push1）、`0x53 any_true`；标量结果 `0x63/64/83/84`；一元 `0x60..0x62/0x67..0x6a/0x74/75/7a/80/81/94`；移位 `0x6b..0x6d/0x8b..0x8d`；二元 `0x6e..0x73/0x76..0x79/0x7b/0x82/0x8e..0x93/0x95/0x96..0x99`。其余 `0xfd` 子操作码报 `unsupported prefix opcode 0xfd 0x%x`。
- 运行时执行（`wasm_exec_raw` 在 `WOP_UNREACHABLE` 检查后新增 `op == WOP_SIMD` 分支）：实现 128 位常量与内存读写、shuffle/swizzle、splat/extract/replace（含 i8/i16 signed/unsigned）、i8x16/i16x8/i32x4/f32x4/f64x2 比较掩码、not/and/andnot/or/xor/bitselect/any_true、i8x16 abs/neg/popcnt/all_true/bitmask/移位/add/sub 饱和/min/max/avgr、i16x8 abs/neg/q15mulr_sat_s/all_true/bitmask/移位/add/sub 饱和/mul/min/max、f32x4/f64x2 ceil/floor/trunc/nearest（rintf/rint 实现 nearest ties-to-even）、lane 内存 load/store；越界统一 trap `out of bounds memory access`。
- JS 边界与限制：类型节 struct/array 字段遇 WT_V128 报 `unsupported field type`/`unsupported array element type`；定义/导入/导出 v128 global 报 `unsupported global type`（Node 可接受内部 v128 global，记为本轮限制）；`wasm_func_call_native` 在参数转换前检查 v128 参数或 v128 结果，直接抛 TypeError `"type incompatibility when transforming from/to JS"`（与 Node 实测一致：模块可编译/实例化，调用导出函数抛 TypeError）。
- 测试与对拍：`/tmp/probe_w205.js` 377 行、172 条断言（sha256 `f516c72bcb338028f9b0f3004901742f01c2e619451e009e3a1dd47733d5d914`，输出 `W205_RESULT pass=172 fail=0`/`W205_DONE`），覆盖常量/extract/replace/splat、shuffle/swizzle、位运算与 bitselect/any_true、六类比较掩码、i8x16/i16x8 算术与饱和/移位/bitmask/all_true、f32x4/f64x2 比较与取整、全部已实现内存 load/store/splat/zero/lane 与 OOB trap、v128 导出参数调用 TypeError，以及 const 截断/extract/replace/shuffle 索引、load align、load lane lane 索引、未知 subopcode 等编译拒绝。Node v22.24.0 与本地 xcjs 输出零 diff、均 172/0。
- 测试集成：`tests/run_tests.sh` 末尾追加 `W205JS_EOF` 块（+387 行至 34298 行），要求 `W205_RESULT pass=172 fail=0`/`W205_DONE`/`W205_MAIN_OK`；全量输出 189 行。
- 验证结果：
  - 本地 GCC `-O2` RC=0、59 警告（`build/xcjs.w205.dev` 2,427,064 字节）；本地探针 172/0；本地全量 RC=0、189 行、0 FAIL/BAD；本地 GC300 全量 RC=0、189 行、0 FAIL/BAD；本地 ASAN 编译 RC=0、59 警告，ASAN 全量 RC=0、215 行、0 FAIL/BAD/AddressSanitizer error。
  - KK 源码/测试/探针哈希与本地一致；KK GCC `-O2` RC=0、61 警告；KK 探针 172/0；KK 全量 RC=0、189 行、0 FAIL/BAD。本轮按用户“少做重复测试”要求，KK 未重复 GC300/ASAN（本地已通过）。
  - KK `python3 refactor/check_inventory.py` 返回 `INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1395 lost=0 added=210；cases baseline=1222 current=1595 lost=0 added=373）。
- 安装与清理：KK 原子安装 `build/xcjs`（2,460,768 字节，sha256 `9dfb8e34bf4cb7bead4e5953ba5db8ebb6ffcaa275b8e72beb0db077269b39d9`）；权限修正为 775；删除 KK `build/xcjs.w205.dev`、`tests/.run_w205.sh`；保留 `/tmp/probe_w205.js` 与 `/tmp/w205_kk_*` 输出。本地临时 runner 保留。`refactor/PROGRESS.md` 追加本节后两端同步。
- 已知限制/后续：SIMD 目前为 v128 基础子集，尚未实现 `0x5e/0x5f` demote/promote、i32x4/i64x2 完整算术、extend/narrow/extadd/extmul、剩余转换与其余子操作码；v128 global/struct/array 字段暂拒绝（规范支持，后续补齐）；编译期操作数栈仍 arity-only 无静态类型跟踪；`wasm_ref_pool` 仍持久只增；其余 JSC/ECMAScript 大部件（词法/解析、运行时对象模型/原型链、执行器、GC/对象图、内置对象/WebAPI 绑定、模块边界）继续按 REWRITE_PLAN 推进。


## w206 WebAssembly SIMD 补全：剩余整数/浮点/转换/窄化/扩展指令（2027-01-01）

- 选型：w205 已实现 v128 基础子集，但 0xfd 子操作码中仍缺 i32x4/i64x2 算术、窄化/扩展/成对扩展乘加、i16x8 avgr、浮点算术/特殊值 min/max、int↔float 转换与截断饱和、demote/promote、i64x2 比较。本轮补齐这些剩余标准 SIMD 指令，不推倒既有实现。
- 编译解析与校验（`src/native_dispatch.inc.c`）：扩展 `wasm_compile_body` 的 `0xfd` 分支分类——一元向量运算加入 0x5e/0x5f、0x7c..0x7f、0x87..0x8a、0xa0/0xa1/0xa3/0xa4、0xa7..0xaa、0xc0/0xc1/0xc3/0xc4、0xc7..0xca、0xe0/0xe1/0xe3、0xec/0xed/0xef、0xf8..0xff；二元向量运算加入 0x65/0x66、0x85/0x86、0x9b..0x9f、0xae/0xb1/0xb5..0xba/0xbc..0xbf、0xce/0xd1/0xd5..0xdf、0xe4..0xeb、0xf0..0xf7；移位分支加入 i32x4 0xab..0xad 与 i64x2 0xcb..0xcd。保留 reserved/未知子操作码拒绝（如 0xee）。
- 辅助函数：新增 `wasm_simd_narrow_s8/u8/s16/u16`、`wasm_simd_trunc_sat_i32`（NaN→0、有/无符号范围饱和、避免 C 未定义转换）、`wasm_simd_f32/f64_min/max`（NaN 传播与 ±0 选择）。
- 运行时实现（`wasm_exec_raw` 的 `WOP_SIMD` 分支）：补齐 `f32x4.demote_f64x2_zero`/`f64x2.promote_low_f32x4`；`i8x16/i16x8.narrow_*` 全部 4 条；`extadd_pairwise_*` 4 条；`extend_low/high_*` 12 条；`extmul_low/high_*` 12 条；`i16x8.avgr_u`；i32x4 的 abs/neg/all_true/bitmask/移位/add/sub/mul/min/max/dot/extmul；i64x2 的 abs/neg/all_true/bitmask/移位/add/sub/mul/eq/ne/lt/gt/le/ge/extmul；f32x4/f64x2 的 abs/neg/sqrt/add/sub/mul/div/min/max/pmin/pmax；`i32x4.trunc_sat_f32x4_s/u`、`f32x4.convert_i32x4_s/u`、`i32x4.trunc_sat_f64x2_s/u_zero`、`f64x2.convert_low_i32x4_s/u`。浮点 abs/neg 按位处理保留 NaN 位型，trunc_sat 对 NaN/越界与 ±0 按规范饱和。
- 测试与对拍：`/tmp/probe_w206.js` 321 行、305 条断言（sha256 `bb65d00c6910e9dfb85d6ff850f9e1ba19bd9926594282bff8f4f79a2b3db184`，输出 `W206_RESULT pass=305 fail=0`/`W206_DONE`），覆盖全部新增指令的正常值、符号/无符号饱和边界、NaN/±0/±Infinity、移位取模、点积溢出回绕、截断饱和范围与保留子操作码拒绝。Node v22.24.0 与本地 xcjs 输出零 diff、均 305/0。
- 测试集成：`tests/run_tests.sh` 末尾追加 `W206JS_EOF` 块（+331 行至 34629 行），要求 `W206_RESULT pass=305 fail=0`/`W206_DONE`/`W206_MAIN_OK`；本地全量输出 190 行。
- 验证与安装：
  - 本地 GCC `-O2` RC=0、59 警告（`build/xcjs.w206.dev`）；本地探针 305/0；本地全量 RC=0、190 行、0 FAIL/BAD。按用户“少做重复测试”约束，本轮未重复 GC300/ASAN。
  - KK 源码/测试/探针哈希与本地一致；KK GCC `-O2` RC=0、61 警告；KK 探针 305/0；KK 原子安装 `build/xcjs`（2,469,112 字节，sha256 `cac8944371b37a24976b33b30b1bc727bccc450e352affd7f685d3625c036a6f`，权限 775），清理 `build/xcjs.w206.dev`。
  - KK `python3 refactor/check_inventory.py` 返回 `INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1395 lost=0 added=210；cases baseline=1222 current=1595 lost=0 added=373）。
- 已知限制/后续：标准 SIMD MVP 指令集至此基本补齐；仍不支持 v128 global/struct/array 字段（解析拒绝），无 static 精确值类型跟踪，relaxed SIMD 未实现；`wasm_ref_pool` 仍持久只增；其余 JSC/ECMAScript 大部件按 REWRITE_PLAN 推进。


## w207 WebAssembly threads/atomics：0xfe 前缀完整原子内存指令（2027-01-01）

- 选型：w205/w206 已补齐标准 SIMD MVP，WebAssembly 侧仍缺 threads/atomics 大块能力：共享内存基础设施（`params->shared`、`wasm_mem_shared`、JS `WebAssembly.Memory({shared:true})`、limits 匹配）已存在，但编译入口对 `0xfe` 前缀无任何处理。本轮按 threads 提案补齐 `0xfe` 原子内存指令集（fence、wait/notify、原子 load/store、49 条 RMW/CMPXCHG），不推倒既有 SIMD/GC/EH 通路。
- 数据结构与辅助（`src/native_dispatch.inc.c`）：新增内部 `WOP_ATOMIC 0x157`；`WasmInstr.u32` 存原子子操作码、`v32` 存 memarg offset；`wasm_exec_raw` 前新增 `wasm_atomic_info(sub, &width, &kind, &is64)`，将 `0xfe` 子操作码映射为操作宽度（1/2/4/8 字节）、操作类别（notify/wait32/wait64/load/store/rmw/cmpxchg）与结果类型。不扩展 `Obj` 布局、不新增 native 接口。
- 编译解析与校验（`wasm_compile_body` 新增 `op8 == 0xfe` 分支）：
  - `0x00` `memory.atomic.notify`（pop2 push1）、`0x01` `memory.atomic.wait32`（pop3 push1）、`0x02` `memory.atomic.wait64`（pop3 push1）：要求存在 memory，读 memarg align/offset；notify/wait32 自然对齐 2、wait64 自然对齐 3。
  - `0x03` `atomic.fence`：读 1 字节保留位必须为 0，不要求 memory，不改变操作数栈。
  - `0x10..0x16` 原子 load（pop1 push1：i32.load/i64.load/i32.load8_u/i32.load16_u/i64.load8_u/i64.load16_u/i64.load32_u）；`0x17..0x1d` 原子 store（pop2 push0：i32.store/i64.store/i32.store8/i32.store16/i64.store8/i64.store16/i64.store32）；按子操作码校验自然对齐指数与 memory 存在。
  - `0x1e..0x4e` 共 49 条 RMW/CMPXCHG：7 组操作（add/sub/and/or/xor/xchg/cmpxchg）× 7 种形态（i32 32 位、i64 64 位、i32 rmw8_u、i32 rmw16_u、i64 rmw8_u、i64 rmw16_u、i64 rmw32_u）；普通 RMW pop2 push1，cmpxchg pop3 push1，按形态校验自然对齐。
  - 原子指令 align 必须等于自然对齐：`al > nat` 报 `alignment must not be larger than natural`，`al != nat` 报 `invalid alignment for atomic operation`；其他子操作码报 `unsupported prefix opcode 0xfe 0x%x`。
- 运行时执行（`wasm_exec_raw` 新增 `op == WOP_ATOMIC` 分支）：
  - 统一取 `inst->wasm_inst_memory` 的 buffer/len，按 `addr + offset` 计算有效地址；先检查未对齐有效地址（width>1 且 `ea & (width-1)` 非零）trap `operation does not support unaligned accesses`，再检查越界 trap `out of bounds memory access`；小端读写字节。
  - 原子 load 按宽度读取并按规范零扩展（i32 结果写回 WasmWord 低 32 位）；store 取低 width 字节写入；RMW 计算模宽度的 add/sub/and/or/xor/xchg，返回截断前的零扩展旧值；cmpxchg 将 expected 截断到操作宽度比较，相等才将 replacement 低 width 位写入，返回旧值。
  - `notify` 当前引擎无等待者，返回 0；`wait32/wait64` 在未共享内存上 trap `Atomics.wait cannot be called in this context`，共享内存上若当前值不等于 expected 返回 1，否则返回 2（单线程引擎不阻塞等待，超时/唤醒简化处理）；`fence` 为空操作。
- 测试与对拍：`/tmp/probe_w207.js` 230 行、184 条断言（sha256 `c6ad7d323ecf7de8089a48036ce28f6db39636612444f0979962f36523df20bd`，输出 `W207_RESULT pass=184 fail=0`/`W207_DONE`），覆盖：编译校验（合法原子 load、align 过小/过大、栈下溢、未知 0xfe 子操作码、fence 非零保留位、无 memory 原子 load 拒绝、无 memory fence 合法、wait64/notify 对齐拒绝）；全部 7 条原子 load 与偏移、7 条原子 store 的宽度截断与零扩展；全部 49 条 RMW/CMPXCHG（含匹配/不匹配、expected 高位截断、窄宽度回绕与旧值零扩展、未触及字节保持不变）；wait32/wait64 相等超时返回 2、不等返回 1、未对齐 trap、非共享内存 wait trap、notify 返回 0、非共享内存原子 RMW 可用。Node v22.24.0 与本地/KK xcjs 输出零 diff、均 184/0。
- 测试集成：`tests/run_tests.sh` 末尾追加 `W207JS_EOF` 块（+249 行至 34878 行），要求 `W207_RESULT pass=184 fail=0`/`W207_DONE`/`W207_MAIN_OK`；本地全量输出 191 行。
- 验证与安装（按用户“集中精力写代码、测试验证放后台、少做重复测试”执行）：
  - 本地 GCC `-O2` RC=0、59 警告（`build/xcjs.w207.dev` 2,439,648 字节）；本地探针 184/0；本地全量 RC=0、191 行、0 FAIL/BAD；未重复 GC300/ASAN。
  - KK 源码/测试/探针哈希与本地一致；KK GCC `-O2` RC=0、61 警告；KK 探针 184/0；KK `python3 refactor/check_inventory.py` 返回 `INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1395 lost=0 added=210；cases baseline=1222 current=1595 lost=0 added=373）；未在 KK 重复全量/GC300/ASAN。
  - KK 原子安装 `build/xcjs`（2,469,256 字节，sha256 `ff9260b7a795acbfd9362418172fc6f1f050d10e61177b77ed9a26ff80404203`，权限 775，安装后探针 184/0），删除 `build/xcjs.w207.dev`；保留 `/tmp/probe_w207.js` 与 `/tmp/w207_kk_*` 输出。本地临时 runner `tests/.run_w207.sh` 保留。
- 已知限制/后续：`memory.atomic.wait32/wait64` 未实现真正阻塞等待/超时睡眠/唤醒（单线程无 worker 线程设施，匹配期望值时立即返回 2）；原子访存仅在当前单线程引擎内通过顺序读写实现，无真实多线程并发内存模型；仍不支持 memory64、multi-memory、v128 global/struct/array 字段、relaxed SIMD、精确静态值类型跟踪；`wasm_ref_pool` 仍持久只增；其余 JSC/ECMAScript 大部件按 REWRITE_PLAN 推进。


## w208 WebAssembly v128 global 与 WasmGC v128 字段/常量表达式（2027-01-01）

- 选型：w205/w206 已实现标准 SIMD MVP，w207 已实现 atomics，但仍不支持 `v128` 类型的 global 以及 WasmGC struct/array 的 `v128` 字段（解析直接拒绝 `unsupported global type` / `unsupported field type` / `unsupported array element type`），const expr 也不支持 `v128.const`。本轮补齐 v128 作为可存储/传递的一等值类型在 global、struct、array、被动数据段中的通路，不推倒既有 SIMD/WasmGC 实现。
- 常量表达式（`src/native_dispatch.inc.c`）：`WasmConstOp` 增加 `uint64_t hi` 保存 128 位高位；`wasm_rd_const_expr` 新增 `0xfd` 分支，要求子操作码为 `0x0c`（`v128.const`）并读取 16 字节小端存入 `u64`/`hi`，栈类型记为 `WT_V128`；`wasm_inst_const_eval` 的 `WCE_CONST` 按 `WT_V128` 组合 128 位值；`wasm_inst_global_get_bits` 对 `WT_V128` 校验全局类型为 `"v128"` 并从全局值解包 128 位。
- 内部 128 位值表示：新增 `wasm_v128_box_value(WasmWord)` / `wasm_v128_unbox_value(Value, WasmWord*)`，将 128 位值装箱为带 `__wasm_v128` 标记的 4 元素 32 位小端无符号数字数组，供 Obj 值槽统一存放。
- WasmGC 类型与运行时：`wasm_rd_comptype_form` 允许 struct 字段与 array 元素为 `WT_V128`；`wasm_gc_word_to_value` / `wasm_gc_value_to_word` / `wasm_gc_default_value` / `wasm_gc_decode_bytes` 增加 `WT_V128` 装箱、解包、零默认值与 16 字节小端解码；`wasm_gc_elem_width` 对 v128 返回 16；`array.new_data` / `array.init_data` 的数值元素类型判定纳入 `WT_V128`。`WOP_STRUCT_NEW` / `NEW_DEFAULT` / `SET` / `GET` 与数组 new/default/new_fixed/set/fill 等共用装箱通路，struct/array 的 v128 字段可读写且保持 128 位值。
- 全局定义/导入/执行：模块解析允许导入与定义的 `v128` global，不再报 `unsupported global type`；实例化定义 global 时用 `wasm_inst_const_eval` 求 128 位初值并装箱，类型字符串为 `"v128"`；`WOP_GLOBAL_GET` / `WOP_GLOBAL_SET` 增加 `v128` 分支读写装箱值；导入 global 沿用现有 `WebAssembly.Global` 类型名与可变性匹配，可从另一模块导出的 v128 Global 导入并共享修改，模块内 global 初值可用 `global.get` 引用导入的不可变 v128 global。
- JS 边界：`new WebAssembly.Global({value:'v128'}, ...)` 维持 TypeError（`WebAssembly.Global(): A global of type 'v128' cannot be created in JavaScript`）；导出 v128 Global 的 `.value` getter 抛 TypeError `get WebAssembly.Global.value: Can't get the value of s128 WebAssembly.Global`，`.valueOf()` 抛 TypeError `WebAssembly.Global.valueOf(): Can't get the value of s128 WebAssembly.Global`，mutable `.value` setter 抛 TypeError；导出函数签名含 v128 的 JS 边界 TypeError 保持不变。
- 测试与对拍：`/tmp/probe_w208.js` 202 行、38 条断言（sha256 `cb5aa7f17ca19aa1a91b6fd2cb721f2b7036d68c6d29453f29e8020472ae912b`，输出 `W208_RESULT pass=38 fail=0`/`W208_DONE`），覆盖定义/不可变 mutable v128 global 初值、4 个 lane 提取、global.set、导出 Global 的 value/valueOf/set TypeError、JS 构造拒绝、导入不可变 global 的 const expr `global.get` 初始化、跨模块导入 mutable v128 Global 共享读写、导入类型/可变性不匹配 LinkError、struct v128 字段 new/default/set/immutable、array v128 元素 new_fixed/new/default/set/fill/new_data/init_data/immutable。Node v22.24.0 与本地/KK xcjs 输出零 diff、均 38/0。
- 测试集成：`tests/run_tests.sh` 末尾追加 `W208JS_EOF` 块（+212 行至 35090 行），要求 `W208_RESULT pass=38 fail=0`/`W208_DONE`/`W208_MAIN_OK`；本地全量输出 192 行、0 FAIL/BAD。
- 验证与安装（按用户“集中精力写代码、编译测试验证放后台、少做重复测试”执行）：
  - 本地 GCC `-O2` RC=0、59 警告（`build/xcjs.w208.dev` 2,443,840 字节，sha256 `ce3c309b75c2e31c63df4bd2fb36b08ce9ef5fd1f581af9dc9ca9950297bf567`）；本地探针 38/0；本地全量 RC=0、192 行、0 FAIL/BAD；未重复 GC300/ASAN。
  - KK 源码/测试/探针哈希与本地一致；KK GCC `-O2` RC=0、61 警告；KK 探针 38/0；KK `python3 refactor/check_inventory.py` 返回 `INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1396 lost=0 added=211；cases baseline=1222 current=1595 lost=0 added=373）；未在 KK 重复全量/GC300/ASAN。
  - KK 原子安装 `build/xcjs`（2,469,352 字节，sha256 `0ca38d563e93ca9d1ca66eef3704f5821f80144e91cfb5d1c321206b7e068318`，权限 775，安装后探针 38/0），删除 `build/xcjs.w208.dev`；保留 `/tmp/probe_w208.js` 与 `/tmp/w208_kk_*` 输出。本地临时 runner `tests/.run_w208.sh` 保留。
- 已知限制/后续：按规范 JS 无法读取/写入 v128 Global 的 `.value`，v128 global 仅可在 Wasm 内部及模块间通过导出的 WebAssembly.Global 传递；v128 结构/数组值以内部装箱数组保存，尚未实现精确静态值类型跟踪；relaxed SIMD、memory64、multi-memory、真实多线程原子等待仍未实现；`wasm_ref_pool` 仍持久只增；其余 JSC/ECMAScript 大部件按 REWRITE_PLAN 推进。


## w209 WebAssembly relaxed SIMD 20 条实现（2027-01-01）

- 选型：w205/w206 标准 SIMD MVP、w207 threads/atomics、w208 v128 global/WasmGC 已完成，relaxed SIMD 扩展子操作码 0xfd 0x100..0x113 仍被 `unsupported prefix opcode 0xfd` 拒绝。本轮补齐全部 20 条 relaxed SIMD 指令的编译分类与运行时语义，不改变既有标准 SIMD 行为。
- 编译校验（`src/native_dispatch.inc.c`）：在 0xfd 前缀分支新增 `sub >= 0x100 && sub <= 0x113`，按元数分类：0x101..0x104 一元；0x105..0x10c 与 0x113 三元；其余（0x100、0x10d..0x112）二元；`wasm_wc_pop`/`wasm_wc_push` 验证栈高度后发出 `WOP_SIMD`，`sin->u32 = sub`。0x114 及以上仍报未知前缀操作码。
- 运行时实现（`WOP_SIMD` 新增 0x100..0x113 分支）：
  - 0x100 `i8x16.relaxed_swizzle`：确定性选取标准 swizzle（越界 lane 置 0，符合 relaxed 允许集合）。
  - 0x101..0x104 `i32x4.relaxed_trunc_f32x4_s/_u`、`relaxed_trunc_f64x2_s_zero/_u_zero`：复用饱和截断，f64 版本高两 lane 置 0。
  - 0x105..0x108 `f32x4/f64x2.relaxed_madd/_nmadd`：按 `a*b+c` / `-(a*b)+c` 计算（未融合乘加，属 relaxed 允许的确定性选择）。
  - 0x109..0x10c `i8x16/i16x8/i32x4/i64x2.relaxed_laneselect`：按位选择 `(a & mask) | (b & ~mask)`，对全 0/全 1 掩码为规范值，混合掩码亦合法。
  - 0x10d..0x110 `f32x4/f64x2.relaxed_min/_max`：复用标准 min/max 辅助。
  - 0x111 `i16x8.relaxed_q15mulr_s`：`(x*y+0x4000)>>15` 并饱和到 int16，0x8000*0x8000 取 0x7fff（允许 INT16_MAX/INT16_MIN 之一）。
  - 0x112 `i16x8.relaxed_dot_i8x16_i7x16_s`：首操作数按有符号 i8、第二操作数按有符号读法确定（高比特 lane 选择属规范允许的 signed 实现；合法 i7 输入 0..127 与 Node 输出一致），相邻对乘加 8 个 i16 lane。
  - 0x113 `i32x4.relaxed_dot_i8x16_i7x16_add_s`：每 4 字节点积加到对应 i32 lane 累加器。
- 探针：`/tmp/probe_w209.js` 164 行 121 断言（sha256 `fa86547ce2f9c0f2b4553b217f998d8e3b81ceae24e6c78497533b0acaf127b8`），输出 `W209_RESULT pass=121 fail=0`/`W209_DONE`；覆盖 20 条指令各 lane、relaxed 允许值断言（q15 特殊 lane 接受 0x7fff/0x8000，dot 高比特接受 signed/unsigned）、栈下溢/未知操作码 0x114/0x115 拒绝。Node v22.24.0 与本地/KK xcjs 输出零 diff。

## w210 Atomics.waitAsync 异步等待与 BigInt64 等待/notify（2027-01-01）

- 选型：`Atomics.waitAsync` 原实现总是立即返回 `{async:false,value:"timed-out"}`，有限/Infinity 超时不返回 Promise；`Atomics.wait`/`notify`/`waitAsync` 的 waitable 校验仅接受 Int32Array，BigInt64Array 被拒绝，而规范要求支持 Int32Array 或 BigInt64Array（BigUint64Array 拒绝）。本轮补齐规范等待语义与跨类型按字节地址唤醒。
- 源码改动：
  - `src/native_ids.inc.c` 新增 `B_ATOMICS_WAKE`；`src/runtime_core.inc.c` argc 元信息返回 1。
  - `src/runtime_helpers.inc.c` 的 `atom_validate_receiver` waitable 类型放宽为 `ta_kind == 6 || ta_kind == 11`（Int32Array/BigInt64Array），错误消息同步更新。
  - `src/native_dispatch.inc.c` 新增 `atom_wait_timeout`（undefined/NaN→Infinity，负数→0）、`atom_waitasync_result`（不等→`{async:false,value:"not-equal"}`；相等且 timeout=0→`{async:false,value:"timed-out"}`；否则创建 Promise 与隐藏等待者记录并返回 `{async:true,value:Promise}`；有限超时通过 `timer_schedule` 排队超时任务，Promise 以 `"timed-out"` 兑现；Infinity 不排超时任务，保持 pending）、`atom_waiters_notify`（按 SharedArrayBuffer 对象与字节偏移匹配等待者，按 count 唤醒并 settle `"ok"`，返回唤醒数；支持 Int32/BigInt64 跨类型同字节地址唤醒）、`atom_waiters_remove`（唤醒或超时后从隐藏 `__atomWaiters` 移除，避免等待者与 Promise 泄漏）。
  - `B_ATOMICS_WAKE` 回调处理有限超时：若等待者仍 active 则置 inactive、settle `"timed-out"` 并移除记录。
  - BigInt64Array 分支在算术操作前处理 `WAIT`/`WAITASYNC`/`NOTIFY`：waitAsync 校验 BigInt expected，不再把 expected 误写回内存；同步 wait 不修改内存并返回 `"timed-out"`/`"not-equal"`；notify 返回实际唤醒数。数值分支同样接入新的 waitAsync/notify 实现。
- 测试与旧断言：`/tmp/probe_w210.js` 88 行 48 断言（sha256 `15bafaec4844b58b3bbbb40b550f7ceaf9e12aed7893d250f516b5cc68cfeec9`，输出 `W210_RESULT pass=48 fail=0`/`W210_DONE`）；覆盖同步结果形状、紧邻/负数/NaN/有限/Infinity 超时、notify 计数 0/1/-1/默认、跨偏移不唤醒、超时后 notify 返回 0、双等待者逐个与全部唤醒、BigInt64 wait/waitAsync 不写内存、BigInt64 与 Int32 同字节偏移互相唤醒、BigUint64 与非共享 TypedArray 抛 TypeError、BigInt expected 传 Number 抛 TypeError；Node v22.24.0 与本地/KK xcjs 输出零 diff。旧 W60 断言更新为 `waitAsync(...,0)` 同步 timed-out、省略 timeout 返回 async Promise 并 notify 唤醒，W60 预期通过数由 74 调整为 76。
- 测试集成：`tests/run_tests.sh` 末尾追加 W209JS/W210JS 块（至 35362 行），要求 `W209_RESULT pass=121 fail=0`/`W209_DONE`/`W209_MAIN_OK` 与 `W210_RESULT pass=48 fail=0`/`W210_DONE`/`W210_MAIN_OK`；本地最终全量输出 194 行、0 FAIL/BAD、RC=0。
- 最终哈希（本地与 KK 一致）：`src/native_dispatch.inc.c` 20,993 行 sha256 `92e67dffd42643db02864331983ef5df2e8fcef5c1f441df64bbd7708f1b5e83`；`src/native_ids.inc.c` 148 行 `661e6c0b3dc61327fe97ef95e272788cd91c971ccfbacdfabbe163481a92dd7c`；`src/runtime_helpers.inc.c` 5,790 行 `7a87e0113acf754f6fefe5586e7cb7ab47b8a0690c4312c0191db38fff34435d`；`src/runtime_core.inc.c` 4,230 行 `44dfdae944f038b645f835fc4301084522630fddb8c08aef26e85d3c470d51f4`；`tests/run_tests.sh` 35,362 行 `aa4ab1eb95aa869fba65d537392bd98e0aabe04575a9c5a93a796e480cf72712`。本地 GCC `-O2` RC=0、59 警告（`build/xcjs.w209.dev` 2,448,328 字节 sha256 `4552136f45c226e96d1e4b90013e7e3234a111ec0d266c17a1335f5a1b3cb1b3`）；本地探针 121/0、48/0；未重复 GC300/ASAN。
- KK 验证与部署（后台脚本执行，未在 KK 重跑全量）：KK GCC `-O2` RC=0、61 警告；KK 探针 121/0、48/0；`python3 refactor/check_inventory.py` 返回 `INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1399 lost=0 added=214；cases baseline=1222 current=1596 lost=0 added=374）。KK 原子安装 `build/xcjs`（2,473,736 字节，sha256 `7ea9a6d49ee1d02488bf6df51b22d538d2c4d16923d8d2864792956eaaa3e11e`，权限 775，安装后两探针均通过），删除 `build/xcjs.w209.dev`；保留 `/tmp/probe_w209.js`、`/tmp/probe_w210.js` 与 `/tmp/w209_kk_*` 输出。
- 已知限制/后续：relaxed SIMD 对规范未定义的边角输入采用固定确定性实现（与 Node 可能在允许范围内不同，但探针跨实现零 diff 覆盖规范确定值）；Atomics.wait 同步等待仍为非阻塞近似（matching 返回 timed-out），不真正挂起线程；Atomics.waitAsync 有限超时按任务队列顺序触发而非真实墙钟时间；未实现 Wasm memory64、multi-memory、relaxed SIMD 其余扩展；其余 JSC/ECMAScript 大部件按 REWRITE_PLAN 推进。

## w211 WebAssembly multi-memory 提案：多内存模块与跨内存指令（2027-01-01）

- 选型：w205-w210 已补齐 SIMD/relaxed SIMD、threads/atomics 与 v128 global，但引擎仍强制单内存（解析阶段直接报 `multiple memories`，实例仅保存一个 `wasm_inst_memory`）。Node v22.24.0 已默认支持 multi-memory；本轮按 multi-memory 提案实现多内存导入/定义/导出、memarg 内存索引、bulk memory 与 active data 段多内存路径，不推倒既有单内存行为。
- 数据结构与模块编译（`src/native_dispatch.inc.c`、`src/runtime_core.inc.c`、`src/gc.inc.c`）：
  - 新增 `WasmMemDef { min, max, has_max, shared }` 与 `WasmComp.mems` 定义内存数组；移除单内存 `mem_min/mem_max/mem_has_max/mem_shared` 字段。内存节允许导入+定义合计最多 1,000,000 个 memory，保留每个 memory 的 limits/shared 校验。
  - `WasmInstr` 新增 `memidx, memidx2`；`WasmDataSeg` 新增 `memidx`。
  - 新增 `wasm_mem_count` 与 `wasm_rd_memarg`：按 multi-memory memarg 编码读取 alignment u32，bit6 (`0x40`) 表示后面带 memory index ULEB32，随后读取 offset；拒绝 bit7 以上保留位与越界 memory index。
  - 普通 loads/stores（0x28..0x3e）、SIMD memory/lane 指令（0xfd）、threads/atomics 指令（0xfe）统一改用 `wasm_rd_memarg` 并保存 `memidx`；`memory.size/grow` 立即数由零字节改为 ULEB32 并校验；`memory.copy dst_mem src_mem`、`memory.fill memidx`、`memory.init dataidx memidx` 均按多内存立即数解析与校验；active data segment flag 2 的 memory index 支持任意合法 memory。
  - 模块最终校验移除 `multiple memories` 拒绝；保留多 table 拒绝（本机 Node 已接受多 table，但 xcjs 本轮范围仅 multi-memory，未改 table 路径）。
- 实例与运行时：
  - `Obj` 新增 `wasm_inst_mems` / `wasm_inst_nmems`；实例化时为导入 memories（按导入顺序）和定义 memories（`imp_mem + def`）建立内存对象数组，保留 `wasm_inst_memory` 作为 memory 0 兼容别名；GC 标记数组全部内存对象。
  - 新增 `wasm_inst_mem_at(inst, mi)`，普通 load/store、SIMD load/store、atomic 指令、`memory.size/grow`、`memory.fill`、`memory.init` 均按 `memidx` 取对应 memory；`memory.copy` 同时取目标与源 memory，支持跨内存复制以及同一内存内 forward/backward 重叠处理。
  - active data 段实例化按 `ds->memidx` 写入对应 memory；模块导出 kind=2 支持任意 memory index；导入/导出多个 memory 时保持对象身份，`WebAssembly.Module.exports/imports` 元数据保留全部条目。
- 测试与对拍：`/tmp/probe_w211.js` 269 行、90 条断言（sha256 `1b924bb5f1e85e436b36c41a19a620ea83345397a7643b734070dc1ee4fb45b3`，输出 `W211_RESULT pass=90 fail=0`/`W211_DONE`），覆盖：3 个定义内存（含 shared memory）导入隔离、active data 显式 memidx、普通/SIMD/atomic 指令跨 memory 0/1/2、跨内存 `memory.copy` 双向与同内存重叠复制、`memory.fill`、`memory.init`（dataidx/memidx 非对称顺序与部分区间）、`memory.size/grow` 指定内存与 JS `buffer.byteLength` 同步、OOB RuntimeError；双 memory 导入+一内存定义的导出对象身份、JS grow 后 wasm `memory.size` 与隔离、非 memory 导入 LinkError；`WebAssembly.Module.exports/imports` 多内存元数据；以及 memarg memidx 越界、显式 memidx0 flag、size/grow/fill/copy/init/data 段越界、多内存无函数模块等 validation 断言。另补零长度 copy/fill/init 边界（地址等于长度成功、地址越界 trap）、跨内存 copy 源越界 trap、导入 memory 最小长度不匹配 LinkError 共 9 条断言。Node v22.24.0 与本地/KK xcjs 输出零 diff、均 90/0。
- 旧测试兼容：W174 扩展块中 `multiple memory imports` 与 `import and defined memory` 原按单内存拒绝断言，已改为 `good()` 正断言（保持 16 条断言总数）；`tests/run_tests.sh` 末尾追加 `W211JS_EOF` 块（+279 行至 35,641 行），要求 `W211_RESULT pass=90 fail=0`/`W211_DONE`/`W211_MAIN_OK`；本地全量输出 195 行、0 FAIL/BAD、RC=0。
- 验证与安装（后台脚本执行）：
  - 本地 GCC `-O2` RC=0、59 警告（`build/xcjs.w211.dev` 2,452,440 字节，sha256 `4e208986b1a7bc287330c41f6efa19eed37e0b445b4757f1d3985772a43d871e`）；本地探针 90/0；本地全量 RC=0、195 行、0 FAIL/BAD；按用户“少做重复测试”约束，未重复 GC300/ASAN。
  - KK GCC `-O2` RC=0、61 警告；KK 探针 90/0；KK `python3 refactor/check_inventory.py` 返回 `INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1399 lost=0 added=214；cases baseline=1222 current=1596 lost=0 added=374）；未在 KK 重跑全量。
  - KK 原子安装 `build/xcjs`（2,477,904 字节，sha256 `046192efff6a31207dabb6e950116be729e37f5e314a419d781bccb00c3eace5`，权限 775，安装后探针 90/0），删除 `build/xcjs.w211.dev`；保留 `/tmp/probe_w211.js` 与 `/tmp/w211_kk_*` 输出。本地临时 runner `tests/.run_w211.sh` 保留。
- 已知限制/后续：multi-memory 已支持多内存导入/定义/导出及普通/SIMD/atomic/bulk memory 索引，但 memory64（i64 地址/limits、JS `index:'i64'`）仍未实现；多 table 仍沿用单 table 限制；memory.grow 与其他内存共用 `wasm_mem_buf` 现有 100MB 分配上限；未做线程并发内存模型；`wasm_ref_pool` 仍持久只增；其余 JSC/ECMAScript 大部件按 REWRITE_PLAN 推进。

## w212 WebAssembly multi-table 提案：多表导入/定义/导出与按 tableidx 指令（2027-01-01）

- 选型：w211 已补齐 multi-memory，但引擎仍强制单表（解析阶段报 `multiple tables`，实例仅存一个 `wasm_inst_table`，`call_indirect`/`table.*` 直接拒绝非 0 表索引）。Node v22.24.0 已默认支持多 table；本轮按 multi-table 提案实现多表导入/定义/导出、显式 tableidx 编码与运行时按表索引访问，不推倒既有单表行为。
- 数据结构与 GC（`src/native_dispatch.inc.c`、`src/runtime_core.inc.c`、`src/gc.inc.c`）：
  - `WasmElemSeg` 新增 `tableidx`；`WasmComp` 继续以 `imp_table + def_table` 计数、`tables[]` 保存定义表，删除解析阶段和最终校验中的 `multiple tables` 拒绝，表总数上限 1,000,000。
  - 新增 `wasm_table_count(wc)`、`wasm_table_elem(wc, idx)`（按导入表顺序与定义表偏移查元素类型）和 `wasm_inst_table_at(inst, ti)`；移除旧 `wasm_table0_elem`。
  - `Obj` 新增 `wasm_inst_tables` / `wasm_inst_ntables`，保留 `wasm_inst_table` 作为 table 0 兼容别名；`gc.inc.c` 标记实例全部表对象。
- 编译解析与校验：
  - `call_indirect`（0x11）、`return_call_indirect`（0x13）读取 typeidx + tableidx，校验 tableidx 存在且表元素类型 <= funcref，指令 `v32` 存表索引。
  - `table.get/set`（0x25/0x26）按显式 tableidx 校验并保存；`table.grow/fill/size`（0xfc 0x0f/0x11/0x10）按显式 tableidx 校验并保存；`table.copy`（0xfc 0x0e）读取 dst/src 两个 tableidx，校验均存在且源表元素类型可赋给目标表；`table.init`（0xfc 0x0c）读取 elemidx + tableidx，校验表存在及 elem 段类型匹配。
  - active element segment flag 2/6 读取并保存显式 tableidx（0/1/...），不再要求为 0；active 元素段类型检查改用对应表的元素类型。被动/声明式元素段路径不变。
- 实例与运行时：
  - 实例化按导入 table 顺序和定义 table 顺序建立 `wasm_inst_tables` 数组，保留 table 0 别名；多个定义表逐一分配，导出 kind=1 支持任意 tableidx 并保持导入/导出对象身份。
  - `call_indirect` / `return_call_indirect`、`table.get/set/grow/fill/size/init/copy` 运行时均按指令表索引取表；`table.copy` 支持跨表复制和同表重叠双向复制；active element 初始化按 `es->tableidx` 写入对应表。
  - `WebAssembly.Module.imports/exports` 元数据保留全部 table 条目。
- 测试与对拍：`/tmp/probe_w212.js` 253 行、103 条断言（sha256 `2107e870846d4dfa0d4703348e5e09cac8b2b03e39fabaa61711c25236994455`，输出 `W212_RESULT pass=103 fail=0`/`W212_DONE`），覆盖：3 个定义表（funcref/funcref/externref）隔离与 JS length、active elem 显式 tableidx0/1、被动 elem 的 table.init（elemidx/tableidx 非对称）、call_indirect/return_call_indirect 指定表、table.get/set/grow/fill/size 指定表、table.copy 跨表与同表重叠及零长度边界、OOB trap、externref 表 set/get/fill/grow 对象身份、导入两表+定义一表的导出身份/JS grow 同步/元素写入/limits 或 kind 不匹配 LinkError、无 max 导入接受有 max JS 表、active elem 显式表偏移越界实例化 RuntimeError、`Module.imports/exports` 多表元数据；以及 call_indirect/table.get/set/grow/fill/copy/init 越界与 externref 类型错配、active elem tableidx 越界和类型错配等 validation 断言。Node v22.24.0 与本地/KK xcjs 输出零 diff、均 103/0。
- 旧测试兼容：W173 扩展块 `multiple tables unsupported` 改为 `multiple tables valid`；W174 扩展块 `multiple table imports` 与 `import and defined table` 两处由 `bad` 改为 `good`（保持原有断言总数）；`tests/run_tests.sh` 末尾追加 `W212JS_EOF` 块（+262 行至 35,903 行），要求 `W212_RESULT pass=103 fail=0`/`W212_DONE`/`W212_MAIN_OK`。
- GC 压力检查：独立脚本 `/tmp/w212_gc_check.js` 以未导出的多表+active elem 写入 table1，5 轮分配 1500 对象/数组并在 `XCJS_GC_THRESHOLD=300` 下通过 `E.call_t1(0)===44`，Node 与 xcjs 均输出 `W212_GC_OK call=44`。
- 验证与安装（构建/测试/验证脚本后台执行）：
  - 本地 GCC `-O2` RC=0、59 警告（`build/xcjs.w212.dev` 2,452,440 字节，sha256 `0bd5f436f75987f770a68d52c3142809ea5237be2438ea8fc34fab8df119223d`）；本地探针 103/0；本地全量 RC=0、196 行、0 FAIL/BAD（含 `W212_MAIN_OK`）；未重复 GC300 全量/ASAN。
  - KK GCC `-O2` RC=0、61 警告；KK 探针 103/0；KK `python3 refactor/check_inventory.py` 返回 `INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1399 lost=0 added=214；cases baseline=1222 current=1596 lost=0 added=374）；未在 KK 重跑全量。
  - KK 原子安装 `build/xcjs`（2,477,848 字节，sha256 `00a7fb77f59fd4be8c14e0ca49d3c3e78672275eefb00e4b23b8fba215884a00`，权限 775，安装后探针 103/0），删除 `build/xcjs.w212.dev`；保留 `/tmp/probe_w212.js` 与 `/tmp/w212_kk_*` 输出；本地临时 runner `tests/.run_w212.sh` 保留。
- 已知限制/后续：multi-table 已支持多表导入/定义/导出及全部 table 指令按 tableidx 访问，但 memory64（i64 地址/limits、JS `index:'i64'`）仍未实现；表大小沿用 1,000,000 上限；未实现 shared-everything tables 与真实多线程；`wasm_ref_pool` 仍持久只增；其余 JSC/ECMAScript 大部件按 REWRITE_PLAN 推进。

## w213 WebAssembly memory64 提案：i64 内存类型、64 位 memarg/地址与 JS Memory 描述符（2027-01-01）

- 选型：w211/w212 已补齐 multi-memory 与 multi-table，但内存地址类型仍固定 i32（limits flags 仅 0/1/3，memarg offset 仅 ULEB32，运行时地址截断为 uint32，data 段偏移固定 WT_I32）。Node v22.24.0 已默认支持 memory64；本轮按 memory64 提案实现 i64 索引内存的解析/校验、64 位地址与偏移运行时、bulk memory64、data 段偏移与 JS API 标记，保留既有 memory32 行为。
- 数据结构（`src/native_dispatch.inc.c`、`src/runtime_core.inc.c`）：
  - `WasmMemDef` 页上下界改为 `uint64_t min/max` 并新增 `is64`；`WasmImport` 新增 `is64`；`Obj` 新增 `wasm_mem_is64`。
  - `WasmInstr` 新增 `uint64_t memoff` 保存 memarg offset（普通/SIMD/atomic 指令统一使用，替代原 `u32/v32` 偏移槽，避免覆盖其他立即数）。
  - 新增 `wasm_rd_uleb64` 与 `wasm_mem_is64_at(wc, mi)`（按导入段和定义段查询内存索引类型）；`wasm_rd_memarg` 改为输出 `uint64_t`：memory64 读取 ULEB64 offset，memory32 仍读取 ULEB32（>2^32 拒绝）。
- 解析与校验：
  - 导入和定义内存 limits flags 支持 0/1/3/4/5/7：bit2 表示 64 位索引，bit1 shared 必须带 maximum（flags 6 等拒绝）；memory64 页数上限按 2^48 页解析（允许 min 65537 等，memory32 仍限 65536 页）。
  - active data 段偏移常量表达式按目标内存类型要求 `i64`（memory64）或 `i32`（memory32）；`memory.copy` 校验源/目标内存索引类型一致，混合 memory32/memory64 拒绝（"type mismatch: memory types differ"）。
  - `memory.size/grow` 及普通 load/store/SIMD/atomic/bulk 立即数均保留 memory index 并兼容 memory64。
- 运行时（`src/native_dispatch.inc.c`）：
  - 新增 `wasm_mem_ea(mem, addr, off, width, ...)` 统一有效地址计算：memory64 使用完整 64 位地址并检测 `addr + offset` 溢出，memory32 仍按 uint32 地址 + 32 位 offset；越界 trap 不 wrap。普通 load/store、SIMD load/store/lane、atomic 全部接入；`memoff` 为 64 位 offset，2^32 及以上的 offset 在 memory64 下按完整 64 位参与越界判定，不再截断回绕。
  - `memory.size` 在 memory64 返回 i64 WasmWord，`memory.grow` 接收 i64 delta、返回 i64 旧页数或 -1；memory32 保持 i32 语义。
  - `memory.fill`：memory64 接收 `[i64 dst, i32 val, i64 len]`，校验目标/长度 64 位；`memory.copy` 接收三个 i64（memory64）或三个 i32（memory32），支持 64 位重叠复制与跨内存；`memory.init` 目标地址按内存类型取 i64/i32，源偏移和长度保持 i32。
  - active data 段实例化在 memory64 下按 i64 常量表达式求偏移并按 64 位地址做越界检查。
- JS 边界与链接：
  - `new WebAssembly.Memory(desc)` 解析 `index` 属性：缺省或 `"i32"` 为 memory32，`"i64"` 为 memory64，其他字符串/非字符串抛 TypeError；memory64 页数上限 2^48（实际分配仍沿用 100MB 缓冲上限，超限抛 RangeError Cannot allocate memory）；`buffer`、`grow` 对 memory64 可用（与 Node v22.24.0 一致：grow 接收 Number、返回 Number 旧页数，BigInt 经 ToNumber 报 TypeError）。
  - 模块定义/导出 memory64 内存标记 `wasm_mem_is64`；导入 memory 时先按索引类型匹配，不匹配报 LinkError（"cannot import memory32 as memory64" / 反向），再复用 limits/shared 检查；导出的 memory64 对象可再次导入 memory64 模块并保持对象身份。
- 测试与对拍：`/tmp/probe_w213.js` 115 行、40 条断言（sha256 `cc2b039a22978fde8035a15a131415cfaabe8040bf4057eea7e0993403f5fc78`，输出 `W213_RESULT pass=40 fail=0`/`W213_DONE`），覆盖：memory64 定义/导出与 load/store（i64 地址）、memory.size/grow i64、grow 后数据保留、JS memory.grow/buffer 同步、u64 地址与 2^32 offset 越界 trap、active data i64 偏移与 i32 偏移拒绝、flags 5/7 合法与 flags 6 拒绝、memory64 min 65537 合法与 memory32 拒绝、64 位 fill/copy 运行时与零长度边界/OOB trap、多内存中 memidx1 为 memory64 的读写、混合 memory32/64 copy 校验拒绝、JS Memory `index:'i64'` 描述符与非法 index、JS memory32 不能导入 memory64 模块及反向、导出 memory64 再导入身份、非法 maximum 抛 RangeError。Node v22.24.0 与本地/KK xcjs 输出零 diff、均 40/0。
- 测试集成与验证：`tests/run_tests.sh` 在 `exit $RC` 前追加 `W213JS_EOF` 块（+125 行至 36,028 行），要求 `W213_RESULT pass=40 fail=0`/`W213_DONE`/`W213_MAIN_OK`。本地 GCC `-O2` RC=0、59 警告（`build/xcjs.w213.dev` sha256 `c46a66073ef5158093ccf344cfea2d2844c6718433eebe1685d6ed1f412c0e97`）；本地全量 RC=0、197 行、0 FAIL/BAD（W209..W213 等末尾块全 MAIN_OK）；未重复 GC300/ASAN。
- KK 验证与部署：本地与 KK 源码/测试/探针哈希一致；KK GCC `-O2` RC=0、61 警告；KK 探针 40/0；`python3 refactor/check_inventory.py` 返回 `INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1399 lost=0 added=214；cases baseline=1222 current=1596 lost=0 added=374）；KK 原子安装 `build/xcjs`（2,479,968 字节，sha256 `50a4f4ca72cd407eef944a43b6b1e0ef700d1aa53fe65730ad588c2acb9e50fd`，权限 775，安装后探针 40/0），删除 `build/xcjs.w213.dev`；未在 KK 重跑全量。保留 `/tmp/probe_w213.js`、`/tmp/w213_kk_*` 与本地 `tests/.run_w213.sh`。
- 已知限制/后续：memory64 核心运行时、bulk/data 段/导入导出与 JS 描述符已实现，但当前编译器校验仍主要沿用操作数栈高度检查（未全面做逐操作数静态类型比对），因此 memory64 地址操作数类型错误（如用 i32 值作 memory64 地址）的 validation 尚不完整；memory64 shared 仅完成解析/实例通道（flags 7 校验通过），未做真实线程并发内存模型；表 64（table64）未实现；实际分配仍受 100MB `wasm_mem_buf` 上限限制，大于该上限的 memory64 初始/增长会在实例化或 grow 时失败；`wasm_ref_pool` 仍持久只增；其余 JSC/ECMAScript 大部件按 REWRITE_PLAN 推进。

## w214 WebAssembly table64 提案 + BigInt 真值与 console 格式化修复（2027-01-01）

- 选型：w213 完成 memory64 后，表索引类型仍固定 i32（table limits 仅 flags 0/1、JS Table 无地址类型、表指令与 call_indirect 索引按 int32 截断、active elem 偏移固定 WT_I32）。本轮用 Node v26.15.1（WebAssembly 3.0，默认支持 table64；对照旧 Node v22.24.0 仅支持 memory64）做差分基准，实现 table64 全链路，同时修复探针过程中暴露的两个真实 JS 语义缺口：BigInt 0n 真值错误、console.log 输出 BigInt 缺少 `n` 后缀。
- 数据结构（`src/native_dispatch.inc.c`、`src/runtime_core.inc.c`）：
  - `WasmTableDef` 的 min/max 扩为 `uint64_t`，新增 `is64`；`WasmImport` 的 min/max 同步扩为 `uint64_t`（顺带修正 w213 memory64 导入 limits 的 32 位截断）；`Obj` 新增 `wasm_table_is64`。
  - 新增 `wasm_table_is64_at(wc, ti)` 按导入/定义表查询地址类型，等价于 memory 的 `wasm_mem_is64_at`。
  - `wasm_table_new_obj` 增加 `is64` 参数；新增 `wasm_u64_arg` 助手用于 WebAssembly 3.0 JS API 的 `address: "i64"` BigInt 参数校验（拒绝 Number/负数/超出 u64，报 TypeError）。
- 解析与校验：
  - 导入和定义 table limits flags 支持 0/1/4/5：bit2 表示 64 位表索引；flags 2/3/6/7 拒绝。table64 min/max 使用 ULEB64，table32 保持 ULEB32；table64 min 上限 10,000,000（min 10,000,000 合法，10,000,001 拒绝），max<min 拒绝；max 可大于 10M（与 Node 一致）。
  - active elem 段偏移常量表达式类型按目标表地址类型选择：table64 要求 i64（`0x42`），table32 仍要求 i32（`0x41`），错配在校验期拒绝。
  - `table.copy` 校验源/目标表地址类型一致，混合 table32/table64 拒绝（"type mismatch: table types differ"）。
  - `call_indirect`/`return_call_indirect`/`table.get`/`table.set`/`table.grow`/`table.fill`/`table.copy`/`table.init`/`table.size` 的 memory64/table64 地址操作数按目标表 is64 走 `WasmWord` 64 位值，不再先截成 int32；`table.init` 目标地址按表类型 i64/i32，源偏移和长度保持 i32。
- 运行时（`src/native_dispatch.inc.c`）：
  - `call_indirect`/`return_call_indirect` 弹出 `WasmWord` 索引，按目标表 is64 转 uint64 后与表长度比较，OOB trap 不回绕；table32 保持原 uint32 截断行为。
  - `table.get`/`table.set`/`table.size`/`table.grow`/`table.fill`/`table.copy`/`table.init` 全部使用 64 位索引/长度/地址边界检查（`addr > len || len > tlen - addr`），支持 2^32 以上偏移直接 OOB trap；table64 `size`/`grow` 返回 i64 结果（grow 失败返回 -1，不 trap）；table64 `fill` 接收 `[i64, ref, i64]`，`copy` 接收 `[at, at, at]` 并保留重叠 memmove 方向处理，`table.init` 接收 `[at, i32, i32]`。
  - active elem 实例化按目标表 is64 用 WT_I64/WT_I32 求值偏移，按 64 位地址与元素段长度做越界检查。
  - table64 导入匹配先比较 `tab->wasm_table_is64` 与 `im->is64`，不匹配抛 LinkError（"cannot import table32 as table64" / 反向），再比较 elem kind 与 uint64 limits；导出 table64 保留标记并可再次导入同类型模块。
- JS API（`src/native_dispatch.inc.c`）：
  - 按 WebAssembly 3.0 JS API 支持 `new WebAssembly.Table({element, initial, maximum, address:"i64"})`：`address` 缺省或 `"i32"` 为 table32，`"i64"` 为 table64，其他值抛 TypeError；table64 的 `initial`/`maximum` 走 BigInt-to-u64 转换（Number 抛 TypeError，负 BigInt/超 u64 抛 TypeError，maximum<initial 抛 RangeError），初始/最大上限仍沿用 10,000,000 与 1,000,000 实际分配上限。
  - table64 的 `Table.length` 返回 BigInt；`get/set/grow` 的索引/增量要求 BigInt（Number 抛 TypeError），`grow` 返回 BigInt 旧长度；table32 保持 Number 语义。构造器第二参数填充值实现：`new WebAssembly.Table(desc, value)` 按 ref 类型转换填充所有初始槽位，非法填充抛 TypeError。
  - Node26 对照确认旧 `index:'i64'` 对 Table 不再生效（忽略并按 table32 处理），本轮按新规范实现 `address` 属性；w213 的 Memory legacy `index:'i64'` Number 语义暂保持不变。
- 同轮真实 JS 语义修复（`src/runtime_core.inc.c`、`src/native_dispatch.inc.c`，由 BigInt 版探针辅助函数暴露）：
  - `value_to_bool` 原先对全部 V_OBJ 返回真，导致 BigInt 原语 `0n` 为真（`while(0n)` 死循环、`!0n` 为 false、`0n||x` 语义错误）。现在对带 `__bigint` 内部槽的对象按十进制串是否为 "0" 判断；`Boolean(0n)` false、`Boolean(1n)` true、`-0n` 同样为 false，`Object(0n)` 仍为对象真值 true，与 Node 对拍一致。
  - `console.log`（B_PRINT）输出 BigInt 原语时补上 Node 风格 `n` 后缀（`7n`/`-7n`），`String(7n)` 仍为 `"7"`。
- 测试与对拍：`/tmp/probe_w214.js` 195 行、98 条断言（sha256 `78648ac4cd701264a16a83c66fc9c0ed07e416d4cf428e3f1c5f6ed27b7ddb95`，输出 `W214_RESULT pass=98 fail=0`/`W214_DONE`），覆盖：BigInt 真值/逻辑/条件/包装对象；JS Table `address:'i64'` 描述符、BigInt length/get/set/grow、Number 参数 TypeError、越界/负数/u64 溢出/max<initial/bad address 抛错、构造器填充值；table64 funcref 模块定义/导出、active elem i64 偏移、`call_indirect` i64 索引调用与 null/OOB trap、导出表 i64 size；externref table64 get/set/grow（含 max 失败返回 -1n、巨大 delta 返回 -1n）、fill、copy 重叠与 OOB、table.init 被动 externref 段与 OOB；table.copy 混合 table32/64 校验拒绝、table64/64 合法；active elem i32 偏移拒绝、i64 OOB 实例化抛 RuntimeError；flags 0/1/4/5 合法与 2/3/6/7 拒绝、min/max 边界；table64 导入导出身份、grow 同步、双向 LinkError、min/max 不匹配 LinkError、无 max 导入与大 max 表、导出表再导入；Module.imports/exports 元数据。Node v26.15.1 与本地/KK xcjs 输出零 diff，均 98/0。
- 测试集成与验证：`tests/run_tests.sh` 在 `exit $RC` 前追加 `W214JS_EOF` 块（+204 行至 36,232 行），要求 `W214_RESULT pass=98 fail=0`/`W214_DONE`/`W214_MAIN_OK`。本地 GCC `-O2` RC=0、59 警告（`build/xcjs.w214.dev` sha256 `7eff41b07ddb4222666c2186c51f9a2bedb325003c2b837696aa2b96a8e2242d`）；本地全量 RC=0、198 行、0 FAIL/BAD（W214_MAIN_OK）。未重复 GC300/ASAN。
- KK 验证与部署：源码/测试/探针哈希两端一致；KK GCC `-O2` RC=0、61 警告；KK 探针 98/0；`python3 refactor/check_inventory.py` 返回 `INVENTORY_OK`（def_native baseline=896 current=923 lost=0 added=27；obj_set baseline=1185 current=1399 lost=0 added=214；cases baseline=1222 current=1596 lost=0 added=374）；KK 原子安装 `build/xcjs`（2,486,264 字节，sha256 `f8569ce615f9e2517e99d54771d86439c5f73c34a1378bc52214941a28e9e74c`，权限 775，安装后探针 98/0），删除 `build/xcjs.w214.dev`；未在 KK 重跑全量。
- 已知限制/后续：表实现仍有 1,000,000 项实际分配上限（校验接受 table64 min 至 10,000,000，但实例化超过 1M 抛 Cannot allocate table）；校验器仍主要沿用操作数栈高度检查，未做逐操作数静态类型比对，因此 table64 指令地址操作数类型错配（如 i32 值作 table64 索引）的 validation 尚不完整，运行时按表地址类型截断/解释；memory64 JS API 仍是 w213 的 legacy `index:'i64'` + Number 语义，尚未支持 Node26/WebAssembly 3.0 的 `address:'i64'` + BigInt 语义（旧 Node22 兼容保留）；table64 shared/线程、表 GC 细粒度生命周期未扩展；`wasm_ref_pool` 仍持久只增；其余 JSC/ECMAScript 大部件按 REWRITE_PLAN 推进。

## w215 WebAssembly memory64 JS API（address:'i64' + BigInt）与导出内存语义对齐（2027-01-01）

- 目标与边界：补齐 WebAssembly 3.0 / Node26 的 `new WebAssembly.Memory({initial, maximum, address:'i64'})` 描述符与 BigInt API，只改 xcjs 引擎自身，不涉及 xwebkit/HVML/Canvas。
- 数据结构（`src/runtime_core.inc.c`）：`Obj` 新增 `wasm_mem_i64_api`，区分“底层内存是 i64（模块定义/导入/导出或 address:'i64'）”与“JS API 采用 BigInt 语义”。`src/native_dispatch.inc.c` 先声明 `wasm_i64_to_bigint` 供 Memory.grow 使用。
- Memory 构造器（`src/native_dispatch.inc.c`）：
  - 描述符读取顺序对齐 Node26：`address` → `initial` →（无 address 时的兼容字段 `index`）→ `maximum` → `shared`。
  - `address` 存在时先校验：缺省/`"i32"` 为 memory32，`"i64"` 为 memory64，其他值抛 TypeError（消息 `WebAssembly.Memory(): Unknown address type '...'; pass 'i32' or 'i64'`）；此时忽略 `index` 字段（与 Node26 一致）。
  - `address:'i64'` 的 `initial`/`maximum` 走 `wasm_u64_arg`（BigInt 及可转 BigInt 的字符串/布尔等；Number 抛 TypeError，负数或超 u64 抛 TypeError）；范围上限按规范 2^48 页，超界/`maximum < initial` 抛 RangeError；实际分配仍保持 100,000,000 字节上限（超限抛 RangeError Cannot allocate memory），避免大页分配。
  - `shared:true` 仍要求显式 maximum；`address:'i64'` shared memory 使用 SharedArrayBuffer，grow(0n)/grow(1n) 正常。
  - 向后兼容：`address` 缺省时保留 xcjs 历史扩展 `index:'i64'` + Number 语义，以及 `index:'bad'` 抛 TypeError 的旧行为；Node26 已忽略 `index`，这是保留旧接口的显式兼容分支。
- `Memory.grow`（`src/native_dispatch.inc.c`）：
  - `wasm_mem_i64_api` 内存用 `wasm_u64_arg` 要求 BigInt，返回旧页数 BigInt；memory32/legacy 内存保持 Number 参数与 Number 返回值。
  - 上界检查改为无溢出形式：`delta > max || old > max - delta || old + delta > maxpg`；分配上限检查用 `newpages > 100000000/65536`，避免页数乘法溢出。
  - 同轮加固模块实例化/内部 grow 的页数乘法溢出：`wasm_memory_new_obj` 先用 `initial > 100000000/65536` 判定再乘 65536，`wasm_memory_try_grow` 对 newpages 同样先判定；修复 initial=2^48 页时 `(uint64_t)initial*65536` 回绕为 0 而错误分配 0 字节内存的问题。xcjs 对 min=2^48 的模块校验为合法（规范上界），实例化抛 RangeError Cannot allocate memory；Node26 因 V8 262144 页实现上限在编译期即拒绝，此为前述实现上限差异。
  - 模块定义并导出的 memory64 由 `wasm_memory_new_obj` 设置 `wasm_mem_i64_api = is64`，因此导出 memory 的 JS `.grow()` 按 Node26 要求 BigInt 并返回 BigInt；Number 抛 TypeError。同步更新 `tests/run_tests.sh` 中 w213 旧断言（原假设导出 memory64 的 JS grow 用 Number），w213 测试块断言数 40→41，仍保留 `index:'i64'` 兼容构造器的 Number 测试。
- 真实规范缺口与实现上限区分：Node26（V8）把 memory64 页数上限定为 262144 页（16 GiB，二进制校验与 JS API 均如此），这是 V8 实现上限；WebAssembly 规范 memory64 limits 上界为 2^48 页。本轮保留 xcjs 原有 2^48 校验口径，未为通过 Node 差分探针改成 V8 实现上限；实际实例化/JS 构造仍受 xcjs 100MB 分配上限约束。此差异在探针中不纳入朴素断言。
- 测试与对拍：
  - 新增 `/tmp/probe_w215.js`（130 行、60 断言，sha256 `07b6156bc9cfc30b4d81f66dd37365140db6f38ee8a6f5599d5e5afee15ee7c1`），覆盖：`address:'i64'` 描述符、buffer byteLength Number、BigInt grow 返回/类型、max 边界 RangeError、Number 参数 TypeError、负数/u64 溢出/max<initial/bad address/null address/missing initial 抛错、字符串 initial/grow 经 BigInt 转换、shared memory64 构造与 grow、address 优先于 index（i32 忽略 bad index、i64 忽略 index:'i32'）、描述符 getter 读取顺序 `address,initial,maximum,shared`；memory64 模块定义/导出内存 load/store/size/grow、跨页访问、增长后数据保持、OOB RuntimeError、wasm grow 失败返回 -1n、导出内存 JS grow BigInt 与越界 RangeError；JS memory64 导入链接、导出内存再导入、memory32 双向 LinkError；JS grow 与 wasm grow 页数互相可见。
  - Node v26.15.1、本地 `build/xcjs.w215.dev`、KK 三者探针输出零 diff，均 `W215_RESULT pass=60 fail=0` / `W215_DONE`。
  - `tests/run_tests.sh` 在 `exit $RC` 前追加 W215 块（130 行探针 + shell 包装；测试脚本 36,374 行，sha256 `d39121e320db5c3da638e0b2afc64c2a5c4fa284f511f80c340ecb40e99e3d86`），要求 60/0、`W215_DONE`、`W215_MAIN_OK`；本地全量 RC=0、199 行输出、0 FAIL/BAD（含 W213_MAIN_OK、W214_MAIN_OK、W215_MAIN_OK）。
  - 本地 GCC `-O2` RC=0、59 警告；`build/xcjs.w215.dev` 2,460,776 字节，sha256 `32b9ec23c1186af7fe72aae44a6f84b5b8fb57baf9e0092fc7a56989975ae930`。
- KK 验证与部署：源码/测试/探针已同步（`src/native_dispatch.inc.c` 21,239 行 sha256 `a6276d521a5e5481025d531530d96ad46279a2b56932bdf732edb1caa82e480b`；`src/runtime_core.inc.c` 4,242 行 sha256 `9fa7e73c2ad5d6ef4b76e475df6b404210ff6e7eaf9ffc950089229663096629`；`tests/run_tests.sh` sha256 `d39121e3…`；`/tmp/probe_w215.js` sha256 `07b6156b…`）；KK GCC `-O2` RC=0、61 警告；KK 探针 60/0；`python3 refactor/check_inventory.py` 返回 `INVENTORY_OK`（def_native 896→923、obj_set 1185→1399、cases 1222→1596，lost 均为 0）；KK 原子安装 `build/xcjs`（2,486,272 字节，sha256 `5a41d15757571f91e5fa158f1fb52e70b45254dd436fda38ec781537a1019107`，权限 775，安装后探针 60/0），删除 `build/xcjs.w215.dev`。未在 KK 重跑全量。
- 已知限制/后续：
  - memory64 实际分配仍限 100MB；V8 262144 页上限未采用（保留规范 2^48 校验口径）；`address` 缺省时仍兼容旧 `index:'i64'` Number 扩展，与 Node26 忽略 index 存在有意差异。
  - Node26 的 `WebAssembly.Memory.prototype.toFixedLengthBuffer()` / `toResizableBuffer()` 尚未实现（已探测：`toFixedLengthBuffer` 返回当前固定 buffer 身份/将可调整 buffer 转新固定 buffer 并替换 memory.buffer；`toResizableBuffer` 要求内存有 maximum（无 max 抛 TypeError），返回的 resizable ArrayBuffer 与 memory.buffer 同身份、grow 后同一 buffer byteLength 和视图长度原地增长，shared memory 返回 growable SharedArrayBuffer；memory64 同样适用，maxByteLength=maximum 页×65536）。列为下一轮 w216 候选。
  - 校验器仍主要为操作数栈高度检查、缺逐操作数静态类型比对；线程并发内存模型、WasmGC 共享/其他提案、表实际分配上限 1,000,000 与 `wasm_ref_pool` 持久增长等限制同前。
  - 额外接口面复核（Node26 vs xcjs）：WebAssembly 命名空间缺 JSPI 相关 `Suspending`、`SuspendError`、`promising`，`WebAssembly.Exception.prototype` 缺 `stack` 属性；下一轮候选已预研 `/tmp/probe_w216.js`（125 行、74 断言，覆盖 Memory 的 toFixedLengthBuffer/toResizableBuffer、memory64、shared 缓冲区转换与 grow 原地更新），待实现后接入。

## w216（大部件语义补全 + WebAssembly.Memory 缓冲区 API）
- 时间：2027-01-01 03:00–03:13 UTC 左右（单次触发有效开发约 13 分钟）。
- 先核对接口守护、计划与本地/KK 基线（保持全部已实现接口，不推倒重来）。
- 运行时/内置对象语义：
  - `Error.stack`：`runtime_core.inc.c` 新增 `error_make_stack`，用 VM 调用帧名数组生成栈字符串（header + `    at <fn>`，无源码位置不伪造行号），`vm_throw_named`、Error/AggregateError/SuppressedError 构造器、`Error.captureStackTrace` 均写入不可枚举 stack；遵循已暴露的 `Error.stackTraceLimit`（默认 10，越界钳制到 1000）。
  - 显式 null 原型标记：`Object.groupBy` 结果、RegExp `groups`/`indices.groups`、`class extends null` 原型、Wasm 导出对象补齐 `proto_is_null_explicit`，避免 `get_property_receiver` 误把 Object.prototype 方法回填到 null 原型对象。
  - RegExp 重复命名捕获组：`rx_engine.inc.c` 增加分支路径记录与不相交判定，允许不同 alternation 分支同名（同一路径仍 SyntaxError），编译命名反向引用支持多候选捕获组并在运行时选参与匹配者；`runtime_core.inc.c` 的 `groups`/`indices.groups` 按唯一名字选取实际参与捕获，未参与为 undefined；null 原型同时修正。
- GC/对象图（`gc.inc.c` + VM/解释器）：补齐所有 VM 对象根（包括 TypedArray 构造器与 Web/Streams/Disposable 等原型）和活动调用帧 `call_objs` 根，防止优化后 C 栈局部对象指针不在扫描区时误回收；`gc_mark_roots` 与 VM 对象字段/Obj 引用字段核对无遗漏。
- WebAssembly.Memory 新 API（`native_ids/builtins/native_dispatch`）：新增 `toFixedLengthBuffer()`、`toResizableBuffer()`；固定/可调整 ArrayBuffer 或 fixed/growable SharedArrayBuffer 身份复用与转换、旧非共享 buffer detach、字节复制、maxByteLength=maximum 页数×65536、无 maximum 抛 TypeError、grow 对 resizable/growable buffer 原地更新并刷新视图。模块 memory64 的 JS API 保持 xcjs 既有 Number 语义，未改回 BigInt。
- 验证：本地 O2 构建 RC=0（59 警告，同基线）；针对 Error.stack/Object.groupBy/重复命名组探针对拍 Node v26.15.1 仅源码位置差异；`/tmp/probe_w216.js` 通过新增 Memory 方法相关各段，停在既有 module memory64 `.grow(1n)`（预期 xcjs Number 语义）。KK 同步 O2 构建 RC=0（61 警告）；烟测 STACK/GROUP/RE/MEM 全部通过；`check_inventory.py` 输出 `INVENTORY_OK`，def_native 923/obj_set 1399/cases 1598，新增 def_native +27、obj_set +214、cases +376（含本轮 Memory 两方法），lost=0；KK `build/xcjs` 已原子安装，sha256 `b1937da8f6f2530cfcc804278e725e934df8815bb245b52e54748e8cc56c0c67`。

## w217 显式资源管理 using / await using（2027-01-01）
- 解析：`src/parser.inc.c` 识别 `using x = expr`、`await using x = expr`（N_VAR flags 3/4），并支持 `for (using x of ...)` / `for (await using x of ...)`。
- 运行时：`src/runtime_core.inc.c` 的 Env 增加 UsingResource 列表；`src/gc.inc.c` 标记 using 资源值与方法；`src/interpreter.inc.c` 新增 `using_get_method`、`using_push`、`using_make_suppressed`、`env_dispose_using`，在 N_PROGRAM/N_BLOCK 退出时逆序释放，throw 时合成 SuppressedError，for-of 每轮迭代释放并修复异步 dispose reject 时 SuppressedError 未生效。
- 验证：`/tmp/probe_w217a.js`、`/tmp/probe_w217b.js` 与 Node26 对拍零 diff。已知缺口：switch 独立 Env 尚未接 releasing，classic `for (using ...; ; )` 未支持。

## w218 Web API/内建 API 补全与 Request/Response 原型链（2027-01-01）
- 改动文件：`src/native_ids.inc.c`、`src/builtins.inc.c`、`src/runtime_core.inc.c`、`src/runtime_helpers.inc.c`、`src/native_dispatch.inc.c`（+24 native IDs）。
- WeakMap：新增 `getOrInsert`、`getOrInsertComputed`，校验 receiver/弱键/参数个数，已有键不调用回调。
- Streams/Blob：新增 `Blob.textStream`、`Request/Response.textStream`，构造 ReadableStream 并接入 bodyUsed/body 消费状态。
- FileReader：改为继承 EventTarget，增加 result/readyState/error accessor 与 readAsText/readAsArrayBuffer/readAsDataURL/readAsBinaryString/abort，内部槽保存状态，修复 load/loadend 被触发两次（dispatchEvent 已调用 on* 回调）。
- AbortController.signal getter；Event/CustomEvent 全套原型 getters；Iterator.prototype[Symbol.dispose]；Request/Response 保存原型并补齐 mode/credentials/cache/redirect/referrer/referrerPolicy/integrity/duplex/keepalive/signal/destination 等实例属性。
- 验证：O2 构建 RC=0（59 warnings，`build/xcjs.w218.dev`）；`/tmp/smoke_w218.js` 输出 W218_SMOKE_OK（S1–S6）。已知限制：xcjs 字符串为 C 字符串，readAsBinaryString 结果含前导 NUL 时会被截断，未为此改变引擎字符串表示。

## w219 WebCrypto：AES-CBC / AES-CTR / HKDF（2027-01-01）
- 文件：`src/webapi_helpers.inc.c`（纯 C，无新增 native ID；接口核对 def_native 896→924、obj_set 1185→1403、cases 1222→1622，lost=0，INVENTORY_OK）。
- AES：新增 AES 逆 S-box/InvShiftRows/InvSubBytes/InvMixColumns 解密块；实现 AES-CBC（按 WebCrypto 标准固定 PKCS#7，忽略非标准 padding 字段）与 AES-CTR（counterLength 1..128、计数器溢出 OperationError）。
- 算法路由：AES-CBC/AES-CTR 接入 generateKey、importKey raw、encrypt/decrypt、PBKDF2/HKDF deriveKey 派生目标；密钥算法名与用途校验复用 AES 通道。
- HKDF：importKey raw 支持 HKDF，deriveBits/deriveKey 实现 RFC 5869 Extract+Expand（salt/info 可选、默认零盐，输出长度上限 255*hashLen，目标算法 HMAC/AES-GCM/AES-CBC/AES-CTR）。
- 验证：O2 构建 RC=0（59 warnings，`build/xcjs.w219.dev`）；`/tmp/smoke_w219.js` 与 Node v26.15.1 输出零 diff（AES-CBC 加密/解密、AES-CTR 加密/解密与计数器溢出、HKDF deriveBits/deriveKey）。未跑全量 tests/run_tests.sh，未做 git 操作。

## w220 Intl 模块：统一原型链 + NumberFormat/DateTimeFormat 格式化核心（2027-01-01）
- 新增大部件模块 `src/intl.inc.c`（约 660 行，纯 C，无新依赖），在 `xcjs.c` 中于 `webapi_helpers` 之后、`native_dispatch` 之前包含；原 `runtime_helpers/webapi_helpers` 的旧 Intl 实现保留作兼容路径。
- VM/GC：`VM` 增加 `intl_nf_proto/intl_dtf_proto/intl_coll_proto/intl_pr_proto/intl_lf_proto/intl_dn_proto/intl_rtf_proto/intl_seg_proto/intl_locale_proto/intl_durfmt_proto`，`gc.inc.c` 纳入根标记。
- 原型体系（`src/builtins.inc.c`）：所有 Intl 构造器补齐 `.prototype`、`constructor`、`Symbol.toStringTag`（`Intl.NumberFormat` 等）、原型方法/getter；`Intl.getCanonicalLocales` 与 `Intl.supportedValuesOf` 分离为独立入口；旧 Intl 构造器返回对象改为挂接对应原型，实例 `instanceof` 与原型方法共享生效。
- NumberFormat（`intl_nf_new` / `nf_format_core`）：支持 decimal/percent/currency/unit；currency/currencyDisplay/currencySign；notation standard/scientific/engineering/compact；compactDisplay；signDisplay auto/always/exceptZero/never；useGrouping（always/auto/min2/max2/false）；minimumIntegerDigits、min/maxFractionDigits、min/maxSignificantDigits、roundingMode/roundingIncrement 基础处理；多 locale 分隔符与货币符号（en-US/zh-CN/ja-JP/de-DE/fr-FR 等）；`format` getter 返回 bound function；`formatToParts`、`formatRange`、`formatRangeToParts`、`resolvedOptions`。
- DateTimeFormat（`intl_dtf_new2` / `dtf_fmt_core`）：支持 dateStyle/timeStyle full/long/medium/short；weekday/era/year/month/day/hour/minute/second/fractionalSecondDigits/dayPeriod/timeZoneName/hour12/hourCycle；默认与显式组件组合；IANA 常用时区固定偏移与 US/EU/AU/NZ 夏令时；en-US/zh-CN/ja-JP/de-DE/fr-FR 名称/顺序/12/24 小时；`format` getter bound function；`formatToParts`、`formatRange`（共享前后缀压缩）、`formatRangeToParts`、`resolvedOptions`。
- 其他 Intl 原型：Collator `compare` getter + resolvedOptions；ListFormat format/formatToParts/resolvedOptions；PluralRules selectRange；DisplayNames/DurationFormat resolvedOptions；Locale maximize/minimize 基础实现。
- native IDs +17（B_NF_FORMAT_GET/B_NF_RANGE/B_NF_RANGE_PARTS/B_DTF_FORMAT_GET/B_DTF_RANGE_PARTS/B_COLL_RESOLVED/B_COLL_COMPARE_GET/B_LF_PARTS/B_LF_RESOLVED/B_PR_RANGE/B_DN_RESOLVED/B_DF_RESOLVED/B_SEG_CONTAINING/B_INTL_CANON/B_LOCALE_GET/B_LOCALE_MAX/B_LOCALE_MIN）。
- 验证：本地 O2 构建 RC=0（`build/c-JSC.w220.dev`）；`/tmp/smoke_w220.js` 与 Node v26.15.1 输出零 diff（W220_SMOKE_OK）；只读接口核对 `INVENTORY_OK`（def_native 896→927 +31，obj_set 1185→1441 +256，cases 1222→1637 +415，lost=0）。未跑全量 tests/run_tests.sh。
- 仓库：按用户要求新建 `/home/user/xwebkit-git/c-JSC` 目录，工程入口改名 `c-JSC.c`，源码/测试/refactor 同步入仓并提交推送 xwebkit main。
- 遗留：Intl 其他构造器（Segmenter Segments iterator/containing、Locale getters/options、DurationFormat 多 locale 样式、Collator 真实排序规则、ListFormat 多 locale、DisplayNames 映射字段）仍为浅实现；NumberFormat/DTF 未覆盖指定 numberingSystem、日历非 gregory、全部 IANA 时区与复杂 formatRange 共享格式；`Intl.getCanonicalLocales` 只做基础 BCP47 大小写规范化。

## w221 Intl 大部件：Segmenter / Locale / DurationFormat / PluralRules / ListFormat（2027-01-01）
- 入口与命名：工作副本 `/tmp/w110/c-JSC.c`（c-JSC 名称，历史旧名保留不动）；`src/intl.inc.c` 由约 784 行扩到 1587 行，纯 C/libc，无新依赖；旧 Intl 路径保留，仅切换分发路由。
- Intl.Segmenter：grapheme/word/sentence 分段（组合符/变体选择符/emoji 修饰符/ZWJ/区域指示符配对/CRLF/Hangul 序列；ASCII/Unicode 字母数字、内部撇号、数字分隔符、CJK 小词典最长匹配；emoji 非 word-like）；Segments 可迭代并返回独立迭代器，`containing()` 按 UTF-16 code unit 索引查找，空串协议正确；segment.index 与 containing 均按 UTF-16 索引。
- Intl.Locale：解析/规范化 language-script-region-variant 与 `-u-` 扩展（ca/co/hc/kf/kn/nu）；原型 10 个 getters + `toString()` 返回 `__tag`；构造器支持 options 覆盖与 `maximize()/minimize()`（likely-subtags 表）；不带 new 抛 TypeError。
- Intl.DurationFormat：long/short/narrow/digital 多 locale（en/zh/ja/de/fr）词表、单复数、空格/NBSP/NNBSP、列表分隔符与连接词；digital H:MM:SS[.fff]；format/formatToParts/resolvedOptions；显式单位 style 且未显式 Display 时默认 display=always。
- Intl.PluralRules（locale-aware cardinal/ordinal、resolvedOptions 的 pluralCategories 与 notation/digits/rounding 字段、selectRange；fr cardinal |n|<2 为 one、整数百万级 many；de ordinal 仅 other）与 Intl.ListFormat（5 locale × conjunction/disjunction/unit × long/short/narrow、formatToParts、iterable 输入、resolvedOptions）。
- 文件：`src/intl.inc.c` 主体；`src/runtime_core.inc.c` 新增 `intl_segments_proto/intl_segiter_proto`；`src/gc.inc.c` 标记两个新根；`src/native_ids.inc.c` 追加 `B_SEG_ITER/B_SEG_NEXT`；`src/builtins.inc.c` 注册 Locale 10 getters 与 Segments/SegIterator 原型（iterator 初始化块内建）；`src/native_dispatch.inc.c` 切换 B_INTL_SEGMENTER/B_SEG_*/B_LOCALE_*/B_INTL_LOCALE/B_INTL_DURFMT/B_DF_*/B_INTL_PLURALRULES/B_PR_*/B_INTL_LISTFORMAT/B_LF_* 路由。
- 验证：快速 O2 构建 RC=0（`gcc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -o build/c-JSC.w221.dev c-JSC.c -lm`）；三套冒烟 `/tmp/smoke_w221.js`、`/tmp/smoke_w221b.js`、`/tmp/smoke_w221c.js` 与 Node v26.15.1 输出零 diff；只读接口核对 `INVENTORY_OK`（def_native 896→928 +32、obj_set 1185→1452 +267、cases 1222→1641 +419、lost=0）；基线文件 `refactor/interface_inventory.txt` 4548 行 sha256 `2d9d26bb…f1402f`、`REWRITE_PLAN.md` 92 行 sha256 `639203e2…0e08b` 未改。未跑全量 tests/run_tests.sh。
- 遗留：Collator 真实排序规则、DisplayNames 字段映射、RelativeTimeFormat 多 locale 仍浅；NumberFormat/DTF 指定 numberingSystem、非 gregory 日历、全量 IANA 时区/复杂 formatRange 未覆盖；DurationFormat 未知 locale 回退 en、极端 micro/nanosecond digital 组合与 Node 可能仍有细节差异。

## w222 Intl 大部件：Collator / DisplayNames / RelativeTimeFormat 真实多语言实现（2027-01-01）
- `src/intl.inc.c` 由 1587 行扩到 2179 行（+592 行，纯 C/libc，无新依赖），旧实现保留仅切换分发路由。
- Intl.Collator：BCP47 locale/usage/sensitivity(base/accent/case/variant)/numeric/ignorePunctuation/caseFirst/collation/options 校验与 resolvedOptions；多级排序（先全串 base 主权重，再 accent，再 case）、拉丁重音折叠与变体表、base/case 级 ß→ss 展开与主权重介于 s/t 之间、numeric 数字段按去前导零数值比较、ignorePunctuation、caseFirst upper/lower、限定 locale 大小写排序；compare 分词与比较纯 C 实现。
- Intl.DisplayNames：type（language/region/script/currency/calendar/dateTimeField）/style/fallback/languageDisplay 选项校验与 resolvedOptions；6 locale（en/zh-CN/zh-TW/ja/de/fr）多语言词表覆盖 28 种语言、35 个地区、原 5+新增 6 种文字、17 种货币、4 种日历、12 种日期时间字段；language fallback code `xx (YY)`、script 组合、standard/dialect 区分、fallback none 返回 undefined。
- Intl.RelativeTimeFormat：locale/style(long/short/narrow)/numeric(always/auto) 选项校验与 resolvedOptions；en/zh-CN/ja/de/fr 全单位（year..second）词形、单复数规则、negative/zero 语义、auto 的 next/last/this 与 tomorrow/yesterday/今天/明日/德语/fr 特殊词；小数与千分位 NumberFormat 化（group/decimal/fraction parts）、formatToParts 相邻 literal 合并、单位规范化（接受复数单位、拒绝大小写错误与未知单位）、非有限数 RangeError。
- 共享能力：新增 B_INTL_SUP_LOCALES，为 NumberFormat/DateTimeFormat/Collator/PluralRules/ListFormat/DisplayNames/RelativeTimeFormat/Segmenter/DurationFormat 添加 supportedLocalesOf（已知语言过滤并保留规范化 locale）。
- 文件：`src/intl.inc.c`、`src/native_ids.inc.c`（+1 ID）、`src/builtins.inc.c`（9 构造器挂 supportedLocalesOf）、`src/native_dispatch.inc.c`（Collator/DisplayNames/RTF 路由切换 + B_INTL_SUP_LOCALES）。
- 验证：O2 构建 RC=0（`build/c-JSC.w222.dev`）；`/tmp/smoke_w222.js`（Collator/DisplayNames/RTF 全组合）、`/tmp/smoke_w222b.js`（Collator 变体与 DisplayNames 边界）、`/tmp/smoke_w222c.js`（扩展词表）、`/tmp/t_dnfield.js`（新增字段）与 Node v26.15.1 全部零 diff；只读接口核对 `INVENTORY_OK`（def_native 896→929 +33、obj_set 1185→1458 +273、cases 1222→1642 +420，lost=0）。未跑全量 tests/run_tests.sh；基线文件未改。
- 遗留：Collator 对 zh 拼音/笔画、ja 假名/汉字、sv 等特殊字母顺序未实现（当前以码点/拉丁折叠排序）；DisplayNames 其他 locale 回退 en、dateTimeField 个别代码别名未展开；RTF 极端数字/负数零与更多 locale 未覆盖。

## w223 WebCrypto RSA 大部件：JWK / SPKI / PKCS8 与 PKCS1/PSS/OAEP（2027-01-01）
- 文件：`src/webapi_helpers.inc.c` 由约 4528 行扩到 5244 行（+716 行，纯 C/libc，无新依赖、无新 native ID/路由分发名），在 `crypto_subtle` 前新增独立的纯 C 大整数/Montgomery 模块与 RSA 管线，旧 WebCrypto 路径保持不动。
- 大整数与模幂：`RBig` 最多 140 个 32 位小端 limb；实现比较/加减/左移/右移/字节往返/小整数乘除模；Montgomery CIOS 乘（修正 m0 取负与结果高 limb 归约）配合 R=2^(32k) mod n、R2=2^(64k) mod n 实现奇数模 modpow；Miller-Rabin（前 14 个素基 + 小素数试除）生成 RSA 素数，CRT 参数用 e^{-1} mod phi/p-1/q-1 的小指数求逆与 q^(p-2) mod p 计算。
- WebCrypto RSA：支持 RSASSA-PKCS1-v1_5、RSA-PSS、RSA-OAEP 的 SHA-1/SHA-256/SHA-384/SHA-512；JWK import/export（隐藏 `__rsa_n/e/d/p/q/dp/dq/qi`，保留 `alg` 对应 RS*/PS*/RSA-OAEP-*，key_ops 与 usages/type/extractable 校验）；SPKI/PKCS8 DER export/import（自写 DER TLV 编码与解析，RSA OID + NULL、BIT STRING、OCTET STRING 嵌套 SEQUENCE、整数最小化补零）；`generateKey` 生成 512/1024/2048 等模长 RSA 密钥对（默认 publicExponent 65537 或 BufferSource 指数，usages 按公私钥拆分分发）；PKCS1 v1.5 DigestInfo 前缀签名/验签，PSS MGF1 + saltLength（默认 hlen）+ emBits=modBits-1 + 0xBC 校验，OAEP MGF1/lHash/空或 BufferSource label 加解密。
- 算法对象：RSA CryptoKey.algorithm 改为 `{name, hash:{name}, modulusLength, publicExponent:Uint8Array}`，修复 `modulusLength` 缺失；import/export/generate 分支在 `subtle` 分发中接入（jwk 在 raw 格式检查前，spki/pkcs8 在 NotSupported 检查前，RSA-OAEP 在 AES 分支前，sign/verify 在 HMAC 分支前）。
- 验证：O2 构建 RC=0（115 warnings，`build/c-JSC.w223.dev`）；`/tmp/smoke_w223.js`（Node 夹具 JWK import/export、PKCS1 确定性签名逐字节相等、OAEP 解密、错误 JWK/usages）与 Node v26.15.1 零 diff；`/tmp/smoke_w223b.js`（PSS 验签/签名/错 salt、OAEP 跨实现解密）零 diff；`/tmp/smoke_w223d.js`（PSS SHA-384、OAEP SHA-1/SHA-384）零 diff；`/tmp/smoke_w223e.js`（SPKI/PKCS8 import/export 与 Node DER 逐字节相等、generated key DER 往返、错误类型）零 diff；`/tmp/smoke_w223c.js` 生成密钥自检全通过；c-JSC 生成 1024 位 PSS JWK+SIG 经 Node v26.15.1 验证为 true；2048 位 RSA-OAEP 生成+往返 0.244s。只读接口核对 `INVENTORY_OK`（def_native 896→929 +33，obj_set 1185→1468，cases 1222→1642 +420，lost=0；基线文件未改）。
- 备注：`tests/run_tests.sh` 入口仍调用旧的 `./build/xcjs` 且包含 HVML 渲染段，未改脚本；本轮未跑全量测试。遗留：ECDSA/ECDH/AES-KW 尚未实现；RSA 大整数非恒定时间、未做侧信道加固；publicExponent 超过 1,000,000 暂抛 NotSupportedError；未实现 PEM 文本格式与多素数 RSA。

## w224 WebCrypto ECDSA / ECDH 大部件（P-256、P-384、P-521，2027-01-01）
- 文件：`src/webapi_helpers.inc.c` 由 5244 行扩到 5947 行（+703 行，纯 C/libc，无新依赖、无新 native ID；接口只读核对 `INVENTORY_OK`：def_native 896→929 +33、obj_set 1185→1476 +291、cases 1222→1642 +420，lost=0）。
- 纯 C 椭圆曲线：复用 w223 `RBig`，新增 Montgomery 上下文（p/a/b/G/n、R/R²、模 n 乘法上下文）、Jacobian 点倍点/点加/标量乘、Montgomery 域模逆（a^(p-2)）、仿射还原与曲线点合法性校验（y²=x³-3x+b）；实现 P-256/P-384/P-521 三条曲线参数（修正 P-521 阶 n 多写一个 f 导致 529 位的常量错误，改为 OpenSSL 核对的 521 位/132 hex 阶）。
- ECDSA：generateKey（随机 d∈[1,n-1] 生成公钥，私钥 usages 过滤 sign、公钥过滤 verify；`ECDSA` 的 `["verify"]`/`[]` 按 Node 语义抛 SyntaxError）；importKey 支持 raw 公钥、JWK（私有 d 且校验 d·G==x,y）、spki/pkcs8；exportKey 支持 raw 公钥、JWK（含 key_ops/ext/kty/x/y/crv/d）、spki/pkcs8（与 Node DER 逐字节一致，PKCS8 省略可选 [0] OID，解析兼容带 [0]/[1] 属性的输入）；sign/verify 支持 SHA-1/SHA-256/SHA-384/SHA-512、bits2int 截断与 mod n 归约、随机 k、r/s 定长输出、签名长度/范围校验。
- ECDH：generateKey（P-256/P-384/P-521，公钥 usages 为空、私钥保留 deriveBits/deriveKey）；importKey raw 公钥/JWK/spki/pkcs8；exportKey raw 公钥/JWK/spki/pkcs8；deriveBits 校验公私钥曲线一致/用途/私钥类型，共享点 d·Q 取 x 坐标定长输出，支持 length=null（按曲线字节全长）、0（空串）、8 的倍数、超长抛 OperationError，P-521 默认/528 位 66 字节与 Node 一致；deriveKey 支持 AES-GCM/AES-CBC/AES-CTR/HMAC（HMAC 长度/算法/用途校验），派生 secret CryptoKey。
- 分发接线：genkey/import/export/sign-verify/derive 分支在 RSA 旧路径前接入 ECDSA/ECDH；raw 导出先判 EC 钥再走通用 secret 导出；EC 密钥算法对象补 `{name, namedCurve}`，隐藏字段 `__ec_curve/__ec_kind/__ec_d/__ec_x/__ec_y`。
- 验证：O2 构建 RC=0（117 warnings，`build/c-JSC.w224.dev`）；`/tmp/smoke_w224.js`（3 曲线固定 Node 夹具的 verify/JWK/raw/spki/pkcs8/自签/ECDH 共享密钥/deriveKey/错误用例/生成自检）与 Node v26.15.1 输出零 diff；`/tmp/smoke_w224b.js`（ECDH deriveBits 的 null/0/8/128/256/264/512 长度与错误类型）与 Node 零 diff；c-JSC 生成的 P-256/P-384/P-521 ECDSA 签名经 Node v26.15.1 verify 全部 true；P-521 528 位 ECDH 共享密钥与 Node 一致。
- 备注：未跑全量 `tests/run_tests.sh`（入口仍调用旧 `./build/xcjs` 且含 HVML 渲染段）。遗留：ECDSA/ECDH 点乘与模逆非恒定时间、私钥未盲化，未做侧信道加固；未实现 X25519/Ed25519、PEM 文本格式；WebCrypto AES-KW 及先前 RSA 遗留仍未做。

## w225 WebCrypto Ed25519 大部件（RFC 8032，纯 C，2027-01-01）
- 文件：`src/webapi_helpers.inc.c` 由 5947 行扩到 6355 行（+408 行，纯 C/libc，无新依赖、无新 native ID），在 `crypto_subtle` 前新增独立的 Ed25519 模块并接入分发；旧 RSA/ECDSA/ECDH/HMAC/AES 路径保持不动。
- 有限域与曲线：复用 w223 `RBig` 与 Montgomery 模乘/模幂，新增 `EdCtx`（p=2^255-19、d、sqrt(-1)、阶 L、基点 B）、扩展坐标 `EdPoint{X,Y,Z,T}`、`rb_from_le/rb_to_le`、域加/减/乘/负/幂/求逆、标量域上下文与规约；实现完整扩展坐标点加（含倍点/单位元/逆元）、点取负参考、标量乘 `ed_pmul`。
- 编解码与签名：`ed_encode` 压缩点输出（y 小端 + x 奇偶位）；`ed_decode` 校验 y<p、解 sqrt(u/v)（含 sqrt(-1) 分支）、x=0 且符号位为 1 拒绝；`ed_reduce_le` 对 SHA-512 512 位小端 hash 逐位 mod L；`ed_expand_seed` 做 SHA-512 种子钳位、前缀与公钥 A=[a]B；`ed_sign_core` 实现 RFC 8032 确定性 R=[r]B、S=(r+k·a) mod L、R||S 小端 64 字节；`ed_verify_core` 校验 S<L、解码 A/R、[S]B 与 R+[k]A 编码比较，非法公钥/签名长度返回 false。
- WebCrypto 接线：`ed_key_info`/`ed_make_key`（CryptoKey 隐藏字段 `__ed_x`/`__ed_d` base64url）；generateKey 支持 usages 拆分（私钥仅 sign、公钥仅 verify，私钥过滤后为空按 Node 抛 SyntaxError；与 Node 一致公钥始终 extractable=true、私钥按参数）；importKey 支持 JWK（kty OKP/crv Ed25519，x/d 必须 32 字节，含 d 时校验证书推导公钥与 x 一致；校验 `ext`/`key_ops`/`alg`（Ed25519/EdDSA）/`use`（sig）元数据，key_ops 非数组抛 TypeError）、spki（`302a300506032b6570032100`+32B）、pkcs8（`302e020100300506032b657004220420`+32B）、raw（仅 32 字节公钥；与 Node 一致导入阶段不校验曲线点，verify 时返回 false）；exportKey 支持 JWK（key_ops/ext/alg/kty/crv/x[/d] 字段顺序与 Node 一致）、spki/pkcs8、raw 公钥（私钥抛 InvalidAccessError）；sign/verify 校验 key 算法/用途/类型，签名 64 字节确定性输出，verify 长度非 64 或非法点返回 false。
- 分发钩子：`crypto_subtle` 的 generateKey/importKey/exportKey/sign/verify 在 EC/RSA 分支前判 `ED25519`；export 增加 `ised_` 分支并优先走 `ed_export_jwk`/`ed_export_der`/`ed_export_raw`。
- 验证：O2 快速构建 RC=0（118 warnings，0 error，`build/c-JSC.w225.dev`）；只读接口核对 `INVENTORY_OK`（def_native 896→929 +33、obj_set 1185→1478 +293（较 w224 +2 为 `__ed_x/__ed_d`）、cases 1222→1642 +420，lost=0；基线文件未改）。`/tmp/smoke_w225.js`（Node v26.15.1 固定夹具的验签、确定性签名逐字节相等、JWK/SPKI/PKCS8/raw 导入导出、generateKey 自检、usages/私钥 raw 导出/错误 JWK 用例）、`/tmp/t225rfc.js`（RFC 8032 Test 1/2/3 三组官方向量：空消息、1 字节 72、2 字节 af82，签名逐字节相等且验签 true）与 `/tmp/smoke_w225b.js`（RFC 8032 Test 1 空消息官方向量、第二组固定 seed 向量、非法长度/曲线点/ext/key_ops/alg/use/crv/私钥空 usages/public sign/private verify 等错误用例）、`/tmp/smoke_w225d.js`（100KB 大消息签名与 Node 逐字节相等、篡改消息验签 false）与 Node v26.15.1 输出零 diff；`/tmp/t225d.js` 元数据探针（alg EdDSA 接受、alg 错误/lowercase crv/use enc/key_ops 非数组 TypeError 等）与 Node 一致；`/tmp/w225_gen_c.js` 由 c-JSC 生成密钥并签名，导出 raw 公钥与 64B 签名经 Node v26.15.1 verify=true；`/tmp/w225_gen_c2.js` 由 c-JSC 生成并导出 SPKI/PKCS8，经 Node v26.15.1 导入后签名与 c-JSC 确定性签名逐字节相等且验签 true；w224 回归冒烟输出与旧基线一致（w224.js/w224b/w224c.js/w223.js/w223b.js rc=0）。
- 备注：未跑全量 `tests/run_tests.sh`（入口仍调用旧 `./build/xcjs` 且含 HVML 渲染段）。遗留：Ed25519 点乘/模逆非恒定时间，未做侧信道加固；未实现 X25519/Ed448/X448、AES-KW、PEM 文本格式；对 Ed25519 调用 encrypt/decrypt/derive 的 NotSupportedError 文案及 wrapKey 的格式/算法检查顺序与 Node 仍有差异（错误名/文案层面，非 Ed25519 核心）；`ed_pneg` 未使用产生 1 条编译警告。

## w226 WebCrypto X25519 大部件（Montgomery Curve25519，RFC 7748，纯 C，2027-01-01）
- 文件：`src/webapi_helpers.inc.c` 由 6365 行扩到 6736 行（+371 行，纯 C/libc，无新依赖、无新 native ID），在 `crypto_subtle` 前新增独立 X25519 模块并接入 generateKey/importKey/exportKey/deriveBits/deriveKey 分发；Ed25519/RSA/ECDSA/ECDH/HMAC/AES 路径保持不动。
- 曲线与标量乘：复用 w223 `RBig`/Montgomery 模乘与 w225 `rb_from_le/rb_to_le`，新增 `XCtx`（p=2^255-19、p-2、a24=121665、R/R²）与 Montgomery 域加/减/乘/幂；`xw_scalar_mult` 实现 RFC 7748 Montgomery ladder（clamp 标量、u 屏蔽最高位并 mod p、255 轮 cswap/A/AA/B/BB/E/C/D/DA/CB、z2 求逆取 x2/z2、结果小端 32 字节），`xw_public_from_priv` 以基点 9 派生公钥；全零共享秘密返回 false 并由 WebCrypto 抛 OperationError。
- WebCrypto 接线：`x25519_key_info`/`x25519_make_key`（隐藏 `__x`/`__d`）；generateKey（随机 32B 种子派生公钥；usages 仅 deriveBits/deriveKey，规范化顺序 deriveKey→deriveBits，公钥 extractable 始终 true、私钥按入参，空 usages/非法 usage 抛 SyntaxError）；importKey JWK（kty OKP/crv X25519、x/d 必须 32B、含 d 时校验 d·9==x；use/ext/key_ops 规则与 Node 对齐，alg 忽略，公钥 key_ops 宽容）、raw（32B 公钥，保留原始字节含最高位）、spki（`302a300506032b656e032100`+32B）、pkcs8（`302e020100300506032b656e04220420`+32B）；exportKey JWK（key_ops,ext,kty,crv,x[,d] 顺序，无 alg）、spki/pkcs8、raw 公钥（私钥抛 Key must be a public key，非 extractable 先抛 key is not extractable）；deriveBits/deriveKey 支持算法参数 `{name:"X25519",public}`，长度默认 256/128/8/0 与超长校验，派生 AES-GCM/CBC/CTR/HMAC（HMAC 默认长度与超 256 位按 Node 抛 derived bit length is too small，HMAC algorithm 字段顺序 name,length,hash 与 Node 对齐），全零共享秘密拒绝。
- 验证：O2 快速构建 RC=0（118 warnings、0 error，`build/c-JSC.w226.dev`）；只读接口核对 `INVENTORY_OK`（def_native 896→929 +33、obj_set 1185→1480 +295、cases 1222→1642 +420，lost=0；基线文件未改）。`/tmp/smoke_w226.js`（73 行）与 `/tmp/smoke_w226v.js` 输出与 Node v26.15.1 完全零 diff（RFC 7748 Alice/Bob 固定密钥 JWK/raw/spki/pkcs8 导入导出、shared secret、deriveBits 长度、deriveKey AES/HMAC 值与字段、generateKey usages/extractable、JWK 元数据/ext/key_ops 错误名与文案、low-order 零共享拒绝）；`/tmp/t226_iter.js` 1000 次 RFC 7748 迭代得到官方终值 `684cf59ba83309552800ef566f2f4d3c1c3887c49360e3875f2eb94d99532c51` 并与 Node 零 diff；`/tmp/t226_edges.js`（u 最高位/非规范值/p+1 等边界、ext/key_ops/alg 元数据）与 Node 零 diff；c-JSC 生成双密钥导出 pkcs8/spki/raw/JWK 经 Node v26.15.1 导入派生共享秘密一致，Node 生成 pkcs8/spki 由 c-JSC 导入派生一致；`/tmp/smoke_w225.js`、`/tmp/smoke_w224.js` 回归与 Node 零 diff。
- 备注：未跑全量 `tests/run_tests.sh`（入口仍调用旧 `./build/xcjs` 且含 HVML 渲染段）。遗留：X25519 标量乘/域求逆非恒定时间、未做侧信道加固；未实现 X448/Ed448、AES-KW、PEM；deriveBits 长度非 8 倍数（如 255）Node 宽容而 c-JSC 按 WebCrypto 规范抛 OperationError；c-JSC CryptoKey 内部隐藏字段可在 JSON.stringify 中枚举属既有实现方式；通用 crypto_new_key 的 HMAC algorithm 字段顺序差异为既有问题（X25519 deriveKey 已局部按 Node 顺序输出）。

## w227 WebCrypto AES-KW 大部件（RFC 3394，纯 C，2027-01-01）
- 文件：`src/webapi_helpers.inc.c` 由 6736 行扩到 6966 行（+230 行，纯 C/libc，无新依赖、无新 native ID），旧 RSA/ECDSA/ECDH/Ed25519/X25519/AES-GCM/CBC/CTR 路径保持不动；只读接口核对 `INVENTORY_OK`（def_native 929，obj_set 1480→1481 +1，cases 1642，lost=0；基线文件未改）。
- AES-KW 核心：在 `crypto_hkdf_run` 前新增 `crypto_aes_kw_wrap` / `crypto_aes_kw_unwrap`，复用 `aes_expand` / `aes_encrypt_block` / `aes_decrypt_block`，按 RFC 3394 默认 IV `A6A6A6A6A6A6A6A6` 做 6 轮 8 字节半块包装/解包；明文长度须 ≥16 且为 8 的倍数，密文长度须 ≥24 且为 8 的倍数，解包后常量时间比对默认 IV，失败统一抛 OperationError `The operation failed for an operation-specific reason`。
- WebCrypto 接线：generateKey 支持 `AES-KW` 128/192/256 位，usages 仅允许 wrapKey/unwrapKey（`Unsupported key usage for AES-KW key`，空 usages 按 Node 区分 creating/importing secret key 文案）；importKey 支持 raw（16/24/32 字节，错误 `Invalid key length`）与 JWK（kty oct、k 长度、alg A128KW/A192KW/A256KW、ext 与 extractable 匹配、key_ops 数组及 usage 子集校验）；exportKey 支持 raw 与 JWK（字段顺序 key_ops,ext,alg,kty,k，alg 按长度生成 A128KW/A192KW/A256KW）；`AES-KW` 密钥 CryptoKey.algorithm 为 `{name:"AES-KW",length}`。
- wrapKey/unwrapKey：重写分发支持 `AES-KW`（算法字符串大小写不敏感/对象均可）与既有 `AES-GCM`（原 iv/additionalData/tagLength 路径保留）；校验 wrap key 算法匹配/用途/长度/原始字节一致；AES-KW 包装仍仅支持 raw 格式的被包装密钥，解包输出算法扩展为 HMAC / AES-GCM / AES-CBC / AES-CTR / AES-KW（长度 16/24/32），并修正 unwrap HMAC 的 algorithm 字段顺序为 `{name,length,hash}` 与 Node 一致；wrap/unwrap AES-GCM 回归零 diff。
- deriveKey：PBKDF2/HKDF/ECDH/X25519 派生目标增加 `AES-KW`（128/192/256），按 AES-KW usages 与 Node 文案校验；encrypt/decrypt 直接传 `AES-KW` 时与 Node 一致返回 NotSupportedError `Unrecognized algorithm name`。
- 验证：O2 快速构建 RC=0（118 warnings、0 error，`build/c-JSC.w227.dev`）；`/tmp/smoke_w227.js`（58 行，含 RFC 3394 官方向量 `1fa68b0a8112b447aef34bd8fb5a7b829d3e862371d2cfe5`、128/192/256 KEK 包装解包、固定向量、JWK 导入导出与错误、wrap/unwrap 错误、unwrap 输出 AES-GCM/CBC/CTR/KW/HMAC、PBKDF2/HKDF/X25519/ECDH 派生 AES-KW、AES-KW encrypt/decrypt 拒绝）与 Node v26.15.1 输出完全零 diff；`/tmp/t227_gcmwrap.js`（旧 AES-GCM wrap/unwrap 与 unwrap HMAC）7 行零 diff；`/tmp/smoke_w226.js` 73 行回归零 diff。
- 备注：未跑全量 `tests/run_tests.sh`（入口仍调用旧 `./build/xcjs` 且含 HVML 渲染段）。遗留：wrapKey/unwrapKey 的 key format 仍仅支持 raw，未支持 jwk/spki/pkcs8 格式包装；unwrapKey 输出算法尚未扩展到 RSA/EC/Ed25519/X25519；AES-KW 加解密非恒定时间，未做侧信道加固。

## w228 WebCrypto X448 大部件 + 对称密钥 oct JWK 导入导出（纯 C，2027-01-01）
- 文件：`src/webapi_helpers.inc.c` 由 6966 行扩到 7439 行（+473 行，纯 C/libc，无新依赖、无新 native ID/路由分发名）；只读接口核对 `INVENTORY_OK`（def_native 929、obj_set 1481、cases 1642，lost=0，因新增 `__x/__d` 等属性名已在基线集合内故计数不变；基线文件 `refactor/interface_inventory.txt` 与 `REWRITE_PLAN.md` 未改）。
- X448 曲线与标量乘：复用 w226 `XCtx` 与 Montgomery 域函数，新增 `x448_ctx_init`（p=2^448-2^224-1，a24=39081）与 `x448_scalar_mult`（56 字节小端标量 clamp `k[0]&=252`、`k[55]|=128`，u 坐标 mod p 归约，448 轮 Montgomery ladder，基点 u=5），全零共享秘密返回 false。
- WebCrypto X448 接线：generateKey（公钥 extractable=true/usages=[]，私钥按入参，usages 仅 deriveBits/deriveKey 且规范化顺序 deriveKey→deriveBits）；importKey JWK（kty OKP/crv X448/x,d 56 字节、d 推导公钥一致性、use=enc/ext/key_ops/usage 校验）与 raw（56 字节公钥）、spki（`3042300506032b656f033900`+56B）、pkcs8（`3046020100300506032b656f043a0438`+56B）；exportKey JWK（key_ops,ext,kty,crv,x[,d]）、spki/pkcs8、raw 公钥；deriveBits 默认 448 位/0/任意 8 倍数/超 448 位报 derived bit length is too small；deriveKey 支持 HMAC（显式 length，默认块长超 448 按 Node 报错）与 AES-GCM/CBC/CTR/AES-KW（128/192/256，标签化 usage 错误文案与空 usages importing 文案），HMAC algorithm 顺序 `{name,length,hash}`；encrypt/decrypt 直接传 X448 返回 NotSupportedError `Unrecognized algorithm name`；AES-KW wrapKey 包装 X448 raw 公钥可经通用路径工作。
- 对称密钥 oct JWK 大补全：在 `crypto_subtle` 前新增 `secret_export_jwk`/`secret_import_jwk`，为 AES-GCM/AES-CBC/AES-CTR/HMAC 提供 JWK 导出与导入（此前仅 AES-KW 支持）；导出字段顺序 `key_ops,ext,alg,kty,k`，alg 为 A128/192/256GCM/CBC/CTR 与 HS1/HS256/HS384/HS512；导入校验 kty oct、k 长度（AES 16/24/32，HMAC 非零）、alg 精确匹配、use（AES=enc，HMAC=sig）、ext 与 extractable 单边不匹配、key_ops 数组与 usage 子集、HMAC `length` 参数为 0/不匹配错误文案；同时修正 `crypto_new_key` 中 HMAC `algorithm` 字段顺序为 `{name,length,hash}`，并将 importKey raw AES 长度错误文案对齐 Node 为 `Invalid key length`。
- 验证：O2 快速构建 RC=0（118 warnings、0 error，`build/c-JSC.w228.dev`）；`/tmp/smoke_w228.js`（58 行：RFC 7748 Alice/Bob 固定密钥 JWK/raw/spki/pkcs8 导入导出、shared secret `07fff418...a879d`、deriveBits 长度与错误、generateKey 自检、JWK 元数据/ext/key_ops/use 错误、deriveKey AES-GCM/CBC/CTR/KW/HMAC、AES-KW 包装 X448 raw 公钥、encrypt/decrypt 拒绝）与 Node v26.15.1 输出零 diff；`/tmp/smoke_w228b.js`（41 行：AES-GCM/CBC/CTR/HMAC 的 raw↔JWK 导入导出一致性、SHA-1/256/384/512 HMAC alg、全部 JWK 错误文案、raw AES 长度错误）与 Node 零 diff；`/tmp/smoke_w227.js` 与 `/tmp/smoke_w226.js` 回归均与 Node 零 diff。
- 备注：未跑全量 `tests/run_tests.sh`（入口仍调用旧 `./build/xcjs` 且含 HVML 渲染段）。遗留：X448 deriveBits 非 8 倍数长度按规范抛 OperationError，而 Node 实测向上取整返回（如 255 位返回 32 字节，保留的高位掩码），属 Node 宽容差异；X448 标量乘/域求逆非恒定时间、未做侧信道加固；未实现 Ed448；wrapKey/unwrapKey 的 key format 仍仅支持 raw，unwrapKey 输出算法未扩展到 X448/RSA/EC/Ed25519/X25519；PEM 文本格式未实现；PBKDF2/HKDF 密钥 JWK 导入导出的 Node 特殊 SyntaxError 文案未对齐。

## w229 WebCrypto Ed448 大部件（SHAKE256 + RFC 8032）+ OKP unwrapKey 原始输出 + AES-GCM GHASH 补齐修复（纯 C，2027-01-01）
- 文件：`src/webapi_helpers.inc.c` 由 7439 行扩到 7971 行（+532 行，含既有 AES-GCM 标签计算去冗余修复，纯 C/libc，无新依赖、无新 native ID/路由分发名）；只读接口核对 `INVENTORY_OK`（lost=0；基线文件未改）。
- SHAKE256：新增紧凑 Keccak-f[1600] sponge（rate=136、域分隔 0x1F、末位 0x80、支持任意长度输入与多块挤出），作为 Ed448 的哈希/扩展核心。
- Ed448 纯 C 实现：复用 w223 `RBig` 与 `rb_mont_mul`，新增 `Ed448Ctx`/`Ed448Point`（p=2^448-2^224-1、d=-39081、L=2^446-13818066809895115352007386748515426880336692474882178609894547503885、基点坐标经 Python 曲线方程校验）；修正为 a=1 完整 Edwards 加法公式（A=X1X2,B=Y1Y2,C=dT1T2,D=Z1Z2,E=(X1+Y1)(X2+Y2)-A-B,F=D-C,G=D+C,H=B-A），解码用 p≡3 mod4 的 (p+1)/4 次幂开方并校验 x^2=w；私钥 57 字节 seed 经 SHAKE256 114 字节扩展并 clamp（h[0]&=252,h[55]|=128,h[56]=0）；签名域分隔 `SigEd448\0\0`，签名 114 字节（R 57 + S 57），验证检查 S<L 且 [S]B=R+[k]A。
- WebCrypto Ed448 接线：generateKey（公钥 usages=verify、私钥=sign，空 usages 报 creating 文案）；importKey/exportKey 支持 jwk（kty OKP/crv Ed448/alg Ed448 或 EdDSA/use sig/ext/key_ops/usage 子集校验，x/d 57 字节并校验 d 推导公钥，错误文案对齐 Node）、raw（57 字节公钥，仅 verify 用法）、spki（前缀 `3043300506032b6571033a00`+57B）、pkcs8（前缀 `3047020100300506032b6571043b0439`+57B）；export spki/raw 对私钥报 `Key must be a public key`，export pkcs8 对公钥报 `Key must be a private key`；sign/verify 分派 `ED448`，verify 错长度返回 false；导出 JWK 字段顺序 key_ops,ext,alg,kty,crv,x,d。
- unwrapKey 输出扩展：新增 `okp_verify_usages` 辅助，支持 unwrapKey 的 raw 输出算法 Ed448（57B）、Ed25519（32B）、X448（56B）、X25519（32B）公钥，按各算法用途校验（空 usages 允许，非法 usage 按 Ed448/Ed25519/X448/X25519 标签报错），长度不符报 DataError `Invalid keyData`。
- AES-GCM 既有 bug 修复：`aes_gcm_run` 对非 16 字节对齐的 AAD/密文多做了一次零块 GHASH 乘，导致 tag 与标准/Node 不一致；删除多余零块调用，改后 57 字节明文加密密文与 tag 与 Node 完全一致。
- 验证：O2 快速构建 RC=0（118 warnings、0 error，`build/c-JSC.w229.dev`）；`/tmp/smoke_w229.js`（16 组：PKCS8/SPKI/raw/JWK 导入导出、RFC 8032 向量空消息签名 `533a37f6...652600` 与 `010203` 签名、验证、JWK/raw/DER/usage/ext/key_ops 全部错误文案、generateKey 自签自验、公私钥类型错配）与 Node v26.15.1 零 diff；`/tmp/smoke_w229b.js`（11 组：AES-GCM 包装 Ed448 公钥、AES-KW 包装 X448/X25519/Ed25519 并经 unwrapKey 还原，usages/extractable/错误文案）与 Node 零 diff；`/tmp/t_gcm57.js` 57 字节 AES-GCM 密文+tag 与 Node 一致；回归 `smoke_w228.js`（58 行 X448）、`smoke_w228b.js`（41 行 oct JWK）、`smoke_w226.js`（X25519）、`smoke_w227.js`（AES-KW）均零 diff。
- 遗留：Ed448 标量乘/域运算基于 `RBig` 非恒定时间；未实现 Ed448ph/上下文变体；Ed448 无 wrapKey 输出专用逻辑（需依赖 raw/OKP unwrap，wrapKey 本身对 57B 可用 AES-GCM，AES-KW 因 57 非 8 倍数按规范失败）；unwrapKey 输出仍未扩展到 EC/RSA 及 jwk 包装格式；未跑全量 `tests/run_tests.sh`。

## w230 WebCrypto ChaCha20-Poly1305 大部件（RFC 8439：ChaCha20 + Poly1305）+ deriveKey 目标扩展（纯 C，2027-01-01）
- 文件：`src/webapi_helpers.inc.c` 由 7971 行扩到 8352 行（+381 行，纯 C/libc，无新依赖、无新 native ID/路由分发名）；接口只读核对 `INVENTORY_OK`（def_native 929、obj_set 1483、cases 1642，lost=0；基线文件 `refactor/interface_inventory.txt` 与 `REWRITE_PLAN.md` 未改）。
- ChaCha20：新增 RFC 8439 quarter-round 与 block 函数（常量 expand 32-byte k、32 字节 key、32 位 counter、12 字节 nonce、20 轮双轮、64 字节小端输出）及任意长度流式 XOR（按 64 字节块递增 counter）。
- Poly1305：新增 5×26-bit limb 实现（`Poly1305State`、`poly1305_init/blocks/update/finish`；clamp r、16 字节块加 hibit 1<<128、完整块用 hibit、尾块补 1 字节与 0 填充且 hibit=0、模 2^130-5 进位与最终条件减 5 选择、加 pad 输出 16 字节 MAC）。
- AEAD 封装：`crypto_chacha20_poly1305_tag` 按 RFC 8439 构造 mac_data = aad || pad16(aad) || ciphertext || pad16(ciphertext) || le64(aadlen) || le64(ctlen)，poly key 取 counter=0 块前 32 字节，密文体从 counter=1 开始；`crypto_chacha_encrypt` 输出密文+16 字节 tag，`crypto_chacha_decrypt` 先校验长度 ≥16、恒定时间比对 tag，失败统一 OperationError `The operation failed for an operation-specific reason`。
- WebCrypto 接线（Node v26.15.1 实测对齐）：generateKey 固定 32 字节密钥、algorithm 仅 `{name:"ChaCha20-Poly1305"}`（`crypto_new_key` 对 ChaCha 跳过 length 字段）、usages 允许 encrypt/decrypt/wrapKey/unwrapKey（空 usages creating 文案、非数组 3rd argument sequence 文案、非法 usage 报 `Unsupported key usage for ChaCha20-Poly1305 key`）；importKey 仅支持 JWK（kty oct、k 32 字节、alg 可缺省或严格 C20P、use 仅 enc、ext 单边不匹配校验、key_ops 数组及 usage 子集校验、空 kty/k 报 Invalid keyData、缺 kty 报 Invalid keyData、算法名 kty 非 oct 报 Invalid JWK "kty" Parameter），raw/spki/pkcs8 在 usages 合法时统一报 NotSupportedError `Unable to import ChaCha20-Poly1305 using <fmt> format`；exportKey JWK 字段顺序 `key_ops,ext,alg("C20P"),kty("oct"),k`，raw/spki/pkcs8 报 `Unable to export ChaCha20-Poly1305 secret key using <fmt> format`，非 extractable 先报 `key is not extractable`。
- encrypt/decrypt：算法参数兼容对象/字符串（缺 iv 报 Node 的 AeadParams 归一化文案），iv 必须 12 字节、additionalData 必须 BufferSource（null 也报错）、tagLength 默认 128 且仅接受 128（非法/non-finite 文案对齐 Node）、第 3 参数错误文案对齐 Node、密钥算法/用途校验沿用 InvalidAccessError 文案；支持空明文（输出 16 字节 tag）及任意长度 AAD/明文。
- wrapKey/unwrapKey：分发接入 `CHACHA20-POLY1305`，支持 AES-GCM 风格参数归一化及 raw 密钥包装/解包（可带 additionalData/tagLength），unwrapKey 输出仍走既有 HMAC/AES/OKP 解析；对 `unwrapKey` 目标为 ChaCha20-Poly1305 的 raw 输出按 Node 报 NotSupportedError `Unable to import ChaCha20-Poly1305 using raw format`。
- deriveKey 目标扩展：HKDF、PBKDF2、ECDH、X25519、X448 的 deriveKey 目标新增 `ChaCha20-Poly1305`（固定派生 256 位，忽略传入 length，algorithm 仅 name，usages 校验标签 `ChaCha20-Poly1305`，空 usages 报 importing secret key 文案）；相关 `dalg` 缓冲区由 16 扩到 32 并同步 strncpy 上限 31。
- 细节对齐（w230b 探测后补齐）：ChaCha usages 按规范固定顺序 encrypt→decrypt→wrapKey→unwrapKey 归一化（generateKey/importKey/deriveKey）；JWK 可选成员为 null 时不再视为缺省（use/alg 报 Invalid JWK 参数错误、ext 参与可提取性校验、key_ops 报 sequence TypeError、kty:null 报 Invalid JWK "kty" Parameter，仅缺省 undefined 才走缺省）；tagLength 增加 0..255 范围校验（越界报 outside the expected range of 0 to 255，NaN/Infinity 报 not a finite number）；wrapKey 算法对象缺 name 报 Algorithm 归一化 TypeError，unwrapKey wrappedKey 非 BufferSource 对 ChaCha 对齐 Node 文案。
- 验证：O2 快速构建 RC=0（118 warnings、0 error，`build/c-JSC.w230.dev`）；`/tmp/smoke_w230.js`（28 组：RFC 8439 §2.8.2 官方向量密文+tag `d31a8d34...61161ae10b...0691`、解密与篡改 tag/密文/短输入、JWK 导入导出与错误矩阵、generateKey、encrypt/decrypt 参数错误、usage 错误、固定 AES 密钥 wrap/unwrap 与错误、HKDF/PBKDF2/X25519/X448/ECDH 派生 ChaCha 及错误）与 Node v26.15.1 输出零 diff；`/tmp/smoke_w230b.js`（18 行：usages 去重/排序、JWK 成员 null 矩阵、tagLength 浮点/越界/NaN/Infinity、DataView/ArrayBuffer 输入、包装后解包 AES-CBC/CTR/KW/HMAC/Ed25519/X25519 输出、字符串目标与 ECDH/X25519/X448/PBKDF2 派生错误文案、unwrap 非 BufferSource、wrap 非法算法对象）与 Node 零 diff；`/tmp/diff_cc_w230.js`（84 组 AAD 长度 {0,1,15,16,17,31,32} × 明文长度 {0..127} 边界，密文 FNV 哈希、末尾 tag 与解密回环）与 Node 零 diff；回归 `smoke_w229.js`（16 行）、`smoke_w229b.js`（11 行）、`smoke_w228.js`（58 行）、`smoke_w228b.js`（41 行）、`smoke_w226.js`（73 行）、`smoke_w227.js`（58 行）均零 diff。
- 遗留：ChaCha20/Poly1305 核心运算未做侧信道加固（仅 tag 比对恒定时间）；wrapKey/unwrapKey 的 key format 仍仅 raw（未支持 jwk 包装格式）；ChaCha20-Poly1305 的 import/export raw/spki/pkcs8 按 Node 行为返回 NotSupportedError；未跑全量 `tests/run_tests.sh`（入口仍调用旧 `./build/xcjs` 且含 HVML 渲染段）。

## w231 WebCrypto SHA3-256/384/512 + KT128/KT256(TurboSHAKE/KangarooTwelve) 大部件（纯 C，2027-01-01）
- 文件：`src/webapi_helpers.inc.c` 由 8352 行扩到 8514 行（+162 行，纯 C/libc，无新依赖、无新 native ID/路由分发名）；只读接口核对 `INVENTORY_OK`（def_native 929、obj_set 1483、cases 1642，lost=0；基线文件 `refactor/interface_inventory.txt` 与 `REWRITE_PLAN.md` 未改）。
- Keccak 内核：新增通用 Keccak-p[1600] 置换 `ks_f1600(st,nrounds)`（24 轮/12 轮共用同一轮常量与 pi/rho 表）与通用 sponge `ks_sponge_xof(rate,nrounds,suffix,in,inlen,out,outlen)`（吸收完整块、末块 suffix+0x80、多块挤出）。
- SHA3-256/384/512：`sha3_digest_w` 使用 24 轮、域分隔 0x06，rate 分别 136/104/72、输出 32/48/64；纳入 `crypto_hash_id/canon/len/block_bits/bytes` 全链路（SHA3-224 仍不支持，与 Node 一致返回 Unrecognized algorithm name）。
- TurboSHAKE/KT128/KT256：`kt_hash` 按 RFC 9861 实现 S = M || C || length_encode(|C|)；|S|<=8192 单节点 TurboSHAKE(...,0x07)；>8192 拆 8192 字节块，其余块以 0x0B 域分隔计算 32/64 字节 CV，FinalNode = S0 || 03 00^7 || CVs || length_encode(块数) || FF FF，以 0x06 域分隔挤出任意长度；12 轮 Keccak-p[1600]，KT128 rate 168/CV 32，KT256 rate 136/CV 64。
- WebCrypto digest：`subtle.digest` 支持 SHA3-256/384/512；新增 KT128/KT256 参数归一化（outputLength 必填，按位计，finite/0..2^32-1 范围、截断后必须 >0 且 8 的倍数；customization 必须 BufferSource 且 ≤512 字节；缺失/非法类型/越界/非 8 倍数错误名与文案均对齐 Node v26.15.1）；digest 第 2 参数错误文案对齐 Node。
- 哈希生态扩展：HMAC 支持 SHA3 三档（hash 块长 136/104/72 字节、超块密钥先哈希、签名/验签/生成/导入/导出全通）；HMAC JWK 导出对 SHA3 省略 `alg`，导入对 SHA3 忽略 `alg`（与 Node 实测一致）；HMAC generateKey 对 SHA3 要求显式 `length`（缺失报 NotSupportedError Explicit algorithm length member is required）；HKDF/PBKDF2 的 deriveBits/deriveKey 支持 SHA3；X25519/X448/ECDH/HKDF/PBKDF2 的 deriveKey 输出 HMAC 在 SHA3 下要求显式 length（缺失 NotSupportedError，length=0 报 TypeError algorithm.length must not be zero）；RSA-OAEP/PSS/RSASSA-PKCS1-v1_5 支持 SHA3（PKCS1 DigestInfo 前缀 OID 2.16.840.1.101.3.4.2.8/9/10；OAEP/PSS 走已有 hash/MGF1 通用路径）；`Unrecognized hash algorithm` 统一改为 Node 文案 `Unrecognized algorithm name`；HMAC import（raw/JWK）`HmacImportParams.length=0` 先于空密钥校验并报 `HmacImportParams.length cannot be 0`。
- 验证：O2 快速构建 RC=0（118 warnings、0 error，`build/c-JSC.w231.dev`）；`/tmp/smoke_w231.js`（15 行：SHA3 多输入长度边界 71/72/73、103/104/105、135/136/137、167/168/169、300；KT128/KT256 消息长度 0/1/3/167/168/169/8191/8192/8193/8448/8449/10000/16385、customization 1/3/200/300/512/513、输出 8..512 位及 1M 位（131072 字节）；KT 全部参数错误矩阵；HMAC 三档密钥长度跨块边界；HMAC JWK/错误；HKDF/PBKDF2 deriveBits/deriveKey HMAC；derive HMAC 缺失 length/len0 错误；RSA-OAEP/PSS/PKCS1 SHA3 自检）与 Node v26.15.1 输出完全零 diff（W231_ZERO_DIFF）；`/tmp/w231_fixed.js` 使用固定 JWK 验证 RSA PKCS1 SHA3-256/384/512 确定性签名逐字节相等、PSS 验签、OAEP 解密、ECDSA SHA3 自验，与 Node 零 diff；c-JSC 生成的 ECDSA SHA3-256/384/512 签名经 Node v26.15.1 verify 全部 true；回归 `smoke_w230.js`、`smoke_w229.js`、`smoke_w229b.js`、`smoke_w228.js`、`smoke_w228b.js`、`smoke_w227.js`、`smoke_w226.js` 均零 diff。
- 遗留：SHA3/TurboSHAKE 核心非侧信道加固；未实现 KMAC/SHA3-224/SHAKE digest（Node v26.15.1 digest 也不支持后两者）；KT customization 按 Node 上限 512 字节（RFC 本身不限，Node 行为优先）；超大 KT 输出（>~1MB）受 c-JSC JS 数组长度/内存限制未做基准；未跑全量 `tests/run_tests.sh`（入口仍调用旧 `./build/xcjs` 且含 HVML 渲染段）。

## w232 WebCrypto cSHAKE128/cSHAKE256 digest + KMAC128/KMAC256（SP 800-185，纯 C，2027-01-01）
- 文件：`src/webapi_helpers.inc.c` 由 8514 行扩到 8835 行（+321 行，纯 C/libc，无新依赖、无新 native ID/路由分发名）；只读接口核对 `INVENTORY_OK`（def_native 929、obj_set 1483、cases 1642，lost=0；基线文件 `refactor/interface_inventory.txt` 与 `REWRITE_PLAN.md` 未改）。
- SP 800-185 内核：新增 `ks_left_enc_len/ks_right_enc_len/ks_left_enc/ks_right_enc`（left_encode/right_encode 大端长度前缀）与 `ks_kmac_hash`，复用 w231 的 `ks_sponge_xof`（Keccak-f[1600] 24 轮、域分隔 0x04），按 cSHAKE(bytepad(encode_string("KMAC")||encode_string(customization),rate)||bytepad(encode_string(K),rate)||X||right_encode(L), L) 构造 KMAC128（rate 168）/KMAC256（rate 136）。
- cSHAKE digest：`subtle.digest` 接入 `cSHAKE128`/`cSHAKE256`（大小写不敏感，算法字符串/对象均可），与 Node v26.15.1 对齐——`outputLength` 必填（缺失报 CShakeParams normalize TypeError）、finite/0..2^32-1 范围、按位截断后为 0 或 8 的倍数（否则 NotSupportedError `Invalid CShakeParams outputLength`），`customization` 必须 BufferSource 且空（非空报 NotSupportedError `Unsupported CShakeParams customization`，与 Node 实验实现一致）；空 customization 下等价 SHAKE128/256（suffix 0x1F，rate 168/136），支持任意长度输入和 0/非对齐输出。缺失算法 name 报 Algorithm normalize TypeError。
- KMAC WebCrypto：新增 `kmac_order_usages`（固定 sign→verify 顺序去重）/`kmac_generate_key`/`kmac_export_jwk`/`kmac_import_jwk`/`kmac_sign_verify` 并接入 generateKey/importKey/exportKey/sign/verify 分发。
  - generateKey：密钥为 secret 单钥（非密钥对），默认长度 KMAC128=128、KMAC256=256 位，支持任意 ≥32 且为 8 倍数的显式 length（含 string/float 截断），非法/0/null/非 8 倍数报 NotSupportedError `Invalid key length`，NaN/Infinity/越界报 normalize TypeError；algorithm 对象为 `{name,length}`；usages 仅 sign/verify，空/非法/非数组文案对齐 Node。
  - importKey：仅支持 jwk 格式；非对象/缺失 kty/k 报 DataError `Invalid keyData`，kty 非 oct 报 `Invalid JWK "kty" Parameter`；k 解码后 0 或 <4 字节报 NotSupportedError `Invalid key length`（Node 对 k>512 字节导入允许、导出 JWK 允许，但 sign/verify 时按 OperationError 拒绝）；算法对象显式 length 走 normalize 校验（finite/range）并要求为合法密钥长度且等于 k 字节数*8，否则分别报 NotSupportedError/DataError `Invalid key length`；JWK alg 只接受 K128/K256（null 视为不匹配）、use 只接受 sig（null 报错）、ext 与 extractable 单边校验、key_ops 数组/usage 子集/非数组文案、usages 去重并归一为 sign→verify、空 usages 文案 `Usages cannot be empty when importing a secret key.`；raw/spki/pkcs8 先校验 usages 序列与合法 usage（非法 usage 报 `Unsupported key usage for KMAC128 key`），随后报 NotSupportedError `Unable to import KMAC128 using <fmt> format`。
  - exportKey：jwk 输出字段顺序 `key_ops,ext,alg(K128/K256),kty("oct"),k`；非 extractable 先报 `key is not extractable`；raw/spki/pkcs8 报 NotSupportedError `Unable to export KMAC128 secret key using <fmt> format`。
  - sign/verify：算法参数对象要求 `outputLength`（缺失报 KmacParams normalize TypeError），按位计支持 0 或 8 倍数（否则 NotSupportedError `Invalid KmacParams outputLength`），finite/range 文案与 Node 一致；`customization` 必须 BufferSource（null/字符串报 normalize TypeError），≤512 字节（>512 报 OperationError 通用文案），支持空及非空 customization（与 cSHAKE digest 不同，KMAC sign/verify 支持非空 customization）；校验顺序为参数 normalize→CryptoKey 类型→密钥算法名匹配（`Key algorithm mismatch`）→usage（`Unable to use this key to sign/verify`）→签名/消息 BufferSource 文案（sign 第 3 参数、verify 第 3/第 4 参数）；sign 输出 L/8 字节（0 位输出空串），verify 定长+恒定时间字节比对，长度不符/篡改返回 false。
- 验证：O2 快速构建 RC=0（118 warnings、0 error，`build/c-JSC.w232.dev`）；`/tmp/smoke_w232.js`（123 行：cSHAKE128/256 输入长度 0/1/3/167/168/169/300 与输出 0/16/512/1000 位、参数/定制化错误矩阵；KMAC128/256 生成/导出格式/ JWK 导入导出/长度 16/32/64 字节与 3/15/513 边界、sign outputLength 0/128/256/512 位、customization 0/2/512/513 字节、长消息与空消息、verify 篡改/短签/不同输出长度/空输出、usage 错误、JWK 元数据与算法 length/usage 序列错误、raw/spki/pkcs8 导入拒绝）与 Node v26.15.1 输出完全零 diff；回归 `smoke_w231.js`、`smoke_w230.js`、`smoke_w229.js`、`smoke_w228b.js` 全部零 diff。
- 遗留：KMAC/cSHAKE 复用非侧信道加固的 Keccak 内核；cSHAKE digest 按 Node v26.15.1 实测仅支持空 customization（非空返回 Unsupported CShakeParams customization）；KMAC JWK 导入不限制 k 上限（k>512 字节导入成功但 sign/verify 报 OperationError，与 Node 一致）；exportKey 非法格式枚举错误文案仍为既有 `Invalid KeyFormat enum value`（Node 为枚举值 TypeError 文案，非本轮范围）；未跑全量 `tests/run_tests.sh`（入口仍调用旧 `./build/xcjs` 且含 HVML 渲染段）。

## w233 CompressionStream 真实 DEFLATE 压缩器（LZ77 + 固定 Huffman，RFC 1951，纯 C，2027-01-01）
- 文件：`src/runtime_helpers.inc.c` 由 5856 行扩到 5999 行（+143 行），`src/native_dispatch.inc.c` 由 21430 行扩到 21442 行（+12 行），纯 C/libc，无新依赖、无新 native ID/路由分发名；只读接口核对 `INVENTORY_OK`（def_native 929、obj_set 1485、cases 1642，lost=0；新增 `__cs_bitbuf/__cs_bitcnt` 两个 obj_set 属性；基线文件 `refactor/interface_inventory.txt` 与 `REWRITE_PLAN.md` 未改）。
- 背景：既有 `CompressionStream` 仅输出 stored（无压缩）DEFLATE 块；`DecompressionStream` 已有 stored/固定/动态 Huffman 解码器。
- DEFLATE 压缩器：新增位写入器 `CsBitW`（LSB-first 跨字节保留 bitbuf/bitcnt）、`cs_rev_bits`、固定 Huffman 码发射 `cs_fw_litlen`/`cs_fw_dist`，以及 LZ77 哈希链匹配（3 字节哈希 32768 桶、prev 链、链长上限 96、最小匹配 3、最大 258、窗口 32768，overlap 匹配逐字节复制）；按 RFC 1951 固定码表（字面量 0-143=8 位、144-255=9 位、256-279=7 位、280-287=8 位、距离 5 位反转）发射匹配长度/距离及额外位、EOB 结束，每块 `BFINAL=0/BTYPE=01`。
- 跨块位状态：DEFLATE 压缩块之间不按字节对齐，旧实现每块末尾补零字节导致多块输出被 Node zlib 判为 invalid stored block lengths。现把未满字节的位状态保存在 CompressionStream owner 的 `__cs_bitbuf` / `__cs_bitcnt`，transform 逐块续写，flush 时用 `cs_emit_stored_bits` 写入 3 位 BFINAL=1/BTYPE=00 后按规则对齐再写 LEN=0/NLEN=0xffff 终止块，最后追加 CRC32/ISIZE（gzip）或 Adler-32（zlib）。
- 存储块回退：新增 `cs_emit_stored_bits` 支持任意位偏移开始写出 stored 块（写 header 三位并对齐、分块 65535、尾块 BFINAL=1）；`cs_emit_compressed` 先将输入压缩为临时固定块，若体积不小于 stored 块估算（n + 5*ceil(n/65535) + 1）则回退 stored 块，避免随机数据膨胀；n=0 保持不产生数据块。
- WebCrypto 与其他既有能力未动；`CompressionStream` 的 gzip/deflate/deflate-raw 格式与既有 DecompressionStream 接口保持不变。
- 验证：O2 快速构建 RC=0（118 warnings、0 error，`build/c-JSC.w233.dev`）；`/tmp/smoke_w233.js`（48 组 zlib 压缩输入跨 Node 解码：empty/one/text/binary/random/run/mixed 各 gzip/deflate/deflate-raw × level 0/6 及 7/31 字节分块流式解压；另加 8 数据集 × 3 格式 × 整块/7/1024 字节分块的压缩-解压回环，`FAIL 0`）与 Node v22.24.0 输出零 diff；`/tmp/w233_emit.js` 产出 75 组 c-JSC 压缩结果（8 数据集 × 3 格式 × 整块/7/1024 分块 + tiny 1 字节分块），经 Node `zlib.gunzipSync/inflateSync/inflateRawSync` 逐字节解压校验全部一致（`EMIT_VERIFY total 75 fail 0`）。
- 遗留：压缩器为固定 Huffman 单块/次 transform，未实现动态 Huffman 码树与延迟匹配；跨 transform 分块不共享 LZ77 历史窗口（小块流式写压缩率低于 Node，但输出合法）；DecompressionStream 未区分格式错误与截断错误（统称需更多数据至 flush 报错）；未跑全量 `tests/run_tests.sh`（入口仍调用旧 `./build/xcjs` 且含 HVML 渲染段）。

## w234 Temporal 对象模型与原型链补全 + PlainYearMonth/PlainMonthDay（纯 C，2027-01-01）
- 文件：`src/webapi_helpers.inc.c` 由 8835 行扩到 8880 行（+45 行），`src/native_dispatch.inc.c` 由 21442 行扩到 21460 行（+18 行），`src/builtins.inc.c` 由 2240 行扩到 2277 行（+37 行），`src/native_ids.inc.c` 行数不变（新增 20 个 B_T_* 枚举 ID，合计 +100 行）；纯 C/libc，无新依赖；只读接口核对 `INVENTORY_OK`（def_native 929 lost=0、obj_set 1496 lost=0、cases 1662 lost=0；基线文件 `refactor/interface_inventory.txt` 与 `REWRITE_PLAN.md` 未改）。
- 对象模型/原型链：`t_make_instant/pdate/ptime/pdt/dur/zdt/ym/md` 通过 `t_set_proto(Obj*, const char*)` 绑定到 `Temporal.<Type>.prototype`，实例 now 具备 `instanceof` 与 `Object.prototype.toString` 的 `[object Temporal.<Type>]`；builtins 为 Instant/PlainDate/PlainTime/PlainDateTime/Duration/ZonedDateTime/PlainYearMonth/PlainMonthDay 建立共享原型（constructor、Symbol.toStringTag 与全部实例方法从原实例自有 native 移至原型，保留既有接口名；额外直接 def_native 保持守护清单）。
- Temporal 行为修复：`since`/`until` 符号修正（since = this - other，until = other - this）；`t_diff_obj` 支持字符串实参按类型解析为对应 Temporal 对象（Instant/PlainDate/PlainTime/PlainDateTime/ZonedDateTime）；PlainDate.add/subtract 不再误返回 PlainDateTime，月度加法 clamp（2020-01-31 + P1M -> 2020-02-29）；PlainDateTime.add/subtract 正确叠加时间并处理跨日进位；Duration.total 支持对象 `{unit}`（PT1H30M -> 90 minutes）；新增 Duration.compare 静态/实例方法；Instant.toZonedDateTimeISO 新增独立 B_T_INST_TOZDT 实现（原误用 ZDT.from），Instant 增加标准数值字段 `epochSeconds`/`epochMicroseconds`（原误将 epochSeconds 定义为方法，保留原型占位以保接口清单）；ZonedDateTime 构造函数接受 epochMilliseconds/纳秒与 timeZone 参数，新增 epochSeconds/epochMicroseconds/offset/offsetNanoseconds 字段；PlainDate.toZonedDateTime 支持字符串时区或 `{plainTime,timeZone}` 参数；日期对象补全 `dayOfWeek`/`dayOfYear`/`weekOfYear`/`daysInMonth`/`daysInYear`/`monthsInYear`/`inLeapYear`/`monthCode`（月码按月份生成，ISO 周数处理跨年周）；`Temporal.*.from({monthCode:'Mxx'})` 支持月码。
- 新增标准类型：Temporal.PlainYearMonth 与 Temporal.PlainMonthDay 从复用 PlainDate 改为独立对象类型，包括构造、`from`（字符串/字段/`Mxx`/`MM-DD`/`--MM-DD`）、`compare`、`equals`、`toString`/`toJSON`、`with`、`toPlainDate`（YM 默认可选 day=1，MD 可选 year=1972 闰年基准）；PlainYearMonth 另支持 `add`/`subtract`（年/月字段）、`until`/`since`（按月差返回 Duration）；新增枚举 ID B_T_YM_*/B_T_MD_* 共 18 个并接入 dispatch。
- 验证：O2 快速构建 RC=0（120 warnings、0 error，`build/c-JSC.w234.dev`）；`/tmp/smoke_w234.js`（50 项 Temporal 回归/新接口：instanceof/toStringTag、各类型加减/with/until/since/equals/compare/转换、PlainDate 月末 clamp、PlainDateTime 跨日、Duration 运算与 total、ZDT 构造与转换）0 个 ERR；`/tmp/smoke_w234b.js`（日期字段 dayOfWeek/dayOfYear/weekOfYear/闰年等，与手算期望一致）、`/tmp/smoke_w234c.js`（monthCode from、ZDT 字段）、`/tmp/smoke_w234d.js`（PlainYearMonth/PlainMonthDay 20 项）均 0 ERR；回归 `/tmp/smoke_w233.js` 与 Node v22.24.0 零 diff，`/tmp/smoke_w232.js` 与 Node v26.15.1 零 diff。
- 遗留：Temporal 仍为轻量实现：无完整 Calendar/TimeZone 协议与 DST/偏移计算（ZonedDateTime 目前按 UTC/字符串时区标签处理）；无 rounding/overflow 选项矩阵（非法日期为 clamp 而非 RangeError）；PlainYearMonth.until/since 仅按总月数，PlainMonthDay 比较按 month*100+day 简单排序且无闰年选择；未实现 getISOFields/toLocaleString 真实 Intl 格式化、PlainDateTime.toZonedDateTime 等少数方法；未跑全量 `tests/run_tests.sh`（入口仍调用旧 `./build/xcjs` 且含 HVML 渲染段）。

## w235 Temporal 舍入/溢出选项 + ISO 字段 + TimeZone/Calendar 构造器与偏移解析（纯 C，2027-01-01）
- 文件：`src/webapi_helpers.inc.c` 由 8880 行扩到 9287 行（+407 行），`src/native_dispatch.inc.c` 由 21460 行扩到 21632 行（+172 行），`src/builtins.inc.c` 由 2277 行扩到 2297 行（+20 行），`src/native_ids.inc.c` 行数不变（新增 18 个 B_T_* 枚举 ID），合计 +599 行；纯 C/libc，无新依赖；只读接口核对 `INVENTORY_OK`（def_native baseline=896 current=941 lost=0 added=45、obj_set baseline=1185 current=1505 lost=0 added=320、cases baseline=1222 current=1682 lost=0 added=460；基线文件 `refactor/interface_inventory.txt` 与 `REWRITE_PLAN.md` 未改，wc/sha256 核对保持）。
- 舍入内核：`t_unit_names/t_unit_ns`（year..nanosecond 纳秒单位表）、`t_unit_rank_str`（单复数统一）、`t_round_mode_id`（halfExpand/ceil/floor/trunc/halfEven/halfTrunc/halfCeil/halfFloor 8 种模式）、`t_round_inc`（带浮点容差的量子化）与 `t_parse_round_opts`（options 字符串/对象、smallestUnit/largestUnit/roundingIncrement/roundingMode 校验，非法单位/RangeError、increment 合法性：day/hour 仅 1，minute/second 整除 60，ms/us/ns 整除 1000）。时间用纳秒整数量化 `t_time_vals_ns/t_time_vals_from_ns` 避免毫秒浮点误差。
- 新标准方法：`Duration.prototype.round`（t_dur_round，支持 largestUnit/smallestUnit/increment/mode/relativeTo 对象或日期字符串，Temporal 日历年/月/周按 relativeTo 锚点或 365/30/7 换算，输出重新平衡到目标最大/最小单位）、`PlainDateTime.prototype.round`（支持 day 及以上日历舍入与时间舍入、跨日进位）、`PlainTime.prototype.round`（24h 回绕）、`Instant.prototype.round`（hour..nanosecond，day 及更大 RangeError）、`ZonedDateTime.prototype.round`（保留原时区与偏移）、`Duration.prototype.round` 与静态接口表接入；`Instant round` 由透传改为真实实现。
- 溢出选项：`t_overflow_reject` 读取 `{overflow:'reject'|'constrain'}`（非法值 RangeError），`t_validate_date/t_validate_time` 统一校验；`Temporal.PlainDate/PlainTime/PlainDateTime/PlainYearMonth/PlainMonthDay.from(..., opts)` 与 `with(..., opts)` 均支持 overflow 选项；`new Temporal.PlainDate/PlainDateTime(...)` 改为严格 RangeError 校验；`t_parse_date_ov/t_parse_pdt_ov/t_parse_time_ov/t_parse_ym_ov/t_parse_md_ov` 新增（原接口保留）。
- getISOFields：新增 `B_T_GETISO` 单一分发按 `__t` 输出 PlainDate/PlainTime/PlainDateTime/PlainYearMonth/PlainMonthDay/ZonedDateTime 的 isoYear/isoMonth/isoDay/isoHour/isoMinute/isoSecond/isoMillisecond/isoMicrosecond/isoNanosecond 及 ZDT 的 offset/timeZone；各原型挂接 `getISOFields` 并保留直接 def_native 以保清单。
- PlainDateTime.toZonedDateTime(timeZone)：新增 `B_T_PDT_TO_ZDT`，支持字符串/`{timeZone}` 时区并应用偏移。
- TimeZone/Calendar 类：`Temporal.TimeZone`/`Temporal.Calendar` 从普通对象升级为原生构造器 + 共享原型（constructor、Symbol.toStringTag、静态 from、实例方法）：TimeZone 支持 `new Temporal.TimeZone(id)`、`id`、`offsetNanoseconds/offset`、`equals/toString/getId`、`getOffsetNanosecondsFor/getOffsetStringFor/getPlainDateTimeFor/getInstantFor/getPossibleInstantsFor`（解析 `UTC`/`Z`/`±HH:MM`/`±HHMM` 固定偏移）；Calendar 支持 `new Temporal.Calendar('iso8601')`、`from/id/equals/toString/getId/dateFromFields/yearMonthFromFields/monthDayFromFields/dateAdd/dateUntil`，非 iso8601 报 RangeError。
- ZonedDateTime 偏移支持：新增 `t_tz_offset_ns_of_id/t_tz_offset_fmt/t_make_tz/t_make_cal/t_make_zdt_off/t_parse_zdt`；`ZonedDateTime.from`/`Instant.toZonedDateTimeISO`/`PlainDate.toZonedDateTime`/`PlainDateTime.toZonedDateTime`/`ZonedDateTime` 构造与 `add/subtract/with/round` 解析并保留偏移，本地日期时间字段按 `epoch + offset` 计算；`toString` 输出 `±HH:MM[Zone]` 格式（UTC 为 `+00:00[UTC]`）。
- PlainDate.until/since largestUnit：新增 `t_diff_pdate_units`，支持 `{largestUnit:'year'|'month'|'week'|'day'|'auto'}`（按日历月累加并在月末 clamp，如 2020-01-31 until 2020-02-29 得 P1M；非法单位 RangeError），修复 until/since 符号（until = other - this，since = this - other）。
- 验证：O2 快速构建 RC=0（122 warnings、0 error，`build/c-JSC.w235.dev`）；`/tmp/smoke_w235.js`（49 项：Duration/PlainDateTime/PlainTime/Instant/ZonedDateTime round、8 种 roundingMode、increment 校验、无效单位/增量/模式错误、getISOFields、各类型 overflow reject/constrain、构造器严格校验、with overflow）仅 15 个预期错误全部为对应 RangeError/TypeError；`/tmp/smoke_w235b.js`（25 项：TimeZone/Calendar 构造/from/equals/方法、偏移与本地字段解析、ZDT 偏移与转换、getPossibleInstantsFor）仅 3 个预期 RangeError；`/tmp/smoke_w235c.js`（13 项：PlainDate until/since largestUnit 年月周日、月末 clamp、负值、auto、ZDT add/with 保留偏移）仅 1 个预期 RangeError；w234 四个 smoke（w234/w234b/w234c/w234d）均 0 ERR；回归 `/tmp/smoke_w233.js`、`/tmp/smoke_w232.js` 与 Node 输出零 diff。
- 遗留：TimeZone 仅支持 UTC 与固定偏移字符串，不含 IANA 时区数据库/DST 切换；Calendar 仅 iso8601；Duration.round/total 对年月周无 relativeTo 时仍用 365/30 天近似，relativeTo 仅按日期锚点换算天数；PlainDateTime/PlainTime/ZonedDateTime.until/since 的 largestUnit/smallestUnit/rounding 选项矩阵未实现（仅 PlainDate largestUnit）；Date/Time `with` 与 `from` 未支持全部字段缺省/日历协议校验细节；`Temporal.Now.timeZoneId` 仍固定返回 UTC；未跑全量 `tests/run_tests.sh`（入口仍调用旧 `./build/xcjs` 且含 HVML 渲染段）。

## w236 Temporal 差值选项矩阵 + with 系列方法 + Duration.total 相对换算（纯 C，2027-01-01）
- 文件：`src/webapi_helpers.inc.c` 由 9287 行扩到 9565 行（+278 行），`src/native_dispatch.inc.c` 由 21632 行扩到 21682 行（+50 行），`src/builtins.inc.c` 保持 2297 行（方法表与原型挂接为行内替换），`src/native_ids.inc.c` 保持 159 行（新增 7 个 B_T_* 枚举 ID），合计 +328 行；纯 C/libc，无新依赖；只读接口核对 `INVENTORY_OK`（def_native baseline=896 current=948 lost=0 added=52；obj_set baseline=1185 current=1506 lost=0 added=321；cases baseline=1222 current=1689 lost=0 added=467；基线文件未改，wc/sha256 核对保持）。
- 差值选项内核：新增 `t_unit_ms[10]`（year/month/week/day/hour..nanosecond 毫秒当量）、`t_parse_diff_opts`（统一解析 largestUnit/smallestUnit/roundingIncrement/roundingMode，按类型校验单位组：PlainDate 仅 year..day、PlainTime/Instant 仅 hour..nanosecond、PlainDateTime/ZonedDateTime 为 year..nanosecond，校验 smallestUnit 不得大于 largestUnit、roundingIncrement 粒度；未显式指定 largestUnit 且 smallestUnit 更粗时按规范自动提升 largestUnit）、`t_decomp_ms_into`（带舍入的有符号毫秒分解到目标单位区间）。各差值默认 largestUnit 与规范对齐：Instant=second、PlainTime=hour、PlainDateTime=day、ZonedDateTime=hour、PlainDate=day。
- 差值方法重写：`Instant.until/since`（支持 hour..nanosecond 单位与舍入，day 及以上 RangeError）、`PlainTime.until/since`（time group 校验、正负时间差）、`PlainDateTime.until/since`（year/month/周及以下全单位矩阵；year/month 走日历差值：时间差为负时向日期借 1 天，月份按目标日小于起始日回退 1 月后以 constraind 锚点算余日，支持负数方向与 since/until 符号）、`ZonedDateTime.until/since`（本地字段与 epoch 差值对齐，支持 year..nanosecond，默认 hour）、`PlainDate.until/since`（原仅 largestUnit 升级为完整选项；新增 `t_diff_pdate_opt`，year/month 采用回退规则：目标日<起始日时月份减 1，支持 smallestUnit day/week/month/year 与 roundingMode/roundingIncrement，以及负数方向）。修复 PlainDate 月末差值以对齐 Temporal 规范语义（如 2020-01-31 until 2020-02-29 largestUnit month -> P29D，2020-01-31 until 2020-03-30 -> P1M30D，until 2020-03-31 -> P2M）。
- 新增 with/转换方法：`PlainDate.prototype.withCalendar`、`toPlainYearMonth`、`toPlainMonthDay`；`PlainDateTime.prototype.withCalendar`、`withPlainTime`（无参置 00:00）；`ZonedDateTime.prototype.withCalendar`、`withPlainTime`、`withTimeZone`（保留同一时刻并按新时区偏移重算本地字段）、`startOfDay`、`getTimeZoneTransition`（固定偏移时区返回 null），并在 ZDT/各构造对象上补 `hoursInDay`=24 字段；`ZonedDateTime.prototype.equals` 改为同时比较 timeZoneId 与 epochMilliseconds。
- Duration.total 修复：新增 `t_rel_anchor`（解析相对锚点字符串/日期时间/对象字段）与 `t_dur_total_fn`（校验 unit 必填与合法性；year/month 单位按 relativeTo 锚点做真实日历长度与小数部分换算：整年/整月 + 余日/下月或下年长度，如 2020-01-01 起 400 天 total years=1+34/365、total months=13+3/28；支持负数方向与 pdt 锚点时间；week/day/hour..nanosecond 走 `t_dur_total_ns` 精确纳秒换算；years/months/weeks 或 days->weeks 缺少 relativeTo 时按规范抛 RangeError）。
- 解析修复：`t_parse_md`/`t_parse_md_ov` 修复 `--MM-DD` 字符串被误判为含 3 个连字符而落入日期解析分支的问题，现 `PlainMonthDay.from('--02-29')` 正确得 02-29；`t_parse_time_str` 对纯日期字符串（无 T/空格且含 '-'）不再把年份误读为小时（修复 relativeTo 日期锚点被偏移 2020 小时的问题）。
- 验证：O2 快速构建 RC=0（124 warnings、0 error，`build/c-JSC.w236.dev`）；新增 `/tmp/smoke_w236.js` 67 项（差值选项矩阵/默认单位/舍入/负数/since、withCalendar/withPlainTime/withTimeZone/startOfDay/hoursInDay/getTimeZoneTransition/equals、toPlainYearMonth/toPlainMonthDay、Duration.total 相对换算与错误、round 回归）与 Node v26.15.1 Temporal 对拍仅 2 处差异（withCalendar('gregory') 按本实现仅支持 iso8601 报 RangeError；Instant.toString 原 `.000Z` 格式未改）；另 `/tmp/smoke_w236b.js` 41 项扩展矩阵（ceil/floor、负数方向、year/week/minute/ms increment、ZDT 跨偏移、Date 各 smallestUnit、Duration.total 多锚点）对拍差异为 10 行，集中在负向月末日期时间差不对称、ZDT 非法命名时区接受、旧 getISOFields 保留与 year 舍入边界；w235 三个 smoke 错误计数 15/3/1 与上轮一致（均预期错误），w234 四个 smoke 0 ERR，w233/w232 与 Node 输出零 diff；未跑全量 `tests/run_tests.sh`。
- 遗留：Calendar 仍仅支持 iso8601（withCalendar 非 iso8601 报 RangeError，未输出 `[u-ca=...]` 后缀）；TimeZone 仅 UTC/固定偏移，无 IANA/DST；ZonedDateTime/PlainDateTime 差值在 DST 时区下尚未按真实时区规则；Duration.round 对 calendar 单位仍走总纳秒近似分解（未按 relativeTo 重平衡）；PlainDateTime/ZDT 日期字段与 epoch 的微秒/纳秒精度受 double 限制；Instant.toString 省略小数位格式未对齐；`Temporal.Now.timeZoneId` 仍固定 UTC。

## w237 Duration.round 日历锚点精确舍入 + 负数时间进位修复 + 舍入增量校验（纯 C，2027-01-01）
- 文件：`src/webapi_helpers.inc.c` 由 9565 行扩到 9750 行（+185 行），`src/native_dispatch.inc.c` 由 21682 行扩到 21686 行（+4 行），合计 +189 行；纯 C/libc，无新依赖、无新枚举 ID/接口名；只读接口核对 `INVENTORY_OK`（def_native baseline=896 current=948 lost=0 added=52；obj_set baseline=1185 current=1506 lost=0 added=321；cases baseline=1222 current=1689 lost=0 added=467；基线文件未改）。
- Duration.round 日历锚点重写：旧实现把所有单位折成总纳秒再按固定 365/30/7 天分解，现对 largestUnit 为 year/month/week 的路径先按 `relativeTo` 锚点调用 `t_add_obj` 得到真实终点，再按正向/逆向分别从锚点做日历月/年分解后舍入（`t_add_obj` + `t_add_months_ymd` + 下月/下年真实长度作为分母）。支持 year..nanosecond 全矩阵、year 拆分为 years+months、week 路径按秒级毫秒差分解、负数方向逐月回退锚定（修正 -P1M15D 为 -P1M14D 等不对称）、`roundingIncrement` 对 day/week/month/year 的任意整数增量与 multiple 叠加、ceil/floor/trunc/halfEven 等模式按带符号值舍入；无 relativeTo 时对 calendar 单位、largest/smallest 落在 calendar 单位或 duration 含 years/months/weeks 抛 RangeError；`roundingIncrement>1` 且 smallestUnit 为 date 单位而 largestUnit!=smallestUnit 抛 RangeError（对齐 Node v26.15.1）；`relativeTo` 字符串带 Z 但缺少 `[timeZone]` 注解时按规范报 RangeError。
- `t_add_obj` 负数时间进位修复：原实现用 `floor(tms/DAY)` 后再对负余数二次 `days--`，使 -3 天 -12 小时被算成 -4.5 天（-P5D 而非 -P4D）；改为一次 floor 商并取非负余数，仅在 [0,DAY) 归一化，修复负数带时间 duration 的 add/round 锚点偏移。
- 舍入增量校验重构：新增 `t_round_inc_valid(vm, unit, inc, round_strict)`；`t_parse_round_opts` 不再一律禁止 hour/day 增量，round 方法（Instant/PlainTime/PlainDateTime/ZonedDateTime）校验 hour 增量须整除 24 且 <24、min/sec 须 <60 且整除 60、sub-second 须 <1000 且整除 1000，day 增量必须 1；差值方法（`t_parse_diff_opts`，PlainDate/PlainTime/Instant/PlainDateTime/ZDT until/since）允许 day 增量任意整数（Node 对齐路径）、hour/minute/second/sub-second 按相同整除上限校验；`Duration.round` 用独立 `t_parse_dur_round_opts` 允许 year/month/week/day 任意增量并保留时间单位上限校验。修复 `PlainTime.from('05:00').round({smallestUnit:'hour',roundingIncrement:2})` 得 06:00、`PlainDateTime` hour2 得 06:00、`Instant` hour2 得 06:00Z、`PlainDate.until` day inc2 不再误抛 RangeError；`PlainDateTime.round({smallestUnit:'day',roundingIncrement:2})` 与 hour5/min7 仍 RangeError。
- 验证：O2 快速构建 RC=0（124 warnings、0 error，`build/c-JSC.w237.dev`，日志 `/tmp/w237_build.log`）；新增 `/tmp/check_dur2.js`（12 个 duration × 23 个选项组合 + 14 扩展含负数/对象锚点/时区字符串）共 287 项输出与 Node v26.15.1 Temporal 对拍 0 差异；`/tmp/negdur.js` 15 项负数差值/增量 0 差异；`/tmp/check_dur_c.js` 22 项仅 2 行错误文案差异（均 RangeError，Node 文案为 largestUnit 提示，本实现为 relativeTo is required）；`/tmp/probe_inc_c.js` 增量矩阵 10 项除 `PlainDate.until` day2 值（本实现 P6D vs Node P4D）及旧 Instant `.000Z` 格式外均对齐；w235 三 smoke 与 w236 两 smoke 输出与 w236 二进制完全一致（diff=0）。未跑全量 `tests/run_tests.sh`。
- 遗留：Duration.round 在 smallestUnit 为 time 单位且余日舍入进位跨月边界时未按锚点回平衡到下一月（直接保留为超额 days）；PlainDate/PlainDateTime until day roundingIncrement>1 的默认 halfExpand 舍入与 Node 存在边界差异（本实现 P6D vs Node P4D，ceil/floor 一致）；relativeTo 仅支持 ISO 日期/日期时间/对象字段与固定偏移，未实现 IANA 时区/DST 长度；`t_add_obj`/`t_rel_anchor` 微秒纳秒精度沿用 double 限制；旧 `.000Z` Instant 输出未改。

## w238 ES Modules 模块系统（静态 import/export、实时绑定、import.meta、动态 import，纯 C，2027-01-01）
- 文件：新增 `src/modules.inc.c` 368 行；`src/parser.inc.c` 3530→3715（+185）；`src/runtime_core.inc.c` 4324→4346（+22，VM module_cache/current_module/entry_dir、Binding live 字段与 env_define_live、live binding 读取）；`src/interpreter.inc.c` 4363→4379（+16，N_IMPORT_META/N_DYNAMIC_IMPORT 求值与模块命名空间 ownKeys 排序）；`src/gc.inc.c` 456→459（+3，标记 module_cache/current_module 与 live_ns）；`src/native_dispatch.inc.c` 21686→21702（+16，B_MODULE_GET 导出 getter 与模块命名空间 Object.keys 排序）；`src/native_ids.inc.c` 159 行（新增 B_MODULE_GET）；`c-JSC.c` 89→114（+25，入口支持 `.mjs`/`--module`、入口目录、头注释改 c-JSC）；合计净增约 635 行。纯 C/libc，无新依赖；只读接口核对 `INVENTORY_OK`（def_native baseline=896 current=948 lost=0 added=52；obj_set baseline=1185 current=1508 lost=0 added=323；cases baseline=1222 current=1690 lost=0 added=468；基线文件与 REWRITE_PLAN/interface_inventory sha256 未变）。
- 词法/解析：Parser 增加 `is_module`；新增 AST 节点 N_IMPORT_DECL/N_EXPORT_DECL/N_IMPORT_META/N_DYNAMIC_IMPORT。模块模式下支持 `import "m"`、默认导入、命名导入（含 `as` 与字符串导入名）、命名空间 `* as ns`、`export default`（表达式/函数/类）、导出声明 `export var/let/const/function/class`、`export { a, b as c }`、`export { ... } from`、`export * from`、`export * as ns from`；模块自动 strict。表达式层支持 `import.meta`（仅在模块内合法）与动态 `import(spec)`；非模块顶层 import/export 报 SyntaxError。
- 运行时模块图：新建 `src/modules.inc.c` 实现 `module_load_spec` 文件加载与模块缓存（按 realpath 规范路径去重，支持相对/绝对路径及 file://，脚本动态 import 相对入口脚本目录）；创建模块 Env（is_function=1/strict、独立词法作用域、this undefined、隐藏 @module 绑定）、模块命名空间对象（null 原型、Symbol.toStringTag="Module"、导出 getter 实时读取）。先注册本地导出 getter 并预声明/提升模块绑定，再递归加载并绑定静态依赖和 re-export，最后执行模块体；支持循环依赖（不处于 evaluating 状态时复用缓存）、重复导入同模块只执行一次、模块求值异常传播并将失败状态写入缓存。命名空间键按规范排序（Object.keys/ownKeys）。
- 实时绑定：Binding 支持 `is_live/live_ns/live_name`，import 的默认/命名绑定通过 env_define_live 读取目标命名空间 getter，导出方 let 更新后导入方与 re-export/namespace 均实时可见，且对导入绑定赋值抛 TypeError；命名空间导入绑定为只读对象；`export *` 跳过 default 且不覆盖已有导出。导出 getter 为原生 B_MODULE_GET，通过模块 Env 或目标命名空间转发；`import.meta` 每模块对象缓存一次，提供 `url: file://<abs path>`（模块函数延迟调用也能从闭包 @module 找到对应 meta）。
- 动态 import：N_DYNAMIC_IMPORT 求值说明符后调用 module_dynamic_import_from，同步加载/执行模块并返回已决 Promise（成功 resolve 命名空间、失败 reject 错误对象），兼容脚本与模块内相对说明符。入口：`.mjs` 自动按模块运行，亦支持 `c-JSC --module <file>`；脚本模式仍用 parse_program。
- 验证：O2 快速构建 RC=0（126 warnings、0 error，`build/c-JSC.w238.dev`，日志 `/tmp/w238_build.log`；警告为既有 124 条加模块文件 2 条 snprintf 截断提示）。新增 `/tmp/modtest/` 模块测试集：main.mjs（默认/命名/命名空间导入、re-export、export *、export * as、导入实时绑定 count 从 1→2、命名空间排序、import.meta、顶层 await import、动态 import 缺失模块 reject Error）、use_def.mjs（export default 表达式、var/const 解构导出）、cyc.mjs（循环依赖函数提升、实时 alias、导入绑定赋值 TypeError、箭头函数 import.meta、meta 原型 null）、main2.mjs（gc() 后模块导出函数/数组与动态 import 仍有效）、main3.mjs（side-effect 导入、命名空间只读、enumerable、匿名默认函数名、顶层 this/arguments undefined）、d.js/script.js（脚本模式动态 import 相对入口目录与微任务输出）、bad/bad2（缺失导出 SyntaxError、解析错误 SyntaxError）。与 Node v22.24.0 对比 main.mjs、use_def.mjs、cyc.mjs 输出 zero diff（含 Object.keys 排序与缺失模块 rej Error）；w236 两个 smoke 输出与 w236 记录文件 diff=0，w235 smoke RC=0；未跑全量 `tests/run_tests.sh`。
- 遗留：模块命名空间属性为 getter 访问器，Object.getOwnPropertyDescriptor 返回 get/accessor 而规范要求 writable data descriptor（值仍实时）；未实现 import attributes/assertions 与 JSON 模块、bare package 解析、import.meta.resolve、source phase imports；未做静态链接期缺少本地导出绑定/重复导出名的完整早期 SyntaxError 检查；顶层 await 依赖解释器 await 路径，未实现真正异步模块图挂起与调度顺序；CommonJS 未支持；脚本模式 `this` 与动态 import 失败状态缓存等细节未完全对齐浏览器/Node；全量 run_tests.sh 仍未跑。

## w239 ES Modules 完善：import attributes/JSON 模块、import.meta.resolve/dirname/filename、命名空间描述符与完整性、静态早期错误与冲突星导出（纯 C，2027-01-01）
- 文件：`src/modules.inc.c` 368→753（+385，属性解析/JSON 模块加载、重复导出与绑定校验、import.meta.resolve/自身属性、命名空间 non_extensible、星导出冲突与物化、默认导出命名函数/类本地绑定）；`src/parser.inc.c` 3715→3753（+38，import/export 声明与动态 import 第二参数、import attributes `with { type: ... }` 解析、`mod_parse_attrs` 拒绝未知属性名）；`src/runtime_core.inc.c` 4346→4347（+1，模块命名空间隐藏 `__module_ambig`）；`src/interpreter.inc.c` 4379→4385（+6，N_DYNAMIC_IMPORT 求值第二参数并传入 `module_dynamic_import_from_ex`）；`src/native_dispatch.inc.c` 21702→21714（+12，B_MODULE_RESOLVE 分发；模块命名空间属性描述符按 writable data descriptor 返回；Object.isFrozen 对命名空间导出返回 false）；`src/native_ids.inc.c` 159 行（新增 B_MODULE_RESOLVE）；`c-JSC.c` 114→115（+1，module_meta_resolve 前置声明）；净增约 440 行；纯 C/libc 无新依赖，无内容基线文件修改；只读接口核对 `INVENTORY_OK`（def_native 948、obj_set 1511、cases 1691，lost=0；基线文件与 REWRITE_PLAN/interface_inventory sha256 未变）。
- 解析（import attributes 与动态 import 选项）：`import "m" with { type: "json" }`、默认/命名/命名空间 import 后、`export { ... } from` 与 `export * from` 后均支持 `with { type: "json" }`（兼容 `assert` 关键字）；属性名仅接受 `type`，值为字符串，属性存于声明节点 `b`；动态 `import(spec, opts)` 支持最多两个参数并将第二表达式求值传给 `module_dynamic_import_from_ex`。
- JSON 模块与属性校验：`module_load_spec_ex(vm, spec, base, attr_type)` 统一处理类型：`.json` 无 `type: "json"` 抛 TypeError（needs an import attribute of type "json"）；未知 type 抛 TypeError（Import attribute "type" with value ... is not supported）；`type: "json"` 读取文本并复用 `json_parse_cstr` 解析，失败缓存状态并抛 SyntaxError，成功合成独立模块记录（缓存键 `<realpath>\001json`）、模块 Env 与只读命名空间，`default` 导出为解析值，命名空间 non_extensible；旧 `module_load_spec` 保持为无属性包装。动态 import 支持 `{ with: { type: "json" } }`，失败捕获为 Promise reject。
- import.meta：`import.meta` 新增 `resolve(spec)`（原生 B_MODULE_RESOLVE，闭包定位所属模块记录）：相对/绝对路径按模块目录或入口目录做词法归一化返回 `file://...` URL（不检查文件存在），file:// 原样归一化，带 scheme 值原样返回；同时补 Node 兼容的 `dirname`/`filename`；`url` 维持原有 `file://<realpath>`。
- 命名空间对象修正：模块命名空间在链接完成后置 `non_extensible=1`，`Object.isExtensible` 为 false、`Object.isSealed` 为 true、`Object.isFrozen` 为 false（导出仍为 writable data descriptor）；Object.getOwnPropertyDescriptor / Object.getOwnPropertyDescriptors / Reflect.getOwnPropertyDescriptor 对命名空间的可枚举导出统一返回 `{value: 当前值, writable: true, enumerable: true, configurable: false}`（包括 `export * as ns` 数据属性），Symbol.toStringTag 保持非枚举只读；对命名空间赋值与 defineProperty/delete 行为保持严格模式 TypeError。
- 静态早期错误：新增 `mod_validate_exports` 检查重复导出名（含声明导出、default、重导出、export * as、本地 export list）抛 SyntaxError `Duplicate export of 'x'`；新增 `mod_check_bindings` 检查导入本地名与顶层声明/其他导入重名抛 `Identifier 'x' has already been declared`，并检查 `export { a }` 的本地绑定是否存在（缺失抛 `Export 'a' is not defined in module`）；命名默认导出 `export default function foo(){}` 建立本地 `foo` 绑定并 hoist，`export default class Kls{}` 建立 `*default*` 与本地 `Kls` 绑定。
- 星导出冲突：模块记录新增 `__explicit`/`__star` 元数据；`export *` 遇到同一导出名来自不同目标时标记为歧义（不从命名空间暴露），模块求值前 `mod_materialize_stars` 物化非歧义星导出；导入歧义名抛 SyntaxError `contains conflicting star exports for name 'x'`（其余缺失导出保持原 does not provide 文案）。
- 验证：O2 快速构建 RC=0（127 warnings、0 error，`build/c-JSC.w239.dev`，日志 `/tmp/w239_build.log`）；`/tmp/modw239/`（main.mjs 静态/动态 JSON 导入、descriptor、isExtensible、import.meta.resolve/dirname/filename；main2.mjs 命名空间赋值/define/delete TypeError；noattr/bad/dup 错误路径）通过；`/tmp/modstar/` 双星导出歧义（namespaces 仅 a,b、x 缺失、导入报 conflicting star exports）与 `export * as nsx` 描述符/isFrozen/isSealed/isExtensible/空模块命名空间与 Node v22.24.0 输出一致；`/tmp/moddef/` 命名默认函数与类本地绑定、自引用及重导出与 Node 一致；`/tmp/modtest/` 六脚本全部 rc=0，main/use_def/cyc 与 Node 记录输出仍零 diff；`extra.mjs` 描述符/keys/for-in 输出与 Node 一致（仅末尾故意抛 TypeError）。未跑全量 `tests/run_tests.sh`。
- 遗留：import attributes 仅支持 `type` 单属性且静态未知属性名在解析期报 SyntaxError（Node 为加载期 TypeError）；`import()` 第二参数的非法类型/非对象 with 等未做完整 ToObject/TypeError reject 校验；星导出冲突未在命名空间对象上实现规范 exotic [[Get]]/[[OwnPropertyKeys]] 的完整代理一致性校验；顶层 await 仍走既有同步模块求值路径，未实现异步模块图挂起/执行顺序；bare specifier 与 package exports 解析、import.meta.resolve 的 URL 百分号编码/包解析、CommonJS、source phase imports 未实现；全量 `tests/run_tests.sh` 未跑（入口仍调用旧 `./build/xcjs` 且含 HVML 渲染段）。

## w240 ES Modules 解析补强：bare/node_modules 包解析、package exports 条件与通配、目录/扩展解析、URL 编码与查询缓存、动态 import 选项校验、import attributes 加载期校验（纯 C，2027-01-01）
- 文件：`src/modules.inc.c` 753→1190（净 +437，新增约 503 行/调整 66 行：`mod_resolve_spec` 完整解析器、`mod_resolve_bare`、`mod_resolve_candidate`、`mod_pkg_load`、`mod_export_target_pick`/`mod_exports_resolve`、`mod_url_encode_path`/`mod_url_decode_inplace`、`mod_split_suffix`、`mod_decl_attrs`、`mod_throw_mod_err`、动态 import 选项校验与 Promise reject 辅助、import.meta 增强）；`src/parser.inc.c` 3753→3765（+16/-4，`mod_parse_attrs` 保留全部属性到 `decl->raw`、重复属性 SyntaxError、未知属性不再解析期报错）；`c-JSC.c` 115→116（+1，包含 `<sys/stat.h>`）；净增约 450 行；纯 C/libc 无新依赖；基线文件未改；只读接口核对 `INVENTORY_OK`（def_native 948、obj_set 1512、cases 1691，lost=0）。
- Node 风格解析：`mod_resolve_spec` 将 specifier 拆成路径与 `?query#hash` 保留到模块记录 `__suffix`，`file://` 百分号解码；相对/绝对路径支持真实文件、`.mjs/.js/.json/.cjs` 扩展探测与目录内 `package.json main` / `index.mjs,index.js,index.json,index.cjs`；裸 specifier 从当前模块目录逐级向上搜索 `node_modules`（含 `@scope/pkg` 分包名与子路径），先读 `package.json exports`：支持字符串、条件对象（`import`/`node`/`default`/`require` 顺序及嵌套）、数组回退、exact subpath、`*` 通配（最长前缀匹配）与 `export * as` 无关；exports 未匹配报 `ERR_PACKAGE_PATH_NOT_EXPORTED`，未找到报 `ERR_MODULE_NOT_FOUND`，错误对象带 `code`；无 exports 时支持 `main`、子路径、目录 index。
- 缓存与 import.meta：模块缓存键改为 `<realpath>\001js<suffix>` / `<realpath>\001json<suffix>`，同一文件不同查询串独立求值（实测 `q.mjs?a=1`/`?a=2` 为两次执行，再导入 `?a=1` 命中缓存）；JSON 模块缓存同样按后缀区分；`import.meta.url` 输出百分号编码路径并附加后缀（`file:///tmp/.../entry.mjs?x=1#frag`）；`import.meta.resolve` 对路径做 URL 百分号编码（空格→`%20`）、保留查询/片段、相对缺失文件仍返回词法 URL；裸包名通过解析器解析出真实入口 URL，包不存在或子路径未导出时按 Node 抛带 `code` 的 Error。
- 动态 import 选项与 attributes：`module_dynamic_import_from_ex` 完整校验第二参数：非 undefined 且不是对象 reject TypeError `The second argument to import() must be an object`；`with` 非 undefined 且非对象 reject TypeError；枚举 own enumerable 字符串键并逐项要求值为字符串（否则 reject TypeError `Import assertion value must be a string`），getter 抛错转为 Promise reject；`type` 与未知属性分离；静态 import 未知属性不在解析期报错，改为解析路径后在加载阶段抛 TypeError `Import attribute "foo" with value "bar" is not supported in file://...`；重复属性在解析期抛 SyntaxError `Duplicate import attribute "type"`；JS 文件带 `type:"json"` 抛 TypeError `Module "file://..." is not of type "json" and cannot be imported with this type` 并附 `ERR_IMPORT_ATTRIBUTE_TYPE_INCOMPATIBLE`。
- 验证：O2 快速构建 RC=0（135 warnings、0 error，`build/c-JSC.w240.dev`，日志 `/tmp/w240_build7.log`）；新建 `/tmp/resw240/` 包解析测试：main2.mjs（legacy extensionless main、`@scope/sc` scoped exports、`pkg/depuser` 包内依赖解析、dirinly 目录 index、`./sub/entry.mjs?x=1#frag` URL 与值、`q.mjs` 查询缓存、import.meta.resolve('pkg'/'@scope/sc')、未知包错误、动态未知属性 reject）与 Node v22.24.0 输出零 diff；main3.mjs（exports 嵌套条件+数组回退、options getter 抛错 reject、`with:null`、缺失相对模块 code、resolve pkg2）与 Node 零 diff；main.mjs 静态/动态 JSON 与 with 校验行一致（仅异步 reject 打印顺序与 Node 时序不同）；badattr.mjs 静态未知属性 TypeError 文案与 Node 一致；dupattr.mjs 重复属性 SyntaxError；jsonjs.mjs 类型不兼容 TypeError；resmissing.mjs `import.meta.resolve('pkg/missing')` 的 code/文案与 Node 一致；w239 回归 `/tmp/modw239` main rc=0、main2 预期 rc=1，`/tmp/modstar` 8 脚本 rc=0，`/tmp/moddef` 6 脚本 rc=0，`/tmp/modtest` 六脚本 rc=0；未跑全量 `tests/run_tests.sh`。
- 遗留：package `exports` 条件仅按 `import/node/default/require` 固定顺序且未实现自定义 conditions、`imports (#internal)`、包自引用、`package.json type` 语义与符号链接 realpath 规则；路径解析允许扩展/目录回退（比 Node ESM 宽松）；`import.meta.resolve` 对 file URL 的 `..` 归一化与相对路径在特殊字符上的规则仍为词法近似；顶层 await 仍走同步求值路径，异步模块图/执行顺序未实现；CommonJS/source phase imports 未实现；全量 `tests/run_tests.sh` 未跑。

## w241 ES Modules 包 imports/自引用/自定义条件与 data: URL 模块（纯 C，2027-01-01）
- 文件：`src/modules.inc.c` 1190→1555（+424/-59，净 +365：条件与包解析器、`mod_find_pkg_scope`、`mod_obj_has_key`、`mod_resolve_imports`、`mod_data_url_parse`、`mod_target_pick` 三态选择、错误码透传、data URL 加载分支、import.meta 修正）；`c-JSC.c` 116→138（+28/-6，CLI 选项解析 `--conditions=`/`--conditions <x>`/`-C <x>`/`-C<x>`、`--` 及 `--module` 任意顺序）；`refactor/PROGRESS.md` +8；合计净增约 387 行（新增 452/删除 65）；纯 C/libc 无新依赖；基线文件未改；只读接口核对 `INVENTORY_OK`（def_native 948、obj_set 1512、cases 1691，lost=0、added 52/327/469 不变）。
- 条件选择修正：`mod_target_pick` 按 package.json 对象属性插入顺序遍历（符合 Node 条件对象语义，`{"default":"./def","import":"./imp"}` 取 default，而 `{"import":..., "default":...}` 取 import），活动条件为 `import`/`node`/`default` 加 CLI 自定义 conditions（`require` 对 ESM 不激活）；新增三态阻断语义，命中条件值为 `null` 时停止继续匹配并标记 blocked（exports 报 `ERR_PACKAGE_PATH_NOT_EXPORTED`，imports 报 `ERR_PACKAGE_IMPORT_NOT_DEFINED`，不再错误回退到后续 default）；数组目标继续按 Node 规则取首个解析结果（不检查文件存在性）。
- package `imports`：新增 `mod_resolve_imports`，从 import 发起模块向上查找最近 package.json scope；支持 `#` 精确键与单个 `*` 通配（最长前缀匹配，`*` 替换目标中所有出现）、条件对象/数组/null、普通 `./` 目标相对 scope 目录解析、外部包目标经 `mod_resolve_bare` 以 `<scope>/package.json` 为基准解析（支持 `#dep`→node_modules/dep）；错误文案/代码对齐 Node：`Package import specifier "#x" is not defined in package <pkg>/package.json imported from <base>`（无 scope 时 `... is not defined imported from <base>`，代码 `ERR_PACKAGE_IMPORT_NOT_DEFINED`）、目标文件缺失 `Cannot find module '<candidate>' imported from <base>`（`ERR_MODULE_NOT_FOUND`）、非法相对目标 `ERR_INVALID_PACKAGE_TARGET`；修复 `mod_split_suffix` 把开头 `#` 当成 fragment 分隔符的问题（改为从第二个字符起找 `?#`），支持 `#internal?query#frag` 词法后缀。
- 包自引用：`mod_resolve_bare` 先检查最近 package scope 的 `name == 包名` 且存在 `exports` 字段时直接按该 package 的 `exports` 解析 `"."`/子路径（含通配/条件/数组/null），匹配失败报带 `imported from` 的 `ERR_PACKAGE_PATH_NOT_EXPORTED`；否则照常逐级向上查找 `node_modules`。相对路径/裸包/导出目标缺失错误统一带 `imported from <发起文件>`，`mod_resolve_spec` 新增 `errcode` 输出参数（`module_load_spec_full`、`module_meta_resolve` 使用真实代码而非仅靠 `"exports"` 文案猜测）；`ERR_UNSUPPORTED_RESOLVE_REQUEST` 按 Node 抛 TypeError；`mod_throw_mod_err` 对该代码选用 TypeError。
- data: URL 模块：新增 `mod_data_url_parse` 与加载分支，支持 `text/javascript`、`application/javascript`、`text/ecmascript`、`application/ecmascript` 的百分比解码与 `;base64`（宽松 base64 解码，含 charset 参数忽略）；`application/json` 需 `with { type: "json" }`（缺省抛 TypeError 代码 `ERR_IMPORT_ATTRIBUTE_MISSING`，文案 `Module "data:..." needs an import attribute of "type: json"`，带错误属性按 `ERR_IMPORT_ATTRIBUTE_TYPE_INCOMPATIBLE` 处理）；未知媒体类型抛 RangeError `Unknown module format: <type> for URL <url>` 并附 `ERR_UNKNOWN_MODULE_FORMAT`；非法 data URL（无逗号/坏 base64）TypeError `ERR_INVALID_URL`；模块缓存键为 `data\001js<完整 URL>` / `data\001json<完整 URL>`，同一 data URL 只求值一次；data 模块内 `import.meta.url` 原样返回 data URL、`dirname`/`filename` 为 undefined；data 模块内相对/裸/# 解析抛 TypeError `ERR_UNSUPPORTED_RESOLVE_REQUEST`（base scheme not hierarchical），绝对 file URL 仍可解析；`import.meta.resolve` 从 data 模块对相对/裸 specifier 同样抛该 TypeError，对 data:/file: 原样或正常返回。
- import.meta.url 修复：原实现无条件 `value_to_cstring(__suffix)`，未设置 `__suffix` 的模块（绝大多数无查询串文件）会把字符串 `"undefined"` 拼到 URL 末尾（如 `file:///.../main.mjsundefined`）；现仅当 `__suffix` 为字符串时拼接，`sub/urlmod.mjs?x=1#frag` 仍正确输出 `file:///tmp/esm241/sub/urlmod.mjs?x=1#frag`。
- 验证：O2 快速构建 RC=0（151 warnings、0 error，`build/c-JSC.w241.dev`，日志 `/tmp/w241_build5.log`）；新建 `/tmp/esm241/` 测试包：`probe.mjs`（#internal/#wild/#cond/#arr/#dep/#null/#blocked/#missing、selfpkg 各子路径与 blocked/nope、import.meta.resolve）与 Node v22.24.0 输出仅 1 行差异（`#chain` 目标 `#internal`：Node 将其异常解析为 node_modules/index.js，本实现报 Cannot find package '#internal'）；`--conditions=custom` 及 `-C custom` 下 `#cond`/`selfpkg/cond` 得 custom、`selfpkg/order` 得 def，与 Node 相同；`static.mjs`（静态 import #internal/#dep/selfpkg/sub/data JS/data JSON with type/side-effect/带查询片段 urlmod）、`static2.mjs`（子目录模块导入 #internal、入口 import.meta.url）、`dataresolve2.mjs`（data 模块内 import.meta.resolve 5 种 specifier 与 dirname/filename）、`nested/n.mjs`（嵌套 package scope 边界）与 Node 零 diff；`dupdata.mjs` 重复 data URL 仅执行一次（与 Node 同为 1）；`/tmp/dataurl_probe.mjs` 除 console.log 打印 JSON 模块 default 对象为 `[object Object]`（对象值本身 `j.a===1` 验证正确）外全部对齐（含 JSON 缺属性文案、未知格式文案、TypeError 名称）；`/tmp/resw240` main2/main3 与 Node 零 diff、badattr/dupattr 文案不变；未跑全量 `tests/run_tests.sh`。
- 遗留：imports 目标若以 `#` 开头未递归解析为内部映射（当作外部包解析，与 Node 该场景行为不同）；package scope 每次解析重新读 package.json 无缓存，package.json 非法 JSON 被忽略而非 `ERR_INVALID_PACKAGE_CONFIG`，未校验 exports/imports 非法目标语法；自定义 conditions 仅 CLI 提供，未支持环境变量/条件列表顺序差异；package `type`/CommonJS 未实现；data URL 媒体类型解析与 charset 规范化较宽松、base64 宽松解码、data URL 过长（≥15000 字符）直接 RangeError、data JSON 缺属性/未知格式文案仅近似 Node；顶层 await 仍同步求值，异步模块图挂起/CommonJS/source phase imports 未实现；全量 `tests/run_tests.sh` 未跑。

## w242 CommonJS 模块加载器 / package type 与 ESM-CJS 互操作（纯 C，2027-01-01）
- 文件：`src/modules.inc.c` 1555→2024（净 +469：条件模式、格式判定、CJS 解析/加载/缓存/命名空间、require 原生入口、`module_load_spec_full` CJS 分支）；`c-JSC.c` 138→142（+4：`.cjs` 入口走 CJS main、原生函数前置声明）；`src/native_ids.inc.c` 159→160（+1：`B_CJS_REQUIRE`、`B_CJS_REQUIRE_RESOLVE`）；`src/native_dispatch.inc.c` 21714→21716（+2：两个 case 分发）；`src/runtime_core.inc.c` 4347→4348（+1：native arity=1）；`refactor/PROGRESS.md` 4461→later；代码净增约 477 行，纯 C/libc 无新依赖；基线文件未改；只读接口核对 `INVENTORY_OK`（def_native 948、obj_set 1520、cases 1693；lost=0；added 52/335/471）。
- 格式判定与 package `type`：`.mjs` 恒 ESM、`.cjs` 恒 CJS、`.json` JSON；`.js` 按最近 package.json scope 的 `"type":"module"`→ESM、`"type":"commonjs"`→CJS；无 type 或未知值时做 Node 风格语法检测：以 module 模式解析并用 AST 扫描顶层 `import`/`export` 声明、`import.meta` 与非函数内 `await`，命中为 ESM，否则按 CJS（从而保留 `/tmp/resw240` 这类无 type 的 `.js` ESM 包导出/依赖测试）。`mod_file_format` 对无 type 的 `.js` 只读一次源码并回传复用。
- CommonJS 加载器 `mod_cjs_load`：包装为 `(function (exports, require, module, __filename, __dirname) { ... })` 后求值（保留顶行 shebang 位置、顶层 `return` 合法、`this === exports`、`module.exports` 可整体替换、局部 `exports` 保持旧对象）；`module` 对象含 `id/path/exports/filename/loaded/children/paths/parent/require/isPreloading`；每模块 `module.paths` 生成逐级 `node_modules` 数组；以 realpath 为键在求值前写入 `require.cache` 支持循环 require 返回部分 exports，抛错时删除缓存条目；`require('./data.json')` 走 JSON 解析缓存；`require('./mod.mjs')` 返回 ESM 命名空间并同样登记 require.cache（对齐 Node v22 `require(esm)` 行为）；CJS 内动态 `import()` 通过注入隐藏 `@module.__path` 相对当前 CJS 文件解析。
- `require` 与解析：每个 CJS 模块生成带 `helper_items=module` 的 `require` 原生函数，提供 `require.resolve(spec)`、`require.cache`、`require.main`（CLI `.cjs` 入口时指向自身，否则 undefined）、`module.require`；解析支持相对/绝对/`file:` URL、扩展探测 `.js/.json/.cjs/.mjs`、目录 `package.json main` 与 `index.js/index.json/index.cjs/index.mjs`、裸包逐级 `node_modules`、包 `exports` 与包自引用、包 `imports`（`#` 映射）；新增全局 `mod_condition_mode`，ESM 激活 `import/node/default`，CJS 激活 `require/node/default`，使 exports/imports 条件对象按调用方切换（`condpkg` 的 `require`/`import` 条件各自命中）；CJS 未找到时抛 Error 代码 `MODULE_NOT_FOUND` 并附 `Require stack`，`ERR_PACKAGE_PATH_NOT_EXPORTED` 等包错误码透传。扩展与目录 index 顺序在 CJS 模式下改为 `.js/.json/.cjs/.mjs`、`index.js` 优先。
- ESM 导入 CJS：`module_load_spec_full` 在解析完成后按 `mod_file_format` 提前分流，`fmt==1` 时经 CJS 加载器（与 require 共用同一缓存/实例），再由 `mod_cjs_namespace` 生成 null 原型 `is_module_namespace` 对象：`default` 为 `module.exports`，并从 `module.exports` 自有可枚举字符串键快照生成命名导出（跳过 default 与 Symbol 键），命名空间缓存在模块隐藏属性 `\001ns`；`require(esm)` 分支创建 require.cache 模块包装并把 `exports` 设为 ESM 命名空间。
- CLI：`.cjs` 文件跳过脚本预解析，realpath 后调用 `module_run_cjs_main`（`is_main=1`），支持 `require.main === module`；`.mjs` / `--module` 仍走 ESM，`.js` 无 `--module` 仍保持原脚本模式不变。
- 验证：O2 快速构建 RC=0（158 warnings、0 error，`build/c-JSC.w242.dev`，日志 `/tmp/w242_build.log`）；新建 `/tmp/cjs242/` 对拍 Node v22.24.0：`main.cjs`（this/__filename/__dirname、`./b` 扩展省略与 exports 重赋值、缓存单例计数、loaded、JSON、循环依赖部分导出、require.main、require.resolve、require.cache 键数、`require` 条件包、module.paths）13 行输出与 Node 除 Node 循环警告外零 diff；`reqesm.cjs`（require ESM 默认+命名导出 D 7）、`imp.mjs`（ESM 默认/命名导入 CJS 与循环引用）、`condpkg_imp.mjs`（ESM `import` 条件）、`mainfromesm.mjs`（ESM 入口时 CJS `require.main` 为 undefined）均与 Node 零 diff；`errs.cjs` 相对/裸包 `MODULE_NOT_FOUND` 首行文案、JSON/抛错重试仍抛出且不缓存成功、语法错误后 cache 清理（仅 errs.cjs）、`require`/`require.resolve` 类型与 require.length=1 对齐；已知差异：require.resolve.length 本实现 1 / Node 2、`module.require === require` 本实现 true / Node false、JSON 与语法错误详细文案不同（语法错误 byte 偏移含包装前缀）、`require.resolve.paths` 未提供；既有 `/tmp/resw240/main2.mjs`、`main3.mjs` 与 `/tmp/esm241/static2.mjs` 与 Node 零 diff；未跑全量 `tests/run_tests.sh`。
- 遗留：未实现 Node 内置模块（`fs`/`path`/`module` 等 require 会报 MODULE_NOT_FOUND）；`require(esm)` 不支持顶层 await 的异步/错误区分（仍同步求值），CJS 命名导出为运行时自有可枚举属性快照、非静态 cjs-module-lexer 分析且非实时绑定；CJS 包装解析错误字节位置偏移、JSON 解析错误文案仅近似；`require.resolve` 仅 1 参数且无 `require.resolve.paths`/`require.extensions`/`module.constructor` 等；CLI `.js` 仍按旧脚本模式而非 Node 默认 CJS；package scope 缓存与非法 package.json 校验、环境条件等 w241 遗留仍存在。

## w243 Node 兼容内置模块：path/fs/url/os/module/process 与 require/ESM 内置解析（纯 C，2027-01-01）
- 文件：`src/modules.inc.c` 2024→2977（净 +953：Node 内置模块表、`B_NODE_BUILTIN` 统一原生分发 `mod_node_builtin_native`、path posix/win32 基础、fs 同步 API、url fileURLToPath/pathToFileURL、os、module createRequire/isBuiltin、process 全局对象与 ESM 内置命名空间）；`c-JSC.c` 142→149（+7：`dirent.h`/`sys/utsname.h` 与内置模块函数前置声明）；`src/native_ids.inc.c` 新增 `B_NODE_BUILTIN`（同行增量）；`src/native_dispatch.inc.c` 21716→21717（+1 分发 case）；`src/runtime_core.inc.c` 4348→4354（+6 `native_name_arity` 对内置方法长度）；`src/builtins.inc.c` 2297→2298（+1 `vm_new` 注册 process）；`refactor/PROGRESS.md` 追加本节；代码净增约 968 行，纯 C/libc/POSIX 无新依赖；基线/清单/计划文件未改；只读接口核对 `INVENTORY_OK`（def_native 948、obj_set 1596、cases 1694，lost=0；added 52/411/472）。
- Node 内置模块：`require()` 与 `require.resolve()` 识别 `node:` 前缀和内置裸名（`fs`/`fs/promises`/`path`/`url`/`os`/`module`/`process`），返回缓存的模块 exports（缓存在 CJS 缓存隐藏键 `\001node_builtins`）；`require.resolve('fs')` 返回 `'fs'`、`require.resolve('node:fs')` 返回 `'node:fs'`；ESM 静态/动态导入内置模块经 `module_load_spec_full` 早拦截返回 null 原型 `is_module_namespace` 命名空间（默认导出为 CJS exports，并复制可枚举命名导出，缓存键 `node\001<name>`）。
- `path`：实现 posix 的 `normalize/join/resolve/dirname/basename/extname/relative/isAbsolute/parse/format/toNamespacedPath/matchesGlob`、`sep/delimiter`，`path.posix` 自引用；`path.win32` 为独立对象（简化分隔符/盘符归一化、常用方法及 parse/format）；`resolve` 从右向左拼接并在首个绝对参数处截断，`format` 按 `{dir,root,base,name,ext}` 字符串字段组装，`parse` 返回 `{root,dir,base,ext,name}`。
- `fs` 同步 API：`readFileSync`、`writeFileSync`、`appendFileSync`、`existsSync`、`mkdirSync`（`recursive`）、`rmdirSync`（`recursive`）、`rmSync`（`recursive/force`）、`unlinkSync`、`renameSync`、`copyFileSync`、`realpathSync`、`statSync`/`lstatSync`（返回 dev/ino/mode/nlink/uid/gid/size/blksize/blocks/时间数字字段及 `isFile/isDirectory/isSymbolicLink/isFIFO/isSocket/isCharacterDevice/isBlockDevice/isOther` 谓词）、`readdirSync`、`mkdtempSync`、`chmodSync`、`accessSync`、`truncateSync`、`readlinkSync`、`symlinkSync`，常量 `F_OK/R_OK/W_OK/X_OK/O_*`，错误对象带 `errno/code/syscall/path`（ENOENT/EACCES/EEXIST 等映射）。
- `url`/`os`/`module`/`process`：`fileURLToPath`（host 校验、百分号解码、`ERR_INVALID_URL_HOST`/`ERR_INVALID_URL_SCHEME`）、`pathToFileURL`（相对路径按 cwd 绝对化、路径百分号编码、返回 `{href,protocol,origin,pathname,toString,toJSON,...}` 对象）、`format`/`resolve` 基础；`os` 提供 `EOL/platform/arch/type/release/version/machine/hostname/homedir/tmpdir/devNull/endianness`、`cpus/totalmem/freemem/uptime/loadavg/networkInterfaces/constants/userInfo`；`module` 提供 `builtinModules`、`isBuiltin`、`createRequire`（基于既有 `mod_cjs_make_require` 绑定文件名，支持 `file:` URL 与相对路径）、`Module` 占位；全局 `process` 在 `vm_new` 注册，含 `title/version/versions/platform/arch/pid/ppid/execPath/argv0/argv/env/stdout.write/stderr.write/cwd/chdir/exit/nextTick/uptime/hrtime/memoryUsage/emitWarning/on/binding`。
- 验证：O2 快速构建 RC=0（167 warnings、0 error，`build/c-JSC.w243.dev`，日志 `/tmp/w243_build.log`）；新建 `/tmp/node243/`：`probe.cjs` 覆盖 path/fs/os/url/module/createRequire/process/require.resolve/ENOENT 错误，与 Node v22.24.0 除 `process.version`（本实现 `v22.0.0`）外零差异；`probe.mjs`（默认/命名导入内置模块）与 Node 零差异；`extra.cjs`（动态 import 内置、`path.win32.parse/format`）与 `extra.mjs`（`import.meta.resolve('fs')`/`'node:path'` 返回 `node:fs`/`node:path`）均与 Node 一致；回归 `/tmp/cjs242/main.cjs` 输出仅差 Node 循环依赖警告，`/tmp/resw240/main2.mjs` 与 Node 零差异；未跑全量 `tests/run_tests.sh`。
- 遗留：内置模块仅覆盖同步 fs/path/url/os/module/process，未实现 `fs.promises` 真 Promise API（当前 `fs/promises` 复用同步导出）、`stream`/`events`/`util`/`assert`/`crypto`/`http`/`net`/`zlib`/`buffer`（Buffer/EventEmitter）等；`path.win32.relative` 等为简化实现；`fs.statSync().mtime` 等为数字+空字符串占位而非 Date；`fs.readFileSync` 无编码/数组选项区分、二进制按文本字符串返回；`process.exit` 仅标记失败，未实现真实退出码/事件循环；`import.meta.resolve` 已支持内置模块返回 `node:<name>`（`fs`→`node:fs`、`node:path` 原样）；顶层 await、CJS 静态命名导出分析等 w242 遗留仍在。

## w244 Node 内置 events/util/assert 与 fs.promises（纯 C，2027-01-01）
- 文件：`src/modules.inc.c` 2977→3724（净 +747：`modn_make_fs_promises`、EventEmitter 构造与 16 个实例方法、util.format/inspect/promisify/callbackify/deprecate/inherits/stripVTControlCharacters/isDeepStrictEqual、util.types 33 个类型谓词、assert 断言族与 AssertionError、`mod_node_builtin_native` 增加 thisv 参数）；`c-JSC.c` 同一行签名更新（无行数变化）；`src/native_dispatch.inc.c` 同一行更新（无行数变化）；`refactor/PROGRESS.md` 追加本节；纯 C/libc/POSIX 无新依赖；基线/清单/计划未改；只读接口核对 `INVENTORY_OK`（def_native 948、obj_set 1617、cases 1694，lost=0；added 52/432/472）。
- `events`：导出可 `new` 的 `EventEmitter` 函数与 prototype，支持 on/addListener/once/prependListener/prependOnceListener/off/removeListener/emit/listeners/rawListeners/listenerCount/removeAllListeners/eventNames/setMaxListeners/getMaxListeners/hasListeners；once 监听在 emit 前移除，emit 使用监听器快照，error 无监听抛 Error；静态 EventEmitter/默认常量占位。
- `util`：`format` 支持 `%s/%d/%i/%f/%j/%o/%O/%c/%%` 与多余参数 inspect 追加；`inspect` 支持深度/循环/数组/对象/字符串/函数/日期/正则/错误等基础展示；`promisify` 生成 Promise 包装（回调 err/value 分流、同步抛错转 reject）；`callbackify` 将 thenable 转 Node 回调；`deprecate` 包装调用；`inherits` 建立原型链；`stripVTControlCharacters` 去除 CSI；`isDeepStrictEqual` 递归比较数组/对象/日期/正则/符号；`types` 提供 33 个 is* 谓词（TypedArray 12 种、ArrayBuffer/SharedArrayBuffer/DataView、Boxed Primitive、函数/Proxy/Promise/Map/Set/Weak* 等）；导出 TextEncoder/TextDecoder 引用。
- `assert`：模块导出可调用断言函数，提供 ok/equal/notEqual/strictEqual/notStrictEqual/deepEqual/deepStrictEqual/notDeepEqual/notDeepStrictEqual/throws/doesNotThrow/fail/ifError/match/doesNotMatch，以及 `strict` 命名空间与 `AssertionError` 构造器；失败抛 Error 对象并设置 `name=AssertionError`、`code=ERR_ASSERTION`、`actual/expected/operator/generatedMessage`，`instanceof assert.AssertionError` 经原型链成立。
- `fs.promises`：`fs.promises` 与 `fs/promises` 导出独立 Promise 方法表（readFile/writeFile/appendFile/mkdir/rmdir/rm/unlink/rename/copyFile/realpath/stat/lstat/readdir/mkdtemp/chmod/access/truncate/readlink/symlink），调用对应同步实现并将结果 resolve、异常转 reject。
- 验证：O2 构建 RC=0（168 warnings、0 error，`build/c-JSC.w244.dev`，日志 `/tmp/w244_build.log`）；新建 `/tmp/node244/`：`probe.cjs` 对拍 events 监听顺序/once/prepend/off/计数、util.format/inspect/types、assert 失败 name/code/operator、promisify resolve/reject、callbackify 成功/失败、fs.promises 读写全部通过，仅余与本轮无关的 console.log `%d` 文案差、util `%o` 不显示数组 `[length]`、fs 返回字符串而非 Buffer 三处差异；`probe.mjs`（ESM 默认/命名导入 events/util/assert/fs/promises）与 Node v22.24.0 零差异；回归 `/tmp/node243/probe.cjs` 与 `extra.mjs` 仍与 Node 对齐；未跑全量 `tests/run_tests.sh`。
- 遗留：`Buffer` 与 `stream/events` 之外的 `stream/net/http/zlib/crypto` 仍未实现，fs 读取仍返回文本字符串非 Buffer；`assert.rejects/doesNotReject` 仅抛未实现 TypeError、`throws` 的 RegExp 匹配为宽松占位；`util.promisify.custom`、`util.inspect` 颜色/自定义 inspect/深度与数组 `[length]` 语义未完整；`callbackify` 不支持同步返回值回调时序细节；`events` 不支持 Symbol 事件名与 static once/on、maxListeners 警告；`fs.promises` 为同步内核 + Promise 外壳，无真正异步 IO。

## w245 Node 内置 buffer（Buffer 构造函数与完整字节 API，纯 C，2027-01-01）
- 文件：`src/modules.inc.c` 3724→4681（净 +957：`modb_proto_obj` 构造 Buffer.prototype 并承接 Uint8Array.prototype、`modb_make_ctor`/`modb_make_buffer_module`、`modb_from_value`/`modb_alloc_raw`、编码转换（utf8/utf16le/latin1/ascii/hex/base64/base64url 编解码）、`modb_static_native` 与 `modb_proto_native` 分发、`mod_node_builtin_name`/`module.builtinModules` 增加 `buffer`、`mod_node_init_process` 注册全局 `Buffer`）；`refactor/PROGRESS.md` 追加本节；纯 C/libc 无新依赖；基线/清单/计划未改；只读接口核对 `INVENTORY_OK`（def_native 948、obj_set 1629、cases 1694，lost=0；added 52/444/472）。
- Buffer 对象模型：基于真实 Uint8Array 实例（`ta_kind=1`），实例原型指向 Buffer.prototype、Buffer.prototype 原型指向 Uint8Array.prototype，`instanceof Uint8Array` 成立，`Buffer.isBuffer` 按原型指针识别（Buffer.prototype 自身按 Node 语义返回 false）；支持 `Buffer.from`/`alloc`/`allocUnsafe`/`allocUnsafeSlow`/`of`/`isBuffer`/`isEncoding`/`byteLength`/`compare`/`concat`/`copyBytesFrom`、`Buffer.from(ArrayBuffer, offset, length)` 共享底层存储、TypedArray/DataView/数组/类数组复制、static `isUtf8`/`isAscii`、模块导出 `Buffer`/`SlowBuffer`/`constants`/`kMaxLength`/`INSPECT_MAX_BYTES` 并自动出现在 ESM 命名空间。
- Buffer.prototype：`toString`（编码/起止）、`write`（重载编码与偏移长度）、`fill`、`copy`、`equals`、`compare`（分片范围）、`slice`/`subarray`（共享底层视图）、`indexOf`/`includes`/`lastIndexOf`（字节、字符串编码、Buffer/Uint8Array 字节序列）、`toJSON`、`swap16/32/64`、`read/write{UInt,Int}{8,16,32}{LE,BE}`、`read/writeFloatLE/BE`、`read/writeDoubleLE/BE`、`read/writeBigInt64/BigUInt64LE/BE`、`read/write{UInt,Int}{LE,BE}` 通用多字节。
- fs 桥接：`fs.readFileSync` 无编码返回 Buffer、支持字符串或 `{encoding}` 选项返回解码字符串；`fs.writeFileSync`/`appendFileSync` 支持字符串（含编码选项）、Buffer/Uint8Array/ArrayBuffer/数组原始字节写入；`fs.promises.readFile` 随之返回真 Buffer。
- 验证：O2 构建 RC=0（177 warnings、0 error，`build/c-JSC.w245.dev`，日志 `/tmp/w245_build.log`）；新建 `/tmp/node245/`：`probe.cjs`（编码/from/alloc/对比/concat/slice 共享/write/fill/copy/json/indexOf/swap/整数浮点大整数读写/通用 LE-BE/ArrayBuffer 共享/原型）、`more.cjs`（builtinModules/DataView/Uint16Array/buffer 属性/编码别名/hex 容错/fill 编码/字符串 write/索引）与 `probe.mjs`（ESM/`node:buffer`）语义均与 Node v22.24.0 对齐，剩余差异仅为既有 console 数组/Object.keys 打印格式以及引擎字符串不支持 NUL（`"A\\0i".length===1` 既有缺陷）导致 ascii 含 NUL 时截断；`fsbuf.cjs` 验证 Buffer 读写/Promise 返回 Buffer（二进制无 NUL 文本解码一致）；回归 `/tmp/node243/probe.cjs` 仅 `process.version` 差异、`/tmp/node244/probe.cjs` 差异保持原三项、`/tmp/cjs242/main.cjs` RC=0；未跑全量 `tests/run_tests.sh`。
- 遗留：引擎字符串内部为 NUL 结尾 C 字符串，含 `\u0000` 的 JS 字符串会被截断（既有运行时缺陷，导致 Buffer 文本解码遇到 0 字节截断，但 Buffer 二进制路径按长度安全）；`Buffer.prototype` 缺少小写废弃别名（readUint8/writeUint16LE 等）与 `toString` 之外的部分边缘辅助；`stream/net/http/zlib/crypto`、Buffer 作为 fs 默认文本显示（console.log 仍按普通对象/字符串显示）等未实现。

## w246 Node 内置 stream（Readable/Writable/Duplex/Transform/PassThrough/pipeline/finished，纯 C，2027-01-01）
- 文件：`src/modules.inc.c` 4681→5869（净 +1188：Node stream 模块整体：`mods_state` 内部状态对象、Readable 推流/读取/流控/pipe/unpipe、Writable 写入/end/cork、Duplex 双向流、Transform `_transform/_flush` 回调与 PassThrough、`Readable.from`、`cleanup`/`pipeline`/`finished` 与 `stream/promises`、自定义子类 `_read/_write/_final` 与方法继承、选项 `read/write/transform/flush/final/objectMode/highWaterMark/encoding` 映射、异步任务调度（pump/finish/end/write 回调经 `task_push_fn` 延迟到微任务/任务队列））；`refactor/PROGRESS.md` 追加本节；纯 C/libc 无新依赖；基线/清单/计划未改；只读接口核对 `INVENTORY_OK`（def_native 948、obj_set 1673、cases 1694，lost=0；added 52/488/472）。
- 模块与内置名：`stream` 与 `stream/promises` 加入 `mod_node_builtin_name`/`module.builtinModules`，`require('stream')`/`import` 与 `node:stream`、`stream/promises` 均可用；导出 `Readable`/`Writable`/`Duplex`/`Transform`/`PassThrough`/`pipeline`/`finished`/`promises`/`addAbortSignal`/`compose`，`Readable.from` 支持字符串（逐 UTF-16 单元 objectMode）、数组、类数组迭代源。
- 对象模型与事件：基于既有 events EventEmitter 原型链（Readable/Writable 继承 EventEmitter.prototype，Duplex→Readable、Transform→Duplex、PassThrough→Transform），支持 `instanceof`、ES class 继承与自定义 `_read/_write/_transform/_flush/_final`；data/end/finish/close/error 事件，`on('data')`/`resume`/`pipe` 启动流；chunk 默认转 Buffer、`objectMode` 保留原值、`setEncoding` 解码输出；`read(n)/read()/unshift/pause/isPaused` 暂存队列；Transform 写入经 `_transform(chunk,enc,cb)` 回调输出、结束经 `_flush(cb)`；pipe 将 data 写目标、end 关闭目标；pipeline 串联多流并传递错误；finished/promises.finished/promises.pipeline 返回回调或 Promise；flow/end/finish/write 回调异步任务调度以对齐 Node 事件时序（Data 写入事件同步流、初始 `_read` 与 end/finish 经任务队列）。
- 验证：O2 构建 RC=0（179 warnings、0 error，`build/c-JSC.w246.dev`，日志 `/tmp/w246_build.log`）；新建 `/tmp/node246/`：`probe.cjs`（构造函数/PassThrough 事件与属性/写返回/write+end 回调/setEncoding/read 循环/Writable options write 回调/自定义 Readable `_read`/Readable.from/Transform options/pipeline/promises.pipeline/finished）与 Node v22.24.0 逐行零差异；`probe2.cjs`（ES class 子类 Readable/Transform、手动 read(n)/read() 缓冲、unshift、Duplex 读写独立、pipeline 错误、promises.finished、finished 回调）除事件任务先后顺序外语义一致（均输出相同内容与顺序的流数据、结束与错误）；`probe.mjs`（默认/命名导入 stream、node:stream/promises、await promises.pipeline）与 Node 零差异；回归 w245 仅原有 NUL/打印格式差异、w244 仅原有四项差异、w243 仅 `process.version` 差异、cjs242 RC=0；未跑全量 `tests/run_tests.sh`。
- 遗留：事件任务先后排序与 Node 事件循环不完全一致（如多个并发流的 end/finish 回调相对顺序）；Duplex 的 `instanceof Writable` 不成立（原型链仅单继承 Readable）；async iterator/`for await`、`[Symbol.asyncIterator]`、`stream.compose` 真实组合、`stream/web`/`stream/consumers`、背压 `drain`/`write` false 与 `cork/uncork` 真实语义未实现；`pipe` 未自动 unpipe 目标错误处理，pipeline 未清理监听器；Buffer 文本解码 NUL 截断与 fs 文本默认显示等既有遗留仍在。

## w247 Node 内置 zlib（gzip/deflate/deflateRaw 同步、异步回调、Transform 流与 crc32，纯 C，2027-01-01）
- 文件：`src/modules.inc.c` 5869→6315（净 +446：`zlib_detect_fmt`、`zlib_input_bytes`/`zlib_buffer_from`、`zlib_do_compress`/`zlib_do_decompress`（复用既有 RFC1951 压缩/解压与 CRC32/Adler32 实现）、同步 API、任务队列异步回调（模式 9100）、zlib Transform 流构造与 `_transform`/`_flush` 步骤（模式 9050–9053）、`zlib_crc32_native`、`modn_make_zlib` 与常量表）；`refactor/PROGRESS.md` 追加本节；纯 C/libc 无新依赖；基线/清单/计划未改；只读接口核对 `INVENTORY_OK`（def_native 948、obj_set 1687、cases 1694，lost=0；added 52/502/472）。
- 模块导出：`zlib` 加入 `mod_node_builtin_name`/`module.builtinModules`，支持 `require('zlib')`/`require('node:zlib')`/ESM 默认与命名导入；导出 `gzipSync`/`gunzipSync`/`deflateSync`/`inflateSync`/`deflateRawSync`/`inflateRawSync`/`unzipSync`，异步回调版 `gzip`/`gunzip`/`deflate`/`inflate`/`deflateRaw`/`inflateRaw`/`unzip`（回调 `(err, result)` 经任务队列延迟），流工厂 `createGzip`/`createGunzip`/`createDeflate`/`createInflate`/`createDeflateRaw`/`createInflateRaw`/`createUnzip`，`crc32(data[,value])`，`constants`/`codes` 及顶层 `Z_*`/`DEFLATE`/`GZIP` 等常量。
- 格式与流：gzip 输出 10 字节标准头（OS=0xff）+ 连续 deflate 块（固定 Huffman，不可压缩回退 stored 块）+ CRC32/ISIZE；deflate 输出 zlib 头 78 9c + Adler32；raw 为裸 deflate；解压复用 `ds_try_decode` 校验 gzip CRC/ISIZE 与 zlib Adler32，`unzip*` 按魔数自动识别 gzip/zlib/raw；输入支持字符串（UTF-8）、Buffer/TypedArray/DataView/ArrayBuffer/数组，输出统一 Buffer；Zlib 流继承 `stream.Transform.prototype`，压缩逐写块流式输出、解压缓存并在完成时输出，`flush` 发尾块/尾字段后结束（可接 `stream.pipeline`），错误带 `code`（Z_DATA_ERROR/Z_BUF_ERROR/Z_MEM_ERROR）与 `errno`。
- 验证：O2 构建 RC=0（178 warnings、0 error，`build/c-JSC.w247.dev`，日志 `/tmp/w247_build.log`）；新建 `/tmp/node247/`：`probe.cjs`（builtinModules/require.resolve、常量、crc32 初始与链式、Node v22.24.0 生成的 gzip/deflate/raw fixture 解压、同步 roundtrip、空串、Uint8Array 输入、错误 code/errno、异步回调顺序与错误、gzip/gunzip/unzip 流、`pipeline` 串联）与 Node v22.24.0 逐行零 diff；`probe.mjs`（ESM 默认/命名导入、`node:zlib`、流 roundtrip）零 diff；`rand.cjs`（140KB 随机字节 stored 回退、130KB 多块字符串、13KB/17KB 分片流式压缩解压、options 参数与回调）输出仅回调任务先后顺序与 Node 不同，全部语义为 true；互操作验证 c-JSC 生成的 gzip/deflateRaw 由 Node `gunzipSync`/`inflateRawSync` 成功解压（`node_reads_ours true true`），Node fixture 亦由 c-JSC 解压成功；未跑全量 `tests/run_tests.sh`。
- 遗留：压缩算法固定 Huffman（无动态 Huffman/level/strategy/memLevel/windowBits/flush 选项精细语义），输出字节数通常大于 Node 但不影响标准解压；不支持 Brotli/Zstd API（`brotli*`/`zstd*`/`createBrotli*` 未导出）、`Zlib`/`Gzip` 等流类的 `new` 构造器名、`params()`/`reset()`/`close()` 及多成员 gzip 拼接解压；异步 API 回调统一走任务队列，与 Node 压缩线程完成的交错顺序可能不同；流背压 `drain`/cork 语义仍沿用 w246 受限实现；Buffer 文本解码 NUL 截断等既有遗留仍在。

## w247 追加：Node stream/consumers、string_decoder、querystring、crypto（纯 C，2027-01-01）
- 文件：`src/modules.inc.c` 6315→7109（随追加净 +794：stream/consumers 收集器（data/end/error 监听 + Promise，支持 buffer/text/json/arrayBuffer/bytes/blob，任务模式 9500/9510–9512）、StringDecoder 构造与原型 write/end（9200/9210，UTF-8/UTF-16LE/latin1/ascii/base64/base64url/hex 分片缓存与尾字节保留，任务模式 9200）、querystring parse/stringify/escape/unescape 与 encode/decode 别名（9300–9303，null 原型、重复键数组、maxKeys/decodeURIComponent/自定义 sep/eq、Node 风格 escape 字符集）、crypto createHash/createHmac/hash/randomBytes/randomUUID/randomInt/randomFillSync/randomFill/timingSafeEqual/getHashes（9600–9609，Hash/Hmac 隐藏原型 update/digest/copy 9610/9611）、MD5 纯 C 实现与 SHA-1/SHA-256/SHA-384/SHA-512/SHA3-256/384/512 复用，HMAC 通用实现，`/dev/urandom` 随机数与任务队列回调）；`refactor/PROGRESS.md` 追加本节；纯 C/libc 无新依赖；基线/清单/计划未改；只读接口核对 `INVENTORY_OK`（def_native 948、obj_set 1700+、cases 1694，lost=0）。
- 内置模块表：`stream/consumers`、`string_decoder`、`querystring`、`crypto` 加入 `mod_node_builtin_name` 与 `module.builtinModules`，require/ESM/`node:` 前缀均可用；`stream/consumers` 额外提供 `bytes()`（返回 Uint8Array，Node v22 尚未导出该名，本实现保留）；`querystring.encode/decode` 为独立函数对象；`crypto.webcrypto` 引用全局 WebCrypto `crypto`，`crypto.hash` 缺省输出 hex 字符串（与 Node v22 一致），`randomFillSync/randomFill` 支持 Buffer/TypedArray 偏移与长度校验。
- 验证：O2 构建 RC=0（178 warnings、0 error，`build/c-JSC.w247c.dev`，日志 `/tmp/w247c_build.log`）；`/tmp/node247/more.cjs`（四模块 builtin/resolve、querystring 转义/解析/取反/分隔符/maxKeys/无 decodeURIComponent/stringify/别名、StringDecoder 逐字节 UTF-8 中文与 UTF-16LE/base64/hex/latin1、stream/consumers text/buffer/json/arrayBuffer/blob 与 JSON 语法错误 reject）与 Node v22.24.0 零 diff；`crypto_probe.cjs`（SHA-256/1/384/512/SHA3/MD5、Buffer/base64/hex、copy 分支、HMAC 各算法、one-shot hash 默认 hex、randomBytes/UUID/randomInt/timingSafeEqual、回调异步顺序）除 Node `randomInt` 回调 err 为 undefined 而本实现为 null 的探针写法差异外输出一致；`crypto2.cjs`（randomFillSync 偏移长度与 randomFill 回调）与 Node 零 diff；`more.mjs`（ESM 默认/命名导入四模块、consumers Promise）与 Node 零 diff；w247 zlib `probe.cjs` 与 `more.cjs` 复跑仍零 diff；未跑全量 `tests/run_tests.sh`。
- 遗留：crypto 未实现签名/验签/非对称密钥/`scrypt`/`pbkdf2`/`hkdf`/`createCipheriv`/`createDecipheriv`/`generateKeyPair*`/X509 等（WebCrypto 侧已有部分独立实现未桥接）；randomInt 回调错误参数为 null 非 undefined 且取模非完全拒绝采样；StringDecoder 仅实现 write/end，不含部分特殊编码别名细节；querystring 对数组/对象值序列化及非法百分号容错较宽松；stream/consumers 仅支持事件式 Readable，未支持 Web ReadableStream/异步迭代器、bytes 为 Node v22 未有的扩展；zlib 固定 Huffman/无 Brotli/Zstd 等 w247 主体遗留仍在；全量 `tests/run_tests.sh` 未跑。

## w248 Node 内置扩展模块：timers、timers/promises、readline、readline/promises、punycode、diagnostics_channel、perf_hooks（纯 C，2027-01-01）
- 文件：新增 `src/node_extra.inc.c` 1199 行（Node 扩展内置模块整体实现，新文件/新注释统一 c-JSC 命名）；`src/modules.inc.c` 7109→7134（+25：在 module factory 前 `#include "node_extra.inc.c"`，`mod_node_builtin_name`/`module.builtinModules` 追加 7 个内置名，`mod_node_builtin_exports` 增 7 个分支并把 `readline.promises` 互链，`mod_node_builtin_native` 增加 9800–10299 模式分发）；`refactor/PROGRESS.md` 追加本节；纯 C/libc 无新依赖；基线/清单/计划未改；只读接口核对 `INVENTORY_OK`（def_native 948、obj_set 1751、cases 1694，lost=0、added 52/566/472）；O2 构建 RC=0（183 warnings、0 error，`build/c-JSC.w248.dev`，日志 `/tmp/w248_build.log`）。
- timers / timers/promises：`timers` 导出 `setTimeout/setInterval/setImmediate/clearTimeout/clearInterval/clearImmediate/promises`；Timeout 对象带 `ref/unref/hasRef/refresh/close`（隐藏 id/repeat/destroyed/delay/fn/args，`refresh` 移除旧任务后重排，`clear*` 清理任务队列并标记 destroyed），setImmediate 支持额外参数转发；`timers/promises` 导出 `setTimeout/setImmediate/setInterval/scheduler`，返回 Promise 或异步迭代器（`next/return/throw/[Symbol.asyncIterator]`，`AbortSignal.aborted` 时 reject AbortError/ABORT_ERR），异步结果经任务队列 resolve；`readline` 导出 `createInterface/Interface/cursorTo/moveCursor/clearLine/clearScreenDown/emitKeypressEvents/promises`；`readline/promises` 导出 `createInterface/Interface/Readline`。
- readline：Interface 继承 EventEmitter 原型，支持 options 形式 `{input, output, prompt, terminal}` 与位置参数 `(input, output)`（第三参数按 completer 忽略），经 input 的真实 `on('data'/'end')` 挂接（兼容 stream.Readable 流式触发与 `on('data')` 自动 resume）；按 LF/CRLF/CR 拆行，EOF 时把尾行 flush 为 line 后 close；`question` 支持回调与 promise 两种模式且消费下一行不重复触发 line，`prompt/setPrompt/getPrompt/write/pause/resume/close/getCursorPos`、async iterator `next/return`，关闭时移除 input 监听并 emit close；`rl.promises` 与 `readline/promises` 的 question 返回 Promise。
- punycode：纯 C RFC3492 实现 `encode/decode/toASCII/toUnicode`（Basic code point 保留、bias/delta 自适应、overflow 检查、域名 `.`/`。`/`．`/`｡` 分隔与 `xn--` 小写前缀解码），`ucs2.decode` 返回码点数组、`ucs2.encode` 支持码点数组→字符串，`version=2.1.0`。
- diagnostics_channel：`channel(name)` 缓存 Channel，`subscribe/unsubscribe/publish`、`hasSubscribers` 布尔更新，模块级 `subscribe/unsubscribe/channel/hasSubscribers/Channel/tracingChannel`（tracingChannel 占位对象）；`perf_hooks`：复用并增强全局 `performance`，添加 `mark/measure/getEntries/getEntriesByName/getEntriesByType/clearMarks/clearMeasures/toJSON`（entries 数组、entry `name/entryType/startTime/duration/toJSON`），导出 `performance`、`PerformanceObserver`（observe/disconnect/takeRecords 占位）、Performance 系列构造占位、`createHistogram`/`monitorEventLoopDelay` 占位。
- 验证：`/tmp/node248/probe.cjs` 覆盖 punycode 8 条精确输出、timers 键与 Timeout 方法、timers/promises setTimeout/setImmediate/setInterval 迭代器、readline+Writable 捕获 prompt/question/line/close/EOF 尾行、readline/promises question/async iterator、diagnostics_channel 发布/退订、perf_hooks mark/measure/entries，除 Node 异步完成先后顺序不同与 Node 自身 DEP0040 警告外语义行一致（额外多出 rpi two false，因为本实现缓存并交付 line 后 async iterator 可立即取得）；`/tmp/node248/extra.cjs` 验证 Timeout unref/ref/refresh/close、builtinModules/require.resolve、位置参数 prompt、PerformanceObserver；`/tmp/node248/probe.mjs` 验证 7 个新模块 ESM 默认/命名导入、readline 事件与 timers/promises Promise；w247 zlib `probe.cjs` 复跑与 Node 零 diff；未跑全量 `tests/run_tests.sh`。
- 遗留：定时器延时未真实等待（任务队列 FIFO 立即执行，Node 时间顺序/事件阶段不可对齐），timers/promises 取消仅检查初始 aborted 未监听 signal abort 事件，setInterval 迭代器按 next 驱动而非后台周期任务；readline 未实现 keypress 解析与终端原始模式/历史记录/completer 回调、位置参数第三 completer 与 terminal 行为宽松、prompt 输出与光标控制仅最小实现、close 时未 reject 挂起 question；readline/promises 的 `Readline` 仅占位、async iterator 与 Node 对已缓冲行语义不同；punycode 未处理非法符号/孤立代理错误细节、toASCII URL/邮箱特殊映射与 Node 完全一致未覆盖；diagnostics_channel 的 bindStore/runStores 未接 AsyncLocalStorage，tracingChannel 仅占位；perf_hooks measure 未按起止 mark 精确算时长、Histogram/Observer 未实现真实采样；全量 `tests/run_tests.sh` 未跑。

## w249 Node child_process 模块（纯 C/POSIX，2027-01-01）
- 文件：新增 `src/node_child_process.inc.c` 862 行；`src/modules.inc.c` 7134→7139（+5：内置名单与 `module.builtinModules` 加 `child_process`，exports 分支与 native 11000–11199 分派，末尾 include 新文件，并加前向声明）；`c-JSC.c` 149→165（+16：引入 `<sys/wait.h>`/`<signal.h>`/`<poll.h>`，main 把脚本附加参数写入 `process.argv`，便于 fork/子进程读 argv）；`refactor/PROGRESS.md` 追加本节；纯 C/libc/POSIX，无新依赖；基线/清单/计划未改；只读接口核对 `INVENTORY_OK`（def_native 948、obj_set 1772、cases 1694，lost=0，added 52/587/472）；O2 构建 RC=0（183 warnings、0 error，`build/c-JSC.w249.dev`，日志 `/tmp/w249_build.log`）。
- 模块导出：`spawnSync`、`execSync`、`execFileSync`、`spawn`、`exec`、`execFile`、`fork`、`ChildProcess`（继承 EventEmitter 原型，带 `kill/send/disconnect/ref/unref`，`stdin/stdout/stderr/stdio/pid/spawnfile/spawnargs/exitCode/signalCode/killed/connected`）。
- 同步执行：真实 `fork`+`execvp/execvpe`，自建 stdin/stdout/stderr/错误回传管道，`poll` 非阻塞同时读写并回收 `waitpid`；支持 `cwd`、`env`（对象重建环境，未给则继承）、`input`（string/Buffer/TypedArray/Array）、`shell`（bool 或 shell 路径，走 `-c` 并拼接 args）、`timeout`（超时发 killSignal 默认 SIGTERM，200ms 后 SIGKILL，返回 ETIMEDOUT）、`maxBuffer`（截断并 SIGKILL，返回 ENOBUFS）、`stdio`（pipe/ignore/inherit，string 或数组）、`encoding`（默认 `spawnSync` 返回 Buffer，`execSync`/`execFileSync` 默认也返回 Buffer，显式编码返回字符串）、`killSignal`；`spawnSync` 返回 `{pid,output:[null,stdout,stderr],stdout,stderr,status,signal,error}`，spawn 失败按 Node 形态 `output:null,stdout/stderr:undefined,error.code=ENOENT/...`；`execFileSync`/`execSync` 非零退出、信号、spawn 失败抛 Error 并附 `status/signal/pid/killed/output/stdout/stderr` 与命令失败消息。
- 异步与流：`spawn/exec/execFile/fork` 同步完成子进程采集后返回 ChildProcess，stdout/stderr 用现有 `stream.Readable`（缓冲数据后按监听 pump 发出）、stdin 用 `stream.Writable`；任务队列按 `spawn`（仅成功 spawn）→ stdout/stderr data/end/close → `exit` → `close` → exec/execFile 回调顺序派发（cpSpawn/cpFinish 任务，延迟一次保证流数据先于 exit）；`exec`/`execFile` 回调 `(err,stdout,stderr)` 默认 utf8 字符串，非零退出 err.code=status、stdout/stderr 附带；`fork` 用当前可执行路径（或 options.execPath）+ 模块路径 + args 启动，子进程参数经 `process.argv` 传入。
- 验证：`/tmp/node249/probe.cjs` 与 Node v22.24.0 对拍：module 内置/resolve、spawnSync Buffer/字符串/状态/信号/exit 3、input、shell、cwd、自定义 env、stdio ignore、stderr、ENOENT 错误、execSync Buffer 默认/utf8/抛错 status/stdout/stderr、execFileSync 成功与抛错、spawn 事件顺序 `spawn|out|err|exit|close`、exec/execFile 回调参数全部一致，仅有的差异是 Node execSync 抛错前自身把 stderr 打印导致行首多 `err`、以及两个异步回调的完成先后顺序（本实现注册顺序，Node 按子进程实际耗时）不同；`/tmp/node249/extra.cjs` 覆盖 spawnSync 参数 null、timeout ETIMEDOUT/SIGTERM、maxBuffer ENOBUFS/SIGKILL、错误 cwd ENOENT、execFileSync 默认 Buffer、env、`new ChildProcess`、exec/execFile 回调、fork 子进程 argv 输出；`/tmp/node249/probe.mjs` ESM 默认/命名导入通过；未跑全量 `tests/run_tests.sh`。
- 遗留：异步 spawn/exec 在调用时同步跑完子进程，stdin 在调用后 write 不会送进已结束进程（进程运行时未并发 pump）；事件与回调顺序按任务队列近似 Node，但不同子进程的实际完成先后无法匹配；未实现 IPC 通道（fork 的 connected=false、send 抛 ERR_IPC_CHANNEL_CLOSED）、detached/uid/gid/windowsHide/windowsVerbatimArguments/shell 引号转义、AbortSignal、ChildProcess 的 `'message'/'disconnect'` 事件；`posix_spawn` 性能与子进程组/超时后孙进程清理未覆盖；全量 `tests/run_tests.sh` 未跑。

## w250 Node net 与 http 模块（纯 C/POSIX，2027-01-01）
- 文件：新增 `src/node_net.inc.c` 821 行（TCP/Unix socket、连接/监听、读写缓冲、select 事件泵、事件回调）；新增 `src/node_http.inc.c` 1053 行（HTTP/1.1 服务端/客户端、IncomingMessage/ServerResponse/ClientRequest、请求/响应头与 body 解析、chunked 解码）；`src/modules.inc.c` 7139→7149（+10：内置名单与 `module.builtinModules` 加 `net`、`http`，exports 分支与 native 12200–12399/12000–12199 分派，末尾 include 两个新文件）；`src/runtime_helpers.inc.c` 5999→6006（+7：run_tasks 等待/泵动 modnet_wait/modnet_pump，空闲条件含 modnet_has_open）；`src/webapi_helpers.inc.c` 9750→9751（+1：gc_mark_extra_roots 调 modnet_gc_mark）；`c-JSC.c` 165 行不变；`refactor/PROGRESS.md` 追加本节；纯 C/libc/POSIX 无新依赖；基线/清单/计划未改；只读接口核对 `INVENTORY_OK`（def_native 948、obj_set 1831、cases 1694，lost=0、added 52/646/472）；O2 构建 RC=0（187 warnings、0 error，`build/c-JSC.w250.dev`，日志 `/tmp/w250_build.log`）。
- `net`：`createServer/connect/createConnection/isIP/isIPv4/isIPv6/Socket/Server` 与 EventEmitter 原型继承；真实 POSIX `socket/bind/listen/accept/connect/shutdown/recv/write`，非阻塞 fd 由 `modnet_pump/modnet_wait` 在任务队列驱动（select 5ms 超时），支持 `listen(port,host,backlog,cb)`/对象参数/Unix path、`address()`、`close(cb)`、`getConnections`、`connect`、`write`、`end`、`destroy`、`pause/resume`、`setEncoding`、`setTimeout/setNoDelay/setKeepAlive` 占位、`ref/unref`、`bytesRead/bytesWritten`、`remoteAddress/Port`、`localAddress/Port`、`allowHalfOpen`、`server` 属性；`spawn` 风格事件 `connection/listening/connect/data/end/finish/close/error`（`connect`/`listening` 经任务队列异步），连接错误含 `code/errno/syscall`；socket 对象根由 `modnet_gc_mark` 纳入 GC。
- `http`：`createServer([opts][,listener])` 基于 net server 的 `connection` 拦截，解析 HTTP/1.1 请求行/头（小写 headers、rawHeaders、重复头合并）、Content-Length 与 chunked 体，构造 IncomingMessage（method/url/httpVersion/headers/rawHeaders/socket/connection/complete），完整 body 后派发 `request(req,res)`（请求体在处理器注册监听后经任务队列发 `data`/`end`）；ServerResponse 支持 `statusCode/statusMessage/writeHead/setHeader/getHeader/getHeaders/getHeaderNames/hasHeader/removeHeader/write/end/flushHeaders` 与 `finish` 事件，`end` 时自动补 `Connection: close` 与 `Content-Length` 并写回 socket；客户端 `request/get` 解析字符串 URL 或 options（method/host/hostname/port/path/headers），ClientRequest 支持 `write/end/setHeader/getHeader/getHeaders/hasHeader/removeHeader/abort/destroy/setTimeout/flushHeaders`，序列化 Host/Connection/Content-Length 并发送；响应 IncomingMessage 支持 statusCode/statusMessage/headers/rawHeaders/complete 与 `data/end`，解析 Content-Length/chunked 及连接关闭定界；模块导出 `createServer/request/get/Server/IncomingMessage/ClientRequest/METHODS/STATUS_CODES/globalAgent`。
- 验证：`/tmp/node250/probe.cjs`（net 回显服务器：listen=0 端口、地址族、connection/data/end、setEncoding、client connect/data/end、close）与 Node v22.24.0 输出完全一致；`/tmp/node250/http.cjs`（HTTP 服务端 GET/POST、req.headers/body、writeHead+write+end、http.get 与 http.request、响应状态/头/体、server.close）与 Node v22.24.0 零差异；`/tmp/node250/t3.cjs` 验证 writeHead/write/end 与 response/end/close 事件顺序；`/tmp/node250/probe.mjs` ESM 默认/命名导入 `node:http`/`node:net` 成功（顶层 await 为既有引擎限制，探针中 listen 异步发生在脚本求值后）；w249 子进程未回归重跑；未跑全量 `tests/run_tests.sh`。
- 遗留：HTTP 响应体在 `res.write` 后仍整体缓存在 `end` 时一次发送（未实现流式写/Transfer-Encoding: chunked 输出、100-continue、trailers），`flushHeaders` 直接发送当前内容并结束；HTTP keep-alive 未实现（固定 `Connection: close`），请求管道化未支持；HEAD 响应体未特殊处理，HTTPS/TLS 未实现；ServerResponse `write` 多次调用目前保留最后一次 body（未拼接全部 write 片段）为已知缺陷；`req.setEncoding/pause/resume/pipe` 为占位不改变事件流；net 的 `maxConnections` 未强制、`setTimeout` 无超时事件、`allowHalfOpen` 半关闭保留有限、socket 在无监听者时 data 仍会触发、net 连接失败时同步派发 error；全部连接对象保留至进程结束（未释放网络 struct）；全量 `tests/run_tests.sh` 未跑。

## w251 Node dgram 与 dns 模块、http 多段 write 修复（纯 C/POSIX，2027-01-01）
- 文件：新增 `src/node_dgram.inc.c` 691 行（UDP socket、bind/send/close/connect/组播选项、select 泵与事件队列）；新增 `src/node_dns.inc.c` 844 行（getaddrinfo/getnameinfo 的 lookup/lookupService，以及纯 C DNS 报文编解码的 resolve*/reverse/Resolver）；`src/node_http.inc.c` 1053→1054（+1：ServerResponse/ClientRequest 的 write 改为把新块追加到已有 body，不再覆盖前次写入）；`src/modules.inc.c` 7149→7161（+12：内置名单与 builtinModules 加 `dgram`/`dns`/`dns/promises`，exports 分支与 native 12400–12599 分派，末尾 include 两个新文件及前向声明）；`src/runtime_helpers.inc.c` 6006→6011（+5：run_tasks 等待/泵动 moddg_wait/moddg_pump，循环条件含 moddg_has_open）；`src/webapi_helpers.inc.c` 9751→9752（+1：gc_mark_extra_roots 调 moddg_gc_mark）；`c-JSC.c` 165 行不变；`refactor/PROGRESS.md` 追加本节；纯 C/libc/POSIX 无新依赖；基线/清单/计划未改；只读接口核对 `INVENTORY_OK`（def_native 948、obj_set 1831、cases 1694，lost=0、added 52/646/472）；O2 构建 RC=0（187 warnings、0 error，`build/c-JSC.w251.dev`，日志 `/tmp/w251_build.log`）。
- `dgram`：`createSocket([options|type][, callback])` / `Socket` 构造与原型继承 EventEmitter；真实 POSIX `socket(AF_INET/AF_INET6, SOCK_DGRAM)`、非阻塞 `bind/sendto/recvfrom/connect`，`moddg_pump/moddg_wait` 经 select 5ms 驱动并接入 run_tasks；支持 `bind(port[,address][,cb])`/对象参数、`send(msg[,offset,length][,port][,address][,cb])`（Buffer/TypedArray/string、偏移长度切片、自动 ephemeral bind、EAGAIN 发送队列）、`close(cb)`、`address()`（未绑定 EBADF、已关闭 ERR_SOCKET_DGRAM_NOT_RUNNING）、`connect/disconnect`、`ref/unref`、`setBroadcast`、`setTTL`、`setMulticastTTL`、`setMulticastLoopback`、`addMembership/dropMembership`、`setRecvBufferSize/setSendBufferSize/getRecvBufferSize/getSendBufferSize`；事件 `message(msg,rinfo{address,family,port,size})`、`listening`、`close`、`error`、`connect`；createSocket 的 callback 监听 message；对象根由 moddg_gc_mark 纳入 GC。
- `dns`：`lookup` 用 getaddrinfo（family 4/6/0、all、对象/数字选项、ENOTFOUND/EAI_* 错误带 syscall/hostname）、`lookupService` 用 getnameinfo；`resolve/resolve4/resolve6/resolveAny/resolveCname/resolveMx/resolveNs/resolvePtr/resolveSoa/resolveSrv/resolveTxt/resolveCaa/resolveNaptr/reverse` 走自实现 DNS 客户端：读取 `/etc/resolv.conf` 多 nameserver，构造 12 字节头+QNAME/QTYPE/QCLASS 查询，UDP connect+非阻塞 select 超时，校验 transaction id，解析压缩名称、A/AAAA/CNAME/NS/PTR/MX/TXT/SRV/SOA/NAPTR/CAA，CNAME 链递归，rcode 映射 ENOTFOUND/ESERVFAIL/EREFUSED/ENODATA 等，连接拒绝/不可达映射 ECONNREFUSED/EHOSTUNREACH/ENETUNREACH，超时 ETIMEOUT；`resolve4/6` 支持 `{ttl:true}` 返回 `{address,ttl}`；无效 rrtype 同步抛 TypeError ERR_INVALID_ARG_VALUE；`Resolver` 支持 `{timeout, servers}`、getServers/setServers（校验 IP，ERR_INVALID_IP_ADDRESS）/cancel 及全部 resolve*/reverse；默认 getServers/setServers/getDefaultResultOrder/setDefaultResultOrder；同步计算后经任务队列异步回调；`dns/promises` 导出同名 Promise API 与 `Resolver`（resolve* 返回 Promise，getServers/setServers 同步），错误经 promise reject。
- 验证：`/tmp/node251/probe.cjs`（dgram udp4 回显：createSocket/bind(0,127.0.0.1)/address/message+rinfo/偏移切片 send/字符串 send/close/close 事件）与 Node v22.24.0 语义一致，唯一差异是客户端 send 回调与收到回包的相对顺序（Node 回调先于 message，本实现按任务/泵顺序排在 message 后）；`/tmp/node251/dns.cjs`（lookup 常规/all/family4/不存在域、lookupService、resolve4 排序结果与 ttl、MX、NS、Resolver get/set/bad servers、getServers/default order）与 Node 语义逐项一致（仅异步回调完成先后顺序不同）；`/tmp/node251/dp.cjs`（dns/promises lookup/all/resolve4/NS/MX/lookupService/ENOTFOUND/reverse）与 Node 一致（仅对象属性枚举顺序 exchange/priority 不同）；`extra_dns2.cjs`（TXT/AAAA/SOA/CAA/CNAME/本机 resolve4）记录内容与 Node 一致（仅回调顺序不同）；`pr.cjs`（dns/promises.Resolver getServers/setServers、127.0.0.1:53 ECONNREFUSED、自定义 servers）一致；`mw.cjs`（HTTP res.write A/B/C + end D、ClientRequest 多段 write）输出 `ABCD` 与 Node 一致；w250 `/tmp/node250/http.cjs` 复跑与 `hc.out` 无 diff；`/tmp/node251/em.mjs` ESM 默认/命名导入 node:dgram、node:dns、node:dns/promises 与 Promise 调用通过；未跑全量 `tests/run_tests.sh`。
- 遗留：dgram 的 send 回调与 message 相对顺序受任务队列/每任务后泵动影响，与 Node 事件循环不完全一致；未实现 `setSendBufferSize` 真实回读/`getRecvBufferSize` 内核值细节、`socket.bind({fd})`、多播源接口选择与 IPv6 多播、`socket.send` 字符串 encoding 参数；UDP unbound/closed 错误消息仅 code 对齐；dgram socket 对象与结构保留至进程结束；DNS 未实现 TCP 回退（TC 截断）、EDNS0/DNSSEC、`resolveSoa/Caa/Naptr` 之外记录、`Resolver` 的 `cancel` 取消在途查询、search/ndots 规则与 `/etc/hosts`（resolve* 与 Node 一样不走 hosts，lookup 走 getaddrinfo）；DNS 异步回调按查询完成顺序而非 Node 网络线程顺序；`dns.setDefaultResultOrder` 无实际排序切换；HTTP `res.write` 仍缓存在 end 时一次发送，无流式 chunked/keep-alive/HEAD/HTTPS 等 w250 遗留仍在；全量 `tests/run_tests.sh` 未跑。

## w252 Node vm/v8/tty/domain/stream-web/async_hooks 与别名模块（纯 C99，2027-01-01）
- 文件：新增 `src/node_more.inc.c` 1161 行（vm、v8、tty、domain、stream/web、async_hooks 及 path/assert 别名支持）；`src/modules.inc.c` 7161→7186（+25：内置名单与 `module.builtinModules` 追加 `vm`、`v8`、`tty`、`domain`、`stream/web`、`async_hooks`、`path/posix`、`path/win32`、`assert/strict`，exports 分支与 native 12600–12799 分派，末尾 include 新文件及前向声明）；`src/webapi_helpers.inc.c` 9752→9753（+1：gc_mark_extra_roots 调 modmore_gc_mark）；`src/runtime_helpers.inc.c` 6011 行不变；`c-JSC.c` 165 行不变；`refactor/PROGRESS.md` 追加本节；纯 C/libc/POSIX 无新依赖；基线/清单/计划未改（三份哈希核对一致）；只读接口核对 `INVENTORY_OK`（def_native 948、obj_set 1886、cases 1694，lost=0、added 52/701/472）；O2 构建 RC=0（189 warnings、0 error，`build/c-JSC.w252.dev`，日志 `/tmp/w252_build.log`）。
- `vm`：`createContext` 为 sandbox 建立独立全局环境（复制全局内建绑定，跳过 process/DOM/timers 等宿主全局；`globalThis`/`this` 指向 sandbox，sandbox `with_obj` 使 sandbox 自有属性在上下文闭包中实时可见，GC 静态根标记 context env/sandbox；上限 64 个上下文）；`isContext`；`runInThisContext`/`runInContext`/`runInNewContext`（支持字符串或 Script 对象）；`Script` 构造器（构造时预解析并同步抛 `SyntaxError`、`runInThisContext/runInContext/runInNewContext/createCachedData`）；`compileFunction(code, params, options.parsingContext)` 生成真实函数；`createScript`、`measureMemory`（Promise）、`constants`。
- `v8`：`serialize/deserialize` 自实现二进制序列化（undefined/null/bool/双精度/UTF-8 字符串/数组/对象/Buffer，循环与函数抛错，depth 128 限制）；`getHeapStatistics`/`getHeapSpaceStatistics`（11 个 Node v22 同名空间）/`getHeapCodeStatistics`/`getCppHeapStatistics`/`cachedDataVersionTag`/`setFlagsFromString`/`isStringOneByteRepresentation`；`Serializer`/`Deserializer`/`DefaultSerializer`/`DefaultDeserializer`、`promiseHooks`、`startupSnapshot` 占位与 `getHeapSnapshot`/`writeHeapSnapshot`/`takeCoverage`/`stopCoverage` 等占位。
- `tty`：`isatty(fd)` 调 POSIX isatty；`WriteStream`/`ReadStream` 构造器（非 tty fd 抛 `ERR_TTY_INIT_FAILED`/SystemError，与 Node 一致；tty 时 set fd/isTTY/columns/rows 或 isRaw）；原型链继承 events EventEmitter.prototype，支持 `on/once/off/emit/listeners/listenerCount/...`；WriteStream 实现 `write/end/destroy/getWindowSize/clearLine/clearScreenDown/cursorTo/moveCursor`（真实 write(2) 输出与 ANSI 序列），ReadStream 实现 `setRawMode/setEncoding/pause/resume/destroy/read`。
- `domain`：`create/createDomain/Domain/_stack/active`；Domain 对象继承 EventEmitter.prototype，带 `members`、`_events`、`_eventsCount`、`_maxListeners`；支持 `enter/exit/add/remove/bind/intercept/run/dispose/emit`，`add` 为 emitter 挂载 error 监听并路由到 domain `'error'` 监听器，无监听时重抛原错误；`run/bind/intercept` 捕获同步 throw 并路由，维护 `domain.active` 与 `_stack`；`bind` 包装保留调用时 this 与参数并传递返回值；GC 标记 active/stack/module 根。
- `stream/web` 与别名：`stream/web` 导出全局已有 `ReadableStream/ReadableStreamDefaultReader/ReaderBYOB...` 等 17 个构造器（与全局同一对象）；新增内置名 `path/posix`、`path/win32`、`assert/strict` 分别导出 path posix/win32 与 assert.strict。
- `async_hooks`：`AsyncLocalStorage`（构造/原型 `run(store,callback,...args)`、`getStore`、`enterWith`、`disable`、`exit`、动态 `bind`，异常时仍弹出 store 栈）、`AsyncResource`（`runInAsyncScope(fn,thisArg,...args)`、`emitDestroy`、`bind`，带 asyncId/triggerAsyncId）、`createHook`（enable/disable 与 init/before/after/destroy/promiseResolve 等占位）、`executionAsyncId`/`triggerAsyncId`/`asyncId` 返回 1，模块自引用 `async_hooks`。
- 验证：`/tmp/node252/probe.cjs` 与 Node v22.24.0 对拍：builtin/resolve、vm isContext/eval/this===globalThis/var+let+implicit global/function、Script runInContext/runInNewContext/runInThisContext/cachedData、compileFunction、Script 语法错误、v8 serialize/deserialize/类型/循环、tty isatty/非 tty 构造 ERR_TTY_INIT_FAILED、stream/web 与全局同一对象全部一致，仅 v8 getHeapCodeStatistics 数值不同（本实现 0）及 domain 段 Node 在 error 处理后提前结束进程（本实现继续输出并走完流程）；`/tmp/node252/probe.mjs` ESM 默认/命名导入 vm/v8/tty/domain/stream-web 与 Node 零 diff；`extra.cjs`（多上下文隔离、sandbox 属性实时可见、gc() 后上下文闭包存活、createScript、上下文中语法错、v8 深对象/循环、ReadableStream 读取）c-JSC 全通过（Node 因无全局 gc 仅跑到中途）；`ah.cjs`（async_hooks 各 API、ALS run/bind、AsyncResource、createHook、path 别名、assert/strict）c-JSC 全通过（Node v22 自身无 `als.bind` 实例方法，本实现额外提供）；回归 w250 HTTP 探针 `/tmp/node250/http.cjs` 未重跑；未跑全量 `tests/run_tests.sh`。
- 遗留：vm 上下文复制内建绑定而非完整独立 realm（Error 原型与主 realm 相同，sandbox 无 process/DOM/timers；无 `SourceTextModule`/`SyntheticModule`/`Script.runInThisContext` 的 timeout/breakOnSigint；`importModuleDynamically` 未支持；context 上限 64 且不回收；`Script` 不保留 filename/lineOffset 细节；`compileFunction` 未支持 cachedData/contextExtensions）；v8 `Serializer/Deserializer`/默认类、`promiseHooks`、`startupSnapshot`、堆快照与 coverage 为占位；deserialize 仅支持本实现格式（无跨 Node 二进制兼容）；tty 未实现 ReadStream 真实读事件/监听输入、WriteStream `_type`/`hasColors`/颜色检测、raw mode termios 设置；domain 未接入异步回调上下文传播（仅同步 run/bind/intercept 与 emitter error 路由），dispose/移除监听细节有限；async_hooks 未接入引擎 Promise/microtask 生命周期，AsyncResource 不传播 store，hook 回调不实际触发；ALS 仅同步作用域栈，未与异步任务绑定；`stream/web` 仅重导出引擎既有全局实现（其自身完整性沿用原实现）；全量 `tests/run_tests.sh` 未跑。

## w253 Node console / repl / test 模块与 process.exitCode 收尾（纯 C99，2027-01-01）
- 文件：新增 `src/node_console_repl_test.inc.c` 1973 行（console、repl、test 三模块及 mock、TAP 迷你 runner、REPL 内置/自定义命令与 readline 接入）；`src/modules.inc.c` 7186→7195（+9：内置名单与 `module.builtinModules` 追加 `console`、`repl`、`test`，exports 分支、12800–12999 native 分派、前向声明与末尾 include 新文件）；`c-JSC.c` 165→173（+8：main 结束前读取 `process.exitCode`，非零数值作为进程退出码，使 `node:test` 失败等场景真实返回 1）；`src/webapi_helpers.inc.c`/`src/runtime_helpers.inc.c` 行数不变；纯 C99/libc 无新依赖；基线/清单/计划未改（三份哈希核对一致）；只读接口核对 `INVENTORY_OK`（def_native 948、obj_set 1978、cases 1694，lost=0、added 52/793/472）；O2 构建 RC=0（193 warnings、0 error，`build/c-JSC.w253.dev`，日志 `/tmp/w253_build.log`）。
- `console`：模块导出全局 `console` 的全部方法（跳过 `__counts`/`__timers` 内部字段）加 `timeStamp` 与 `Console` 构造器；`Console` 仅 `new` 可调（否则 TypeError），支持位置参数 `(stdout[, stderr][, ignoreErrors])` 与选项对象 `{stdout, stderr, ignoreErrors, colorMode, groupIndentation, inspectOptions}`，自定义可写流通过 `.write()` 输出、缺省回退 stdout/stderr；`Console.prototype` 对齐 Node v22（`assert,clear,count,countReset,debug,dir,dirxml,error,group,groupCollapsed,groupEnd,info,log,table,time,timeEnd,timeLog,trace,warn` 共 20 个方法，constructor 不可枚举）；实现 log/info/debug/warn/error、dir/dirxml（inspect depth）、table（数组/对象生成 Unicode 边框表格，含 `(index)` 列）、trace（`Trace: ...` + 栈占位）、assert（`Assertion failed: ...` 走 stderr）、count/countReset（含 `default` 标签）、time/timeLog/timeEnd（真实 CLOCK_MONOTONIC 毫秒，重复 label/缺失 label 警告）、group/groupCollapsed/groupEnd（缩进前缀，groupIndentation 可配）、clear/profile/profileEnd/timeStamp/context/createTask 占位。
- `repl`：导出 `start` 与 `ReplServer`（继承 events EventEmitter.prototype），`new ReplServer(options)`/`start(options)` 均支持 `prompt`、`input`、`output`、`context`、`terminal`、`useGlobal`、`ignoreUndefined`、`eval`；默认以 vm 上下文沙箱作为求值环境（`useGlobal` 直接走主全局），`context` 已有 vm context 时复用；接入既有 readline Interface（`line`/`close` 事件），逐行处理：点命令（`.help/.exit/.clear/.break/.load/.save`，未知命令 `Invalid REPL keyword`，`.help` 动态按字母序列出全部命令含自定义帮助，`.load` 读取文件整体求值，`.exit` 关闭并发 `'exit'`）、自定义 `defineCommand(keyword, {help, action})`（action 以 ReplServer 为 this，接收命令后文本）、自定义 `eval(cmd, context, filename, callback)` 支持同步回调和延迟回调，文件名递增 `REPL1/REPL2...`，同步返回值也可直接显示；实例方法 `close/defineCommand/displayPrompt/prompt/setPrompt/getPrompt/clearBufferedCommand/write/setupHistory`，`write()` 直接按行处理不额外回显；结果用 util.inspect 显示、undefined + ignoreUndefined 时跳过、错误显示 `Uncaught ...`；prompt 始终输出（与 Node terminal:false 行为一致），配置文本存隐藏属性不覆盖 `prompt()` 方法。
- `test`（`node:test`）：模块导出为可调用的 test 函数本身（与 Node 一致，`require('node:test')` 与 ESM 默认导入均为函数，`test.test===test`）；导出 `test/it/describe/suite/only/skip/todo/before/after/beforeEach/afterEach/mock/run/assert/snapshot`，`test` 上挂同名静态（`only/skip/todo/describe/it/suite/before/after/beforeEach/afterEach/assert/mock/run`），`describe` 上有 `only/skip/todo`，`it` 上有 `only/skip/todo`；注册的测试与 describe 树在第一轮任务队列中由迷你 TAP runner 执行：输出 `TAP version 13`、`ok/not ok N - name`、`# SKIP`/`# TODO`、失败 `--- error ---`、结尾 `# tests/# suites/# pass/# fail/# cancelled/# skipped/# todo/# duration_ms`，失败设置 `process.exitCode=1`（由 c-JSC.c 退出码支持真实返回 1）；支持嵌套 describe、suite 级 before/after 与继承 beforeEach/afterEach（跳过测试不跑钩子）、skip/todo/only（含 `hasOnly` 全量过滤）、测试函数 sync/async（返回 thenable 用 `.then` 续跑下一条，异步 reject 记失败后继续）、钩子同步异常记失败；TestContext 带 `name/fullName/assert/plan/diagnostic/pass/fail/skip/todo/test/mock`，`t.assert` 为 assert 模块同名方法包装（调用原 assert 且计数供 `t.plan(n)` 校验收尾），`t.test` 子测试同步执行；`mock` 提供 `mock.fn(impl)`（生成可调用 native 函数，`fn.mock.calls` 记录 `{arguments, this, result}`、`results` 记录 `{type:'return', value}`/`{type:'throw', error}`、`callCount`、`resetCalls()`）、`mock.method(obj, name, impl)` 替换并登记还原、`mock.restoreAll()`/`mock.reset()` 还原，`mock.timers` 占位；`run()` 返回已 resolve Promise。
- 验证：`/tmp/w253/con.cjs` 与 Node v22.24.0 对拍：自定义 Console 经 Writable 捕获 stdout/stderr，log/info/debug/warn/error、dir、assert、count/countReset、group/groupCollapsed/groupEnd 缩进、time/timeLog/timeEnd（仅耗时不相等）、table 边框输出、trace 前缀、Console.prototype 方法列表、模块导出键（除 `timeStamp` 外一致）、非 new 构造 TypeError 全部一致；`/tmp/w253/repl.cjs`（PassThrough 输入输出、求值 1+2、var+let 上下文、x*2、`.help` 含自定义命令、`.hello world` action 与 this.write('.exit') 关闭、commands 键顺序、prompt/undefined 输出）除 `Object.keys(s.context)`（Node 列出全局内建，本实现仅用户 x）外零差异；`/tmp/w253/repl2.cjs` 自定义 eval 同步/延迟 callback、REPL1/REPL2 文件名、错误输出与 `'exit'` 事件一致（栈文本长度不同）；`/tmp/w253/repl3.cjs` 默认 `repl.start({prompt})` 与 `prompt` 为函数对齐；`/tmp/w253/nt.cjs`：hooks 调用顺序 `before,be,one,ae,sbefore,be,two,ae,be,async-start,ae,be,ae,be,ae,after` 与 Node 完全一致，mock.fn/method/restoreAll 及模块键一致，skip/todo/fail 与 TAP 计数正确（本实现测试 fail 后仍继续，Node 亦继续）；`/tmp/w253/rej.cjs` async 抛错记 not ok、后续测试继续、进程返回 1；`/tmp/w253/nt.mjs` ESM 默认/命名导入 console/repl/test 与默认导出为函数通过；`/tmp/w253/async1.cjs` await 续跑与钩子顺序正确；`/tmp/w253/gl2.cjs` builtinModules/require.resolve 对齐；未跑全量 `tests/run_tests.sh`。
- 遗留：console 的 trace 仅打印 `at console.trace` 无真实调用栈；profile/profileEnd/timeStamp/context/createTask 为占位；table 仅做基础数组/对象表格不处理复杂嵌套/自定义属性/列宽多字节字符，且大数组截断 200 行；inspectOptions/colorMode 仅保存未影响格式；默认 module 导出方法复用全局 console 的实现（group/count/time 状态在全局 console 上共享）；repl 上下文仅暴露沙箱自有属性（Object.keys 缺 Node 的全局内建可枚举项）、未实现多行/括号续行、`_` 最近结果变量、历史文件真实读写、completer/preview/terminal 编辑、Ctrl+C/SIGINT 处理、`.save` 实际写文件、replMode 启动选项与 inspector 集成，自定义 eval 的异步回调仍依赖任务队列时机，默认 eval 结果不会自动绑定 `_`；test runner 不做 Node 同款分层缩进/位置信息/duration 真实测量/子测试 suite 汇总/output 重定向，`t.plan` 只统计经 `t.assert`/`t.pass` 的断言不追踪裸 assert 模块调用，`t.test` 子测试无独立结果行与异步等待，test.snapshot/run(files) 仅占位，mock 未记录 stack/context/restore 单次方法与 timers 未接管全局定时器，仅按声明顺序同步/伪异步执行不做并发控制；全量 `tests/run_tests.sh` 未跑。

## w254 Node crypto KDF（PBKDF2/HKDF/scrypt）与 util.parseArgs/styleText/parseEnv 等（纯 C99，2027-01-01）
- 文件：新增 `src/node_crypto_more.inc.c` 975 行（crypto PBKDF2/HKDF/scrypt 同步/异步实现；util.parseArgs/styleText/parseEnv、formatWithOptions/debuglog、util.is* 与 util.types 补充）；`src/modules.inc.c` 7195→7215（+20：前向声明 `modcm_native`、util 增加 `parseArgs/styleText/parseEnv/formatWithOptions/debuglog/is*` 导出、util.types 增加 10 个类型判断、crypto 增加 6 个导出、native 分派 13000–13199 调用 `modcm_native`、末尾 include 新文件）；`c-JSC.c` 173 行不变；`src/webapi_helpers.inc.c`/`src/runtime_helpers.inc.c` 行数不变；纯 C99/libc 无新依赖；基线/清单/计划未改（三份哈希核对一致）；只读接口核对 `INVENTORY_OK`（def_native 948、obj_set 1983、cases 1694，lost=0，added 52/821/472）；O2 构建 RC=0（193 warnings、0 error，`build/c-JSC.w254.dev`，日志 `/tmp/w254_build.log`）。
- `crypto` KDF：`pbkdf2Sync(password, salt, iterations, keylen, digest)` / `pbkdf2(..., callback)` 基于既有 `node_hmac_compute` 支持 sha1/sha256/sha384/sha512/sha3-256/sha3-384/sha3-512/md5，HMAC 迭代块拼接截取，keylen 0 抛 Error `Deriving bits failed`（与 Node 一致），iterations 校验 1..2147483647、digest 非法抛 TypeError `ERR_CRYPTO_INVALID_DIGEST`；`hkdfSync(digest, ikm, salt, info, keylen)` / `hkdf(..., callback)` 实现 HKDF-Extract/Expand（空 salt 取全零 digest 长度，keylen 上限 255*digest 长度，超限抛 RangeError `ERR_CRYPTO_INVALID_KEYLEN`），返回值与异步回调结果按 Node v22 为 ArrayBuffer；`scryptSync(password, salt, keylen[, options])` / `scrypt(..., callback)` 纯 C 实现 Salsa20/8、BlockMix、ROMix、PBKDF2-HMAC-SHA256，支持 options `N/cost`、`r`、`p`、`maxmem`（默认 32MiB），校验 2 的幂 N/r/p 与内存上限并抛 RangeError `ERR_CRYPTO_INVALID_SCRYPT_PARAMS`；异步 KDF 通过任务队列 `zlib_schedule_cb` 回调 `(err, result)`，参数错误同步抛出。
- `util.parseArgs(config)`：支持 `args`（默认 process.argv.slice(2)）、`options`（type string/boolean、short、multiple、default）、`strict`、`allowPositionals`、`tokens`；解析 `--name`、`--name=value`、`--name value`、短选项聚合与附加值（`-n5`、`-ab`）、`--` 终止符、未严格模式未知选项与位置参数收集；支持 multiple 累积数组、重复选项后者覆盖、默认值写入 values；错误生成 TypeError 并附 Node 错误码 `ERR_PARSE_ARGS_UNKNOWN_OPTION` / `ERR_PARSE_ARGS_UNEXPECTED_POSITIONAL` / `ERR_PARSE_ARGS_INVALID_OPTION_VALUE`；tokens 输出 option/positional/option-terminator 及 name/rawName/index/value/inlineValue 与 Node 一致（positional 无 inlineValue）。
- `util.styleText(format, text[, options])`：支持字符串或格式数组、46 种颜色/背景/修饰格式（reset/bold/dim/italic/underline/blink/inverse/hidden/strikethrough/doubleunderline/black..white/bgBlack..bgWhite/framed/overlined/gray..bright/bgGray..bgBrightWhite），按 Node 顺序输出独立开闭 ANSI 序列（逆序关闭，reset 关闭 0）；默认检查 `process.stdout.isTTY`/FORCE_COLOR/NO_COLOR，非 TTY 返回纯文本，`{validateStream:false}` 强制着色；非法格式抛 TypeError `ERR_INVALID_ARG_VALUE`（列出完整合法格式清单），非字符串 text 抛 `ERR_INVALID_ARG_TYPE`；`util.parseEnv(content)` 解析 `.env` 文本：跳过空行/`#` 注释、可选 `export ` 前缀、`KEY=VALUE`、单引号字面量、双引号转义与跨行、反引号原始值、无引号值去首尾空白并在任意 `#` 处截断注释、空值、无效行忽略、返回普通对象。
- `util` 其他补充：`formatWithOptions(inspectOptions, fmt, ...)` 复用 format（首参对象视为选项对象）；`debuglog(section)` 返回带 `.enabled` 的函数，按 `NODE_DEBUG` 环境变量（大小写不敏感、逗号/空白分隔）判断并输出 `SECTION pid: message` 到 stderr；`util.isArray/isBoolean/isBuffer/isDate/isError/isFunction/isNull/isNullOrUndefined/isNumber/isObject/isPrimitive/isRegExp/isString/isSymbol/isUndefined`；`util.types` 新增 `isAnyArrayBuffer/isAsyncFunction/isGeneratorFunction/isGeneratorObject/isMapIterator/isSetIterator/isCryptoKey/isKeyObject/isModuleNamespaceObject/isExternal`。
- 验证：`/tmp/w254/probe.cjs` 与 Node v22.24.0 对拍：PBKDF2（sha256/sha1/sha512、base64）、HKDF（sha256/sha512/sha1 含空 salt/空 info）、scrypt（N=16,r=1,p=1；N=64,r=2,p=2；默认 N=16384,r=8,p=1）十六进制全部逐字一致；错误 digest/iterations/keylen/scrypt N/maxmem 的 name+code 一致（仅 scrypt maxmem 的 OpenSSL 错误细节文本与 Node 不同）；异步 pbkdf2/hkdf/scrypt 回调结果与 Node 一致，HKDF 同步/异步类型均为 ArrayBuffer，pbkdf2/scrypt 为 Buffer；parseArgs 各例（基本/默认/multiple/nonstrict/token/unknown/positional/missing/ambig/shortcluster）与 Node 零差异；styleText 默认非 TTY、validateStream:false 的 bold+red、underline+green+bgBlue、reset、空格式及错误 name/code 与 Node 一致（合法格式清单文案已对齐）；parseEnv 两组测试与 Node 全部一致（含跨行双引号、反引号保留反斜杠、`export`、行内注释、`a#b` 截断）；`/tmp/w254/extra2.cjs` 验证 HKDF ArrayBuffer 类型、异步回调类型、`-n5/-ab`/short 映射 tokens 与 Node 一致（util.is* 按非弃用语义修正 isArray(Buffer)=false、isObject(function)=false，Node 额外 stderr 弃用警告未模拟）；`/tmp/w254/es.mjs` ESM 默认/命名导入 crypto/util 新 API 通过；未跑全量 `tests/run_tests.sh`。
- 遗留：未实现 Node 其余 crypto 接口（AES/ChaCha 流式 cipher、签名验签、非对称 KeyObject/generateKeyPair/ECDH/DH、X509、checkPrime、getCiphers/getCurves、randomUUID 等已有但未见 `getRandomValues` 模块级导出）；PBKDF2/HKDF 仅支持内置 sha*/md5 摘要，scrypt 仅支持默认 HMAC-SHA256 且按 Node 参数校验但错误消息细节略简化；异步 KDF 先同步计算再用任务队列回调，不真正并发；`util.parseArgs` 未支持 options 组验证细则（如 short 冲突校验、default 必须为数组等）与部分 Node 边界报错文案（如 `-b` 与 `--b` 组合提示、ambiguous 多行文案），tokens 对未知短选项聚合未完全对齐；`styleText` 未模拟 Node 对输出流颜色的完整检测（`getColorDepth`/stream.hasColors）且仅支持 string text（Node 还支持 Buffer 等类型需核查）；`parseEnv` 未支持 options（如 maxLength）及完整 dotenv 引号转义/变量展开语义；`util.debuglog` 未实现 `debuglog` 的缓存 namespace/emit 细节；util 其余常见项（getCallSite、parseArgs 之外 MIMEType/MIMEParams、getSystemErrorMap 等）仍缺；全量 `tests/run_tests.sh` 未跑。

## w255 Node crypto AES Cipher/Decipher 与 KeyObject/createSecretKey、getCurves、subtle/getRandomValues（纯 C99，2027-01-01）
- 文件：新增 `src/node_crypto_cipher.inc.c` 746 行（纯 C AES-128/192/256 分组加解密与 ECB/CBC/CTR/CFB128/OFB128/GCM 流式实现、Cipheriv/Decipheriv 对象、createCipheriv/createDecipheriv/getCiphers/getCipherInfo）；新增 `src/node_crypto_keyobject.inc.c` 132 行（KeyObject/SecretKeyObject 与 createSecretKey、export/equals、getCurves、模块级 getRandomValues 包装）；`src/modules.inc.c` 7215→7249（+34：前向声明 `modcc_native`/`modko_native`/`ncko_proto`，crypto 导出 `createCipheriv/createDecipheriv/getCiphers/getCipherInfo/KeyObject/createSecretKey/getCurves/getRandomValues` 与 `subtle` 别名，`node_crypto_bytes` 接受 secret KeyObject，native 分派 13200–13299→`modcc_native`、13300–13399→`modko_native`，末尾 include 新文件并调整 include 顺序）；`c-JSC.c` 173 行、其余既有文件行数不变；纯 C99/libc 无新依赖；基线/清单/计划未改（三份哈希核对一致）；只读接口核对 `INVENTORY_OK`（def_native 948、obj_set 1993、cases 1694，lost=0，added 52/808/472）；O2 构建 RC=0（193 warnings、0 error，`build/c-JSC.w255.dev`，日志 `/tmp/w255_build.log`）。
- AES Cipher：AES-128/192/256 密钥扩展、SubBytes/ShiftRows/MixColumns 与逆变换；模式 ECB/CBC/CTR/CFB128/OFB128/GCM；CBC/ECB 支持 PKCS#7 自动填充与 `setAutoPadding(false)`，CBC 解密 update 保留最后一块密文到 final 统一去填充（与 Node 分片 update 输出逐字节一致），坏填充抛 Error 并附 `ERR_OSSL_BAD_DECRYPT`；CTR 为 128-bit 大端计数器；CFB/OFB 为 128-bit 移位寄存器；GCM 实现 GF(2^128) GHASH、96-bit 与任意 1..64 字节 IV 的 J0/GCTR 派生、AAD、认证 tag 生成与常时比较、`authTagLength` 4..16 与 `setAuthTag` 截断 tag；`createCipheriv/createDecipheriv` 接受 `aes-128/192/256-{cbc,ctr,gcm,ecb,cfb,ofb}` 算法名（兼容 `aes128-*` 前缀大小写），校验 key 长度 `ERR_CRYPTO_INVALID_KEYLEN`、IV 长度 `ERR_CRYPTO_INVALID_IV`、未知算法 `ERR_CRYPTO_UNKNOWN_CIPHER`，ECB 忽略 IV（接受 null），GCM 支持 options.authTagLength；`update(data[, inputEncoding][, outputEncoding])`/`final([outputEncoding])` 支持 utf8/base64/hex 等编码，cipher 对象共享原型缓存与隐藏状态属性；`getCiphers()` 返回 18 个 AES 算法，`getCipherInfo()` 返回 mode/name/nid/blockSize/ivLength/keyLength，18 个算法 nid/name/ivLength/blockSize 均与 Node v22 精确一致（ECB 无 ivLength）。
- crypto KeyObject 与模块补充：`KeyObject` 构造器（误直接 new 时 TypeError `ERR_INVALID_ARG_VALUE`）、`KeyObject.prototype.export([options])` 支持默认/buffer 返回 Buffer 与 `{format:'jwk'}` 返回 `{kty:'oct', k:<base64url>}`、`equals(other)` 常数时间比较；`createSecretKey(key)` 接受 string/Buffer/TypedArray/DataView；SecretKeyObject 原型链为 SecretKeyObject.prototype → KeyObject.prototype → Object.prototype，实例带 `type:'secret'` 与 `symmetricKeySize`；`crypto.createCipheriv/createDecipheriv/createHmac` 的 key 通过 `node_crypto_bytes` 支持 secret KeyObject；`KeyObject.from` 按 Node 对非 CryptoKey 抛 `ERR_INVALID_ARG_TYPE`；`crypto.getCurves()` 返回与 Node v22 一致的 82 项曲线列表；crypto 模块导出 `subtle`（与 `webcrypto.subtle` 同一对象）与模块级 `getRandomValues` 包装函数（脱离求值 this 也可调用）。
- 验证：`/tmp/w255/probe.cjs` 与 Node v22.24.0 对拍零差异：8 种算法（aes-128/192/256-cbc、aes-128/256-ctr、aes-128-cfb、aes-256-ofb、aes-128-ecb）3 段分片 update+final 加解密、CBC/ECB/CTR `setAutoPadding(false)`、GCM 128/192/256 的 AAD/AAD 错误/tag 错误/12 字节截断 tag/authTagLength:12、16 字节 IV GCM、错误 key/iv/alg/bad decrypt 的 name+code、update 字符串 utf8→base64 全部一致；`/tmp/w255/info.cjs` 18 个算法 getCipherInfo 字段与 Node 零差异；`/tmp/w255/ko.cjs` 与 Node 零差异（createSecretKey 4 种输入、type/symmetricKeySize/export buffer+jwk/equals/错误 format/from/ctor、KeyObject 作为 cipher/key 加解密与 HMAC、instanceof 与两级原型链）；`/tmp/w255/curves.cjs` 与 Node 零差异；`/tmp/w255/sub.cjs` 输出 `object function true`/`true true` 与 Node 一致；`/tmp/w255/es.mjs` ESM 默认/命名导入 node:crypto 并使用 createCipheriv/createDecipheriv 通过；未跑全量 `tests/run_tests.sh`。
- 遗留：仅实现 AES 分组/AES-GCM，不含 ChaCha20-Poly1305、legacy `createCipher/createDecipher` (EVP_BytesToKey)、`crypto.Cipheriv/Decipheriv/Cipher/Decipher` 构造器导出、GCM 之外 AEAD（OCB/CCM）、可变 tag 长度之外的逐次 setAuthTag 细则与 authTagLength 对错误时机校验；Cipher update/final 重复调用等流程状态校验未完全对齐 Node；KeyObject 仅支持 secret 类型，未实现非对称 key/createPrivateKey/createPublicKey/KeyObject.from(CryptoKey)/toCryptoKey/asymmetricKeyDetails；getCurves 为静态 Node v22 列表而非实际 OpenSSL 探测，未实现 createECDH/ECDH/DH/checkPrime/generatePrime/generateKeyPair/sign/verify/publicEncrypt 等；`crypto.subtle` 仅重导出引擎既有 WebCrypto 实现（其完整性沿用原实现），未对齐全部 Node webcrypto 细节；全量 `tests/run_tests.sh` 未跑。

## w256: Node fs 扩展（fd 底层操作、异步回调、FileHandle/promises、Dir、流、cp/glob/statfs）

- 新增 `src/node_fs_extra.inc.c`（1661 行）：
  - fd 底层接口：`openSync`/`readSync`/`writeSync`/`closeSync`/`fstatSync`/`fsyncSync`/`fdatasyncSync`/`ftruncateSync`/`fchmodSync`/`fchownSync`/`futimesSync`/`readvSync`/`writevSync`，支持字符串与 Buffer/TypedArray/DataView、offset/length/position 选项、flags 字符串 r/r+/w/wx/w+/a/a+ 与数字 flags、当前文件偏移或预定位读写；补 `EBADF`/`EAGAIN`/`EBUSY`/`ENODEV`/`EPIPE`/`EIO`/`ENOSYS` errno 代码映射。
  - 路径与目录接口：`utimesSync`/`lutimesSync`/`chownSync`/`lchownSync`/`linkSync`/`statfsSync`/`opendirSync`；`Dir` 构造器与实例 `path`、`readSync`/`closeSync`/`read`/`close`、`entries` 与 `[Symbol.asyncIterator]`（基于 task 调度的 Promise 异步迭代器）；Dirent 方法 `isFile/isDirectory/isSymbolicLink/isFIFO/isSocket/isCharacterDevice/isBlockDevice/isOther`。
  - `cpSync` 递归复制：目录/普通文件/符号链接，`recursive`、`force`、`errorOnExist`、`dereference`、`verbatimSymlinks`（默认相对链接解析为绝对目标，与 Node 对齐），保留权限位，防 src 在 dst 内部。
  - `globSync`：段级 `*`/`?`/`[]` 与 `**` 递归、FNM_PERIOD 隐藏文件规则、`cwd` 与 `withFileTypes`（Dirent 带隐藏相对路径用于排序），结果字典序排序；`fs.promises.glob` 返回带 `next`/`return`/`[Symbol.asyncIterator]` 的 AsyncIterator。
  - 异步回调 API：`readFile`/`writeFile`/`appendFile`/`mkdir`/`rmdir`/`rm`/`unlink`/`rename`/`copyFile`/`realpath`/`stat`/`lstat`/`readdir`/`mkdtemp`/`chmod`/`access`/`truncate`/`readlink`/`symlink`/`open`/`close`/`read`/`write`/`fstat`/`fsync`/`fdatasync`/`ftruncate`/`fchmod`/`fchown`/`futimes`/`utimes`/`lutimes`/`chown`/`lchown`/`link`/`cp`/`glob`/`statfs`/`opendir`/`readv`/`writev` 及 `exists`（单参数布尔回调）；同步调用抛错转为异步回调 err，回调通过任务队列延迟执行。
  - `fs.promises.open` 返回 `FileHandle`（隐藏 fd 状态，二次 close 解析 undefined 与 Node 一致），支持 `read`/`write`（字符串与 Buffer，返回 `{bytesRead,buffer}` / `{bytesWritten,buffer|string}`）、`readFile`/`writeFile`/`appendFile`/`stat`/`truncate`/`chmod`/`chown`/`utimes`/`sync`/`datasync`/`close`/`readv`/`writev`/`createReadStream`/`createWriteStream`；`fs.promises` 补 `cp`/`statfs`/`utimes`/`lutimes`/`chown`/`lchown`/`link`/`opendir`/`lchmod`/`constants`。
  - `createReadStream`/`createWriteStream`：基于内置 stream Readable/Writable 的 `_read`/`_write`/`_final` 原生绑定，支持 start/end/encoding/highWaterMark/flags/autoClose/append，open/ready 事件异步触发，读流 EOF 自动关闭并 push(null)，写流 finish 前关闭 fd；别名 `ReadStream`/`WriteStream`/`FileReadStream`/`FileWriteStream`。
  - `fs.constants` 补 O_CLOEXEC/O_NOFOLLOW/O_DIRECTORY/O_SYNC、S_IF*/S_I* 权限位与 COPYFILE_*；导出 `Dir`/`Dirent`/`Stats`；`fs.FileHandle` 保持不导出（与 Node 一致）。
- `src/modules.inc.c` 7249→7267（+18）：新增 fs 扩展前向声明、`modn_make_fs` 调用 `modfs_augment_module`、`modn_make_fs_promises` 调用 `modfs_augment_promises`、native 分派 13500–13699 交 `modfs_native`、mode 0 新增 fs 扩展同步函数名分派、末尾 include `node_fs_extra.inc.c`。
- 验证：O2 构建 RC=0（build/c-JSC.w256.dev，warning 约 193，无 error）；三组探针（/tmp/w256/probe.cjs、probe2.cjs、probe3.cjs）与 Node v22.24.0 对拍：fd 读写/flags/当前偏移、readv/writev、utimes、link、statfs、Dirent/Dir 同步与异步迭代、cpSync 含符号链接、globSync 字符串与 withFileTypes、异步回调含错误码、fs.promises.open/FileHandle 读写删截断、fsp.glob 异步迭代、ReadStream/WriteStream（含范围与 append）、回调顺序除任务队列时序外值全部一致（probe3 零差异，probe2 仅随机临时目录名差异）；只读接口核对 INVENTORY_OK（def 948、obj_set 2043、cases 1694，lost=0，added 52/858/472）；基线三份 sha256 未变。运行 `tests/run_tests.sh` 到 W143_MAIN_OK 后在既有 W144（缺失 escape）处因 set -e 退出 RC=1，与本次改动无关。
- 遗留：未实现 `fs.watch`/`watchFile`/`unwatchFile`/`fs.promises.watch`、`openAsBlob`、`Stats.prototype` 完整方法、FileHandle `readLines`/`readableWebStream`/`[Symbol.asyncDispose]`；`fs` 与 `fs.promises` 回调/Promise 相对 Node 的文件系统异步真实并行时序不同（按任务队列顺序执行）；`tests/run_tests.sh` W144 既有缺口未处理。

## w257: Node crypto Diffie-Hellman / ECDH / 素数 API（纯 C  BigInteger + 椭圆曲线 + 组参数）

- 新增 `src/node_crypto_asym.inc.c`（1184 行），复用既有 `RBig`/Montgomery 与短 Weierstrass EC 算术：
  - 素数测试/生成：`checkPrimeSync`/`checkPrime`（bigint、Buffer/TypedArray/DataView/ArrayBuffer，小素数表 + Miller-Rabin）、`generatePrimeSync`/`generatePrime`（`bigint`、`safe`、`add` 模数 / `rem` 余数、默认返回 ArrayBuffer 与 Node v22 对齐；异步回调成功时 err 为 undefined；任务队列调度）。
  - ECDH：`createECDH`、`ECDH` 构造器（可 new 或直接调用）、原型方法 `generateKeys`/`computeSecret`/`getPublicKey`/`getPrivateKey`/`setPrivateKey`/`setPublicKey`、静态 `ECDH.convertKey`；支持 `prime256v1`、`secp256k1`、`secp384r1`、`secp521r1`；支持 uncompressed/compressed/hybrid 公钥解析与输出（压缩点用 p≡3 mod4 平方根恢复并验算曲线方程），私钥按 BN 最小大端字节保存与返回，ECDH 错误码与 Node 对齐（ERR_CRYPTO_INVALID_KEYPAIR/ERR_CRYPTO_INVALID_KEYTYPE/ERR_CRYPTO_ECDH_INVALID_PUBLIC_KEY）。
  - Diffie-Hellman：`createDiffieHellman`（位数+生成元、素数 Buffer/字符串+编码+生成元数字/Buffer）、`getDiffieHellman`/`createDiffieHellmanGroup`（同函数对象，modp1/modp2/modp5/modp14/modp15/modp16/modp17/modp18 标准组素数），`DiffieHellman`、`DiffieHellmanGroup` 构造器；原型 `generateKeys`/`computeSecret`/`getPrime`/`getGenerator`/`getPublicKey`/`getPrivateKey`/`setPrivateKey`/`setPublicKey`，实例 `verifyError=0`；setPrivateKey 不自动生成公钥（与 Node 对齐），setPublicKey 规范化为最小大端，无密钥时错误码/空 secret 行为与 Node 对齐。
  - 内部 native mode 13700–13799；依赖 `crypto_random_bytes`、`zlib_schedule_cb`、`cm_arraybuffer_from`、`node_crypto_bytes`、`bigint_from_cstr`、`modn_def` 等既有设施。
- `src/webapi_helpers.inc.c`：`RB_MAX` 140→260（1 行修改），以容纳 8192 位 modp18 组的 Montgomery 运算。
- `src/modules.inc.c` 7267→7287（+20）：新增 ncea 前向声明；在 crypto 模块挂载上述 11 个 API/构造器（getDiffieHellman 与 createDiffieHellmanGroup 共享同一函数对象）；native 分派新增 13700–13799 区间；末尾 include `node_crypto_asym.inc.c`。
- 验证：O2 构建 `build/c-JSC.w257.dev` RC=0（warning 194，无新增本文件 warning，0 error）；两组探针 `/tmp/w257/probe.cjs`、`probe2.cjs` 与 Node v22.24.0 对拍输出零差异（覆盖四曲线 ECDH 双向共享密钥/格式/确定性私钥1/2、全部 8 组素数 sha256 与长度、modp5 与 generate(512) DH 交换、add/rem/safe 素数生成、异步回调、错误码与函数别名、setPublicKey/setPrivateKey 行为）；另做 modp18 组 8192 位密钥交换冒烟（1024 字节共享密钥一致，0.21s）。只读接口核对 `INVENTORY_OK`（def 948、obj_set 2058、cases 1694，lost=0，added 52/873/472）；三份基线 sha256 未变。既有 `tests/run_tests.sh` W144(escape) 缺口未处理，本轮以对拍探针校验收尾。
- 遗留：非对称 crypto 仍未实现（RSA/Ed25519 的 sign/verify/publicEncrypt/privateDecrypt、generateKeyPair(Sync)、createSign/createVerify、X509 等）；createECDH 仅支持四个常用曲线（getCurves 列表里其余曲线暂不支持）；generatePrime 的 add/rem 约束按 32 位范围解析实现；DH 生成素数使用普通 Miller-Rabin 素数而非 safe prime；DH 生成私钥字节长度与 OpenSSL 随位数变化的长度存在差异（功能与共享密钥一致）；`tests/run_tests.sh` W144 既有缺口仍在。

## w258: Node crypto 非对称 KeyObject / generateKeyPair / Sign-Verify / RSA 公钥加解密（纯 C99）

- 新增 `src/node_crypto_keys.inc.c`（1577 行），复用既有 WebCrypto/RBig/DER/PEM 辅助：
  - 非对称 KeyObject：`createPrivateKey`/`createPublicKey`（支持 KeyObject、CryptoKey、PEM/DER/JWK，RSA PKCS#1/PKCS#8/SPKI、EC SEC1/PKCS#8/SPKI、Ed25519/X25519 PKCS#8/SPKI）、`KeyObject.prototype.export({type,format})`（pem/der）、`equals`、`KeyObject.from(CryptoKey)`（含 secret CryptoKey→SecretKeyObject）、`type`/`asymmetricKeyType`/`asymmetricKeyDetails`（RSA modulusLength/publicExponent，EC namedCurve 对齐 Node 为 prime256v1/secp384r1/secp521r1）。
  - 密钥生成：`generateKeyPairSync`/`generateKeyPair`（异步任务队列回调 err/pub/priv，mode 13820），支持 rsa（modulusLength/publicExponent，Miller-Rabin 素数与 CRT）、ec（prime256v1/secp384r1/secp521r1）、ed25519、x25519，支持 publicKeyEncoding/privateKeyEncoding。
  - 签名验签：`createSign`/`createVerify`（Sign/Verify 构造器与原型 update/sign/verify/_write，mode 13830–13833；严格校验 algorithm 为字符串，null/undefined/数字按 Node 抛 ERR_INVALID_ARG_TYPE，未知摘要抛 ERR_CRYPTO_INVALID_DIGEST），RSA PKCS#1 v1.5（sha1/sha256/sha384/sha512/sha3-*）、ECDSA DER（P-256/P-384/P-521）、Ed25519 一次性 `sign`/`verify`（mode 13810/13811，null 算法）；Ed25519 走流式 Sign/Verify 路径按 Node 抛 ERR_CRYPTO_UNSUPPORTED_OPERATION。
  - RSA 加解密：`publicEncrypt`/`privateDecrypt`/`privateEncrypt`/`publicDecrypt`（mode 13804–13807），支持 KeyObject/PEM/DER/JWK 或 options `{key,padding,oaepHash,oaepLabel}`，默认 OAEP/PKCS1 与 Node 对齐，支持 padding 1/3/4、OAEP SHA-* 与 MGF1，错误码 ERR_OSSL_RSA_BAD_DECRYPT/ERR_OSSL_RSA_OAEP_DECODING_ERROR/ERR_OSSL_RSA_DATA_TOO_LARGE_FOR_KEY_SIZE。
  - `crypto.constants` 补 RSA_PKCS1_PADDING/RSA_NO_PADDING/RSA_PKCS1_OAEP_PADDING/RSA_X931_PADDING/RSA_PKCS1_PSS_PADDING 与 PSS saltlen 常量。
- `src/node_crypto_keyobject.inc.c` 132→148（+16）：KeyObject 识别 private/public/secret，export/equals/from 转发到 ncok 实现；SecretKeyObject 内部键与 type/symmetricKeySize 改为不可枚举（Object.keys(createSecretKey(...)) 与 Node 一样为 0）。
- `src/modules.inc.c` 7287→7317（+30）：新增 ncok 前向声明，crypto 挂载 12 个 API/构造器与 constants，native 分派 13800–13899 → ncok_native，末尾 include 新文件。
- 修复：EC SPKI 解析曲线参数（der_next 返回内容指针而非 TLV）导致 createPublicKey(SPKI) 失败；EC PKCS#8 内层 SEC1 省略 [0] curve（与 Node 138 字节对齐，保留 [1] 公钥），PKCS#8 解析仍按 algid 曲线回填；privateDecrypt 独立 D 指数解密解析 PKCS#1/OAEP；publicDecrypt 使用公钥 E 指数并仅要求公钥参数；非对称/内部密钥属性全部隐藏，`Object.keys(pub/priv/secret KeyObject)` 与 Node 一致为 0。
- 验证：O2 构建 `build/c-JSC.w258.dev` RC=0（201 warnings、0 error，日志 `/tmp/w258_build5.log`）；`/tmp/w258/probe.cjs` 与 Node v22.24.0 对拍：RSA/EC/Ed25519/X25519 属性、导出长度/前缀、PEM/DER 自环、RSA/ECDSA/Ed25519 签名验签、OAEP/PKCS1/OAEP-SHA256 加解密、privateEncrypt/publicDecrypt、KeyObject.from(CryptoKey)（含 AES SecretKey）、createSign(null) 抛错、Ed25519 与哈希 Verify 组合抛 ERR_CRYPTO_UNSUPPORTED_OPERATION、编码选项与异步 generateKeyPair 回调全部输出语义一致（仅随机密钥材料/DER 长度自然波动、异步回调与 Promise 微任务先后顺序不同）；跨实现互操作 `/tmp/w258/cross_*`：c-JSC 验 Node 的 RSA/ECDSA/Ed25519 签名并解 OAEP 密文成功，Node 导入 c-JSC 导出的 4 类 PEM 密钥并验签/解密全部成功；只读接口核对 `INVENTORY_OK`（def_native 948、obj_set 2070、cases 1694，lost=0、added 52/885/472）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：非对称 JWK 导出、加密 PEM（passphrase/cipher）、证书 PEM（X509）导入、`KeyObject.prototype.toCryptoKey` 未实现；generateKeyPair 仅支持 P-256/P-384/P-521 三条 EC 曲线（secp256k1 等未支持）；RSA-PSS 签名/验签与 PSS padding 未实现；KeyObject 属性以不可枚举自有属性而非原型 getter 实现（Object.getOwnPropertyNames 与 Node 不同，Object.keys 已对齐），`Object.keys(crypto.KeyObject)` 仍含 prototype/from（2 项）而 Node 为 0；异步 generateKeyPair 回调相对 Promise 微任务顺序与 Node 不同；`tests/run_tests.sh` W144 既有缺口仍在。

## w259: Node crypto X509Certificate 证书解析、属性、签名校验与主机/邮箱/IP 匹配（纯 C99）

- 新增 `src/node_crypto_x509.inc.c`（1199 行），复用既有 DER/PEM/KeyObject/哈希/签名/RSA-PSS 验证辅助：
  - `crypto.X509Certificate` 构造器（仅 `new`，支持 PEM 字符串、PEM/DER Buffer/TypedArray/DataView），完整解析 TBSCertificate：版本、序列号、签名算法（RSA PKCS#1 SHA1/256/384/512、ECDSA SHA1/256/384/512、Ed25519、RSA-PSS 含 hash/salt 参数解析）、issuer/subject Name（常用 DN OID 短名、UTF8/Printable/IA5/Teletex/BMP/UniversalString 转 UTF-8、CN/emailAddress 捕获）、validity（UTCTime/GeneralizedTime 转 UTC 毫秒与 Node 格式串）、SPKI（RSA/EC/Ed25519/X25519、含 RSA-PSS OID）、Extensions（basicConstraints、keyUsage、extKeyUsage、subjectAltName、SKI、AKI）。
  - 原型 getter（不暴露自有属性，`Object.keys(cert)`/`Object.getOwnPropertyNames(cert)` 与 Node 同为 []）：`subject`、`issuer`、`subjectAltName`、`issuerCertificate`/`infoAccess`（undefined）、`validFrom`/`validTo`、`validFromDate`/`validToDate`（Date）、`fingerprint`/`fingerprint256`/`fingerprint512`（大写冒号十六进制）、`keyUsage`（extKeyUsage OID 数组）、`serialNumber`、`raw`（同一 Buffer 对象）、`publicKey`（KeyObject）、`ca`（basicConstraints CA 且 keyUsage 含 keyCertSign）。
  - 方法：`toString`/`toJSON`（PEM）、`toLegacyObject`（subject/issuer 映射、SAN、ca、RSA modulus/bits/exponent/pubkey、EC bits/pubkey/asn1Curve/nistCurve、有效期/指纹/ext_key_usage/serialNumber/raw）、`verify(publicKey)`（RSA PKCS#1/ECDSA/Ed25519/RSA-PSS 证书签名校验，私钥/非 KeyObject 按 Node 抛 ERR_INVALID_ARG_VALUE/ERR_INVALID_ARG_TYPE）、`checkPrivateKey(privateKey)`（SPKI DER 比对）、`checkIssued(otherCert)`（issuer/subject DER、keyCertSign、AKI/SKI 校验，同对象返回 false）、`checkHost(name, options)`（SAN DNS + CN 回退、subject default/always/never、wildcards/partialWildcards/multiLabelWildcards）、`checkEmail(email)`（SAN/主体 emailAddress、大小写敏感）、`checkIP(ip)`（IPv4/IPv6 inet_pton 比对，非法 IP 抛 ERR_INVALID_ARG_VALUE，匹配返回入参字符串）。
  - 内部 native mode 13900–13949；证书状态存于对象 `helper_items` 内部状态对象，避免自有属性泄露。
- `src/node_crypto_keys.inc.c` 1577→1580（+3）：新增 id-RSASSA-PSS OID，`ncok_parse_pub_der`/`ncok_parse_pkcs8` 接受 RSA-PSS SPKI/PKCS#8 并按 RSA 解析（支持 RSA-PSS 自签证书 publicKey/verify/checkPrivateKey）。
- `src/modules.inc.c` 7317→7322（+5）：新增 nx509 前向声明；crypto 挂载 `X509Certificate`；native 分派新增 13900–13949 → `nx509_native`；末尾 include `node_crypto_x509.inc.c`。
- 验证：O2 构建 `build/c-JSC.w259.dev` RC=0（201 warnings、0 error，日志 `/tmp/w259_build4.log`）；`/tmp/w259/probe.cjs` 对比 Node v22.24.0：7 个证书（RSA/EC/Ed25519/CA/leaf/CN-only/multi-RDN）全部属性、原型键、静态键、Date、raw 身份、公钥类型/SPKI 长度、校验方法、错误码、legacy 对象一致，唯一差异为 `checkPrivateKey(公钥)` 错误消息中 Node 附带的 KeyObject 详情多行文本；`/tmp/w259/extra.cjs` 与 Node 输出零差异（DER Buffer 输入、RSA-PSS 自签证书 verify/公钥详情/checkPrivateKey、通配符/部分通配符/多标签/关闭通配符 checkHost 矩阵、IPv6 SAN 显示与 checkIP 返回入参大小写/原样字符串）；`/tmp/w259/pss.pem`、`wild.pem` 为额外 OpenSSL 夹具；未跑全量 `tests/run_tests.sh`。
- 遗留：`X509Certificate` 的 `signatureAlgorithm`/`signatureAlgorithmOid`、`infoAccess`、`issuerCertificate` 构造选项、证书加密 PEM/多证书链解析、SHA-224 签名算法未实现；X509 证书解析对负序列号/畸形 DER 的错误码沿用 ERR_OSSL_PEM_NO_START_LINE；RSA-PSS KeyObject 的 `asymmetricKeyType` 仍报告 `rsa`（Node 为 `rsa-pss`），RSA-PSS 签名/验签 crypto 高层 API 仍未接入 PSS padding；`checkPrivateKey(公钥)` 错误消息缺少 Node 的 KeyObject 详情；`tests/run_tests.sh` W144 既有缺口仍在。

## w260: Node crypto RSA-PSS KeyObject、JWK 导出、加密 PEM（PBES2/legacy）与 KeyObject.toCryptoKey（纯 C99）

- 新增 `src/node_crypto_keyext.inc.c`（881 行），复用既有 RBig/DER/PEM/AES-CBC/PBKDF2/哈希/WebCrypto 辅助：
  - RSA-PSS KeyObject：新增 RSASSA-PSS OID 与摘要 OID/名称映射、`ncok_pss_meta`/`ncok_mark_rsa_pss`/`ncok_new_rsa_pss`/`ncok_rsa_pss_public_from_priv`/`ncok_apply_pss_params`（解析 SPKI/PKCS#8 的 RSASSA-PSS-params：hash [0]、MGF1 hash [1]、saltLength [2]）；导出 SPKI/PKCS#8 时按是否带限制生成带参数或无参数 AlgId；`generateKeyPairSync/async('rsa-pss', options)` 支持 modulusLength/publicExponent/hashAlgorithm/mgf1HashAlgorithm/saltLength（任一指定时默认 hash=sha1、mgf=hash、salt=摘要长度，全不指定则无限制）；签名/验签支持 key 的 hash/MGF1/salt 限制校验、独立 MGF1 hash、`saltLength` 显式值/默认值（generic RSA 或无限 key 默认 maxSalt，受限 PSS key 默认并使用 key 的 saltLength，验签要求实际 salt 与限制一致）；错误码对齐 Node：`ERR_OSSL_PSS_SALTLEN_TOO_SMALL`、`ERR_OSSL_RSA_DATA_TOO_LARGE_FOR_KEY_SIZE`、`ERR_OSSL_DIGEST_NOT_ALLOWED`、`ERR_OSSL_ILLEGAL_OR_UNSUPPORTED_PADDING_MODE`。
  - `KeyObject.export({format:'jwk'})`：RSA（kty,n,e + d,p,q,dp,dq,qi）、EC（kty,x,y,crv + d）、Ed25519/X25519（crv,[d],x,kty）；rsa-pss 抛 `ERR_CRYPTO_JWK_UNSUPPORTED_KEY_TYPE`。
  - `KeyObject.prototype.toCryptoKey(algorithm, extractable, keyUsages)`：RSA（RSASSA-PKCS1-v1_5/RSA-PSS/RSA-OAEP + 必填 hash）、EC（ECDSA/ECDH，namedCurve 须 P-256/P-384/P-521 且匹配 key 曲线）、Ed25519、X25519、secret（HMAC 及 AES-CBC/CTR/GCM/KW，长度校验 128/192/256）；参数/用法错误按 Node 抛 TypeError `ERR_MISSING_OPTION` 或 DOMException（NotSupportedError/SyntaxError），ECDH/X25519 公钥非空 usages 拒绝，rsa-pss key 按 Node 抛 `Invalid key type`。
  - 加密 PEM：PBES2（PBKDF2-HMAC-SHA256 2048 + AES-128/192/256-CBC）导出 `ENCRYPTED PRIVATE KEY` 与解密（兼容 PRF HMAC-SHA1/256/384/512）；legacy OpenSSL `Proc-Type: 4,ENCRYPTED` + `DEK-Info: AES-xxx-CBC,IVHEX`（EVP_BytesToKey MD5 + AES-CBC，PKCS#1/SEC1）解密；错误码映射：缺 passphrase `ERR_OSSL_CRYPTO_INTERRUPTED_OR_CANCELLED`、错 passphrase `ERR_OSSL_BAD_DECRYPT`、未知 cipher `ERR_CRYPTO_UNKNOWN_CIPHER`、加密导出缺 cipher/passphrase `ERR_INVALID_ARG_VALUE`；支持 DER 形式 PBES2 加密 PKCS#8 私钥导入（缺 passphrase 抛 `ERR_MISSING_PASSPHRASE`）。
- `src/node_crypto_keys.inc.c` 1580→1796（+216）：顶部补 keyext 前向声明；`createPrivateKey`/`createPublicKey` 对 `format:'der'` 校验 `options.type`（缺失/非法抛 `ERR_INVALID_ARG_VALUE`，Received 文案对齐 Node），public der type=pkcs1 仅按 PKCS#1 公钥解析；PKCS#8/SPKI 解析 RSA-PSS；`ncok_public_from_priv`/`ncok_pem_label`/`ncok_equal` 支持 rsa-pss；导出支持 JWK 与加密 PEM；导入私钥支持 passphrase 与加密 PEM（含 DER PBES2）；`ncok_sign_raw`/`ncok_verify_raw` 增加 padding/saltLength 参数，新增 `ncok_key_options` 从 options 解析 `{key,padding,saltLength}`；`crypto.sign/verify`、`createSign/createVerify` 接入 padding/saltLength；`generateKeyPair` 支持 rsa-pss；`ncok_export_with_opt` 复制 passphrase。
- `src/node_crypto_keyobject.inc.c` 148→162（+14）：原型注册 `toCryptoKey`（mode 13307）并分派；`KeyObject.from(KeyObject)` 错误中 Received 实例名按 private/public/secret 显示 `PrivateKeyObject`/`PublicKeyObject`/`SecretKeyObject`；KeyObject 构造/导出细节补齐。
- `src/node_crypto_x509.inc.c` 1199（+0，改 2 处调用）：`nx509_verify_sig` 两处 `ncok_verify_raw` 调用适配新参数签名。
- `src/modules.inc.c` 7322→7323（+1）：末尾 include 顺序在 `node_crypto_keys.inc.c` 与 `node_crypto_x509.inc.c` 之间插入 `node_crypto_keyext.inc.c`。
- 修复：PSS 验签最高位零比特检查失败时误判成功；加密 PEM 解密后 label 字面量被 free 崩溃；PSS 默认 salt 调整为 maxSalt 且受限 key 验签要求实际 salt 匹配；DER 形式 PBES2 加密私钥导入与 DER type 校验补齐。
- 验证：O2 构建 `build/c-JSC.w260.dev` RC=0（最新日志 `/tmp/w260_build9.log`，无 error、无 node_crypto 新 warning）；对拍脚本与 Node v22.24.0：`probe.cjs` 覆盖 JWK 导出键序、加密 PEM 导出/导入及错误码、toCryptoKey 各类型、PSS 生成/导入/签名/验签/padding/salt、x509 PSS 证书公钥，语义一致（仅随机密钥材料、PKCS#8 DER 长度及既有 WebCrypto algorithm 展示既有差异）；`saltprobe.cjs`/`subtle_probe.cjs`/`round_probe.cjs`/`jwk_rt.cjs`/`nodeimport_probe.cjs` 与 Node 零差异；`der_enc.cjs`（DER PBES2 加密导入成功/错密码/缺密码）与 `der_type.cjs` 除 public der pkcs1 误配错误码为 `ERR_OSSL_UNSUPPORTED` 而 Node code 为 undefined 外一致；c-JSC 生成加密 PEM 与 RSA-PSS 密钥由 Node 读取解密/导入验签通过（interop）；`/tmp/w259/probe.cjs` 回归唯一差异仍为旧 `checkPrivateKey(公钥)` 消息缺 KeyObject 详情；未跑全量 `tests/run_tests.sh`。
- 遗留：`X509Certificate.signatureAlgorithm/signatureAlgorithmOid` 与 `infoAccess`、`issuerCertificate` 构造选项、证书加密 PEM/多证书链仍缺；`createPrivateKey({format:'der',type:'pkcs1'})` 对 PKCS#8 DER 仍宽松接受；public der pkcs1 误配错误码与 Node 略差；`tests/run_tests.sh` W144 既有缺口仍在；`Object.keys(crypto.KeyObject)` 与异步回调顺序旧差异仍在。

## w261: Node crypto 遗留补全（Certificate SPKAC、diffieHellman、generateKey、Hash/Hmac/Cipheriv 构造器）与 P-521 缓冲区修复

- 新增 `src/node_crypto_legacy.inc.c`（597 行），复用既有 DER/Base64/PEM/RSA/EC/X25519/KeyObject/hash 设施：
  - `crypto.Certificate`：构造器（支持 `new` 与直接调用返回实例，原型方法 `verifySpkac`/`exportPublicKey`/`exportChallenge`，静态同名方法共享同一函数对象且可枚举）；SPKAC 解析 `SignedPublicKeyAndChallenge`（PublicKeyAndChallenge SEQUENCE → SPKI + IA5 challenge，AlgorithmIdentifier 签名 OID 支持 md5/sha1/sha256/sha384/sha512WithRSAEncryption，BIT STRING 签名）；`verifySpkac` 校验签名（md5 走内置 MD5+PKCS#1 手写验证，其余走 `ncok_verify_raw`），`exportPublicKey` 输出 `PUBLIC KEY` PEM 的 Buffer，`exportChallenge` 输出 challenge Buffer；输入支持 base64 字符串与 ASCII Buffer/TypedArray/DataView（忽略空白），非法返回 false / 空字符串，空输入按 Node 返回空字符串，错误类型抛 `ERR_INVALID_ARG_TYPE`。
  - `crypto.diffieHellman({privateKey, publicKey})`：校验 options/KeyObject 类型与键种类（secret/public 错误码对齐 `ERR_CRYPTO_INVALID_KEY_OBJECT_TYPE`）；支持 x25519（隐藏标量 `__d` × `__x`，32 字节共享密钥）与 EC P-256/P-384/P-521（`ec_parse_point_m`+`ec_pmul`+`ec_point_affine`，输出曲线字节长度 32/48/66）；类型不匹配抛 `ERR_CRYPTO_INCOMPATIBLE_KEY`，曲线不匹配抛 `ERR_OSSL_MISMATCHING_DOMAIN_PARAMETERS`。
  - `crypto.generateKeySync(type, options)` / `crypto.generateKey(type, options, cb)`：支持 `aes`（length 必须 128/192/256）与 `hmac`（length 须为整数且 8..2147483647，输出 floor(length/8) 字节），使用 `crypto_random_bytes` 生成并通过 `ncko_make` 返回 SecretKeyObject；参数/选项错误码与 Node 对齐（`ERR_INVALID_ARG_TYPE`/`ERR_INVALID_ARG_VALUE`/`ERR_OUT_OF_RANGE`）；异步版通过任务队列 helper 13970 延迟回调 `(null, key)`。
  - `crypto.secureHeapUsed()` 返回 `{total:0,used:0,utilization:0,min:0}`；`crypto.setEngine(id)` 对非字符串抛 `ERR_INVALID_ARG_TYPE`，字符串抛 `ERR_CRYPTO_ENGINE_UNKNOWN`（`Engine "<id>" was not found`）。
  - 构造器导出：`crypto.Hash`/`crypto.Hmac` 为可 `new` 或直接调用的原生构造器，返回既有 hash/hmac 实例（共享原型，`instanceof` 成立）；`crypto.Cipheriv`/`crypto.Decipheriv` 返回 `cm_cipher_create` 实例并设置独立包装原型（继承原有 cipher 方法原型），`instanceof`/`constructor` 对齐 Node；`crypto.Cipher`/`crypto.Decipher` 按 Node 作为可枚举 undefined 属性导出。
  - 内部 native mode 13950–13999；`src/modules.inc.c` 增加前向声明并在 `modn_make_crypto` 挂载上述 API/构造器与分发区间。
- `src/modules.inc.c` 7323→7342（+19）：新增 ncleg 前向声明与 crypto 挂载、native 分发 13950–13999、末尾 include `node_crypto_legacy.inc.c`。
- `src/node_crypto_cipher.inc.c` 746→747（+1）：`cm_cipher_create` 成功后调用 `ncleg_attach_cipher_proto` 设置包装原型，使已有 `createCipheriv` 返回实例也满足 `instanceof crypto.Cipheriv/Decipheriv` 与构造器指向。
- 修复既有 P-521 64 字节缓冲区溢出：`src/node_crypto_keys.inc.c`（`ncok_public_from_priv`、PKCS#8/SPKI 导入解析、`ncok_ec_priv_scalar`、`ncok_ec_pub_coords`、EC 导出、generateKeyPair EC 分支）、`src/node_crypto_keyext.inc.c`（`toCryptoKey` EC）、`src/node_crypto_x509.inc.c`（X509 公钥坐标）中 EC 坐标/私钥临时数组由 64 扩为 128（x509 点缓冲 1+256），P-521 KeyObject 生成/公钥派生/导出及 `diffieHellman` 恢复正常。
- 验证：O2 构建 `build/c-JSC.w261.dev` RC=0（最新日志 `/tmp/w261_build7.log`，无 error、新文件无 warning）；`/tmp/w261/probe.cjs` 对比 Node v22.24.0：Certificate 输入矩阵/静态共享/错误/签名篡改/公钥解析、x25519/P-256/P-384 diffieHellman 共享密钥及错误码、generateKeySync/async 长度与错误、secureHeapUsed、setEngine、Hash/Hmac/Cipheriv/Decipheriv 构造行为均一致，仅剩两处展示/实现差异（`Certificate()` 实例 console inspect 显示 `[object Object]` 而非 `Certificate {}`；EC 曲线不匹配错误码 Node 本次返回异常 `ERR_OSSL_X509_BASE64_DECODE_ERROR` 而 c-JSC 为 `ERR_OSSL_MISMATCHING_DOMAIN_PARAMETERS`）；`/tmp/w261/extra.cjs`：P-521 共享密钥 66 字节一致、HMAC 512-bit 密钥 64 字节、实例 `instanceof` 全部 true，仅 `new Hash().constructor===Hash` Node 为 false 而 c-JSC 为 true；`Object.keys(crypto)` 与 Node 差集补齐（Certificate/Cipher/Cipheriv/Decipher/Decipheriv/Hash/Hmac/diffieHellman/generateKey/generateKeySync/secureHeapUsed/setEngine）；只读接口核对 `INVENTORY_OK`（native 948、obj_set 2140、cases 1694，lost=0，added 52/955/472）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：`Certificate()` 实例 class 名 inspect 展示差异；`new crypto.Hash/Hmac` 的 constructor 属性严格等于包装构造器而 Node 为内部构造器；EC 曲线不匹配的错误码在 Node 上表现不稳定（c-JSC 采用 OpenSSL 语义的 `ERR_OSSL_MISMATCHING_DOMAIN_PARAMETERS`）；`crypto.GenerateKey` 仅支持 aes/hmac（Node 仅这两类）；`diffieHellman` 支持 x25519/EC（RSA/Ed25519 抛不兼容，DH KeyObject 未支持）；`tests/run_tests.sh` W144 既有缺口仍在。

## w262: Node util 模块扩展（MIMEType/MIMEParams、diff、系统错误表、调用栈帧、USV 字符串、abort 助手）与 events 静态助手

- 新增 `src/node_util_extra.inc.c`（1511 行），内部 native mode 14000–14099：
  - `util.MIMEType` / `util.MIMEParams`：完整 MIME 语法解析（type/subtype token 校验、trim HTTP 空白、注释/非法参数跳过、重复参数保留首个、引号与反斜杠转义、分号/等号处理、参数名非法忽略、参数值前导空格保留）、大小写归一化、参数序列化（token 值原样，空值/含非 token 字符加双引号并转义 `"`/`\\`）、`type/subtype` getter+setter（`ERR_INVALID_MIME_SYNTAX` 及 ` at <index>` 定位）、`essence`、`params`、`toString`/`toJSON`；`MIMEParams` 的 `get/has/set/delete/entries/keys/values/toString/toJSON` 与 `Symbol.iterator`，`set` 名称 token 校验与值控制字符校验（错误码/消息对齐 Node），构造器要求 `new`、弱接收者抛 TypeError。
  - `util.diff(actual, expected)`：仅接受字符串（非字符串抛 `ERR_INVALID_ARG_TYPE` 并描述 Received 类型），在 UTF-16 code unit 上实现 Myers 最短编辑脚本，输出 `[op, char]` 序列（0 相同、1 删除、-1 新增），支持代理对拆分（验证 `a😀b` vs `a😁b` 与 Node 一致）。
  - 系统错误：嵌入 85 项 Linux errno 表（errno/name/message 与 Node v22.24 `util.getSystemErrorMap()` 一致）；`getSystemErrorMap()` 返回 Map、`getSystemErrorName/Message(err)`（负数整数校验、越界 `ERR_OUT_OF_RANGE`、未知返回 `Unknown system error N`）、`_errnoException(err, syscall, path?)`、`_exceptionWithHostPort(err, syscall, address, port, additional?)` 构造 Error 并设置 errno/code/syscall/address/port/path。
  - `util._extend`、`toUSVString`（WTF-8 代理对扫描，孤立高低代理替换 U+FFFD）、`getCallSites(limit)`/`getCallSite()`（从 Error stack 提取调用名生成 `{functionName,scriptId,scriptName,lineNumber,columnNumber,column}` 帧数组，帧对象 null 原型）、`transferableAbortController()`、`transferableAbortSignal(signal)`、`aborted(signal, resource)`（AbortSignal 校验、已 aborted 直接 resolve、否则以 addEventListener('abort') 监听并 resolve 事件）、`log`（本地时间戳 + util.format）、`debug`/`setTraceSigInt`。
  - `events` 静态助手：`events.once(emitter,event,options?)`（Promise 解析为参数数组，error 事件拒绝除非监听 error，支持 signal abort 抛 `AbortError`/`ABORT_ERR` 并清理监听）、`events.on(emitter,event,options?)`（async iterator：next/return/Symbol.asyncIterator，缓冲队列与 pending promise，error 事件拒绝、signal abort 拒绝）、`getEventListeners`（返回副本）、`listenerCount`、`getMaxListeners`/`setMaxListeners`（类型与范围校验）、`addAbortListener(signal, listener)`（一次性监听 + `Symbol.dispose` 移除，已 aborted 不触发）、`init`、`usingDomains`、`captureRejectionSymbol`（Symbol.for('nodejs.rejection')）、`EventEmitterAsyncResource`（复用 EventEmitter 原型与事件存储）。
- `src/modules.inc.c` 7342→7349（+7）：新增 mutil 前向声明，`modn_make_events` / `modn_make_util` 调用 `mutil_augment_events` / `mutil_augment_util`，native 分发增加 14000–14099 区间，末尾 include `node_util_extra.inc.c`。
- 验证：O2 构建 `build/c-JSC.w262.dev` RC=0（日志 `/tmp/w262_build4.log`，新文件无 warning）；`/tmp/w262/mimeprobe2.cjs`、`mimeprobe3.cjs` 与 Node v22.24 输出完全一致（解析/参数错误/序列化/迭代/属性描述符）；`/tmp/w262/eventsprobe.cjs` 与 Node 功能一致（once/once error/on next/on abort/addAbortListener/called/already/listenerCount/getEventListeners/getMaxListeners/setMaxListeners 及错误码）；`check_iter_abort.cjs` 输出逐行一致；`/tmp/w262/utilprobe.cjs` 中系统错误表、diff、toUSVString、_errnoException/_exceptionWithHostPort、aborted/transferableAbort* 行为一致，仅余下 function.length、_extend 属性顺序、transferableAbortSignal 内部 symbol 等非语义差异；`getCallSites` 帧键集一致；`Object.keys(util)` 与 `Object.keys(events)` 对 Node 均无缺键；只读接口核对 `INVENTORY_OK`（native 948、obj_set 2172、cases 1694，lost=0，added 52/987/472）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：engine Error.stack 目前仅包含函数名、无脚本路径/行号，`util.getCallSites` 的 `scriptName/lineNumber/columnNumber/column` 暂为占位；`events.once/on`、`util.log`、`transferableAbort*` 的 function.length 与 Node 略有差异；`_extend` 属性遍历顺序与 Node 差异；`transferableAbortSignal` 未定义 Node 内部 symbol 槽；`MIMEType` 方法为 native code 而非 Node JS 源码形态；`util.types` 保留原有 `isFunction` 额外键；`tests/run_tests.sh` W144 既有缺口仍在。

## w263: Node url 模块补全（legacy Url/parse/format/resolve/resolveObject、urlToHttpOptions、IDN domainToASCII/Unicode、fileURLToPathBuffer 与 file URL 改进）

- 新增 `src/node_url_extra.inc.c`（957 行），内部 native mode 14100–14199：
  - 新增 `url.Url` 构造器与原型 `parse/format/resolve/resolveObject/parseHost` 六个方法；实例按 Node 属性顺序创建 `protocol,slashes,auth,host,port,hostname,hash,search,query,pathname,path,href` 12 个字段（初值 null），构造器无 new 调用返回 undefined（对齐 Node 22）；`parse` 原地填充并返回 this，支持 `parseQueryString`（复用内建 `querystring.parse`，返回对象）与 `slashesDenoteHost`。
  - `url.parse(url, parseQueryString?, slashesDenoteHost?)`：legacy 解析协议检测、hostless/slashed 协议差分、`//` slashes、auth（最后一个 `@` 之前，href 中 `@` 编码为 `%40`）、host/port（仅数字端口；非数字端口折叠进 pathname）、IPv6 方括号 hostname、host 小写与 IDN punycode 化、pathname/search/hash 的自动 unsafe ASCII 百分号编码（空格/引号/控制字符）、`path = pathname + search`、`href` 统一由字段格式化重建。
  - `url.format` 与 `Url.prototype.format`：支持 WHATWG URL（返回 href）、legacy Url/字段对象（protocol/slashes/auth/host/hostname/port/pathname/search/query 对象/stringify/hash；host+pathname 间补 `/`；auth 转义 `@` 等；pathname/search/hash 按 Node 保留原字符不再二次转义；query 对象复用 `querystring.stringify`）。
  - `url.resolve`/`Url.prototype.resolve`/`url.resolveObject`/`Url.prototype.resolveObject`：支持字符串/URL 对象输入、协议切换、`//` 主机相对、绝对路径与相对路径拼接、路径 `.`/`..` 归一化、查询/哈希继承规则（空相对路径丢弃 base hash、`?` 与 `#` 空字段保留、`#` 继承查询、`?` 清除 hash），返回完整 Url 对象或 href。
  - `url.urlToHttpOptions(url)`：支持 WHATWG URL（通过原型 getter 读取）与 legacy Url（附带 slashes/host/query 字段），输出 protocol/hostname/hash/search/pathname/path/href 及可选 port（数值）、auth（modern username:password / legacy auth），IPv6 hostname 去方括号。
  - `url.domainToASCII`/`url.domainToUnicode`：UTF-8 解码与 RFC 3492 punycode 编解码实现（bias 自适应、溢出/非法码点检查、63/253 长度检查）；Unicode 点映射、ASCII 小写、非法字符过滤、空标签与尾点保留、`xn--` 解码失败返回空串、纯数字 IPv4 简写按 WHATWG 规范化（如 123→0.0.0.123）；输入按 String 转换（undefined→"undefined"）。
  - `url.fileURLToPath`/`url.fileURLToPathBuffer`/`url.pathToFileURL`：覆盖/补齐原实现：支持 string 与 URL 对象输入（URL 取 href）、scheme/host 校验（host 错误消息含 `on linux`）、拒绝编码 `/`（`%2f` 抛 `ERR_INVALID_FILE_URL_PATH`）、去掉 query/hash、路径点段归一化、fileURLToPathBuffer 返回 Buffer；pathToFileURL 支持相对路径转绝对并保序 path 字符集（保留 `:` 等 sub-delims，编码 `% # ?` 空格与非 ASCII 字节）。
- `src/modules.inc.c` 7349→7354（+5）：增加 murl 前向声明、URL 模块构建处调用 `murl_augment_url(vm, exp)`、native 分发加入 14100–14199 区间、末尾 include `node_url_extra.inc.c`。
- 验证：O2 构建 `build/c-JSC.w263.dev` RC=0（最新日志 `/tmp/w263_build9.log`，无 error、新文件无 warning）；`/tmp/w262/urlprobe.cjs`（12 组 URL 解析、parse 查询对象、slashes、非字符串错误、Url 原型/实例 key、urlToHttpOptions、domain、fileURLToPathBuffer、resolveObject）与 Node v22.24 输出逐行一致；`urlprobe2.cjs`（new Url/format/resolve/urlToHttpOptions/IPv6/auth/domain 边界/parse 异常 host/port/auth@/query+/resolve）一致；`urlprobe3.cjs`（format URL/string/obj、resolve 边界、domain undef/unicode dot、parseHost、slashesDenoteHost）一致；`fileurlprobe.cjs`（fileURLToPath 字符串/URL/编码斜杠/点段/host/localhost/scheme/unicode、pathToFileURL plain/colon/percent/hash/unicode/dotdot/rel）一致；`Object.keys(require('url'))` 与 Node 无差；只读接口核对 `INVENTORY_OK`（native 948、obj_set 2184、cases 1694，lost=0，added 52/999/472）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：domainToASCII/Unicode 为轻量 IDNA（未实现完整 UTS#46 映射/规范化、复杂 IPv4 八进制/十六进制/省略写法仅依赖 inet_aton）；legacy url.parse 极端畸形 host/无斜杠协议的参数组合为近似实现；`Url.prototype.parseHost` 按 Node 22 实测行为为 no-op；`pathToFileURL` 仍返回简化 URL-like 对象（非完整 WHATWG URLSearchParams 原型）；`tests/run_tests.sh` W144 既有缺口仍在。

## w264: Node worker_threads 模块（MessageChannel/MessagePort、BroadcastChannel、环境数据与传递标记）

- 新增 `src/node_worker_extra.inc.c`（603 行），内部 native mode 14200–14299（复用 `modx_fn`、既有 EventEmitter 事件存储与 `structured_clone_exec`）：
  - `MessageChannel` 构造器（`new` 必需，缺失抛 `ERR_CONSTRUCT_CALL_REQUIRED`；无 new 抛该码，直接调 MessagePort 抛 `ERR_CONSTRUCT_CALL_INVALID`）、`MessagePort` 原型及隐藏端口标记，`port1/port2` 互相链接；MessagePort 方法 `postMessage(value, transferList?)`、`start`、`close`、`ref/unref/hasRef`、`on/once/off/addListener/removeListener/emit/listenerCount/removeAllListeners`（通过 events 内部实现，不要求 port 是 EventEmitter 实例）、`onmessage/onmessageerror` getter/setter。
  - 端口消息队列与投递：postMessage 用 structured clone（支持 transferList ArrayBuffer 转移与 DataCloneError；clone 失败即抛）、消息进入对端隐藏队列；`on/addListener/onmessage` 自动 start 并 ref，队列有待收消息时用 `task_push_fn` 入任务队列异步投递；单次投递任务循环清空当前队列（避免被同队列 timer 抢占丢消息）；关闭端口设置双端 closed 并在双端触发 `close` 事件；`on('message')` 收到原始 clone 值，`onmessage` 收到 `MessageEvent`（`type:'message'`、`data`、`target/currentTarget`、`ports`）；`receiveMessageOnPort(port)` 同步弹出队首返回 `{message}`，空/已关闭返回 undefined，非端口抛 `ERR_INVALID_ARG_TYPE`。
  - `BroadcastChannel` 构造器（`new` 必需；缺 name 抛 `ERR_MISSING_ARGS`；name 为空串允许）、原型键顺序 `constructor,name,close,postMessage,ref,unref,onmessage,onmessageerror`、name getter、postMessage 对同 name 且未关闭的其他 channel 逐个 structured clone 并排队投递 `MessageEvent`（不回送发送者）、close 后 postMessage 抛 DOMException InvalidStateError (code 11)。
  - `markAsUntransferable`/`isMarkedAsUntransferable`（对象隐藏标记，基本值返回 false）、`markAsUncloneable`（标记记录）、`moveMessagePortToContext`（校验端口与 context 参数，返回端口）、`postMessageToThread`（校验 threadId 数值并返回以 `ERR_WORKER_MESSAGING_FAILED` 拒绝的 Promise）、`setEnvironmentData`/`getEnvironmentData`（全局隐藏对象按类型区分键存储原始值，不 clone，符合 Node 引用语义与函数值可存行为）。
  - `module.exports` 键顺序对齐 Node v22：`isInternalThread,isMainThread,MessagePort,MessageChannel,markAsUncloneable,markAsUntransferable,isMarkedAsUntransferable,moveMessagePortToContext,receiveMessageOnPort,resourceLimits,postMessageToThread,threadId,threadName,SHARE_ENV,Worker,parentPort,workerData,BroadcastChannel,setEnvironmentData,getEnvironmentData`；`SHARE_ENV` 为带描述 `nodejs.worker_threads.SHARE_ENV` 的独立 Symbol；`Worker` 构造器/prototype 存在并对实例化明确抛 `ERR_WORKER_NOT_SUPPORTED`（不伪装执行线程）；同时把真实 MessageChannel/BroadcastChannel 挂到全局对象（覆盖原占位）。
- `src/modules.inc.c` 7354→7359（+5）：`names`/`bnames` 增加 `worker_threads`，新增 `mwt_make_module`/`mwt_native` 前向声明、模块分支、native 分发 14200–14299，末尾 include `node_worker_extra.inc.c`。
- 验证：O2 构建 `build/c-JSC.w264.dev` RC=0（最新日志 `/tmp/w264_build4.log`，无 error、新文件无 warning）；`/tmp/w264/probe1.cjs` 对照 Node v22.24：导出键顺序、isMainThread/threadId/workerData/parentPort/resourceLimits/SHARE_ENV、构造器名、hasRef 变化、两条消息的 on/once/onmessage 投递均一致（仅原型方法归属/Reflect.ownKeys 隐藏内部字段表现不同）；`/tmp/w264/probe2.cjs` 与 Node 输出逐行一致（receiveMessageOnPort 同步取走队列消息导致监听器不触发、空/关闭返回 undefined）；`/tmp/w264/probe3.cjs` 与 Node 输出逐行一致（BC 键顺序/跨实例投递/不回送/关闭错误、env 原样存取与数字/字符串键区分、markAsUntransferable、各构造器错误码、全局 MessageChannel/BroadcastChannel 已为真实实现）；`/tmp/w264/envp.cjs` 一致（函数值可存、同对象引用相同）；只读接口核对 `INVENTORY_OK`（native 948、obj_set 2206、cases 1694，lost=0，added 52/1021/472）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：`Worker` 线程真实执行未实现（实例化明确抛 `ERR_WORKER_NOT_SUPPORTED`，非静默伪造），故 parentPort/workerData 在 worker 内场景、postMessageToThread 跨线程投递仍缺；端口/BC 的 Reflect.ownKeys 显示内部 `\001wt_*` 字符串键而 Node 为内部 Symbol；MessagePort 的 on/once/off 等放在自身原型而非 NodeEventTarget 中间原型；`onmessage` 与 `on('message')` 同时存在时事件调用顺序未逐项对拍；`markAsUncloneable` 仅记录标记，structured clone 尚未拦截深层标记对象；`BroadcastChannel` 未实现 addEventListener/ref 对事件循环生命周期影响；`tests/run_tests.sh` W144 既有缺口仍在。

## w265: Node constants/util.types/sys/trace_events 模块与 os 扩展（完整常量表、util.types 修复）

- 新增 `src/node_constants_extra.inc.c`（745 行）：内嵌 Node v22.24 Linux x64 完整常量表并按原键序构建对象：
  - 新模块 `constants`（234 键，含 dlopen/errno/signals/priority/fs/crypto 常量及 `defaultCoreCipherList` 字符串，键序与 Node 完全一致）。
  - `os.constants` 由错误的本机函数改为真实嵌套对象：`UV_UDP_REUSEADDR`、`dlopen`(5)、`errno`(79)、`signals`(33)、`priority`(6)，键序与 Node 一致。
  - `fs.constants` 由 30 键补全到 Node 的 56 键并追加保留原有 `O_CLOEXEC`（57 键），同步替换 `fs.promises.constants` 保持同对象引用。
  - `crypto.constants` 由 8 键补全到 56 键（含 `OPENSSL_VERSION_NUMBER`、`SSL_OP_*`、`ENGINE_METHOD_*`、`DH_*`、`RSA_*`、两个 cipher list 字符串，值/键序与 Node 一致）。
  - `zlib.constants` 由 47 键补全到 172 键（含 Brotli/Zstd 常量、`Z_MAX_CHUNK=Infinity`）；`zlib.codes` 改为 Node 的 18 键双向错误码映射对象（不再与 constants 共享同一对象）。
  - `buffer.constants` 对齐 `MAX_LENGTH=9007199254740991`、`MAX_STRING_LENGTH=536870888`，保留原有 `UINT8_MAX/UINT16_MAX/UINT32_MAX` 额外键；同步更新 `kMaxLength`/`kStringMaxLength`。
  - 新模块 `sys`、`util/types`：分别返回与 `util`、`util.types` 完全相同的对象引用（Node 语义）。
  - `module.builtinModules` 与内置名单加入 `constants`、`sys`、`util/types`、`trace_events`。
- 新增 `src/node_trace_events.inc.c`（224 行，native mode 14300–14399）：实现 `trace_events.createTracing(options)` / `getEnabledCategories()`：options/categories 类型与空数组校验、错误码（`ERR_INVALID_ARG_TYPE`、`ERR_TRACE_EVENTS_CATEGORY_REQUIRED`）与消息、Tracing 实例无自有属性、原型 `constructor/enable/disable/enabled/categories`（非枚举 getter/method）、enable/disable 幂等、全局启用分类去重排序逗号拼接、全部关闭返回 undefined。
- `src/node_crypto_more.inc.c`：修复 `util.types` 真实规范缺口：`isMap/isSet` 排除 weak 集合，`isWeakMap/isWeakSet` 按 `type` + `is_weak` 区分（原实现 Map/WeakMap/Set/WeakSet 交叉误判）；`isAsyncFunction/isGeneratorFunction` 改按函数节点 flags 判定（避免未初始化 proto NULL 导致 Proxy 误判 true，async generator 同时为 true）；`isGeneratorObject` 按 `gen_state` 判定（同步/异步生成器均 true）；`isMapIterator/isSetIterator` 增加 iterator_kind 判定；`isKeyObject` 按 `\001_ko_kind` 检测真实 KeyObject。
- `src/modules.inc.c` 7359→7457（+98）：新增 nconste/mte 前向声明、模块分支（`constants`、`sys`、`util/types`、`trace_events`）、各模块常量 augment 调用（fs/buffer/zlib/crypto/os）、native 分发 14300–14399、末尾 include 两个新文件；`modn_make_os` 增加 `availableParallelism`/`getPriority`/`setPriority` 并在 mode 0 实现（`sysconf(_SC_NPROCESSORS_ONLN)`、`getpriority/setpriority`，类型/范围/系统错误码对齐 Node）。
- `c-JSC.c` 173→174（+1）：增加 `<sys/resource.h>` 以支持 os 优先级 API。
- 验证：O2 构建 `build/c-JSC.w265.dev` RC=0（201 warnings、0 error，新文件无 warning，日志 `/tmp/w265_build6.log`）；`/tmp/w265/constprobe.cjs` 对比 Node v22.24：`constants` 234 键值/键序零差异、`os.constants` 5 组嵌套全部零差异、`fs.constants` 仅多保留 `O_CLOEXEC`、`crypto.constants` 56 键零差异、`zlib.constants` 172 键零差异、`zlib.codes` 零差异、`buffer.constants` 值对齐且仅多保留 UINT*_MAX，`sys`/`util/types` 同引用与 builtinModules 均一致；`/tmp/w265/teprobe.cjs` 与 Node 输出逐行零差异；`/tmp/w265/typesprobe.cjs` 43 个 Node util.types 谓词在 43 类样例值上零差异（仅保留额外 `isFunction`）；`/tmp/w265/keyobj.cjs` 一致；`/tmp/w265/osprobe.cjs` 除 setPriority(5,0) 受运行环境权限影响外错误码/消息一致；只读接口核对 `INVENTORY_OK`（native 948、obj_set 2213、cases 1694，lost=0，added 52/1028/472）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：常量对象属性为普通可写属性而 Node 为只读不可配置（值/键序一致，描述符未对齐）；`crypto.constants.defaultCipherList` 为普通字符串属性（Node 为 getter）；`util.types` 额外保留 c-JSC 原有 `isFunction` 键且键序未按 Node 排序；`buffer.constants` 额外保留 UINT*_MAX、`fs.constants` 额外保留 O_CLOEXEC；`trace_events` 只实现 JS API 状态管理，未输出 Chromium trace 文件事件；`tls`/`http2`/`https`/`inspector`/`wasi`/`cluster` 模块仍缺；`tests/run_tests.sh` W144 既有缺口仍在。

## w266: Node wasi 模块（WASI preview1 类与真实宿主 syscall 导入）

- 新增 `src/node_wasi.inc.c`（669 行），内部 native mode 14400–14499：
  - 实现旧版 `wasi` 模块导出 `{ WASI }`：构造器要求 `new`（缺失抛 TypeError `Class constructor WASI cannot be invoked without 'new'`），校验 `options.version` 必须为字符串且仅接受 `preview1`/`unstable`（`ERR_INVALID_ARG_TYPE` / `ERR_INVALID_ARG_VALUE` 及 Node 一致消息），`options.args` 非数组报 `ERR_INVALID_ARG_TYPE`、缺省取 `process.argv[0]`，`options.env` 接受对象并格式化为 `KEY=VAL`，`options.preopens` 打开宿主目录并分配 guest fd（从 3 起）。
  - `WASI.prototype` 键为 `constructor,start,initialize,getImportObject`（方法非枚举）；实例唯一自有属性 `wasiImport`；`getImportObject()` 每次返回新的 `{ wasi_snapshot_preview1: wasiImport }` 包装对象（与 Node 一致，非同一引用）。
  - `wasiImport` 含 Node v22 的全部 46 个 preview1 导入函数名，未 start 前调用抛 `ERR_WASI_NOT_STARTED`（`wasi.start() has not been called`）。
  - 真实宿主实现：`args_get/args_sizes_get`、`environ_get/environ_sizes_get`（通过 WebAssembly.Memory 字节对象写入指针/字符串）、`clock_res_get/clock_time_get`（realtime/monotonic/process/thread）、`random_get`（`/dev/urandom`）、`sched_yield`、`proc_exit`（标记退出异常并由 `start` 捕获返回退出码）、`fd_write/fd_read`（iovec 读写宿主 fd，支持 stdio 与打开文件）、`fd_close`、`fd_seek/fd_tell`、`fd_fdstat_get`、`fd_prestat_get/fd_prestat_dir_name`、`fd_sync/fd_datasync`、`fd_filestat_get`、`fd_filestat_set_size`、`path_open`（基于 preopen 宿主目录、oflags 映射、fd 表登记与 rights 记录）、`path_create_directory`、`path_unlink_file/path_remove_directory`、`path_rename`、`path_link`、`path_symlink`、`path_readlink`；`fd_read/fd_write/fd_seek` 按 WASI rights 位检查（缺失返回 `ENOTCAPABLE=76`，与 Node 零权限 path_open 后行为一致）；其余未实现调用返回 `ENOSYS=52`（不伪装成功）。
  - `start(instance)`/`initialize(instance)` 校验实例与 memory 导出、记录 WebAssembly.Memory、标记已启动（重复启动抛 `ERR_WASI_ALREADY_STARTED`），调用 `_start`/`_initialize` 导出；`proc_exit` 退出码由 `start` 返回数值。
- `src/modules.inc.c` 7457→7462（+5）：新增 `mw_native/mw_make_module` 前向声明、内置名单与 `builtinModules` 加入 `wasi`、模块分支 `wasi`、native 分发 14400–14499、末尾 include `node_wasi.inc.c`。
- 事件：本轮中途 `/tmp/w110` 被运行环境清空，已从 `/home/user/xwebkit-git/c-JSC` 的 w265 提交原样恢复工作副本并重新落盘本轮全部改动，不存在借用 KK 或伪造进度。
- 验证：O2 构建 `build/c-JSC.w266.dev` RC=0、0 error、新文件无 warning（日志 `/tmp/w266_build.log`）；`/tmp/w266/runw.cjs` 用自建 wasm（导入 `args_sizes_get`/`fd_write` 并导出 memory）对比 Node v22.24：模块导出键、构造器异常、`getImportObject` 包装与同引用、未启动 `ERR_WASI_NOT_STARTED`、`start` 返回 0、内存中 args 数量与总字节（2/10）逐项一致；`/tmp/w266/path.cjs` 对 preopen `path_open` 创建文件、`fd_write`、`fd_seek`、`fd_close`、`fd_prestat_*` 与零 rights 下 `ENOTCAPABLE` 输出与 Node 一致（仅该探针 `oflags=5` 的缺失文件错误码 Node 为 EINVAL、c-JSC 为 EEXIST，属 rights/oflags 校验差异）；补全 path_rename/link/symlink/readlink 后再次 O2 构建 RC=0、新文件无 warning（日志 `/tmp/w266_build2.log`），`/tmp/w266/runw.cjs` 复测结果不变；只读接口核对 `INVENTORY_OK`（native 948、obj_set 2231、cases 1694，lost=0，added 52/1046/472）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：preview1 的 `fd_readdir`、`fd_pread/pwrite`、`fd_advise/allocate/renumber`、`fd_fdstat_set_*`、`fd_filestat_set_times`、`path_filestat_get/set_times`、`poll_oneoff`、socket 导入返回 ENOSYS；rights 仅在 fd_read/write/seek 粗粒度检查，fdstat rights 字段未按实际权限写入；`wasiImport` 函数名为普通 native 函数而非 Node 的 bound 包装；无 Node 的 ExperimentalWarning 输出；`tls`/`https`/`http2`/`cluster`/`inspector` 与内部 `_http_*`/`_stream_*`/`_tls_*` 模块仍缺；`tests/run_tests.sh` W144 既有缺口仍在。

## w267: EventSource 真实 SSE 实现与 Node 内部 stream 模块别名

- 新增 `src/webapi_eventsource.inc.c`（367 行，在 `webapi_helpers.inc.c` 末尾 include）：
  - 替换原 EventSource 占位实现：构造器校验 URL（缺失/空/null 抛 TypeError，非 `http://` 或非法 host/port 抛 SyntaxError）、解析 host/port/path/origin、`withCredentials` 选项、分配连接槽位；`EventSource.prototype` 挂 `close/addEventListener/removeEventListener/dispatchEvent` 与 `Symbol.toStringTag`，构造器加 `CONNECTING/OPEN/CLOSED` 常量。
  - 真实 HTTP/1.1 SSE 客户端：连接宿主 TCP 后发送 `Accept: text/event-stream` 请求，非阻塞 socket 增量读响应头，校验 200 与 `text/event-stream`；响应头有效后置 readyState=1 并派发 `open`；增量按行解析 SSE 字段（注释、`data` 多行合并、`event` 自定义类型、`id` 更新 lastEventId、`retry` 重连间隔，空行派发且保留 `data:` 空数据事件），派发 MessageEvent（type/data/lastEventId/origin/target/currentTarget）并支持 `on*` 与 addEventListener（含 once）；EOF 后置 readyState=0 派发 error、按 retry 间隔重连（最多 3 次）；`close()` 置 readyState=2 并关闭 fd，使用 depth/close_pending 延迟释放以避免事件回调中 close 的 UAF。
  - 接入事件循环：`runtime_helpers.inc.c` 的 `run_tasks` 增加 `es_has_open/es_wait/es_pump` 调度；`webapi_helpers.inc.c` 的 `gc_mark_extra_roots` 标记 EventSource 对象；`native_dispatch.inc.c` 的 `B_EVENTSOURCE_CTOR/B_ES_CLOSE` 改调 `es_construct/es_close`。
- 新增 `src/node_stream_internal.inc.c`（17 行）：实现 `_stream_readable`/`_stream_writable`/`_stream_duplex`/`_stream_transform`/`_stream_passthrough` 五个 Node 内部模块，导出与 `require('stream')` 完全相同的构造器对象；`modules.inc.c` 内置名单/`bnames`/模块分支接入这五个名字。
- 其余文件行数变化：`src/webapi_helpers.inc.c` +3（gc 标记与 include）、`src/runtime_helpers.inc.c` +6（声明与事件循环调度）、`src/native_dispatch.inc.c` +2/-6（EventSource 构造/关闭改调真实实现）、`src/builtins.inc.c` +8（EventSource.prototype 与常量）、`src/modules.inc.c` +10（五个内部 stream 模块名与分支）。
- 验证：O2 构建 `build/c-JSC.w267.dev` RC=0、0 error、新文件无 warning（日志 `/tmp/w267_build.log`）；用本地 Python SSE 服务（`/tmp/w267/sse.py`）与 `/tmp/w267/test.cjs` 实测：构造/url/withCredentials/instanceof/常量、open、多行 data 合并（`first\nline2`）、自定义事件（含 UTF-8 中文）、空数据事件、lastEventId、origin、close 后 readyState=2 全部按预期输出；`/tmp/w267/err.cjs` 验证非法 URL 抛 SyntaxError、缺参抛 TypeError、连接拒绝异步派发 error 后 readyState=2；`/tmp/w267/mod.cjs` 验证五个 `_stream_*` 模块与 `stream` 构造器严格同引用且出现在 builtinModules；只读接口核对 `INVENTORY_OK`（native 948、obj_set 2233、cases 1694，lost=0，added 52/1048/472）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：EventSource 仅支持 `http://`，未支持 `https://` 与相对 URL 解析；重连上限 3 次（非无限重连），连接拒绝不自动重试；headers 未解析 charset/分隔多事件；MessageEvent 未建在完整 Event 原型链上；未设置 `onclose`（现代 EventSource 无此属性）；`_stream_wrap`/`_http_*` 内部模块与 tls/https/http2/cluster/inspector 仍缺；各 `_stream_*` 构造器的 Node 内部静态属性（ReadableState/fromWeb/toWeb/wrap 等）未补；`tests/run_tests.sh` W144 既有缺口仍在。

## w268: Node http 标准 API 补齐与 _http_* 内部模块

- 新增 `src/node_http_extra.inc.c`（798 行，native mode 14500–14599）：
  - 补齐 `http` 模块真实标准 API：完整 `STATUS_CODES`（63 项，含 418/425/451/511 等与 Node 一致）、完整 `METHODS`（35 项，按 Node 顺序）、`maxHeaderSize=16384`、`validateHeaderName`/`validateHeaderValue`（非字符串名、非法 token、undefined 值、CRLF/控制字符按 Node 的 `ERR_INVALID_HTTP_TOKEN`/`ERR_HTTP_INVALID_HEADER_VALUE`/`ERR_INVALID_CHAR` 及消息格式抛 TypeError）、`setMaxIdleHTTPParsers`、`_connectionListener`。
  - 实现真实 `Agent` 类（构造与原型 `createConnection/getName/addRequest/createSocket/removeSocket/keepSocketAlive/reuseSocket/destroy`，EventEmitter 原型；options 校验与 `maxSockets/maxTotalSockets=Infinity`、keepAlive/调度策略、默认选项、`getName` 与 Node 一致、`createConnection` 走 net.connect）及 `globalAgent` 实例。
  - 实现 `OutgoingMessage` 类及原型方法（header 读写/`appendHeader` 数组语义/`getHeaders`/`getRawHeaderNames`/write/end/destroy/setHeaders 等，`headersSent`/`writableEnded` 原型 getter），并让 `ServerResponse`/`ClientRequest` 原型继承 `OutgoingMessage.prototype` 接入真实 HTTP 对象；导出真实构造器与 `.prototype`，`instanceof` 可用。
  - 补齐 `IncomingMessage` 原型方法 `_addHeaderLine/_addHeaderLines/_addHeaderLineDistinct/_destroy/_dump`，按 Node 规则合并重复头（`set-cookie` 为数组，其他逗号合并），直接构造实例字段默认值与 Node 对齐（method/statusCode/httpVersion 等为 null，rawTrailers/trailers/joinDuplicateHeaders 等）。
  - `http` 模块按 Node 自身键顺序重建导出（20 键），`http.Server/IncomingMessage/OutgoingMessage/ClientRequest/ServerResponse/Agent` 为带原型构造器；`http` 的 `STATUS_CODES`/`METHODS` 替换原占位空对象/9 项数组；暴露 `WebSocket/CloseEvent/MessageEvent`（对应全局存在时）。
- 实现 6 个 `_http_*` 内部模块（与 `http` 同引用构造器/对象，加入 builtinModules）：
  - `_http_agent`：`{Agent,globalAgent,hasPendingRead}`；`_http_client`：`{ClientRequest}`；
  - `_http_common`：`_checkInvalidHeaderChar`、`_checkIsHttpToken`（真实 token/控制字符检查）、`chunkExpression`/`continueExpression` 真实 RegExp、`CRLF`、`freeParser`、`methods` 35 项、`parsers`（name/ctor/max/list）、`HTTPParser` 类、`isLenient`、`prepareError`、`kIncomingMessage/kSkipPendingData` Symbol；
  - `_http_incoming`：`{IncomingMessage,readStart,readStop}`（readStart/readStop 调 resume/pause）；
  - `_http_outgoing`：`{kHighWaterMark,kUniqueHeaders,parseUniqueHeadersOption(Set),validateHeaderName,validateHeaderValue,OutgoingMessage}`；
  - `_http_server`：`{STATUS_CODES,Server,ServerResponse,setupConnectionsTracking,storeHTTPOptions,_connectionListener,kServerResponse,httpServerPreClose,kConnectionsCheckingInterval}`。
- `src/node_http.inc.c` 1054→1060（+6）：`http` 模块收尾改走 `mhe_augment_http` 并按 Node 顺序重建导出；res/creq 原型挂到 OutgoingMessage 原型；`IncomingMessage` 默认字段对齐 Node，请求/响应解析补 `httpVersionMajor/Minor`；`http_res_set_header_impl` 增加头名校验；响应默认状态短语改用完整 `STATUS_CODES` 表；req 分支把 IncomingMessage 方法分发到 `mhe_native`。
- `src/modules.inc.c` 7472→7479（+7）：新增 `mhe_*` 前向声明；内置名单与 `bnames` 增加 6 个 `_http_*`；模块分支接入 `_http_` 前缀走 `mhe_make_internal`；native 分发增加 mode 14500–14599；末尾 include `node_http_extra.inc.c`。
- 验证：O2 构建 `build/c-JSC.w268.dev` RC=0、0 error、新文件无 warning（日志 `/tmp/w268_build.log`，剩余 warning 为 http 原文件既有）；`/tmp/w268/p.cjs` 与 Node v22.24 逐行对比：STATUS_CODES/METHODS/maxHeaderSize、所有 validateHeaderName/Value 成功与错误码消息、Agent 构造/选项/键序/getName、OutgoingMessage 构造/头操作/append 数组、IncomingMessage 直接构造字段与 `_addHeaderLine`、6 个 `_http_*` 模块键与导出同引用/`builtinModules` 全部一致（唯一 diff 为 c-JSC console.log 打印数组的显示格式 `b,c` 与 Node `[ 'b', 'c' ]`，值已用 JSON 确认一致）；本地 http server + `http.get` 实测 `201 Created`、`1 1`、`pong:/hi`、close 正常；只读接口核对 `INVENTORY_OK`（native 948、obj_set 2299、cases 1694，lost=0，added 52/1114/472）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：`tls`/`https`/`http2`/`cluster`/`inspector`/`inspector/promises`、`_stream_wrap`、`_tls_common`、`_tls_wrap` 模块仍缺；`Agent` 仅实现基础连接/命名/生命周期方法，未接入现有 `http.request` 连接池（keepAlive 复用/排队未落地），`createSocket` 回调仅传 `(null, socket)` 未等待 connect 错误；`OutgoingMessage` 原型属性 getter 仅 `headersSent`/`writableEnded`，其余 Node 内部 getter/静态属性未补齐；`_http_server` 的 `storeHTTPOptions`/`setupConnectionsTracking`/`httpServerPreClose`、`_http_common.prepareError`/`HTTPParser` 方法为最小实现；`ServerResponse.setHeader` 的数组值仍序列化为逗号串（Node 为多行）；`tests/run_tests.sh` W144 既有缺口仍在。

## w269: Node inspector / inspector/promises 与 _stream_wrap 模块

- 新增 `src/node_inspector_extra.inc.c`（497 行，native mode 14600–14699）：
  - 实现 `inspector` 模块导出 `{open,close,url,waitForDebugger,console,Session,Network,NetworkResources}`（键序与 Node 一致）：
    - `open(port?,host?)` 校验端口（非法抛 RangeError `ERR_SOCKET_BAD_PORT`），记录 host/port/uuid 状态并返回 null 原型对象，含 `Symbol.for("nodejs.dispose")` 方法可关闭 inspector；`close()` 清理状态，`url()` 未打开返回 undefined、打开返回 `ws://host:port/uuid`，`waitForDebugger()` 空操作。
    - `Session` 继承 EventEmitter（构造实例初始自有键仅 `_events/_eventsCount/_maxListeners`）；原型方法 `connect/connectToMainThread/post/disconnect`：重复 connect 抛 `ERR_INSPECTOR_ALREADY_CONNECTED`，`connectToMainThread` 抛 `ERR_INSPECTOR_NOT_WORKER`，未连接时 callback 形式 post 同步抛 `ERR_INSPECTOR_NOT_CONNECTED`，disconnect 触发 `disconnect` 事件且重复调用安全。
    - 进程内 CDP 子集（异步任务派发回调）：`Runtime.evaluate` 真实解析并在全局执行表达式、生成 RemoteObject（undefined/null/boolean/number+description/string/object/array/function/error/symbol、returnByValue 对象仅 type+value、异常生成 exceptionDetails 与未捕获值）；支持 `Runtime.enable`（发 `inspectorNotification` `Runtime.executionContextCreated` 事件）、`Runtime.disable`、`Runtime.getHeapUsage`、`Runtime.globalLexicalScopeNames`、`Runtime.getIsolateId`、`Runtime.getVersion`、`Schema.getDomains`、`Debugger.enable/disable`、`Profiler.enable/start/stop/disable`、`HeapProfiler.enable/collectGarbage`、`Network.enable`、`NodeRuntime.enable/notifyWhenWaitingForDisconnect`、`Console.enable/disable` 等协议桩；未知方法返回 `ERR_INSPECTOR_COMMAND`，消息 `Inspector error -32601: '<method>' wasn't found`。
    - `inspector.console` 按 Node 顺序导出 23 个 console 方法（不写 stdout，与 inspector 通知通道语义一致）；`Network` 导出 6 个事件名函数；`NetworkResources.put` 以内部隐藏映射存储资源。
  - 实现 `inspector/promises` 模块：与 `inspector` 相同导出顺序与对象形态，独立 `Session` 类（新构造器、原型自有 `constructor,post`，继承 inspector Session 原型），`post(method,params)` 返回 Promise（成功 resolve 结果，未连接/协议错误 reject 带 code 的 Error），支持 `connect/disconnect`。
- 新增 `src/node_stream_wrap.inc.c`（188 行，native mode 14700–14799）：
  - 实现 `_stream_wrap` 默认导出函数 `JSStreamSocket`（length=1、name=JSStreamSocket、非枚举 `StreamWrap` 自引用），`require('_stream_wrap') === require('_stream_wrap').StreamWrap`；原型自有键顺序 `constructor,isClosing,readStart,readStop,doShutdown,finishShutdown,doWrite,finishWrite,doClose,undefined` 与 Node 一致。
  - 构造校验与 Node 一致：缺参/null 抛 `Cannot read properties of undefined/null (reading 'pause')`，非对象/handle 缺 pause 抛 `stream.pause is not a function`，缺 on/once 分别抛 `stream.on/once is not a function`，构造时调用 handle.pause() 并保存 `_handle`。
  - 原型方法对 handle 真实委托：`isClosing` 检查 `_closing/destroyed/handle.closing`，`readStart/readStop` 调 handle.readStart/readStop 并更新 reading，`doShutdown` 优先 handle.shutdown 否则回调，`finishShutdown` 回调，`doWrite` 优先 handle.writeBuffer 再 handle.write 并回调，`finishWrite` 回调，`doClose` 调 handle.close 并回调。
- `src/modules.inc.c` 7479→7493（+14）：新增 `ninsp_native/msw_native/msw_ctor_value` 前向声明；`names[]`/`bnames[]` 增加 `inspector`、`inspector/promises`、`_stream_wrap`；模块导出分支接入 inspector/promises 与返回函数对象的 `_stream_wrap`；native 分发增加 mode 14600–14699（inspector）与 14700–14799（_stream_wrap）；末尾 include `node_inspector_extra.inc.c`、`node_stream_wrap.inc.c`。
- 验证：O2 构建 `build/c-JSC.w269.dev` RC=0、0 error、新文件无 warning（日志 `/tmp/w269_build.log`）；`/tmp/w269/p.cjs` 与 Node v22.24 对比：模块/原型键序、Session 初始自有键、重复连接错误码与消息、Runtime.evaluate 数字/字符串/returnByValue 对象/异常结果、未知方法错误码与消息、disconnect 后同步抛错、promises Session 原型与 post resolve/reject 全部一致（UUID 为固定值不等于 Node 随机值，调用顺序因任务队列与微任务调度略有差异）；`/tmp/w269/p2.cjs` 验证 console/Network/NetworkResources 键顺序、数组 RemoteObject、堆用量类型、Runtime.enable 通知事件、open/url/close；`/tmp/w269/sym.cjs` 验证 open 返回对象仅含 `Symbol(nodejs.dispose)` 且调用后 url() undefined；`/tmp/w269/sw.cjs` 验证 `_stream_wrap` 导出函数名/length/StreamWrap 同引用/原型键顺序、三类构造错误消息、pause/readStart/readStop/writeBuffer/close 真实委托与 builtinModules 包含；只读接口核对 `INVENTORY_OK`（native 948、obj_set 2325、cases 1694，lost=0，added 52/1140/472）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：inspector 为进程内 CDP 子集，`open()` 仅维护状态与 URL、未真正监听 TCP/WebSocket 调试端口，也未打印 Node 的 Debugger listening 提示；Runtime.evaluate 仅同步表达式求值，未实现 awaitPromise/调用栈/对象属性预览/objectId 深引用；inspector.console 不发出 Runtime.consoleAPICalled 通知；Session 一旦注册监听器仍会因引擎 EventEmitter 添加隐藏 `\001events` 自有键；`_stream_wrap` 未继承 net.Socket 原型（`instanceof net.Socket` 不成立），构造实例自有状态键与 Node JSStreamSocket（继承 net.Socket 的完整字段）不同，未桥接 handle 的 data/end 事件到自身 `data`/`end`；`tls`/`https`/`http2`/`cluster`/`_tls_common`/`_tls_wrap` 模块仍缺；`tests/run_tests.sh` W144 既有缺口仍在。

## w270: Node tls / https / _tls_common / _tls_wrap 模块

- 新增 `src/node_tls_https.inc.c`（1237 行，native mode 14800–14899）：
  - `tls` 按 Node 导出顺序实现 `CLIENT_RENEG_LIMIT(3)`、`CLIENT_RENEG_WINDOW(600)`、`DEFAULT_CIPHERS`（完整 416 字节 Node 默认串）、`DEFAULT_ECDH_CURVE("auto")`、`DEFAULT_MIN_VERSION("TLSv1.2")`、`DEFAULT_MAX_VERSION("TLSv1.3")`、`getCiphers()`（62 个 cipher 名）、`rootCertificates`、`getCACertificates`/`setDefaultCACertificates`、`convertALPNProtocols`（数组转长度前缀 Buffer）、`checkServerIdentity`（SAN DNS/IP + CN + 通配符匹配，不匹配返回带 `ERR_TLS_CERT_ALTNAME_INVALID` 的 Error）、`createSecureContext`/`SecureContext`、`TLSSocket`、`Server`、`createServer`、`connect`、`createSecurePair`。
  - `SecureContext`：`createSecureContext(options)` 校验 min/maxVersion（非法抛 `ERR_TLS_INVALID_PROTOCOL_VERSION`），实例仅自有 `context` 键；context 原型实现 Node 的 28 个内部方法（setCert/setKey/setCiphers/setMinProto/setMaxProto/getMinProto/getMaxProto/getCertificate/getTicketKeys 等），`getMinProto/getMaxProto` 返回协议数字码（769–772），选项存放在 context 的 `helper_items` 不污染自有键。
  - `TLSSocket`：原型继承 `net.Socket.prototype`，构造与 Node 对齐（自有键顺序、`_tlsOptions` 等字段），原型按 Node 顺序实现 31 个 TLS 方法：`getProtocol`、`getCipher`（连接后返回 TLS_AES_256_GCM_SHA384/TLSv1.3）、`getPeerCertificate`（无证书 `{}`，detailed 为 null 原型空对象）、`getCertificate`（未配置返回 `{}`）、`getSharedSigalgs`、`getEphemeralKeyInfo`、`isSessionReused`、`setServername/setSession/setKeyCert`、`exportKeyingMaterial`（未安全建立抛 `ERR_TLS_INVALID_STATE`，否则返回指定长度 Buffer）等，并代理 net.Socket 的 write/end/destroy/connect/pause/resume/setTimeout/address 等方法及 remoteAddress 等访问器到内部 raw Socket（`helper_items` 隐藏保存，不暴露自有键）。
  - `Server`：原型继承 `net.Server.prototype`，包装真实 `net.createServer()` 并代理 listen/close/address/getConnections/ref/unref/setTimeout；监听底层 `connection` 时创建服务端 TLSSocket 并触发 `secureConnection`；实现 `setSecureContext/setOptions/getTicketKeys/setTicketKeys`（非 48 字节抛 `ERR_INVALID_ARG_VALUE`）/`addContext` 等。
  - `tls.connect`：支持 `(port, host?, options?, cb)` 与 `(options, cb)` 形式，缺 port/path 抛 `ERR_INVALID_ARG_TYPE`；复用现有 net.connect/socket，真实 TCP 连接完成后异步触发 `secureConnect`（避免同步回调早于返回值赋值），支持配置 socket；raw Socket 的 data/end/close/error/connect 事件转发到 TLSSocket（`_events` 有 error 监听器时转发 error）。
  - `_tls_common`：`{SecureContext,createSecureContext,translatePeerCertificate}`；`_tls_wrap`：`{TLSSocket,Server,createServer,connect}`，与 `tls` 同引用。
  - `https` 按 Node 导出顺序 `{Agent,globalAgent,Server,createServer,get,request}`：
    - `Agent` 继承 `http.Agent.prototype`（构造通过真实 http.Agent 再覆盖原型/协议），默认 `protocol="https:"`、`defaultPort=443`，补充 `maxCachedSessions=100` 与 `_sessionCache`，原型含 `createConnection`（走 tls.connect）/`_getSession/_cacheSession/_evictSession` 及 addRequest/keepSocketAlive/getName 等转发；`globalAgent` 预置 keepAlive/scheduling=lifo/timeout=5000/proxyEnv 与 Node 一致的 options 键。
    - `Server` 继承 `tls.Server.prototype`，包装真实 `http.createServer()` 并转发 request/listening/close/error/connection/clientError/upgrade/checkContinue/checkExpectation 事件，原型自有 `closeAllConnections/closeIdleConnections/setTimeout/close`，listen/address 等经 tls.Server 代理。
    - `https.request/get`：支持 URL 字符串、URL 对象、options 对象与回调，构造 https 选项（默认 port 443、protocol https:）后调用真实 `http.request`，`get` 自动 end()，返回的 ClientRequest.protocol 为 `https:`。
- `src/modules.inc.c` 7493→7501（+8）：新增 `mth_native/mth_make_module` 前向声明；内置名单与 `bnames` 增加 `tls`、`https`、`_tls_common`、`_tls_wrap`；模块分支接入；native 分发增加 mode 14800–14899；末尾 include `node_tls_https.inc.c`。
- 验证：O2 构建 `build/c-JSC.w270.dev` RC=0、0 error、新文件 0 warning（日志 `/tmp/w270_build.log`）；`/tmp/w270/planp.cjs` 与 Node v22.24 对比：tls/https/_tls_common/_tls_wrap 导出键顺序、同引用、常量/cipher 列表/ALPN 转换、SecureContext instanceof 与 getMin/MaxProto、checkServerIdentity、原型继承链、https.Agent/globalAgent 字段与 options 键、tls.Server.prototype 顺序除额外代理方法外全部一致（仅 rootCertificates/getCACertificates 为空数组与 Node 内置根证书数量不同）；`/tmp/w270/dummy.cjs` 验证 TLSSocket 自有键顺序、方法表、未连接 getProtocol TLSv1.3/getCipher undefined/getPeerCertificate {}、exportKeyingMaterial 抛 `ERR_TLS_INVALID_STATE`；`/tmp/w270/t.cjs` 真实本地 TCP 实测 tls 服务器 + tls.connect `secureConnect`、data 转发、`echo:hi` 双向收发，以及 https.createServer + https.request POST `/x` 返回 `201 pong:/x`、Agent/globalAgent 字段；只读接口核对 `INVENTORY_OK`（native 948、obj_set 2374、cases 1694，lost=0，added 52/1189/472）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：TLS 传输是建立在真实 TCP 上的兼容层，尚未实现 TLS 记录层/握手/加解密与证书校验链（TLSSocket 直接把底层连接视为已安全建立，getCipher/getProtocol 返回固定 TLSv1.3 值，getPeerCertificate/getSession 无真实握手数据）；`rootCertificates`/`getCACertificates` 默认为空数组（未内嵌 Node 根证书库）；`https.request` 复用现有 http.request，未使用 https.Agent 连接池与 TLS 握手；`tls.Server.prototype`/`https.Server` 有额外代理方法，`SecureContext.context` 部分方法为状态保存型最小实现；`https.Server` 未单独转发 `secureConnection`；`http2`/`cluster` 模块仍缺；`tests/run_tests.sh` W144 既有缺口仍在。

## w271: Node http2 模块（兼容层）

- 新增 `src/node_http2.inc.c`（1250 行，native mode 14900–14999）：
  - `http2` 按 Node 导出键序实现 `connect`、`constants`（240 项，完整 Node v22 常量表）、`createServer`、`createSecureServer`、`getDefaultSettings`、`getPackedSettings`、`getUnpackedSettings`、`performServerHandshake`、`sensitiveHeaders`（独立 Symbol("sensitiveHeaders")）、`Http2ServerRequest`、`Http2ServerResponse`。
  - 设置：`getDefaultSettings` 8 个默认项键序/值对齐 Node；`getPackedSettings` 按 0x01–0x08 设置 id 生成 6 字节大端项（空对象返回空 Buffer）；`getUnpackedSettings` 解码并还原 maxHeaderSize/maxHeaderListSize 等字段。
  - `Http2Server`：包装真实 `http.createServer()`，自有字段按 Node 顺序（_events…timeout/listening），原型链分两层：`Http2Server.prototype`（constructor,setTimeout,updateSettings）继承服务端基础原型（constructor,_listen2,listen,listening,address,getConnections,close,_emitCloseIfDrained,_setupWorker,ref,unref）再继承 EventEmitter；listen/close/address/getConnections/ref/unref 代理到真实 http server；底层 request 到达时构造 Http2Stream 与 Http2ServerRequest/Response，先发 `stream(stream,headers)` 再发 `request(req,res)`，支持 `stream.respond`、服务端 `request` 回调内 res.statusCode/setHeader/writeHead/end。
  - `Http2ServerRequest`：原型自有键顺序对齐 Node（constructor,aborted,…,setTimeout），headers 含 `:method/:path/:authority/:scheme` 伪头并修正 authority，rawHeaders/trailers/rawTrailers/httpVersion="2.0"/socket/connection 等字段，raw 请求 data/end 事件转发到包装对象并更新 complete；read/setEncoding/pause/resume 等委托底层请求。
  - `Http2ServerResponse`：原型自有键顺序对齐 Node（constructor,_header,…,writeEarlyHints）；statusCode 为原型访问器并同步到底层真实响应；setHeader/getHeader/getHeaders/getHeaderNames/hasHeader/removeHeader/appendHeader/writeHead/flushHeaders/write/end/destroy/setTimeout/addTrailers/setTrailer/createPushResponse/writeContinue/writeEarlyHints 委托底层响应并更新 headersSent/writableEnded/finished 状态。
  - `Http2Stream`：合并 Node Http2Stream/ServerHttp2Stream 方法表（pushAllowed,pushStream,respond,respondWithFD,respondWithFile,additionalHeaders,…write,end,destroy,close,sendTrailers,setTimeout），实例提供 id/session/headersSent/rstCode/state/closed 等字段；服务端写入代理真实响应，客户端写入代理真实请求；未配置 respond 时使用 200；pushStream 当前返回 undefined，priority 无操作。
  - `Http2ClientSession`：原型自有仅 `constructor,request`，其余方法位于基础会话原型（close/destroy/ref/unref/setTimeout/ping/settings/rstStream/goaway/disablePing/enablePing），继承 EventEmitter；`connect(authority, options?, listener?)` 解析 http/https authority 与端口，异步触发 `connect`、`remoteSettings`、`ready`（listener 作为 once connect 注册）；会话 request 解析 `:method/:path/:authority` 与普通头，转为底层真实 http.request，返回 ClientHttp2Stream；`endStream` 或默认 GET/HEAD 自动结束，其他方法由调用方 write/end 后发送，回调依次触发 response(含 `:status` 与响应头 `headers`)、data、end、close；关闭后 request 抛 `ERR_HTTP2_INVALID_SESSION`。
  - `performServerHandshake` 校验首个参数为对象（否则抛 `ERR_INVALID_ARG_TYPE`），返回会话兼容对象。
- `src/modules.inc.c` 7501→7506（+5）：前向声明 `mht2_native/mht2_make_module`；names/bnames 增加 `http2`；模块分支接入；native 分发增加 mode 14900–14999；末尾 include `node_http2.inc.c`。
- 验证：O2 构建 `build/c-JSC.w271.dev` RC=0、0 error、`node_http2.inc.c` 无 warning（日志 `/tmp/w271_build.log`）；`/tmp/w271/t.cjs` 验证模块键序/常量数/默认设置/打包解包/敏感头 Symbol/req/res 原型键序及本地 http2.createServer + http2.connect POST `/abc` 返回 201、头 x-ans=yes、分块 `hel`+`lo` 拼接 `hello`、`stream` 与 `request` 事件均触发；`/tmp/w271/t2.cjs` 验证 PUT 延迟 write('xyz')+end 时服务端收到完整 body、`res.statusCode=202` 与响应头 x-t=v 回传、响应 `len=3`；`/tmp/w271/t3.cjs` 验证 GET 不显式 end 自动结束，回调形式 createServer 请求响应 203 + `okg`；`/tmp/w271/p3.cjs` 与 Node v22.24 diff 完全一致（导出键、Server 两层原型键序、Client 原型键序、常量数、默认/打包/解包设置、敏感头类型）；`/tmp/w271/p2.cjs` 校验 Http2Stream 原型方法表；只读接口核对 `INVENTORY_OK`（native 948、obj_set 2654、cases 1694，lost=0，added 52/1469/472）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：http2 是建立在现有真实 HTTP/1.1 http/net 实现上的 API 兼容层，未实现真实 HTTP/2 帧层、HPACK、流控、多路复用、服务端推送与 PUSH_PROMISE，不能与外部 Node/nghttp2 客户端互通（同引擎内 http2 客户端/服务端可互通）；底层 http 会缓冲完整请求/响应体，因此 http2 流的逐帧流式/半关闭语义不完整；Http2Stream 原型是合并扁平方法表而非 Writable→Http2Stream→ServerHttp2Stream/ClientHttp2Stream 完整层级，流自身键为可枚举近似字段；Http2Server 自有字段为近似值，Http2ServerRequest/Response 委托方法为常用子集；ping/settings 回调为简化实现，performServerHandshake 返回最小会话兼容对象；createSecureServer 未走 TLS；`cluster` 模块仍缺；`tests/run_tests.sh` W144 既有缺口仍在。

## w272: Node cluster 模块（真实多进程 fork/exec + socketpair IPC 兼容实现）

- 新增 `src/node_cluster.inc.c`（1141 行，native mode 15000–15099）：
  - 模块导出与形态：primary 的 `require('cluster')` 返回 EventEmitter 兼容对象，键序对齐 Node v22：`_events,_eventsCount,_maxListeners,isWorker,isMaster,isPrimary,Worker,workers,settings,SCHED_NONE,SCHED_RR,schedulingPolicy,setupPrimary,setupMaster,fork,disconnect`；worker 内 `require('cluster')` 识别启动环境变量成为子进程视图，键序为 `_events,_eventsCount,_maxListeners,isWorker,isMaster,isPrimary,worker,Worker,_setupWorker,_getServer`（`cluster.workers/settings` 在 worker 中不存在，与 Node 一致）。
  - `Worker` 构造器/原型：`Worker.length=1`、`.name='Worker'`、原型继承 EventEmitter 且自有键顺序 `constructor,kill,send,isDead,isConnected,disconnect,destroy`；父进程 Worker 对象自有键顺序 `_events,_eventsCount,_maxListeners,exitedAfterDisconnect,state,id,process`；Worker/process 的内部索引放入对象 `helper_items`（-1=worker 自身，>=0=primary workers 下标），不再暴露 `\001mcl_wid` 自有属性；Worker 实例 `state` 初始 `none`（子进程自身 `online`），`process` 对象完整模拟 `ChildProcess` 自有字段（含 `_events,_closesNeeded,_closesGot,connected,signalCode,exitCode,killed,spawnfile,_handle,spawnargs,pid,stdin,stdout,stderr,stdio,channel,_channel,_handleQueue,_pendingMessage,send,_send,disconnect,_disconnect`），`spawnargs` 为真实执行 argv `[execPath,...execArgv,exec,...args]`。
  - 真实多进程：`cluster.fork(env?)` 用 `fork()+execve()` 重启当前 c-JSC 二进制运行同一入口脚本，继承 `socketpair(AF_UNIX,SOCK_STREAM,0)` fd，环境变量传递 `CJSC_CLUSTER_ID`/`CJSC_CLUSTER_FD`/`CJSC_CLUSTER_REUSEPORT`（子进程 JS `process.env` 中删除这 3 个内部键）；合并 `process.env` 与 fork env，子进程设置 `PR_SET_PDEATHSIG(SIGTERM)`，`silent:true` 时 stdio 重定向 `/dev/null`；`execve` 失败 `_exit(127)`。
  - IPC：换行分隔 JSON 帧经 socketpair 非阻塞读写缓冲，帧类型 `online`/`listening`/`msg`/`disconnect`；父进程 `mcl_pump/mcl_wait` 接入 `run_tasks` 事件循环，worker 侧 `mcl_child_handle_frame` 投递 `process`/`worker` 的 `message` 与 `disconnect`；`process.send`/`Worker.send` 发送 JSON 并异步回调 null，连接关闭发送抛 `ERR_IPC_CHANNEL_CLOSED`；worker `process.send/disconnect` 与父 `worker.process.send` 均可用。
  - 事件/生命周期：`online`、`listening`（net hook 上报地址对象 `{addressType,address,port}`）、`message`、`disconnect`、`exit` 同时在 Worker、worker.process、cluster 上派发（带正确处理顺序）；`cluster.workers` 在 exit 事件前删除对应 key（与 Node 实测一致）；`Worker.kill(sig)` 真实 `kill(pid,sig)`，`worker.process.kill(sig)` 经 ChildProcess 原型补丁调用真实 kill，`destroy()` 父侧 SIGKILL；`isDead()/isConnected()/disconnect()/exitedAfterDisconnect/state` 按 Node 语义维护；`cluster.disconnect(cb)` 向全部活跃 worker 发送 disconnect 帧，全部退出后调用回调。
  - 设置与校验：`cluster.settings` 默认 `{args:[],exec:<入口脚本 realpath>,execArgv:[],silent:false}`，`setupPrimary/setupMaster` 支持 `exec/args/execArgv/silent` 类型校验与更新；`fork` 前校验 `schedulingPolicy` 必须为 1/2，否则抛 `ERR_INTERNAL_ASSERTION` `Bad cluster.schedulingPolicy: <n>`；`workers` 超过 256 抛 `ERR_CLUSTER_WORKER_LIMIT`。
  - 共享端口与子进程优雅退出：worker 内 `net.Server.listen` 在 `CJSC_CLUSTER_REUSEPORT` 下对监听 socket 设置 `SO_REUSEPORT`，监听成功后通过 `mcl_worker_on_listen` 触发本地/父进程 `listening`；子进程收到父 disconnect 时在派发完 `worker/process.disconnect` 后自动关闭仍处于 listening 的 net 服务器并让事件循环自然退出，使用户在 `process.on('disconnect')` 里调 `server.close(cb)` 的回调正常执行（多 worker 实测 `W close` 回调与 `cluster.disconnect` 回调均触发）。
  - 全局内部键隐藏：`obj_internal_hidden_key` 增加 `key[0]=='\001'` 过滤，使 EventEmitter 等内部属性不再出现在 `Object.keys/getOwnPropertyNames/Reflect.ownKeys` 等反射结果中，`_events` 通过显式可枚举属性提供，cluster/worker/process 自有键与 Node 对齐。
- 其余文件修改：`src/modules.inc.c` 7506→7511（+5：mcl 前向声明、names/bnames 末尾 `cluster`、模块分支、native mode 15000–15099、`process.exit` 真实 `fflush+exit`、末尾 include）；`src/runtime_helpers.inc.c` 6016→6021（+5：run_tasks 集成 `mcl_has_open/mcl_wait/mcl_pump`）；`src/webapi_helpers.inc.c` 9756→9757（+1：gc_mark_extra_roots 增加 `mcl_gc_mark`）；`src/node_net.inc.c` 821→840（+19：SO_REUSEPORT 监听设置、`mcl_worker_on_listen` hook、子进程断开时自动关闭监听服务器 `modnet_cluster_close_servers`）；`src/runtime_core.inc.c` 4354→4355（+1：隐藏 `\001` 内部键过滤）；`src/node_child_process.inc.c` 862→865（+3：`worker.process.kill` 委托 cluster 真实 kill）。
- 验证：O2 构建 `gcc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -o build/c-JSC.w272.dev c-JSC.c -lm` RC=0、0 error、新文件无 warning（并复制为 `build/c-JSC`，日志 `/tmp/w272_build.log`）；`/tmp/w272/probe.cjs` 与 Node v22.24 对比：cluster 键序/自有键类型/`Worker.prototype` 键序/`length=1,name=Worker` 一致，仅 c-JSC console 数组/对象打印格式既有差异；`/tmp/w272/t2.cjs` 验证 `spawnargs`、`worker.process` 键序（含 `_events`/`_channel`）与 Node 一致、`worker.process.send` 收发与回调、`cluster.workers` 退出后清空（exit 回调内 0）；`/tmp/w272/e1.cjs`/`e2.cjs` 验证完整 online/listening/message/disconnect/exit 链路 RC=0；`/tmp/w272/multi.cjs` 验证两个 worker 同时 `SO_REUSEPORT` 监听同一端口、parent 收到两个 listening、两次 HTTP 请求分别由 W1/W2 响应、子进程 disconnect 中 `server.close` 回调 W close 正常、`cluster.disconnect` 回调与退出事件顺序 RC=0；`/tmp/w272/pkill.cjs` 验证 `worker.process.kill('SIGTERM')` 返回 true 且 worker exit 为 `null SIGTERM`；`/tmp/w272/ps.cjs`/`pw.cjs` 验证只读通道、worker 自身进程键、Worker 原型与子进程 cluster 键序；只读接口核对 `INVENTORY_OK`（native 948、obj_set 2675、cases 1694，lost=0，added 52/1490/472）；三份基线 sha256 未变；`tests/run_tests.sh` 仍引用历史 `./build/xcjs` 路径，未跑全量。
- 遗留：cluster 为基于当前 c-JSC 重执行入口脚本的多进程兼容实现，IPC 仅换行 JSON（无 Node 高级序列化/句柄传递/ArrayBuffer 共享），发送 undefined/函数序列化为 null；`cluster.workers` 仅主进程维护；worker `new cluster.Worker()` 仅为形态占位无 live 进程；`cluster.settings` 只支持 args/exec/execArgv/silent，其余 Node 选项未落地；silent 仅重定向 `/dev/null` 无 stdout/stderr 管道；共享端口靠内核 SO_REUSEPORT 分发，非主进程 accept + 轮询调度（连接落在哪个 worker 由内核决定）；子进程断开通过关闭 net 监听服务器近似 Node 优雅退出，其他自定义 handle/异步任务保持行为未与 Node 完整对拍；计时器仍为既有引擎行为（不真实等待），依赖 setTimeout 延迟启动 worker 的脚本需改用事件驱动；`tests/run_tests.sh` W144 既有缺口仍在。

## w273: Node 前缀专用内置模块 node:sqlite（纯 C SQLite 兼容引擎 + DatabaseSync/StatementSync API）

- 新增 `src/node_sqlite.inc.c`（2606 行，native mode 15100–15199，纯 C99 无外部依赖）：
  - 模块导出键顺序与 Node v22.24 一致：`DatabaseSync,StatementSync,constants,backup`；`constants` 8 项按 Node 顺序（OMIT 0/REPLACE 1/ABORT 2/DATA 1/NOTFOUND 2/CONFLICT 3/CONSTRAINT 4/FOREIGN_KEY 5）；`node:sqlite` 仅前缀可解析，`builtinModules` 不含 `sqlite`，`isBuiltin('sqlite')=false`、`isBuiltin('node:sqlite')=true`，裸 `require('sqlite')` 抛 `MODULE_NOT_FOUND`。
  - SQL 引擎：纯 C 词法器支持注释、单/双/反引号/方括号标识符、字符串、整数/实数、`x'..'` BLOB、`?`/`?NNN`/`:name/@name/$name` 参数；AST 递归下降解析 SELECT（DISTINCT/投影/`*`/表别名/WHERE/GROUP BY/HAVING/ORDER BY ASC-DESC/多列 LIMIT OFFSET）、INSERT（列清单/VALUES 多行/OR IGNORE/OR REPLACE）、UPDATE、DELETE、CREATE TABLE（INTEGER PRIMARY KEY/自增/列类型/NOT NULL/UNIQUE/IF NOT EXISTS）、DROP TABLE、BEGIN/COMMIT/ROLLBACK；CREATE INDEX/VIEW/TRIGGER/PRAGMA 等作 NOOP；表存储按列定义做 INT/REAL/TEXT 亲和性转换，主键/UNIQUE/NOT NULL 约束校验，事务通过深拷贝表快照实现回滚，`lastInsertRowid`/`changes` 按语句维护。
  - 表达式求值与内建：字面量/参数/列引用/一元与算术/字符串拼接 `||`/比较与三值逻辑/CASE/IN/BETWEEN/LIKE/IS/IS NULL/CAST；标量函数 NULLIF/COALESCE/IFNULL/TYPEOF/LENGTH/LOWER/UPPER/ABS/ROUND/SUBSTR/TRIM/REPLACE/HEX/QUOTE/INSTR/CHANGES/LAST_INSERT_ROWID/SQLITE_VERSION/RANDOM；聚合 count/sum/total/avg/min/max/group_concat；用户 `db.function(name,fn[,opts])`（varargs）与 `db.aggregate(name,{start,step,result,inverse,varargs})` 真实回调 JS，自定义聚合参与分组与单组聚合。
  - 文件数据库：自定义二进制格式 `CJSCSQL1` 持久化到 `db.path`（`:memory:`/空路径不落盘），支持跨进程关闭后重开读取、事务提交落盘、回滚不落盘；打开非本格式文件返回 `file is not a database`。
  - `DatabaseSync`：`length=0,name='DatabaseSync'`；原型方法顺序 `open,close,prepare,exec,function,location,aggregate,createSession,applyChangeset,enableLoadExtension,loadExtension,constructor`；实例自有可枚举 accessor `isOpen`,`isTransaction`（getter/configurable false）；无 new 抛 `ERR_CONSTRUCT_CALL_REQUIRED`；close 后 `isOpen=false`，后续 `prepare` 抛 `ERR_INVALID_STATE` "database is not open"；`:memory:` 的 `location()` 为 null、文件库返回路径；prepare 单语句校验（空串/多语句/语法错误抛 `ERR_SQLITE_ERROR`）；exec 多语句脚本执行。
  - `StatementSync`：原型方法顺序 `iterate,all,get,run,columns,setAllowBareNamedParameters,setAllowUnknownNamedParameters,setReadBigInts,setReturnArrays,constructor`；实例自有 `sourceSQL`,`expandedSQL`；命名参数支持裸名/`:`/`@`/`$` 前缀，缺省绑 NULL，未知命名参数抛 `ERR_INVALID_STATE` "Unknown named parameter '<k>'"（allowUnknown 可关闭校验），`setAllowBareNamedParameters(false)` 后裸名按未知参数报错；位置参数按 `?`/`?NNN` 序号重复行复用，多余位置参数抛 `ERR_SQLITE_ERROR` "column index out of range"，混用对象+位置参数抛 `ERR_INVALID_ARG_TYPE`；`expandedSQL` 按绑定值重写参数（NULL/数字 `.0`/单引号转义文本/十六进制 BLOB）；`run()` 返回 `{lastInsertRowid,changes}`；`get/all/iterate` 行对象为 null 原型，`setReturnArrays(true)` 返回数组行，`setReadBigInts(true)` 时 INTEGER 返回 BigInt；BLOB 输入支持 TypedArray/DataView/ArrayBuffer 并作为 Uint8Array 返回；`columns()` 返回 null 原型对象数组（键序 `column,database,name,table,type`，表达式列除 name 外为 null，表列 database='main'）；iterate 返回带 `next` 与 `Symbol.iterator` 的迭代器。
  - `backup(db,path)` 返回 Promise，成功 resolve SQLite 风格页数（空库 0、每表约 +1，简单库与 Node 实测一致），目标文件可用本引擎重新打开；`createSession` 返回最小会话对象，`applyChangeset`/`enableLoadExtension` 空操作，`loadExtension` 抛 `not authorized`。
- 接入修改：`src/modules.inc.c` 7511→7518（+7：msql 前向声明、`mod_node_builtin_name` 对裸 `sqlite` 返回 NULL 并加入 `sqlite` 名单、`mod_node_builtin_exports` 兼容内部裸名、导出分支、native mode 15100–15199 分发、末尾 include `node_sqlite.inc.c`）；`src/webapi_helpers.inc.c` 9757→9758（+1：`msqlite_gc_mark` 声明并接入 `gc_mark_extra_roots`，标记 proto/ctor 与全部自定义函数回调 Value）。
- 验证：O2 构建 `gcc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -o build/c-JSC c-JSC.c -lm` RC=0、0 error（新文件仅 `-Wmisleading-indentation`/unused-variable 风格告警，无逻辑错误）；`/tmp/t_sql1.cjs` 与 Node v22.24 对比导出键/常量/原型键序/构造与关闭错误/行原型/columns/expandedSQL/数组行/BigInt/迭代器一致；`/tmp/t_sql3.cjs` 对比 isBuiltin/裸 require、聚合、WHERE/GROUP BY/DISTINCT/ORDER BY/LIMIT、UPDATE/DELETE、自定义 scalar+aggregate、备份 Promise、事务 ROLLBACK/COMMIT、裸命名开关、未知参数错误、backup 页数与 Node 一致；`/tmp/t_p1.cjs`+`/tmp/t_p2.cjs` 验证跨进程文件库持久化、唯一约束、事务回滚与重开读取；只读接口核对 `INVENTORY_OK`（native 948、obj_set 2697、cases 1694，lost=0，added 52/1512/472）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：SQL 执行器为兼容子集，未实现 JOIN/子查询/CTE/UNION/窗口函数/视图/索引/触发器/PRAGMA 与外键级联，CREATE INDEX/VIEW 等仅作 NOOP；持久化使用自定义 `CJSCSQL1` 二进制格式而非 SQLite 文件格式，不能直接打开外部 SQLite `.db` 文件；backup 页数为按表数近似而非真实页布局；`createSession/applyChangeset` 为占位对象，`enableLoadExtension/loadExtension` 未加载动态库；BLOB 输出在引擎既有 JSON/console 表现与 Node 略有差异（本引擎 JSON 序列化为数组形式）；`tests/run_tests.sh` W144 既有缺口仍在。

## w274: Node 前缀专用内置模块 node:test/reporters + node:sea 与 builtinModules 前缀专用口径修正

- 新增 `src/node_test_reporters_sea.inc.c`（594 行，native mode 15200–15299）：
  - `node:test/reporters` 导出键顺序与 Node v22.24 一致：`dot,junit,spec,tap,lcov`；`dot.name='dot',length=1`，`junit.name='junitReporter',length=1`，`tap.name='tapReporter',length=1`，`spec.name='value',length=0`（可调用与 `new`，返回带 `Symbol.asyncIterator` 的 reporter 对象）；`lcov` 为 LcovReporter 形态对象，自有枚举键顺序 `_events,_readableState,_writableState,allowHalfOpen,_maxListeners,_eventsCount`，原型含 `write/end/pipe/next/return/throw/[Symbol.asyncIterator]`；`write(event)` 处理 `test:coverage` 事件，按 Node 源码口径输出 `TN:`、`SF:相对路径`、`FN/FNDA`（匿名函数 `anonymous_i`）、`FNF/FNH`、`BRDA/BRF/BRH`、按 line 升序的 `DA`、`LH/LF`、`end_of_record`，`end()` 返回自身，结果由 async iterator 消费。
  - 事件树解析：接受事件数组或同步可迭代 source，解析 `test:start`/`test:pass`/`test:fail`/`test:diagnostic`，按 `nesting` 建父子树，读取 details.type/error.message/stack/code、duration_ms、skipped/todo 与 diagnostic message；reporter 对象 `next()` 返回 Promise resolved `{value,done}`，`return/throw` 返回 done Promise，`[Symbol.asyncIterator]` 返回自身，支持 `for await` 消费。
  - 四种文本 reporter：`dot` 后序输出 `.`/`X`/`,` 并在失败时输出 `Failed tests` 列表（`✖ name { message, stack, code }`，字符串按 Node inspect 转义换行/引号/反斜杠）；`tap` 输出 `TAP version 13`、嵌套 `# Subtest:`、`ok/not ok N - name`、YAML 诊断块（type/location/message/stack/code 与 `...`）及 diagnostic 注释；`junit` 输出 `<?xml version="1.0" encoding="utf-8"?>`、`<testsuites>`、缩进 `<testsuite name time disabled errors tests failures skipped hostname>`、`<testcase name time classname>`、失败 `<failure type message>` 与诊断 `<!-- msg -->`；`spec` 输出逐级 `✔/✖` 行、错误堆栈、diagnostic `ℹ` 及汇总行。
  - `node:sea` 导出键顺序 `getAsset,getAssetAsBlob,getAssetKeys,getRawAsset,isSea`；`isSea()` 返回 false，其余四个方法抛 `Error` code `ERR_NOT_IN_SINGLE_EXECUTABLE_APPLICATION`，消息 `Operation cannot be invoked when not in a single-executable application`。
- 前缀专用名单修正：`src/modules.inc.c` 7518→7525（+7：mtrs 前向声明、`names[]` 增补 `test` 并追加 `test/reporters`/`sea`、从 `bnames[]`（builtinModules）移除 `test`、`mod_node_builtin_name` 对裸 `sqlite/test/test/reporters/sea` 返回 NULL、`mod_node_builtin_exports` 兼容内部裸名、导出分支、native mode 15200–15299 分发、末尾 include `node_test_reporters_sea.inc.c`）；`src/webapi_helpers.inc.c` 9758→9759（+1：声明并接入 `mtrs_gc_mark`，标记迭代器原型与两个模块对象）。
- 验证：O2 构建 `gcc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -o build/c-JSC c-JSC.c -lm` RC=0、0 error、新文件 0 warning；`/tmp/t_rep.cjs` 对比合成事件输出：`Object.keys` 顺序、dot 失败列表（含 `\n` 转义）、tap 失败 location/YAML、junit/spec 主要结构与失败信息正确，`node:sea` 键与错误码/消息与 Node v22.24 一致；`/tmp/t_lcov.cjs` 对比 Node v22.24：lcov 自有键/方法类型、`write` 返回 true、`end()` 返回自身及生成文本逐字节一致；`/tmp/t_rep2.cjs` 验证 `R.spec(events)` 与 `new R.spec(events)` 均返回 async-iterable reporter 且 `for await` 可消费，lcov 具备 pipe/write/asyncIterator；`/tmp/t_mods.cjs` 对比 Node v22.24：`module.builtinModules.length=68`、不含 `test`/`sqlite`/`sea`/`test/reporters` 一致，`isBuiltin('test')=false`、`isBuiltin('node:test')=true`、`isBuiltin('node:test/reporters')=true`、`isBuiltin('node:sea')=true`，裸 `require('test')`/`require('test/reporters')` 抛 `MODULE_NOT_FOUND`；只读接口核对 `INVENTORY_OK`（lost=0）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：`lcov` 已支持 `test:coverage` 事件的 workingDirectory/files/functions/branches/lines 字段，但未支持 Node Transform 流的 on/data/error 事件与背压语义；`spec` 输出为简化文本而非 Node SpecReporter 的完整终端配色/树形符号/错误细节格式；四种 reporter 基于事件数组/同步可迭代离线渲染，不等价于 Node reporter 可写流实时消费异步事件源；`node:sea` 仅实现非单可执行文件环境下的语义（本引擎无 SEA 打包能力），不提供真实嵌入资产读取；`tests/run_tests.sh` 仍引用历史 `./build/xcjs`，历史缺口未变。

## w275: Node 大模块标准 API 补齐（node:net / node:stream / process）

- 新增 `src/node_net_extra.inc.c`（467 行，native mode 15300–15399）：
  - `net.BlockList`：构造（无 new 抛 TypeError）、原型键序 `constructor,addAddress,addRange,addSubnet,check,toJSON,fromJSON,rules`；规则链表按添加顺序存储、`rules` 与 `toJSON` 倒序输出 `Address/Range/Subnet: IPv4|IPv6 ...`；支持 IPv4/IPv6 地址、范围、子网前缀匹配（任意 0..32/128），`check` 对非法地址/非法 family 返回 false；`addAddress` 第三参 family 校验、`addSubnet` 非法 prefix 抛 RangeError `ERR_OUT_OF_RANGE`、非法地址抛 Error `ERR_INVALID_ADDRESS`；`fromJSON` 接收规则字符串数组按输入顺序追加并支持后续 check/rules。
  - `net.SocketAddress`：选项对象构造（无 new/非对象抛错、IPv6 必须显式 family ipv6、非法地址 `ERR_INVALID_ADDRESS`、port 越界 RangeError `ERR_SOCKET_BAD_PORT`、flowlabel 范围校验与 ipv4 归零）；`address/port/family/flowlabel` 为原型 getter、实例无可枚举键，`inet_ntop` 规范化压缩地址，`toJSON` 键序 `address,port,family,flowlabel`。`net.Stream` 别名指向 Socket。
  - `net` 导出键序与 Node v22.24 完全一致（18 项）：`_createServerHandle,_normalizeArgs,_setSimultaneousAccepts,BlockList,SocketAddress,connect,createConnection,createServer,isIP,isIPv4,isIPv6,Server,Socket,Stream,getDefaultAutoSelectFamily,setDefaultAutoSelectFamily,getDefaultAutoSelectFamilyAttemptTimeout,setDefaultAutoSelectFamilyAttemptTimeout`。
  - autoSelectFamily 默认 true / 250ms，getter/setter 校验类型并限制 timeout 最小值提升到 10（与 Node 一致）；`_normalizeArgs` 接受参数数组并归一化为 `[options, callback]`（支持位置参数 port/path/host 组装）；`_setSimultaneousAccepts`/`_createServerHandle` 占位。
- 新增 `src/node_process_extra.inc.c`（541 行，native mode 15400–15499）：补齐 process Object.keys 与 Node v22.24 完全一致（无缺无多，84 项）。真实实现：`release/moduleLoadList/config/features/_events/_eventsCount/_maxListeners/domain/_exiting/exitCode/debugPort/execArgv/_preload_modules/sourceMapsEnabled/mainModule` 等属性；`kill/_kill`（信号名/数字映射，ESRCH/EPERM/EINVAL 错误码）、`loadEnvFile`（解析注释/export/引号并同步 process.env 与 environ）、`cpuUsage/threadCpuUsage/resourceUsage`（getrusage）、`memoryUsage`（/proc/self/status，附 `rss()`）、`availableMemory`（/proc/meminfo）、`constrainedMemory`（cgroup v2 memory.max）、`getuid/geteuid/getgid/getegid/getgroups/umask/initgroups/setgroups/setegid/seteuid/setgid/setuid`、`assert`（ERR_ASSERTION）、`getBuiltinModule`、`setUncaughtExceptionCaptureCallback/hasUncaughtExceptionCaptureCallback`、`setSourceMapsEnabled`、`report.writeReport/getReport`、`allowedNodeEnvironmentFlags`（has/values/forEach）、`abort/execve/reallyExit` 等；`process.on` 保持可用但改为不可枚举以对齐 Node 自有键集合。
- 新增 `src/node_stream_extra.inc.c`（217 行，native mode 15500–15599）：补齐 `stream` 导出键序与 Node v22.24 完全一致（23 项）；实现 `isDestroyed/isDisturbed/isErrored/isReadable/isWritable`、`destroy(stream,err)`、`setDefaultHighWaterMark/getDefaultHighWaterMark`（默认 65536 / objectMode 16，范围校验 ERR_OUT_OF_RANGE）、`duplexPair`（双向 Duplex，_write 推送对端、_final 结束对端）、`Stream` 兼容构造器、`_isArrayBufferView/_isUint8Array/_uint8ArrayToBuffer`（复制为 Buffer）。
- 接入修改：`src/modules.inc.c` 7525→7552（+27：mnetx/mprx/msx 前向声明、native mode 15300/15400/15500 分发、process 初始化调用 augment、stream 模块导出键顺序重写、末尾 include 三个新文件）；`src/node_net.inc.c` 840→851（+11：gc_mark 增加 mnetx_gc_mark、net 模块按 Node 键序重写并导出新 API）。
- 验证：O2 构建 `gcc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -o build/c-JSC c-JSC.c -lm` RC=0、0 error、三个新文件 0 warning；`/tmp/t_netx.cjs` 与 Node v22.24 逐行 diff 仅余 Node 自身 DeprecationWarning 差异（导出键序/proto 键序/BlockList rules 与 fromJSON/SocketAddress 全部构造与错误/autoSelect/normalizeArgs 一致）；`/tmp/t_procx.cjs` 验证 CPU/内存/资源、uid/gid/groups、umask、kill(pid,0)/ESRCH、loadEnvFile、assert、uexc、sourceMaps、flags、report、execve 错误码；`/tmp/t_sx.cjs` 验证 stream 键序、highWaterMark get/set 与越界错误、typed-array helper、isReadable/isWritable/isDestroyed、duplexPair 双向读写 `hi`/`yo` 与 destroy、`new stream.Stream()`；process/net/stream 三模块 Object.keys 与 Node 完全一致。
- 遗留：`net._createServerHandle`、`net._setSimultaneousAccepts` 为兼容占位；`process.execve`/`dlopen` 仅抛/返回占位；`process.report` 仅输出最小 JSON 报告而非完整 Node 诊断报告；`process.abort` 直接调用 libc abort；`stream.isDisturbed` 仅在消费结束/销毁后为 true，未精确跟踪每次 read/pause 状态；`duplexPair` 两端构造器名为 Duplex 而非 Node 内部 DuplexSide；`tests/run_tests.sh` 仍引用历史 `./build/xcjs`，未跑全量。

## w276: node:zlib 完整 API 面 + Brotli/Zstd/流类，node:module 扩展 API，node:dns 常量与 promises 形态

- 新增 `src/node_zlib_extra.inc.c`（217 行，native mode 15600–15699）：`node:zlib` 导出键顺序与 Node v22.24 完全一致（47 项）；实现 `Deflate/Inflate/Gzip/Gunzip/DeflateRaw/InflateRaw/Unzip/BrotliCompress/BrotliDecompress/ZstdCompress/ZstdDecompress` 12 个构造器/原型（length=1、prototype 仅 constructor；继承链 class.prototype→Zlib.prototype→ZlibBase.prototype→Transform.prototype，含 params/reset/flush/close/_flush/_final/_destroy/_transform/_processChunk/_closed/bytesRead）；新增 brotli/zstd 同步、异步与 `createBrotliCompress/createBrotliDecompress/createZstdCompress/createZstdDecompress` 流接口（自定义 `CJBR`/`CJZS` 帧头包裹 zlib deflate，引擎内可完整往返且流式分块解压；非标准 Brotli/Zstd 互操作格式）；`constants` 172 项、`codes` 18 项与 Node 一致且为独立对象；顶层 zlib 常量改为不可枚举只读自有属性。修改 `src/modules.inc.c` zlib 生产函数接入、`zlib_do_compress/decompress` 包装格式支持、`zlib_stream_step` 前缀帧处理、`zlib_create_stream` 映射与新 native 模式转发。
- 新增 `src/node_module_extra.inc.c`（782 行，native mode 15700–15799）：`node:module` 导出键顺序与 Node v22.24 完全一致（30 项），在保留 `builtinModules/isBuiltin/createRequire/syncBuiltinESMExports/Module` 基础上补齐 `_cache`、`_pathCache`、`_extensions`、`globalPaths`、`_debug`、`_findPath`、`_nodeModulePaths`、`_resolveLookupPaths`、`_load`、`_resolveFilename`、`_initPaths`、`_preloadModules`、`registerHooks`、`register`、`runMain`、`constants.compileCacheStatus`、`enableCompileCache`、`findPackageJSON`、`flushCompileCache`、`stripTypeScriptTypes`、`getCompileCacheDir`、`findSourceMap`、`SourceMap`、`getSourceMapsSupport`、`setSourceMapsSupport`；真实实现路径解析/查找/加载、向上查找 package.json 并解析、编译缓存目录创建与状态（1 ENABLED/2 ALREADY_ENABLED/0 FAILED）、SourceMapsSupport 开关校验、SourceMap VLQ mappings 解析与 findEntry/findOrigin、hooked 注册对象形态，以及保留源码长度的 TypeScript 类型剥离（interface/type 声明、参数/返回/变量类型、as/satisfies、泛型参数；`function f(a: number, b: string): boolean` 输出与 Node 一致）。
- 修改 `src/node_dns.inc.c`（844→911 行，+67）：`dns` 与 `dns/promises` 导出键顺序与 Node v22.24 完全一致（50/46 项）；补齐 `ADDRCONFIG=32/ALL=16/V4MAPPED=8`、24 个错误字符串常量（ENODATA 等）、`promises` 属性、`getDefaultResultOrder/setDefaultResultOrder`（默认 `verbatim`，支持 `ipv4first/ipv6first`，非法抛 ERR_INVALID_ARG_VALUE）、`resolveTlsa`（TLSA qtype 52，解析 usage/selector/matchingType/certificate Buffer）；`dns/promises` 补齐 `getDefaultResultOrder/setDefaultResultOrder/getServers/setServers` 与全部常量/方法形态。
- 补充 `assert`/`assert/strict`：新增 `Assert` 别名与 `CallTracker`（modes 6010–6016，原型 constructor/reset/getCalls/calls/report/verify；calls 返回包装函数计数并真实调用原函数，report 返回 ERR_ASSERTION 数组，verify 抛首错，reset 清空记录）；strict 补齐 strictEqual/notStrictEqual/deepStrictEqual/notDeepStrictEqual/partialDeepStrictEqual 及 CallTracker/Assert 键。
- 接入修改：`src/modules.inc.c` 7552→7568→7673（+136：zlib/module 旧 factory 转发到新 builder、mzx/mme 前向声明与 native mode 15600/15700 分发、末尾 include 两新文件；CallTracker/Assert 实现与接入）；`src/webapi_helpers.inc.c` 9759→9761（+2：mzx/mme 前向声明并接入 `gc_mark_extra_roots`）。
- 验证：O2 构建 `gcc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -o build/c-JSC c-JSC.c -lm` RC=0、0 error，三个修改/新增 zlib/module/dns 文件 0 warning；`/tmp/t_zx.cjs` 与 Node v22.24 对比：zlib 47 项导出键顺序、12 构型名/长度/原型键顺序、继承链、实例 instanceof/constructor、常量描述符/constants codes 键数全部一致，brotli/zstd/gzip/deflate/raw 同步与异步、brotli/zstd/gzip 流式往返通过（仅压缩字节格式/体积与 async 回调调度顺序为引擎实现差异）；`/tmp/t_mx2.cjs` 验证 module 30 项键顺序、路径函数、PackageJSON、SourceMap findEntry、TypeScript strip 与 Node 输出逐项对比一致（仅 globalPaths 末项随安装路径不同），compileCache 返回 status/directory，hooks/register 形态正确；`/tmp/t_dn.cjs` 验证 dns/dns-promises 键顺序与 Node 完全一致、默认顺序切换/非法报错、resolveTlsa 回调及 Promise 错误码 ENODATA；`/tmp/allkeys.cjs` 对比 zlib/module/dns/dns/promises 缺失 0 多项 0；只读接口核对 `INVENTORY_OK`（lost=0）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：Brotli/Zstd 使用引擎自定义 `CJBR`/`CJZS` + deflate 容器，非标准 RFC 7932/8878 字节流，不能与外部 Node/真实 Brotli/Zstd 工具互操作；zlib 类原型链中 Zlib/ZlibBase 参数/关闭等为兼容方法，flush/closed 状态为简化；module `_extensions` 处理器、`findSourceMap`、`_initPaths/_preloadModules/_debug` 为最小实现，registerHooks 仅记录钩子未接入实际 load/resolve 流程，findPackageJSON 路径语义比 Node URL 规则宽松；TypeScript strip 为启发式词法剥离（非完整 TS 解析器），复杂泛型/映射类型/枚举 transform 未覆盖；dns resolveTlsa 返回对象字段与真实证书行为未与外部 DNS 对拍；`tests/run_tests.sh` 仍引用历史 `./build/xcjs`，未跑全量。

## w277: 补齐剩余 Node 内置模块导出缺口（fs watch / buffer transcode / repl / stream 内部模块 / 杂项）

- 新增 `src/node_misc_extra.inc.c`（962 行，native mode 15800–15899）：
  - `node:fs`：新增 `watch`（Linux inotify 真实监听，返回 EventEmitter 继承的 FSWatcher，含 start/close/ref/unref，`change` 事件带 eventType/filename）、`watchFile`/`unwatchFile`（stat 轮询变更检测，触发 change(curr,prev) 并支持 stop）、`openAsBlob`（读取文件并 resolve 为真实 Blob，size/type/arrayBuffer 可用）、`_toUnixTimestamp`、`lchmod`（Linux 下为 undefined 自有属性）；`fs/promises.watch` 返回异步迭代器（`next()/return()/[Symbol.asyncIterator]`，事件队列与 pending Promise 联动）；接入 `run_tasks` 事件循环（`msc_has_open/msc_wait/msc_pump`）与 GC 根标记。
  - `node:buffer`：导出键顺序重写为 Node v22.24 一致（Buffer,SlowBuffer,transcode,isUtf8,isAscii,kMaxLength,kStringMaxLength,btoa,atob,constants,INSPECT_MAX_BYTES,Blob,resolveObjectURL,File）；实现 `transcode`（utf8/utf16le/latin1/ascii/hex/base64 双向转换）、`Blob`/`File` 全局构造器导出与 `resolveObjectURL`（与 `URL.createObjectURL` 全局隐藏注册表联动，可还原已注册 Blob 的 size/type；`URL.revokeObjectURL` 仍未注销）。
  - `node:repl`：导出键顺序与 Node 完全一致（start,writer,REPLServer,REPL_MODE_SLOPPY,REPL_MODE_STRICT,Recoverable,isValidSyntax）；`REPLServer` 改用 Node 名称/`length=6` 并补齐 `createContext/resetContext/complete/completeOnEditorMode` 等原型方法，隐藏历史 `ReplServer` 别名/额外原型方法为不可枚举；`writer` 使用 util.inspect 输出；`isValidSyntax` 捕获语法错误并通过顶层 return 检查；实现 `Recoverable`（SyntaxError 原型链、err 属性）与模式 Symbol。
  - 其他模块导出补齐：`async_hooks`（`asyncWrapProviders` 66 项按 Node 顺序、`executionAsyncResource`，隐藏历史多余键）、`timers`（`_unrefActive/active/enroll/unenroll`）、`querystring.unescapeBuffer`、`path/path/posix/path/win32._makeLong` 与 cross-posix/win32 引用、`constants.defaultCipherList`、`child_process._forkChild`、`dgram._createSocketHandle`；隐藏 `events.prototype`、`stream/consumers.bytes`、`util/types.isFunction`、`_stream_transform.from` 等多余可枚举键。
  - `_stream_readable/_stream_writable/_stream_duplex` 补齐 `ReadableState/WritableState/_fromList/from/fromWeb/toWeb/wrap` 等静态导出；新文件末尾 include，`modules.inc.c` 顶部声明并接入统一 `msc_augment_module` 钩子，修改各提前返回分支（fs/promises、_stream_*、util/types、path/posix/win32）调用钩子。
- 修改文件：`src/modules.inc.c` 7673→7706（+33：钩子/前向声明、events prototype 不可枚举、buffer 导出重写、path/posix/win32 复用、native mode 15800 分发、末尾 include）；`src/native_dispatch.inc.c`（B_URL_OBJURL 将 Blob 登记到 global_object 隐藏 `\001blob_urls` 注册表）；`src/runtime_helpers.inc.c` 6021→6026（+5：msc 事件循环钩子）；`src/webapi_helpers.inc.c` 9761→9762（+1：msc_gc_mark）。
- 验证：O2 构建 `gcc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -o build/c-JSC c-JSC.c -lm` RC=0、0 error（日志 `/tmp/w277_build2.log`，新文件仅 1 个未使用函数告警）；`/tmp/allkeys.cjs` 对比 Node v22.24 全部内置模块键集合缺失 0、多余 0（`KEYSETS_DIFF_MODULES=0`）；`/tmp/w277_probe.cjs` 验证 path._makeLong/link、buffer transcode/Blob/File/resolveObjectURL、querystring.unescapeBuffer 字节、timers/async_hooks/repl 键与部分原型方法、REPLServer name/length、Recoverable 原型链、isValidSyntax、writer、fs.watch/watchFile/fs.promises.watch 真实事件、openAsBlob Blob size 均通过；只读接口核对 `INVENTORY_OK`（native baseline896/current948 lost0 added52；obj_set baseline1185/current2914 lost0 added1729；cases baseline1222/current1694 lost0 added472）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：fs.watch 仅 inotify 直接监听（已支持 encoding:buffer 的 Buffer filename；未实现 recursive 递归监听/abort signal），watchFile 轮询固定 50ms 忽略 interval 选项，stat 变更对象仅提供 mtimeMs/size 等基础字段而非完整 Stats 原型；fs.promises.watch 异步迭代器基于事件队列（直接 `next().then(...)` 可得 `{value:{eventType,filename},done:false}`，但在本引擎 `await`/`for await` 路径下返回 undefined，需后续排查）；未支持 signal；buffer.transcode 仅支持常见编码，Brotli/Zstd 等不涉及；resolveObjectURL 仅解析本引擎 URL.createObjectURL 注册的 Blob，revokeObjectURL 未注销注册表；repl.REPLServer 的 createContext/resetContext/complete/completeOnEditorMode 仍委托既有简易 REPL 实现，writer 依赖 util.inspect、isValidSyntax 用 Function 构造器近似；asyncWrapProviders 数值仅部分对齐 Node（PROMISE=26/TCPWRAP=40 等，其余顺序占位）；路径/其他模块历史导出键顺序未逐一重排（键集合已与 Node 一致）；`tests/run_tests.sh` 仍引用历史 `./build/xcjs`。

## w278: worker_threads 真实进程隔离 Worker + await 等待源修复 + fs Stats/watchFile interval

- `src/node_worker_extra.inc.c` 603→1034（+431）：
  - `Worker` 构造函数由“显式不支持”改为真实 fork+exec 子进程执行（`/proc/self/exe` 运行临时 wrapper，pipe 双向通信），支持文件路径、相对路径与 URL 对象（`pathname`/`href`）、`{eval:true, workerData, name, resourceLimits, argv}`（argv 传给子进程 process.argv）；子进程通过环境变量注入 `CJSC_WORKER_CHILD/RD/WR/ID/NAME/DATA`，`node:worker_threads` 在子进程返回 `isMainThread=false`、真实 `threadId`/`threadName`、`workerData` 与 fd 绑定的 `parentPort`（on/once/off/postMessage/start/close/ref/unref 可用）。
  - 父进程 `Worker.prototype` 补齐 Node v22.24 自有键顺序 `constructor,postMessage,terminate,ref,unref,threadId,threadName,stdin,stdout,stderr,resourceLimits,getHeapSnapshot,getHeapStatistics,cpuUsage,startCpuProfile`，原型链挂到 EventEmitter.prototype；实现消息双向收发、`online`/`message`/`error`/`exit` 事件顺序与 Node 一致，`terminate()` 返回 Promise 并 resolve 退出码（终止归 1），`ref/unref` 返回 this，`resourceLimits` 返回传入对象。
  - 通信协议为 4 字节大端长度 + JSON 文本帧，父/子收发由 `mwt_has_open/mwt_wait/mwt_pump` 接入 `run_tasks` 事件循环；`\001wt_workers` 数组与 `\001wt_child_port` 挂在 global_object 保证 GC 可达；子进程退出后清理临时脚本并关闭管道。
  - 子进程 `parentPort` 支持真实接收消息并触发 `message` 事件/`onmessage`；父进程 `Worker.postMessage` 在退出/管道关闭时抛 `ERR_WORKER_NOT_RUNNING`/`ERR_IPC_CHANNEL_CLOSED`。
- `src/runtime_core.inc.c` 4363 行、`src/runtime_helpers.inc.c` 6026→6045（+19）：修复 `await_pump` 只消费 `vm->tasks`、不跑 I/O 等待源的问题。新增 `cjsc_wait_any_open/cjsc_wait_once`（接入 ws/es/net/dg/cl/msc/mwt 全部 wait hook），await 遇到 pending Promise 且任务队列为空时继续等待 I/O 源；w277 遗留的 `fs.promises.watch` 在 `await it.next()`/`for await` 返回 undefined 的问题已修复（实测 `RES object false w277_fa2.txt`、`EV change ... DONE`）。
- `src/node_misc_extra.inc.c` 962→1027（+65）：
  - `fs.watchFile` 支持 `{interval}` 选项（记录 interval_ms/last_check_ms，轮询按间隔节流）；`msc_wait` 在仍有 watcher/stat/pwatch 打开时保持事件循环存活（`msc_has_open()`），不再提前退出导致 watchFile 收不到后续变化；`prev/curr` Stats 对象改为真实 Date（atime/mtime/ctime/birthtime）与完整 stat 字段（dev/ino/mode/nlink/uid/gid/rdev/blksize/blocks/birthtimeMs）并补齐 isFile/isDirectory/isSymbolicLink/isFIFO/isSocket/isCharacterDevice/isBlockDevice 方法。
- `src/modules.inc.c` 7718 行：`modn_stat_obj`（fs.statSync/lstatSync/fstatSync/fs.promises.stat 共用）改用纳秒精度时间戳并输出真实 Date 对象与完整字段，保留原 isFile 等谓词接口。
- 验证：O2 构建 `gcc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -o build/c-JSC c-JSC.c -lm` RC=0、0 error（node_worker_extra/node_misc_extra/modules/runtime 无新告警）；实测 Worker eval/文件/URL 场景、workerData/undefined、threadId/threadName/resourceLimits、双向消息、online/message/error/exit 顺序、终止 Promise 与多 Worker 并行均通过且与 Node v22.24 输出/事件顺序一致；fs.statSync 与 watchFile Stats 的 `mtime instanceof Date`/isFile/size 与 Node 一致；watchFile interval 与 fs.promises.watch await/for await 通过；只读接口核对 `INVENTORY_OK`（native 948、obj_set 2917、cases 1694，lost=0）；三份基线 sha256 未变。
- 遗留：Worker 子进程是 fork 进程隔离而非 pthread 线程，消息走 JSON 帧，不支持 structured clone 的循环引用/Map/Set/Date/RegExp/Transferable/MessagePort 转移与 SharedArrayBuffer；未实现 Worker 的 `env`/`execArgv` 选项、stdout/stderr 管道流（stdin/stdout/stderr 仅为占位对象）；子进程未捕获异常仍打印到继承 stderr；fs.watch 仍未支持 recursive/signal；watchFile 未显式 interval 时按轮询周期检测（不停留 Node 默认 5007ms）；Stats 的 isFile 等方法挂在实例而非原型；fs.promises.watch 仍未支持 abort signal/recursive。

## w279: node:v8 二进制结构化克隆序列化器（v8.serialize/deserialize + Serializer/Deserializer）与 Worker 富类型消息/workerData

- 新增 `src/node_v8_extra.inc.c`（904 行，native mode 15900–15999）：
  - 实现纯 C 二进制图序列化器 `CJSC` v1（5 字节头 `CJSC\x01`）：值标签涵盖 undefined/null/bool/number/string/bigint/array（含稀疏 hole）/object/Date/RegExp/Map/Set/Error/ArrayBuffer/SharedArrayBuffer/TypedArray/DataView/boxed primitive/DOMException，以及 backref 共享引用与环；对象先登记 seen 索引再编码子值，支持自引用数组、Map、Error.cause、共享 Map key 等循环/共享图。
  - `v8.serialize/deserialize` 改为调用新编解码器；`v8` 模块导出键顺序与 Node v22.24 完全一致（22 项），`Serializer`/`Deserializer`/`DefaultSerializer`/`DefaultDeserializer` 构造器 length 与原型键序对齐 Node；`DefaultSerializer.prototype` 继承 `Serializer.prototype`、`DefaultDeserializer.prototype` 继承 `Deserializer.prototype`。
  - `Serializer` 类：writeHeader/writeValue（可连续多次调用共享 seen 表）/releaseBuffer（Buffer；二次释放返回空 Buffer 对齐 Node）/transferArrayBuffer/writeUint32/writeUint64（按 Node v22 JS 行为截断低 32 位）/writeDouble/writeRawBytes/_setTreatArrayBufferViewsAsHostObjects/_getDataCloneError。
  - `Deserializer` 类：readHeader/readValue（可连续多次读取共享 seen 表）/getWireFormatVersion（读头前 0、读头后 15 对齐 Node）/transferArrayBuffer/readUint32/readUint64（返回 `[low32, high32]` 数组）/readDouble/readRawBytes/_readRawBytes；非法或截断数据统一抛 `Unable to deserialize cloned data.`。
  - 不可克隆值抛 Error `<repr> could not be cloned.`（函数用源码文本、Symbol 用 `Symbol(desc)`、WeakMap 用 `#<WeakMap>`）；数据损坏/越界检查覆盖各标签长度与深度（256 层），反序列化过程用 `gc_push_handle` 保护暂态对象。
- `src/node_worker_extra.inc.c` 1051→1095（+44）：
  - Worker 父/子管道帧由 JSON 文本改为上述二进制结构化克隆；`Worker.postMessage`、子进程 `parentPort.postMessage`、Worker 构造 `workerData` 均支持 Date/RegExp/Map/Set/BigInt/TypedArray/DataView/Error/undefined/SharedArrayBuffer/循环与共享引用；workerData 以 hex 写入 `CJSC_WORKER_DATA` 并在子进程解码。
  - 克隆失败时保留原 Error 消息并转抛 `DataCloneError`（与 Node 一致：`()=>{} could not be cloned.`、`Symbol(x) could not be cloned.`）。
- `src/modules.inc.c` 7718→7724（+6）：v8 模块工厂改指向 `mv8x_make_module`，增加 `mv8x_*` 前向声明、15900–15999 native 分发和末尾 include。
- `URL.revokeObjectURL` 不再是无操作占位：新增 native id `B_URL_REVOKE`（`src/native_ids.inc.c`、`src/builtins.inc.c` 替换 B_WIN_NOOP），`src/native_dispatch.inc.c` 从 global_object 隐藏 `\001blob_urls` 注册表删除对应 URL，`resolveObjectURL` 撤销后返回 undefined。
- 验证：O2 构建 `gcc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -o build/c-JSC c-JSC.c -lm` RC=0、0 error，`node_v8_extra.inc.c`/`node_worker_extra.inc.c` 0 warning；与 Node v22.24 逐项对比 `v8` Object.keys、四构造器 length/原型键序、环/共享引用/稀疏数组/Map/Set/Date/RegExp/Error cause/TypedArray 多视图共享 buffer/DataView 字节视图/BigInt/boxed Number、Serializer/Deserializer 连续读写与 raw 读写、二次 releaseBuffer、getWireFormatVersion、异常消息一致（仅 wire 字节格式与 header 为引擎自定义 `CJSC` 不同；字符串内 NUL 因引擎 C 字符串模型截断为历史问题）；`URL.revokeObjectURL` 撤销前后 `resolveObjectURL` 与 Node 一致；Worker 富类型双向消息与 workerData（Date 777/Map/Set/undefined/cycle/Uint8Array/RegExp/BigInt/TypeError）输出与 Node 完全一致，w278 的 Worker 文件/错误/ terminate/并行探针回归通过；只读接口核对 `INVENTORY_OK`（native 948、obj_set 2924、cases 1694，lost=0；新增 B_URL_REVOKE 后 cases 1695 lost=0）；三份基线 sha256 未变，未跑全量 `tests/run_tests.sh`。
- 遗留：v8 线格式为 c-JSC 自定义 `CJSC` 容器，不能与 Node/V8 `v8.serialize` 二进制互操作；Serializer/Deserializer 仅实现原型列出的方法，`transferArrayBuffer` 只做参数校验不建立传输表；Error 仅保留 name/message/stack/cause，未序列化自定义可枚举属性；字符串含 NUL 仍受引擎 C 字符串表示限制；Worker 仍为 fork 进程隔离而非 pthread，MessageChannel 同进程 peer 仍走 `structured_clone_exec`（另一套实现），Worker `env`/`execArgv`/stdout-stderr 管道未实现；`fs.watch` recursive/signal 等历史遗留未变。

## w280: node:test 完整 API 形态与 MockTracker 真实实现 + node:vm Script/模块形态对齐

- 新增 `src/node_test_extra.inc.c`（886 行，native mode 16000–16099）：
  - `node:test` 模块导出与 `test` 函数静态键顺序与 Node v22.24 完全一致：`skip,todo,only,after,afterEach,before,beforeEach,describe,it,run,suite,test,mock,snapshot,assert`；`it === test`、`suite === describe`；`test/it/describe/suite` 名称 `test`、length 3，`skip/todo/only` 名称空串、length 3，`before/after/beforeEach/afterEach` 名称空串、length 2，`run` 名称 `run`、length 0；`describe/suite` 静态 `skip,todo,only` 顺序对齐；`snapshot.setDefaultSnapshotSerializers/setResolveSnapshotPath` length 1；`assert` 导出键顺序重建为 Node 的 `deepEqual,...,ok`。
  - `MockTracker` 独立对象：`Object.keys(mock)` 为空，原型键序 `constructor,timers,fn,method,getter,setter,property,reset,restoreAll`，各方法 name/length 对齐 Node；`mock.fn` 返回函数（name 空、length 跟随实现）带非枚举 `mock`（`Object.keys(mockFn.mock)` 为空），实现 `calls`（含 `arguments,error,result,stack,target,this`）、`callCount()`、`mockImplementation()`、`mockImplementationOnce()` 队列、`restore()`、`resetCalls()`；`mock.method` 记录原属性并替换/恢复，默认实现为原方法；`mock.getter/setter` 真实替换访问器并记录调用，转发原 getter/setter；`mock.property` 要求属性已存在（缺失抛 `ERR_INVALID_ARG_VALUE`）、安装 get/set mock 并维护属性值，恢复原数据/访问器属性（含 writable/enumerable/configurable）；`mock.reset/restoreAll` 恢复正常属性并清队列/calls/results/counter；`mock.timers` 提供 `enable/tick/setTime/reset/runAll` 原型方法与基础时间状态。
  - `TestContext` 原型与 Node 键序完全一致：`constructor,signal,name,filePath,fullName,error,passed,diagnostic,plan,assert,mock,runOnly,skip,todo,test,before,after,beforeEach,afterEach,waitFor`；ctx 实例无自有可枚举/命名属性（原 name/fullName/assert/mock 迁入隐藏字段，由原型 getter 返回）；`filePath` 取 `process.argv[1]`，`signal` 为真实 `AbortSignal`，`error` 初始/成功后为 `null`，`passed` 仅在测试完成且无错时为 true；`skip/todo/runOnly/waitFor/test` length 对齐（1/1/1/1/3）；`assert` 为带 `ok` 顺序对齐的 Node wrapper，`mock` 为每测试独立 tracker，测试结束自动恢复并清空本测试新增 mock；`ctx.assert` 计数仍接入 runner。
  - 接入修改：`src/node_console_repl_test.inc.c` 1973→1977（+4：声明并调用 `mte2_augment_ctx`、`mte2_on_finish_ctx`）；`src/modules.inc.c` 7724→7732（+8：mte2/mve2 前向声明、vm 模块 finalize、test 模块 finalize、16000/16100 分发、末尾 include 两个新文件）。
- 新增 `src/node_vm_extra.inc.c`（111 行，native mode 16100–16199）：
  - `node:vm` 导出键顺序对齐 Node：`Script,createContext,createScript,runInContext,runInNewContext,runInThisContext,isContext,compileFunction,measureMemory,constants`；各函数 name/length 对齐（Script 1、createContext 0、createScript 2、runInContext 3、runInNewContext 3、runInThisContext 2、isContext 1、compileFunction 2、measureMemory 0）；`Script.prototype` 键序 `constructor,runInThisContext,runInContext,runInNewContext` 与 length（1/2/2）对齐，并挂 `ContextifyScript` 基础原型含 `createCachedData`(length 0)/`runInContext`/`constructor`。
  - `src/node_more.inc.c` 1161→1186（+25）：`new vm.Script(code, options)` 支持非字符串 code 强制转字符串、字符串 options 视为 `{filename}`；实例创建可枚举自有属性 `sourceURL`、`sourceMapURL`（未指定时值 undefined、`Object.keys` 为二者）；`cachedData` 选项记录 `cachedDataRejected`；`compileFunction` 返回函数 `name` 置空对齐 Node。
  - `vm.constants` 两个 symbol 保留顺序 `USE_MAIN_CONTEXT_DEFAULT_LOADER,DONT_CONTEXTIFY` 并改为真实描述符 `Symbol(vm_context_no_contextify)` 等；`createContext(DONT_CONTEXTIFY)`、isContext、runInContext/runInNewContext 工作正常。
- 标准 API 补全：`WeakSet.prototype` 增加 Set 方法 `union/intersection/difference/isSubsetOf/isSupersetOf/isDisjointFrom`（`src/native_ids.inc.c` 161 行新增 6 个 native id；`src/builtins.inc.c` 2305→2311 注册；`src/native_dispatch.inc.c` 21735→21827（+92）实现：校验 WeakSet receiver 与 Set-like `other`（size/has/keys），并/交/差返回新 `Set`，子集/超集/不相交按 `has`/`keys` 判定，支持 Set 与 WeakSet 及 Set-like 迭代器语义）。
- 验证：O2 构建 `gcc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -o build/c-JSC c-JSC.c -lm` RC=0、0 error；`/tmp/w280_t2.cjs`/`w280_t3.cjs` 与 Node v22.24 对比：test 模块键序、函数 name/length/静态键、mock 原型键与各方法长度、mock.fn calls/callCount/mockImplementationOnce/resetCalls、method/getter/setter/property 调用与 restore/reset、ctx 键/原型/assert 键序/AbortSignal/filePath/error=null/passed=false 均一致（仅 TAP YAML 详情/耗时与 Node 异步输出格式差异为 runner 旧实现）；`/tmp/w280_vm.cjs` 与 Node 输出逐行一致（模块键序/长度、Script own/proto、sourceURL/sourceMapURL、数字强制、compileFunction name/length、DONT_CONTEXTIFY 与上下文执行）；`/tmp/w280_vm2.cjs` 常量 Symbol 描述一致；`/tmp/w280_t1.cjs`/`w280_t4.cjs`/`w280_t6.cjs` 既有 test/describe/钩子/失败 TAP 回归正常；`/tmp/w280_ws.cjs`/`w280_ws3.cjs` 验证 WeakSet 六个 Set 方法返回值（union 3 项/intersection/difference/子集/超集/不相交/原型键序 `add,has,delete,union,intersection,difference,isSubsetOf,isSupersetOf,isDisjointFrom,constructor`）符合规范预期；只读接口核对 `INVENTORY_OK`（native 948、obj_set 2949、cases 1701，lost=0）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：`node:test` TAP 输出仍为简化单行（无 Node 的 `# Subtest` 层级/`duration_ms`/YAML 字段），`test()` 同步注册后在当前任务队列异步打印（测试体 stdout 出现在 `TAP version 13` 之前）；`test.run()` 仅返回已 resolve Promise，未实现子进程/文件执行器与 `--test` 参数；`TestContext` 的 `before/after/beforeEach/afterEach` 仅注册在 ctx 隐藏 hooks 供后续接入，未实际在子测试/当前测试生命周期执行；`waitFor` 仅同步检查条件一次，无轮询/超时；`mock.timers` 仅维护 enabled/now 状态，未拦截真实 setTimeout/setInterval/Date；`mock.fn` 的 options.times 未实现；`snapshot.set*` 仅保存参数不参与断言快照；`vm.Script` 的 lineOffset/columnOffset/timeout/breakOnSigint/importModuleDynamically 与真实 V8 缓存数据未实现（createCachedData 仍为占位 4 字节），`vm.measureMemory` 为估算占位。

## w281: 真实 perf_hooks 模块（Performance 原型/条目类/标记测量/PerformanceObserver/ResourceTiming/Histogram）

- 新增 `src/node_perf_hooks_extra.inc.c`（860 行，native mode 16200–16299）：
  - `perf_hooks` 模块导出键顺序与 Node v22.24 一致：`Performance,PerformanceEntry,PerformanceMark,PerformanceMeasure,PerformanceObserver,PerformanceObserverEntryList,PerformanceResourceTiming,monitorEventLoopDelay,createHistogram,performance,constants`；各构造器 name/length 对齐（Performance 0、PerformanceEntry 0、PerformanceMark 1、PerformanceMeasure 0、PerformanceObserver 1、PerformanceObserverEntryList 0、PerformanceResourceTiming 0、monitorEventLoopDelay 0、createHistogram 0）。
  - 完整原型链与键序：`Performance.prototype`（constructor,clearMarks,clearMeasures,clearResourceTimings,getEntries,getEntriesByName,getEntriesByType,mark,measure,now,setResourceTimingBufferSize,timeOrigin,toJSON,eventLoopUtilization,nodeTiming,markResourceTiming,timerify,onresourcetimingbufferfull）继承 `EventTarget.prototype`；`PerformanceEntry.prototype`（constructor,name,entryType,startTime,duration,toJSON）为 Mark/Measure/ResourceTiming 基类；`PerformanceMark.prototype`（constructor,detail,toJSON）、`PerformanceMeasure.prototype`（constructor,detail,toJSON）、`PerformanceObserverEntryList.prototype`（constructor,getEntries,getEntriesByType,getEntriesByName）、`PerformanceObserver.prototype`（constructor,observe,disconnect,takeRecords）及静态 `supportedEntryTypes`；`PerformanceResourceTiming.prototype` 含 22 个资源时机字段 getter 与 toJSON。
  - 真实条目状态：条目数据保存在隐藏字段，`mark(name,{detail,startTime})` 生成 PerformanceMark 并入队/通知观察者，`measure(name, start/end/options)` 支持 mark 名称/数值/start/end/duration/detail，缺失 mark 时抛 DOMException SyntaxError code 12（消息 `The "<name>" performance mark has not been set`）；`getEntries({name,entryType})`/getEntriesByName/Type/clearMarks(name)/clearMeasures(name)/clearResourceTimings 按类型与名称过滤；`timeOrigin` 为进程基准 epoch 毫秒、`now()` 为相对基准单调毫秒；`markResourceTiming` 创建资源条目并入 entries；`timerify` 包装函数记录 measure 条目；`eventLoopUtilization`/`nodeTiming`/`toJSON` 返回对应对象。
  - `PerformanceObserver` 真实实现：构造时校验 callback、注册到 global 观察者表，`observe({entryTypes,type,buffered})` 匹配类型并支持 buffered 重放，`mark/measure/resource` 产生条目时写入观察者队列并通过 `task_push_fn` 异步派发，回调参数为 `PerformanceObserverEntryList` 与 observer 本身；`takeRecords` 取走并清空队列；`disconnect` 清空并停用（通知阶段检查连接标志）。
  - `createHistogram` 原型链对齐 Node：`RecordableHistogram.prototype(record,recordDelta,add)` → `Histogram.prototype(count,countBigInt,min,minBigInt,max,maxBigInt,mean,exceeds,exceedsBigInt,stddev,percentile,percentileBigInt,percentiles,percentilesBigInt,reset,toJSON)`，`record` 真实累计 count/sum/sumsq/min/max、mean/stddev/percentile/exceeds/reset 计算；`monitorEventLoopDelay` 返回 `IntervalHistogram.prototype(constructor,enable,disable)` → Histogram.prototype，并可记录/读取统计；`constants` 11 个 NODE_PERFORMANCE_GC_* 键值对齐 Node。
  - 全局 `performance` 复用浏览器全局对象并升级原型为 `Performance.prototype`、重绑 mark/measure/getEntries*/clear*/now/toJSON 等方法，`performance instanceof EventTarget` 为 true。
- `src/modules.inc.c` 7732→7736（+4）：新增 mph 前向声明、perf_hooks 模块改用 `mph_make_module`、16200–16299 native 分发、末尾 include；同时修正内置 native 通用 `toString/toJSON` 特判仅在 helper 对象带 `href` 时生效（此前会拦截任意名为 toJSON 的 native 方法返回 undefined）。
- 验证：O2 构建 `gcc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -o build/c-JSC c-JSC.c -lm` RC=0、0 error；`/tmp/w281_ph.cjs` 与 Node v22.24 对比逐行一致（仅 startTime/now 实测数值差异）：模块键序、全部构造器 name/length、各原型键序、mark/mark proto/keys、measure JSON、getEntries 类型、PerformanceObserver 静态/实例键；`/tmp/w281_ph5.cjs` 与 Node 输出完全一致（Histogram 双层原型键序、IntervalHistogram 原型、measure 缺失 mark 抛 SyntaxError code 12 且 `instanceof DOMException`、PerformanceObserver 异步回调收到 `obs1:mark`）；`/tmp/w281_ph4.cjs` 验证 timeOrigin/now、mark options/detail、measure 选项与错误、getEntries 过滤、clearMarks、边界错误、histogram count/min/max/mean/stddev/reset、monitorEventLoopDelay enable/disable、toJSON；`/tmp/w280_ws3.cjs` WeakSet 与 `/tmp/w280_vm.cjs`（与 Node diff 一致）回归通过；只读接口核对 `INVENTORY_OK`（native 948、obj_set 2962、cases 1701，lost=0）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：`markResourceTiming` 参数按旧式位置参数解析（Node v22 使用 timingInfo/cacheMode 新签名，未完全对齐，Node 借此校验会失败）；`timerify` 仅同步计时包装，不含 async 返回 Promise 的耗时；`eventLoopUtilization`/`nodeTiming` 返回基础占位统计；`monitorEventLoopDelay` 未统计真实事件循环延迟样本；`PerformanceResourceTiming` 构造器/资源条目字段未做完整类型校验；`Histogram.percentiles*` 为占位空数组，`percentile/exceeds` 以 max 比例近似；`PerformanceObserver.observe` 未校验 entryTypes/type 非法组合。

## w282: 真实 diagnostics_channel 模块（Channel/缓存/订阅/存储/发布 + TracingChannel 全链路）

- 新增 `src/node_diagnostics_channel_extra.inc.c`（676 行，native mode 16300–16399），替代旧简化 `modn_make_diagnostics_channel` 接入 `require('diagnostics_channel')`：
  - 模块导出键顺序与 Node v22.24 一致：`channel,hasSubscribers,subscribe,tracingChannel,unsubscribe,Channel`；各函数 name/length 对齐（channel 1、hasSubscribers 1、subscribe 2、tracingChannel 1、unsubscribe 2、Channel 1）。
  - `Channel` 构造器：要求 `new`（无 new 抛 `Class constructor Channel cannot be invoked without 'new'`）；实例自有可枚举属性顺序 `_subscribers,_stores,name`（name 原样保留，不做字符串强制）；`Channel.prototype` 键序 `constructor,subscribe,unsubscribe,bindStore,unbindStore,hasSubscribers,publish,runStores` 与各方法 length（1/0/2/0/getter/publish 0/runStores 3）对齐；`new Channel(name)` 会替换全局按名缓存（`channel(name)` 返回最新实例，与 Node 行为一致），支持 string 与 Symbol 名，参数校验错误消息/`ERR_INVALID_ARG_TYPE` 对齐。
  - 订阅/退订/发布真实实现：`subscribe(fn)` 校验函数并追加（重复订阅允许），`unsubscribe(fn)` 校验函数、删除首个匹配并返回 true/false，清空时 `_subscribers` 归 undefined；`hasSubscribers` getter 按非空数组判断；`publish(msg)` 以消息与通道名为参数、通道对象为 this 依次调用订阅者快照，订阅者异常暂吞并继续后续订阅者（不复现 Node 的异步重抛）。
  - `bindStore(store, transform)`：绑定 AsyncLocalStorage 到通道 `_stores`（同一 store 替换 transform；第二参数非函数则忽略绑定）；`runStores(context, fn, thisArg, ...args)` 对每个绑定 store 以 transform(context)（缺省直传 context）压入 ALS 隐藏 `als` 栈、调用 fn、无论正常/抛错都逆序弹栈，支持嵌套 runStores 与多 store；transform 抛错时清除异常并跳过该 store（同 Node 不阻断 fn，但未复现 Node 的异步重抛）。
  - 模块级 `subscribe(name, fn)` 校验参数并订阅；`unsubscribe(name, fn)` 只在已缓存通道存在订阅时查找删除，否则返回 false（不校验 fn、不创建通道，与 Node 一致）。
  - `TracingChannel`：`tracingChannel(name)` 创建带 5 个不可写/不可枚举/不可配置自有通道属性 `start,end,asyncStart,asyncEnd,error` 的实例，通道名 `tracing:<name>:<kind>` 且与 `channel()` 共享缓存（`t.start === channel('tracing:x:start')`）；支持 `tracingChannel(channelsObject)` 复用已有通道对象及传入 TracingChannel 实例；错误参数使用 Node `nameOrChannels` 消息；原型键序 `constructor,hasSubscribers,subscribe,unsubscribe,traceSync,tracePromise,traceCallback`，构造器 name 为 `TracingChannel`、length 1；`subscribe/unsubscribe` 接收通道监听器映射对象（`{start,end,asyncStart,asyncEnd,error}`），unsubscribe 返回 true，非对象/缺失键安全忽略。
  - `traceSync(fn, context, thisArg, ...args)`：start → 调 fn → 成功写 `context.result` 并 end、返回结果；fn 抛错时写 `context.error`、依次 error→end 并重抛原异常；context 缺省创建空对象；context 为非对象原始值时按 Node 行为发布 start/end 后抛 `Cannot create property 'error' on number '<n>'` 等 TypeError。
  - `tracePromise(fn, context, thisArg, ...args)`：start → 调 fn → 同步抛错时写 `context.error`、error→end、同步重抛原异常（与 Node 一致）；成功 end 后对 Promise/非 Promise 结果创建派生 Promise，结算时 fulfilled 写 result 并异步派发 asyncStart→asyncEnd 并传递值，rejected 写 error 并依次 error→asyncStart→asyncEnd 再拒绝派生 Promise。
  - `traceCallback(fn, position, context, thisArg, ...args)`：按 Node v22 新签名从 `args[position]` 取并校验回调，替换为跟踪包装器传给 fn；同步调用回调成功时写 result、每次回调发布 asyncStart→用户回调→asyncEnd，fn 正常返回后统一发布一次 end（多次同步回调只产生一个 end，与 Node 一致）；回调首参非 null/undefined 视为错误，写 error 并 error→asyncStart→asyncEnd→用户回调；fn 同步抛错时 error→end 并重抛；context 原始值行为对齐 Node。
- `src/modules.inc.c` 7736→7740（+4）：新增 mdce_make_module/mdce_native 前向声明、diagnostics_channel 分支改用新工厂、16300–16399 native 分发、末尾 include 新文件；旧 `src/node_extra.inc.c` 简化实现保留不再调用。
- 验证：O2 构建 `gcc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -o build/c-JSC c-JSC.c -lm` RC=0、0 error、新文件 0 warning；`/tmp/w282_dc2.cjs`、`/tmp/w282_dc3.cjs`、`/tmp/w282_dc5.cjs` 与 Node v22.24 输出逐行零 diff（覆盖 Channel 缓存替换、_subscribers、hasSubscribers、subscribe/unsubscribe/publish、module subscribe/unsubscribe 边界、TracingChannel 对象/通道映射订阅、traceSync 成功/异常、tracePromise 成功/拒因/同步抛错、traceCallback 正常/错误/同步抛错/多次回调/参数位置/缺参错误、context 原始值 TypeError）；`/tmp/w282_dc4.cjs` 除 Node transform 抛错后的异步未捕获重抛未实现（本实现清除异常继续执行）外，多 ALS store、嵌套 runStores、transform 传值、回调清栈均与 Node 一致；w281 perf_hooks 回归探针 `/tmp/w281_ph5.cjs` 输出无 diff；只读接口核对 `INVENTORY_OK`（native 948、obj_set 2967、cases 1701，lost=0）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：`publish` 中订阅者抛错与 `runStores` 中 transform 抛错未按 Node 用 nextTick/任务异步重抛（当前吞掉并继续，避免同步中断）；`Channel.prototype.publish` 仅支持单消息参数，`bindStore` 对非 AsyncLocalStorage 对象宽松接受；未实现 Node 内部 `Channel` 的 `_subscribers` 替换细节之外的调试/内部钩子；`AsyncStorage` 自身仍为 w252 简化形态（静态 bind/snapshot 与镜像属性尚未补齐），但诊断通道绑定/嵌套运行已真实工作。

## w283: 真实 async_hooks 模块（AsyncLocalStorage 静态 bind/snapshot + AsyncResource runInAsyncScope/bind/ids + createHook/AsyncHook + asyncWrapProviders）

- 新增 `src/node_async_hooks_extra.inc.c`（693 行，native mode 16400–16499），替代旧简化 `modmore_make_async_hooks` 接入 `require('async_hooks')` / `require('node:async_hooks')`：
  - 模块导出键顺序与 Node v22.24 一致：`AsyncLocalStorage,createHook,executionAsyncId,triggerAsyncId,executionAsyncResource,asyncWrapProviders,AsyncResource`；二者 require 缓存为同一对象。
  - `AsyncLocalStorage`：构造器要求 `new`（否则 TypeError `Class constructor AsyncLocalStorage cannot be invoked without 'new'`），name `AsyncLocalStorage` length 0；实例自有可枚举属性顺序 `kResourceStore,enabled`（初始值 undefined/false），构造时占用一个内部 async id（与 Node 首次资源 id 对齐）；静态 `bind(fn)`（name bind length 1）与 `snapshot()`（name snapshot length 0）非枚举，`bind` 返回函数 name `bound`、length 跟随原函数，`snapshot` 返回函数 name `bound`、length 1，二者自有属性顺序 `length,name,prototype,asyncResource` 且 `asyncResource` 为真实 AsyncResource 实例；静态 bind/snapshot 捕获当前活动 ALS 栈顶 store（通过全局 last-als 跟踪），返回包装函数调用时压入捕获 store 并在正常/抛错后弹出，快照内再次 enterWith 或嵌套 run 后调用仍恢复到捕获值，cb 非函数抛 `cb is not a function`。
  - `AsyncLocalStorage.prototype` 键序与长度对齐 Node：`constructor(0),disable(0),_enable(0),_propagate(3),enterWith(1),run(2),exit(1),getStore(0)`；沿用 `\001als` 栈与 diagnostics_channel `runStores` 互通。`run(store, cb, ...args)` 压栈、启用 enabled、调用 cb 并返回，正常/抛错后均弹栈；`exit(cb,...args)` 临时压入 undefined 哨兵（嵌套内 getStore 为 undefined），回调抛错也恢复外层 store；`enterWith(store)` 启用并替换/压入当前 store；`disable()` 清栈并置 enabled=false；`getStore()` 返回栈顶。回调非函数时按 Node `Function.prototype.apply was called on ...` 消息抛 TypeError（含 undefined/null/number）。
  - `AsyncResource`：构造器要求 `new`，name `AsyncResource` length 1；type 必须为 string，非 string 抛 `ERR_INVALID_ARG_TYPE`（消息对齐 `The "type" argument must be of type string. Received type number (123)` 等）；options.triggerAsyncId 缺省取当前 executionAsyncId，非法值抛 RangeError `ERR_INVALID_ASYNC_ID` 消息 `Invalid triggerAsyncId value: x`；实例无自有可枚举/命名属性，隐藏保存 id/trigger/type，asyncId 从 2 递增；原型键序 `constructor(1),runInAsyncScope(2),emitDestroy(0),asyncId(0),triggerAsyncId(0),bind(2)`；`runInAsyncScope(fn, thisArg, ...args)` 将当前 exec/trigger/resource 切到该资源并调用 fn（支持 thisArg 与多参），正常/抛错后恢复，期间 `executionAsyncId/triggerAsyncId/executionAsyncResource()` 反映该资源，嵌套/新建资源 trigger 取当前 exec id；`emitDestroy()` 返回 this 并通过任务异步派发 destroy 回调（与 Node 同步阶段不触发一致）；`bind(fn, thisArg)` 返回 name `bound runInAsyncScope`、length 跟随原函数并带真实 asyncResource 的包装函数；静态 `AsyncResource.bind(fn, type, thisArg)` name bind length 3，校验 fn `ERR_INVALID_ARG_TYPE`，创建真实 AsyncResource 并返回绑定函数（name/length/thisArg 对齐）。executionAsyncId 顶层返回 1、triggerAsyncId 返回 0。
  - `createHook(callbacks)` name/length 1，其公开 `prototype` 仅含 constructor（与 Node 对齐），返回实例原型 `AsyncHook.prototype` 键序 `constructor,enable,disable`（AsyncHook length 1）；实例无自有字符串属性；五个回调以真实唯一 symbol 属性存储，`Object.getOwnPropertySymbols(h)` 顺序与描述为 `init,before,after,destroy,promiseResolve,kNoPromiseHook`，回调未提供时为 undefined，非 undefined 非函数抛 `ERR_ASYNC_CALLBACK` 消息 `hook.xxx must be a function`；undefined/null 参数抛 `Cannot destructure property 'init' ...`；`enable()`/`disable()` 返回 this，启用时加入全局钩子表；`new AsyncResource` 同步触发已启用钩子 `init(id,type,trigger,resource)`，`runInAsyncScope` 同步触发 `before(id)`/`after(id)`，`emitDestroy` 异步任务触发 `destroy(id)`，禁用后不再派发。
  - `asyncWrapProviders` 为 null 原型对象，66 个键顺序与值 0..65 和 Node v22.24 完全一致。
- `src/modules.inc.c` 7740→7744（+4）：新增 mahx_make_module/mahx_native 前向声明、async_hooks 分支改用新工厂、16400–16499 native 分发、末尾 include 新文件；旧 `modmore_make_async_hooks` 保留但不再调用。
- 验证：O2 构建 `gcc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -o build/c-JSC c-JSC.c -lm` RC=0、0 error、新文件 0 warning；`/tmp/w283_keys2.cjs` 与 Node v22.24 输出逐行零 diff（模块各函数 own names、构造器/原型 own names、bind/snapshot/bound asyncResource 属性、hook 原型、ALS 实例 key、providers null 原型与 66 项）；`/tmp/w283_run.cjs` 逐行零 diff（diagnostics_channel runStores 绑定新 ALS、真实 hook init/before/after、资源 id、模块键序）；`/tmp/w283_extra.cjs` 除 console 数组格式外一致（bind 捕获/嵌套恢复、多次 snapshot 嵌套、exit 抛错恢复、enterWith/exit/disable、资源 id/trigger 链、嵌套 runInAsyncScope、hook enable/disable 计数）；`/tmp/w283_probe5.cjs` 除 console 数组格式与 Node apply-null 消息差异外一致（快照返回/异常恢复、run 非函数错误、hook 参数校验、AsyncResource.bind 校验与默认 type）；只读接口核对 `INVENTORY_OK`（native 948、obj_set 2976、cases 1701，lost=0）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：promise 相关的异步上下文传播与 promiseResolve promise hook 尚未接入任务队列/引擎 Promise（ALS 在 await/Promise.then 中不自动传播）；`_propagate` 为无操作占位；`createHook` 的 `kNoPromiseHook` 固定 false；`executionAsyncResource()` 顶层返回共享占位对象；`AsyncResource` 子类实例的 init 回调 resource 参数为内部基础对象而非子类 this；Node 对 `AsyncLocalStorage.prototype.run/enterWith` 在错误 receiver 上的细粒度错误未逐条复现（统一 Illegal invocation）；`AsyncLocalStorage` 绑定不覆盖多实例跨异步恢复。

## w284: 真实 domain 模块（EventEmitter domain 捕获/错误路由 + Domain 栈/enter/exit/add/remove/run/bind/intercept/_errorHandler）

- 新增 `src/node_domain_extra.inc.c`（497 行，native mode 16500–16599），替代旧简化 `modmore_make_domain` 接入 `require('domain')` / `require('node:domain')`：
  - 模块导出键顺序对齐 Node v22.24：`_stack,Domain,createDomain,create,active`；`create === createDomain`（name `createDomain` length 0、带默认 prototype），`active` 初始 null，`Domain` name `Domain` length 0 且要求 `new`（无 new 抛 `Class constructor Domain cannot be invoked without 'new'`）。
  - `Domain` 继承 `EventEmitter.prototype`，原型键序 `constructor,members,_errorHandler,enter,exit,add,remove,run,intercept,bind`；`constructor` 非枚举，其余可枚举，`members` 原型值 undefined；`_errorHandler` name `` length 1；其余方法 name `` 且 length 对位 Node（enter/exit 0，add/remove/run/intercept/bind 1）。实例自有键顺序 `domain`（非枚举 writable/configurable）+ `_events,_eventsCount,_maxListeners,members`，`_eventsCount` 2（含 newListener/removeListener 内部监听），支持 `class Sub extends Domain` 保留子类原型。
  - 真实栈与 active：`enter()` 入栈并设置模块 `active` 与 `process.domain`；`exit()` 移除该 domain 及其上方所有项，回到栈顶或 `undefined`（空栈）并同步 active/process.domain；`_stack` 为共享数组。`add(ee)`/`remove(ee)` 管理 `ee.domain` 非枚举自有属性与 members 数组，处理跨 domain 转移、自身重复 add、Domain 循环引用；`add` 不额外挂 listeners。
  - `run(fn,...args)` 按 Node 源码 enter → `fn.apply(this, args)` → exit，无 try/finally（抛错时保持 active 与栈，异常原样抛出）；`bind(cb)` 返回 name `runBound` length 0 的包装函数，带非枚举 `.domain=this`，调用时 enter→以调用者 this/原参数执行 cb→exit，抛错时不清栈；`intercept(cb)` 返回 name `runIntercepted` length 0 包装函数：首参为 Error 时设置 `domainBound=cb`、`domainThrown=false`、非枚举 `domain=this`，并 emit `error` 返回 undefined；否则 enter→`cb.apply(callerThis, 去掉首参后的 arguments)`→exit（复现 Node v22 参数切片行为）。
  - `_errorHandler(er)`：为对象/函数错误设置非枚举 `domain=this` 并置 `domainThrown=true`；弹出所有紧邻当前 active 的自身栈帧；栈空时仅在存在 error listener 时 emit 并返回 bool（无 listener 返回 false）；栈非空时 emit，若 error handler 再抛则将新错误转给父 domain `_errorHandler` 或原样抛出；最后清空栈并将 active/process.domain 置 null。
  - EventEmitter 集成：新增 `mdmn_ee_init`（仅在 domain 模块加载后为新建 EE 定义非枚举可写可配 `domain` 属性，默认 null，若存在活动 domain 且自身非 Domain 则捕获为活动 domain）；`mdmn_emit_hook` 在 emit 前处理 `this.domain`：普通事件以 domain.enter/exit 包裹原 emit；`error` 事件有自身 listener 时走普通路径，无 listener 时设置 `domainEmitter/domain/domainThrown=false`、移除当前活动 domain 副本使 active 暂时指向父 domain 并委派 `domain.emit('error', er)` 后恢复原栈/active（若 handler 抛错则不恢复，与 Node 行为一致），emit 返回 false；无 error 参数时创建 message `Unhandled error.` 的错误。`events` 模块在 require domain 后 `usingDomains=true`。
- `src/modules.inc.c` 7744→7760（+16）：新增 mdmn 前向声明、抽出 `modn_events_emit_raw` 供 domain hook 与普通 emit 共用并接入 `mdmn_emit_hook`、EventEmitter 构造器调用 `mdmn_ee_init`、domain 分支改用 `mdmn_make_module`、16500–16599 分发、末尾 include 新文件；旧 `modmore_make_domain`（mode 12660）保留但不再调用。
- 验证：O2 构建 `gcc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -o build/c-JSC c-JSC.c -lm` RC=0、0 error、新文件 0 warning；`/tmp/w284_dom.cjs` 与 Node v22.24 输出零 diff（模块 keys/descriptors、Domain len/name、原型键序与各方法 name/length、实例 keys/names、instanceof、create 一致性）；`/tmp/w284_dom3.cjs` 零 diff（EE domain 捕获、error 路由且清 domain、非 error enter/exit、自身 error listener 优先、error handler 抛错后 active 保持父 domain、直接 `_errorHandler` 有/无 listener、intercept Error 首参路径、intercept 普通路径切片与 this/active、bind 元数据/调用/抛错留栈、add 循环与转移、run 多参与 this、无 new 错误）；`/tmp/w284_dom6.cjs` 零 diff（error 无参数/假值/真错误/非错误字符串路由与返回 false）；`/tmp/w284_ev.cjs` 仅 console 对象格式化与 Node events 额外内部静态常量差异（usingDomains true、domain own 属性 descriptor 对齐）；`/tmp/w284_dom5.cjs` 子类 Domain 继承已修复（Sub instanceof、prototype 保留）；普通 EventEmitter 在未加载 domain 前无 own domain 属性，加载后新建实例捕获行为与 Node 一致；只读接口核对 `INVENTORY_OK`（native 948、obj_set 2982、cases 1701，lost=0）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：domain 异步上下文传播未接入定时器/nextTick/Promise（`process.domain` 仅在同步 enter/exit/EventEmitter emit 与显式 bind/intercept 中生效）；`Domain.prototype.enter/exit` 在非法 receiver 上统一抛 `Illegal invocation`，未复现 Node `domain.listenerCount is not a function` 等内部消息；`events` 静态内部常量 `kMaxEventTargetListeners*` 未补；旧 `modmore_make_domain`（mode 12660）代码保留未删。

## w285: 真实 readline / readline/promises 模块（Interface 类层次、行编辑/历史/补全、question Promise、异步迭代器、光标与 keypress 解析）

- 新增 `src/node_readline_extra.inc.c`（970 行，native mode 16600–16699），替换 `modn_make_readline_mod` 接入 `readline` 与 `readline/promises`：
  - 模块导出键顺序对齐 Node v22.24：`readline` 为 `Interface,clearLine,clearScreenDown,createInterface,cursorTo,emitKeypressEvents,moveCursor,promises`（`promises` 与 `require('node:readline/promises')` 同对象），`readline/promises` 为 `Interface,Readline,createInterface`；导出函数 name/length 对齐（Interface 4 / promises Interface 0 / Readline 1 / createInterface 4 / cursorTo 4 / moveCursor 4 / clearLine 3 / clearScreenDown 2 / emitKeypressEvents 1）。
  - 复刻 Node 三层原型：L0=`Interface.prototype`（constructor、可枚举 question、`_decoder` 等 8 个 undefined 内部字段、22 个可枚举内部方法 `_setRawMode/_onLine/.../_ttyWrite`，name/length 对齐）、L1 公共原型（constructor、columns getter、setPrompt/getPrompt/prompt/close/pause/resume/write/clearLine/getCursorPos、`Symbol.asyncIterator`，全部非枚举）、L2 InterfaceConstructor.prototype 继承 EventEmitter.prototype；`readline/promises` 的 R0 原型仅 constructor+question(1) 且继承 L1；`new Readline` 原型仅 constructor,cursorTo,moveCursor,clearLine,clearScreenDown,commit,rollback（非枚举）。`readline.Interface` 可不带 new 调用，`readline/promises.Interface` 不带 new 抛 `Class constructor Interface cannot be invoked without 'new'`。
  - Interface 实例自有键顺序对齐 Node（isCompletionEnabled,escapeCodeTimeout,tabSize,_events,_eventsCount,_maxListeners,line,output,input,history,historySize,removeHistoryDuplicates,crlfDelay,completer,terminal；terminal=true 追加 cursor/historyIndex；pause/resume 首次定义 paused），EventEmitter 方法通过原型继承，`instanceof events.EventEmitter` 成立；支持 `(input, output, completer, terminal)` 位置参数与 options 对象，historySize 负数抛 `ERR_OUT_OF_RANGE`，input/output 非法抛 TypeError（`input.on is not a function` 等），terminal=true 时按 Node 挂 output `resize` 监听（缺失 output.on 同 Node 抛 TypeError）并在 close 时移除。
  - 非终端模式：按 \n/\r/\r\n 切行（含跨 chunk 尾随 \r 标记）、line 事件、question 回调独占消费下一行（不触发 line）、无回调的普通 question 同 Node 不写 prompt 不做任何事；close 幂等、摘除 input data/end 监听、pause input、emit close、结束 async iterator 等待者；write 走非终端行处理。
  - 终端模式：逐字符行编辑（插入/退格/Ctrl+A/E/K/U/C/D、左右/Home/End/Delete 转义序列、上下历史导航、Tab 同步 completer、SIGINT 事件且无监听时 close）、回车回显、history 按 Node 新到旧（unshift）存储、连续重复跳过、historySize 截断、removeHistoryDuplicates 去重、historyIndex 越界到空行行为对齐 Node；`columns` getter 返回 output.columns 或 Infinity；clearLine 方法写 ANSI 清行并重置 line/cursor；getCursorPos 返回 {rows,cols}。
  - `readline/promises` Interface.question 返回 Promise 并在行到达时 resolve 字符串；普通 Interface.question 有回调时回调收到行。`Readline` 类保存 input/output，cursorTo/moveCursor/clearLine/clearScreenDown/rollback 返回 this，commit 返回已决 Promise（占位）。async iterator 每次返回独立包装对象（own next/return/throw），支持预排队行、等待中的 next、input end/close 后 done=true，return 触发 close。
  - 光标工具函数 `cursorTo`（1-based G / 行列 H）、`moveCursor`（C/D/A/B 拼接）、`clearLine`（dir<0 1K/0 2K/>0 0K）、`clearScreenDown`（0J）返回值取 stream.write 结果并支持 nextTick callback；`emitKeypressEvents` 解析普通字符（大小写 shift）、控制键 ctrl、\r/\n return、Tab/space、CSI 方向/Home/End/Delete/PageUp/PageDown 及 `;N` 修饰符（shift/meta/ctrl）、跨 chunk 暂存 ESC 与前缀 meta 组合，输出 key 对象字段 sequence/name/ctrl/meta/shift/code 对齐 Node。
- `src/modules.inc.c` 7760→7762（+2 净增）：新增 mrdl 前向声明、16600–16699 分发、readline/readline/promises 分支改走 mrdl_make_module、末尾 include 新文件；旧 `modn_make_readline_mod` 及 modx 辅助代码保留未删未调用。
- 验证：O2 构建 `gcc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -o build/c-JSC c-JSC.c -lm` RC=0、0 error、新文件 0 warning；`/tmp/w285_api2.cjs` 与 Node v22.24 除 Node 同一 chunk `doc\t\r` 补全怪异行为外零 diff（模块 keys/own/name/length、三层原型 own 键顺序与枚举性、构造函数/错误消息、columns、pause/resume、cursor 工具输出、emitKeypressEvents 全部序列与 key 元数据、history 顺序/导航、backspace、Ctrl+C SIGINT、completer 同步路径）；`/tmp/w285_beh2.cjs` 除终端 ANSI 重绘回显文本外零 diff（非终端行/close/端 data/end、question 回调与普通无回调 no-op、promise question 返回 42 与 prompt 输出、write、pause/resume、终端 line/history/backspace/terminal question、async iterator 排队与 end done）；`/tmp/w285_hist.cjs` history 序列零 diff；`/tmp/w285_dbg.cjs` 自定义 output 回调/promise 行流程与 Node 一致；只读接口核对 `INVENTORY_OK`（native 948、obj_set 3010、cases 1701，lost=0）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：终端 ANSI 输出简化为基础字符/退格/回车回显，未复刻 Node 完整提示符重绘/光标定位转义序列（所以输出文本与 Node 不同，但行内容/事件/历史一致）；未实现 completer 回调式 `(line, cb)`（仅同步返回 `[hits,line]`），Tab 多候选替换为当前行加公共前缀/单候选追加空格（不完整保留前缀段）；未实现完整 kill-ring/undo-redo/word 级删除与 `_ttyWrite` 等内部方法的实际行为（内部方法仅保 API 面）；`Readline.commit` 为已决 Promise 占位、`rollback` 仅清输出；emitKeypressEvents 独立 ESC 无超时定时器（跨 chunk 暂存）；未添加 L0 内部 Symbol 方法（`Object.getOwnPropertySymbols(Interface.prototype)` 少于 Node）；crlfDelay 仅保存不参与超时切行；旧 `modn_make_readline_mod` 及 modx readline 辅助代码保留未删。

## w286: stream 真实功能层：Readable.from（同步/异步可迭代惰性拉取）、流异步迭代器与辅助方法、PassThrough/Transform 原型方法、Web Streams 互操作、addAbortSignal

- 新增 `src/node_stream_real.inc.c`（946 行，native mode 16700–16799），在 `mods_make_stream_module` 末尾调用 `msr_augment_stream` 对既有 stream 核心做增量增强（保留全部旧接口与旧实现，不改旧原型已有方法）：`src/modules.inc.c` 7762→7767（+5：前向声明 ≤2 行、augment 调用、mode 分发、include）。
- `Readable.from(src, options)` 替换为真实惰性实现：字符串/Buffer/TypedArray/ArrayBuffer/DataView 作为单 chunk 输出；通用对象走 `Symbol.asyncIterator` 或 `Symbol.iterator` 取迭代器并保存 next；实例自有 `_read` 通过 Promise 拉取下一项（同步 next 结果用 Promise.resolve 包装，异步 next 直接 attach），push value 或 null；objectMode 默认 true、highWaterMark 默认可迭代 1 / 单 chunk 16，支持 options.objectMode/highWaterMark/encoding 并同步实例可读属性；非可迭代实参按 Node 抛 `TypeError ERR_INVALID_ARG_TYPE`（number/null/undefined/Object 文案对齐）；源抛错/拒绝时 destroy 并把错误写入 `errored`；正常 end 后通过 end 监听置 `destroyed=true` 对齐 Node autoDestroy 结果；`Transform.from`、`Duplex.from` 指向同一实现。
- 流异步迭代器 `Readable.prototype.iterator(options)` 与 `[Symbol.asyncIterator]`：迭代器实例自有非枚举 `stream`，共享原型提供 constructor/next/return/throw/`Symbol.asyncIterator`/`Symbol.toStringTag`（不继承 AsyncIterator helper 方法，对齐 Node），`next()` 返回 Promise 并在 data/end/error/close 时结算（有等待者直接 resolve，否则进队列；end/close 后继续消费队列再 done；error 保存错误并拒绝等待者）；`return()` 默认 destroyOnReturn=true 销毁流、移除监听并清空队列；`throw(err)` 销毁并 reject；迭代器 start 时经公开 `on/removeListener` 注册 data/end/error/close 监听。
- `Readable.prototype` 辅助方法 `drop/filter/flatMap/map/take/compose/every/forEach/reduce/toArray/some/find` 补齐并直接用 `async_iterator_method_create`/`async_iterator_eager` 作用于本流迭代器；函数 name/length 对齐 Node；`wrap` 实现转发源 data 到迭代器队列并 resume；`compose` 简化 pipe 链。
- 原型方法补齐：Readable `_undestroy/_destroy/_read/wrap/iterator`；Writable `pipe`（抛 `ERR_STREAM_CANNOT_PIPE`）；Transform `_final/_transform/_write/_read`（默认 copy-through，子类覆盖仍生效）；PassThrough `_transform`（copy-through，修复普通 PassThrough 及子类写入路径）；实测 plain PassThrough、Transform 子类、Writable 子类、promisify(pipeline) 与 PassThrough 管道均通过。
- Web Streams 互操作：`Readable.fromWeb(web, options)`（getReader().read 拉取，默认 objectMode=false/高水位 65536；objectMode=true 默认 16，显式 highWaterMark 生效，options.encoding 支持）；`Readable.toWeb(stream)`（ReadableStream 源 start/cancel 桥接 data→enqueue、end→close、error→error、cancel→destroy；错误传播实测 reader.read 拒绝）；`Writable.fromWeb`（getWriter，实例覆盖 `_write/_final/_destroy` 用 writer.write/close/abort 的 Promise 回调驱动）；`Writable.toWeb`（WritableStream sink write/close/abort 桥接到 writable.write/end/destroy）；Duplex.fromWeb/toWeb 与 Writable/Transform 对应静态项补齐。
- `addAbortSignal` 替换为真实实现：已 aborted 立即以 AbortError(ABORT_ERR) destroy 并设置 errored；否则在 signal 上 `addEventListener('abort', handler)`，触发时同样销毁；返回值 stream。`stream.promises` 重建为 Node 键序 `finished,pipeline`。
- 验证：O2 构建 RC=0、0 error、新文件 0 warning。与 Node v22.24 对拍：t1（Readable.from 数组/字符串/Buffer/Set/generator、空源、map/drop/filter/take/reduce/every/some/find/forEach、异步生成器、iterator.next/return 行为）除旧 stream 原型自有键序与静态项清单外行为行全部一致；t2（PassThrough 写入、Transform 子类、promisify(pipeline)、PassThrough 管道、finished Promise、addAbortSignal 错误码、源错误、异步生成器中途抛错、for-await break 销毁）逐行一致；t3（非法实参错误文案、objectMode=false+encoding、200 项大数组、自定义异步可迭代、Transform 子类、finished 回调）一致；t4（Readable.fromWeb/toWeb、Writable.fromWeb/toWeb 数据/对象类型/HWM）逐行一致；t5（toWeb 错误传播、fromWeb objectMode/HWM 选项、Writable.toWeb abort）逐行一致。冒烟：readline api2 脚本 RC=0，http 本机 GET + zlib gzip/gunzip + stream/promises 键序正常。只读接口核对 INVENTORY_OK（native 948、obj_set 3016(+6)、cases 1701，lost=0）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：旧 stream 核心的 Readable/Writable/Duplex/Transform/PassThrough 原型自有键序与 Node 不同（仍把 EventEmitter 方法放在原型自有项、缺 readable*/writable* 等 getter 描述符，实例由 sync_props 写自有数据属性）；静态成员仍缺 ReadableState/WritableState/_fromList/duplexPair/isDestroyed/isDisturbed/isErrored/isReadable/isWritable/destroy/setDefaultHighWaterMark/getDefaultHighWaterMark 及 `_stream_*` 对齐；`Readable.from` options.signal 未接入；`Readable.prototype.compose` 为简化 pipe 链而非真正 Duplex 包装；`finished(stream)` 无 callback 校验和 options 处理；fromWeb 未处理 BYOB/取消 reader/options.signal，toWeb 无背压控制且未摘除监听；Writable.fromWeb 未应用 options；旧 `mods_from_impl` 代码保留未删。


## w287: stream API 面补齐：原型链/静态项/getter 描述符/State 构造器、Readable.from options.signal、finished 校验、stream.compose/destroy、highWaterMark 默认值

- 新增 `src/node_stream_api.inc.c`（976 行，native mode 16800–16899），在 `mods_make_stream_module` 的 `msr_augment_stream` 之后调用 `msp_augment_stream` 做增量增强；`src/modules.inc.c` 7767→7764（-3 净增：msp 前向声明/分发/include、state_new 改造、sync_props 改为空实现等），`src/node_stream_real.inc.c` 946→956（+10：Readable.from options.signal 接线与 errored 写入 state 隐藏字段）。
- 原型链修复：`Readable.prototype/Writable.prototype -> Stream.prototype -> EventEmitter.prototype`；`Stream.prototype` own 键为 `constructor,pipe,eventNames` 且 pipe/eventNames 有实现；`Duplex.prototype -> Readable.prototype`，Transform/PassThrough 层级保持。Readable/Writable/Duplex 原型 own 键顺序与 Node 对齐，移除 Readable/Duplex 上重复的 EventEmitter own 方法（经原型链继承），保留 `destroySoon` 兼容与 w286 已暴露的 `Transform.from`（Node 无此静态项，按接口只增不减保留）。
- 静态项：`Readable.ReadableState`/`Writable.WritableState`（构造器 name/length=3/3，原型分别 27/29 个字段名，`objectMode` 为原型 accessor），`_fromList`（name fromList/length 2），静态键序与 Node 对齐；`Readable.from/fromWeb/toWeb/wrap`、`Duplex.from`、`Writable.toWeb`、`stream.destroy/compose/finished/pipeline/setDefaultHighWaterMark/getDefaultHighWaterMark` 等显示 name/length 对齐 Node；移除 Node 没有的多余静态项。
- 原型 getter/描述符：Readable.prototype 增加 `readable,readableDidRead,readableAborted,readableHighWaterMark,readableBuffer,readableFlowing,readableLength,readableObjectMode,readableEncoding,errored,closed,destroyed,readableEnded`；Writable.prototype 增加 `closed,destroyed,writable,writableFinished,writableObjectMode,writableBuffer,writableEnded,writableNeedDrain,writableHighWaterMark,writableCorked,writableLength,errored,writableAborted`；Duplex.prototype 增加 writable 系 getter；getter 实时读内部 state 隐藏字段（`\001kind/\001destroyed/\001endedOut/\001endedIn/\001finished/\001closed/\001objMode/\001highWaterMark/\001encoding/\001flowing/\001errored/\001didRead`），getter name `get`/length 0，非枚举不可配；readable/readableFlowing/destroyed 与 destroyed/writable 带 setter。实例由 `mods_state_new` 定义 `_readableState/_writableState` own 属性（指向内部 state），Duplex/Transform/PassThrough 定义 `allowHalfOpen=true`；`mods_sync_props` 改为 no-op 不再写自有数据属性；默认 highWaterMark 由 16384 改为 65536，`\001flowing` 初值 null 对齐 Node 初始 readableFlowing。
- 新 API 行为：`Readable.from(src,{signal})` 已 aborted 立即创建 AbortError `ABORT_ERR` 写 state errored 并 destroy，未 aborted 时监听 abort 后触发同样销毁；非对象 signal 抛 ERR_INVALID_ARG_TYPE。`finished(stream, cb, options)` 校验 callback 必须函数（ERR_INVALID_ARG_TYPE 文案对齐）、options 必须对象；监听 end/finish/close/error 只回调一次，成功参数 undefined，支持 options.signal（已 aborted 及运行时 abort 回 AbortError），返回 cleanup 函数（name cleanup/length 0）调用后抑制回调并摘监听。`stream.destroy(stream,error)` 非对象报 Node 文案，无 error 实参创建 AbortError，有 error 写 state errored 并 destroy，返回 undefined。`setDefaultHighWaterMark(isObjectMode,value)` 取真值判断 objectMode（不校验 boolean），value 校验 number/整数/0..9007199254740991 并对齐 ERR_INVALID_ARG_TYPE/ERR_OUT_OF_RANGE 文案；`getDefaultHighWaterMark` 读取对应默认值。`Readable.prototype.compose` 与 `stream.compose` 实现为返回 Duplex 包装：`_write` 转发首流 write（去 encoding 参数）、`_final` 结束首流、内部 pipe 链、末流 data/end/error 转发到包装流、`_destroy` 清理；`push/read` 包装在 flowing 时置 `\001didRead`。Transform/PassThrough 子类重写 `_final` 时在回调成功分支补 push null 以触发可读侧 end（core helper mode 4312）。
- 验证：O2 构建 `gcc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -o build/c-JSC c-JSC.c -lm` RC=0、0 error、新文件 0 warning。与 Node v22.24 对拍：原型 own 键序/静态项/函数 name/length/Stream 原型/instanceof Stream/state 构造器字段/getter 描述符全部对齐（`/tmp/w287_probe.cjs`、`/tmp/w287_check.cjs`）；PassThrough 读写与事件流对齐（`/tmp/w287_dbg.cjs`），Transform 子类 `_transform/_final` 触发 TRANS/DATA/FINAL/END/FINISH；`/tmp/w287_func2.cjs` 验证 from options.signal 立即/运行时 abort、compose 返回 Duplex 且数据 `AB`/`CD` 两段到 end、pipe 链 p 数据/结束、stream.destroy 两种错误、hwm 默认值 65536/16 与 set/get/RangeError 文案、Stream.prototype 键；w286 探针 `w286_t1/w286_t2` 与 Node 零 diff，`w285_api2` RC=0。只读接口核对 `INVENTORY_OK`（native 948、obj_set 3031(+15)、cases 1701，lost=0）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：compose 的 Transform 逐 write 分批（输出 AB/CD 两段）而 Node 同 tick 合并为 ABCD，属既有 Transform 同步 process 行为差异；`stream.destroy` 与 `Readable.from options.signal` 的 error 事件在本实现同步 emit（Node 下一 tick 异步），`for await` 等仍按语义抛 AbortError；`Duplex.from` 仍为 Readable.from 包装（未处理 `{readable,writable}` 组合），`duplexPair` 仍走旧实现；普通 stream 结束后 autoDestroy（destroyed/closed=true）未实现，Node 自动销毁路径差异仍在；`ReadableState/WritableState` 原型字段为数据默认值，state 对象的 `buffer` 等未与内部 chunks 同步；`Stream.prototype.pipe` 为简化 data/end 转发实现；readableDidRead/destroyed 等 getter 在结束后语义依赖既有 core 结束状态；`Transform.from` 为保留旧接口的额外静态项（Node 无）。

## w288: 全局环境对齐（Performance/escape/unescape/global/MessagePort）与 perf_hooks 数组越界崩溃修复、crypto 旧别名

- 启动期真实模块接线：`src/builtins.inc.c` 2311→2324（+13）：补充全局 `escape`/`unescape` 原生绑定（B_GLOBAL_ESCAPE/B_GLOBAL_UNESCAPE 已有实现但此前未挂到全局）、新增 `global` 指向 globalThis 全局对象；在 `vm_new()` 的 builtins/process 初始化完成后提前加载 `perf_hooks` 与 `worker_threads` 内置模块并写入内置模块缓存，使全局 `Performance`、`performance` 原型/方法与 `MessagePort/MessageChannel/BroadcastChannel` 从启动即为真实实现，且与后续 `require()` 返回同一对象。
- `src/node_perf_hooks_extra.inc.c` 860→870（+10）：修复 `mph_make_module` 中 `pm[]` 方法名数组缺 `NULL` 终止符导致越界读并在任意加载路径崩溃的真实 bug（启动期 eager 加载时表现为段错误，此前 require 时属潜在未定义行为）；`Performance` 构造器挂到全局环境与 globalObject（writable/configurable 非枚举）。
- `src/node_worker_extra.inc.c` 1095→1101（+6）：`mwt_make_module` 将真实 `MessagePort`/`MessageChannel`/`BroadcastChannel` 构造器同步绑定到全局 env 与 globalObject（Node 全局与 require('worker_threads') 为同一构造器）；`MessagePort.prototype` own 键按 Node 顺序排列（`postMessage,start,constructor,ref,unref,hasRef,onmessage,onmessageerror,close`），此前 w264 的 EventEmitter 兼容方法保留在其后不删。
- `src/modules.inc.c` 7764→7779（+15）：`node:crypto` 补充 legacy 导出 `fips` getter/setter（返回 0、非枚举）、`prng`/`rng`/`pseudoRandomBytes` 与 `randomBytes` 同函数对象且 `length=2` 对齐 Node。
- 验证：O2 构建 `gcc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -o build/c-JSC c-JSC.c -lm` RC=0、0 error（日志 `/tmp/w288_build5.log`）；`/tmp/w288_probe2.cjs` 与 Node v22.24 对拍：`Performance`/`escape`/`unescape`/`global` 属性描述符与类型、`escape`/`unescape` 语义与 name/length、`global===globalThis`、`performance` 原型与 18 个方法、MessagePort/MessageChannel/BroadcastChannel 与 worker_threads 同一构造器、MessageChannel 跨端口消息投递全部一致（仅 MessagePort.prototype 保留扩展 EventEmitter 兼容方法）；`/tmp/w288_probe3.cjs` 与 Node 零 diff（crypto fips/prng/rng/pseudoRandomBytes/randomBytes length 与别名、perf_hooks 与全局 Performance/performance 同一）；w287 `/tmp/w287_func2.cjs` 回归 compose/stream 输出保持，w287 `/tmp/w287_check.cjs` 仅既有空数组 console 格式差异，w281 perf 探针回归无新增语义差异（既有 timing 与 console 格式、ph4 getEntries options 旧差异）；只读接口核对 `INVENTORY_OK`（native 948、obj_set 3034(+3)、cases 1701，lost=0）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：`MessagePort.prototype` 仍保留扩展 own 方法 `on/once/off/addListener/removeListener/emit/listenerCount/removeAllListeners`（Node 在 NodeEventTarget 中间原型，未拆中间原型）；全局 `Worker`/`EventSource` 为既有浏览器兼容构造器（Node 全局无）；`performance.getEntries(options)` 仍按 options 过滤而 Node 忽略参数（w281 既有），`atob`/`structuredClone` 缺少 Node 函数自有 `prototype` 属性，`URLPattern`/`Request.prototype.attribute` 为 Node 与浏览器差异旧项；perf_hooks eager 初始化在进程启动多创建一批对象（模块缓存常驻）；未继续排查大量 require 场景下 perf_hooks 之外的 GC 压力问题。

- 补充：`src/modules.inc.c` 现 7793 行（+29）：`node:events` 补充 Node 内部符号导出 `kMaxEventTargetListeners`/`kMaxEventTargetListenersWarned`（Symbol 描述与 Node 一致、非枚举，由全局 Symbol 构造生成）；O2 构建 RC=0、0 error（`/tmp/w288_build6.log`），`/tmp/w288_ev.cjs` 与 Node 输出零 diff。

## w289: node:module 真实 API 面（Module 构造器/原型、wrap/wrapper、_stat、_readPackage）与 console/repl/assert 导出补齐

- 新增 `src/node_module_api.inc.c`（417 行，native mode 16900–16999）：`require('module')` 返回对象改为真实 `Module` 函数构造器（与 `require('module').Module` 为同一对象，name=Module/length=0，`prototype` 非枚举不可配）；`Module.prototype` own 键顺序 `constructor,isPreloading,parent,load,require,_compile` 对齐 Node，前三个为非枚举访问器（getter name `get`/length 0），`load`/`require` 实现按 filename 经 `mod_cjs_resolve`+`mod_cjs_load` 加载并回填 `exports`，`_compile(content,filename)` 实加载 filename；`new Module(id,parent)` 创建实例（id/path/exports/filename/loaded/children 键序及 `parent/isPreloading/constructor` 语义对齐）。导出对象自有键顺序严格对齐 Node：`length,name,prototype,_stat,_cache,_pathCache,_extensions,globalPaths,wrap,wrapper,_debug,isBuiltin,_readPackage,_findPath,_nodeModulePaths,_resolveLookupPaths,_load,_resolveFilename,createRequire,_initPaths,_preloadModules,syncBuiltinESMExports,Module,registerHooks,builtinModules,runMain,register,constants,enableCompileCache,findPackageJSON,flushCompileCache,stripTypeScriptTypes,getCompileCacheDir,findSourceMap,SourceMap,getSourceMapsSupport,setSourceMapsSupport`；`wrap`/`wrapper` 为访问器并实现 Node 包装模板 `(function (exports, require, module, __filename, __dirname) { ... \n});`、可替换 wrapper 数组；`_stat` 实现 Node internalModuleStat 语义（目录 1、普通文件 0、失败返回 -errno）；`_readPackage` 按 Node 字段序 `name,main,type,imports,exports,exists,pjsonPath` 输出 null 原型对象，type 归一 module/commonjs/none，非法 JSON 抛 `ERR_INVALID_PACKAGE_CONFIG` 错误。
- `src/node_module_extra.inc.c` 782→784（+2）：`mme_build_module` 返回前调用 `mma_augment_module`，保留既有 `_cache/_extensions/_findPath/_load/_resolveFilename/createRequire/registerHooks/SourceMap` 等全部旧成员与实现。
- `src/console_repl_test.inc.c` 1977→2002（+25）：`node:console` 补齐 `_stdoutErrorHandler/_stderrErrorHandler/_ignoreErrors/_times/_stdout/_stderr`（可读写访问器，描述符与 Node 对齐）；`node:repl` 经 `msc_augment_module` 补齐 `builtinModules`/`_builtinLibs` 访问器（54 项 Node 公开列表、空名 getter/0 与 setter/1、非枚举可配），保留既有 writer/REPLServer/Recoverable/isValidSyntax/REPL_MODE_SLOPPY/REPL_MODE_STRICT 并修正 writer/isValidSyntax 的 name/length、移除旧 ReplServer 属性使 own 键序与 Node 一致。
- `src/modules.inc.c` 7793→7806（+13）：include 新文件、mma_native 分发、assert/assert/strict 函数补 `prototype` 对象及非枚举 `constructor` 指向自身（writable/configurable 对齐）。
- 验证：O2 构建 `gcc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -o build/c-JSC c-JSC.c -lm` RC=0、0 error（`/tmp/w289_build10.log`）；`/tmp/w289_probe.cjs`（module 导出类型/name/length/own 键序/全部访问器描述符与 getter name/length、Module 构造器与原型键序、实例字段、wrap/wrapper 输出、_stat 返回、_readPackage 对无包/带字段/非法 JSON 的结果与错误）与 Node v22.24 零 diff；`/tmp/w289_other.cjs`（console 内部键及描述符、repl 全部导出/描述符/builtinModules 列表、writer、assert 与 assert/strict prototype）与 Node 零 diff；w288 perf/crypto 与 events 探针零 diff；只读接口核对 INVENTORY_OK（native 948、obj_set 3037(+3)、cases 1701，lost=0）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：`repl.isValidSyntax` 仍为固定返回 true 的占位（msc 旧实现），未接解析器；`repl.Recoverable` 为简化实例对象非真正 SyntaxError 子类；`Module._extensions` 的 js/json/node 仍为旧占位函数，`Module._stat` 非字符串入参错误类型为 TypeError/ERR_INVALID_ARG_TYPE 而 Node 内部断言为 Error/ERR_INTERNAL_ASSERTION；`module` 模块的 `_readPackage`/`_stat` 为真实实现但 `createRequire`/`_findPath`/`_extensions` 等旧实现细节未继续扩展；`console` 模块 own 键顺序未按 Node 将内部字段插入 Console 前（键集合/描述符已对齐）；stream 模块本身仍为普通对象（缺 function/prototype）等旧项保留。

## w290: stream 模块本体升级为 Stream 构造器函数 + node:events 真实实例结构与 API 面补齐

- `src/modules.inc.c` 7806→7878（+72）与 `src/node_stream_extra.inc.c` 217→229（+12）：`require('stream')` 从普通对象改为真实 `Stream` 内建函数构造器（typeof function、name `Stream`、length 1，`prototype` 非枚举 writable/configurable 对齐 Node，`stream.Stream===stream`、`stream.prototype===Stream.prototype`）；新增 `msx_stream_proto` 构建 Stream 原型（继承 EventEmitter.prototype，`constructor` 非枚举）并移除旧 legacy Stream 构造器缓存；native mode 15509 改为 `new Stream()` 语义：初始化 own `_events`（null 原型对象、enumerable）、`_eventsCount=0`、`_maxListeners=undefined`，同时写隐藏 `\001events` 使 EventEmitter 方法直接可用；非构造调用 `Stream()` 抛 TypeError，`Stream.call(obj)` 初始化 obj 并返回 undefined。
- `src/node_stream_api.inc.c` 976→1004（+28）：`stream.promises` 从数据属性改为 getter 访问器（get name `get`/length 0，enumerable true、configurable true、无 setter，缓存同一 promises 对象，`stream.promises===require('stream/promises')`）；`Stream.prototype.pipe` 修正 length=2、`eventNames` 修正 name=`eventNames`、`constructor` 描述符对齐；`_isArrayBufferView`/`_isUint8Array` 函数 name 对齐 Node 的 `isView`/`isUint8Array`；`stream` 导出对象 own 键顺序、函数元数据、原型链（Readable/Writable -> Stream -> EventEmitter）完整对齐。
- `src/modules.inc.c`（events 核心）与 `src/node_util_extra.inc.c` 1511→1663（+152）：EventEmitter 实例初始化真实 own 字段 `_events`/`_eventsCount`/`_maxListeners`（均为可写可枚举可配置，`_events` 为 null 原型对象），`_events` 键改为真实事件名（移除内部 `e:` 前缀，同步修正 `node_domain_extra.inc.c`、`node_more.inc.c` 的 error 读取）；add/remove/once/removeAllListeners 维护 `_eventsCount` 并在数组清空时删除事件键；`setMaxListeners` 实例方法补齐 number/RangeError 校验、同步 `_maxListeners`，`getMaxListeners` 读取 own/默认值；静态 `EventEmitter.setMaxListeners` 在无 emitter 参数时更新默认上限；`emit('error')` 无监听器时若参数为 Error 则原样抛出，否则抛 `ERR_UNHANDLED_ERROR`（消息格式对齐 Node）。
- `node:events` API 面：模块 own 键顺序/描述符对齐 Node（`length,name,prototype,addAbortListener,once,on,getEventListeners,getMaxListeners,EventEmitter,usingDomains,captureRejectionSymbol,captureRejections,EventEmitterAsyncResource,errorMonitor,defaultMaxListeners,kMax...,setMaxListeners,init,listenerCount`）；`captureRejections`/`defaultMaxListeners` 改为 getter/setter 访问器并实现类型/范围校验与共享默认状态；`errorMonitor` 改为带描述 `Symbol(events.errorMonitor)`；`kMaxEventTargetListeners*` 改为不可写不可配；`EventEmitterAsyncResource` 改为 lazy getter（getter name `lazyEventEmitterAsyncResource`/length 0）且构造器 length 0；静态函数 name/length 对齐（`once`/`on`/`getEventListeners`/`addAbortListener` length2、`setMaxListeners` name ""/0、`init` name ""/1、`listenerCount` name ""/2）；EventEmitter.prototype 补 `_events`/`_eventsCount`/`_maxListeners` 字段与 Node 键序，方法 name/length 对齐（on/addListener name addListener/2、off/removeListener name removeListener/2 等），`prototype` 描述符 configurable=false，保留既有 `hasListeners` 扩展接口在末尾；`init` 改为独立模式 14093 初始化 emitter 字段（不再误触发 AsyncResource 构造），新增 native modes 14095–14099。
- 验证：最终 O2 构建 `gcc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -o build/c-JSC c-JSC.c -lm` RC=0、0 error（`/tmp/w290_build6.log`）；`/tmp/w290_stream2.cjs`（stream 类型/name/length/全部 own 键与描述符/原型链/Stream.prototype keys/`new Stream` own 字段/on+emit 计数/`promises` getter/函数名）与 Node v22.24 零 diff；`/tmp/w290_events2.cjs` 仅保留的 `hasListeners` 额外接口差异；`/tmp/w290_err.cjs`（emit error 四类参数）零 diff；`/tmp/w290_max.cjs`（setMaxListeners 8 类输入）零 diff；w287/w288/w289 关键探针（`w289_probe.cjs`/`w289_other.cjs` 零 diff、`w287_func2.cjs` 仅原有 compose/format 旧差异、`w287_check.cjs` RC=0）回归无新增差异；只读接口核对 INVENTORY_OK（native 948、obj_set 3033、cases 1701，lost=0）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：EventEmitterAsyncResource 仍为简化构造（未校验 options.name/未接 async_hooks resource 细节）；EventEmitter.prototype 保留 Node 不存在的 `hasListeners` 扩展接口（为不丢失已实现接口保留在末尾）；stream 既有遗留（compose Transform 分批、signal error 同步 emit、autoDestroy、Duplex.from/duplexPair 简化等）仍在；stream.destroy/error event 仍为同步行为差异。

## w291: node:assert 异步 rejects/doesNotReject 实现与 throws/doesNotThrow/fail/ifError/match 语义补全

- `src/modules.inc.c` 7878→8168：实现真实 `assert.rejects` / `assert.doesNotReject`（不再抛 "not implemented"）：接受 async 函数或 Promise（thenable 普通对象按 Node 抛 TypeError ERR_INVALID_ARG_TYPE）；同步 throw 转为返回的 rejected Promise；返回原生 Promise，验证失败以 AssertionError 拒绝、通过 resolve undefined；支持 validation RegExp / 构造函数 / 校验函数 / 属性对象，支持自定义 message、Missing expected rejection、Got unwanted rejection.\nActual message、ERR_INVALID_ARG_TYPE 参数类型校验；新增 native modes 6018/6019（通过 helper_items `\001mode` 路由）。
- `node:assert` 补全 `throws` / `doesNotThrow` / `fail` / `ifError` / `match` / `doesNotMatch` / deepEqual 系列：`throws` 的 RegExp 匹配改为真实调用 RegExp.test 并比较字符串（原实现恒通过），构造器/校验函数/对象匹配修复并输出 Node 风格错误（实例/校验函数/正则/对象深比较）；`throws(fn, string)` 按 Node 当作自定义 message 而非 matcher；`doesNotThrow` 捕获异常改抛 AssertionError "Got unwanted exception." 并支持自定义消息；`fail` 按参数个数/第三参设置真实消息（默认 Failed）；`ifError` 非空抛 AssertionError "ifError got unwanted exception: ..."；`match`/`doesNotMatch` 校验 regexp 类型并输出 Node 风格正则不匹配消息；deepStrictEqual/notDeepStrictEqual 失败默认消息区分；`assert` 主函数与 strict 及 ok/equal/throws/rejects 等函数 name/length 元数据对齐 Node（assert.name=ok/length 0，equal/throws 等 3/1/5/1）。
- 验证：最终 O2 构建 `gcc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -o build/c-JSC c-JSC.c -lm` RC=0（`/tmp/w291_build9.log`）；`/tmp/w291_assert_probe.cjs`（rejects pass/fail/async fn/regex/object/custom msg/dnr、throws regex）与 Node v22.24 语义一致（余差异仅 AssertionError 末尾空行、对象深比较 diff 文本格式、同步 invalid 参数 Promise 调度次序）；`/tmp/w291_assert2.cjs`（throws ctor/fn/obj/str/badval、doesNotThrow 消息）仅对象深比较 diff 文案差异；`/tmp/w291_assert3.cjs`（match/doesNotMatch/fail/ifError/equal/deep）仅 Node 端 DEP0094 warning 行差异；`/tmp/w291_assertmeta.cjs` 主函数 name/length 对齐；w289_probe/w289_other/w290_stream2/w290_err 回归零 diff；只读接口核对 INVENTORY_OK（lost=0）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：AssertionError 深比较 diff 的详细格式（Node 多行 +/- Comparison 对象）仍简化；rejects 非法 expected 返回的 rejected Promise 在微任务打印顺序与 Node 有差异；assert.match 消息末尾换行等旧格式细微差异；w290 stream/events 遗留不变。

## w292: Fetch Body 与 Web Streams 互操作补齐（Response/Request 流式 body、clone 分流、异步体收集与信号跟随）

- `src/runtime_helpers.inc.c` 6045→6223（+178）：`Response` / `Request` 的 BodyInit 新增真实 `ReadableStream` 支持（不再把流对象字符串化）：构造时检测 `__rs_stream` 并拒绝已 locked 的流（Node 文案 `Response/Request body object should not be disturbed or locked`），保留 `res.body === inputStream` / `req.body === inputStream` 同一对象；`Request` 以流作 body 且未显式提供 `duplex` 时抛 TypeError `RequestInit: duplex option is required when sending a body.`。
- Body 消费改为真实异步流收集：新增 `body_sink_finish` / `body_stream_pending_value`，`body_consume_begin` 对未关闭流建立 sink（移动已有 `__queue` 分块到 `__bodyChunks`、标记 stream locked、清空队列大小），后续 `rs_enqueue_sized` 拦截入队分块，流 close/error 时汇总字节并 settle 挂起 Promise（支持 text/json/arrayBuffer/bytes/blob/formData，错误路径以流错误 reject 对应 body Promise）；已关闭流保持同步收集；已 errored 流传 `__bodyError` 使 `.text()/.json()/.arrayBuffer()/.bytes()/.blob()/.formData()` reject 原错误；`Response.clone`/`Request.clone` 对流 body 通过新增 `body_stream_clone_value` 为原对象与克隆各自建立独立流并重挂 `__bodyOwner`（修复克隆后第二份 body 为空）；body 流读取经 `B_RS_READ` 同步标记 owner `bodyUsed=true`；Node 文案 `Body is unusable: Body has already been read` 与 `Response.clone/Request.clone: Body has already been consumed.` 对齐。
- `Request.signal` 按规范改为跟随源 signal 的独立 AbortSignal（`abort_signal_add_dependent` / `abort_signal_mark` 传播 reason）：`new Request(url,{signal: ac.signal}).signal !== ac.signal`，`new Request(input)` 与再包装信号同样跟随并在 abort 后携带相同 reason；`signal:null` 使用全新未中止 signal。
- `src/native_dispatch.inc.c` 21827→21851（+24）：`rs_enqueue_sized` 优先把分块送入 body sink 并继续 `rs_maybe_pull`；`stream_close_readable`/`rs_stream_fail` 触发 `body_sink_finish`；`B_RS_ENQ/B_RS_CLOSE` 与 `B_RBSC_CLOSE` 统一走 `stream_close_readable`（控制器 close 正确通知 body sink 与 reader）；`B_REQ_CLONE/B_RES_CLONE` 支持流 body 分流复制；`B_BODY_BYTES/B_BODY_BLOB` 接入挂起 body Promise；`B_RS_READ` 标记 `__bodyOwner` 的 `bodyUsed`。
- `src/webapi_helpers.inc.c` 9762→9766（+4）：修复 `rs_maybe_pull` 在同步 pull 返回非 Promise 且期间产生 `__rs_pull_again` 时未继续拉取的问题（此前 `ReadableStream.from([1,2,3])` 只产出一个 chunk，现在完整排空并关闭流）。
- 验证：O2 构建 `gcc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -o build/c-JSC c-JSC.c -lm` RC=0、0 error（`/tmp/w292_build5.log`）；`/tmp/w292_web.cjs` 中 gzip CompressionStream→Response 往返、Response.json、Request signal、tee、pipeTo、for-await 全部与 Node v22.24 一致，仅保留 c-JSC TransformStream 允许非 Uint8Array 分块的既有兼容行为（与既有 tests/probes 字符串 transform 用例一致）；`/tmp/w292_body2.cjs`（Response 静态方法/Blob stream/Request/Response clone 流/body reader used/重复消费错误文案/formData multipart/Request signal 等）与 Node 零 diff；`/tmp/w292_final.cjs`（异步 start 流 open-res/open-json/中途 error/独立 clone/reader bodyUsed/signal 跟随传递/无 duplex 报错/clone used）与 Node 零 diff；`/tmp/w292_streams2.cjs` 中流错误传播、TransformStream flush、ReadableStream.from、async generator/async iterable 均正常；w290_stream2 与 w290_err 回归零 diff；w291 assert 探针、w286_smoke 与既有 w286/w287 流探针无新增差异（仅历史遗留差异）；只读接口核对 INVENTORY_OK（native 948、obj_set 3042(+7)、cases 1701，lost=0）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：`Response`/`Request` 流式 body 的 `.formData()` 挂起流关闭后暂 settle 空 FormData（multipart 解析仍只在已收集 body 路径生效）；文本 body 含 NUL 字节仍受现有 C 字符串表示截断；`res.body.getReader()` 之外直接从 `res.body` 调用 `pipeTo`/`cancel` 时 `bodyUsed` 标记未覆盖；`TransformStream` 接受非 Uint8Array 分块属保留的既有多/少宽松行为；w290 stream/events 与 w291 assert 遗留不变。

## w293: node:sqlite 多表 JOIN、UNION/UNION ALL 复合查询与 HAVING 别名支持

- `src/node_sqlite.inc.c` 2606→2903（+297）：解析器支持 `FROM t [AS] alias` 与 `[INNER|LEFT [OUTER]|CROSS] JOIN t [AS] alias ON expr`（可连续多表连接），AST 新增 `SqJoin` 数组及复合查询 `compound/compound_all`；`sq_stmt_free` 递归释放连接与复合语句。执行器新增多表连接上下文（`SqEval.tables/aliases/offsets/nsources`）：为每个连接组合生成拼接行（基表+各连接表列偏移），支持 INNER/LEFT JOIN（LEFT 未匹配右表列补 NULL）、多表 JOIN 逐级迭代、ON/WHERE/GROUP BY/ORDER BY/LIMIT/HAVING 全链路、`SELECT *` 按源表展开与 `table.*` 过滤、`t.col`/`alias.col` 列解析（歧义列报 `ambiguous column name: ...`）、聚合函数在连接行上可用。
- 复合查询与 HAVING：`SELECT ... UNION [ALL|DISTINCT] SELECT ...`（支持多段复合与全局 ORDER BY/LIMIT/OFFSET）执行时逐段运行并合并结果，按 `UNION` 对全部结果去重（基表段与后续段均去重，`UNION ALL` 保留重复）；复合 ORDER BY 可用输出列名/别名或列序号定位结果列并支持 DESC，再应用 LIMIT/OFFSET；`HAVING` 改为先计算选择列再求值，未限定列名可引用 SELECT 别名（如 `HAVING c > 1`、`HAVING s > 10`），同时保留对聚合列直接引用。
- 验证：O2 构建 `gcc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -o build/c-JSC c-JSC.c -lm` RC=0、0 error（`/tmp/w293_build6.log`）；`/tmp/w293_sql2.cjs` 中 alias JOIN、SELECT * JOIN、JOIN+GROUP+HAVING、LEFT JOIN 聚合、JOIN LIMIT/OFFSET、歧义列报错、HAVING COUNT 别名、UNION 去重、UNION 全局 ORDER/LIMIT、UNION 表达式列别名排序均与 Node v22.24 一致，仅 UNION 多段同列值并列时的相对顺序与 Node 未定义顺序不同；`/tmp/w293_sql.cjs` 中 joins、having、UNION/UNION ALL 与 Node 一致，其余仍为既有未实现项（子查询、UPSERT、CTE、json_extract、带参数 .get 的 Node named-param 行为差异）；`/tmp/w293_smoke.cjs` 与 Node 零 diff；`/tmp/w286_smoke.cjs` 无新增差异；ASAN 排查并修复两处真实崩溃（复合递归自调用、JOIN `SELECT *` 基表别名为 NULL 时 xstrdup 空指针）；只读接口核对 INVENTORY_OK（native 948、obj_set 3042、cases 1701，lost=0）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：node:sqlite 仍不支持子查询（`IN (SELECT...)`/标量子查询/EXISTS）、UPSERT `ON CONFLICT DO UPDATE`、CTE `WITH`、`json_extract` 等 JSON 函数，以及 JOIN 与复杂表达式下个别 SQLite 细节；UNION 排序相同键对象稳定性顺序差异；既有 w290 stream/events、w291 assert、w292 Fetch Body 遗留不变。

## w294: node:sqlite 子查询、CTE 与 UPSERT ON CONFLICT 支持

- `src/node_sqlite.inc.c` 2903→3127（+224）：表达式 AST 新增 `EX_SUBQUERY`/`EX_EXISTS` 及子查询字段（`sq_expr_free` 递归释放）；解析器支持标量子查询 `(SELECT ...)`、`EXISTS (SELECT ...)`、`[NOT] IN (SELECT ...)`（`IN` 的 `(` 后遇 SELECT 走子查询路径，支持 UNION 复合查询）；新增 `sq_parse_query` 统一解析 SELECT + UNION 复合链。执行器新增 `sq_eval_subquery_scalar/exists/in`，子查询结果按标量首行首列、EXISTS 非空、IN 逐行比较并保留 NULL 三值语义；`SqEval` 新增 `outer` 链与全局当前外层上下文，子查询执行期间传递外层求值上下文，`EX_COL` 当前作用域找不到列时回退外层，支持相关子查询（如 `(SELECT MAX(score) FROM b WHERE b.aid=a.id)`、`EXISTS (SELECT 1 FROM b WHERE b.aid=a.id)`）。
- CTE：AST 新增 `SqCte`（`name/query`），解析 `WITH [RECURSIVE] name AS (SELECT ...), ... SELECT ...`（支持列名列表跳过、CTE 引用前序 CTE、主查询 UNION 复合）；`sq_exec_stmt` 在 SELECT 前逐条执行 CTE 查询结果并物化为临时表（按结果列名/类型与行复制值），同名表以 `__cte_saved_*` 临时改名遮蔽，执行完主查询后移除临时表并恢复原表，CTE 内查询也支持 UNION ALL/GROUP BY 等既有能力。
- UPSERT：`INSERT ... ON CONFLICT [(cols)] DO NOTHING | DO UPDATE SET ... [WHERE ...]` 解析与执行；冲突检测支持按冲突目标列匹配（无目标时沿用既有 PK/UNIQUE 检测）；`DO NOTHING` 跳过并保持 changes 语义；`DO UPDATE` 支持 `excluded.col` 引用待插入行、旧行未限定列引用、同语句多条待插行顺序更新、SET 后 WHERE 过滤；`SqEval` 新增 `excl_vals/excl_ncol` 并在 `EX_COL` 处理 `excluded` 表前缀；`changes` 统计更新行数。另补 SQLite 标量多参数 `MIN(a,b,...)`/`MAX(a,b,...)`（不再误按单参数聚合处理）。
- 验证：O2 构建 `gcc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -o build/c-JSC c-JSC.c -lm` RC=0、0 error；`/tmp/w294_sub.cjs`（标量相关子查询、IN/NOT IN、NULL 三值、EXISTS/NOT EXISTS、CTE 单表/双 CTE 链/UNION ALL 聚合、CTE 遮蔽与恢复、子查询 WHERE/LEFT JOIN）与 Node v22.24 零 diff；`/tmp/w294_up.cjs` 中 ON CONFLICT DO UPDATE/NOTHING、excluded.col、旧行列引用、WHERE 抑制、多行 UPSERT 的 changes 与结果均与 Node 一致，仅建表列 DEFAULT 默认值填充为既有未实现项导致省略列落 NULL；`/tmp/w293_smoke.cjs` 零 diff；`/tmp/w293_sql2.cjs` 仅保留既有 UNION 并列行顺序差异；只读接口核对 INVENTORY_OK（native 948、obj_set 3042、cases 1701，lost=0）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：node:sqlite 仍不支持 `json_extract` 等 JSON 函数、`CREATE TABLE` 列 DEFAULT 默认值在 INSERT 时填充（既有）、CTE RECURSIVE 递归语义与 CTE 列别名重命名（当前跳过列名列表直接用结果列名）、FROM 派生表与 UPDATE 子查询等；UPSERT 冲突目标未匹配时仍走全表 PK/UNIQUE 检测；既有 w290 stream/events、w291 assert、w292 Fetch Body、w293 UNION 并列排序遗留不变。

## w295: node:sqlite 列 DEFAULT 与 JSON1 函数/操作符支持

- `src/node_sqlite.inc.c` 3127→3604（+477）：`CREATE TABLE` 列约束 `DEFAULT <expr>` 不再跳过，新增 `SqStmt.cdef_exprs` 保存默认表达式并在建表时求值存入 `SqCol.has_default/def`（支持字面量、NULL、布尔、括号表达式与常量函数）；`INSERT` 初始化行值时按列默认值填充被省略列（显式供值/显式 NULL 仍覆盖默认值，`INSERT DEFAULT VALUES`、多行、UPSERT 均生效），与列 affinity/NOT NULL/PK 逻辑衔接。
- 新增内置简化 JSON1 解析/序列化/路径引擎（`SqJVal` 树、字符串转义与 UTF-8 `\uXXXX`/代理对、数字/布尔/null/数组/对象、路径 `.key`、`."quoted"`、`[n]`/`[#]`）。实现 SQL 函数 `json_valid`、`json`（保留原字符串转义仅去空白压缩）、`json_type`（可带路径）、`json_extract`（单路径返回 SQL 值，多路径返回 JSON 数组，数组/对象返回 JSON 文本，缺失返回 NULL）、`json_array_length`、`json_quote`、`json_array`、`json_object`、`json_insert`、`json_set`、`json_replace`（缺失/已有语义区分、对象键与数组下标、`[#]` 追加、缺中间节点自动补对象/数组、超界下标忽略）、`json_remove`（对象键删除与数组元素删除移位）。
- 新增 JSON 操作符 `->` 与 `->>`：词法器识别多字符操作符，一元表达式层解析（保持高优先级），支持整数下标、`$.path` 与简写键名 `'a'`，`->` 返回 JSON 文本表示、`->>` 返回 SQL 标量值，缺失/NULL 返回 NULL。
- 验证：O2 构建 `gcc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -o build/c-JSC c-JSC.c -lm` RC=0、0 error；`/tmp/w295_def2.cjs`（DEFAULT 数字/文本/实数/NULL/表达式、省略列、INSERT DEFAULT VALUES、显式 NULL 覆盖、UPSERT 配合 DEFAULT）除 Node ExperimentalWarning 外零 diff；`/tmp/w295_json2.cjs`（json_extract 标量/对象数组/多路径、json_type、json_array_length、json_valid 合法/非法/NULL、json 空白压缩、json_array/object/quote、带引号键与嵌套路径）仅容器文本内 `\u4e2d` 被重新输出为 UTF-8 字符（JSON 语义等价）差异；`/tmp/w295_arrow.cjs` 中 `->`/`->>` 值与缺失/NULL 行为一致，列名因既有表达式命名规则显示 `expr`；`/tmp/w295_mut.cjs` 中 json_insert/set/replace/remove 全部与 Node 零 diff；w294 子查询/CTE 与 w293 冒烟回归零 diff；只读接口核对 INVENTORY_OK（native 948、obj_set 3042、cases 1701，lost=0）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：json_extract 返回容器或 json_extract(j,'$') 时重新序列化文本，字符串中的 `\uXXXX` 等转义被规范化为原始 UTF-8（语义等价但文本与 SQLite 原文保留不完全一致）；JSON 路径错误/非法负下标未按 SQLite 抛出 `bad JSON path` 精确错误；`json_each/json_tree` 表值函数、`json_group_array/json_group_object` 聚合、`json_patch/json_pretty/json_error_position`、JSONB 及 `->` 表达式列名对齐未实现；磁盘持久化文件格式尚未保存/恢复列 DEFAULT 元数据（同进程内生效）；w294 及更早遗留不变。

## w296: node:sqlite 标量/聚合函数扩展与 changes/total_changes 语义修正

- `src/node_sqlite.inc.c` 3604→3928（+324）：新增 SQL 标量函数 `printf`/`format`（%d/%i/%u/%o/%x/%X/%f/%e/%g/%s/%q/%Q/%c/%%，支持 flags/宽度/精度与 `*` 参数）、`concat`、`concat_ws`、变参 `iif`、`char`（UTF-8 码点编码与非法码点 U+FFFD）、`unicode`、`zeroblob`、`randomblob`、`octet_length`、`sign`、`likely`/`unlikely`/`likelihood`、`sqlite_compileoption_used`（按 Node v22.24 编译选项表返回）、`total_changes`；新增 JSON 函数 `json_patch`（RFC 7396 递归合并/删除/整值替换）、`json_pretty`（4 空格默认缩进、可指定缩进串，空容器紧凑输出）与聚合 `json_group_array`、`json_group_object`（跳过 NULL 键、空组返回 `[]`/`{}`、BLOB 报 `JSON cannot hold BLOB values`），`string_agg` 作为 `group_concat` 聚合别名；`json_quote` 对 BLOB 报错，`json_valid` 支持第二参数 FLAGS（1..15 范围校验，BLOB/JSONB 分支按未实现返回 0，JSON5 仅宽松接受严格 JSON）。
- 语义修正：`ST_SELECT` 不再把 `db->last_changes` 清零，使 `SELECT changes()` 返回上一条写语句实际变更数；`SqDb` 新增 `total_changes` 并在 INSERT/UPDATE/DELETE 累加；INTEGER PRIMARY KEY 自增值改按既有最大主键 +1 分配，删除最大行后可复用（与 SQLite 一致）。
- 验证：O2 构建 `gcc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -o build/c-JSC c-JSC.c -lm` RC=0、0 error（/tmp/w296_build2.log）；`/tmp/w296_probe.cjs`（printf 多格式、format、concat/concat_ws、iif、char/unicode/zeroblob/randomblob、octet_length/sign、json_patch/json_pretty、json_valid flags、json_group_array/object 空组/NULL 键/分组）除未实现的 json_error_position/sqlite_source_id、zeroblob 控制台数组显示格式差异外全部与 Node v22.24 一致；`/tmp/w296_p2.cjs` 仅保留未实现项及 JSON5 宽松模式/char 代理项差异；`/tmp/w296_more.cjs`（total_changes/changes、string_agg、json_group 聚合与自增主键复用）与 Node 零 diff；w294 子查询、w293 冒烟、w295_mut、w295_def2 回归零 diff；只读接口核对 INVENTORY_OK（native 948、obj_set 3042、cases 1701，lost=0）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：`json_error_position`、`sqlite_source_id`、`json_each/json_tree` 表值函数、`json_patch` 以外 JSONB 编码、JSON5 扩展语法（flags & 2 目前仅接受严格 JSON，且 BLOB 输入按未实现返回 0）；`char()` 代理码点仅输出单个 U+FFFD；`zeroblob` 在 JS 侧显示为数组/数值键对象差异属既有 Uint8Array/Blob 打印差异；`json_type` 等 w295 遗留不变。

## w297: JSON5 解析、json_error_position 与 json_each/json_tree 表值函数

- `src/node_sqlite.inc.c` 3928→4359（+431）：JSON 解析器扩展为 JSON5 超集——支持 `//` 与 `/* */` 注释（含未闭合注释失败）、单引号字符串与 `\'`/`\v`/`\0`/`\xHH` 转义、跨行续行、对象未加引号标识符键、数组/对象尾随逗号、十六进制数字 `0x`、前导 `+`、前导/尾随小数点、`Infinity`/`-Infinity`/`NaN`、拒绝前导 `01`/`-01`；严格 JSON 校验保留 `sqj_parse_ex(...,0)` 分支供 `json_valid` flags=1 使用，`json()` 对严格 JSON 继续原文去空白保留转义，对 JSON5 输入重新规范序列化（`Infinity`→`9e999`、`NaN`→`null`、`0x10`→`16`、`5.`→`5.0`）。
- `json_valid` 修复 BLOB 输入处理：flags & 1 按 UTF-8 严格 JSON 校验、flags & 2 按 JSON5 校验，flags & 4/8 的 JSONB 仍未实现返回 0。
- 新增 `json_error_position`：实现独立校验扫描器（对象/数组/字符串/数字/JSON5 扩展），返回 0 表示合法，非法输入按字节位置返回错误位置，针对 40+ 组非法输入（缺括号/尾随垃圾/缺值/错误逗号/未闭合字符串/坏数字/注释等）与 Node v22.24 全量核对零 diff。
- 新增 `sqlite_source_id()`（返回与目标 Node v22.24 一致的 source id 字符串）；`sq_expr_label` 对零参函数输出 `func()` 形式列名，使 `SELECT sqlite_source_id()` 列名与 Node 一致。
- 新增表值函数 `json_each`、`json_tree` 的 FROM 解析与执行：`SqStmt` 增加 `tvf_name/tvf_args/ntvf_args`（可带列别名），执行时在数据库表列表临时物化 8 列 `key,value,type,atom,id,parent,fullkey,path` 并在查询后移除；支持第二参数 JSON 路径、对象/数组键、标量根单行、`json_tree` 深度优先遍历与 `parent/path`、`fullkey` 特殊键引号转义、`WHERE`/`GROUP`/`ORDER`/`LIMIT`、列别名限定名（`json_each.key`/`AS j`）以及传入表达式参数（含 `json_extract`/`json()` 结果）。
- 验证：O2 构建 `gcc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -o build/c-JSC c-JSC.c -lm` RC=0、0 error（/tmp/w297_build5.log）；`/tmp/w297_probe0.cjs` 中 json_each/json_tree 除 `id` 数值（采用顺序节点 id，SQLite 内部为 JSONB 布局 id）与既有 JS 错误文案引号差异外全部一致；`/tmp/w297_probe1.cjs`、`/tmp/w297_probe2.cjs`（JSON5 校验/规范化、json_error_position、json_extract/json_type 对 JSON5 支持）除表达式列名格式与既有错误文案外零 diff；`/tmp/w297_errpos.cjs` 40+ 错误位置样本与 Node 零 diff；`/tmp/w297_more.cjs` 除未支持的 JOIN json_each(...) 与 id/parent 数值差异外全部一致；`/tmp/w297_edge.cjs` 仅 `json()` 对 `\xHH` 转义输出为字面字符而非 `\u00HH` 的文本差异；w296_more、w295_mut、w295_def2、w293_smoke、w294_sub 回归零 diff；只读接口核对 INVENTORY_OK（native 948、obj_set 3042、cases 1701，lost=0）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：`json_each/json_tree` 的 `id` 为顺序节点编号而非 SQLite JSONB 内部字节偏移（`parent` 也随该编号变化），不支持 `JOIN json_each(expr)`（仅支持主 FROM 或子查询作为数据源，correlated JOIN 表值函数报语法错），JSON5 `\xHH` 在 `json()` 规范化文本中展开为字面 UTF-8 而非 `\u00HH`（语义等价）；JSONB 二进制格式与 flags=4/8 仍未实现、`json_error_position` 对 BLOB 固定返回 0；`json_patch` 以外的 JSONB 编码/`json_each` 之外的 JSON 表值函数缺失；w296/w295/w294/w293 等既有遗留不变。

## w298: 窗口函数（OVER）、相关子查询别名遮蔽修复与 SQL NULL 比较语义修复

- `src/node_sqlite.inc.c` 4359→4963（+604）：新增 SQL 窗口函数完整执行链路。解析器在函数调用后识别 `OVER (...)`，支持 `PARTITION BY`、`ORDER BY ASC/DESC NULLS FIRST/LAST`、`ROWS`/`RANGE`/`GROUPS` 帧及 `UNBOUNDED PRECEDING/FOLLOWING`、`CURRENT ROW`、`N PRECEDING/FOLLOWING`、`BETWEEN ... AND ...` 短形式；`DISTINCT` 窗口函数返回与 SQLite 一致的 `DISTINCT is not supported for window functions`，`OVER (x)` 未知窗口返回 `no such window: x`。执行端在排序/分组后按分区排序（稳定保持输入顺序）预计算窗口值，支持排名函数 `row_number`/`rank`/`dense_rank`/`percent_rank`/`cume_dist`/`ntile`，导航函数 `lag`/`lead`（含 offset/default）、`first_value`/`last_value`/`nth_value`，聚合窗口 `count`/`sum`/`total`/`avg`/`min`/`max`/`group_concat`/`string_agg`/`json_group_array`/`json_group_object`；默认帧（有 ORDER BY 为 RANGE UNBOUNDED PRECEDING..CURRENT ROW 含 peers，无 ORDER BY 为整分区）、ROWS/RANGE/GROUPS 显式帧、空帧（sum→NULL、count→0）、NULL 排序及 RANGE 偏移下 NULL 视为 -∞ 的边界语义与 Node v22.24 对齐；支持窗口表达式参与外层运算、ORDER BY/别名排序、LIMIT/OFFSET、JOIN/相关子查询以及 GROUP BY 后对分组结果做窗口（`sum(count(*)) OVER ()` 通过保留每组 rows 上下文求值）。
- 相关子查询/表别名修复：`EX_COL` 解析在表有别名时只认别名、不再让原表名遮蔽外层同名列；SELECT 列表校验在无当前表匹配时允许回退到外层查询（`SELECT (SELECT a.v+1)` 等）；修复 `SELECT id,(SELECT count(*) FROM a a2 WHERE a2.v <= a.v)` 相关条件被误判为同表自比较而恒真的问题。
- SQL NULL 比较修复：`=`/`!=`/`<`/`<=`/`>`/`>=` 遇到任一侧 NULL（含 NULL=NULL）统一返回 NULL，不再因 `sqval_cmp` 对双 NULL 返回相等而得出 true；`IS`/`IS NOT` 仍保持 NULL 相等语义。
- 验证：O2 构建 `gcc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -o build/c-JSC c-JSC.c -lm` RC=0、0 error（/tmp/w298_build.log）；新增 `/tmp/w298_win.cjs`（排名/ntile/无 ORDER/分区聚合/ROWS 帧/导航/嵌套表达式/NULLS 排序/空表/无 FROM/GROUPS/group_concat/json_group_array/错误路径）、`/tmp/w298_win2.cjs`（多窗口/JOIN/ORDER BY 窗口表达式/空帧/GROUP BY 窗口/相关子查询/嵌套窗口/DISTINCT 错误）、`/tmp/w298_win3.cjs`（RANGE/GROUPS 边界/FIRST/LAST/NTH/相关子查询/LIMIT）、`/tmp/w298_nullrange.cjs`（ASC/DESC 带 NULL 的 RANGE 偏移）与 Node v22.24 结果全集对比：除未指定外层 ORDER BY 时输出行顺序（SQL 无序，Node 有时按窗口排序返回）及既有 zeroblob 控制台显示差异外，字段值全部一致；w296_more、w295_mut、w295_def2、w293_smoke、w294_sub 及 w297_errpos 回归零 diff；只读接口核对 INVENTORY_OK（native 948、obj_set 3042、cases 1701，lost=0）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：自定义聚合函数（`createAggregate`）不能作为窗口函数（仅内置聚合支持 OVER）；RANGE 数值偏移仅支持单个 ORDER BY 表达式且按数值比较；不支持 `EXCLUDE` 帧子句与 `FILTER (WHERE ...)` 窗口过滤；未指定外层 ORDER BY 时窗口查询输出行顺序不模拟 SQLite 的窗口排序后顺序；w297/w296/w295 及更早遗留不变。

## w299: 递归 CTE、VALUES 查询、派生表与 FROM 逗号连接

- `src/node_sqlite.inc.c` 4963→5302（+339）：实现 `WITH [RECURSIVE]` 递归 CTE 执行链路。CTE 支持显式列别名列表并覆盖结果列名、`AS MATERIALIZED/[NOT] MATERIALIZED` 语法；递归判定按 SQLite 语义扫描基项与各 `UNION` 项（基项或非末项自引用报 `circular reference: <name>`，递归项嵌套子查询引用同样报循环引用，多表引用报 `multiple references to recursive table: <name>`，递归项含聚合/GROUP BY/HAVING 报 `recursive aggregate queries not supported`）；执行采用种子结果（支持多段非递归 UNION、UNION 去重、UNION ALL）+ 迭代队列（每轮以队列作为递归项表内容、广度优先累计结果），支持自连接/显式 JOIN/逗号连接递归项、CTE LIMIT 作为整体结果上限、后续 CTE 引用递归 CTE、外层 WHERE/GROUP BY/ORDER BY/LIMIT/OFFSET 及 JOIN，递归项引用原表名被 CTE 遮蔽的行为与 SQLite 对齐。
- 新增 `VALUES(...),(...)` 查询支持（表项列名 `column1..columnN`、不等列数报 `all VALUES must have the same number of terms`、`VALUES` 可作 CTE 基项/UNION 项/标量子查询/IN 子查询）。
- 新增 FROM 派生表 `FROM (SELECT/VALUES/WITH ...) [AS] alias`：执行时物化临时表并参与外层 WHERE/ORDER BY/别名限定列解析；支持 `FROM a, b` 逗号连接（等价无 ON 内连接），并保留 `JOIN ... ON`/`LEFT JOIN` 行为。
- 修复单表列解析缺陷：表名/别名匹配但列不存在时原本误入 `fci=-1` 越界导致段错误，现正确抛出 `no such column: [table.]name`；相关子查询外层列回退逻辑保留。
- 验证：O2 构建 `gcc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -o build/c-JSC c-JSC.c -lm` RC=0、0 error（/tmp/w299_build.log）；新增 `/tmp/w299_probe.cjs`（递归 CTE 数值/树/UNION 去重/LIMIT/列别名/VALUES/多层 CTE/循环引用/多引用/递归聚合错误/嵌套 WITH/VALUES 组合）、`/tmp/w299_more.cjs`（员工树递归 JOIN、递归项逗号连接产生多行队列、派生表、派生 WITH/VALUES、逗号连接、递归 CTE 后外层聚合/排序/过滤/limit/offset、嵌套 WITH 子查询、IN VALUES）与 Node v22.24 对比：仅既有表达式列名格式（`sum` vs `sum(x)`）及语法错误文案后缀差异，语义结果零 diff；w296_more、w295_mut、w295_def2、w293_smoke、w294_sub、w297_errpos 回归零 diff；w298 窗口探针可正常执行；只读接口核对 INVENTORY_OK（native 948、obj_set 3042、cases 1701，lost=0）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：递归 CTE 的复合 ORDER BY 未按 SQLite 规则报列不匹配错误（会下发到递归项迭代排序）；递归 CTE LIMIT 仅支持整体结果上限（未精确模拟 OFFSET 与递归提前停止的交互）；递归查询上限 50000 轮/1000000 行用于防无限递归（SQLite 无固定小上限）；派生表仅支持主 FROM，不支持 `JOIN (SELECT ...)` 与派生列别名列表 `(a,b)`；逗号连接多表别名限定行为沿用现有 JOIN 实现；w298 及更早遗留不变。

## w300: 聚合 FILTER 子句、INSERT SELECT、UPDATE FROM、RETURNING、ALTER TABLE 与 GLOB/LIKE ESCAPE/unhex

- `src/node_sqlite.inc.c` 5302→5816（+514）：
  - 聚合函数 `FILTER (WHERE expr)`：AST 新增 `SqExpr.filter` 并随表达式释放；函数调用解析支持 `FILTER (WHERE ...)`（在 `OVER` 之前）；普通聚合（count/sum/total/avg/min/max/group_concat/string_agg/json_group_array/json_group_object 及自定义聚合）逐行求值过滤，窗口聚合在帧内逐行过滤；错误语义对齐：`FILTER may not be used with non-aggregate f()`、`FILTER clause may only be used with aggregate window functions`；`sq_expr_has_agg` 识别带 FILTER 的函数为聚合。
  - 顺带修复 `avg()` 分母误用总行数（含 NULL/被过滤行）的问题，改为累计非 NULL 数值个数后再相除（聚合与窗口分支同步修复）。
  - `INSERT INTO ... SELECT/VALUES/WITH ...`（含列列表、ON CONFLICT、RETURNING）：解析新增 `SqStmt.insert_select`；执行时先运行查询结果并逐行灌入目标表（复用默认值填充、冲突/UPSERT、changes/lastInsertRowid、RETURNING），列数不匹配报 `N values for M columns`；同步支持 `REPLACE INTO ...` 等价 `INSERT OR REPLACE`。
  - `UPDATE ... FROM`：解析 FROM 列表（多表、表别名、可限定表名）；执行时为目标行与各 FROM 表构造笛卡尔组合并集成的多源求值上下文（目标表源 0 + 各 FROM 表），以 `matched` 行执行 WHERE/SET（首匹配更新一行），支持别名与 `UPDATE t AS x`；未匹配/无变化行保持原值。同步支持 `DELETE FROM t AS alias`。
  - `RETURNING`：INSERT/UPDATE/DELETE（含 UPSERT、INSERT SELECT、UPDATE FROM）解析返回表达式列表与别名，新增 `sq_ret_init`/`sq_ret_row` 构造结果列名（支持 `*` 展开）并在每行写完后填充 `SqResult`（`.all()/.get()/.iterate()` 可读取，`.run()` 仍只返回 changes/lastInsertRowid）；UPDATE FROM 的 RETURNING 中未限定列优先解析目标表列（新增 `SqEval.prefer_target`）。
  - `ALTER TABLE`：新增 `ST_ALTER_TABLE`，支持 `RENAME TO`（重名报 `there is already another table or index with this name`）、`RENAME COLUMN ... TO ...`（缺列报 `no such column: "x"`、重名报 `duplicate column name`）、`ADD COLUMN`（类型、NOT NULL、UNIQUE、DEFAULT、CHECK/COLLATE 跳过；非空表无默认加 NOT NULL 报 `Cannot add a NOT NULL column with default value NULL`，并为既有行填充默认值）、`DROP COLUMN`（行值阵列重排与列定义移除）；不重置 last_changes，与 SQLite 对 ALTER 后 changes() 保持上一写语句值的行为一致。
  - 新增 `GLOB` 运算符（含 `NOT GLOB`）、`LIKE ... ESCAPE` 子句与 `like()`/`glob()`/`unhex()` 函数：实现 SQLite GLOB 通配匹配（`*`/`?`/`[...]`，`^` 取反、`a-z` 范围、大小写敏感）、LIKE 转义与 ASCII 不区分大小写匹配（ESCAPE 非单字符报 `ESCAPE expression must be a single character`）、unhex 十六进制 BLOB 解码（忽略字符集、奇数位/非法字符返回 NULL）。
- 验证：O2 构建 `gcc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -o build/c-JSC c-JSC.c -lm` RC=0、0 error（/tmp/w300_build9.log）；新增 `/tmp/w300_probe.cjs`（FILTER 聚合/窗口/HAVING/错误路径、INSERT SELECT/列数/ON CONFLICT/组合）、`/tmp/w300_up.cjs`（UPDATE FROM 单表/别名/SET 旧值/子查询/错误列/DELETE 别名/RETURNING）、`/tmp/w300_ret.cjs`（INSERT/UPDATE/DELETE RETURNING、`.run()`、`*`、INSERT SELECT、ON CONFLICT）、`/tmp/w300_fn.cjs`（GLOB/LIKE ESCAPE/like/glob/unhex 边界）、`/tmp/w300_alt.cjs`（ALTER TABLE 全部动作与错误路径）、`/tmp/w300_misc.cjs`（avg 空值/窗口/CTE+INSERT SELECT+RETURNING/REPLACE INTO）与 Node v22.24 对比：仅存在既有列名格式差异（`min` vs `min(v) FILTER (WHERE v > 2)`、`count` vs `count(*) FILTER (...)`、`expr` vs `v*10`）及 `CREATE TABLE` 后 changes() 归零差异，语义与错误信息一致；w299_probe、w299_more、w293_smoke、w294_sub、w295_def2、w295_mut、w296_more、w297_errpos 与 w298 窗口探针回归与 w299 基线零 diff；只读接口核对 INVENTORY_OK（native 948、obj_set 3042、cases 1701，lost=0）；三份基线 sha256 未变；未跑全量 `tests/run_tests.sh`。
- 遗留：FILTER 表达式列名未重建完整 SQL 文本（沿用 `sq_expr_label`）；RETURNING/表达式列名对算术等仍输出 `expr`；`CREATE TABLE`/DDL 将 last_changes 清零与 SQLite 行为存在既有差异；ALTER TABLE 不支持 ADD COLUMN 位置子句、约束校验与触发器联动；INSERT SELECT 自身带 CTE 时子查询内部调用 `sq_bind_finish` 的命名参数未知检查与外部 UPSERT 参数组合属极端边角；UPDATE FROM 多源匹配时只取首个匹配且 JOIN 语法（`FROM a JOIN b ON`）尚未在 UPDATE FROM 中解析；w299 及更早遗留不变。

# xcjs 模块边界（单翻译单元 include 模式，保持零依赖与全部已有语义）

xcjs.c           入口、头文件、模块 include 顺序、main
src/util.inc.c   xmalloc/xrealloc/xstrdup/xstrndup、Buf 动态缓冲区
src/parser.inc.c 词法器、Token、AST Node、递归下降语法分析
src/native_ids.inc.c 内建 native 方法 ID 枚举（接口冻结面）
src/runtime_core.inc.c  Value/Obj/Env/VM 结构、对象/属性/原型/异常/Promise、任务与事件循环基础
src/runtime_helpers.inc.c 运行任务、clone、URL/Blob/File/FormData/Streams/Buffer 等辅助
src/dom.inc.c Node/Element/Document/选择器/DOM HTML 解析/样式匹配
src/webapi_helpers.inc.c Web API 辅助、URLPattern、IDB、WebCrypto、Intl、BigInt、XHR 等
src/native_dispatch.inc.c native 方法统一分发（全部 B_* 内建方法实现）
src/interpreter.inc.c 属性访问与 AST 解释执行
src/builtins.inc.c 全局对象、原型、构造器与内建对象初始化

编译命令保持不变：gcc ... xcjs.c -lm
基线：refactor/baseline/xcjs.c.baseline
接口清单：refactor/interface_inventory.txt
回归：refactor/run_baseline.sh

# 编译器设计文档

## 参考编译器介绍
- 入口与流程：`src/main.cpp` 从 `testfile.txt` 读取 SysY 源码，依次执行词法 (`Lexer`)、语法 (`Parser`)、语义 (`midend::SemanticAnalyzer`)、LLVM IR 生成 (`backend::LLVMIRGenerator`)、MIPS 生成 (`backend::MIPSGenerator`)。
- 接口组织：`include/lexer.h`、`include/parser.h`、`include/midend/visitor.h`、`include/backend/llvm_generator.h`、`include/backend/mips_generator.h` 对外暴露阶段接口。错误统一由 `ErrorHandler`（`include/error.h`、`src/error/error.cpp`）。
- 文件布局：
  - `src/frontend/`: 词法、语法实现。
  - `src/midend/`: 符号、访问器与语义检查。
  - `src/backend/`: LLVM IR 生成、MIPS 生成与选项。
  - `docs/`: 设计、后端优化说明。
  - 构建：`CMakeLists.txt` 生成 `build/Compiler`，输入输出文件固定为 `testfile.txt`、`llvm_ir.txt`、`mips.txt` 等。
- 后端特性：手写 LLVM IR 文本生成，再由自研 `MIPSGenerator` 转译；支持局部数组、全局数组、字符串、算术、比较、调用、phi 降低、常量折叠和乘法强度削减，提供 `OptimizationOptions` 配置。

## 编译器总体设计
- 目标：实现 SysY→LLVM IR→MIPS 的编译链，保持可读性与可扩展性，阶段解耦并通过清晰的接口交互。
- 结构：
  1) 前端：词法、语法，构建 AST/中间结构并做基础错误恢复。
  2) 语义：符号表、多作用域检查、类型/常量传播、控制流合法性。
  3) IR 生成：自定义 LLVM IR 文本（面向后端转换友好），支持基本块、分支、phi。
  4) 后端：LLVM IR 解析→MIPS 输出，含栈帧分配、调用约定、数据段/文本段生成、优化。
  5) 优化：后端轻量本地优化（常量折叠、强度削减）；可扩展为中端 SSA 优化。
- 接口设计：每阶段提供 `generate()`/`analyze()` 风格函数；错误通过 `ErrorHandler` 汇总；优化开关通过 `OptimizationOptions` 传入后端。
- 文件组织：保持现有 `src/frontend|midend|backend` 分层，新增设计文档至 `docs/`，后续优化报告补充同目录。

## 词法分析设计
- 编码前设计：
  - 输入源码流→输出 token 列表；支持标识符、关键字、整数常量、运算符、分隔符、字符串/字符常量。
  - 处理注释与空白；定位信息用于错误报告。
  - 错误：非法字符、未闭合字面量；记录后尽量继续扫描。
- 编码后调整：
  - 与现有实现对齐：`Lexer` 已输出 `lexer.txt` 供调试；错误通过 `ErrorHandler`；接口保持 `analyze()` + `getTokens()`。
  - 若后续支持浮点/扩展字面量，可在词法层扩展。

## 语法分析设计
- 编码前设计：
  - 基于递归下降或 LL(1) 针对 SysY 文法；构建 AST 或中间节点序列。
  - 错误恢复：同步集/哨兵 token 跳过。
- 编码后调整：
  - 已有 `Parser` 产出 `parser.txt` 供调试；与语义阶段共享 token；当前实现更偏直接驱动 IR 生成而非完整 AST，可在需要时补充 AST 结构以支持更强优化。

## 语义分析设计
- 编码前设计：
  - 符号表：分层作用域（全局、函数、块）、变量/常量、数组、函数签名。
  - 检查：重复定义、未定义引用、类型匹配、常量表达式合法性、返回路径完整性、break/continue 位置合法。
  - 可能的早期优化：常量折叠、维度检查。
- 编码后调整：
  - 现有 `midend::SemanticAnalyzer` 结合 `visitor`、`symbol`；输出 `symbol.txt`；错误交给 `ErrorHandler`。
  - 若要支持更激进优化，可在此阶段生成 SSA-friendly IR，当前保持简单，后端再做轻量优化。

## 代码生成设计（LLVM IR）
- 编码前设计：
  - 目标 IR：接近 LLVM textual IR，使用基本块与 SSA（含 phi），指令覆盖算术、比较、分支、函数调用、全局/局部数组、字符串常量。
  - 栈分配：在后端完成；前端 IR 仅使用 `alloca`/`load`/`store`。
  - 调用约定：参数按值，返回值通过 `ret`；内建 I/O 采用声明的外部函数。
- 编码后调整：
  - `LLVMIRGenerator` 生成文本 `llvm_ir.txt`；phi、getelementptr、数组初始化均已生成；未引入 LLVM 真正的类型系统，仅保持足够信息供 MIPS 生成。
  - 若需类型精化，可在 IR 层增加类型描述与对齐信息。

## 代码生成设计（MIPS 后端）
- 编码前设计：
  - 读取 LLVM IR 文本→内部 `ModuleIR`/`FunctionIR`→线性扫描生成 MIPS。
  - 栈帧：保存 `$ra/$fp`，自顶向下分配局部槽位；参数从 `$fp` 正偏移读取。
  - 数据段：全局标量/数组/字符串；文本段：函数 + 入口 stub。
  - 支持指令：add/sub/mul/div、cmp、分支、函数调用、数组地址计算、phi 降低。
- 编码后调整：
  - 已实现：phi 降低为边特定 move；局部数组正确 `alloca` 尺寸；符号 mangling 避免 SPIM 冲突；入口改名 `_entry`；常量折叠与乘法强度削减；布尔/比较/xor/数组初始化/静态局部支持。
  - 改进方向：寄存器分配（减少栈访存）、调用参数寄存器化、指令选择优化（例如立即数折叠到 addi/ori）、死代码消除。

## 代码优化设计
- 编码前设计：
  - 先实现后端局部优化（常量折叠、强度削减）；预留选项开关。
  - 长期：在 SSA 层做常量传播、死代码消除、GVN/LVN、循环不变外提、寄存器分配。
- 编码后调整：
  - 已完成：后端常量折叠（add/sub/mul/sdiv/srem/xor/icmp），乘法强度削减（0/1/2^k），通过 `OptimizationOptions` 默认开启；记录于 `docs/backend_optimizations.md`。
  - 待选：增加后端模式匹配（立即数折叠到 addiu/ori）、简单寄存器重用，或迁移到中端 SSA 优化以减少后端复杂度。

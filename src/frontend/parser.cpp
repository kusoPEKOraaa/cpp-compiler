#include "../../include/parser.h"
#include "../../include/token.h"
#include "../../include/errorType.h"
#include <iostream>

/**
 * @brief Parser类 构造函数：初始化语法分析器核心状态
 * @param tokenStream 词法分析器输出的Token序列（输入）
 * @param handler 错误处理器：用于收集和管理语法错误
 * @param outputFilename 语法分析过程输出文件路径（可选）
 * @param enableOutput 是否启用过程输出（输出Token和非终结符推导过程）
 */
Parser::Parser(const std::vector<Token>& tokenStream,
               ErrorHandler& handler,
               const std::string& outputFilename,
               bool enableOutput)
    : tokens(tokenStream),          // 存储输入的Token序列
      index(0),                     // 当前处理的Token索引（遍历指针）
      errorHandler(handler),        // 错误处理器引用
      // 仅当启用输出且文件名非空时，才开启输出功能
      outputEnabled(enableOutput && !outputFilename.empty()),
      lastTokenLine(0),             // 记录上一个处理的Token行号（用于错误定位）
      loopDepth(0) {                // 循环嵌套深度（预留用于循环相关语法检查）
    
    // 确保Token序列以END_OF_FILE结束（语法分析终止条件）
    if (tokens.empty() || tokens.back().type != END_OF_FILE) {
        // 若为空序列，默认EOF行号为1；否则使用最后一个Token的行号
        int eofLine = tokens.empty() ? 1 : tokens.back().line;
        tokens.push_back(Token(END_OF_FILE, "", eofLine));
    }

    // 若启用输出，尝试打开输出文件
    if (outputEnabled) {
        output.open(outputFilename);
        // 文件打开失败时，禁用输出并打印错误信息
        if (!output.is_open()) {
            std::cerr << "无法打开语法分析输出文件: " << outputFilename << std::endl;
            outputEnabled = false;
        }
    }
}

/**
 * @brief 启动语法分析的入口方法
 * 从根非终结符<CompUnit>开始推导，构建抽象语法树（AST）
 */
void Parser::parse() {
    root = parseCompUnit();
}

/**
 * @brief 获取构建完成的抽象语法树（AST）根节点
 * @return 指向AST根节点的智能指针（避免内存泄漏）
 */
std::shared_ptr<ParseTreeNode> Parser::getAST() const {
    return root;
}

/**
 * @brief 查看指定偏移量的Token（不移动索引指针）
 * @param offset 相对于当前index的偏移量（默认0，即当前Token）
 * @return 目标位置的Token，超出范围则返回最后一个Token（EOF）
 */
Token Parser::peek(int offset) const {
    size_t pos = index + static_cast<size_t>(offset);
    if (pos >= tokens.size()) {
        return tokens.back();
    }
    return tokens[pos];
}

/**
 * @brief 检查指定偏移量的Token是否为EOF
 * @param offset 相对于当前index的偏移量
 * @return true表示已到达Token序列末尾
 */
bool Parser::isAtEnd(int offset) const {
    return peek(offset).type == END_OF_FILE;
}

/**
 * @brief 检查指定偏移量的Token是否为目标类型
 * @param type 要检查的TokenType
 * @param offset 相对于当前index的偏移量
 * @return true表示匹配成功（且未到EOF）
 */
bool Parser::check(TokenType type, int offset) const {
    return !isAtEnd(offset) && peek(offset).type == type;
}

/**
 * @brief 消费当前Token（移动索引指针）并记录输出
 * @return 被消费的Token
 */
Token Parser::consume() {
    Token token = peek();  // 获取当前Token
    if (!isAtEnd()) {      // 未到EOF时，移动索引
        ++index;
    }
    // 非EOF Token需要记录行号和输出（若启用）
    if (token.type != END_OF_FILE) {
        emitToken(token);       // 输出Token到文件
        lastTokenLine = token.line;  // 更新最后处理的行号
    }
    return token;
}

/**
 * @brief 尝试匹配当前Token是否为目标类型，匹配成功则消费
 * @param type 目标TokenType
 * @return true表示匹配并消费成功
 */
bool Parser::match(TokenType type) {
    if (check(type)) {
        consume();
        return true;
    }
    return false;
}

/**
 * @brief 期望当前Token为目标类型，失败则记录错误
 * @param type 期望的TokenType
 * @param errorType 匹配失败时要记录的错误类型
 * @return true表示匹配成功
 */
bool Parser::expect(TokenType type, ErrorType errorType) {
    if (match(type)) {
        return true;
    }
    // 错误类型有效时，记录行号和错误
    if (errorType != ErrorType::UNDEFINED) {
        int line = currentLineForError();  // 获取错误行号
        errorHandler.addError(line, errorType);  // 提交错误
    }
    return false;
}

/**
 * @brief 将Token信息输出到文件（若启用输出）
 * @param token 要输出的Token
 * 输出格式：Token类型字符串 + 空格 + Token值 + 换行
 */
void Parser::emitToken(const Token& token) {
    if (outputEnabled && output.is_open()) {
        output << tokenTypeToString(token.type) << " " << token.value << '\n';
    }
}

/**
 * @brief 将非终结符名称输出到文件（若启用输出）
 * @param name 非终结符名称（如"<CompUnit>"）
 * 用于记录语法推导过程
 */
void Parser::emitNonTerminal(const std::string& name) {
    if (outputEnabled && output.is_open()) {
        output << name << '\n';
    }
}

/**
 * @brief 获取当前错误的行号（用于错误定位）
 * @return 错误行号：优先使用上一个处理的Token行号，否则使用当前Token行号
 */
int Parser::currentLineForError() const {
    return lastTokenLine > 0 ? lastTokenLine : peek().line;
}

/**
 * @brief 检查Token类型是否为一元运算符
 * @param type 要检查的TokenType
 * @return true表示是一元运算符（PLUS:+、MINU:-、NOT:!）
 */
bool Parser::isUnaryOp(TokenType type) const {
    return type == PLUS || type == MINU || type == NOT;
}

/**
 * @brief 语法错误恢复：避免因单个错误导致整个分析中断
 * @param startIndex 语法单元开始时的索引
 * @return true表示恢复成功（可继续分析），false表示无法恢复（已到EOF）
 * 逻辑：若索引已推进则直接恢复；否则消费当前Token（跳过错误Token）
 */
bool Parser::recoverFromStall(size_t startIndex) {
    if (index != startIndex) {  // 索引已移动，说明已处理部分Token，无需额外操作
        return true;
    }
    if (isAtEnd()) {  // 已到EOF，无法恢复
        return false;
    }
    consume();  // 跳过当前错误Token
    return true;
}

/**
 * @brief 检查指定偏移量开始的Token序列是否为函数定义的起始
 * @param offset 起始偏移量
 * @return true表示符合函数定义起始语法
 * 函数定义起始规则：
 * 1. void + 标识符 + ( （如void func(）
 * 2. int + 标识符（非main） + ( （如int add(）
 */
bool Parser::isFuncDefStart(int offset) const {
    Token t0 = peek(offset);   // 第1个Token
    Token t1 = peek(offset + 1); // 第2个Token
    Token t2 = peek(offset + 2); // 第3个Token

    // 规则1：void + 标识符 + (
    if (t0.type == VOIDTK) {
        return t1.type == IDENFR && t2.type == LPARENT;
    }

    // 规则2：int + 非main标识符 + (
    if (t0.type == INTTK) {
        if (t1.type == IDENFR && t2.type == LPARENT && t1.value != "main") {
            return true;
        }
    }

    return false;
}

/**
 * @brief 检查指定偏移量开始的Token序列是否为声明语句的起始
 * @param offset 起始偏移量
 * @return true表示符合声明语句起始语法
 * 声明起始规则：
 * 1. 以const或static开头（常量声明/静态变量声明）
 * 2. 以int开头，且后续是标识符，但不符合函数定义起始规则（变量声明）
 */
bool Parser::isDeclStart(int offset) const {
    Token t0 = peek(offset);

    // 规则1：const/static开头
    if (t0.type == CONSTTK || t0.type == STATICTK) {
        return true;
    }

    // 规则2：int开头 + 标识符 + 非函数定义
    if (t0.type == INTTK) {
        Token t1 = peek(offset + 1);
        if (t1.type != IDENFR) {  // int后必须跟标识符才可能是声明
            return false;
        }
        // 排除函数定义的情况（避免与函数定义混淆）
        return !isFuncDefStart(offset);
    }

    return false;
}

/**
 * @brief 检查当前Token序列是否为赋值语句
 * @return true表示符合赋值语句语法
 * 赋值语句识别逻辑：
 * 1. 以标识符开头
 * 2. 标识符后可跟数组下标（[]嵌套）
 * 3. 下标结束后必须紧跟赋值运算符（=）
 * 4. 排除函数调用（标识符后直接跟(）
 */
bool Parser::isAssignStmt() const {
    if (!check(IDENFR)) {  // 赋值语句必须以标识符开头
        return false;
    }

    size_t pos = index;
    bool seenIdent = false;  // 是否已找到起始标识符
    int bracketDepth = 0;    // 数组下标嵌套深度（处理多维数组）

    while (pos < tokens.size()) {
        TokenType type = tokens[pos].type;

        if (!seenIdent) {
            // 第一个Token必须是标识符
            if (type != IDENFR) {
                return false;
            }
            seenIdent = true;
            ++pos;
            continue;
        }

        // 处理数组下标嵌套
        if (type == LBRACK) {
            ++bracketDepth;
        } else if (type == RBRACK) {
            if (bracketDepth == 0) {  // 右括号不匹配（无对应的左括号）
                return false;
            }
            --bracketDepth;
        } else if (type == LPARENT && bracketDepth == 0) {
            // 标识符后直接跟(，是函数调用，不是赋值语句
            return false;
        } else if (type == ASSIGN && bracketDepth == 0) {
            // 下标嵌套深度为0时遇到=，确认是赋值语句
            return true;
        } else if ((type == SEMICN || type == COMMA || type == RPARENT) && bracketDepth == 0) {
            // 遇到语句结束/分隔符，且无赋值运算符，不是赋值语句
            return false;
        } else if (type == END_OF_FILE) {
            // 到达文件末尾，未找到赋值运算符
            return false;
        }

        ++pos;
    }

    return false;
}

/**
 * @brief 创建非终结符对应的AST节点
 * @param name 非终结符名称（如"<CompUnit>"）
 * @return 指向非终结符节点的智能指针
 */
std::shared_ptr<ParseTreeNode> Parser::makeNonTerminal(const std::string& name) {
    return std::make_shared<ParseTreeNode>(name);
}

/**
 * @brief 解析根非终结符<CompUnit>（编译单元）
 * 语法规则：<CompUnit> → {<Decl>} {<FuncDef>} <MainFuncDef>
 * 逻辑：先解析所有声明，再解析所有普通函数定义，最后解析主函数定义
 * @return <CompUnit>对应的AST节点
 */
std::shared_ptr<ParseTreeNode> Parser::parseCompUnit() {
    auto node = makeNonTerminal("<CompUnit>");

    // 解析所有声明语句（循环直到无声明起始）
    while (isDeclStart()) {
        size_t startIndex = index;  // 记录当前索引（用于错误恢复）
        node->children.push_back(parseDecl());  // 解析单个声明，添加到子节点
        if (!recoverFromStall(startIndex)) {  // 声明解析失败且无法恢复，终止循环
            break;
        }
    }

    // 解析所有普通函数定义（循环直到无函数定义起始）
    while (isFuncDefStart()) {
        size_t startIndex = index;  // 记录当前索引（用于错误恢复）
        node->children.push_back(parseFuncDef());  // 解析单个函数定义，添加到子节点
        if (!recoverFromStall(startIndex)) {  // 函数解析失败且无法恢复，终止循环
            break;
        }
    }

    // 解析主函数定义（程序必须包含main函数）
    node->children.push_back(parseMainFuncDef());

    emitNonTerminal("<CompUnit>");  // 输出非终结符到文件
    root = node;  // 记录AST根节点
    return node;
}

/**
 * @brief 解析<Decl>（声明语句）
 * 语法规则：<Decl> → <ConstDecl> | <VarDecl>
 * 逻辑：根据开头是否为const，区分常量声明和变量声明
 * @return <Decl>对应的AST节点
 */
std::shared_ptr<ParseTreeNode> Parser::parseDecl() {
    auto node = makeNonTerminal("<Decl>");

    // const开头 → 常量声明
    if (check(CONSTTK)) {
        node->children.push_back(parseConstDecl());
    } else {
        // 否则 → 变量声明（可能含static）
        node->children.push_back(parseVarDecl());
    }

    return node;
}

/**
 * @brief 解析<ConstDecl>（常量声明）
 * 语法规则：<ConstDecl> → const <BType> <ConstDef> {, <ConstDef>} ;
 * 逻辑：关键字const → 基础类型 → 常量定义（支持多个，用逗号分隔）→ 分号结束
 * @return <ConstDecl>对应的AST节点
 */
std::shared_ptr<ParseTreeNode> Parser::parseConstDecl() {
    auto node = makeNonTerminal("<ConstDecl>");

    expect(CONSTTK);  // 期望const关键字，缺失则记录错误
    node->children.push_back(parseBType());  // 解析基础类型（int）
    node->children.push_back(parseConstDef());  // 解析第一个常量定义

    // 解析后续多个常量定义（逗号分隔）
    while (match(COMMA)) {
        node->children.push_back(parseConstDef());
    }

    // 期望分号结束，缺失则记录MISS_SEMICN错误
    expect(SEMICN, ErrorType::MISS_SEMICN);

    emitNonTerminal("<ConstDecl>");
    return node;
}

/**
 * @brief 解析<VarDecl>（变量声明）
 * 语法规则：<VarDecl> → [static] <BType> <VarDef> {, <VarDef>} ;
 * 逻辑：可选static关键字 → 基础类型 → 变量定义（支持多个，用逗号分隔）→ 分号结束
 * @return <VarDecl>对应的AST节点
 */
std::shared_ptr<ParseTreeNode> Parser::parseVarDecl() {
    auto node = makeNonTerminal("<VarDecl>");

    // 可选static关键字（匹配成功则消费，无需额外处理）
    if (match(STATICTK)) {
        // static已通过consume()输出，此处仅占位
    }

    node->children.push_back(parseBType());  // 解析基础类型（int）
    node->children.push_back(parseVarDef());  // 解析第一个变量定义

    // 解析后续多个变量定义（逗号分隔）
    while (match(COMMA)) {
        node->children.push_back(parseVarDef());
    }

    // 期望分号结束，缺失则记录MISS_SEMICN错误
    expect(SEMICN, ErrorType::MISS_SEMICN);

    emitNonTerminal("<VarDecl>");
    return node;
}

/**
 * @brief 解析<BType>（基础类型）
 * 语法规则：<BType> → int
 * 说明：当前仅支持int类型，是常量/变量/函数参数的基础类型
 * @return <BType>对应的AST节点
 */
std::shared_ptr<ParseTreeNode> Parser::parseBType() {
    auto node = makeNonTerminal("<BType>");
    // 期望int关键字，缺失则记录错误（当前仅支持int类型）
    expect(INTTK);
    return node;
}

/**
 * @brief 解析<ConstDef>（常量定义）
 * 语法规则：<ConstDef> → <IDENFR> [ '[' <ConstExp> ']' ] '=' <ConstInitVal>
 * 说明：处理常量声明中的单个定义，支持普通常量（如const int a=1）和数组常量（如const int b[5]=...）
 * @return <ConstDef>对应的AST节点
 */
std::shared_ptr<ParseTreeNode> Parser::parseConstDef() {
    auto node = makeNonTerminal("<ConstDef>");
    expect(IDENFR);  // 期望常量名（标识符）

    // 处理数组维度（可选，如[5]）
    if (match(LBRACK)) {  // 匹配左括号，说明是数组
        node->children.push_back(parseConstExp());  // 解析数组长度（必须是常量表达式）
        // 期望右括号，缺失则记录MISS_RBRACK错误
        expect(RBRACK, ErrorType::MISS_RBRACK);
    }

    expect(ASSIGN);  // 常量必须初始化，强制匹配赋值运算符=
    node->children.push_back(parseConstInitVal());  // 解析常量初始化值

    emitNonTerminal("<ConstDef>");
    return node;
}

/**
 * @brief 解析<ConstInitVal>（常量初始化值）
 * 语法规则：<ConstInitVal> → <ConstExp> | '{' [ <ConstExp> { ',' <ConstExp> } ] '}'
 * 说明：支持单个常量表达式初始化（如5）或数组批量初始化（如{1,2,3}）
 * @return <ConstInitVal>对应的AST节点
 */
std::shared_ptr<ParseTreeNode> Parser::parseConstInitVal() {
    auto node = makeNonTerminal("<ConstInitVal>");

    // 匹配左花括号，说明是批量初始化（数组/结构体，当前仅支持数组）
    if (match(LBRACE)) {
        // 若左花括号后不是右花括号（非空初始化），解析常量表达式列表
        if (!check(RBRACE)) {
            node->children.push_back(parseConstExp());  // 第一个常量表达式
            // 解析后续多个常量表达式（逗号分隔）
            while (match(COMMA)) {
                node->children.push_back(parseConstExp());
            }
        }
        expect(RBRACE);  // 期望右花括号，闭合初始化列表
    } else {
        // 非批量初始化，直接解析单个常量表达式
        node->children.push_back(parseConstExp());
    }

    emitNonTerminal("<ConstInitVal>");
    return node;
}

/**
 * @brief 解析<VarDef>（变量定义）
 * 语法规则：<VarDef> → <IDENFR> [ '[' <ConstExp> ']' ] [ '=' <InitVal> ]
 * 说明：处理变量声明中的单个定义，支持普通变量（如int a）、数组变量（如int b[5]），初始化可选
 * @return <VarDef>对应的AST节点
 */
std::shared_ptr<ParseTreeNode> Parser::parseVarDef() {
    auto node = makeNonTerminal("<VarDef>");
    expect(IDENFR);  // 期望变量名（标识符）

    // 处理数组维度（可选，如[5]）
    if (match(LBRACK)) {
        node->children.push_back(parseConstExp());  // 数组长度必须是常量表达式
        expect(RBRACK, ErrorType::MISS_RBRACK);  // 检查右括号闭合
    }

    // 处理变量初始化（可选，如=a+1）
    if (match(ASSIGN)) {
        node->children.push_back(parseInitVal());  // 解析初始化值（支持变量表达式）
    }

    emitNonTerminal("<VarDef>");
    return node;
}

/**
 * @brief 解析<InitVal>（变量初始化值）
 * 语法规则：<InitVal> → <Exp> | '{' [ <Exp> { ',' <Exp> } ] '}'
 * 说明：与常量初始化值的区别是支持变量表达式（如a+b），而非仅常量表达式
 * @return <InitVal>对应的AST节点
 */
std::shared_ptr<ParseTreeNode> Parser::parseInitVal() {
    auto node = makeNonTerminal("<InitVal>");

    // 批量初始化（如{1, a+2}）
    if (match(LBRACE)) {
        if (!check(RBRACE)) {  // 非空初始化列表
            node->children.push_back(parseExp());  // 第一个初始化表达式（支持变量）
            while (match(COMMA)) {
                node->children.push_back(parseExp());
            }
        }
        expect(RBRACE);  // 闭合初始化列表
    } else {
        // 单个表达式初始化（如a+2）
        node->children.push_back(parseExp());
    }

    emitNonTerminal("<InitVal>");
    return node;
}

/**
 * @brief 解析<FuncDef>（普通函数定义）
 * 语法规则：<FuncDef> → <FuncType> <IDENFR> '(' [ <FuncFParams> ] ')' <Block>
 * 说明：处理除main外的函数定义（如int add(int a) { ... }），包含返回类型、参数列表、函数体
 * @return <FuncDef>对应的AST节点
 */
std::shared_ptr<ParseTreeNode> Parser::parseFuncDef() {
    auto node = makeNonTerminal("<FuncDef>");
    node->children.push_back(parseFuncType());  // 解析函数返回类型（int/void）
    expect(IDENFR);  // 期望函数名（标识符，非main）
    expect(LPARENT);  // 函数参数列表左括号

    // 若左括号后不是右括号，解析函数形参列表
    if (!check(RPARENT)) {
        node->children.push_back(parseFuncFParams());
    }

    expect(RPARENT, ErrorType::MISS_RPARENT);  // 检查参数列表右括号闭合
    node->children.push_back(parseBlock());  // 解析函数体（代码块）

    emitNonTerminal("<FuncDef>");
    return node;
}

/**
 * @brief 解析<MainFuncDef>（主函数定义）
 * 语法规则：<MainFuncDef> → int main '(' ')' <Block>
 * 说明：主函数是程序入口，固定返回int类型，无参数（简化版，不支持argc/argv）
 * @return <MainFuncDef>对应的AST节点
 */
std::shared_ptr<ParseTreeNode> Parser::parseMainFuncDef() {
    auto node = makeNonTerminal("<MainFuncDef>");
    expect(INTTK);    // 主函数必须返回int
    expect(MAINTK);   // 函数名固定为main
    expect(LPARENT);  // 参数列表左括号
    // 主函数无参数，直接检查右括号闭合
    expect(RBRACK, ErrorType::MISS_RBRACK);
    node->children.push_back(parseBlock());  // 解析主函数体（代码块）

    emitNonTerminal("<MainFuncDef>");
    return node;
}

/**
 * @brief 解析<FuncType>（函数返回类型）
 * 语法规则：<FuncType> → int | void
 * 说明：指定函数返回值类型，void表示无返回值
 * @return <FuncType>对应的AST节点
 */
std::shared_ptr<ParseTreeNode> Parser::parseFuncType() {
    auto node = makeNonTerminal("<FuncType>");
    // 匹配int或void关键字（合法返回类型）
    if (check(VOIDTK) || check(INTTK)) {
        consume();  // 消费匹配的类型关键字
    } else {
        // 无合法类型时，默认期望int（兼容语法错误场景）
        expect(INTTK);
    }

    emitNonTerminal("<FuncType>");
    return node;
}

/**
 * @brief 解析<FuncFParams>（函数形参列表）
 * 语法规则：<FuncFParams> → <FuncFParam> { ',' <FuncFParam> }
 * 说明：处理多个函数形参的列表，用逗号分隔（如int a, int b[]）
 * @return <FuncFParams>对应的AST节点
 */
std::shared_ptr<ParseTreeNode> Parser::parseFuncFParams() {
    auto node = makeNonTerminal("<FuncFParams>");
    node->children.push_back(parseFuncFParam());  // 第一个形参
    // 解析后续多个形参（逗号分隔）
    while (match(COMMA)) {
        node->children.push_back(parseFuncFParam());
    }

    emitNonTerminal("<FuncFParams>");
    return node;
}

/**
 * @brief 解析<FuncFParam>（单个函数形参）
 * 语法规则：<FuncFParam> → <BType> <IDENFR> [ '[' ']' ]
 * 说明：处理单个形参，支持普通参数（如int a）和数组参数（如int b[]，空括号表示任意长度）
 * @return <FuncFParam>对应的AST节点
 */
std::shared_ptr<ParseTreeNode> Parser::parseFuncFParam() {
    auto node = makeNonTerminal("<FuncFParam>");
    node->children.push_back(parseBType());  // 形参基础类型（当前仅int）
    expect(IDENFR);  // 期望形参名（标识符）

    // 处理数组形参（如[]，空括号表示不指定长度）
    if (match(LBRACK)) {
        expect(RBRACK, ErrorType::MISS_RBRACK);  // 检查右括号闭合
    }

    emitNonTerminal("<FuncFParam>");
    return node;
}

/**
 * @brief 解析<Block>（代码块）
 * 语法规则：<Block> → '{' { <BlockItem> } '}'
 * 说明：用花括号包裹的代码块，包含声明或语句（如函数体、if/for循环体）
 * @return <Block>对应的AST节点
 */
std::shared_ptr<ParseTreeNode> Parser::parseBlock() {
    auto node = makeNonTerminal("<Block>");
    expect(LBRACE);  // 代码块起始左花括号

    // 循环解析代码块内的元素（声明或语句），直到右花括号或文件结束
    while (!check(RBRACE) && !isAtEnd()) {
        size_t startIndex = index;  // 记录当前索引，用于错误恢复
        node->children.push_back(parseBlockItem());  // 解析单个块元素
        if (!recoverFromStall(startIndex)) {  // 解析失败且无法恢复，终止循环
            break;
        }
    }

    expect(RBRACE);  // 代码块结束右花括号
    emitNonTerminal("<Block>");
    return node;
}

/**
 * @brief 解析<BlockItem>（代码块元素）
 * 语法规则：<BlockItem> → <Decl> | <Stmt>
 * 说明：代码块内仅允许两种元素：声明语句（如int a;）或执行语句（如if/for）
 * @return 对应的<Decl>或<Stmt>节点
 */
std::shared_ptr<ParseTreeNode> Parser::parseBlockItem() {
    // 检查是否为声明起始（const/static/int开头）
    if (isDeclStart()) {
        return parseDecl();  // 解析声明语句
    }
    return parseStmt();  // 否则解析执行语句
}
/**
 * @brief 解析<Stmt>（语句）
 * 语法规则：处理多种语句类型，包括代码块、条件语句、循环语句等
 * 说明：根据不同关键字或符号特征判断结构，分发发分支解析不同类型的语句
 * @return <Stmt>对应的AST节点
 */
std::shared_ptr<ParseTreeNode> Parser::parseStmt() {
    auto node = makeNonTerminal("<Stmt>");  // 创建语句节点

    // 1. 代码块语句（用{}包裹的复合语句）
    if (check(LBRACE)) {
        node->children.push_back(parseBlock());  // 解析代码块
    }
    // 2. if条件语句（if (cond) stmt [else stmt]）
    else if (check(IFTK)) {
        consume();  // 消费if关键字
        expect(LPARENT);  // 期望左括号(
        node->children.push_back(parseCond());  // 解析条件表达式
        expect(RBRACK, ErrorType::MISS_RPARENT);  // 检查右右括号)，缺失则报错
        node->children.push_back(parseStmt());  // 解析if的执行语句
        if (match(ELSETK)) {  // 若存在else
            node->children.push_back(parseStmt());  // 解析else的执行语句
        }
    }
    // 3. for循环语句（for (init; cond; update) stmt）
    else if (check(FORTK)) {
        consume();  // 消费for关键字
        expect(LPARENT);  // 期望左括号(
        
        // 解析初始化部分（可选，如i=0）
        if (!check(SEMICN)) {
            node->children.push_back(parseForStmt());
        }
        expect(SEMICN, ErrorType::MISS_SEMICN);  // 检查分号;，缺失则报错
        
        // 解析条件部分（可选，如i<10）
        if (!check(SEMICN)) {
            node->children.push_back(parseCond());
        }
        expect(SEMICN, ErrorType::MISS_SEMICN);  // 检查分号;
        
        // 解析更新部分（可选，如i++）
        if (!check(RPARENT)) {
            node->children.push_back(parseForStmt());
        }
        expect(RPARENT, ErrorType::MISS_RPARENT);  // 检查右括号)
        
        ++loopDepth;  // 增加循环嵌套深度（用于break/continue检查）
        node->children.push_back(parseStmt());  // 解析循环体语句
        --loopDepth;  // 减少循环嵌套深度
    }
    // 4. break语句（break;）
    else if (check(BREAKTK)) {
        consume();  // 消费break关键字
        expect(SEMICN, ErrorType::MISS_SEMICN);  // 检查分号;
    }
    // 5. continue语句（continue;）
    else if (check(CONTINUETK)) {
        consume();  // 消费continue关键字
        expect(SEMICN, ErrorType::MISS_SEMICN);  // 检查分号;
    }
    // 6. return语句（return [exp];）
    else if (check(RETURNTK)) {
        consume();  // 消费return关键字
        if (!check(SEMICN)) {  // 若return后不是分号，则解析返回表达式
            node->children.push_back(parseExp());
        }
        expect(SEMICN, ErrorType::MISS_SEMICN);  // 检查分号;
    }
    // 7. printf语句（printf("format", args...);）
    else if (check(PRINTFTK)) {
        consume();  // 消费printf关键字
        expect(LPARENT);  // 期望左括号(
        expect(STRCON);  // 期望格式字符串（字符串常量）
        
        // 解析可变参数（逗号分隔的表达式）
        while (match(COMMA)) {
            node->children.push_back(parseExp());
        }
        
        expect(RPARENT, ErrorType::MISS_RPARENT);  // 检查右括号)
        expect(SEMICN, ErrorType::MISS_SEMICN);  // 检查分号;
    }
    // 8. 空语句（仅一个分号;）
    else if (check(SEMICN)) {
        consume();  // 消费分号
    }
    // 9. 赋值语句（lval = exp;）
    else if (isAssignStmt()) {
        node->children.push_back(parseLVal());  // 解析左值（赋值目标）
        expect(ASSIGN);  // 期望赋值运算符=
        node->children.push_back(parseExp());  // 解析赋值表达式
        expect(SEMICN, ErrorType::MISS_SEMICN);  // 检查分号;
    }
    // 10. 表达式语句（exp;，仅执行表达式无赋值）
    else {
        if (!check(SEMICN)) {  // 若不是分号，则解析表达式
            node->children.push_back(parseExp());
        }
        expect(SEMICN, ErrorType::MISS_SEMICN);  // 检查分号;
    }

    emitNonTerminal("<Stmt>");  // 输出非终结符到日志
    return node;
}

/**
 * @brief 解析<ForStmt>（for循环中的初始化/更新部分）
 * 语法规则：<ForStmt> → <LVal> = <Exp> { , <LVal> = <Exp> }
 * 说明：支持多个赋值表达式（逗号分隔），如for(i=0, j=1; ...)
 * @return <ForStmt>对应的AST节点
 */
std::shared_ptr<ParseTreeNode> Parser::parseForStmt() {
    auto node = makeNonTerminal("<ForStmt>");
    // 解析第一个赋值表达式（左值=表达式）
    node->children.push_back(parseLVal());
    expect(ASSIGN);
    node->children.push_back(parseExp());
    
    // 解析后续赋值表达式（逗号分隔）
    while (match(COMMA)) {
        node->children.push_back(parseLVal());
        expect(ASSIGN);
        node->children.push_back(parseExp());
    }

    emitNonTerminal("<ForStmt>");
    return node;
}

/**
 * @brief 解析<LVal>（左值，可被赋值的变量/数组元素）
 * 语法规则：<LVal> → <IDENFR> [ '[' <Exp> ']' ]
 * 说明：左值可以是普通变量（如a）或数组元素（如a[2+3]）
 * @return <LVal>对应的AST节点
 */
std::shared_ptr<ParseTreeNode> Parser::parseLVal() {
    auto node = makeNonTerminal("<LVal>");
    expect(IDENFR);  // 期望变量名（标识符）
    
    // 若存在[，则为数组元素（解析下标表达式）
    if (match(LBRACK)) {
        node->children.push_back(parseExp());  // 数组下标表达式（如2+3）
        expect(RBRACK, ErrorType::MISS_RBRACK);  // 检查右括号]
    }

    emitNonTerminal("<LVal>");
    return node;
}

/**
 * @brief 解析<PrimaryExp>（基本表达式，表达式的最小单元）
 * 语法规则：<PrimaryExp> → '(' <Exp> ')' | <LVal> | <Number>
 * 说明：包括括号表达式、左值、数字常量，是表达式解析的起点
 * @return <PrimaryExp>对应的AST节点
 */
std::shared_ptr<ParseTreeNode> Parser::parsePrimaryExp() {
    auto node = makeNonTerminal("<PrimaryExp>");
    
    // 1. 括号包裹的表达式（如(a + b)）
    if (match(LPARENT)) {
        node->children.push_back(parseExp());  // 解析括号内的表达式
        expect(RPARENT, ErrorType::MISS_RPARENT);  // 检查右括号)
    }
    // 2. 左值（变量或数组元素，如a或a[0]）
    else if (check(IDENFR)) {
        node->children.push_back(parseLVal());
    }
    // 3. 数字常量（如123）
    else {
        node->children.push_back(parseNumber());
    }

    emitNonTerminal("<PrimaryExp>");
    return node;
}

/**
 * @brief 解析<Number>（数字常量）
 * 语法规则：<Number> → <INTCON>
 * 说明：仅支持整数常量（如123）
 * @return <Number>对应的AST节点
 */
std::shared_ptr<ParseTreeNode> Parser::parseNumber() {
    auto node = makeNonTerminal("<Number>");
    expect(INTCON);  // 期望整数常量

    emitNonTerminal("<Number>");
    return node;
}

/**
 * @brief 解析<UnaryExp>（一元表达式）
 * 语法规则：<UnaryExp> → <PrimaryExp> | <UnaryOp> <UnaryExp> | <IDENFR> '(' [ <FuncRParams> ] ')'
 * 说明：包括函数调用、一元运算符表达式（如!a、-b）、基本表达式
 * @return <UnaryExp>对应的AST节点
 */
std::shared_ptr<ParseTreeNode> Parser::parseUnaryExp() {
    auto node = makeNonTerminal("<UnaryExp>");
    
    // 1. 函数调用（如func(a, b)）：标识符后紧跟(
    if (check(IDENFR) && peek(1).type == LPARENT) {
        expect(IDENFR);  // 函数名（标识符）
        expect(LPARENT);  // 左括号(
        
        // 解析函数实参列表（若存在）
        if (!check(RPARENT)) {
            node->children.push_back(parseFuncRParams());
        }
        
        expect(RPARENT, ErrorType::MISS_RPARENT);  // 检查右括号)
    }
    // 2. 一元运算符表达式（如!a、+b、-c）
    else if (isUnaryOp(peek().type)) {
        node->children.push_back(parseUnaryOp());  // 解析一元运算符
        node->children.push_back(parseUnaryExp());  // 解析后续一元表达式
    }
    // 3. 基本表达式（递归终止）
    else {
        node->children.push_back(parsePrimaryExp());
    }

    emitNonTerminal("<UnaryExp>");
    return node;
}

/**
 * @brief 解析<UnaryOp>（一元运算符）
 * 语法规则：<UnaryOp> → '+' | '-' | '!'
 * 说明：处理正号、负号、逻辑非三种一元运算符
 * @return <UnaryOp>对应的AST节点
 */
std::shared_ptr<ParseTreeNode> Parser::parseUnaryOp() {
    auto node = makeNonTerminal("<UnaryOp>");
    // 消费当前Token（必须是一元运算符，由调用者保证）
    if (isUnaryOp(peek().type)) {
        consume();
    } else {
        consume();  // 容错处理：即使不是运算符也消费，避免死循环
    }

    emitNonTerminal("<UnaryOp>");
    return node;
}

/**
 * @brief 解析<MulExp>（乘法表达式，处理乘法优先级）
 * 语法规则：<MulExp> → <UnaryExp> { ( '*' | '/' | '%' ) <UnaryExp> }
 * 说明：支持*（乘）、/（除）、%（取余），左结合
 * @return <MulExp>对应的AST节点
 */
std::shared_ptr<ParseTreeNode> Parser::parseMulExp() {
    auto node = makeNonTerminal("<MulExp>");
    node->children.push_back(parseUnaryExp());  // 基础是一元表达式
    emitNonTerminal("<MulExp>");

    // 循环解析后续的乘法运算符和一元表达式（左结合）
    while (check(MULT) || check(DIV) || check(MOD)) {
        consume();  // 消费*、/或%
        node->children.push_back(parseUnaryExp());  // 解析右侧的一元表达式
        emitNonTerminal("<MulExp>");
    }

    return node;
}

/**
 * @brief 解析<AddExp>（加法表达式，处理加法优先级）
 * 语法规则：<AddExp> → <MulExp> { ( '+' | '-' ) <MulExp> }
 * 说明：支持+（加）、-（减），左结合，优先级低于乘法
 * @return <AddExp>对应的AST节点
 */
std::shared_ptr<ParseTreeNode> Parser::parseAddExp() {
    auto node = makeNonTerminal("<AddExp>");
    node->children.push_back(parseMulExp());  // 基础是乘法表达式
    emitNonTerminal("<AddExp>");

    // 循环解析后续的加法运算符和乘法表达式（左结合）
    while (check(PLUS) || check(MINU)) {
        consume();  // 消费+或-
        node->children.push_back(parseMulExp());  // 解析右侧的乘法表达式
        emitNonTerminal("<AddExp>");
    }

    return node;
}

/**
 * @brief 解析<RelExp>（关系表达式，处理比较优先级）
 * 语法规则：<RelExp> → <AddExp> { ( '<' | '<=' | '>' | '>=' ) <AddExp> }
 * 说明：支持<（小于）、<=（小于等于）、>（大于）、>=（大于等于），左结合
 * @return <RelExp>对应的AST节点
 */
std::shared_ptr<ParseTreeNode> Parser::parseRelExp() {
    auto node = makeNonTerminal("<RelExp>");
    node->children.push_back(parseAddExp());  // 基础是加法表达式
    emitNonTerminal("<RelExp>");

    // 循环解析后续的关系运算符和加法表达式（左结合）
    while (check(LSS) || check(LEQ) || check(GRE) || check(GEQ)) {
        consume();  // 消费<、<=、>或>=
        node->children.push_back(parseAddExp());  // 解析右侧的加法表达式
        emitNonTerminal("<RelExp>");
    }

    return node;
}

/**
 * @brief 解析<EqExp>（相等性表达式，处理相等判断优先级）
 * 语法规则：<EqExp> → <RelExp> { ( '==' | '!=' ) <RelExp> }
 * 说明：支持==（等于）、!=（不等于），左结合，优先级低于关系运算
 * @return <EqExp>对应的AST节点
 */
std::shared_ptr<ParseTreeNode> Parser::parseEqExp() {
    auto node = makeNonTerminal("<EqExp>");
    node->children.push_back(parseRelExp());  // 基础是关系表达式
    emitNonTerminal("<EqExp>");

    // 循环解析后续的相等运算符和关系表达式（左结合）
    while (check(EQL) || check(NEQ)) {
        consume();  // 消费==或!=
        node->children.push_back(parseRelExp());  // 解析右侧的关系表达式
        emitNonTerminal("<EqExp>");
    }

    return node;
}

/**
 * @brief 解析<LAndExp>（逻辑与表达式）
 * 语法规则：<LAndExp> → <EqExp> { '&&' <EqExp> }
 * 说明：支持&&（逻辑与），左结合，短路求值（未在语法层体现）
 * @return <LAndExp>对应的AST节点
 */
std::shared_ptr<ParseTreeNode> Parser::parseLAndExp() {
    auto node = makeNonTerminal("<LAndExp>");
    node->children.push_back(parseEqExp());  // 基础是相等性表达式
    emitNonTerminal("<LAndExp>");

    // 循环解析后续的&&和相等性表达式（左结合）
    while (check(AND)) {
        consume();  // 消费&&
        node->children.push_back(parseEqExp());  // 解析右侧的相等性表达式
        emitNonTerminal("<LAndExp>");
    }

    return node;
}

/**
 * @brief 解析<LOrExp>（逻辑或表达式）
 * 语法规则：<LOrExp> → <LAndExp> { '||' <LAndExp> }
 * 说明：支持||（逻辑或），左结合，优先级低于逻辑与
 * @return <LOrExp>对应的AST节点
 */
std::shared_ptr<ParseTreeNode> Parser::parseLOrExp() {
    auto node = makeNonTerminal("<LOrExp>");
    node->children.push_back(parseLAndExp());  // 基础是逻辑与表达式
    emitNonTerminal("<LOrExp>");

    // 循环解析后续的||和逻辑与表达式（左结合）
    while (check(OR)) {
        consume();  // 消费||
        node->children.push_back(parseLAndExp());  // 解析右侧的逻辑与表达式
        emitNonTerminal("<LOrExp>");
    }

    return node;
}

/**
 * @brief 解析<Exp>（表达式，算术表达式入口）
 * 语法规则：<Exp> → <AddExp>
 * 说明：表达式的顶层入口，当前等价于加法表达式（可扩展）
 * @return <Exp>对应的AST节点
 */
std::shared_ptr<ParseTreeNode> Parser::parseExp() {
    auto node = makeNonTerminal("<Exp>");
    node->children.push_back(parseAddExp());  // 表达式基于加法表达式

    emitNonTerminal("<Exp>");
    return node;
}

/**
 * @brief 解析<Cond>（条件表达式，布尔值表达式）
 * 语法规则：<Cond> → <LOrExp>
 * 说明：条件表达式的顶层入口，用于if/for的条件判断（逻辑或表达式结果）
 * @return <Cond>对应的AST节点
 */
std::shared_ptr<ParseTreeNode> Parser::parseCond() {
    auto node = makeNonTerminal("<Cond>");
    node->children.push_back(parseLOrExp());  // 条件基于逻辑或表达式

    emitNonTerminal("<Cond>");
    return node;
}

/**
 * @brief 解析<ConstExp>（常量表达式，编译期可计算的表达式）
 * 语法规则：<ConstExp> → <AddExp>
 * 说明：用于常量初始化、数组长度等场景（语义上要求值为常量，语法层同加法表达式）
 * @return <ConstExp>对应的AST节点
 */
std::shared_ptr<ParseTreeNode> Parser::parseConstExp() {
    auto node = makeNonTerminal("<ConstExp>");
    node->children.push_back(parseAddExp());  // 常量表达式基于加法表达式

    emitNonTerminal("<ConstExp>");
    return node;
}

/**
 * @brief 解析<FuncRParams>（函数实参列表）
 * 语法规则：<FuncRParams> → <Exp> { ',' <Exp> }
 * 说明：处理函数调用时的实参列表（逗号分隔的表达式）
 * @return <FuncRParams>对应的AST节点
 */
std::shared_ptr<ParseTreeNode> Parser::parseFuncRParams() {
    auto node = makeNonTerminal("<FuncRParams>");
    node->children.push_back(parseExp());  // 第一个实参表达式

    // 解析后续实参（逗号分隔）
    while (match(COMMA)) {
        node->children.push_back(parseExp());
    }

    emitNonTerminal("<FuncRParams>");
    return node;
}
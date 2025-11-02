#include "../../include/parser.h"
#include "../../include/token.h"
#include "../../include/errorType.h"
#include <iostream>

// 构造语法分析器并缓存 token 流、错误处理器以及输出句柄
Parser::Parser(const std::vector<Token>& tokenStream,
               ErrorHandler& handler,
               const std::string& outputFilename,
               bool enableOutput)
    : tokens(tokenStream),
      index(0),
      errorHandler(handler),
      outputEnabled(enableOutput && !outputFilename.empty()),
      lastTokenLine(0),
      loopDepth(0) {
    if (tokens.empty() || tokens.back().type != END_OF_FILE) {
        int eofLine = tokens.empty() ? 1 : tokens.back().line;
        tokens.push_back(Token(END_OF_FILE, "", eofLine));
    }
    if (outputEnabled) {
        output.open(outputFilename);
        if (!output.is_open()) {
            std::cerr << "无法打开语法分析输出文件: " << outputFilename << std::endl;
            outputEnabled = false;
        }
    }
}

// 解析整个编译单元，生成语法树根节点
void Parser::parse() {
    root = parseCompUnit();
}

// 获取语法树根节点供后续阶段使用
std::shared_ptr<ParseTreeNode> Parser::getAST() const {
    return root;
}

// 查看当前位置偏移处的 token 而不前进
Token Parser::peek(int offset) const {
    size_t pos = index + static_cast<size_t>(offset);
    if (pos >= tokens.size()) {
        return tokens.back();
    }
    return tokens[pos];
}

// 判断给定偏移位置是否已到输入结束
bool Parser::isAtEnd(int offset) const {
    return peek(offset).type == END_OF_FILE;
}

// 检查偏移位置的 token 类型是否匹配
bool Parser::check(TokenType type, int offset) const {
    return !isAtEnd(offset) && peek(offset).type == type;
}

// 消费当前 token 并推进索引
Token Parser::consume() {
    Token token = peek();
    if (!isAtEnd()) {
        ++index;
    }
    if (token.type != END_OF_FILE) {
        emitToken(token);
        lastTokenLine = token.line;
    }
    return token;
}

// 若当前 token 符合期望类型则消费它
bool Parser::match(TokenType type) {
    if (check(type)) {
        consume();
        return true;
    }
    return false;
}

// 期望一个特定类型的 token，失败时记录语法错误
bool Parser::expect(TokenType type, ErrorType errorType) {
    if (match(type)) {
        return true;
    }
    if (errorType != ErrorType::UNDEFINED) {
        int line = currentLineForError();
        errorHandler.addError(line, errorType);
    }
    return false;
}

// 将已消费的 token 写入语法分析输出
void Parser::emitToken(const Token& token) {
    if (outputEnabled && output.is_open()) {
        output << tokenTypeToString(token.type) << " " << token.value << '\n';
    }
}

// 输出一个归约完成的非终结符标记
void Parser::emitNonTerminal(const std::string& name) {
    if (outputEnabled && output.is_open()) {
        output << name << '\n';
    }
}

// 获取当前用于报错的行号
int Parser::currentLineForError() const {
    return lastTokenLine > 0 ? lastTokenLine : peek().line;
}

// 判断 token 是否是一元运算符 + - 或 !
bool Parser::isUnaryOp(TokenType type) const {
    return type == PLUS || type == MINU || type == NOT;
}

// 在分析停滞时强制前进一个 token 以恢复
bool Parser::recoverFromStall(size_t startIndex) {
    if (index != startIndex) {
        return true;
    }
    if (isAtEnd()) {
        return false;
    }
    consume();
    return true;
}

// 判断当前位置是否开始一个函数定义
bool Parser::isFuncDefStart(int offset) const {
    Token t0 = peek(offset);
    Token t1 = peek(offset + 1);
    Token t2 = peek(offset + 2);
    if (t0.type == VOIDTK) {
        return t1.type == IDENFR && t2.type == LPARENT;
    }
    if (t0.type == INTTK) {
        if (t1.type == IDENFR && t2.type == LPARENT && t1.value != "main") {
            return true;
        }
    }
    return false;
}

// 判断当前位置是否开始一个变量或常量声明
bool Parser::isDeclStart(int offset) const {
    Token t0 = peek(offset);
    if (t0.type == CONSTTK || t0.type == STATICTK) {
        return true;
    }
    if (t0.type == INTTK) {
        Token t1 = peek(offset + 1);
        if (t1.type != IDENFR) {
            return false;
        }
        return !isFuncDefStart(offset);
    }
    return false;
}

// 判定当前语句是否为赋值语句（排除函数调用）
bool Parser::isAssignStmt() const {
    if (!check(IDENFR)) {
        return false;
    }
    size_t pos = index;
    bool seenIdent = false;
    int bracketDepth = 0;
    while (pos < tokens.size()) {
        TokenType type = tokens[pos].type;
        if (!seenIdent) {
            if (type != IDENFR) {
                return false;
            }
            seenIdent = true;
            ++pos;
            continue;
        }
        if (type == LBRACK) {
            ++bracketDepth;
        } else if (type == RBRACK) {
            if (bracketDepth == 0) {
                return false;
            }
            --bracketDepth;
        } else if (type == LPARENT && bracketDepth == 0) {
            return false;
        } else if (type == ASSIGN && bracketDepth == 0) {
            return true;
        } else if ((type == SEMICN || type == COMMA || type == RPARENT) && bracketDepth == 0) {
            return false;
        } else if (type == END_OF_FILE) {
            return false;
        }
        ++pos;
    }
    return false;
}

// 创建一个非终结符语法树节点
std::shared_ptr<ParseTreeNode> Parser::makeNonTerminal(const std::string& name) {
    return std::make_shared<ParseTreeNode>(name);
}

// 解析顶层编译单元，由声明、函数和主函数组成
std::shared_ptr<ParseTreeNode> Parser::parseCompUnit() {
    auto node = makeNonTerminal("<CompUnit>");
    while (isDeclStart()) {
        size_t startIndex = index;
        node->children.push_back(parseDecl());
        if (!recoverFromStall(startIndex)) {
            break;
        }
    }
    while (isFuncDefStart()) {
        size_t startIndex = index;
        node->children.push_back(parseFuncDef());
        if (!recoverFromStall(startIndex)) {
            break;
        }
    }
    node->children.push_back(parseMainFuncDef());
    emitNonTerminal("<CompUnit>");
    root = node;
    return node;
}

// 解析一条常量或变量声明
std::shared_ptr<ParseTreeNode> Parser::parseDecl() {
    auto node = makeNonTerminal("<Decl>");
    if (check(CONSTTK)) {
        node->children.push_back(parseConstDecl());
    } else {
        node->children.push_back(parseVarDecl());
    }
    return node;
}

// 解析 const 声明语句
std::shared_ptr<ParseTreeNode> Parser::parseConstDecl() {
    auto node = makeNonTerminal("<ConstDecl>");
    expect(CONSTTK);
    node->children.push_back(parseBType());
    node->children.push_back(parseConstDef());
    while (match(COMMA)) {
        node->children.push_back(parseConstDef());
    }
    expect(SEMICN, ErrorType::MISS_SEMICN);
    emitNonTerminal("<ConstDecl>");
    return node;
}

// 解析变量声明语句
std::shared_ptr<ParseTreeNode> Parser::parseVarDecl() {
    auto node = makeNonTerminal("<VarDecl>");
    if (match(STATICTK)) {
        // optional static already emitted via consume
    }
    node->children.push_back(parseBType());
    node->children.push_back(parseVarDef());
    while (match(COMMA)) {
        node->children.push_back(parseVarDef());
    }
    expect(SEMICN, ErrorType::MISS_SEMICN);
    emitNonTerminal("<VarDecl>");
    return node;
}

// 解析基础类型 BType（当前仅支持 int）
std::shared_ptr<ParseTreeNode> Parser::parseBType() {
    auto node = makeNonTerminal("<BType>");
    expect(INTTK);
    return node;
}

// 解析一个 const 定义条目
std::shared_ptr<ParseTreeNode> Parser::parseConstDef() {
    auto node = makeNonTerminal("<ConstDef>");
    expect(IDENFR);
    if (match(LBRACK)) {
        node->children.push_back(parseConstExp());
        expect(RBRACK, ErrorType::MISS_RBRACK);
    }
    expect(ASSIGN);
    node->children.push_back(parseConstInitVal());
    emitNonTerminal("<ConstDef>");
    return node;
}

// 解析常量初始值，可为标量或列表
std::shared_ptr<ParseTreeNode> Parser::parseConstInitVal() {
    auto node = makeNonTerminal("<ConstInitVal>");
    if (match(LBRACE)) {
        if (!check(RBRACE)) {
            node->children.push_back(parseConstExp());
            while (match(COMMA)) {
                node->children.push_back(parseConstExp());
            }
        }
        expect(RBRACE);
    } else {
        node->children.push_back(parseConstExp());
    }
    emitNonTerminal("<ConstInitVal>");
    return node;
}

// 解析单个变量定义条目
std::shared_ptr<ParseTreeNode> Parser::parseVarDef() {
    auto node = makeNonTerminal("<VarDef>");
    expect(IDENFR);
    if (match(LBRACK)) {
        node->children.push_back(parseConstExp());
        expect(RBRACK, ErrorType::MISS_RBRACK);
    }
    if (match(ASSIGN)) {
        node->children.push_back(parseInitVal());
    }
    emitNonTerminal("<VarDef>");
    return node;
}

// 解析变量初始值表达式或列表
std::shared_ptr<ParseTreeNode> Parser::parseInitVal() {
    auto node = makeNonTerminal("<InitVal>");
    if (match(LBRACE)) {
        if (!check(RBRACE)) {
            node->children.push_back(parseExp());
            while (match(COMMA)) {
                node->children.push_back(parseExp());
            }
        }
        expect(RBRACE);
    } else {
        node->children.push_back(parseExp());
    }
    emitNonTerminal("<InitVal>");
    return node;
}

// 解析普通函数定义
std::shared_ptr<ParseTreeNode> Parser::parseFuncDef() {
    auto node = makeNonTerminal("<FuncDef>");
    node->children.push_back(parseFuncType());
    expect(IDENFR);
    expect(LPARENT);
    if (!check(RPARENT)) {
        node->children.push_back(parseFuncFParams());
    }
    expect(RPARENT, ErrorType::MISS_RPARENT);
    node->children.push_back(parseBlock());
    emitNonTerminal("<FuncDef>");
    return node;
}

// 解析主函数 main 的定义
std::shared_ptr<ParseTreeNode> Parser::parseMainFuncDef() {
    auto node = makeNonTerminal("<MainFuncDef>");
    expect(INTTK);
    expect(MAINTK);
    expect(LPARENT);
    expect(RPARENT, ErrorType::MISS_RPARENT);
    node->children.push_back(parseBlock());
    emitNonTerminal("<MainFuncDef>");
    return node;
}

// 解析函数返回类型
std::shared_ptr<ParseTreeNode> Parser::parseFuncType() {
    auto node = makeNonTerminal("<FuncType>");
    if (check(VOIDTK) || check(INTTK)) {
        consume();
    } else {
        expect(INTTK);
    }
    emitNonTerminal("<FuncType>");
    return node;
}

// 解析函数形参列表
std::shared_ptr<ParseTreeNode> Parser::parseFuncFParams() {
    auto node = makeNonTerminal("<FuncFParams>");
    node->children.push_back(parseFuncFParam());
    while (match(COMMA)) {
        node->children.push_back(parseFuncFParam());
    }
    emitNonTerminal("<FuncFParams>");
    return node;
}

// 解析单个函数形参
std::shared_ptr<ParseTreeNode> Parser::parseFuncFParam() {
    auto node = makeNonTerminal("<FuncFParam>");
    node->children.push_back(parseBType());
    expect(IDENFR);
    if (match(LBRACK)) {
        expect(RBRACK, ErrorType::MISS_RBRACK);
    }
    emitNonTerminal("<FuncFParam>");
    return node;
}

// 解析语句块及其内部条目
std::shared_ptr<ParseTreeNode> Parser::parseBlock() {
    auto node = makeNonTerminal("<Block>");
    expect(LBRACE);
    while (!check(RBRACE) && !isAtEnd()) {
        size_t startIndex = index;
        node->children.push_back(parseBlockItem());
        if (!recoverFromStall(startIndex)) {
            break;
        }
    }
    expect(RBRACE);
    emitNonTerminal("<Block>");
    return node;
}

// 解析语句块项，可能是声明或语句
std::shared_ptr<ParseTreeNode> Parser::parseBlockItem() {
    if (isDeclStart()) {
        return parseDecl();
    }
    return parseStmt();
}

// 解析各类语句结构
std::shared_ptr<ParseTreeNode> Parser::parseStmt() {
    auto node = makeNonTerminal("<Stmt>");
    if (check(LBRACE)) {
        node->children.push_back(parseBlock());
    } else if (check(IFTK)) {
        consume();
        expect(LPARENT);
        node->children.push_back(parseCond());
        expect(RPARENT, ErrorType::MISS_RPARENT);
        node->children.push_back(parseStmt());
        if (match(ELSETK)) {
            node->children.push_back(parseStmt());
        }
    } else if (check(FORTK)) {
        consume();
        expect(LPARENT);
        if (!check(SEMICN)) {
            node->children.push_back(parseForStmt());
        }
        expect(SEMICN, ErrorType::MISS_SEMICN);
        if (!check(SEMICN)) {
            node->children.push_back(parseCond());
        }
        expect(SEMICN, ErrorType::MISS_SEMICN);
        if (!check(RPARENT)) {
            node->children.push_back(parseForStmt());
        }
        expect(RPARENT, ErrorType::MISS_RPARENT);
        ++loopDepth;
        node->children.push_back(parseStmt());
        --loopDepth;
    } else if (check(BREAKTK)) {
        consume();
        expect(SEMICN, ErrorType::MISS_SEMICN);
    } else if (check(CONTINUETK)) {
        consume();
        expect(SEMICN, ErrorType::MISS_SEMICN);
    } else if (check(RETURNTK)) {
        consume();
        if (!check(SEMICN)) {
            node->children.push_back(parseExp());
        }
        expect(SEMICN, ErrorType::MISS_SEMICN);
    } else if (check(PRINTFTK)) {
        consume();
        expect(LPARENT);
        expect(STRCON);
        while (match(COMMA)) {
            node->children.push_back(parseExp());
        }
        expect(RPARENT, ErrorType::MISS_RPARENT);
        expect(SEMICN, ErrorType::MISS_SEMICN);
    } else if (check(SEMICN)) {
        consume();
    } else if (isAssignStmt()) {
        node->children.push_back(parseLVal());
        expect(ASSIGN);
        node->children.push_back(parseExp());
        expect(SEMICN, ErrorType::MISS_SEMICN);
    } else {
        if (!check(SEMICN)) {
            node->children.push_back(parseExp());
        }
        expect(SEMICN, ErrorType::MISS_SEMICN);
    }
    emitNonTerminal("<Stmt>");
    return node;
}

// 解析 for 循环中的初始化或步进子句
std::shared_ptr<ParseTreeNode> Parser::parseForStmt() {
    auto node = makeNonTerminal("<ForStmt>");
    node->children.push_back(parseLVal());
    expect(ASSIGN);
    node->children.push_back(parseExp());
    while (match(COMMA)) {
        node->children.push_back(parseLVal());
        expect(ASSIGN);
        node->children.push_back(parseExp());
    }
    emitNonTerminal("<ForStmt>");
    return node;
}

// 解析左值表达式，支持数组下标
std::shared_ptr<ParseTreeNode> Parser::parseLVal() {
    auto node = makeNonTerminal("<LVal>");
    expect(IDENFR);
    if (match(LBRACK)) {
        node->children.push_back(parseExp());
        expect(RBRACK, ErrorType::MISS_RBRACK);
    }
    emitNonTerminal("<LVal>");
    return node;
}

// 解析基本表达式（括号、左值或常量）
std::shared_ptr<ParseTreeNode> Parser::parsePrimaryExp() {
    auto node = makeNonTerminal("<PrimaryExp>");
    if (match(LPARENT)) {
        node->children.push_back(parseExp());
        expect(RPARENT, ErrorType::MISS_RPARENT);
    } else if (check(IDENFR)) {
        node->children.push_back(parseLVal());
    } else {
        node->children.push_back(parseNumber());
    }
    emitNonTerminal("<PrimaryExp>");
    return node;
}

// 解析纯数值常量
std::shared_ptr<ParseTreeNode> Parser::parseNumber() {
    auto node = makeNonTerminal("<Number>");
    expect(INTCON);
    emitNonTerminal("<Number>");
    return node;
}

// 解析一元表达式，涵盖函数调用与单目运算
std::shared_ptr<ParseTreeNode> Parser::parseUnaryExp() {
    auto node = makeNonTerminal("<UnaryExp>");
    if (check(IDENFR) && peek(1).type == LPARENT) {
        expect(IDENFR);
        expect(LPARENT);
        if (!check(RPARENT)) {
            node->children.push_back(parseFuncRParams());
        }
        expect(RPARENT, ErrorType::MISS_RPARENT);
    } else if (isUnaryOp(peek().type)) {
        node->children.push_back(parseUnaryOp());
        node->children.push_back(parseUnaryExp());
    } else {
        node->children.push_back(parsePrimaryExp());
    }
    emitNonTerminal("<UnaryExp>");
    return node;
}

// 解析并消费一个一元运算符
std::shared_ptr<ParseTreeNode> Parser::parseUnaryOp() {
    auto node = makeNonTerminal("<UnaryOp>");
    if (isUnaryOp(peek().type)) {
        consume();
    } else {
        consume();
    }
    emitNonTerminal("<UnaryOp>");
    return node;
}

// 解析乘除模表达式
std::shared_ptr<ParseTreeNode> Parser::parseMulExp() {
    auto node = makeNonTerminal("<MulExp>");
    node->children.push_back(parseUnaryExp());
    emitNonTerminal("<MulExp>");
    while (check(MULT) || check(DIV) || check(MOD)) {
        consume();
        node->children.push_back(parseUnaryExp());
        emitNonTerminal("<MulExp>");
    }
    return node;
}

// 解析加减表达式
std::shared_ptr<ParseTreeNode> Parser::parseAddExp() {
    auto node = makeNonTerminal("<AddExp>");
    node->children.push_back(parseMulExp());
    emitNonTerminal("<AddExp>");
    while (check(PLUS) || check(MINU)) {
        consume();
        node->children.push_back(parseMulExp());
        emitNonTerminal("<AddExp>");
    }
    return node;
}

// 解析关系运算表达式
std::shared_ptr<ParseTreeNode> Parser::parseRelExp() {
    auto node = makeNonTerminal("<RelExp>");
    node->children.push_back(parseAddExp());
    emitNonTerminal("<RelExp>");
    while (check(LSS) || check(LEQ) || check(GRE) || check(GEQ)) {
        consume();
        node->children.push_back(parseAddExp());
        emitNonTerminal("<RelExp>");
    }
    return node;
}

// 解析相等性比较表达式
std::shared_ptr<ParseTreeNode> Parser::parseEqExp() {
    auto node = makeNonTerminal("<EqExp>");
    node->children.push_back(parseRelExp());
    emitNonTerminal("<EqExp>");
    while (check(EQL) || check(NEQ)) {
        consume();
        node->children.push_back(parseRelExp());
        emitNonTerminal("<EqExp>");
    }
    return node;
}

// 解析逻辑与表达式
std::shared_ptr<ParseTreeNode> Parser::parseLAndExp() {
    auto node = makeNonTerminal("<LAndExp>");
    node->children.push_back(parseEqExp());
    emitNonTerminal("<LAndExp>");
    while (check(AND)) {
        consume();
        node->children.push_back(parseEqExp());
        emitNonTerminal("<LAndExp>");
    }
    return node;
}

// 解析逻辑或表达式
std::shared_ptr<ParseTreeNode> Parser::parseLOrExp() {
    auto node = makeNonTerminal("<LOrExp>");
    node->children.push_back(parseLAndExp());
    emitNonTerminal("<LOrExp>");
    while (check(OR)) {
        consume();
        node->children.push_back(parseLAndExp());
        emitNonTerminal("<LOrExp>");
    }
    return node;
}

// 解析通用表达式入口（AddExp）
std::shared_ptr<ParseTreeNode> Parser::parseExp() {
    auto node = makeNonTerminal("<Exp>");
    node->children.push_back(parseAddExp());
    emitNonTerminal("<Exp>");
    return node;
}

// 解析条件表达式（逻辑或）
std::shared_ptr<ParseTreeNode> Parser::parseCond() {
    auto node = makeNonTerminal("<Cond>");
    node->children.push_back(parseLOrExp());
    emitNonTerminal("<Cond>");
    return node;
}

// 解析常量表达式（AddExp）
std::shared_ptr<ParseTreeNode> Parser::parseConstExp() {
    auto node = makeNonTerminal("<ConstExp>");
    node->children.push_back(parseAddExp());
    emitNonTerminal("<ConstExp>");
    return node;
}

// 解析函数实参列表
std::shared_ptr<ParseTreeNode> Parser::parseFuncRParams() {
    auto node = makeNonTerminal("<FuncRParams>");
    node->children.push_back(parseExp());
    while (match(COMMA)) {
        node->children.push_back(parseExp());
    }
    emitNonTerminal("<FuncRParams>");
    return node;
}

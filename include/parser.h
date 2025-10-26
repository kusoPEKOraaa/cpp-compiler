#ifndef PARSER_H
#define PARSER_H

#include "token.h"      
#include "error.h"       
#include <vector>        // 用于存储token流和语法树节点的子节点
#include <memory>        // 用于智能指针管理语法树节点的生命周期
#include <fstream>       
#include <string>        

// 语法树节点结构体，用于构建抽象语法树(AST)
struct ParseTreeNode {
    std::string name;                                  // 节点名称（非终结符名称或终结符类型）
    bool isTerminal;                                   // 标记是否为终结符节点
    Token token;                                       // 若为终结符，存储对应token
    std::vector<std::shared_ptr<ParseTreeNode>> children;  // 子节点列表（用于非终结符）

    // 构造函数：用于创建非终结符节点
    explicit ParseTreeNode(const std::string& nodeName)
        : name(nodeName), isTerminal(false), token() {}

    // 构造函数：用于创建终结符节点
    explicit ParseTreeNode(const Token& t)
        : name(tokenTypeToString(t.type)), isTerminal(true), token(t) {}
};

// 解析器类，负责将token流解析为抽象语法树
class Parser {
public:
    // 构造函数
    // 参数：
    //   tokenStream - 词法分析得到的token流
    //   errorHandler - 错误处理器，用于报告解析过程中的错误
    //   outputFilename - 输出文件名称，用于保存解析过程或结果
    //   enableOutput - 是否启用输出功能
    Parser(const std::vector<Token>& tokenStream,
           ErrorHandler& errorHandler,
           const std::string& outputFilename,
           bool enableOutput = true);

    // 执行解析过程，构建抽象语法树
    void parse();

    // 获取解析得到的抽象语法树的根节点
    std::shared_ptr<ParseTreeNode> getAST() const;

private:
    std::vector<Token> tokens;                  // 存储token流
    size_t index;                               // 当前处理的token索引
    ErrorHandler& errorHandler;                 // 错误处理器引用
    std::ofstream output;                       // 输出文件流
    bool outputEnabled;                         // 是否启用输出的标志
    int lastTokenLine;                          // 最后一个token的行号，用于错误报告
    int loopDepth;                              // 循环嵌套深度，可能用于语法检查
    std::shared_ptr<ParseTreeNode> root;        // 抽象语法树的根节点

    // 查看指定偏移量（不移动当前索引）
    // 参数：offset - 相对于当前索引的偏移量，默认为0（查看当前token）
    Token peek(int offset = 0) const;

    // 检查指定偏移量位置是否已到达token流末尾
    bool isAtEnd(int offset = 0) const;

    // 检查指定偏移量的token是否为目标类型
    bool check(TokenType type, int offset = 0) const;

    // 消耗当前token（移动索引到下一个token）并返回该token
    Token consume();

    // 若当前token是目标类型，则消耗它并返回true；否则返回false
    bool match(TokenType type);

    // 期望当前token是目标类型，若不是则报告错误
    // 参数：type - 期望的token类型；errorType - 错误类型，默认为未定义
    bool expect(TokenType type, ErrorType errorType = ErrorType::UNDEFINED);

    // 输出终结符token信息（可能用于调试或生成中间结果）
    void emitToken(const Token& token);

    // 输出非终结符节点信息（可能用于调试或生成中间结果）
    void emitNonTerminal(const std::string& name);

    // 获取当前用于错误报告的行号
    int currentLineForError() const;

    // 检查指定偏移量的token是否是声明的开始
    bool isDeclStart(int offset = 0) const;

    // 检查指定偏移量的token是否是函数定义的开始
    bool isFuncDefStart(int offset = 0) const;

    // 检查当前位置是否是赋值语句
    bool isAssignStmt() const;

    // 检查token类型是否是一元运算符
    bool isUnaryOp(TokenType type) const;

    // 从解析停滞状态恢复（错误恢复机制）
    // 参数：startIndex - 开始恢复的索引位置
    bool recoverFromStall(size_t startIndex);

    // 创建一个非终结符节点
    std::shared_ptr<ParseTreeNode> makeNonTerminal(const std::string& name);

    // 解析函数，对应语法规则中的各个非终结符

    std::shared_ptr<ParseTreeNode> parseCompUnit();      // 解析编译单元（程序入口）
    std::shared_ptr<ParseTreeNode> parseDecl();          // 解析声明
    std::shared_ptr<ParseTreeNode> parseConstDecl();     // 解析常量声明
    std::shared_ptr<ParseTreeNode> parseVarDecl();       // 解析变量声明
    std::shared_ptr<ParseTreeNode> parseBType();         // 解析基本类型
    std::shared_ptr<ParseTreeNode> parseConstDef();      // 解析常量定义
    std::shared_ptr<ParseTreeNode> parseConstInitVal();  // 解析常量初始值
    std::shared_ptr<ParseTreeNode> parseVarDef();        // 解析变量定义
    std::shared_ptr<ParseTreeNode> parseInitVal();       // 解析变量初始值
    std::shared_ptr<ParseTreeNode> parseFuncDef();       // 解析函数定义
    std::shared_ptr<ParseTreeNode> parseMainFuncDef();   // 解析主函数定义
    std::shared_ptr<ParseTreeNode> parseFuncType();      // 解析函数类型
    std::shared_ptr<ParseTreeNode> parseFuncFParams();   // 解析函数形参列表
    std::shared_ptr<ParseTreeNode> parseFuncFParam();    // 解析函数形参
    std::shared_ptr<ParseTreeNode> parseBlock();         // 解析语句块
    std::shared_ptr<ParseTreeNode> parseBlockItem();     // 解析语句块项
    std::shared_ptr<ParseTreeNode> parseStmt();          // 解析语句
    std::shared_ptr<ParseTreeNode> parseForStmt();       // 解析for循环语句
    std::shared_ptr<ParseTreeNode> parseLVal();          // 解析左值表达式
    std::shared_ptr<ParseTreeNode> parsePrimaryExp();    // 解析基本表达式
    std::shared_ptr<ParseTreeNode> parseNumber();        // 解析数字
    std::shared_ptr<ParseTreeNode> parseUnaryExp();      // 解析一元表达式
    std::shared_ptr<ParseTreeNode> parseUnaryOp();       // 解析一元运算符
    std::shared_ptr<ParseTreeNode> parseMulExp();        // 解析乘法表达式
    std::shared_ptr<ParseTreeNode> parseAddExp();        // 解析加法表达式
    std::shared_ptr<ParseTreeNode> parseRelExp();        // 解析关系表达式
    std::shared_ptr<ParseTreeNode> parseEqExp();         // 解析相等表达式
    std::shared_ptr<ParseTreeNode> parseLAndExp();       // 解析逻辑与表达式
    std::shared_ptr<ParseTreeNode> parseLOrExp();        // 解析逻辑或表达式
    std::shared_ptr<ParseTreeNode> parseExp();           // 解析表达式
    std::shared_ptr<ParseTreeNode> parseCond();          // 解析条件表达式
    std::shared_ptr<ParseTreeNode> parseConstExp();      // 解析常量表达式
    std::shared_ptr<ParseTreeNode> parseFuncRParams();   // 解析函数实参列表
};

#endif // PARSER_H
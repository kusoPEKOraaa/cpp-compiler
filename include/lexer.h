#ifndef LEXER_H
#define LEXER_H

#include "token.h"
#include "error.h"
#include <string>
#include <fstream>
#include <unordered_map>
#include <vector>

class Lexer {
private:
    std::ifstream inputFile;
    std::ofstream outputFile;
    std::string currentLine;
    int currentPos;
    int currentLineNum;
    char currentChar;
    ErrorHandler& errorHandler; // 注入的错误处理器
    std::vector<Token> tokens;
    
    // 关键字映射表
    std::unordered_map<std::string, TokenType> keywords;
    
    // 初始化关键字表
    void initKeywords();
    
    // 读取下一个字符
    void nextChar();
    
    // 跳过空白字符
    void skipWhitespace();
    
    // 跳过注释
    void skipComment();
    
    // 读取标识符或关键字
    Token readIdentifier();
    
    // 读取整数常量
    Token readInteger();
    
    // 读取字符串常量
    Token readString();
    
    // 读取运算符和分隔符
    Token readOperator();
    
    // 检查是否为字母或下划线
    bool isAlpha(char c);
    
    // 检查是否为数字
    bool isDigit(char c);
    
    // 检查是否为字母、数字或下划线
    bool isAlphaNumeric(char c);
    
public:
    Lexer(const std::string& inputFilename, const std::string& outputFilename, ErrorHandler& errorHandler);
    ~Lexer();
    
    // 获取下一个Token
    Token getNextToken();
    
    // 词法分析主函数
    void analyze();

    // 扫描并缓存所有Token，可选择是否写出
    void scanTokens(bool writeOutput);

    // 获取缓存的Token序列
    const std::vector<Token>& getTokens() const;
    
    // 检查是否有错误
    bool hasErrors() const;
    
    // 输出错误（保留便捷接口，内部委托给 ErrorHandler）
    void outputErrors(const std::string& filename);
};

#endif // LEXER_H

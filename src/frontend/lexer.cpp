#include "../../include/lexer.h"
#include <iostream>
#include <cctype>

Lexer::Lexer(const std::string& inputFilename, const std::string& outputFilename, ErrorHandler& errHandler)
    : currentPos(0), currentLineNum(0), currentChar('\0'), errorHandler(errHandler) {
    
    inputFile.open(inputFilename);
    if (!inputFile.is_open()) {
        std::cerr << "无法打开输入文件: " << inputFilename << std::endl;
        return;
    }
    
    if (!outputFilename.empty()) {
        outputFile.open(outputFilename);
        if (!outputFile.is_open()) {
            std::cerr << "无法打开输出文件: " << outputFilename << std::endl;
            return;
        }
    }
    
    initKeywords();
    
    // 读取第一行
    if (std::getline(inputFile, currentLine)) {
        currentLineNum = 1;
        currentPos = -1; // 初始化为-1，这样nextChar()会将其设为0
        nextChar();
    } else {
        currentChar = '\0';
    }
}

Lexer::~Lexer() {
    if (inputFile.is_open()) {
        inputFile.close();
    }
    if (outputFile.is_open()) {
        outputFile.close();
    }
}

void Lexer::initKeywords() {
    keywords["const"] = CONSTTK;
    keywords["int"] = INTTK;
    keywords["static"] = STATICTK;
    keywords["break"] = BREAKTK;
    keywords["continue"] = CONTINUETK;
    keywords["if"] = IFTK;
    keywords["else"] = ELSETK;
    keywords["for"] = FORTK;
    keywords["return"] = RETURNTK;
    keywords["void"] = VOIDTK;
    keywords["main"] = MAINTK;
    keywords["printf"] = PRINTFTK;
}

void Lexer::nextChar() {
    currentPos++;
    if (currentPos < static_cast<int>(currentLine.length())) {
        currentChar = currentLine[currentPos];
    } else {
        // 读取下一行
        if (std::getline(inputFile, currentLine)) {
            currentLineNum++;
            currentPos = -1; // 重置位置
            nextChar(); // 递归调用nextChar来处理新行
        } else {
            currentChar = '\0'; // 文件结束
        }
    }
}

void Lexer::skipWhitespace() {
    while (currentChar != '\0' && std::isspace(currentChar)) {
        nextChar();
    }
}

//设置在判断操作符之前，避免与除号 "/" 混淆
void Lexer::skipComment() {
    if (currentChar == '/' && currentPos + 1 < static_cast<int>(currentLine.length()) && 
        currentLine[currentPos + 1] == '/') {
        // 单行注释，跳过到行尾
        currentPos = currentLine.length();
        nextChar();
    } else if (currentChar == '/' && currentPos + 1 < static_cast<int>(currentLine.length()) && 
               currentLine[currentPos + 1] == '*') {
        // 多行注释
        nextChar(); // 跳过 '/'
        nextChar(); // 跳过 '*'
        
        while (currentChar != '\0') {
            if (currentChar == '*' && currentPos + 1 < static_cast<int>(currentLine.length()) && 
                currentLine[currentPos + 1] == '/') {
                nextChar(); // 跳过 '*'
                nextChar(); // 跳过 '/'
                break;
            }
            nextChar();
        }
    }
}

Token Lexer::readIdentifier() {
    std::string value;
    int line = currentLineNum;
    
    while (currentChar != '\0' && isAlphaNumeric(currentChar)) {
        value += currentChar;
        nextChar();
    }
    
    // 检查是否为关键字
    auto it = keywords.find(value);
    if (it != keywords.end()) {
        return Token(it->second, value, line);
    } else {
        return Token(IDENFR, value, line);
    }
}

Token Lexer::readInteger() {
    std::string value;
    int line = currentLineNum;
    
    while (currentChar != '\0' && isDigit(currentChar)) {
        value += currentChar;
        nextChar();
    }
    
    return Token(INTCON, value, line);
}

Token Lexer::readString() {
    std::string value;
    int line = currentLineNum;
    
    nextChar(); // 跳过开始的引号
    
    while (currentChar != '\0' && currentChar != '"') {
        if (currentChar == '\\') {
            nextChar();
            if (currentChar != '\0') {
                value += '\\';
                value += currentChar;
                nextChar();
            }
        } else {
            value += currentChar;
            nextChar();
        }
    }
    
    if (currentChar == '"') {
        nextChar(); // 跳过结束的引号
        return Token(STRCON, "\"" + value + "\"", line);
    } else {
        // 字符串未正确结束，报告错误
        errorHandler.addError(line, ErrorType::ILLEGAL_SYMBOL);
        return Token(STRCON, "\"" + value, line);
    }
}

Token Lexer::readOperator() {
    int line = currentLineNum;
    char first = currentChar;
    nextChar();
    
    switch (first) {
        case '!':
            if (currentChar == '=') {
                nextChar();
                return Token(NEQ, "!=", line);
            }
            return Token(NOT, "!", line);
            
        case '&':
            if (currentChar == '&') {
                nextChar();
                return Token(AND, "&&", line);
            }
            // 单独的 & 是词法错误
            errorHandler.addError(line, ErrorType::ILLEGAL_SYMBOL);
            return Token(AND, "&", line);
            
        case '|':
            if (currentChar == '|') {
                nextChar();
                return Token(OR, "||", line);
            }
            // 单独的 | 是词法错误
            errorHandler.addError(line, ErrorType::ILLEGAL_SYMBOL);
            return Token(OR, "|", line);

        case '+':
            return Token(PLUS, "+", line);
            
        case '-':
            return Token(MINU, "-", line);
            
        case '*':
            return Token(MULT, "*", line);
            
        case '/':
            return Token(DIV, "/", line);
            
        case '%':
            return Token(MOD, "%", line);
            
        case '<':
            if (currentChar == '=') {
                nextChar();
                return Token(LEQ, "<=", line);
            }
            return Token(LSS, "<", line);
            
        case '>':
            if (currentChar == '=') {
                nextChar();
                return Token(GEQ, ">=", line);
            }
            return Token(GRE, ">", line);
            
        case '=':
            if (currentChar == '=') {
                nextChar();
                return Token(EQL, "==", line);
            }
            return Token(ASSIGN, "=", line);
            
        case ';':
            return Token(SEMICN, ";", line);
            
        case ',':
            return Token(COMMA, ",", line);
            
        case '(':
            return Token(LPARENT, "(", line);
            
        case ')':
            return Token(RPARENT, ")", line);
            
        case '[':
            return Token(LBRACK, "[", line);
            
        case ']':
            return Token(RBRACK, "]", line);
            
        case '{':
            return Token(LBRACE, "{", line);
            
        case '}':
            return Token(RBRACE, "}", line);
            
        default:
            // 非法字符
            errorHandler.addError(line, ErrorType::ILLEGAL_SYMBOL);
            return Token(END_OF_FILE, std::string(1, first), line);
    }
}

bool Lexer::isAlpha(char c) {
    return std::isalpha(c) || c == '_';
}

bool Lexer::isDigit(char c) {
    return std::isdigit(c);
}

bool Lexer::isAlphaNumeric(char c) {
    return isAlpha(c) || isDigit(c);
}

Token Lexer::getNextToken() {
    while (currentChar != '\0') {
        // 跳过空白字符
        if (std::isspace(currentChar)) {
            skipWhitespace();
            continue;
        }
        
        // 跳过注释
        if (currentChar == '/' && currentPos + 1 < static_cast<int>(currentLine.length()) && 
            (currentLine[currentPos + 1] == '/' || currentLine[currentPos + 1] == '*')) {
            skipComment();
            continue;
        }
        
        // 识别标识符或关键字
        if (isAlpha(currentChar)) {
            return readIdentifier();
        }
        
        // 识别整数常量
        if (isDigit(currentChar)) {
            return readInteger();
        }
        
        // 识别字符串常量
        if (currentChar == '"') {
            return readString();
        }
        
        // 识别运算符和分隔符
        return readOperator();
    }
    
    return Token(END_OF_FILE, "", currentLineNum);
}

void Lexer::scanTokens(bool writeOutput) {
    tokens.clear();
    Token token;
    while (true) {
        token = getNextToken();
        if (token.type == END_OF_FILE) {
            if (!token.value.empty()) {
                // 非法符号已记录错误，继续扫描
                continue;
            }
            break;
        }
        tokens.push_back(token);
        if (writeOutput && outputFile.is_open()) {
            outputFile << tokenTypeToString(token.type) << " " << token.value << std::endl;
        }
    }
}

void Lexer::analyze() {
    scanTokens(true);
}

const std::vector<Token>& Lexer::getTokens() const {
    return tokens;
}

bool Lexer::hasErrors() const {
    return errorHandler.hasErrors();
}

void Lexer::outputErrors(const std::string& filename) {
    errorHandler.outputErrors(filename);
}

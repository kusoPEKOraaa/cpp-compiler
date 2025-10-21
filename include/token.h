#ifndef TOKEN_H
#define TOKEN_H

#include <string>

// Token类型枚举
enum TokenType {
    // 标识符和常量
    IDENFR,     // 标识符
    INTCON,     // 整数常量
    STRCON,     // 字符串常量
    
    // 关键字
    CONSTTK,    // const
    INTTK,      // int
    STATICTK,   // static
    BREAKTK,    // break
    CONTINUETK, // continue
    IFTK,       // if
    ELSETK,     // else
    FORTK,      // for
    RETURNTK,   // return
    VOIDTK,     // void
    MAINTK,     // main
    PRINTFTK,   // printf
    
    // 运算符
    NOT,        // !
    AND,        // &&
    OR,         // ||
    PLUS,       // +
    MINU,       // -
    MULT,       // *
    DIV,        // /
    MOD,        // %
    LSS,        // <
    LEQ,        // <=
    GRE,        // >
    GEQ,        // >=
    EQL,        // ==
    NEQ,        // !=
    ASSIGN,     // =
    
    // 分隔符
    SEMICN,     // ;
    COMMA,      // ,
    LPARENT,    // (
    RPARENT,    // )
    LBRACK,     // [
    RBRACK,     // ]
    LBRACE,     // {
    RBRACE,     // }
    
    // 特殊
    END_OF_FILE // 文件结束
};

// Token结构体
struct Token {
    TokenType type;
    std::string value;
    int line;
    
    Token(TokenType t = END_OF_FILE, const std::string& v = "", int l = 0) 
        : type(t), value(v), line(l) {}
};

inline const char* tokenTypeToString(TokenType type) {
    switch (type) {
        case IDENFR: return "IDENFR";
        case INTCON: return "INTCON";
        case STRCON: return "STRCON";
        case CONSTTK: return "CONSTTK";
        case INTTK: return "INTTK";
        case STATICTK: return "STATICTK";
        case BREAKTK: return "BREAKTK";
        case CONTINUETK: return "CONTINUETK";
        case IFTK: return "IFTK";
        case ELSETK: return "ELSETK";
        case FORTK: return "FORTK";
        case RETURNTK: return "RETURNTK";
        case VOIDTK: return "VOIDTK";
        case MAINTK: return "MAINTK";
        case PRINTFTK: return "PRINTFTK";
        case NOT: return "NOT";
        case AND: return "AND";
        case OR: return "OR";
        case PLUS: return "PLUS";
        case MINU: return "MINU";
        case MULT: return "MULT";
        case DIV: return "DIV";
        case MOD: return "MOD";
        case LSS: return "LSS";
        case LEQ: return "LEQ";
        case GRE: return "GRE";
        case GEQ: return "GEQ";
        case EQL: return "EQL";
        case NEQ: return "NEQ";
        case ASSIGN: return "ASSIGN";
        case SEMICN: return "SEMICN";
        case COMMA: return "COMMA";
        case LPARENT: return "LPARENT";
        case RPARENT: return "RPARENT";
        case LBRACK: return "LBRACK";
        case RBRACK: return "RBRACK";
        case LBRACE: return "LBRACE";
        case RBRACE: return "RBRACE";
        case END_OF_FILE: return "EOF";
        default: return "UNKNOWN";
    }
}

#endif // TOKEN_H

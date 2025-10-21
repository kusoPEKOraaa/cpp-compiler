#ifndef ERROR_TYPE_H
#define ERROR_TYPE_H

#include <string>

// 错误类型（参考提供的枚举，统一编码为 a–m 与 "undefined"）
enum class ErrorType {
    ILLEGAL_SYMBOL,                    // a
    NAME_REDEFINE,                     // b
    NAME_UNDEFINED,                    // c
    FUNC_PARAM_NUM_NOT_MATCH,          // d
    FUNC_PARAM_TYPE_NOT_MATCH,         // e
    RETURN_NOT_MATCH,                  // f
    MISS_RETURN,                       // g
    CHANGE_CONST_VALUE,                // h
    MISS_SEMICN,                       // i
    MISS_RPARENT,                      // j
    MISS_RBRACK,                       // k
    PRINTF_NOT_MATCH,                  // l
    BREAK_OR_CONTINUE_IN_NOT_LOOP,     // m
    UNDEFINED                          // "undefined"
};

inline const char* to_code_string(ErrorType t) {
    switch (t) {
        case ErrorType::ILLEGAL_SYMBOL: return "a";
        case ErrorType::NAME_REDEFINE: return "b";
        case ErrorType::NAME_UNDEFINED: return "c";
        case ErrorType::FUNC_PARAM_NUM_NOT_MATCH: return "d";
        case ErrorType::FUNC_PARAM_TYPE_NOT_MATCH: return "e";
        case ErrorType::RETURN_NOT_MATCH: return "f";
        case ErrorType::MISS_RETURN: return "g";
        case ErrorType::CHANGE_CONST_VALUE: return "h";
        case ErrorType::MISS_SEMICN: return "i";
        case ErrorType::MISS_RPARENT: return "j";
        case ErrorType::MISS_RBRACK: return "k";
        case ErrorType::PRINTF_NOT_MATCH: return "l";
        case ErrorType::BREAK_OR_CONTINUE_IN_NOT_LOOP: return "m";
        case ErrorType::UNDEFINED: return "undefined";
        default: return "undefined";
    }
}

inline char to_code(ErrorType t) {
    const char* s = to_code_string(t);
    return s[0]; // 对 "undefined" 返回 'u'
}

inline const char* to_message(ErrorType t) {
    switch (t) {
        case ErrorType::ILLEGAL_SYMBOL: return "非法符号";
        case ErrorType::NAME_REDEFINE: return "标识符重定义";
        case ErrorType::NAME_UNDEFINED: return "标识符未定义";
        case ErrorType::FUNC_PARAM_NUM_NOT_MATCH: return "函数参数个数不匹配";
        case ErrorType::FUNC_PARAM_TYPE_NOT_MATCH: return "函数参数类型不匹配";
        case ErrorType::RETURN_NOT_MATCH: return "返回值类型不匹配";
        case ErrorType::MISS_RETURN: return "缺少返回语句";
        case ErrorType::CHANGE_CONST_VALUE: return "修改 const 值";
        case ErrorType::MISS_SEMICN: return "缺少分号";
        case ErrorType::MISS_RPARENT: return "缺少右括号";
        case ErrorType::MISS_RBRACK: return "缺少右中括号";
        case ErrorType::PRINTF_NOT_MATCH: return "printf 格式不匹配";
        case ErrorType::BREAK_OR_CONTINUE_IN_NOT_LOOP: return "非循环内的 break/continue";
        case ErrorType::UNDEFINED: return "未知错误";
        default: return "未知错误";
    }
}

#endif // ERROR_TYPE_H
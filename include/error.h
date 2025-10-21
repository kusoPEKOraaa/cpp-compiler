#ifndef ERROR_H
#define ERROR_H

#include "errorType.h"
#include <vector>
#include <string>

struct ErrorEntry {
    int line;
    ErrorType type;
    std::string info; // 可选的补充信息
};

class ErrorHandler {
private:
    std::vector<ErrorEntry> errors;
    
public:
    // 添加错误（独立记录）
    void addError(int line, ErrorType type, const std::string& info = "");

    // 获取所有错误
    const std::vector<ErrorEntry>& getErrors() const;
    
    // 清空错误
    void clear();
    
    // 是否有错误
    bool hasErrors() const;
    
    // 独立输出错误到文件
    void outputErrors(const std::string& filename);
};

#endif // ERROR_H

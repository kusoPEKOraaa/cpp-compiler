#include "../../include/error.h"        
#include "../../include/errorType.h"     

#include <fstream>     
#include <algorithm>   

// 向错误列表添加一条错误记录
// 参数：line-错误所在行号；
   //   type-错误类型；
   //   info-错误附加信息
void ErrorHandler::addError(int line, ErrorType type, const std::string& info) {
    // 避免重复记录相同行号与类型的错误
    auto duplicate = std::find_if(errors.begin(), errors.end(), [&](const ErrorEntry& entry) {
        return entry.line == line && entry.type == type && entry.info == info;
    });
    if (duplicate != errors.end()) {
        return;
    }
    errors.push_back(ErrorEntry{line, type, info});
}

// 获取所有错误记录的常量引用（只读）
// 返回值：包含所有ErrorEntry的vector容器常量引用
const std::vector<ErrorEntry>& ErrorHandler::getErrors() const {
    return errors;
}

// 清空所有错误记录
void ErrorHandler::clear() {
    errors.clear();
}

// 检查是否存在错误记录
// 返回值：如果有错误则返回true，否则返回false
bool ErrorHandler::hasErrors() const {
    return !errors.empty();
}

// 将错误记录输出到指定文件
// 参数：filename-输出文件的路径
void ErrorHandler::outputErrors(const std::string& filename) {
    // 打开文件输出流
    std::ofstream file(filename);
    // 如果文件打开失败则直接返回
    if (!file.is_open()) {
        return;
    }
    
    // 复制错误列表用于排序（避免修改原始错误顺序）
    std::vector<ErrorEntry> sortedErrors = errors;
    // 按行号升序排序，行号相同时按错误类型编码升序排序，保证输出顺序稳定
    std::sort(sortedErrors.begin(), sortedErrors.end(), [](const ErrorEntry& a, const ErrorEntry& b){
        if (a.line != b.line) return a.line < b.line;  // 优先按行号排序
        return to_code(a.type) < to_code(b.type);     // 行号相同则按错误类型编码排序
    });
    
    // 遍历排序后的错误列表，将每条错误信息写入文件
    for (const auto& e : sortedErrors) {
        // 写入行号和错误类型字符串表示
        file << e.line << " " << to_code_string(e.type);
        // 如果有附加信息，则一并写入
        if (!e.info.empty()) {
            file << " " << e.info;
        }
        // 每条错误占一行
        file << std::endl;
    }
    
    // 关闭文件流
    file.close();
}
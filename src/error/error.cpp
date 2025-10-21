#include "../../include/error.h"
#include "../../include/errorType.h"
#include <fstream>
#include <algorithm>

void ErrorHandler::addError(int line, ErrorType type, const std::string& info) {
    errors.push_back(ErrorEntry{line, type, info});
}

const std::vector<ErrorEntry>& ErrorHandler::getErrors() const {
    return errors;
}

void ErrorHandler::clear() {
    errors.clear();
}

bool ErrorHandler::hasErrors() const {
    return !errors.empty();
}

void ErrorHandler::outputErrors(const std::string& filename) {
    std::ofstream file(filename);
    if (!file.is_open()) {
        return;
    }
    
    // 按行号和类型编码排序，确保输出稳定
    std::vector<ErrorEntry> sortedErrors = errors;
    std::sort(sortedErrors.begin(), sortedErrors.end(), [](const ErrorEntry& a, const ErrorEntry& b){
        if (a.line != b.line) return a.line < b.line;
        return to_code(a.type) < to_code(b.type);
    });
    
    for (const auto& e : sortedErrors) {
        file << e.line << " " << to_code_string(e.type);
        if (!e.info.empty()) {
            file << " " << e.info;
        }
        file << std::endl;
    }
    
    file.close();
}

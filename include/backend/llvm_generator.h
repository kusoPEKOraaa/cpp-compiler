#pragma once

#include <memory>
#include <string>
#include <vector>

#include "../error.h"
#include "../token.h"

namespace backend {

class LLVMIRGenerator {
public:
    LLVMIRGenerator(const std::vector<Token>& tokens, ErrorHandler& errorHandler);
    ~LLVMIRGenerator();

    void generate(const std::string& filename);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace backend

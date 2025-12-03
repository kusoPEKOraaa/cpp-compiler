#pragma once

#include <memory>
#include <string>
#include <vector>

#include "../error.h"
#include "../token.h"

namespace midend {

class SemanticAnalyzer {
public:
    SemanticAnalyzer(const std::vector<Token>& tokens, ErrorHandler& errorHandler);
    ~SemanticAnalyzer();

    void analyze();
    void outputSymbols(const std::string& filename) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace midend

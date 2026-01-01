#include "../include/lexer.h"
#include "../include/parser.h"
#include <fstream>
#include <iostream>

#include "../include/backend/llvm_generator.h"
#include "../include/backend/mips_generator.h"
#include "../include/midend/visitor.h"

int main() {
    // 检查testfile.txt是否存在
    std::ifstream testFile("testfile.txt");
    std::string inputFile = "testfile.txt";

    if (!testFile.is_open()) {
        std::cerr << "本地测试" << std::endl;
        inputFile = "../testfile.txt";
        testFile.close();
    } else {
        testFile.close();
    }

    // 创建独立错误处理器
    ErrorHandler errorHandler;                                      

    // 创建词法分析器
    Lexer lexer(inputFile, "lexer.txt", errorHandler);              
    lexer.analyze();    

    // 创建语法分析器
    Parser parser(lexer.getTokens(), errorHandler, "parser.txt");   
    parser.parse();

    // 语义分析
    midend::SemanticAnalyzer semanticAnalyzer(lexer.getTokens(), errorHandler);
    semanticAnalyzer.analyze();
    semanticAnalyzer.outputSymbols("symbol.txt");

    //如果存在错误，输出到error.txt
    if (errorHandler.hasErrors()) {
        errorHandler.outputErrors("error.txt");
    } else {
        backend::LLVMIRGenerator irGenerator(lexer.getTokens(), errorHandler);
        irGenerator.generate("llvm_ir.txt");

        backend::MIPSGenerator mipsGenerator;
        mipsGenerator.generate("llvm_ir.txt", "mips.txt");
    }

    return 0;
}

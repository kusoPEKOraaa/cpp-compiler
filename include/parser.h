#ifndef PARSER_H
#define PARSER_H

#include "token.h"
#include "error.h"
#include <vector>
#include <memory>
#include <fstream>
#include <string>

struct ParseTreeNode {
    std::string name;
    bool isTerminal;
    Token token;
    std::vector<std::shared_ptr<ParseTreeNode>> children;

    explicit ParseTreeNode(const std::string& nodeName)
        : name(nodeName), isTerminal(false), token() {}

    explicit ParseTreeNode(const Token& t)
        : name(tokenTypeToString(t.type)), isTerminal(true), token(t) {}
};

class Parser {
public:
    Parser(const std::vector<Token>& tokenStream,
           ErrorHandler& errorHandler,
           const std::string& outputFilename,
           bool enableOutput = true);

    void parse();

    std::shared_ptr<ParseTreeNode> getAST() const;

private:
    std::vector<Token> tokens;
    size_t index;
    ErrorHandler& errorHandler;
    std::ofstream output;
    bool outputEnabled;
    int lastTokenLine;
    int loopDepth;
    std::shared_ptr<ParseTreeNode> root;

    Token peek(int offset = 0) const;
    bool isAtEnd(int offset = 0) const;
    bool check(TokenType type, int offset = 0) const;
    Token consume();
    bool match(TokenType type);
    bool expect(TokenType type, ErrorType errorType = ErrorType::UNDEFINED);
    void emitToken(const Token& token);
    void emitNonTerminal(const std::string& name);
    int currentLineForError() const;

    bool isDeclStart(int offset = 0) const;
    bool isFuncDefStart(int offset = 0) const;
    bool isAssignStmt() const;
    bool isUnaryOp(TokenType type) const;
    bool recoverFromStall(size_t startIndex);

    std::shared_ptr<ParseTreeNode> makeNonTerminal(const std::string& name);

    std::shared_ptr<ParseTreeNode> parseCompUnit();
    std::shared_ptr<ParseTreeNode> parseDecl();
    std::shared_ptr<ParseTreeNode> parseConstDecl();
    std::shared_ptr<ParseTreeNode> parseVarDecl();
    std::shared_ptr<ParseTreeNode> parseBType();
    std::shared_ptr<ParseTreeNode> parseConstDef();
    std::shared_ptr<ParseTreeNode> parseConstInitVal();
    std::shared_ptr<ParseTreeNode> parseVarDef();
    std::shared_ptr<ParseTreeNode> parseInitVal();
    std::shared_ptr<ParseTreeNode> parseFuncDef();
    std::shared_ptr<ParseTreeNode> parseMainFuncDef();
    std::shared_ptr<ParseTreeNode> parseFuncType();
    std::shared_ptr<ParseTreeNode> parseFuncFParams();
    std::shared_ptr<ParseTreeNode> parseFuncFParam();
    std::shared_ptr<ParseTreeNode> parseBlock();
    std::shared_ptr<ParseTreeNode> parseBlockItem();
    std::shared_ptr<ParseTreeNode> parseStmt();
    std::shared_ptr<ParseTreeNode> parseForStmt();
    std::shared_ptr<ParseTreeNode> parseLVal();
    std::shared_ptr<ParseTreeNode> parsePrimaryExp();
    std::shared_ptr<ParseTreeNode> parseNumber();
    std::shared_ptr<ParseTreeNode> parseUnaryExp();
    std::shared_ptr<ParseTreeNode> parseUnaryOp();
    std::shared_ptr<ParseTreeNode> parseMulExp();
    std::shared_ptr<ParseTreeNode> parseAddExp();
    std::shared_ptr<ParseTreeNode> parseRelExp();
    std::shared_ptr<ParseTreeNode> parseEqExp();
    std::shared_ptr<ParseTreeNode> parseLAndExp();
    std::shared_ptr<ParseTreeNode> parseLOrExp();
    std::shared_ptr<ParseTreeNode> parseExp();
    std::shared_ptr<ParseTreeNode> parseCond();
    std::shared_ptr<ParseTreeNode> parseConstExp();
    std::shared_ptr<ParseTreeNode> parseFuncRParams();
};

#endif // PARSER_H

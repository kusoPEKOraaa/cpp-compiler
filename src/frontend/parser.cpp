#include "../../include/parser.h"
#include "../../include/token.h"
#include "../../include/errorType.h"
#include <iostream>

Parser::Parser(const std::vector<Token>& tokenStream,
               ErrorHandler& handler,
               const std::string& outputFilename,
               bool enableOutput)
    : tokens(tokenStream),
      index(0),
      errorHandler(handler),
      outputEnabled(enableOutput && !outputFilename.empty()),
      lastTokenLine(0),
      loopDepth(0) {
    if (tokens.empty() || tokens.back().type != END_OF_FILE) {
        int eofLine = tokens.empty() ? 1 : tokens.back().line;
        tokens.push_back(Token(END_OF_FILE, "", eofLine));
    }
    if (outputEnabled) {
        output.open(outputFilename);
        if (!output.is_open()) {
            std::cerr << "无法打开语法分析输出文件: " << outputFilename << std::endl;
            outputEnabled = false;
        }
    }
}

void Parser::parse() {
    root = parseCompUnit();
}

std::shared_ptr<ParseTreeNode> Parser::getAST() const {
    return root;
}

Token Parser::peek(int offset) const {
    size_t pos = index + static_cast<size_t>(offset);
    if (pos >= tokens.size()) {
        return tokens.back();
    }
    return tokens[pos];
}

bool Parser::isAtEnd(int offset) const {
    return peek(offset).type == END_OF_FILE;
}

bool Parser::check(TokenType type, int offset) const {
    return !isAtEnd(offset) && peek(offset).type == type;
}

Token Parser::consume() {
    Token token = peek();
    if (!isAtEnd()) {
        ++index;
    }
    if (token.type != END_OF_FILE) {
        emitToken(token);
        lastTokenLine = token.line;
    }
    return token;
}

bool Parser::match(TokenType type) {
    if (check(type)) {
        consume();
        return true;
    }
    return false;
}

bool Parser::expect(TokenType type, ErrorType errorType) {
    if (match(type)) {
        return true;
    }
    if (errorType != ErrorType::UNDEFINED) {
        int line = currentLineForError();
        errorHandler.addError(line, errorType);
    }
    return false;
}

void Parser::emitToken(const Token& token) {
    if (outputEnabled && output.is_open()) {
        output << tokenTypeToString(token.type) << " " << token.value << '\n';
    }
}

void Parser::emitNonTerminal(const std::string& name) {
    if (outputEnabled && output.is_open()) {
        output << name << '\n';
    }
}

int Parser::currentLineForError() const {
    return lastTokenLine > 0 ? lastTokenLine : peek().line;
}

bool Parser::isUnaryOp(TokenType type) const {
    return type == PLUS || type == MINU || type == NOT;
}

bool Parser::recoverFromStall(size_t startIndex) {
    if (index != startIndex) {
        return true;
    }
    if (isAtEnd()) {
        return false;
    }
    consume();
    return true;
}

bool Parser::isFuncDefStart(int offset) const {
    Token t0 = peek(offset);
    Token t1 = peek(offset + 1);
    Token t2 = peek(offset + 2);
    if (t0.type == VOIDTK) {
        return t1.type == IDENFR && t2.type == LPARENT;
    }
    if (t0.type == INTTK) {
        if (t1.type == IDENFR && t2.type == LPARENT && t1.value != "main") {
            return true;
        }
    }
    return false;
}

bool Parser::isDeclStart(int offset) const {
    Token t0 = peek(offset);
    if (t0.type == CONSTTK || t0.type == STATICTK) {
        return true;
    }
    if (t0.type == INTTK) {
        Token t1 = peek(offset + 1);
        if (t1.type != IDENFR) {
            return false;
        }
        return !isFuncDefStart(offset);
    }
    return false;
}

bool Parser::isAssignStmt() const {
    if (!check(IDENFR)) {
        return false;
    }
    size_t pos = index;
    bool seenIdent = false;
    int bracketDepth = 0;
    while (pos < tokens.size()) {
        TokenType type = tokens[pos].type;
        if (!seenIdent) {
            if (type != IDENFR) {
                return false;
            }
            seenIdent = true;
            ++pos;
            continue;
        }
        if (type == LBRACK) {
            ++bracketDepth;
        } else if (type == RBRACK) {
            if (bracketDepth == 0) {
                return false;
            }
            --bracketDepth;
        } else if (type == LPARENT && bracketDepth == 0) {
            return false;
        } else if (type == ASSIGN && bracketDepth == 0) {
            return true;
        } else if ((type == SEMICN || type == COMMA || type == RPARENT) && bracketDepth == 0) {
            return false;
        } else if (type == END_OF_FILE) {
            return false;
        }
        ++pos;
    }
    return false;
}

std::shared_ptr<ParseTreeNode> Parser::makeNonTerminal(const std::string& name) {
    return std::make_shared<ParseTreeNode>(name);
}

std::shared_ptr<ParseTreeNode> Parser::parseCompUnit() {
    auto node = makeNonTerminal("<CompUnit>");
    while (isDeclStart()) {
        size_t startIndex = index;
        node->children.push_back(parseDecl());
        if (!recoverFromStall(startIndex)) {
            break;
        }
    }
    while (isFuncDefStart()) {
        size_t startIndex = index;
        node->children.push_back(parseFuncDef());
        if (!recoverFromStall(startIndex)) {
            break;
        }
    }
    node->children.push_back(parseMainFuncDef());
    emitNonTerminal("<CompUnit>");
    root = node;
    return node;
}

std::shared_ptr<ParseTreeNode> Parser::parseDecl() {
    auto node = makeNonTerminal("<Decl>");
    if (check(CONSTTK)) {
        node->children.push_back(parseConstDecl());
    } else {
        node->children.push_back(parseVarDecl());
    }
    return node;
}

std::shared_ptr<ParseTreeNode> Parser::parseConstDecl() {
    auto node = makeNonTerminal("<ConstDecl>");
    expect(CONSTTK);
    node->children.push_back(parseBType());
    node->children.push_back(parseConstDef());
    while (match(COMMA)) {
        node->children.push_back(parseConstDef());
    }
    expect(SEMICN, ErrorType::MISS_SEMICN);
    emitNonTerminal("<ConstDecl>");
    return node;
}

std::shared_ptr<ParseTreeNode> Parser::parseVarDecl() {
    auto node = makeNonTerminal("<VarDecl>");
    if (match(STATICTK)) {
        // optional static already emitted via consume
    }
    node->children.push_back(parseBType());
    node->children.push_back(parseVarDef());
    while (match(COMMA)) {
        node->children.push_back(parseVarDef());
    }
    expect(SEMICN, ErrorType::MISS_SEMICN);
    emitNonTerminal("<VarDecl>");
    return node;
}

std::shared_ptr<ParseTreeNode> Parser::parseBType() {
    auto node = makeNonTerminal("<BType>");
    expect(INTTK);
    return node;
}

std::shared_ptr<ParseTreeNode> Parser::parseConstDef() {
    auto node = makeNonTerminal("<ConstDef>");
    expect(IDENFR);
    if (match(LBRACK)) {
        node->children.push_back(parseConstExp());
        expect(RBRACK, ErrorType::MISS_RBRACK);
    }
    expect(ASSIGN);
    node->children.push_back(parseConstInitVal());
    emitNonTerminal("<ConstDef>");
    return node;
}

std::shared_ptr<ParseTreeNode> Parser::parseConstInitVal() {
    auto node = makeNonTerminal("<ConstInitVal>");
    if (match(LBRACE)) {
        if (!check(RBRACE)) {
            node->children.push_back(parseConstExp());
            while (match(COMMA)) {
                node->children.push_back(parseConstExp());
            }
        }
        expect(RBRACE);
    } else {
        node->children.push_back(parseConstExp());
    }
    emitNonTerminal("<ConstInitVal>");
    return node;
}

std::shared_ptr<ParseTreeNode> Parser::parseVarDef() {
    auto node = makeNonTerminal("<VarDef>");
    expect(IDENFR);
    if (match(LBRACK)) {
        node->children.push_back(parseConstExp());
        expect(RBRACK, ErrorType::MISS_RBRACK);
    }
    if (match(ASSIGN)) {
        node->children.push_back(parseInitVal());
    }
    emitNonTerminal("<VarDef>");
    return node;
}

std::shared_ptr<ParseTreeNode> Parser::parseInitVal() {
    auto node = makeNonTerminal("<InitVal>");
    if (match(LBRACE)) {
        if (!check(RBRACE)) {
            node->children.push_back(parseExp());
            while (match(COMMA)) {
                node->children.push_back(parseExp());
            }
        }
        expect(RBRACE);
    } else {
        node->children.push_back(parseExp());
    }
    emitNonTerminal("<InitVal>");
    return node;
}

std::shared_ptr<ParseTreeNode> Parser::parseFuncDef() {
    auto node = makeNonTerminal("<FuncDef>");
    node->children.push_back(parseFuncType());
    expect(IDENFR);
    expect(LPARENT);
    if (!check(RPARENT)) {
        node->children.push_back(parseFuncFParams());
    }
    expect(RPARENT, ErrorType::MISS_RPARENT);
    node->children.push_back(parseBlock());
    emitNonTerminal("<FuncDef>");
    return node;
}

std::shared_ptr<ParseTreeNode> Parser::parseMainFuncDef() {
    auto node = makeNonTerminal("<MainFuncDef>");
    expect(INTTK);
    expect(MAINTK);
    expect(LPARENT);
    expect(RPARENT, ErrorType::MISS_RPARENT);
    node->children.push_back(parseBlock());
    emitNonTerminal("<MainFuncDef>");
    return node;
}

std::shared_ptr<ParseTreeNode> Parser::parseFuncType() {
    auto node = makeNonTerminal("<FuncType>");
    if (check(VOIDTK) || check(INTTK)) {
        consume();
    } else {
        expect(INTTK);
    }
    emitNonTerminal("<FuncType>");
    return node;
}

std::shared_ptr<ParseTreeNode> Parser::parseFuncFParams() {
    auto node = makeNonTerminal("<FuncFParams>");
    node->children.push_back(parseFuncFParam());
    while (match(COMMA)) {
        node->children.push_back(parseFuncFParam());
    }
    emitNonTerminal("<FuncFParams>");
    return node;
}

std::shared_ptr<ParseTreeNode> Parser::parseFuncFParam() {
    auto node = makeNonTerminal("<FuncFParam>");
    node->children.push_back(parseBType());
    expect(IDENFR);
    if (match(LBRACK)) {
        expect(RBRACK, ErrorType::MISS_RBRACK);
    }
    emitNonTerminal("<FuncFParam>");
    return node;
}

std::shared_ptr<ParseTreeNode> Parser::parseBlock() {
    auto node = makeNonTerminal("<Block>");
    expect(LBRACE);
    while (!check(RBRACE) && !isAtEnd()) {
        size_t startIndex = index;
        node->children.push_back(parseBlockItem());
        if (!recoverFromStall(startIndex)) {
            break;
        }
    }
    expect(RBRACE);
    emitNonTerminal("<Block>");
    return node;
}

std::shared_ptr<ParseTreeNode> Parser::parseBlockItem() {
    if (isDeclStart()) {
        return parseDecl();
    }
    return parseStmt();
}

std::shared_ptr<ParseTreeNode> Parser::parseStmt() {
    auto node = makeNonTerminal("<Stmt>");
    if (check(LBRACE)) {
        node->children.push_back(parseBlock());
    } else if (check(IFTK)) {
        consume();
        expect(LPARENT);
        node->children.push_back(parseCond());
        expect(RPARENT, ErrorType::MISS_RPARENT);
        node->children.push_back(parseStmt());
        if (match(ELSETK)) {
            node->children.push_back(parseStmt());
        }
    } else if (check(FORTK)) {
        consume();
        expect(LPARENT);
        if (!check(SEMICN)) {
            node->children.push_back(parseForStmt());
        }
        expect(SEMICN, ErrorType::MISS_SEMICN);
        if (!check(SEMICN)) {
            node->children.push_back(parseCond());
        }
        expect(SEMICN, ErrorType::MISS_SEMICN);
        if (!check(RPARENT)) {
            node->children.push_back(parseForStmt());
        }
        expect(RPARENT, ErrorType::MISS_RPARENT);
        ++loopDepth;
        node->children.push_back(parseStmt());
        --loopDepth;
    } else if (check(BREAKTK)) {
        consume();
        expect(SEMICN, ErrorType::MISS_SEMICN);
    } else if (check(CONTINUETK)) {
        consume();
        expect(SEMICN, ErrorType::MISS_SEMICN);
    } else if (check(RETURNTK)) {
        consume();
        if (!check(SEMICN)) {
            node->children.push_back(parseExp());
        }
        expect(SEMICN, ErrorType::MISS_SEMICN);
    } else if (check(PRINTFTK)) {
        consume();
        expect(LPARENT);
        expect(STRCON);
        while (match(COMMA)) {
            node->children.push_back(parseExp());
        }
        expect(RPARENT, ErrorType::MISS_RPARENT);
        expect(SEMICN, ErrorType::MISS_SEMICN);
    } else if (check(SEMICN)) {
        consume();
    } else if (isAssignStmt()) {
        node->children.push_back(parseLVal());
        expect(ASSIGN);
        node->children.push_back(parseExp());
        expect(SEMICN, ErrorType::MISS_SEMICN);
    } else {
        if (!check(SEMICN)) {
            node->children.push_back(parseExp());
        }
        expect(SEMICN, ErrorType::MISS_SEMICN);
    }
    emitNonTerminal("<Stmt>");
    return node;
}

std::shared_ptr<ParseTreeNode> Parser::parseForStmt() {
    auto node = makeNonTerminal("<ForStmt>");
    node->children.push_back(parseLVal());
    expect(ASSIGN);
    node->children.push_back(parseExp());
    while (match(COMMA)) {
        node->children.push_back(parseLVal());
        expect(ASSIGN);
        node->children.push_back(parseExp());
    }
    emitNonTerminal("<ForStmt>");
    return node;
}

std::shared_ptr<ParseTreeNode> Parser::parseLVal() {
    auto node = makeNonTerminal("<LVal>");
    expect(IDENFR);
    if (match(LBRACK)) {
        node->children.push_back(parseExp());
        expect(RBRACK, ErrorType::MISS_RBRACK);
    }
    emitNonTerminal("<LVal>");
    return node;
}

std::shared_ptr<ParseTreeNode> Parser::parsePrimaryExp() {
    auto node = makeNonTerminal("<PrimaryExp>");
    if (match(LPARENT)) {
        node->children.push_back(parseExp());
        expect(RPARENT, ErrorType::MISS_RPARENT);
    } else if (check(IDENFR)) {
        node->children.push_back(parseLVal());
    } else {
        node->children.push_back(parseNumber());
    }
    emitNonTerminal("<PrimaryExp>");
    return node;
}

std::shared_ptr<ParseTreeNode> Parser::parseNumber() {
    auto node = makeNonTerminal("<Number>");
    expect(INTCON);
    emitNonTerminal("<Number>");
    return node;
}

std::shared_ptr<ParseTreeNode> Parser::parseUnaryExp() {
    auto node = makeNonTerminal("<UnaryExp>");
    if (check(IDENFR) && peek(1).type == LPARENT) {
        expect(IDENFR);
        expect(LPARENT);
        if (!check(RPARENT)) {
            node->children.push_back(parseFuncRParams());
        }
        expect(RPARENT, ErrorType::MISS_RPARENT);
    } else if (isUnaryOp(peek().type)) {
        node->children.push_back(parseUnaryOp());
        node->children.push_back(parseUnaryExp());
    } else {
        node->children.push_back(parsePrimaryExp());
    }
    emitNonTerminal("<UnaryExp>");
    return node;
}

std::shared_ptr<ParseTreeNode> Parser::parseUnaryOp() {
    auto node = makeNonTerminal("<UnaryOp>");
    if (isUnaryOp(peek().type)) {
        consume();
    } else {
        consume();
    }
    emitNonTerminal("<UnaryOp>");
    return node;
}

std::shared_ptr<ParseTreeNode> Parser::parseMulExp() {
    auto node = makeNonTerminal("<MulExp>");
    node->children.push_back(parseUnaryExp());
    emitNonTerminal("<MulExp>");
    while (check(MULT) || check(DIV) || check(MOD)) {
        consume();
        node->children.push_back(parseUnaryExp());
        emitNonTerminal("<MulExp>");
    }
    return node;
}

std::shared_ptr<ParseTreeNode> Parser::parseAddExp() {
    auto node = makeNonTerminal("<AddExp>");
    node->children.push_back(parseMulExp());
    emitNonTerminal("<AddExp>");
    while (check(PLUS) || check(MINU)) {
        consume();
        node->children.push_back(parseMulExp());
        emitNonTerminal("<AddExp>");
    }
    return node;
}

std::shared_ptr<ParseTreeNode> Parser::parseRelExp() {
    auto node = makeNonTerminal("<RelExp>");
    node->children.push_back(parseAddExp());
    emitNonTerminal("<RelExp>");
    while (check(LSS) || check(LEQ) || check(GRE) || check(GEQ)) {
        consume();
        node->children.push_back(parseAddExp());
        emitNonTerminal("<RelExp>");
    }
    return node;
}

std::shared_ptr<ParseTreeNode> Parser::parseEqExp() {
    auto node = makeNonTerminal("<EqExp>");
    node->children.push_back(parseRelExp());
    emitNonTerminal("<EqExp>");
    while (check(EQL) || check(NEQ)) {
        consume();
        node->children.push_back(parseRelExp());
        emitNonTerminal("<EqExp>");
    }
    return node;
}

std::shared_ptr<ParseTreeNode> Parser::parseLAndExp() {
    auto node = makeNonTerminal("<LAndExp>");
    node->children.push_back(parseEqExp());
    emitNonTerminal("<LAndExp>");
    while (check(AND)) {
        consume();
        node->children.push_back(parseEqExp());
        emitNonTerminal("<LAndExp>");
    }
    return node;
}

std::shared_ptr<ParseTreeNode> Parser::parseLOrExp() {
    auto node = makeNonTerminal("<LOrExp>");
    node->children.push_back(parseLAndExp());
    emitNonTerminal("<LOrExp>");
    while (check(OR)) {
        consume();
        node->children.push_back(parseLAndExp());
        emitNonTerminal("<LOrExp>");
    }
    return node;
}

std::shared_ptr<ParseTreeNode> Parser::parseExp() {
    auto node = makeNonTerminal("<Exp>");
    node->children.push_back(parseAddExp());
    emitNonTerminal("<Exp>");
    return node;
}

std::shared_ptr<ParseTreeNode> Parser::parseCond() {
    auto node = makeNonTerminal("<Cond>");
    node->children.push_back(parseLOrExp());
    emitNonTerminal("<Cond>");
    return node;
}

std::shared_ptr<ParseTreeNode> Parser::parseConstExp() {
    auto node = makeNonTerminal("<ConstExp>");
    node->children.push_back(parseAddExp());
    emitNonTerminal("<ConstExp>");
    return node;
}

std::shared_ptr<ParseTreeNode> Parser::parseFuncRParams() {
    auto node = makeNonTerminal("<FuncRParams>");
    node->children.push_back(parseExp());
    while (match(COMMA)) {
        node->children.push_back(parseExp());
    }
    emitNonTerminal("<FuncRParams>");
    return node;
}

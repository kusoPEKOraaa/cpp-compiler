#include "../../include/midend/visitor.h"

#include <memory>
#include <string>
#include <vector>

#include "../../include/errorType.h"
#include "../../include/midend/symbol.h"

namespace midend {

namespace {

int stringToInt(const std::string& value) {
    try {
        return std::stoi(value);
    } catch (...) {
        return 0;
    }
}

int countFormatSpecifiers(const std::string& literal) {
    if (literal.size() < 2) {
        return 0;
    }
    int count = 0;
    for (std::size_t i = 1; i + 1 < literal.size(); ++i) {
        if (literal[i] == '%' && literal[i + 1] == 'd') {
            ++count;
        }
    }
    return count;
}

} // namespace

struct SemanticAnalyzer::Impl {
    Impl(const std::vector<Token>& tokens, ErrorHandler& errorHandler)
        : originalTokens(tokens), errorHandler(errorHandler) {}

    void analyze() {
        table = SymbolTable();
        index = 0;
        loopDepth = 0;
        funcStack.clear();

        table.enterScope(); // global scope id = 1
        registerBuiltinFunctions();
        parseCompUnit();
        table.exitScope();
    }

    void outputSymbols(const std::string& filename) const {
        table.writeToFile(filename);
    }

private:
    enum class ExprType { Int, IntArray, Void };

    struct ExprInfo {
        ExprType type{ExprType::Int};
        bool isConst{false};
        int value{0};
        bool valid{true};
        bool isArrayLVal{false};
    };

    struct LValInfo {
        ExprInfo expr;
        const SymbolInfo* symbol{nullptr};
        Token identToken;
        bool hasIndex{false};
        bool isConstTarget{false};
    };

    struct FuncContext {
        SymbolKind returnKind{SymbolKind::IntFunc};
        Token nameToken;
        bool isMain{false};
        bool sawReturn{false};
    };

    struct BlockResult {
        bool endsWithReturn{false};
        int closingLine{0};
    };

    const std::vector<Token>& originalTokens;
    ErrorHandler& errorHandler;
    SymbolTable table;
    std::size_t index{0};
    int loopDepth{0};
    std::vector<FuncContext> funcStack;

    // Token helpers
    Token peek(int offset = 0) const {
        std::size_t pos = index + offset;
        if (pos >= originalTokens.size()) {
            int line = originalTokens.empty() ? 0 : originalTokens.back().line;
            return Token(END_OF_FILE, "", line);
        }
        return originalTokens[pos];
    }

    bool isAtEnd(int offset = 0) const {
        return index + offset >= originalTokens.size();
    }

    bool check(TokenType type, int offset = 0) const {
        return peek(offset).type == type;
    }

    Token consume() {
        Token token = peek();
        if (!isAtEnd()) {
            ++index;
        }
        return token;
    }

    bool match(TokenType type) {
        if (check(type)) {
            consume();
            return true;
        }
        return false;
    }

    Token expect(TokenType type) {
        if (check(type)) {
            return consume();
        }
        return peek();
    }

    // Grammar decision helpers
    bool isFuncDefStart(int offset = 0) const {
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

    void registerBuiltinFunctions() {
        auto declareBuiltin = [this](const std::string& name, SymbolKind kind, const std::vector<bool>& params) {
            auto [symbol, inserted] = table.declare(name, kind, 0, false);
            if (symbol) {
                table.setFunctionParams(symbol, params);
            }
        };

        declareBuiltin("getint", SymbolKind::IntFunc, {});
    }

    bool isDeclStart(int offset = 0) const {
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

    bool isAssignStmt() const {
        if (!check(IDENFR)) {
            return false;
        }
        std::size_t pos = index;
        bool seenIdent = false;
        int bracketDepth = 0;
        while (pos < originalTokens.size()) {
            TokenType type = originalTokens[pos].type;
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
            } else if (type == ASSIGN && bracketDepth == 0) {
                return true;
            } else if ((type == SEMICN || type == COMMA || type == RPARENT) && bracketDepth == 0) {
                return false;
            } else if (type == LPARENT && bracketDepth == 0) {
                return false;
            } else if (type == END_OF_FILE) {
                return false;
            }
            ++pos;
        }
        return false;
    }

    // Parsing entry
    void parseCompUnit() {
        while (isDeclStart()) {
            parseDecl();
        }
        while (isFuncDefStart()) {
            parseFuncDef();
        }
        parseMainFuncDef();
    }

    void parseDecl() {
        if (match(CONSTTK)) {
            parseConstDecl();
        } else {
            bool isStatic = match(STATICTK);
            expect(INTTK); // BType
            parseVarDecl(isStatic);
        }
    }

    void parseConstDecl() {
        expect(INTTK); // BType -> int
        parseConstDef();
        while (match(COMMA)) {
            parseConstDef();
        }
        expect(SEMICN);
    }

    void parseConstDef() {
        Token ident = expect(IDENFR);
        bool isArray = false;
        if (match(LBRACK)) {
            parseConstExp();
            expect(RBRACK);
            isArray = true;
            while (match(LBRACK)) {
                parseConstExp();
                expect(RBRACK);
            }
        }
        expect(ASSIGN);
        auto [symbol, inserted] = table.declare(ident.value,
                                               isArray ? SymbolKind::ConstIntArray : SymbolKind::ConstInt,
                                               ident.line,
                                               true);
        if (!inserted) {
            errorHandler.addError(ident.line, ErrorType::NAME_REDEFINE);
        }
        parseConstInitVal();
    }

    void parseConstInitVal() {
        if (match(LBRACE)) {
            if (!check(RBRACE)) {
                parseConstInitVal();
                while (match(COMMA)) {
                    parseConstInitVal();
                }
            }
            expect(RBRACE);
        } else {
            parseConstExp();
        }
    }

    void parseVarDecl(bool isStatic) {
        parseVarDef(isStatic);
        while (match(COMMA)) {
            parseVarDef(isStatic);
        }
        expect(SEMICN);
    }

    void parseVarDef(bool isStatic) {
        Token ident = expect(IDENFR);
        bool isArray = false;
        if (match(LBRACK)) {
            parseConstExp();
            expect(RBRACK);
            isArray = true;
            while (match(LBRACK)) {
                parseConstExp();
                expect(RBRACK);
            }
        }
        SymbolKind kind;
        if (isStatic) {
            kind = isArray ? SymbolKind::StaticIntArray : SymbolKind::StaticInt;
        } else {
            kind = isArray ? SymbolKind::IntArray : SymbolKind::Int;
        }
        auto [symbol, inserted] = table.declare(ident.value, kind, ident.line, true);
        if (!inserted) {
            errorHandler.addError(ident.line, ErrorType::NAME_REDEFINE);
        }
        if (match(ASSIGN)) {
            parseInitVal();
        }
    }

    void parseInitVal() {
        if (match(LBRACE)) {
            if (!check(RBRACE)) {
                parseInitVal();
                while (match(COMMA)) {
                    parseInitVal();
                }
            }
            expect(RBRACE);
        } else {
            parseExp();
        }
    }

    SymbolKind parseFuncType() {
        if (match(VOIDTK)) {
            return SymbolKind::VoidFunc;
        }
        expect(INTTK);
        return SymbolKind::IntFunc;
    }

    void parseFuncDef() {
        SymbolKind returnKind = parseFuncType();
        Token ident = expect(IDENFR);
        auto [symbol, inserted] = table.declare(ident.value, returnKind, ident.line, true);
        if (!inserted) {
            errorHandler.addError(ident.line, ErrorType::NAME_REDEFINE);
        }
        expect(LPARENT);
        table.enterScope();
        std::vector<bool> paramFlags;
        if (!check(RPARENT)) {
            parseFuncFParams(paramFlags);
        }
        expect(RPARENT);
        if (symbol && isFunctionKind(symbol->kind)) {
            table.setFunctionParams(symbol, paramFlags);
        }
        funcStack.push_back(FuncContext{returnKind, ident, false, false});
        BlockResult block = parseBlock(false);
        table.exitScope();
        FuncContext ctx = funcStack.back();
        funcStack.pop_back();
        if (ctx.returnKind == SymbolKind::IntFunc && !block.endsWithReturn) {
            int reportLine = block.closingLine != 0 ? block.closingLine : ctx.nameToken.line;
            errorHandler.addError(reportLine, ErrorType::MISS_RETURN);
        }
    }

    void parseMainFuncDef() {
        expect(INTTK);
        Token mainToken = expect(MAINTK);
        auto [symbol, inserted] = table.declare(mainToken.value, SymbolKind::IntFunc, mainToken.line, false);
        if (!inserted) {
            errorHandler.addError(mainToken.line, ErrorType::NAME_REDEFINE);
        }
        expect(LPARENT);
        expect(RPARENT);
        table.enterScope();
        table.setFunctionParams(symbol, {});
        funcStack.push_back(FuncContext{SymbolKind::IntFunc, mainToken, true, false});
        BlockResult block = parseBlock(false);
        table.exitScope();
        FuncContext ctx = funcStack.back();
        funcStack.pop_back();
        if (!block.endsWithReturn) {
            int reportLine = block.closingLine != 0 ? block.closingLine : mainToken.line;
            errorHandler.addError(reportLine, ErrorType::MISS_RETURN);
        }
    }

    void parseFuncFParams(std::vector<bool>& paramFlags) {
        paramFlags.push_back(parseFuncFParam());
        while (match(COMMA)) {
            paramFlags.push_back(parseFuncFParam());
        }
    }

    bool parseFuncFParam() {
        expect(INTTK);
        Token ident = expect(IDENFR);
        bool isArray = false;
        if (match(LBRACK)) {
            expect(RBRACK);
            isArray = true;
            while (match(LBRACK)) {
                parseConstExp();
                expect(RBRACK);
            }
        }
        auto [symbol, inserted] = table.declare(ident.value,
                                               isArray ? SymbolKind::IntArray : SymbolKind::Int,
                                               ident.line,
                                               true);
        if (!inserted) {
            errorHandler.addError(ident.line, ErrorType::NAME_REDEFINE);
        }
        return isArray;
    }

    BlockResult parseBlock(bool createScope) {
        Token lbrace = expect(LBRACE);
        if (createScope) {
            table.enterScope();
        }
        bool lastStmtReturn = false;
        while (!check(RBRACE) && !isAtEnd()) {
            std::size_t startIndex = index;
            if (isDeclStart()) {
                parseDecl();
                lastStmtReturn = false;
            } else {
                lastStmtReturn = parseStmt();
            }
            if (index == startIndex) {
                if (!isAtEnd()) {
                    consume();
                } else {
                    break;
                }
            }
        }
        Token rbrace = expect(RBRACE);
        if (createScope) {
            table.exitScope();
        }
        return BlockResult{lastStmtReturn, rbrace.line};
    }

    bool parseStmt() {
        if (check(LBRACE)) {
            BlockResult nested = parseBlock(true);
            return nested.endsWithReturn;
        }
        if (match(IFTK)) {
            expect(LPARENT);
            parseCond();
            expect(RPARENT);
            bool thenReturn = parseStmt();
            if (match(ELSETK)) {
                bool elseReturn = parseStmt();
                return thenReturn && elseReturn;
            }
            return false;
        }
        if (match(FORTK)) {
            expect(LPARENT);
            if (!check(SEMICN)) {
                parseForStmt();
            }
            expect(SEMICN);
            if (!check(SEMICN)) {
                parseCond();
            }
            expect(SEMICN);
            if (!check(RPARENT)) {
                parseForStmt();
            }
            expect(RPARENT);
            ++loopDepth;
            parseStmt();
            --loopDepth;
            return false;
        }
        if (match(BREAKTK)) {
            Token breakToken = peek(-1);
            expect(SEMICN);
            if (loopDepth == 0) {
                errorHandler.addError(breakToken.line, ErrorType::BREAK_OR_CONTINUE_IN_NOT_LOOP);
            }
            return false;
        }
        if (match(CONTINUETK)) {
            Token continueToken = peek(-1);
            expect(SEMICN);
            if (loopDepth == 0) {
                errorHandler.addError(continueToken.line, ErrorType::BREAK_OR_CONTINUE_IN_NOT_LOOP);
            }
            return false;
        }
        if (match(RETURNTK)) {
            Token returnToken = peek(-1);
            bool hasExpr = !check(SEMICN);
            ExprInfo expr;
            if (hasExpr) {
                expr = parseExp();
            }
            expect(SEMICN);
            if (!funcStack.empty()) {
                FuncContext& ctx = funcStack.back();
                ctx.sawReturn = true;
                if (ctx.returnKind == SymbolKind::VoidFunc) {
                    if (hasExpr) {
                        errorHandler.addError(returnToken.line, ErrorType::RETURN_NOT_MATCH);
                    }
                }
            }
            return true;
        }
        if (match(PRINTFTK)) {
            expect(LPARENT);
            Token formatToken = expect(STRCON);
            int expectedArgs = countFormatSpecifiers(formatToken.value);
            std::vector<ExprInfo> args;
            while (match(COMMA)) {
                args.push_back(parseExp());
            }
            expect(RPARENT);
            expect(SEMICN);
            if (static_cast<int>(args.size()) != expectedArgs) {
                errorHandler.addError(formatToken.line, ErrorType::PRINTF_NOT_MATCH);
            } else {
                bool mismatch = false;
                for (const auto& arg : args) {
                    if (arg.type != ExprType::Int) {
                        mismatch = true;
                        break;
                    }
                }
                if (mismatch) {
                    errorHandler.addError(formatToken.line, ErrorType::PRINTF_NOT_MATCH);
                }
            }
            return false;
        }
        if (check(SEMICN)) {
            expect(SEMICN);
            return false;
        }
        if (isAssignStmt()) {
            LValInfo lval = parseLVal();
            expect(ASSIGN);
            ExprInfo valueExpr = parseExp();
            expect(SEMICN);
            if (lval.isConstTarget) {
                errorHandler.addError(lval.identToken.line, ErrorType::CHANGE_CONST_VALUE);
            }
            if (valueExpr.type == ExprType::Void) {
                errorHandler.addError(lval.identToken.line, ErrorType::FUNC_PARAM_TYPE_NOT_MATCH);
            }
            return false;
        }
        if (!check(SEMICN)) {
            parseExp();
        }
        expect(SEMICN);
        return false;
    }

    void parseForStmt() {
        LValInfo lval = parseLVal();
        expect(ASSIGN);
        parseExp();
        if (lval.isConstTarget) {
            errorHandler.addError(lval.identToken.line, ErrorType::CHANGE_CONST_VALUE);
        }
        while (match(COMMA)) {
            lval = parseLVal();
            expect(ASSIGN);
            parseExp();
            if (lval.isConstTarget) {
                errorHandler.addError(lval.identToken.line, ErrorType::CHANGE_CONST_VALUE);
            }
        }
    }

    ExprInfo parseCond() {
        return parseLOrExp();
    }

    ExprInfo parseExp() {
        return parseAddExp();
    }

    ExprInfo parseConstExp() {
        ExprInfo expr = parseAddExp();
        return expr;
    }

    ExprInfo parsePrimaryExp() {
        if (match(LPARENT)) {
            ExprInfo expr = parseExp();
            expect(RPARENT);
            return expr;
        }
        if (check(IDENFR)) {
            LValInfo lval = parseLVal();
            return lval.expr;
        }
        return parseNumber();
    }

    ExprInfo parseNumber() {
        Token token = expect(INTCON);
        ExprInfo expr;
        expr.type = ExprType::Int;
        expr.isConst = true;
        expr.value = stringToInt(token.value);
        expr.isArrayLVal = false;
        return expr;
    }

    LValInfo parseLVal() {
        Token ident = expect(IDENFR);
        LValInfo info;
        info.identToken = ident;
        const SymbolInfo* symbol = table.lookup(ident.value);
        if (!symbol || isFunctionKind(symbol->kind)) {
            errorHandler.addError(ident.line, ErrorType::NAME_UNDEFINED);
            symbol = nullptr;
        }
        info.symbol = symbol;
        bool hasIndex = false;
        if (match(LBRACK)) {
            hasIndex = true;
            parseExp();
            expect(RBRACK);
            while (match(LBRACK)) {
                parseExp();
                expect(RBRACK);
            }
        }
        info.hasIndex = hasIndex;
        ExprInfo expr;
        expr.type = ExprType::Int;
        expr.isConst = symbol ? isConstKind(symbol->kind) : false;
        expr.isArrayLVal = symbol && isArrayKind(symbol->kind) && !hasIndex;
        info.expr = expr;
        info.isConstTarget = symbol ? isConstKind(symbol->kind) : false;
        return info;
    }

    ExprInfo parseUnaryExp() {
        if (check(IDENFR) && peek(1).type == LPARENT) {
            Token ident = consume();
            expect(LPARENT);
            const SymbolInfo* funcSymbol = table.lookup(ident.value);
            if (!funcSymbol || !isFunctionKind(funcSymbol->kind)) {
                errorHandler.addError(ident.line, ErrorType::NAME_UNDEFINED);
                if (!check(RPARENT)) {
                    parseFuncRParams(nullptr, ident);
                }
                expect(RPARENT);
                ExprInfo expr;
                expr.type = ExprType::Int;
                expr.isConst = false;
                return expr;
            }
            std::vector<ExprInfo> args;
            if (!check(RPARENT)) {
                args = parseFuncRParams(funcSymbol, ident);
            }
            expect(RPARENT);
            ExprInfo expr;
            if (funcSymbol->kind == SymbolKind::VoidFunc) {
                expr.type = ExprType::Void;
            } else {
                expr.type = ExprType::Int;
            }
            expr.isConst = false;
            return expr;
        }
        if (check(PLUS) || check(MINU) || check(NOT)) {
            Token op = consume();
            ExprInfo operand = parseUnaryExp();
            ExprInfo expr;
            expr.type = ExprType::Int;
            expr.isConst = operand.isConst;
            expr.isArrayLVal = false;
            if (operand.isConst) {
                int value = operand.value;
                if (op.type == PLUS) {
                    expr.value = value;
                } else if (op.type == MINU) {
                    expr.value = -value;
                } else {
                    expr.value = (value == 0) ? 1 : 0;
                }
            }
            return expr;
        }
        return parsePrimaryExp();
    }

    ExprInfo parseMulExp() {
        ExprInfo left = parseUnaryExp();
        while (check(MULT) || check(DIV) || check(MOD)) {
            Token op = consume();
            ExprInfo right = parseUnaryExp();
            left = combineBinary(left, op, right);
        }
        return left;
    }

    ExprInfo parseAddExp() {
        ExprInfo left = parseMulExp();
        while (check(PLUS) || check(MINU)) {
            Token op = consume();
            ExprInfo right = parseMulExp();
            left = combineBinary(left, op, right);
        }
        return left;
    }

    ExprInfo parseRelExp() {
        ExprInfo left = parseAddExp();
        while (check(LSS) || check(LEQ) || check(GRE) || check(GEQ)) {
            Token op = consume();
            ExprInfo right = parseAddExp();
            left = combineBinary(left, op, right);
        }
        return left;
    }

    ExprInfo parseEqExp() {
        ExprInfo left = parseRelExp();
        while (check(EQL) || check(NEQ)) {
            Token op = consume();
            ExprInfo right = parseRelExp();
            left = combineBinary(left, op, right);
        }
        return left;
    }

    ExprInfo parseLAndExp() {
        ExprInfo left = parseEqExp();
        while (check(AND)) {
            Token op = consume();
            ExprInfo right = parseEqExp();
            left = combineBinary(left, op, right);
        }
        return left;
    }

    ExprInfo parseLOrExp() {
        ExprInfo left = parseLAndExp();
        while (check(OR)) {
            Token op = consume();
            ExprInfo right = parseLAndExp();
            left = combineBinary(left, op, right);
        }
        return left;
    }

    ExprInfo combineBinary(const ExprInfo& left, const Token& op, const ExprInfo& right) {
        ExprInfo result;
        result.type = ExprType::Int;
        result.isConst = left.isConst && right.isConst;
        result.isArrayLVal = false;
        if (result.isConst) {
            int lhs = left.value;
            int rhs = right.value;
            switch (op.type) {
                case PLUS:
                    result.value = lhs + rhs;
                    break;
                case MINU:
                    result.value = lhs - rhs;
                    break;
                case MULT:
                    result.value = lhs * rhs;
                    break;
                case DIV:
                    result.value = (rhs == 0) ? 0 : lhs / rhs;
                    break;
                case MOD:
                    result.value = (rhs == 0) ? 0 : lhs % rhs;
                    break;
                case LSS:
                    result.value = lhs < rhs;
                    break;
                case LEQ:
                    result.value = lhs <= rhs;
                    break;
                case GRE:
                    result.value = lhs > rhs;
                    break;
                case GEQ:
                    result.value = lhs >= rhs;
                    break;
                case EQL:
                    result.value = lhs == rhs;
                    break;
                case NEQ:
                    result.value = lhs != rhs;
                    break;
                case AND:
                    result.value = (lhs != 0) && (rhs != 0);
                    break;
                case OR:
                    result.value = (lhs != 0) || (rhs != 0);
                    break;
                default:
                    result.value = 0;
                    break;
            }
        }
        return result;
    }

    std::vector<ExprInfo> parseFuncRParams(const SymbolInfo* funcSymbol, const Token& ident) {
        std::vector<ExprInfo> args;
        args.push_back(parseExp());
        while (match(COMMA)) {
            args.push_back(parseExp());
        }
        if (!funcSymbol) {
            return args;
        }
        const std::vector<bool>& expected = funcSymbol->paramIsArray;
        if (args.size() != expected.size()) {
            errorHandler.addError(ident.line, ErrorType::FUNC_PARAM_NUM_NOT_MATCH);
            return args;
        }
        for (std::size_t i = 0; i < expected.size(); ++i) {
            bool expectArray = expected[i];
            bool actualArray = args[i].isArrayLVal;
            bool actualScalar = !args[i].isArrayLVal;
            if (expectArray) {
                if (!actualArray) {
                    errorHandler.addError(ident.line, ErrorType::FUNC_PARAM_TYPE_NOT_MATCH);
                    break;
                }
            } else {
                if (!actualScalar) {
                    errorHandler.addError(ident.line, ErrorType::FUNC_PARAM_TYPE_NOT_MATCH);
                    break;
                }
            }
            if (args[i].type == ExprType::Void) {
                errorHandler.addError(ident.line, ErrorType::FUNC_PARAM_TYPE_NOT_MATCH);
                break;
            }
        }
        return args;
    }
};

SemanticAnalyzer::SemanticAnalyzer(const std::vector<Token>& tokens, ErrorHandler& errorHandler)
    : impl_(std::make_unique<Impl>(tokens, errorHandler)) {}

SemanticAnalyzer::~SemanticAnalyzer() = default;

void SemanticAnalyzer::analyze() {
    impl_->analyze();
}

void SemanticAnalyzer::outputSymbols(const std::string& filename) const {
    impl_->outputSymbols(filename);
}

} // namespace midend

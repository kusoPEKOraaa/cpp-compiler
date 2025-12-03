#include "../../include/backend/llvm_generator.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../../include/midend/symbol.h"

namespace backend {
namespace {

int stringToInt(const std::string& value) {
    try {
        return std::stoi(value);
    } catch (...) {
        return 0;
    }
}

std::string hexEscape(unsigned char ch) {
    const char* digits = "0123456789ABCDEF";
    std::string out = "\\";
    out += digits[(ch >> 4) & 0xF];
    out += digits[ch & 0xF];
    return out;
}

struct EscapedString {
    std::string payload;
    int length{0};
};

EscapedString escapeStringLiteral(const std::string& raw) {
    EscapedString result;
    for (size_t i = 0; i < raw.size(); ++i) {
        char c = raw[i];
        if (c == '\\' && i + 1 < raw.size()) {
            char next = raw[++i];
            switch (next) {
                case 'n':
                    result.payload += "\\0A";
                    break;
                case 't':
                    result.payload += "\\09";
                    break;
                case 'r':
                    result.payload += "\\0D";
                    break;
                case '\\':
                    result.payload += "\\5C";
                    break;
                case '"':
                    result.payload += "\\22";
                    break;
                default:
                    result.payload += next;
                    break;
            }
            ++result.length;
        } else if (c == '"') {
            result.payload += "\\22";
            ++result.length;
        } else {
            unsigned char uc = static_cast<unsigned char>(c);
            if (std::isprint(uc)) {
                result.payload += c;
            } else {
                result.payload += hexEscape(uc);
            }
            ++result.length;
        }
    }
    result.payload += "\\00";
    ++result.length;
    return result;
}

} // namespace

using midend::SymbolKind;

struct LLVMIRGenerator::Impl {
    Impl(const std::vector<Token>& tokens, ErrorHandler& errorHandler)
        : tokens(tokens), errorHandler(errorHandler) {
        registerBuiltins();
    }

    void generate(const std::string& filename) {
        if (tokens.empty()) {
            return;
        }
        outputFilename = filename;
        index = 0;
        globalsIR.str("");
        globalsIR.clear();
        stringLiterals.clear();
        functionsIR.clear();
        scopeStack.clear();
        enterScope();
        parseCompUnit();
        exitScope();
        flushModule();
    }

private:
    struct IRValue {
        std::string reg;
        std::string type;
        bool isConst{false};
        int constValue{0};
    };

    struct VarInfo {
        std::string name;
        std::string ptr;
        bool isConst{false};
        bool isArray{false};
        bool isGlobal{false};
        bool isPointerParam{false};
        int arraySize{1};
        std::vector<int> dimensions;
        bool hasConstValue{false};
        int constValue{0};
        bool hasConstInit{false};
        std::vector<int> constInitValues;
    };

    struct ParamInfo {
        std::string name;
        bool isArray{false};
        std::vector<int> dimensions;
    };

    struct StringLiteral {
        std::string name;
        std::string payload;
        int length;
    };

    struct FunctionContext {
        std::string name;
        SymbolKind returnKind{SymbolKind::IntFunc};
        std::string header;
        std::ostringstream entryPrep;
        std::ostringstream body;
        std::string currentLabel;
        std::string returnSlot;
        int tempCounter{0};
        int labelCounter{0};
        bool blockTerminated{false};
        std::vector<std::string> breakTargets;
        std::vector<std::string> continueTargets;
    };

    const std::vector<Token>& tokens;
    [[maybe_unused]] ErrorHandler& errorHandler;
    std::size_t index{0};
    std::vector<std::unordered_map<std::string, VarInfo>> scopeStack;
    std::unordered_map<std::string, SymbolKind> functionKinds;
    std::ostringstream globalsIR;
    std::vector<StringLiteral> stringLiterals;
    std::vector<std::string> functionsIR;
    std::unique_ptr<FunctionContext> funcHolder;
    FunctionContext* currentFunc{nullptr};
    std::string outputFilename;
    bool capturing{false};
    std::ostringstream captureStream;
    int staticVarCounter{0};

    Token peek(int offset = 0) const {
        std::size_t pos = index + offset;
        if (pos >= tokens.size()) {
            return tokens.back();
        }
        return tokens[pos];
    }

    bool isAtEnd(int offset = 0) const {
        return index + offset >= tokens.size() || tokens[index + offset].type == END_OF_FILE;
    }

    bool check(TokenType type, int offset = 0) const {
        return !isAtEnd(offset) && peek(offset).type == type;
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
        return consume();
    }

    void enterScope() { scopeStack.emplace_back(); }

    void exitScope() {
        if (!scopeStack.empty()) {
            scopeStack.pop_back();
        }
    }

    VarInfo* declareVar(const std::string& name, const VarInfo& info) {
        if (scopeStack.empty()) {
            enterScope();
        }
        auto& scope = scopeStack.back();
        auto result = scope.emplace(name, info);
        if (!result.second) {
            result.first->second = info;
        }
        return &result.first->second;
    }

    VarInfo* lookup(const std::string& name) {
        for (auto it = scopeStack.rbegin(); it != scopeStack.rend(); ++it) {
            auto found = it->find(name);
            if (found != it->end()) {
                return &found->second;
            }
        }
        return nullptr;
    }

    std::string nextTemp() {
        return "%t" + std::to_string(++currentFunc->tempCounter);
    }

    std::string nextLabel(const std::string& prefix) {
        return prefix + std::to_string(++currentFunc->labelCounter);
    }

    std::string nextStaticName(const std::string& base) {
        std::ostringstream ss;
        ss << "@.static.";
        if (currentFunc && !currentFunc->name.empty()) {
            ss << currentFunc->name << ".";
        }
        ss << base << "." << ++staticVarCounter;
        return ss.str();
    }

    void ensureBlock() {
        if (currentFunc->currentLabel.empty()) {
            currentFunc->currentLabel = "entry";
            currentFunc->body << "entry:\n";
        }
    }

    void emit(const std::string& line) {
        if (capturing) {
            captureStream << "  " << line << '\n';
            return;
        }
        ensureBlock();
        currentFunc->body << "  " << line << '\n';
    }

    void beginCapture() {
        capturing = true;
        captureStream.str("");
        captureStream.clear();
    }

    std::string endCapture() {
        capturing = false;
        std::string text = captureStream.str();
        captureStream.str("");
        captureStream.clear();
        return text;
    }

    std::string emitAlloca(const std::string& type) {
        std::string reg = nextTemp();
        currentFunc->entryPrep << "  " << reg << " = alloca " << type << '\n';
        return reg;
    }

    void switchBlock(const std::string& label) {
        if (!currentFunc->blockTerminated && !currentFunc->currentLabel.empty()) {
            emit("br label %" + label);
        }
        currentFunc->currentLabel = label;
        currentFunc->blockTerminated = false;
        currentFunc->body << label << ":\n";
    }

    void terminateWith(const std::string& line) {
        emit(line);
        currentFunc->blockTerminated = true;
    }

    IRValue makeConstInt(int value) {
        return IRValue{std::to_string(value), "i32", true, value};
    }

    IRValue makeConstBool(bool value) {
        return IRValue{value ? "true" : "false", "i1", true, value ? 1 : 0};
    }

    IRValue castToBool(IRValue value) {
        if (value.type == "i1") {
            return value;
        }
        if (value.isConst) {
            return makeConstBool(value.constValue != 0);
        }
        std::string reg = nextTemp();
        emit(reg + " = icmp ne i32 " + value.reg + ", 0");
        return IRValue{reg, "i1"};
    }

    IRValue castToInt(IRValue value) {
        if (value.type == "i32") {
            return value;
        }
        if (value.type == "i1") {
            if (value.isConst) {
                return makeConstInt(value.constValue);
            }
            std::string reg = nextTemp();
            emit(reg + " = zext i1 " + value.reg + " to i32");
            return IRValue{reg, "i32"};
        }
        return value;
    }

    bool isFuncDefStart(int offset = 0) const {
        Token t0 = peek(offset);
        Token t1 = peek(offset + 1);
        Token t2 = peek(offset + 2);
        if (t0.type == VOIDTK) {
            return t1.type == IDENFR && t2.type == LPARENT;
        }
        if (t0.type == INTTK) {
            return t1.type == IDENFR && t2.type == LPARENT && t1.value != "main";
        }
        return false;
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

    void parseCompUnit() {
        while (isDeclStart()) {
            parseGlobalDecl();
        }
        while (isFuncDefStart()) {
            parseFuncDef();
        }
        if (check(INTTK) && peek(1).type == MAINTK) {
            parseMainFuncDef();
        }
    }

    void parseGlobalDecl() {
        bool isConst = match(CONSTTK);
        match(STATICTK);
        expect(INTTK);
        parseGlobalDef(isConst);
        while (match(COMMA)) {
            parseGlobalDef(isConst);
        }
        expect(SEMICN);
    }

    std::vector<int> parseArrayDimensions() {
        std::vector<int> dims;
        while (match(LBRACK)) {
            int len = parseConstExp();
            expect(RBRACK);
            if (len <= 0) {
                len = 1;
            }
            dims.push_back(len);
        }
        return dims;
    }

    int totalSize(const std::vector<int>& dims) {
        int size = 1;
        for (int d : dims) {
            size *= d;
        }
        return std::max(1, size);
    }

    int computeStride(const std::vector<int>& dims, int level) {
        int stride = 1;
        for (size_t i = level; i < dims.size(); ++i) {
            stride *= std::max(1, dims[i]);
        }
        return std::max(1, stride);
    }

    int computeConstOffset(const VarInfo& info, const std::vector<int>& indices) {
        if (info.dimensions.empty()) {
            return 0;
        }
        if (indices.size() != info.dimensions.size()) {
            return -1;
        }
        int stride = info.arraySize;
        int offset = 0;
        for (size_t i = 0; i < indices.size(); ++i) {
            int dim = std::max(1, info.dimensions[i]);
            stride /= dim;
            int idx = indices[i];
            if (idx < 0 || idx >= dim) {
                return -1;
            }
            offset += idx * stride;
        }
        return offset;
    }

    std::string emitArrayElementPtr(const VarInfo& info, int linearIndex) {
        std::string gep = nextTemp();
        emit(gep + " = getelementptr inbounds [" + std::to_string(info.arraySize) + " x i32], ["
             + std::to_string(info.arraySize) + " x i32]* " + info.ptr + ", i32 0, i32 "
             + std::to_string(linearIndex));
        return gep;
    }

    void zeroInitializeArray(VarInfo& info) {
        for (int i = 0; i < info.arraySize; ++i) {
            std::string ptr = emitArrayElementPtr(info, i);
            emit("store i32 0, i32* " + ptr);
        }
    }

    void applyConstMetadata(VarInfo* target, const VarInfo& source) {
        if (!target) {
            return;
        }
        target->hasConstValue = source.hasConstValue;
        target->constValue = source.constValue;
        target->hasConstInit = source.hasConstInit;
        target->constInitValues = source.constInitValues;
    }

    void parseConstArrayInitRecursive(std::vector<int>& values,
                                      const std::vector<int>& dims,
                                      int level,
                                      int stride,
                                      int& index) {
        if (dims.empty()) {
            int value = parseConstScalarInitValue();
            if (!values.empty()) {
                values[0] = value;
            }
            return;
        }
        if (level >= static_cast<int>(dims.size())) {
            int value = parseConstScalarInitValue();
            if (index < static_cast<int>(values.size())) {
                values[index] = value;
            }
            ++index;
            return;
        }
        int childStride = stride / std::max(1, dims[level]);
        if (match(LBRACE)) {
            int blockStart = index;
            if (!check(RBRACE)) {
                while (true) {
                    parseConstArrayInitRecursive(values, dims, level + 1, childStride, index);
                    if (!match(COMMA) || check(RBRACE)) {
                        break;
                    }
                }
            }
            expect(RBRACE);
            int target = blockStart + stride;
            if (index < target) {
                index = target;
            }
        } else {
            parseConstArrayInitRecursive(values, dims, level + 1, childStride, index);
        }
    }

    void parseConstArrayInit(std::vector<int>& values, const std::vector<int>& dims) {
        int index = 0;
        int stride = computeStride(dims, 0);
        parseConstArrayInitRecursive(values, dims, 0, stride, index);
    }

    void parseRuntimeArrayInitRecursive(VarInfo& info,
                                        int level,
                                        int stride,
                                        int& index) {
        if (level >= static_cast<int>(info.dimensions.size())) {
            IRValue value = parseScalarInitValue();
            value = castToInt(value);
            if (index < info.arraySize) {
                std::string gep = emitArrayElementPtr(info, index);
                emit("store i32 " + value.reg + ", i32* " + gep);
                if (info.isConst && info.hasConstInit) {
                    if (value.isConst) {
                        info.constInitValues[index] = value.constValue;
                    } else {
                        info.hasConstInit = false;
                        info.constInitValues.clear();
                    }
                }
            }
            ++index;
            return;
        }
        int childStride = stride / std::max(1, info.dimensions[level]);
        if (match(LBRACE)) {
            int blockStart = index;
            if (!check(RBRACE)) {
                while (true) {
                    parseRuntimeArrayInitRecursive(info, level + 1, childStride, index);
                    if (!match(COMMA) || check(RBRACE)) {
                        break;
                    }
                }
            }
            expect(RBRACE);
            int target = blockStart + stride;
            if (index < target) {
                index = target;
            }
        } else {
            parseRuntimeArrayInitRecursive(info, level + 1, childStride, index);
        }
    }

    void parseRuntimeArrayInit(VarInfo& info) {
        int index = 0;
        int stride = computeStride(info.dimensions, 0);
        if (info.isConst) {
            info.constInitValues.assign(info.arraySize, 0);
            info.hasConstInit = true;
        }
        parseRuntimeArrayInitRecursive(info, 0, stride == 0 ? info.arraySize : stride, index);
    }

    IRValue parseScalarInitValue() {
        if (match(LBRACE)) {
            IRValue value = parseScalarInitValue();
            expect(RBRACE);
            return value;
        }
        return parseExp();
    }

    int parseConstScalarInitValue() {
        if (match(LBRACE)) {
            int value = parseConstScalarInitValue();
            expect(RBRACE);
            return value;
        }
        return parseConstExp();
    }

    void parseGlobalDef(bool isConst) {
        Token ident = expect(IDENFR);
        std::vector<int> dims = parseArrayDimensions();
        int size = totalSize(dims);
        VarInfo info;
        info.name = ident.value;
        info.ptr = "@" + ident.value;
        info.isConst = isConst;
        info.isArray = !dims.empty();
        info.isGlobal = true;
        info.arraySize = size;
        info.dimensions = dims;
        if (match(ASSIGN)) {
            if (dims.empty()) {
                int value = parseConstScalarInitValue();
                globalsIR << "@" << ident.value << " = global i32 " << value << "\n";
                if (isConst) {
                    info.hasConstValue = true;
                    info.constValue = value;
                }
            } else {
                std::vector<int> values(size, 0);
                parseConstArrayInit(values, dims);
                globalsIR << "@" << ident.value << " = global [" << size << " x i32] [";
                for (int i = 0; i < size; ++i) {
                    if (i > 0) {
                        globalsIR << ", ";
                    }
                    globalsIR << "i32 " << values[i];
                }
                globalsIR << "]\n";
                if (isConst) {
                    info.hasConstInit = true;
                    info.constInitValues = values;
                }
            }
        } else {
            if (dims.empty()) {
                globalsIR << "@" << ident.value << " = global i32 0\n";
                if (isConst) {
                    info.hasConstValue = true;
                    info.constValue = 0;
                }
            } else {
                globalsIR << "@" << ident.value << " = global [" << size << " x i32] zeroinitializer\n";
                if (isConst) {
                    info.hasConstInit = true;
                    info.constInitValues.assign(size, 0);
                }
            }
        }
        VarInfo* stored = declareVar(ident.value, info);
        applyConstMetadata(stored, info);
    }

    void parseLocalDecl() {
        bool isConst = false;
        bool isStatic = false;
        while (true) {
            bool consumed = false;
            if (!isConst && match(CONSTTK)) {
                isConst = true;
                consumed = true;
            }
            if (!isStatic && match(STATICTK)) {
                isStatic = true;
                consumed = true;
            }
            if (!consumed) {
                break;
            }
        }
        expect(INTTK);
        parseLocalDef(isConst, isStatic);
        while (match(COMMA)) {
            parseLocalDef(isConst, isStatic);
        }
        expect(SEMICN);
    }

    void parseLocalDef(bool isConst, bool isStatic) {
        Token ident = expect(IDENFR);
        std::vector<int> dims = parseArrayDimensions();
        int size = totalSize(dims);
        VarInfo info;
        info.name = ident.value;
        info.isConst = isConst;
        info.isArray = !dims.empty();
        info.isGlobal = isStatic;
        info.dimensions = dims;
        info.arraySize = size;
        bool hasInit = match(ASSIGN);
        if (isStatic) {
            info.ptr = nextStaticName(info.name);
            if (info.isArray) {
                std::vector<int> values(size, 0);
                if (hasInit) {
                    parseConstArrayInit(values, dims);
                }
                globalsIR << info.ptr << " = internal global [" << size << " x i32] ";
                if (hasInit) {
                    globalsIR << "[";
                    for (int i = 0; i < size; ++i) {
                        if (i > 0) {
                            globalsIR << ", ";
                        }
                        globalsIR << "i32 " << values[i];
                    }
                    globalsIR << "]\n";
                } else {
                    globalsIR << "zeroinitializer\n";
                }
                if (info.isConst) {
                    info.hasConstInit = true;
                    info.constInitValues = values;
                }
            } else {
                int initValue = 0;
                if (hasInit) {
                    initValue = parseConstScalarInitValue();
                }
                globalsIR << info.ptr << " = internal global i32 " << initValue << "\n";
                if (info.isConst) {
                    info.hasConstValue = true;
                    info.constValue = initValue;
                }
            }
            VarInfo* stored = declareVar(ident.value, info);
            applyConstMetadata(stored, info);
            return;
        }
        if (info.isArray) {
            info.ptr = emitAlloca("[" + std::to_string(size) + " x i32]");
        } else {
            info.ptr = emitAlloca("i32");
        }
        VarInfo* stored = declareVar(ident.value, info);
        if (hasInit) {
            if (info.isArray) {
                zeroInitializeArray(info);
                parseRuntimeArrayInit(info);
            } else {
                IRValue value = parseScalarInitValue();
                value = castToInt(value);
                emit("store i32 " + value.reg + ", i32* " + info.ptr);
                if (info.isConst) {
                    info.hasConstValue = value.isConst;
                    if (value.isConst) {
                        info.constValue = value.constValue;
                    }
                }
            }
        } else if (info.isConst) {
            if (info.isArray) {
                zeroInitializeArray(info);
                info.hasConstInit = true;
                info.constInitValues.assign(size, 0);
            } else {
                info.hasConstValue = true;
                info.constValue = 0;
                emit("store i32 0, i32* " + info.ptr);
            }
        }
        applyConstMetadata(stored, info);
    }

    SymbolKind parseFuncType() {
        if (match(VOIDTK)) {
            return SymbolKind::VoidFunc;
        }
        expect(INTTK);
        return SymbolKind::IntFunc;
    }

    void parseFuncDef() {
        SymbolKind kind = parseFuncType();
        Token ident = expect(IDENFR);
        expect(LPARENT);
        std::vector<ParamInfo> params;
        if (!check(RPARENT)) {
            params = parseFuncFParams();
        }
        expect(RPARENT);
        functionKinds[ident.value] = kind;
        beginFunction(ident.value, kind, params);
        parseBlock(false);
        endFunction();
    }

    void parseMainFuncDef() {
        expect(INTTK);
        expect(MAINTK);
        expect(LPARENT);
        expect(RPARENT);
        functionKinds["main"] = SymbolKind::IntFunc;
        beginFunction("main", SymbolKind::IntFunc, {});
        parseBlock(false);
        endFunction();
    }

    std::vector<ParamInfo> parseFuncFParams() {
        std::vector<ParamInfo> params;
        params.push_back(parseFuncFParam());
        while (match(COMMA)) {
            params.push_back(parseFuncFParam());
        }
        return params;
    }

    ParamInfo parseFuncFParam() {
        expect(INTTK);
        Token ident = expect(IDENFR);
        ParamInfo param;
        param.name = ident.value;
        if (match(LBRACK)) {
            expect(RBRACK);
            param.isArray = true;
            while (match(LBRACK)) {
                int len = parseConstExp();
                expect(RBRACK);
                if (len <= 0) {
                    len = 1;
                }
                param.dimensions.push_back(len);
            }
        }
        return param;
    }

    void beginFunction(const std::string& name, SymbolKind kind, const std::vector<ParamInfo>& params) {
        funcHolder = std::make_unique<FunctionContext>();
        currentFunc = funcHolder.get();
        currentFunc->name = name;
        currentFunc->returnKind = kind;
        currentFunc->currentLabel = "entry";
        currentFunc->body << "entry:\n";
        std::ostringstream header;
        header << "define " << (kind == SymbolKind::VoidFunc ? "void" : "i32") << " @" << name << "(";
        for (size_t i = 0; i < params.size(); ++i) {
            if (i > 0) {
                header << ", ";
            }
            header << (params[i].isArray ? "i32*" : "i32") << " %arg" << i;
        }
        header << ") {\n";
        currentFunc->header = header.str();
        enterScope();
        for (size_t i = 0; i < params.size(); ++i) {
            const ParamInfo& param = params[i];
            VarInfo info;
            info.name = param.name;
            info.isArray = param.isArray;
            info.dimensions = param.dimensions;
            info.arraySize = totalSize(param.dimensions);
            if (param.isArray) {
                info.ptr = "%arg" + std::to_string(i);
                info.isPointerParam = true;
            } else {
                std::string allocaPtr = emitAlloca("i32");
                currentFunc->entryPrep << "  store i32 %arg" << i << ", i32* " << allocaPtr << '\n';
                info.ptr = allocaPtr;
            }
            declareVar(param.name, info);
        }
        if (kind == SymbolKind::IntFunc) {
            currentFunc->returnSlot = emitAlloca("i32");
            currentFunc->entryPrep << "  store i32 0, i32* " << currentFunc->returnSlot << '\n';
        }
    }

    void endFunction() {
        if (!currentFunc) {
            return;
        }
        if (!currentFunc->blockTerminated) {
            if (currentFunc->returnKind == SymbolKind::VoidFunc) {
                terminateWith("ret void");
            } else {
                std::string reg = nextTemp();
                emit(reg + " = load i32, i32* " + currentFunc->returnSlot);
                terminateWith("ret i32 " + reg);
            }
        }
        std::string body = currentFunc->body.str();
        std::string prep = currentFunc->entryPrep.str();
        const std::string label = "entry:\n";
        size_t pos = body.find(label);
        if (pos != std::string::npos) {
            pos += label.size();
            body.insert(pos, prep);
        } else {
            body = label + prep + body;
        }
        std::ostringstream composed;
        composed << currentFunc->header;
        composed << body;
        composed << "}\n\n";
        functionsIR.push_back(composed.str());
        exitScope();
        currentFunc = nullptr;
        funcHolder.reset();
    }

    void parseBlock(bool createScope) {
        expect(LBRACE);
        if (createScope) {
            enterScope();
        }
        while (!check(RBRACE) && !isAtEnd()) {
            parseBlockItem();
        }
        expect(RBRACE);
        if (createScope) {
            exitScope();
        }
    }

    void parseBlockItem() {
        if (isDeclStart()) {
            parseLocalDecl();
        } else {
            parseStmt();
        }
    }

    void parseStmt() {
        if (check(LBRACE)) {
            parseBlock(true);
            return;
        }
        if (match(IFTK)) {
            expect(LPARENT);
            IRValue cond = parseCond();
            cond = castToBool(cond);
            expect(RPARENT);
            std::string thenLabel = nextLabel("if.then");
            std::string elseLabel = nextLabel("if.else");
            std::string endLabel = nextLabel("if.end");
            terminateWith("br i1 " + cond.reg + ", label %" + thenLabel + ", label %" + elseLabel);
            switchBlock(thenLabel);
            parseStmt();
            if (!currentFunc->blockTerminated) {
                emit("br label %" + endLabel);
                currentFunc->blockTerminated = true;
            }
            switchBlock(elseLabel);
            if (match(ELSETK)) {
                parseStmt();
            }
            if (!currentFunc->blockTerminated) {
                emit("br label %" + endLabel);
                currentFunc->blockTerminated = true;
            }
            switchBlock(endLabel);
            return;
        }
        if (match(FORTK)) {
            parseForStmtFull();
            return;
        }
        if (match(BREAKTK)) {
            expect(SEMICN);
            if (!currentFunc->breakTargets.empty()) {
                terminateWith("br label %" + currentFunc->breakTargets.back());
            }
            return;
        }
        if (match(CONTINUETK)) {
            expect(SEMICN);
            if (!currentFunc->continueTargets.empty()) {
                terminateWith("br label %" + currentFunc->continueTargets.back());
            }
            return;
        }
        if (match(RETURNTK)) {
            if (currentFunc->returnKind == SymbolKind::VoidFunc) {
                if (!check(SEMICN)) {
                    parseExp();
                }
                expect(SEMICN);
                terminateWith("ret void");
            } else {
                IRValue value;
                if (!check(SEMICN)) {
                    value = parseExp();
                } else {
                    value = makeConstInt(0);
                }
                value = castToInt(value);
                expect(SEMICN);
                emit("store i32 " + value.reg + ", i32* " + currentFunc->returnSlot);
                terminateWith("ret i32 " + value.reg);
            }
            return;
        }
        if (match(PRINTFTK)) {
            parsePrintf();
            return;
        }
        if (match(SEMICN)) {
            return;
        }
        std::size_t backup = index;
        if (check(IDENFR)) {
            std::size_t pos = index;
            bool isAssign = false;
            int bracket = 0;
            while (pos < tokens.size()) {
                TokenType type = tokens[pos].type;
                if (type == LBRACK) {
                    ++bracket;
                } else if (type == RBRACK) {
                    --bracket;
                } else if (type == ASSIGN && bracket == 0) {
                    isAssign = true;
                    break;
                } else if ((type == SEMICN || type == RPARENT || type == COMMA) && bracket == 0) {
                    break;
                }
                ++pos;
            }
            if (isAssign) {
                auto lval = parseLVal();
                expect(ASSIGN);
                IRValue value = parseExp();
                value = castToInt(value);
                emit("store i32 " + value.reg + ", i32* " + lval.ptr);
                expect(SEMICN);
                return;
            }
        }
        index = backup;
        IRValue value = parseExp();
        (void)value;
        expect(SEMICN);
    }

    void parseForStmtFull() {
        expect(LPARENT);
        if (!check(SEMICN)) {
            parseForStmt();
        }
        expect(SEMICN);
        std::string condLabel = nextLabel("for.cond");
        std::string bodyLabel = nextLabel("for.body");
        std::string stepLabel = nextLabel("for.step");
        std::string endLabel = nextLabel("for.end");
        switchBlock(condLabel);
        if (!check(SEMICN)) {
            IRValue cond = parseCond();
            cond = castToBool(cond);
            expect(SEMICN);
            terminateWith("br i1 " + cond.reg + ", label %" + bodyLabel + ", label %" + endLabel);
        } else {
            expect(SEMICN);
            emit("br label %" + bodyLabel);
            currentFunc->blockTerminated = true;
        }
        bool hasStep = false;
        std::string stepCode;
        if (!check(RPARENT)) {
            beginCapture();
            parseForStmt();
            stepCode = endCapture();
            hasStep = true;
        }
        expect(RPARENT);
        switchBlock(bodyLabel);
        currentFunc->breakTargets.push_back(endLabel);
        currentFunc->continueTargets.push_back(stepLabel);
        parseStmt();
        currentFunc->breakTargets.pop_back();
        currentFunc->continueTargets.pop_back();
        if (!currentFunc->blockTerminated) {
            emit("br label %" + stepLabel);
            currentFunc->blockTerminated = true;
        }
        switchBlock(stepLabel);
        if (hasStep) {
            currentFunc->body << stepCode;
        }
        emit("br label %" + condLabel);
        currentFunc->blockTerminated = true;
        switchBlock(endLabel);
    }

    void parseForStmt() {
        auto lval = parseLVal();
        expect(ASSIGN);
        IRValue value = parseExp();
        value = castToInt(value);
        emit("store i32 " + value.reg + ", i32* " + lval.ptr);
        while (match(COMMA)) {
            lval = parseLVal();
            expect(ASSIGN);
            value = parseExp();
            value = castToInt(value);
            emit("store i32 " + value.reg + ", i32* " + lval.ptr);
        }
    }

    IRValue parseExp() { return parseAddExp(); }

    IRValue parseCond() { return parseLOrExp(); }

    IRValue parseLOrExp() {
        IRValue left = parseLAndExp();
        while (match(OR)) {
            left = castToBool(left);
            std::string rhsLabel = nextLabel("lor.rhs");
            std::string endLabel = nextLabel("lor.end");
            std::string lhsLabel = currentFunc->currentLabel;
            terminateWith("br i1 " + left.reg + ", label %" + endLabel + ", label %" + rhsLabel);
            switchBlock(rhsLabel);
            IRValue right = parseLAndExp();
            right = castToBool(right);
            if (!currentFunc->blockTerminated) {
                emit("br label %" + endLabel);
                currentFunc->blockTerminated = true;
            }
            std::string rhsExitLabel = currentFunc->currentLabel;
            switchBlock(endLabel);
            std::string phi = nextTemp();
            emit(phi + " = phi i1 [ true, %" + lhsLabel + " ], [ " + right.reg + ", %" + rhsExitLabel + " ]");
            left = IRValue{phi, "i1"};
        }
        return left;
    }

    IRValue parseLAndExp() {
        IRValue left = parseEqExp();
        while (match(AND)) {
            left = castToBool(left);
            std::string rhsLabel = nextLabel("land.rhs");
            std::string endLabel = nextLabel("land.end");
            std::string lhsLabel = currentFunc->currentLabel;
            terminateWith("br i1 " + left.reg + ", label %" + rhsLabel + ", label %" + endLabel);
            switchBlock(rhsLabel);
            IRValue right = parseEqExp();
            right = castToBool(right);
            if (!currentFunc->blockTerminated) {
                emit("br label %" + endLabel);
                currentFunc->blockTerminated = true;
            }
            std::string rhsExitLabel = currentFunc->currentLabel;
            switchBlock(endLabel);
            std::string phi = nextTemp();
            emit(phi + " = phi i1 [ false, %" + lhsLabel + " ], [ " + right.reg + ", %" + rhsExitLabel + " ]");
            left = IRValue{phi, "i1"};
        }
        return left;
    }

    IRValue parseEqExp() {
        IRValue left = parseRelExp();
        while (check(EQL) || check(NEQ)) {
            Token op = consume();
            IRValue right = parseRelExp();
            left = emitCompare(op, left, right);
        }
        return left;
    }

    IRValue parseRelExp() {
        IRValue left = parseAddExp();
        while (check(LSS) || check(LEQ) || check(GRE) || check(GEQ)) {
            Token op = consume();
            IRValue right = parseAddExp();
            left = emitCompare(op, left, right);
        }
        return left;
    }

    IRValue emitCompare(const Token& op, IRValue left, IRValue right) {
        left = castToInt(left);
        right = castToInt(right);
        std::string predicate;
        switch (op.type) {
            case LSS:
                predicate = "slt";
                break;
            case LEQ:
                predicate = "sle";
                break;
            case GRE:
                predicate = "sgt";
                break;
            case GEQ:
                predicate = "sge";
                break;
            case EQL:
                predicate = "eq";
                break;
            case NEQ:
                predicate = "ne";
                break;
            default:
                predicate = "eq";
                break;
        }
        if (left.isConst && right.isConst) {
            bool value = false;
            switch (op.type) {
                case LSS:
                    value = left.constValue < right.constValue;
                    break;
                case LEQ:
                    value = left.constValue <= right.constValue;
                    break;
                case GRE:
                    value = left.constValue > right.constValue;
                    break;
                case GEQ:
                    value = left.constValue >= right.constValue;
                    break;
                case EQL:
                    value = left.constValue == right.constValue;
                    break;
                case NEQ:
                    value = left.constValue != right.constValue;
                    break;
                default:
                    value = left.constValue == right.constValue;
                    break;
            }
            return makeConstBool(value);
        }
        std::string reg = nextTemp();
        emit(reg + " = icmp " + predicate + " i32 " + left.reg + ", " + right.reg);
        return IRValue{reg, "i1"};
    }

    IRValue parseAddExp() {
        IRValue left = parseMulExp();
        while (check(PLUS) || check(MINU)) {
            Token op = consume();
            IRValue right = parseMulExp();
            left = emitBinary(op, left, right);
        }
        return left;
    }

    IRValue parseMulExp() {
        IRValue left = parseUnaryExp();
        while (check(MULT) || check(DIV) || check(MOD)) {
            Token op = consume();
            IRValue right = parseUnaryExp();
            left = emitBinary(op, left, right);
        }
        return left;
    }

    IRValue emitBinary(const Token& op, IRValue left, IRValue right) {
        left = castToInt(left);
        right = castToInt(right);
        std::string inst;
        switch (op.type) {
            case PLUS:
                inst = "add";
                break;
            case MINU:
                inst = "sub";
                break;
            case MULT:
                inst = "mul";
                break;
            case DIV:
                inst = "sdiv";
                break;
            case MOD:
                inst = "srem";
                break;
            default:
                inst = "add";
                break;
        }
        if (left.isConst && right.isConst) {
            int lhs = left.constValue;
            int rhs = right.constValue;
            bool valid = true;
            int result = 0;
            switch (op.type) {
                case PLUS:
                    result = lhs + rhs;
                    break;
                case MINU:
                    result = lhs - rhs;
                    break;
                case MULT:
                    result = lhs * rhs;
                    break;
                case DIV:
                    if (rhs == 0) {
                        valid = false;
                    } else {
                        result = lhs / rhs;
                    }
                    break;
                case MOD:
                    if (rhs == 0) {
                        valid = false;
                    } else {
                        result = lhs % rhs;
                    }
                    break;
                default:
                    result = lhs + rhs;
                    break;
            }
            if (valid) {
                return makeConstInt(result);
            }
        }
        std::string reg = nextTemp();
        emit(reg + " = " + inst + " i32 " + left.reg + ", " + right.reg);
        return IRValue{reg, "i32"};
    }

    IRValue parseUnaryExp() {
        if (check(PLUS) || check(MINU) || check(NOT)) {
            Token op = consume();
            IRValue operand = parseUnaryExp();
            if (op.type == PLUS) {
                return operand;
            }
            if (op.type == MINU) {
                operand = castToInt(operand);
                if (operand.isConst) {
                    return makeConstInt(-operand.constValue);
                }
                std::string reg = nextTemp();
                emit(reg + " = sub i32 0, " + operand.reg);
                return IRValue{reg, "i32"};
            }
            operand = castToBool(operand);
            if (operand.isConst) {
                return makeConstBool(!operand.constValue);
            }
            std::string reg = nextTemp();
            emit(reg + " = xor i1 " + operand.reg + ", true");
            return IRValue{reg, "i1"};
        }
        if (check(IDENFR) && peek(1).type == LPARENT) {
            Token ident = consume();
            expect(LPARENT);
            std::vector<IRValue> args;
            if (!check(RPARENT)) {
                args.push_back(parseExp());
                while (match(COMMA)) {
                    args.push_back(parseExp());
                }
            }
            expect(RPARENT);
            SymbolKind kind = SymbolKind::IntFunc;
            auto it = functionKinds.find(ident.value);
            if (it != functionKinds.end()) {
                kind = it->second;
            }
            if (kind == SymbolKind::VoidFunc) {
                std::ostringstream call;
                call << "call void @" << ident.value << "(";
                for (size_t i = 0; i < args.size(); ++i) {
                    if (i > 0) {
                        call << ", ";
                    }
                    IRValue arg = args[i];
                    if (arg.type == "i1" || arg.type == "i32") {
                        arg = castToInt(arg);
                    }
                    call << arg.type << " " << arg.reg;
                }
                call << ")";
                emit(call.str());
                return makeConstInt(0);
            }
            std::string reg = nextTemp();
            std::ostringstream call;
            call << reg << " = call i32 @" << ident.value << "(";
            for (size_t i = 0; i < args.size(); ++i) {
                if (i > 0) {
                    call << ", ";
                }
                IRValue arg = args[i];
                if (arg.type == "i1" || arg.type == "i32") {
                    arg = castToInt(arg);
                }
                call << arg.type << " " << arg.reg;
            }
            call << ")";
            emit(call.str());
            return IRValue{reg, "i32"};
        }
        return parsePrimaryExp();
    }

    IRValue parsePrimaryExp() {
        if (match(LPARENT)) {
            IRValue value = parseExp();
            expect(RPARENT);
            return value;
        }
        if (check(IDENFR)) {
            auto lval = parseLVal(false);
            if (lval.hasConstValue) {
                return makeConstInt(lval.constValue);
            }
            bool isArrayBase = lval.info && lval.info->isArray && lval.indices.empty();
            if (isArrayBase) {
                return decayArrayToPointer(lval);
            }
            std::string ptr = materializePointer(lval);
            std::string reg = nextTemp();
            emit(reg + " = load i32, i32* " + ptr);
            return IRValue{reg, "i32"};
        }
        Token num = expect(INTCON);
        return makeConstInt(stringToInt(num.value));
    }

    struct LValResult {
        std::string name;
        VarInfo* info{nullptr};
        std::vector<IRValue> indices;
        bool pointerReady{false};
        std::string ptr;
        bool indicesConst{true};
        std::vector<int> indexConstValues;
        bool hasConstValue{false};
        int constValue{0};
    };

    IRValue decayArrayToPointer(LValResult& result) {
        if (!result.info) {
            std::string ptr = materializePointer(result);
            return IRValue{ptr, "i32*"};
        }
        if (result.info->isPointerParam) {
            return IRValue{result.info->ptr, "i32*"};
        }
        std::string arrayPtr = materializePointer(result);
        std::string decay = nextTemp();
        emit(decay + " = getelementptr inbounds [" + std::to_string(result.info->arraySize) + " x i32], ["
             + std::to_string(result.info->arraySize) + " x i32]* " + arrayPtr + ", i32 0, i32 0");
        return IRValue{decay, "i32*"};
    }

    std::string materializePointer(LValResult& result) {
        if (result.pointerReady) {
            return result.ptr;
        }
        if (!result.info) {
            result.ptr = "@" + result.name;
        } else if (result.info->isArray && !result.indices.empty()) {
            if (result.info->isPointerParam) {
                std::string base = result.info->ptr;
                for (const IRValue& idx : result.indices) {
                    std::string gep = nextTemp();
                    emit(gep + " = getelementptr inbounds i32, i32* " + base + ", i32 " + idx.reg);
                    base = gep;
                }
                result.ptr = base;
            } else {
                IRValue offset = computeArrayOffset(*result.info, result.indices);
                std::string gep = nextTemp();
                emit(gep + " = getelementptr inbounds [" + std::to_string(result.info->arraySize) + " x i32], ["
                     + std::to_string(result.info->arraySize) + " x i32]* " + result.info->ptr + ", i32 0, i32 "
                     + offset.reg);
                result.ptr = gep;
            }
        } else if (result.info) {
            result.ptr = result.info->ptr;
        } else {
            result.ptr = "@" + result.name;
        }
        result.pointerReady = true;
        return result.ptr;
    }

    LValResult parseLVal(bool requirePointer = true) {
        Token ident = expect(IDENFR);
        VarInfo* info = lookup(ident.value);
        LValResult result;
        result.name = ident.value;
        result.info = info;
        while (match(LBRACK)) {
            IRValue idx = parseExp();
            if (!idx.isConst) {
                result.indicesConst = false;
            } else {
                result.indexConstValues.push_back(idx.constValue);
            }
            idx = castToInt(idx);
            expect(RBRACK);
            result.indices.push_back(idx);
        }
        if (info && info->isConst) {
            if (!info->isArray && result.indices.empty() && info->hasConstValue) {
                result.hasConstValue = true;
                result.constValue = info->constValue;
            } else if (info->isArray && !result.indices.empty() && result.indicesConst && info->hasConstInit) {
                int offset = computeConstOffset(*info, result.indexConstValues);
                if (offset >= 0 && offset < static_cast<int>(info->constInitValues.size())) {
                    result.hasConstValue = true;
                    result.constValue = info->constInitValues[offset];
                }
            }
        }
        if (requirePointer || !result.hasConstValue) {
            materializePointer(result);
        }
        return result;
    }

    IRValue computeArrayOffset(const VarInfo& info, const std::vector<IRValue>& indices) {
        int stride = info.arraySize;
        IRValue acc = makeConstInt(0);
        bool hasValue = false;
        for (size_t i = 0; i < indices.size(); ++i) {
            int dim = 1;
            if (i < info.dimensions.size() && info.dimensions[i] > 0) {
                dim = info.dimensions[i];
            }
            stride = stride / dim;
            IRValue idx = castToInt(indices[i]);
            if (stride != 1) {
                if (idx.isConst) {
                    idx = makeConstInt(idx.constValue * std::max(1, stride));
                } else {
                    std::string term = nextTemp();
                    emit(term + " = mul i32 " + idx.reg + ", " + std::to_string(std::max(1, stride)));
                    idx = IRValue{term, "i32"};
                }
            }
            if (!hasValue) {
                acc = idx;
                hasValue = true;
            } else {
                if (acc.isConst && idx.isConst) {
                    acc = makeConstInt(acc.constValue + idx.constValue);
                } else {
                    std::string add = nextTemp();
                    emit(add + " = add i32 " + acc.reg + ", " + idx.reg);
                    acc = IRValue{add, "i32"};
                }
            }
        }
        if (!hasValue) {
            return makeConstInt(0);
        }
        return acc;
    }

    void parsePrintf() {
        expect(LPARENT);
        Token literal = expect(STRCON);
        std::vector<IRValue> args;
        while (match(COMMA)) {
            args.push_back(parseExp());
        }
        expect(RPARENT);
        expect(SEMICN);
        emitPrintf(literal.value, args);
    }

    void emitPrintf(const std::string& rawLiteral, const std::vector<IRValue>& args) {
        std::string literal = rawLiteral;
        if (!literal.empty() && literal.front() == '"' && literal.back() == '"') {
            literal = literal.substr(1, literal.size() - 2);
        }
        size_t argIndex = 0;
        std::string segment;
        for (size_t i = 0; i < literal.size(); ++i) {
            if (literal[i] == '%' && i + 1 < literal.size() && literal[i + 1] == 'd' && argIndex < args.size()) {
                emitStringSegment(segment);
                segment.clear();
                IRValue value = castToInt(args[argIndex++]);
                emit("call void @putint(i32 " + value.reg + ")");
                ++i;
            } else {
                segment.push_back(literal[i]);
            }
        }
        emitStringSegment(segment);
        while (argIndex < args.size()) {
            IRValue value = castToInt(args[argIndex++]);
            emit("call void @putint(i32 " + value.reg + ")");
        }
    }

    void emitStringSegment(const std::string& segment) {
        if (segment.empty()) {
            return;
        }
        EscapedString escaped = escapeStringLiteral(segment);
        StringLiteral literal;
        literal.name = "@.str" + std::to_string(stringLiterals.size());
        literal.payload = escaped.payload;
        literal.length = escaped.length;
        stringLiterals.push_back(literal);
       std::string ptr = nextTemp();
       emit(ptr + " = getelementptr inbounds [" + std::to_string(literal.length) + " x i8], ["
           + std::to_string(literal.length) + " x i8]* " + literal.name + ", i64 0, i64 0");
        emit("call void @putstr(i8* " + ptr + ")");
    }

    int parseConstExp() { return parseConstAddExp(); }

    int parseConstAddExp() {
        int value = parseConstMulExp();
        while (check(PLUS) || check(MINU)) {
            Token op = consume();
            int rhs = parseConstMulExp();
            if (op.type == PLUS) {
                value += rhs;
            } else {
                value -= rhs;
            }
        }
        return value;
    }

    int parseConstMulExp() {
        int value = parseConstUnaryExp();
        while (check(MULT) || check(DIV) || check(MOD)) {
            Token op = consume();
            int rhs = parseConstUnaryExp();
            if (op.type == MULT) {
                value *= rhs;
            } else if (op.type == DIV) {
                if (rhs != 0) {
                    value /= rhs;
                }
            } else {
                if (rhs != 0) {
                    value %= rhs;
                }
            }
        }
        return value;
    }

    int parseConstPrimaryExp() {
        if (match(LPARENT)) {
            int value = parseConstExp();
            expect(RPARENT);
            return value;
        }
        if (check(IDENFR)) {
            return parseConstLVal();
        }
        Token num = expect(INTCON);
        return stringToInt(num.value);
    }

    int parseConstUnaryExp() {
        if (check(PLUS) || check(MINU) || check(NOT)) {
            Token op = consume();
            int value = parseConstUnaryExp();
            if (op.type == MINU) {
                return -value;
            }
            if (op.type == NOT) {
                return value == 0 ? 1 : 0;
            }
            return value;
        }
        return parseConstPrimaryExp();
    }

    int parseConstLVal() {
        Token ident = expect(IDENFR);
        VarInfo* info = lookup(ident.value);
        std::vector<int> indices;
        while (match(LBRACK)) {
            int idx = parseConstExp();
            expect(RBRACK);
            indices.push_back(idx);
        }
        if (!info) {
            return 0;
        }
        if (!info->isArray) {
            if (indices.empty() && info->hasConstValue) {
                return info->constValue;
            }
            return 0;
        }
        if (!info->hasConstInit || info->constInitValues.size() != static_cast<size_t>(info->arraySize)) {
            return 0;
        }
        if (indices.size() != info->dimensions.size()) {
            return 0;
        }
        int offset = computeConstOffset(*info, indices);
        if (offset >= 0 && offset < info->arraySize) {
            return info->constInitValues[offset];
        }
        return 0;
    }

    void registerBuiltins() {
        functionKinds["getint"] = SymbolKind::IntFunc;
        functionKinds["putint"] = SymbolKind::VoidFunc;
        functionKinds["putstr"] = SymbolKind::VoidFunc;
        functionKinds["putch"] = SymbolKind::VoidFunc;
    }

    void flushModule() {
        std::ofstream out(outputFilename);
        if (!out.is_open()) {
            return;
        }
        out << "; ModuleID = 'SysY'\n";
        out << "source_filename = \"testfile.txt\"\n\n";
        out << "declare i32 @getint()\n";
        out << "declare void @putint(i32)\n";
        out << "declare void @putch(i32)\n";
        out << "declare void @putstr(i8*)\n\n";
        out << globalsIR.str() << '\n';
        for (const auto& literal : stringLiterals) {
            out << literal.name << " = private unnamed_addr constant [" << literal.length
                << " x i8] c\"" << literal.payload << "\"\n";
        }
        out << '\n';
        for (const auto& func : functionsIR) {
            out << func;
        }
    }
};

LLVMIRGenerator::LLVMIRGenerator(const std::vector<Token>& tokens, ErrorHandler& errorHandler)
    : impl_(std::make_unique<Impl>(tokens, errorHandler)) {}

LLVMIRGenerator::~LLVMIRGenerator() = default;

void LLVMIRGenerator::generate(const std::string& filename) {
    impl_->generate(filename);
}

} // namespace backend

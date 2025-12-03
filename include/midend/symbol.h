#pragma once

#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace midend {

enum class SymbolKind {
    ConstInt,
    ConstIntArray,
    Int,
    IntArray,
    StaticInt,
    StaticIntArray,
    IntFunc,
    VoidFunc
};

std::string symbolKindToString(SymbolKind kind);

bool isConstKind(SymbolKind kind);
bool isArrayKind(SymbolKind kind);
bool isStaticKind(SymbolKind kind);
bool isFunctionKind(SymbolKind kind);

struct SymbolInfo {
    std::string name;
    SymbolKind kind{SymbolKind::Int};
    int scopeId{0};
    int declLine{0};
    bool exportable{true};
    std::vector<bool> paramIsArray; // Only used for functions
};

class SymbolTable {
public:
    SymbolTable();

    int enterScope();
    void exitScope();
    int currentScopeId() const;

    // Returns <symbol pointer, inserted?>. When inserted is false the symbol already exists in current scope.
    std::pair<SymbolInfo*, bool> declare(const std::string& name,
                                         SymbolKind kind,
                                         int line,
                                         bool exportable);

    const SymbolInfo* lookup(const std::string& name) const;
    const SymbolInfo* lookupInCurrentScope(const std::string& name) const;

    void setFunctionParams(SymbolInfo* functionSymbol, const std::vector<bool>& paramIsArray);

    void writeToFile(const std::string& filename) const;

private:
    struct ScopeRecord {
        int id{0};
        std::vector<std::shared_ptr<SymbolInfo>> orderedSymbols;
        std::unordered_map<std::string, std::shared_ptr<SymbolInfo>> symbolMap;
    };

    std::vector<ScopeRecord> scopes_;
    std::vector<std::size_t> scopeStack_;
    int nextScopeId_;
};

} // namespace midend

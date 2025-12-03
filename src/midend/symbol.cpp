#include "../../include/midend/symbol.h"

#include <algorithm>
#include <fstream>

namespace midend {

std::string symbolKindToString(SymbolKind kind) {
    switch (kind) {
        case SymbolKind::ConstInt:
            return "ConstInt";
        case SymbolKind::ConstIntArray:
            return "ConstIntArray";
        case SymbolKind::Int:
            return "Int";
        case SymbolKind::IntArray:
            return "IntArray";
        case SymbolKind::StaticInt:
            return "StaticInt";
        case SymbolKind::StaticIntArray:
            return "StaticIntArray";
        case SymbolKind::IntFunc:
            return "IntFunc";
        case SymbolKind::VoidFunc:
            return "VoidFunc";
        default:
            return "Unknown";
    }
}

bool isConstKind(SymbolKind kind) {
    return kind == SymbolKind::ConstInt || kind == SymbolKind::ConstIntArray;
}

bool isArrayKind(SymbolKind kind) {
    return kind == SymbolKind::ConstIntArray || kind == SymbolKind::IntArray ||
           kind == SymbolKind::StaticIntArray;
}

bool isStaticKind(SymbolKind kind) {
    return kind == SymbolKind::StaticInt || kind == SymbolKind::StaticIntArray;
}

bool isFunctionKind(SymbolKind kind) {
    return kind == SymbolKind::IntFunc || kind == SymbolKind::VoidFunc;
}

SymbolTable::SymbolTable() : nextScopeId_(1) {}

int SymbolTable::enterScope() {
    ScopeRecord record;
    record.id = nextScopeId_++;
    scopes_.push_back(std::move(record));
    scopeStack_.push_back(scopes_.size() - 1);
    return scopes_.back().id;
}

void SymbolTable::exitScope() {
    if (!scopeStack_.empty()) {
        scopeStack_.pop_back();
    }
}

int SymbolTable::currentScopeId() const {
    if (scopeStack_.empty()) {
        return 0;
    }
    return scopes_[scopeStack_.back()].id;
}

std::pair<SymbolInfo*, bool> SymbolTable::declare(const std::string& name,
                                                  SymbolKind kind,
                                                  int line,
                                                  bool exportable) {
    if (scopeStack_.empty()) {
        enterScope();
    }
    ScopeRecord& scope = scopes_[scopeStack_.back()];
    auto iter = scope.symbolMap.find(name);
    if (iter != scope.symbolMap.end()) {
        return {iter->second.get(), false};
    }

    auto symbol = std::make_shared<SymbolInfo>();
    symbol->name = name;
    symbol->kind = kind;
    symbol->scopeId = scope.id;
    symbol->declLine = line;
    symbol->exportable = exportable;

    scope.symbolMap[name] = symbol;
    scope.orderedSymbols.push_back(symbol);

    return {symbol.get(), true};
}

const SymbolInfo* SymbolTable::lookup(const std::string& name) const {
    for (auto it = scopeStack_.rbegin(); it != scopeStack_.rend(); ++it) {
        const ScopeRecord& scope = scopes_[*it];
        auto iter = scope.symbolMap.find(name);
        if (iter != scope.symbolMap.end()) {
            return iter->second.get();
        }
    }
    return nullptr;
}

const SymbolInfo* SymbolTable::lookupInCurrentScope(const std::string& name) const {
    if (scopeStack_.empty()) {
        return nullptr;
    }
    const ScopeRecord& scope = scopes_[scopeStack_.back()];
    auto iter = scope.symbolMap.find(name);
    if (iter != scope.symbolMap.end()) {
        return iter->second.get();
    }
    return nullptr;
}

void SymbolTable::setFunctionParams(SymbolInfo* functionSymbol, const std::vector<bool>& paramIsArray) {
    if (functionSymbol) {
        functionSymbol->paramIsArray = paramIsArray;
    }
}

void SymbolTable::writeToFile(const std::string& filename) const {
    std::ofstream out(filename);
    if (!out.is_open()) {
        return;
    }

    std::vector<const ScopeRecord*> ordered;
    ordered.reserve(scopes_.size());
    for (const auto& scope : scopes_) {
        ordered.push_back(&scope);
    }
    std::sort(ordered.begin(), ordered.end(), [](const ScopeRecord* lhs, const ScopeRecord* rhs) {
        return lhs->id < rhs->id;
    });

    for (const ScopeRecord* scope : ordered) {
        for (const auto& symbol : scope->orderedSymbols) {
            if (!symbol->exportable) {
                continue;
            }
            out << scope->id << ' ' << symbol->name << ' ' << symbolKindToString(symbol->kind) << '\n';
        }
    }
}

} // namespace midend

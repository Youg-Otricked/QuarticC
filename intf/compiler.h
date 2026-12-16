#ifndef COMPILER_H
#define COMPILER_H
#include "errors.h"
#include "main.h"
#include "nodes.h"
#include "token.h"
#include <bit>
#include <functional>
#include <list>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <variant>
#include <vector>
#ifdef ENABLE_LLVM
#include <llvm/IR/DIBuilder.h>
#include <llvm/IR/DebugInfoMetadata.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/Intrinsics.h>
#include <llvm/IR/IntrinsicsX86.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>
#include <llvm/Support/FileSystem.h>
#include <llvm/Support/raw_ostream.h>
#endif
#if defined(_WIN32) || defined(_WIN64)
#include <print>
#endif
inline std::unordered_map<uint32_t, llvm::DIFile*> debug_files;
extern bool isHeader;
extern uint64_t invokeCounter;
bool isCharInSet(char, const std::string&);
inline int levenshteinDistance(const std::string& a, const std::string& b) { // hehe fancy word
    std::vector<int> prev(b.size() + 1);
    std::vector<int> curr(b.size() + 1);
    for (size_t j = 0; j <= b.size(); j++) prev[j] = static_cast<int>(j);
    for (size_t i = 1; i <= a.size(); i++) {
        curr[0] = static_cast<int>(i);
        for (size_t j = 1; j <= b.size(); j++) {
            int cost = a[i - 1] == b[j - 1] ? 0 : 1;
            curr[j] = std::min({curr[j - 1] + 1, prev[j] + 1, prev[j - 1] + cost});
        }
        std::swap(prev, curr);
    }
    return prev[b.size()];
}
std::string trim(const std::string& str);
template <typename T, typename V> T* safe_get(V& variant) {
    auto ptr_to_ptr = std::get_if<T*>(&variant);
    if (ptr_to_ptr != nullptr) { return *ptr_to_ptr; }
    return nullptr;
}
#ifdef ENABLE_LLVM
struct AsmOp {
    bool isRW;
    bool isOutput;
    int index;
    char kind;
};
struct FunctionSignature {
    llvm::FunctionType* type;
    std::vector<llvm::Value*> defaultValues;
};
class LLVMCompiler {
  public:
    std::string to_snake_case(std::string_view name, bool scream) {
        std::string result;
        result.reserve(name.size());
        for (size_t i = 0; i < name.size(); ++i) {
            unsigned char c = static_cast<unsigned char>(name[i]);
            if (!name.contains("_") && c != std::tolower(c) && i != 0) { result += '_'; }
            result += static_cast<char>(scream ? std::toupper(c) : std::tolower(c));
        }
        return result;
    }
    std::string to_pascal_case(std::string_view name) {
        std::string result;
        result.reserve(name.size());
        bool capitalize = true;
        for (size_t i = 0; i < name.size(); ++i) {
            unsigned char c = static_cast<unsigned char>(name[i]);
            if (c == '_') {
                capitalize = true;
                continue;
            }
            bool word_boundary = i > 0 && std::islower(static_cast<unsigned char>(name[i - 1])) && std::isupper(c);
            bool acronym_boundary = i > 1 && std::isupper(static_cast<unsigned char>(name[i - 1])) && std::isupper(c) && i + 1 < name.size() &&
                                    std::islower(static_cast<unsigned char>(name[i + 1]));
            if (word_boundary || acronym_boundary) { capitalize = true; }
            if (capitalize) {
                result += static_cast<char>(std::toupper(c));
                capitalize = false;
            } else {
                result += static_cast<char>(std::tolower(c));
            }
        }
        return result;
    }
    void add_var_warning(std::string name, Position& pos, bool scream) {
        std::string converted = to_snake_case(name, scream);
        if (converted != name) {
            warn("var-casing", pos,
                 (scream ? ("Constant '" + name + "' is not in SCREAMING_SNAKE_CASE") : ("Variable '" + name + "' is not in snake_case.")),
                 "QC-WC01");
            if (getWarningLevel("var-casing") != run::WarningLevel::Disabled && getWarningLevel("var-casing") != run::WarningLevel::None) {
                cg_help(pos, "Consider '" + converted + "' instead.", converted);
                cg_insight(scream ? "C^4 uses SCREAMING_SNAKE_CASE for constants as it is common across almost all languages."
                                  : "C^4 uses snake_case for variables because it is distinct from all of the other casing conventions allowing "
                                    "quick discerning between functions and variables.");
            }
        }
    }
    void add_type_warning(std::string name, Position& pos) {
        std::string converted = to_pascal_case(name);
        if (converted != name) {
            warn("type-casing", pos, "Usertype '" + name + "' is not in PascalCase.", "QC-WC01");
            if (getWarningLevel("type-casing") != run::WarningLevel::Disabled && getWarningLevel("type-casing") != run::WarningLevel::None) {
                cg_help(pos, "Consider '" + converted + "' instead.", converted);
                cg_insight("C^4 uses PascalCase for user types because that is the standard casing for almost every programming language.");
            }
        }
    }
    run::RunConfig config;
    const std::unordered_set<std::string> core = {"unreachable-code",   "missing-return",     "null-deref",          "asm-clobber-stack-pointer",
                                                  "fn-conflict",        "fn-redecl",          "default-member",      "truncation",
                                                  "implicit-int-float", "constant-condition", "signed-unsigned-cast"};
    const std::unordered_set<std::string> extra = {"large-by-value",  "float-equal",       "auto",       "shadow",
                                                   "implicit-extend", "array-param-decay", "empty-body", "empty-catch"};
    const std::unordered_set<std::string> pedantic = {"struct-like-class", "type-casing", "var-casing"};
    run::WarningLevel getWarningLevel(const std::string& warningClass) {
        auto level = config.warnings[warningClass];
        if (level != run::WarningLevel::Disabled) return level;
        if (core.contains(warningClass)) {
            level = config.warnings["core"];
            if (level != run::WarningLevel::Disabled) return level;
        }
        if (extra.contains(warningClass)) {
            level = config.warnings["extra"];
            if (level != run::WarningLevel::Disabled) return level;
        }
        if (pedantic.contains(warningClass)) {
            level = config.warnings["pedantic"];
            if (level != run::WarningLevel::Disabled) return level;
        }
        return config.warnings["all"];
    }
    void warn(const std::string& warningClass, const Position& pos, const std::string& error_text, const std::string& error_code) {
        run::WarningLevel level = getWarningLevel(warningClass);
        if (level == run::WarningLevel::Warning) {
            cg_warn(pos, error_text + " [-W" + warningClass + "]", error_code);
        } else if (level == run::WarningLevel::Error) {
            cg_error(pos, error_text + " [-E" + warningClass + "]", error_code);
        }
    }
    llvm::LLVMContext& context;
    llvm::Module* module;
    llvm::IRBuilder<>* builder;
    std::string baseTypeName(const std::string& mangled) {
        size_t angle = mangled.find('<');
        if (angle == std::string::npos) return mangled;
        int depth = 0;
        size_t end = angle;
        for (size_t i = angle; i < mangled.size(); i++) {
            if (mangled[i] == '<')
                depth++;
            else if (mangled[i] == '>') {
                depth--;
                if (depth == 0) {
                    end = i + 1;
                    break;
                }
            }
        }
        return mangled.substr(0, angle) + mangled.substr(end);
    }
    llvm::Constant* getStringConstant(const std::string& str) {
        llvm::Constant* stringConstant = llvm::ConstantDataArray::getString(context, str, true);
        llvm::GlobalVariable* globalString = new llvm::GlobalVariable(*module, stringConstant->getType(), true, llvm::GlobalValue::PrivateLinkage,
                                                                      stringConstant, ".qc.str");
        llvm::Constant* zero = llvm::ConstantInt::get(builder->getInt32Ty(), 0);
        llvm::SmallVector<llvm::Constant*, 2> indices = {zero, zero};
        return llvm::ConstantExpr::getInBoundsGetElementPtr(stringConstant->getType(), globalString, indices);
    }
    llvm::Type* getLargestUType(UserTypeInfo& info) {
        size_t size = 0;
        auto& DL = module->getDataLayout();
        for (UnionMember& field : info.members) {
            field.type = resolveTypeName(field.type, false);
            llvm::Type* ty = llvmTypeFor(field.type);
            if (!ty) {
                cg_error(info.pos, "unknow type: " + field.type, "QC-U001");
                size = 1;
                continue;
            }
            size_t sz = DL.getTypeAllocSize(ty);
            if (sz > size) size = sz;
        }
        return llvm::ArrayType::get(builder->getIntNTy(8), size);
    }
    llvm::Type* getLargestRUType(UserTypeInfo& info) {
        size_t size = 0;
        auto& DL = module->getDataLayout();
        for (StructField& field : info.fields) {
            field.type = resolveTypeName(field.type, false);
            llvm::Type* ty = llvmTypeFor(field.type);
            if (!ty) {
                cg_error(info.pos, "unknow type: " + field.type, "QC-RU01");
                size = 1;
                continue;
            }
            size_t sz = DL.getTypeAllocSize(ty);
            if (sz > size) size = sz;
        }
        return llvm::ArrayType::get(builder->getIntNTy(8), size);
    }
    std::vector<llvm::Type*> getLargestPatternType(UserTypeInfo& info) {
        std::vector<size_t> sizes;
        auto& DL = module->getDataLayout();
        for (PatternValue& value : info.patternInfo.patterns) {
            for (int i = 0; i < value.tags.size(); i++) {
                if (i >= sizes.size()) { sizes.push_back(0); }
                value.tags[i] = resolveTypeName(value.tags[i]);
                llvm::Type* ty = llvmTypeFor(value.tags[i]);
                if (!ty) {
                    cg_error(info.pos, "unknow type: " + value.tags[i], "QC-PT05");
                    sizes.back() = 1;
                    continue;
                }
                size_t sz = DL.getTypeAllocSize(ty);
                if (sz > sizes.back()) sizes.back() = sz;
            }
            for (int i = 0; i < value.structFields.size(); i++) {
                if (i >= sizes.size()) { sizes.push_back(0); }
                value.structFields[i].type = resolveTypeName(value.structFields[i].type);
                llvm::Type* ty = llvmTypeFor(value.structFields[i].type);
                if (!ty) {
                    cg_error(info.pos, "unknow type: " + value.structFields[i].type, "QC-PT05");
                    sizes.back() = 1;
                    continue;
                }
                size_t sz = DL.getTypeAllocSize(ty);
                if (sz > sizes.back()) sizes.back() = sz;
            }
        }
        std::vector<llvm::Type*> res = {builder->getInt32Ty()};
        for (size_t size : sizes) { res.push_back(llvm::ArrayType::get(builder->getIntNTy(8), size)); }
        return res;
    }
    std::vector<llvm::Type*> getLargestDiscriminantType(UserTypeInfo& info) {
        std::vector<size_t> sizes;
        auto& DL = module->getDataLayout();
        for (EnumEntry& entry : info.enumEntries) {
            for (int i = 0; i < entry.tags.size(); i++) {
                if (i >= sizes.size()) { sizes.push_back(0); }
                entry.tags[i] = resolveTypeName(entry.tags[i]);
                llvm::Type* ty = llvmTypeFor(entry.tags[i]);
                if (!ty) {
                    cg_error(info.pos, "unknow type: " + entry.tags[i], "QC-EM05");
                    sizes.back() = 1;
                    continue;
                }
                size_t sz = DL.getTypeAllocSize(ty);
                if (sz > sizes.back()) sizes.back() = sz;
            }
        }
        std::vector<llvm::Type*> res = {llvmTypeFor(info.enumType)};
        for (size_t size : sizes) { res.push_back(llvm::ArrayType::get(builder->getIntNTy(8), size)); }
        return res;
    }
    llvm::Type* generateUnion(const std::string& name, UserTypeInfo& info) {
        if (!info.generics.empty()) return nullptr;
        std::vector<std::string> savedNamespaceStack = namespaceStack;
        namespaceStack.clear();
        size_t pos = 0;
        size_t last_pos = 0;
        while ((pos = name.find("::", last_pos)) != std::string::npos) {
            namespaceStack.push_back(name.substr(last_pos, pos - last_pos));
            last_pos = pos + 2;
        }
        auto it = unionTypes.find(resolveTypeName(name));
        if (it == unionTypes.end()) {
            namespaceStack = savedNamespaceStack;
            return nullptr;
        }
        llvm::StructType* ty = it->second;
        if (ty->isOpaque()) ty->setBody({builder->getInt32Ty(), getLargestUType(info)});
        namespaceStack = savedNamespaceStack;
        return ty;
    }
    llvm::Type* generateRawUnion(const std::string& name, UserTypeInfo& info) {
        if (!info.generics.empty()) return nullptr;
        std::vector<std::string> savedNamespaceStack = namespaceStack;
        namespaceStack.clear();
        size_t pos = 0;
        size_t last_pos = 0;
        while ((pos = name.find("::", last_pos)) != std::string::npos) {
            namespaceStack.push_back(name.substr(last_pos, pos - last_pos));
            last_pos = pos + 2;
        }
        auto it = rawUnionTypes.find(resolveTypeName(name));
        if (it == rawUnionTypes.end()) {
            namespaceStack = savedNamespaceStack;
            return nullptr;
        }
        llvm::StructType* ty = it->second;
        if (ty->isOpaque()) ty->setBody(getLargestRUType(info));
        namespaceStack = savedNamespaceStack;
        return ty;
    }
    llvm::Type* generatePattern(const std::string& name, UserTypeInfo& info) {
        std::vector<std::string> savedNamespaceStack = namespaceStack;
        namespaceStack.clear();
        size_t pos = 0;
        size_t last_pos = 0;
        while ((pos = name.find("::", last_pos)) != std::string::npos) {
            namespaceStack.push_back(name.substr(last_pos, pos - last_pos));
            last_pos = pos + 2;
        }
        auto it = patternTypes.find(resolveTypeName(name));
        if (it == patternTypes.end()) {
            namespaceStack = savedNamespaceStack;
            return nullptr;
        }
        llvm::StructType* ty = it->second;
        if (ty->isOpaque()) ty->setBody(getLargestPatternType(info));
        namespaceStack = savedNamespaceStack;
        return ty;
    }
    llvm::Type* generateEnum(const std::string& name, UserTypeInfo& info) {
        if (!info.generics.empty()) return nullptr;
        std::vector<std::string> savedNamespaceStack = namespaceStack;
        namespaceStack.clear();
        size_t pos = 0;
        size_t last_pos = 0;
        while ((pos = name.find("::", last_pos)) != std::string::npos) {
            namespaceStack.push_back(name.substr(last_pos, pos - last_pos));
            last_pos = pos + 2;
        }
        auto it = enumTypes.find(resolveTypeName(name));
        if (it == enumTypes.end()) {
            namespaceStack = savedNamespaceStack;
            return nullptr;
        }
        llvm::StructType* ty = it->second;
        if (ty->isOpaque()) ty->setBody(getLargestDiscriminantType(info));
        namespaceStack = savedNamespaceStack;
        return ty;
    }
    void setupDebugFunction(llvm::Function* function, const std::string& name, const Position& pos) {
        if (!config.debug_symbols || !diBuilder) return;
        auto opt = get_original_line_no(SourceManager::instance().get_file_name(pos.file_id), pos.file_id, pos.line);
        uint64_t line = opt.has_value() ? opt.value() + 1 : 0;
        auto* subroutineType = diBuilder->createSubroutineType(diBuilder->getOrCreateTypeArray({}));
        currentSubprogram = diBuilder->createFunction(getDebugFile(pos.file_id), name, function->getName(), getDebugFile(pos.file_id), line,
                                                      subroutineType, line, llvm::DINode::FlagZero, llvm::DISubprogram::SPFlagDefinition);
        function->setSubprogram(currentSubprogram);
    }
    void setDebugLocation(const Position& pos) {
        if (!config.debug_symbols || !diBuilder || !currentSubprogram) return;
        auto opt = get_original_line_no(SourceManager::instance().get_file_name(pos.file_id), pos.file_id, pos.line);
        uint64_t line = opt.has_value() ? opt.value() + 1 : 0;
        uint64_t column = 0;
        builder->SetCurrentDebugLocation(llvm::DILocation::get(context, line, column, currentSubprogram));
    }
    void createUserTypes();
    static bool isIndirectType(const std::string& t) { return !t.empty() && (t.back() == '*' || t.back() == '&'); }
    void generateStruct(const std::string& mapKey, UserTypeInfo& info);
    void generateClass(const std::string& mapKey, UserTypeInfo& info);
    llvm::DISubprogram* currentSubprogram = nullptr;
    llvm::DIBuilder* diBuilder = nullptr;
    llvm::DICompileUnit* compileUnit = nullptr;
    llvm::DIFile* getDebugFile(uint32_t file_id) {
        if (!config.debug_symbols || !diBuilder) return nullptr;
        if (auto it = debug_files.find(file_id); it != debug_files.end()) return it->second;
        const auto& path = SourceManager::instance().get_file_name(file_id);
        auto* file = diBuilder->createFile(path, "");
        debug_files[file_id] = file;
        return file;
    }
    LLVMCompiler(std::unordered_map<std::string, UserTypeInfo>& userTys, llvm::Module* mod, llvm::LLVMContext& ctx, llvm::DIBuilder* diBuilder,
                 llvm::DICompileUnit* diUnit, bool is_main = false);
    std::vector<CTError> compile(StatementsNode* root, std::unordered_map<std::string, FunctionSignature> visibleFunctionSignatures,
                                 std::unordered_map<std::string, FuncDefNode*> visibleFunctionDefs,
                                 std::unordered_map<std::string, std::string> visibleArrayTypeStrings,
                                 std::unordered_map<std::string, int> visibleArrayLengths,
                                 std::unordered_map<std::string, std::string> visibleVarTypes,
                                 std::unordered_map<std::string, llvm::FunctionType*> visibleLambdaTypes,
                                 std::map<std::string, llvm::Function*> visibleSpecializedFunctions,
                                 std::unordered_map<std::string, llvm::GlobalVariable*> visibleGlobals);
    bool is_main;
    void cg_warn(const Position& pos, const std::string& msg, std::string code = "");
    void cg_error(const Position& pos, const std::string& msg, std::string code = "");
    void cg_note(const Position& pos, const std::string& msg, bool context = false) {
        if (errors.empty()) return;
        errors.back().notes.emplace_back(pos, msg, context);
    }
    void cg_help(const Position& pos, const std::string& msg, std::optional<std::string> replacement = std::nullopt) {
        if (errors.empty()) return;
        errors.back().helps.emplace_back(pos, msg, std::move(replacement));
    }
    void cg_insight(const std::string& msg) {
        if (errors.empty()) return;
        errors.back().insights.emplace_back(msg);
    }
    std::vector<CTError> errors;
    llvm::BasicBlock* currentBreakBB = nullptr;
    llvm::BasicBlock* currentContinueBB = nullptr;
    llvm::BasicBlock* currentValueBreakBB = nullptr;
    llvm::PHINode* currentMergeValue = nullptr;
    std::unordered_map<std::string, std::vector<size_t>> genericMethodIndices;
    bool isEnumType(llvm::Type* ty, std::string* outName = nullptr) {
        auto* st = llvm::dyn_cast<llvm::StructType>(ty);
        if (!st || st->isLiteral()) return false;

        std::string name = st->getName().str();
        auto it = enumTypes.find(name);
        if (it == enumTypes.end()) return false;

        if (outName) *outName = name;
        return true;
    }
    bool isRawUnionType(llvm::Type* ty, std::string* outName = nullptr) {
        auto* st = llvm::dyn_cast<llvm::StructType>(ty);
        if (!st || st->isLiteral()) return false;
        std::string name = st->getName().str();
        auto it = rawUnionTypes.find(name);
        if (it == rawUnionTypes.end()) return false;

        if (outName) *outName = name;
        return true;
    }

    bool isUnionType(llvm::Type* ty, std::string* outName = nullptr) {
        auto* st = llvm::dyn_cast<llvm::StructType>(ty);
        if (!st || st->isLiteral()) return false;
        std::string name = st->getName().str();
        auto it = unionTypes.find(name);
        if (it == unionTypes.end()) return false;

        if (outName) *outName = name;
        return true;
    }
    bool canBeError(llvm::Value* v) {
        llvm::StructType* st = llvm::dyn_cast<llvm::StructType>(v->getType());
        return st && st->getNumElements() > 0 && st->getElementType(0)->isIntegerTy();
    }
    std::unordered_map<std::string, std::pair<llvm::BasicBlock*, size_t>> all_labels;
    std::unordered_map<std::string, std::pair<llvm::BasicBlock*, size_t>> scope_labels;
    std::unordered_map<std::string, UserTypeInfo>& userTypes;
    std::string getMethodReturnTypeName(const std::string& typeName, const std::string& methodName) {
        auto it = userTypes.find(baseTypeName(typeName));
        if (it == userTypes.end()) return "";
        std::string returnType;
        for (auto& method : it->second.classMethods) {
            if (method.name_tok.value == methodName) {
                if (method.return_types.empty()) return "";
                returnType = method.return_types[0].value;
                break;
            }
        }
        if (returnType.empty()) return "";
        auto concreteParams = genericParamsFromName(typeName);
        auto& generics = it->second.generics;
        for (size_t i = 0; i < generics.size() && i < concreteParams.size(); ++i) {
            const std::string& genericName = generics[i].name;
            const std::string& concreteType = concreteParams[i];
            size_t pos = 0;
            while ((pos = returnType.find(genericName, pos)) != std::string::npos) {
                size_t end = pos + genericName.size();
                bool leftOk = pos == 0 || !(std::isalnum(static_cast<unsigned char>(returnType[pos - 1])) || returnType[pos - 1] == '_');
                bool rightOk = end == returnType.size() || !(std::isalnum(static_cast<unsigned char>(returnType[end])) || returnType[end] == '_');
                if (leftOk && rightOk) {
                    returnType.replace(pos, genericName.size(), concreteType);
                    pos += concreteType.size();
                } else {
                    pos += genericName.size();
                }
            }
        }
        return returnType;
    }
    void generateVtable(const std::string& mapKey, UserTypeInfo* inf = nullptr) {
        if (vtables.count(mapKey)) return;
        auto& info = inf ? *inf : userTypes.at(mapKey);
        auto* ptrTy = llvm::PointerType::get(context, 0);
        std::vector<std::string> keys;
        std::vector<llvm::Constant*> fs;
        if (!info.baseClassName.empty()) {
            std::string baseKey = baseTypeName(info.baseClassName);
            if (userTypes.count(baseKey)) {
                generateVtable(info.baseClassName, &userTypes.at(baseKey));
                llvm::Constant* init = vtables[baseKey]->getInitializer();
                unsigned n = llvm::cast<llvm::ArrayType>(init->getType())->getNumElements();
                keys.resize(n);
                for (auto& [k, idx] : vtableSlotIndex[baseKey]) keys[idx] = k;
                for (unsigned i = 0; i < n; i++) fs.push_back(init->getAggregateElement(i));
            }
        }
        for (auto& m : info.classMethods) {
            if (m.is_static || m.is_constructor) continue;
            if (!m.is_virtual && !m.is_override) continue;
            std::string key = m.name_tok.value;
            for (auto& p : m.params) key += "_" + (p.signature.has_value() ? std::string("fn") : p.type.value);
            llvm::Constant* fn = module->getFunction(mapKey + "_" + key);
            if (!fn) fn = llvm::ConstantPointerNull::get(ptrTy);
            auto it = std::find(keys.begin(), keys.end(), key);
            if (m.is_override) {
                if (it == keys.end()) {
                    cg_error(m.name_tok.pos, "method marked 'override' but nothing to override", "QC-V002");
                    continue;
                }
                bool is_final = false;
                for (std::string c = info.baseClassName; !c.empty() && !is_final;) {
                    auto bi = userTypes.find(baseTypeName(c));
                    if (bi == userTypes.end()) break;
                    for (auto& bm : bi->second.classMethods) {
                        if (!bm.is_final) continue;
                        std::string bkey = bm.name_tok.value;
                        for (auto& p : bm.params) bkey += "_" + (p.signature.has_value() ? std::string("fn") : p.type.value);
                        if (bkey == key) {
                            is_final = true;
                            break;
                        }
                    }
                    c = bi->second.baseClassName;
                }
                if (is_final) {
                    cg_error(m.name_tok.pos, "cannot override final method '" + m.name_tok.value + "'", "QC-S097");
                    continue;
                }
                fs[it - keys.begin()] = fn;
            } else {
                if (it != keys.end()) {
                    cg_error(m.name_tok.pos, "'" + m.name_tok.value + "' is already virtual in a base class; did you mean 'override'?", "QC-V001");
                    continue;
                }
                keys.push_back(key);
                fs.push_back(fn);
            }
        }
        if (keys.empty()) return;
        auto* arr = llvm::ArrayType::get(ptrTy, fs.size());
        vtables[mapKey] = getOrCreateVtable(mapKey + "_vtable", arr, llvm::ConstantArray::get(arr, fs));
        for (size_t i = 0; i < keys.size(); i++) vtableSlotIndex[mapKey][keys[i]] = i;
    }
    std::unordered_map<std::string, std::pair<int, PatternValue>> patternValues;
    std::unordered_map<std::string, std::pair<std::string, std::vector<std::string>>> enumMemberInfo;
    std::unordered_map<std::string, llvm::StructType*> rawUnionTypes;
    std::unordered_map<std::string, llvm::StructType*> patternTypes;
    std::unordered_map<std::string, llvm::StructType*> enumTypes;
    std::unordered_map<std::string, std::string> typeAliases;
    std::unordered_map<std::string, llvm::StructType*> structTypes;
    std::unordered_map<std::string, llvm::StructType*> unionTypes;
    std::unordered_map<std::string, llvm::StructType*> classTypes;
    std::unordered_map<std::string, llvm::GlobalVariable*> vtables;
    std::unordered_map<std::string, std::unordered_map<std::string, int>> vtableSlotIndex;
    std::unordered_map<std::string, std::unordered_map<std::string, std::vector<llvm::Function*>>> classMethods;
    std::unordered_map<std::string, bool> genericClasses;
    std::unordered_map<std::string, bool> genericEnums;
    std::unordered_map<std::string, bool> genericStructs;
    std::unordered_map<std::string, bool> genericAliases;
    std::unordered_map<std::string, bool> genericRawUnions;
    std::unordered_map<std::string, bool> genericConcepts;
    std::unordered_map<std::string, bool> genericUnions;
    std::unordered_map<std::string, ConceptInfo> concepts;
    struct ModifierInfo {
        StatementsNode* onCall = nullptr;
        StatementsNode* onReturn = nullptr;
        StatementsNode* onUse = nullptr;
    };
    std::unordered_map<std::string, ModifierInfo> modifiers;
    std::unordered_map<std::string, llvm::Type*> currentGenericTypes;
    std::unordered_map<std::string, std::string> currentGenericTypeStrings;
    std::unordered_map<std::string, GenericType> currentNonTypeGenericValues;
    std::unordered_map<std::string, UserTypeInfo> substitutedUnions;
    llvm::Value* currentThis = nullptr;
    std::string currentClassName = "";
    std::vector<std::vector<StatementsNode*>> errdefersStack = {{}};
    std::vector<std::vector<StatementsNode*>> defersStack = {{}};
#define defers defersStack.back()
#define errdefers errdefersStack.back()
    std::string substituteGenerics(const std::string& typeStr) {
        size_t anglePos = typeStr.find('<');
        size_t suffix_start = anglePos;
        if (anglePos == std::string::npos) {
            size_t modifierPos = typeStr.find_first_of("*&[");
            std::string base = modifierPos == std::string::npos ? typeStr : typeStr.substr(0, modifierPos);
            std::string suffix = modifierPos == std::string::npos ? "" : typeStr.substr(modifierPos);
            base.erase(0, base.find_first_not_of(" "));
            base.erase(base.find_last_not_of(" ") + 1);
            auto typeIt = currentGenericTypeStrings.find(base);
            if (typeIt != currentGenericTypeStrings.end()) { base = typeIt->second; }
            auto nonTypeIt = currentNonTypeGenericValues.find(base);
            if (nonTypeIt != currentNonTypeGenericValues.end()) { base = nonTypeIt->second.name; }
            for (size_t i = 0; i < suffix.size();) {
                if (suffix[i] == '[') {
                    size_t end = suffix.find(']', i);
                    if (end == std::string::npos) { break; }
                    std::string size = suffix.substr(i + 1, end - i - 1);
                    std::string newSize = substituteGenerics(size);
                    suffix.replace(i + 1, end - i - 1, newSize);
                    i += newSize.size() + 2;
                } else {
                    i++;
                }
            }
            return base + suffix;
        }
        std::string baseName = typeStr.substr(0, anglePos);
        std::string inner = typeStr.substr(anglePos + 1, typeStr.rfind('>') - anglePos - 1);
        std::string suffix = typeStr.substr(typeStr.rfind('>') + 1); // catches trailing * & etc
        std::vector<std::string> args;
        int depth = 0;
        std::string current;
        for (char c : inner) {
            if (c == '<')
                depth++;
            else if (c == '>')
                depth--;
            else if (c == ',' && depth == 0) {
                args.push_back(current);
                current.clear();
                continue;
            }
            current += c;
        }
        if (!current.empty()) args.push_back(current);
        for (auto& arg : args) arg = substituteGenerics(arg);
        std::string result = baseName + "<";
        for (size_t i = 0; i < args.size(); i++) {
            if (i != 0) result += ",";
            result += args[i];
        }
        return result + ">" + suffix;
    }
    unsigned pointerSizeBits;
    bool fulfillsGenericConstraints(std::vector<GenericType> generics, std::vector<std::string> genericParams, Position pos = Position());
    UserTypeInfo generateGenericUnion(std::string unionName, UserTypeInfo unionInfo, std::vector<std::string> genericParams);
    llvm::StructType* generateGenericEnum(std::string enumName, UserTypeInfo enumInfo, std::vector<std::string> genericParams);
    llvm::StructType* generateGenericRawUnion(std::string runionName, UserTypeInfo runionInfo, std::vector<std::string> genericParams);
    ConceptInfo generateGenericConcept(std::string conceptName, UserTypeInfo conceptInfo, std::vector<std::string> genericParams);
    llvm::StructType* generateGenericClass(std::string className, UserTypeInfo classInfo, std::vector<std::string> genericParams);
    llvm::StructType* generateGenericStruct(std::string structName, UserTypeInfo structInfo, std::vector<std::string> genericParams);
    std::string generateGenericAlias(std::string aliasName, UserTypeInfo aliasInfo, std::vector<std::string> genericParams);
    std::unordered_map<std::string, llvm::GlobalVariable*> globals;
    std::unordered_map<std::string, FunctionSignature> functionSignatures;
    std::unordered_map<std::string, FuncDefNode*> functionDefs;
    std::vector<std::unordered_map<std::string, std::string>> arrayTypeStringsStack;
    std::vector<std::unordered_map<std::string, int>> arrayLengthsStack;
    std::vector<std::unordered_map<std::string, std::string>> varTypesStack;
    std::vector<std::unordered_map<std::string, std::vector<uint8_t>>> constsStack;
    std::vector<std::unordered_map<std::string, llvm::AllocaInst*>> localsStack;
    std::vector<std::unordered_map<std::string, bool>> volatileVarsStack;
    std::unordered_map<std::string, llvm::FunctionType*> lambdaTypes;
    int findUnionVariantTag(const std::string& unionName, llvm::Value* val);
    std::map<std::string, llvm::Function*> specializedFunctions;
    template <typename MapType> bool foundInStack(const std::vector<MapType>& stack, const std::string& key) {
        if (stack.empty()) return false;
        for (auto it = stack.rbegin(); it != stack.rend(); ++it) {
            if (it->find(key) != it->end()) { return true; }
        }
        return false;
    }
    unsigned getPtrSize() { return pointerSizeBits; }
#define hasVarType(name) foundInStack(varTypesStack, name)
#define hasLocal(name) foundInStack(localsStack, name)
#define hasArrayType(name) foundInStack(arrayTypeStringsStack, name)
#define hasArrayLength(name) foundInStack(arrayLengthsStack, name)
#define hasVolatileVar(name) foundInStack(volatileVarsStack, name)
#define hasConst(name) foundInStack(constsStack, name)
#define volatileVars (volatileVarsStack.back())
#define arrayLengths (arrayLengthsStack.back())
#define locals (localsStack.back())
#define varTypes (varTypesStack.back())
#define arrayTypeStrings (arrayTypeStringsStack.back())
#define consts (constsStack.back())
#define findLocal(name) findInStack(localsStack, name)
#define findVolatileVar(name) findInStack(volatileVarsStack, name)
#define findArrayLength(name) findInStack(arrayLengthsStack, name)
#define findVarType(name) findInStack(varTypesStack, name)
#define findArrayType(name) findInStack(arrayTypeStringsStack, name)
#define findConst(name) findInStack(constsStack, name)
    std::unordered_set<llvm::DILocalVariable*> debugVars; // why must i use this
    void insertDebugVar(llvm::Value* alloc, llvm::DILocalVariable* var, llvm::DILocation* loc) {
        if (!config.debug_symbols || !var) return;
        if (!debugVars.insert(var).second) return;
        diBuilder->insertDeclare(alloc, var, diBuilder->createExpression(), loc, builder->GetInsertBlock());
    }
    void enterScope() {
        if (defersStack.size() == 0) {
            all_labels = {};
            debugVars = {};
        }
        if (defersStack.size() <= 1) { scope_labels = {}; }
        defersStack.push_back({});
        errdefersStack.push_back({});
        localsStack.push_back({});
        arrayTypeStringsStack.push_back({});
        arrayLengthsStack.push_back({});
        varTypesStack.push_back({});
        volatileVarsStack.push_back({});
        constsStack.push_back({});
    }
    llvm::Value* valueIsError(llvm::Value* val) {
        if (canBeError(val)) {
            return builder->CreateICmpNE(llvm::ConstantInt::get(builder->getIntNTy(module->getDataLayout().getTypeAllocSizeInBits(
                                                                    llvm::cast<llvm::StructType>(val->getType())->getElementType(0))),
                                                                0),
                                         builder->CreateExtractValue(val, 0), "is_error");
        }
        return builder->getInt1(0);
    }
    int unionContainsType(llvm::Type* v, std::string unionName) {
        UserTypeInfo& ut = userTypes.find(baseTypeName(resolveTypeName(unionName)))->second;
        int i = 0;
        for (UnionMember& m : ut.members) {
            if (llvmTypeFor(m.type) == v) { return i; }
            ++i;
        }
        return -1;
    }
    llvm::Value* storeUnionPayload(llvm::Value* rhs, llvm::Value* unionVal, llvm::StructType* unionTy) {
        llvm::Type* storageTy = unionTy->getElementType(1);
        auto* storageArrTy = llvm::cast<llvm::ArrayType>(storageTy);
        llvm::Value* storage = builder->CreateAlloca(storageTy, nullptr, "union_payload");
        builder->CreateStore(llvm::ConstantAggregateZero::get(storageArrTy), storage);
        llvm::Value* src = builder->CreateAlloca(rhs->getType(), nullptr, "union_arg");
        builder->CreateStore(rhs, src);
        builder->CreateMemCpyInline(storage, llvm::MaybeAlign(), src, llvm::MaybeAlign(),
                                    llvm::ConstantInt::get(builder->getInt64Ty(), module->getDataLayout().getTypeStoreSize(rhs->getType())));
        llvm::Value* payload = builder->CreateLoad(storageTy, storage, "union_payload");
        unionVal = builder->CreateInsertValue(unionVal, payload, 1);
        return unionVal;
    }
    llvm::Value* remapUnion(llvm::Value* v, llvm::StructType* src, llvm::StructType* dst, const std::vector<unsigned>& map) {
        llvm::Value* tag = builder->CreateExtractValue(v, 0, "old_tag");
        llvm::Type* newTagTy = dst->getElementType(0);
        llvm::Value* newTag;
        bool identity = std::all_of(map.begin(), map.end(), [i = 0u](unsigned m) mutable { return m == i++; });
        if (identity) {
            newTag = builder->CreateZExtOrTrunc(tag, newTagTy);
        } else {
            std::vector<llvm::Constant*> elems;
            for (unsigned m : map) elems.push_back(llvm::ConstantInt::get(newTagTy, m));
            auto* arrTy = llvm::ArrayType::get(newTagTy, elems.size());
            auto* table = new llvm::GlobalVariable(*module, arrTy, true, llvm::GlobalValue::PrivateLinkage, llvm::ConstantArray::get(arrTy, elems),
                                                   "tagmap");
            auto* idx = builder->CreateZExtOrTrunc(tag, builder->getInt64Ty());
            auto* p = builder->CreateInBoundsGEP(arrTy, table, {builder->getInt64(0), idx});
            newTag = builder->CreateLoad(newTagTy, p, "new_tag");
        }
        auto* srcSlot = createEntryAlloca("remap_src", src);
        builder->CreateStore(v, srcSlot);
        auto* dstSlot = createEntryAlloca("remap_dst", dst);
        builder->CreateStore(llvm::Constant::getNullValue(dst), dstSlot);
        builder->CreateMemCpy(builder->CreateStructGEP(dst, dstSlot, 1), llvm::MaybeAlign(), builder->CreateStructGEP(src, srcSlot, 1),
                              llvm::MaybeAlign(), module->getDataLayout().getTypeAllocSizeInBits(src->getElementType(0)));
        builder->CreateStore(newTag, builder->CreateStructGEP(dst, dstSlot, 0));
        return builder->CreateLoad(dst, dstSlot);
    }
    std::optional<std::vector<unsigned>> unionTagMap(const std::vector<UnionMember>& srcMembers, const std::vector<UnionMember>& dstMembers) {
        std::vector<unsigned> map(srcMembers.size(), 0);
        for (size_t i = 1; i < srcMembers.size(); ++i) {
            bool found = false;
            for (size_t j = 0; j < dstMembers.size(); ++j) {
                if (resolveTypeName(srcMembers[i].type) == resolveTypeName(dstMembers[j].type)) {
                    map[i] = static_cast<unsigned>(j);
                    found = true;
                    break;
                }
            }
            if (!found) return std::nullopt;
        }
        return map;
    }
    [[gnu::noinline]]
    llvm::Value* emitCatch(CatchNode* node) {
        llvm::Value* v = emitExpr(node->value);
        if (!canBeError(v)) {
            cg_error(get_pos(node), "catch applied to a value that cannot be an error", "QC-CCH3");
            return v;
        }
        std::string unionName = "";
        bool isU = isUnionType(v->getType(), &unionName);
        llvm::Type* okTy = isU ? llvmTypeFor(userTypes.at(resolveTypeName(unionName)).members[0].type) : v->getType();
        llvm::AllocaInst* result = createEntryAlloca("catch.result", okTy);
        auto* errBB = llvm::BasicBlock::Create(context, "catch.err", currentFunction);
        auto* okBB = llvm::BasicBlock::Create(context, "catch.ok", currentFunction);
        auto* endBB = llvm::BasicBlock::Create(context, "catch.end", currentFunction);
        builder->CreateCondBr(valueIsError(v), errBB, okBB);
        builder->SetInsertPoint(errBB);
        enterScope();
        if (!node->catch_name.value.empty()) {
            std::string fullName = getCurrentNamespace().empty() ? node->catch_name.value : getCurrentNamespace() + "::" + node->catch_name.value;
            std::string qcType = resolveTypeName(getExpressionType(node->value), false);
            llvm::AllocaInst* alloc = createEntryAlloca(fullName, v->getType());
            builder->CreateStore(v, alloc);
            volatileVars[fullName] = false;
            varTypes[fullName] = qcType;
            locals[fullName] = alloc;
        }
        llvm::Value* hv = nullptr;
        emitStmt(node->stmt, &hv);
        if (!builder->GetInsertBlock()->hasTerminator()) {
            if (hv) {
                if (hv->getType() != okTy) { hv = castValue(hv, okTy); }
                if (hv && hv->getType() == okTy) {
                    builder->CreateStore(hv, result);
                } else {
                    cg_error(get_pos(node), "catch handler type does not match the success type", "QC-CCH2");
                }
            } else {
                cg_error(get_pos(node), "catch handler must produce a value or return, break or continue", "QC-CCH1");
            }
        }
        exitScope();
        if (!builder->GetInsertBlock()->hasTerminator()) builder->CreateBr(endBB);
        builder->SetInsertPoint(okBB);
        llvm::Value* ok = v;
        if (isU) ok = extractArrayAsValue(builder->CreateExtractValue(v, 1), okTy);
        builder->CreateStore(ok, result);
        builder->CreateBr(endBB);
        builder->SetInsertPoint(endBB);
        return builder->CreateLoad(okTy, result, "catch.val");
    }
    [[gnu::noinline]]
    llvm::Value* emitTry(TryNode* node) {
        llvm::Value* v = emitExpr(node->value);
        if (!canBeError(v)) {
            cg_error(get_pos(node), "try applied to a value that cannot be an error", "QC-TRY3");
            return v;
        }
        auto* errBB = llvm::BasicBlock::Create(context, "try.err", currentFunction);
        auto* okBB = llvm::BasicBlock::Create(context, "try.ok", currentFunction);
        builder->CreateCondBr(valueIsError(v), errBB, okBB);
        builder->SetInsertPoint(errBB);
        emitDefersDownTo(0);
        emitErrdefers();
        if (v->getType() == currentFunction->getReturnType()) {
            builder->CreateRet(v);
        } else if (currentFunction->getReturnType()->isVoidTy()) {
            builder->CreateRetVoid();
        } else {
            std::string retUnionName = "";
            isUnionType(currentFunction->getReturnType(), &retUnionName);
            if (!retUnionName.empty()) {
                if (int i = unionContainsType(v->getType(), retUnionName); i != -1) {
                    llvm::StructType* unionTy = llvm::cast<llvm::StructType>(currentFunction->getReturnType());
                    llvm::Value* unionVal = llvm::UndefValue::get(unionTy);
                    unionVal = builder->CreateInsertValue(unionVal, builder->getInt32(i), 0);
                    unionVal = storeUnionPayload(v, unionVal, unionTy);
                    builder->CreateRet(unionVal);
                } else {
                    std::string thisUnionName = "";
                    if (isUnionType(v->getType(), &thisUnionName)) {
                        auto tagMap = unionTagMap(userTypes.at(baseTypeName(thisUnionName)).members,
                                                  userTypes.at(baseTypeName(retUnionName)).members);
                        if (tagMap) {
                            builder->CreateRet(remapUnion(v, llvm::cast<llvm::StructType>(v->getType()),
                                                          llvm::cast<llvm::StructType>(currentFunction->getReturnType()), *tagMap));
                        } else {
                            cg_error(get_pos(node), "function return type does not contain all union members try type contains", "QC-TRY1");
                            builder->SetInsertPoint(okBB);
                            return nullptr;
                        }
                    } else {
                        cg_error(get_pos(node), "function return type does not contain try type", "QC-TRY1");
                        builder->SetInsertPoint(okBB);
                        return nullptr;
                    }
                }
            } else {
                cg_error(get_pos(node), "invalid try type", "QC-TRY2");
                builder->CreateUnreachable();
            }
        }
        builder->SetInsertPoint(okBB);
        std::string unionName = "";
        if (isUnionType(v->getType(), &unionName)) {
            llvm::Value* newV = builder->CreateExtractValue(v, 1);
            v = extractArrayAsValue(newV, llvmTypeFor(genericiseOrFindUnion(resolveTypeName(unionName, false)).members[0].type));
        }
        return v;
    }
    void exitScope() {
        auto* currentBlock = builder->GetInsertBlock();
        if (currentBlock && !currentBlock->hasTerminator()) { emitDefersDownTo(defersStack.size()); }
        defersStack.pop_back();
        errdefersStack.pop_back();
        if (defersStack.size() <= 1) scope_labels = {};
        if (defersStack.size() == 0) {
            all_labels = {};
            debugVars = {};
        }
        localsStack.pop_back();
        volatileVarsStack.pop_back();
        arrayTypeStringsStack.pop_back();
        arrayLengthsStack.pop_back();
        varTypesStack.pop_back();
        constsStack.pop_back();
    }
    std::pair<bool, std::pair<llvm::BasicBlock*, size_t>> resolveLabel(std::string name) {
        for (auto& label : scope_labels) {
            if (label.first == name) return std::make_pair(false, label.second);
        }
        for (auto& label : all_labels) {
            if (label.first == name) return std::make_pair(true, label.second);
        }
        return std::make_pair(false, std::make_pair(nullptr, 0));
    }

    std::string strip_consts(std::string type) {
        std::string n;
        std::vector<std::string> tokens;
        std::string token;
        int angleDepth = 0;
        for (char c : type) {
            if (std::isspace(static_cast<unsigned char>(c))) {
                if (!token.empty()) {
                    tokens.push_back(token);
                    token.clear();
                }
            } else if (c == '<') {
                ++angleDepth;
                token += c;
            } else if (c == '>') {
                --angleDepth;
                token += c;
            } else if ((c == '*' || c == '&') && angleDepth == 0) {
                if (!token.empty()) {
                    tokens.push_back(token);
                    token.clear();
                }
                tokens.emplace_back(1, c);
            } else {
                token += c;
            }
        }
        if (!token.empty()) { tokens.push_back(token); }
        bool afterPointer = false;
        for (const std::string& t : tokens) {
            if (t == "const") { continue; }
            if (t == "*" || t == "&") {
                afterPointer = true;
                n += t;
                continue;
            }
            if (!afterPointer) {
                if (!n.empty()) { n += " "; }
                n += t;
            }
        }
        return n;
    }
    std::string make_consts(std::string fullName, std::string type) {
        std::vector<uint8_t> values;
        std::string n;
        std::vector<std::string> tokens;
        std::string token;
        int angleDepth = 0;
        for (char c : type) {
            if (std::isspace(static_cast<unsigned char>(c))) {
                if (!token.empty()) {
                    tokens.push_back(token);
                    token.clear();
                }
            } else if (c == '<') {
                ++angleDepth;
                token += c;
            } else if (c == '>') {
                --angleDepth;
                token += c;
            } else if (c == '*' && angleDepth == 0) {
                if (!token.empty()) {
                    tokens.push_back(token);
                    token.clear();
                }
                tokens.emplace_back("*");
            } else {
                token += c;
            }
        }
        if (!token.empty()) { tokens.push_back(token); }
        values.push_back(false);
        bool afterPointer = false;
        for (const std::string& t : tokens) {
            if (t == "const") {
                if (!afterPointer) {
                    values[0] = true;
                } else {
                    values.back() = true;
                }
            } else if (t == "*") {
                values.push_back(false);
                afterPointer = true;
                n += "*";
            } else if (!afterPointer) {
                if (!n.empty()) { n += " "; }
                n += t;
            }
        }
        consts[fullName] = values;
        return n;
    }
    size_t targetDeferDepth = 0;
    std::vector<size_t> loopStack;
    bool errdefersExist() {
        if (errdefersStack.empty()) return false;
        for (int i = (int)errdefersStack.size() - 1; i >= 0; --i) {
            auto defersToRun = errdefersStack[i];
            for (auto it = defersToRun.rbegin(); it != defersToRun.rend(); ++it) { return true; }
        }
        return false;
    }
    void emitErrdefers() {
        if (errdefersStack.empty()) return;
        for (int i = (int)errdefersStack.size() - 1; i >= 0; --i) {
            auto defersToRun = errdefersStack[i];
            for (auto it = defersToRun.rbegin(); it != defersToRun.rend(); ++it) {
                enterScope();
                emitStmt(*it);
                exitScope();
            }
        }
    }
    void emitDefersDownTo(size_t targetDepth) {
        if (defersStack.empty()) return;
        int first = std::max(0, (int)targetDepth - 1);
        for (int i = (int)defersStack.size() - 1; i >= first; --i) {
            auto defersToRun = defersStack[i];
            for (auto it = defersToRun.rbegin(); it != defersToRun.rend(); ++it) {
                enterScope();
                emitStmt(*it);
                exitScope();
            }
        }
    }
    template <typename MapType> auto findInStack(std::vector<MapType>& stack, const std::string& key) {
        if (stack.empty()) {
            cg_error(Position(Position::INVALID_FILE_ID, 0, 0, 0), "Stack is empty", "QC-S282");
            return stack.back().end();
        }
        for (auto it = stack.rbegin(); it != stack.rend(); ++it) {
            auto found = it->find(key);
            if (found != it->end()) { return found; }
        }
        return stack.back().end();
    }
    std::string makeTypeSignature(const std::vector<std::string>& types) {
        std::string sig;
        for (auto& t : types) {
            if (!sig.empty()) sig += "_";
            sig += t;
        }
        return sig;
    }
    std::vector<std::string> getTupleFieldTypes(const std::string& currentType) {
        std::vector<std::string> elements;
        if (currentType.length() < 2 || currentType.front() != '(' || currentType.back() != ')') { return {}; }
        std::string current_element;
        size_t paren = 0; // please don't.
        size_t angle = 0; // PLEASE DON'T.
        for (size_t i = 1; i < currentType.length() - 1; ++i) {
            char c = currentType[i];
            if (c == '(') {
                paren++;
                current_element += c;
            } else if (c == ')') {
                paren--;
                current_element += c;
            } else if (c == '<') {
                angle++;
                current_element += c;
            } else if (c == '>') {
                angle--;
                current_element += c;
            } else if (c == ',' && paren == 0 && angle == 0) {
                elements.push_back(current_element);
                current_element.clear();
            } else {
                if (c != ' ' || !current_element.empty()) { current_element += c; }
            }
        }
        if (!current_element.empty()) { elements.push_back(current_element); }
        return elements;
    }

    std::string getTupleFieldType(const std::string& currentType, size_t idx) {
        auto elements = getTupleFieldTypes(currentType);
        if (elements.size() <= idx) return "unknown";
        return elements[idx];
    }
    llvm::Value* coerceTo(llvm::Value* v, llvm::Type* dst, bool srcSigned) {
        llvm::Type* src = v->getType();
        if (src == dst) return v;
        if (src->isIntegerTy() && dst->isIntegerTy()) return builder->CreateIntCast(v, dst, srcSigned, "coerce");
        if (src->isFloatingPointTy() && dst->isFloatingPointTy()) return builder->CreateFPCast(v, dst, "coerce");
        if (src->isIntegerTy() && dst->isFloatingPointTy()) return srcSigned ? builder->CreateSIToFP(v, dst) : builder->CreateUIToFP(v, dst);
        if (src->isFloatingPointTy() && dst->isIntegerTy()) return builder->CreateFPToSI(v, dst);
        return v;
    }
    enum class BuiltinOp {
        Abs,
        Sqrt,
        Sin,
        Cos,
        Tan,
        Exp,
        Exp2,
        Log,
        Log2,
        Log10,
        Floor,
        Ceil,
        Trunc,
        Round,
        MulAdd,
        Min,
        Max,
        Mod,
        Rem,
        DivExact,
        DivFloor,
        DivTrunc,
        Clz,
        Ctz,
        PopCount,
        ByteSwap,
        BitReverse,
        ShlExact,
        ShrExact,
        AddWithOverflow,
        SubWithOverflow,
        MulWithOverflow,
        ShlWithOverflow
    };
    llvm::Value* emitMathBuiltin(BuiltinOp op, std::list<AnyNode> arg_nodes) {
        bool isSigned = is_unsigned_type(getExpressionType(arg_nodes.back(), false));
        std::vector<llvm::Value*> args;
        for (AnyNode node : arg_nodes) {
            args.push_back(emitExpr(node));
            if (!args.back()) return nullptr;
        }
        llvm::Type* ty = args[0]->getType();
        bool isFloat = ty->isFloatingPointTy();
        switch (op) {
        case BuiltinOp::Abs:
            if (isFloat) return builder->CreateIntrinsic(llvm::Intrinsic::fabs, {ty}, {args[0]});
            return builder->CreateIntrinsic(llvm::Intrinsic::abs, {ty}, {args[0], builder->getFalse()});
        case BuiltinOp::Sqrt: return builder->CreateIntrinsic(llvm::Intrinsic::sqrt, {ty}, {args[0]});
        case BuiltinOp::Sin: return builder->CreateIntrinsic(llvm::Intrinsic::sin, {ty}, {args[0]});
        case BuiltinOp::Cos: return builder->CreateIntrinsic(llvm::Intrinsic::cos, {ty}, {args[0]});
        case BuiltinOp::Tan: return builder->CreateIntrinsic(llvm::Intrinsic::tan, {ty}, {args[0]});
        case BuiltinOp::Exp: return builder->CreateIntrinsic(llvm::Intrinsic::exp, {ty}, {args[0]});
        case BuiltinOp::Exp2: return builder->CreateIntrinsic(llvm::Intrinsic::exp2, {ty}, {args[0]});
        case BuiltinOp::Log: return builder->CreateIntrinsic(llvm::Intrinsic::log, {ty}, {args[0]});
        case BuiltinOp::Log2: return builder->CreateIntrinsic(llvm::Intrinsic::log2, {ty}, {args[0]});
        case BuiltinOp::Log10: return builder->CreateIntrinsic(llvm::Intrinsic::log10, {ty}, {args[0]});
        case BuiltinOp::Floor: return builder->CreateIntrinsic(llvm::Intrinsic::floor, {ty}, {args[0]});
        case BuiltinOp::Ceil: return builder->CreateIntrinsic(llvm::Intrinsic::ceil, {ty}, {args[0]});
        case BuiltinOp::Trunc: return builder->CreateIntrinsic(llvm::Intrinsic::trunc, {ty}, {args[0]});
        case BuiltinOp::Round: return builder->CreateIntrinsic(llvm::Intrinsic::round, {ty}, {args[0]});
        case BuiltinOp::MulAdd: return builder->CreateIntrinsic(llvm::Intrinsic::fma, {ty}, {args[0], args[1], args[2]});
        case BuiltinOp::Min:
            if (isFloat) return builder->CreateIntrinsic(llvm::Intrinsic::minnum, {ty}, {args[0], args[1]});
            return builder->CreateIntrinsic(isSigned ? llvm::Intrinsic::smin : llvm::Intrinsic::umin, {ty}, {args[0], args[1]});
        case BuiltinOp::Max:
            if (isFloat) return builder->CreateIntrinsic(llvm::Intrinsic::maxnum, {ty}, {args[0], args[1]});
            return builder->CreateIntrinsic(isSigned ? llvm::Intrinsic::smax : llvm::Intrinsic::umax, {ty}, {args[0], args[1]});
        case BuiltinOp::Rem:
            if (isFloat) return builder->CreateFRem(args[0], args[1]);
            return isSigned ? builder->CreateSRem(args[0], args[1]) : builder->CreateURem(args[0], args[1]);
        case BuiltinOp::Mod: {
            if (!isFloat && !isSigned) return builder->CreateURem(args[0], args[1]);
            llvm::Value* rem = isFloat ? builder->CreateFRem(args[0], args[1]) : builder->CreateSRem(args[0], args[1]);
            llvm::Value* zero = llvm::Constant::getNullValue(ty);
            llvm::Value* remNotZero = isFloat ? builder->CreateFCmpONE(rem, zero) : builder->CreateICmpNE(rem, zero);
            llvm::Value* diffSign = isFloat ? builder->CreateXor(builder->CreateFCmpOLT(rem, zero), builder->CreateFCmpOLT(args[1], zero))
                                            : builder->CreateICmpSLT(builder->CreateXor(rem, args[1]), zero);
            llvm::Value* needAdjust = builder->CreateAnd(remNotZero, diffSign);
            llvm::Value* adjusted = isFloat ? builder->CreateFAdd(rem, args[1]) : builder->CreateAdd(rem, args[1]);
            return builder->CreateSelect(needAdjust, adjusted, rem);
        }
        case BuiltinOp::DivExact: return isSigned ? builder->CreateExactSDiv(args[0], args[1]) : builder->CreateExactUDiv(args[0], args[1]);
        case BuiltinOp::DivTrunc:
            if (isFloat) return builder->CreateFDiv(args[0], args[1]);
            return isSigned ? builder->CreateSDiv(args[0], args[1]) : builder->CreateUDiv(args[0], args[1]);
        case BuiltinOp::DivFloor: {
            if (!isSigned) return builder->CreateUDiv(args[0], args[1]);
            llvm::Value* quot = builder->CreateSDiv(args[0], args[1]);
            llvm::Value* rem = builder->CreateSRem(args[0], args[1]);
            llvm::Value* zero = llvm::Constant::getNullValue(ty);
            llvm::Value* remNotZero = builder->CreateICmpNE(rem, zero);
            llvm::Value* diffSign = builder->CreateICmpSLT(builder->CreateXor(rem, args[1]), zero);
            llvm::Value* needAdjust = builder->CreateAnd(remNotZero, diffSign);
            llvm::Value* one = llvm::ConstantInt::get(ty, 1);
            return builder->CreateSelect(needAdjust, builder->CreateSub(quot, one), quot);
        }
        case BuiltinOp::Clz: return builder->CreateIntrinsic(llvm::Intrinsic::ctlz, {ty}, {args[0], builder->getFalse()});
        case BuiltinOp::Ctz: return builder->CreateIntrinsic(llvm::Intrinsic::cttz, {ty}, {args[0], builder->getFalse()});
        case BuiltinOp::PopCount: return builder->CreateIntrinsic(llvm::Intrinsic::ctpop, {ty}, {args[0]});
        case BuiltinOp::ByteSwap: return builder->CreateIntrinsic(llvm::Intrinsic::bswap, {ty}, {args[0]});
        case BuiltinOp::BitReverse: return builder->CreateIntrinsic(llvm::Intrinsic::bitreverse, {ty}, {args[0]});
        case BuiltinOp::ShlExact: return builder->CreateShl(args[0], args[1], "", !isSigned, isSigned);
        case BuiltinOp::ShrExact: return isSigned ? builder->CreateAShr(args[0], args[1], "", true) : builder->CreateLShr(args[0], args[1], "", true);
        case BuiltinOp::AddWithOverflow:
            return builder->CreateIntrinsic(isSigned ? llvm::Intrinsic::sadd_with_overflow : llvm::Intrinsic::uadd_with_overflow, {ty},
                                            {args[0], args[1]});
        case BuiltinOp::SubWithOverflow:
            return builder->CreateIntrinsic(isSigned ? llvm::Intrinsic::ssub_with_overflow : llvm::Intrinsic::usub_with_overflow, {ty},
                                            {args[0], args[1]});
        case BuiltinOp::MulWithOverflow:
            return builder->CreateIntrinsic(isSigned ? llvm::Intrinsic::smul_with_overflow : llvm::Intrinsic::umul_with_overflow, {ty},
                                            {args[0], args[1]});
        case BuiltinOp::ShlWithOverflow: {
            llvm::Value* shifted = builder->CreateShl(args[0], args[1]);
            llvm::Value* unshifted = isSigned ? builder->CreateAShr(shifted, args[1]) : builder->CreateLShr(shifted, args[1]);
            llvm::Value* overflow = builder->CreateICmpNE(unshifted, args[0]);
            llvm::StructType* resTy = llvm::StructType::get(builder->getContext(), {ty, builder->getInt1Ty()});
            llvm::Value* res = llvm::UndefValue::get(resTy);
            res = builder->CreateInsertValue(res, shifted, 0);
            res = builder->CreateInsertValue(res, overflow, 1);
            return res;
        }
        }
        cg_error(Position(), "invalid math intrinsic", "QC-MTHI");
        return nullptr;
    }
    std::string getExpressionType(const AnyNode& node, bool strip = true) {
        if (auto mapLit = std::get_if<MapLiteralNode*>(&node)) {
            if (!(*mapLit)->struct_type.empty()) { return (*mapLit)->struct_type; }
        } else if (auto arrLit = std::get_if<ArrayLiteralNode*>(&node)) {
            if (!(*arrLit)->type.empty()) { return (*arrLit)->type; }
            if (!(*arrLit)->elements.empty()) {
                std::string elemType = getExpressionType((*arrLit)->elements[0]);
                return elemType + "[]";
            }
            return "int[]";
        } else if (auto while_node = safe_get<WhileNode>(node)) {
            return resolveTypeName(while_node->returning_type);
        } else if (auto for_node = safe_get<ForNode>(node)) {
            return resolveTypeName(for_node->returning_type);
        } else if (auto foreach = safe_get<ForeachNode>(node)) {
            return resolveTypeName(foreach->returning_type);
        } else if (auto match_node = safe_get<MatchNode>(node)) {
            return resolveTypeName(match_node->returning_type);
        } else if (auto unaryOp = std::get_if<UnaryOpNode*>(&node)) { // handle operator overloads
            std::string type = getExpressionType((*unaryOp)->node, strip);
            if ((*unaryOp)->op_tok.type == TokenType::MUL) {
                if (type.ends_with("*")) { type.pop_back(); }
            }
            if ((*unaryOp)->op_tok.type == TokenType::AMPERSAND) { return type + "*"; }
            if ((*unaryOp)->op_tok.type == TokenType::SIZEOF) { return "addr_t"; }
            return type;
        } else if (auto binOp = std::get_if<BinOpNode*>(&node)) { // handle operator overloads
            if ((*binOp)->op_tok.type == TokenType::AS) {
                if (auto n = std::get_if<TypeValueNode>(&((*binOp)->right_node))) return n->tok.value;
                return "unknown";
            }
            std::string leftType = getExpressionType((*binOp)->left_node);
            std::string rightType = getExpressionType((*binOp)->right_node);
            auto isPtrLike = [](const std::string& t) { return t.ends_with("*") || t.ends_with("]") || t == "@nullptr"; };
            if ((*binOp)->op_tok.type == TokenType::MINUS && isPtrLike(leftType) && isPtrLike(rightType)) { return "addr_t"; }
            if (leftType == "char" && rightType == "char") return "int";
            if (leftType == rightType) return leftType;
            if (leftType == "double" || rightType == "double") return "double";
            if (leftType == "float" || rightType == "float") return "float";
            return leftType;
        } else if (std::holds_alternative<StringNode>(node)) {
            return "char*";
        } else if (auto numNode = std::get_if<NumberNode>(&node)) {
            switch (numNode->tok.type) {
            case TokenType::INT: return "int";
            case TokenType::FLOAT: return "float";
            case TokenType::DOUBLE: return "double";
            case TokenType::LONG_DOUBLE: return "long double";
            case TokenType::LONG_INT: return "long int";
            case TokenType::SHORT_INT: return "short int";
            case TokenType::ADDR_T: return "addr_t";
            case TokenType::BYTE: return "byte";
            case TokenType::NIBBLE: return "nibble";
            default: break;
            }
        } else if (std::holds_alternative<BoolNode>(node)) {
            return "bool";
        } else if (std::holds_alternative<CharNode>(node)) {
            return "char";
        } else if (std::holds_alternative<QBoolNode>(node)) {
            return "qbool";
        } else if (auto varAcc = std::get_if<VarAccessNode*>(&node)) {
            std::string varName = (*varAcc)->var_name_tok.value;
            if (!this->resolveVarType(varName).empty()) {
                std::string t = this->resolveVarType(varName);
                if (t.ends_with("&") && strip) t.pop_back();
                return substituteGenerics(t);
            }
            if (hasArrayType(varName)) { return substituteGenerics(findArrayType(varName)->second) + "[]"; }
        } else if (auto arrAcc = std::get_if<ArrayAccessNode*>(&node)) {
            std::string baseType = getExpressionType((*arrAcc)->base);
            if (baseType.ends_with(']')) {
                const size_t open = baseType.rfind('[');
                if (open != std::string::npos) { return baseType.substr(0, open); }
            }
            if (baseType.ends_with("*")) {
                return baseType.substr(0, baseType.size() - 1);
            } else {
                if (auto varAcc = std::get_if<VarAccessNode*>(&(*arrAcc)->base)) {
                    std::string name = (*varAcc)->var_name_tok.value;
                    if (auto arrayType = resolveArrayType(name)) { return *arrayType; }
                }
            }
            std::string className = baseTypeName(baseType);
            while (!className.empty() && userTypes.contains(className)) {
                auto& info = userTypes[className];
                auto originalGenericMap = currentGenericTypeStrings;
                std::string ret;
                for (auto& m : info.classMethods) {
                    if (m.name_tok.value == "operator[]" && !m.return_types.empty()) {
                        ret = m.return_types[0].value;
                        std::vector<std::string> actualArgs = genericParamsFromName(baseType);
                        auto& formalParams = userTypes[className].generics;
                        for (size_t i = 0; i < formalParams.size() && i < actualArgs.size(); ++i) {
                            currentGenericTypeStrings[formalParams[i].name] = actualArgs[i];
                        }
                        if (ret.ends_with("&") && strip) ret.pop_back();
                        ret = substituteGenerics(ret);
                        currentGenericTypeStrings = std::move(originalGenericMap);
                        return ret;
                    }
                }
                std::string parentTypeStr = info.baseClassName;
                if (parentTypeStr.empty()) break;
                std::vector<std::string> parentActualArgs = genericParamsFromName(parentTypeStr);
                std::string nextClassName = baseTypeName(parentTypeStr);
                std::unordered_map<std::string, std::string> nextGenericMap;
                if (userTypes.contains(nextClassName)) {
                    auto& parentFormalParams = userTypes[nextClassName].generics;
                    for (size_t i = 0; i < parentFormalParams.size() && i < parentActualArgs.size(); ++i) {
                        nextGenericMap[parentFormalParams[i].name] = substituteGenerics(parentActualArgs[i]);
                    }
                }
                className = nextClassName;
                currentGenericTypeStrings = std::move(nextGenericMap);
            }
            return "unknown";
        } else if (std::holds_alternative<NullptrNode>(node)) {
            return "@nullptr";
        } else if (auto propAcc = std::get_if<PropertyAccessNode*>(&node)) {
            if (auto varAccess = std::get_if<VarAccessNode*>(&*(*propAcc)->base)) {
                auto baseName = (*varAccess)->var_name_tok.value;
                std::string resolved = resolveTypeName(baseName, false);
                auto enumIt = enumTypes.find(resolved);
                if (enumIt != enumTypes.end()) return resolved;
            }
            std::string currentType = resolveTypeName(getExpressionType(*((*propAcc)->base), false), false);
            if (currentType.ends_with("*") || currentType.ends_with("&")) { currentType.pop_back(); }
            std::string fieldName = (*propAcc)->property_name.value;
            if (std::all_of(fieldName.begin(), fieldName.end(), [](unsigned char c) -> bool { return std::isdigit(c); })) {
                size_t fieldIdx = std::stoull(fieldName);
                return getTupleFieldType(currentType, fieldIdx);
            }
            if (rawUnionTypes.count(currentType) || genericRawUnions.count(baseTypeName(currentType))) {
                return getUnionFieldType(baseTypeName(currentType), fieldName);
            }
            std::vector<std::string> savedNamespaceStack = namespaceStack;
            while (!currentType.empty() && userTypes.contains(baseTypeName(currentType))) {
                namespaceStack.clear();
                size_t pos = 0;
                size_t last_pos = 0;
                while ((pos = currentType.find("::", last_pos)) != std::string::npos) {
                    namespaceStack.push_back(currentType.substr(last_pos, pos - last_pos));
                    last_pos = pos + 2;
                }
                auto& info = userTypes[baseTypeName(currentType)];
                auto savedGenericTypeStrings = currentGenericTypeStrings;
                auto savedNonTypeGenerics = currentNonTypeGenericValues;
                currentGenericTypeStrings.clear();
                currentNonTypeGenericValues.clear();
                std::vector<std::string> concreteArgs = genericParamsFromName(currentType);
                for (size_t idx = 0; idx < info.generics.size(); ++idx) {
                    GenericType gen = info.generics[idx];
                    std::string val = (idx < concreteArgs.size()) ? concreteArgs[idx] : gen.defaultValue;
                    if (val.empty()) continue;
                    if (gen.isNonType) {
                        std::string gname = gen.name;
                        gen.name = val;
                        currentNonTypeGenericValues[gname] = gen;
                    } else {
                        currentGenericTypeStrings[gen.name] = resolveTypeName(val, false);
                    }
                }
                for (const auto& f : info.fields) {
                    if (f.name == fieldName) {
                        std::string res = resolveTypeName(substituteGenerics(f.type), false);
                        namespaceStack = savedNamespaceStack;
                        currentGenericTypeStrings = savedGenericTypeStrings;
                        currentNonTypeGenericValues = savedNonTypeGenerics;
                        return res;
                    }
                }
                for (const auto& f : info.classFields) {
                    if (f.name == fieldName) {
                        std::string res = resolveTypeName(substituteGenerics(f.type), false);
                        namespaceStack = savedNamespaceStack;

                        currentGenericTypeStrings = savedGenericTypeStrings;
                        currentNonTypeGenericValues = savedNonTypeGenerics;
                        return res;
                    }
                }
                namespaceStack = savedNamespaceStack;
                currentGenericTypeStrings = savedGenericTypeStrings;
                currentNonTypeGenericValues = savedNonTypeGenerics;
                currentType = info.baseClassName;
            }
            return "unknown";
        } else if (auto callNode = std::get_if<CallNode*>(&node)) { // handle operator()
            if (auto varAcc = std::get_if<VarAccessNode*>(&(*callNode)->node_to_call)) {
                std::string funcName = (*varAcc)->var_name_tok.value;
                if (funcName == "`is_empty" || funcName == "`to_bool") return "bool";
                if (funcName == "`inline") return "void";
                if (funcName == "`len") return "addr_t";
                if (funcName == "`contains" || funcName == "`startswith" || funcName == "`endswith") return "bool";
                if (funcName == "`to_int") return "int";
                if (funcName == "`to_float") return "float";
                if (funcName == "`to_double") return "double";
                if (funcName == "`to_char") return "char";
                if (funcName == "`to_addr_t" || funcName == "`to_address") return "addr_t";
                if (funcName == "`to_qbool") return "qbool";
                if (funcName == "`to_long_int") return "long int";
                if (funcName == "`to_short_int") return "short int";
                if (funcName == "`to_byte") return "byte";
                if (funcName == "`to_nibble") return "nibble";
                if (funcName == "`open") return "int";
                if (funcName == "`is_unsigned") return "bool";
                if (funcName == "`close" || funcName == "`write" || funcName == "`free" || funcName == "`flush") return "void";
                if (funcName == "`malloc" || funcName == "`calloc" || funcName == "`realloc" || funcName == "`mapped_ptr") return "void*";
                if (funcName == "`typeof") { return "char*"; }
                if (funcName == "`ternary") {
                    if ((*callNode)->arg_nodes.size() < 3) {
                        cg_error((*varAcc)->var_name_tok.pos, "too few arguments to `ternary", "QC-S283");
                        cg_note((*varAcc)->var_name_tok.pos, "`ternary expects 3 arguments: condition, true_value, false_value");
                        cg_note((*varAcc)->var_name_tok.pos, "got " + std::to_string((*callNode)->arg_nodes.size()) + " arguments");
                        return "unknown";
                    }
                    return getExpressionType(*std::next((*callNode)->arg_nodes.begin()));
                }
                if (funcName == "`next") {
                    if ((*callNode)->arg_nodes.size() < 2) {
                        cg_error((*varAcc)->var_name_tok.pos, "too few arguments to `next", "QC-S284");
                        cg_note((*varAcc)->var_name_tok.pos, "`next expects 2 arguments");
                        cg_note((*varAcc)->var_name_tok.pos, "got " + std::to_string((*callNode)->arg_nodes.size()) + " arguments");
                        return "unknown";
                    }
                    auto node = *std::next((*callNode)->arg_nodes.begin());
                    if (auto str = std::get_if<StringNode>(&node)) {
                        return resolveTypeName(substituteGenerics(str->tok.value), false);
                    } else if (auto ty = std::get_if<TypeValueNode>(&node)) {
                        return resolveTypeName(substituteGenerics(ty->tok.value), false);
                    } else {
                        cg_error((*varAcc)->var_name_tok.pos, "arg 2 to `next is a comptime string", "QC-S285");
                        cg_note((*varAcc)->var_name_tok.pos, "expected comptime string, got " + getExpressionType(node));
                        return "unknown";
                    }
                }
                if (funcName == "`opendir") return "void*";
                if (funcName == "`readdir") return "bool";
                if (funcName == "`closedir") return "int";
                if (funcName == "`lseek") return "long int";
                if (funcName == "`cast") {
                    if ((*callNode)->arg_nodes.size() < 2) {
                        cg_error((*varAcc)->var_name_tok.pos, "too few arguments to `cast", "QC-S287");
                        cg_note((*varAcc)->var_name_tok.pos, "`cast expects 2 arguments");
                        cg_note((*varAcc)->var_name_tok.pos, "got " + std::to_string((*callNode)->arg_nodes.size()) + " arguments");
                        return "unknown";
                    }
                    auto node = (*callNode)->arg_nodes.back();
                    if (auto n = std::get_if<TypeValueNode>(&node)) return n->tok.value;
                    return "unknown";
                }
                if (funcName == "`float_bits") return "float";
                if (funcName == "`double_bits") return "double";
                if (funcName == "`atomic_load") {
                    if ((*callNode)->arg_nodes.size() < 1) {
                        cg_error((*varAcc)->var_name_tok.pos, "too few arguments to `atomic_load", "QC-S288");
                        cg_note((*varAcc)->var_name_tok.pos, "`atomic_load expects 1 argument: atomic variable");
                        cg_note((*varAcc)->var_name_tok.pos, "got " + std::to_string((*callNode)->arg_nodes.size()) + " arguments");
                        return "unknown";
                    }
                    auto node = (*callNode)->arg_nodes.front();
                    return getExpressionType(node, false);
                }
                if (funcName == "`atomic_store") { return "void"; }
                if (funcName == "`atomic_exchange") {
                    if ((*callNode)->arg_nodes.size() < 1) {
                        cg_error((*varAcc)->var_name_tok.pos, "too few arguments to `atomic_exchange", "QC-S289");
                        cg_note((*varAcc)->var_name_tok.pos, "`atomic_exchange expects 2 arguments: atomic variable, value");
                        cg_note((*varAcc)->var_name_tok.pos, "got " + std::to_string((*callNode)->arg_nodes.size()) + " arguments");
                        return "unknown";
                    }
                    auto node = (*callNode)->arg_nodes.front();
                    return getExpressionType(node, false);
                }
                if (funcName == "`atomic_add") {
                    if ((*callNode)->arg_nodes.size() < 1) {
                        cg_error((*varAcc)->var_name_tok.pos, "too few arguments to `atomic_add", "QC-S290");
                        cg_note((*varAcc)->var_name_tok.pos, "`atomic_add expects 2 arguments: atomic variable, value");
                        cg_note((*varAcc)->var_name_tok.pos, "got " + std::to_string((*callNode)->arg_nodes.size()) + " arguments");
                        return "unknown";
                    }
                    auto node = (*callNode)->arg_nodes.front();
                    return getExpressionType(node, false);
                }
                if (funcName == "`atomic_sub") {
                    if ((*callNode)->arg_nodes.size() < 1) {
                        cg_error((*varAcc)->var_name_tok.pos, "too few arguments to `atomic_sub", "QC-S291");
                        cg_note((*varAcc)->var_name_tok.pos, "`atomic_sub expects 2 arguments: atomic variable, value");
                        cg_note((*varAcc)->var_name_tok.pos, "got " + std::to_string((*callNode)->arg_nodes.size()) + " arguments");
                        return "unknown";
                    }
                    auto node = (*callNode)->arg_nodes.front();
                    return getExpressionType(node, false);
                }
                if (funcName == "`atomic_and") {
                    if ((*callNode)->arg_nodes.size() < 1) {
                        cg_error((*varAcc)->var_name_tok.pos, "too few arguments to `atomic_and", "QC-S292");
                        cg_note((*varAcc)->var_name_tok.pos, "`atomic_and expects 2 arguments: atomic variable, value");
                        cg_note((*varAcc)->var_name_tok.pos, "got " + std::to_string((*callNode)->arg_nodes.size()) + " arguments");
                        return "unknown";
                    }
                    auto node = (*callNode)->arg_nodes.front();
                    return getExpressionType(node, false);
                }
                if (funcName == "`atomic_or") {
                    if ((*callNode)->arg_nodes.size() < 1) {
                        cg_error((*varAcc)->var_name_tok.pos, "too few arguments to `atomic_or", "QC-S293");
                        cg_note((*varAcc)->var_name_tok.pos, "`atomic_or expects 2 arguments: atomic variable, value");
                        cg_note((*varAcc)->var_name_tok.pos, "got " + std::to_string((*callNode)->arg_nodes.size()) + " arguments");
                        return "unknown";
                    }
                    auto node = (*callNode)->arg_nodes.front();
                    return getExpressionType(node, false);
                }
                if (funcName == "`atomic_xor") {
                    if ((*callNode)->arg_nodes.size() < 1) {
                        cg_error((*varAcc)->var_name_tok.pos, "too few arguments to `atomic_xor", "QC-S294");
                        cg_note((*varAcc)->var_name_tok.pos, "`atomic_xor expects 2 arguments: atomic variable, value");
                        cg_note((*varAcc)->var_name_tok.pos, "got " + std::to_string((*callNode)->arg_nodes.size()) + " arguments");
                        return "unknown";
                    }
                    auto node = (*callNode)->arg_nodes.front();
                    return getExpressionType(node, false);
                }
                if (funcName == "`atomic_nand") {
                    if ((*callNode)->arg_nodes.size() < 1) {
                        cg_error((*varAcc)->var_name_tok.pos, "too few arguments to `atomic_nand", "QC-S295");
                        cg_note((*varAcc)->var_name_tok.pos, "`atomic_nand expects 2 arguments: atomic variable, value");
                        cg_note((*varAcc)->var_name_tok.pos, "got " + std::to_string((*callNode)->arg_nodes.size()) + " arguments");
                        return "unknown";
                    }
                    auto node = (*callNode)->arg_nodes.front();
                    return getExpressionType(node, false);
                }
                if (funcName == "`atomic_min") {
                    if ((*callNode)->arg_nodes.size() < 1) {
                        cg_error((*varAcc)->var_name_tok.pos, "too few arguments to `atomic_min", "QC-S296");
                        cg_note((*varAcc)->var_name_tok.pos, "`atomic_min expects 2 arguments: atomic variable, value");
                        cg_note((*varAcc)->var_name_tok.pos, "got " + std::to_string((*callNode)->arg_nodes.size()) + " arguments");
                        return "unknown";
                    }
                    auto node = (*callNode)->arg_nodes.front();
                    return getExpressionType(node, false);
                }
                if (funcName == "`atomic_max") {
                    if ((*callNode)->arg_nodes.size() < 1) {
                        cg_error((*varAcc)->var_name_tok.pos, "too few arguments to `atomic_max", "QC-S297");
                        cg_note((*varAcc)->var_name_tok.pos, "`atomic_max expects 2 arguments: atomic variable, value");
                        cg_note((*varAcc)->var_name_tok.pos, "got " + std::to_string((*callNode)->arg_nodes.size()) + " arguments");
                        return "unknown";
                    }
                    auto node = (*callNode)->arg_nodes.front();
                    return getExpressionType(node, false);
                }
                if (funcName == "`atomic_umin") {
                    if ((*callNode)->arg_nodes.size() < 1) {
                        cg_error((*varAcc)->var_name_tok.pos, "too few arguments to `atomic_umin", "QC-S298");
                        cg_note((*varAcc)->var_name_tok.pos, "`atomic_umin expects 2 arguments: atomic variable, value");
                        cg_note((*varAcc)->var_name_tok.pos, "got " + std::to_string((*callNode)->arg_nodes.size()) + " arguments");
                        return "unknown";
                    }
                    auto node = (*callNode)->arg_nodes.front();
                    return getExpressionType(node, false);
                }
                if (funcName == "`atomic_umax") {
                    if ((*callNode)->arg_nodes.size() < 1) {
                        cg_error((*varAcc)->var_name_tok.pos, "too few arguments to `atomic_umax", "QC-S299");
                        cg_note((*varAcc)->var_name_tok.pos, "`atomic_umax expects 2 arguments: atomic variable, value");
                        cg_note((*varAcc)->var_name_tok.pos, "got " + std::to_string((*callNode)->arg_nodes.size()) + " arguments");
                        return "unknown";
                    }
                    auto node = (*callNode)->arg_nodes.front();
                    return getExpressionType(node, false);
                }
                if (funcName == "`atomic_cmpxchg") {
                    if ((*callNode)->arg_nodes.size() < 3) {
                        cg_error((*varAcc)->var_name_tok.pos, "too few arguments to `atomic_cmpxchg", "QC-S300");
                        cg_note((*varAcc)->var_name_tok.pos, "`atomic_cmpxchg expects 3 arguments: atomic variable, expected, desired");
                        cg_note((*varAcc)->var_name_tok.pos, "got " + std::to_string((*callNode)->arg_nodes.size()) + " arguments");
                        return "unknown";
                    }
                    auto node = (*callNode)->arg_nodes.front();
                    std::string valueType = getExpressionType(node, false);
                    return "{ " + valueType + ", bool }";
                }
                if (funcName == "`atomic_fence") { return "void"; }
                if (classTypes.contains(resolveTypeName(funcName, false))) { return resolveTypeName(funcName, false); }
                if (functionDefs.contains(funcName)) {
                    auto* def = functionDefs[funcName];
                    if (!def->return_types.empty()) {
                        std::string ret = resolveTypeName(def->return_types[0].value, false);
                        if (ret.ends_with("&") && strip) ret.pop_back();
                        return substituteGenerics(ret);
                    }
                }
                if (funcName == "`has_method" || funcName == "`has_field") return "bool";
                if (funcName == "`panic") return "void";
            }
            return "unknown";
        } else if (auto methCall = std::get_if<MethodCallNode*>(&node)) {
            if (auto varAccess = std::get_if<VarAccessNode*>(&(*methCall)->base)) {
                auto baseName = (*varAccess)->var_name_tok.value;
                std::string resolved = resolveTypeName(baseName, false);
                auto intTy = userTypes.find(baseTypeName(resolved));
                if (intTy != userTypes.end()) { return resolved; }
            }
            std::string baseType = resolveTypeName(getExpressionType((*methCall)->base, false), false);
            if (baseType.ends_with("*") || baseType.ends_with("&")) baseType.pop_back();
            auto originalGenericMap = currentGenericTypeStrings;
            std::vector<std::string> actualArgs = genericParamsFromName(baseType);
            std::string className = baseTypeName(baseType);
            std::string methodName = (*methCall)->method_name.value;
            if (userTypes.contains(className)) {
                auto& formalParams = userTypes[className].generics;
                for (size_t i = 0; i < formalParams.size() && i < actualArgs.size(); ++i) {
                    currentGenericTypeStrings[formalParams[i].name] = actualArgs[i];
                }
            }
            std::vector<std::string> savedNamespaceStack = namespaceStack;
            std::string foundReturnType = "unknown";
            while (!className.empty() && userTypes.contains(className)) {
                namespaceStack.clear();
                size_t pos = 0;
                size_t last_pos = 0;
                while ((pos = className.find("::", last_pos)) != std::string::npos) {
                    namespaceStack.push_back(className.substr(last_pos, pos - last_pos));
                    last_pos = pos + 2;
                }
                auto& info = userTypes[className];
                bool methodFound = false;
                for (auto& m : info.classMethods) {
                    if (m.name_tok.value == methodName && !m.return_types.empty() && m.params.size() == (*methCall)->args.size()) {
                        std::string ret = resolveTypeName(m.return_types[0].value, false);
                        if (ret.ends_with("&") && strip) ret.pop_back();
                        foundReturnType = substituteGenerics(ret);
                        methodFound = true;
                        break;
                    }
                }
                if (methodFound) break;
                std::string parentTypeStr = info.baseClassName;
                if (parentTypeStr.empty()) break;
                std::vector<std::string> parentActualArgs = genericParamsFromName(parentTypeStr);
                std::string nextClassName = baseTypeName(parentTypeStr);
                std::unordered_map<std::string, std::string> nextGenericMap;
                if (userTypes.contains(nextClassName)) {
                    auto& parentFormalParams = userTypes[nextClassName].generics;
                    for (size_t i = 0; i < parentFormalParams.size() && i < parentActualArgs.size(); ++i) {
                        nextGenericMap[parentFormalParams[i].name] = substituteGenerics(parentActualArgs[i]);
                    }
                }
                className = nextClassName;
                currentGenericTypeStrings = std::move(nextGenericMap);
            }
            namespaceStack = savedNamespaceStack;
            currentGenericTypeStrings = std::move(originalGenericMap);

            return foundReturnType;
        } else if (const TypeValueNode* typeValue = std::get_if<TypeValueNode>(&node)) {
            return "char*";
        } else if (ModifierNode* modNode = safe_get<ModifierNode>(node)) {
            if (!modNode || modNode->modifiers.empty()) { return getExpressionType(modNode->node, strip); }
            std::string currentType = getExpressionType(modNode->node, strip);
            for (int i = (int)modNode->modifiers.size() - 1; i >= 0; --i) {
                Token modTok = modNode->modifiers[i];
                if (!modifiers.count(modTok.value)) continue;
                ModifierInfo& modInfo = modifiers[modTok.value];
                if (!modInfo.onUse) continue;
                enterScope();
                varTypes["value"] = currentType;
                std::string retType = "void";
                for (auto& stmt : modInfo.onUse->statements) {
                    if (std::holds_alternative<ReturnNode*>(stmt)) {
                        auto* retNode = std::get<ReturnNode*>(stmt);
                        if (retNode) { retType = getExpressionType(retNode->value, false); }
                        break;
                    }
                }
                exitScope();
                currentType = retType;
            }
            return currentType;
        } else if (TupleValueNode* tup = safe_get<TupleValueNode>(node)) {
            std::string res = "(";
            for (AnyNode& node : tup->members) {
                if (res != "(") res += ", ";
                res += getExpressionType(node);
            }
            return res + ")";
        } else if (FuncDefNode* funcDef = safe_get<FuncDefNode>(node)) {
            std::string type_string = "fn(";
            int i = 0;
            for (Parameter& param : funcDef->params) {
                if (i != 0) type_string += ", ";
                if (param.signature.has_value()) {
                    type_string += param.signature.value().print();
                } else {
                    type_string += param.type.value;
                }
                type_string += " ";
                type_string += param.name.value;
                i++;
            }
            type_string += ") -> ";
            if (funcDef->return_types.empty())
                type_string += "void";
            else
                for (size_t i = 0; i < funcDef->return_types.size(); i++) {
                    type_string += funcDef->return_types[i].value;
                    if (i + 1 != funcDef->return_types.size()) type_string += ", ";
                }
            return type_string;
        }
        return "unknown";
    }
    bool is_primitive_type(const std::string_view& name) {
        return std::unordered_set<std::string_view>({"void", "int", "double", "float", "byte", "nibble", "addr_t", "char", "bool", "qbool", "ai64u_t",
                                                     "ai64_t", "i32u_t", "i16u_t", "short int", "long int"})
            .contains(name);
    }
    bool is_primint_type(const std::string_view& name) {
        return std::unordered_set<std::string_view>(
                   {"int", "byte", "nibble", "addr_t", "short int", "long int", "ai64u_t", "ai64_t", "i32u_t", "i16u_t"})
            .contains(name);
    }
    bool is_unsigned_type(const std::string_view& name) {
        return std::unordered_set<std::string_view>({"byte", "nibble", "addr_t", "ai64u_t", "i32u_t", "i16u_t", "bool", "qbool"}).contains(name);
    }
    Token make_number(const Position& start_pos, const std::string& text) {
        std::string num = "";
        bool is_octal = false;
        bool is_binary = false;
        bool is_long = false;
        bool is_short = false;
        bool is_hex = false;
        bool is_addrt = false;
        bool is_byte = false;
        bool is_nibble = false;
        size_t index = 0;
        char current_char = text[index];
        if (current_char == '0') {
            if (text.length() > index + 1) {
                switch (text[index + 1]) {
                case 'x':
                case 'X':
                    is_hex = true;
                    index += 2;
                    break;
                case 'o':
                case 'O':
                    is_octal = true;
                    index += 2;
                    break;
                case 'b':
                case 'B':
                    is_binary = true;
                    index += 2;
                    break;
                }
            }
        }
        current_char = text[index];
        auto advance = [&index, &text, &current_char]() {
            ++index;
            current_char = index < text.length() ? text[index] : '\0';
        };
        if (is_hex) {
            while (current_char != '\0' && isCharInSet(current_char, "1234567890abcdefABCDEF'")) {
                if (current_char == '\'') { advance(); }
                num += current_char;
                advance();
            }
            size_t val = std::stoull(num, nullptr, 16);
            if (current_char == 'l') {
                advance();
                return Token(TokenType::LONG_INT, std::to_string(val), start_pos);
            } else if (current_char == 'i') {
                advance();
                if (current_char == 'u') {
                    advance();
                    return Token(TokenType::I32U_T, std::to_string(val), start_pos);
                }
                return Token(TokenType::INT, std::to_string(val), start_pos);
            } else if (current_char == 's') {
                advance();
                if (current_char == 'u') {
                    advance();
                    return Token(TokenType::I16U_T, std::to_string(val), start_pos);
                }
                return Token(TokenType::SHORT_INT, std::to_string(val), start_pos);
            } else if (current_char == 'y') {
                advance();
                return Token(TokenType::BYTE, std::to_string(val), start_pos);
            } else if (current_char == 'n') {
                advance();
                return Token(TokenType::NIBBLE, std::to_string(val), start_pos);
            }
            if (current_char == 'a') {
                advance();
                if (current_char == 's') {
                    advance();
                    return Token(TokenType::AI64_T, std::to_string(val), start_pos);
                } else if (current_char == 'u') {
                    advance();
                    return Token(TokenType::AI64U_T, std::to_string(val), start_pos);
                }
            }
            if (current_char == 'u') {
                advance();
                if (current_char == 'l') advance();
                if (current_char == 'l') advance();
            }
            return Token(TokenType::ADDR_T, std::to_string(val), start_pos);
        } else if (is_octal) {
            while (current_char != '\0' && ((std::isdigit(current_char) && current_char - '0' < 8) || current_char == '\'')) {
                if (current_char == '\'') { advance(); }
                num += current_char;
                advance();
            }
            size_t val = std::stoull(num, nullptr, 8);
            if (current_char == 'l') {
                advance();
                return Token(TokenType::LONG_INT, std::to_string(val), start_pos);
            } else if (current_char == 'i') {
                advance();
                if (current_char == 'u') {
                    advance();
                    return Token(TokenType::I32U_T, std::to_string(val), start_pos);
                }
                return Token(TokenType::INT, std::to_string(val), start_pos);
            } else if (current_char == 's') {
                advance();
                if (current_char == 'u') {
                    advance();
                    return Token(TokenType::I16U_T, std::to_string(val), start_pos);
                }
                return Token(TokenType::SHORT_INT, std::to_string(val), start_pos);
            } else if (current_char == 'y') {
                advance();
                return Token(TokenType::BYTE, std::to_string(val), start_pos);
            } else if (current_char == 'n') {
                advance();
                return Token(TokenType::NIBBLE, std::to_string(val), start_pos);
            }
            if (current_char == 'a') {
                advance();
                if (current_char == 's') {
                    advance();
                    return Token(TokenType::AI64_T, std::to_string(val), start_pos);
                } else if (current_char == 'u') {
                    advance();
                    return Token(TokenType::AI64U_T, std::to_string(val), start_pos);
                }
            }
            if (current_char == 'u') {
                advance();
                if (current_char == 'l') advance();
                if (current_char == 'l') advance();
            }
            return Token(TokenType::ADDR_T, std::to_string(val), start_pos);
        } else if (is_binary) {
            while (current_char != '\0' && ((std::isdigit(current_char) && current_char - '0' < 2) || current_char == '\'')) {
                if (current_char == '\'') { advance(); }
                num += current_char;
                advance();
            }
            size_t val = std::stoull(num, nullptr, 2);
            if (current_char == 'l') {
                advance();
                return Token(TokenType::LONG_INT, std::to_string(val), start_pos);
            } else if (current_char == 'i') {
                advance();
                if (current_char == 'u') {
                    advance();
                    return Token(TokenType::I32U_T, std::to_string(val), start_pos);
                }
                return Token(TokenType::INT, std::to_string(val), start_pos);
            } else if (current_char == 's') {
                advance();
                if (current_char == 'u') {
                    advance();
                    return Token(TokenType::I16U_T, std::to_string(val), start_pos);
                }
                return Token(TokenType::SHORT_INT, std::to_string(val), start_pos);
            } else if (current_char == 'y') {
                advance();
                return Token(TokenType::BYTE, std::to_string(val), start_pos);
            } else if (current_char == 'n') {
                advance();
                return Token(TokenType::NIBBLE, std::to_string(val), start_pos);
            }
            if (current_char == 'a') {
                advance();
                if (current_char == 's') {
                    advance();
                    return Token(TokenType::AI64_T, std::to_string(val), start_pos);
                } else if (current_char == 'u') {
                    advance();
                    return Token(TokenType::AI64U_T, std::to_string(val), start_pos);
                }
            }
            if (current_char == 'u') {
                advance();
                if (current_char == 'l') advance();
                if (current_char == 'l') advance();
            }
            return Token(TokenType::ADDR_T, std::to_string(val), start_pos);
        } else {
            while (current_char != '\0' && isCharInSet(current_char, "1234567890flsaynui'")) {
                if (current_char == 'l') {
                    is_long = true;
                    advance();
                    break;
                } else if (current_char == 's') {
                    is_short = true;
                    advance();
                    if (current_char == 'u') {
                        advance();
                        is_nibble = true;
                    }
                    break;
                } else if (current_char == 'a' || current_char == 'u') {
                    is_addrt = true;
                    advance();
                    if (current_char == 's') {
                        advance();
                        is_long = true;
                    } else if (current_char == 'u') {
                        advance();
                        is_nibble = true;
                    }
                    if (current_char == 'l') advance();
                    if (current_char == 'l') advance();
                    break;
                } else if (current_char == 'y') {
                    advance();
                    is_byte = true;
                    break;
                } else if (current_char == 'n') {
                    advance();
                    is_nibble = true;
                    break;
                } else if (current_char == 'i') {
                    advance();
                    if (current_char == 'u') {
                        advance();
                        is_nibble = true;
                        is_short = true;
                        is_long = true;
                    }
                    break;
                } else if (current_char == '\'') {
                    if (num.empty() || !std::isdigit(static_cast<unsigned char>(text[index + 1]))) {
                        throw new InvalidSyntaxError("QC-IC03: ' delimiter must appear between digits", start_pos);
                    }
                    advance();
                } else {
                    num += current_char;
                    advance();
                }
            }
        }
        if (is_short && is_long && is_nibble) return Token(TokenType::I32U_T, num, start_pos);
        if (is_short && is_nibble) return Token(TokenType::I16U_T, num, start_pos);
        if (is_addrt && is_long) return Token(TokenType::AI64_T, num, start_pos);
        if (is_addrt && is_nibble) return Token(TokenType::AI64U_T, num, start_pos);
        if (is_byte) return Token(TokenType::BYTE, num, start_pos);
        if (is_nibble) return Token(TokenType::NIBBLE, num, start_pos);
        if (is_addrt) return Token(TokenType::ADDR_T, num, start_pos);
        if (is_long) return Token(TokenType::LONG_INT, num, start_pos);
        if (is_short) return Token(TokenType::SHORT_INT, num, start_pos);
        return Token(TokenType::INT, num, start_pos);
    }
    struct FunctionType {
        std::vector<std::string> params;
        std::vector<std::string> returns;
    };

    bool parseFunctionType(const std::string& type, FunctionType& result) {
        std::string s = trim(type);
        if (s.size() < 2 || s.compare(0, 2, "fn") != 0) return false;
        size_t open = s.find('(', 2);
        if (open == std::string::npos) return false;
        for (size_t i = 2; i < open; ++i) {
            if (!std::isspace(static_cast<unsigned char>(s[i]))) return false;
        }
        int depth = 0;
        size_t close = std::string::npos;
        for (size_t i = open; i < s.size(); ++i) {
            if (s[i] == '(') {
                ++depth;
            } else if (s[i] == ')') {
                if (--depth < 0) return false;
                if (depth == 0) {
                    close = i;
                    break;
                }
            }
        }
        if (close == std::string::npos) return false;
        std::string paramsText = s.substr(open + 1, close - open - 1);
        std::string rest = trim(s.substr(close + 1));
        if (rest.size() < 2 || rest[0] != '-' || rest[1] != '>') return false;
        std::string returnsText = trim(rest.substr(2));
        if (returnsText.empty()) return false;
        FunctionType parsed;
        if (!trim(paramsText).empty()) {
            parsed.params = splitTopLevel(paramsText);
            for (auto& param : parsed.params) param = trim(param);
        }
        parsed.returns = splitTopLevel(returnsText);
        for (auto& ret : parsed.returns) ret = trim(ret);
        result = std::move(parsed);
        return true;
    }
    std::vector<std::string> splitTopLevel(const std::string& text, char delimiter = ',') {
        std::vector<std::string> result;
        size_t start = 0;
        int parens = 0;
        int brackets = 0;
        int angles = 0;
        for (size_t i = 0; i < text.size(); ++i) {
            switch (text[i]) {
            case '(': ++parens; break;
            case ')': --parens; break;
            case '[': ++brackets; break;
            case ']': --brackets; break;
            case '<': ++angles; break;
            case '>': --angles; break;
            default: break;
            }
            if (text[i] == delimiter && parens == 0 && brackets == 0 && angles == 0) {
                result.push_back(text.substr(start, i - start));
                start = i + 1;
            }
        }
        result.push_back(text.substr(start));
        return result;
    }
    llvm::Value* castValue(llvm::Value* rhs, llvm::Type* destTy, std::string lhsTypeString = "", std::string rhsTypeString = "",
                           Position pos = Position(), bool allow_implicit_ctor = true) {
        if (classTypes.count(lhsTypeString) || genericClasses.count(baseTypeName(lhsTypeString))) {
            if (rhs->getType()->isArrayTy()) {
                llvm::Value* res = decayArrayToClass(rhs, lhsTypeString,
                                                     builder->getInt64(llvm::cast<llvm::ArrayType>(rhs->getType())->getArrayNumElements()));
                if (res)
                    return res;
                else {
                    cg_error(pos, "no valid operator[]= method found on class " + lhsTypeString, "QC-S140");
                    return nullptr;
                }
            }
        }
        bool lhsUnsigned = is_unsigned_type(lhsTypeString);
        bool rhsUnsigned = is_unsigned_type(rhsTypeString);
        llvm::Type* srcTy = rhs->getType();
        if (destTy->isArrayTy() && rhs->hasName()) {
            if (auto* global = llvm::dyn_cast<llvm::GlobalVariable>(rhs)) {
                if (global->getValueType()->isArrayTy()) {
                    auto* srcArrTy = llvm::cast<llvm::ArrayType>(global->getValueType());
                    auto* destArrTy = llvm::cast<llvm::ArrayType>(destTy);
                    auto srcLen = srcArrTy->getNumElements();
                    auto destLen = destArrTy->getNumElements();
                    if (srcArrTy->getArrayElementType() != destArrTy->getArrayElementType()) {
                        cg_error(pos, "array element type mismatch in assignment", "QC-T032");
                        return nullptr;
                    }
                    if (srcLen > destLen) {
                        cg_error(pos, "source array is larger than destination array", "QC-S148");
                        return nullptr;
                    }
                    auto* dst = createEntryAlloca("array_copy", destArrTy);
                    auto bytes = module->getDataLayout().getTypeAllocSize(srcArrTy);
                    builder->CreateMemCpyInline(dst, llvm::MaybeAlign(), global, llvm::MaybeAlign(), builder->getInt64(bytes));
                    if (destLen > srcLen) {
                        builder->CreateMemSetInline(builder->CreateGEP(destArrTy, dst, {builder->getInt32(0), builder->getInt32(srcLen)}),
                                                    llvm::MaybeAlign(), builder->getInt8(0),
                                                    builder->getInt64(module->getDataLayout().getTypeAllocSize(destArrTy) - bytes));
                    }
                    return builder->CreateLoad(destArrTy, dst);
                }
            }
        }
        if (srcTy != destTy) {
            if (srcTy->isPointerTy() && !destTy->isPointerTy() && rhsTypeString.ends_with("&")) {
                rhsTypeString.pop_back();
                llvm::Type* newbase = llvmTypeFor(rhsTypeString);
                if (newbase && !newbase->isPointerTy()) {
                    rhs = builder->CreateLoad(newbase, rhs);
                    srcTy = newbase;
                }
            }
            if (srcTy->isFloatTy() && destTy->isDoubleTy()) {
                warn("implicit-extend", pos, "implicit extension in assignment", "QC-W012");
                rhs = builder->CreateFPExt(rhs, destTy, "f2d");
            } else if (destTy->isPointerTy() && srcTy->isIntegerTy() &&
                       (rhs == llvm::ConstantInt::get(srcTy, 1) || rhs == llvm::ConstantInt::get(srcTy, 0))) {
                rhs = llvm::ConstantExpr::getIntToPtr(llvm::cast<llvm::Constant>(rhs), destTy);
            } else if (srcTy->isArrayTy() && destTy->isPointerTy()) {
                rhs = this->decayArrayToPointer(rhs);
            } else if (srcTy->isArrayTy() && destTy->isArrayTy()) {
                auto* srcArrTy = llvm::cast<llvm::ArrayType>(srcTy);
                auto* destArrTy = llvm::cast<llvm::ArrayType>(destTy);
                if (srcArrTy->getElementType() != destArrTy->getElementType()) {
                    cg_error(pos, "array element type mismatch in assignment", "QC-T032");
                    return nullptr;
                }
                uint64_t srcLen = srcArrTy->getNumElements();
                uint64_t destLen = destArrTy->getNumElements();
                if (srcLen > destLen) {
                    cg_error(pos, "source array is larger than destination array", "QC-S148");
                    return nullptr;
                }
                if (!rhs->getType()->isPointerTy()) {
                    auto* tmp = createEntryAlloca("src_array_tmp", srcArrTy);
                    builder->CreateStore(rhs, tmp);
                    rhs = tmp;
                }
                llvm::AllocaInst* newArr = createEntryAlloca("array_copy", destArrTy);
                uint64_t bytes = srcLen * srcArrTy->getElementType()->getPrimitiveSizeInBits() / 8;
                builder->CreateMemCpy(newArr, llvm::MaybeAlign(), rhs, llvm::MaybeAlign(), bytes);
                if (destLen > srcLen) {
                    llvm::Value* zeroStart = builder->CreateGEP(destArrTy, newArr, {builder->getInt32(0), builder->getInt32(srcLen)});
                    uint64_t zeroBytes = (destLen - srcLen) * srcArrTy->getElementType()->getPrimitiveSizeInBits() / 8;
                    builder->CreateMemSetInline(zeroStart, llvm::MaybeAlign(), builder->getInt8(0), builder->getInt64(zeroBytes));
                }
                rhs = newArr;
            } else if (srcTy->isDoubleTy() && destTy->isFloatTy()) {
                cg_error(pos, "cannot assign double to float (loses percision)", "QC-S149");
                return nullptr;
            } else if (srcTy->isIntegerTy() && destTy->isIntegerTy()) {
                unsigned srcBits = srcTy->getIntegerBitWidth();
                unsigned destBits = destTy->getIntegerBitWidth();
                if (srcBits > destBits) {
                    warn("truncation", pos, "implicit truncation in assignment", "QC-W011");
                    rhs = builder->CreateTrunc(rhs, destTy, "trunc");
                } else if (srcBits < destBits) {
                    warn("implicit-extend", pos, "implicit extension in assignment", "QC-W012");
                    rhs = rhsUnsigned ? builder->CreateZExt(rhs, destTy, "zext") : builder->CreateSExt(rhs, destTy, "sext");
                }
            } else if (srcTy->isFloatingPointTy() && destTy->isIntegerTy()) {
                warn("implicit-int-float", pos, "implicit cast between integer and decimal type in assignment", "QC-W013");
                rhs = lhsUnsigned ? builder->CreateFPToUI(rhs, destTy, "f2i") : builder->CreateFPToSI(rhs, destTy, "f2i");
            } else if (srcTy->isIntegerTy() && destTy->isFloatingPointTy()) {
                warn("implicit-int-float", pos, "implicit cast between integer and decimal type in assignment", "QC-W013");
                rhs = rhsUnsigned ? builder->CreateUIToFP(rhs, destTy, "i2f") : builder->CreateSIToFP(rhs, destTy, "i2f");
            } else if (allow_implicit_ctor && destTy->isStructTy()) {
                auto* st = llvm::dyn_cast<llvm::StructType>(destTy);
                if (st && !st->isOpaque() && !st->isLiteral()) {
                    std::string mangledClassName = st->getName().str();
                    std::string classShortName = mangledClassName;
                    if (size_t sep = mangledClassName.rfind("::"); sep != std::string::npos) {
                        classShortName = baseTypeName(mangledClassName.substr(sep + 2));
                    }
                    std::string srcType = !rhsTypeString.empty() ? resolveTypeName(rhsTypeString, false) : "";
                    std::vector<llvm::Type*> candidateArgTypes = srcType.empty() ? std::vector<llvm::Type*>{}
                                                                                 : std::vector<llvm::Type*>{llvmTypeFor(srcType)};
                    if (!candidateArgTypes.empty() && !candidateArgTypes[0]) {
                        cg_error(pos, "type mismatch in assignment in compiled mode", "QC-T033");
                        return nullptr;
                    }
                    llvm::Function* ctor = !candidateArgTypes.empty()
                                               ? findMethodOverloadFromTypes(mangledClassName, classShortName, candidateArgTypes, {srcType})
                                               : nullptr;
                    if (ctor) {
                        llvm::AllocaInst* tmpInstance = createEntryAlloca("implicit_ctor_tmp", destTy);
                        builder->CreateMemSet(tmpInstance, builder->getInt8(0), module->getDataLayout().getTypeAllocSize(destTy), llvm::MaybeAlign());
                        llvm::Type* ctorParamTy = ctor->getFunctionType()->getParamType(1);
                        llvm::Value* ctorArg = rhs;
                        if (ctorArg->getType() != ctorParamTy) { ctorArg = castValue(ctorArg, ctorParamTy, "", rhsTypeString, pos); }
                        builder->CreateCall(ctor, {tmpInstance, ctorArg});
                        return builder->CreateLoad(destTy, tmpInstance, "implicit_ctor_val");
                    } else {
                        cg_error(pos, "failed to find default constructor `" + mangledClassName + "(" + srcType + ")", "QC-T033");
                        return nullptr;
                    }
                }
            } else {
                cg_error(pos, "type mismatch in assignment in compiled mode", "QC-T033");
                return nullptr;
            }
        }
        if (rhsTypeString.ends_with("&") && destTy->isPointerTy()) { // i hate references. if only i didn't need operator[]
            std::string stripped = rhsTypeString.substr(0, rhsTypeString.size() - 1);
            if (!lhsTypeString.ends_with("&")) rhs = builder->CreateLoad(llvmTypeFor(stripped), rhs, "deref_ref");
        }
        return rhs;
    }
    // i'm not sure if it's decaying or undecaying the array.
    llvm::Value* decayArrayToClass(llvm::Value* array, std::string mangledName, llvm::Value* len, llvm::Value* out = nullptr) {
        array = decayArrayToPointer(array);
        if (array == nullptr) { return nullptr; }
        bool no_out = out == nullptr;
        if (!out) { out = createEntryAlloca("type_decay", llvmTypeFor(mangledName)); }
        llvm::Function* opMethod = findMethodOverload(mangledName, "operator[]=", {array, len});
        if (opMethod) {
            emitVirtualOrDirectCall(mangledName, "operator[]=", out, {array, len});
        } else {
            return nullptr;
        }
        auto vtableIt = vtables.find(mangledName);
        if (vtableIt != vtables.end()) {
            llvm::Value* vptrField = builder->CreateStructGEP(llvmTypeFor(mangledName), out, 0, "vptr_field");
            builder->CreateStore(vtableIt->second, vptrField);
        }
        return no_out ? builder->CreateLoad(llvmTypeFor(mangledName), out) : out;
    }
    size_t getIndirectionLevel(std::string_view type) {
        size_t level = 0;
        auto stripWord = [&](std::string_view word) -> bool {
            while (!type.empty() && std::isspace(static_cast<unsigned char>(type.back()))) { type.remove_suffix(1); }
            if (type.ends_with(word)) {
                size_t pos = type.size() - word.size();
                if (pos == 0 || !std::isalnum(static_cast<unsigned char>(type[pos - 1])) && type[pos - 1] != '_') {
                    type.remove_suffix(word.size());
                    return true;
                }
            }
            return false;
        };
        while (!type.empty() && std::isspace(static_cast<unsigned char>(type.back()))) { type.remove_suffix(1); }
        if (!type.empty() && type.back() == ']') {
            size_t openBracket = type.rfind('[');
            if (openBracket != std::string_view::npos) {
                type = type.substr(0, openBracket);
                level++;
            }
        }
        while (true) {
            while (stripWord("const") || stripWord("volatile")) {}
            while (!type.empty() && std::isspace(static_cast<unsigned char>(type.back()))) { type.remove_suffix(1); }
            if (!type.empty() && type.back() == '*') {
                level++;
                type.remove_suffix(1);
            } else {
                break;
            }
        }
        return level;
    }
    std::unordered_map<std::string, llvm::DIType*> debug_types;
    llvm::DIType* getDebugType(std::string type) {
        if (!config.debug_symbols || !diBuilder) return nullptr;
        type = resolveTypeName(type, false);
        if (auto it = debug_types.find(type); it != debug_types.end()) return it->second;
        if (is_primitive_type(type)) {
            if (type == "void") {
                debug_types[type] = diBuilder->createUnspecifiedType("void");
                return debug_types[type];
            }
            const llvm::DataLayout& datalayout = module->getDataLayout();
            debug_types[type] = diBuilder->createBasicType(type, datalayout.getTypeSizeInBits(llvmTypeFor(type)),
                                                           is_primint_type(type) || type == "char"
                                                               ? is_unsigned_type(type) ? llvm::dwarf::DW_ATE_unsigned : llvm::dwarf::DW_ATE_signed
                                                               : llvm::dwarf::DW_ATE_float);
            return debug_types[type];
        } else if (type.ends_with("*") || type.ends_with("&")) {
            std::string pointeeType = type;
            pointeeType.pop_back();
            llvm::DIType* pointee = nullptr;
            std::string base = baseTypeName(resolveTypeName(pointeeType, false));
            bool describable = is_primitive_type(pointeeType) || pointeeType == "void" || pointeeType.ends_with("*") || pointeeType.ends_with("&") ||
                               pointeeType.ends_with("]") || pointeeType.starts_with("(") || trim(pointeeType).starts_with("fn") ||
                               userTypes.count(base);
            if (describable) {
                pointee = getDebugType(pointeeType);
            } else {
                auto& slot = debug_types[pointeeType];
                if (!slot) slot = diBuilder->createForwardDecl(llvm::dwarf::DW_TAG_structure_type, pointeeType, compileUnit, nullptr, 0);
                pointee = slot;
            }
            debug_types[type] = diBuilder->createPointerType(pointee, getPtrSize(), 0, std::nullopt, type);
            return debug_types[type];
        } else if (type.starts_with("(")) {
            const llvm::DataLayout& datalayout = module->getDataLayout();
            llvm::StructType* st = llvm::cast<llvm::StructType>(llvmTypeFor(type));
            const llvm::StructLayout* sl = datalayout.getStructLayout(st);
            std::vector<llvm::Metadata*> members;
            auto elements = getTupleFieldTypes(type);
            for (size_t i = 0; i < elements.size(); ++i) {
                llvm::Type* elementType = st->getElementType(i);
                llvm::DIType* elementDIType = getDebugType(elements[i]);
                members.push_back(diBuilder->createMemberType(
                    compileUnit, std::to_string(i), nullptr, 0, datalayout.getTypeAllocSizeInBits(elementType),
                    datalayout.getABITypeAlign(elementType).value() * 8, sl->getElementOffsetInBits(i), llvm::DINode::FlagZero, elementDIType));
            }
            llvm::DINodeArray member = diBuilder->getOrCreateArray(members);
            debug_types[type] = diBuilder->createStructType(compileUnit, type, nullptr, 0, datalayout.getTypeAllocSizeInBits(st),
                                                            datalayout.getABITypeAlign(st).value() * 8, llvm::DINode::FlagZero, nullptr, member);
            return debug_types[type];
        } else if (trim(type).starts_with("fn")) {
            FunctionType parsed;
            if (!parseFunctionType(type, parsed)) return nullptr;
            std::vector<llvm::Metadata*> types;
            types.reserve(1 + parsed.params.size());
            if (parsed.returns.size() == 1 && parsed.returns[0] == "void") {
                types.push_back(nullptr);
            } else if (parsed.returns.size() == 1) {
                types.push_back(getDebugType(parsed.returns[0]));
            }
            for (const std::string& param : parsed.params) {
                llvm::DIType* paramType = getDebugType(param);
                if (!paramType) return nullptr;
                types.push_back(paramType);
            }
            llvm::DITypeArray typeArray = diBuilder->getOrCreateTypeArray(types);
            debug_types[type] = diBuilder->createSubroutineType(typeArray);
            return debug_types[type];
        } else if (type.ends_with("]")) {
            size_t bracket = type.rfind('[');
            if (bracket == std::string::npos) return nullptr;
            std::string elementTypeName = trim(type.substr(0, bracket));
            std::string countText = trim(type.substr(bracket + 1, type.size() - bracket - 2));
            llvm::DIType* elementDIType = getDebugType(elementTypeName);
            if (!elementDIType) return nullptr;
            const llvm::DataLayout& datalayout = module->getDataLayout();
            if (countText.empty()) {
                debug_types[type] = diBuilder->createPointerType(elementDIType, datalayout.getPointerSizeInBits());
            } else {
                size_t elementCount = std::stoull(countText);
                llvm::Type* arrayLLVMType = llvmTypeFor(type);
                auto* arrayType = llvm::cast<llvm::ArrayType>(arrayLLVMType);
                auto* subrange = diBuilder->getOrCreateSubrange(0, static_cast<int64_t>(elementCount));
                llvm::DINodeArray subscripts = diBuilder->getOrCreateArray({subrange});
                debug_types[type] = diBuilder->createArrayType(datalayout.getTypeAllocSizeInBits(arrayType),
                                                               datalayout.getABITypeAlign(arrayType).value() * 8, elementDIType, subscripts);
            }
            return debug_types[type];
        } else if (type == "...") {
            debug_types[type] = diBuilder->createUnspecifiedType("...");
            return debug_types[type];
        } else if (userTypes.count(baseTypeName(type))) {
            UserTypeInfo ifo = userTypes[baseTypeName(type)];
            auto file = getDebugFile(ifo.pos.file_id);
            uint64_t line = getLineNoFromPos(ifo.pos);
            llvm::Type* ty = llvmTypeFor(type);
            llvm::StructType* st = llvm::cast<llvm::StructType>(ty);
            const llvm::DataLayout& datalayout = module->getDataLayout();
            const llvm::StructLayout* layout = datalayout.getStructLayout(st);
            auto oldNamespaceStack = namespaceStack;
            namespaceStack.clear();
            if (!ifo.namespace_path.empty()) {
                size_t start = 0;
                size_t pos;
                while ((pos = ifo.namespace_path.find("::", start)) != std::string::npos) {
                    namespaceStack.push_back(ifo.namespace_path.substr(start, pos - start));
                    start = pos + 2;
                }
                namespaceStack.push_back(ifo.namespace_path.substr(start));
            }
            if (ifo.kind == UserTypeKind::Struct || ifo.kind == UserTypeKind::Class) {
                std::vector<std::string> genericParams = genericParamsFromName(type);
                auto oldGenericTypes = this->currentGenericTypes;
                auto oldGenericTypeStrings = currentGenericTypeStrings;
                auto oldNonTypeGenerics = currentNonTypeGenericValues;
                if (!ifo.generics.empty()) {
                    if (!fulfillsGenericConstraints(ifo.generics, genericParams, ifo.pos)) {
                        this->currentGenericTypes = oldGenericTypes;
                        currentGenericTypeStrings = oldGenericTypeStrings;
                        currentNonTypeGenericValues = oldNonTypeGenerics;
                        namespaceStack = oldNamespaceStack;
                        return nullptr;
                    }
                }
                auto* fwd = diBuilder->createReplaceableCompositeType(
                    ifo.kind == UserTypeKind::Class ? llvm::dwarf::DW_TAG_class_type : llvm::dwarf::DW_TAG_structure_type, type, compileUnit, file,
                    line, 0, datalayout.getTypeAllocSizeInBits(st), datalayout.getABITypeAlign(st).value() * 8);
                debug_types[type] = fwd;
                std::vector<llvm::Metadata*> members;
                for (size_t i = 0; i < ifo.fields.size(); i++) {
                    const StructField& field = ifo.fields[i];
                    llvm::Type* fieldType = st->getElementType(i);
                    members.push_back(diBuilder->createMemberType(
                        file, field.name, file, line, datalayout.getTypeAllocSizeInBits(fieldType), datalayout.getABITypeAlign(fieldType).value() * 8,
                        layout->getElementOffsetInBits(i), llvm::DINode::FlagZero, getDebugType(field.type)));
                }
                size_t num_statics = 0;
                for (size_t i = 0; i < ifo.classFields.size(); i++) {
                    const ClassField& field = ifo.classFields[i];
                    if (field.isStatic) {
                        num_statics++;
                        continue;
                    }
                    llvm::Type* fieldType = st->getElementType(i - num_statics);
                    members.push_back(diBuilder->createMemberType(
                        file, field.name, file, line, datalayout.getTypeAllocSizeInBits(fieldType), datalayout.getABITypeAlign(fieldType).value() * 8,
                        layout->getElementOffsetInBits(i - num_statics), llvm::DINode::FlagZero, getDebugType(field.type)));
                }
                llvm::DINodeArray member_array = diBuilder->getOrCreateArray(members);
                debug_types[type] = diBuilder->createStructType(compileUnit, type, file, line, datalayout.getTypeAllocSizeInBits(st),
                                                                datalayout.getABITypeAlign(st).value() * 8, llvm::DINode::FlagZero, nullptr,
                                                                member_array);
                diBuilder->replaceTemporary(llvm::TempDIType(fwd), debug_types[type]);
                this->currentGenericTypes = oldGenericTypes;
                this->currentGenericTypeStrings = oldGenericTypeStrings;
                currentNonTypeGenericValues = oldNonTypeGenerics;
                namespaceStack = oldNamespaceStack;
                return debug_types[type];
            } else if (ifo.kind == UserTypeKind::Enum) {
                std::vector<std::string> genericParams = genericParamsFromName(type);
                auto oldGenericTypes = this->currentGenericTypes;
                auto oldGenericTypeStrings = currentGenericTypeStrings;
                auto oldNonTypeGenerics = currentNonTypeGenericValues;
                if (!ifo.generics.empty()) {
                    if (!fulfillsGenericConstraints(ifo.generics, genericParams, ifo.pos)) {
                        this->currentGenericTypes = oldGenericTypes;
                        currentGenericTypeStrings = oldGenericTypeStrings;
                        currentNonTypeGenericValues = oldNonTypeGenerics;
                        namespaceStack = oldNamespaceStack;
                        return nullptr;
                    }
                }
                auto* fwd = diBuilder->createReplaceableCompositeType(llvm::dwarf::DW_TAG_enumeration_type, type, compileUnit, file, line, 0,
                                                                      datalayout.getTypeAllocSizeInBits(st),
                                                                      datalayout.getABITypeAlign(st).value() * 8);
                debug_types[type] = fwd;
                auto* tagLLVMType = st->getElementType(0);
                auto* tagDIType = getDebugType(ifo.enumType);
                auto* discriminant = diBuilder->createMemberType(
                    compileUnit, "discriminant", file, line, datalayout.getTypeAllocSizeInBits(tagLLVMType),
                    datalayout.getABITypeAlign(tagLLVMType).value() * 8, layout->getElementOffsetInBits(0), llvm::DINode::FlagZero, tagDIType);
                std::vector<llvm::Metadata*> variants;
                for (const EnumEntry& entry : ifo.enumEntries) {
                    std::vector<llvm::Metadata*> payloadMembers;
                    for (size_t i = 0; i < entry.tags.size(); ++i) {
                        llvm::DIType* payloadDIType = getDebugType(entry.tags[i]);
                        payloadMembers.push_back(diBuilder->createMemberType(
                            compileUnit, resolveTypeName(entry.tags[i], false), file, line, payloadDIType->getSizeInBits(),
                            payloadDIType->getAlignInBits(), layout->getElementOffsetInBits(i + 1), llvm::DINode::FlagZero, payloadDIType));
                    }
                    variants.push_back(diBuilder->createVariantMemberType(
                        compileUnit, diBuilder->getOrCreateArray(payloadMembers),
                        llvm::cast<llvm::Constant>(emitExpr(NumberNode{make_number(ifo.pos, entry.value)})), nullptr));
                }
                llvm::DINodeArray variant = diBuilder->getOrCreateArray(variants);
                auto* variantPart = diBuilder->createVariantPart(compileUnit, "", file, line, datalayout.getTypeAllocSizeInBits(st),
                                                                 datalayout.getABITypeAlign(st).value() * 8, llvm::DINode::FlagZero, discriminant,
                                                                 variant);
                llvm::DINodeArray members = diBuilder->getOrCreateArray({discriminant, variantPart});
                debug_types[type] = diBuilder->createStructType(compileUnit, type, file, line, datalayout.getTypeAllocSizeInBits(st),
                                                                datalayout.getABITypeAlign(st).value() * 8, llvm::DINode::FlagZero, nullptr, members);
                diBuilder->replaceTemporary(llvm::TempDIType(fwd), debug_types[type]);
                this->currentGenericTypes = oldGenericTypes;
                this->currentGenericTypeStrings = oldGenericTypeStrings;
                currentNonTypeGenericValues = oldNonTypeGenerics;
                namespaceStack = oldNamespaceStack;
                return debug_types[type];
            } else if (ifo.kind == UserTypeKind::Union) {
                const llvm::DataLayout& datalayout = module->getDataLayout();
                auto* st = llvm::cast<llvm::StructType>(llvmTypeFor(type));
                const llvm::StructLayout* sl = datalayout.getStructLayout(st);
                std::vector<llvm::Metadata*> members;
                llvm::Type* tagType = st->getElementType(0);
                llvm::DIType* tagDIType = getDebugType(ifo.enumType == "" ? "int" : ifo.enumType);
                members.push_back(diBuilder->createMemberType(compileUnit, "tag", file, line, datalayout.getTypeAllocSizeInBits(tagType),
                                                              datalayout.getABITypeAlign(tagType).value() * 8, sl->getElementOffsetInBits(0),
                                                              llvm::DINode::FlagZero, tagDIType));
                llvm::Type* payloadType = st->getElementType(1);
                llvm::DIType* payloadDIType = diBuilder->createPointerType(diBuilder->createUnspecifiedType("void"),
                                                                           datalayout.getPointerSizeInBits());
                members.push_back(diBuilder->createMemberType(compileUnit, "value", file, line, datalayout.getTypeAllocSizeInBits(payloadType),
                                                              datalayout.getABITypeAlign(payloadType).value() * 8, sl->getElementOffsetInBits(1),
                                                              llvm::DINode::FlagZero, payloadDIType));
                llvm::DINodeArray memberArray = diBuilder->getOrCreateArray(members);
                debug_types[type] = diBuilder->createStructType(compileUnit, type, file, line, datalayout.getTypeAllocSizeInBits(st),
                                                                datalayout.getABITypeAlign(st).value() * 8, llvm::DINode::FlagZero, nullptr,
                                                                memberArray);
                namespaceStack = oldNamespaceStack;
                return debug_types[type];
            } else if (ifo.kind == UserTypeKind::RawUnion) {
                std::vector<std::string> genericParams = genericParamsFromName(type);
                auto oldGenericTypes = this->currentGenericTypes;
                auto oldGenericTypeStrings = currentGenericTypeStrings;
                auto oldNonTypeGenerics = currentNonTypeGenericValues;
                if (!ifo.generics.empty()) {
                    if (!fulfillsGenericConstraints(ifo.generics, genericParams, ifo.pos)) {
                        this->currentGenericTypes = oldGenericTypes;
                        currentGenericTypeStrings = oldGenericTypeStrings;
                        currentNonTypeGenericValues = oldNonTypeGenerics;
                        namespaceStack = oldNamespaceStack;
                        return nullptr;
                    }
                }
                auto* fwd = diBuilder->createReplaceableCompositeType(llvm::dwarf::DW_TAG_union_type, type, compileUnit, file, line, 0,
                                                                      datalayout.getTypeAllocSizeInBits(st),
                                                                      datalayout.getABITypeAlign(st).value() * 8);
                debug_types[type] = fwd;
                std::vector<llvm::Metadata*> members;
                for (size_t i = 0; i < ifo.fields.size(); ++i) {
                    const auto& member = ifo.fields[i];
                    llvm::DIType* memberDIType = getDebugType(member.type);
                    if (memberDIType)
                        members.push_back(diBuilder->createMemberType(compileUnit, member.name, file, line, memberDIType->getSizeInBits(),
                                                                      memberDIType->getAlignInBits(), 0, llvm::DINode::FlagZero, memberDIType));
                }
                llvm::DINodeArray memberArray = diBuilder->getOrCreateArray(members);
                debug_types[type] = diBuilder->createUnionType(compileUnit, type, file, line, datalayout.getTypeAllocSizeInBits(ty),
                                                               datalayout.getABITypeAlign(ty).value() * 8, llvm::DINode::FlagZero, memberArray);
                diBuilder->replaceTemporary(llvm::TempDIType(fwd), debug_types[type]);
                this->currentGenericTypes = oldGenericTypes;
                this->currentGenericTypeStrings = oldGenericTypeStrings;
                currentNonTypeGenericValues = oldNonTypeGenerics;
                namespaceStack = oldNamespaceStack;
                return debug_types[type];
            }
            namespaceStack = oldNamespaceStack;
        }
        cg_error(Position(), "unknown type: " + type);
        return nullptr;
    }
    llvm::Value* emitModifierNode(ModifierNode* node) {
        setDebugLocation(node->getPos());
        if (!node || node->modifiers.empty()) { return emitExpr(node->node); }
        llvm::Value* currentValue = emitExpr(node->node);
        if (!currentValue) return nullptr;
        std::string currentTypeStr = getExpressionType(node->node, false);
        for (int i = (int)node->modifiers.size() - 1; i >= 0; --i) {
            Token modTok = node->modifiers[i];
            if (!modifiers.count(modTok.value)) {
                cg_error(modTok.pos, "unknown modifier '" + modTok.value + "'", "QC-S112");
                addTypeNotes(modTok.value, modTok.pos, UserTypeKind::Modifier);
                return nullptr;
            }
            ModifierInfo& modInfo = modifiers[modTok.value];
            if (!modInfo.onUse) {
                cg_error(modTok.pos, "modifier '" + modTok.value + "' has no 'on_use' handler", "QC-S301");
                return nullptr;
            }
            static unsigned onUseId = 0;
            Token helperNameTok = modTok;
            helperNameTok.value = "_on_use_" + modTok.value + "_" + std::to_string(onUseId++);
            std::list<Parameter> params;
            Parameter valParam;
            valParam.name = Token{TokenType::IDENTIFIER, "value", modTok.pos};
            valParam.type = Token{TokenType::IDENTIFIER, currentTypeStr, modTok.pos};
            params.push_back(valParam);
            enterScope();
            varTypes["value"] = currentTypeStr;
            std::string deducedRetType = "void";
            for (auto& stmt : modInfo.onUse->statements) {
                if (std::holds_alternative<ReturnNode*>(stmt)) {
                    auto* retNode = std::get<ReturnNode*>(stmt);
                    if (retNode) { deducedRetType = getExpressionType(retNode->value, false); }
                    break;
                }
            }
            exitScope();
            std::vector<Token> retTypes;
            if (deducedRetType != "void") { retTypes.push_back(Token{TokenType::IDENTIFIER, deducedRetType, modTok.pos}); }
            FuncDefNode helperFn(retTypes, std::optional<Token>(helperNameTok), params, modInfo.onUse);
            llvm::Function* helperFunc = emitFuncDef(helperFn);
            if (!helperFunc) return nullptr;
            currentValue = builder->CreateCall(helperFunc, {currentValue});
        }
        return currentValue;
    }
    std::string get_return_type(unsigned index = 0) {
        auto* md = currentFunction->getMetadata("qc.return_types");
        if (!md || index >= md->getNumOperands()) return "";
        auto* s = llvm::dyn_cast<llvm::MDString>(md->getOperand(index));
        return s ? s->getString().str() : "";
    }
    bool returnsRef(unsigned index = 0) {
        auto* md = currentFunction->getMetadata("qc.return_types");
        if (!md || index >= md->getNumOperands()) return false;

        auto* s = llvm::dyn_cast<llvm::MDString>(md->getOperand(index));
        return s && s->getString().ends_with("&");
    }
    llvm::Value* derefIfReference(llvm::Value* val, AnyNode& argNode) {
        val = normalizeValue(val, argNode);
        if (!val || !val->getType()->isPointerTy()) return val;
        std::string qcType = substituteGenerics(getExpressionType(argNode, false));
        if (!qcType.ends_with("&")) return val;
        if (qcType.ends_with("&")) qcType.pop_back();
        llvm::Type* pointeeTy = llvmTypeFor(qcType);
        if (!pointeeTy || pointeeTy->isVoidTy()) return val;
        return builder->CreateLoad(pointeeTy, val, "deref_ref");
    }
    llvm::Value* makeThisPtr(AnyNode& node) {
        llvm::Value* baseVal = emitLValue(node, true);
        if (!baseVal) {
            cg_error(get_pos(node), "Failed to emit this ptr", "QC-S252");
            return nullptr;
        }
        llvm::Type* baseTy = baseVal->getType();
        llvm::Value* thisPtr = baseVal;
        std::string exprTy = resolveTypeName(getExpressionType(node, false), false);
        if (auto* sTy = llvm::dyn_cast<llvm::StructType>(baseVal->getType())) {
            thisPtr = createEntryAlloca("temp_this", sTy);
            builder->CreateStore(baseVal, thisPtr);
        } else {
            if (!baseVal->getType()->isPointerTy()) {
                llvm::AllocaInst* alloc = createEntryAlloca("base_ptr", baseTy);
                builder->CreateStore(alloc, baseVal);
                thisPtr = alloc;
            }
        }
        return thisPtr;
    }
    llvm::Value* emitPropertyAddress(PropertyAccessNode& prop, bool fallback = false) {
        std::string propName = prop.property_name.value;
        llvm::Value* baseAddr = emitLValue(*prop.base);
        if (!baseAddr) {
            llvm::Value* rval = emitExpr(*prop.base);
            if (!rval) return nullptr;
            baseAddr = createEntryAlloca("temp_lval_base", rval->getType());
            builder->CreateStore(rval, baseAddr);
        }
        std::string typeName = resolveTypeName(getExpressionType(*prop.base), false);
        llvm::Type* sType = llvmTypeFor(typeName);
        if (llvm::StructType* structType = llvm::dyn_cast<llvm::StructType>(sType); structType && structType->isLiteral()) {
            if (!std::all_of(propName.begin(), propName.end(), [](unsigned char c) -> bool { return std::isdigit(c); })) {
                cg_error(get_pos(&prop), "tuple indicies must be a integer", "QC-TPL0");
                return nullptr;
            }
            size_t fieldIdx = std::stoull(propName);
            if (structType->getNumElements() <= fieldIdx) {
                cg_error(get_pos(&prop), "tuple indice too big for tuple", "QC-TPL1");
                cg_note(get_pos(&prop), "tuple has " + std::to_string(structType->getNumElements()) + " fields, got " + propName);
                return nullptr;
            }
            return builder->CreateStructGEP(structType, baseAddr, fieldIdx, propName + "_ptr");
        }
        if (isRawUnionType(sType)) {
            std::string type = getUnionFieldType(typeName, propName);
            if (type == "unknown") {
                cg_error(get_pos(&prop), "Unknown field on union " + typeName + ": " + propName + ".", "QC-RU02");
                return nullptr;
            }
            return baseAddr;
        }
        if (classTypes.count(typeName) || (genericClasses.count(baseTypeName(typeName)) && genericClasses[baseTypeName(typeName)])) {
            llvm::StructType* classTy = genericiseOrFindClass(typeName);
            int fieldIdx = getFlattenedFieldIndex(baseTypeName(typeName), propName);
            if (fieldIdx == -1) {
                cg_error(prop.property_name.pos, "field " + propName + " not found in class " + typeName, "QC-S247");
                if (propName.length() > 3) {
                    std::vector<std::pair<int, std::string>> suggestions;
                    for (auto& field : userTypes[baseTypeName(typeName)].classFields) {
                        int distance = levenshteinDistance(propName, field.name);
                        if (distance <= 2) { suggestions.push_back({distance, field.name}); }
                    }
                    std::sort(suggestions.begin(), suggestions.end());
                    if (!suggestions.empty()) {
                        std::string note = "similar fields:";
                        for (auto& [distance, name] : suggestions) { note += "\n  - `" + name + "`"; }
                        cg_note(prop.property_name.pos, note);
                    }
                }
                return nullptr;
            }
            auto [fieldOwnerClass, fieldAccess] = getFieldOwner(baseTypeName(typeName), propName);
            if (!canAccessField(baseTypeName(currentClassName), fieldOwnerClass, fieldAccess)) {
                cg_error(prop.property_name.pos, "cannot access " + fieldAccess + " field " + propName, "QC-S248");
                return nullptr;
            }
            return builder->CreateStructGEP(classTy, baseAddr, fieldIdx, propName + "_ptr");
        }
        if (structTypes.count(typeName) || (genericStructs.count(baseTypeName(typeName)) && genericStructs[baseTypeName(typeName)])) {
            auto structTy = genericiseOrFindStruct(typeName);
            auto& info = userTypes[baseTypeName(typeName)];
            int fieldIdx = -1;
            for (size_t i = 0; i < info.fields.size(); i++) {
                if (info.fields[i].name == propName) {
                    fieldIdx = (int)i;
                    break;
                }
            }
            if (fieldIdx == -1) {
                cg_error(prop.property_name.pos, "field " + propName + " not found in struct " + typeName, "QC-S302");
                if (propName.length() > 3) {
                    std::vector<std::pair<int, std::string>> suggestions;
                    for (auto& field : userTypes[baseTypeName(typeName)].fields) {
                        int distance = levenshteinDistance(propName, field.name);
                        if (distance <= 2) { suggestions.push_back({distance, field.name}); }
                    }
                    std::sort(suggestions.begin(), suggestions.end());
                    if (!suggestions.empty()) {
                        std::string note = "similar fields:";
                        for (auto& [distance, name] : suggestions) { note += "\n  - `" + name + "`"; }
                        cg_note(prop.property_name.pos, note);
                    }
                }

                return nullptr;
            }
            return builder->CreateStructGEP(structTy, baseAddr, fieldIdx, propName + "_ptr");
        }
        if (fallback) return emitExpr(&prop);
        cg_error(prop.property_name.pos, "cannot resolve address for property '" + propName + "' on type '" + typeName + "'", "QC-T060");
        return nullptr;
    }
    llvm::StructType* getOrCreateStructType(std::vector<llvm::Type*> fields, const std::string& name) {
        if (auto* existing = llvm::StructType::getTypeByName(context, name)) { return existing; }
        auto* newTy = llvm::StructType::create(context, fields, name);
        return newTy;
    }
    llvm::StructType* getOrCreateStructType(const std::string& name) {
        if (auto* existing = llvm::StructType::getTypeByName(context, name)) { return existing; }
        auto* newTy = llvm::StructType::create(context, name);
        return newTy;
    }
    std::vector<uint8_t> getConsts(const AnyNode& node) {
        if (auto var = std::get_if<VarAccessNode*>(&node)) {
            std::string name = (*var)->var_name_tok.value;
            if (name == "this") { return {false, false}; }
            return resolveVarConsts(name);
        } else if (auto unary = std::get_if<UnaryOpNode*>(&node)) {
            auto copy = getConsts((*unary)->node);
            if (!copy.empty()) copy.pop_back();
            return copy;
        }
        return {};
    }
    llvm::Value* emitLValue(AnyNode& node, bool fallback = false) {
        if (auto var = std::get_if<VarAccessNode*>(&node)) {
            std::string name = (*var)->var_name_tok.value;
            if (name == "this") {
                if (currentThis) {
                    return currentThis;
                } else {
                    cg_error((*var)->var_name_tok.pos, "'this' used outside class method", "QC-S150");
                    return nullptr;
                }
            }
            llvm::Value* addr = getVarAddress(name);
            if (addr) return addr;
            if (llvm::Value* fn = resolveFunction(name)) return fn;
            if (fallback) return emitExpr(node);
            return nullptr;
        } else if (auto unary = std::get_if<UnaryOpNode*>(&node)) {
            if ((*unary)->op_tok.type == TokenType::MUL) {
                if (!getConsts(*unary).empty() && getConsts(*unary).back()) {
                } else
                    return emitExpr((*unary)->node);
            }
            if ((*unary)->op_tok.type == TokenType::AMPERSAND) { return emitLValue((*unary)->node); }
            if (fallback) return emitExpr(node);
        } else if (auto prop = std::get_if<PropertyAccessNode*>(&node)) {
            return emitPropertyAddress(**prop, fallback);
        } else if (auto call = std::get_if<CallNode*>(&node)) {
            std::string retType = getExpressionType(node, false);
            if (retType.ends_with("&") || retType.ends_with("*")) { return emitExpr(node); }
            if (fallback) return emitExpr(node);
        } else if (auto method = std::get_if<MethodCallNode*>(&node)) {
            std::string retType = getExpressionType(node, false);
            if (retType.ends_with("&") || retType.ends_with("*")) { return emitExpr(node); }
            if (fallback) return emitExpr(node);
        } else if (auto arrAcc = std::get_if<ArrayAccessNode*>(&node)) {
            std::string ptrTy = resolveTypeName(getExpressionType((*arrAcc)->base), false);
            if (ptrTy.ends_with("*")) {
                ptrTy.pop_back();
                llvm::Value* base = emitExpr((*arrAcc)->base);
                if (!base) return nullptr;
                llvm::Value* idx = emitExpr((*arrAcc)->indices[0]);
                if (!idx) return nullptr;
                llvm::Type* ty = llvmTypeFor(ptrTy);
                if (!ty) return nullptr;
                return builder->CreateGEP(ty, base, idx, "lval_ptr_arr_addr");
            }
            if (ptrTy.ends_with("[]")) {
                llvm::Value* slot = emitLValue((*arrAcc)->base);
                llvm::Value* index = emitExpr((*arrAcc)->indices[0]);
                if (!slot || !index) return nullptr;
                std::string elementName = ptrTy.substr(0, ptrTy.size() - 2);
                llvm::Type* elementTy = llvmTypeFor(elementName);
                if (!elementTy) {
                    cg_error(get_pos((*arrAcc)->base), "invalid array element type: " + elementName, "QC-T061");
                    return nullptr;
                }
                llvm::Value* dataPtr = builder->CreateLoad(builder->getPtrTy(), slot, "array_data");
                return builder->CreateInBoundsGEP(elementTy, dataPtr, index, "lval_arr_addr");
            }
            if (ptrTy.ends_with("]")) {
                llvm::Value* base = emitLValue((*arrAcc)->base);
                llvm::Value* index = emitExpr((*arrAcc)->indices[0]);
                if (!base) { return nullptr; }
                llvm::Type* arrayTy = llvmTypeFor(ptrTy);
                if (!arrayTy->isArrayTy()) {
                    if (fallback) return emitExpr(node);
                    cg_error(get_pos((*arrAcc)->base), "invalid array type for indexing", "QC-T062");
                    return nullptr;
                }
                return builder->CreateGEP(arrayTy, base, {builder->getInt32(0), index}, "lval_arr_addr");
            }
            if (genericiseOrFindClass(ptrTy)) {
                llvm::Value* obj = emitLValue((*arrAcc)->base, true);
                llvm::Value* idx = emitExpr((*arrAcc)->indices[0]);
                return emitVirtualOrDirectCall(ptrTy, "operator[]", obj, {idx},
                                               {resolveTypeName(getExpressionType((*arrAcc)->indices[0], false), false)});
            }
            if (fallback) return emitExpr(node);
        }
        if (fallback) return emitExpr(node);
        return nullptr;
    }
    std::string getElementType(std::string fullType) {
        size_t start = fullType.find("<");
        size_t end = fullType.rfind(">");
        if (start != std::string::npos && end != std::string::npos) { return fullType.substr(start + 1, end - start - 1); }
        return "";
    }
    std::pair<std::string, std::string> splitMapTypes(const std::string& t) {
        size_t start = t.find("<");
        size_t end = t.rfind(">");
        std::string inner = t.substr(start + 1, end - start - 1);

        int depth = 0;
        for (size_t i = 0; i < inner.size(); i++) {
            if (inner[i] == '<') depth++;
            if (inner[i] == '>') depth--;
            if (inner[i] == ',' && depth == 0) { return {inner.substr(0, i), inner.substr(i + 1)}; }
        }
        return {inner, ""};
    }
    llvm::Value* emitPrimitiveConversion(llvm::Value* arg, const std::string& target, Position pos = Position()) {
        if (!arg) return nullptr;

        llvm::Type* ty = arg->getType();
        std::string fnName;
        llvm::Type* retTy = nullptr;
        if (target == "int") {
            retTy = builder->getInt32Ty();
            if (ty->isFloatTy() || ty->isDoubleTy())
                return builder->CreateFPToSI(arg, retTy);
            else if (ty->isIntegerTy(64))
                return builder->CreateTrunc(arg, retTy);
            else if (ty->isIntegerTy(32))
                return arg;
            else if (ty->isIntegerTy())
                return builder->CreateSExt(arg, retTy);
        } else if (target == "short int") {
            retTy = builder->getInt16Ty();
            if (ty->isFloatTy() || ty->isDoubleTy())
                return builder->CreateFPToSI(arg, retTy);
            else if (ty->isIntegerTy(64) || ty->isIntegerTy(32))
                return builder->CreateTrunc(arg, retTy);
            else if (ty->isIntegerTy(16))
                return arg;
            else if (ty->isIntegerTy())
                return builder->CreateSExt(arg, retTy);
        } else if (target == "long int") {
            retTy = builder->getIntNTy(getPtrSize());
            if (ty->isFloatTy() || ty->isDoubleTy())
                return builder->CreateFPToSI(arg, retTy);
            else if (ty == retTy)
                return arg;
            else if (ty->isIntegerTy())
                return builder->CreateSExt(arg, retTy);
        } else if (target == "float") {
            retTy = builder->getFloatTy();
            if (ty->isIntegerTy())
                return builder->CreateSIToFP(arg, retTy);
            else if (ty->isDoubleTy())
                return builder->CreateFPTrunc(arg, retTy);
            else if (ty->isFloatTy())
                return arg;
        } else if (target == "double") {
            retTy = builder->getDoubleTy();
            if (ty->isIntegerTy())
                return builder->CreateSIToFP(arg, retTy);
            else if (ty->isFloatTy())
                return builder->CreateFPExt(arg, retTy);
            else if (ty->isDoubleTy())
                return arg;
        } else if (target == "bool") {
            retTy = builder->getInt1Ty();
            if (ty->isIntegerTy(1))
                return arg;
            else if (ty->isIntegerTy())
                return builder->CreateICmpNE(arg, llvm::ConstantInt::get(ty, 0));
            else if (ty->isFloatTy() || ty->isDoubleTy())
                return builder->CreateFCmpONE(arg, llvm::ConstantFP::get(ty, 0.0));
        } else if (target == "char") {
            retTy = builder->getInt8Ty();
            if (ty->isIntegerTy(8))
                return arg;
            else if (ty->isIntegerTy())
                return builder->CreateSExtOrTrunc(arg, retTy);
        } else if (target == "addr_t") {
            retTy = builder->getIntNTy(getPtrSize());
            if (ty->isIntegerTy())
                return builder->CreateZExtOrTrunc(arg, retTy);
            else if (ty->isFloatTy() || ty->isDoubleTy())
                return builder->CreateFPToUI(arg, retTy);
        } else if (target == "byte") {
            retTy = builder->getInt8Ty();
            if (ty->isIntegerTy())
                return builder->CreateZExtOrTrunc(arg, retTy);
            else if (ty->isFloatTy() || ty->isDoubleTy())
                return builder->CreateFPToUI(arg, retTy);
        } else if (target == "nibble") {
            retTy = builder->getIntNTy(4);
            if (ty->isIntegerTy())
                return builder->CreateZExtOrTrunc(arg, retTy);
            else if (ty->isFloatTy() || ty->isDoubleTy())
                return builder->CreateFPToUI(arg, retTy);
        }

        if (fnName.empty() || !retTy) {
            cg_error(pos, "Cannot convert to " + target, "QC-S303");
            return nullptr;
        }

        llvm::Function* fn = module->getFunction(fnName);
        if (!fn) {
            llvm::FunctionType* fty = llvm::FunctionType::get(retTy, {ty}, false);
            fn = llvm::Function::Create(fty, llvm::Function::WeakODRLinkage, fnName, module);
        }

        return builder->CreateCall(fn, {arg}, "to_" + target);
    }
    std::string getFieldType(const std::string& className, const std::string& fieldName) {
        std::string currentType = className;
        if (currentType.ends_with("*") || currentType.ends_with("&")) { currentType.pop_back(); }
        if (std::all_of(fieldName.begin(), fieldName.end(), [](unsigned char c) -> bool { return std::isdigit(c); })) {
            size_t fieldIdx = std::stoull(fieldName);
            return getTupleFieldType(currentType, fieldIdx);
        }
        if (rawUnionTypes.count(currentType) || genericRawUnions.count(baseTypeName(currentType))) {
            return getUnionFieldType(baseTypeName(currentType), fieldName);
        }
        std::vector<std::string> savedNamespaceStack = namespaceStack;
        while (!currentType.empty() && userTypes.contains(baseTypeName(currentType))) {
            namespaceStack.clear();
            size_t pos = 0;
            size_t last_pos = 0;
            while ((pos = currentType.find("::", last_pos)) != std::string::npos) {
                namespaceStack.push_back(currentType.substr(last_pos, pos - last_pos));
                last_pos = pos + 2;
            }
            auto& info = userTypes[baseTypeName(currentType)];
            auto savedGenericTypeStrings = currentGenericTypeStrings;
            auto savedNonTypeGenerics = currentNonTypeGenericValues;
            currentGenericTypeStrings.clear();
            currentNonTypeGenericValues.clear();
            std::vector<std::string> concreteArgs = genericParamsFromName(currentType);
            for (size_t idx = 0; idx < info.generics.size(); ++idx) {
                GenericType gen = info.generics[idx];
                std::string val = (idx < concreteArgs.size()) ? concreteArgs[idx] : gen.defaultValue;
                if (val.empty()) continue;
                if (gen.isNonType) {
                    std::string gname = gen.name;
                    gen.name = val;
                    currentNonTypeGenericValues[gname] = gen;
                } else {
                    currentGenericTypeStrings[gen.name] = resolveTypeName(val, false);
                }
            }
            for (const auto& f : info.fields) {
                if (f.name == fieldName) {
                    std::string res = resolveTypeName(substituteGenerics(f.type), false);
                    namespaceStack = savedNamespaceStack;
                    currentGenericTypeStrings = savedGenericTypeStrings;
                    currentNonTypeGenericValues = savedNonTypeGenerics;
                    return res;
                }
            }
            for (const auto& f : info.classFields) {
                if (f.name == fieldName) {
                    std::string res = resolveTypeName(substituteGenerics(f.type), false);
                    namespaceStack = savedNamespaceStack;

                    currentGenericTypeStrings = savedGenericTypeStrings;
                    currentNonTypeGenericValues = savedNonTypeGenerics;
                    return res;
                }
            }
            namespaceStack = savedNamespaceStack;
            currentGenericTypeStrings = savedGenericTypeStrings;
            currentNonTypeGenericValues = savedNonTypeGenerics;
            currentType = info.baseClassName;
        }
        return "";
    }
    llvm::Value* emitBuiltinConversion(llvm::Value* rawArg, const std::string& target, Position pos = Position()) {
        if (!rawArg) return nullptr;
        return emitPrimitiveConversion(rawArg, target, pos);
    }
    llvm::Value* adaptArgumentForParam(llvm::Value* v, AnyNode& argNode, llvm::Type* paramTy, size_t argIndex, bool paramIsRef = false,
                                       bool paramIsUnsigned = false) {
        if (!v) return nullptr;
        llvm::Type* srcTy = v->getType();
        if (!paramIsRef && srcTy->isPointerTy()) {
            if (getExpressionType(argNode, false).ends_with("&")) { v = builder->CreateLoad(paramTy, v, "strip_ref"); }
        }
        for (auto& [unionName, unionTy] : unionTypes) {
            if (srcTy == unionTy && !isUnionType(paramTy)) {
                llvm::Value* dataPtr = builder->CreateExtractValue(v, 1, "union_data");
                if (paramTy->isPointerTy()) {
                    v = builder->CreateBitCast(dataPtr, paramTy);
                } else {
                    llvm::Value* typedPtr = builder->CreateBitCast(dataPtr, llvm::PointerType::get(context, 0));
                    v = builder->CreateLoad(paramTy, typedPtr);
                }
                srcTy = paramTy;
                break;
            }

            if (!isUnionType(srcTy) && paramTy == unionTy) {
                int tag = findUnionVariantTag(unionName, v);
                if (tag == -1) {
                    cg_error(get_pos(argNode), "argument doesn't match union variant for " + unionName + " parameter " + std::to_string(argIndex),
                             "QC-S305");
                    return nullptr;
                }

                llvm::Value* unionVal = llvm::UndefValue::get(unionTy);
                unionVal = builder->CreateInsertValue(unionVal, builder->getInt32(tag), 0);
                unionVal = storeUnionPayload(v, unionVal, unionTy);
                v = unionVal;
                srcTy = paramTy;
                break;
            }
        }
        if (v->getType()->isArrayTy() && paramTy->isPointerTy()) {
            v = decayArrayToPointer(v);
            if (!v) return nullptr;
        }
        if (isEnumType(srcTy) && paramTy->isIntegerTy()) {
            v = builder->CreateExtractValue(v, {0});
            srcTy = v->getType();
        }
        if (srcTy->isIntegerTy() && isEnumType(paramTy)) {
            llvm::Value* structVal = llvm::ConstantAggregateZero::get(llvm::cast<llvm::StructType>(paramTy));
            v = builder->CreateInsertValue(structVal, v, {0});
        }
        if (srcTy->isIntegerTy() && paramTy->isIntegerTy()) {
            unsigned srcBits = srcTy->getIntegerBitWidth();
            unsigned dstBits = paramTy->getIntegerBitWidth();
            if (srcBits < dstBits) {
                v = paramIsUnsigned ? builder->CreateZExt(v, paramTy, "arg_zext") : builder->CreateSExt(v, paramTy, "arg_sext");
            } else if (srcBits > dstBits) {
                v = builder->CreateTrunc(v, paramTy, "arg_trunc");
            }
            return v;
        }
        if (srcTy->isFloatTy() && paramTy->isDoubleTy()) { return builder->CreateFPExt(v, paramTy, "arg_fpext"); }
        if (srcTy->isDoubleTy() && paramTy->isFloatTy()) { return builder->CreateFPTrunc(v, paramTy, "arg_fptrunc"); }
        if (srcTy->isIntegerTy() && paramTy->isFloatingPointTy()) {
            return paramIsUnsigned ? builder->CreateUIToFP(v, paramTy, "arg_uitofp") : builder->CreateSIToFP(v, paramTy, "arg_sitofp");
        }
        if (srcTy->isFloatingPointTy() && paramTy->isIntegerTy()) { return builder->CreateFPToSI(v, paramTy, "arg_fptosi"); }
        if (llvm::StructType* st = llvm::dyn_cast<llvm::StructType>(paramTy); ArrayLiteralNode* arrayLit = safe_get<ArrayLiteralNode>(argNode)) {
            if (st && arrayLit) {
                if (!st->isOpaque()) {
                    std::string mangledClassName = st->getName().str();
                    llvm::Function* opMethod = findMethodOverloadFromTypes(mangledClassName, "operator[]=", {srcTy, builder->getInt32Ty()},
                                                                           {resolveTypeName(getExpressionType(argNode, false), false), "int"});
                    if (opMethod) {
                        llvm::Value* hiddenInstance = builder->CreateAlloca(paramTy, nullptr, "arr_lit_tmp");
                        builder->CreateMemSet(hiddenInstance, builder->getInt8(0), module->getDataLayout().getTypeAllocSize(paramTy),
                                              llvm::MaybeAlign());
                        emitVirtualOrDirectCall(mangledClassName, "operator[]=", hiddenInstance, {v, builder->getInt32(arrayLit->elements.size())});
                        if (paramTy->isPointerTy()) {
                            return hiddenInstance;
                        } else {
                            return builder->CreateLoad(paramTy, hiddenInstance, "arr_lit_val");
                        }
                    }
                }
            }
        }
        if (srcTy != paramTy) { v = castValue(v, paramTy, "", resolveTypeName(getExpressionType(argNode, false), false)); }
        return v;
    }
    std::vector<llvm::Value*> emitAdaptedArgs(const std::list<AnyNode>& argNodes, llvm::FunctionType* fnTy,
                                              const std::vector<std::string>& paramTypeStrings, const std::string& lastVarName = "") {
        std::vector<llvm::Value*> args;
        size_t i = 0;
        bool isCVarArgs = false;
        for (auto it = argNodes.begin(); it != argNodes.end(); ++it, ++i) {
            AnyNode& argNode = const_cast<AnyNode&>(*it);
            llvm::Value* v = nullptr;
            if (i < paramTypeStrings.size() && paramTypeStrings[i] == "..." && lastVarName == "<varadic>") isCVarArgs = true;
            if (isCVarArgs) {
                llvm::Value* defVal = emitExpr(argNode);
                if (!defVal) {
                    cg_error(get_pos(argNode), "failed to evaluate default parameter", "QC-S168");
                    continue;
                }
                if (defVal->getType()->isIntegerTy() && defVal->getType()->getIntegerBitWidth() < 32) {
                    defVal = is_unsigned_type(getExpressionType(argNode)) ? builder->CreateZExt(defVal, builder->getInt32Ty())
                                                                          : builder->CreateSExt(defVal, builder->getInt32Ty());
                } else if (defVal->getType()->isFloatTy()) {
                    defVal = builder->CreateFPExt(defVal, builder->getDoubleTy());
                }
                if (defVal->getType()->isArrayTy()) { defVal = decayArrayToPointer(defVal); }
                args.push_back(defVal);
                continue;
            }
            bool paramIsRef = i < paramTypeStrings.size() && paramTypeStrings[i].ends_with("&");
            if (paramIsRef) {
                v = emitLValue(argNode);
                if (!v) {
                    cg_error(get_pos(argNode), "L-value required for reference parameter", "QC-S307");
                    return {};
                }
            } else {
                v = emitExpr(argNode);
            }
            if (!v) {
                cg_error(get_pos(argNode), "Failed to emit argument", "QC-S308");
                return {};
            }
            if (i < fnTy->getNumParams() - (!paramTypeStrings.empty() && paramTypeStrings.back() == "...")) {
                llvm::Type* paramTy = fnTy->getParamType(i);
                v = adaptArgumentForParam(v, argNode, paramTy, i, paramIsRef);
                if (!v) return {};
            }
            if (v->getType()->isArrayTy()) { v = decayArrayToPointer(v); }
            args.push_back(v);
        }
        return args;
    }
    std::vector<llvm::Value*> readaptArgs(const std::list<AnyNode>& argNodes, std::vector<llvm::Value*> values, llvm::FunctionType* fnTy,
                                          const std::vector<std::string>& paramTypeStrings) {
        std::vector<llvm::Value*> args;
        size_t i = 0;
        for (auto it = argNodes.begin(); it != argNodes.end(); ++it, ++i) {
            AnyNode& argNode = const_cast<AnyNode&>(*it);
            llvm::Value* v = values[i];
            if (i < paramTypeStrings.size() && paramTypeStrings[i].ends_with("&")) {
                if (!v->getType()->isPointerTy()) {
                    cg_error(get_pos(argNode), "L-value required for reference parameter", "QC-S307");
                    return {};
                }
            }
            if (!v) { return {}; }
            if (i < fnTy->getNumParams()) {
                llvm::Type* paramTy = fnTy->getParamType(i);
                v = adaptArgumentForParam(v, argNode, paramTy, i);
                if (!v) return {};
            } else {
            }
            if (v->getType()->isArrayTy() && i < fnTy->getNumParams() && fnTy->getParamType(i)->isPointerTy()) { v = decayArrayToPointer(v); }
            args.push_back(v);
        }
        return args;
    }
    std::pair<llvm::Function*, std::string> findMethodInHierarchy(const std::string& className, const std::string& methodName) {
        std::string resolvedClassName = className;
        if (className.find("::") == std::string::npos && !getCurrentNamespace().empty()) {
            std::string qualifiedName = getCurrentNamespace() + "::" + className;
            if (classMethods.find(qualifiedName) != classMethods.end()) { resolvedClassName = qualifiedName; }
        }

        std::string currentClass = resolvedClassName;

        while (!currentClass.empty()) {
            auto classIt = classMethods.find(currentClass);
            if (classIt != classMethods.end()) {
                auto methodIt = classIt->second.find(methodName);
                if (methodIt != classIt->second.end()) {
                    if (!methodIt->second.empty()) { return {methodIt->second[0], currentClass}; }
                }
            }

            auto typeIt = userTypes.find(currentClass);
            if (typeIt != userTypes.end()) {
                std::string baseClass = typeIt->second.baseClassName;
                if (!baseClass.empty() && baseClass.find("::") == std::string::npos) {
                    size_t lastColon = currentClass.rfind("::");
                    if (lastColon != std::string::npos) {
                        std::string ns = currentClass.substr(0, lastColon);
                        std::string qualifiedBase = ns + "::" + baseClass;
                        if (userTypes.find(qualifiedBase) != userTypes.end()) { baseClass = qualifiedBase; }
                    }
                }
                currentClass = baseClass;
            } else {
                break;
            }
        }

        return {nullptr, ""};
    }
    std::string getUnionFieldType(const std::string& unionName, const std::string& fieldName) {
        std::string resolvedUnion = unionName;
        if (unionName.find("::") == std::string::npos && !getCurrentNamespace().empty()) {
            std::string qualified = getCurrentNamespace() + "::" + unionName;
            if (userTypes.find(qualified) != userTypes.end()) { resolvedUnion = qualified; }
        }
        auto& Info = userTypes[resolvedUnion];
        for (auto& field : Info.fields) {
            if (field.name == fieldName) return resolveTypeName(field.type, false);
        }
        return "";
    }
    int getFlattenedFieldIndex(const std::string& className, const std::string& fieldName) {
        int index = 0;
        bool seenVptr = false;
        std::function<bool(const std::string&)> searchFields = [&](const std::string& currentClass) -> bool {
            auto& classInfo = userTypes[currentClass];
            if (!classInfo.baseClassName.empty()) {
                std::string baseClass = classInfo.baseClassName;
                if (baseClass.find("::") == std::string::npos) {
                    size_t pos = currentClass.rfind("::");
                    if (pos != std::string::npos) {
                        std::string ns = currentClass.substr(0, pos);
                        std::string qualified = ns + "::" + baseClass;
                        if (userTypes.find(qualified) != userTypes.end()) { baseClass = qualified; }
                    }
                }
                if (searchFields(baseTypeName(baseClass))) { return true; }
            }
            for (auto& field : classInfo.classFields) {
                if (field.isStatic) continue;
                if (field.name == "__vptr") {
                    if (seenVptr) continue;
                    seenVptr = true;
                }
                if (field.name == fieldName) return true;
                index++;
            }
            for (auto& field : classInfo.fields) {
                if (field.name == fieldName) return true;
                index++;
            }
            return false;
        };
        std::string resolvedClass = className;
        if (className.find("::") == std::string::npos && !getCurrentNamespace().empty()) {
            std::string qualified = getCurrentNamespace() + "::" + className;
            if (userTypes.find(qualified) != userTypes.end()) { resolvedClass = qualified; }
        }
        if (searchFields(resolvedClass)) { return index; }
        return -1;
    }
    bool canAccessMethod(const std::string& callerClass, const std::string& methodClass, const std::string& methodName) {
        auto& classInfo = userTypes[methodClass];
        for (auto& method : classInfo.classMethods) {
            if (method.name_tok.value == methodName) {
                std::string access = method.access;

                if (access == "public") return true;
                if (access == "private") return callerClass == methodClass;
                if (access == "protected") {
                    if (callerClass == methodClass) return true;
                    std::string current = callerClass;
                    while (!current.empty()) {
                        if (current == methodClass) return true;
                        current = userTypes[current].baseClassName;
                    }
                    return false;
                }
            }
        }

        return true;
    }
    std::pair<std::string, std::string> getFieldOwner(const std::string& className, const std::string& fieldName) {
        std::string currentClass = className;

        while (!currentClass.empty()) {
            auto it = userTypes.find(baseTypeName(currentClass));
            if (it == userTypes.end()) { return {"", "public"}; }

            auto& classInfo = it->second;
            for (auto& field : classInfo.classFields) {
                if (field.name == fieldName) { return {currentClass, field.access}; }
            }
            currentClass = classInfo.baseClassName;
        }

        return {"", "public"};
    }
    bool canAccessField(const std::string& callerClass, const std::string& fieldOwnerClass, const std::string& access) {
        auto userTypeIt = userTypes.find(resolveTypeName(fieldOwnerClass));
        UserTypeInfo usertype;
        if (userTypeIt != userTypes.end()) { usertype = userTypeIt->second; }
        bool isFriend = usertype.kind == UserTypeKind::Class && std::ranges::any_of(usertype.friendClasses, [&](const std::string& friendName) {
                            return resolveTypeName(friendName, false) == resolveTypeName(callerClass, false);
                        });
        bool isFriendly = usertype.kind == UserTypeKind::Class && std::ranges::any_of(usertype.friendlyClasses, [&](const std::string& friendName) {
                              return resolveTypeName(friendName, false) == resolveTypeName(callerClass, false);
                          });
        if (access == "public") return true;
        if (access == "private") { return callerClass == fieldOwnerClass || isFriend; }
        if (access == "protected") {
            if (callerClass == fieldOwnerClass || isFriend || isFriendly) return true;
            std::string current = callerClass;
            while (!current.empty()) {
                if (current == fieldOwnerClass) return true;
                current = userTypes[current].baseClassName;
            }
            return false;
        }
        return true;
    }
    std::vector<std::string> namespaceStack;
    std::string getCurrentNamespace() {
        if (namespaceStack.empty()) return "";

        std::string result = namespaceStack[0];
        for (size_t i = 1; i < namespaceStack.size(); i++) { result += "::" + namespaceStack[i]; }
        return result;
    }
    std::vector<std::string> getAccessibleNamespaces() {
        std::vector<std::string> accessible;
        accessible.push_back("");
        std::string current = "";
        for (auto& ns : namespaceStack) {
            if (!current.empty()) current += "::";
            current += ns;
            accessible.push_back(current);
        }

        return accessible;
    }
    MethodCallNode* methodCallFromCall(CallNode* call, std::string name) {
        return new MethodCallNode(call->node_to_call, Token(TokenType::IDENTIFIER, name, get_pos(call)),
                                  std::vector<AnyNode>(call->arg_nodes.begin(), call->arg_nodes.end()));
    }
    ClassMethodInfo* classMethodFromFuncDef(const FuncDefNode* func_def, const std::string& className, const std::string& funName) {
        return new ClassMethodInfo{.name_tok = Token(TokenType::IDENTIFIER, funName, func_def->name_tok->pos),
                                   .params = std::vector(func_def->params.begin(), func_def->params.end()),
                                   .return_types = func_def->return_types,
                                   .body = func_def->body,
                                   .modifiers = func_def->modifiers,
                                   .generics = func_def->generics};
    }
    FuncDefNode* funcDefFromClassMethod(const ClassMethodInfo& method, const std::string& className, std::string delim = "::") {
        std::string mangledName = className + delim + method.name_tok.value;
        Token nameTok(TokenType::IDENTIFIER, mangledName, method.name_tok.pos);
        return new FuncDefNode(method.return_types, nameTok, std::list(method.params.begin(), method.params.end()), method.body, "", false, false,
                               method.generics, false, isHeader, method.modifiers);
    }
    std::unordered_map<std::string, std::unordered_map<std::string, llvm::Function*>> genericisedMethods;
    llvm::Value* tryHandleSpecialized(const std::string& className, const std::string& methodName, MethodCallNode* node, llvm::Value* thisPtr) {
        if (auto methodIt = std::find_if(
                userTypes[baseTypeName(className)].classMethods.begin(), userTypes[baseTypeName(className)].classMethods.end(),
                [&](ClassMethodInfo method) { return method.name_tok.value == baseTypeName(methodName) && !method.generics.empty(); });
            methodIt != userTypes[baseTypeName(className)].classMethods.end()) {
            auto genericParams = genericParamsFromName(className);
            auto oldGenericTypes = this->currentGenericTypes;
            auto oldGenericTypeStrings = currentGenericTypeStrings;
            auto oldNonTypeGenerics = currentNonTypeGenericValues;
            if (!genericParams.empty()) {
                auto classInfo = userTypes[baseTypeName(className)];
                if (!fulfillsGenericConstraints(classInfo.generics, genericParams, classInfo.pos)) {
                    this->currentGenericTypes = oldGenericTypes;
                    currentGenericTypeStrings = oldGenericTypeStrings;
                    currentNonTypeGenericValues = oldNonTypeGenerics;
                    return nullptr;
                }
            }
            size_t methodIdx = std::distance(userTypes[baseTypeName(className)].classMethods.begin(), methodIt);
            if (genericisedMethods[fixMangling(className)][fixMangling(methodName)] == nullptr) {
                genericisedMethods[fixMangling(className)][fixMangling(methodName)] = generateSpecializedMethod(fixMangling(className), methodIdx,
                                                                                                                fixMangling(methodName));
            }
            llvm::Function* fn = genericisedMethods[fixMangling(className)][fixMangling(methodName)];
            auto& info = userTypes[baseTypeName(className)].classMethods[methodIdx];
            auto args = prepareArgs(&info, node->args);
            bool isVariadic = !info.params.empty() && info.params.back().type.value == "...";
            std::vector<std::string> argTypes = {};
            for (auto& arg : node->args) { argTypes.push_back(resolveTypeName(getExpressionType(arg, false), false)); }
            if (isVariadic) {
                size_t numFixedParams = info.params.size() - 1;
                std::vector<llvm::Value*> varVals;
                std::vector<std::string> varArgTypes;
                if (args.size() > numFixedParams) {
                    varVals.assign(args.begin() + numFixedParams, args.end());
                    args.resize(numFixedParams);
                }
                if (argTypes.size() > numFixedParams) { varArgTypes.assign(argTypes.begin() + numFixedParams, argTypes.end()); }
                args.push_back(packVariadicArgs(varVals, varArgTypes));
            }
            this->currentGenericTypes = oldGenericTypes;
            currentGenericTypeStrings = oldGenericTypeStrings;
            currentNonTypeGenericValues = oldNonTypeGenerics;
            return emitMethodCall(fn, thisPtr, args, methodName);
        }
        return nullptr;
    }
    void addTypeNotes(const std::string& typeName, Position pos, std::optional<UserTypeKind> search_type = std::nullopt) {
        std::vector<std::string> types;
        std::string current = getCurrentNamespace();
        while (true) {
            std::string prefix = current.empty() ? "" : current + "::";
            for (auto& [name, info] : userTypes) {
                if (search_type && info.kind != *search_type) continue;
                if (!name.starts_with(prefix)) continue;
                std::string relative = name.substr(prefix.size());
                types.push_back(relative);
            }
            if (current.empty()) break;
            size_t pos = current.rfind("::");
            current = (pos == std::string::npos) ? "" : current.substr(0, pos);
        }
        std::vector<std::pair<int, std::string>> matches;
        if (typeName.size() >= 3) {
            for (auto& tname : types) {
                int distance = levenshteinDistance(typeName, tname);
                if (distance <= 2) { matches.push_back({distance, tname}); }
            }
        }
        std::sort(matches.begin(), matches.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        if (!matches.empty()) {
            std::string note = "did you mean ";
            size_t count = std::min<size_t>(3, matches.size());
            for (size_t i = 0; i < count; i++) {
                if (i != 0) note += ", ";
                note += "`" + matches[i].second + "`";
            }
            note += "?";
            cg_note(pos, note);
        }
    }
    void addMethodNotes(const std::string& className, const std::string& methodName, const std::vector<std::string>& args, Position pos) {
        auto& methods = userTypes[baseTypeName(className)].classMethods;
        struct Candidate {
            int score;
            ClassMethodInfo* method;
        };
        std::vector<Candidate> candidates;
        for (auto& method : methods) {
            if (method.name_tok.value != methodName) continue;
            int score = 0;
            size_t argCount = args.size();
            size_t paramCount = method.params.size();
            score -= std::abs((int)argCount - (int)paramCount) * 5;
            size_t count = std::min(argCount, paramCount);
            for (size_t i = 0; i < count; i++) {
                llvm::Type* argTy = llvmTypeFor(args[i]);
                if (!argTy) return;
                llvm::Type* paramTy = llvmTypeFor(method.params[i].type.value);
                if (!paramTy) return;
                if (argTy == paramTy) {
                    score += 3;
                } else if ((argTy->isIntegerTy() || argTy->isFloatTy() || argTy->isDoubleTy()) &&
                           (paramTy->isIntegerTy() || paramTy->isFloatTy() || paramTy->isDoubleTy())) {
                    score += 1;
                } else if (argTy->isPointerTy() && paramTy->isPointerTy()) {
                    score += 1;
                } else {
                    score -= 3;
                }
            }
            candidates.push_back({score, &method});
        }
        if (candidates.empty()) return;
        std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) { return a.score > b.score; });
        if (candidates[0].score > 0) { cg_note(pos, "closest matching overload: " + candidates[0].method->print()); }
        if (candidates.size() <= 5) {
            std::string note = "available overloads:";
            for (auto& candidate : candidates) { note += "\n  - " + candidate.method->print(); }
            cg_note(pos, note);
        } else {
            std::string note = "other overloads";
            size_t shown = 0;
            for (auto& candidate : candidates) {
                if (shown >= 3) break;
                note += "\n  - " + candidate.method->print();
                shown++;
            }
            cg_note(pos, note);
        }
    }
    void addMethodNotes(const std::string& className, const std::string& methodName, const std::vector<llvm::Value*>& args, Position pos) {
        auto& methods = userTypes[baseTypeName(className)].classMethods;
        struct Candidate {
            int score;
            ClassMethodInfo* method;
        };
        std::vector<Candidate> candidates;
        for (auto& method : methods) {
            if (method.name_tok.value != methodName) continue;
            int score = 0;
            size_t argCount = args.size();
            size_t paramCount = method.params.size();
            score -= std::abs((int)argCount - (int)paramCount) * 5;
            size_t count = std::min(argCount, paramCount);
            for (size_t i = 0; i < count; i++) {
                llvm::Type* argTy = args[i]->getType();
                llvm::Type* paramTy = llvmTypeFor(method.params[i].type.value);
                if (argTy == paramTy) {
                    score += 3;
                } else if ((argTy->isIntegerTy() || argTy->isFloatTy() || argTy->isDoubleTy()) &&
                           (paramTy->isIntegerTy() || paramTy->isFloatTy() || paramTy->isDoubleTy())) {
                    score += 1;
                } else if (argTy->isPointerTy() && paramTy->isPointerTy()) {
                    score += 1;
                } else {
                    score -= 3;
                }
            }
            candidates.push_back({score, &method});
        }
        if (candidates.empty()) return;
        std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) { return a.score > b.score; });
        if (candidates[0].score > 0) { cg_note(pos, "closest matching overload: " + candidates[0].method->print()); }
        if (candidates.size() <= 5) {
            std::string note = "available overloads:";
            for (auto& candidate : candidates) { note += "\n  - " + candidate.method->print(); }
            cg_note(pos, note);
        } else {
            std::string note = "other overloads";
            size_t shown = 0;
            for (auto& candidate : candidates) {
                if (shown >= 3) break;
                note += "\n  - " + candidate.method->print();
                shown++;
            }
            cg_note(pos, note);
        }
    }
    void addConstructorNotes(const std::string& className, const std::vector<llvm::Value*>& args, Position pos) {
        auto& methods = userTypes[baseTypeName(className)].classMethods;
        struct Candidate {
            int score;
            ClassMethodInfo* method;
        };
        std::vector<Candidate> candidates;
        for (auto& method : methods) {
            if (!method.is_constructor) continue;
            int score = 0;
            size_t argCount = args.size();
            size_t paramCount = method.params.size();
            score -= std::abs((int)argCount - (int)paramCount) * 5;
            size_t count = std::min(argCount, paramCount);
            for (size_t i = 0; i < count; i++) {
                llvm::Type* argTy = args[i]->getType();
                llvm::Type* paramTy = llvmTypeFor(method.params[i].type.value);
                if (!paramTy) continue;
                if (argTy == paramTy) {
                    score += 3;
                } else if ((argTy->isIntegerTy() || argTy->isFloatTy() || argTy->isDoubleTy()) &&
                           (paramTy->isIntegerTy() || paramTy->isFloatTy() || paramTy->isDoubleTy())) {
                    score += 1;
                } else if (argTy->isPointerTy() && paramTy->isPointerTy()) {
                    score += 1;
                } else {
                    score -= 3;
                }
            }
            candidates.push_back({score, &method});
        }
        if (candidates.empty()) return;
        std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) { return a.score > b.score; });
        if (candidates[0].score > 0) { cg_note(pos, "closest matching constructor: " + candidates[0].method->print()); }
        if (candidates.size() <= 5) {
            std::string note = "available constructors:";
            for (auto& candidate : candidates) { note += "\n  - " + candidate.method->print(); }
            cg_note(pos, note);
        } else {
            std::string note = "other constructors:";
            size_t shown = 0;
            for (auto& candidate : candidates) {
                if (shown >= 3) break;
                note += "\n  - " + candidate.method->print();
                shown++;
            }
            cg_note(pos, note);
        }
    }
    std::string fixMangling(std::string type) { return buildMangledName(baseTypeName(type), genericParamsFromName(type), true); }
    std::vector<llvm::Value*> reconcileArgs(llvm::Function* func, llvm::Value* thisPtr, const std::vector<llvm::Value*>& args,
                                            const std::vector<std::string>& paramTypes = {}, const std::vector<std::string>& argTypes = {}) {
        std::vector<llvm::Value*> reconciled = {thisPtr};
        auto* funcTy = func->getFunctionType();
        for (size_t i = 0; i < args.size(); i++) {
            llvm::Type* expected = funcTy->getParamType(i + 1);
            llvm::Value* actual = args[i];
            if (i < paramTypes.size() && i < argTypes.size() && paramTypes[i] != "...") {
                std::string expStr = resolveTypeName(paramTypes[i], false);
                std::string actStr = resolveTypeName(argTypes[i], false);
                bool expRef = expStr.ends_with("&");
                bool actRef = actStr.ends_with("&");
                if (actRef && !expRef) {
                    std::string baseStr = actStr.substr(0, actStr.size() - 1);
                    llvm::Type* loadTy = llvmTypeFor(baseStr);
                    if (loadTy) { actual = builder->CreateLoad(loadTy, actual, "ref_to_val"); }
                } else if (!actRef && expRef) {
                    llvm::AllocaInst* refTmp = createEntryAlloca("val_to_ref_tmp", actual->getType());
                    builder->CreateStore(actual, refTmp);
                    actual = refTmp;
                }
                if (actStr.starts_with(expStr) && actStr.length() == expStr.length() + 1 && actual->getType()->isPointerTy() &&
                    expected->isStructTy()) {
                    bool isSameStructPtr = (i < argTypes.size()) && (actStr == expStr || actStr == expStr + "*" || actStr == expStr + "&");
                    if (isSameStructPtr) {
                        actual = builder->CreateLoad(expected, actual);
                        reconciled.push_back(actual);
                        continue;
                    }
                } else if (!expected->isPointerTy() && actual->getType()->isPointerTy()) {
                    bool isSamePtr = (i < argTypes.size()) && (actStr == expStr || actStr == expStr + "*" || actStr == expStr + "&");
                    if (isSamePtr) {
                        actual = builder->CreateLoad(expected, actual);
                        reconciled.push_back(actual);
                        continue;
                    }
                }
            }
            if (actual->getType() == expected) {
                reconciled.push_back(actual);
            } else if (expected->isIntegerTy() && actual->getType()->isIntegerTy()) {
                unsigned expBits = expected->getIntegerBitWidth();
                unsigned actBits = actual->getType()->getIntegerBitWidth();
                if (actBits > expBits) {
                    reconciled.push_back(builder->CreateTrunc(actual, expected));
                } else if (actBits < expBits) {
                    reconciled.push_back(builder->CreateSExt(actual, expected));
                } else {
                    reconciled.push_back(actual);
                }
            } else if (llvm::StructType* st = llvm::dyn_cast<llvm::StructType>(expected); st && actual->getType()->isArrayTy()) {
                if (!st->isOpaque() && !st->isLiteral()) {
                    std::string mangledClassName = st->getName().str();
                    llvm::Function* opMethod = findMethodOverloadFromTypes(mangledClassName,
                                                                           "operator[]=", {actual->getType(), builder->getInt32Ty()},
                                                                           {i < paramTypes.size() ? paramTypes[i] : "", "int"});
                    if (opMethod) {
                        llvm::Value* hiddenInstance = builder->CreateAlloca(expected, nullptr, "arr_lit_tmp");
                        builder->CreateMemSet(hiddenInstance, builder->getInt8(0), module->getDataLayout().getTypeAllocSize(expected),
                                              llvm::MaybeAlign());
                        emitVirtualOrDirectCall(mangledClassName, "operator[]=", hiddenInstance,
                                                {actual, builder->getInt32(actual->getType()->getArrayNumElements())},
                                                {i < paramTypes.size() ? paramTypes[i] : "", "int"});
                        if (expected->isPointerTy()) {
                            reconciled.push_back(hiddenInstance);
                        } else {
                            reconciled.push_back(builder->CreateLoad(expected, hiddenInstance, "arr_lit_val"));
                        }
                    }
                }
            } else if (expected->isPointerTy() && actual->getType()->isArrayTy()) {
                reconciled.push_back(decayArrayToPointer(actual));
            } else if (expected->isPointerTy() && actual->getType()->isIntegerTy() &&
                       (actual == llvm::ConstantInt::get(actual->getType(), 1) || actual == llvm::ConstantInt::get(actual->getType(), 0))) {
                reconciled.push_back(llvm::ConstantExpr::getIntToPtr(llvm::cast<llvm::Constant>(actual), expected));
            } else {
                std::string dstType = (i < paramTypes.size()) ? paramTypes[i] : "";
                if (dstType.empty()) {
                    if (auto* st = llvm::dyn_cast<llvm::StructType>(expected); st && !st->isLiteral()) { dstType = st->getStructName().str(); }
                }
                std::string srcType = (i < argTypes.size()) ? argTypes[i] : "";
                if (srcType.empty()) {
                    if (auto* st = llvm::dyn_cast<llvm::StructType>(actual->getType()); st && !st->isLiteral()) {
                        srcType = st->getStructName().str();
                    }
                }
                reconciled.push_back(castValue(actual, expected, dstType, srcType));
            }
        }
        return reconciled;
    }
    std::vector<llvm::Value*> prepareArgs(ClassMethodInfo* info, std::vector<AnyNode>& argNodes) {
        std::vector<llvm::Value*> args;
        size_t explicitArgCount = argNodes.size();
        for (size_t i = 0; i < explicitArgCount; ++i) {
            llvm::Type* paramTy = nullptr;
            bool isRef = false;
            if (info && i < info->params.size()) {
                const std::string& typeName = info->params[i].type.value;
                isRef = typeName.ends_with("&");
                paramTy = llvmTypeFor(typeName);
            }
            llvm::Value* value = nullptr;
            if (isRef) {
                value = emitLValue(argNodes[i]);
            } else {
                value = emitExpr(argNodes[i]);
            }
            if (!value) {
                cg_error(get_pos(argNodes[i]), "failed to emit method argument", "QC-S309");
                return {};
            }
            if (paramTy) {
                value = adaptArgumentForParam(value, argNodes[i], paramTy, i);
                if (!value) return {};
            }
            args.push_back(value);
        }
        if (info && explicitArgCount < info->params.size()) {
            for (size_t i = explicitArgCount; i < info->params.size(); ++i) {
                const auto& param = info->params[i];
                if (param.type.value == "...") { break; }
                if (!param.default_value.has_value()) {
                    cg_error(info->name_tok.pos, "missing required argument for parameter '" + param.name.value + "'", "QC-S169");
                    return {};
                }
                AnyNode& defaultRef = const_cast<AnyNode&>(param.default_value.value());
                llvm::Value* defVal = emitExpr(defaultRef);
                if (!defVal) {
                    cg_error(info->name_tok.pos, "failed to evaluate default parameter for '" + param.name.value + "'", "QC-S168");
                    return {};
                }
                llvm::Type* paramTy = llvmTypeFor(param.type.value);
                if (paramTy) {
                    defVal = adaptArgumentForParam(defVal, defaultRef, paramTy, i);
                    if (!defVal) return {};
                }
                args.push_back(defVal);
            }
        }
        return args;
    }
    llvm::Value* emitMethodCall(llvm::Function* method, llvm::Value* thisPtr, const std::vector<llvm::Value*>& args, const std::string& name,
                                const std::vector<std::string>& argTypes = {}, const std::vector<std::string>& paramTypes = {});
    std::string resolveVirtualTargetClass(const std::string& declaredClass, const std::string& methodName, size_t argCount) {
        for (auto& m : userTypes[baseTypeName(declaredClass)].classMethods) {
            if (m.name_tok.value == methodName && m.params.size() == argCount) return declaredClass;
        }
        for (auto& [name, info] : userTypes) {
            if (info.baseClassName == baseTypeName(declaredClass)) {
                for (auto& m : info.classMethods) {
                    if (m.name_tok.value == methodName && m.params.size() == argCount) return name;
                }
            }
        }
        return declaredClass;
    }
    bool hasImplicitConstructor(const std::string& expectedTypeName, const std::string& actualTypeName) {
        std::string cleanExp = resolveTypeName(expectedTypeName, false);
        if (cleanExp.ends_with("&")) cleanExp = cleanExp.substr(0, cleanExp.size() - 1);
        std::string baseName = baseTypeName(cleanExp);
        if (baseName.find('<') != std::string::npos) { baseName = baseName.substr(0, baseName.find('<')); }
        auto typeIt = userTypes.find(baseName);
        if (typeIt == userTypes.end()) return false;
        std::string ctorName = baseName;
        if (size_t sep = ctorName.rfind("::"); sep != std::string::npos) { ctorName = ctorName.substr(sep + 2); }
        std::vector<std::string> classNs;
        size_t nsEnd = cleanExp.rfind("::");
        if (nsEnd != std::string::npos) {
            std::string nsPath = cleanExp.substr(0, nsEnd);
            size_t start = 0;
            size_t pos;
            while ((pos = nsPath.find("::", start)) != std::string::npos) {
                classNs.push_back(nsPath.substr(start, pos - start));
                start = pos + 2;
            }
            classNs.push_back(nsPath.substr(start));
        }

        std::string cleanAct = resolveTypeName(actualTypeName, false);
        if (cleanAct.ends_with("&")) cleanAct = cleanAct.substr(0, cleanAct.size() - 1);
        for (const auto& method : typeIt->second.classMethods) {
            if (method.name_tok.value != ctorName) continue;
            size_t requiredParams = 0;
            for (const auto& p : method.params) {
                if (p.default_value.has_value() || p.type.value == "...") break;
                requiredParams++;
            }
            if (requiredParams > 1 || method.params.empty() || method.params[0].type.value == "...") continue;
            std::vector<std::string> savedNs = namespaceStack;
            namespaceStack = classNs;
            std::string paramType = resolveTypeName(method.params[0].type.value, false);
            namespaceStack = std::move(savedNs);
            if (paramType.ends_with("&")) paramType = paramType.substr(0, paramType.size() - 1);
            if (paramType == cleanAct) return true;
            if ((paramType.ends_with("*") || paramType.ends_with("[]")) &&
                (cleanAct.ends_with("*") || cleanAct.ends_with("[]") || cleanAct == "nullptr")) {
                return true;
            }
            if (llvmTypeFor(paramType) && llvmTypeFor(cleanAct) &&
                implicitCastPenalty(llvmTypeFor(paramType), llvmTypeFor(cleanAct), cleanAct) >= 0) {
                return true;
            }
        }
        return false;
    }
    int implicitCastPenalty(llvm::Type* expected, llvm::Type* actual, std::string type = "", bool allow_implicit_ctor = true) {
        if (expected == actual) return 0;
        auto isCharLike = [](llvm::Type* t) -> bool {
            if (t->isPointerTy()) return true;
            if (t->isArrayTy() && t->getArrayElementType()->isIntegerTy(8)) return true;
            return false;
        };
        if (isCharLike(expected) && isCharLike(actual)) return 0;
        if (expected->isIntegerTy() && isEnumType(actual)) return 1;
        if (isEnumType(actual) && expected->isIntegerTy()) return 0;
        if (expected->isIntegerTy() && actual->isIntegerTy()) {
            unsigned expBits = expected->getIntegerBitWidth();
            unsigned actBits = actual->getIntegerBitWidth();
            return expBits >= actBits ? 2 : 1;
        }
        if (llvm::StructType* st = llvm::dyn_cast<llvm::StructType>(expected); actual->isArrayTy() && st) {
            if (!st->isOpaque()) {
                std::string mangledClassName = st->getName().str();
                llvm::Function* opMethod = findMethodOverloadFromTypes(mangledClassName, "operator[]=", {actual, builder->getInt32Ty()},
                                                                       {type, "int"});
                if (opMethod) { return 1; }
            }
        }
        if (allow_implicit_ctor) {
            if (auto* st = llvm::dyn_cast<llvm::StructType>(expected); st && !st->isOpaque() && !st->isLiteral()) {
                std::string mangledClassName = st->getName().str();
                std::string ctorName = mangledClassName;
                if (size_t sep = ctorName.rfind("::"); sep != std::string::npos) { ctorName = ctorName.substr(sep + 2); }
                auto classIt = classMethods.find(mangledClassName);
                if (classIt != classMethods.end()) {
                    auto ctorIt = classIt->second.find(ctorName);
                    if (ctorIt != classIt->second.end()) {
                        for (auto* ctorFn : ctorIt->second) {
                            if (ctorFn->arg_size() == 2) {
                                llvm::Type* ctorParamTy = ctorFn->getFunctionType()->getParamType(1);
                                if (implicitCastPenalty(ctorParamTy, actual, type) >= 0) { return 5; }
                            }
                        }
                    }
                }
            }
        }
        if (type.ends_with("&")) {
            type.pop_back();
            return implicitCastPenalty(expected, llvmTypeFor(type), type, allow_implicit_ctor);
        }
        return -1;
    }
    ClassMethodInfo* findMethodInfo(const std::string& className, const std::string& methodName, const std::vector<std::string>& argTypes) {
        std::string resolvedClassName = className;
        if (className.find("::") == std::string::npos && !getCurrentNamespace().empty()) {
            std::string qualifiedName = getCurrentNamespace() + "::" + className;
            if (userTypes.find(qualifiedName) != userTypes.end()) { resolvedClassName = qualifiedName; }
        }
        std::string currentClass = resolvedClassName;
        while (!currentClass.empty()) {
            std::string name = resolveTypeName(currentClass, false) + "_" + methodName;
            std::string baseName = baseTypeName(currentClass);
            if (baseName.find('<') != std::string::npos) { baseName = baseName.substr(0, baseName.find('<')); }
            auto typeIt = userTypes.find(baseName);
            if (functionDefs.count(name)) { return classMethodFromFuncDef(functionDefs[name], resolveTypeName(currentClass, false), methodName); }
            if (typeIt != userTypes.end()) {
                // Build namespace stack for currentClass (e.g., "CQB::CI::Job" -> {"CQB", "CI"})
                std::vector<std::string> classNs;
                size_t nsEnd = currentClass.rfind("::");
                if (nsEnd != std::string::npos) {
                    std::string nsPath = currentClass.substr(0, nsEnd);
                    size_t start = 0;
                    size_t pos;
                    while ((pos = nsPath.find("::", start)) != std::string::npos) {
                        classNs.push_back(nsPath.substr(start, pos - start));
                        start = pos + 2;
                    }
                    classNs.push_back(nsPath.substr(start));
                }

                ClassMethodInfo* bestMatch = nullptr;
                int bestScore = 999999;
                for (auto& method : typeIt->second.classMethods) {
                    if (method.name_tok.value != methodName) continue;
                    size_t totalParams = method.params.size();
                    bool isVariadic = !method.params.empty() && method.params.back().type.value == "...";
                    size_t requiredParams = 0;
                    for (const auto& p : method.params) {
                        if (p.default_value.has_value() || p.type.value == "...") break;
                        requiredParams++;
                    }
                    size_t argCount = argTypes.size();
                    if (isVariadic) {
                        if (argCount < totalParams - 1) continue;
                    } else {
                        if (argCount < requiredParams || argCount > totalParams) continue;
                    }
                    int currentScore = 0;
                    bool compatible = true;
                    for (size_t i = 0; i < argCount; ++i) {
                        if (isVariadic && i >= totalParams - 1) {
                            currentScore += 2;
                            continue;
                        }
                        std::vector<std::string> savedNs = namespaceStack;
                        namespaceStack = classNs;
                        std::string expected = resolveTypeName(method.params[i].type.value, false);
                        namespaceStack = std::move(savedNs);

                        std::string actual = resolveTypeName(argTypes[i], false);
                        if (expected == actual) {
                            currentScore += 0;
                        } else if (expected.ends_with("&") && expected.substr(0, expected.size() - 1) == actual) {
                            currentScore += 1;
                        } else if (actual.ends_with("&") && actual.substr(0, actual.size() - 1) == expected) {
                            currentScore += 1;
                        } else if ((expected.ends_with("*") || expected.ends_with("[]")) &&
                                   (actual.ends_with("*") || actual.ends_with("[]") || actual == "nullptr")) {
                            currentScore += 2;
                        } else if (llvmTypeFor(expected) && llvmTypeFor(actual)) {
                            llvm::Type* expTy = llvmTypeFor(expected);
                            llvm::Type* actTy = llvmTypeFor(actual);
                            int castPenalty = implicitCastPenalty(expTy, actTy, actual);
                            if (castPenalty >= 0) {
                                currentScore += 3 + castPenalty;
                            } else {
                                compatible = false;
                                break;
                            }
                        } else {
                            compatible = false;
                            break;
                        }
                    }
                    if (!compatible) continue;
                    if (argCount < totalParams && !isVariadic) { currentScore += (int)(totalParams - argCount) * 5; }
                    if (currentScore < bestScore) {
                        bestScore = currentScore;
                        bestMatch = &method;
                        if (bestScore == 0) return bestMatch;
                    }
                }
                if (bestMatch) return bestMatch;
                currentClass = typeIt->second.baseClassName;
                if (!currentClass.empty() && currentClass.find("::") == std::string::npos) {
                    size_t lastColon = resolvedClassName.rfind("::");
                    if (lastColon != std::string::npos) {
                        std::string ns = resolvedClassName.substr(0, lastColon);
                        std::string qualifiedBase = ns + "::" + currentClass;
                        if (userTypes.find(qualifiedBase) != userTypes.end()) { currentClass = qualifiedBase; }
                    }
                }
            } else {
                break;
            }
        }
        return nullptr;
    }
    llvm::Function* findMethodOverloadFromTypes(const std::string& className, const std::string& methodName, const std::vector<llvm::Type*>& args,
                                                const std::vector<std::string>& arg_types = {}) {
        std::string resolvedClassName = resolveTypeName(className, false);
        std::string currentClass = resolvedClassName;
        while (!currentClass.empty()) {
            auto classIt = classMethods.find(currentClass);
            if (classIt != classMethods.end()) {
                auto methodIt = classIt->second.find(methodName);
                if (methodIt != classIt->second.end()) {
                    llvm::Function* bestMatch = nullptr;
                    int bestScore = 999;
                    for (auto* fn : methodIt->second) {
                        std::string lastargtype = "";
                        auto utIt = userTypes.find(baseTypeName(currentClass));
                        if (utIt == userTypes.end()) {
                            std::string baseName = currentClass.find('<') != std::string::npos ? currentClass.substr(0, currentClass.find('<'))
                                                                                               : currentClass;
                            utIt = userTypes.find(baseTypeName(baseName));
                        }
                        if (utIt == userTypes.end()) break;
                        for (const auto& method : utIt->second.classMethods) {
                            if (method.name_tok.value == methodName && method.params.size() == (fn->arg_size() - 1)) {
                                if (!method.params.empty()) { lastargtype = method.params.back().type.value; }
                                break;
                            }
                        }
                        int currentScore = 0;
                        bool matches = true;
                        if (lastargtype == "...") {
                            currentScore++;
                            for (size_t i = 0; i < fn->arg_size() - 2; i++) {
                                llvm::Type* expected = fn->getFunctionType()->getParamType(i + 1);
                                llvm::Type* actual = args[i];
                                if (expected != actual) {
                                    bool expPtrOrArr = expected->isPointerTy() || expected->isArrayTy();
                                    bool actPtrOrArr = actual->isPointerTy() || actual->isArrayTy();
                                    if (expPtrOrArr && actPtrOrArr) {
                                        currentScore += 1;
                                    } else if (int cast = implicitCastPenalty(expected, actual, arg_types.size() > i ? arg_types[i] : "");
                                               cast >= 0) {
                                        currentScore += cast;
                                    } else {
                                        matches = false;
                                        break;
                                    }
                                }
                            }
                            if (matches && currentScore < bestScore) {
                                bestMatch = fn;
                                bestScore = currentScore;
                                if (bestScore == 0) break;
                            }
                            continue;
                        }

                        if (fn->arg_size() - 1 != args.size())
                            continue;
                        else {
                            for (size_t i = 0; i < args.size(); i++) {

                                llvm::Type* expected = fn->getFunctionType()->getParamType(i + 1);
                                if (args[i] == nullptr) {
                                    cg_error(Position(Position::INVALID_FILE_ID, 0, 0, 0), "Failed to emit method arg", "QC-M001");
                                    return nullptr;
                                }
                                llvm::Type* actual = args[i];
                                if (expected != actual) {
                                    bool expPtrOrArr = expected->isPointerTy() || expected->isArrayTy();
                                    bool actPtrOrArr = actual->isPointerTy() || actual->isArrayTy();
                                    if (expPtrOrArr && actPtrOrArr) {
                                        currentScore += 1;
                                    } else if (int cast = implicitCastPenalty(expected, actual, arg_types.size() > i ? arg_types[i] : "");
                                               cast >= 0) {
                                        currentScore += cast;
                                    } else {
                                        matches = false;
                                        break;
                                    }
                                }
                            }

                            if (matches && currentScore < bestScore) {
                                bestMatch = fn;
                                bestScore = currentScore;
                                if (bestScore == 0) break;
                            }
                        }
                    }
                    return bestMatch;
                }
            }
            auto typeIt = userTypes.find(baseTypeName(currentClass));
            if (typeIt == userTypes.end()) {
                std::string baseName = currentClass.find('<') != std::string::npos ? currentClass.substr(0, currentClass.find('<')) : currentClass;
                typeIt = userTypes.find(baseTypeName(baseName));
            }

            if (typeIt != userTypes.end()) {
                currentClass = typeIt->second.baseClassName;
                if (!currentClass.empty() && currentClass.find("::") == std::string::npos) {
                    size_t lastColon = resolvedClassName.rfind("::");
                    if (lastColon != std::string::npos) {
                        std::string ns = resolvedClassName.substr(0, lastColon);
                        std::string qualifiedBase = ns + "::" + currentClass;
                        if (userTypes.find(qualifiedBase) != userTypes.end()) { currentClass = qualifiedBase; }
                    }
                }
            } else {
                break;
            }
        }

        return nullptr;
    }
    llvm::Function* findMethodOverload(const std::string& className, const std::string& methodName, const std::vector<llvm::Value*>& args,
                                       const std::vector<std::string>& literalTypes = {}) {
        std::vector<llvm::Type*> argTypes;
        for (llvm::Value* arg : args) { argTypes.push_back(arg == nullptr ? nullptr : arg->getType()); }
        return findMethodOverloadFromTypes(className, methodName, argTypes, literalTypes);
    }
    llvm::Value* decayArrayToPointer(llvm::Value* v) {
        if (!v) return nullptr;
        if (auto* load = llvm::dyn_cast<llvm::LoadInst>(v)) {
            if (auto* arrayTy = llvm::dyn_cast<llvm::ArrayType>(load->getType())) {
                llvm::Value* address = load->getPointerOperand();
                llvm::Value* result = builder->CreateInBoundsGEP(arrayTy, address, {builder->getInt32(0), builder->getInt32(0)}, "decayptr");
                if (load->use_empty()) load->eraseFromParent();

                return result;
            }
        }
        if (auto* global = llvm::dyn_cast<llvm::GlobalVariable>(v)) {
            auto* arrTy = llvm::dyn_cast<llvm::ArrayType>(global->getValueType());
            if (arrTy) { return builder->CreateInBoundsGEP(arrTy, global, {builder->getInt32(0), builder->getInt32(0)}, "decayptr"); }
        }
        if (auto* alloca = llvm::dyn_cast<llvm::AllocaInst>(v)) {
            if (auto* arrTy = llvm::dyn_cast<llvm::ArrayType>(alloca->getAllocatedType())) {
                return builder->CreateInBoundsGEP(arrTy, alloca, {builder->getInt32(0), builder->getInt32(0)}, "decayptr");
            }
        }
        if (auto* arrTy = llvm::dyn_cast<llvm::ArrayType>(v->getType())) {
            llvm::AllocaInst* tmp = builder->CreateAlloca(arrTy);
            builder->CreateStore(v, tmp);
            return builder->CreateInBoundsGEP(arrTy, tmp, {builder->getInt32(0), builder->getInt32(0)});
        }
        if (v->getType()->isPointerTy()) return v;
        return nullptr;
    }
    llvm::Value* emitVirtualOrDirectCall(const std::string& ty, const std::string& methodName, llvm::Value* payload,
                                         const std::vector<llvm::Value*>& args, const std::vector<std::string>& argTypes = {}) {
        llvm::Function* method = findMethodOverload(ty, methodName, args, argTypes);
        if (!method) return nullptr;
        ClassMethodInfo* info = nullptr;
        std::string searchClass = baseTypeName(ty);
        while (!searchClass.empty() && !info) {
            for (auto& m : userTypes.at(baseTypeName(searchClass)).classMethods) {
                if (m.name_tok.value != methodName || m.params.size() != args.size()) continue;
                bool typesMatch = true;
                for (size_t i = 0; i < m.params.size(); i++) {
                    llvm::Type* declaredTy = llvmTypeFor(m.params[i].type.value);
                    llvm::Type* actualTy = method->getFunctionType()->getParamType(i + 1);
                    if (declaredTy != actualTy) {
                        typesMatch = false;
                        break;
                    }
                }
                if (typesMatch) {
                    info = &m;
                    break;
                }
            }
            searchClass = userTypes.at(baseTypeName(searchClass)).baseClassName;
        }
        std::vector<std::string> paramTypes;
        for (const auto& param : info->params) paramTypes.push_back(resolveTypeName(param.type.value, false));
        auto vtableIt = vtables.find(ty);
        auto slotIt = vtableSlotIndex.find(ty);
        if (vtableIt != vtables.end() && slotIt != vtableSlotIndex.end()) {
            std::string mangledName = methodName;
            for (auto& param : info->params) { mangledName += "_" + (param.signature.has_value() ? std::string("fn") : param.type.value); }
            auto indexIt = slotIt->second.find(mangledName);
            if (indexIt != slotIt->second.end()) {
                int slotIndex = indexIt->second;
                llvm::StructType* classTy = genericiseOrFindClass(ty);
                llvm::Value* objPtr = payload;
                llvm::Value* vptrField;
                if (!objPtr->getType()->isPointerTy()) {
                    llvm::AllocaInst* tempSlot = createEntryAlloca("vcall_temp", objPtr->getType());
                    builder->CreateStore(objPtr, tempSlot);
                    objPtr = tempSlot;
                }
                vptrField = builder->CreateStructGEP(classTy, objPtr, 0, "vptr_field");
                llvm::Value* vptr = builder->CreateLoad(builder->getPtrTy(), vptrField, "vptr");
                llvm::Value* fnPtrAddr = builder->CreateGEP(builder->getPtrTy(), vptr, builder->getInt32(slotIndex), "vtable_slot");
                llvm::Value* fnPtr = builder->CreateLoad(builder->getPtrTy(), fnPtrAddr, "fn_ptr");
                std::vector<llvm::Value*> allArgs = reconcileArgs(method, objPtr, args);
                return builder->CreateCall(method->getFunctionType(), fnPtr, allArgs);
            }
        }
        return emitMethodCall(method, payload, args, methodName, argTypes, paramTypes);
    }
    uint64_t parseInteger(std::string s) {
        int base = 10;
        if (s.starts_with("0x") || s.starts_with("0X")) {
            base = 16;
        } else if (s.starts_with("0b") || s.starts_with("0B")) {
            base = 2;
            s = s.substr(2);
        } else if (s.size() > 1 && s[0] == '0') {
            base = 8;
        }
        return std::stoull(s, nullptr, base);
    }
    llvm::Function* generateSpecializedMethod(const std::string& className, size_t methodIdx, const std::string& specializedName) {
        llvm::Function* savedFunction = currentFunction;
        llvm::IRBuilderBase::InsertPointGuard guard(*builder);
        auto savedGlobals = globals;
        auto savedThis = currentThis;
        auto savedClassName = currentClassName;
        auto savedNamespaceStack = namespaceStack;
        auto oldGenericTypes = this->currentGenericTypes;
        auto oldGenericTypeStrings = currentGenericTypeStrings;
        auto oldNonTypeGenerics = currentNonTypeGenericValues;
        auto genericParams = genericParamsFromName(specializedName);
        auto& method = userTypes[baseTypeName(className)].classMethods[methodIdx];
        if (!fulfillsGenericConstraints(method.generics, genericParams, method.name_tok.pos)) {
            this->currentGenericTypes = oldGenericTypes;
            currentGenericTypeStrings = oldGenericTypeStrings;
            currentNonTypeGenericValues = oldNonTypeGenerics;
            return nullptr;
        }
        auto savedDefers = defersStack;
        auto savedErrdefers = errdefersStack;
        defersStack.clear();
        errdefersStack.clear();
        auto savedLambdaTypes = lambdaTypes;
        namespaceStack.clear();
        size_t nsSep = specializedName.rfind("::");
        if (nsSep != std::string::npos) {
            namespaceStack = {specializedName.substr(0, nsSep)};
        } else if (!userTypes[baseTypeName(className)].namespace_path.empty()) {
            namespaceStack = {userTypes[baseTypeName(className)].namespace_path};
        }
        enterScope();
        std::vector<llvm::Type*> paramTypes;
        paramTypes.push_back(llvm::PointerType::get(context, 0));
        llvm::FunctionType* baseFuncTy = llvmFuncTypeFor(method.return_types, method.params);
        for (auto* paramTy : baseFuncTy->params()) { paramTypes.push_back(paramTy); }
        llvm::FunctionType* fnTy = llvm::FunctionType::get(baseFuncTy->getReturnType(), paramTypes, false);
        if (!fnTy) { return nullptr; }
        llvm::Function* fn = module->getFunction(specializedName);
        if (!fn) fn = llvm::Function::Create(fnTy, llvm::Function::WeakODRLinkage, specializedName, module);
        size_t paramIdx = 0;
        if (method.is_volatile) {
            fn->addFnAttr(llvm::Attribute::NoInline);
            fn->addFnAttr(llvm::Attribute::OptimizeNone);
            fn->addFnAttr("noipa");
        }
        for (int i = 1; i < fnTy->getNumParams(); i++) {
            if (method.params[i - 1].type.value.starts_with("out ")) {
                fn->addParamAttr(i, llvm::Attribute::WriteOnly);
                fn->addParamAttr(i, llvm::Attribute::getWithCaptureInfo(context, llvm::CaptureInfo::none()));
            } else if (method.params[i - 1].type.value.starts_with("inout ")) {
                fn->addParamAttr(i, llvm::Attribute::getWithCaptureInfo(context, llvm::CaptureInfo::none()));
            }
            if (method.params[i - 1].type.value.ends_with("restrict")) { fn->addParamAttr(i, llvm::Attribute::NoAlias); }
        }
        llvm::Function* currentTarget = fn;
        if (!method.modifiers.empty()) {
            std::string implName = "_impl_" + specializedName;
            currentTarget = llvm::Function::Create(fnTy, llvm::Function::InternalLinkage, implName, module);
        }
        currentFunction = currentTarget;
        llvm::DISubprogram* oldSubprogram = currentSubprogram;
        llvm::DILocation* oldDebugLoc = builder->getCurrentDebugLocation();
        if (config.debug_symbols) {
            setupDebugFunction(currentTarget, specializedName, method.name_tok.pos);
            setDebugLocation(method.name_tok.pos);
        }
        currentClassName = className;
        llvm::BasicBlock* entry = llvm::BasicBlock::Create(context, "entry", currentTarget);
        builder->SetInsertPoint(entry);
        currentThis = currentTarget->getArg(0);
        if (config.debug_symbols && currentSubprogram) {
            llvm::DILocalVariable* debugParam = diBuilder->createParameterVariable(
                currentSubprogram, "this", 1, getDebugFile(method.name_tok.pos.file_id), getLineNoFromPos(method.name_tok.pos),
                getDebugType(resolveTypeName(className, false) + "*"), true);
            diBuilder->insertDbgValueIntrinsic(
                currentThis, debugParam, diBuilder->createExpression(),
                llvm::DILocation::get(builder->getContext(), getLineNoFromPos(method.name_tok.pos), 0, currentSubprogram), builder->GetInsertBlock());
        }
        varTypes["this"] = resolveTypeName(className, false) + "*";
        volatileVars["this"] = false;
        for (size_t i = 0; i < method.params.size(); i++) {
            auto& param = method.params[i];
            llvm::Type* paramTy;
            std::string typeDescriptor;
            if (param.signature.has_value()) {
                paramTy = llvm::PointerType::get(context, 0);
                typeDescriptor = "fn";
            } else {
                typeDescriptor = resolveTypeName(param.type.value, false);
                paramTy = llvmTypeFor(typeDescriptor);
            }
            llvm::AllocaInst* alloc = createEntryAlloca(param.name.value, paramTy);
            builder->CreateStore(currentTarget->getArg(i + 1), alloc);
            if (config.debug_symbols && currentSubprogram) {
                llvm::DILocalVariable* debugParam = diBuilder->createParameterVariable(
                    currentSubprogram, param.name.value, i + 2, getDebugFile(method.name_tok.pos.file_id), getLineNoFromPos(method.name_tok.pos),
                    getDebugType(param.type.value), true);
                diBuilder->insertDbgValueIntrinsic(
                    currentTarget->getArg(i + 1), debugParam, diBuilder->createExpression(),
                    llvm::DILocation::get(builder->getContext(), getLineNoFromPos(method.name_tok.pos), 0, currentSubprogram),
                    builder->GetInsertBlock());
            }
            locals[param.name.value] = alloc;
            varTypes[param.name.value] = typeDescriptor;
            volatileVars[param.name.value] = param.isVolatile;
        }
        if (method.body) {
            for (auto& stmt : method.body->statements) { emitStmt(stmt); }
        }
        if (!builder->GetInsertBlock()->hasTerminator()) {
            if (baseFuncTy->getReturnType()->isVoidTy()) {
                builder->CreateRetVoid();
            } else {
                builder->CreateRet(llvm::Constant::getNullValue(baseFuncTy->getReturnType()));
            }
        }
        exitScope();
        currentSubprogram = oldSubprogram;
        builder->SetCurrentDebugLocation(oldDebugLoc);
        if (!method.modifiers.empty()) {
            for (int i = (int)method.modifiers.size() - 1; i >= 0; --i) {
                Token modTok = method.modifiers[i];
                if (!modifiers.count(modTok.value)) {
                    cg_error(modTok.pos, "unknown modifier '" + modTok.value + "'", "QC-S112");
                    continue;
                }
                ModifierInfo& modInfo = modifiers[modTok.value];
                bool isOutermost = (i == 0);
                std::string layerName = isOutermost ? specializedName : ("_mod_" + std::to_string(i) + "_" + specializedName);
                auto linkage = isOutermost ? llvm::Function::WeakODRLinkage : llvm::Function::InternalLinkage;
                std::string proceedName = "_proceed_" + std::to_string(i) + "_" + specializedName;
                llvm::Function* proceedFunc = synthesizeProceed(proceedName, currentTarget, modInfo.onReturn,
                                                                *funcDefFromClassMethod(method, className, "_"));
                llvm::Function* layerFunc = isOutermost ? fn : module->getFunction(layerName);
                if (!layerFunc) { layerFunc = llvm::Function::Create(fnTy, linkage, layerName, module); }
                auto savedDefers2 = defersStack;
                auto savedErrdefers2 = errdefersStack;
                errdefersStack.clear();
                defersStack.clear();
                llvm::DISubprogram* oldSubprogram = currentSubprogram;
                llvm::DILocation* oldDebugLoc = builder->getCurrentDebugLocation();
                if (config.debug_symbols) {
                    setupDebugFunction(layerFunc, specializedName, method.name_tok.pos);
                    setDebugLocation(method.name_tok.pos);
                }
                enterScope();
                llvm::IRBuilderBase::InsertPointGuard guard(*builder);
                auto* entryBB = llvm::BasicBlock::Create(context, "entry", layerFunc);
                builder->SetInsertPoint(entryBB);
                auto* prevFunction = currentFunction;
                auto prevThis = currentThis;
                currentFunction = layerFunc;
                currentThis = layerFunc->getArg(0);
                if (config.debug_symbols && currentSubprogram) {
                    llvm::DILocalVariable* debugParam = diBuilder->createParameterVariable(
                        currentSubprogram, "this", 1, getDebugFile(method.name_tok.pos.file_id), getLineNoFromPos(method.name_tok.pos),
                        getDebugType(resolveTypeName(className, false) + "*"), true);
                    diBuilder->insertDbgValueIntrinsic(
                        currentThis, debugParam, diBuilder->createExpression(),
                        llvm::DILocation::get(builder->getContext(), getLineNoFromPos(method.name_tok.pos), 0, currentSubprogram),
                        builder->GetInsertBlock());
                }
                varTypes["this"] = className + "*";
                std::vector<llvm::Value*> forwardArgs;
                forwardArgs.push_back(currentThis);
                for (size_t pIdx = 0; pIdx < method.params.size(); pIdx++) {
                    auto& param = method.params[pIdx];
                    llvm::Value* argVal = layerFunc->getArg(pIdx + 1);
                    argVal->setName(param.name.value);
                    if (config.debug_symbols && currentSubprogram) {
                        llvm::DILocalVariable* debugParam = diBuilder->createParameterVariable(
                            currentSubprogram, param.name.value, pIdx + 2, getDebugFile(method.name_tok.pos.file_id),
                            getLineNoFromPos(method.name_tok.pos), getDebugType(param.type.value), true);
                        diBuilder->insertDbgValueIntrinsic(
                            argVal, debugParam, diBuilder->createExpression(),
                            llvm::DILocation::get(builder->getContext(), getLineNoFromPos(method.name_tok.pos), 0, currentSubprogram),
                            builder->GetInsertBlock());
                    }
                    auto* alloca = createEntryAlloca(param.name.value, argVal->getType());
                    builder->CreateStore(argVal, alloca);
                    locals[param.name.value] = alloca;
                    varTypes[param.name.value] = param.signature.has_value() ? "fn" : resolveTypeName(param.type.value, false);
                    forwardArgs.push_back(argVal);
                }
                functions["proceed"] = proceedFunc;
                if (modInfo.onCall) {
                    for (auto& stmt : modInfo.onCall->statements) { emitStmt(stmt); }
                } else {
                    if (fnTy->getReturnType()->isVoidTy()) {
                        builder->CreateCall(proceedFunc, forwardArgs);
                        builder->CreateRetVoid();
                    } else {
                        llvm::Value* retVal = builder->CreateCall(proceedFunc, forwardArgs);
                        builder->CreateRet(retVal);
                    }
                }
                if (!builder->GetInsertBlock()->hasTerminator()) {
                    if (fnTy->getReturnType()->isVoidTy()) {
                        builder->CreateRetVoid();
                    } else {
                        builder->CreateRet(llvm::ConstantAggregateZero::get(fnTy->getReturnType()));
                    }
                }
                currentFunction = prevFunction;
                currentThis = prevThis;
                functions.erase("proceed");
                exitScope();
                defersStack = savedDefers2;
                errdefersStack = savedErrdefers2;
                currentTarget = layerFunc;
                currentSubprogram = oldSubprogram;
                builder->SetCurrentDebugLocation(oldDebugLoc);
            }
        }
        defersStack = savedDefers;
        errdefersStack = savedErrdefers;
        lambdaTypes = savedLambdaTypes;
        namespaceStack = savedNamespaceStack;
        currentFunction = savedFunction;
        globals = savedGlobals;
        currentThis = savedThis;
        currentClassName = savedClassName;
        this->currentGenericTypes = oldGenericTypes;
        currentGenericTypeStrings = oldGenericTypeStrings;
        currentNonTypeGenericValues = oldNonTypeGenerics;
        return fn;
    }
    std::string strip_decorations(std::string old) {
        old = old.substr(0, old.find("&"));
        old = old.substr(0, old.find("*"));
        old = old.substr(0, old.find("["));
        return old;
    }
    std::string remove_last_ptr(std::string old) {
        if (old.ends_with("*")) {
            old.pop_back();
        } else if (old.ends_with("]")) {
            size_t pos = old.rfind("[");
            if (pos != std::string::npos) { old.erase(pos); }
        }
        return old;
    }
    llvm::Function* generateSpecializedFunction(FuncDefNode* funcDef, std::string specializedName) {
        llvm::Function* savedFunction = currentFunction;
        llvm::IRBuilderBase::InsertPointGuard guard(*builder);
        auto savedGlobals = globals;
        auto savedNamespaceStack = namespaceStack;
        auto oldGenericTypes = this->currentGenericTypes;
        auto oldGenericTypeStrings = currentGenericTypeStrings;
        auto oldNonTypeGenerics = currentNonTypeGenericValues;
        auto genericParams = genericParamsFromName(specializedName);
        if (!fulfillsGenericConstraints(funcDef->generics, genericParams, get_pos(funcDef))) {
            this->currentGenericTypes = oldGenericTypes;
            currentGenericTypeStrings = oldGenericTypeStrings;
            currentNonTypeGenericValues = oldNonTypeGenerics;
            return nullptr;
        }
        auto savedDefers = defersStack;
        defersStack.clear();
        auto savedErrdefers = errdefersStack;
        errdefersStack.clear();
        auto savedLambdaTypes = lambdaTypes;
        llvm::Value* savedThis = currentThis;
        std::string savedClassName = currentClassName;
        currentThis = nullptr;
        currentClassName = "";
        if (!funcDef->modifiers.empty()) {
            FuncDefNode specFn = *funcDef;
            specFn.generics.clear();
            Token specNameTok = funcDef->name_tok.value_or(Token{TokenType::IDENTIFIER, specializedName, get_pos(funcDef)});
            specNameTok.value = specializedName;
            specFn.name_tok = specNameTok;
            for (auto& param : specFn.params) { param.type.value = substituteGenerics(param.type.value); }
            for (auto& ret : specFn.return_types) { ret.value = substituteGenerics(ret.value); }
            llvm::Function* specializedResult = emitFuncDef(specFn);
            this->currentGenericTypes = oldGenericTypes;
            currentGenericTypeStrings = oldGenericTypeStrings;
            currentNonTypeGenericValues = oldNonTypeGenerics;
            namespaceStack = savedNamespaceStack;
            currentFunction = savedFunction;
            globals = savedGlobals;
            return specializedResult;
        }
        namespaceStack.clear();
        size_t nsSep = specializedName.rfind("::");
        if (nsSep != std::string::npos) { namespaceStack = {specializedName.substr(0, nsSep)}; }
        enterScope();
        llvm::FunctionType* fnTy = llvmFuncTypeFor(funcDef->return_types, funcDef->params);
        if (!fnTy) { return nullptr; }
        llvm::Function* fn = module->getFunction(specializedName);
        if (!fn) fn = llvm::Function::Create(fnTy, llvm::Function::WeakODRLinkage, specializedName, module);
        if (funcDef->is_volatile) {
            fn->addFnAttr("noipa");
            fn->addFnAttr(llvm::Attribute::NoInline);
            fn->addFnAttr(llvm::Attribute::OptimizeNone);
        }
        for (int i = 0; i < fnTy->getNumParams(); i++) {
            auto it = funcDef->params.begin();
            std::advance(it, i);
            if (it->type.value.starts_with("out ")) {
                fn->addParamAttr(i, llvm::Attribute::WriteOnly);
                fn->addParamAttr(i, llvm::Attribute::getWithCaptureInfo(context, llvm::CaptureInfo::none()));
            } else if (it->type.value.starts_with("inout ")) {
                fn->addParamAttr(i, llvm::Attribute::getWithCaptureInfo(context, llvm::CaptureInfo::none()));
            }
            if (it->type.value.ends_with("restrict")) { fn->addParamAttr(i, llvm::Attribute::NoAlias); }
        }
        currentFunction = fn;
        llvm::DISubprogram* oldSubprogram = currentSubprogram;
        llvm::DILocation* oldDebugLoc = builder->getCurrentDebugLocation();
        if (config.debug_symbols) {
            setupDebugFunction(fn, specializedName, get_pos(funcDef));
            setDebugLocation(get_pos(funcDef));
        }
        llvm::BasicBlock* entry = llvm::BasicBlock::Create(context, "entry", fn);
        builder->SetInsertPoint(entry);
        auto argIt = fn->arg_begin();
        unsigned idx = 0;
        for (auto& arg : fn->args()) {
            auto& param = *std::next(funcDef->params.begin(), idx);
            if (config.debug_symbols && currentSubprogram) {
                llvm::DILocalVariable* debugParam = diBuilder->createParameterVariable(
                    currentSubprogram, param.name.value, idx + 1, getDebugFile(get_pos(funcDef).file_id), getLineNoFromPos(get_pos(funcDef)),
                    getDebugType(param.type.value), true);
                diBuilder->insertDbgValueIntrinsic(
                    &arg, debugParam, diBuilder->createExpression(),
                    llvm::DILocation::get(builder->getContext(), getLineNoFromPos(get_pos(funcDef)), 0, currentSubprogram),
                    builder->GetInsertBlock());
            }
            arg.setName(param.name.value);
            auto* alloca = createEntryAlloca(arg.getName().str(), arg.getType());
            builder->CreateStore(&arg, alloca);
            locals[param.name.value] = alloca;
            if (param.signature.has_value()) {
                varTypes[param.name.value] = "fn";
                lambdaTypes[param.name.value] = llvmFuncTypeFor(param.signature->return_types, param.signature->params);
            } else {
                std::string t = param.type.value;
                if (t.find("[]") != std::string::npos) {
                    int dims = 0;
                    size_t pos = t.find("[]");
                    while (pos != std::string::npos) {
                        dims++;
                        pos = t.find("[]", pos + 2);
                    }
                    if (dims > 0) {
                        cg_warn(get_pos(funcDef),
                                "Using type " + t + " as parameter to function, which will degrade to " + ([](std::string str) {
                                    size_t pos = 0;
                                    while ((pos = str.find("[]", pos)) != std::string::npos) {
                                        str.replace(pos, 2, "*");
                                        pos += 1;
                                    }
                                    return str;
                                }(t)) +
                                    ". Please consider changing the type of this parameter to that type instead, and if you need the length "
                                    "property (which won't exist on pointers), add an additional length parameter.",
                                "W004");
                    }
                    if (dims > 1) {
                        std::string base = t.substr(0, t.find("[]"));
                        if (alloca->getType()->isArrayTy()) { arrayLengths[param.name.value] = alloca->getType()->getArrayNumElements(); }
                        arrayTypeStrings[param.name.value] = base;
                        varTypes[param.name.value] = param.type.value;
                    } else {
                        std::string base = t.substr(0, t.find("[]"));
                        if (alloca->getType()->isArrayTy()) { arrayLengths[param.name.value] = alloca->getType()->getArrayNumElements(); }
                        arrayTypeStrings[param.name.value] = base;
                        varTypes[param.name.value] = param.type.value;
                    }
                } else {
                    varTypes[param.name.value] = t;
                }
            }
            volatileVars[param.name.value] = param.isVolatile;
            idx++;
        }

        for (auto& stmt : funcDef->body->statements) { emitStmt(stmt); }
        if (!builder->GetInsertBlock()->hasTerminator()) {
            if (fnTy->getReturnType()->isVoidTy()) {
                builder->CreateRetVoid();
            } else {
                builder->CreateRet(llvm::Constant::getNullValue(fnTy->getReturnType()));
            }
        }
        exitScope();
        errdefersStack = savedErrdefers;
        defersStack = savedDefers;
        lambdaTypes = savedLambdaTypes;
        currentSubprogram = oldSubprogram;
        builder->SetCurrentDebugLocation(oldDebugLoc);
        currentThis = savedThis;
        currentClassName = savedClassName;
        namespaceStack = savedNamespaceStack;
        currentFunction = savedFunction;
        globals = savedGlobals;
        this->currentGenericTypes = oldGenericTypes;
        currentGenericTypeStrings = oldGenericTypeStrings;
        currentNonTypeGenericValues = oldNonTypeGenerics;
        return fn;
    }
    llvm::GlobalVariable* getOrCreateVtable(const std::string& name, llvm::ArrayType* type, llvm::Constant* initializer) {
        if (auto* existing = module->getNamedGlobal(name)) { return existing; }
        return new llvm::GlobalVariable(*module, type, true, llvm::GlobalValue::WeakODRLinkage, initializer, name);
    }
    llvm::Value* packVariadicArgs(const std::vector<llvm::Value*>& var_vals, std::vector<std::string> argTypes = {}) {
        llvm::Value* args_cnt = builder->getInt32(var_vals.size());
        llvm::Value* items_array = builder->CreateAlloca(builder->getPtrTy(), args_cnt, "varargs_array");
        for (size_t i = 0; i < var_vals.size(); ++i) {
            llvm::Value* index = builder->getInt32(i);
            llvm::Value* element_ptr = builder->CreateGEP(builder->getPtrTy(), items_array, index);
            llvm::Value* valueToStore = var_vals[i];
            llvm::Type* valTy = valueToStore->getType();
            if (valTy->isStructTy()) {
                llvm::Value* tempAlloc = builder->CreateAlloca(valTy, nullptr, "vararg_struct_tmp");
                builder->CreateStore(valueToStore, tempAlloc);
                valueToStore = tempAlloc;
            } else if (valTy->isIntegerTy()) {
                llvm::IntegerType* intPtrTy = builder->getIntNTy(getPtrSize());
                unsigned bits = valTy->getIntegerBitWidth();
                if (bits < getPtrSize()) {
                    valueToStore = argTypes.size() > i && !is_unsigned_type(argTypes[i]) ? builder->CreateSExt(valueToStore, intPtrTy, "vararg_sext")
                                                                                         : builder->CreateZExt(valueToStore, intPtrTy, "vararg_zext");
                } else if (bits > getPtrSize()) {
                    valueToStore = builder->CreateTrunc(valueToStore, intPtrTy, "vararg_trunc");
                }
                valueToStore = builder->CreateIntToPtr(valueToStore, builder->getPtrTy(), "vararg_int_to_ptr");
            } else if (valTy->isFloatingPointTy()) {
                llvm::Value* Int64Bits = nullptr;
                if (valTy->isFloatTy()) {
                    valueToStore = builder->CreateFPExt(valueToStore, builder->getDoubleTy());
                    Int64Bits = builder->CreateBitCast(valueToStore, builder->getIntNTy(getPtrSize()), "float_to_i64");
                } else {
                    Int64Bits = builder->CreateBitCast(valueToStore, builder->getIntNTy(getPtrSize()), "double_to_i64");
                }
                valueToStore = builder->CreateIntToPtr(Int64Bits, builder->getPtrTy(), "fp_bits_to_ptr");
            }
            builder->CreateStore(valueToStore, element_ptr);
        }
        llvm::StructType* VariadicStructTy = llvm::StructType::get(context, {builder->getPtrTy(), builder->getInt32Ty(), builder->getInt32Ty()});
        llvm::Value* variadic_struct = builder->CreateAlloca(VariadicStructTy, nullptr, "variadic_struct");
        builder->CreateStore(items_array, builder->CreateStructGEP(VariadicStructTy, variadic_struct, 0));
        builder->CreateStore(args_cnt, builder->CreateStructGEP(VariadicStructTy, variadic_struct, 1));
        builder->CreateStore(builder->getInt32(0), builder->CreateStructGEP(VariadicStructTy, variadic_struct, 2));
        return variadic_struct;
    }
    std::vector<std::string> genericParamsFromName(std::string baseName) {
        size_t open = baseName.find('<');
        if (open == std::string::npos) { return {}; }
        size_t close = baseName.rfind('>');
        std::string inner = baseName.substr(open + 1, close - open - 1);
        std::vector<std::string> genericParams;
        std::string cur;
        int depth = 0;
        for (char c : inner) {
            if (c == '<')
                depth++;
            else if (c == '>')
                depth--;
            else if (c == ',' && depth == 0) {
                genericParams.push_back(trim(cur));
                cur.clear();
                continue;
            }
            cur += c;
        }
        if (!cur.empty()) genericParams.push_back(trim(cur));
        return genericParams;
    }
    std::string buildMangledName(const std::string& baseName, const std::vector<std::string>& params, bool noBrace = false) {
        if (params.empty() && noBrace) return baseName;
        std::string result = baseName + "<";
        for (size_t i = 0; i < params.size(); i++) {
            if (i != 0) result += ",";
            result += params[i];
        }
        return result + ">";
    }
    bool testExpression(AnyNode expr) {
        llvm::IRBuilderBase::InsertPointGuard guard(*builder);
        auto saved_ip = builder->saveIP();
        llvm::FunctionType* fnType = llvm::FunctionType::get(builder->getVoidTy(), false);
        llvm::Function* dummy_fn = llvm::Function::Create(fnType, llvm::Function::InternalLinkage, "__qc_concept_probe", *module);
        llvm::BasicBlock* dummyBB = llvm::BasicBlock::Create(context, "concept_probe", dummy_fn);
        builder->SetInsertPoint(dummyBB);
        bool valid = false;
        try {
            size_t size = errors.size();
            llvm::Value* val = emitExpr(expr);
            valid = (size == errors.size()) && (val != nullptr);
        } catch (...) { valid = false; }
        dummyBB->dropAllReferences();
        dummy_fn->eraseFromParent();
        builder->restoreIP(saved_ip);
        return valid;
    }
    void proversFromConceptInfo(std::string conceptName, UserTypeInfo info) {
        if (info.provees.empty()) return;
        auto [conceptInfo, _] = genericiseOrFindConcept(resolveTypeName(conceptName, false));
        for (auto& proof : info.provees) {
            auto oldNamespaceStack = std::move(namespaceStack);
            namespaceStack = proof.namespacePath;
            std::string mapKey = proof.proverName.value;
            auto userIt = userTypes.find(baseTypeName(resolveTypeName(mapKey)));
            if (userIt == userTypes.end()) {
                namespaceStack = oldNamespaceStack;
                continue;
            }
            UserTypeInfo userInfo = userIt->second;
            if (!userInfo.generics.empty()) {
                namespaceStack = oldNamespaceStack;
                continue;
            }
            std::unordered_set<std::string> additionalProofNames;
            for (auto& proofMethod : proof.additionalProof) { additionalProofNames.insert(proofMethod.name_tok.value); }
            auto alreadyDefd = [&](const std::string& methodName, const std::vector<Parameter>& sigParams) -> bool {
                std::string mangledName = mapKey + "_" + methodName;
                auto it = functionDefs.find(mangledName);
                if (it == functionDefs.end()) return false;
                FuncDefNode* funcNode = it->second;
                if (!funcNode || funcNode->params.size() != sigParams.size()) return false;
                auto actualParamIt = funcNode->params.begin();
                for (size_t i = 0; i < sigParams.size(); ++i, ++actualParamIt) {
                    std::string expectedType = (sigParams[i].type.value == "Self") ? mapKey + "*" : sigParams[i].type.value;
                    std::string actualType = (actualParamIt->type.value == "Self") ? mapKey + "*" : actualParamIt->type.value;
                    if (resolveTypeName(expectedType, false) != resolveTypeName(actualType, false)) { return false; }
                }
                return true;
            };
            auto matchesSignature = [&](const ConceptInfo::FunctionSignature& sig, const UserTypeInfo& targetType,
                                        const ConceptProvee& proof) -> bool {
                std::string methodName = sig.name.value;
                auto matchesParams = [&](const std::vector<Parameter>& sigParams, const std::vector<Parameter>& targetParams) {
                    if (sigParams.size() != targetParams.size()) return false;
                    for (size_t i = 0; i < sigParams.size(); ++i) {
                        std::string sigParamTy = (sigParams[i].type.value == "Self") ? mapKey + "*" : sigParams[i].type.value;
                        std::string targetParamTy = (targetParams[i].type.value == "Self") ? mapKey + "*" : targetParams[i].type.value;
                        if (resolveTypeName(sigParamTy, false) != resolveTypeName(targetParamTy, false)) return false;
                    }
                    return true;
                };
                for (auto& method : targetType.classMethods) {
                    if (method.name_tok.value == methodName && matchesParams(sig.params, method.params)) return true;
                }
                for (auto& proofMethod : proof.additionalProof) {
                    if (proofMethod.name_tok.value == methodName && matchesParams(sig.params, proofMethod.params)) return true;
                }
                bool res = alreadyDefd(methodName, sig.params);
                return res;
            };
            std::function<bool(const std::pair<ConceptInfo::Block, std::optional<ConceptInfo::DefaultBlock>>&)> verifyBlock =
                [&](const std::pair<ConceptInfo::Block, std::optional<ConceptInfo::DefaultBlock>>& block) -> bool {
                auto b = block.first;
                std::vector<std::string> scopedParams;
                for (auto& param : b.params) {
                    std::string param_type_name = (param.first == "Proving") ? mapKey
                                                  : (param.first == "Self")  ? mapKey + "*"
                                                                             : resolveTypeName(param.first, false);
                    locals[param.second] = createEntryAlloca(param.second, llvmTypeFor(param_type_name));
                    varTypes[param.second] = param_type_name;
                    volatileVars[param.second] = false;
                    scopedParams.push_back(param.second);
                }
                std::vector<std::pair<Position, std::optional<std::string>>> failedConstraints;
                std::vector<Position> passedConstraints;
                for (const Token& requiredConcept : b.requiredConcepts) {
                    std::string reqConceptName = resolveTypeName(requiredConcept.value, false);
                    std::string reqConceptBase = baseTypeName(reqConceptName);
                    auto reqIt = userTypes.find(reqConceptBase);
                    bool isProved = false;
                    if (reqIt != userTypes.end() && reqIt->second.kind == UserTypeKind::Concept) {
                        std::string resolvedCandidate = resolveTypeName(mapKey, false);
                        isProved = std::ranges::any_of(reqIt->second.provees, [&](const ConceptProvee& c) {
                            auto oldNamespaceStck = std::move(namespaceStack);
                            namespaceStack = c.namespacePath;
                            bool res = resolveTypeName(c.proverName.value, false) == resolvedCandidate;
                            namespaceStack = std::move(oldNamespaceStck);
                            return res;
                        });
                    }
                    if (!isProved) {
                        failedConstraints.push_back({requiredConcept.pos, "missing required concept proof: " + requiredConcept.value});
                    } else {
                        passedConstraints.push_back(requiredConcept.pos);
                    }
                }
                for (const auto& sig : b.signatures) {
                    if (!matchesSignature(sig, userInfo, proof)) {
                        failedConstraints.push_back({sig.name.pos, "missing matching method: " + sig.print()});
                    } else {
                        passedConstraints.push_back(sig.name.pos);
                    }
                }
                for (const auto& sub : b.subblocks) {
                    if (!verifyBlock(std::pair(sub, std::nullopt))) {
                        failedConstraints.push_back({sub.constraint.pos, "nested block constraint failed"});
                    } else {
                        passedConstraints.push_back(sub.constraint.pos);
                    }
                }
                for (const auto& node : b.nodes) {
                    if (!testExpression(node)) {
                        failedConstraints.push_back({get_pos(node), "expression failed"});
                    } else {
                        passedConstraints.push_back(get_pos(node));
                    }
                }
                for (const auto& name : scopedParams) {
                    locals.erase(name);
                    varTypes.erase(name);
                    volatileVars.erase(name);
                }
                bool failed = false;
                bool isAtLeast = false;
                int requiredCount = -1;
                if (b.constraint.value == "all_of") {
                    failed = !failedConstraints.empty();
                } else if (b.constraint.value.ends_with("_of")) {
                    std::string val = b.constraint.value;
                    if (val.starts_with("at_least ")) {
                        isAtLeast = true;
                        val = val.substr(std::string("at_least ").length());
                    }
                    size_t pos = val.find("_of");
                    if (pos != std::string::npos) {
                        std::string numStr = val.substr(0, pos);
                        if (!numStr.empty() && std::all_of(numStr.begin(), numStr.end(), ::isdigit)) { requiredCount = std::stoi(numStr); }
                    }
                    if (isAtLeast)
                        failed = (int)passedConstraints.size() < requiredCount;
                    else
                        failed = (int)passedConstraints.size() != requiredCount;
                }
                if (failed && !block.second.has_value()) {
                    if (requiredCount >= 0) {
                        cg_error(proof.proverName.pos, "failed to prove concept " + conceptName + " for type " + mapKey, "QC-C019");
                        cg_note(block.first.constraint.pos, "due to this constraint block", true);
                        cg_note(block.first.constraint.pos,
                                (isAtLeast ? "less than " + std::to_string(requiredCount) + " constraints were fulfilled"
                                           : "the amount of fulfilled constraints was not equal to " + std::to_string(requiredCount)) +
                                    " (amount of fulfilled constraints: " + std::to_string(passedConstraints.size()) + ")");
                        cg_note(proof.proverName.pos, "failed constraints were:");
                        for (auto& [failedConstraintPos, additionalMessage] : failedConstraints) {
                            cg_note(failedConstraintPos, additionalMessage.has_value() ? ("    " + additionalMessage.value()) : "", true);
                        }
                        cg_note(proof.proverName.pos, "passed constraints were:");
                        for (auto& passedConstraintPos : passedConstraints) { cg_note(passedConstraintPos, "", true); }
                    } else {
                        cg_error(proof.proverName.pos, "failed to prove concept " + conceptName + " for type " + mapKey, "QC-C019");
                        cg_note(block.first.constraint.pos, "due to this constraint block", true);
                        cg_note(proof.proverName.pos, "failed constraints were:");
                        for (auto& [failedConstraintPos, additionalMessage] : failedConstraints) {
                            cg_note(failedConstraintPos, additionalMessage.has_value() ? ("    " + additionalMessage.value()) : "", true);
                        }
                    }
                }
                if (block.second.has_value()) return !failed;
                return !failed;
            };
            bool allConceptBlocksPassed = true;
            for (std::pair<ConceptInfo::Block, std::optional<ConceptInfo::DefaultBlock>>& block : conceptInfo.blocks) {
                bool blockPassed = verifyBlock(block);
                if (!blockPassed && !block.second.has_value()) { allConceptBlocksPassed = false; }
                if (blockPassed || block.second.has_value()) {
                    if (userInfo.kind == UserTypeKind::Class) {
                        for (auto& proofMethod : proof.additionalProof) {
                            userInfo.classMethods.push_back(proofMethod);
                            size_t newIdx = userInfo.classMethods.size() - 1;
                            if (!proofMethod.generics.empty()) {
                                if (!proofMethod.is_static) { genericMethodIndices[mapKey].push_back(newIdx); }
                            } else {
                                std::string methodName = resolveTypeName(mapKey, false) + (proofMethod.is_static ? "::" : "_") +
                                                         proofMethod.name_tok.value;
                                if (proofMethod.is_static) {
                                    functionDefs[methodName] = funcDefFromClassMethod(proofMethod, mapKey, "::");
                                    emitFuncDef(*functionDefs[methodName]);
                                    continue;
                                }
                                std::vector<llvm::Type*> paramTypes;
                                paramTypes.push_back(llvm::PointerType::get(context, 0));
                                llvm::FunctionType* baseFuncTy = llvmFuncTypeFor(proofMethod.return_types, proofMethod.params);
                                for (auto* paramTy : baseFuncTy->params()) { paramTypes.push_back(paramTy); }
                                llvm::FunctionType* fnTy = llvm::FunctionType::get(baseFuncTy->getReturnType(), paramTypes, false);
                                llvm::Function* fn = module->getFunction(methodName);
                                if (!fn) { fn = llvm::Function::Create(fnTy, llvm::Function::WeakODRLinkage, methodName, module); }
                                functionDefs[methodName] = funcDefFromClassMethod(proofMethod, mapKey, "_");
                                classMethods[mapKey][proofMethod.name_tok.value].push_back(fn);
                                llvm::Function* currentTarget = fn;
                                if (!proofMethod.modifiers.empty()) {
                                    std::string implName = "_impl_" + methodName;
                                    currentTarget = llvm::Function::Create(fn->getFunctionType(), llvm::Function::InternalLinkage, implName, module);
                                }
                                llvm::BasicBlock* entry = llvm::BasicBlock::Create(context, "entry", currentTarget);
                                builder->SetInsertPoint(entry);
                                auto oldThis = currentThis;
                                auto oldClassName = currentClassName;
                                auto oldFunction = currentFunction;
                                llvm::DISubprogram* oldSubprogram = currentSubprogram;
                                llvm::DILocation* oldDebugLoc = builder->getCurrentDebugLocation();
                                if (config.debug_symbols) {
                                    setupDebugFunction(fn, proofMethod.name_tok.value, proofMethod.name_tok.pos);
                                    setDebugLocation(proofMethod.name_tok.pos);
                                }
                                enterScope();
                                currentThis = currentTarget->getArg(0);
                                if (config.debug_symbols && currentSubprogram) {
                                    llvm::DILocalVariable* debugParam = diBuilder->createParameterVariable(
                                        currentSubprogram, "this", 1, getDebugFile(proofMethod.name_tok.pos.file_id),
                                        getLineNoFromPos(proofMethod.name_tok.pos), getDebugType(resolveTypeName(mapKey, false) + "*"), true);
                                    diBuilder->insertDbgValueIntrinsic(currentThis, debugParam, diBuilder->createExpression(),
                                                                       llvm::DILocation::get(builder->getContext(),
                                                                                             getLineNoFromPos(proofMethod.name_tok.pos), 0,
                                                                                             currentSubprogram),
                                                                       builder->GetInsertBlock());
                                }
                                volatileVars["this"] = false;
                                varTypes["this"] = resolveTypeName(mapKey, false) + "*";
                                currentClassName = resolveTypeName(mapKey, false);
                                currentFunction = currentTarget;
                                for (size_t i = 0; i < proofMethod.params.size(); i++) {
                                    auto& param = proofMethod.params[i];
                                    llvm::Type* paramTy;
                                    std::string typeDescriptor;
                                    if (param.signature.has_value()) {
                                        paramTy = llvm::PointerType::get(context, 0);
                                        typeDescriptor = "fn";
                                    } else {
                                        typeDescriptor = resolveTypeName(param.type.value, false);
                                        paramTy = llvmTypeFor(typeDescriptor);
                                    }
                                    llvm::AllocaInst* alloc = createEntryAlloca(param.name.value, paramTy);
                                    builder->CreateStore(currentTarget->getArg(i + 1), alloc);
                                    if (config.debug_symbols && currentSubprogram) {
                                        llvm::DILocalVariable* debugParam = diBuilder->createParameterVariable(
                                            currentSubprogram, param.name.value, i + 2, getDebugFile(proofMethod.name_tok.pos.file_id),
                                            getLineNoFromPos(proofMethod.name_tok.pos), getDebugType(param.type.value), true);
                                        diBuilder->insertDbgValueIntrinsic(currentTarget->getArg(i + 1), debugParam, diBuilder->createExpression(),
                                                                           llvm::DILocation::get(builder->getContext(),
                                                                                                 getLineNoFromPos(proofMethod.name_tok.pos), 0,
                                                                                                 currentSubprogram),
                                                                           builder->GetInsertBlock());
                                    }
                                    locals[param.name.value] = alloc;
                                    varTypes[param.name.value] = typeDescriptor;
                                    volatileVars[param.name.value] = param.isVolatile;
                                }
                                if (proofMethod.body) { emitStmt(proofMethod.body); }
                                if (!builder->GetInsertBlock()->hasTerminator()) {
                                    if (currentTarget->getReturnType()->isVoidTy()) {
                                        builder->CreateRetVoid();
                                    } else {
                                        builder->CreateRet(llvm::Constant::getNullValue(currentTarget->getReturnType()));
                                    }
                                }
                                currentThis = oldThis;
                                currentClassName = oldClassName;
                                currentFunction = oldFunction;
                                exitScope();
                                currentSubprogram = oldSubprogram;
                                builder->SetCurrentDebugLocation(oldDebugLoc);
                                if (!proofMethod.modifiers.empty()) {
                                    llvm::FunctionType* fTy = fn->getFunctionType();
                                    for (int i = (int)proofMethod.modifiers.size() - 1; i >= 0; --i) {
                                        Token modTok = proofMethod.modifiers[i];
                                        if (!modifiers.count(modTok.value)) {
                                            cg_error(modTok.pos, "unknown modifier '" + modTok.value + "'", "QC-S112");
                                            addTypeNotes(modTok.value, modTok.pos, UserTypeKind::Modifier);
                                            continue;
                                        }
                                        ModifierInfo& modInfo = modifiers[modTok.value];
                                        bool isOutermost = (i == 0);
                                        std::string layerName = isOutermost ? methodName : ("_mod_" + std::to_string(i) + "_" + methodName);
                                        auto linkage = isOutermost ? llvm::Function::WeakODRLinkage : llvm::Function::InternalLinkage;
                                        std::string proceedName = "_proceed_" + std::to_string(i) + "_" + methodName;
                                        llvm::Function* proceedFunc = synthesizeProceed(proceedName, currentTarget, modInfo.onReturn,
                                                                                        *funcDefFromClassMethod(proofMethod, mapKey, "_"));
                                        llvm::Function* layerFunc = isOutermost ? fn : module->getFunction(layerName);
                                        if (!layerFunc) { layerFunc = llvm::Function::Create(fTy, linkage, layerName, module); }
                                        auto savedDefers = defersStack;
                                        auto savedErrdefers = errdefersStack;
                                        llvm::DISubprogram* oldSubprogram = currentSubprogram;
                                        llvm::DILocation* oldDebugLoc = builder->getCurrentDebugLocation();
                                        if (config.debug_symbols) {
                                            setupDebugFunction(fn, proofMethod.name_tok.value, proofMethod.name_tok.pos);
                                            setDebugLocation(proofMethod.name_tok.pos);
                                        }
                                        defersStack.clear();
                                        errdefersStack.clear();
                                        enterScope();
                                        llvm::IRBuilderBase::InsertPointGuard guard(*builder);
                                        auto* entryBB = llvm::BasicBlock::Create(context, "entry", layerFunc);
                                        builder->SetInsertPoint(entryBB);
                                        auto* prevFunction = currentFunction;
                                        auto prevThis = currentThis;
                                        currentFunction = layerFunc;
                                        currentThis = layerFunc->getArg(0);
                                        if (config.debug_symbols && currentSubprogram) {
                                            llvm::DILocalVariable* debugParam = diBuilder->createParameterVariable(
                                                currentSubprogram, "this", 1, getDebugFile(proofMethod.name_tok.pos.file_id),
                                                getLineNoFromPos(proofMethod.name_tok.pos), getDebugType(resolveTypeName(mapKey, false) + "*"), true);
                                            diBuilder->insertDbgValueIntrinsic(currentThis, debugParam, diBuilder->createExpression(),
                                                                               llvm::DILocation::get(builder->getContext(),
                                                                                                     getLineNoFromPos(proofMethod.name_tok.pos), 0,
                                                                                                     currentSubprogram),
                                                                               builder->GetInsertBlock());
                                        }
                                        varTypes["this"] = resolveTypeName(mapKey, false) + "*";
                                        std::vector<llvm::Value*> forwardArgs;
                                        forwardArgs.push_back(currentThis);
                                        for (size_t pIdx = 0; pIdx < proofMethod.params.size(); pIdx++) {
                                            auto& param = proofMethod.params[pIdx];
                                            llvm::Value* argVal = layerFunc->getArg(pIdx + 1);
                                            argVal->setName(param.name.value);
                                            if (config.debug_symbols && currentSubprogram) {
                                                llvm::DILocalVariable* debugParam = diBuilder->createParameterVariable(
                                                    currentSubprogram, param.name.value, pIdx + 2, getDebugFile(proofMethod.name_tok.pos.file_id),
                                                    getLineNoFromPos(proofMethod.name_tok.pos), getDebugType(param.type.value), true);
                                                diBuilder->insertDbgValueIntrinsic(argVal, debugParam, diBuilder->createExpression(),
                                                                                   llvm::DILocation::get(builder->getContext(),
                                                                                                         getLineNoFromPos(proofMethod.name_tok.pos),
                                                                                                         0, currentSubprogram),
                                                                                   builder->GetInsertBlock());
                                            }
                                            auto* alloca = createEntryAlloca(param.name.value, argVal->getType());
                                            builder->CreateStore(argVal, alloca);
                                            locals[param.name.value] = alloca;
                                            varTypes[param.name.value] = param.signature.has_value() ? "fn"
                                                                                                     : resolveTypeName(param.type.value, false);
                                            forwardArgs.push_back(argVal);
                                        }
                                        functions["proceed"] = proceedFunc;
                                        if (modInfo.onCall) {
                                            emitStmt(modInfo.onCall);
                                        } else {
                                            if (fTy->getReturnType()->isVoidTy()) {
                                                builder->CreateCall(proceedFunc, forwardArgs);
                                                builder->CreateRetVoid();
                                            } else {
                                                llvm::Value* retVal = builder->CreateCall(proceedFunc, forwardArgs);
                                                builder->CreateRet(retVal);
                                            }
                                        }
                                        if (!builder->GetInsertBlock()->hasTerminator()) {
                                            if (fTy->getReturnType()->isVoidTy()) {
                                                builder->CreateRetVoid();
                                            } else {
                                                builder->CreateRet(llvm::ConstantAggregateZero::get(fTy->getReturnType()));
                                            }
                                        }
                                        currentFunction = prevFunction;
                                        currentThis = prevThis;
                                        functions.erase("proceed");
                                        currentSubprogram = oldSubprogram;
                                        builder->SetCurrentDebugLocation(oldDebugLoc);
                                        exitScope();
                                        defersStack = savedDefers;
                                        errdefersStack = savedErrdefers;
                                        currentTarget = layerFunc;
                                    }
                                }
                            }
                        }
                    } else {
                        for (auto& proofMethod : proof.additionalProof) {
                            std::string methodName = mapKey + "_" + proofMethod.name_tok.value;
                            ClassMethodInfo concreteMethod = proofMethod;
                            for (auto& param : concreteMethod.params) {
                                if (param.type.value == "Self") { param.type.value = mapKey + "*"; }
                            }
                            for (auto& ret : concreteMethod.return_types) {
                                if (ret.value == "Self") { ret.value = mapKey + "*"; }
                            }
                            FuncDefNode* funcNode = funcDefFromClassMethod(concreteMethod, mapKey, "_");
                            functionDefs[methodName] = funcNode;
                            if (!concreteMethod.generics.empty()) { continue; }
                            emitFuncDef(*funcNode);
                        }
                    }
                }
                if (!blockPassed && block.second.has_value()) {
                    auto& defaultBlock = block.second.value();
                    std::string targetModifier = (userInfo.kind == UserTypeKind::Class) ? "class" : "else";
                    for (auto& [modifierTok, defaultMethod] : defaultBlock.definitions) {
                        if (modifierTok.value == targetModifier) {
                            std::string methodName = defaultMethod.name_tok.value;
                            bool alreadyProvided = alreadyDefd(methodName, defaultMethod.params);
                            if (!alreadyProvided) {
                                for (auto& proofMethod : proof.additionalProof) {
                                    if (proofMethod.name_tok.value == methodName) {
                                        alreadyProvided = true;
                                        break;
                                    }
                                }
                            }
                            if (!alreadyProvided) {
                                ClassMethodInfo concreteMethod = defaultMethod;
                                for (auto& param : concreteMethod.params) {
                                    if (param.type.value == "Self") { param.type.value = mapKey + "*"; }
                                }
                                for (auto& ret : concreteMethod.return_types) {
                                    if (ret.value == "Self") { ret.value = mapKey + "*"; }
                                }
                                if (userInfo.kind == UserTypeKind::Class) {
                                    userInfo.classMethods.push_back(concreteMethod);
                                    size_t newIdx = userInfo.classMethods.size() - 1;
                                    if (!concreteMethod.generics.empty()) {
                                        if (!concreteMethod.is_static) { genericMethodIndices[mapKey].push_back(newIdx); }
                                    } else {
                                        std::string mangledName = mapKey + "_" + concreteMethod.name_tok.value;
                                        std::string methodName = resolveTypeName(mapKey, false) + (concreteMethod.is_static ? "::" : "_") +
                                                                 concreteMethod.name_tok.value;
                                        if (concreteMethod.is_static) {
                                            functionDefs[methodName] = funcDefFromClassMethod(concreteMethod, mapKey, "::");
                                            emitFuncDef(*functionDefs[methodName]);
                                            continue;
                                        }
                                        std::vector<llvm::Type*> paramTypes;
                                        paramTypes.push_back(llvm::PointerType::get(context, 0));
                                        llvm::FunctionType* baseFuncTy = llvmFuncTypeFor(concreteMethod.return_types, concreteMethod.params);
                                        for (auto* paramTy : baseFuncTy->params()) { paramTypes.push_back(paramTy); }
                                        llvm::FunctionType* fnTy = llvm::FunctionType::get(baseFuncTy->getReturnType(), paramTypes, false);
                                        llvm::Function* fn = module->getFunction(mangledName);
                                        if (!fn) { fn = llvm::Function::Create(fnTy, llvm::Function::WeakODRLinkage, mangledName, module); }
                                        classMethods[mapKey][concreteMethod.name_tok.value].push_back(fn);
                                        functionDefs[mangledName] = funcDefFromClassMethod(concreteMethod, mapKey, "_");
                                        llvm::Function* currentTarget = fn;
                                        if (!concreteMethod.modifiers.empty()) {
                                            std::string implName = "_impl_" + methodName;
                                            currentTarget = llvm::Function::Create(fn->getFunctionType(), llvm::Function::InternalLinkage, implName,
                                                                                   module);
                                        }
                                        llvm::BasicBlock* entry = llvm::BasicBlock::Create(context, "entry", currentTarget);
                                        builder->SetInsertPoint(entry);
                                        auto oldThis = currentThis;
                                        auto oldClassName = currentClassName;
                                        auto oldFunction = currentFunction;
                                        llvm::DISubprogram* oldSubprogram = currentSubprogram;
                                        llvm::DILocation* oldDebugLoc = builder->getCurrentDebugLocation();
                                        if (config.debug_symbols) {
                                            setupDebugFunction(fn, concreteMethod.name_tok.value, concreteMethod.name_tok.pos);
                                            setDebugLocation(concreteMethod.name_tok.pos);
                                        }
                                        enterScope();
                                        currentThis = currentTarget->getArg(0);
                                        if (config.debug_symbols && currentSubprogram) {
                                            llvm::DILocalVariable* debugParam = diBuilder->createParameterVariable(
                                                currentSubprogram, "this", 1, getDebugFile(concreteMethod.name_tok.pos.file_id),
                                                getLineNoFromPos(concreteMethod.name_tok.pos), getDebugType(resolveTypeName(mapKey, false) + "*"),
                                                true);
                                            diBuilder->insertDbgValueIntrinsic(currentThis, debugParam, diBuilder->createExpression(),
                                                                               llvm::DILocation::get(builder->getContext(),
                                                                                                     getLineNoFromPos(concreteMethod.name_tok.pos), 0,
                                                                                                     currentSubprogram),
                                                                               builder->GetInsertBlock());
                                        }
                                        volatileVars["this"] = false;
                                        varTypes["this"] = resolveTypeName(mapKey, false) + "*";
                                        currentClassName = resolveTypeName(mapKey, false);
                                        currentFunction = currentTarget;
                                        for (size_t i = 0; i < concreteMethod.params.size(); i++) {
                                            auto& param = concreteMethod.params[i];
                                            llvm::Type* paramTy;
                                            std::string typeDescriptor;
                                            if (param.signature.has_value()) {
                                                paramTy = llvm::PointerType::get(context, 0);
                                                typeDescriptor = "fn";
                                            } else {
                                                typeDescriptor = resolveTypeName(param.type.value, false);
                                                paramTy = llvmTypeFor(typeDescriptor);
                                            }
                                            llvm::AllocaInst* alloc = createEntryAlloca(param.name.value, paramTy);
                                            builder->CreateStore(currentTarget->getArg(i + 1), alloc);
                                            if (config.debug_symbols && currentSubprogram) {
                                                llvm::DILocalVariable* debugParam = diBuilder->createParameterVariable(
                                                    currentSubprogram, param.name.value, i + 2, getDebugFile(concreteMethod.name_tok.pos.file_id),
                                                    getLineNoFromPos(concreteMethod.name_tok.pos), getDebugType(param.type.value), true);
                                                diBuilder->insertDbgValueIntrinsic(
                                                    currentTarget->getArg(i + 1), debugParam, diBuilder->createExpression(),
                                                    llvm::DILocation::get(builder->getContext(), getLineNoFromPos(concreteMethod.name_tok.pos), 0,
                                                                          currentSubprogram),
                                                    builder->GetInsertBlock());
                                            }
                                            locals[param.name.value] = alloc;
                                            varTypes[param.name.value] = typeDescriptor;
                                            volatileVars[param.name.value] = param.isVolatile;
                                        }
                                        if (concreteMethod.body) { emitStmt(concreteMethod.body); }
                                        if (!builder->GetInsertBlock()->hasTerminator()) {
                                            if (currentTarget->getReturnType()->isVoidTy()) {
                                                builder->CreateRetVoid();
                                            } else {
                                                builder->CreateRet(llvm::Constant::getNullValue(currentTarget->getReturnType()));
                                            }
                                        }
                                        currentThis = oldThis;
                                        currentClassName = oldClassName;
                                        currentFunction = oldFunction;
                                        exitScope();
                                        currentSubprogram = oldSubprogram;
                                        builder->SetCurrentDebugLocation(oldDebugLoc);
                                        if (!concreteMethod.modifiers.empty()) {
                                            llvm::FunctionType* fTy = fn->getFunctionType();
                                            for (int i = (int)concreteMethod.modifiers.size() - 1; i >= 0; --i) {
                                                Token modTok = concreteMethod.modifiers[i];
                                                if (!modifiers.count(modTok.value)) {
                                                    cg_error(modTok.pos, "unknown modifier '" + modTok.value + "'", "QC-S112");
                                                    addTypeNotes(modTok.value, modTok.pos, UserTypeKind::Modifier);
                                                    continue;
                                                }
                                                ModifierInfo& modInfo = modifiers[modTok.value];
                                                bool isOutermost = (i == 0);
                                                std::string layerName = isOutermost ? methodName : ("_mod_" + std::to_string(i) + "_" + methodName);
                                                auto linkage = isOutermost ? llvm::Function::WeakODRLinkage : llvm::Function::InternalLinkage;
                                                std::string proceedName = "_proceed_" + std::to_string(i) + "_" + methodName;
                                                llvm::Function* proceedFunc = synthesizeProceed(proceedName, currentTarget, modInfo.onReturn,
                                                                                                *funcDefFromClassMethod(concreteMethod, mapKey, "_"));
                                                llvm::Function* layerFunc = isOutermost ? fn : module->getFunction(layerName);
                                                if (!layerFunc) { layerFunc = llvm::Function::Create(fTy, linkage, layerName, module); }
                                                auto savedDefers = defersStack;
                                                auto savedErrdefers = errdefersStack;
                                                llvm::DISubprogram* oldSubprogram = currentSubprogram;
                                                llvm::DILocation* oldDebugLoc = builder->getCurrentDebugLocation();
                                                if (config.debug_symbols) {
                                                    setupDebugFunction(fn, concreteMethod.name_tok.value, concreteMethod.name_tok.pos);
                                                    setDebugLocation(concreteMethod.name_tok.pos);
                                                }
                                                defersStack.clear();
                                                errdefersStack.clear();
                                                enterScope();
                                                llvm::IRBuilderBase::InsertPointGuard guard(*builder);
                                                auto* entryBB = llvm::BasicBlock::Create(context, "entry", layerFunc);
                                                builder->SetInsertPoint(entryBB);
                                                auto* prevFunction = currentFunction;
                                                auto prevThis = currentThis;
                                                currentFunction = layerFunc;
                                                currentThis = layerFunc->getArg(0);
                                                if (config.debug_symbols && currentSubprogram) {
                                                    llvm::DILocalVariable* debugParam = diBuilder->createParameterVariable(
                                                        currentSubprogram, "this", 1, getDebugFile(concreteMethod.name_tok.pos.file_id),
                                                        getLineNoFromPos(concreteMethod.name_tok.pos),
                                                        getDebugType(resolveTypeName(mapKey, false) + "*"), true);
                                                    diBuilder->insertDbgValueIntrinsic(
                                                        currentThis, debugParam, diBuilder->createExpression(),
                                                        llvm::DILocation::get(builder->getContext(), getLineNoFromPos(concreteMethod.name_tok.pos), 0,
                                                                              currentSubprogram),
                                                        builder->GetInsertBlock());
                                                }
                                                varTypes["this"] = resolveTypeName(mapKey, false) + "*";
                                                std::vector<llvm::Value*> forwardArgs;
                                                forwardArgs.push_back(currentThis);
                                                for (size_t pIdx = 0; pIdx < concreteMethod.params.size(); pIdx++) {
                                                    auto& param = concreteMethod.params[pIdx];
                                                    llvm::Value* argVal = layerFunc->getArg(pIdx + 1);
                                                    argVal->setName(param.name.value);
                                                    if (config.debug_symbols && currentSubprogram) {
                                                        llvm::DILocalVariable* debugParam = diBuilder->createParameterVariable(
                                                            currentSubprogram, param.name.value, pIdx + 2,
                                                            getDebugFile(concreteMethod.name_tok.pos.file_id),
                                                            getLineNoFromPos(concreteMethod.name_tok.pos), getDebugType(param.type.value), true);
                                                        diBuilder->insertDbgValueIntrinsic(
                                                            argVal, debugParam, diBuilder->createExpression(),
                                                            llvm::DILocation::get(builder->getContext(),
                                                                                  getLineNoFromPos(concreteMethod.name_tok.pos), 0,
                                                                                  currentSubprogram),
                                                            builder->GetInsertBlock());
                                                    }
                                                    auto* alloca = createEntryAlloca(param.name.value, argVal->getType());
                                                    builder->CreateStore(argVal, alloca);
                                                    locals[param.name.value] = alloca;
                                                    varTypes[param.name.value] = param.signature.has_value()
                                                                                     ? "fn"
                                                                                     : resolveTypeName(param.type.value, false);
                                                    forwardArgs.push_back(argVal);
                                                }
                                                functions["proceed"] = proceedFunc;
                                                if (modInfo.onCall) {
                                                    emitStmt(modInfo.onCall);
                                                } else {
                                                    if (fTy->getReturnType()->isVoidTy()) {
                                                        builder->CreateCall(proceedFunc, forwardArgs);
                                                        builder->CreateRetVoid();
                                                    } else {
                                                        llvm::Value* retVal = builder->CreateCall(proceedFunc, forwardArgs);
                                                        builder->CreateRet(retVal);
                                                    }
                                                }
                                                if (!builder->GetInsertBlock()->hasTerminator()) {
                                                    if (fTy->getReturnType()->isVoidTy()) {
                                                        builder->CreateRetVoid();
                                                    } else {
                                                        builder->CreateRet(llvm::ConstantAggregateZero::get(fTy->getReturnType()));
                                                    }
                                                }
                                                currentFunction = prevFunction;
                                                currentThis = prevThis;
                                                functions.erase("proceed");
                                                currentSubprogram = oldSubprogram;
                                                builder->SetCurrentDebugLocation(oldDebugLoc);
                                                exitScope();
                                                defersStack = savedDefers;
                                                errdefersStack = savedErrdefers;
                                                currentTarget = layerFunc;
                                            }
                                        }
                                    }
                                } else {
                                    std::string mangledName = mapKey + "_" + concreteMethod.name_tok.value;
                                    FuncDefNode* funcNode = funcDefFromClassMethod(concreteMethod, mapKey, "_");
                                    functionDefs[mangledName] = funcNode;
                                    if (!concreteMethod.generics.empty()) { continue; }
                                    emitFuncDef(*funcNode);
                                }
                            }
                        }
                    }
                }
            }
            namespaceStack = oldNamespaceStack;
        }
    }
    void proveConceptsForTypeInfo(std::string mapKey, UserTypeInfo info) {
        if (info.provees.empty()) return;
        for (auto& proof : info.provees) {
            auto oldNamespaceStack = std::move(namespaceStack);
            namespaceStack = proof.namespacePath;
            std::string conceptName = proof.conceptName.value;
            auto [conceptInfo, exists] = genericiseOrFindConcept(resolveTypeName(conceptName, false));
            if (!exists) {
                cg_error(proof.conceptName.pos, "Unknown concept '" + conceptName + "'", "QC-C020");
                addTypeNotes(conceptName, proof.conceptName.pos, UserTypeKind::Concept);
                continue;
            }
            std::unordered_set<std::string> additionalProofNames;
            for (auto& proofMethod : proof.additionalProof) { additionalProofNames.insert(proofMethod.name_tok.value); }
            auto alreadyDefd = [&](const std::string& methodName, const std::vector<Parameter>& sigParams) -> bool {
                std::string mangledName = mapKey + "_" + methodName;
                auto it = functionDefs.find(mangledName);
                if (it == functionDefs.end()) { return false; }
                FuncDefNode* funcNode = it->second;
                if (!funcNode) return false;
                if (funcNode->params.size() != sigParams.size()) { return false; }
                auto actualParamIt = funcNode->params.begin();
                for (size_t i = 0; i < sigParams.size(); ++i, ++actualParamIt) {
                    std::string expectedType = (sigParams[i].type.value == "Self") ? mapKey + "*" : sigParams[i].type.value;
                    std::string actualType = (actualParamIt->type.value == "Self") ? mapKey + "*" : actualParamIt->type.value;
                    if (resolveTypeName(expectedType, false) != resolveTypeName(actualType, false)) { return false; }
                }
                return true;
            };
            auto matchesSignature = [&](const ConceptInfo::FunctionSignature& sig, const UserTypeInfo& targetType,
                                        const ConceptProvee& proof) -> bool {
                std::string methodName = sig.name.value;
                auto matchesParams = [&](const std::vector<Parameter>& sigParams, const std::vector<Parameter>& targetParams) {
                    if (sigParams.size() != targetParams.size()) return false;
                    for (size_t i = 0; i < sigParams.size(); ++i) {
                        std::string sigParamTy = (sigParams[i].type.value == "Self") ? mapKey + "*" : sigParams[i].type.value;
                        std::string targetParamTy = (targetParams[i].type.value == "Self") ? mapKey + "*" : targetParams[i].type.value;
                        if (resolveTypeName(sigParamTy, false) != resolveTypeName(targetParamTy, false)) return false;
                    }
                    return true;
                };
                for (auto& method : targetType.classMethods) {
                    if (method.name_tok.value == methodName && matchesParams(sig.params, method.params)) { return true; }
                }
                for (auto& proofMethod : proof.additionalProof) {
                    if (proofMethod.name_tok.value == methodName && matchesParams(sig.params, proofMethod.params)) { return true; }
                }
                if (alreadyDefd(methodName, sig.params)) { return true; }
                return false;
            };
            std::function<bool(const std::pair<ConceptInfo::Block, std::optional<ConceptInfo::DefaultBlock>>&)> verifyBlock =
                [&](const std::pair<ConceptInfo::Block, std::optional<ConceptInfo::DefaultBlock>>& block) -> bool {
                auto b = block.first;
                for (auto& param : b.params) {
                    std::string param_type_name;
                    if (param.first == "Proving") {
                        param_type_name = mapKey;
                    } else if (param.first == "Self") {
                        param_type_name = mapKey + "*";
                    } else {
                        param_type_name = resolveTypeName(param.first, false);
                    }

                    locals[param.second] = createEntryAlloca(param.second, llvmTypeFor(param_type_name));
                    varTypes[param.second] = param_type_name;
                    volatileVars[param.second] = false;
                }
                std::vector<std::pair<Position, std::optional<std::string>>> failedConstraints;
                std::vector<Position> passedConstraints;
                for (const Token& requiredConcept : b.requiredConcepts) {
                    std::string reqConceptName = resolveTypeName(requiredConcept.value, false);
                    std::string reqConceptBase = baseTypeName(reqConceptName);
                    auto reqIt = userTypes.find(reqConceptBase);
                    bool isProved = false;
                    if (reqIt != userTypes.end() && reqIt->second.kind == UserTypeKind::Concept) {
                        std::string resolvedCandidate = resolveTypeName(mapKey, false);
                        isProved = std::ranges::any_of(reqIt->second.provees, [&](const ConceptProvee& c) {
                            auto oldNamespaceStck = std::move(namespaceStack);
                            namespaceStack = proof.namespacePath;
                            bool res = resolveTypeName(c.proverName.value, false) == resolvedCandidate;
                            namespaceStack = std::move(oldNamespaceStck);
                            return res;
                        });
                    }
                    if (!isProved) {
                        failedConstraints.push_back({requiredConcept.pos, "missing required concept proof: " + requiredConcept.value});
                    } else {
                        passedConstraints.push_back(requiredConcept.pos);
                    }
                }
                for (const auto& sig : b.signatures) {
                    if (!matchesSignature(sig, info, proof)) {
                        failedConstraints.push_back({sig.name.pos, "missing matching method: " + sig.print()});
                    } else {
                        passedConstraints.push_back(sig.name.pos);
                    }
                }
                for (const auto& sub : b.subblocks) {
                    if (!verifyBlock(std::pair(sub, std::nullopt))) {
                        failedConstraints.push_back({sub.constraint.pos, "nested block constraint failed"});
                    } else {
                        passedConstraints.push_back(sub.constraint.pos);
                    }
                }
                for (const auto& node : b.nodes) {
                    if (!testExpression(node)) {
                        failedConstraints.push_back({get_pos(node), "expression failed"});
                    } else {
                        passedConstraints.push_back(get_pos(node));
                    }
                }
                bool failed = false;
                bool isAtLeast = false;
                int requiredCount = -1;
                if (b.constraint.value == "all_of") {
                    failed = !failedConstraints.empty();
                } else if (b.constraint.value.ends_with("_of")) {
                    std::string val = b.constraint.value;
                    if (val.starts_with("at_least ")) {
                        isAtLeast = true;
                        val = val.substr(std::string("at_least ").length());
                    }
                    size_t pos = val.find("_of");
                    if (pos != std::string::npos) {
                        std::string numStr = val.substr(0, pos);
                        if (!numStr.empty() && std::all_of(numStr.begin(), numStr.end(), ::isdigit)) { requiredCount = std::stoi(numStr); }
                    }
                    if (isAtLeast)
                        failed = (int)passedConstraints.size() < requiredCount;
                    else
                        failed = (int)passedConstraints.size() != requiredCount;
                }
                if (failed && !block.second.has_value()) {
                    if (requiredCount >= 0) {
                        cg_error(proof.proverName.pos, "failed to prove concept " + conceptName + " for type " + mapKey, "QC-C019");
                        cg_note(block.first.constraint.pos, "due to this constraint block", true);
                        cg_note(block.first.constraint.pos,
                                (isAtLeast ? "less than " + std::to_string(requiredCount) + " constraints were fulfiled"
                                           : "the amount of fulfiled constraints was not equal to " + std::to_string(requiredCount)) +
                                    "(amount of fulfilled constraints: " + std::to_string(passedConstraints.size()) + ")");
                        cg_note(proof.proverName.pos, "failed constraints were:");
                        for (auto& [failedConstraintPos, additionalMessage] : failedConstraints) {
                            cg_note(failedConstraintPos, additionalMessage.has_value() ? ("    " + additionalMessage.value()) : "", true);
                        }
                        cg_note(proof.proverName.pos, "passed constraints were:");
                        for (auto& passedConstraintPos : passedConstraints) { cg_note(passedConstraintPos, "", true); }

                    } else {
                        cg_error(proof.proverName.pos, "failed to prove concept " + conceptName + " for type " + mapKey, "QC-C019");
                        cg_note(block.first.constraint.pos, "due to this constraint block", true);
                        cg_note(proof.proverName.pos, "failed constraints were:");
                        for (auto& [failedConstraintPos, additionalMessage] : failedConstraints) {
                            cg_note(failedConstraintPos, additionalMessage.has_value() ? ("    " + additionalMessage.value()) : "", true);
                        }
                    }
                }
                if (block.second.has_value()) return !failed;
                return true;
            };
            for (std::pair<ConceptInfo::Block, std::optional<ConceptInfo::DefaultBlock>>& block : conceptInfo.blocks) {
                bool blockPassed = verifyBlock(block);
                if (blockPassed || block.second.has_value()) {
                    if (info.kind == UserTypeKind::Class) {
                        for (auto& proofMethod : proof.additionalProof) {
                            info.classMethods.push_back(proofMethod);
                            size_t newIdx = info.classMethods.size() - 1;
                            if (!proofMethod.generics.empty()) {
                                if (!proofMethod.is_static) { genericMethodIndices[mapKey].push_back(newIdx); }
                            } else {
                                std::string methodName = resolveTypeName(mapKey, false) + (proofMethod.is_static ? "::" : "_") +
                                                         proofMethod.name_tok.value;
                                if (proofMethod.is_static) {
                                    functionDefs[methodName] = funcDefFromClassMethod(proofMethod, mapKey, "::");
                                    emitFuncDef(*functionDefs[methodName]);
                                    continue;
                                }
                                std::vector<llvm::Type*> paramTypes;
                                paramTypes.push_back(llvm::PointerType::get(context, 0));
                                llvm::FunctionType* baseFuncTy = llvmFuncTypeFor(proofMethod.return_types, proofMethod.params);
                                for (auto* paramTy : baseFuncTy->params()) { paramTypes.push_back(paramTy); }
                                llvm::FunctionType* fnTy = llvm::FunctionType::get(baseFuncTy->getReturnType(), paramTypes, false);
                                llvm::Function* fn = module->getFunction(methodName);
                                if (!fn) { fn = llvm::Function::Create(fnTy, llvm::Function::WeakODRLinkage, methodName, module); }
                                functionDefs[methodName] = funcDefFromClassMethod(proofMethod, mapKey, "_");
                                classMethods[mapKey][proofMethod.name_tok.value].push_back(fn);
                                llvm::Function* currentTarget = fn;
                                if (!proofMethod.modifiers.empty()) {
                                    std::string implName = "_impl_" + methodName;
                                    currentTarget = llvm::Function::Create(fn->getFunctionType(), llvm::Function::InternalLinkage, implName, module);
                                }
                                llvm::BasicBlock* entry = llvm::BasicBlock::Create(context, "entry", currentTarget);
                                builder->SetInsertPoint(entry);
                                auto oldThis = currentThis;
                                auto oldClassName = currentClassName;
                                auto oldFunction = currentFunction;
                                llvm::DISubprogram* oldSubprogram = currentSubprogram;
                                llvm::DILocation* oldDebugLoc = builder->getCurrentDebugLocation();
                                if (config.debug_symbols) {
                                    setupDebugFunction(fn, proofMethod.name_tok.value, proofMethod.name_tok.pos);
                                    setDebugLocation(proofMethod.name_tok.pos);
                                }
                                enterScope();
                                currentThis = currentTarget->getArg(0);
                                if (config.debug_symbols && currentSubprogram) {
                                    llvm::DILocalVariable* debugParam = diBuilder->createParameterVariable(
                                        currentSubprogram, "this", 1, getDebugFile(proofMethod.name_tok.pos.file_id),
                                        getLineNoFromPos(proofMethod.name_tok.pos), getDebugType(resolveTypeName(mapKey, false) + "*"), true);
                                    diBuilder->insertDbgValueIntrinsic(currentThis, debugParam, diBuilder->createExpression(),
                                                                       llvm::DILocation::get(builder->getContext(),
                                                                                             getLineNoFromPos(proofMethod.name_tok.pos), 0,
                                                                                             currentSubprogram),
                                                                       builder->GetInsertBlock());
                                }
                                volatileVars["this"] = false;
                                varTypes["this"] = resolveTypeName(mapKey, false) + "*";
                                currentClassName = resolveTypeName(mapKey, false);
                                currentFunction = currentTarget;
                                for (size_t i = 0; i < proofMethod.params.size(); i++) {
                                    auto& param = proofMethod.params[i];
                                    llvm::Type* paramTy;
                                    std::string typeDescriptor;
                                    if (param.signature.has_value()) {
                                        paramTy = llvm::PointerType::get(context, 0);
                                        typeDescriptor = "fn";
                                    } else {
                                        typeDescriptor = resolveTypeName(param.type.value, false);
                                        paramTy = llvmTypeFor(typeDescriptor);
                                    }
                                    llvm::AllocaInst* alloc = createEntryAlloca(param.name.value, paramTy);
                                    builder->CreateStore(currentTarget->getArg(i + 1), alloc);
                                    if (config.debug_symbols && currentSubprogram) {
                                        llvm::DILocalVariable* debugParam = diBuilder->createParameterVariable(
                                            currentSubprogram, param.name.value, i + 2, getDebugFile(proofMethod.name_tok.pos.file_id),
                                            getLineNoFromPos(proofMethod.name_tok.pos), getDebugType(param.type.value), true);
                                        diBuilder->insertDbgValueIntrinsic(currentTarget->getArg(i + 1), debugParam, diBuilder->createExpression(),
                                                                           llvm::DILocation::get(builder->getContext(),
                                                                                                 getLineNoFromPos(proofMethod.name_tok.pos), 0,
                                                                                                 currentSubprogram),
                                                                           builder->GetInsertBlock());
                                    }
                                    locals[param.name.value] = alloc;
                                    varTypes[param.name.value] = typeDescriptor;
                                    volatileVars[param.name.value] = param.isVolatile;
                                }
                                if (proofMethod.body) { emitStmt(proofMethod.body); }
                                if (!builder->GetInsertBlock()->hasTerminator()) {
                                    if (currentTarget->getReturnType()->isVoidTy()) {
                                        builder->CreateRetVoid();
                                    } else {
                                        builder->CreateRet(llvm::Constant::getNullValue(currentTarget->getReturnType()));
                                    }
                                }
                                currentThis = oldThis;
                                currentClassName = oldClassName;
                                currentFunction = oldFunction;
                                exitScope();
                                currentSubprogram = oldSubprogram;
                                builder->SetCurrentDebugLocation(oldDebugLoc);
                                if (!proofMethod.modifiers.empty()) {
                                    llvm::FunctionType* fTy = fn->getFunctionType();
                                    for (int i = (int)proofMethod.modifiers.size() - 1; i >= 0; --i) {
                                        Token modTok = proofMethod.modifiers[i];
                                        if (!modifiers.count(modTok.value)) {
                                            cg_error(modTok.pos, "unknown modifier '" + modTok.value + "'", "QC-S112");
                                            addTypeNotes(modTok.value, modTok.pos, UserTypeKind::Modifier);
                                            continue;
                                        }
                                        ModifierInfo& modInfo = modifiers[modTok.value];
                                        bool isOutermost = (i == 0);
                                        std::string layerName = isOutermost ? methodName : ("_mod_" + std::to_string(i) + "_" + methodName);
                                        auto linkage = isOutermost ? llvm::Function::WeakODRLinkage : llvm::Function::InternalLinkage;
                                        std::string proceedName = "_proceed_" + std::to_string(i) + "_" + methodName;
                                        llvm::Function* proceedFunc = synthesizeProceed(proceedName, currentTarget, modInfo.onReturn,
                                                                                        *funcDefFromClassMethod(proofMethod, mapKey, "_"));
                                        llvm::Function* layerFunc = isOutermost ? fn : module->getFunction(layerName);
                                        if (!layerFunc) { layerFunc = llvm::Function::Create(fTy, linkage, layerName, module); }
                                        auto savedDefers = defersStack;
                                        auto savedErrdefers = errdefersStack;
                                        llvm::DISubprogram* oldSubprogram = currentSubprogram;
                                        llvm::DILocation* oldDebugLoc = builder->getCurrentDebugLocation();
                                        if (config.debug_symbols) {
                                            setupDebugFunction(fn, proofMethod.name_tok.value, proofMethod.name_tok.pos);
                                            setDebugLocation(proofMethod.name_tok.pos);
                                        }
                                        defersStack.clear();
                                        errdefersStack.clear();
                                        enterScope();
                                        llvm::IRBuilderBase::InsertPointGuard guard(*builder);
                                        auto* entryBB = llvm::BasicBlock::Create(context, "entry", layerFunc);
                                        builder->SetInsertPoint(entryBB);
                                        auto* prevFunction = currentFunction;
                                        auto prevThis = currentThis;
                                        currentFunction = layerFunc;
                                        currentThis = layerFunc->getArg(0);
                                        if (config.debug_symbols && currentSubprogram) {
                                            llvm::DILocalVariable* debugParam = diBuilder->createParameterVariable(
                                                currentSubprogram, "this", 1, getDebugFile(proofMethod.name_tok.pos.file_id),
                                                getLineNoFromPos(proofMethod.name_tok.pos), getDebugType(resolveTypeName(mapKey, false) + "*"), true);
                                            diBuilder->insertDbgValueIntrinsic(currentThis, debugParam, diBuilder->createExpression(),
                                                                               llvm::DILocation::get(builder->getContext(),
                                                                                                     getLineNoFromPos(proofMethod.name_tok.pos), 0,
                                                                                                     currentSubprogram),
                                                                               builder->GetInsertBlock());
                                        }
                                        varTypes["this"] = resolveTypeName(mapKey, false) + "*";
                                        std::vector<llvm::Value*> forwardArgs;
                                        forwardArgs.push_back(currentThis);
                                        for (size_t pIdx = 0; pIdx < proofMethod.params.size(); pIdx++) {
                                            auto& param = proofMethod.params[pIdx];
                                            llvm::Value* argVal = layerFunc->getArg(pIdx + 1);
                                            argVal->setName(param.name.value);
                                            if (config.debug_symbols && currentSubprogram) {
                                                llvm::DILocalVariable* debugParam = diBuilder->createParameterVariable(
                                                    currentSubprogram, param.name.value, pIdx + 2, getDebugFile(proofMethod.name_tok.pos.file_id),
                                                    getLineNoFromPos(proofMethod.name_tok.pos), getDebugType(param.type.value), true);
                                                diBuilder->insertDbgValueIntrinsic(argVal, debugParam, diBuilder->createExpression(),
                                                                                   llvm::DILocation::get(builder->getContext(),
                                                                                                         getLineNoFromPos(proofMethod.name_tok.pos),
                                                                                                         0, currentSubprogram),
                                                                                   builder->GetInsertBlock());
                                            }
                                            auto* alloca = createEntryAlloca(param.name.value, argVal->getType());
                                            builder->CreateStore(argVal, alloca);
                                            locals[param.name.value] = alloca;
                                            varTypes[param.name.value] = param.signature.has_value() ? "fn"
                                                                                                     : resolveTypeName(param.type.value, false);
                                            forwardArgs.push_back(argVal);
                                        }
                                        functions["proceed"] = proceedFunc;
                                        if (modInfo.onCall) {
                                            emitStmt(modInfo.onCall);
                                        } else {
                                            if (fTy->getReturnType()->isVoidTy()) {
                                                builder->CreateCall(proceedFunc, forwardArgs);
                                                builder->CreateRetVoid();
                                            } else {
                                                llvm::Value* retVal = builder->CreateCall(proceedFunc, forwardArgs);
                                                builder->CreateRet(retVal);
                                            }
                                        }
                                        if (!builder->GetInsertBlock()->hasTerminator()) {
                                            if (fTy->getReturnType()->isVoidTy()) {
                                                builder->CreateRetVoid();
                                            } else {
                                                builder->CreateRet(llvm::ConstantAggregateZero::get(fTy->getReturnType()));
                                            }
                                        }
                                        currentFunction = prevFunction;
                                        currentThis = prevThis;
                                        functions.erase("proceed");
                                        currentSubprogram = oldSubprogram;
                                        builder->SetCurrentDebugLocation(oldDebugLoc);
                                        exitScope();
                                        defersStack = savedDefers;
                                        errdefersStack = savedErrdefers;
                                        currentTarget = layerFunc;
                                    }
                                }
                            }
                        }
                    } else {
                        for (auto& proofMethod : proof.additionalProof) {
                            std::string methodName = mapKey + "_" + proofMethod.name_tok.value;
                            ClassMethodInfo concreteMethod = proofMethod;
                            for (auto& param : concreteMethod.params) {
                                if (param.type.value == "Self") { param.type.value = mapKey + "*"; }
                            }
                            for (auto& ret : concreteMethod.return_types) {
                                if (ret.value == "Self") { ret.value = mapKey + "*"; }
                            }
                            FuncDefNode* funcNode = funcDefFromClassMethod(concreteMethod, mapKey, "_");
                            functionDefs[methodName] = funcNode;
                            if (!concreteMethod.generics.empty()) { continue; }
                            emitFuncDef(*funcNode);
                        }
                    }
                }
                if (!blockPassed) {
                    if (block.second.has_value()) {
                        auto& defaultBlock = block.second.value();
                        std::string targetModifier = (info.kind == UserTypeKind::Class) ? "class" : "else";
                        for (auto& [modifierTok, defaultMethod] : defaultBlock.definitions) {
                            if (modifierTok.value == targetModifier) {
                                std::string methodName = defaultMethod.name_tok.value;
                                bool alreadyProvided = alreadyDefd(methodName, defaultMethod.params);
                                if (!alreadyProvided) {
                                    for (auto& proofMethod : proof.additionalProof) {
                                        if (proofMethod.name_tok.value == methodName) {
                                            alreadyProvided = true;
                                            break;
                                        }
                                    }
                                }
                                if (!alreadyProvided) {
                                    ClassMethodInfo concreteMethod = defaultMethod;
                                    for (auto& param : concreteMethod.params) {
                                        if (param.type.value == "Self") { param.type.value = mapKey + "*"; }
                                    }
                                    for (auto& ret : concreteMethod.return_types) {
                                        if (ret.value == "Self") { ret.value = mapKey + "*"; }
                                    }
                                    if (info.kind == UserTypeKind::Class) {
                                        info.classMethods.push_back(concreteMethod);
                                        size_t newIdx = info.classMethods.size() - 1;
                                        if (!concreteMethod.generics.empty()) {
                                            if (!concreteMethod.is_static) { genericMethodIndices[mapKey].push_back(newIdx); }
                                        } else {
                                            std::string mangledName = mapKey + "_" + concreteMethod.name_tok.value;
                                            std::vector<llvm::Type*> paramTypes;
                                            paramTypes.push_back(llvm::PointerType::get(context, 0));
                                            llvm::FunctionType* baseFuncTy = llvmFuncTypeFor(concreteMethod.return_types, concreteMethod.params);
                                            for (auto* paramTy : baseFuncTy->params()) { paramTypes.push_back(paramTy); }
                                            llvm::FunctionType* fnTy = llvm::FunctionType::get(baseFuncTy->getReturnType(), paramTypes, false);
                                            llvm::Function* fn = module->getFunction(mangledName);
                                            if (!fn) { fn = llvm::Function::Create(fnTy, llvm::Function::WeakODRLinkage, mangledName, module); }
                                            classMethods[mapKey][concreteMethod.name_tok.value].push_back(fn);
                                            functionDefs[mangledName] = funcDefFromClassMethod(concreteMethod, mapKey, "_");
                                            llvm::Function* currentTarget = fn;
                                            if (!concreteMethod.modifiers.empty()) {
                                                std::string implName = "_impl_" + methodName;
                                                currentTarget = llvm::Function::Create(fn->getFunctionType(), llvm::Function::InternalLinkage,
                                                                                       implName, module);
                                            }
                                            llvm::BasicBlock* entry = llvm::BasicBlock::Create(context, "entry", currentTarget);
                                            builder->SetInsertPoint(entry);
                                            auto oldThis = currentThis;
                                            auto oldClassName = currentClassName;
                                            auto oldFunction = currentFunction;
                                            llvm::DISubprogram* oldSubprogram = currentSubprogram;
                                            llvm::DILocation* oldDebugLoc = builder->getCurrentDebugLocation();
                                            if (config.debug_symbols) {
                                                setupDebugFunction(fn, concreteMethod.name_tok.value, concreteMethod.name_tok.pos);
                                                setDebugLocation(concreteMethod.name_tok.pos);
                                            }
                                            enterScope();
                                            currentThis = currentTarget->getArg(0);
                                            if (config.debug_symbols && currentSubprogram) {
                                                llvm::DILocalVariable* debugParam = diBuilder->createParameterVariable(
                                                    currentSubprogram, "this", 1, getDebugFile(concreteMethod.name_tok.pos.file_id),
                                                    getLineNoFromPos(concreteMethod.name_tok.pos), getDebugType(resolveTypeName(mapKey, false) + "*"),
                                                    true);
                                                diBuilder->insertDbgValueIntrinsic(
                                                    currentThis, debugParam, diBuilder->createExpression(),
                                                    llvm::DILocation::get(builder->getContext(), getLineNoFromPos(concreteMethod.name_tok.pos), 0,
                                                                          currentSubprogram),
                                                    builder->GetInsertBlock());
                                            }
                                            volatileVars["this"] = false;
                                            varTypes["this"] = resolveTypeName(mapKey, false) + "*";
                                            currentClassName = resolveTypeName(mapKey, false);
                                            currentFunction = currentTarget;
                                            for (size_t i = 0; i < concreteMethod.params.size(); i++) {
                                                auto& param = concreteMethod.params[i];
                                                llvm::Type* paramTy;
                                                std::string typeDescriptor;
                                                if (param.signature.has_value()) {
                                                    paramTy = llvm::PointerType::get(context, 0);
                                                    typeDescriptor = "fn";
                                                } else {
                                                    typeDescriptor = resolveTypeName(param.type.value, false);
                                                    paramTy = llvmTypeFor(typeDescriptor);
                                                }
                                                llvm::AllocaInst* alloc = createEntryAlloca(param.name.value, paramTy);
                                                builder->CreateStore(currentTarget->getArg(i + 1), alloc);
                                                if (config.debug_symbols && currentSubprogram) {
                                                    llvm::DILocalVariable* debugParam = diBuilder->createParameterVariable(
                                                        currentSubprogram, param.name.value, i + 2, getDebugFile(concreteMethod.name_tok.pos.file_id),
                                                        getLineNoFromPos(concreteMethod.name_tok.pos), getDebugType(param.type.value), true);
                                                    diBuilder->insertDbgValueIntrinsic(
                                                        currentTarget->getArg(i + 1), debugParam, diBuilder->createExpression(),
                                                        llvm::DILocation::get(builder->getContext(), getLineNoFromPos(concreteMethod.name_tok.pos), 0,
                                                                              currentSubprogram),
                                                        builder->GetInsertBlock());
                                                }
                                                locals[param.name.value] = alloc;
                                                varTypes[param.name.value] = typeDescriptor;
                                                volatileVars[param.name.value] = param.isVolatile;
                                            }
                                            if (concreteMethod.body) { emitStmt(concreteMethod.body); }
                                            if (!builder->GetInsertBlock()->hasTerminator()) {
                                                if (currentTarget->getReturnType()->isVoidTy()) {
                                                    builder->CreateRetVoid();
                                                } else {
                                                    builder->CreateRet(llvm::Constant::getNullValue(currentTarget->getReturnType()));
                                                }
                                            }
                                            currentThis = oldThis;
                                            currentClassName = oldClassName;
                                            currentFunction = oldFunction;
                                            exitScope();
                                            currentSubprogram = oldSubprogram;
                                            builder->SetCurrentDebugLocation(oldDebugLoc);
                                            if (!concreteMethod.modifiers.empty()) {
                                                llvm::FunctionType* fTy = fn->getFunctionType();
                                                for (int i = (int)concreteMethod.modifiers.size() - 1; i >= 0; --i) {
                                                    Token modTok = concreteMethod.modifiers[i];
                                                    if (!modifiers.count(modTok.value)) {
                                                        cg_error(modTok.pos, "unknown modifier '" + modTok.value + "'", "QC-S112");
                                                        addTypeNotes(modTok.value, modTok.pos, UserTypeKind::Modifier);
                                                        continue;
                                                    }
                                                    ModifierInfo& modInfo = modifiers[modTok.value];
                                                    bool isOutermost = (i == 0);
                                                    std::string layerName = isOutermost ? methodName
                                                                                        : ("_mod_" + std::to_string(i) + "_" + methodName);
                                                    auto linkage = isOutermost ? llvm::Function::WeakODRLinkage : llvm::Function::InternalLinkage;
                                                    std::string proceedName = "_proceed_" + std::to_string(i) + "_" + methodName;
                                                    llvm::Function* proceedFunc = synthesizeProceed(
                                                        proceedName, currentTarget, modInfo.onReturn,
                                                        *funcDefFromClassMethod(concreteMethod, mapKey, "_"));
                                                    llvm::Function* layerFunc = isOutermost ? fn : module->getFunction(layerName);
                                                    if (!layerFunc) { layerFunc = llvm::Function::Create(fTy, linkage, layerName, module); }
                                                    auto savedDefers = defersStack;
                                                    auto savedErrdefers = errdefersStack;
                                                    llvm::DISubprogram* oldSubprogram = currentSubprogram;
                                                    llvm::DILocation* oldDebugLoc = builder->getCurrentDebugLocation();
                                                    if (config.debug_symbols) {
                                                        setupDebugFunction(fn, concreteMethod.name_tok.value, concreteMethod.name_tok.pos);
                                                        setDebugLocation(concreteMethod.name_tok.pos);
                                                    }
                                                    defersStack.clear();
                                                    errdefersStack.clear();
                                                    enterScope();
                                                    llvm::IRBuilderBase::InsertPointGuard guard(*builder);
                                                    auto* entryBB = llvm::BasicBlock::Create(context, "entry", layerFunc);
                                                    builder->SetInsertPoint(entryBB);
                                                    auto* prevFunction = currentFunction;
                                                    auto prevThis = currentThis;
                                                    currentFunction = layerFunc;
                                                    currentThis = layerFunc->getArg(0);
                                                    if (config.debug_symbols && currentSubprogram) {
                                                        llvm::DILocalVariable* debugParam = diBuilder->createParameterVariable(
                                                            currentSubprogram, "this", 1, getDebugFile(concreteMethod.name_tok.pos.file_id),
                                                            getLineNoFromPos(concreteMethod.name_tok.pos),
                                                            getDebugType(resolveTypeName(mapKey, false) + "*"), true);
                                                        diBuilder->insertDbgValueIntrinsic(
                                                            currentThis, debugParam, diBuilder->createExpression(),
                                                            llvm::DILocation::get(builder->getContext(),
                                                                                  getLineNoFromPos(concreteMethod.name_tok.pos), 0,
                                                                                  currentSubprogram),
                                                            builder->GetInsertBlock());
                                                    }
                                                    varTypes["this"] = resolveTypeName(mapKey, false) + "*";
                                                    std::vector<llvm::Value*> forwardArgs;
                                                    forwardArgs.push_back(currentThis);
                                                    for (size_t pIdx = 0; pIdx < concreteMethod.params.size(); pIdx++) {
                                                        auto& param = concreteMethod.params[pIdx];
                                                        llvm::Value* argVal = layerFunc->getArg(pIdx + 1);
                                                        argVal->setName(param.name.value);
                                                        if (config.debug_symbols && currentSubprogram) {
                                                            llvm::DILocalVariable* debugParam = diBuilder->createParameterVariable(
                                                                currentSubprogram, param.name.value, pIdx + 2,
                                                                getDebugFile(concreteMethod.name_tok.pos.file_id),
                                                                getLineNoFromPos(concreteMethod.name_tok.pos), getDebugType(param.type.value), true);
                                                            diBuilder->insertDbgValueIntrinsic(
                                                                argVal, debugParam, diBuilder->createExpression(),
                                                                llvm::DILocation::get(builder->getContext(),
                                                                                      getLineNoFromPos(concreteMethod.name_tok.pos), 0,
                                                                                      currentSubprogram),
                                                                builder->GetInsertBlock());
                                                        }
                                                        auto* alloca = createEntryAlloca(param.name.value, argVal->getType());
                                                        builder->CreateStore(argVal, alloca);
                                                        locals[param.name.value] = alloca;
                                                        varTypes[param.name.value] = param.signature.has_value()
                                                                                         ? "fn"
                                                                                         : resolveTypeName(param.type.value, false);
                                                        forwardArgs.push_back(argVal);
                                                    }
                                                    functions["proceed"] = proceedFunc;
                                                    if (modInfo.onCall) {
                                                        emitStmt(modInfo.onCall);
                                                    } else {
                                                        if (fTy->getReturnType()->isVoidTy()) {
                                                            builder->CreateCall(proceedFunc, forwardArgs);
                                                            builder->CreateRetVoid();
                                                        } else {
                                                            llvm::Value* retVal = builder->CreateCall(proceedFunc, forwardArgs);
                                                            builder->CreateRet(retVal);
                                                        }
                                                    }
                                                    if (!builder->GetInsertBlock()->hasTerminator()) {
                                                        if (fTy->getReturnType()->isVoidTy()) {
                                                            builder->CreateRetVoid();
                                                        } else {
                                                            builder->CreateRet(llvm::ConstantAggregateZero::get(fTy->getReturnType()));
                                                        }
                                                    }
                                                    currentFunction = prevFunction;
                                                    currentThis = prevThis;
                                                    functions.erase("proceed");
                                                    currentSubprogram = oldSubprogram;
                                                    builder->SetCurrentDebugLocation(oldDebugLoc);
                                                    exitScope();
                                                    defersStack = savedDefers;
                                                    errdefersStack = savedErrdefers;
                                                    currentTarget = layerFunc;
                                                }
                                            }
                                        }
                                    } else {
                                        std::string mangledName = mapKey + "_" + concreteMethod.name_tok.value;
                                        FuncDefNode* funcNode = funcDefFromClassMethod(concreteMethod, mapKey, "_");
                                        functionDefs[mangledName] = funcNode;
                                        if (!concreteMethod.generics.empty()) { continue; }
                                        emitFuncDef(*funcNode);
                                    }
                                }
                            }
                        }
                    }
                }
            }
            namespaceStack = oldNamespaceStack;
        }
    }
    std::pair<ConceptInfo, bool> genericiseOrFindConcept(const std::string& baseName) {
        const auto base = baseTypeName(baseName);
        if (genericConcepts.contains(base) && genericConcepts.at(base)) {
            if (auto it = concepts.find(baseName); it != concepts.end()) { return std::make_pair(it->second, true); }
            auto userIt = userTypes.find(base);
            if (userIt == userTypes.end()) { return std::make_pair(ConceptInfo{}, false); }
            return std::make_pair(generateGenericConcept(base, userIt->second, genericParamsFromName(baseName)), true);
        }
        if (auto it = concepts.find(baseName); it != concepts.end()) { return std::make_pair(it->second, true); }
        return std::make_pair(ConceptInfo{}, false);
    }
    llvm::StructType* genericiseOrFindClass(const std::string& baseName) {
        const auto base = baseTypeName(baseName);
        if (genericClasses.contains(base) && genericClasses.at(base)) {
            if (auto it = classTypes.find(baseName); it != classTypes.end()) { return it->second; }
            auto userIt = userTypes.find(base);
            if (userIt == userTypes.end()) { return nullptr; }
            return generateGenericClass(base, userIt->second, genericParamsFromName(baseName));
        }
        if (auto it = classTypes.find(baseName); it != classTypes.end()) {
            if (it->second->isOpaque()) generateClass(baseName, userTypes.at(baseName));
            return it->second;
        }
        return nullptr;
    }
    llvm::StructType* genericiseOrFindRawUnion(const std::string& baseName) {
        const auto base = baseTypeName(baseName);
        if (genericRawUnions.contains(base) && genericRawUnions.at(base)) {
            if (auto it = rawUnionTypes.find(baseName); it != rawUnionTypes.end()) { return it->second; }
            auto userIt = userTypes.find(base);
            if (userIt == userTypes.end()) { return nullptr; }
            return generateGenericRawUnion(base, userIt->second, genericParamsFromName(baseName));
        }
        if (auto it = rawUnionTypes.find(baseName); it != rawUnionTypes.end()) {
            auto userIt = userTypes.find(base);
            if (userIt == userTypes.end()) { return it->second; }
            return llvm::cast<llvm::StructType>(generateRawUnion(baseName, userIt->second));
        }
        return nullptr;
    }

    llvm::StructType* genericiseOrFindEnum(const std::string& baseName) {
        const auto base = baseTypeName(baseName);
        if (genericEnums.contains(base) && genericEnums.at(base)) {
            if (auto it = enumTypes.find(baseName); it != enumTypes.end()) { return it->second; }
            auto userIt = userTypes.find(base);
            if (userIt == userTypes.end()) { return nullptr; }
            return generateGenericEnum(base, userIt->second, genericParamsFromName(baseName));
        }
        if (auto it = enumTypes.find(baseName); it != enumTypes.end()) {
            auto userIt = userTypes.find(base);
            if (userIt == userTypes.end()) { return it->second; }
            return llvm::cast<llvm::StructType>(generateEnum(baseName, userIt->second));
        }
        return nullptr;
    }
    llvm::StructType* genericiseOrFindStruct(std::string baseName) {
        if (genericStructs.contains(baseTypeName(baseName)) && genericStructs[baseTypeName(baseName)]) {
            if (structTypes.count(baseName)) return structTypes[baseName];
            llvm::StructType* structTy = generateGenericStruct(baseTypeName(baseName), userTypes[baseTypeName(baseName)],
                                                               genericParamsFromName(baseName));
            if (structTy == nullptr) {
                cg_error(userTypes[baseTypeName(baseName)].pos, "Failed to create specialized version of struct " + baseTypeName(baseName),
                         "QC-S310");
                return nullptr;
            }
            return structTy;
        }
        if (structTypes.contains(baseName)) {
            llvm::StructType* structTy = structTypes[baseName];
            if (structTy->isOpaque()) generateStruct(baseName, userTypes.at(baseName));
            return structTy;
        }
        return nullptr;
    }
    UserTypeInfo genericiseOrFindUnion(std::string baseName) {
        if (genericUnions.contains(baseTypeName(baseName)) && genericUnions[baseTypeName(baseName)]) {
            if (unionTypes.count(baseName)) return substitutedUnions[baseName];
            UserTypeInfo unionInfo = generateGenericUnion(baseTypeName(baseName), userTypes[baseTypeName(baseName)], genericParamsFromName(baseName));
            if (static_cast<int>(unionInfo.kind) == 0) {
                cg_error(userTypes[baseTypeName(baseName)].pos, "Failed to create specialized version of union " + baseTypeName(baseName), "QC-S311");
                return {};
            }
            return unionInfo;
        }
        return userTypes.contains(baseTypeName(baseName)) ? userTypes[baseTypeName(baseName)] : UserTypeInfo{};
    }
    std::string genericiseOrFindAlias(std::string baseName) {
        if (genericAliases.count(baseTypeName(baseName)) && genericAliases[baseTypeName(baseName)]) {
            if (typeAliases.count(baseName)) return resolveTypeName(typeAliases[baseName]);
            std::string newAlias = generateGenericAlias(baseTypeName(baseName), userTypes[baseTypeName(baseName)], genericParamsFromName(baseName));
            if (newAlias == "") {
                cg_error(userTypes[baseTypeName(baseName)].pos, "Failed to create specialized version of union " + baseTypeName(baseName), "QC-S311");
                return "";
            }
            return resolveTypeName(newAlias);
        }
        if (typeAliases.count(baseName)) return resolveTypeName(typeAliases[baseName]);
        return baseName;
    }
    std::string resolveTypeName(std::string name, bool strip = true) {
        if (name == "int" || name == "float" || name == "double" || name == "char" || name == "bool" || name == "qbool" || name == "byte" ||
            name == "void" || name == "auto" || name == "short int" || name == "long int" || name == "long double" || name == "addr_t" ||
            name == "nibble" || name == "ai64u_t" || name == "ai64_t" || name == "i32u_t" || name == "i16u_t" || name.starts_with("(")) {
            return name;
        }
        name = strip_consts(name);
        name = substituteGenerics(name);
        std::string suffix;
        while (!name.empty() && (name.ends_with("*") || name.ends_with("&") || name.ends_with("[]"))) {
            if (name.ends_with("[]")) {
                suffix = "[]" + suffix;
                name = name.substr(0, name.size() - 2);
            } else {
                suffix = std::string(1, name.back()) + suffix;
                name = name.substr(0, name.size() - 1);
            }
        }
        auto finish = [&](std::string s) { return s + suffix; };
        name = genericiseOrFindAlias(name);
        std::string savedName = name;
        std::vector<std::string> params;
        for (std::string param : genericParamsFromName(savedName)) { params.push_back(resolveTypeName(param, false)); }
        if (!params.empty()) savedName = buildMangledName(baseTypeName(name), params);
        name = baseTypeName(name);
        std::string current = getCurrentNamespace();
        while (true) {
            std::string fullName = current.empty() ? name : current + "::" + name;
            std::string fullSavedName = current.empty() ? savedName : current + "::" + savedName;
            std::string result = strip ? fullName : fullSavedName;
            if (concepts.count(fullSavedName)) return finish(result);
            if (genericConcepts.count(fullName)) return finish(result);
            if (typeAliases.count(fullSavedName)) return finish(result);
            if (classTypes.count(fullSavedName)) return finish(result);
            if (genericClasses.count(fullName)) return finish(result);
            if (genericRawUnions.count(fullName)) return finish(result);
            if (genericStructs.count(fullName)) return finish(result);
            if (structTypes.count(fullSavedName)) return finish(result);
            if (patternTypes.count(fullSavedName)) return finish(result);
            if (enumTypes.count(fullSavedName)) return finish(result);
            if (genericUnions.count(fullName)) return finish(result);
            if (genericEnums.count(fullName)) return finish(result);
            if (unionTypes.count(fullSavedName)) return finish(result);
            if (rawUnionTypes.count(fullSavedName)) return finish(result);
            if (hasArrayType(fullSavedName)) return finish(result);
            if (current.empty()) break;
            size_t pos = current.rfind("::");
            current = (pos == std::string::npos) ? "" : current.substr(0, pos);
        }
        if (name.find("::") != std::string::npos) {
            if (classTypes.find(savedName) != classTypes.end()) return finish(strip ? name : savedName);
            if (genericClasses.find(name) != genericClasses.end()) return finish(strip ? name : savedName);
            if (genericStructs.find(name) != genericStructs.end()) return finish(strip ? name : savedName);
            if (genericEnums.find(name) != genericEnums.end()) return finish(strip ? name : savedName);
            if (genericUnions.find(name) != genericUnions.end()) return finish(strip ? name : savedName);
            if (genericRawUnions.find(name) != genericRawUnions.end()) return finish(strip ? name : savedName);
            if (structTypes.find(savedName) != structTypes.end()) return finish(strip ? name : savedName);
            if (enumTypes.find(savedName) != enumTypes.end()) return finish(strip ? name : savedName);
            if (rawUnionTypes.find(savedName) != rawUnionTypes.end()) return finish(strip ? name : savedName);
            if (unionTypes.find(savedName) != unionTypes.end()) return finish(strip ? name : savedName);
            if (typeAliases.find(savedName) != typeAliases.end()) return finish(strip ? name : savedName);
            if (patternTypes.find(savedName) != patternTypes.end()) return finish(strip ? name : savedName);
            if (concepts.find(savedName) != concepts.end()) return finish(strip ? name : savedName);
            if (genericConcepts.find(savedName) != genericConcepts.end()) return finish(strip ? name : savedName);
        }
        return finish(name);
    }
    llvm::Type* getPointeeType(const std::string& name) {
        std::string typeStr = resolveVarType(name);
        if (typeStr.empty()) {
            llvm::Value* ptr = resolveVariable(name);
            if (!ptr) {
                cg_error(Position(Position::INVALID_FILE_ID, 0, 0, 0), "Failed to resolve var type");
                return nullptr;
            }
            if (auto* alloca = llvm::dyn_cast<llvm::AllocaInst>(ptr)) { return alloca->getAllocatedType(); }
            if (auto* gv = llvm::dyn_cast<llvm::GlobalVariable>(ptr)) { return gv->getValueType(); }
            return nullptr;
        }
        if (typeStr.ends_with("&")) { typeStr.pop_back(); }

        return llvmTypeFor(typeStr);
    }
    llvm::Value* resolveGlobal(const std::string& name) {
        if (name.find("::") != std::string::npos) {
            auto git = globals.find(name);
            if (git != globals.end()) return git->second;
        }
        std::string current = getCurrentNamespace();
        while (true) {
            std::string fullName = current.empty() ? name : current + "::" + name;
            auto git = globals.find(fullName);
            if (git != globals.end()) return git->second;
            if (current.empty()) break;
            size_t pos = current.rfind("::");
            current = (pos == std::string::npos) ? "" : current.substr(0, pos);
        }
        std::string stripped = name;
        size_t pos = stripped.find("::");
        while (pos != std::string::npos) {
            stripped = stripped.substr(pos + 2);
            auto git = globals.find(stripped);
            if (git != globals.end()) return git->second;
            pos = stripped.find("::");
        }
        auto git = globals.find(name);
        if (git != globals.end()) return git->second;
        return nullptr;
    }
    llvm::FunctionType* resolveLambdaType(const std::string& name) {
        if (name.find("::") != std::string::npos) {
            auto it = lambdaTypes.find(name);
            if (it != lambdaTypes.end()) return it->second;
        }
        std::string current = getCurrentNamespace();
        while (true) {
            std::string fullName = current.empty() ? name : current + "::" + name;
            auto it = lambdaTypes.find(fullName);
            if (it != lambdaTypes.end()) return it->second;
            if (current.empty()) break;
            size_t pos = current.rfind("::");
            current = (pos == std::string::npos) ? "" : current.substr(0, pos);
        }
        std::string stripped = name;
        size_t pos = stripped.find("::");
        while (pos != std::string::npos) {
            stripped = stripped.substr(pos + 2);
            auto it = lambdaTypes.find(stripped);
            if (it != lambdaTypes.end()) return it->second;
            pos = stripped.find("::");
        }
        auto it = lambdaTypes.find(name);
        if (it != lambdaTypes.end()) return it->second;
        return nullptr;
    }
    llvm::Value* resolveVariable(const std::string& name) {
        if (name == "this" && currentThis && !currentClassName.empty()) return currentThis;
        if (name.find("::") != std::string::npos) {
            if (hasLocal(name)) return findLocal(name)->second;
            if (globals.count(name)) return globals[name];
        }
        std::string current = getCurrentNamespace();
        while (true) {
            std::string fullName = current.empty() ? name : current + "::" + name;
            if (hasLocal(fullName)) return findLocal(fullName)->second;
            auto git = globals.find(fullName);
            if (git != globals.end()) { return git->second; }
            if (current.empty()) break;
            size_t pos = current.rfind("::");
            current = (pos == std::string::npos) ? "" : current.substr(0, pos);
        }
        std::string stripped = name;
        size_t pos = stripped.find("::");
        while (pos != std::string::npos) {
            stripped = stripped.substr(pos + 2);
            if (hasLocal(stripped)) return findLocal(stripped)->second;
            auto git = globals.find(stripped);
            if (git != globals.end()) { return git->second; }
            pos = stripped.find("::");
        }
        if (hasLocal(name)) return findLocal(name)->second;
        if (globals.count(name)) return globals[name];
        return nullptr;
    }

    std::vector<std::string> getVisibleVariables() {
        std::vector<std::string> vars;
        std::string current = getCurrentNamespace();
        while (true) {
            std::string prefix = current.empty() ? "" : current + "::";
            for (auto& [name, type] : varTypes) {
                if (!name.starts_with(prefix)) continue;
                std::string relative = name.substr(prefix.size());
                vars.push_back(relative);
            }
            if (current.empty()) break;
            size_t pos = current.rfind("::");
            current = (pos == std::string::npos) ? "" : current.substr(0, pos);
        }
        return vars;
    }
    std::vector<uint8_t> resolveVarConsts(const std::string& name) {
        if (name.find("::") != std::string::npos) {
            if (hasConst(name)) return findConst(name)->second;
        }
        std::string current = getCurrentNamespace();
        while (true) {
            std::string fullName = current.empty() ? name : current + "::" + name;
            if (hasConst(fullName)) return findConst(fullName)->second;
            if (current.empty()) break;
            size_t pos = current.rfind("::");
            current = (pos == std::string::npos) ? "" : current.substr(0, pos);
        }
        std::string stripped = name;
        size_t pos = stripped.find("::");
        while (pos != std::string::npos) {
            stripped = stripped.substr(pos + 2);
            if (hasConst(stripped)) return findConst(stripped)->second;
            pos = stripped.find("::");
        }
        if (hasConst(name)) return findConst(name)->second;
        return std::vector<uint8_t>();
    }
    std::string resolveVarType(const std::string& name) {
        if (name.find("::") != std::string::npos) {
            if (hasVarType(name)) return findVarType(name)->second;
        }
        std::string current = getCurrentNamespace();
        while (true) {
            std::string fullName = current.empty() ? name : current + "::" + name;
            if (hasVarType(fullName)) return findVarType(fullName)->second;
            if (current.empty()) break;
            size_t pos = current.rfind("::");
            current = (pos == std::string::npos) ? "" : current.substr(0, pos);
        }
        std::string stripped = name;
        size_t pos = stripped.find("::");
        while (pos != std::string::npos) {
            stripped = stripped.substr(pos + 2);
            if (hasVarType(stripped)) return findVarType(stripped)->second;
            pos = stripped.find("::");
        }
        return "";
    }
    bool resolveVolatileVar(const std::string& name) {
        std::string current = getCurrentNamespace();
        while (true) {
            std::string fullName = current.empty() ? name : current + "::" + name;
            if (hasVolatileVar(fullName)) return findVolatileVar(fullName)->second;
            if (current.empty()) break;
            size_t pos = current.rfind("::");
            current = (pos == std::string::npos) ? "" : current.substr(0, pos);
        }
        std::string stripped = name;
        size_t pos = stripped.find("::");
        while (pos != std::string::npos) {
            stripped = stripped.substr(pos + 2);
            if (hasVolatileVar(stripped)) return findVolatileVar(stripped)->second;
            pos = stripped.find("::");
        }
        if (hasVolatileVar(name)) return findVolatileVar(name)->second;
        return false;
    }
    std::optional<std::string> resolveArrayType(const std::string& name) {
        std::string current = getCurrentNamespace();
        while (true) {
            std::string fullName = current.empty() ? name : current + "::" + name;
            if (hasArrayType(fullName)) { return findArrayType(fullName)->second; }
            if (current.empty()) break;
            size_t pos = current.rfind("::");
            current = pos == std::string::npos ? "" : current.substr(0, pos);
        }
        std::string stripped = name;
        size_t pos = stripped.find("::");
        while (pos != std::string::npos) {
            stripped = stripped.substr(pos + 2);
            if (hasArrayType(stripped)) { return findArrayType(stripped)->second; }
            pos = stripped.find("::");
        }
        if (hasArrayType(name)) { return findArrayType(name)->second; }
        return std::nullopt;
    }
    llvm::Value* getVarAddress(const std::string& name) {
        llvm::Value* addr = resolveVariable(name);
        if (resolveVarType(name).ends_with("&")) { return builder->CreateLoad(builder->getPtrTy(), addr); }
        return addr;
    }
    llvm::Function* resolveFunction(const std::string& name) {
        if (name.find("::") != std::string::npos) {
            if (llvm::Function* f = module->getFunction(name)) return f;
            if (auto fi = functions.find(name); fi != functions.end()) return fi->second;
        }
        std::string current = getCurrentNamespace();
        while (true) {
            std::string fullName = current.empty() ? name : current + "::" + name;

            llvm::Function* fn = module->getFunction(fullName);
            if (fn) return fn;
            auto fi = functions.find(fullName);
            if (fi != functions.end()) return fi->second;
            if (current.empty()) break;
            size_t pos = current.rfind("::");
            current = (pos == std::string::npos) ? "" : current.substr(0, pos);
        }
        std::string stripped = name;
        size_t pos = stripped.find("::");
        while (pos != std::string::npos) {
            stripped = stripped.substr(pos + 2);
            llvm::Function* fn = module->getFunction(stripped);
            if (fn) return fn;
            auto fi = functions.find(stripped);
            if (fi != functions.end()) return fi->second;
            pos = stripped.find("::");
        }
        return nullptr;
    }
    FuncDefNode* resolveFuncDef(const std::string& name) {
        if (name.find("::") != std::string::npos) {
            if (auto fi = functionDefs.find(name); fi != functionDefs.end()) return fi->second;
        }
        std::string current = getCurrentNamespace();
        while (true) {
            std::string fullName = current.empty() ? name : current + "::" + name;
            if (auto fi = functionDefs.find(fullName); fi != functionDefs.end()) return fi->second;
            if (current.empty()) break;
            size_t pos = current.rfind("::");
            current = (pos == std::string::npos) ? "" : current.substr(0, pos);
        }
        std::string stripped = name;
        size_t pos = stripped.find("::");
        while (pos != std::string::npos) {
            stripped = stripped.substr(pos + 2);
            if (auto fi = functionDefs.find(stripped); fi != functionDefs.end()) return fi->second;
            pos = stripped.find("::");
        }
        return nullptr;
    }
    auto resolveFuncDefIt(const std::string& name) {
        if (name.find("::") != std::string::npos) {
            if (auto fi = functionDefs.find(name); fi != functionDefs.end()) return fi;
        }
        std::string current = getCurrentNamespace();
        while (true) {
            std::string fullName = current.empty() ? name : current + "::" + name;
            if (auto fi = functionDefs.find(fullName); fi != functionDefs.end()) return fi;
            if (current.empty()) break;
            size_t pos = current.rfind("::");
            current = (pos == std::string::npos) ? "" : current.substr(0, pos);
        }
        std::string stripped = name;
        size_t pos = stripped.find("::");
        while (pos != std::string::npos) {
            stripped = stripped.substr(pos + 2);
            if (auto fi = functionDefs.find(stripped); fi != functionDefs.end()) return fi;
            pos = stripped.find("::");
        }
        return functionDefs.end();
    }
    llvm::Value* toTruthiness(llvm::Value* v, const Position& pos) {
        llvm::Type* ty = v->getType();

        if (ty->isIntegerTy(1)) { return v; }

        if (ty->isIntegerTy(2)) {
            llvm::Value* zero = builder->getIntN(2, 0);
            return builder->CreateICmpNE(v, zero, "qbool_truthy");
        }

        if (ty->isIntegerTy()) {
            llvm::Value* zero = llvm::ConstantInt::get(ty, 0);
            return builder->CreateICmpNE(v, zero, "int_truthy");
        }

        if (ty->isFloatingPointTy()) {
            llvm::Value* zero = llvm::ConstantFP::get(ty, 0.0);
            return builder->CreateFCmpONE(v, zero, "float_truthy");
        }

        if (ty->isPointerTy()) {
            llvm::Value* nullPtr = llvm::ConstantPointerNull::get(llvm::cast<llvm::PointerType>(ty));
            return builder->CreateICmpNE(v, nullPtr, "ptr_truthy");
        }
        if (auto structTy = llvm::dyn_cast<llvm::StructType>(ty)) {
            std::string className = structTy->getName().str();

            auto evalMethod = findMethodInHierarchy(className, "_eval");
            if (evalMethod.first) {
                std::vector<llvm::Value*> args;

                llvm::AllocaInst* temp = createEntryAlloca("temp_eval", ty);
                builder->CreateStore(v, temp);
                args.push_back(temp);
                return builder->CreateCall(evalMethod.first, args);
            }
        }
        return builder->getInt1(1);
    }
    std::string getCombinationalOperatorMethodName(TokenType op) {
        switch (op) {
        case TokenType::PLUS_EQ: return "operator+=";
        case TokenType::MINUS_EQ: return "operator-=";
        case TokenType::MUL_EQ: return "operator*=";
        case TokenType::DIV_EQ: return "operator/=";
        case TokenType::MOD_EQ: return "operator%=";
        case TokenType::BIT_X_EQ: return "operator$=";
        case TokenType::BIT_A_EQ: return "operator&=";
        case TokenType::BIT_O_EQ: return "operator|=";
        case TokenType::LSH_EQ: return "operator<<=";
        case TokenType::RSH_EQ: return "operator|>=";
        case TokenType::LRSH_EQ: return "operator:>=";
        case TokenType::RROT_EQ: return "operator|>>=";
        case TokenType::LROT_EQ: return "operator<<<=";
        case TokenType::WRAP_PLUS_EQ: return "operator+%=";
        case TokenType::WRAP_MINUS_EQ: return "operator-%=";
        case TokenType::WRAP_MUL_EQ: return "operator*%=";
        case TokenType::SAT_PLUS_EQ: return "operator+|=";
        case TokenType::SAT_MINUS_EQ: return "operator-|=";
        case TokenType::SAT_MUL_EQ: return "operator*|=";
        case TokenType::SAT_LSH_EQ: return "operator<<|=";
        default: return "";
        }
    }
    std::string getRoperatorMethodName(TokenType op) {
        switch (op) {
        case TokenType::MINUS: return "roperator-";
        case TokenType::DIV: return "roperator/";
        case TokenType::MOD: return "roperator%";
        case TokenType::POWER: return "roperator#^";
        case TokenType::RSHIFT: return "roperator|>";
        case TokenType::LOGICAL_RSHIFT: return "roperator:>";
        case TokenType::R_ROT: return "roperator|>>";
        case TokenType::LSHIFT: return "roperator<<";
        case TokenType::L_ROT: return "roperator<<<";
        case TokenType::WRAP_MINUS: return "roperator-%";
        case TokenType::SAT_MINUS: return "roperator-|";
        case TokenType::SAT_LSH: return "roperator<<|";
        default: return "";
        }
    }
    std::string getOperatorMethodName(TokenType op) {
        switch (op) {
        case TokenType::PLUS: return "operator+";
        case TokenType::MINUS: return "operator-";
        case TokenType::MUL: return "operator*";
        case TokenType::DIV: return "operator/";
        case TokenType::EQ_TO: return "operator==";
        case TokenType::NOT_EQ: return "operator!=";
        case TokenType::OR: return "operator||";
        case TokenType::AND: return "operator&&";
        case TokenType::NOT: return "operator!";
        case TokenType::MORE: return "operator>";
        case TokenType::LESS: return "operator<";
        case TokenType::MORE_EQ: return "operator>=";
        case TokenType::LESS_EQ: return "operator<=";
        case TokenType::POWER: return "operator#^";
        case TokenType::MOD: return "operator%";
        case TokenType::QNOT: return "operator!!";
        case TokenType::QAND: return "operator&&&";
        case TokenType::QOR: return "operator|||";
        case TokenType::QXOR: return "operator^^";
        case TokenType::COLLAPSE_OR: return "operator|&|";
        case TokenType::COLLAPSE_AND: return "operator&|&";
        case TokenType::XOR: return "operator^";
        case TokenType::INCREMENT: return "operator++";
        case TokenType::DECREMENT: return "operator--";
        case TokenType::BITWISE_NOT: return "operator~";
        case TokenType::RSHIFT: return "operator|>";
        case TokenType::LOGICAL_RSHIFT: return "operator:>";
        case TokenType::R_ROT: return "operator|>>";
        case TokenType::LSHIFT: return "operator<<";
        case TokenType::L_ROT: return "operator<<<";
        case TokenType::BITWISE_XOR: return "operator$";
        case TokenType::PIPE: return "operator|";
        case TokenType::AMPERSAND: return "operator&";
        case TokenType::WRAP_MINUS: return "operator-%";
        case TokenType::WRAP_PLUS: return "operator+%";
        case TokenType::WRAP_MUL: return "operator*%";
        case TokenType::WRAP_PLUS_EQ: return "operator+%=";
        case TokenType::WRAP_MINUS_EQ: return "operator-%=";
        case TokenType::WRAP_MUL_EQ: return "operator*%=";
        case TokenType::SAT_PLUS: return "operator+|";
        case TokenType::SAT_MINUS: return "operator-|";
        case TokenType::SAT_MUL: return "operator*|";
        case TokenType::SAT_LSH: return "operator<<|";
        case TokenType::SAT_PLUS_EQ: return "operator+|=";
        case TokenType::SAT_MINUS_EQ: return "operator-|=";
        case TokenType::SAT_MUL_EQ: return "operator*|=";
        case TokenType::SAT_LSH_EQ: return "operator<<|=";
        default: return "";
        }
    }
    std::string getUnaryOperatorMethodName(TokenType op) {
        switch (op) {
        case TokenType::QNOT: return "operator!!";
        case TokenType::NOT: return "operator!";
        case TokenType::MINUS: return "operator-";
        case TokenType::INCREMENT: return "operator++";
        case TokenType::DECREMENT: return "operator--";
        case TokenType::BITWISE_NOT: return "operator~";
        case TokenType::WRAP_MINUS: return "operator-%";
        default: return "";
        }
    }

  private:
    void addRuntimeToModule();
    llvm::Function* synthesizeProceed(const std::string& proceedName, llvm::Function* nextTargetFunc, StatementsNode* onReturnBody, FuncDefNode& fn) {
        llvm::FunctionType* fTy = nextTargetFunc->getFunctionType();
        llvm::Function* proceedFunc = llvm::Function::Create(fTy, llvm::Function::InternalLinkage, proceedName, module);
        enterScope();
        llvm::BasicBlock* entryBB = llvm::BasicBlock::Create(context, "entry", proceedFunc);
        llvm::IRBuilderBase::InsertPointGuard guard(*builder);
        builder->SetInsertPoint(entryBB);
        llvm::Function* oldFunction = currentFunction;
        currentFunction = proceedFunc;
        std::vector<llvm::Value*> callArgs;
        unsigned idx = 0;
        auto paramIt = fn.params.begin();
        for (auto& arg : proceedFunc->args()) {
            if (paramIt == fn.params.end()) break;
            auto& param = *paramIt++;
            if (config.debug_symbols && currentSubprogram) {
                llvm::DILocalVariable* debugParam = diBuilder->createParameterVariable(
                    currentSubprogram, param.name.value, idx + 1, getDebugFile(get_pos(&fn).file_id), getLineNoFromPos(get_pos(&fn)),
                    getDebugType(param.type.value), true);
                diBuilder->insertDbgValueIntrinsic(&arg, debugParam, diBuilder->createExpression(),
                                                   llvm::DILocation::get(builder->getContext(), getLineNoFromPos(get_pos(&fn)), 0, currentSubprogram),
                                                   builder->GetInsertBlock());
            }
            arg.setName(param.name.value);
            auto* alloca = createEntryAlloca(arg.getName().str(), arg.getType());
            builder->CreateStore(&arg, alloca);
            locals[param.name.value] = alloca;
            varTypes[param.name.value] = param.type.value;
            callArgs.push_back(&arg);
        }
        llvm::Value* retVal = nullptr;
        if (fTy->getReturnType()->isVoidTy()) {
            builder->CreateCall(nextTargetFunc, callArgs);
        } else {
            retVal = builder->CreateCall(nextTargetFunc, callArgs, "raw_return");
        }
        if (onReturnBody) {
            if (retVal != nullptr) {
                llvm::AllocaInst* retAlloc = createEntryAlloca("returns", retVal->getType());
                builder->CreateStore(retVal, retAlloc);
                locals["returns"] = retAlloc;
                varTypes["returns"] = fn.return_types.empty() ? "void" : fn.return_types[0].value;
            } else {
                llvm::AllocaInst* retAlloc = createEntryAlloca("returns", builder->getPtrTy());
                builder->CreateStore(llvm::ConstantPointerNull::get(builder->getPtrTy()), retAlloc);
                locals["returns"] = retAlloc;
                varTypes["returns"] = "void*";
            }
            for (auto& stmt : onReturnBody->statements) { emitStmt(stmt); }
            if (retVal != nullptr) { retVal = builder->CreateLoad(retVal->getType(), locals["returns"]); }
        }
        if (fTy->getReturnType()->isVoidTy()) {
            builder->CreateRetVoid();
        } else {
            builder->CreateRet(retVal);
        }
        currentFunction = oldFunction;
        exitScope();
        return proceedFunc;
    }
    llvm::Function* emitFuncDef(FuncDefNode& fn);
    llvm::FunctionType* llvmFuncTypeForHelper(const std::vector<Token>& returnTypes, const std::vector<ParamTypeInfo>& params);
    llvm::FunctionType* llvmFuncTypeFor(const std::vector<Token>& retTypes, const std::list<Parameter>& params);
    llvm::FunctionType* llvmFuncTypeFor(const std::vector<Token>& returnTypes, const std::vector<Parameter>& params);
    llvm::Type* llvmTypeFor(std::string qcType);
    std::string lambdaName();
    std::string mangleName(const FuncDefNode& fn);
    std::unordered_map<std::string, llvm::Function*> functions;
    llvm::Function* currentFunction = nullptr;
    llvm::AllocaInst* createEntryAlloca(const std::string& name, llvm::Type* ty);
    llvm::Value* emitExpr(const AnyNode& node);
    [[gnu::noinline]]
    llvm::Value* emitBinOp(BinOpNode* const* bin);
    [[gnu::noinline]]
    llvm::Value* emitVarAssign(VarAssignNode* const* va);
    [[gnu::noinline]]
    llvm::Value* emitVarAccess(VarAccessNode* const* acc);
    [[gnu::noinline]]
    llvm::Value* emitAssignExpr(AssignExprNode* const* asn);
    [[gnu::noinline]]
    llvm::Value* emitUnaryOp(UnaryOpNode* const* unary);
    [[gnu::noinline]]
    llvm::Value* emitMapLit(MapLiteralNode* const* mapLit, std::string type_override = "");
    [[gnu::noinline]]
    llvm::Value* emitArrLit(ArrayLiteralNode* const* arrLit, std::string type_override = "");
    [[gnu::noinline]]
    llvm::Value* emitCall(CallNode* const* callPtr);
    [[gnu::noinline]]
    llvm::Value* emitArrAcc(ArrayAccessNode* arrAcc);
    [[gnu::noinline]]
    llvm::Value* emitPropAcc(PropertyAccessNode* const* propAccess);
    [[gnu::noinline]]
    llvm::Value* emitMthdCall(MethodCallNode* const* methodCall);
    [[gnu::noinline]]
    llvm::Value* emitFieldAssign(FieldAssignNode* const* fieldAssign);
    llvm::Value* extractArrayAsValue(llvm::Value* raw, llvm::Type* ty) {
        if (!ty) return nullptr;
        llvm::AllocaInst* rawAlloc = createEntryAlloca("array_raw", raw->getType());
        builder->CreateStore(raw, rawAlloc);
        llvm::AllocaInst* alloc = createEntryAlloca("array_cpy", ty);
        builder->CreateMemCpyInline(alloc, llvm::MaybeAlign(), rawAlloc, llvm::MaybeAlign(),
                                    llvm::ConstantInt::get(builder->getInt64Ty(), module->getDataLayout().getTypeStoreSize(ty)));
        return builder->CreateLoad(ty, alloc);
    }
    llvm::Value* normalizeValue(llvm::Value* v, AnyNode& expr) {
        if (!v) return nullptr;
        llvm::Type* ty = v->getType();
        std::string unionName;
        if (isEnumType(ty)) { return builder->CreateExtractValue(v, 0, "enum_descriminant"); }
        return v;
    }
    [[gnu::noinline]]
    void emitMultiRet(MultiReturnNode* mret);
    [[gnu::noinline]]
    void emitRet(ReturnNode* ret);
    [[gnu::noinline]]
    void emitMultiVar(MultiVarDeclNode* mv);
    [[gnu::noinline]]
    void emitIf(IfNode* if_node);
    [[gnu::noinline]]
    llvm::Value* emitFor(ForNode* for_node);
    [[gnu::noinline]]
    llvm::Value* emitWhile(WhileNode* while_node);
    [[gnu::noinline]]
    void emitSwitch(SwitchNode* switch_node);
    [[gnu::noinline]]
    void emitQSwitch(QSwitchNode* qsw);
    [[gnu::noinline]]
    void emitQIf(QIfNode* qif_node);
    [[gnu::noinline]]
    void emitArrAssign(ArrayAssignNode* arrAssign);
    [[gnu::noinline]]
    void emitArrDecl(ArrayDeclNode* arrDecl);
    [[gnu::noinline]]
    llvm::Value* emitForeach(ForeachNode* foreach);
    [[gnu::noinline]]
    llvm::Value* emitMatch(MatchNode* match_node);
    [[gnu::noinline]]
    void emitFits(FitsNode* fits);
    void emitStmt(AnyNode node, llvm::Value** stmt_out = nullptr);
};
#endif
#endif

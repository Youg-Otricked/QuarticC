#include "main.h"
#include "filesystem"
#include "nodes.h"
#ifndef __EMSCRIPTEN__
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Plugins/PassPlugin.h>
#endif
#include "compiler.h"
#include "errors.h"
#include "lexer.h"
#include "parser.h"
#include "preproccesser.h"
#include "shared_globals.h"
#include <fstream>
#include <functional>
#include <iostream>
#include <llvm/IR/LegacyPassManager.h>
#include <llvm/IR/Verifier.h>
#include <llvm/IRReader/IRReader.h>
#include <llvm/Linker/Linker.h>
#include <llvm/MC/TargetRegistry.h>
#include <llvm/Support/TargetSelect.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/Support/SourceMgr.h>
#include <llvm/Target/TargetMachine.h>
#include <llvm/Target/TargetOptions.h>
#include <llvm/TargetParser/Host.h>
#ifdef __EMSCRIPTEN__
#include <filesystem>
#include <lld/Common/Driver.h>
static std::string find_in_sysroot(const std::string& root, std::initializer_list<const char*> names) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (!fs::exists(root, ec)) return "";
    for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end; it != end; it.increment(ec)) {
        if (ec) break;
        if (!it->is_regular_file(ec)) continue;
        std::string name = it->path().filename().string();
        for (const char* n : names)
            if (name == n) return it->path().string();
    }
    return "";
}
LLD_HAS_DRIVER(elf)
int link_in_process(const std::vector<std::string>& args_str) {
    std::vector<const char*> args;
    for (const auto& s : args_str) args.push_back(s.c_str());
    lld::Result r = lld::lldMain(args, llvm::outs(), llvm::errs(), {{lld::Gnu, &lld::elf::link}});
    return r.retCode;
}
#endif

namespace run {
static std::string collapse_inline_brackets(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '[') {
            size_t k = out.size();
            char prev = 0;
            while (k > 0) {
                char c = out[k - 1];
                if (!std::isspace((unsigned char)c)) {
                    prev = c;
                    break;
                }
                --k;
            }

            size_t j = i + 1;
            while (j < s.size() && std::isspace((unsigned char)s[j])) j++;

            bool prev_is_value_starter = (prev == '=' || prev == '(' || prev == ',' || prev == '{' || prev == '[');

            if (j < s.size() && s[j] == ']' && prev_is_value_starter) {
                out += "[]";
                i = j;
                continue;
            }
        }

        out += s[i];
    }
    return out;
}
static std::string bst_diagram(const std::string& input) {
    std::string s = collapse_inline_brackets(input);

    struct Node {
        std::string val;
        std::vector<Node> children;
    };

    std::function<Node(const std::string&, size_t&)> parse_node;
    parse_node = [&](const std::string& str, size_t& pos) -> Node {
        Node n;
        std::string token;
        while (pos < str.size()) {
            char c = str[pos++];
            if (c == '(' || c == '[' || c == '{') {
                Node child = parse_node(str, pos);
                n.children.push_back(child);
            } else if (c == ')' || c == ']' || c == '}') {
                break;
            } else if (c == ',') {
                if (!token.empty()) {
                    n.children.push_back(Node{token});
                    token.clear();
                }
            } else {
                token += c;
            }
        }
        if (!token.empty()) n.val = token;
        return n;
    };

    size_t idx = 0;
    Node root = parse_node(s, idx);

    struct ASCIINode {
        std::vector<std::string> lines;
        int width = 0;
        int height = 0;
        int middle = 0;
    };

    std::function<ASCIINode(const Node&)> build;
    build = [&](const Node& n) -> ASCIINode {
        ASCIINode res;
        res.lines.push_back(n.val);
        res.width = n.val.size();
        res.height = 1;
        res.middle = res.width / 2;

        if (n.children.empty()) return res;

        std::vector<ASCIINode> child_nodes;
        int total_width = 0;
        for (const auto& c : n.children) {
            ASCIINode cn = build(c);
            child_nodes.push_back(cn);
            total_width += cn.width;
        }
        total_width += (int)(n.children.size() - 1) * 2;

        res.width = std::max(res.width, total_width);
        res.height = 1;
        std::string connector(res.width, ' ');
        int x = 0;
        for (size_t i = 0; i < child_nodes.size(); i++) {
            int cmid = x + child_nodes[i].middle;
            if (cmid < res.middle)
                connector[cmid] = '/';
            else if (cmid > res.middle)
                connector[cmid] = '\\';
            x += child_nodes[i].width + 2;
        }

        res.lines.push_back(connector);
        res.height++;

        int max_child_height = 0;
        for (auto& c : child_nodes) max_child_height = std::max(max_child_height, (int)c.lines.size());

        for (int i = 0; i < max_child_height; i++) {
            std::string line(res.width, ' ');
            int pos = 0;
            for (size_t j = 0; j < child_nodes.size(); j++) {
                ASCIINode& c = child_nodes[j];
                std::string part = (i < (int)c.lines.size()) ? c.lines[i] : std::string(c.width, ' ');
                for (int k = 0; k < (int)part.size(); k++) line[pos + k] = part[k];
                pos += c.width + 2;
            }
            res.lines.push_back(line);
            res.height++;
        }

        return res;
    };

    ASCIINode diagram = build(root);
    std::ostringstream out;
    for (auto& l : diagram.lines) out << l << "\n";
    return out.str();
}

static std::string indent_ast(const std::string& input) {
    std::string s = collapse_inline_brackets(input);

    std::string out;
    int indent = 0;
    bool new_line = true;

    auto add_indent = [&]() {
        for (int i = 0; i < indent; ++i) out += "    ";
    };

    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];

        if (new_line) {
            add_indent();
            new_line = false;
        }
        if (s[i] == '[' && i + 1 < s.size() && s[i + 1] == ']') {
            out += "[]";
            i++;
            continue;
        } else if (c == '{' || c == '[') {
            out += c;
            out += '\n';
            indent++;
            new_line = true;
        } else if (c == '}' || c == ']') {
            out += '\n';
            indent = std::max(0, indent - 1);
            new_line = true;
            add_indent();
            out += c;
        } else if (c == ',') {
            out += c;
            out += '\n';
            new_line = true;
        } else {
            out += c;
        }
    }

    out += '\n';
    return out;
}
static std::string asciiTreeAST(const std::string& input) {
    std::string s = collapse_inline_brackets(input);

    std::string out;
    std::vector<bool> lastChildStack;
    int indent = 0;
    bool new_line = true;

    for (size_t i = 0; i < s.size(); ++i) {
        if (new_line) {
            while (i < s.size() && std::isspace((unsigned char)s[i])) i++;
            if (i >= s.size()) break;

            for (int j = 0; j < indent; ++j) out += lastChildStack[j] ? "    " : "│   ";

            out += (lastChildStack.empty() || !lastChildStack.back()) ? "├─ " : "└─ ";

            new_line = false;
        }

        if (s[i] == '[' && i + 1 < s.size() && s[i + 1] == ']') {
            out += "[]";
            i++;
            continue;
        }

        char c = s[i];

        if (c == '{' || c == '[') {
            out += '\n';
            indent++;
            lastChildStack.push_back(false);
            new_line = true;
        } else if (c == '}' || c == ']') {
            out += '\n';
            indent = std::max(0, indent - 1);
            if (!lastChildStack.empty()) lastChildStack.pop_back();
            new_line = true;
        } else if (c == ',') {
            out += '\n';
            new_line = true;
        } else {
            out += c;
        }
    }

    out += '\n';
    return out;
}
static std::string removeExtension(const std::string& filename) {
    size_t lastDot = filename.find_last_of('.');
    if (lastDot == std::string::npos) { return filename; }
    return filename.substr(0, lastDot);
}
static void initTargets() {
    LLVMInitializeX86TargetInfo();
    LLVMInitializeX86Target();
    LLVMInitializeX86TargetMC();
    LLVMInitializeX86AsmPrinter();
    LLVMInitializeX86AsmParser();
#if !defined(X86_ONLY) && !defined(__EMSCRIPTEN__)
    LLVMInitializeAArch64TargetInfo();
    LLVMInitializeAArch64Target();
    LLVMInitializeAArch64TargetMC();
    LLVMInitializeAArch64AsmPrinter();
    LLVMInitializeAArch64AsmParser();
    LLVMInitializeARMTargetInfo();
    LLVMInitializeARMTarget();
    LLVMInitializeARMTargetMC();
    LLVMInitializeARMAsmPrinter();
    LLVMInitializeARMAsmParser();
    LLVMInitializeWebAssemblyTargetInfo();
    LLVMInitializeWebAssemblyTarget();
    LLVMInitializeWebAssemblyTargetMC();
    LLVMInitializeWebAssemblyAsmPrinter();
    LLVMInitializeWebAssemblyAsmParser();
#endif
}
static int emitObjectFile(llvm::Module& M, const std::string& outputPath, bool debug, std::string tgt = "") {
    initTargets();
#ifdef __EMSCRIPTEN__
    llvm::Triple triple("x86_64-unknown-linux-musl");
    M.setTargetTriple(triple);
    std::string err;
    const llvm::Target* target = llvm::TargetRegistry::lookupTarget(triple, err);
    if (!target) {
        llvm::errs() << "Target error: " << err << "\n";
        return 1;
    }
    llvm::TargetOptions opt;
    if (debug) opt.DebuggerTuning = llvm::DebuggerKind::GDB;
    auto RM = llvm::Reloc::PIC_;
    llvm::TargetMachine* TM = target->createTargetMachine(triple, "x86-64", "", opt, RM);
    M.setDataLayout(TM->createDataLayout());
    std::error_code EC;
    {
        llvm::raw_fd_ostream dest(outputPath, EC, llvm::sys::fs::OF_None);
        if (EC) {
            llvm::errs() << "Could not open file: " << EC.message() << "\n";
            delete TM;
            return 1;
        }
        llvm::legacy::PassManager PM;
        if (TM->addPassesToEmitFile(PM, dest, nullptr, llvm::CodeGenFileType::ObjectFile)) {
            llvm::errs() << "TargetMachine cannot emit file\n";
            delete TM;
            return 1;
        }
        PM.run(M);
    }
    delete TM;
    return 0;
#else
    llvm::Triple triple(tgt.empty() ? llvm::sys::getDefaultTargetTriple() : tgt);
    M.setTargetTriple(triple);
    std::string err;
    const llvm::Target* target = llvm::TargetRegistry::lookupTarget(triple, err);
    if (!target) {
        llvm::errs() << "Target error: " << err << "\n";
        return 1;
    }
    llvm::TargetOptions opt;
    if (debug) opt.DebuggerTuning = llvm::DebuggerKind::GDB;
    auto RM = llvm::Reloc::PIC_;
    llvm::TargetMachine* TM = target->createTargetMachine(triple, "generic", "", opt, RM);
    M.setDataLayout(TM->createDataLayout());
    std::error_code EC;
    llvm::raw_fd_ostream dest(outputPath, EC, llvm::sys::fs::OF_None);
    if (EC) {
        llvm::errs() << "Could not open file: " << EC.message() << "\n";
        return 1;
    }
    llvm::legacy::PassManager PM;
    if (TM->addPassesToEmitFile(PM, dest, nullptr, llvm::CodeGenFileType::ObjectFile)) {
        llvm::errs() << "TargetMachine cannot emit file\n";
        return 1;
    }
    PM.run(M);
    delete TM;
    return 0;
#endif
}
Mer run(std::string file, std::string text, RunConfig config = {}) {
    include_paths = config.include_dirs;
#ifndef __EMSCRIPTEN__
    if (config.translate_c) {
        TranslateCtx context{.header = file, .args = config.c_args};
        Translator translator(&context);
        translator.fci = config.fci;
        int result = translator.translate_header();
        if (result) {
            std::vector<Diagnostic> diag;
            if (!context.errors.empty()) {
                for (auto& err : context.errors) diag.push_back({new CTError(err->details, err->pos), "Error"});
            }
            return Mer{Aer{nullptr, nullptr}, Ler{std::vector<Token>(), nullptr}, "", diag};
        }
        if (config.output_file == "a.out") {
            std::cout << translator.result_file << '\n';
        } else {
            std::ofstream outfile(config.output_file);
            outfile << translator.result_file;
            outfile.close();
        }
        return Mer{Aer{nullptr, nullptr}, Ler{std::vector<Token>(), nullptr},
                   "Translated " + file + " to " + (config.output_file == "a.out" ? "stdout" : config.output_file) + "."};
    }
#endif
    // Check for inline directives
    auto base_defs = config.definitions;
    aliases = config.aliases;
    dir_aliases = config.dir_aliases;
    const char* home = std::getenv("QC_STDLIB");
    const char* stdlib_dynamic_library = std::getenv("QC_STDLIB_LIBRARY");
    const char* stdlib_static_library = std::getenv("QC_STATIC_STDLIB_LIBRARY");
    const char* stdlib_debug_library = std::getenv("QC_DEBUG_STDLIB_LIBRARY");
    if (!home || !stdlib_dynamic_library) {
        if (!config.quiet_mode) std::cout << "QC_STDLIB/QC_STDLIB_LIBRARY environment variable not set: cannot use standard library.\n";
    } else {
        if (config.stdlib_type == StdlibType::Static && !stdlib_static_library)
            std::cout << "cannot use static standard library: QC_STATIC_STDLIB_LIBRARY not set.\n";
        if (config.stdlib_type == StdlibType::Debug && !stdlib_debug_library)
            std::cout << "cannot use debug standard library: QC_DEBUG_STDLIB_LIBRARY not set.\n";
        dir_aliases["std"] = std::string(home);
    }
    if (text.find("// @no-context") != std::string::npos) { config.use_context = false; }

    if (text.find("// @looser-types") != std::string::npos) { config.looser_types = true; }

    if (text.find("// @print-ast") != std::string::npos) { config.print_ast = true; }

    if (text.find("// @print-tokens") != std::string::npos) { config.print_tokens = true; }

    if (text.find("// @show-time") != std::string::npos) { config.show_time = true; }

    if (text.find("// @quiet") != std::string::npos) { config.quiet_mode = true; }
    if (text.find("// @raw-ast") != std::string::npos) {
        config.raw = true;
        config.print_ast = true;
    }
    if (text.find("// @bst-ast") != std::string::npos) {
        config.bst = true;
        config.print_ast = true;
    }
    loose = config.looser_types;
    std::unordered_map<std::string, std::string> cleaned_files;
    std::unordered_set<std::string> visited;
    std::vector<std::string> queue = {file};
    std::unordered_map<std::string, std::string> raw_file_contents;
    std::unordered_map<std::string, std::unordered_map<std::string, std::vector<std::string>>> file_included_namespaces;
    raw_file_contents[file] = text;
    std::unordered_map<std::string, std::unordered_map<std::string, std::vector<std::string>>> file_namespace_deps;
    std::unordered_map<std::string, std::unordered_set<std::string>> fileAccessibleNamespaces;
    auto start = std::chrono::high_resolution_clock::now();
    try {
        while (!queue.empty()) {
            std::string current_file = queue.back();
            queue.pop_back();
            if (visited.count(current_file)) { continue; }
            visited.insert(current_file);
            std::string current_text;
            if (raw_file_contents.count(current_file)) {
                current_text = raw_file_contents[current_file];
            } else {
                std::ifstream infile(current_file);
                if (!infile.is_open()) {
                    return Mer{
                        Aer{nullptr, nullptr},
                        Ler{std::vector<Token>{}, new InvalidSyntaxError("QC-IX01: Include Error: Could not open " + current_file, Position())}, ""};
                }
                std::stringstream buffer;
                buffer << infile.rdbuf();
                current_text = buffer.str();
            }
            bool saved_no_main = no_main;
            if (config.progress) {
                std::cout << "[PREPROCESSING] " << current_file << '\n';
                std::cout.flush();
            }
            definitions = base_defs;
            definitions["__FILE__"] = "\"" + current_file + "\"";
            auto outputofdeps = preprocess_includes(current_text, current_file, config.c_args, config.fci);
            if (config.progress) {
                std::cout << "[DONE PREPROCESSING] " << current_file << '\n';
                std::cout.flush();
            }
            if (config.debug) { std::cout << "[PREPROCESSING RESULT]: \n" << outputofdeps.clean_source; }
            if (!outputofdeps.errors.empty()) {
                return Mer{Aer{nullptr, nullptr}, Ler{std::vector<Token>{}, nullptr}, "Failed to preprocess.", outputofdeps.errors};
            }
            if (!(current_file == file)) { no_main = saved_no_main; }
            cleaned_files[current_file] = outputofdeps.clean_source;
            fileAccessibleNamespaces[current_file] = outputofdeps.accessible_namespaces;
            file_included_namespaces[current_file] = outputofdeps.included_namespaces;
            file_namespace_deps[current_file] = outputofdeps.namespace_depends;
            for (const std::string& dep_path : outputofdeps.dependency_paths) {
                if (!visited.count(dep_path)) { queue.push_back(dep_path); }
            }
        }
    } catch (std::runtime_error& e) {
        return Mer{Aer{nullptr, nullptr},
                   Ler{std::vector<Token>{}, new InvalidSyntaxError(std::string("QC-IX01: Include Error: ") + e.what(), Position())}, ""};
    }
    if (config.prepro_only) {
        if (config.output_file == "a.out") {
            std::cout << cleaned_files[file] << '\n';
        } else {
            std::ofstream outfile(config.output_file);
            outfile << cleaned_files[file];
            outfile.close();
        }
        return Mer{Aer{nullptr, nullptr}, Ler{std::vector<Token>(), nullptr}, "Preprocessed " + file + " sucessfully."};
    }
    std::unordered_map<std::string, Aer> file_asts;
    std::unordered_map<std::string, std::unordered_map<std::string, UserTypeInfo>> type_registry;
    Ler resp;
    Error* error = nullptr;
    std::function<void(const std::string&)> process_file = [&](const std::string& path) {
        if (file_asts.count(path)) return;
        if (error) return;
        auto& deps = file_included_namespaces[path];
        for (auto const& [dep_path, ns_list] : deps) {
            process_file(dep_path);
            if (error) return;
        }
        std::unordered_map<std::string, UserTypeInfo> visible_types;
        for (auto const& [dep_path, ns_list] : deps) {
            for (auto const& [type_name, info] : type_registry[dep_path])
                for (const std::string& ns : ns_list)
                    if (!ns.empty() && type_name.rfind(ns + "::", 0) == 0) {
                        visible_types[type_name] = info;
                        break;
                    }
        }
        std::unordered_set<std::string> seen;
        for (auto const& [d, _] : deps) seen.insert(d);
        std::function<void(const std::string&)> addTransitive = [&](const std::string& p) {
            for (auto const& [d2, _] : file_included_namespaces[p]) {
                if (!seen.insert(d2).second) continue;
                for (auto const& [type_name, info] : type_registry[d2]) visible_types.emplace(type_name, info);
                addTransitive(d2);
            }
        };
        for (auto const& [d, _] : deps) addTransitive(d);
        Ler file_resp;
        try {
            if (config.progress) {
                std::cout << "[LEXING] " << path << '\n';
                std::cout.flush();
            }
            Lexer lexer(cleaned_files[path], path);
            file_resp = lexer.make_tokens();
            if (config.progress) {
                std::cout << "[DONE LEXING] " << path << '\n';
                std::cout.flush();
            }
            if (file_resp.error) {
                resp = file_resp;
                error = file_resp.error;
                return;
            }
            if (config.dump_tokens && file == path && file_resp.error != nullptr) {
                std::cout << "\n##DUMP##" << '\n'
                          << "ERROR: " << file_resp.error->pos.line << " " << file_resp.error->pos.column << " " << file_resp.error->pos.length << " "
                          << file_resp.error->details << '\n'
                          << "########" << '\n';
                return;
            }
        } catch (IllegalCharError e) {
            if (config.dump_tokens) {
                std::cout << "\n##DUMP##" << '\n'
                          << e.pos.line << " " << e.pos.column << " " << e.pos.length << " " << e.details << '\n'
                          << "########" << '\n';
                return;
            } else {
                throw e;
            }
        }
        if (config.dump_tokens && file == path) {
            std::cout << "\n##DUMP##" << '\n';
            for (const auto& tok : file_resp.Tkns) {
                std::cout << tok.pos.line << " " << tok.pos.column << " " << tok.pos.length << " " << get_token_name(tok.type) << '\n';
            }
            std::cout << "########" << '\n';
            return;
        }
        if (config.progress) {
            std::cout << "[PARSING] " << path << '\n';
            std::cout.flush();
        }
        Parser parser(file_resp.Tkns, visible_types);
        bool saved_no_main = no_main;
        no_main = ((path == file) ? no_main : true);
        Aer ast = parser.parse();
        if (config.progress) {
            std::cout << "[DONE PARSING] " << path << '\n';
            std::cout.flush();
        }
        no_main = saved_no_main;
        type_registry[path] = ast.user_types;
        file_asts[path] = ast;
        if (ast.error) {
            error = ast.error;
            resp = file_resp;
            return;
        }
        if (path == file) { resp = file_resp; }
    };
    try {
        process_file(file);
        if (config.dump_tokens) { return Mer{Aer{nullptr, nullptr}, Ler{std::vector<Token>(), nullptr}, ""}; }
    } catch (InvalidSyntaxError& e) {
        std::cout << '\n' << e.as_string() << '\n';
        return Mer{Aer{nullptr, nullptr}, resp, ""};
    } catch (IllegalCharError& e) {
        std::cout << '\n' << e.as_string() << '\n';
        return Mer{Aer{nullptr, nullptr}, Ler{std::vector<Token>(), nullptr}, ""};
    }
    if (error) return Mer{Aer{nullptr, error}, resp, ""};
    Aer ast = file_asts[file];
    if (config.print_tokens) {
        std::cout << "=== TOKENS ===" << '\n';
        for (const auto& tok : resp.Tkns) { std::cout << "Type: " << get_token_name(tok.type) << " | Value: '" << tok.value << "'" << '\n'; }
        std::cout << "==============" << '\n' << '\n';
    }
    if (ast.error) { return Mer{ast, resp, ""}; }
    if (config.print_ast) {
        std::cout << "=== AST ===" << std::endl;
        for (const auto& [filepath, astd] : file_asts) {
            std::cout << "--- File: " << filepath << " ---" << std::endl;
            if (!astd.statements) {
                std::cout << "  (Empty AST)" << std::endl;
                continue;
            }
            for (const auto& stmt : astd.statements->statements) {
                if (config.raw) {
                    std::cout << indent_ast(printAny(stmt));
                } else if (config.bst) {
                    std::cout << bst_diagram(printAny(stmt));
                } else {
                    std::cout << asciiTreeAST(printAny(stmt));
                }
            }
        }
        std::cout << "===========" << std::endl << std::endl;
    }
    try {
        // compiler
#ifdef ENABLE_LLVM
        if (config.compile_mode) {
            initTargets();
            llvm::LLVMContext* ctx = new llvm::LLVMContext();
            llvm::LLVMContext& context = *ctx;
            auto master_module = new llvm::Module("master_module", context);
            auto* diBuilder = config.debug_symbols ? new llvm::DIBuilder(*master_module) : nullptr;
            auto* dfile = config.debug_symbols ? diBuilder->createFile(file, "") : nullptr;
            auto* compileUnit = config.debug_symbols ? diBuilder->createCompileUnit(llvm::dwarf::DW_LANG_C_plus_plus, dfile, "QuarticC", false, "", 0)
                                                     : nullptr;
            if (config.debug_symbols) debug_files[get_pos(file_asts[file].statements).file_id] = dfile;
#ifdef __EMSCRIPTEN__
            llvm::Triple triple("x86_64-unknown-linux-musl");
            master_module->setTargetTriple(triple);
            std::string target_err;
            const llvm::Target* target = llvm::TargetRegistry::lookupTarget(triple, target_err);
            if (target) {
                llvm::TargetOptions opt;
                auto RM = llvm::Reloc::PIC_;
                llvm::TargetMachine* TM = target->createTargetMachine(triple, "generic", "", opt, RM);
                master_module->setDataLayout(TM->createDataLayout());
                delete TM;
            }
#else
            llvm::Triple triple(config.target.empty() ? llvm::sys::getDefaultTargetTriple() : config.target);
            master_module->setTargetTriple(triple);
            std::string target_err;
            const llvm::Target* target = llvm::TargetRegistry::lookupTarget(triple, target_err);
            if (target) {
                llvm::TargetOptions opt;
                auto RM = llvm::Reloc::PIC_;
                llvm::TargetMachine* TM = target->createTargetMachine(triple, "generic", "", opt, RM);
                master_module->setDataLayout(TM->createDataLayout());
                delete TM;
            }
#endif
            if (config.use_runtime) {
                llvm::StringRef irString(_binary_runtime_ll_start, _binary_runtime_ll_size);
                llvm::SMDiagnostic err;
                llvm::MemoryBufferRef bufRef(irString, "runtime.ll");
                auto modulePtr = llvm::parseIR(bufRef, err, context);
                if (!modulePtr) {
                    err.print("runtime.ll", llvm::errs());
                    throw "Failed to load runtime.ll";
                }
                modulePtr->setTargetTriple(master_module->getTargetTriple());
                modulePtr->setDataLayout(master_module->getDataLayout());
                if (llvm::Linker::linkModules(*master_module, std::move(modulePtr))) { throw "Failed to link runtime module"; }
            }
            std::unordered_map<std::string, std::unordered_map<std::string, FunctionSignature>> db_sigs;
            std::unordered_map<std::string, std::unordered_map<std::string, FuncDefNode*>> db_fDefs;
            std::unordered_map<std::string, std::unordered_map<std::string, std::string>> db_typeStrings;
            std::unordered_map<std::string, std::unordered_map<std::string, int>> db_lengths;
            std::unordered_map<std::string, std::unordered_map<std::string, std::string>> db_vars;
            std::unordered_map<std::string, std::unordered_map<std::string, llvm::FunctionType*>> db_lambdas;
            std::unordered_map<std::string, std::unordered_map<std::string, llvm::GlobalVariable*>> db_globals;
            std::unordered_map<std::string, std::map<std::string, llvm::Function*>> db_specialized;
            std::vector<std::string> sorted_files;
            std::unordered_map<std::string, std::unordered_map<std::string, ConceptProvee>> db_proof;
            std::unordered_set<std::string> sort_visited;
            std::unordered_map<std::string, std::unordered_map<std::string, AnyNode>> db_typeof_types;
            std::function<void(const std::string&)> sort_visit = [&](const std::string& p) {
                if (sort_visited.count(p)) return;
                for (auto const& [dep_p, ns_list] : file_included_namespaces[p]) { sort_visit(dep_p); }
                sort_visited.insert(p);
                sorted_files.push_back(p);
            };
            sort_visit(file);
            std::unordered_map<std::string, std::unordered_set<std::string>> reach;
            for (auto& p : sorted_files)
                for (auto const& [dep, ns] : file_included_namespaces[p]) {
                    reach[p].insert(dep);
                    reach[p].insert(reach[dep].begin(), reach[dep].end());
                }
            std::vector<Diagnostic> diagnostics;
            for (auto& filepath : sorted_files) {
                std::unordered_map<std::string, FunctionSignature> visSigs;
                std::unordered_map<std::string, FuncDefNode*> visFDefs;
                std::unordered_map<std::string, std::string> visTypeStr;
                std::unordered_map<std::string, int> visLen;
                std::unordered_map<std::string, std::string> visVars;
                std::unordered_map<std::string, llvm::GlobalVariable*> visGlobals;
                std::unordered_map<std::string, llvm::FunctionType*> visLamb;
                std::map<std::string, llvm::Function*> visSpec;
                std::unordered_map<std::string, ConceptProvee> visProofCache;
                std::unordered_map<std::string, AnyNode> visTypeofTypes;
                auto& directMap = file_included_namespaces[filepath];
                for (auto const& dep_p : reach[filepath]) {
                    if (!db_sigs.count(dep_p)) continue;
                    auto direct = directMap.find(dep_p);
                    bool isDirect = direct != directMap.end();
                    auto want = [&](const std::string& k) {
                        if (!isDirect) return true;
                        for (auto& ns : direct->second)
                            if (!ns.empty() && k.rfind(ns + "::", 0) == 0) return true;
                        return false;
                    };
                    for (auto const& [k, v] : db_sigs.at(dep_p))
                        if (want(k)) visSigs[k] = v;
                    for (auto const& [k, v] : db_fDefs.at(dep_p))
                        if (want(k)) visFDefs[k] = v;
                    for (auto const& [k, v] : db_typeStrings.at(dep_p))
                        if (want(k)) visTypeStr[k] = v;
                    for (auto const& [k, v] : db_lengths.at(dep_p))
                        if (want(k)) visLen[k] = v;
                    for (auto const& [k, v] : db_vars.at(dep_p))
                        if (want(k)) visVars[k] = v;
                    for (auto const& [k, v] : db_lambdas.at(dep_p))
                        if (want(k)) visLamb[k] = v;
                    for (auto const& [k, v] : db_globals.at(dep_p))
                        if (want(k)) visGlobals[k] = v;
                    for (auto const& [k, v] : db_proof.at(dep_p))
                        if (want(k)) visProofCache[k] = v;
                    for (auto const& [k, v] : db_specialized.at(dep_p)) {
                        bool ok = !isDirect;
                        if (isDirect)
                            for (auto& ns : direct->second)
                                if (k == ns) {
                                    ok = true;
                                    break;
                                }
                        if (ok) visSpec[k] = v;
                    }
                    for (auto const& [k, v] : db_typeof_types.at(dep_p)) {
                        if (want(k)) visTypeofTypes[k] = v;
                    }
                }
                visTypeofTypes.merge(file_asts[filepath].typeofTypes);
                isHeader = std::filesystem::path(filepath).extension() == ".hqc";
                if (config.progress) {
                    std::cout << "[COMPILING] " << filepath << '\n';
                    std::cout.flush();
                }
                auto types = file_asts[filepath].user_types;
                for (const auto& dep : reach[filepath]) types.insert(type_registry[dep].begin(), type_registry[dep].end());
                LLVMCompiler comp(types, master_module, context, diBuilder, compileUnit, filepath == file, visTypeofTypes);
                comp.config = config;
                std::vector<CTError> errs = comp.compile(file_asts[filepath].statements, visSigs, visFDefs, visTypeStr, visLen, visVars, visLamb,
                                                         visSpec, visGlobals, visProofCache);
                if (config.progress) {
                    std::cout << "[DONE COMPILING] " << filepath << '\n';
                    std::cout.flush();
                }
                if (!errs.empty()) {
                    for (auto& err : errs)
                        diagnostics.push_back({new CTError(err.details, err.pos, err.is_warning, err.error_name, err.notes, err.helps, err.insights),
                                               err.is_warning ? "Warning" : "Error"});
                    break;
                }
                db_proof[filepath] = comp.proof_cache;
                db_sigs[filepath] = comp.functionSignatures;
                db_fDefs[filepath] = comp.functionDefs;
                db_typeStrings[filepath] = comp.arrayTypeStringsStack[0];
                db_lengths[filepath] = comp.arrayLengthsStack[0];
                db_vars[filepath] = comp.varTypesStack[0];
                db_lambdas[filepath] = comp.lambdaTypes;
                db_specialized[filepath] = comp.specializedFunctions;
                db_globals[filepath] = comp.globals;
                db_typeof_types[filepath] = file_asts[filepath].typeofTypes;
            }
            for (Diagnostic& diagnostic : diagnostics) {
                if (diagnostic.level != "Warning") { return Mer{ast, resp, "Program exited with code: 1", diagnostics}; }
            }
            std::string base_name = config.output_file.empty() ? "out" : removeExtension(config.output_file);
            size_t last_slash = base_name.find_last_of("/\\");
            std::string dir = (last_slash == std::string::npos) ? "" : base_name.substr(0, last_slash + 1);
            std::string stem = (last_slash == std::string::npos) ? base_name : base_name.substr(last_slash + 1);

            std::string ll_file = config.compile_only ? base_name + ".ll" : dir + "temp_" + stem + ".ll";
            std::string obj_file = config.object_only ? base_name + ".o" : dir + "temp_" + stem + ".o";
            auto end = std::chrono::high_resolution_clock::now();
            bool error_found = false;
            if (!diagnostics.empty() &&
                std::ranges::any_of(diagnostics, [&](const Diagnostic& d) { return d.level != "Warning" && d.level != "Note"; })) {
                error_found = true;
            }
            std::string message = "Program exited with code: 0";
            if (error_found) { message = "Program exited with code: 1"; }
            if (!diagnostics.empty() && error_found) { return Mer{ast, resp, message, diagnostics}; }
            std::error_code EC;
            llvm::raw_fd_ostream out(ll_file, EC, llvm::sys::fs::OF_Text);
            if (EC) {
                llvm::errs() << "Failed to open output: " << EC.message() << "\n";
                message = "Program exited with code: 1";
                return Mer{ast, resp, message, diagnostics};
            }
            if (config.use_runtime) {
                for (llvm::Function& F : master_module->functions()) {
                    if (F.getName().starts_with("qc_") || F.getName().starts_with("__qc_") || F.getName().starts_with("_qc_")) {
                        F.setLinkage(llvm::GlobalValue::InternalLinkage);
                    }
                }
            }
            if (config.debug_symbols) diBuilder->finalize();
#ifndef __EMSCRIPTEN__
            if (config.optimize) {
                if (config.progress) {
                    std::cout << "[OPTIMIZING] " << file << '\n';
                    std::cout.flush();
                }
                llvm::Triple triple(config.target.empty() ? llvm::sys::getDefaultTargetTriple() : config.target);
                std::string target_err;
                const llvm::Target* target = llvm::TargetRegistry::lookupTarget(triple, target_err);
                llvm::TargetMachine* TM = nullptr;
                if (target) {
                    llvm::TargetOptions opt;
                    TM = target->createTargetMachine(triple, "generic", "", opt, llvm::Reloc::PIC_);
                }
                llvm::LoopAnalysisManager LAM;
                llvm::FunctionAnalysisManager FAM;
                llvm::CGSCCAnalysisManager CGAM;
                llvm::ModuleAnalysisManager MAM;
                llvm::PassInstrumentationCallbacks PIC;
                if (config.debug)
                    PIC.registerBeforeNonSkippedPassCallback([](llvm::StringRef PassID, llvm::Any IR) {
                        if (const auto** F = llvm::any_cast<const llvm::Function*>(&IR)) {
                            llvm::errs() << "[" << PassID << "] on: " << (*F)->getName() << "\n";
                        }
                    });

                llvm::PassBuilder PB(TM, llvm::PipelineTuningOptions(), std::nullopt, &PIC);
                if (TM) {
                    FAM.registerPass([&] { return TM->getTargetIRAnalysis(); });
                }
                PB.registerModuleAnalyses(MAM);
                PB.registerCGSCCAnalyses(CGAM);
                PB.registerFunctionAnalyses(FAM);
                PB.registerLoopAnalyses(LAM);
                PB.crossRegisterProxies(LAM, FAM, CGAM, MAM);
                llvm::ModulePassManager MPM;
                auto optimization_level = llvm::OptimizationLevel::O2;
                switch (config.opt_level[1]) {
                case '0': optimization_level = llvm::OptimizationLevel::O0; break;
                case '1': optimization_level = llvm::OptimizationLevel::O1; break;
                case '2': optimization_level = llvm::OptimizationLevel::O2; break;
                case '3': optimization_level = llvm::OptimizationLevel::O3; break;
                case 'z': optimization_level = llvm::OptimizationLevel::O3; break;
                default: optimization_level = llvm::OptimizationLevel::O2; break;
                }
                std::string errStr;
                llvm::raw_string_ostream errStream(errStr);
                if (llvm::verifyModule(*master_module, &errStream)) {
                    llvm::errs() << "LLVM Error: Module verification failed: " << errStr << "\n";
                    message = "Program exited with code: 1";
                    return Mer{ast, resp, message, diagnostics};
                }
                MPM = PB.buildPerModuleDefaultPipeline(optimization_level);
                MPM.run(*master_module, MAM);
                if (config.progress) {
                    std::cout << "[DONE OPTIMIZING] " << file << '\n';
                    std::cout.flush();
                }
                delete TM;
            }
#endif
            master_module->print(out, nullptr);
            if (config.debug) out.flush();
            if (config.compile_only) {
                message += ". Compiled to " + ll_file;
                delete ctx;
                return Mer{ast, resp, message, diagnostics};
            }
            if (config.progress) {
                std::cout << "[EMITTING OBJECT] " << file << '\n';
                std::cout.flush();
            }
            if (config.dynamic) master_module->addModuleFlag(llvm::Module::Error, "PIC Level", 2);
            int llc_result = emitObjectFile(*master_module, obj_file, config.debug, config.target);
            delete ctx;
            if (llc_result != 0) {
                diagnostics.push_back({new CTError("Failed to compile IR to object file", Position(Position::INVALID_FILE_ID, 0, 0, 0))});
                return Mer{ast, resp, message, diagnostics};
            }
            if (config.progress) {
                std::cout << "[DONE EMITTING OBJECT] " << file << '\n';
                std::cout.flush();
            }
            if (config.object_only) {
                std::remove(ll_file.c_str());
                message += ". Compiled to " + obj_file;
                return Mer{ast, resp, message, diagnostics};
            }
            if (config.progress) {
                std::cout << "[LINKING] " << file << '\n';
                std::cout.flush();
            }
            std::string final_exe = config.output_file.empty() ? config.dynamic ? "a.so" : "a.out" : config.output_file;
            int link_result = 0;
#ifdef __EMSCRIPTEN__
            std::string builtins = find_in_sysroot("/sysroot/lib", {"libclang_rt.builtins-x86_64.a", "libclang_rt.builtins.a"});
            std::string crt1 = find_in_sysroot("/sysroot/lib", {"crt1.o"});
            std::string crti = find_in_sysroot("/sysroot/lib", {"crti.o"});
            std::string crtn = find_in_sysroot("/sysroot/lib", {"crtn.o"});
            if (builtins.empty() || crt1.empty() || crti.empty() || crtn.empty()) {
                diagnostics.push_back({new CTError("Sysroot is missing crt files or compiler-rt builtins (is /sysroot mounted?)",
                                                   Position(Position::INVALID_FILE_ID, 0, 0, 0))});
                return Mer{ast, resp, message, diagnostics};
            }
            std::vector<std::string> link_args = {"ld.lld", "-static", "--threads=1", "-o", final_exe, crt1, crti, obj_file};
            for (const auto& p : config.link_o_files) link_args.push_back(p);
            if (uses_std && config.stdlib_type != StdlibType::Disabled && stdlib_static_library) link_args.push_back(stdlib_static_library);
            link_args.push_back("-L/sysroot/lib");
            link_args.push_back("-lc");
            link_args.push_back(builtins);
            link_args.push_back(crtn);
            link_result = link_in_process(link_args);
#else
            std::vector<std::string> link_args = {"clang"};
            if (config.dynamic) {
#ifdef __APPLE__
                link_args.push_back("-dynamiclib");
#else
                link_args.push_back("-shared");
#endif
            }
            link_args.push_back(obj_file);
            for (const auto& path : config.link_o_files) link_args.push_back(path);
            link_args.push_back("-o");
            link_args.push_back(final_exe);
            for (const auto& path : to_link_dir) link_args.push_back("-L" + path);
            for (const auto& lib : to_link) {
                if (lib.ends_with(".a") || lib.ends_with(".so") || lib.ends_with(".dylib")) {
                    link_args.push_back(lib);
                } else {
                    link_args.push_back("-l" + lib);
                }
            }
            for (const auto& path : config.library_search_paths) link_args.push_back("-L" + path);
            for (const auto& lib : config.libraries) {
                if (lib.ends_with(".a") || lib.ends_with(".so") || lib.ends_with(".dylib") || lib.ends_with(".o")) {
                    link_args.push_back(lib);
                } else {
                    link_args.push_back("-l" + lib);
                }
            }
            for (const auto& arg : config.link_with) link_args.push_back(arg);
#ifdef __linux__
            link_args.push_back("-Wl,--as-needed");
#endif
            link_args.push_back("-lm");
            if (uses_std && config.stdlib_type != StdlibType::Disabled) {
                std::string stdlib_path;
                if (config.stdlib_type == StdlibType::Debug && stdlib_debug_library)
                    stdlib_path = stdlib_debug_library;
                else if (config.stdlib_type == StdlibType::Static && stdlib_static_library)
                    stdlib_path = stdlib_static_library;
                else
                    stdlib_path = stdlib_dynamic_library;
                link_args.push_back(stdlib_path);
            }
            if (config.debug) link_args.push_back("-g");
            std::string link_cmd;
            for (const auto& a : link_args) link_cmd += "\"" + a + "\" ";
            link_result = system(link_cmd.c_str());
#endif
            if (link_result != 0) {
                diagnostics.push_back({new CTError("Failed to link object file", Position(Position::INVALID_FILE_ID, 0, 0, 0))});
                return Mer{ast, resp, message, diagnostics};
            }
            std::remove(ll_file.c_str());
            std::remove(obj_file.c_str());
            if (config.progress) {
                std::cout << "[DONE LINKING] " << file << '\n';
                std::cout.flush();
            }
            message += ". Built executable: " + final_exe;
            if (config.quiet_mode) message = "";
            return Mer{ast, resp, message, diagnostics};
        }
#endif
    } catch (const char* err) { std::cout << err << '\n'; } catch (const std::exception& e) {
        std::cout << "std::exception: " << e.what() << '\n';
    } catch (...) { std::cout << "unknown error\n"; }
    return Mer{ast, resp, "", std::vector<Diagnostic>{}};
}
} // namespace run

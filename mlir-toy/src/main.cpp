//
// Created by Sheldon Lobo on 8/10/26.
//

#include "main.h"

#include <getopt.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include <mlir/Dialect/Affine/IR/AffineOps.h>
#include "mlir/Dialect/Affine/Transforms/Passes.h"
#include "mlir/Dialect/Func/Extensions/InlinerExtension.h"
#include <mlir/Dialect/Func/IR/FuncOps.h>
#include <mlir/Dialect/LLVMIR/Transforms/InlinerInterfaceImpl.h>
#include "mlir/IR/DialectRegistry.h"
#include "mlir/IR/MLIRContext.h"
#include "mlir/Pass/PassManager.h"
#include "mlir/Transforms/Passes.h"
#include "llvm/Support/raw_ostream.h"

#include "ast.h"
#include "Dialect.h"
#include "DumpFunctionPass.h"
#include "lexer.h"
#include "MLIRGen.h"
#include "parser.h"
#include "ShapeInferencePass.h"
#include "ToyToAffineLoweringPass.h"
#include "ToyToLLVMLoweringPass.h"

std::unique_ptr<llvm::FunctionPassManager> TheFPM;
std::unique_ptr<llvm::LoopAnalysisManager> TheLAM;
std::unique_ptr<llvm::FunctionAnalysisManager> TheFAM;
std::unique_ptr<llvm::CGSCCAnalysisManager> TheCGAM;
std::unique_ptr<llvm::ModuleAnalysisManager> TheMAM;

std::ifstream inputFile;
static std::filesystem::path fileName;
std::mutex functionDumpMutex;
static bool optimize = false;
bool debug = false;
bool ast_dump = false;
static bool canonicalize = true;
static bool opt_inline = true;
static bool shape_inference = true;
static bool cse = true;
static bool affine_lowering = false;
static bool llvm_lowering = false;

enum {
    OPT_CANONICALIZE = 256,
    OPT_INLINE,
    OPT_SHAPE_INFERENCE,
    OPT_CSE,
    OPT_AFFINE_LOWERING,
    OPT_LLVM_LOWERING,
};
static struct option long_options[] = {
    {"help",            no_argument,        nullptr, 'h'},
    {"optimize",        no_argument,        nullptr, 'O'},
    {"ast-dump",        no_argument,        nullptr, 'a'},
    {"debug",           no_argument,        nullptr, 'd'},
    {"canonicalize",    required_argument,  nullptr, OPT_CANONICALIZE},
    {"inline",          required_argument,  nullptr, OPT_INLINE},
    {"shape-inference", required_argument,  nullptr, OPT_SHAPE_INFERENCE},
    {"cse",             required_argument,  nullptr, OPT_CSE},
    {"affine-lowering", required_argument,  nullptr, OPT_AFFINE_LOWERING},
    {"llvm-lowering",   required_argument,  nullptr, OPT_LLVM_LOWERING},
    {nullptr,           no_argument,        nullptr, 0}
};

static void printUsage(int argc, char *argv[]) {
    std::cerr << "Usage: " << argv[0] << " [-O] [-a] [-d] <file.mt>" << std::endl;
}

static bool parseYesNoOptions(bool& value, const option& option) {
    if (strcasecmp(optarg, "yes") == 0 || strcasecmp(optarg, "y") == 0) {
        value = true;
    } else if (strcasecmp(optarg, "no") == 0 || strcasecmp(optarg, "n") == 0) {
        value = false;
    } else {
        std::cerr << "Invalid value for --" << option.name << ": " << optarg << '\n';
        return false;
    }
    return true;
}

static bool parseOptions(int argc, char* argv[]) {
    int opt;
    int optionIndex = 0;
    while ((opt = getopt_long(argc, argv, "hOad", long_options, &optionIndex)) != -1) {
        switch (opt) {
            case 'h':
                printUsage(argc, argv);
                exit(0);
            case 'O':
                optimize = true;
                break;
            case 'd':
                debug = true;
                break;
            case 'a':
                ast_dump = true;
                break;
            case OPT_CANONICALIZE:
                if (!parseYesNoOptions(canonicalize, long_options[optionIndex]))
                    return false;
                break;
            case OPT_INLINE:
                if (!parseYesNoOptions(opt_inline, long_options[optionIndex]))
                    return false;
                break;
            case OPT_SHAPE_INFERENCE:
                if (!parseYesNoOptions(shape_inference, long_options[optionIndex]))
                    return false;
                break;
            case OPT_CSE:
                if (!parseYesNoOptions(cse, long_options[optionIndex]))
                    return false;
                break;
            case OPT_AFFINE_LOWERING:
                if (!parseYesNoOptions(affine_lowering, long_options[optionIndex]))
                    return false;
                break;
            case OPT_LLVM_LOWERING:
                if (!parseYesNoOptions(llvm_lowering, long_options[optionIndex]))
                    return false;
                break;
            default:
                printUsage(argc, argv);
                return false;
        }
    }

    // Remaining arguments are positional
    if (optind >= argc) {
        std::cerr << "Error: missing input file\n";
        printUsage(argc, argv);
        return false;
    }

    fileName = argv[optind];

    // Enforce exactly one positional argument
    if (optind + 1 < argc) {
        std::cerr << "Error: too many input files\n";
        printUsage(argc, argv);
        return false;
    }

    // Strict naming of input file
    if (fileName.extension() != ".mt") {
        std::cerr << "File must be .mt\n";
        printUsage(argc, argv);
        return false;
    }

    // Lowering to the LLVM dialect requires lowering to Affine
    if (llvm_lowering)
        affine_lowering = true;

    return true;
}

static int dumpMLIR(const std::string& namePrefix, std::vector<std::unique_ptr<FunctionAST>> &functions) {
    const std::string outputFile = namePrefix + ".mlir";
    std::cerr << "Writing module to: " << outputFile << std::endl;

    // Register dialect extensions (e.g. the func dialect's inliner interface before creating the context so they're
    // attached when dialects load.
    mlir::DialectRegistry registry;
    mlir::func::registerInlinerExtension(registry);
    mlir::LLVM::registerInlinerInterface(registry);

    mlir::MLIRContext context(registry);
    // Load our Dialect in this MLIR Context.
    context.getOrLoadDialect<mlir::toy::ToyDialect>();

    mlir::ModuleOp module = MLIRGenImpl(context).mlirGen(functions);
    if (!module)
        return 1;

    mlir::PassManager pm(module->getName());
    // Apply any generic pass manager command line options and run the pipeline.
    // if (mlir::failed(mlir::applyPassManagerCLOptions(pm)))
    // return 4;

    if (debug)
        pm.addPass(std::make_unique<DumpFunctionPass>("Before any pass"));

    if (optimize) {
        // Inline into main when it exists. Without a main function, the
        // inliner can remove otherwise unreferenced private functions.
        bool hasMain = false;
        for (const auto &function : functions) {
            if (function->getProto()->getName() == "main") {
                hasMain = true;
                break;
            }
        }
        if (opt_inline && hasMain) {
            pm.addPass(mlir::createInlinerPass());
            if (debug)
                pm.addPass(std::make_unique<DumpFunctionPass>("After Inlining"));
        }
    }

    // Add the tensor shape inference pass
    if (shape_inference) {
        pm.addNestedPass<mlir::toy::FuncOp>(std::make_unique<ShapeInferencePass>());
        if (debug)
            pm.addPass(std::make_unique<DumpFunctionPass>("After ShapeInferencePass"));
    }

    if (optimize) {
        // Add a run of the canonicalizer to optimize the mlir module.
        if (canonicalize) {
            pm.addNestedPass<mlir::toy::FuncOp>(mlir::createCanonicalizerPass());
            if (debug)
                pm.addPass(std::make_unique<DumpFunctionPass>("After Canonicalization"));
        }

        // Add a run of CSE
        if (cse) {
            pm.addNestedPass<mlir::toy::FuncOp>(mlir::createCSEPass());
            if (debug)
                pm.addPass(std::make_unique<DumpFunctionPass>("After CSE"));
        }
    }

    // Affine lowering
    if (affine_lowering) {
        pm.addPass(std::make_unique<ToyToAffineLoweringPass>());
        if (debug)
            pm.addPass(std::make_unique<DumpFunctionPass>("After Affine Lowering"));
    }

    if (optimize) {
        // Canonicalizer for mlir::func dialect
        if (canonicalize) {
            pm.addNestedPass<mlir::func::FuncOp>(mlir::createCanonicalizerPass());
            if (debug)
                pm.addPass(std::make_unique<DumpFunctionPass>("After `mlir::func` Canonicalization"));
        }
        // Add a run of mlir::func CSE
        if (cse) {
            pm.addNestedPass<mlir::func::FuncOp>(mlir::createCSEPass());
            if (debug)
                pm.addPass(std::make_unique<DumpFunctionPass>("After `mlir::func` CSE"));
        }
        pm.addNestedPass<mlir::func::FuncOp>(mlir::affine::createLoopFusionPass());
        if (debug)
            pm.addPass(std::make_unique<DumpFunctionPass>("After Affine Loop Fusion"));
        pm.addNestedPass<mlir::func::FuncOp>(mlir::affine::createAffineScalarReplacementPass());
        if (debug)
            pm.addPass(std::make_unique<DumpFunctionPass>("After Affine Scalar Replacement"));
    }

    // LLVM Dialect lowering
    if (llvm_lowering) {
        pm.addPass(std::make_unique<ToyToLLVMLoweringPass>());
        if (debug)
            pm.addPass(std::make_unique<DumpFunctionPass>("After LLVM Lowering"));
    }

    if (mlir::failed(pm.run(module)))
        return 4;

    std::error_code error;
    llvm::raw_fd_ostream output(outputFile, error);
    if (error) {
        std::cerr << "Failed to open output file " << outputFile << ": "
                  << error.message() << std::endl;
        return 1;
    }

    module->print(output);
    output << '\n';
    return 0;
}

int main(int argc, char *argv[]) {
    if (!parseOptions(argc, argv)) {
        return 1;
    }
    inputFile = std::ifstream(fileName);
    if (!inputFile) {
        std::cerr << "Failed to open file: " << argv[1] << std::endl;
        return 1;
    }

    llvm::dbgs().enable_colors(true);

    getNextToken();
    bool done = false;
    std::vector<std::unique_ptr<FunctionAST>> functions;
    while (!done) {
        switch (CurToken) {
            case tok_eof:
                done = true;
                break;
            case ';': // ignore top-level semicolons.
                getNextToken();
                break;
            case tok_def:
                functions.push_back(HandleDefinition());
                break;
            case tok_extern:
                HandleExtern();
                break;
            default:
                std::cerr << "Unhandled top-level token: " << CurToken << std::endl;
                return 1;
        }
    }

    return dumpMLIR(fileName.stem(), functions);
}

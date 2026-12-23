//
// Created by Sheldon Lobo on 12/4/26.
//

#include "ToyToAffineLoweringPass.h"

#include <mlir/Conversion/Passes.h>
#include <mlir/Dialect/Affine/IR/AffineOps.h>
#include <mlir/Dialect/Arith/IR/Arith.h>
#include <mlir/Dialect/Func/IR/FuncOps.h>
#include <mlir/Dialect/MemRef/IR/MemRef.h>
#include <mlir/Transforms/DialectConversion.h>

#include "main.h"

/// Insert an allocation and deallocation for the given MemRefType.
static mlir::Value insertAllocAndDealloc(mlir::MemRefType type, mlir::Location loc,
                                         mlir::PatternRewriter &rewriter) {
    auto alloc = mlir::memref::AllocOp::create(rewriter, loc, type);

    // Allocate at the beginning of the block.
    auto *parentBlock = alloc->getBlock();
    alloc->moveBefore(&parentBlock->front());

    // Deallocate at the end of the block (fine since toy functions have no control flow).
    auto dealloc = mlir::memref::DeallocOp::create(rewriter, loc, alloc);
    dealloc->moveBefore(&parentBlock->back());
    return alloc;
}

static void lowerOpToLoops(mlir::Operation *op, mlir::PatternRewriter &rewriter,
    llvm::function_ref<mlir::Value(mlir::OpBuilder &rewriter, mlir::ValueRange loopIvs)> processIteration) {

    auto tensorType = llvm::cast<mlir::RankedTensorType>(*op->result_type_begin());
    auto loc = op->getLoc();

    // Allocate a buffer for the result of this operation.
    auto memRefType = mlir::MemRefType::get(tensorType.getShape(), tensorType.getElementType());
    auto alloc = insertAllocAndDealloc(memRefType, loc, rewriter);

    // Build one affine loop per dimension of the shape.
    llvm::SmallVector<int64_t, 4> lowerBounds(tensorType.getRank(), /*Value=*/0);
    llvm::SmallVector<int64_t, 4> steps(tensorType.getRank(), /*Value=*/1);
    mlir::affine::buildAffineLoopNest(
        rewriter, loc, lowerBounds, tensorType.getShape(), steps,
        [&](mlir::OpBuilder &nestedBuilder, mlir::Location loc, mlir::ValueRange ivs) {
            mlir::Value valueToStore = processIteration(nestedBuilder, ivs);
            mlir::affine::AffineStoreOp::create(nestedBuilder, loc, valueToStore, alloc, ivs);
        });

    // Replace this operation with the generated alloc.
    rewriter.replaceOp(op, alloc);
}

/// Lower the `toy.constant` operation to an affine loop nest.
struct ConstantOpLowering : public mlir::OpConversionPattern<mlir::toy::ConstantOp> {
    using mlir::OpConversionPattern<mlir::toy::ConstantOp>::OpConversionPattern;

    llvm::LogicalResult matchAndRewrite(mlir::toy::ConstantOp op, OpAdaptor adaptor,
                                        mlir::ConversionPatternRewriter &rewriter) const final {
        mlir::DenseElementsAttr constantValue = op.getValue();
        mlir::Location loc = op.getLoc();

        // When lowering the constant operation, we allocate and assign the constant values to a corresponding memref
        // allocation.
        auto tensorType = llvm::cast<mlir::RankedTensorType>(op.getType());
        auto memRefType = mlir::MemRefType::get(tensorType.getShape(), tensorType.getElementType());
        auto alloc = insertAllocAndDealloc(memRefType, loc, rewriter);

        // We will be generating constant indices up-to the largest dimension. Create these constants up-front to
        // avoid large amounts of redundant operations.
        auto valueShape = memRefType.getShape();
        llvm::SmallVector<mlir::Value, 8> constantIndices;

        if (!valueShape.empty()) {
            for (auto i : llvm::seq<int64_t>(0, *llvm::max_element(valueShape))) {
                constantIndices.push_back(mlir::arith::ConstantIndexOp::create(rewriter, loc, i));
                // llvm::errs() << "constandIndices add: " << constantIndices.back() << "\n";
            }
        } else {
            // This is the case of a tensor of rank 0.
            constantIndices.push_back(mlir::arith::ConstantIndexOp::create(rewriter, loc, 0));
        }

        // The constant operation represents a multi-dimensional constant, so we will need to generate a store for each
        // of the elements. The following functor recursively walks the dimensions of the constant shape, generating a
        // store when the recursion hits the base case.
        llvm::SmallVector<mlir::Value, 2> indices;
        auto valueIt = constantValue.value_begin<mlir::FloatAttr>();
        std::function<void(uint64_t)> storeElements = [&](uint64_t dimension) {
            // llvm::errs() << "called with: " << dimension << "\n";

            // The last dimension is the base case of the recursion, at this point store the element at the given index.
            if (dimension == valueShape.size()) {
                mlir::Value storeValue = mlir::arith::ConstantOp::create(rewriter, loc, *valueIt++);
                mlir::affine::AffineStoreOp::create(rewriter, loc, storeValue, alloc,
                    llvm::ArrayRef(indices));
                return;
            }

            // Otherwise, iterate over the current dimension and add the indices to the list.
            for (uint64_t i = 0, e = valueShape[dimension]; i != e; ++i) {
                indices.push_back(constantIndices[i]);
                storeElements(dimension + 1);
                indices.pop_back();
            }
        };

        // Start the element storing recursion from the first dimension.
        storeElements(/*dimension=*/0);

        // Replace this operation with the generated alloc.
        rewriter.replaceOp(op, alloc);

        if (debug) {
            llvm::dbgs().changeColor(llvm::raw_ostream::BRIGHT_MAGENTA);
            llvm::dbgs() << "  [ConstantOpLowering]";
            llvm::dbgs().resetColor();
            llvm::dbgs() << " replaceOp: " << alloc << "\n";
        }

        return llvm::success();
    }
};

/// Lower the `toy.transpose` operation to an affine loop nest.
struct TransposeOpLowering : public mlir::OpConversionPattern<mlir::toy::TransposeOp> {
    using mlir::OpConversionPattern<mlir::toy::TransposeOp>::OpConversionPattern;

    llvm::LogicalResult matchAndRewrite(mlir::toy::TransposeOp op, OpAdaptor adaptor,
                                        mlir::ConversionPatternRewriter &rewriter) const final {
        auto loc = op->getLoc();
        mlir::Operation* created = nullptr;
        lowerOpToLoops(op, rewriter,
            [&](mlir::OpBuilder &builder, mlir::ValueRange loopIvs) {
            mlir::Value input = adaptor.getInput();

            // Transpose the elements by generating a load from the reverse indices.
            llvm::SmallVector<mlir::Value, 2> reverseIvs(llvm::reverse(loopIvs));
            auto affineLoadOp = mlir::affine::AffineLoadOp::create(builder, loc, input, reverseIvs);
            created = affineLoadOp;
            return affineLoadOp;
        });

        if (debug) {
            llvm::dbgs().changeColor(llvm::raw_ostream::BRIGHT_GREEN);
            llvm::dbgs() << "  [TransposeOpLowering]";
            llvm::dbgs().resetColor();
            llvm::dbgs() << " op in affine loop: " << *created << "\n";
        }

        return llvm::success();
    }
};

/// Lower binary ops (`toy.mul` & `toy.add`) operations to an affine loop nest.
template <typename ToyBinaryOp, typename ArithBinaryOp>
struct BinaryOpLowering : public mlir::OpConversionPattern<ToyBinaryOp> {
    using mlir::OpConversionPattern<ToyBinaryOp>::OpConversionPattern;
    using OpAdaptor = typename mlir::OpConversionPattern<ToyBinaryOp>::OpAdaptor;

    llvm::LogicalResult matchAndRewrite(ToyBinaryOp op, OpAdaptor adaptor,
                                        mlir::ConversionPatternRewriter &rewriter) const final {
        auto loc = op->getLoc();
        mlir::Operation* created = nullptr;
        lowerOpToLoops(op, rewriter,
            [&](mlir::OpBuilder &builder, mlir::ValueRange loopIvs) {
            mlir::Value lhs = adaptor.getLhs();
            mlir::Value rhs = adaptor.getRhs();

            // Perform the binary op on  the elements by generating loads for the lhs & rhs
            auto lhsLoad = mlir::affine::AffineLoadOp::create(builder, loc, lhs, loopIvs);
            auto rhsLoad = mlir::affine::AffineLoadOp::create(builder, loc, rhs, loopIvs);
            auto binaryOp = ArithBinaryOp::create(builder, loc, lhsLoad, rhsLoad);
            created = binaryOp;
            return binaryOp;
        });

        if (debug) {
            llvm::dbgs().changeColor(llvm::raw_ostream::BRIGHT_CYAN);
            llvm::dbgs() << "  [BinaryOpLowering]";
            llvm::dbgs().resetColor();
            llvm::dbgs() << " op in affine loop: " << *created << "\n";
        }

        return llvm::success();
    }
};
using MulOpLowering = BinaryOpLowering<mlir::toy::MulOp, mlir::arith::MulFOp>;
using AddOpLowering = BinaryOpLowering<mlir::toy::AddOp, mlir::arith::AddFOp>;

/// Lower the `toy.func` operation to a `func.func`
struct FuncOpLowering : public mlir::OpConversionPattern<mlir::toy::FuncOp> {
    using OpConversionPattern<mlir::toy::FuncOp>::OpConversionPattern;

    llvm::LogicalResult matchAndRewrite(mlir::toy::FuncOp op, OpAdaptor adaptor,
                                        mlir::ConversionPatternRewriter &rewriter) const final {
        // We only lower the main function as we expect that all other functions have been inlined.
        if (op.getName() != "main")
            return llvm::failure();

        // Verify that the given main has no inputs and results.
        if (op.getNumArguments() || op.getFunctionType().getNumResults()) {
            return rewriter.notifyMatchFailure(op, [](mlir::Diagnostic &diag) {
              diag << "expected 'main' to have 0 inputs and 0 results";
            });
        }

        // Create a new non-toy function, with the same region.
        auto func = mlir::func::FuncOp::create(rewriter, op.getLoc(), op.getName(),
                                               op.getFunctionType());
        rewriter.inlineRegionBefore(op.getRegion(), func.getBody(), func.end());
        rewriter.eraseOp(op);

        if (debug) {
            llvm::dbgs().changeColor(llvm::raw_ostream::BRIGHT_YELLOW);
            llvm::dbgs() << "  [FuncOpLowering]";
            llvm::dbgs().resetColor();
            llvm::dbgs() << " create & eraseOp: ";
            llvm::dbgs() << mlir::OpWithFlags(func, mlir::OpPrintingFlags().skipRegions());
            llvm::dbgs() << "\n";
        }

        return llvm::success();
    }
};

/// Lower the `toy.return` operation to a `func.return`
struct ReturnOpLowering : public mlir::OpConversionPattern<mlir::toy::ReturnOp> {
    using OpConversionPattern<mlir::toy::ReturnOp>::OpConversionPattern;

    llvm::LogicalResult matchAndRewrite(mlir::toy::ReturnOp op, OpAdaptor adaptor,
                                        mlir::ConversionPatternRewriter &rewriter) const final {
        // During this lowering, we expect that all function calls have been inlined.
        if (op.hasOperand())
            return llvm::failure();

        // We lower "toy.return" directly to "func.return".
        auto newReturn = rewriter.replaceOpWithNewOp<mlir::func::ReturnOp>(op);

        if (debug) {
            llvm::errs().changeColor(llvm::raw_ostream::BRIGHT_GREEN);
            llvm::errs() << "  [ReturnOpLowering]";
            llvm::errs().resetColor();
            llvm::errs() << " replaceOpWithNewOp: " << *newReturn << "\n";
        }

        return llvm::success();
    }
};

/// Lower the `toy.print` operation tensor operand to a memref operand
struct PrintOpLowering : public mlir::OpConversionPattern<mlir::toy::PrintOp> {
    using OpConversionPattern<mlir::toy::PrintOp>::OpConversionPattern;

    llvm::LogicalResult matchAndRewrite(mlir::toy::PrintOp op, OpAdaptor adaptor,
                                        mlir::ConversionPatternRewriter &rewriter) const final {

        // We don't lower "toy.print" in this pass, but we need to update its tensor operand.
        rewriter.modifyOpInPlace(op, [&] {
            op->setOperands(adaptor.getOperands());
        });

        if (debug) {
            llvm::errs().changeColor(llvm::raw_ostream::BRIGHT_BLUE);
            llvm::errs() << "  [PrintOpLowering]";
            llvm::errs().resetColor();
            llvm::errs() << " modifyOpInPlace: " << *op << "\n";
        }

        return llvm::success();
    }
};

void ToyToAffineLoweringPass::runOnOperation() {
    if (debug) {
        llvm::errs().changeColor(llvm::raw_ostream::BRIGHT_RED);
        llvm::errs() << "[ToyToAffineLoweringPass]\n";
        llvm::errs().resetColor();
    }

    // Define the conversion target
    mlir::ConversionTarget target(getContext());

    // Define the specific operations or dialects that are legal targets
    target.addLegalDialect<mlir::affine::AffineDialect>();
    target.addLegalDialect<mlir::arith::ArithDialect>();
    target.addLegalDialect<mlir::func::FuncDialect>();
    target.addLegalDialect<mlir::memref::MemRefDialect>();

    // DefineToy dialect as illegal to fail conversion if any operation is not converted
    target.addIllegalDialect<mlir::toy::ToyDialect>();

    // Not lowering PrintOp but updating its operands
    target.addDynamicallyLegalOp<mlir::toy::PrintOp>([](mlir::toy::PrintOp op) {
        return llvm::none_of(op->getOperandTypes(), llvm::IsaPred<mlir::TensorType>);
    });

    // Toy Op lowering pattern set
    mlir::RewritePatternSet patterns(&getContext());
    patterns.add<TransposeOpLowering>(&getContext());
    patterns.add<FuncOpLowering>(&getContext());
    patterns.add<ReturnOpLowering>(&getContext());
    patterns.add<ConstantOpLowering>(&getContext());
    patterns.add<PrintOpLowering>(&getContext());
    patterns.add<MulOpLowering>(&getContext());
    patterns.add<AddOpLowering>(&getContext());

    // Apply the patterns
    if (mlir::failed(mlir::applyPartialConversion(getOperation(), target, std::move(patterns))))
        signalPassFailure();
}

void ToyToAffineLoweringPass::getDependentDialects(mlir::DialectRegistry& registry) const {
    registry.insert<mlir::affine::AffineDialect>();
    registry.insert<mlir::arith::ArithDialect>();
    registry.insert<mlir::func::FuncDialect>();
    registry.insert<mlir::memref::MemRefDialect>();
}

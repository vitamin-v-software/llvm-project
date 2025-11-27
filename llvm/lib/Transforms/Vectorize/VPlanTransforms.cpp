//===-- VPlanTransforms.cpp - Utility VPlan to VPlan transforms -----------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// This file implements a set of utility VPlan to VPlan transformations.
///
//===----------------------------------------------------------------------===//

#include "VPlanTransforms.h"
#include "VPRecipeBuilder.h"
#include "VPlanAnalysis.h"
#include "VPlanCFG.h"
#include "VPlanDominatorTree.h"
#include "VPlanPatternMatch.h"
#include "llvm/ADT/PostOrderIterator.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/SetVector.h"
#include "llvm/ADT/Statistic.h"
#include "llvm/Analysis/IVDescriptors.h"
#include "llvm/Analysis/ValueTracking.h"
#include "llvm/Analysis/VectorUtils.h"
#include "llvm/IR/Intrinsics.h"
#include "llvm/IR/PatternMatch.h"

#define DEBUG_TYPE "loop-vectorize"

using namespace llvm;

STATISTIC(UniformBranchesPreserved, "Number of uniform branches preserved.");

static cl::opt<bool> PreserveUniformBranching(
    "preserve-uniform-branching", cl::init(true), cl::Hidden,
    cl::desc(
        "Preserve uniform branches during vectorization (VPlan native only)."));

void VPlanTransforms::VPInstructionsToVPRecipes(
    VPlanPtr &Plan,
    function_ref<const InductionDescriptor *(PHINode *)>
        GetIntOrFpInductionDescriptor,
    ScalarEvolution &SE, const TargetLibraryInfo &TLI) {

  ReversePostOrderTraversal<VPBlockDeepTraversalWrapper<VPBlockBase *>> RPOT(
      Plan->getVectorLoopRegion());
  for (VPBasicBlock *VPBB : VPBlockUtils::blocksOnly<VPBasicBlock>(RPOT)) {
    // Skip blocks outside region
    if (!VPBB->getParent())
      break;
    VPRecipeBase *Term = VPBB->getTerminator();
    auto EndIter = Term ? Term->getIterator() : VPBB->end();
    // Introduce each ingredient into VPlan.
    for (VPRecipeBase &Ingredient :
         make_early_inc_range(make_range(VPBB->begin(), EndIter))) {

      VPValue *VPV = Ingredient.getVPSingleValue();
      Instruction *Inst = cast<Instruction>(VPV->getUnderlyingValue());

      VPRecipeBase *NewRecipe = nullptr;
      if (auto *VPPhi = dyn_cast<VPWidenPHIRecipe>(&Ingredient)) {
        auto *Phi = cast<PHINode>(VPPhi->getUnderlyingValue());
        const auto *II = GetIntOrFpInductionDescriptor(Phi);
        if (!II)
          continue;

        VPValue *Start = Plan->getOrAddLiveIn(II->getStartValue());
        VPValue *Step =
            vputils::getOrCreateVPValueForSCEVExpr(*Plan, II->getStep(), SE);
        NewRecipe = new VPWidenIntOrFpInductionRecipe(Phi, Start, Step, *II,
                                                      /* EVLRecipe */ nullptr);
      } else {
        assert(isa<VPInstruction>(&Ingredient) &&
               "only VPInstructions expected here");
        assert(!isa<PHINode>(Inst) && "phis should be handled above");
        // Create VPWidenMemoryRecipe for loads and stores.
        if (LoadInst *Load = dyn_cast<LoadInst>(Inst)) {
          NewRecipe = new VPWidenLoadRecipe(
              *Load, Ingredient.getOperand(0), nullptr /*Mask*/,
              false /*Consecutive*/, false /*Reverse*/,
              Ingredient.getDebugLoc());
        } else if (StoreInst *Store = dyn_cast<StoreInst>(Inst)) {
          NewRecipe = new VPWidenStoreRecipe(
              *Store, Ingredient.getOperand(1), Ingredient.getOperand(0),
              nullptr /*Mask*/, false /*Consecutive*/, false /*Reverse*/,
              Ingredient.getDebugLoc());
        } else if (GetElementPtrInst *GEP = dyn_cast<GetElementPtrInst>(Inst)) {
          NewRecipe = new VPWidenGEPRecipe(GEP, Ingredient.operands());
        } else if (CallInst *CI = dyn_cast<CallInst>(Inst)) {
          NewRecipe = new VPWidenCallRecipe(
              CI, Ingredient.operands(), getVectorIntrinsicIDForCall(CI, &TLI),
              CI->getDebugLoc());
        } else if (SelectInst *SI = dyn_cast<SelectInst>(Inst)) {
          NewRecipe = new VPWidenSelectRecipe(*SI, Ingredient.operands());
        } else if (auto *CI = dyn_cast<CastInst>(Inst)) {
          NewRecipe = new VPWidenCastRecipe(
              CI->getOpcode(), Ingredient.getOperand(0), CI->getType(), *CI);
        } else {
          NewRecipe = new VPWidenRecipe(*Inst, Ingredient.operands());
        }
      }

      NewRecipe->insertBefore(&Ingredient);
      if (NewRecipe->getNumDefinedValues() == 1)
        VPV->replaceAllUsesWith(NewRecipe->getVPSingleValue());
      else
        assert(NewRecipe->getNumDefinedValues() == 0 &&
               "Only recpies with zero or one defined values expected");
      Ingredient.eraseFromParent();
    }
  }
}

// Code taken from D159288 (https://reviews.llvm.org/D159288).
// Knowing that all recipes in ScalarUse have at least one user that only uses
// the first lane, find recipes that are widening but that can be replaced to
// only calculate the scalar value of the first lane.
static void
collectScalarizableRecipes(SetVector<VPRecipeBase *> &ScalarUse,
                           SetVector<VPRecipeBase *> &Scalarizeable) {
  // Return true if the value V is only used by recipes that only require
  // the first lane or by a VPWidenPHIRecipe, and false otherwise.
  auto CheckUses =
      [&](VPValue *V,
          SmallSetVector<VPWidenPHIRecipe *, 2> &NonScalarPHIUses) -> bool {
    for (VPUser *U : V->users()) {
      if (U->onlyFirstLaneUsed(V))
        continue;

      if (auto *R = dyn_cast<VPRecipeBase>(U); R && Scalarizeable.contains(R))
        continue;

      if (auto *Phi = dyn_cast<VPWidenPHIRecipe>(U)) {
        NonScalarPHIUses.insert(Phi);
        continue;
      }

      return false;
    }
    return true;
  };

  // If the Phi has a single non-scalar user that is a VPWidenPHIRecipe,
  // return that Phi. Otherwise, return nullptr.
  auto GetOnlyNonScalarUseOfPhi =
      [&](VPWidenPHIRecipe *Phi) -> VPWidenRecipe * {
    VPWidenRecipe *SingleNonScalarUse = nullptr;
    for (VPUser *U : Phi->users()) {
      if (U->onlyFirstLaneUsed(Phi) ||
          (isa<VPRecipeBase>(U) &&
           Scalarizeable.contains(cast<VPRecipeBase>(U))))
        continue;

      if (SingleNonScalarUse || !isa<VPWidenRecipe>(U))
        return nullptr;

      SingleNonScalarUse = cast<VPWidenRecipe>(U);
    }
    return SingleNonScalarUse;
  };

  SmallSetVector<VPWidenPHIRecipe *, 2> NonScalarPHIUses;

  // Start the worklist with all recipes that have at least one scalar use.
  SetVector<VPRecipeBase *> Worklist(ScalarUse);
  while (!Worklist.empty()) {
    VPRecipeBase *R = Worklist.pop_back_val();
    VPValue *V = R->getVPSingleValue();
    if (!V || Scalarizeable.contains(R) ||
        !(isa<VPWidenRecipe>(R) || isa<VPWidenSelectRecipe>(R) ||
          isa<VPWidenGEPRecipe>(R) || isa<VPWidenCastRecipe>(R) ||
          isa<VPWidenPHIRecipe>(R)))
      continue;

    LLVM_DEBUG(dbgs() << "LV: Poped worklist item: "; V->dump());

    // Phi-nodes can create def-use chain cycles, so we look exactly one
    // instruction ahead to know if its only non-scalar use could be scalarized
    // if the PHI itself is scalar. This allows scalarization of inner-loop
    // induction variables.
    if (auto *Phi = dyn_cast<VPWidenPHIRecipe>(R)) {
      VPWidenRecipe *User = GetOnlyNonScalarUseOfPhi(Phi);
      if (User && is_contained(User->users(), Phi) &&
          all_of(User->users(), [&](VPUser *U) -> bool {
            return U == Phi || U->onlyFirstLaneUsed(User) ||
                   (isa<VPRecipeBase>(U) &&
                    Scalarizeable.contains(cast<VPRecipeBase>(U)));
          })) {

        // The PHI can be scalarized!
        LLVM_DEBUG(dbgs() << "LV: Scalarize: "; V->dump());
        Scalarizeable.insert(Phi);
        for (VPValue *Op : R->operands())
          if (auto *OpR = Op->getDefiningRecipe())
            Worklist.insert(OpR);
      }
    }

    NonScalarPHIUses.clear();
    if (!CheckUses(V, NonScalarPHIUses))
      continue;

    // If absolutely all uses are scalar, add the recipe to the set of
    // scalarizeable recipes and add everything it uses itself to the
    // worklist (if that is a recipe that is not already in the set).
    if (NonScalarPHIUses.empty()) {
      LLVM_DEBUG(dbgs() << "LV: Scalarize: "; V->dump());
      Scalarizeable.insert(R);
      for (VPValue *Op : R->operands())
        if (auto *OpR = Op->getDefiningRecipe())
          Worklist.insert(OpR);
      continue;
    }

    for (VPWidenPHIRecipe *UsingPhi : NonScalarPHIUses) {
      // Add all users of the PHI to the worklist, except the current recipe.
      for (VPUser *U : UsingPhi->users())
        if (auto *UR = dyn_cast<VPRecipeBase>(U); UR && UR != R)
          Worklist.insert(UR);

      // Now add the PHI itself to the worklist.
      Worklist.insert(UsingPhi);
    }
  }
}

// Code taken from D159288 (https://reviews.llvm.org/D159288).
enum class MemAccessKind { Unknown, Uniform, Consecutive, Reverse, Strided };

// Code taken from D159288 (https://reviews.llvm.org/D159288).
// Helper function for the VPlan-native path that returns what kind
// of memory access the pointer represents.
static MemAccessKind checkMemoryAccessesForVPlanNativePath(
    VPValue *Ptr, Type *AccessTy, LoopVectorizationLegality *LVL,
    VPlanTransformsDTO &DTO, bool CanUseStridedAccesses) {
  Value *V = Ptr->getUnderlyingValue();
  if (!V || !V->getType()->isPointerTy())
    return MemAccessKind::Unknown;

  PredicatedScalarEvolution *PSE = LVL->getPredicatedScalarEvolution();
  ScalarEvolution &SE = *PSE->getSE();
  const SCEV *PtrScev = SE.getSCEV(V);
  if (isa<SCEVCouldNotCompute>(PtrScev))
    return MemAccessKind::Unknown;

  // Let's see if the SCEV calculated for the pointer can be converted in an add
  // recurrence expression that uses predicates.
  Loop *TheLoop = LVL->getLoop();
  SmallPtrSet<const SCEVPredicate *, 4> Preds;
  const SCEVAddRecExpr *PredAR =
      SE.convertSCEVToAddRecWithPredicates(PtrScev, TheLoop, Preds);
  if (PredAR && PredAR->isAffine()) {
    for (auto *Pred : Preds)
      PSE->addPredicate(*Pred);
  }

  // Peel of recurrences around inner loops of TheLoop.
  const SCEV *S = PredAR ? PredAR : PtrScev;
  while (true) {
    if (auto *AR = dyn_cast<SCEVAddRecExpr>(S)) {
      // Stop when a recurrence around TheLoop was found, or when we hit a outer
      // loop of TheLoop.
      if (AR->getLoop() == TheLoop || AR->getLoop()->contains(TheLoop))
        break;

      // The step of a inner loop can be whatever it wants, as long as it
      // does not depend on the current iteration of TheLoop.
      const SCEV *Step = AR->getStepRecurrence(SE);
      if (!SE.isLoopInvariant(Step, TheLoop))
        return MemAccessKind::Unknown;

      S = AR->getStart();
      continue;
    }

    // Add's can be ignored if the value that is added is loop invariant.
    if (auto *Add = dyn_cast<SCEVAddExpr>(S)) {
      for (unsigned I = 1, N = Add->getNumOperands(); I < N; ++I)
        if (!SE.isLoopInvariant(Add->getOperand(I), TheLoop))
          return MemAccessKind::Unknown;

      S = Add->getOperand(0);
      continue;
    }

    break;
  }

  // If the unpeeled SCEV for the pointer is a recurrence around TheLoop,
  // this memory access could be either strided, consecutive or reverse.
  auto *AR = dyn_cast<SCEVAddRecExpr>(S);
  if (AR && AR->getLoop() == TheLoop) {
    // Cache the SCEVAddRec expression calculated for this pointer.
    DTO.SCEVAddRecExprForValue[V] = AR;
    MemAccessKind Result =
        CanUseStridedAccesses ? MemAccessKind::Strided : MemAccessKind::Unknown;

    if (auto *Step = dyn_cast<SCEVConstant>(AR->getStepRecurrence(SE))) {
      // Check if the step if equal to the size of the accessed elements.
      auto &DL = TheLoop->getHeader()->getModule()->getDataLayout();
      TypeSize AllocSize = DL.getTypeAllocSize(AccessTy);
      int64_t Size = AllocSize.getFixedValue();
      if (Step->getAPInt() == Size)
        Result = MemAccessKind::Consecutive;
      else if (-Step->getAPInt() == Size)
        Result = MemAccessKind::Reverse;
    } else {
      // Check if the access through the pointer has a constant stride.
      const LoopAccessInfo *LAI = LVL->getLAI();
      const auto &Strides =
          LAI ? LAI->getSymbolicStrides() : DenseMap<Value *, const SCEV *>();
      int Stride = getPtrStride(*PSE, AccessTy, V, TheLoop, Strides,
                                /*Assume*/ true, /*ShouldCheckWrap*/ false)
                       .value_or(0);
      if (Stride == 1)
        Result = MemAccessKind::Consecutive;
      else if (Stride == -1)
        Result = MemAccessKind::Reverse;
    }

    // The address calculation is not allowed to wrap.
    if (auto *GEP = dyn_cast<GetElementPtrInst>(V); GEP && GEP->isInBounds())
      return Result;

    // Even if the address calculation is not explicitly marked as not wrapping,
    // we can assume that it does not if the null pointer is undefined.
    if (!NullPointerIsDefined(TheLoop->getHeader()->getParent(),
                              V->getType()->getPointerAddressSpace()))
      return Result;

    return MemAccessKind::Unknown;
  }

  // If the unpeeled SCEV for the pointer is invariant to the vectorized loop,
  // the access will be uniform accross all lanes.
  return SE.isLoopInvariant(S, TheLoop) ? MemAccessKind::Uniform
                                        : MemAccessKind::Unknown;
}

// Helper function to replace a recipe by another one.
static void replaceRecipe(VPRecipeBase *Old, VPRecipeBase *New,
                          VPRecipeBase *InsPt = nullptr) {
  assert(New->getNumDefinedValues() <= 1 && Old->getNumDefinedValues() <= 1 &&
         "unexpected number of values");
  if (!New->getParent())
    New->insertBefore(InsPt ? InsPt : Old);
  if (Old->getNumDefinedValues() == 1 && New->getNumDefinedValues() == 1)
    Old->getVPSingleValue()->replaceAllUsesWith(New->getVPSingleValue());
  Old->eraseFromParent();
}

// Code taken from D159288 (https://reviews.llvm.org/D159288).
void VPlanTransforms::findAndReplaceUniformRecipes(
    VPlan &Plan, LoopVectorizationLegality *LVL, VPlanTransformsDTO &DTO,
    bool CanUseStridedAccesses) {
  ReversePostOrderTraversal<VPBlockDeepTraversalWrapper<VPBlockBase *>> RPOT(
      Plan.getEntry());

  SetVector<VPRecipeBase *> HasScalarUse;

  for (VPBasicBlock *VPBB : VPBlockUtils::blocksOnly<VPBasicBlock>(RPOT)) {
    // The branch-on-cond terminator recipe only uses the first lane value.
    if (auto *Br = dyn_cast_or_null<VPInstruction>(VPBB->getTerminator())) {
      if (Br->getOpcode() == VPInstruction::BranchOnCond)
        if (auto *R = Br->getOperand(0)->getDefiningRecipe())
          HasScalarUse.insert(R);
    }

    for (VPRecipeBase &R : make_early_inc_range(*VPBB)) {
      // The goal of this transformation is to detect all those instructions
      // that do not need a vector version; in some sense, also dead-recipes
      // belong to this category.
      for (unsigned I = 0; I < R.getNumDefinedValues(); I++) {
        VPValue *VPV = R.getVPValue(I);
        if (VPV->getNumUsers() == 0)
          HasScalarUse.insert(&R);
      }

      if (auto *MemRecipe = dyn_cast<VPWidenMemoryRecipe>(&R)) {
        VPValue *Ptr = MemRecipe->getAddr();
        Type *ETy = getLoadStoreType(&MemRecipe->getIngredient());
        MemAccessKind MemAccess = checkMemoryAccessesForVPlanNativePath(
            Ptr, ETy, LVL, DTO, CanUseStridedAccesses);

        // Replace uniform loads by a replicating load, and check if the
        // recipes used for the address calculation can be scalarized.
        if (MemAccess == MemAccessKind::Uniform &&
            isa<VPWidenLoadRecipe>(MemRecipe) &&
            MemRecipe->getMask() ==
                DTO.MaskForBlock[Plan.getVectorLoopRegion()
                                     ->getEntryBasicBlock()]) {
          LLVM_DEBUG(dbgs() << "LV: Uniform memory access: ";
                     MemRecipe->dump());
          // Remove the mask operand.
          SmallVector<VPValue *> Operands = to_vector(MemRecipe->operands());
          Operands.pop_back();
          auto *UniformLoad =
              new VPReplicateRecipe(&MemRecipe->getIngredient(),
                                    iterator_range<VPValue **>(Operands), true);
          replaceRecipe(MemRecipe, UniformLoad);
          if (auto *R = Ptr->getDefiningRecipe())
            HasScalarUse.insert(R);
          continue;
        }

        // Mark consecutive loads or stores as such, and check if the address
        // calculation recipes can be scalarized.
        if (MemAccess == MemAccessKind::Consecutive ||
            MemAccess == MemAccessKind::Reverse) {
          LLVM_DEBUG(dbgs() << "LV: Consecutive memory access: ";
                     MemRecipe->dump());
          MemRecipe->makeConsecutive();
          if (MemAccess == MemAccessKind::Reverse)
            MemRecipe->makeReverse();
          auto *GEP = dyn_cast<GetElementPtrInst>(
              Ptr->getUnderlyingValue()->stripPointerCasts());
          auto *VecPtr = new VPVectorPointerRecipe(
              Ptr, ETy, MemAccess == MemAccessKind::Reverse,
              GEP ? GEP->isInBounds() : false, MemRecipe->getDebugLoc());
          VecPtr->insertBefore(MemRecipe);
          MemRecipe->setOperand(0, VecPtr);
          HasScalarUse.insert(VecPtr);
          if (auto *R = Ptr->getDefiningRecipe())
            HasScalarUse.insert(R);
          continue;
        }

        // Mark strided loads or stores as such, and check if the address
        // calculation recipes can be scalarized.
        if (MemAccess == MemAccessKind::Strided) {
          LLVM_DEBUG(dbgs() << "LV: Strided memory access: ";
                     MemRecipe->dump());
          DTO.IsStrided.insert(MemRecipe);
          if (auto *R = Ptr->getDefiningRecipe())
            HasScalarUse.insert(R);
          continue;
        }

        LLVM_DEBUG(dbgs() << "LV: Non-consecutive non-uniform memory access: ";
                   MemRecipe->dump());
      }
    }
  }

  // A set of recipes where only the value of lane zero is needed.
  SetVector<VPRecipeBase *> ScalarizeableRecipes;
  collectScalarizableRecipes(HasScalarUse, ScalarizeableRecipes);

  // Replace all the recipes that compute vectors by ones that
  // only compute the fist lane.
  for (VPRecipeBase *R : ScalarizeableRecipes) {
    Instruction *I =
        cast<Instruction>(R->getVPSingleValue()->getUnderlyingValue());

    // Handle PHIs:
    if (auto *WidenPhi = dyn_cast<VPWidenPHIRecipe>(R)) {
      auto *ScalarPhi = new VPScalarPHIRecipe(cast<PHINode>(I));
      for (unsigned I = 0, E = WidenPhi->getNumOperands(); I != E; I++)
        ScalarPhi->addIncoming(WidenPhi->getIncomingValue(I),
                               WidenPhi->getIncomingBlock(I));
      replaceRecipe(R, ScalarPhi);
      continue;
    }

    // All other widening recipes can be replaced by VPReplicateRecipe
    // instances that are marked as uniform.
    assert(isa<VPWidenRecipe>(R) || isa<VPWidenGEPRecipe>(R) ||
           isa<VPWidenSelectRecipe>(R) || isa<VPWidenCastRecipe>(R));
    replaceRecipe(R, new VPReplicateRecipe(I, R->operands(), true));
  }
}

static bool sinkScalarOperands(VPlan &Plan) {
  auto Iter = vp_depth_first_deep(Plan.getEntry());
  bool Changed = false;
  // First, collect the operands of all recipes in replicate blocks as seeds for
  // sinking.
  SetVector<std::pair<VPBasicBlock *, VPSingleDefRecipe *>> WorkList;
  for (VPRegionBlock *VPR : VPBlockUtils::blocksOnly<VPRegionBlock>(Iter)) {
    VPBasicBlock *EntryVPBB = VPR->getEntryBasicBlock();
    if (!VPR->isReplicator() || EntryVPBB->getSuccessors().size() != 2)
      continue;
    VPBasicBlock *VPBB = dyn_cast<VPBasicBlock>(EntryVPBB->getSuccessors()[0]);
    if (!VPBB || VPBB->getSingleSuccessor() != VPR->getExitingBasicBlock())
      continue;
    for (auto &Recipe : *VPBB) {
      for (VPValue *Op : Recipe.operands())
        if (auto *Def =
                dyn_cast_or_null<VPSingleDefRecipe>(Op->getDefiningRecipe()))
          WorkList.insert(std::make_pair(VPBB, Def));
    }
  }

  bool ScalarVFOnly = Plan.hasScalarVFOnly();
  // Try to sink each replicate or scalar IV steps recipe in the worklist.
  for (unsigned I = 0; I != WorkList.size(); ++I) {
    VPBasicBlock *SinkTo;
    VPSingleDefRecipe *SinkCandidate;
    std::tie(SinkTo, SinkCandidate) = WorkList[I];
    if (SinkCandidate->getParent() == SinkTo ||
        SinkCandidate->mayHaveSideEffects() ||
        SinkCandidate->mayReadOrWriteMemory())
      continue;
    if (auto *RepR = dyn_cast<VPReplicateRecipe>(SinkCandidate)) {
      if (!ScalarVFOnly && RepR->isUniform())
        continue;
    } else if (!isa<VPScalarIVStepsRecipe>(SinkCandidate))
      continue;

    bool NeedsDuplicating = false;
    // All recipe users of the sink candidate must be in the same block SinkTo
    // or all users outside of SinkTo must be uniform-after-vectorization (
    // i.e., only first lane is used) . In the latter case, we need to duplicate
    // SinkCandidate.
    auto CanSinkWithUser = [SinkTo, &NeedsDuplicating,
                            SinkCandidate](VPUser *U) {
      auto *UI = dyn_cast<VPRecipeBase>(U);
      if (!UI)
        return false;
      if (UI->getParent() == SinkTo)
        return true;
      NeedsDuplicating = UI->onlyFirstLaneUsed(SinkCandidate);
      // We only know how to duplicate VPRecipeRecipes for now.
      return NeedsDuplicating && isa<VPReplicateRecipe>(SinkCandidate);
    };
    if (!all_of(SinkCandidate->users(), CanSinkWithUser))
      continue;

    if (NeedsDuplicating) {
      if (ScalarVFOnly)
        continue;
      Instruction *I = SinkCandidate->getUnderlyingInstr();
      auto *Clone = new VPReplicateRecipe(I, SinkCandidate->operands(), true);
      // TODO: add ".cloned" suffix to name of Clone's VPValue.

      Clone->insertBefore(SinkCandidate);
      SinkCandidate->replaceUsesWithIf(Clone, [SinkTo](VPUser &U, unsigned) {
        return cast<VPRecipeBase>(&U)->getParent() != SinkTo;
      });
    }
    SinkCandidate->moveBefore(*SinkTo, SinkTo->getFirstNonPhi());
    for (VPValue *Op : SinkCandidate->operands())
      if (auto *Def =
              dyn_cast_or_null<VPSingleDefRecipe>(Op->getDefiningRecipe()))
        WorkList.insert(std::make_pair(SinkTo, Def));
    Changed = true;
  }
  return Changed;
}

/// If \p R is a region with a VPBranchOnMaskRecipe in the entry block, return
/// the mask.
VPValue *getPredicatedMask(VPRegionBlock *R) {
  auto *EntryBB = dyn_cast<VPBasicBlock>(R->getEntry());
  if (!EntryBB || EntryBB->size() != 1 ||
      !isa<VPBranchOnMaskRecipe>(EntryBB->begin()))
    return nullptr;

  return cast<VPBranchOnMaskRecipe>(&*EntryBB->begin())->getOperand(0);
}

/// If \p R is a triangle region, return the 'then' block of the triangle.
static VPBasicBlock *getPredicatedThenBlock(VPRegionBlock *R) {
  auto *EntryBB = cast<VPBasicBlock>(R->getEntry());
  if (EntryBB->getNumSuccessors() != 2)
    return nullptr;

  auto *Succ0 = dyn_cast<VPBasicBlock>(EntryBB->getSuccessors()[0]);
  auto *Succ1 = dyn_cast<VPBasicBlock>(EntryBB->getSuccessors()[1]);
  if (!Succ0 || !Succ1)
    return nullptr;

  if (Succ0->getNumSuccessors() + Succ1->getNumSuccessors() != 1)
    return nullptr;
  if (Succ0->getSingleSuccessor() == Succ1)
    return Succ0;
  if (Succ1->getSingleSuccessor() == Succ0)
    return Succ1;
  return nullptr;
}

// Merge replicate regions in their successor region, if a replicate region
// is connected to a successor replicate region with the same predicate by a
// single, empty VPBasicBlock.
static bool mergeReplicateRegionsIntoSuccessors(VPlan &Plan) {
  SetVector<VPRegionBlock *> DeletedRegions;

  // Collect replicate regions followed by an empty block, followed by another
  // replicate region with matching masks to process front. This is to avoid
  // iterator invalidation issues while merging regions.
  SmallVector<VPRegionBlock *, 8> WorkList;
  for (VPRegionBlock *Region1 : VPBlockUtils::blocksOnly<VPRegionBlock>(
           vp_depth_first_deep(Plan.getEntry()))) {
    if (!Region1->isReplicator())
      continue;
    auto *MiddleBasicBlock =
        dyn_cast_or_null<VPBasicBlock>(Region1->getSingleSuccessor());
    if (!MiddleBasicBlock || !MiddleBasicBlock->empty())
      continue;

    auto *Region2 =
        dyn_cast_or_null<VPRegionBlock>(MiddleBasicBlock->getSingleSuccessor());
    if (!Region2 || !Region2->isReplicator())
      continue;

    VPValue *Mask1 = getPredicatedMask(Region1);
    VPValue *Mask2 = getPredicatedMask(Region2);
    if (!Mask1 || Mask1 != Mask2)
      continue;

    assert(Mask1 && Mask2 && "both region must have conditions");
    WorkList.push_back(Region1);
  }

  // Move recipes from Region1 to its successor region, if both are triangles.
  for (VPRegionBlock *Region1 : WorkList) {
    if (DeletedRegions.contains(Region1))
      continue;
    auto *MiddleBasicBlock = cast<VPBasicBlock>(Region1->getSingleSuccessor());
    auto *Region2 = cast<VPRegionBlock>(MiddleBasicBlock->getSingleSuccessor());

    VPBasicBlock *Then1 = getPredicatedThenBlock(Region1);
    VPBasicBlock *Then2 = getPredicatedThenBlock(Region2);
    if (!Then1 || !Then2)
      continue;

    // Note: No fusion-preventing memory dependencies are expected in either
    // region. Such dependencies should be rejected during earlier dependence
    // checks, which guarantee accesses can be re-ordered for vectorization.
    //
    // Move recipes to the successor region.
    for (VPRecipeBase &ToMove : make_early_inc_range(reverse(*Then1)))
      ToMove.moveBefore(*Then2, Then2->getFirstNonPhi());

    auto *Merge1 = cast<VPBasicBlock>(Then1->getSingleSuccessor());
    auto *Merge2 = cast<VPBasicBlock>(Then2->getSingleSuccessor());

    // Move VPPredInstPHIRecipes from the merge block to the successor region's
    // merge block. Update all users inside the successor region to use the
    // original values.
    for (VPRecipeBase &Phi1ToMove : make_early_inc_range(reverse(*Merge1))) {
      VPValue *PredInst1 =
          cast<VPPredInstPHIRecipe>(&Phi1ToMove)->getOperand(0);
      VPValue *Phi1ToMoveV = Phi1ToMove.getVPSingleValue();
      Phi1ToMoveV->replaceUsesWithIf(PredInst1, [Then2](VPUser &U, unsigned) {
        auto *UI = dyn_cast<VPRecipeBase>(&U);
        return UI && UI->getParent() == Then2;
      });

      // Remove phi recipes that are unused after merging the regions.
      if (Phi1ToMove.getVPSingleValue()->getNumUsers() == 0) {
        Phi1ToMove.eraseFromParent();
        continue;
      }
      Phi1ToMove.moveBefore(*Merge2, Merge2->begin());
    }

    // Finally, remove the first region.
    for (VPBlockBase *Pred : make_early_inc_range(Region1->getPredecessors())) {
      VPBlockUtils::disconnectBlocks(Pred, Region1);
      VPBlockUtils::connectBlocks(Pred, MiddleBasicBlock);
    }
    VPBlockUtils::disconnectBlocks(Region1, MiddleBasicBlock);
    DeletedRegions.insert(Region1);
  }

  for (VPRegionBlock *ToDelete : DeletedRegions)
    delete ToDelete;
  return !DeletedRegions.empty();
}

static VPRegionBlock *createReplicateRegion(VPReplicateRecipe *PredRecipe,
                                            VPlan &Plan) {
  Instruction *Instr = PredRecipe->getUnderlyingInstr();
  // Build the triangular if-then region.
  std::string RegionName = (Twine("pred.") + Instr->getOpcodeName()).str();
  assert(Instr->getParent() && "Predicated instruction not in any basic block");
  auto *BlockInMask = PredRecipe->getMask();
  auto *BOMRecipe = new VPBranchOnMaskRecipe(BlockInMask);
  auto *Entry = new VPBasicBlock(Twine(RegionName) + ".entry", BOMRecipe);

  // Replace predicated replicate recipe with a replicate recipe without a
  // mask but in the replicate region.
  auto *RecipeWithoutMask = new VPReplicateRecipe(
      PredRecipe->getUnderlyingInstr(),
      make_range(PredRecipe->op_begin(), std::prev(PredRecipe->op_end())),
      PredRecipe->isUniform());
  auto *Pred = new VPBasicBlock(Twine(RegionName) + ".if", RecipeWithoutMask);

  VPPredInstPHIRecipe *PHIRecipe = nullptr;
  if (PredRecipe->getNumUsers() != 0) {
    PHIRecipe = new VPPredInstPHIRecipe(RecipeWithoutMask);
    PredRecipe->replaceAllUsesWith(PHIRecipe);
    PHIRecipe->setOperand(0, RecipeWithoutMask);
  }
  PredRecipe->eraseFromParent();
  auto *Exiting = new VPBasicBlock(Twine(RegionName) + ".continue", PHIRecipe);
  VPRegionBlock *Region = new VPRegionBlock(Entry, Exiting, RegionName, true);

  // Note: first set Entry as region entry and then connect successors starting
  // from it in order, to propagate the "parent" of each VPBasicBlock.
  VPBlockUtils::insertTwoBlocksAfter(Pred, Exiting, Entry);
  VPBlockUtils::connectBlocks(Pred, Exiting);

  return Region;
}

static void addReplicateRegions(VPlan &Plan) {
  SmallVector<VPReplicateRecipe *> WorkList;
  for (VPBasicBlock *VPBB : VPBlockUtils::blocksOnly<VPBasicBlock>(
           vp_depth_first_deep(Plan.getEntry()))) {
    for (VPRecipeBase &R : *VPBB)
      if (auto *RepR = dyn_cast<VPReplicateRecipe>(&R)) {
        if (RepR->isPredicated())
          WorkList.push_back(RepR);
      }
  }

  unsigned BBNum = 0;
  for (VPReplicateRecipe *RepR : WorkList) {
    VPBasicBlock *CurrentBlock = RepR->getParent();
    VPBasicBlock *SplitBlock = CurrentBlock->splitAt(RepR->getIterator());

    BasicBlock *OrigBB = RepR->getUnderlyingInstr()->getParent();
    SplitBlock->setName(
        OrigBB->hasName() ? OrigBB->getName() + "." + Twine(BBNum++) : "");
    // Record predicated instructions for above packing optimizations.
    VPBlockBase *Region = createReplicateRegion(RepR, Plan);
    Region->setParent(CurrentBlock->getParent());
    VPBlockUtils::disconnectBlocks(CurrentBlock, SplitBlock);
    VPBlockUtils::connectBlocks(CurrentBlock, Region);
    VPBlockUtils::connectBlocks(Region, SplitBlock);
  }
}

/// Remove redundant VPBasicBlocks by merging them into their predecessor if
/// the predecessor has a single successor.
static bool mergeBlocksIntoPredecessors(VPlan &Plan) {
  SmallVector<VPBasicBlock *> WorkList;
  for (VPBasicBlock *VPBB : VPBlockUtils::blocksOnly<VPBasicBlock>(
           vp_depth_first_deep(Plan.getEntry()))) {
    // Don't fold the exit block of the Plan into its single predecessor for
    // now.
    // TODO: Remove restriction once more of the skeleton is modeled in VPlan.
    if (VPBB->getNumSuccessors() == 0 && !VPBB->getParent())
      continue;
    auto *PredVPBB =
        dyn_cast_or_null<VPBasicBlock>(VPBB->getSinglePredecessor());
    if (!PredVPBB || PredVPBB->getNumSuccessors() != 1)
      continue;
    WorkList.push_back(VPBB);
  }

  // When merging blocks, we also need to update all the phis that contain the
  // block to be deleted as one of the incoming blocks.
  auto UpdatePHIsIncomingBlock = [&](VPBlockBase *VPB, VPBasicBlock *OldVPBB,
                                     VPBasicBlock *NewVPBB) {
    VPBasicBlock *SuccVPBB = VPB->getEntryBasicBlock();
    for (auto &Phi : SuccVPBB->phis()) {
      if (auto *VPPhi = dyn_cast<VPWidenPHIRecipe>(&Phi)) {
        for (unsigned I = 0; I < VPPhi->getNumOperands(); ++I) {
          if (VPPhi->getIncomingBlock(I) == OldVPBB)
            VPPhi->replaceIncomingBlock(I, NewVPBB);
        }
      } else if (auto *VPPhi = dyn_cast<VPScalarPHIRecipe>(&Phi)) {
        for (unsigned I = 0; I < VPPhi->getNumOperands(); ++I) {
          if (VPPhi->getIncomingBlock(I) == OldVPBB)
            VPPhi->replaceIncomingBlock(I, NewVPBB);
        }
      }
    }
  };

  for (VPBasicBlock *VPBB : WorkList) {
    VPBasicBlock *PredVPBB = cast<VPBasicBlock>(VPBB->getSinglePredecessor());
    for (VPRecipeBase &R : make_early_inc_range(*VPBB))
      R.moveBefore(*PredVPBB, PredVPBB->end());
    VPBlockUtils::disconnectBlocks(PredVPBB, VPBB);
    auto *ParentRegion = cast_or_null<VPRegionBlock>(VPBB->getParent());
    if (ParentRegion && ParentRegion->getExiting() == VPBB) {
      UpdatePHIsIncomingBlock(ParentRegion->getEntry(), VPBB, PredVPBB);
      for (auto *Succ : ParentRegion->successors()) {
        UpdatePHIsIncomingBlock(Succ, VPBB, PredVPBB);
      }
      ParentRegion->setExiting(PredVPBB);
    }
    for (auto *Succ : to_vector(VPBB->successors())) {
      UpdatePHIsIncomingBlock(Succ, VPBB, PredVPBB);
      VPBlockUtils::disconnectBlocks(VPBB, Succ);
      VPBlockUtils::connectBlocks(PredVPBB, Succ);
    }
    delete VPBB;
  }
  return !WorkList.empty();
}

void VPlanTransforms::createAndOptimizeReplicateRegions(VPlan &Plan) {
  // Convert masked VPReplicateRecipes to if-then region blocks.
  addReplicateRegions(Plan);

  bool ShouldSimplify = true;
  while (ShouldSimplify) {
    ShouldSimplify = sinkScalarOperands(Plan);
    ShouldSimplify |= mergeReplicateRegionsIntoSuccessors(Plan);
    ShouldSimplify |= mergeBlocksIntoPredecessors(Plan);
  }
}

/// Remove redundant casts of inductions.
///
/// Such redundant casts are casts of induction variables that can be ignored,
/// because we already proved that the casted phi is equal to the uncasted phi
/// in the vectorized loop. There is no need to vectorize the cast - the same
/// value can be used for both the phi and casts in the vector loop.
static void removeRedundantInductionCasts(VPlan &Plan) {
  for (auto &Phi : Plan.getVectorLoopRegion()->getEntryBasicBlock()->phis()) {
    auto *IV = dyn_cast<VPWidenIntOrFpInductionRecipe>(&Phi);
    if (!IV || IV->getTruncInst())
      continue;

    // A sequence of IR Casts has potentially been recorded for IV, which
    // *must be bypassed* when the IV is vectorized, because the vectorized IV
    // will produce the desired casted value. This sequence forms a def-use
    // chain and is provided in reverse order, ending with the cast that uses
    // the IV phi. Search for the recipe of the last cast in the chain and
    // replace it with the original IV. Note that only the final cast is
    // expected to have users outside the cast-chain and the dead casts left
    // over will be cleaned up later.
    auto &Casts = IV->getInductionDescriptor().getCastInsts();
    VPValue *FindMyCast = IV;
    for (Instruction *IRCast : reverse(Casts)) {
      VPSingleDefRecipe *FoundUserCast = nullptr;
      for (auto *U : FindMyCast->users()) {
        auto *UserCast = dyn_cast<VPSingleDefRecipe>(U);
        if (UserCast && UserCast->getUnderlyingValue() == IRCast) {
          FoundUserCast = UserCast;
          break;
        }
      }
      FindMyCast = FoundUserCast;
    }
    FindMyCast->replaceAllUsesWith(IV);
  }
}

/// Try to replace VPWidenCanonicalIVRecipes with a widened canonical IV
/// recipe, if it exists.
static void removeRedundantCanonicalIVs(VPlan &Plan) {
  VPCanonicalIVPHIRecipe *CanonicalIV = Plan.getCanonicalIV();
  VPWidenCanonicalIVRecipe *WidenNewIV = nullptr;
  for (VPUser *U : CanonicalIV->users()) {
    WidenNewIV = dyn_cast<VPWidenCanonicalIVRecipe>(U);
    if (WidenNewIV)
      break;
  }

  if (!WidenNewIV)
    return;

  VPBasicBlock *HeaderVPBB = Plan.getVectorLoopRegion()->getEntryBasicBlock();
  for (VPRecipeBase &Phi : HeaderVPBB->phis()) {
    auto *WidenOriginalIV = dyn_cast<VPWidenIntOrFpInductionRecipe>(&Phi);

    if (!WidenOriginalIV || !WidenOriginalIV->isCanonical())
      continue;

    // Replace WidenNewIV with WidenOriginalIV if WidenOriginalIV provides
    // everything WidenNewIV's users need. That is, WidenOriginalIV will
    // generate a vector phi or all users of WidenNewIV demand the first lane
    // only.
    if (any_of(WidenOriginalIV->users(),
               [WidenOriginalIV](VPUser *U) {
                 return !U->usesScalars(WidenOriginalIV);
               }) ||
        vputils::onlyFirstLaneUsed(WidenNewIV)) {
      WidenNewIV->replaceAllUsesWith(WidenOriginalIV);
      WidenNewIV->eraseFromParent();
      return;
    }
  }
}

/// Returns true if \p R is dead and can be removed.
static bool isDeadRecipe(VPRecipeBase &R) {
  using namespace llvm::PatternMatch;
  // Do remove conditional assume instructions as their conditions may be
  // flattened.
  auto *RepR = dyn_cast<VPReplicateRecipe>(&R);
  bool IsConditionalAssume =
      RepR && RepR->isPredicated() &&
      match(RepR->getUnderlyingInstr(), m_Intrinsic<Intrinsic::assume>());
  if (IsConditionalAssume)
    return true;

  if (R.mayHaveSideEffects())
    return false;

  // Recipe is dead if no user keeps the recipe alive.
  return all_of(R.definedValues(),
                [](VPValue *V) { return V->getNumUsers() == 0; });
}

static void removeDeadRecipes(VPlan &Plan) {
  ReversePostOrderTraversal<VPBlockDeepTraversalWrapper<VPBlockBase *>> RPOT(
      Plan.getEntry());

  for (VPBasicBlock *VPBB :
       reverse(VPBlockUtils::blocksOnly<VPBasicBlock>(RPOT))) {
    // The recipes in the block are processed in reverse order, to catch chains
    // of dead recipes.
    for (VPRecipeBase &R : make_early_inc_range(reverse(*VPBB))) {
      if (isDeadRecipe(R))
        R.eraseFromParent();
    }
  }
}

static VPScalarIVStepsRecipe *
createScalarIVSteps(VPlan &Plan, InductionDescriptor::InductionKind Kind,
                    Instruction::BinaryOps InductionOpcode,
                    FPMathOperator *FPBinOp, ScalarEvolution &SE,
                    Instruction *TruncI, VPValue *StartV, VPValue *Step,
                    VPBasicBlock::iterator IP) {
  VPBasicBlock *HeaderVPBB = Plan.getVectorLoopRegion()->getEntryBasicBlock();
  VPCanonicalIVPHIRecipe *CanonicalIV = Plan.getCanonicalIV();
  VPSingleDefRecipe *BaseIV = CanonicalIV;
  if (!CanonicalIV->isCanonical(Kind, StartV, Step)) {
    BaseIV = new VPDerivedIVRecipe(Kind, FPBinOp, StartV, CanonicalIV, Step);
    HeaderVPBB->insert(BaseIV, IP);
  }

  // Truncate base induction if needed.
  VPTypeAnalysis TypeInfo(Plan.getCanonicalIV()->getScalarType(),
                          SE.getContext());
  Type *ResultTy = TypeInfo.inferScalarType(BaseIV);
  if (TruncI) {
    Type *TruncTy = TruncI->getType();
    assert(ResultTy->getScalarSizeInBits() > TruncTy->getScalarSizeInBits() &&
           "Not truncating.");
    assert(ResultTy->isIntegerTy() && "Truncation requires an integer type");
    BaseIV = new VPScalarCastRecipe(Instruction::Trunc, BaseIV, TruncTy);
    HeaderVPBB->insert(BaseIV, IP);
    ResultTy = TruncTy;
  }

  // Truncate step if needed.
  Type *StepTy = TypeInfo.inferScalarType(Step);
  if (ResultTy != StepTy) {
    assert(StepTy->getScalarSizeInBits() > ResultTy->getScalarSizeInBits() &&
           "Not truncating.");
    assert(StepTy->isIntegerTy() && "Truncation requires an integer type");
    Step = new VPScalarCastRecipe(Instruction::Trunc, Step, ResultTy);
    auto *VecPreheader =
        cast<VPBasicBlock>(HeaderVPBB->getSingleHierarchicalPredecessor());
    VecPreheader->appendRecipe(Step->getDefiningRecipe());
  }

  VPScalarIVStepsRecipe *Steps = new VPScalarIVStepsRecipe(
      BaseIV, Step, InductionOpcode,
      FPBinOp ? FPBinOp->getFastMathFlags() : FastMathFlags());
  HeaderVPBB->insert(Steps, IP);
  return Steps;
}

/// Legalize VPWidenPointerInductionRecipe, by replacing it with a PtrAdd
/// (IndStart, ScalarIVSteps (0, Step)) if only its scalar values are used, as
/// VPWidenPointerInductionRecipe will generate vectors only. If some users
/// require vectors while other require scalars, the scalar uses need to extract
/// the scalars from the generated vectors (Note that this is different to how
/// int/fp inductions are handled). Also optimize VPWidenIntOrFpInductionRecipe,
/// if any of its users needs scalar values, by providing them scalar steps
/// built on the canonical scalar IV and update the original IV's users. This is
/// an optional optimization to reduce the needs of vector extracts.
static void legalizeAndOptimizeInductions(VPlan &Plan, ScalarEvolution &SE) {
  SmallVector<VPRecipeBase *> ToRemove;
  VPBasicBlock *HeaderVPBB = Plan.getVectorLoopRegion()->getEntryBasicBlock();
  bool HasOnlyVectorVFs = !Plan.hasVF(ElementCount::getFixed(1));
  VPBasicBlock::iterator InsertPt = HeaderVPBB->getFirstNonPhi();
  for (VPRecipeBase &Phi : HeaderVPBB->phis()) {
    // Replace wide pointer inductions which have only their scalars used by
    // PtrAdd(IndStart, ScalarIVSteps (0, Step)).
    if (auto *PtrIV = dyn_cast<VPWidenPointerInductionRecipe>(&Phi)) {
      if (!PtrIV->onlyScalarsGenerated(Plan.hasScalableVF()))
        continue;

      const InductionDescriptor &ID = PtrIV->getInductionDescriptor();
      VPValue *StartV =
          Plan.getOrAddLiveIn(ConstantInt::get(ID.getStep()->getType(), 0));
      VPValue *StepV = PtrIV->getOperand(1);
      VPScalarIVStepsRecipe *Steps = createScalarIVSteps(
          Plan, InductionDescriptor::IK_IntInduction, Instruction::Add, nullptr,
          SE, nullptr, StartV, StepV, InsertPt);

      auto *Recipe = new VPInstruction(VPInstruction::PtrAdd,
                                       {PtrIV->getStartValue(), Steps},
                                       PtrIV->getDebugLoc(), "next.gep");

      Recipe->insertAfter(Steps);
      PtrIV->replaceAllUsesWith(Recipe);
      continue;
    }

    // Replace widened induction with scalar steps for users that only use
    // scalars.
    auto *WideIV = dyn_cast<VPWidenIntOrFpInductionRecipe>(&Phi);
    if (!WideIV)
      continue;
    if (HasOnlyVectorVFs && none_of(WideIV->users(), [WideIV](VPUser *U) {
          return U->usesScalars(WideIV);
        }))
      continue;

    const InductionDescriptor &ID = WideIV->getInductionDescriptor();
    VPScalarIVStepsRecipe *Steps = createScalarIVSteps(
        Plan, ID.getKind(), ID.getInductionOpcode(),
        dyn_cast_or_null<FPMathOperator>(ID.getInductionBinOp()), SE,
        WideIV->getTruncInst(), WideIV->getStartValue(), WideIV->getStepValue(),
        InsertPt);

    // Update scalar users of IV to use Step instead.
    if (!HasOnlyVectorVFs)
      WideIV->replaceAllUsesWith(Steps);
    else
      WideIV->replaceUsesWithIf(Steps, [WideIV](VPUser &U, unsigned) {
        return U.usesScalars(WideIV);
      });
  }
}

/// Remove redundant EpxandSCEVRecipes in \p Plan's entry block by replacing
/// them with already existing recipes expanding the same SCEV expression.
static void removeRedundantExpandSCEVRecipes(VPlan &Plan) {
  DenseMap<const SCEV *, VPValue *> SCEV2VPV;

  for (VPRecipeBase &R :
       make_early_inc_range(*Plan.getEntry()->getEntryBasicBlock())) {
    auto *ExpR = dyn_cast<VPExpandSCEVRecipe>(&R);
    if (!ExpR)
      continue;

    auto I = SCEV2VPV.insert({ExpR->getSCEV(), ExpR});
    if (I.second)
      continue;
    ExpR->replaceAllUsesWith(I.first->second);
    ExpR->eraseFromParent();
  }
}

static void recursivelyDeleteDeadRecipes(VPValue *V) {
  SmallVector<VPValue *> WorkList;
  SmallPtrSet<VPValue *, 8> Seen;
  WorkList.push_back(V);

  while (!WorkList.empty()) {
    VPValue *Cur = WorkList.pop_back_val();
    if (!Seen.insert(Cur).second)
      continue;
    VPRecipeBase *R = Cur->getDefiningRecipe();
    if (!R)
      continue;
    if (!isDeadRecipe(*R))
      continue;
    WorkList.append(R->op_begin(), R->op_end());
    R->eraseFromParent();
  }
}

void VPlanTransforms::optimizeForVFAndUF(VPlan &Plan, ElementCount BestVF,
                                         unsigned BestUF,
                                         PredicatedScalarEvolution &PSE) {
  assert(Plan.hasVF(BestVF) && "BestVF is not available in Plan");
  assert(Plan.hasUF(BestUF) && "BestUF is not available in Plan");
  VPBasicBlock *ExitingVPBB =
      Plan.getVectorLoopRegion()->getExitingBasicBlock();
  auto *Term = &ExitingVPBB->back();
  // Try to simplify the branch condition if TC <= VF * UF when preparing to
  // execute the plan for the main vector loop. We only do this if the
  // terminator is:
  //  1. BranchOnCount, or
  //  2. BranchOnCond where the input is Not(ActiveLaneMask).
  using namespace llvm::VPlanPatternMatch;
  if (!match(Term, m_BranchOnCount(m_VPValue(), m_VPValue())) &&
      !match(Term,
             m_BranchOnCond(m_Not(m_ActiveLaneMask(m_VPValue(), m_VPValue())))))
    return;

  Type *IdxTy =
      Plan.getCanonicalIV()->getStartValue()->getLiveInIRValue()->getType();
  const SCEV *TripCount = createTripCountSCEV(IdxTy, PSE);
  ScalarEvolution &SE = *PSE.getSE();
  ElementCount NumElements = BestVF.multiplyCoefficientBy(BestUF);
  const SCEV *C = SE.getElementCount(TripCount->getType(), NumElements);
  if (TripCount->isZero() ||
      !SE.isKnownPredicate(CmpInst::ICMP_ULE, TripCount, C))
    return;

  LLVMContext &Ctx = SE.getContext();
  auto *BOC =
      new VPInstruction(VPInstruction::BranchOnCond,
                        {Plan.getOrAddLiveIn(ConstantInt::getTrue(Ctx))});

  SmallVector<VPValue *> PossiblyDead(Term->operands());
  Term->eraseFromParent();
  for (VPValue *Op : PossiblyDead)
    recursivelyDeleteDeadRecipes(Op);
  ExitingVPBB->appendRecipe(BOC);
  Plan.setVF(BestVF);
  Plan.setUF(BestUF);
  // TODO: Further simplifications are possible
  //      1. Replace inductions with constants.
  //      2. Replace vector loop region with VPBasicBlock.
}

#ifndef NDEBUG
static VPRegionBlock *GetReplicateRegion(VPRecipeBase *R) {
  auto *Region = dyn_cast_or_null<VPRegionBlock>(R->getParent()->getParent());
  if (Region && Region->isReplicator()) {
    assert(Region->getNumSuccessors() == 1 &&
           Region->getNumPredecessors() == 1 && "Expected SESE region!");
    assert(R->getParent()->size() == 1 &&
           "A recipe in an original replicator region must be the only "
           "recipe in its block");
    return Region;
  }
  return nullptr;
}
#endif

static bool properlyDominates(const VPRecipeBase *A, const VPRecipeBase *B,
                              VPDominatorTree &VPDT) {
  if (A == B)
    return false;

  auto LocalComesBefore = [](const VPRecipeBase *A, const VPRecipeBase *B) {
    for (auto &R : *A->getParent()) {
      if (&R == A)
        return true;
      if (&R == B)
        return false;
    }
    llvm_unreachable("recipe not found");
  };
  const VPBlockBase *ParentA = A->getParent();
  const VPBlockBase *ParentB = B->getParent();
  if (ParentA == ParentB)
    return LocalComesBefore(A, B);

  assert(!GetReplicateRegion(const_cast<VPRecipeBase *>(A)) &&
         "No replicate regions expected at this point");
  assert(!GetReplicateRegion(const_cast<VPRecipeBase *>(B)) &&
         "No replicate regions expected at this point");
  return VPDT.properlyDominates(ParentA, ParentB);
}

/// Sink users of \p FOR after the recipe defining the previous value \p
/// Previous of the recurrence. \returns true if all users of \p FOR could be
/// re-arranged as needed or false if it is not possible.
template <typename VPGenericFirstOrderRecurrencePHIRecipe>
static bool
sinkRecurrenceUsersAfterPrevious(VPGenericFirstOrderRecurrencePHIRecipe *FOR,
                                 VPRecipeBase *Previous,
                                 VPDominatorTree &VPDT) {
  // Collect recipes that need sinking.
  SmallVector<VPRecipeBase *> WorkList;
  SmallPtrSet<VPRecipeBase *, 8> Seen;
  Seen.insert(Previous);
  auto TryToPushSinkCandidate = [&](VPRecipeBase *SinkCandidate) {
    // The previous value must not depend on the users of the recurrence phi. In
    // that case, FOR is not a fixed order recurrence.
    if (SinkCandidate == Previous)
      return false;

    if (isa<VPHeaderPHIRecipe>(SinkCandidate) ||
        !Seen.insert(SinkCandidate).second ||
        properlyDominates(Previous, SinkCandidate, VPDT))
      return true;

    if (SinkCandidate->mayHaveSideEffects())
      return false;

    WorkList.push_back(SinkCandidate);
    return true;
  };

  // Recursively sink users of FOR after Previous.
  WorkList.push_back(FOR);
  for (unsigned I = 0; I != WorkList.size(); ++I) {
    VPRecipeBase *Current = WorkList[I];
    assert(Current->getNumDefinedValues() == 1 &&
           "only recipes with a single defined value expected");

    for (VPUser *User : Current->getVPSingleValue()->users()) {
      if (auto *R = dyn_cast<VPRecipeBase>(User))
        if (!TryToPushSinkCandidate(R))
          return false;
    }
  }

  // Keep recipes to sink ordered by dominance so earlier instructions are
  // processed first.
  sort(WorkList, [&VPDT](const VPRecipeBase *A, const VPRecipeBase *B) {
    return properlyDominates(A, B, VPDT);
  });

  for (VPRecipeBase *SinkCandidate : WorkList) {
    if (SinkCandidate == FOR)
      continue;

    SinkCandidate->moveAfter(Previous);
    Previous = SinkCandidate;
  }
  return true;
}

bool VPlanTransforms::adjustFixedOrderRecurrences(
    VPlan &Plan, VPBuilder &LoopBuilder, EPIVPWidenEVLRecipe *EVLRecipe) {
  VPDominatorTree VPDT;
  VPDT.recalculate(Plan);

  SmallVector<VPFirstOrderRecurrencePHIRecipe *> RecurrencePhis;
  SmallVector<EPIVPFirstOrderRecurrencePHIRecipe *> PredicatedRecurrencePhis;
  for (VPRecipeBase &R :
       Plan.getVectorLoopRegion()->getEntry()->getEntryBasicBlock()->phis()) {
    if (auto *FOR = dyn_cast<VPFirstOrderRecurrencePHIRecipe>(&R))
      RecurrencePhis.push_back(FOR);
    if (auto *PredFOR = dyn_cast<EPIVPFirstOrderRecurrencePHIRecipe>(&R))
      PredicatedRecurrencePhis.push_back(PredFOR);
  }

  VPBasicBlock *MiddleVPBB =
      cast<VPBasicBlock>(Plan.getVectorLoopRegion()->getSingleSuccessor());
  VPBuilder MiddleBuilder;
  // Set insert point so new recipes are inserted before terminator and
  // condition, if there is either the former or both.
  if (auto *Term =
          dyn_cast_or_null<VPInstruction>(MiddleVPBB->getTerminator())) {
    if (auto *Cmp = dyn_cast<VPInstruction>(Term->getOperand(0)))
      MiddleBuilder.setInsertPoint(Cmp);
    else
      MiddleBuilder.setInsertPoint(Term);
  } else
    MiddleBuilder.setInsertPoint(MiddleVPBB);

  for (EPIVPFirstOrderRecurrencePHIRecipe *PredFOR : PredicatedRecurrencePhis) {
    SmallPtrSet<EPIVPFirstOrderRecurrencePHIRecipe *, 4> SeenPhis;
    VPRecipeBase *Previous = &PredFOR->getBackedgeRecipe();
    // Fixed-order recurrences do not contain cycles, so this loop is
    // guaranteed to terminate.
    while (auto *PrevPhi =
               dyn_cast<EPIVPFirstOrderRecurrencePHIRecipe>(Previous)) {
      assert(PrevPhi->getParent() == PredFOR->getParent());
      assert(SeenPhis.insert(PrevPhi).second);
      Previous = PrevPhi->getBackedgeValue()->getDefiningRecipe();
    }

    if (!sinkRecurrenceUsersAfterPrevious(PredFOR, Previous, VPDT))
      return false;

    // Introduce a recipe to combine the incoming and previous values of a
    // fixed-order recurrence.
    VPBasicBlock *InsertBlock = Previous->getParent();
    if (isa<VPHeaderPHIRecipe>(Previous))
      LoopBuilder.setInsertPoint(InsertBlock, InsertBlock->getFirstNonPhi());
    else
      LoopBuilder.setInsertPoint(InsertBlock, std::next(Previous->getIterator()));

    auto *RecurSplice = cast<VPInstruction>(LoopBuilder.createNaryOp(
        VPInstruction::EPIFirstOrderRecurrenceSplice,
        {PredFOR, PredFOR->getBackedgeValue(), EVLRecipe}));

    PredFOR->replaceAllUsesWith(RecurSplice);
    // Set the first operand of RecurSplice to PredFOR again, after replacing
    // all users.
    RecurSplice->setOperand(0, PredFOR);
    // Also add the EVL phi that we will need when emitting the predicated
    // splice.
    RecurSplice->addOperand(PredFOR->getEVLPhi());

    // FIXME: This is duplicated from the non-predicated version below.
    //
    // This is the second phase of vectorizing first-order recurrences. An
    // overview of the transformation is described below. Suppose we have the
    // following loop with some use after the loop of the last a[i-1],
    //
    //   for (int i = 0; i < n; ++i) {
    //     t = a[i - 1];
    //     b[i] = a[i] - t;
    //   }
    //   use t;
    //
    // There is a first-order recurrence on "a". For this loop, the shorthand
    // scalar IR looks like:
    //
    //   scalar.ph:
    //     s_init = a[-1]
    //     br scalar.body
    //
    //   scalar.body:
    //     i = phi [0, scalar.ph], [i+1, scalar.body]
    //     s1 = phi [s_init, scalar.ph], [s2, scalar.body]
    //     s2 = a[i]
    //     b[i] = s2 - s1
    //     br cond, scalar.body, exit.block
    //
    //   exit.block:
    //     use = lcssa.phi [s1, scalar.body]
    //
    // In this example, s1 is a recurrence because it's value depends on the
    // previous iteration. In the first phase of vectorization, we created a
    // vector phi v1 for s1. We now complete the vectorization and produce the
    // shorthand vector IR shown below (for VF = 4, UF = 1).
    //
    //   vector.ph:
    //     v_init = vector(..., ..., ..., a[-1])
    //     br vector.body
    //
    //   vector.body
    //     i = phi [0, vector.ph], [i+4, vector.body]
    //     v1 = phi [v_init, vector.ph], [v2, vector.body]
    //     v2 = a[i, i+1, i+2, i+3];
    //     v3 = vector(v1(3), v2(0, 1, 2))
    //     b[i, i+1, i+2, i+3] = v2 - v3
    //     br cond, vector.body, middle.block
    //
    //   middle.block:
    //     s_penultimate = v2(2) = v3(3)
    //     s_resume = v2(3)
    //     br cond, scalar.ph, exit.block
    //
    //   scalar.ph:
    //     s_init' = phi [s_resume, middle.block], [s_init, otherwise]
    //     br scalar.body
    //
    //   scalar.body:
    //     i = phi [0, scalar.ph], [i+1, scalar.body]
    //     s1 = phi [s_init', scalar.ph], [s2, scalar.body]
    //     s2 = a[i]
    //     b[i] = s2 - s1
    //     br cond, scalar.body, exit.block
    //
    //   exit.block:
    //     lo = lcssa.phi [s1, scalar.body], [s.penultimate, middle.block]
    //
    // After execution completes the vector loop, we extract the next value of
    // the recurrence (x) to use as the initial value in the scalar loop. This
    // is modeled by ExtractFromEnd.
    Type *IntTy = Plan.getCanonicalIV()->getScalarType();

    // Extract the penultimate value of the recurrence and update VPLiveOut
    // users of the recurrence splice.
    auto *Penultimate = cast<VPInstruction>(MiddleBuilder.createNaryOp(
        VPInstruction::ExtractFromEnd,
        {PredFOR->getBackedgeValue(),
         Plan.getOrAddLiveIn(ConstantInt::get(IntTy, 2))},
        {}, "vp.vector.recur.extract.for.phi"));
    RecurSplice->replaceUsesWithIf(
        Penultimate, [](VPUser &U, unsigned) { return isa<VPLiveOut>(&U); });
  }

  for (VPFirstOrderRecurrencePHIRecipe *FOR : RecurrencePhis) {
    SmallPtrSet<VPFirstOrderRecurrencePHIRecipe *, 4> SeenPhis;
    VPRecipeBase *Previous = FOR->getBackedgeValue()->getDefiningRecipe();
    // Fixed-order recurrences do not contain cycles, so this loop is guaranteed
    // to terminate.
    while (auto *PrevPhi =
               dyn_cast_or_null<VPFirstOrderRecurrencePHIRecipe>(Previous)) {
      assert(PrevPhi->getParent() == FOR->getParent());
      assert(SeenPhis.insert(PrevPhi).second);
      Previous = PrevPhi->getBackedgeValue()->getDefiningRecipe();
    }

    if (!sinkRecurrenceUsersAfterPrevious(FOR, Previous, VPDT))
      return false;

    // Introduce a recipe to combine the incoming and previous values of a
    // fixed-order recurrence.
    VPBasicBlock *InsertBlock = Previous->getParent();
    if (isa<VPHeaderPHIRecipe>(Previous))
      LoopBuilder.setInsertPoint(InsertBlock, InsertBlock->getFirstNonPhi());
    else
      LoopBuilder.setInsertPoint(InsertBlock,
                                 std::next(Previous->getIterator()));

    auto *RecurSplice = cast<VPInstruction>(
        LoopBuilder.createNaryOp(VPInstruction::FirstOrderRecurrenceSplice,
                                 {FOR, FOR->getBackedgeValue()}));

    FOR->replaceAllUsesWith(RecurSplice);
    // Set the first operand of RecurSplice to FOR again, after replacing
    // all users.
    RecurSplice->setOperand(0, FOR);

    // This is the second phase of vectorizing first-order recurrences. An
    // overview of the transformation is described below. Suppose we have the
    // following loop with some use after the loop of the last a[i-1],
    //
    //   for (int i = 0; i < n; ++i) {
    //     t = a[i - 1];
    //     b[i] = a[i] - t;
    //   }
    //   use t;
    //
    // There is a first-order recurrence on "a". For this loop, the shorthand
    // scalar IR looks like:
    //
    //   scalar.ph:
    //     s_init = a[-1]
    //     br scalar.body
    //
    //   scalar.body:
    //     i = phi [0, scalar.ph], [i+1, scalar.body]
    //     s1 = phi [s_init, scalar.ph], [s2, scalar.body]
    //     s2 = a[i]
    //     b[i] = s2 - s1
    //     br cond, scalar.body, exit.block
    //
    //   exit.block:
    //     use = lcssa.phi [s1, scalar.body]
    //
    // In this example, s1 is a recurrence because it's value depends on the
    // previous iteration. In the first phase of vectorization, we created a
    // vector phi v1 for s1. We now complete the vectorization and produce the
    // shorthand vector IR shown below (for VF = 4, UF = 1).
    //
    //   vector.ph:
    //     v_init = vector(..., ..., ..., a[-1])
    //     br vector.body
    //
    //   vector.body
    //     i = phi [0, vector.ph], [i+4, vector.body]
    //     v1 = phi [v_init, vector.ph], [v2, vector.body]
    //     v2 = a[i, i+1, i+2, i+3];
    //     v3 = vector(v1(3), v2(0, 1, 2))
    //     b[i, i+1, i+2, i+3] = v2 - v3
    //     br cond, vector.body, middle.block
    //
    //   middle.block:
    //     s_penultimate = v2(2) = v3(3)
    //     s_resume = v2(3)
    //     br cond, scalar.ph, exit.block
    //
    //   scalar.ph:
    //     s_init' = phi [s_resume, middle.block], [s_init, otherwise]
    //     br scalar.body
    //
    //   scalar.body:
    //     i = phi [0, scalar.ph], [i+1, scalar.body]
    //     s1 = phi [s_init', scalar.ph], [s2, scalar.body]
    //     s2 = a[i]
    //     b[i] = s2 - s1
    //     br cond, scalar.body, exit.block
    //
    //   exit.block:
    //     lo = lcssa.phi [s1, scalar.body], [s.penultimate, middle.block]
    //
    // After execution completes the vector loop, we extract the next value of
    // the recurrence (x) to use as the initial value in the scalar loop. This
    // is modeled by ExtractFromEnd.
    Type *IntTy = Plan.getCanonicalIV()->getScalarType();

    // Extract the penultimate value of the recurrence and update VPLiveOut
    // users of the recurrence splice. Note that the extract of the final value
    // used to resume in the scalar loop is created earlier during VPlan
    // construction.
    auto *Penultimate = cast<VPInstruction>(MiddleBuilder.createNaryOp(
        VPInstruction::ExtractFromEnd,
        {FOR->getBackedgeValue(),
         Plan.getOrAddLiveIn(ConstantInt::get(IntTy, 2))},
        {}, "vector.recur.extract.for.phi"));
    RecurSplice->replaceUsesWithIf(
        Penultimate, [](VPUser &U, unsigned) { return isa<VPLiveOut>(&U); });
  }
  return true;
}

static SmallVector<VPUser *> collectUsersRecursively(VPValue *V) {
  SetVector<VPUser *> Users(V->user_begin(), V->user_end());
  for (unsigned I = 0; I != Users.size(); ++I) {
    VPRecipeBase *Cur = dyn_cast<VPRecipeBase>(Users[I]);
    if (!Cur || isa<VPHeaderPHIRecipe>(Cur))
      continue;
    for (VPValue *V : Cur->definedValues())
      Users.insert(V->user_begin(), V->user_end());
  }
  return Users.takeVector();
}

void VPlanTransforms::clearReductionWrapFlags(VPlan &Plan) {
  for (VPRecipeBase &R :
       Plan.getVectorLoopRegion()->getEntryBasicBlock()->phis()) {
    auto *PhiR = dyn_cast<VPReductionPHIRecipe>(&R);
    if (!PhiR)
      continue;
    const RecurrenceDescriptor &RdxDesc = PhiR->getRecurrenceDescriptor();
    RecurKind RK = RdxDesc.getRecurrenceKind();
    if (RK != RecurKind::Add && RK != RecurKind::Mul)
      continue;

    for (VPUser *U : collectUsersRecursively(PhiR))
      if (auto *RecWithFlags = dyn_cast<VPRecipeWithIRFlags>(U)) {
        RecWithFlags->dropPoisonGeneratingFlags();
      }
  }
}

/// Try to simplify recipe \p R.
static void simplifyRecipe(VPRecipeBase &R, VPTypeAnalysis &TypeInfo) {
  using namespace llvm::VPlanPatternMatch;
  // Try to remove redundant blend recipes.
  if (auto *Blend = dyn_cast<VPBlendRecipe>(&R)) {
    VPValue *Inc0 = Blend->getIncomingValue(0);
    for (unsigned I = 1; I != Blend->getNumIncomingValues(); ++I)
      if (Inc0 != Blend->getIncomingValue(I) &&
          !match(Blend->getMask(I), m_False()))
        return;
    Blend->replaceAllUsesWith(Inc0);
    Blend->eraseFromParent();
    return;
  }

  VPValue *A;
  if (match(&R, m_Trunc(m_ZExtOrSExt(m_VPValue(A))))) {
    VPValue *Trunc = R.getVPSingleValue();
    Type *TruncTy = TypeInfo.inferScalarType(Trunc);
    Type *ATy = TypeInfo.inferScalarType(A);
    if (TruncTy == ATy) {
      Trunc->replaceAllUsesWith(A);
    } else {
      // Don't replace a scalarizing recipe with a widened cast.
      if (isa<VPReplicateRecipe>(&R))
        return;
      if (ATy->getScalarSizeInBits() < TruncTy->getScalarSizeInBits()) {

        unsigned ExtOpcode = match(R.getOperand(0), m_SExt(m_VPValue()))
                                 ? Instruction::SExt
                                 : Instruction::ZExt;
        auto *VPC =
            new VPWidenCastRecipe(Instruction::CastOps(ExtOpcode), A, TruncTy);
        if (auto *UnderlyingExt = R.getOperand(0)->getUnderlyingValue()) {
          // UnderlyingExt has distinct return type, used to retain legacy cost.
          VPC->setUnderlyingValue(UnderlyingExt);
        }
        VPC->insertBefore(&R);
        Trunc->replaceAllUsesWith(VPC);
      } else if (ATy->getScalarSizeInBits() > TruncTy->getScalarSizeInBits()) {
        auto *VPC = new VPWidenCastRecipe(Instruction::Trunc, A, TruncTy);
        VPC->insertBefore(&R);
        Trunc->replaceAllUsesWith(VPC);
      }
    }
#ifndef NDEBUG
    // Verify that the cached type info is for both A and its users is still
    // accurate by comparing it to freshly computed types.
    VPTypeAnalysis TypeInfo2(
        R.getParent()->getPlan()->getCanonicalIV()->getScalarType(),
        TypeInfo.getContext());
    assert(TypeInfo.inferScalarType(A) == TypeInfo2.inferScalarType(A));
    for (VPUser *U : A->users()) {
      auto *R = dyn_cast<VPRecipeBase>(U);
      if (!R)
        continue;
      for (VPValue *VPV : R->definedValues())
        assert(TypeInfo.inferScalarType(VPV) == TypeInfo2.inferScalarType(VPV));
    }
#endif
  }

  // Simplify (X && Y) || (X && !Y) -> X.
  // TODO: Split up into simpler, modular combines: (X && Y) || (X && Z) into X
  // && (Y || Z) and (X || !X) into true. This requires queuing newly created
  // recipes to be visited during simplification.
  VPValue *X, *Y, *X1, *Y1;
  if (match(&R,
            m_c_BinaryOr(m_LogicalAnd(m_VPValue(X), m_VPValue(Y)),
                         m_LogicalAnd(m_VPValue(X1), m_Not(m_VPValue(Y1))))) &&
      X == X1 && Y == Y1) {
    R.getVPSingleValue()->replaceAllUsesWith(X);
    return;
  }

  if (match(&R, m_c_Mul(m_VPValue(A), m_SpecificInt(1))))
    return R.getVPSingleValue()->replaceAllUsesWith(A);
}

/// Try to simplify the recipes in \p Plan.
static void simplifyRecipes(VPlan &Plan, LLVMContext &Ctx) {
  ReversePostOrderTraversal<VPBlockDeepTraversalWrapper<VPBlockBase *>> RPOT(
      Plan.getEntry());
  VPTypeAnalysis TypeInfo(Plan.getCanonicalIV()->getScalarType(), Ctx);
  for (VPBasicBlock *VPBB : VPBlockUtils::blocksOnly<VPBasicBlock>(RPOT)) {
    for (VPRecipeBase &R : make_early_inc_range(*VPBB)) {
      simplifyRecipe(R, TypeInfo);
    }
  }
}

void VPlanTransforms::truncateToMinimalBitwidths(
    VPlan &Plan, const MapVector<Instruction *, uint64_t> &MinBWs,
    LLVMContext &Ctx) {
#ifndef NDEBUG
  // Count the processed recipes and cross check the count later with MinBWs
  // size, to make sure all entries in MinBWs have been handled.
  unsigned NumProcessedRecipes = 0;
#endif
  // Keep track of created truncates, so they can be re-used. Note that we
  // cannot use RAUW after creating a new truncate, as this would could make
  // other uses have different types for their operands, making them invalidly
  // typed.
  DenseMap<VPValue *, VPWidenCastRecipe *> ProcessedTruncs;
  VPTypeAnalysis TypeInfo(Plan.getCanonicalIV()->getScalarType(), Ctx);
  VPBasicBlock *PH = Plan.getEntry();
  for (VPBasicBlock *VPBB : VPBlockUtils::blocksOnly<VPBasicBlock>(
           vp_depth_first_deep(Plan.getVectorLoopRegion()))) {
    for (VPRecipeBase &R : make_early_inc_range(*VPBB)) {
      if (!isa<VPWidenRecipe, VPWidenCastRecipe, VPReplicateRecipe,
               VPWidenSelectRecipe, VPWidenLoadRecipe>(&R))
        continue;

      VPValue *ResultVPV = R.getVPSingleValue();
      auto *UI = cast_or_null<Instruction>(ResultVPV->getUnderlyingValue());
      unsigned NewResSizeInBits = MinBWs.lookup(UI);
      if (!NewResSizeInBits)
        continue;

#ifndef NDEBUG
      NumProcessedRecipes++;
#endif
      // If the value wasn't vectorized, we must maintain the original scalar
      // type. Skip those here, after incrementing NumProcessedRecipes. Also
      // skip casts which do not need to be handled explicitly here, as
      // redundant casts will be removed during recipe simplification.
      if (isa<VPReplicateRecipe, VPWidenCastRecipe>(&R)) {
#ifndef NDEBUG
        // If any of the operands is a live-in and not used by VPWidenRecipe or
        // VPWidenSelectRecipe, but in MinBWs, make sure it is counted as
        // processed as well. When MinBWs is currently constructed, there is no
        // information about whether recipes are widened or replicated and in
        // case they are reciplicated the operands are not truncated. Counting
        // them them here ensures we do not miss any recipes in MinBWs.
        // TODO: Remove once the analysis is done on VPlan.
        for (VPValue *Op : R.operands()) {
          if (!Op->isLiveIn())
            continue;
          auto *UV = dyn_cast_or_null<Instruction>(Op->getUnderlyingValue());
          if (UV && MinBWs.contains(UV) && !ProcessedTruncs.contains(Op) &&
              all_of(Op->users(), [](VPUser *U) {
                return !isa<VPWidenRecipe, VPWidenSelectRecipe>(U);
              })) {
            // Add an entry to ProcessedTruncs to avoid counting the same
            // operand multiple times.
            ProcessedTruncs[Op] = nullptr;
            NumProcessedRecipes += 1;
          }
        }
#endif
        continue;
      }

      Type *OldResTy = TypeInfo.inferScalarType(ResultVPV);
      unsigned OldResSizeInBits = OldResTy->getScalarSizeInBits();
      assert(OldResTy->isIntegerTy() && "only integer types supported");
      (void)OldResSizeInBits;

      auto *NewResTy = IntegerType::get(Ctx, NewResSizeInBits);

      // Any wrapping introduced by shrinking this operation shouldn't be
      // considered undefined behavior. So, we can't unconditionally copy
      // arithmetic wrapping flags to VPW.
      if (auto *VPW = dyn_cast<VPRecipeWithIRFlags>(&R))
        VPW->dropPoisonGeneratingFlags();

      using namespace llvm::VPlanPatternMatch;
      if (OldResSizeInBits != NewResSizeInBits &&
          !match(&R, m_Binary<Instruction::ICmp>(m_VPValue(), m_VPValue()))) {
        // Extend result to original width.
        auto *Ext =
            new VPWidenCastRecipe(Instruction::ZExt, ResultVPV, OldResTy);
        Ext->insertAfter(&R);
        ResultVPV->replaceAllUsesWith(Ext);
        Ext->setOperand(0, ResultVPV);
        assert(OldResSizeInBits > NewResSizeInBits && "Nothing to shrink?");
      } else
        assert(
            match(&R, m_Binary<Instruction::ICmp>(m_VPValue(), m_VPValue())) &&
            "Only ICmps should not need extending the result.");

      assert(!isa<VPWidenStoreRecipe>(&R) && "stores cannot be narrowed");
      if (isa<VPWidenLoadRecipe>(&R))
        continue;

      // Shrink operands by introducing truncates as needed.
      unsigned StartIdx = isa<VPWidenSelectRecipe>(&R) ? 1 : 0;
      for (unsigned Idx = StartIdx; Idx != R.getNumOperands(); ++Idx) {
        auto *Op = R.getOperand(Idx);
        unsigned OpSizeInBits =
            TypeInfo.inferScalarType(Op)->getScalarSizeInBits();
        if (OpSizeInBits == NewResSizeInBits)
          continue;
        assert(OpSizeInBits > NewResSizeInBits && "nothing to truncate");
        auto [ProcessedIter, IterIsEmpty] =
            ProcessedTruncs.insert({Op, nullptr});
        VPWidenCastRecipe *NewOp =
            IterIsEmpty
                ? new VPWidenCastRecipe(Instruction::Trunc, Op, NewResTy)
                : ProcessedIter->second;
        R.setOperand(Idx, NewOp);
        if (!IterIsEmpty)
          continue;
        ProcessedIter->second = NewOp;
        if (!Op->isLiveIn()) {
          NewOp->insertBefore(&R);
        } else {
          PH->appendRecipe(NewOp);
#ifndef NDEBUG
          auto *OpInst = dyn_cast<Instruction>(Op->getLiveInIRValue());
          bool IsContained = MinBWs.contains(OpInst);
          NumProcessedRecipes += IsContained;
#endif
        }
      }
    }
  }

  assert(MinBWs.size() == NumProcessedRecipes &&
         "some entries in MinBWs haven't been processed");
}

void VPlanTransforms::optimize(VPlan &Plan, ScalarEvolution &SE) {
  removeRedundantCanonicalIVs(Plan);
  removeRedundantInductionCasts(Plan);

  simplifyRecipes(Plan, SE.getContext());
  legalizeAndOptimizeInductions(Plan, SE);
  removeDeadRecipes(Plan);

  createAndOptimizeReplicateRegions(Plan);

  removeRedundantExpandSCEVRecipes(Plan);
  mergeBlocksIntoPredecessors(Plan);
}

// Add a VPActiveLaneMaskPHIRecipe and related recipes to \p Plan and replace
// the loop terminator with a branch-on-cond recipe with the negated
// active-lane-mask as operand. Note that this turns the loop into an
// uncountable one. Only the existing terminator is replaced, all other existing
// recipes/users remain unchanged, except for poison-generating flags being
// dropped from the canonical IV increment. Return the created
// VPActiveLaneMaskPHIRecipe.
//
// The function uses the following definitions:
//
//  %TripCount = DataWithControlFlowWithoutRuntimeCheck ?
//    calculate-trip-count-minus-VF (original TC) : original TC
//  %IncrementValue = DataWithControlFlowWithoutRuntimeCheck ?
//     CanonicalIVPhi : CanonicalIVIncrement
//  %StartV is the canonical induction start value.
//
// The function adds the following recipes:
//
// vector.ph:
//   %TripCount = calculate-trip-count-minus-VF (original TC)
//       [if DataWithControlFlowWithoutRuntimeCheck]
//   %EntryInc = canonical-iv-increment-for-part %StartV
//   %EntryALM = active-lane-mask %EntryInc, %TripCount
//
// vector.body:
//   ...
//   %P = active-lane-mask-phi [ %EntryALM, %vector.ph ], [ %ALM, %vector.body ]
//   ...
//   %InLoopInc = canonical-iv-increment-for-part %IncrementValue
//   %ALM = active-lane-mask %InLoopInc, TripCount
//   %Negated = Not %ALM
//   branch-on-cond %Negated
//
static VPActiveLaneMaskPHIRecipe *addVPLaneMaskPhiAndUpdateExitBranch(
    VPlan &Plan, bool DataAndControlFlowWithoutRuntimeCheck) {
  VPRegionBlock *TopRegion = Plan.getVectorLoopRegion();
  VPBasicBlock *EB = TopRegion->getExitingBasicBlock();
  auto *CanonicalIVPHI = Plan.getCanonicalIV();
  VPValue *StartV = CanonicalIVPHI->getStartValue();

  auto *CanonicalIVIncrement =
      cast<VPInstruction>(CanonicalIVPHI->getBackedgeValue());
  // TODO: Check if dropping the flags is needed if
  // !DataAndControlFlowWithoutRuntimeCheck.
  CanonicalIVIncrement->dropPoisonGeneratingFlags();
  DebugLoc DL = CanonicalIVIncrement->getDebugLoc();
  // We can't use StartV directly in the ActiveLaneMask VPInstruction, since
  // we have to take unrolling into account. Each part needs to start at
  //   Part * VF
  auto *VecPreheader = cast<VPBasicBlock>(TopRegion->getSinglePredecessor());
  VPBuilder Builder(VecPreheader);

  // Create the ActiveLaneMask instruction using the correct start values.
  VPValue *TC = Plan.getTripCount();

  VPValue *TripCount, *IncrementValue;
  if (!DataAndControlFlowWithoutRuntimeCheck) {
    // When the loop is guarded by a runtime overflow check for the loop
    // induction variable increment by VF, we can increment the value before
    // the get.active.lane mask and use the unmodified tripcount.
    IncrementValue = CanonicalIVIncrement;
    TripCount = TC;
  } else {
    // When avoiding a runtime check, the active.lane.mask inside the loop
    // uses a modified trip count and the induction variable increment is
    // done after the active.lane.mask intrinsic is called.
    IncrementValue = CanonicalIVPHI;
    TripCount = Builder.createNaryOp(VPInstruction::CalculateTripCountMinusVF,
                                     {TC}, DL);
  }
  auto *EntryIncrement = Builder.createOverflowingOp(
      VPInstruction::CanonicalIVIncrementForPart, {StartV}, {false, false}, DL,
      "index.part.next");

  // Create the active lane mask instruction in the VPlan preheader.
  auto *EntryALM =
      Builder.createNaryOp(VPInstruction::ActiveLaneMask, {EntryIncrement, TC},
                           DL, "active.lane.mask.entry");

  // Now create the ActiveLaneMaskPhi recipe in the main loop using the
  // preheader ActiveLaneMask instruction.
  auto LaneMaskPhi = new VPActiveLaneMaskPHIRecipe(EntryALM, DebugLoc());
  LaneMaskPhi->insertAfter(CanonicalIVPHI);

  // Create the active lane mask for the next iteration of the loop before the
  // original terminator.
  VPRecipeBase *OriginalTerminator = EB->getTerminator();
  Builder.setInsertPoint(OriginalTerminator);
  auto *InLoopIncrement =
      Builder.createOverflowingOp(VPInstruction::CanonicalIVIncrementForPart,
                                  {IncrementValue}, {false, false}, DL);
  auto *ALM = Builder.createNaryOp(VPInstruction::ActiveLaneMask,
                                   {InLoopIncrement, TripCount}, DL,
                                   "active.lane.mask.next");
  LaneMaskPhi->addOperand(ALM);

  // Replace the original terminator with BranchOnCond. We have to invert the
  // mask here because a true condition means jumping to the exit block.
  auto *NotMask = Builder.createNot(ALM, DL);
  Builder.createNaryOp(VPInstruction::BranchOnCond, {NotMask}, DL);
  OriginalTerminator->eraseFromParent();
  return LaneMaskPhi;
}

/// Collect all VPValues representing a header mask through the (ICMP_ULE,
/// WideCanonicalIV, backedge-taken-count) pattern.
/// TODO: Introduce explicit recipe for header-mask instead of searching
/// for the header-mask pattern manually.
static SmallVector<VPValue *> collectAllHeaderMasks(VPlan &Plan) {
  SmallVector<VPValue *> WideCanonicalIVs;
  auto *FoundWidenCanonicalIVUser =
      find_if(Plan.getCanonicalIV()->users(),
              [](VPUser *U) { return isa<VPWidenCanonicalIVRecipe>(U); });
  assert(count_if(Plan.getCanonicalIV()->users(),
                  [](VPUser *U) { return isa<VPWidenCanonicalIVRecipe>(U); }) <=
             1 &&
         "Must have at most one VPWideCanonicalIVRecipe");
  if (FoundWidenCanonicalIVUser != Plan.getCanonicalIV()->users().end()) {
    auto *WideCanonicalIV =
        cast<VPWidenCanonicalIVRecipe>(*FoundWidenCanonicalIVUser);
    WideCanonicalIVs.push_back(WideCanonicalIV);
  }

  // Also include VPWidenIntOrFpInductionRecipes that represent a widened
  // version of the canonical induction.
  VPBasicBlock *HeaderVPBB = Plan.getVectorLoopRegion()->getEntryBasicBlock();
  for (VPRecipeBase &Phi : HeaderVPBB->phis()) {
    auto *WidenOriginalIV = dyn_cast<VPWidenIntOrFpInductionRecipe>(&Phi);
    if (WidenOriginalIV && WidenOriginalIV->isCanonical())
      WideCanonicalIVs.push_back(WidenOriginalIV);
  }

  // Walk users of wide canonical IVs and collect to all compares of the form
  // (ICMP_ULE, WideCanonicalIV, backedge-taken-count).
  SmallVector<VPValue *> HeaderMasks;
  for (auto *Wide : WideCanonicalIVs) {
    for (VPUser *U : SmallVector<VPUser *>(Wide->users())) {
      auto *HeaderMask = dyn_cast<VPInstruction>(U);
      if (!HeaderMask || !vputils::isHeaderMask(HeaderMask, Plan))
        continue;

      assert(HeaderMask->getOperand(0) == Wide &&
             "WidenCanonicalIV must be the first operand of the compare");
      HeaderMasks.push_back(HeaderMask);
    }
  }
  return HeaderMasks;
}

void VPlanTransforms::addActiveLaneMask(
    VPlan &Plan, bool UseActiveLaneMaskForControlFlow,
    bool DataAndControlFlowWithoutRuntimeCheck) {
  assert((!DataAndControlFlowWithoutRuntimeCheck ||
          UseActiveLaneMaskForControlFlow) &&
         "DataAndControlFlowWithoutRuntimeCheck implies "
         "UseActiveLaneMaskForControlFlow");

  auto FoundWidenCanonicalIVUser =
      find_if(Plan.getCanonicalIV()->users(),
              [](VPUser *U) { return isa<VPWidenCanonicalIVRecipe>(U); });
  assert(FoundWidenCanonicalIVUser &&
         "Must have widened canonical IV when tail folding!");
  auto *WideCanonicalIV =
      cast<VPWidenCanonicalIVRecipe>(*FoundWidenCanonicalIVUser);
  VPSingleDefRecipe *LaneMask;
  if (UseActiveLaneMaskForControlFlow) {
    LaneMask = addVPLaneMaskPhiAndUpdateExitBranch(
        Plan, DataAndControlFlowWithoutRuntimeCheck);
  } else {
    VPBuilder B = VPBuilder::getToInsertAfter(WideCanonicalIV);
    LaneMask = B.createNaryOp(VPInstruction::ActiveLaneMask,
                              {WideCanonicalIV, Plan.getTripCount()}, nullptr,
                              "active.lane.mask");
  }

  // Walk users of WideCanonicalIV and replace all compares of the form
  // (ICMP_ULE, WideCanonicalIV, backedge-taken-count) with an
  // active-lane-mask.
  for (VPValue *HeaderMask : collectAllHeaderMasks(Plan))
    HeaderMask->replaceAllUsesWith(LaneMask);
}

/// Add a VPEVLBasedIVPHIRecipe and related recipes to \p Plan and
/// replaces all uses except the canonical IV increment of
/// VPCanonicalIVPHIRecipe with a VPEVLBasedIVPHIRecipe. VPCanonicalIVPHIRecipe
/// is used only for loop iterations counting after this transformation.
///
/// The function uses the following definitions:
///  %StartV is the canonical induction start value.
///
/// The function adds the following recipes:
///
/// vector.ph:
/// ...
///
/// vector.body:
/// ...
/// %EVLPhi = EXPLICIT-VECTOR-LENGTH-BASED-IV-PHI [ %StartV, %vector.ph ],
///                                               [ %NextEVLIV, %vector.body ]
/// %VPEVL = EXPLICIT-VECTOR-LENGTH %EVLPhi, original TC
/// ...
/// %NextEVLIV = add IVSize (cast i32 %VPEVVL to IVSize), %EVLPhi
/// ...
///
bool VPlanTransforms::tryAddExplicitVectorLength(VPlan &Plan) {
  VPBasicBlock *Header = Plan.getVectorLoopRegion()->getEntryBasicBlock();
  // The transform updates all users of inductions to work based on EVL, instead
  // of the VF directly. At the moment, widened inductions cannot be updated, so
  // bail out if the plan contains any.
  bool ContainsWidenInductions = any_of(Header->phis(), [](VPRecipeBase &Phi) {
    return isa<VPWidenIntOrFpInductionRecipe, VPWidenPointerInductionRecipe>(
        &Phi);
  });
  // FIXME: Remove this once we can transform (select header_mask, true_value,
  // false_value) into vp.merge.
  bool ContainsOutloopReductions =
      any_of(Header->phis(), [&](VPRecipeBase &Phi) {
        auto *R = dyn_cast<VPReductionPHIRecipe>(&Phi);
        return R && !R->isInLoop();
      });
  if (ContainsWidenInductions || ContainsOutloopReductions)
    return false;

  auto *CanonicalIVPHI = Plan.getCanonicalIV();
  VPValue *StartV = CanonicalIVPHI->getStartValue();

  // Create the ExplicitVectorLengthPhi recipe in the main loop.
  auto *EVLPhi = new VPEVLBasedIVPHIRecipe(StartV, DebugLoc());
  EVLPhi->insertAfter(CanonicalIVPHI);
  auto *VPEVL = new VPInstruction(VPInstruction::ExplicitVectorLength,
                                  {EVLPhi, Plan.getTripCount()});
  VPEVL->insertBefore(*Header, Header->getFirstNonPhi());

  auto *CanonicalIVIncrement =
      cast<VPInstruction>(CanonicalIVPHI->getBackedgeValue());
  VPSingleDefRecipe *OpVPEVL = VPEVL;
  if (unsigned IVSize = CanonicalIVPHI->getScalarType()->getScalarSizeInBits();
      IVSize != 32) {
    OpVPEVL = new VPScalarCastRecipe(IVSize < 32 ? Instruction::Trunc
                                                 : Instruction::ZExt,
                                     OpVPEVL, CanonicalIVPHI->getScalarType());
    OpVPEVL->insertBefore(CanonicalIVIncrement);
  }
  auto *NextEVLIV =
      new VPInstruction(Instruction::Add, {OpVPEVL, EVLPhi},
                        {CanonicalIVIncrement->hasNoUnsignedWrap(),
                         CanonicalIVIncrement->hasNoSignedWrap()},
                        CanonicalIVIncrement->getDebugLoc(), "index.evl.next");
  NextEVLIV->insertBefore(CanonicalIVIncrement);
  EVLPhi->addOperand(NextEVLIV);

  for (VPValue *HeaderMask : collectAllHeaderMasks(Plan)) {
    for (VPUser *U : collectUsersRecursively(HeaderMask)) {
      VPRecipeBase *NewRecipe = nullptr;
      auto *CurRecipe = dyn_cast<VPRecipeBase>(U);
      if (!CurRecipe)
        continue;

      auto GetNewMask = [&](VPValue *OrigMask) -> VPValue * {
        assert(OrigMask && "Unmasked recipe when folding tail");
        return HeaderMask == OrigMask ? nullptr : OrigMask;
      };
      if (auto *MemR = dyn_cast<VPWidenMemoryRecipe>(CurRecipe)) {
        VPValue *NewMask = GetNewMask(MemR->getMask());
        if (auto *L = dyn_cast<VPWidenLoadRecipe>(MemR))
          NewRecipe = new VPWidenLoadEVLRecipe(L, VPEVL, NewMask);
        else if (auto *S = dyn_cast<VPWidenStoreRecipe>(MemR))
          NewRecipe = new VPWidenStoreEVLRecipe(S, VPEVL, NewMask);
        else
          llvm_unreachable("unsupported recipe");
      } else if (auto *RedR = dyn_cast<VPReductionRecipe>(CurRecipe)) {
        NewRecipe = new VPReductionEVLRecipe(RedR, VPEVL,
                                             GetNewMask(RedR->getCondOp()));
      }

      if (NewRecipe) {
        [[maybe_unused]] unsigned NumDefVal = NewRecipe->getNumDefinedValues();
        assert(NumDefVal == CurRecipe->getNumDefinedValues() &&
               "New recipe must define the same number of values as the "
               "original.");
        assert(
            NumDefVal <= 1 &&
            "Only supports recipes with a single definition or without users.");
        NewRecipe->insertBefore(CurRecipe);
        if (isa<VPSingleDefRecipe, VPWidenLoadEVLRecipe>(NewRecipe)) {
          VPValue *CurVPV = CurRecipe->getVPSingleValue();
          CurVPV->replaceAllUsesWith(NewRecipe->getVPSingleValue());
        }
        CurRecipe->eraseFromParent();
      }
    }
    recursivelyDeleteDeadRecipes(HeaderMask);
  }
  // Replace all uses of VPCanonicalIVPHIRecipe by
  // VPEVLBasedIVPHIRecipe except for the canonical IV increment.
  CanonicalIVPHI->replaceAllUsesWith(EVLPhi);
  CanonicalIVIncrement->setOperand(0, CanonicalIVPHI);
  // TODO: support unroll factor > 1.
  Plan.setUF(1);
  return true;
}

void VPlanTransforms::dropPoisonGeneratingRecipes(
    VPlan &Plan, function_ref<bool(BasicBlock *)> BlockNeedsPredication) {
  // Collect recipes in the backward slice of `Root` that may generate a poison
  // value that is used after vectorization.
  SmallPtrSet<VPRecipeBase *, 16> Visited;
  auto collectPoisonGeneratingInstrsInBackwardSlice([&](VPRecipeBase *Root) {
    SmallVector<VPRecipeBase *, 16> Worklist;
    Worklist.push_back(Root);

    // Traverse the backward slice of Root through its use-def chain.
    while (!Worklist.empty()) {
      VPRecipeBase *CurRec = Worklist.back();
      Worklist.pop_back();

      if (!Visited.insert(CurRec).second)
        continue;

      // Prune search if we find another recipe generating a widen memory
      // instruction. Widen memory instructions involved in address computation
      // will lead to gather/scatter instructions, which don't need to be
      // handled.
      if (isa<VPWidenMemoryRecipe>(CurRec) ||
          isa<EPIVPWidenMemoryRecipe>(CurRec) ||
          isa<VPInterleaveRecipe>(CurRec) ||
          isa<VPScalarIVStepsRecipe>(CurRec) || isa<VPHeaderPHIRecipe>(CurRec))
        continue;

      // This recipe contributes to the address computation of a widen
      // load/store. If the underlying instruction has poison-generating flags,
      // drop them directly.
      if (auto *RecWithFlags = dyn_cast<VPRecipeWithIRFlags>(CurRec)) {
        VPValue *A, *B;
        using namespace llvm::VPlanPatternMatch;
        // Dropping disjoint from an OR may yield incorrect results, as some
        // analysis may have converted it to an Add implicitly (e.g. SCEV used
        // for dependence analysis). Instead, replace it with an equivalent Add.
        // This is possible as all users of the disjoint OR only access lanes
        // where the operands are disjoint or poison otherwise.
        if (match(RecWithFlags, m_BinaryOr(m_VPValue(A), m_VPValue(B))) &&
            RecWithFlags->isDisjoint()) {
          VPBuilder Builder(RecWithFlags);
          VPInstruction *New = Builder.createOverflowingOp(
              Instruction::Add, {A, B}, {false, false},
              RecWithFlags->getDebugLoc());
          New->setUnderlyingValue(RecWithFlags->getUnderlyingValue());
          RecWithFlags->replaceAllUsesWith(New);
          RecWithFlags->eraseFromParent();
          CurRec = New;
        } else
          RecWithFlags->dropPoisonGeneratingFlags();
      } else {
        Instruction *Instr = dyn_cast_or_null<Instruction>(
            CurRec->getVPSingleValue()->getUnderlyingValue());
        (void)Instr;
        assert((!Instr || !Instr->hasPoisonGeneratingFlags()) &&
               "found instruction with poison generating flags not covered by "
               "VPRecipeWithIRFlags");
      }

      // Add new definitions to the worklist.
      for (VPValue *operand : CurRec->operands())
        if (VPRecipeBase *OpDef = operand->getDefiningRecipe())
          Worklist.push_back(OpDef);
    }
  });

  // Traverse all the recipes in the VPlan and collect the poison-generating
  // recipes in the backward slice starting at the address of a VPWidenRecipe or
  // VPInterleaveRecipe.
  auto Iter = vp_depth_first_deep(Plan.getEntry());
  for (VPBasicBlock *VPBB : VPBlockUtils::blocksOnly<VPBasicBlock>(Iter)) {
    for (VPRecipeBase &Recipe : *VPBB) {
      if (auto *WidenRec = dyn_cast<VPWidenMemoryRecipe>(&Recipe)) {
        Instruction &UnderlyingInstr = WidenRec->getIngredient();
        VPRecipeBase *AddrDef = WidenRec->getAddr()->getDefiningRecipe();
        if (AddrDef && WidenRec->isConsecutive() &&
            BlockNeedsPredication(UnderlyingInstr.getParent()))
          collectPoisonGeneratingInstrsInBackwardSlice(AddrDef);
      } else if (auto *WidenRec = dyn_cast<EPIVPWidenMemoryRecipe>(&Recipe)) {
        Instruction &UnderlyingInstr = WidenRec->getIngredient();
        VPRecipeBase *AddrDef = WidenRec->getAddr()->getDefiningRecipe();
        if (AddrDef && WidenRec->isConsecutive() &&
            BlockNeedsPredication(UnderlyingInstr.getParent()))
          collectPoisonGeneratingInstrsInBackwardSlice(AddrDef);
      } else if (auto *InterleaveRec = dyn_cast<VPInterleaveRecipe>(&Recipe)) {
        VPRecipeBase *AddrDef = InterleaveRec->getAddr()->getDefiningRecipe();
        if (AddrDef) {
          // Check if any member of the interleave group needs predication.
          const InterleaveGroup<Instruction> *InterGroup =
              InterleaveRec->getInterleaveGroup();
          bool NeedPredication = false;
          for (int I = 0, NumMembers = InterGroup->getNumMembers();
               I < NumMembers; ++I) {
            Instruction *Member = InterGroup->getMember(I);
            if (Member)
              NeedPredication |= BlockNeedsPredication(Member->getParent());
          }

          if (NeedPredication)
            collectPoisonGeneratingInstrsInBackwardSlice(AddrDef);
        }
      }
    }
  }
}

static bool allParentsVisited(VPBlockBase *VPB,
                              SmallPtrSetImpl<VPBlockBase *> &Visited) {
  return std::all_of(VPB->getPredecessors().begin(),
                     VPB->getPredecessors().end(),
                     [&](VPBlockBase *P) { return Visited.contains(P); });
}

static VPValue *combineSelects(VPInstruction *LHS, VPInstruction *RHS) {
  assert(LHS->getOpcode() == Instruction::Select &&
         RHS->getOpcode() == Instruction::Select);

  auto IsZeroValue = [](VPValue *X) {
    if (const Value *UV = X->getUnderlyingValue()) {
      const Constant *C = dyn_cast<Constant>(UV);
      return C && C->isZeroValue();
    }
    return false;
  };
  auto YIsNotX = [](VPValue *X, VPValue *Y) {
    return (isa<VPInstruction>(Y) &&
            cast<VPInstruction>(Y)->getOpcode() == VPInstruction::Not &&
            cast<VPInstruction>(Y)->getOperand(0) == X);
  };

  // or(
  //   select(a, b, false),
  //   select(a, not(b), false),
  // ) == a
  // or(
  //   select(a, not(b), false),
  //   select(a, b, false),
  // ) == a
  if (LHS->getOperand(0) == RHS->getOperand(0) &&
      (YIsNotX(LHS->getOperand(1), RHS->getOperand(1)) ||
       YIsNotX(RHS->getOperand(1), LHS->getOperand(1))) &&
      IsZeroValue(LHS->getOperand(2)) && IsZeroValue(RHS->getOperand(2))) {
    return LHS->getOperand(0);
  }
  // or(
  //   select(a, b, false),
  //   select(not(a), b, false),
  // ) == b
  // or(
  //   select(not(a), b, false),
  //   select(a, b, false),
  // ) == b
  if (LHS->getOperand(1) == RHS->getOperand(1) &&
      (YIsNotX(LHS->getOperand(0), RHS->getOperand(0)) ||
       YIsNotX(RHS->getOperand(0), LHS->getOperand(0))) &&
      IsZeroValue(LHS->getOperand(2)) && IsZeroValue(RHS->getOperand(2))) {
    return LHS->getOperand(1);
  }

  return nullptr;
}

static VPValue *optimizeBlockMask(SmallVectorImpl<VPValue *> &OldOps) {
  if (OldOps.size() == 1 || all_equal(OldOps))
    return OldOps[0];

  if (all_of(OldOps, [&](VPValue *V) -> bool {
        VPRecipeBase *R = V->getDefiningRecipe();
        return R && !isa<VPBlockMaskRecipe>(R);
      })) {
    SmallVector<VPValue *, 4> NewOps;
    SmallSet<unsigned, 4> Ignore;
    for (unsigned I = 0; I < OldOps.size(); I++) {
      if (Ignore.contains(I))
        continue;

      VPValue *NewOp = OldOps[I];
      if (auto *Select1 =
              dyn_cast<VPInstruction>(OldOps[I]->getDefiningRecipe());
          Select1 && Select1->getOpcode() == Instruction::Select) {
        for (unsigned J = I + 1; J < OldOps.size(); J++) {
          if (auto *Select2 =
                  dyn_cast<VPInstruction>(OldOps[J]->getDefiningRecipe());
              Select2 && Select2->getOpcode() == Instruction::Select) {
            VPValue *Combine = combineSelects(Select1, Select2);
            if (Combine) {
              NewOp = Combine;
              Ignore.insert(J);
              break;
            }
          }
        }
      }

      NewOps.push_back(NewOp);
    }

    if (NewOps.size() != OldOps.size()) {
      return optimizeBlockMask(NewOps);
    }
  }

  return new VPBlockMaskRecipe(OldOps);
}

static void createMasksForRegion(VPRegionBlock *VPRB, VPlanTransformsDTO &DTO,
                                 bool IsTailFoldingEnabled = false,
                                 bool IsVectorLoopRegion = false) {
  VPlan *Plan = VPRB->getPlan();
  SmallPtrSet<VPBlockBase *, 16> Visited;
  std::list<VPBlockBase *> Worklist;

  auto AddToWorklist = [&](VPBlockBase *VPB) {
    if (allParentsVisited(VPB, Visited))
      Worklist.push_back(VPB);
  };

  Worklist.push_back(VPRB->getEntry());
  while (!Worklist.empty()) {
    VPBlockBase *VPB = Worklist.front();
    Worklist.pop_front();

    assert(!Visited.contains(VPB) && "Block already visited!");
    Visited.insert(VPB);

    if (auto *InnerVPRB = dyn_cast<VPRegionBlock>(VPB)) {
      createMasksForRegion(InnerVPRB, DTO);
      assert(VPB->getNumSuccessors() == 1);
      AddToWorklist(VPB->getSingleSuccessor());
      // Set the exiting mask for this region block the same as the entry one.
      DTO.MaskForEdge[{VPB, VPB->getSingleSuccessor()}] =
          DTO.MaskForEdge[{VPB->getSinglePredecessor(), VPB}];
      continue;
    }
    auto *VPBB = cast<VPBasicBlock>(VPB);

    // Calculate and store entry mask.
    VPValue *EntryMask = nullptr;
    if (VPBB == VPRB->getEntryBasicBlock()) {
      if (IsVectorLoopRegion) {
        VPCanonicalIVPHIRecipe *IVRecipe = Plan->getCanonicalIV();
        if (IsTailFoldingEnabled) {
          auto *IV = new VPWidenCanonicalIVRecipe(IVRecipe);
          auto NewInsertionPoint = VPBB->getFirstNonPhi();
          VPBB->insert(IV, NewInsertionPoint);

          VPBuilder VPlanBuilder(VPBB);
          VPlanBuilder.setInsertPoint(VPBB, NewInsertionPoint);
          VPValue *BTC = Plan->getOrCreateBackedgeTakenCount();
          EntryMask = VPlanBuilder.createICmp(CmpInst::ICMP_ULE, IV, BTC);
        } else {
          LLVMContext &Context = IVRecipe->getScalarType()->getContext();
          EntryMask = Plan->getOrAddLiveIn(ConstantInt::getTrue(Context));
        }
      } else {
        // This is the header of an inner loop.
        VPBasicBlock *PreheaderVPBB = VPRB->getPreheaderVPBB();
        VPValue *OuterMask = DTO.MaskForEdge[{PreheaderVPBB, VPRB}];
        VPWidenPHIRecipe *MaskPHI = new VPWidenPHIRecipe(nullptr);
        MaskPHI->addIncoming(OuterMask, PreheaderVPBB);
        // NOTE: the value incoming from the loop latch will be added when
        // visiting the exiting block of the region.
        VPBB->insert(MaskPHI, VPBB->getFirstNonPhi());
        EntryMask = MaskPHI;
      }
    } else {
      SmallVector<VPValue *, 4> Ops;
      for (auto *Predecessor : VPBB->getPredecessors())
        Ops.push_back(DTO.MaskForEdge[{Predecessor, VPBB}]);

      VPValue *BlockMask = optimizeBlockMask(Ops);
      VPRecipeBase *BlockMaskR = BlockMask->getDefiningRecipe();
      if (isa_and_present<VPBlockMaskRecipe>(BlockMaskR)) {
        if (VPBB->empty())
          VPBB->appendRecipe(BlockMaskR);
        else
          VPBB->insert(BlockMaskR, VPBB->getFirstNonPhi());
      }
      EntryMask = BlockMask;
    }
    DTO.MaskForBlock[VPBB] = EntryMask;

    // Calculate and store exit mask(s).
    VPValue *ExitCond = nullptr;
    VPRecipeBase *Term = VPBB->getTerminator();
    if (auto *VPI = dyn_cast_if_present<VPInstruction>(Term)) {
      switch (VPI->getOpcode()) {
      default:
        llvm_unreachable("Unexpected terminator.");
        break;
      case VPInstruction::BranchOnCond:
        ExitCond = VPI->getOperand(0);
        break;
      case VPInstruction::BranchOnCount: {
        // BranchOnCount can only be found in the loop latch of the vector loop
        // region, but the edge masks exiting from this block are of no
        // interest, i.e. there is no need to calculate them.
        assert(IsVectorLoopRegion && VPBB->isExiting());
        break;
      }
      }
    }
    if (!ExitCond) {
      VPBlockBase *Successor = VPBB->getSingleSuccessor();
      if (!Successor) {
        assert(VPBB->isExiting() && IsVectorLoopRegion && Worklist.empty());
        return;
      }
      DTO.MaskForEdge[{VPBB, Successor}] = EntryMask;
      AddToWorklist(Successor);
    } else {
      if (PreserveUniformBranching &&
          vputils::isUniformAfterVectorization(ExitCond)) {
        // Successors will inherit this block mask, no need create new ones.
        assert(!VPBB->isExiting());
        for (auto *Successor : VPBB->getSuccessors()) {
          DTO.MaskForEdge[{VPBB, Successor}] = EntryMask;
          AddToWorklist(Successor);
        }
        DTO.UniformBranches.insert(Term);
        UniformBranchesPreserved++;
        continue;
      }

      DebugLoc DL = Term->getDebugLoc();
      VPBuilder VPlanBuilder(VPBB);
      VPlanBuilder.setInsertPoint(VPBB, Term->getIterator());
      VPValue *ExitCondNot = VPlanBuilder.createNot(ExitCond, DL);

      if (VPBB->isExiting()) {
        assert(VPBB->getNumSuccessors() == 0 &&
               "Exiting block of a region can't have successors.");
        assert(!IsVectorLoopRegion);
        VPValue *OuterMask = DTO.MaskForEdge[{VPRB->getPreheaderVPBB(), VPRB}];
        VPValue *False = Plan->getOrAddLiveIn(
            ConstantInt::getFalse(ExitCond->getUnderlyingValue()->getType()));
        VPValue *And =
            VPlanBuilder.createSelect(ExitCondNot, OuterMask, False, DL);

        auto *MaskPHI =
            cast<VPWidenPHIRecipe>(DTO.MaskForBlock[VPRB->getEntry()]);
        MaskPHI->addIncoming(And, VPBB);

        assert(Worklist.empty());
        return;
      }

      assert(VPBB->getNumSuccessors() == 2 &&
             "Found VP basic block with a conditional branching but a number "
             "of successors different than 2.");
      VPBlockBase *TrueSuccessor = VPBB->getSuccessors()[0];
      VPBlockBase *FalseSuccessor = VPBB->getSuccessors()[1];
      if (EntryMask) {
        VPValue *False = Plan->getOrAddLiveIn(
            ConstantInt::getFalse(ExitCond->getUnderlyingValue()->getType()));
        DTO.MaskForEdge[{VPBB, TrueSuccessor}] =
            VPlanBuilder.createSelect(EntryMask, ExitCond, False, DL);
        DTO.MaskForEdge[{VPBB, FalseSuccessor}] =
            VPlanBuilder.createSelect(EntryMask, ExitCondNot, False, DL);
      } else {
        DTO.MaskForEdge[{VPBB, TrueSuccessor}] = ExitCond;
        DTO.MaskForEdge[{VPBB, FalseSuccessor}] = ExitCondNot;
      }
      AddToWorklist(TrueSuccessor);
      AddToWorklist(FalseSuccessor);
    }
  }
}

void VPlanTransforms::createBlocksMasks(VPlanPtr &Plan, VPlanTransformsDTO &DTO,
                                        bool IsTailFoldingEnabled) {
  createMasksForRegion(Plan->getVectorLoopRegion(), DTO, IsTailFoldingEnabled,
                       /* IsVectorLoopRegion */ true);
}

// TODO: Loop Blending (see WFV paper).
bool VPlanTransforms::replacePHIsWithBlendRecipes(VPlanPtr &Plan,
                                                  VPlanTransformsDTO &DTO) {
  bool NewBasicBlocksCreated = false;

  ReversePostOrderTraversal<VPBlockDeepTraversalWrapper<VPBlockBase *>> RPOT(
      Plan->getEntry());
  for (auto *VPBB : VPBlockUtils::blocksOnly<VPBasicBlock>(RPOT)) {
    if (auto *P = VPBB->getEnclosingLoopRegion();
        P && P->getEntryBasicBlock() == VPBB)
      continue;

    MapVector<VPWidenPHIRecipe *, VPRecipeBase *> ReplacePHIWithBlendRecipe;
    for (auto &VPPhi : VPBB->phis()) {
      auto *VPWPhi = dyn_cast<VPWidenPHIRecipe>(&VPPhi);
      if (!VPWPhi)
        continue;

      // If all incoming values are equal, the incoming VPValue can be used
      // directly instead of creating a new VPBlendRecipe.
      if (llvm::all_equal(VPWPhi->operands())) {
        ReplacePHIWithBlendRecipe.insert(
            {VPWPhi, VPWPhi->getOperand(0)->getDefiningRecipe()});
        continue;
      }

      unsigned NumIncoming = VPWPhi->getNumOperands();
      // If only there is an incoming value, use it as operand for the blend.
      if (NumIncoming == 1) {
        assert((DTO.MaskForEdge[{VPWPhi->getIncomingBlock(0), VPBB}] ==
                DTO.MaskForBlock[VPBB]) &&
               "Full mask expected.");
        SmallVector<VPValue *, 1> Ops = {VPWPhi->getIncomingValue(0)};
        VPBlendRecipe *Blend = new VPBlendRecipe(Ops);
        ReplacePHIWithBlendRecipe.insert({VPWPhi, Blend});
        continue;
      }

      SmallVector<VPValue *, 4> ValuesWithMasks;
      DenseMap<VPValue *, SmallVector<VPBasicBlock *, 2>> InMasksToBlocks;
      DenseMap<VPBasicBlock *, VPValue *> InBlocksToValues;
      for (unsigned In = 0; In < NumIncoming; In++) {
        VPValue *InValue = VPWPhi->getIncomingValue(In);
        VPBasicBlock *InBlock = VPWPhi->getIncomingBlock(In);
        VPValue *InMask = DTO.MaskForEdge[{InBlock, VPBB}];
        assert(InMask && "Missing mask for edge.");

        ValuesWithMasks.push_back(InValue);
        if (In > 0)
          ValuesWithMasks.push_back(InMask);

        if (!InMasksToBlocks.contains(InMask)) {
          SmallVector<VPBasicBlock *, 2> Blocks;
          InMasksToBlocks.insert(std::make_pair(InMask, Blocks));
        }
        InMasksToBlocks[InMask].push_back(InBlock);

        InBlocksToValues.insert(std::make_pair(InBlock, InValue));
      }

      // Uniform branching needs special handling: it may happen that the
      // mask for all incoming blocks is the same, in which case
      // transforming the phi in a select is incorrect.
      if (InMasksToBlocks.size() == 1)
        continue;

      // One mask for each incoming value: transform the phi in a blend.
      if (InMasksToBlocks.size() == NumIncoming) {
        VPBlendRecipe *Blend = new VPBlendRecipe(ValuesWithMasks);
        ReplacePHIWithBlendRecipe.insert({VPWPhi, Blend});
        continue;
      }

      // Some masks are equal, but not all. In this case, a new basic block is
      // inserted between this VPBB and all incoming blocks with the same mask.
      // In this new block a phi is created, picking the actual value coming out
      // of the previous control flow, and the phi itself will be used as
      // incoming value in the new blend recipe.
      ValuesWithMasks.clear();
      for (auto [Idx, MB] : enumerate(InMasksToBlocks)) {
        auto [Mask, Blocks] = MB;
        VPValue *InValue = nullptr;
        if (Blocks.size() > 1) {
          NewBasicBlocksCreated = true;

          VPWidenPHIRecipe *NewPHI = new VPWidenPHIRecipe();
          VPBasicBlock *NewVPBB = new VPBasicBlock("uniform.phi");
          NewVPBB->setParent(VPBB->getParent());
          NewVPBB->appendRecipe(NewPHI);
          VPBlockUtils::connectBlocks(NewVPBB, VPBB);

          for (VPBasicBlock *InBlock : Blocks) {
            VPBlockUtils::disconnectBlocks(InBlock, VPBB);
            VPBlockUtils::connectBlocks(InBlock, NewVPBB);

            NewPHI->addIncoming(InBlocksToValues[InBlock], InBlock);
          }

          InValue = NewPHI;
        } else {
          InValue = InBlocksToValues[Blocks[0]];
        }

        // Skip first as expected by VPBlendRecipe.

        ValuesWithMasks.push_back(InValue);
        if (Idx > 0)
          ValuesWithMasks.push_back(Mask);
      }

      VPBlendRecipe *Blend = new VPBlendRecipe(ValuesWithMasks);
      ReplacePHIWithBlendRecipe.insert({VPWPhi, Blend});
    }

    // Insert the blend recipes in the same order they have been created.
    auto IP = VPBB->getFirstNonPhi();
    for (auto [PHI, Recipe] : ReplacePHIWithBlendRecipe)
      replaceRecipe(PHI, Recipe, &*IP);
  }

  return NewBasicBlocksCreated;
}

static void linearizeRange(VPBlockBase *Entry, VPBlockBase *Exiting,
                           VPPostDominatorTree &VPPostDomTree,
                           VPlanTransformsDTO &DTO) {
  SmallPtrSet<VPBlockBase *, 16> Visited;
  std::list<VPBlockBase *> Worklist;
  Worklist.push_back(Entry);

  while (!Worklist.empty()) {
    VPBlockBase *VPB = Worklist.front();
    Worklist.pop_front();

    assert(!Visited.contains(VPB) && "Block already visited!");
    Visited.insert(VPB);

    // Last block of the range will have it's predecessors already modified and
    // should not change its successor(s): no further action required.
    if (VPB == Exiting) {
      assert(Worklist.empty());
      return;
    }

    if (auto *InnerVPRB = dyn_cast<VPRegionBlock>(VPB)) {
      linearizeRange(InnerVPRB->getEntry(), InnerVPRB->getExiting(),
                     VPPostDomTree, DTO);
      VPBlockBase *Successor = VPB->getSingleSuccessor();
      assert(Successor && "Violated VPRegionBlock SESE property.");
      assert(Successor->getSinglePredecessor() &&
             Successor->getSinglePredecessor() == VPB);
      // Let's push the VPRegionBlock Single Exit block at the front of the
      // worklist, so that no predecessor/successor update is necessary.
      Worklist.push_front(Successor);
      continue;
    }
    auto *VPBB = cast<VPBasicBlock>(VPB);

    switch (VPBB->getNumSuccessors()) {
    case 0: {
      llvm_unreachable("Only exiting blocks may not have any successor.");
    }
    case 1: {
      VPBlockBase *Successor = VPBB->getSingleSuccessor();
      // When only a single successor is present and the worklist is empty, add
      // the successor to the wroklist even if not all of its parents have been
      // allready visited, because if that's the case, it means at least one of
      // the parents does not belong to the range being analyzed.
      if (allParentsVisited(Successor, Visited) || Worklist.empty()) {
        if (isa<VPRegionBlock>(Successor)) {
          assert(Successor != Exiting &&
                 "The exiting block of a range should not be a region.");
          assert(Successor->getSinglePredecessor() &&
                 Successor->getSinglePredecessor() == VPBB);
          // Push the region at the front of the worklist, so that its SESE
          // property is preserved and no predecessor/successor update is
          // needed.
          Worklist.push_front(Successor);
          continue;
        }

        assert(isa<VPBasicBlock>(Successor));
        Worklist.push_back(Successor);
      }
      break;
    }
    case 2: {
      VPRecipeBase *Term = VPBB->getTerminator();
      assert(Term);
      if (DTO.UniformBranches.contains(Term)) {
        VPBlockBase *TrueSuccessor = VPBB->getSuccessors()[0];
        VPBlockBase *FalseSuccessor = VPBB->getSuccessors()[1];
        VPBlockBase *Exiting = VPPostDomTree.findNearestCommonDominator(
            TrueSuccessor, FalseSuccessor);

        linearizeRange(TrueSuccessor, Exiting, VPPostDomTree, DTO);
        linearizeRange(FalseSuccessor, Exiting, VPPostDomTree, DTO);

        // Now the Exiting block is the one that has to be analysed next: push
        // it at the front of the worklist, since its predecessors already have
        // been updated.
        Worklist.push_front(Exiting);
        continue;
      }
      Term->eraseFromParent();
      for (auto *Successor : VPBB->getSuccessors()) {
        // NOTE: only blocks with a single successor can be predecessors of a
        // VPRegionBlock.
        assert(!isa<VPRegionBlock>(Successor));
        if (allParentsVisited(Successor, Visited)) {
          Worklist.push_back(Successor);
        }
      }
      break;
    }
    default:
      llvm_unreachable("Unexpected number of successors!");
    }

    // Delete old predecessor/successor relationships.
    for (auto *Successor : VPB->getSuccessors())
      VPBlockUtils::disconnectBlocks(VPB, Successor);

    // Create new predecessor/successor relationships.
    assert(!Worklist.empty());
    VPBlockBase *NewSuccessor = Worklist.front();
    VPBlockUtils::connectBlocks(VPB, NewSuccessor);
  }
}

void VPlanTransforms::CFGLinearization(VPlanPtr &Plan,
                                       VPlanTransformsDTO &DTO) {
  VPPostDominatorTree VPPostDomTree;
  VPPostDomTree.recalculate(*Plan);
  linearizeRange(Plan->getVectorLoopRegion()->getEntry(),
                 Plan->getVectorLoopRegion()->getExiting(), VPPostDomTree, DTO);
}

void VPlanTransforms::handleVPWidenPHIRecipes(
    VPlanPtr &Plan, LoopVectorizationLegality *LVL, ScalarEvolution &SE,
    function_ref<bool(PHINode *)> IsInLoopReduction,
    function_ref<bool(const RecurrenceDescriptor &RdxDesc)>
        UseOrderedReductions) {
  ReversePostOrderTraversal<VPBlockDeepTraversalWrapper<VPBlockBase *>> RPOT(
      Plan->getEntry());
  for (VPBasicBlock *VPBB : VPBlockUtils::blocksOnly<VPBasicBlock>(RPOT)) {
    MapVector<VPRecipeBase *, VPRecipeBase *> NewRecipes;
    for (VPRecipeBase &VPR : VPBB->phis()) {
      if (auto *VPPhi = dyn_cast<VPWidenPHIRecipe>(&VPR)) {
        auto *Phi = cast_if_present<PHINode>(VPPhi->getUnderlyingValue());
        if (!Phi)
          // If the recipe does not have an underlying value, it means it was
          // not generated during plan creation, but by a following
          // transformation: no further work of this recipe is needed.
          continue;

        VPRecipeBase *NewRecipe = nullptr;
        if (const auto *ID = LVL->getIntOrFpInductionDescriptor(Phi)) {
          VPValue *Start = Plan->getOrAddLiveIn(ID->getStartValue());
          VPValue *Step =
              vputils::getOrCreateVPValueForSCEVExpr(*Plan, ID->getStep(), SE);
          NewRecipe = new VPWidenIntOrFpInductionRecipe(
              Phi, Start, Step, *ID, /* EVLRecipe */ nullptr);
        } else if (const auto *ID = LVL->getPointerInductionDescriptor(Phi)) {
          VPValue *Start = Plan->getOrAddLiveIn(ID->getStartValue());
          VPValue *Step =
              vputils::getOrCreateVPValueForSCEVExpr(*Plan, ID->getStep(), SE);
          // NOTE: IsScalarAfterVectorization hard coded to false, since there
          // is no cost model for VPlan native path yet + no scalar VF is
          // expected to be used.
          NewRecipe = new VPWidenPointerInductionRecipe(
              Phi, Start, Step, *ID, /*IsScalarAfterVectorization*/ false);
        } else if (LVL->isReductionVariable(Phi)) {
          const RecurrenceDescriptor &RdxDesc =
              LVL->getReductionVars().find(Phi)->second;
          NewRecipe = new VPReductionPHIRecipe(
              Phi, RdxDesc, *VPPhi->getOperand(0), IsInLoopReduction(Phi),
              UseOrderedReductions(RdxDesc));
          NewRecipe->addOperand(VPPhi->getOperand(1));
        } else if (LVL->isFixedOrderRecurrence(Phi)) {
          NewRecipe =
              new VPFirstOrderRecurrencePHIRecipe(Phi, *VPPhi->getOperand(0));
          NewRecipe->addOperand(VPPhi->getOperand(1));
        } else {
          continue;
        }
        NewRecipes.insert(std::make_pair(&VPR, NewRecipe));
      }
    }
    for (auto [Old, New] : NewRecipes)
      replaceRecipe(Old, New);
  }
}

void VPlanTransforms::adjustRecipesForReductions(VPlanPtr &Plan,
                                                 LoopVectorizationLegality *LVL,
                                                 VPlanTransformsDTO &DTO,
                                                 bool IsTailFoldingEnabled) {
  // Remove invariant stores inside the loop; a single store with the final
  // reduction value will be added to the exit block.
  ReversePostOrderTraversal<VPBlockDeepTraversalWrapper<VPBlockBase *>> RPOT(
      Plan->getVectorLoopRegion()->getEntry());
  for (VPBasicBlock *VPBB : VPBlockUtils::blocksOnly<VPBasicBlock>(RPOT)) {
    if (VPBB->getEnclosingLoopRegion() != Plan->getVectorLoopRegion())
      break;
    for (VPRecipeBase &VPR : make_early_inc_range(*VPBB)) {
      if (auto *VPI = dyn_cast<VPInstruction>(&VPR)) {
        auto *UI = cast_if_present<Instruction>(
            VPI->getVPSingleValue()->getUnderlyingValue());
        if (isa_and_nonnull<StoreInst>(UI) &&
            LVL->isInvariantAddressOfReduction(
                cast<StoreInst>(UI)->getPointerOperand())) {
          VPI->eraseFromParent();
        }
      }
    }
  }

  for (VPRecipeBase &R :
       Plan->getVectorLoopRegion()->getEntryBasicBlock()->phis()) {
    auto *PhiR = dyn_cast<VPReductionPHIRecipe>(&R);
    if (!PhiR || !PhiR->isInLoop())
      continue;

    const RecurrenceDescriptor &RdxDesc = PhiR->getRecurrenceDescriptor();
    RecurKind Kind = RdxDesc.getRecurrenceKind();
    assert(!RecurrenceDescriptor::isAnyOfRecurrenceKind(Kind) &&
           "AnyOf reductions are not allowed for in-loop reductions");

    // Collect the chain of "link" recipes for the reduction starting at PhiR.
    SetVector<VPSingleDefRecipe *> Worklist;
    Worklist.insert(PhiR);
    for (unsigned I = 0; I != Worklist.size(); ++I) {
      VPSingleDefRecipe *Cur = Worklist[I];
      for (VPUser *U : Cur->users()) {
        auto *UserRecipe = dyn_cast<VPSingleDefRecipe>(U);
        if (!UserRecipe) {
          assert(isa<VPLiveOut>(U) &&
                 "U must either be a VPSingleDef or VPLiveOut");
          continue;
        }
        Worklist.insert(UserRecipe);
      }
    }

    // Visit operation "Links" along the reduction chain top-down starting from
    // the phi until LoopExitValue. We keep track of the previous item
    // (PreviousLink) to tell which of the two operands of a Link will remain
    // scalar and which will be reduced. For minmax by select(cmp), Link will be
    // the select instructions. Blend recipes of in-loop reduction phi's  will
    // get folded to their non-phi operand, as the reduction recipe handles the
    // condition directly.
    VPSingleDefRecipe *PreviousLink = PhiR; // Aka Worklist[0].
    for (VPSingleDefRecipe *CurrentLink : Worklist.getArrayRef().drop_front()) {
      auto *VPInst = dyn_cast<VPInstruction>(CurrentLink);
      if (!VPInst)
        llvm_unreachable("Only VPInstructions excpected here!");

      Instruction *CurrentLinkI = CurrentLink->getUnderlyingInstr();
      unsigned int Opcode = VPInst->getOpcode();
      assert(Opcode == CurrentLinkI->getOpcode() && "Mismatching op codes!");

      VPValue *VecOp = nullptr;
      // Recognize a call to the llvm.fmuladd intrinsic.
      if (Kind == RecurKind::FMulAdd) {
        assert(
            RecurrenceDescriptor::isFMulAddIntrinsic(CurrentLinkI) &&
            "Expected instruction to be a call to the llvm.fmuladd intrinsic");
        assert(Opcode == Instruction::Call &&
               CurrentLink->getOperand(2) == PreviousLink &&
               "expected a call where the previous link is the added operand");

        // If the instruction is a call to the llvm.fmuladd intrinsic then we
        // need to create an fmul recipe (multiplying the first two operands of
        // the fmuladd together) to use as the vector operand for the fadd
        // reduction.
        VPInstruction *FMulRecipe = new VPInstruction(
            Instruction::FMul,
            {CurrentLink->getOperand(0), CurrentLink->getOperand(1)},
            CurrentLinkI->getFastMathFlags());
        FMulRecipe->insertBefore(CurrentLink);
        VecOp = FMulRecipe;
      } else {
        auto *Blend = dyn_cast<VPBlendRecipe>(CurrentLink);
        if (PhiR->isInLoop() && Blend) {
          assert(Blend->getNumIncomingValues() == 2 &&
                 "Blend must have 2 incoming values");
          if (Blend->getIncomingValue(0) == PhiR)
            Blend->replaceAllUsesWith(Blend->getIncomingValue(1));
          else {
            assert(Blend->getIncomingValue(1) == PhiR &&
                   "PhiR must be an operand of the blend");
            Blend->replaceAllUsesWith(Blend->getIncomingValue(0));
          }
          continue;
        }

        // Index of the first operand which holds a non-mask vector operand.
        unsigned IndexOfFirstOperand = 0;
        if (RecurrenceDescriptor::isMinMaxRecurrenceKind(Kind)) {
          if (Opcode == Instruction::ICmp || Opcode == Instruction::FCmp) {
            continue;
          }
          assert(Opcode == Instruction::Select && "Must be a select recipe.");
          IndexOfFirstOperand = 1;
        }
        // Note that for non-commutable operands (cmp-selects), the semantics of
        // the cmp-select are captured in the recurrence kind.
        unsigned VecOpId =
            CurrentLink->getOperand(IndexOfFirstOperand) == PreviousLink
                ? IndexOfFirstOperand + 1
                : IndexOfFirstOperand;
        VecOp = CurrentLink->getOperand(VecOpId);
        assert(VecOp != PreviousLink &&
               CurrentLink->getOperand(CurrentLink->getNumOperands() - 1 -
                                       (VecOpId - IndexOfFirstOperand)) ==
                   PreviousLink &&
               "PreviousLink must be the operand other than VecOp");
      }

      VPSingleDefRecipe *RedRecipe = new VPReductionRecipe(
          RdxDesc, CurrentLinkI, PreviousLink, VecOp,
          DTO.MaskForBlock[CurrentLink->getParent()], PhiR->isOrdered());
      replaceRecipe(CurrentLink, RedRecipe);
      PreviousLink = RedRecipe;
    }
  }

  for (VPRecipeBase &VPR :
       Plan->getVectorLoopRegion()->getEntryBasicBlock()->phis()) {
    VPReductionPHIRecipe *VPRedPhi = dyn_cast<VPReductionPHIRecipe>(&VPR);
    if (!VPRedPhi)
      continue;

    const RecurrenceDescriptor &RdxDesc = VPRedPhi->getRecurrenceDescriptor();
    // Adjust AnyOf reductions; replace the reduction phi for the selected value
    // with a boolean reduction phi node to check if the condition is true in
    // any iteration. The final value is selected by the final
    // ComputeReductionResult.
    if (RecurrenceDescriptor::isAnyOfRecurrenceKind(
            RdxDesc.getRecurrenceKind())) {
      auto *SelectIt = find_if(VPRedPhi->users(), [](VPUser *U) {
        return isa<VPWidenSelectRecipe>(U) ||
               (isa<VPInstruction>(U) &&
                cast<VPInstruction>(U)->getOpcode() == Instruction::Select);
      });
      assert(SelectIt != VPRedPhi->user_end());
      auto *Select = cast<VPRecipeBase>(*SelectIt);
      VPValue *Cmp = Select->getOperand(0);
      // If the compare is checking the reduction PHI node, adjust it to check
      // the start value.
      if (VPRecipeBase *CmpR = Cmp->getDefiningRecipe()) {
        for (unsigned I = 0; I != CmpR->getNumOperands(); ++I)
          if (CmpR->getOperand(I) == VPRedPhi)
            CmpR->setOperand(I, VPRedPhi->getStartValue());
      }
      // If the true value of the select is the reduction phi, the new value is
      // selected if the negated condition is true in any iteration.
      if (Select->getOperand(1) == VPRedPhi) {
        auto *CmpNot = new VPInstruction(VPInstruction::Not, {Cmp});
        CmpNot->insertBefore(Select);
        Cmp = CmpNot;
      }
      auto *VPIOr = new VPInstruction(Instruction::Or, {VPRedPhi, Cmp});
      VPIOr->insertAfter(Select);
      Select->getVPSingleValue()->replaceAllUsesWith(VPIOr);
      // Convert the reduction phi to operate on bools.
      VPRedPhi->setOperand(0, Plan->getOrAddLiveIn(ConstantInt::getFalse(
                                  LVL->getLoop()->getHeader()->getContext())));
    }

    // If tail is folded by masking, introduce selects between the phi
    // and the live-out instruction of each reduction, at the beginning of the
    // dedicated latch block.
    VPValue *Red = VPRedPhi->getBackedgeValue();
    VPValue *NewExitingVPV = Red;
    if (!VPRedPhi->isInLoop() && IsTailFoldingEnabled) {
      VPRecipeBase *RedRecipe = Red->getDefiningRecipe();
      VPBasicBlock *Parent = RedRecipe->getParent();
      VPValue *Cond = DTO.MaskForBlock[Parent];

      VPInstruction *Merge =
          VPRedPhi->getStartValue()
                  ->getLiveInIRValue()
                  ->getType()
                  ->isFloatingPointTy()
              ? new VPInstruction(VPInstruction::Merge, {Cond, Red, VPRedPhi},
                                  RdxDesc.getFastMathFlags())
              : new VPInstruction(VPInstruction::Merge, {Cond, Red, VPRedPhi});

      for (auto &VPR : reverse(*Parent)) {
        if (VPR.isPhi()) {
          Merge->insertBefore(&*Parent->getFirstNonPhi());
          break;
        }
        if (&VPR == Cond->getDefiningRecipe() || &VPR == RedRecipe) {
          Merge->insertAfter(&VPR);
          break;
        }
      }
      Red->replaceUsesWithIf(Merge, [](VPUser &U, unsigned) {
        return isa<VPInstruction>(&U) &&
               cast<VPInstruction>(&U)->getOpcode() ==
                   VPInstruction::ComputeReductionResult;
      });
      // Update reduction PHI incoming value.
      VPRedPhi->setOperand(1, Merge);

      NewExitingVPV = Merge;
    }

    // TODO: At the moment ComputeReductionResult also drives creation of the
    // bc.merge.rdx phi nodes, hence it needs to be created unconditionally here
    // even for in-loop reductions, until the reduction resume value handling is
    // also modeled in VPlan.
    auto *FinalReductionResult = new VPInstruction(
        VPInstruction::ComputeReductionResult, {VPRedPhi, NewExitingVPV});
    auto *MiddleBLock =
        cast<VPBasicBlock>(Plan->getVectorLoopRegion()->getSingleSuccessor());
    MiddleBLock->insert(FinalReductionResult, MiddleBLock->getFirstNonPhi());
    Red->replaceUsesWithIf(FinalReductionResult, [](VPUser &User, unsigned) {
      return isa<VPLiveOut>(&User);
    });
  }

  VPlanTransforms::clearReductionWrapFlags(*Plan);
}

bool VPlanTransforms::adjustRecipesForFORs(VPlanPtr &Plan) {
  VPDominatorTree VPDT;
  VPDT.recalculate(*Plan);

  SmallVector<VPFirstOrderRecurrencePHIRecipe *> RecurrencePhis;
  for (VPRecipeBase &R :
       Plan->getVectorLoopRegion()->getEntryBasicBlock()->phis()) {
    if (auto *FOR = dyn_cast<VPFirstOrderRecurrencePHIRecipe>(&R))
      RecurrencePhis.push_back(FOR);
  }
  for (VPFirstOrderRecurrencePHIRecipe *FOR : RecurrencePhis) {
    SmallPtrSet<VPFirstOrderRecurrencePHIRecipe *, 4> SeenPhis;
    VPRecipeBase *Previous = &FOR->getBackedgeRecipe();
    // Fixed-order recurrences do not contain cycles, so this loop is
    // guaranteed to terminate.
    while (auto *PrevPhi =
               dyn_cast_if_present<VPFirstOrderRecurrencePHIRecipe>(Previous)) {
      assert(PrevPhi->getParent() == FOR->getParent());
      assert(SeenPhis.insert(PrevPhi).second);
      Previous = &PrevPhi->getBackedgeRecipe();
    }

    if (!sinkRecurrenceUsersAfterPrevious(FOR, Previous, VPDT))
      return false;

    // Introduce a recipe to combine the incoming and previous values of a
    // fixed-order recurrence.
    auto *RecurSplice =
        new VPInstruction(VPInstruction::FirstOrderRecurrenceSplice,
                          {FOR, FOR->getBackedgeValue()});
    if (isa<VPHeaderPHIRecipe>(Previous))
      RecurSplice->insertBefore(&*Previous->getParent()->getFirstNonPhi());
    else
      RecurSplice->insertAfter(Previous);

    FOR->replaceAllUsesWith(RecurSplice);
    // Set the first operand of RecurSplice to FOR again, after replacing
    // all users.
    RecurSplice->setOperand(0, FOR);
  }

  return true;
}

void VPlanTransforms::VPInstructionsToVPRecipes(VPlanPtr &Plan,
                                                const TargetLibraryInfo &TLI,
                                                VPlanTransformsDTO &DTO) {
  ReversePostOrderTraversal<VPBlockDeepTraversalWrapper<VPBlockBase *>> RPOT(
      Plan->getEntry());
  for (VPBasicBlock *VPBB : VPBlockUtils::blocksOnly<VPBasicBlock>(RPOT)) {
    VPValue *BlockMask = DTO.MaskForBlock[VPBB];
    VPRecipeBase *Term = VPBB->getTerminator();
    auto EndIter = Term ? Term->getIterator() : VPBB->end();
    // Introduce each ingredient into VPlan.
    for (VPRecipeBase &Ingredient :
         make_early_inc_range(make_range(VPBB->begin(), EndIter))) {
      if (!isa<VPInstruction>(&Ingredient))
        continue;

      Instruction *Inst = cast_if_present<Instruction>(
          Ingredient.getVPSingleValue()->getUnderlyingValue());
      if (!Inst)
        // If the VPInstruction does not have an underlying value, it is
        // assumed this new recipe was added by a previous transformation and
        // that it does not need to be replaced by another recipe.
        continue;
      assert(!isa<PHINode>(Inst) && "phis should have been handled already");

      // Create VPWidenMemoryInstructionRecipe for loads and stores.
      VPRecipeBase *NewRecipe = nullptr;
      VPRecipeBase *InsertBefore = nullptr;
      if (LoadInst *Load = dyn_cast<LoadInst>(Inst)) {
        NewRecipe = new VPWidenLoadRecipe(
            *Load, Ingredient.getOperand(0), BlockMask /*Mask*/,
            false /*Consecutive*/, false /*Reverse*/, Load->getDebugLoc());
      } else if (StoreInst *Store = dyn_cast<StoreInst>(Inst)) {
        NewRecipe = new VPWidenStoreRecipe(
            *Store, Ingredient.getOperand(1), Ingredient.getOperand(0),
            BlockMask /*Mask*/, false /*Consecutive*/, false /*Reverse*/,
            Store->getDebugLoc());
      } else if (GetElementPtrInst *GEP = dyn_cast<GetElementPtrInst>(Inst)) {
        NewRecipe = new VPWidenGEPRecipe(GEP, Ingredient.operands());
      } else if (CallInst *CI = dyn_cast<CallInst>(Inst)) {
        Intrinsic::ID ID = getVectorIntrinsicIDForCall(CI, &TLI);
        switch (ID) {
        case Intrinsic::assume:
        case Intrinsic::experimental_noalias_scope_decl:
        case Intrinsic::lifetime_end:
        case Intrinsic::lifetime_start:
        case Intrinsic::pseudoprobe:
        case Intrinsic::sideeffect:
          NewRecipe = new VPReplicateRecipe(Inst, Ingredient.operands(),
                                            /*IsUniform=*/false, BlockMask);
          break;
        default:
          NewRecipe = new VPWidenCallRecipe(
              CI, Ingredient.operands(), getVectorIntrinsicIDForCall(CI, &TLI),
              CI->getDebugLoc());
          break;
        }
      } else if (SelectInst *SI = dyn_cast<SelectInst>(Inst)) {
        NewRecipe = new VPWidenSelectRecipe(*SI, Ingredient.operands());
      } else if (auto *CI = dyn_cast<CastInst>(Inst)) {
        if (isa<TruncInst>(CI)) {
          if (auto *IVPhi = dyn_cast<VPWidenIntOrFpInductionRecipe>(
                  Ingredient.getOperand(0))) {
            NewRecipe = new VPWidenIntOrFpInductionRecipe(
                IVPhi->getPHINode(), IVPhi->getStartValue(),
                IVPhi->getStepValue(), IVPhi->getInductionDescriptor(),
                cast<TruncInst>(
                    Ingredient.getVPSingleValue()->getUnderlyingValue()),
                /*EVLRecipe*/ nullptr);
            InsertBefore = &*IVPhi->getParent()->getFirstNonPhi();
          }
        }
        if (!NewRecipe)
          NewRecipe = new VPWidenCastRecipe(
              CI->getOpcode(), Ingredient.getOperand(0), CI->getType(), *CI);
      } else {
        switch (Inst->getOpcode()) {
        case Instruction::SDiv:
        case Instruction::UDiv:
        case Instruction::SRem:
        case Instruction::URem: {
          // If not provably safe, use a select to form a safe divisor before
          // widening the div/rem operation itself.  Otherwise fall through to
          // general handling below.
          if (!isSafeToSpeculativelyExecute(Inst)) {
            SmallVector<VPValue *> Ops(Ingredient.operands());
            assert(BlockMask &&
                   "A valid mask is needed for division instructions");
            VPValue *One = Plan->getOrAddLiveIn(
                ConstantInt::get(Inst->getType(), 1u, false));
            auto *SafeRHS =
                new VPInstruction(Instruction::Select, {BlockMask, Ops[1], One},
                                  Inst->getDebugLoc());
            SafeRHS->insertBefore(&Ingredient);
            Ops[1] = SafeRHS;
            NewRecipe =
                new VPWidenRecipe(*Inst, make_range(Ops.begin(), Ops.end()));
            break;
          }
          [[fallthrough]];
        }
        case Instruction::Add:
        case Instruction::And:
        case Instruction::AShr:
        case Instruction::FAdd:
        case Instruction::FCmp:
        case Instruction::FDiv:
        case Instruction::FMul:
        case Instruction::FNeg:
        case Instruction::FRem:
        case Instruction::FSub:
        case Instruction::ICmp:
        case Instruction::LShr:
        case Instruction::Mul:
        case Instruction::Or:
        case Instruction::Select:
        case Instruction::Shl:
        case Instruction::Sub:
        case Instruction::Xor:
        case Instruction::Freeze:
          NewRecipe = new VPWidenRecipe(*Inst, Ingredient.operands());
          break;
        default:
          NewRecipe = new VPReplicateRecipe(Inst, Ingredient.operands(),
                                            /*IsUniform*/ false, BlockMask);
          break;
        }
      }

      replaceRecipe(&Ingredient, NewRecipe, InsertBefore);
    }
  }
}

void VPlanTransforms::enableVectorPredication(VPlanPtr &Plan,
                                              const TargetLibraryInfo *TLI,
                                              ScalarEvolution &SE,
                                              VPlanTransformsDTO &DTO) {
  EPIVPWidenEVLRecipe *VPEVL = new EPIVPWidenEVLRecipe(Plan->getTripCount());
  EPIVPEVLPHIRecipe *PrevEVL = nullptr;

  ReversePostOrderTraversal<VPBlockDeepTraversalWrapper<VPBlockBase *>> RPOT(
      Plan->getEntry());
  for (VPBasicBlock *VPBB : VPBlockUtils::blocksOnly<VPBasicBlock>(RPOT)) {
    VPValue *BlockMask = DTO.MaskForBlock[VPBB];
    MapVector<VPRecipeBase *, VPRecipeBase *> NewRecipes;
    for (VPRecipeBase &VPRB : make_early_inc_range(*VPBB)) {
      switch (VPRB.getVPDefID()) {
      default:
        break;
      case VPDef::VPInstructionSC: {
        auto *VPInst = cast<VPInstruction>(&VPRB);
        switch (VPInst->getOpcode()) {
        default:
          break;
        case Instruction::ICmp: {
          if (VPInst->getPredicate() == CmpInst::ICMP_ULE &&
              VPInst->getParent() ==
                  Plan->getVectorLoopRegion()->getEntryBasicBlock() &&
              isa<VPWidenCanonicalIVRecipe>(VPInst->getOperand(0))) {
            VPRecipeBase *NewRecipe = new VPInstruction(
                VPInstruction::VPICmpULE,
                {VPInst->getOperand(0), VPInst->getOperand(1), VPEVL},
                VPInst->getDebugLoc());
            NewRecipes.insert(std::make_pair(VPInst, NewRecipe));
          }
          break;
        }
        case Instruction::Select: {
          VPRecipeBase *NewRecipe =
              new VPInstruction(VPInstruction::VPSelect,
                                {VPInst->getOperand(0), VPInst->getOperand(1),
                                 VPInst->getOperand(2), VPEVL},
                                VPInst->getDebugLoc());
          NewRecipes.insert(std::make_pair(VPInst, NewRecipe));
          break;
        }
        case Instruction::Or: {
          VPRecipeBase *NewRecipe = new VPInstruction(
              VPInstruction::VPOr,
              {VPInst->getOperand(0), VPInst->getOperand(1), VPEVL},
              VPInst->getDebugLoc());
          NewRecipes.insert(std::make_pair(VPInst, NewRecipe));
          break;
        }
        case Instruction::FMul: {
          VPRecipeBase *NewRecipe = new VPInstruction(
              VPInstruction::VPFMul,
              {VPInst->getOperand(0), VPInst->getOperand(1), BlockMask, VPEVL},
              VPInst->getDebugLoc());
          NewRecipes.insert(std::make_pair(VPInst, NewRecipe));
          break;
        }
        case VPInstruction::Not: {
          VPRecipeBase *NewRecipe = new VPInstruction(
              VPInstruction::VPNot, {VPInst->getOperand(0), VPEVL},
              VPInst->getDebugLoc());
          NewRecipes.insert(std::make_pair(VPInst, NewRecipe));
          break;
        }
        case VPInstruction::Merge: {
          VPInst->addOperand(VPEVL);

          // When predicating, the backedge value of the reduction PHI has to be
          // replaced with the result of this instruction.
          auto *VPRedPhi = cast<VPReductionPHIRecipe>(VPInst->getOperand(2));
          VPRedPhi->setOperand(1, VPInst->getVPSingleValue());

          break;
        }
        case VPInstruction::FirstOrderRecurrenceSplice: {
          if (!PrevEVL) {
            PrevEVL = new EPIVPEVLPHIRecipe(VPEVL);
            PrevEVL->insertBefore(VPInst->getOperand(0)->getDefiningRecipe());
          }

          VPRecipeBase *NewRecipe = new VPInstruction(
              VPInstruction::EPIFirstOrderRecurrenceSplice,
              {VPInst->getOperand(0), VPInst->getOperand(1), VPEVL, PrevEVL},
              VPInst->getDebugLoc());
          NewRecipes.insert(std::make_pair(VPInst, NewRecipe));
          break;
        }
        }

        break;
      }
      case VPDef::VPCanonicalIVPHISC: {
        auto *VPCIV = cast<VPCanonicalIVPHIRecipe>(&VPRB);
        auto *Increment = &VPCIV->getBackedgeRecipe();
        assert(isa_and_nonnull<VPInstruction>(Increment) &&
               cast<VPInstruction>(Increment)->getOpcode() == Instruction::Add);

        VPRecipeBase *NewRecipe =
            new VPInstruction(VPInstruction::EVLAdd, {VPCIV, VPEVL},
                              {/*HasNUW*/ false, /*HasNSW*/ false},
                              VPCIV->getDebugLoc(), "index.next");
        NewRecipes.insert(std::make_pair(Increment, NewRecipe));
        break;
      }
      case VPDef::VPWidenCanonicalIVSC:
      case VPDef::VPWidenIntOrFpInductionSC:
      case VPDef::VPVectorPointerSC:
        VPRB.addOperand(VPEVL);
        break;
      case VPDef::VPWidenLoadSC: {
        auto *VPWM = cast<VPWidenLoadRecipe>(&VPRB);
        Instruction &Inst = VPWM->getIngredient();
        std::optional<std::pair<VPValue *, VPValue *>> VPStridedValues;
        if (DTO.IsStrided.contains(&VPRB)) {
          // Retrieve the SCEV expression for the Stride in order to generate
          // VPExpandSCEVRecipe for both the BaseAddress and the Stride; these
          // two VPValue must then be passed to the
          // VPPredicatedWidenMemoryRecipe.
          const SCEVAddRecExpr *StrideSCEVExpr =
              DTO.SCEVAddRecExprForValue[VPWM->getAddr()->getUnderlyingValue()];
          assert(StrideSCEVExpr && "Missing SCEVAddRecExpr expression!");
          const SCEV *BaseAddress = StrideSCEVExpr->getStart();
          const SCEV *Stride = StrideSCEVExpr->getStepRecurrence(SE);
          assert(Stride &&
                 "Stride: failed to get step recurrence from SCEVExpr");

          VPValue *VPBaseAddress =
              vputils::getOrCreateVPValueForSCEVExpr(*Plan, BaseAddress, SE);
          VPValue *VPStride =
              vputils::getOrCreateVPValueForSCEVExpr(*Plan, Stride, SE);

          VPStridedValues =
              std::make_optional(std::make_pair(VPBaseAddress, VPStride));
        }
        VPRecipeBase *NewRecipe = new EPIVPWidenLoadRecipe(
            cast<LoadInst>(Inst), VPWM->getAddr(), VPWM->getMask(),
            VPWM->isConsecutive(), VPWM->isReverse(), VPStridedValues, VPEVL,
            Inst.getDebugLoc());
        NewRecipes.insert(std::make_pair(VPWM, NewRecipe));
        break;
      }
      case VPDef::VPWidenStoreSC: {
        auto *VPWM = cast<VPWidenStoreRecipe>(&VPRB);
        Instruction &Inst = VPWM->getIngredient();
        std::optional<std::pair<VPValue *, VPValue *>> VPStridedValues;
        if (DTO.IsStrided.contains(&VPRB)) {
          // Retrieve the SCEV expression for the Stride in order to generate
          // VPExpandSCEVRecipe for both the BaseAddress and the Stride; these
          // two VPValue must then be passed to the
          // VPPredicatedWidenMemoryRecipe.
          const SCEVAddRecExpr *StrideSCEVExpr =
              DTO.SCEVAddRecExprForValue[VPWM->getAddr()->getUnderlyingValue()];
          assert(StrideSCEVExpr && "Missing SCEVAddRecExpr expression!");
          const SCEV *BaseAddress = StrideSCEVExpr->getStart();
          const SCEV *Stride = StrideSCEVExpr->getStepRecurrence(SE);
          assert(Stride &&
                 "Stride: failed to get step recurrence from SCEVExpr");

          VPValue *VPBaseAddress =
              vputils::getOrCreateVPValueForSCEVExpr(*Plan, BaseAddress, SE);
          VPValue *VPStride =
              vputils::getOrCreateVPValueForSCEVExpr(*Plan, Stride, SE);

          VPStridedValues =
              std::make_optional(std::make_pair(VPBaseAddress, VPStride));
        }
        VPRecipeBase *NewRecipe = new EPIVPWidenStoreRecipe(
            cast<StoreInst>(Inst), VPWM->getAddr(), VPWM->getStoredValue(),
            VPWM->getMask(), VPWM->isConsecutive(), VPWM->isReverse(),
            VPStridedValues, VPEVL, Inst.getDebugLoc());
        NewRecipes.insert(std::make_pair(VPWM, NewRecipe));
        break;
      }
      case VPDef::VPWidenSC: {
        auto *VPW = cast<VPWidenRecipe>(&VPRB);
        Instruction *Inst = VPW->getUnderlyingInstr();
        if (Inst->getOpcode() != Instruction::Freeze) {
          VPRecipeBase *NewRecipe =
              new EPIVPWidenRecipe(*Inst, VPRB.operands(), BlockMask, VPEVL);
          NewRecipes.insert(std::make_pair(VPW, NewRecipe));
        }
        break;
      }
      case VPDef::VPWidenSelectSC: {
        auto *VPWS = cast<VPWidenSelectRecipe>(&VPRB);
        VPRecipeBase *NewRecipe = new EPIVPWidenSelectRecipe(
            *cast<SelectInst>(VPWS->getUnderlyingInstr()), VPRB.operands(),
            VPEVL);
        NewRecipes.insert(std::make_pair(VPWS, NewRecipe));
        break;
      }
      case VPDef::VPWidenCallSC: {
        auto *VPWC = cast<VPWidenCallRecipe>(&VPRB);
        auto *Inst = cast<CallInst>(VPWC->getUnderlyingInstr());
        Intrinsic::ID VPID = getVPVectorIntrinsicIDForCall(Inst, TLI);
        if (VPID != Intrinsic::not_intrinsic ||
            VFABI::isDeclareSimdFn(Inst->getCalledFunction())) {
          // FIXME: Adjust this like a regular VPWidenCallRecipe
          SmallVector<VPValue *, 4> Ops(VPRB.operands());
          Ops.pop_back(); // Remove function.
          VPRecipeBase *NewRecipe = new EPIVPWidenCallRecipe(
              *Inst, make_range(Ops.begin(), Ops.end()), VPID, BlockMask,
              VPEVL);
          NewRecipes.insert(std::make_pair(VPWC, NewRecipe));
        }
        break;
      }
      case VPDef::VPWidenCastSC: {
        auto *VPWC = cast<VPWidenCastRecipe>(&VPRB);
        Instruction *Inst = VPWC->getUnderlyingInstr();
        if (Inst->getOpcode() != Instruction::BitCast) {
          VPRecipeBase *NewRecipe =
              new EPIVPWidenRecipe(*Inst, VPRB.operands(), BlockMask, VPEVL);
          NewRecipes.insert(std::make_pair(VPWC, NewRecipe));
        }
        break;
      }
      case VPDef::VPBlendSC: {
        auto *VPB = cast<VPBlendRecipe>(&VPRB);
        VPRecipeBase *NewRecipe =
            new EPIVPBlendRecipe(to_vector(VPB->operands()), VPEVL);
        NewRecipes.insert(std::make_pair(VPB, NewRecipe));
        break;
      }
      case VPDef::VPReductionSC: {
        auto *VPRed = cast<VPReductionRecipe>(&VPRB);
        VPRecipeBase *NewRecipe = new EPIVPReductionRecipe(
            VPRed->getRecurrenceDescriptor(), VPRed->getUnderlyingInstr(),
            VPRed->getChainOp(), VPRed->getVecOp(), VPRed->getCondOp(), VPEVL,
            VPRed->isOrdered());
        NewRecipes.insert(std::make_pair(VPRed, NewRecipe));
        break;
      }
      case VPDef::VPBlockMaskSC: {
        auto *VPBlockMask = cast<VPBlockMaskRecipe>(&VPRB);
        SmallVector<VPValue *, 4> Ops = {VPBlockMask->op_begin(),
                                         VPBlockMask->op_end()};
        auto *NewRecipe = new EPIVPBlockMaskRecipe(Ops, VPEVL);
        NewRecipes.insert(std::make_pair(VPBlockMask, NewRecipe));
        break;
      }
      }
    }
    // Replace recipes
    for (auto [Old, New] : NewRecipes) {
      // Update DTO mask values.
      for (auto [Block, Mask] : DTO.MaskForBlock) {
        if (Mask && Mask->getDefiningRecipe() == Old) {
          DTO.MaskForBlock[Block] = New->getVPSingleValue();
        }
      }
      for (auto [Edge, Mask] : DTO.MaskForEdge) {
        if (Mask && Mask->getDefiningRecipe() == Old) {
          DTO.MaskForEdge[Edge] = New->getVPSingleValue();
        }
      }
      replaceRecipe(Old, New);
    }
    // Optimize out unnecessary select operands in vp.[u/s][div/rem].
    for (VPRecipeBase &VPRB : make_early_inc_range(*VPBB)) {
      auto *R = dyn_cast<EPIVPWidenRecipe>(&VPRB);
      if (!R)
        continue;
      auto *UI = cast_if_present<Instruction>(
          R->getVPSingleValue()->getUnderlyingValue());
      if (!UI)
        continue;

      switch (UI->getOpcode()) {
      default:
        break;
      case Instruction::SDiv:
      case Instruction::UDiv:
      case Instruction::SRem:
      case Instruction::URem: {
        VPValue *One =
            Plan->getOrAddLiveIn(ConstantInt::get(UI->getType(), 1u, false));
        VPValue *DenOp = R->getOperand(1);
        if (auto *Select = dyn_cast<VPInstruction>(DenOp);
            Select && Select->getOpcode() == VPInstruction::VPSelect &&
            Select->getOperand(0) == R->getMask() &&
            Select->getOperand(2) == One && Select->getNumUsers() == 1) {
          Select->replaceAllUsesWith(Select->getOperand(1));
          Select->eraseFromParent();
        }

        break;
      }
      }
    }
  }

  // Insert the VPEVL recipe where needed.
  VPBasicBlock *HeaderVPBB = Plan->getVectorLoopRegion()->getEntryBasicBlock();
  bool IsPHIOperand = false;
  for (auto &VPRecipe : HeaderVPBB->phis()) {
    for (auto &VPOp : VPRecipe.operands()) {
      if (VPOp == VPEVL) {
        IsPHIOperand = true;
        break;
      }
    }
    if (IsPHIOperand) {
      VPEVL->insertBefore(&VPRecipe);
      break;
    }
  }
  if (!IsPHIOperand)
    HeaderVPBB->insert(VPEVL, HeaderVPBB->getFirstNonPhi());
}

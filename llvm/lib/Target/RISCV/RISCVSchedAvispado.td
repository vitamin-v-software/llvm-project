//==- RISCVSchedAvispado.td - Avispado Scheduling Defs -------*- tablegen -*-=//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

// ===---------------------------------------------------------------------===//
// The following definitions describe the simpler per-operand machine model.
// This works with MachineScheduler. See MCSchedule.h for details.

// Avispado machine model for scheduling and other instruction cost heuristics.
def AvispadoModel : SchedMachineModel {
  let MicroOpBufferSize = 0; // This is a decoupled design,
                             // so the instruction buffer is large.
                             // However, the scalar core is in-order. The VPU is
                             // handled separately by using the 2 queues as
                             // resources (see below)
  let IssueWidth = 1;        // One instruction per cycle can be dispatched.
  let LoadLatency = 3;
  let MispredictPenalty = 3;
  let UnsupportedFeatures = [HasStdExtZbkb, HasStdExtZbkc, HasStdExtZbkx,
                             HasStdExtZknd, HasStdExtZkne, HasStdExtZknh,
                             HasStdExtZksed, HasStdExtZksh, HasStdExtZkr,
                             HasStdExtZfa];

  // We should be able to remove this when all the instructions
  // have scheduling information.
  let CompleteModel = 0;
}

//===----------------------------------------------------------------------===//
// Define each kind of processor resource and number available.

// Modeling each pipeline as a ProcResource using the BufferSize = 0 since
// Avispado is in-order.

let BufferSize = 0 in {
  def AvispadoUnitALU        : ProcResource<1>; // Int ALU
  def AvispadoUnitIMul       : ProcResource<1>; // Int Multiply
  def AvispadoUnitMem        : ProcResource<1>; // Load/Store
  def AvispadoUnitB          : ProcResource<1>; // Branch

  def AvispadoUnitFPALU      : ProcResource<1>; // FP ALU
}

// FIXME: This was taken from Rocket so perhaps doesn't make sense for Avispado.
let BufferSize = 0 in {
  def AvispadoUnitIDiv       : ProcResource<1>; // Int Division
  def AvispadoUnitFPDivSqrt  : ProcResource<1>; // FP Divide/Sqrt
}

//===----------------------------------------------------------------------===//

let SchedModel = AvispadoModel in {

  // Branching
  def : WriteRes<WriteJmp, [AvispadoUnitB]>;
  def : WriteRes<WriteJal, [AvispadoUnitB]>;
  def : WriteRes<WriteJalr, [AvispadoUnitB]>;

  // Integer arithmetic and logic
  def : WriteRes<WriteIALU32, [AvispadoUnitALU]>;
  def : WriteRes<WriteIALU, [AvispadoUnitALU]>;
  def : WriteRes<WriteShiftReg32, [AvispadoUnitALU]>;
  def : WriteRes<WriteShiftImm32, [AvispadoUnitALU]>;
  def : WriteRes<WriteShiftReg, [AvispadoUnitALU]>;
  def : WriteRes<WriteShiftImm, [AvispadoUnitALU]>;
  
  // Integer multiplication
  let Latency = 4 in {
  def : WriteRes<WriteIMul, [AvispadoUnitIMul]>;
  def : WriteRes<WriteIMul32, [AvispadoUnitIMul]>;
}

// Integer division
// Worst case latency is used.
def : WriteRes<WriteIDiv32, [AvispadoUnitIDiv]> {
  let Latency = 34;
  let ReleaseAtCycles = [34];
}
def : WriteRes<WriteIDiv, [AvispadoUnitIDiv]> {
  let Latency = 33;
  let ReleaseAtCycles = [33];
}

// Integer remainder
def : WriteRes<WriteIRem32, [RocketUnitIDiv]> {
  let Latency = 34;
  let ReleaseAtCycles = [34];
}
def : WriteRes<WriteIRem, [RocketUnitIDiv]> {
  let Latency = 33;
  let ReleaseAtCycles = [33];
}

// Memory
def : WriteRes<WriteSTB, [AvispadoUnitMem]>;
def : WriteRes<WriteSTH, [AvispadoUnitMem]>;
def : WriteRes<WriteSTW, [AvispadoUnitMem]>;
def : WriteRes<WriteSTD, [AvispadoUnitMem]>;
def : WriteRes<WriteFST32, [AvispadoUnitMem]>;
def : WriteRes<WriteFST64, [AvispadoUnitMem]>;

let Latency = 3 in {
  def : WriteRes<WriteLDB, [AvispadoUnitMem]>;
  def : WriteRes<WriteLDH, [AvispadoUnitMem]>;
}

let Latency = 2 in {
  def : WriteRes<WriteLDW, [AvispadoUnitMem]>;
  def : WriteRes<WriteLDD, [AvispadoUnitMem]>;
  def : WriteRes<WriteFLD32, [AvispadoUnitMem]>;
  def : WriteRes<WriteFLD64, [AvispadoUnitMem]>;

  // Atomic memory
  def : WriteRes<WriteAtomicW, [AvispadoUnitMem]>;
  def : WriteRes<WriteAtomicD, [AvispadoUnitMem]>;

  def : WriteRes<WriteAtomicLDW, [AvispadoUnitMem]>;
  def : WriteRes<WriteAtomicLDD, [AvispadoUnitMem]>;
}

def : WriteRes<WriteAtomicSTW, [AvispadoUnitMem]>;
def : WriteRes<WriteAtomicSTD, [AvispadoUnitMem]>;

// Single precision.
let Latency = 4 in {
  def : WriteRes<WriteFAdd32, [AvispadoUnitFPALU]>;
  def : WriteRes<WriteFSGNJ32, [AvispadoUnitFPALU]>;
  def : WriteRes<WriteFMinMax32, [AvispadoUnitFPALU]>;
}

// Double precision
let Latency = 6 in {
  def : WriteRes<WriteFAdd64, [AvispadoUnitFPALU]>;
  def : WriteRes<WriteFSGNJ64, [AvispadoUnitFPALU]>;
  def : WriteRes<WriteFMinMax64, [AvispadoUnitFPALU]>;
}

// Conversions
let Latency = 2 in {
  def : WriteRes<WriteFCvtI32ToF32, [AvispadoUnitFPALU]>;
  def : WriteRes<WriteFCvtI32ToF64, [AvispadoUnitFPALU]>;
  def : WriteRes<WriteFCvtI64ToF32, [AvispadoUnitFPALU]>;
  def : WriteRes<WriteFCvtI64ToF64, [AvispadoUnitFPALU]>;
  def : WriteRes<WriteFCvtF32ToI32, [AvispadoUnitFPALU]>;
  def : WriteRes<WriteFCvtF32ToI64, [AvispadoUnitFPALU]>;
  def : WriteRes<WriteFCvtF64ToI32, [AvispadoUnitFPALU]>;
  def : WriteRes<WriteFCvtF64ToI64, [AvispadoUnitFPALU]>;
  def : WriteRes<WriteFCvtF32ToF64, [AvispadoUnitFPALU]>;
  def : WriteRes<WriteFCvtF64ToF32, [AvispadoUnitFPALU]>;

  def : WriteRes<WriteFClass32, [AvispadoUnitFPALU]>;
  def : WriteRes<WriteFClass64, [AvispadoUnitFPALU]>;
  def : WriteRes<WriteFCmp32, [AvispadoUnitFPALU]>;
  def : WriteRes<WriteFCmp64, [AvispadoUnitFPALU]>;
  def : WriteRes<WriteFMovF32ToI32, [AvispadoUnitFPALU]>;
  def : WriteRes<WriteFMovI32ToF32, [AvispadoUnitFPALU]>;
  def : WriteRes<WriteFMovF64ToI64, [AvispadoUnitFPALU]>;
  def : WriteRes<WriteFMovI64ToF64, [AvispadoUnitFPALU]>;
}

// FP multiplication
let Latency = 5 in {
  def : WriteRes<WriteFMul32, [AvispadoUnitFPALU]>;
  def : WriteRes<WriteFMA32, [AvispadoUnitFPALU]>;
}

let Latency = 7 in {
  def : WriteRes<WriteFMul64, [AvispadoUnitFPALU]>;
  def : WriteRes<WriteFMA64, [AvispadoUnitFPALU]>;
}

// FP division
// FP division unit on Avispado is not pipelined, so set resource cycles to latency.
let Latency = 20, ReleaseAtCycles = [20] in {
  def : WriteRes<WriteFDiv32, [AvispadoUnitFPDivSqrt]>;
  def : WriteRes<WriteFDiv64, [AvispadoUnitFPDivSqrt]>;
}

// FP square root unit on Avispado is not pipelined, so set resource cycles to latency.
def : WriteRes<WriteFSqrt32, [AvispadoUnitFPDivSqrt]> { let Latency = 20;
                                                      let ReleaseAtCycles = [20]; }
def : WriteRes<WriteFSqrt64, [AvispadoUnitFPDivSqrt]> { let Latency = 25;
                                                      let ReleaseAtCycles = [25]; }

// Others
def : WriteRes<WriteCSR, []>;
def : WriteRes<WriteNop, []>;

def : InstRW<[WriteIALU], (instrs COPY)>;

//===----------------------------------------------------------------------===//
// Bypass and advance
def : ReadAdvance<ReadJmp, 0>;
def : ReadAdvance<ReadJalr, 0>;
def : ReadAdvance<ReadCSR, 0>;
def : ReadAdvance<ReadStoreData, 0>;
def : ReadAdvance<ReadMemBase, 0>;
def : ReadAdvance<ReadIALU, 0>;
def : ReadAdvance<ReadIALU32, 0>;
def : ReadAdvance<ReadShiftReg, 0>;
def : ReadAdvance<ReadShiftImm, 0>;
def : ReadAdvance<ReadShiftReg32, 0>;
def : ReadAdvance<ReadShiftImm32, 0>;
def : ReadAdvance<ReadIDiv, 0>;
def : ReadAdvance<ReadIDiv32, 0>;
def : ReadAdvance<ReadIRem, 0>;
def : ReadAdvance<ReadIRem32, 0>;
def : ReadAdvance<ReadIMul, 0>;
def : ReadAdvance<ReadIMul32, 0>;
def : ReadAdvance<ReadAtomicWA, 0>;
def : ReadAdvance<ReadAtomicWD, 0>;
def : ReadAdvance<ReadAtomicDA, 0>;
def : ReadAdvance<ReadAtomicDD, 0>;
def : ReadAdvance<ReadAtomicLDW, 0>;
def : ReadAdvance<ReadAtomicLDD, 0>;
def : ReadAdvance<ReadAtomicSTW, 0>;
def : ReadAdvance<ReadAtomicSTD, 0>;
def : ReadAdvance<ReadFStoreData, 0>;
def : ReadAdvance<ReadFMemBase, 0>;
def : ReadAdvance<ReadFAdd32, 0>;
def : ReadAdvance<ReadFAdd64, 0>;
def : ReadAdvance<ReadFMul32, 0>;
def : ReadAdvance<ReadFMA32, 0>;
def : ReadAdvance<ReadFMA32Addend, 0>;
def : ReadAdvance<ReadFMul64, 0>;
def : ReadAdvance<ReadFMA64, 0>;
def : ReadAdvance<ReadFMA64Addend, 0>;
def : ReadAdvance<ReadFDiv32, 0>;
def : ReadAdvance<ReadFDiv64, 0>;
def : ReadAdvance<ReadFSqrt32, 0>;
def : ReadAdvance<ReadFSqrt64, 0>;
def : ReadAdvance<ReadFCmp32, 0>;
def : ReadAdvance<ReadFCmp64, 0>;
def : ReadAdvance<ReadFSGNJ32, 0>;
def : ReadAdvance<ReadFSGNJ64, 0>;
def : ReadAdvance<ReadFMinMax32, 0>;
def : ReadAdvance<ReadFMinMax64, 0>;
def : ReadAdvance<ReadFCvtF32ToI32, 0>;
def : ReadAdvance<ReadFCvtF32ToI64, 0>;
def : ReadAdvance<ReadFCvtF64ToI32, 0>;
def : ReadAdvance<ReadFCvtF64ToI64, 0>;
def : ReadAdvance<ReadFCvtI32ToF32, 0>;
def : ReadAdvance<ReadFCvtI32ToF64, 0>;
def : ReadAdvance<ReadFCvtI64ToF32, 0>;
def : ReadAdvance<ReadFCvtI64ToF64, 0>;
def : ReadAdvance<ReadFCvtF32ToF64, 0>;
def : ReadAdvance<ReadFCvtF64ToF32, 0>;
def : ReadAdvance<ReadFMovF32ToI32, 0>;
def : ReadAdvance<ReadFMovI32ToF32, 0>;
def : ReadAdvance<ReadFMovF64ToI64, 0>;
def : ReadAdvance<ReadFMovI64ToF64, 0>;
def : ReadAdvance<ReadFClass32, 0>;
def : ReadAdvance<ReadFClass64, 0>;

// V-extension in Avispado
def AvispadoVSETVL          : ProcResource<1>;  // Vector configuration

// The VPU has two independent queues: one for arithmetics, one for memory
// operations. Once dispatched to the queue, the instruction wait for being
// scheduled on the ALUs. Dependencies and scheduling is completed by the
// VPU. Hence, the MI Scheduler does not have anything to do except to check
// if there is still space in the respective queues, once a vector
// instruction is encountered. The ProcResources below represent the spaces
// available in the queues.
let BufferSize = 0 in {
  def AvispadoVPUMem0   : ProcResource<1>;          // Vector loads.
  def AvispadoVPUMem1   : ProcResource<1>;          // Vector loads.
  def AvispadoVPUMem2   : ProcResource<1>;          // Vector loads.
  def AvispadoVPULoad   : ProcResGroup<[AvispadoVPUMem0, AvispadoVPUMem1, AvispadoVPUMem2]>;
  def AvispadoVPUALU     : ProcResource<1>;  // Queue for arithmetic operations.
  def AvispadoVPUFinalize       : ProcResource<1>;  // Finalisation of a VPU instruction.
}

defvar AvispadoVPUAllLoads = [AvispadoVPUMem0, AvispadoVPUMem1, AvispadoVPUMem2];
defvar AvispadoVPUStore = [AvispadoVPUMem0, AvispadoVPUMem1, AvispadoVPUMem2];

let Latency = 1 in
{
  def : WriteRes<WriteVSETIVLI, [AvispadoVSETVL]>;
  def : WriteRes<WriteVSETVLI,  [AvispadoVSETVL]>;
  // FIXME: This one might stall the CPU so it needs better modelling.
  def : WriteRes<WriteVSETVL,  [AvispadoVSETVL]>;
}

defvar LatencyVPUALU = 35;
defvar LatencyVPUALUSlides = 100;
defvar LatencyVPUALUIntRed = 100;
defvar LatencyVPUALUFPRed = 160;
defvar LatencyVPUALUFPDiv = 2000;
defvar LatencyVPUALUFPSqrt = 2000;

// Loads
defvar LatencyVPUMemUnitStrideLoad = 60;
defvar LatencyVPUMemNonUnitStrideLoad = 120;

defvar LatencyVPUMemIndexedStrideLoad0 = 256;
defvar LatencyVPUMemIndexedStrideLoad =
  [LatencyVPUMemIndexedStrideLoad0,
   LatencyVPUMemIndexedStrideLoad0,
   LatencyVPUMemIndexedStrideLoad0];

// Stores
defvar LatencyVPUMemUnitStrideStore0 = 120;
defvar LatencyVPUMemUnitStrideStore =
  [LatencyVPUMemUnitStrideStore0,
   LatencyVPUMemUnitStrideStore0,
   LatencyVPUMemUnitStrideStore0];

defvar LatencyVPUMemNonUnitStrideStore0 = 120;
defvar LatencyVPUMemNonUnitStrideStore =
  [LatencyVPUMemNonUnitStrideStore0,
   LatencyVPUMemNonUnitStrideStore0,
   LatencyVPUMemNonUnitStrideStore0];

defvar LatencyVPUMemIndexedStrideStore0 = 256;
defvar LatencyVPUMemIndexedStrideStore =
  [LatencyVPUMemIndexedStrideStore0,
   LatencyVPUMemIndexedStrideStore0,
   LatencyVPUMemIndexedStrideStore0];

defvar LatencyVPUFinal = 7;

let ReleaseAtCycles = [LatencyVPUMemUnitStrideLoad, LatencyVPUFinal] in
{
  defm "" : LMULWriteRes<"WriteVLDE", [AvispadoVPULoad, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVLDM", [AvispadoVPULoad, AvispadoVPUFinalize]>;

  def : WriteRes<WriteVLD1R, [AvispadoVPULoad, AvispadoVPUFinalize]>;
  def : WriteRes<WriteVLD2R, [AvispadoVPULoad, AvispadoVPUFinalize]>;
  def : WriteRes<WriteVLD4R, [AvispadoVPULoad, AvispadoVPUFinalize]>;
  def : WriteRes<WriteVLD8R, [AvispadoVPULoad, AvispadoVPUFinalize]>;
}

let ReleaseAtCycles = [LatencyVPUMemNonUnitStrideLoad, LatencyVPUFinal] in
{
  defm "" : LMULWriteRes<"WriteVLDS8", [AvispadoVPULoad, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVLDS16", [AvispadoVPULoad, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVLDS32", [AvispadoVPULoad, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVLDS64", [AvispadoVPULoad, AvispadoVPUFinalize]>;
}

let ReleaseAtCycles = !listconcat(LatencyVPUMemIndexedStrideLoad, [LatencyVPUFinal]) in
{
  defm "" : LMULWriteRes<"WriteVLDUX8", !listconcat(AvispadoVPUAllLoads, [AvispadoVPUFinalize])>;
  defm "" : LMULWriteRes<"WriteVLDUX16", !listconcat(AvispadoVPUAllLoads, [AvispadoVPUFinalize])>;
  defm "" : LMULWriteRes<"WriteVLDUX32", !listconcat(AvispadoVPUAllLoads, [AvispadoVPUFinalize])>;
  defm "" : LMULWriteRes<"WriteVLDUX64", !listconcat(AvispadoVPUAllLoads, [AvispadoVPUFinalize])>;
  defm "" : LMULWriteRes<"WriteVLDOX8", !listconcat(AvispadoVPUAllLoads, [AvispadoVPUFinalize])>;
  defm "" : LMULWriteRes<"WriteVLDOX16", !listconcat(AvispadoVPUAllLoads, [AvispadoVPUFinalize])>;
  defm "" : LMULWriteRes<"WriteVLDOX32", !listconcat(AvispadoVPUAllLoads, [AvispadoVPUFinalize])>;
  defm "" : LMULWriteRes<"WriteVLDOX64", !listconcat(AvispadoVPUAllLoads, [AvispadoVPUFinalize])>;

  defm "" : LMULWriteRes<"WriteVLDFF", !listconcat(AvispadoVPUAllLoads, [AvispadoVPUFinalize])>;

  foreach nf=2-8 in {
    foreach eew = [8, 16, 32, 64] in {
      defm "" : LMULWriteRes<"WriteVLSEG" # nf # "e" # eew, !listconcat(AvispadoVPUAllLoads, [AvispadoVPUFinalize])>;
      defm "" : LMULWriteRes<"WriteVLSEGFF" # nf # "e" # eew, !listconcat(AvispadoVPUAllLoads, [AvispadoVPUFinalize])>;
      defm "" : LMULWriteRes<"WriteVLSSEG" # nf # "e" # eew, !listconcat(AvispadoVPUAllLoads, [AvispadoVPUFinalize])>;
      defm "" : LMULWriteRes<"WriteVLUXSEG" # nf # "e" # eew, !listconcat(AvispadoVPUAllLoads, [AvispadoVPUFinalize])>;
      defm "" : LMULWriteRes<"WriteVLOXSEG" # nf # "e" # eew, !listconcat(AvispadoVPUAllLoads, [AvispadoVPUFinalize])>;
    }
  }
}

let ReleaseAtCycles = !listconcat(LatencyVPUMemIndexedStrideStore, [LatencyVPUFinal]) in
{
  defm "" : LMULWriteRes<"WriteVSTUX8", !listconcat(AvispadoVPUStore, [AvispadoVPUFinalize])>;
  defm "" : LMULWriteRes<"WriteVSTUX16", !listconcat(AvispadoVPUStore, [AvispadoVPUFinalize])>;
  defm "" : LMULWriteRes<"WriteVSTUX32", !listconcat(AvispadoVPUStore, [AvispadoVPUFinalize])>;
  defm "" : LMULWriteRes<"WriteVSTUX64", !listconcat(AvispadoVPUStore, [AvispadoVPUFinalize])>;
  defm "" : LMULWriteRes<"WriteVSTOX8", !listconcat(AvispadoVPUStore, [AvispadoVPUFinalize])>;
  defm "" : LMULWriteRes<"WriteVSTOX16", !listconcat(AvispadoVPUStore, [AvispadoVPUFinalize])>;
  defm "" : LMULWriteRes<"WriteVSTOX32", !listconcat(AvispadoVPUStore, [AvispadoVPUFinalize])>;
  defm "" : LMULWriteRes<"WriteVSTOX64", !listconcat(AvispadoVPUStore, [AvispadoVPUFinalize])>;
}

let ReleaseAtCycles = !listconcat(LatencyVPUMemUnitStrideStore, [LatencyVPUFinal]) in
{
  defm "" : LMULWriteRes<"WriteVSTM", !listconcat(AvispadoVPUStore, [AvispadoVPUFinalize])>;
  defm "" : LMULWriteRes<"WriteVSTE", !listconcat(AvispadoVPUStore, [AvispadoVPUFinalize])>;

  def : WriteRes<WriteVST1R, !listconcat(AvispadoVPUStore, [AvispadoVPUFinalize])>;
  def : WriteRes<WriteVST2R, !listconcat(AvispadoVPUStore, [AvispadoVPUFinalize])>;
  def : WriteRes<WriteVST4R, !listconcat(AvispadoVPUStore, [AvispadoVPUFinalize])>;
  def : WriteRes<WriteVST8R, !listconcat(AvispadoVPUStore, [AvispadoVPUFinalize])>;
}

let ReleaseAtCycles = !listconcat(LatencyVPUMemNonUnitStrideStore, [LatencyVPUFinal]) in
{
  defm "" : LMULWriteRes<"WriteVSTS8", !listconcat(AvispadoVPUStore, [AvispadoVPUFinalize])>;
  defm "" : LMULWriteRes<"WriteVSTS16", !listconcat(AvispadoVPUStore, [AvispadoVPUFinalize])>;
  defm "" : LMULWriteRes<"WriteVSTS32", !listconcat(AvispadoVPUStore, [AvispadoVPUFinalize])>;
  defm "" : LMULWriteRes<"WriteVSTS64", !listconcat(AvispadoVPUStore, [AvispadoVPUFinalize])>;
}

let ReleaseAtCycles = !listconcat(LatencyVPUMemIndexedStrideStore, [LatencyVPUFinal]) in
{
  foreach nf=2-8 in {
    foreach eew = [8, 16, 32, 64] in {
      defm "" : LMULWriteRes<"WriteVSSEG" # nf # "e" # eew, !listconcat(AvispadoVPUStore, [AvispadoVPUFinalize])>;
      defm "" : LMULWriteRes<"WriteVSSSEG" # nf # "e" # eew, !listconcat(AvispadoVPUStore, [AvispadoVPUFinalize])>;
      defm "" : LMULWriteRes<"WriteVSUXSEG" # nf # "e" # eew, !listconcat(AvispadoVPUStore, [AvispadoVPUFinalize])>;
      defm "" : LMULWriteRes<"WriteVSOXSEG" # nf # "e" # eew, !listconcat(AvispadoVPUStore, [AvispadoVPUFinalize])>;
    }
  }
}

let ReleaseAtCycles = [LatencyVPUALU, LatencyVPUFinal] in
{
  // Avispado does not have LMUL != 1
  defm "" : LMULWriteRes<"WriteVIALUV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVIALUX", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVIALUI", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVExtV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVICALUV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVICALUX", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVICALUI", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVShiftV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVShiftX", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVShiftI", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVICmpV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVICmpX", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVICmpI", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVIMinMaxV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVIMinMaxX", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVIMulV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVIMulX", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULSEWWriteRes<"WriteVIDivV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULSEWWriteRes<"WriteVIDivX", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVIMulAddV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVIMulAddX", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVIMergeV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVIMergeX", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVIMergeI", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVIMovV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVIMovX", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVIMovI", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVSALUV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVSALUX", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVSALUI", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVAALUV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVAALUX", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVSMulV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVSMulX", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVSShiftV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVSShiftX", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVSShiftI", [AvispadoVPUALU, AvispadoVPUFinalize]>;

  defm "" : LMULWriteResW<"WriteVIWALUV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteResW<"WriteVIWALUX", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteResW<"WriteVIWALUI", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteResW<"WriteVNShiftV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteResW<"WriteVNShiftX", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteResW<"WriteVNShiftI", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteResW<"WriteVIWMulV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteResW<"WriteVIWMulX", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteResW<"WriteVIWMulAddV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteResW<"WriteVIWMulAddX", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteResW<"WriteVNClipV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteResW<"WriteVNClipX", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteResW<"WriteVNClipI", [AvispadoVPUALU, AvispadoVPUFinalize]>;


  defm "" : LMULWriteRes<"WriteVMALUV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVMPopV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVMFFSV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVMSFSV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVMIotV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVMIdxV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
}

let ReleaseAtCycles = [LatencyVPUALUIntRed, LatencyVPUFinal] in
{
  defm "" : LMULSEWWriteRes<"WriteVIRedV_From", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULSEWWriteResWRed<"WriteVIWRedV_From", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULSEWWriteRes<"WriteVIRedMinMaxV_From", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULSEWWriteResWRed<"WriteVIWRedMinMaxV_From", [AvispadoVPUALU, AvispadoVPUFinalize]>;
}

let ReleaseAtCycles = [LatencyVPUALU, LatencyVPUFinal] in
{
  defm "" : LMULSEWWriteRes<"WriteVFALUV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULSEWWriteRes<"WriteVFALUF", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULSEWWriteResFW<"WriteVFWALUV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULSEWWriteResFW<"WriteVFWALUF", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULSEWWriteRes<"WriteVFMulV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULSEWWriteRes<"WriteVFMulF", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULSEWWriteResFW<"WriteVFWMulV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULSEWWriteResFW<"WriteVFWMulF", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULSEWWriteRes<"WriteVFMulAddV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULSEWWriteRes<"WriteVFMulAddF", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULSEWWriteResFW<"WriteVFWMulAddV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULSEWWriteResFW<"WriteVFWMulAddF", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULSEWWriteRes<"WriteVFRecpV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVFCmpV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVFCmpF", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULSEWWriteResF<"WriteVFSgnjV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULSEWWriteResF<"WriteVFSgnjF", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVFClassV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVFMergeV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVFMovV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULSEWWriteRes<"WriteVFCvtIToFV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVFCvtFToIV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULSEWWriteResW<"WriteVFWCvtIToFV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteResFW<"WriteVFWCvtFToIV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULSEWWriteResFW<"WriteVFWCvtFToFV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULSEWWriteResFW<"WriteVFNCvtIToFV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteResW<"WriteVFNCvtFToIV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULSEWWriteResFW<"WriteVFNCvtFToFV", [AvispadoVPUALU, AvispadoVPUFinalize]>;

  defm "" : LMULSEWWriteResF<"WriteVFMinMaxV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULSEWWriteResF<"WriteVFMinMaxF", [AvispadoVPUALU, AvispadoVPUFinalize]>;

  defm "" : LMULWriteRes<"WriteVIdxV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULWriteRes<"WriteVIotaV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
}

let ReleaseAtCycles = [LatencyVPUALUFPDiv, LatencyVPUFinal] in
{
  defm "" : LMULSEWWriteResF<"WriteVFDivV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULSEWWriteResF<"WriteVFDivF", [AvispadoVPUALU, AvispadoVPUFinalize]>;
}

let ReleaseAtCycles = [LatencyVPUALUFPSqrt, LatencyVPUFinal] in
{
  defm "" : LMULSEWWriteResF<"WriteVFSqrtV", [AvispadoVPUALU, AvispadoVPUFinalize]>;
}

let ReleaseAtCycles = [LatencyVPUALUFPRed, LatencyVPUFinal] in
{
  defm "" : LMULSEWWriteResF<"WriteVFRedV_From", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULSEWWriteResF<"WriteVFRedOV_From", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULSEWWriteResF<"WriteVFRedMinMaxV_From", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULSEWWriteResFWRed<"WriteVFWRedV_From", [AvispadoVPUALU, AvispadoVPUFinalize]>;
  defm "" : LMULSEWWriteResFWRed<"WriteVFWRedOV_From", [AvispadoVPUALU, AvispadoVPUFinalize]>;
}


// FIXME
def : WriteRes<WriteVMovFS, []>;
def : WriteRes<WriteVMovSF, []>;
def : WriteRes<WriteVMovXS, []>;
def : WriteRes<WriteVMovSX, []>;
let ReleaseAtCycles = [LatencyVPUALUSlides, LatencyVPUFinal] in
{
   defm "" : LMULWriteRes<"WriteVSlideUpX", [AvispadoVPUALU, AvispadoVPUFinalize]>;
   defm "" : LMULWriteRes<"WriteVSlideDownX", [AvispadoVPUALU, AvispadoVPUFinalize]>;
   defm "" : LMULWriteRes<"WriteVSlideI", [AvispadoVPUALU, AvispadoVPUFinalize]>;
   defm "" : LMULWriteRes<"WriteVISlide1X", [AvispadoVPUALU, AvispadoVPUFinalize]>;
   defm "" : LMULWriteRes<"WriteVFSlide1F", [AvispadoVPUALU, AvispadoVPUFinalize]>;
}

defm "" : LMULSEWWriteRes<"WriteVRGatherVV", []>;
defm "" : LMULSEWWriteRes<"WriteVRGatherEI16VV", []>;
defm "" : LMULWriteRes<"WriteVRGatherVX", []>;
defm "" : LMULWriteRes<"WriteVRGatherVI", []>;
defm "" : LMULSEWWriteRes<"WriteVCompressV", []>;
def : WriteRes<WriteVMov1V, []>;
def : WriteRes<WriteVMov2V, []>;
def : WriteRes<WriteVMov4V, []>;
def : WriteRes<WriteVMov8V, []>;
def : WriteRes<WriteRdVLENB, []>;

// Bypasses
// Vector instructions for the VPU are stored in the memory or arithmetic
// queue and popped from the queue, if the VPU ALU has the resources to
// complete the instruction and all its operands are available. Hence, the
// MISched must not consider dependencies among instructions. Instead, it can
// dispatch a vector disregarding the dependencies. In this case, we use
// ReadAdvance usually serving as a bypass or early out, as a means to
// schedule the vector instructions immediately. That is why the ReadAdvance
// parameter equals the latency - 1.

def : ReadAdvance<ReadVSETVLI, 0>;
def : ReadAdvance<ReadVSETVL, 0>;

// 7. Vector Loads and Stores
def : ReadAdvance<ReadVLDX, 0>;
def : ReadAdvance<ReadVSTX, 0>;
defm "" : LMULReadAdvance<"ReadVSTEV", 0>;
defm "" : LMULReadAdvance<"ReadVSTM", 0>;
def : ReadAdvance<ReadVLDSX, 0>;
def : ReadAdvance<ReadVSTSX, 0>;
defm "" : LMULReadAdvance<"ReadVSTS8V", 0>;
defm "" : LMULReadAdvance<"ReadVSTS16V", 0>;
defm "" : LMULReadAdvance<"ReadVSTS32V", 0>;
defm "" : LMULReadAdvance<"ReadVSTS64V", 0>;
defm "" : LMULReadAdvance<"ReadVLDUXV", 0>;
defm "" : LMULReadAdvance<"ReadVLDOXV", 0>;
defm "" : LMULReadAdvance<"ReadVSTUXV", 0>;
defm "" : LMULReadAdvance<"ReadVSTUX8", 0>;
defm "" : LMULReadAdvance<"ReadVSTUX16", 0>;
defm "" : LMULReadAdvance<"ReadVSTUX32", 0>;
defm "" : LMULReadAdvance<"ReadVSTUX64", 0>;
defm "" : LMULReadAdvance<"ReadVSTUX8V", 0>;
defm "" : LMULReadAdvance<"ReadVSTUX16V", 0>;
defm "" : LMULReadAdvance<"ReadVSTUX32V", 0>;
defm "" : LMULReadAdvance<"ReadVSTUX64V", 0>;
defm "" : LMULReadAdvance<"ReadVSTOX8", 0>;
defm "" : LMULReadAdvance<"ReadVSTOX16", 0>;
defm "" : LMULReadAdvance<"ReadVSTOX32", 0>;
defm "" : LMULReadAdvance<"ReadVSTOX64", 0>;
defm "" : LMULReadAdvance<"ReadVSTOXV", 0>;
defm "" : LMULReadAdvance<"ReadVSTOX8V", 0>;
defm "" : LMULReadAdvance<"ReadVSTOX16V", 0>;
defm "" : LMULReadAdvance<"ReadVSTOX32V", 0>;
defm "" : LMULReadAdvance<"ReadVSTOX64V", 0>;
def : ReadAdvance<ReadVST1R, 0>;
def : ReadAdvance<ReadVST2R, 0>;
def : ReadAdvance<ReadVST4R, 0>;
def : ReadAdvance<ReadVST8R, 0>;

// 12. Vector Integer Arithmetic Instructions
defm "" : LMULReadAdvance<"ReadVICALUV", 0>;
defm "" : LMULReadAdvance<"ReadVICALUX", 0>;
defm "" : LMULReadAdvance<"ReadVExtV", 0>;
defm "" : LMULReadAdvance<"ReadVIALUV", 0>;
defm "" : LMULReadAdvance<"ReadVIALUX", 0>;
defm "" : LMULReadAdvance<"ReadVShiftV", 0>;
defm "" : LMULReadAdvance<"ReadVShiftX", 0>;
defm "" : LMULReadAdvance<"ReadVICmpV", 0>;
defm "" : LMULReadAdvance<"ReadVICmpX", 0>;
defm "" : LMULReadAdvance<"ReadVIMinMaxV", 0>;
defm "" : LMULReadAdvance<"ReadVIMinMaxX", 0>;
defm "" : LMULReadAdvance<"ReadVIMulV", 0>;
defm "" : LMULReadAdvance<"ReadVIMulX", 0>;
defm "" : LMULSEWReadAdvance<"ReadVIDivV", 0>;
defm "" : LMULSEWReadAdvance<"ReadVIDivX", 0>;
defm "" : LMULReadAdvance<"ReadVIMulAddV", 0>;
defm "" : LMULReadAdvance<"ReadVIMulAddX", 0>;
defm "" : LMULReadAdvance<"ReadVIMergeV", 0>;
defm "" : LMULReadAdvance<"ReadVIMergeX", 0>;
defm "" : LMULReadAdvance<"ReadVIMovV", 0>;
defm "" : LMULReadAdvance<"ReadVIMovX", 0>;
defm "" : LMULReadAdvance<"ReadVSALUV", 0>;
defm "" : LMULReadAdvance<"ReadVSALUX", 0>;
defm "" : LMULReadAdvance<"ReadVAALUV", 0>;
defm "" : LMULReadAdvance<"ReadVAALUX", 0>;
defm "" : LMULReadAdvance<"ReadVSMulV", 0>;
defm "" : LMULReadAdvance<"ReadVSMulX", 0>;
defm "" : LMULReadAdvance<"ReadVSShiftV", 0>;
defm "" : LMULReadAdvance<"ReadVSShiftX", 0>;

defm "" : LMULReadAdvanceW<"ReadVIWALUV", 0>;
defm "" : LMULReadAdvanceW<"ReadVIWALUX", 0>;
defm "" : LMULReadAdvanceW<"ReadVNShiftV", 0>;
defm "" : LMULReadAdvanceW<"ReadVNShiftX", 0>;
defm "" : LMULReadAdvanceW<"ReadVIWMulV", 0>;
defm "" : LMULReadAdvanceW<"ReadVIWMulX", 0>;
defm "" : LMULReadAdvanceW<"ReadVIWMulAddV", 0>;
defm "" : LMULReadAdvanceW<"ReadVIWMulAddX", 0>;
defm "" : LMULReadAdvanceW<"ReadVNClipV", 0>;
defm "" : LMULReadAdvanceW<"ReadVNClipX", 0>;

// 13. Vector Fixed-Point Arithmetic Instructions

// 14. Vector Floating-Point Instructions
defm "" : LMULSEWReadAdvanceF<"ReadVFALUV", 0>;
defm "" : LMULSEWReadAdvanceF<"ReadVFALUF", 0>;
defm "" : LMULSEWReadAdvanceFW<"ReadVFWALUV", 0>;
defm "" : LMULSEWReadAdvanceFW<"ReadVFWALUF", 0>;
defm "" : LMULSEWReadAdvanceF<"ReadVFMulV", 0>;
defm "" : LMULSEWReadAdvanceF<"ReadVFMulF", 0>;
defm "" : LMULSEWReadAdvanceF<"ReadVFDivV", 0>;
defm "" : LMULSEWReadAdvanceF<"ReadVFDivF", 0>;
defm "" : LMULSEWReadAdvanceFW<"ReadVFWMulV", 0>;
defm "" : LMULSEWReadAdvanceFW<"ReadVFWMulF", 0>;
defm "" : LMULSEWReadAdvanceF<"ReadVFMulAddV", 0>;
defm "" : LMULSEWReadAdvanceF<"ReadVFMulAddF", 0>;
defm "" : LMULSEWReadAdvanceFW<"ReadVFWMulAddV", 0>;
defm "" : LMULSEWReadAdvanceFW<"ReadVFWMulAddF", 0>;
defm "" : LMULSEWReadAdvanceF<"ReadVFSqrtV", 0>;
defm "" : LMULSEWReadAdvanceF<"ReadVFMinMaxV", 0>;
defm "" : LMULSEWReadAdvanceF<"ReadVFMinMaxF", 0>;
defm "" : LMULSEWReadAdvanceF<"ReadVFRecpV", 0>;
defm "" : LMULReadAdvance<"ReadVFCmpV", 0>;
defm "" : LMULReadAdvance<"ReadVFCmpF", 0>;
defm "" : LMULSEWReadAdvanceF<"ReadVFSgnjV", 0>;
defm "" : LMULSEWReadAdvanceF<"ReadVFSgnjF", 0>;
defm "" : LMULReadAdvance<"ReadVFClassV", 0>;
defm "" : LMULReadAdvance<"ReadVFMergeV", 0>;
defm "" : LMULReadAdvance<"ReadVFMergeF", 0>;
defm "" : LMULReadAdvance<"ReadVFMovF", 0>;
defm "" : LMULSEWReadAdvanceF<"ReadVFCvtIToFV", 0>;
defm "" : LMULReadAdvance<"ReadVFCvtFToIV", 0>;
defm "" : LMULSEWReadAdvanceW<"ReadVFWCvtIToFV", 0>;
defm "" : LMULReadAdvanceFW<"ReadVFWCvtFToIV", 0>;
defm "" : LMULSEWReadAdvanceFW<"ReadVFWCvtFToFV", 0>;
defm "" : LMULSEWReadAdvanceFW<"ReadVFNCvtIToFV", 0>;
defm "" : LMULReadAdvanceW<"ReadVFNCvtFToIV", 0>;
defm "" : LMULSEWReadAdvanceFW<"ReadVFNCvtFToFV", 0>;

// 15. Vector Reduction Operations
def : ReadAdvance<ReadVIRedV, 0>;
def : ReadAdvance<ReadVIRedV0, 0>;
def : ReadAdvance<ReadVIWRedV, 0>;
def : ReadAdvance<ReadVIWRedV0, 0>;
def : ReadAdvance<ReadVFRedV, 0>;
def : ReadAdvance<ReadVFRedV0, 0>;
def : ReadAdvance<ReadVFRedOV, 0>;
def : ReadAdvance<ReadVFRedOV0, 0>;
def : ReadAdvance<ReadVFWRedV, 0>;
def : ReadAdvance<ReadVFWRedV0, 0>;
def : ReadAdvance<ReadVFWRedOV, 0>;
def : ReadAdvance<ReadVFWRedOV0, 0>;

// 16. Vector Mask Instructions
defm "" : LMULReadAdvance<"ReadVMALUV", 0>;
defm "" : LMULReadAdvance<"ReadVMPopV", 0>;
defm "" : LMULReadAdvance<"ReadVMFFSV", 0>;
defm "" : LMULReadAdvance<"ReadVMSFSV", 0>;
defm "" : LMULReadAdvance<"ReadVMIotV", 0>;
defm "" : LMULReadAdvance<"ReadVIotaV", 0>;

// 17. Vector Permutation Instructions
def : ReadAdvance<ReadVMovFS, 0>;
def : ReadAdvance<ReadVMovSF_V, 0>;
def : ReadAdvance<ReadVMovSF_F, 0>;
def : ReadAdvance<ReadVMovXS, 0>;
def : ReadAdvance<ReadVMovSX_V, 0>;
def : ReadAdvance<ReadVMovSX_X, 0>;
defm "" : LMULReadAdvance<"ReadVISlideV", 0>;
defm "" : LMULReadAdvance<"ReadVISlideX", 0>;
defm "" : LMULReadAdvance<"ReadVFSlideV", 0>;
defm "" : LMULReadAdvance<"ReadVFSlideF", 0>;
defm "" : LMULSEWReadAdvance<"ReadVRGatherVV_data", 0>;
defm "" : LMULSEWReadAdvance<"ReadVRGatherVV_index", 0>;
defm "" : LMULSEWReadAdvance<"ReadVRGatherEI16VV_data", 0>;
defm "" : LMULSEWReadAdvance<"ReadVRGatherEI16VV_index", 0>;
defm "" : LMULReadAdvance<"ReadVRGatherVX_data", 0>;
defm "" : LMULReadAdvance<"ReadVRGatherVX_index", 0>;
defm "" : LMULReadAdvance<"ReadVRGatherVI_data", 0>;
defm "" : LMULSEWReadAdvance<"ReadVCompressV", 0>;
def : ReadAdvance<ReadVMov1V, 0>;
def : ReadAdvance<ReadVMov2V, 0>;
def : ReadAdvance<ReadVMov4V, 0>;
def : ReadAdvance<ReadVMov8V, 0>;

// Others
def : ReadAdvance<ReadVMask, 0>;
def : ReadAdvance<ReadVMergeOp_WorstCase, 0>;
foreach mx = SchedMxList in {
  def : ReadAdvance<!cast<SchedRead>("ReadVMergeOp_" # mx), 0>;
  foreach sew = SchedSEWSet<mx>.val in
    def : ReadAdvance<!cast<SchedRead>("ReadVMergeOp_" # mx  # "_E" # sew), 0>;
}

// Unsupported extensions
defm : UnsupportedSchedZabha;
defm : UnsupportedSchedZba;
defm : UnsupportedSchedZbb;
defm : UnsupportedSchedZbc;
defm : UnsupportedSchedZbs;
defm : UnsupportedSchedZbkb;
defm : UnsupportedSchedZbkx;
defm : UnsupportedSchedZfh;
defm : UnsupportedSchedZfa;
defm : UnsupportedSchedZvk;
defm : UnsupportedSchedSFB;
defm: UnsupportedSchedXsfvcp;
}

# Backend Optimizations

## Constant Folding (MIPS Backend)
- Scope: add/sub/mul, sdiv/srem (non-zero divisor), xor, icmp on integer operands.
- Behavior: when both operands are compile-time constants, the backend materializes the result with `li`/`sw` instead of runtime ALU instructions.
- Effect: fewer instructions, smaller stack traffic, and safer for deeply nested constant expressions.

## Strength Reduction for Multiplication
- Scope: `mul` with one constant operand.
- Cases:
  - Const 0: store zero directly.
  - Const 1: forward the variable operand without multiplication.
  - Const is positive power of two: replace `mul` with left shift by `log2(const)`.
- Effect: cheaper instruction sequences and reduced latency for common scale factors.

## Immediate Arithmetic and Comparisons
- Scope: `add`/`sub`/`xor`/`icmp` when exactly one operand is a small constant.
- Behavior: emit `addiu`/`xori`/`slti`/`sltiu`/`sltu` forms to avoid loading the constant into a register.
- Effect: fewer instructions and temporary registers for mixed const/var expressions.

## Strength Reduction for Division and Remainder by Power of Two
- Scope: `sdiv`/`srem` with a positive power-of-two constant divisor.
- Behavior: replace `div` with arithmetic shifts plus sign-bias correction; remainder is reconstructed from the shift-based quotient.
- Effect: removes the expensive MIPS `div/mflo/mfhi` pair when the divisor is a power of two.

## ICmp + Branch Fusion
- Scope: a `br i1 %c` that immediately follows the `icmp` producing `%c`.
- Behavior: reuse the original `icmp` operands to branch directly, skipping the load of the boolean temporary.
- Effect: saves a stack round-trip (`sw`+`lw`) on hot conditional branches.

## Constant GEP on Globals
- Scope: `getelementptr` on globals with fully constant indices.
- Behavior: fold the static byte offset into the address materialization (`la label+offset`) instead of separate `addiu` after the base load.
- Effect: removes one instruction for constant global addressing.

## Lightweight Register Reuse
- Scope: SSA values loaded into temporary registers (`$t0`–`$t3`) inside a basic block.
- Behavior: cache which SSA currently lives in a temp register; skip redundant `lw`/`li` when the value is already present, and clear the cache conservatively on labels, branches, and calls.
- Effect: reduces stack traffic for repeated uses of the same SSA value within a block without a full register allocator.

## Configuration
- Options live in `OptimizationOptions` with defaults enabled: `enableConstantFolding`, `enableStrengthReduction`.
- Default `MIPSGenerator::generate` uses these options automatically; callers can override via the overload that accepts `OptimizationOptions`.

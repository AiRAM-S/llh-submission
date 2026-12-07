;=============================================================================
; LLH-256 instance of the shared AVX-512 permutation kernel
;
; This file contains ONLY what differs between LLH instances:
;   1. the machine profile  (word width, rate size, opcode aliases)
;   2. the register map     (which vector registers hold what)
;   3. the algorithm data   (SIGMA, linear-mix order, family rotations,
;                            complement/capacity masks, round constants)
;   4. two width-dependent macros: INIT_LEN and SQUEEZE
;
; The hot path itself lives in asm/llh_perm_kernel.inc and is byte-for-byte the
; same for every instance. See the contract at the top of that file.
;
; Assemble (the -i flag is what makes %include find the shared kernel):
;   nasm -i asm -f win64 asm/llh_256_avx512.asm -o build/llh_avx512.obj
;   nasm -i asm -f elf64 asm/llh_256_avx512.asm -o build/llh_avx512.o
;
; The output format also selects the ABI of the entry glue, so this single
; source serves Windows x64 (rcx, rdx, r8, r9) and System V AMD64
; (rdi, rsi, rdx, rcx). See the ABI block inside the kernel.
;
; Exported functions (prototypes fixed by llh_core.c):
;   void llh_permutation_columns_avx512(void *columns);
;   void llh_absorb_columns_avx512(void *columns, const uint8_t *data, size_t len);
;   void llh_hash_avx512(const uint8_t *data, size_t len, uint64_t len_bits, uint8_t *out);
;
; Column layout (shared with llh_core.c and llh_avx2.c):
;   c0 = { s0,  s4,  s8, s12, s16, s20, 0, 0 }
;   c1 = { s1,  s5,  s9, s13, s17, s21, 0, 0 }
;   c2 = { s2,  s6, s10, s14, s18, s22, 0, 0 }
;   c3 = { s3,  s7, s11, s15, s19, s23, 0, 0 }
; Lanes 6 and 7 are never read back, so the padding cannot reach the digest.
;=============================================================================

bits 64
default rel

;=============================================================================
; 1. MACHINE PROFILE
;
; LLH-256: 32-bit words, 6 of 8 vector lanes used, 32-byte rate block.
; To retarget to a 64-bit sibling (LLH-512) change only this block plus the
; register map and the algorithm data below; the kernel stays untouched.
;=============================================================================

%define LLH_BITS    32                  ; word size in bits
%define RATE_BYTES  32                  ; rate size in bytes
%define RATE_SHIFT  5                   ; log2(RATE_BYTES)
%define RATE_MASK   31                  ; RATE_BYTES - 1
%define TBL_STRIDE  32                  ; bytes per permute-index table row
%define RC_STRIDE   32                  ; bytes per round-constant entry
%define ROUNDS      16                  ; rounds of this instance

%define VEC         ymm

; Mask-register moves; the mask width follows the rate size.
%define TAIL_KMOV       kmovd
%define TAIL_KMOV_GPR   eax
%define RATE_KMOV       kmovd
%define RATE_KMOV_GPR   eax

; Instruction aliases -- the dword forms of the 32-bit-word instance.
%define VMOVA       vmovdqa32           ; aligned move (only used on .rodata)
%define VMOVU       vmovdqu32           ; unaligned move
%define VMOVU8      vmovdqu8            ; byte-masked move (tail padding)
%define VMOVU_RAW   vmovdqu             ; plain unaligned move
%define VMOVW_GPR   vmovd               ; GPR -> vector, one word
%define VPERM       vpermd              ; lane permute, index from register
%define VTERN       vpternlogd          ; any 3-input boolean function
%define VROTLV      vprolvd             ; per-lane variable rotate left
%define VXOR        vpxord
%define VAND        vpandd
%define VSHUF2      vshufi32x4          ; 128-bit lane select from two sources
%define VINS2       vinserti32x4        ; insert one 128-bit lane
%define VSHIFT_LDQ  vpslldq             ; byte shift inside a 128-bit lane
%define VUNPCKLD    vpunpckldq          ; interleave low words
%define VUNPCKHD    vpunpckhdq          ; interleave high words
%define VUNPCKLQ    vpunpcklqdq
%define VUNPCKHQ    vpunpckhqdq
%define VSHUFD      vpshufd             ; word shuffle inside 128-bit lanes

;=============================================================================
; 2. REGISTER MAP
;
; Only volatile architectural state is used -- no rbx/rbp/r12-r15 and no
; ymm6-ymm15 -- so the kernels need no callee-saved spill, no stack frame and
; no unwind metadata, and can stay leaf functions.
;=============================================================================

; state columns, persist across the whole block loop
%define C0      ymm16
%define C1      ymm17
%define C2      ymm18
%define C3      ymm19

; pre-permutation snapshot, kept only for the capacity feedback
%define P0      ymm20
%define P1      ymm21
%define P2      ymm22
%define P3      ymm23

; permute index vectors: VPERM/VTERN only accept a register as the index
%define ROT1    ymm24
%define ROT2    ymm25
%define ROT3    ymm26
%define BLD0    ymm27
%define BLD1    ymm28
%define BLD2    ymm29
%define BLD3    ymm30

; complement mask and scratch
%define COMPL   ymm31
%define SCR0    ymm0
%define SCR1    ymm1
%define SCR2    ymm2
%define SCR3    ymm3
%define SCR4    ymm4
%define SCR5    ymm5

;=============================================================================
; 3. ALGORITHM DATA
;=============================================================================

section .rodata

; SIGMA in column order: row r holds the rotation counts of the six words of
; column r (state words r, r+4, r+8, r+12, r+16, r+20), then two unused lanes.
align 32
shiftrows:
    dd 3, 8, 21, 10, 7, 12, 0, 0
    dd 16, 29, 18, 15, 20, 1, 0, 0
    dd 13, 2, 31, 4, 17, 6, 0, 0
    dd 26, 23, 28, 9, 30, 27, 0, 0

; Linear-mix lane reordering, one row per column.
align 32
build_perm:
    dd 1, 2, 3, 5, 0, 4, 6, 7
    dd 2, 0, 4, 1, 5, 3, 6, 7
    dd 4, 5, 1, 2, 3, 0, 6, 7
    dd 5, 3, 0, 4, 2, 1, 6, 7

; The three cyclic rotations of a six-word family.
align 32
family_rot:
    dd 1, 2, 3, 4, 5, 0, 6, 7
    dd 2, 3, 4, 5, 0, 1, 6, 7
    dd 3, 4, 5, 0, 1, 2, 6, 7

; Words 0,1,4,5 of a column are complemented after the nonlinear layer.
align 32
complement_mask:
    dd 0xFFFFFFFF, 0xFFFFFFFF, 0, 0xFFFFFFFF, 0xFFFFFFFF, 0, 0, 0

; Words 2..5 of a column are the capacity part fed back per block.
align 32
capacity_mask:
    dd 0, 0, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0, 0

; 0xFF fill for the padded tail block.
align 32
ff_bytes:
    times RATE_BYTES db 0xFF

; Round constants, one row per round, placed at lane 5 (state word 23).
align 32
rc_table:
    dd 0, 0, 0, 0, 0, 0xB7E15162, 0, 0
    dd 0, 0, 0, 0, 0, 0x8AED2A6A, 0, 0
    dd 0, 0, 0, 0, 0, 0xBF715880, 0, 0
    dd 0, 0, 0, 0, 0, 0x9CF4F3C7, 0, 0
    dd 0, 0, 0, 0, 0, 0x62E7160F, 0, 0
    dd 0, 0, 0, 0, 0, 0x38B4DA56, 0, 0
    dd 0, 0, 0, 0, 0, 0xA784D904, 0, 0
    dd 0, 0, 0, 0, 0, 0x5190CFEF, 0, 0
    dd 0, 0, 0, 0, 0, 0x324E7738, 0, 0
    dd 0, 0, 0, 0, 0, 0x926CFBE5, 0, 0
    dd 0, 0, 0, 0, 0, 0xF4BF8D8D, 0, 0
    dd 0, 0, 0, 0, 0, 0x8C31D763, 0, 0
    dd 0, 0, 0, 0, 0, 0xDA06C80A, 0, 0
    dd 0, 0, 0, 0, 0, 0xBB1185EB, 0, 0
    dd 0, 0, 0, 0, 0, 0x4F7C7B57, 0, 0
    dd 0, 0, 0, 0, 0, 0x57F59584, 0, 0

;=============================================================================
; 4. WIDTH-DEPENDENT PRIMITIVES
;=============================================================================

; INIT_LEN dst, gpr64, gpr32
; Place gpr32 into lane 5 of the column `dst`.
%macro INIT_LEN 3
    VMOVW_GPR   xmm0, %3
    VSHIFT_LDQ  xmm0, xmm0, 4
    VINS2       %1, %1, xmm0, 1
%endmacro

; SQUEEZE out
; Rate words s0..s7 are {c0_0,c1_0,c2_0,c3_0,c0_1,c1_1,c2_1,c3_1}; interleave
; the first two lanes of the four columns and store one rate block.
%macro SQUEEZE 1
    VUNPCKLD    SCR0, C0, C1             ; [s0 s1 s4 s5 | ...]
    VUNPCKLD    SCR1, C2, C3             ; [s2 s3 s6 s7 | ...]
    VUNPCKLQ    SCR2, SCR0, SCR1         ; [s0 s1 s2 s3 | ...]
    VUNPCKHQ    SCR3, SCR0, SCR1         ; [s4 s5 s6 s7 | ...]
    VINS2       SCR2, SCR2, xmm3, 1
    VMOVU_RAW   [%1], SCR2
%endmacro

;=============================================================================
; 5. EXPORTED SYMBOLS  (names fixed by llh_core.c)
;=============================================================================

%define SYM_PERM    llh_permutation_columns_avx512
%define SYM_ABSORB  llh_absorb_columns_avx512
%define SYM_HASH    llh_hash_avx512

;=============================================================================
; 6. THE SHARED KERNEL
;=============================================================================

%include "llh_perm_kernel.inc"
